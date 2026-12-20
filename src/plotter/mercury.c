/*
 * mercury.c - GCC Mercury LaserPro render path. See mercury.h.
 *
 * Page flow (GDI banding):
 *   DrvStartPage      reset page state
 *   DrvStartBanding   band 0 at the top of the page
 *   (GDI draws the band; our hooks record object bounds, capture hairlines, then let GDI draw)
 *   DrvNextBand       convert the band to rows, move to the next band ... until the page is done,
 *                     then encode the whole page with src/gcc/merc.c
 *   DrvSendPage       flush
 * The header carries the start move, which depends on the first row (and in Center mode on the
 * extent of the whole job), so rows are kept (compressed) until the page is complete.
 */
#include "precomp.h"
#pragma hdrstop

#include "mercury.h"
#include "merc.h"

#define MERC_PEN_COUNT  16
#define BAND_BYTES      (16L * 1024 * 1024)

typedef struct _MPEN {
    BYTE    R, G, B;
    int     Speed;          /* 0.1 % */
    int     Power;          /* % */
    int     Raster;
    int     Vector;
} MPEN;

typedef struct _MSET {
    int     Dpi;
    int     Ppi;            /* 0 = Auto */
    int     Mode;           /* MERC_MODE_* */
    int     Position;       /* MERC_POS_* */
    int     Mirror;
    int     UseRunway;
    int     Threshold;      /* B/W threshold mode: luminance below this burns (0..256) */
    int     Dither;         /* B/W: 1 = GL358 ordered dither (8x8 Dot), 0 = threshold */
    int     Diffusion;      /* B/W: 0 off, else GL358 error diffusion 1 Floyd, 2 Stucki, 3 Jarvis */
    int     Contrast;       /* GL358 contrast setting, shifts the dither level */
    int     Matrix;         /* dither matrix size 2..8 (GL358 default 8) */
    int     Pattern;        /* 0 Dot, 1 Bayer, 2 Corner (GL358 default Dot) */
    int     ParkX, ParkY;   /* Home park point, 0.01 mm */
    int     LenMax;         /* X origin, part 1: mm (GL358_MER.ini [MACHINE] LEN_MAX = 24), Home and rotary */
    int     MachOff;        /* X origin, part 2: 0.001 mm ([MACHINE] OFFSET = 1000), Home only; rotary uses RotaryOff */
    int     Pitch;          /* stamp: shoulder pitch, 0.001 mm (GL358 [PITCH] PITCH_DEF = 300) */
    int     Shoulder[16];   /* stamp: shoulder level curve, % (GL358 [SHOULDER] LEVEL_1..16) */
    int     VectorMode;     /* MERC_VEC_* */
    int     Rotary;         /* rotary fixture on */
    int     RotaryDia;      /* cylinder diameter, 0.001 mm (GL358 default 50 mm) */
    int     RotaryPage;     /* rotary: report a 440 mm x pi*d page (default, as GL358 does in a real job) */
    int     RotaryOff;      /* rotary: X offset, 0.001 mm; replaces the Home X offset */
    MPEN    Pen[MERC_PEN_COUNT];
} MSET;

typedef struct _MOBJ { LONG l, t, r, b; } MOBJ;        /* page dots, r/b exclusive */

typedef struct _MVEC {
    int     Pen;            /* 1..16 */
    int     Index;          /* drawing order */
    ULONG   N;
    int    *XY;             /* page dots */
} MVEC;

typedef struct _MROW {
    LONG    Y, L;           /* page dots; L = first object dot (before mirroring) */
    LONG    Px;             /* object width in dots */
    ULONG   Bytes;          /* unpacked object bytes */
    ULONG   Clen;
    BYTE   *Rle;            /* merc_rle() of the object bytes */
} MROW;

typedef struct _MERCPDEV {
    MSET    S;
    char    DocName[128];
    HBITMAP hbm;
    LONG    PageW, PageH, BandH, BandTop, Stride;
    MOBJ   *Obj;  ULONG nObj, cObj;
    MVEC   *Vec;  ULONG nVec, cVec;
    MROW   *Row;  ULONG nRow, cRow;
    ULONG   PenHits[MERC_PEN_COUNT];
    BYTE   *Line;           /* row scratch */
    ULONG   LineSize;
    signed char *Ed;        /* error-diffusion rows (3 x EdW), GL358's signed-byte error buffer */
    LONG    EdW;            /* error-diffusion row width (the drawn area's) */
    LONG    UL, UT, UR, UB; /* the page's drawn area (union of the raster objects), r/b exclusive */
    BOOL    PageDone;
} MERCPDEV, *PMERCPDEV;

#define MERC(pPDev) ((PMERCPDEV)(pPDev)->pMerc)

extern HINSTANCE ghInstance;

static const BYTE DefPenRGB[MERC_PEN_COUNT][3] = {     /* GL358_MER.ini [PEN] */
    {0,0,0}, {255,0,0}, {0,255,0}, {255,255,0}, {0,0,255}, {255,0,255}, {0,255,255}, {255,128,128},
    {128,255,128}, {255,255,128}, {128,128,255}, {255,128,255}, {128,255,255}, {128,128,128},
    {0,128,128}, {128,128,0}
};

static const int DefShoulder[16] = {                   /* GL358_MER.ini [SHOULDER] LEVEL_1..16, % */
    0, 6, 13, 19, 26, 33, 39, 46, 53, 59, 66, 73, 79, 86, 93, 100
};

/* ------------------------------------------------------------------ trace */

/* Opt-in trace: appends to %SystemRoot%\Temp\ogl-merc.log only if that file already exists. */
void MercTrace(const char *fmt, ...)
{
    char buf[512];
    WCHAR path[MAX_PATH];
    va_list ap;
    HANDLE h;
    DWORD n;
    int len;

    if (!GetSystemWindowsDirectoryW(path, MAX_PATH - 24))
        return;
    StringCchCatW(path, MAX_PATH, L"\\Temp\\ogl-merc.log");
    h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;
    len = StringCchPrintfA(buf, sizeof(buf), "[%lu] ", GetCurrentProcessId()) == S_OK ? (int)strlen(buf) : 0;
    va_start(ap, fmt);
    StringCchVPrintfA(buf + len, sizeof(buf) - len - 2, fmt, ap);
    va_end(ap);
    StringCchCatA(buf, sizeof(buf), "\r\n");
    WriteFile(h, buf, (DWORD)strlen(buf), &n, NULL);
    CloseHandle(h);
}

/* ------------------------------------------------------------------ dither */

#include "gl358_screens.h"

/* GL358's ordered dither (Halftone = Dithering; Matrix 2..8, Pattern Dot / Bayer / Corner; defaults
   8x8 Dot). Gl358Screen holds its tables; a dot burns when its cell's bit is set for the level.
   Cell = (x mod n, y mod n) in page dots, as in GL358's code (0x40ddb8, absolute x and y). Until
   0.3.0.15 this was x + 1, which made up for a Home offset one dot too large (see EncodePage). */
static BOOL DitherBurn(int n, int pattern, int lvl, LONG x, LONG y)
{
    return (BOOL)((Gl358Screen[n - 2][pattern][lvl] >> ((y % n) * n + x % n)) & 1);
}

/* GL358 level (0..n*n) from darkness 0..255 (sub_40db3c, Enhance off): darkness * 1000 / D[n]
   (D = 1000 * 255 / n*n, as GL358 rounds it), shifted by the Contrast setting. */
static int DitherLevel(int n, int dark, int contrast)
{
    static const int D[9] = { 0, 0, 63750, 28333, 15937, 10200, 7083, 5204, 3984 };
    int lvl = dark * 1000 / D[n];

    lvl += (contrast >= 0) ? (-8 - contrast) / 16 : (contrast + 8) / -16;
    return lvl < 0 ? 0 : (lvl > n * n ? n * n : lvl);
}

/* GL358's error diffusion (Halftone = Error Diffusion; 0x40e0cf Floyd, 0x40e2af Stucki, 0x40e7f0
   Jarvis). v = darkness - Contrast (0..255). Errors live in signed bytes, K rows (2 Floyd, 3 others)
   indexed by y mod K; a dot burns when error + v >= 127, and then 255 is taken off. Weights are each
   truncated (C division) and added with byte wrap, as GL358 does. */
static BOOL ErrDiffuse(PMERCPDEV pm, LONG x, LONG y, int v)
{
    LONG W = pm->EdW;
    int K = (pm->S.Diffusion == 1) ? 2 : 3, r = (int)(y % K), e, burn;
    signed char *c0 = pm->Ed + r * W, *c1 = pm->Ed + ((r + 1) % K) * W, *c2 = pm->Ed + ((r + 2) % K) * W;

    e = c0[x] + v;
    burn = e >= 127;
    if (burn)
        e -= 255;
    if (pm->S.Diffusion == 1) {
        int a = e * 7 / 16, b = e * 3 / 16, c = e * 5 / 16, d = e / 16;
        if (x + 1 < W) {
            c0[x + 1] = (signed char)(c0[x + 1] + a);
            c1[x + 1] = (signed char)(c1[x + 1] + d);
        }
        c1[x] = (signed char)(c1[x] + c);
        if (x > 0)
            c1[x - 1] = (signed char)(c1[x - 1] + b);
    } else {
        int D = (pm->S.Diffusion == 2) ? 42 : 48;
        int A = e * (pm->S.Diffusion == 2 ? 8 : 7) / D, B = e * (pm->S.Diffusion == 2 ? 4 : 5) / D;
        int C = e * (pm->S.Diffusion == 2 ? 2 : 3) / D, E1 = e / D;
        if (x + 1 < W) {
            c0[x + 1] = (signed char)(c0[x + 1] + A);
            c1[x + 1] = (signed char)(c1[x + 1] + B);
            c2[x + 1] = (signed char)(c2[x + 1] + C);
        }
        if (x + 2 < W) {
            c0[x + 2] = (signed char)(c0[x + 2] + B);
            c1[x + 2] = (signed char)(c1[x + 2] + C);
            c2[x + 2] = (signed char)(c2[x + 2] + E1);
        }
        c1[x] = (signed char)(c1[x] + A);
        c2[x] = (signed char)(c2[x] + B);
        if (x > 0) {
            c1[x - 1] = (signed char)(c1[x - 1] + B);
            c2[x - 1] = (signed char)(c2[x - 1] + C);
        }
        if (x > 1) {
            c1[x - 2] = (signed char)(c1[x - 2] + C);
            c2[x - 2] = (signed char)(c2[x - 2] + E1);
        }
    }
    return (BOOL)burn;
}

/* ------------------------------------------------------------------ settings */

/* String value without its trailing "; comment" and blanks. */
static void IniStr(PCWSTR sec, PCWSTR key, PCWSTR def, PWSTR buf, DWORD cch, PCWSTR ini)
{
    PWSTR p;
    size_t n;

    GetPrivateProfileStringW(sec, key, def, buf, cch, ini);
    if ((p = wcschr(buf, L';')) != NULL)
        *p = 0;
    n = wcslen(buf);
    while (n && (buf[n - 1] == L' ' || buf[n - 1] == L'\t'))
        buf[--n] = 0;
}

static void LoadSettings(MSET *s)
{
    WCHAR ini[MAX_PATH], sec[16], buf[32];
    DWORD n;
    int i;

    s->Dpi = 500; s->Ppi = 0; s->Mode = MERC_MODE_BW; s->Position = MERC_POS_HOME;
    s->Mirror = 0; s->UseRunway = 1; s->Threshold = 128; s->Dither = 1; s->Contrast = 0; s->Matrix = 8; s->Pattern = 0; s->ParkX = 65994; s->ParkY = 5;
    s->LenMax = 24;
    s->MachOff = 1000;
    s->Rotary = 0; s->RotaryDia = 50000; s->RotaryOff = 0; s->RotaryPage = 1;
    s->Pitch = 300;
    s->VectorMode = MERC_VEC_NORMAL;
    for (i = 0; i < 16; i++)
        s->Shoulder[i] = DefShoulder[i];
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        s->Pen[i].R = DefPenRGB[i][0]; s->Pen[i].G = DefPenRGB[i][1]; s->Pen[i].B = DefPenRGB[i][2];
        s->Pen[i].Speed = 500; s->Pen[i].Power = 50; s->Pen[i].Raster = 1; s->Pen[i].Vector = 1;
    }

    n = GetModuleFileNameW(ghInstance, ini, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return;
    while (n && ini[n - 1] != L'\\')
        n--;
    if (n + 12 >= MAX_PATH)
        return;
    StringCchCopyW(ini + n, MAX_PATH - n, L"MERCURY.INI");

    s->Dpi = GetPrivateProfileIntW(L"Job", L"Dpi", s->Dpi, ini);
    if (s->Dpi < 100 || s->Dpi > 1200)
        s->Dpi = 500;
    IniStr(L"Job", L"Ppi", L"AUTO", buf, 32, ini);
    s->Ppi = _wtoi(buf);                                 /* "AUTO" -> 0 */
    IniStr(L"Job", L"Mode", L"BW", buf, 32, ini);
    if (!_wcsicmp(buf, L"3D"))
        s->Mode = MERC_MODE_3D;
    else if (!_wcsicmp(buf, L"STAMP"))
        s->Mode = MERC_MODE_STAMP;
    IniStr(L"Job", L"Position", L"HOME", buf, 32, ini);
    if (!_wcsicmp(buf, L"RELATIVE"))
        s->Position = MERC_POS_RELATIVE;
    else if (!_wcsicmp(buf, L"CENTER"))
        s->Position = MERC_POS_CENTER;
    s->Mirror    = GetPrivateProfileIntW(L"Job", L"Mirror", s->Mirror, ini);
    s->UseRunway = GetPrivateProfileIntW(L"Job", L"UseAccelerationArea", s->UseRunway, ini);
    s->Threshold = GetPrivateProfileIntW(L"Job", L"Threshold", s->Threshold, ini);
    s->Contrast  = GetPrivateProfileIntW(L"Job", L"Contrast", s->Contrast, ini);
    IniStr(L"Job", L"Halftone", L"DITHER", buf, 32, ini);
    s->Dither = _wcsicmp(buf, L"THRESHOLD") != 0;
    s->Diffusion = 0;
    if (!_wcsicmp(buf, L"ERRDIF")) {
        IniStr(L"Job", L"Diffusion", L"FLOYD", buf, 32, ini);
        s->Diffusion = !_wcsicmp(buf, L"STUCKI") ? 2 : !_wcsicmp(buf, L"JARVIS") ? 3 : 1;
    }
    s->Matrix    = GetPrivateProfileIntW(L"Job", L"Matrix", s->Matrix, ini);
    if (s->Matrix < 2 || s->Matrix > 8)
        s->Matrix = 8;
    IniStr(L"Job", L"Pattern", L"DOT", buf, 32, ini);
    s->Pattern = !_wcsicmp(buf, L"BAYER") ? 1 : !_wcsicmp(buf, L"CORNER") ? 2 : 0;
    s->ParkX     = GetPrivateProfileIntW(L"Job", L"HomeParkX", s->ParkX, ini);
    s->LenMax    = GetPrivateProfileIntW(L"Job", L"OriginLenMax", s->LenMax, ini);
    s->MachOff   = GetPrivateProfileIntW(L"Job", L"OriginOffset", s->MachOff, ini);
    s->ParkY     = GetPrivateProfileIntW(L"Job", L"HomeParkY", s->ParkY, ini);
    IniStr(L"Job", L"VectorMode", L"NORMAL", buf, 32, ini);
    s->VectorMode = !_wcsicmp(buf, L"ALLRASTER") ? MERC_VEC_ALLRASTER : !_wcsicmp(buf, L"VECTOR") ? MERC_VEC_VECTOR :
                    !_wcsicmp(buf, L"OPTIMIZED") ? MERC_VEC_OPTIMIZED : MERC_VEC_NORMAL;
    s->Pitch     = GetPrivateProfileIntW(L"Stamp", L"Pitch", s->Pitch, ini);
    for (i = 0; i < 16; i++) {
        StringCchPrintfW(sec, 16, L"Level%d", i + 1);
        s->Shoulder[i] = GetPrivateProfileIntW(L"Stamp", sec, s->Shoulder[i], ini);
    }
    s->Rotary    = GetPrivateProfileIntW(L"Rotary", L"Enable", s->Rotary, ini);
    s->RotaryDia = GetPrivateProfileIntW(L"Rotary", L"Diameter", s->RotaryDia, ini);
    s->RotaryPage = GetPrivateProfileIntW(L"Rotary", L"Page", s->RotaryPage, ini);
    s->RotaryOff = GetPrivateProfileIntW(L"Rotary", L"Offset", s->RotaryOff, ini);
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        StringCchPrintfW(sec, 16, L"Pen%d", i + 1);
        s->Pen[i].Speed  = GetPrivateProfileIntW(sec, L"Speed",  s->Pen[i].Speed, ini);
        s->Pen[i].Power  = GetPrivateProfileIntW(sec, L"Power",  s->Pen[i].Power, ini);
        s->Pen[i].Raster = GetPrivateProfileIntW(sec, L"Raster", s->Pen[i].Raster, ini);
        s->Pen[i].Vector = GetPrivateProfileIntW(sec, L"Vector", s->Pen[i].Vector, ini);
        s->Pen[i].R = (BYTE)GetPrivateProfileIntW(sec, L"R", s->Pen[i].R, ini);
        s->Pen[i].G = (BYTE)GetPrivateProfileIntW(sec, L"G", s->Pen[i].G, ini);
        s->Pen[i].B = (BYTE)GetPrivateProfileIntW(sec, L"B", s->Pen[i].B, ini);
        if (s->Pen[i].Speed < 1) s->Pen[i].Speed = 1;
        if (s->Pen[i].Speed > 1000) s->Pen[i].Speed = 1000;
        if (s->Pen[i].Power < 0) s->Pen[i].Power = 0;
        if (s->Pen[i].Power > 100) s->Pen[i].Power = 100;
        if (s->Pen[i].Power == 0) {
            /* Safety: the Mercury fires at what looks like full power when a pen is sent at 0 %
               (GL358 sends 0 as is). Here Power=0 means the pen is off: nothing is sent with it. */
            s->Pen[i].Raster = 0;
            s->Pen[i].Vector = 0;
        }
    }
}

/* ------------------------------------------------------------------ lifetime */

/* MSPLOT replaces the PCD's DeviceName with the INF model name, so the Mercury model is
   recognised by its data file instead. */
BOOL MercIsMercuryDataFile(PCWSTR pwszDataFile)
{
    PCWSTR p;

    if (!pwszDataFile)
        return FALSE;
    p = wcsrchr(pwszDataFile, L'\\');
    p = p ? p + 1 : pwszDataFile;
    return !_wcsicmp(p, L"MERCURY.PCD");
}

BOOL MercIsMercury(PPDEV pPDev)
{
    return pPDev && pPDev->IsMercury;
}

PPDEV MercPdev(SURFOBJ *pso)
{
    PPDEV pPDev = pso ? (PPDEV)pso->dhpdev : NULL;

    if (pPDev && pPDev->PDEVBegID == PDEV_BEG_ID && pPDev->pMerc && pPDev->hsurf == pso->hsurf)
        return pPDev;
    return NULL;
}

BOOL MercCreate(PPDEV pPDev)
{
    PMERCPDEV pm;

    MercTrace("MercCreate: DeviceName='%.31s' merc=%d", pPDev && pPDev->pPlotGPC ? (const char *)pPDev->pPlotGPC->DeviceName : "?",
              MercIsMercury(pPDev));
    if (!MercIsMercury(pPDev))
        return TRUE;
    if (!(pm = (PMERCPDEV)LocalAlloc(LPTR, sizeof(MERCPDEV))))
        return FALSE;
    LoadSettings(&pm->S);
    StringCchCopyA(pm->DocName, sizeof(pm->DocName), "Untitled");
    pPDev->pMerc = pm;
    return TRUE;
}

static void FreePage(PMERCPDEV pm)
{
    ULONG i;

    for (i = 0; i < pm->nRow; i++)
        LocalFree(pm->Row[i].Rle);
    for (i = 0; i < pm->nVec; i++)
        LocalFree(pm->Vec[i].XY);
    pm->nRow = pm->nVec = pm->nObj = 0;
    ZeroMemory(pm->PenHits, sizeof(pm->PenHits));
}

void MercDestroy(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);

    if (!pm)
        return;
    FreePage(pm);
    if (pm->Obj) LocalFree(pm->Obj);
    if (pm->Vec) LocalFree(pm->Vec);
    if (pm->Row) LocalFree(pm->Row);
    if (pm->Line) LocalFree(pm->Line);
    if (pm->Ed) LocalFree(pm->Ed);
    LocalFree(pm);
    pPDev->pMerc = NULL;
}

LONG MercDpi(PPDEV pPDev)
{
    return MERC(pPDev) ? MERC(pPDev)->S.Dpi : 0;
}

/* Rotary Fixture on: GL358's UI (0x40db62) switches the page to DEFAULT_X (440 mm) wide and
   round(diameter x 3.1416) long, so a design centred on the page is centred on the circumference.
   Do the same to the form, whatever paper the application asked for, so the application lays the
   page out on that size. Units: 0.001 mm. */
void MercRotaryForm(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);
    LONG cx = 440000, cy;

    /* GL358's job page in rotary mode is 440 mm x pi*d: with the bed instead (0.3.0.19), CorelDRAW
       stretched its 440 x 157 mm page onto the bed. (testrun caps can't show this: it doesn't tick
       GL358's Rotary box.) [Rotary] Page=0 reports the bed. */
    if (!pm || !pm->S.Rotary || !pm->S.RotaryPage)
        return;
    cy = (LONG)(((LONGLONG)pm->S.RotaryDia * 31416 + 5000) / 10000);
    pPDev->CurForm.Size.cx = pPDev->CurPaper.Size.cx = cx;
    pPDev->CurForm.Size.cy = pPDev->CurPaper.Size.cy = cy;
    pPDev->CurForm.ImageArea.left = pPDev->CurForm.ImageArea.top = 0;
    pPDev->CurForm.ImageArea.right = cx;
    pPDev->CurForm.ImageArea.bottom = cy;
    pPDev->CurPaper.ImageArea = pPDev->CurForm.ImageArea;
    pPDev->PlotDM.dm.dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH;
    pPDev->PlotDM.dm.dmPaperSize = DMPAPER_USER;
    pPDev->PlotDM.dm.dmPaperWidth = SPLTODM(cx);
    pPDev->PlotDM.dm.dmPaperLength = SPLTODM(cy);
    pPDev->PlotDM.dm.dmOrientation = DMORIENT_PORTRAIT;
    MercTrace("MercRotaryForm: %ld x %ld um", cx, cy);
}

void MercPatchCaps(PPDEV pPDev, GDIINFO *pGdi, DEVINFO *pDev)
{
    if (!MERC(pPDev))
        return;
    if (pGdi) {
        pGdi->ulTechnology     = DT_RASPRINTER;
        pGdi->ulHTOutputFormat = HT_FORMAT_24BPP;
        pGdi->ulNumColors      = (ULONG)-1;
        pGdi->cBitsPixel       = 24;
        pGdi->cPlanes          = 1;
    }
    if (pDev) {
        pDev->flGraphicsCaps &= ~(GCAPS_HALFTONE | GCAPS_BEZIERS);  /* real colours; flat paths */
        pDev->iDitherFormat   = BMF_24BPP;
    }
}

void MercSetDocName(PPDEV pPDev, PCWSTR pwDocName)
{
    PMERCPDEV pm = MERC(pPDev);
    char *p;

    if (!pm || !pwDocName)
        return;
    if (!WideCharToMultiByte(CP_ACP, 0, pwDocName, -1, pm->DocName, sizeof(pm->DocName) - 1, NULL, NULL))
        StringCchCopyA(pm->DocName, sizeof(pm->DocName), "Untitled");
    for (p = pm->DocName; *p; p++)                      /* ESC would end the ESC%N field */
        if ((BYTE)*p < 0x20)
            *p = ' ';
}

void MercResetPDEV(PPDEV pOld, PPDEV pNew)
{
    if (MERC(pOld) && MERC(pNew))
        StringCchCopyA(MERC(pNew)->DocName, sizeof(MERC(pNew)->DocName), MERC(pOld)->DocName);
}

/* ------------------------------------------------------------------ surface */

HSURF MercEnableSurface(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);
    SIZEL sz;

    pm->PageW  = pPDev->HorzRes;
    pm->PageH  = pPDev->VertRes;
    pm->Stride = ((pm->PageW * 3) + 3) & ~3;
    pm->BandH  = (LONG)(BAND_BYTES / pm->Stride);
    if (pm->BandH < 16) pm->BandH = 16;
    if (pm->BandH > pm->PageH) pm->BandH = pm->PageH;
    sz.cx = pm->PageW;
    sz.cy = pm->BandH;
    if (!(pm->hbm = EngCreateBitmap(sz, pm->Stride, BMF_24BPP, BMF_TOPDOWN, NULL))) {
        PLOTERR(("MercEnableSurface: EngCreateBitmap(%ld x %ld) failed", sz.cx, sz.cy));
        return NULL;
    }
    if (!EngAssociateSurface((HSURF)pm->hbm, (HDEV)pPDev->hpdev,
                             HOOK_BITBLT | HOOK_STRETCHBLT | HOOK_COPYBITS | HOOK_STROKEPATH |
                             HOOK_FILLPATH | HOOK_STROKEANDFILLPATH | HOOK_PAINT | HOOK_TEXTOUT) ||
        !EngMarkBandingSurface((HSURF)pm->hbm)) {
        PLOTERR(("MercEnableSurface: EngAssociateSurface/EngMarkBandingSurface failed"));
        EngDeleteSurface((HSURF)pm->hbm);
        pm->hbm = NULL;
        return NULL;
    }
    pPDev->hsurf = (HSURF)pm->hbm;
    MercTrace("MercEnableSurface: %ld x %ld, band %ld rows", pm->PageW, pm->PageH, pm->BandH);
    return pPDev->hsurf;
}

void MercDisableSurface(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);

    if (pm && pm->hbm) {
        EngDeleteSurface((HSURF)pm->hbm);
        pm->hbm = NULL;
        pPDev->hsurf = NULL;
    }
}

static void EraseBand(PMERCPDEV pm)
{
    SURFOBJ *pso = EngLockSurface((HSURF)pm->hbm);
    RECTL rc;

    if (pso) {
        rc.left = rc.top = 0;
        rc.right = pm->PageW;
        rc.bottom = pm->BandH;
        EngEraseSurface(pso, &rc, 0x00FFFFFF);
        EngUnlockSurface(pso);
    }
}

/* ------------------------------------------------------------------ recording */

static BOOL Grow(void **pp, ULONG *cap, ULONG need, ULONG elem)
{
    void *p;
    ULONG c;

    if (need <= *cap)
        return TRUE;
    c = *cap ? *cap * 2 : 64;
    while (c < need)
        c *= 2;
    p = *pp ? LocalReAlloc(*pp, (SIZE_T)c * elem, LMEM_MOVEABLE) : LocalAlloc(LMEM_FIXED, (SIZE_T)c * elem);
    if (!p)
        return FALSE;
    *pp = p;
    *cap = c;
    return TRUE;
}

static int NearestPen(PMERCPDEV pm, int r, int g, int b)
{
    int i, best = 0;
    long d, bd = 0x7fffffff;

    for (i = 0; i < MERC_PEN_COUNT; i++) {
        d = (long)(r - pm->S.Pen[i].R) * (r - pm->S.Pen[i].R) +
            (long)(g - pm->S.Pen[i].G) * (g - pm->S.Pen[i].G) +
            (long)(b - pm->S.Pen[i].B) * (b - pm->S.Pen[i].B);
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

/* Pen for a raster (fill) pixel. GL358 gives a fill to a pen only when its colour is exactly that
   pen's colour; any other colour is engraved as grey with pen 1 (Win7 grey-step print: greys and
   muted colours all came out on pen 1). Hairline vectors still use NearestPen. */
static int RasterPen(PMERCPDEV pm, int r, int g, int b)
{
    int i;

    for (i = 0; i < MERC_PEN_COUNT; i++)
        if (pm->S.Pen[i].R == r && pm->S.Pen[i].G == g && pm->S.Pen[i].B == b)
            return i;
    return 0;
}

static BOOL IsWhiteBrush(BRUSHOBJ *pbo)
{
    return pbo && pbo->iSolidColor == 0x00FFFFFF;      /* PAL_BGR surface: 0x00RRGGBB */
}

/* Record object bounds given in band (surface) coordinates. */
static void AddObj(PPDEV pPDev, const RECTL *prc, CLIPOBJ *pco)
{
    PMERCPDEV pm = MERC(pPDev);
    RECTL r = *prc;
    LONG t;

    if (r.left > r.right) { t = r.left; r.left = r.right; r.right = t; }
    if (r.top > r.bottom) { t = r.top; r.top = r.bottom; r.bottom = t; }
    if (pco && pco->iDComplexity != DC_TRIVIAL) {
        if (r.left < pco->rclBounds.left) r.left = pco->rclBounds.left;
        if (r.top < pco->rclBounds.top) r.top = pco->rclBounds.top;
        if (r.right > pco->rclBounds.right) r.right = pco->rclBounds.right;
        if (r.bottom > pco->rclBounds.bottom) r.bottom = pco->rclBounds.bottom;
    }
    if (r.left >= r.right || r.top >= r.bottom)
        return;
    if (!Grow((void **)&pm->Obj, &pm->cObj, pm->nObj + 1, sizeof(MOBJ)))
        return;
    pm->Obj[pm->nObj].l = r.left;
    pm->Obj[pm->nObj].r = r.right;
    pm->Obj[pm->nObj].t = r.top + pm->BandTop;
    pm->Obj[pm->nObj].b = r.bottom + pm->BandTop;
    pm->nObj++;
}

static void AddPathObj(PPDEV pPDev, PATHOBJ *ppo, CLIPOBJ *pco, LONG grow)
{
    RECTFX rf;
    RECTL r;

    PATHOBJ_vGetBounds(ppo, &rf);
    if (!grow) {
        /* A fill covers the pixels whose centres lie in [left, right) x [top, bottom) (GDI's fill
           rule; pixel centres are on whole device coordinates). GDI reports right and bottom one FIX
           unit past the edge (a polygon to x = 335 gives xRight = 5361), hence the 14. The drawn
           area's right edge decides where error diffusion drops its error, so it must not be wider
           than GL358's: one extra column changed 927 dots in CorelDRAW's 1a print. */
        r.left   = (rf.xLeft + 15) >> 4;
        r.top    = (rf.yTop + 15) >> 4;
        r.right  = (rf.xRight + 14) >> 4;
        r.bottom = (rf.yBottom + 14) >> 4;
    } else {                                            /* strokes: their width, plus a dot */
        r.left   = (rf.xLeft >> 4) - grow;
        r.top    = (rf.yTop >> 4) - grow;
        r.right  = ((rf.xRight + 15) >> 4) + 1 + grow;
        r.bottom = ((rf.yBottom + 15) >> 4) + 1 + grow;
    }
    AddObj(pPDev, &r, pco);
}

/* Append a point; capacity is 8, then doubles at each power of two from 8 up. */
static BOOL PushPt(MVEC *v, int x, int y)
{
    if (v->N == 0 || (v->N >= 8 && (v->N & (v->N - 1)) == 0)) {
        ULONG cap = v->N ? v->N * 2 : 8;
        int *nx = (int *)LocalAlloc(LMEM_FIXED, sizeof(int) * 2 * cap);
        if (!nx)
            return FALSE;
        if (v->XY) {
            CopyMemory(nx, v->XY, sizeof(int) * 2 * v->N);
            LocalFree(v->XY);
        }
        v->XY = nx;
    }
    v->XY[2 * v->N] = x;
    v->XY[2 * v->N + 1] = y;
    v->N++;
    return TRUE;
}

/* Capture a hairline path as vector paths (one per subpath), once per page. */
static void CaptureVectors(PPDEV pPDev, PATHOBJ *ppo, int pen)
{
    PMERCPDEV pm = MERC(pPDev);
    PATHDATA pd;
    RECTFX rf;
    LONG top;
    BOOL more;
    ULONG i;
    MVEC *v = NULL;
    int fx = 0, fy = 0;

    PATHOBJ_vGetBounds(ppo, &rf);
    top = (rf.yTop >> 4) + pm->BandTop;
    if (!((top >= pm->BandTop && top < pm->BandTop + pm->BandH) || (pm->BandTop == 0 && top < 0)))
        return;                                         /* captured in the band holding its top */

    PATHOBJ_vEnumStart(ppo);
    do {
        more = PATHOBJ_bEnum(ppo, &pd);
        for (i = 0; i < pd.count; i++) {
            int x = (int)((pd.pptfx[i].x + 8) >> 4);
            int y = (int)((pd.pptfx[i].y + 8) >> 4) + pm->BandTop;

            if (i == 0 && (pd.flags & PD_BEGINSUBPATH)) {
                if (!Grow((void **)&pm->Vec, &pm->cVec, pm->nVec + 1, sizeof(MVEC)))
                    return;
                v = &pm->Vec[pm->nVec];
                v->Index = (int)pm->nVec++;
                v->Pen = pen + 1;
                v->N = 0;
                v->XY = NULL;
                fx = x;
                fy = y;
            }
            if (!v)
                continue;
            if (v->N && v->XY[2 * v->N - 2] == x && v->XY[2 * v->N - 1] == y)
                continue;                               /* drop zero-length steps */
            if (!PushPt(v, x, y))
                return;
        }
        if (v && (pd.flags & PD_CLOSEFIGURE) && v->N > 1 &&
            (v->XY[2 * v->N - 2] != fx || v->XY[2 * v->N - 1] != fy)) {
            if (!PushPt(v, fx, fy))
                return;
        }
    } while (more);
}

/* ------------------------------------------------------------------ DDI hooks */

#define GETPM(pso, pPDev) PPDEV pPDev = MercPdev(pso); if (!pPDev) return FALSE

BOOL MercBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush,
                ROP4 rop4)
{
    GETPM(psoTrg, pPDev);
    if (rop4 != 0xFFFF && !(rop4 == 0xF0F0 && IsWhiteBrush(pbo)))   /* not WHITENESS / white PATCOPY */
        AddObj(pPDev, prclTrg, pco);
    return EngBitBlt(psoTrg, psoSrc, psoMask, pco, pxlo, prclTrg, pptlSrc, pptlMask, pbo, pptlBrush, rop4);
}

BOOL MercStretchBlt(SURFOBJ *psoDest, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                    COLORADJUSTMENT *pca, POINTL *pptlHTOrg, RECTL *prclDest, RECTL *prclSrc,
                    POINTL *pptlMask, ULONG iMode)
{
    GETPM(psoDest, pPDev);
    AddObj(pPDev, prclDest, pco);
    return EngStretchBlt(psoDest, psoSrc, psoMask, pco, pxlo, pca, pptlHTOrg, prclDest, prclSrc,
                         pptlMask, iMode == HALFTONE ? COLORONCOLOR : iMode);
}

BOOL MercCopyBits(SURFOBJ *psoDest, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclDest,
                  POINTL *pptlSrc)
{
    PPDEV pPDev = MercPdev(psoDest);

    if (pPDev)
        AddObj(pPDev, prclDest, pco);
    return EngCopyBits(psoDest, psoSrc, pco, pxlo, prclDest, pptlSrc);
}

BOOL MercFillPath(SURFOBJ *pso, PATHOBJ *ppo, CLIPOBJ *pco, BRUSHOBJ *pbo, POINTL *pptlBrushOrg,
                  MIX mix, FLONG flOptions)
{
    GETPM(pso, pPDev);
    if (!IsWhiteBrush(pbo))
        AddPathObj(pPDev, ppo, pco, 0);
    return EngFillPath(pso, ppo, pco, pbo, pptlBrushOrg, mix, flOptions);
}

BOOL MercStrokeAndFillPath(SURFOBJ *pso, PATHOBJ *ppo, CLIPOBJ *pco, XFORMOBJ *pxo, BRUSHOBJ *pboStroke,
                           LINEATTRS *plineattrs, BRUSHOBJ *pboFill, POINTL *pptlBrushOrg, MIX mixFill,
                           FLONG flOptions)
{
    LONG w;

    GETPM(pso, pPDev);
    w = (plineattrs && (plineattrs->fl & LA_GEOMETRIC)) ? (LONG)plineattrs->elWidth.e / 2 + 1 : 1;
    if (!(IsWhiteBrush(pboFill) && IsWhiteBrush(pboStroke)))
        AddPathObj(pPDev, ppo, pco, w);
    return EngStrokeAndFillPath(pso, ppo, pco, pxo, pboStroke, plineattrs, pboFill, pptlBrushOrg,
                                mixFill, flOptions);
}

BOOL MercStrokePath(SURFOBJ *pso, PATHOBJ *ppo, CLIPOBJ *pco, XFORMOBJ *pxo, BRUSHOBJ *pbo,
                    POINTL *pptlBrushOrg, LINEATTRS *plineattrs, MIX mix)
{
    PMERCPDEV pm;
    ULONG c;
    int pen;

    GETPM(pso, pPDev);
    pm = MERC(pPDev);
    if (plineattrs && !(plineattrs->fl & LA_GEOMETRIC) && pm->S.VectorMode != MERC_VEC_ALLRASTER) {
        /* Cosmetic (hairline) stroke: a vector cut for its pen, never rastered. */
        if (IsWhiteBrush(pbo))
            return TRUE;
        c = pbo ? pbo->iSolidColor : 0;
        pen = (c == 0xFFFFFFFF) ? 0 : NearestPen(pm, (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
        if (pm->S.Pen[pen].Vector)
            CaptureVectors(pPDev, ppo, pen);
        return TRUE;
    }
    if (!IsWhiteBrush(pbo))
        AddPathObj(pPDev, ppo, pco, plineattrs ? (LONG)plineattrs->elWidth.e / 2 + 1 : 1);
    return EngStrokePath(pso, ppo, pco, pxo, pbo, pptlBrushOrg, plineattrs, mix);
}

BOOL MercPaint(SURFOBJ *pso, CLIPOBJ *pco, BRUSHOBJ *pbo, POINTL *pptlBrushOrg, MIX mix)
{
    GETPM(pso, pPDev);
    if (pco && !IsWhiteBrush(pbo))
        AddObj(pPDev, &pco->rclBounds, NULL);
    return EngPaint(pso, pco, pbo, pptlBrushOrg, mix);
}

BOOL MercTextOut(SURFOBJ *pso, STROBJ *pstro, FONTOBJ *pfo, CLIPOBJ *pco, RECTL *prclExtra,
                 RECTL *prclOpaque, BRUSHOBJ *pboFore, BRUSHOBJ *pboOpaque, POINTL *pptlOrg, MIX mix)
{
    GETPM(pso, pPDev);
    if (pstro && !IsWhiteBrush(pboFore))
        AddObj(pPDev, &pstro->rclBkGround, pco);
    if (prclOpaque && !IsWhiteBrush(pboOpaque))
        AddObj(pPDev, prclOpaque, pco);
    return EngTextOut(pso, pstro, pfo, pco, prclExtra, prclOpaque, pboFore, pboOpaque, pptlOrg, mix);
}

/* ------------------------------------------------------------------ bands -> rows */

static BOOL StoreRow(PMERCPDEV pm, LONG y, LONG l, LONG px, const BYTE *obj, ULONG n)
{
    MROW *r;
    BYTE *rle;
    ULONG i;

    for (i = 0; i < n && !obj[i]; i++)
        ;
    if (i == n)
        return TRUE;                                    /* blank rows are skipped */
    if (!Grow((void **)&pm->Row, &pm->cRow, pm->nRow + 1, sizeof(MROW)))
        return FALSE;
    if (!(rle = (BYTE *)LocalAlloc(LMEM_FIXED, 2 * n + 8)))
        return FALSE;
    r = &pm->Row[pm->nRow++];
    r->Y = y;
    r->L = l;
    r->Px = px;
    r->Bytes = n;
    r->Rle = rle;
    r->Clen = merc_rle(obj, n, rle);
    return TRUE;
}

static void ProcessBand(PMERCPDEV pm)
{
    SURFOBJ *pso;
    LONG rows = pm->PageH - pm->BandTop, r, x, y, L, R, Rink;
    ULONG k, n, need;
    int depth = (pm->S.Mode == MERC_MODE_BW) ? 1 : 8;
    BOOL ed = (depth == 1 && pm->S.Diffusion);              /* store darkness; diffused per page */
    int sd = ed ? 8 : depth;                                /* bits per stored dot */
    int pw1 = pm->S.Pen[0].Power;
    int lastc = -1, lastpen = 0;

    if (rows > pm->BandH)
        rows = pm->BandH;
    if (!pm->nObj || !(pso = EngLockSurface((HSURF)pm->hbm)))
        return;
    for (r = 0; r < rows; r++) {
        y = pm->BandTop + r;
        L = 0x7fffffff;
        R = -0x7fffffff;
        for (k = 0; k < pm->nObj; k++) {
            if (pm->Obj[k].t <= y && y < pm->Obj[k].b) {
                if (pm->Obj[k].l < L) L = pm->Obj[k].l;
                if (pm->Obj[k].r > R) R = pm->Obj[k].r;
            }
        }
        if (L < 0) L = 0;
        if (R > pm->PageW) R = pm->PageW;
        if (L >= R)
            continue;
        if (L < pm->UL) pm->UL = L;
        if (R > pm->UR) pm->UR = R;
        if (y < pm->UT) pm->UT = y;
        if (y + 1 > pm->UB) pm->UB = y + 1;
        Rink = R;                                           /* last pixel column + 1 to read */
        if (sd == 1)                                        /* whole bytes; trimmed again on output */
            R = L + ((R - L + 7) & ~7);
        n = (sd == 1) ? (ULONG)((R - L + 7) / 8) : (ULONG)(R - L);
        need = n + 8;
        if (need > pm->LineSize) {
            if (pm->Line) LocalFree(pm->Line);
            pm->LineSize = 0;
            if (!(pm->Line = (BYTE *)LocalAlloc(LMEM_FIXED, need)))
                break;
            pm->LineSize = need;
        }
        ZeroMemory(pm->Line, n);
        {
            const BYTE *px = (const BYTE *)pso->pvScan0 + (LONG_PTR)r * pso->lDelta;
            for (x = L; x < Rink; x++) {
                const BYTE *p = px + 3 * x;                 /* B, G, R */
                int c = p[0] | p[1] << 8 | p[2] << 16, pen, lum, lvl;
                ULONG i = (ULONG)(x - L);

                if (c == 0xFFFFFF)
                    continue;                               /* darkness 0 (still carries error on) */
                if (c != lastc) {
                    lastc = c;
                    lastpen = RasterPen(pm, p[2], p[1], p[0]);
                }
                pen = lastpen;
                if (!pm->S.Pen[pen].Raster)
                    continue;
                /* GL358's colour -> grey weights (fitted to its Win7 grey-step print: these
                   reproduce all 25 squares; 31/60/9 and 32/59/9 would too) */
                lum = (p[2] * 31 + p[1] * 59 + p[0] * 10 + 50) / 100;   /* rounded: 1a's blue */
                if (ed) {
                    int dv = 255 - lum - pm->S.Contrast;
                    pm->Line[i] = (BYTE)(dv < 0 ? 0 : (dv > 255 ? 255 : dv));
                    pm->PenHits[pen]++;
                } else if (depth == 1) {
                    BOOL burn = pm->S.Dither
                        ? DitherBurn(pm->S.Matrix, pm->S.Pattern,
                                     DitherLevel(pm->S.Matrix, 255 - lum, pm->S.Contrast), x, y)
                        : lum < pm->S.Threshold;
                    if (burn) {
                        pm->Line[i >> 3] |= (BYTE)(0x80 >> (i & 7));
                        pm->PenHits[pen]++;
                    }
                } else if (pm->S.Mode == MERC_MODE_STAMP) {
                    /* full level here; the shoulder ramp is applied to the whole page in StampShoulder */
                    lvl = (199 * pw1 + 50) / 100;
                    pm->Line[i] = (BYTE)(lvl ? lvl : 1);
                    pm->PenHits[pen]++;
                } else {
                    lvl = (255 - lum) * 200 / 255;
                    if (lvl > 199) lvl = 199;
                    lvl = lvl * pw1 / 100;
                    if (lvl) {
                        pm->Line[i] = (BYTE)lvl;
                        pm->PenHits[pen]++;
                    }
                }
            }
        }
        if (pm->S.Mirror) {                                 /* flip the row about the page */
            if (sd == 8) {
                for (k = 0; k < n / 2; k++) {
                    BYTE t = pm->Line[k]; pm->Line[k] = pm->Line[n - 1 - k]; pm->Line[n - 1 - k] = t;
                }
            } else {
                LONG w = R - L, i;
                BYTE *src = (BYTE *)LocalAlloc(LMEM_FIXED, n);
                if (src) {
                    CopyMemory(src, pm->Line, n);
                    ZeroMemory(pm->Line, n);
                    for (i = 0; i < w; i++)
                        if (src[i >> 3] & (0x80 >> (i & 7)))
                            pm->Line[(w - 1 - i) >> 3] |= (BYTE)(0x80 >> ((w - 1 - i) & 7));
                    LocalFree(src);
                }
            }
            x = L;
            L = pm->PageW - R;
            R = pm->PageW - x;
        }
        StoreRow(pm, y, L, R - L, pm->Line, n);
    }
    EngUnlockSurface(pso);
}

/* ------------------------------------------------------------------ page output */

static int SinkOut(void *ctx, const void *p, unsigned long n)
{
    LONG r = OutputBytes((PPDEV)ctx, (LPBYTE)p, (LONG)n);

    if (r != (LONG)n)
        MercTrace("SinkOut: OutputBytes(%lu) = %ld, flags %08lx, err %lu", n, r, ((PPDEV)ctx)->Flags, GetLastError());
    return r == (LONG)n;
}

static void Unrle(const BYTE *rle, BYTE *out)
{
    ULONG n = (ULONG)rle[0] << 8 | rle[1], o = 0;
    const BYTE *p = rle + 2;

    while (o < n && p[0]) {
        FillMemory(out + o, p[0], p[1]);
        o += p[0];
        p += 2;
    }
}

/* Stamp shoulder: unpack the page's rows, apply merc_stamp_shoulder() (it needs the whole page,
   because the ramp crosses rows and bands), and re-pack. Rows are one byte per dot, byte i at x = L + i
   (also when mirrored: the stored rows are already in the mirrored frame). */
static void StampShoulder(PMERCPDEV pm)
{
    MERC_LROW *lr;
    ULONG i;
    int full = (199 * pm->S.Pen[0].Power + 50) / 100;

    if (!pm->nRow || !(lr = (MERC_LROW *)LocalAlloc(LPTR, pm->nRow * sizeof(MERC_LROW))))
        return;
    for (i = 0; i < pm->nRow; i++) {
        lr[i].Y = pm->Row[i].Y;
        lr[i].L = pm->Row[i].L;
        lr[i].N = pm->Row[i].Bytes;
        if (!(lr[i].Lv = (unsigned char *)LocalAlloc(LMEM_FIXED, pm->Row[i].Bytes)))
            goto done;
        Unrle(pm->Row[i].Rle, lr[i].Lv);
    }
    if (merc_stamp_shoulder(lr, (long)pm->nRow, pm->S.Pitch, pm->S.Dpi, full ? full : 1, pm->S.Shoulder))
        for (i = 0; i < pm->nRow; i++) {
            BYTE *rle = (BYTE *)LocalAlloc(LMEM_FIXED, 2 * pm->Row[i].Bytes + 8);
            if (!rle)
                break;
            LocalFree(pm->Row[i].Rle);
            pm->Row[i].Rle = rle;
            pm->Row[i].Clen = merc_rle(lr[i].Lv, pm->Row[i].Bytes, rle);
        }
done:
    for (i = 0; i < pm->nRow; i++)
        if (lr[i].Lv)
            LocalFree(lr[i].Lv);
    LocalFree(lr);
}

static int __cdecl CmpVecPen(const void *a, const void *b)
{
    const MVEC *x = (const MVEC *)a, *y = (const MVEC *)b;
    if (x->Pen != y->Pen)
        return x->Pen - y->Pen;
    return x->Index - y->Index;                          /* qsort isn't stable: keep drawing order */
}

static LONGLONG Dist2(int x, int y, int hx, int hy)
{
    return (LONGLONG)(x - hx) * (x - hx) + (LONGLONG)(y - hy) * (y - hy);
}

static void ReverseVec(MVEC *v)
{
    ULONG a, b;

    if (v->N < 2)
        return;
    for (a = 0, b = v->N - 1; a < b; a++, b--) {
        int tx = v->XY[2 * a], ty = v->XY[2 * a + 1];
        v->XY[2 * a] = v->XY[2 * b]; v->XY[2 * a + 1] = v->XY[2 * b + 1];
        v->XY[2 * b] = tx; v->XY[2 * b + 1] = ty;
    }
}

/* GL358 0x40b659 ("Vector" mode): for each path in drawing order, if an earlier path in the current
   order has a bounding box containing its own (edges may touch), move it in front of the first such. */
static void SortInsideFirst(MVEC *v, ULONG n)
{
    ULONG i, k, j;
    RECTL *bb = (RECTL *)LocalAlloc(LMEM_FIXED, n * sizeof(RECTL));

    if (!bb)
        return;
    for (i = 0; i < n; i++) {
        bb[i].left = bb[i].right = v[i].XY[0];
        bb[i].top = bb[i].bottom = v[i].XY[1];
        for (k = 1; k < v[i].N; k++) {
            if (v[i].XY[2 * k] < bb[i].left) bb[i].left = v[i].XY[2 * k];
            if (v[i].XY[2 * k] > bb[i].right) bb[i].right = v[i].XY[2 * k];
            if (v[i].XY[2 * k + 1] < bb[i].top) bb[i].top = v[i].XY[2 * k + 1];
            if (v[i].XY[2 * k + 1] > bb[i].bottom) bb[i].bottom = v[i].XY[2 * k + 1];
        }
    }
    for (i = 1; i < n; i++)                             /* v[0..i) is the order so far */
        for (k = 0; k < i; k++)
            if (bb[i].left >= bb[k].left && bb[i].top >= bb[k].top &&
                bb[i].right <= bb[k].right && bb[i].bottom <= bb[k].bottom) {
                MVEC tv = v[i];
                RECTL tb = bb[i];
                for (j = i; j > k; j--) {
                    v[j] = v[j - 1];
                    bb[j] = bb[j - 1];
                }
                v[k] = tv;
                bb[k] = tb;
                break;
            }
    LocalFree(bb);
}

/* GL358 0x40b76b VectorSortNearest ("Optimized" mode): from the head, repeatedly take the path whose
   start or end is strictly nearest, reversing a path whenever its end beats the best so far. */
static void SortNearest(MVEC *v, ULONG n, int hx, int hy)
{
    ULONG i, k, best;

    for (i = 0; i < n; i++) {                           /* v[0..i) is done, v[i..n) remains in order */
        int bx, by;
        if (v[i].N > 1 && Dist2(v[i].XY[2 * (v[i].N - 1)], v[i].XY[2 * (v[i].N - 1) + 1], hx, hy) <
                          Dist2(v[i].XY[0], v[i].XY[1], hx, hy))
            ReverseVec(&v[i]);
        best = i;
        bx = v[i].XY[0]; by = v[i].XY[1];
        for (k = i + 1; k < n; k++) {
            ULONG e = v[k].N - 1;
            if (Dist2(v[k].XY[0], v[k].XY[1], hx, hy) < Dist2(bx, by, hx, hy)) {
                best = k; bx = v[k].XY[0]; by = v[k].XY[1];
            }
            if (Dist2(v[k].XY[2 * e], v[k].XY[2 * e + 1], hx, hy) < Dist2(bx, by, hx, hy)) {
                best = k; bx = v[k].XY[2 * e]; by = v[k].XY[2 * e + 1];
                ReverseVec(&v[k]);
            }
        }
        if (best != i) {                                /* unlink best, append it to the done list */
            MVEC t = v[best];
            for (k = best; k > i; k--)
                v[k] = v[k - 1];
            v[i] = t;
        }
        hx = v[i].XY[2 * (v[i].N - 1)];
        hy = v[i].XY[2 * (v[i].N - 1) + 1];
    }
}

/* Error diffusion, as GL358 does it (0x40b06c): one pass over the page's whole drawn area, every row
   from its top to its bottom (blank rows too, so error is never reset between rows), x counted from
   the area's left edge and error stopping at its edges. The bands stored darkness (one byte per dot);
   this replaces those rows with 1-bit rows spanning the area. Checked dot for dot against GL358's 1a
   (Floyd) print of greystep. */
static BOOL ErrDiffusePage(PMERCPDEV pm)
{
    LONG Ul = pm->UL, Ur = pm->UR, W, y, x;
    ULONG i = 0, nOld = pm->nRow, nb, maxb = 0;
    MROW *old = pm->Row;
    BYTE *dark = NULL, *bits = NULL, *tmp = NULL;
    int K = (pm->S.Diffusion == 1) ? 2 : 3;
    BOOL ok = FALSE;

    MercTrace("ErrDiffusePage: area %ld,%ld - %ld,%ld", pm->UL, pm->UT, pm->UR, pm->UB);

    if (pm->S.Mirror) {                                 /* rows are already in the mirrored frame */
        Ul = pm->PageW - pm->UR;
        Ur = pm->PageW - pm->UL;
    }
    W = Ur - Ul;
    if (W <= 0 || !nOld)
        return TRUE;
    nb = (ULONG)((W + 7) / 8);
    for (i = 0; i < nOld; i++)
        if (old[i].Bytes > maxb)
            maxb = old[i].Bytes;
    if (pm->Ed)
        LocalFree(pm->Ed);
    pm->EdW = W;
    pm->Ed = (signed char *)LocalAlloc(LPTR, (SIZE_T)K * W);
    dark = (BYTE *)LocalAlloc(LMEM_FIXED, W);
    bits = (BYTE *)LocalAlloc(LMEM_FIXED, nb);
    tmp = (BYTE *)LocalAlloc(LMEM_FIXED, maxb ? maxb : 1);
    if (!pm->Ed || !dark || !bits || !tmp)
        goto out;
    pm->Row = NULL;
    pm->nRow = pm->cRow = 0;
    for (i = 0, y = pm->UT; y < pm->UB; y++) {
        ZeroMemory(dark, W);
        while (i < nOld && old[i].Y < y)
            i++;
        if (i < nOld && old[i].Y == y) {
            LONG o = old[i].L - Ul, a;
            Unrle(old[i].Rle, tmp);
            for (a = 0; a < (LONG)old[i].Bytes; a++)
                if (o + a >= 0 && o + a < W)
                    dark[o + a] = tmp[a];
        }
        ZeroMemory(pm->Ed + ((y + K - 1) % K) * W, W);   /* the row furthest ahead starts clean */
        ZeroMemory(bits, nb);
        for (x = 0; x < W; x++)
            if (ErrDiffuse(pm, x, y, dark[x]))
                bits[x >> 3] |= (BYTE)(0x80 >> (x & 7));
        if (!StoreRow(pm, y, Ul, W, bits, nb))
            goto out;
    }
    ok = TRUE;
out:
    if (pm->Row != old) {
        for (i = 0; i < nOld; i++)
            if (old[i].Rle)
                LocalFree(old[i].Rle);
        LocalFree(old);
    }
    if (dark) LocalFree(dark);
    if (bits) LocalFree(bits);
    if (tmp) LocalFree(tmp);
    return ok;
}

/* One output row, cut the way GL358's row writer cuts it (0x410e84). */
typedef struct _OROW {
    LONG    Y, Left;        /* page dots; Left = first object dot */
    ULONG   N;              /* object bytes, padded so the whole row is a multiple of 8 bytes */
    int     Dir;
    BYTE   *D;
} OROW;

/* GL358 keeps only the bytes from the first to the last one with a dot in them, on a byte grid that
   starts at the drawn area's left edge (1-bit: 8 dots a byte; 8-bit: one dot), adds a runway each side
   and pads the right end until the whole row is a multiple of 8 bytes. Each row then starts at the end
   nearer the head (ties: left to right), so the first row always runs left to right. Checked on every
   row of every GL358 capture we have. */
static OROW *BuildRows(PMERCPDEV pm, int depth, LONG padb, ULONG *pn, LONG *headx)
{
    LONG A = pm->S.Mirror ? pm->PageW - pm->UR : pm->UL, head = 0, padpx = padb * 8 / depth;
    ULONG i, n = 0, maxb = 0;
    OROW *o;
    BYTE *buf;

    *pn = 0;
    for (i = 0; i < pm->nRow; i++)
        if (pm->Row[i].Bytes > maxb)
            maxb = pm->Row[i].Bytes;
    if (!pm->nRow || !(o = (OROW *)LocalAlloc(LPTR, pm->nRow * sizeof(OROW))))
        return NULL;
    if (!(buf = (BYTE *)LocalAlloc(LMEM_FIXED, maxb))) {
        LocalFree(o);
        return NULL;
    }
    for (i = 0; i < pm->nRow; i++) {
        MROW *r = &pm->Row[i];
        LONG fx = -1, lx = -1, s, e, X, left, right;
        ULONG a, nb, extra;

        Unrle(r->Rle, buf);
        if (depth == 1) {
            for (a = 0; a < r->Bytes * 8; a++)
                if (buf[a >> 3] & (0x80 >> (a & 7))) {
                    if (fx < 0) fx = r->L + (LONG)a;
                    lx = r->L + (LONG)a;
                }
            if (fx < 0)
                continue;
            s = A + (((fx - A) >> 3) << 3);
            e = A + ((((lx - A) >> 3) + 1) << 3);
            nb = (ULONG)((e - s) / 8);
        } else {
            for (a = 0; a < r->Bytes; a++)
                if (buf[a]) {
                    if (fx < 0) fx = r->L + (LONG)a;
                    lx = r->L + (LONG)a;
                }
            if (fx < 0)
                continue;
            s = fx;
            e = lx + 1;
            nb = (ULONG)(e - s);
        }
        extra = (8 - (nb + 2 * (ULONG)padb) % 8) % 8;
        if (!(o[n].D = (BYTE *)LocalAlloc(LPTR, nb + extra)))
            break;
        if (depth == 1) {
            for (X = fx; X <= lx; X++) {
                LONG b = X - r->L;
                if (buf[b >> 3] & (0x80 >> (b & 7)))
                    o[n].D[(X - s) >> 3] |= (BYTE)(0x80 >> ((X - s) & 7));
            }
        } else {
            CopyMemory(o[n].D, buf + (s - r->L), nb);
        }
        o[n].Y = r->Y;
        o[n].Left = s;
        o[n].N = nb + extra;
        left = s - padpx;
        right = left + (LONG)((o[n].N + 2 * (ULONG)padb) * 8 / depth);
        if (!n)
            head = left;
        o[n].Dir = (labs(head - left) <= labs(head - right)) ? 1 : -1;
        head = (o[n].Dir > 0) ? right : left;
        n++;
    }
    LocalFree(buf);
    *pn = n;
    *headx = head;
    return o;
}

static void EncodePage(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);
    MERC_MACHINE m;
    MERC_JOB j;
    MERC_WRITER w;
    LONG dx = 0, dy = 0, padpx, padb, minx, maxx, miny, maxy, headx = 0;
    ULONG i, k, nOut = 0;
    int depth = (pm->S.Mode == MERC_MODE_BW) ? 1 : 8, best = 0;
    OROW *out = NULL;

    if (!pm->nRow && !pm->nVec)
        return;                                         /* nothing to burn: send nothing */

    merc_default_machine(&m);
    ZeroMemory(&j, sizeof(j));
    StringCchCopyA(j.Name, sizeof(j.Name), pm->DocName);
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        j.Pens[i].Speed = pm->S.Pen[i].Speed;
        j.Pens[i].Power = pm->S.Pen[i].Power;
        if (pm->PenHits[i] > pm->PenHits[best])
            best = (int)i;
    }
    j.Ppi = pm->S.Ppi;
    j.Dpi = pm->S.Dpi;
    j.Home = (pm->S.Position == MERC_POS_HOME);
    j.Depth = depth;
    j.RasterPen = best + 1;
    j.UseRunway = pm->S.UseRunway;
    j.ScaleY = pm->S.Rotary ? merc_rotary_scale(pm->S.RotaryDia, j.Dpi) : 0;
    j.ParkX = (int)(((LONGLONG)pm->S.ParkX * pm->S.Dpi + 1270) / 2540);
    j.ParkY = (int)(((LONGLONG)pm->S.ParkY * pm->S.Dpi + 1270) / 2540);
    padb = pm->S.UseRunway ? merc_runway_bytes(&m, j.Pens[0].Speed, j.Dpi, depth) : 0;
    padpx = padb * 8 / depth;

    if (depth == 1 && pm->S.Diffusion && !ErrDiffusePage(pm))
        PLOTERR(("Mercury: out of memory for error diffusion"));
    if (depth == 8 && pm->S.Mode == MERC_MODE_STAMP)
        StampShoulder(pm);
    if (pm->nRow && !(out = BuildRows(pm, depth, padb, &nOut, &headx)))
        PLOTERR(("Mercury: out of memory for the rows"));
    if (!nOut && !pm->nVec)
        return;                                         /* nothing burns after all */

    /* mirror vectors the same way as rows: x -> PageW - 1 - x */
    if (pm->S.Mirror)
        for (i = 0; i < pm->nVec; i++)
            for (k = 0; k < pm->Vec[i].N; k++)
                pm->Vec[i].XY[2 * k] = pm->PageW - 1 - pm->Vec[i].XY[2 * k];
    for (i = k = 0; i < pm->nVec; i++)                  /* drop empty paths (the sorts index N - 1) */
        if (pm->Vec[i].N)
            pm->Vec[k++] = pm->Vec[i];
        else if (pm->Vec[i].XY)
            LocalFree(pm->Vec[i].XY);
    pm->nVec = k;
    if (pm->nVec > 1) {
        if (pm->S.VectorMode == MERC_VEC_VECTOR)
            SortInsideFirst(pm->Vec, pm->nVec);
        else if (pm->S.VectorMode == MERC_VEC_OPTIMIZED) {
            /* start where the raster block leaves the head (page dots; page origin if no raster) */
            int hx = 0, hy = 0;
            if (nOut) {
                hx = (int)headx;
                hy = (int)out[nOut - 1].Y;
            }
            SortNearest(pm->Vec, pm->nVec, hx, hy);
        } else
            qsort(pm->Vec, pm->nVec, sizeof(MVEC), CmpVecPen);
    }

    /* Home: GL358 adds LEN_MAX mm + OFFSET um to every X (0x40cb31 / 0x40cb8d, used at 0x4110ea),
       each converted to dots and truncated: 472 + 19 = 491 at 500 DPI (position.pdf). With the
       rotary fixture, its Offset replaces OFFSET but LEN_MAX stays (CorelDRAW 3g: 472). */
    if (pm->S.Position == MERC_POS_HOME)
        dx = (LONG)((LONGLONG)pm->S.LenMax * pm->S.Dpi * 10 / 254) +
             (LONG)((LONGLONG)(pm->S.Rotary ? pm->S.RotaryOff : pm->S.MachOff) * pm->S.Dpi / 25400);

    if (pm->S.Position == MERC_POS_CENTER) {
        minx = miny = 0x7fffffff;
        maxx = maxy = -0x7fffffff;
        for (i = 0; i < pm->nRow; i++) {
            if (pm->Row[i].L < minx) minx = pm->Row[i].L;
            if (pm->Row[i].L + pm->Row[i].Px > maxx) maxx = pm->Row[i].L + pm->Row[i].Px;
            if (pm->Row[i].Y < miny) miny = pm->Row[i].Y;
            if (pm->Row[i].Y + 1 > maxy) maxy = pm->Row[i].Y + 1;
        }
        for (i = 0; i < pm->nVec; i++)
            for (k = 0; k < pm->Vec[i].N; k++) {
                LONG x = pm->Vec[i].XY[2 * k], y = pm->Vec[i].XY[2 * k + 1];
                if (x < minx) minx = x;
                if (x > maxx) maxx = x;
                if (y < miny) miny = y;
                if (y > maxy) maxy = y;
            }
        dx = -((minx + maxx) / 2);
        dy = -((miny + maxy) / 2);
    }

    if (nOut) {
        j.StartX = out[0].Left + dx - padpx - 1;        /* PR1,0 then lands on the first row */
        j.StartY = out[0].Y + dy;
    } else {
        j.StartX = pm->Vec[0].XY[0] + dx - 1;
        j.StartY = pm->Vec[0].XY[1] + dy;
        j.VectorPen0 = pm->Vec[0].Pen;
    }

    merc_init(&w, &m, &j, SinkOut, pPDev);
    merc_begin(&w, nOut > 0);
    for (i = 0; i < nOut && w.Ok; i++)
        merc_row(&w, out[i].Y + dy, out[i].Left + dx - padpx, out[i].Dir, out[i].D, out[i].N);
    merc_end_raster(&w);
    for (i = 0; i < pm->nVec && w.Ok; i++) {
        MVEC *v = &pm->Vec[i];
        for (k = 0; k < v->N; k++) {
            v->XY[2 * k] += dx;
            v->XY[2 * k + 1] += dy;
        }
        merc_path(&w, v->Pen, v->XY, v->N);
    }
    merc_finish(&w);
    MercTrace("EncodePage: %lu rows, %lu vectors, ok %d, buffered %ld", pm->nRow, pm->nVec, w.Ok, (LONG)pPDev->cbBufferBytes);
    merc_free(&w);
    for (i = 0; i < nOut; i++)
        LocalFree(out[i].D);
    if (out)
        LocalFree(out);
    if (!w.Ok)
        PLOTERR(("Mercury: writing the job failed"));
}

/* ------------------------------------------------------------------ page/band entry points */

BOOL MercStartPage(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);

    MercTrace("MercStartPage");
    FreePage(pm);
    pm->BandTop = 0;
    pm->PageDone = FALSE;
    pm->UL = pm->UT = 0x7fffffff;
    pm->UR = pm->UB = -0x7fffffff;
    return TRUE;
}

BOOL MercStartBanding(PPDEV pPDev, POINTL *pptl)
{
    PMERCPDEV pm = MERC(pPDev);

    pm->BandTop = 0;
    pm->nObj = 0;
    EraseBand(pm);
    pptl->x = 0;
    pptl->y = 0;
    return TRUE;
}

BOOL MercNextBand(PPDEV pPDev, POINTL *pptl)
{
    PMERCPDEV pm = MERC(pPDev);

    ProcessBand(pm);
    pm->nObj = 0;
    pm->BandTop += pm->BandH;
    MercTrace("MercNextBand: top %ld, rows so far %lu, vectors %lu", pm->BandTop, pm->nRow, pm->nVec);
    if (pm->BandTop >= pm->PageH) {
        EncodePage(pPDev);
        FreePage(pm);
        /* Flush here: GDI doesn't reliably call DrvSendPage for a banded surface, and the
           output buffer is discarded with the PDEV. */
        {
            LONG n = (LONG)pPDev->cbBufferBytes;
            BOOL ok = FlushOutBuffer(pPDev);
            MercTrace("MercNextBand: page done, flushed %ld bytes, ok %d, err %lu", n, ok, ok ? 0 : GetLastError());
        }
        pm->PageDone = TRUE;
        pptl->x = -1;
        pptl->y = -1;
        return TRUE;
    }
    EraseBand(pm);
    pptl->x = 0;
    pptl->y = pm->BandTop;
    return TRUE;
}

BOOL MercSendPage(PPDEV pPDev)
{
    LONG n = (LONG)pPDev->cbBufferBytes;
    BOOL ok = FlushOutBuffer(pPDev);

    MercTrace("MercSendPage: flushed %ld bytes, ok %d, err %lu", n, ok, ok ? 0 : GetLastError());
    return ok;
}

/* ------------------------------------------------------------------ DDI banding hooks */

BOOL WINAPI DrvStartBanding(SURFOBJ *pso, POINTL *pptl)
{
    PPDEV pPDev = MercPdev(pso);

    return pPDev ? MercStartBanding(pPDev, pptl) : FALSE;
}

BOOL WINAPI DrvNextBand(SURFOBJ *pso, POINTL *pptl)
{
    PPDEV pPDev = MercPdev(pso);

    return pPDev ? MercNextBand(pPDev, pptl) : FALSE;
}
