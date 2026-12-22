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

#define BAND_BYTES      (16L * 1024 * 1024)

/* All Raster hairlines are drawn in R = 1, G = 0, B = pen index: near black, so the modes that don't
   split pens burn them solid too, and the pen comes back out of the pixel. */
#define HAIR_COLOR(pen) ((ULONG)(0x010000 | (pen)))
#define IS_HAIR(p)      ((p)[2] == 1 && (p)[1] == 0 && (p)[0] < MERC_PEN_COUNT)   /* p: B, G, R */


typedef struct _MOBJ {
    LONG    l, t, r, b;     /* page dots, r/b exclusive */
    ULONG   Pens;           /* bit n: the object has dots for pen n + 1 (one-pass-per-pen modes) */
} MOBJ;

/* A GL358 cluster: a pen's raster objects that burn as one block (0x40a591 IsAddNewCluster). */
typedef struct _MPASS {
    int     Pen;            /* 1..16; 0 = the one raster pen of a single-pass mode */
    BOOL    Rest;           /* the pen's dots that lie in none of its clusters */
    LONG    l, t, r, b;     /* page dots after mirroring, r/b exclusive */
} MPASS;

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
    int     Pen;            /* pen 1..16 that burns this row (one pass per pen); 0 = the raster pen */
} MROW;

typedef struct _MERCPDEV {
    MSET    S;
    char    DocName[128];
    HBITMAP hbm;
    LONG    PageW, PageH, BandH, BandTop, Stride;
    MOBJ   *Obj;  ULONG nObj, cObj;
    MOBJ   *PObj; ULONG nPObj, cPObj;   /* the page's objects that have dots, with their pens */
    ULONG  *Act;  ULONG cAct;           /* objects on the current row */
    BYTE   *Line2;                      /* one pen's dots of the row */
    MVEC   *Vec;  ULONG nVec, cVec;
    MROW   *Row;  ULONG nRow, cRow;
    ULONG   PenHits[MERC_PEN_COUNT];
    BYTE   *Line;           /* row scratch */
    ULONG   LineSize;
    BYTE   *PenLine;        /* one-pass-per-pen modes: pen + 1 of each dot in the row (0 = none) */
    ULONG   PenLineSize;
    int     RowPen;         /* pen StoreRow() tags new rows with */
    signed char *Ed;        /* error-diffusion rows (3 x EdW), GL358's signed-byte error buffer */
    LONG    EdW;            /* error-diffusion row width (the drawn area's) */
    LONG    UL, UT, UR, UB; /* the page's drawn area (union of the raster objects), r/b exclusive */
    BOOL    PageDone;
} MERCPDEV, *PMERCPDEV;

#define MERC(pPDev) ((PMERCPDEV)(pPDev)->pMerc)

extern HINSTANCE ghInstance;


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

/* Enhance (Raster Setting), from GL358's code: sub_40db3c gives a fine level
   L = (D[n] * darkness + 127) / 256 + the contrast shift, clamped to 0..min(D[n], 255), and
   NeedFillPattern (0x40ddb8, second branch) turns it into a screen level with an m x m Bayer screen
   between levels: level = L / m^2, plus 1 where the Bayer cell for L mod m^2 is set (always once
   L >= n^2 m^2). Checked dot for dot on six bars of GL358's greystep print with Enhance on. */
static BOOL EnhanceBurn(int n, int pattern, int dark, int contrast, LONG x, LONG y)
{
    static const int D[9] = { 0, 0, 256, 225, 256, 225, 144, 196, 256 };
    static const int M[9] = { 0, 0, 8, 5, 4, 3, 2, 2, 2 };
    int m = M[n], mx = D[n] > 255 ? 255 : D[n], L, lvl;

    L = (D[n] * dark + 127) / 256 + ((contrast >= 0) ? (-8 - contrast) / 16 : (contrast + 8) / -16);
    L = L < 0 ? 0 : (L > mx ? mx : L);
    if (L <= 0)
        lvl = 0;
    else {
        BOOL e = (BOOL)((Gl358Screen[m - 2][1][L % (m * m)] >> ((y % m) * m + x % m)) & 1);
        lvl = L / (m * m) + ((e || L >= n * n * m * m) ? 1 : 0);
    }
    if (lvl > n * n)
        lvl = n * n;
    return DitherBurn(n, pattern, lvl, x, y);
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
    int i;

    MercTrace("MercCreate: DeviceName='%.31s' merc=%d", pPDev && pPDev->pPlotGPC ? (const char *)pPDev->pPlotGPC->DeviceName : "?",
              MercIsMercury(pPDev));
    if (!MercIsMercury(pPDev))
        return TRUE;
    if (!(pm = (PMERCPDEV)LocalAlloc(LPTR, sizeof(MERCPDEV))))
        return FALSE;
    MercLoadSettings(&pm->S, ghInstance);
    if (pPDev->PlotDM.merc.Magic == MERCDM_MAGIC && pPDev->PlotDM.merc.Size == sizeof(MSET)) {
        pm->S = pPDev->PlotDM.merc.S;                   /* saved in Printing Preferences / the job */
        MercClampSettings(&pm->S);
    }
    MercTrace("MercCreate: settings from %s", pPDev->PlotDM.merc.Magic == MERCDM_MAGIC ? "devmode" : "MERCURY.INI");
    for (i = 0; i < MERC_PEN_COUNT; i++)
        if (pm->S.Pen[i].Power == 0) {
            /* Safety: the Mercury fires at what looks like full power when a pen is sent at 0 %
               (GL358 sends 0 as is). Here Power=0 means the pen is off: nothing is sent with it. */
            pm->S.Pen[i].Raster = 0;
            pm->S.Pen[i].Vector = 0;
        }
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
    pm->nRow = pm->nVec = pm->nObj = pm->nPObj = 0;
    ZeroMemory(pm->PenHits, sizeof(pm->PenHits));
}

void MercDestroy(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);

    if (!pm)
        return;
    FreePage(pm);
    if (pm->Obj) LocalFree(pm->Obj);
    if (pm->PObj) LocalFree(pm->PObj);
    if (pm->Act) LocalFree(pm->Act);
    if (pm->Line2) LocalFree(pm->Line2);
    if (pm->Vec) LocalFree(pm->Vec);
    if (pm->Row) LocalFree(pm->Row);
    if (pm->Line) LocalFree(pm->Line);
    if (pm->PenLine) LocalFree(pm->PenLine);
    if (pm->Ed) LocalFree(pm->Ed);
    LocalFree(pm);
    pPDev->pMerc = NULL;
}

/* GL358 Scaling (ValidatePlotInfo 0x40c5f7): Windows is told ScalRes = ((1000 + n) x dpi + 500) / 1000
   in each direction, so programs draw the design n/1000 bigger, while the job still says dpi
   ("scaling +10-10" capture: 505 x 495 at 500 DPI). Without Mercury settings: the plain resolution. */
void MercScaledRes(PPDEV pPDev, LONG *prx, LONG *pry)
{
    PMERCPDEV pm = MERC(pPDev);

    *prx = *pry = pPDev->lCurResolution;
    if (pm) {
        *prx = MercScaledDpi(pPDev->lCurResolution, pm->S.ScaleX);
        *pry = MercScaledDpi(pPDev->lCurResolution, pm->S.ScaleY);
    }
}

LONG MercDpi(PPDEV pPDev)
{
    return MERC(pPDev) ? MERC(pPDev)->S.Dpi : 0;
}

/* Rotary Fixture on: GL358's UI (0x40db62) switches the page to DEFAULT_X (440 mm, or the field width
   set on the Paper / Rotary tab) wide and
   round(diameter x 3.1416) long, so a design centred on the page is centred on the circumference.
   Do the same to the form, whatever paper the application asked for, so the application lays the
   page out on that size. Units: 0.001 mm. */
void MercRotaryForm(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);
    LONG cx, cy;

    /* GL358's job page in rotary mode is 440 mm x pi*d: with the bed instead (0.3.0.19), CorelDRAW
       stretched its 440 x 157 mm page onto the bed. (testrun caps can't show this: it doesn't tick
       GL358's Rotary box.) [Rotary] Page=0 reports the bed. */
    if (!pm || !pm->S.Rotary || !pm->S.RotaryPage)
        return;
    cx = pm->S.RotaryWidth;                             /* GL358 FIELD_X, 440 mm unless changed */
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
    pm->Obj[pm->nObj].Pens = 0;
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
    if (plineattrs && !(plineattrs->fl & LA_GEOMETRIC) && pbo && !IsWhiteBrush(pbo)) {
        /* All Raster: GL358 engraves a hairline in an exact pen colour as a solid line on that pen,
           one pass per pen (vec-allraster capture). Any other colour is rastered like a fill: in
           B/W that is grey on pen 1 (allraster-merc capture, CorelDRAW's colours from a PDF); in
           Color mode its nearest pen, solid. The marker colour carries the pen to ProcessBand. */
        BRUSHOBJ bo;
        int r, g, b;
        c = pbo->iSolidColor;
        r = (c >> 16) & 0xFF; g = (c >> 8) & 0xFF; b = c & 0xFF;
        if (c == 0xFFFFFFFF)
            pen = 0;
        else if (pm->S.Mode == MERC_MODE_COLOR)
            pen = NearestPen(pm, r, g, b);
        else {
            pen = RasterPen(pm, r, g, b);
            if (pen == 0 && (pm->S.Pen[0].R != r || pm->S.Pen[0].G != g || pm->S.Pen[0].B != b))
                pen = -1;                               /* not a pen colour: grey, as a fill */
        }
        AddPathObj(pPDev, ppo, pco, 1);
        if (pen < 0)
            return EngStrokePath(pso, ppo, pco, pxo, pbo, pptlBrushOrg, plineattrs, mix);
        ZeroMemory(&bo, sizeof(bo));
        bo.iSolidColor = HAIR_COLOR(pen);
        return EngStrokePath(pso, ppo, pco, pxo, &bo, pptlBrushOrg, plineattrs, mix);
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
    r->Pen = pm->RowPen;
    r->Clen = merc_rle(obj, n, rle);
    return TRUE;
}

/* Mirror one row of line (dots L..R-1, n bytes, sd bits a dot) if asked, and store it. */
static void FinishRow(PMERCPDEV pm, BYTE *line, LONG y, LONG L, LONG R, ULONG n, int sd)
{
    ULONG k;
    LONG x;

    if (pm->S.Mirror) {                                 /* flip the row about the page */
        if (sd == 8) {
            for (k = 0; k < n / 2; k++) {
                BYTE t = line[k]; line[k] = line[n - 1 - k]; line[n - 1 - k] = t;
            }
        } else {
            LONG w = R - L, i;
            BYTE *src = (BYTE *)LocalAlloc(LMEM_FIXED, n);
            if (src) {
                CopyMemory(src, line, n);
                ZeroMemory(line, n);
                for (i = 0; i < w; i++)
                    if (src[i >> 3] & (0x80 >> (i & 7)))
                        line[(w - 1 - i) >> 3] |= (BYTE)(0x80 >> ((w - 1 - i) & 7));
                LocalFree(src);
            }
        }
        x = L;
        L = pm->PageW - R;
        R = pm->PageW - x;
    }
    StoreRow(pm, y, L, R - L, line, n);
}

/* Give the row's objects the pens of the dots inside them: runs of one pen in pm->PenLine (w dots from
   x = L) against the nact objects in pm->Act. */
static void MarkObjects(PMERCPDEV pm, ULONG nact, LONG L, LONG w)
{
    LONG i = 0, j;
    ULONG k;

    while (i < w) {
        BYTE p = pm->PenLine[i];
        for (j = i + 1; j < w && pm->PenLine[j] == p; j++)
            ;
        if (p)
            for (k = 0; k < nact; k++) {
                MOBJ *o = &pm->Obj[pm->Act[k]];
                if (o->l < L + j && o->r > L + i)
                    o->Pens |= 1u << (p - 1);
            }
        i = j;
    }
}

/* GL358 burns each pen as its own pass (and, with Cluster, each group of a pen's objects) in B/W and
   Manual Color Fill (fill-color, vec-allraster, cluster-on10 captures). Error diffusion and Invert work on
   the page's whole drawn area, and 3D and Stamp are untested with more than one pen: one pass there. */
static BOOL SplitPens(const PMERCPDEV pm)
{
    if (pm->S.Mode == MERC_MODE_COLOR)
        return TRUE;
    return pm->S.Mode == MERC_MODE_BW && !pm->S.Diffusion && !pm->S.Invert;
}

/* Objects are tracked for clusters when pens are split, and with Cluster on in the one-pen modes too:
   GL358 burns a Stamp job's clusters one after another (stamp-cluster capture: two passes). */
static BOOL TrackObjects(const PMERCPDEV pm)
{
    return SplitPens(pm) || pm->S.Cluster;
}

static void ProcessBand(PMERCPDEV pm)
{
    SURFOBJ *pso;
    LONG rows = pm->PageH - pm->BandTop, r, x, y, L, R, Rink;
    ULONG k, n, need;
    int depth = (pm->S.Mode == MERC_MODE_BW || pm->S.Mode == MERC_MODE_COLOR) ? 1 : 8;
    BOOL color = (pm->S.Mode == MERC_MODE_COLOR);
    BOOL ed = (depth == 1 && !color && (pm->S.Diffusion || pm->S.Invert));   /* store darkness; halftoned per page */
    BOOL split = SplitPens(pm);                             /* a row per pen */
    BOOL track = TrackObjects(pm);                          /* objects' pens kept for clusters */
    ULONG pens, nact;                                       /* pens burning in the row; objects on it */
    int sd = ed ? 8 : depth;                                /* bits per stored dot */
    int pw1 = pm->S.Pen[0].Power;
    int lastc = -1, lastpen = 0;

    if (rows > pm->BandH)
        rows = pm->BandH;
    if (!pm->nObj)
        return;
    if (track && !Grow((void **)&pm->Act, &pm->cAct, pm->nObj, sizeof(ULONG)))
        return;
    if (!(pso = EngLockSurface((HSURF)pm->hbm)))
        return;
    for (r = 0; r < rows; r++) {
        y = pm->BandTop + r;
        L = 0x7fffffff;
        R = -0x7fffffff;
        nact = 0;
        for (k = 0; k < pm->nObj; k++) {
            if (pm->Obj[k].t <= y && y < pm->Obj[k].b) {
                if (pm->Obj[k].l < L) L = pm->Obj[k].l;
                if (pm->Obj[k].r > R) R = pm->Obj[k].r;
                if (track)
                    pm->Act[nact++] = k;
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
            if (pm->Line2) LocalFree(pm->Line2);
            pm->LineSize = 0;
            pm->Line = (BYTE *)LocalAlloc(LMEM_FIXED, need);
            pm->Line2 = (BYTE *)LocalAlloc(LMEM_FIXED, need);
            if (!pm->Line || !pm->Line2)
                break;
            pm->LineSize = need;
        }
        ZeroMemory(pm->Line, n);
        if (track && (ULONG)(R - L) > pm->PenLineSize) {
            if (pm->PenLine) LocalFree(pm->PenLine);
            pm->PenLineSize = 0;
            if (!(pm->PenLine = (BYTE *)LocalAlloc(LMEM_FIXED, (SIZE_T)(R - L))))
                break;
            pm->PenLineSize = (ULONG)(R - L);
        }
        if (track)
            ZeroMemory(pm->PenLine, (SIZE_T)(R - L));
        pens = 0;
        {
            const BYTE *px = (const BYTE *)pso->pvScan0 + (LONG_PTR)r * pso->lDelta;
            for (x = L; x < Rink; x++) {
                const BYTE *p = px + 3 * x;                 /* B, G, R */
                int c = p[0] | p[1] << 8 | p[2] << 16, pen, lum, lvl;
                ULONG i = (ULONG)(x - L);

                if (c == 0xFFFFFF)
                    continue;                               /* darkness 0 (still carries error on) */
                if (split && IS_HAIR(p)) {                  /* All Raster hairline: solid, its own pen */
                    pen = p[0];
                    if (!pm->S.Pen[pen].Raster)
                        continue;
                    pm->PenLine[i] = (BYTE)(pen + 1);
                    pm->Line[i >> 3] |= (BYTE)(0x80 >> (i & 7));
                    pens |= 1u << pen;
                    pm->PenHits[pen]++;
                    continue;
                }
                if (c != lastc) {
                    lastc = c;
                    lastpen = color ? NearestPen(pm, p[2], p[1], p[0]) : RasterPen(pm, p[2], p[1], p[0]);
                }
                pen = lastpen;
                if (!pm->S.Pen[pen].Raster)
                    continue;
                if (split)
                    pm->PenLine[i] = (BYTE)(pen + 1);
                if (color) {
                    /* GL358 (0x405cf6, 0x405ff3, 0x405cb8): a fill goes to the pen whose colour is
                       nearest and burns solid; each pen gets its own pass. */
                    pm->Line[i >> 3] |= (BYTE)(0x80 >> (i & 7));
                    pens |= 1u << pen;
                    pm->PenHits[pen]++;
                    continue;
                }
                /* GL358's colour -> grey weights (fitted to its Win7 grey-step print: these
                   reproduce all 25 squares; 31/60/9 and 32/59/9 would too) */
                lum = (p[2] * 31 + p[1] * 59 + p[0] * 10 + 50) / 100;   /* rounded: 1a's blue */
                if (ed && pm->S.Invert) {
                    pm->Line[i] = (BYTE)(255 - lum);        /* raw darkness: inverted in HalftonePage */
                    pm->PenHits[pen]++;
                } else if (ed) {
                    int dv = 255 - lum - pm->S.Contrast;
                    pm->Line[i] = (BYTE)(dv < 0 ? 0 : (dv > 255 ? 255 : dv));
                    pm->PenHits[pen]++;
                } else if (depth == 1) {
                    BOOL burn = !pm->S.Dither ? lum < pm->S.Threshold
                        : pm->S.Enhance ? EnhanceBurn(pm->S.Matrix, pm->S.Pattern, 255 - lum, pm->S.Contrast, x, y)
                        : DitherBurn(pm->S.Matrix, pm->S.Pattern,
                                     DitherLevel(pm->S.Matrix, 255 - lum, pm->S.Contrast), x, y);
                    if (burn) {
                        pm->Line[i >> 3] |= (BYTE)(0x80 >> (i & 7));
                        pens |= 1u << pen;
                        pm->PenHits[pen]++;
                    }
                } else if (pm->S.Mode == MERC_MODE_STAMP) {
                    /* full level here; the shoulder ramp is applied to the whole page in StampShoulder */
                    lvl = (199 * pw1 + 50) / 100;
                    pm->Line[i] = (BYTE)(lvl ? lvl : 1);
                    pm->PenHits[pen]++;
                } else {
                    /* GL358's 200 levels (0..199): the nearest to the darkness, then x power. Dec 21
                       3d-gl358 (20 bars, power 50): all 20 levels; floor(d x 200 / 255) was 1 off on 5. */
                    lvl = ((255 - lum) * 199 + 127) / 255;
                    lvl = lvl * pw1 / 100;
                    if (lvl) {
                        pm->Line[i] = (BYTE)lvl;
                        pm->PenHits[pen]++;
                    }
                }
            }
        }
        if (!split) {
            if (track) {                                    /* one pen: every stored dot is "pen 1" */
                for (k = 0; k < (ULONG)(R - L); k++)
                    if (sd == 1 ? (pm->Line[k >> 3] & (0x80 >> (k & 7))) : pm->Line[k])
                        pm->PenLine[k] = 1;
                MarkObjects(pm, nact, L, R - L);
            }
            pm->RowPen = 0;
            FinishRow(pm, pm->Line, y, L, R, n, sd);
        } else {
            int pn;
            MarkObjects(pm, nact, L, R - L);
            for (pn = 0; pn < MERC_PEN_COUNT; pn++) {
                if (!(pens & (1u << pn)))
                    continue;
                ZeroMemory(pm->Line2, n);
                for (k = 0; k < (ULONG)(R - L); k++)
                    if (pm->PenLine[k] == pn + 1 && (pm->Line[k >> 3] & (0x80 >> (k & 7))))
                        pm->Line2[k >> 3] |= (BYTE)(0x80 >> (k & 7));
                pm->RowPen = pn + 1;
                FinishRow(pm, pm->Line2, y, L, R, n, sd);
            }
            pm->RowPen = 0;
        }
    }
    EngUnlockSurface(pso);
    if (track)                                          /* keep the band's objects for the clusters */
        for (k = 0; k < pm->nObj; k++)
            if (pm->Obj[k].Pens && Grow((void **)&pm->PObj, &pm->cPObj, pm->nPObj + 1, sizeof(MOBJ)))
                pm->PObj[pm->nPObj++] = pm->Obj[k];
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
   (Floyd) print of greystep. Invert (any halftone) uses the same pass: the area's blank dots burn.
   With Cluster on, GL358 inverts inside each cluster's box instead (Dec 21 358-cluster-invert: the gap
   between two clustered squares burns, lone squares and the space between clusters stay blank). */
static MPASS *MakePasses(PMERCPDEV pm, ULONG *pnp);

static BOOL InCluster(const MPASS *ps, ULONG np, LONG x, LONG y)
{
    ULONG k;
    for (k = 0; k < np; k++)
        if (!ps[k].Rest && x >= ps[k].l && x < ps[k].r && y >= ps[k].t && y < ps[k].b)
            return TRUE;
    return FALSE;
}

static BOOL ErrDiffusePage(PMERCPDEV pm)
{
    LONG Ul = pm->UL, Ur = pm->UR, W, y, x;
    ULONG i = 0, nOld = pm->nRow, nb, maxb = 0;
    MROW *old = pm->Row;
    BYTE *dark = NULL, *bits = NULL, *tmp = NULL;
    int K = (pm->S.Diffusion == 1) ? 2 : 3;
    BOOL ok = FALSE;
    MPASS *cl = NULL;                                   /* Invert + Cluster: the cluster boxes */
    ULONG ncl = 0;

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
    if (pm->S.Invert && pm->S.Cluster && !(cl = MakePasses(pm, &ncl)))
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
        for (x = 0; x < W; x++) {
            BOOL burn;
            int v = dark[x];

            if (!pm->S.Invert)
                burn = ErrDiffuse(pm, x, y, v);
            else if (!v)                                /* Invert: blank (and white) dots burn */
                burn = !cl || InCluster(cl, ncl, Ul + x, y);
            /* GL358 inverts the grey (darkness 255 - v), then halftones as usual: the 8x8 levels
               of the Dec 20 invert print (21 greys) and the Dec 21 358-cluster-invert strip (20 bars)
               are level(255 - v), mostly one below n^2 - level(v). Error diffusion and Enhance
               follow the same order (code only). */
            else if (pm->S.Diffusion) {
                int dv = 255 - v - pm->S.Contrast;
                dv = dv < 0 ? 0 : dv > 255 ? 255 : dv;
                burn = ErrDiffuse(pm, x, y, dv);
            } else if (pm->S.Dither && pm->S.Enhance)
                burn = EnhanceBurn(pm->S.Matrix, pm->S.Pattern, 255 - v, pm->S.Contrast, Ul + x, y);
            else if (pm->S.Dither)
                burn = DitherBurn(pm->S.Matrix, pm->S.Pattern,
                                  DitherLevel(pm->S.Matrix, 255 - v, pm->S.Contrast), Ul + x, y);
            else
                burn = 255 - v >= pm->S.Threshold;
            if (burn)
                bits[x >> 3] |= (BYTE)(0x80 >> (x & 7));
        }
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
    if (cl) LocalFree(cl);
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
    int     Pen;            /* pen of this row's pass; 0 = the raster pen */
    BYTE   *D;
} OROW;

/* Two boxes are near when, each grown by mx, my dots, they overlap (GL358 0x40a3da). */
static BOOL Near(const MPASS *a, const MOBJ *o, LONG mx, LONG my)
{
    return a->l - mx < o->r + mx && o->l - mx < a->r + mx && a->t - my < o->b + my && o->t - my < a->b + my;
}

/* GL358's clusters (IsAddNewCluster, 0x40a591): each object with dots for a pen joins the first cluster
   of that pen it is near, which then takes in any other cluster it now comes near; otherwise it starts
   a new one. The margin is half the Cluster distance in dots (0x40ca2b), so objects closer than the
   distance join. Cluster off: one cluster per pen. Returned in burn order: pens 1..16 (0x40b492), each
   pen's clusters in the order they were started, then the pen's dots outside them (Rest). */
static MPASS *MakePasses(PMERCPDEV pm, ULONG *pnp)
{
    MPASS *c = NULL, *ps = NULL;
    ULONG nc = 0, cc = 0, np = 0, k, q, d;
    /* the margin in dots at the resolution the page was drawn at (0x40ca2b / 0x40ca59: ScalRes) */
    LONG m = pm->S.Cluster ? (LONG)((LONGLONG)(pm->S.ClusterDist / 2) * MercScaledDpi(pm->S.Dpi, pm->S.ScaleX) / 25400) : 0x10000000;
    LONG my = pm->S.Cluster ? (LONG)((LONGLONG)(pm->S.ClusterDist / 2) * MercScaledDpi(pm->S.Dpi, pm->S.ScaleY) / 25400) : 0x10000000;
    int pen;

    *pnp = 0;
    if (!TrackObjects(pm)) {                            /* one pass, the grid at the drawn area's left */
        if (!(ps = (MPASS *)LocalAlloc(LPTR, sizeof(MPASS))))
            return NULL;
        ps->l = pm->S.Mirror ? pm->PageW - pm->UR : pm->UL;
        ps->t = -0x7fffffff;
        ps->r = ps->b = 0x7fffffff;
        *pnp = 1;
        return ps;
    }
    for (k = 0; k < pm->nPObj; k++) {
        MOBJ *o = &pm->PObj[k];
        for (pen = 0; pen < MERC_PEN_COUNT; pen++) {
            if (!(o->Pens & (1u << pen)))
                continue;
            for (q = 0; q < nc && !(c[q].Pen == pen + 1 && Near(&c[q], o, m, my)); q++)
                ;
            if (q == nc) {
                if (!Grow((void **)&c, &cc, nc + 1, sizeof(MPASS)))
                    goto out;
                c[nc].Pen = pen + 1;
                c[nc].Rest = FALSE;
                c[nc].l = o->l; c[nc].t = o->t; c[nc].r = o->r; c[nc].b = o->b;
                nc++;
                continue;
            }
            if (o->l < c[q].l) c[q].l = o->l;
            if (o->t < c[q].t) c[q].t = o->t;
            if (o->r > c[q].r) c[q].r = o->r;
            if (o->b > c[q].b) c[q].b = o->b;
            for (d = 0; d < nc; d++) {                  /* the grown cluster takes in its new neighbours */
                MOBJ ob;
                if (d == q || c[d].Pen != pen + 1)
                    continue;
                ob.l = c[d].l; ob.t = c[d].t; ob.r = c[d].r; ob.b = c[d].b;
                if (!Near(&c[q], &ob, m, my))
                    continue;
                if (ob.l < c[q].l) c[q].l = ob.l;
                if (ob.t < c[q].t) c[q].t = ob.t;
                if (ob.r > c[q].r) c[q].r = ob.r;
                if (ob.b > c[q].b) c[q].b = ob.b;
                MoveMemory(&c[d], &c[d + 1], (nc - d - 1) * sizeof(MPASS));
                nc--;
                if (d < q)
                    q--;
                d = (ULONG)-1;                          /* start over: the cluster grew */
            }
        }
    }
    if (!(ps = (MPASS *)LocalAlloc(LPTR, (nc + MERC_PEN_COUNT) * sizeof(MPASS))))
        goto out;
    if (!SplitPens(pm)) {                               /* one pen: rows carry pen 0, the raster pen */
        for (q = 0; q < nc; q++) {
            ps[np] = c[q];
            ps[np].Pen = 0;
            if (pm->S.Mirror) {
                ps[np].l = pm->PageW - c[q].r;
                ps[np].r = pm->PageW - c[q].l;
            }
            np++;
        }
        ps[np].Pen = 0;
        ps[np].Rest = TRUE;
        ps[np].t = -0x7fffffff;
        ps[np].b = 0x7fffffff;
        np++;
        *pnp = np;
        goto out;
    }
    for (pen = 1; pen <= MERC_PEN_COUNT; pen++) {
        for (q = 0; q < nc; q++)
            if (c[q].Pen == pen) {
                ps[np] = c[q];
                if (pm->S.Mirror) {
                    ps[np].l = pm->PageW - c[q].r;
                    ps[np].r = pm->PageW - c[q].l;
                }
                np++;
            }
        ps[np].Pen = pen;
        ps[np].Rest = TRUE;
        ps[np].t = -0x7fffffff;
        ps[np].b = 0x7fffffff;
        np++;
    }
    *pnp = np;
    MercTrace("MakePasses: %lu objects, %lu clusters, margin %ld", pm->nPObj, nc, m);
out:
    if (c)
        LocalFree(c);
    return ps;
}

/* Rest pass: the x ranges of the pen's clusters on row y, as pairs in iv. */
static ULONG Covered(const MPASS *ps, ULONG np, int pen, LONG y, LONG *iv)
{
    ULONG k, n = 0;

    for (k = 0; k < np; k++)
        if (ps[k].Pen == pen && !ps[k].Rest && y >= ps[k].t && y < ps[k].b) {
            iv[2 * n] = ps[k].l;
            iv[2 * n + 1] = ps[k].r;
            n++;
        }
    return n;
}

static BOOL InPass(const MPASS *p, const LONG *iv, ULONG niv, LONG x)
{
    ULONG k;

    if (!p->Rest)
        return x >= p->l && x < p->r;
    for (k = 0; k < niv; k++)
        if (x >= iv[2 * k] && x < iv[2 * k + 1])
            return FALSE;
    return TRUE;
}

/* GL358 keeps only the bytes from the first to the last one with a dot in them, on a byte grid that
   starts at the pass's left edge (1-bit: 8 dots a byte; 8-bit: one dot), adds a runway each side and pads
   the right end until the whole row is a multiple of 8 bytes. Each row then starts at the end nearer
   the head (ties: left to right), so the first row always runs left to right. Checked on every row of
   every GL358 capture we have. Passes (MakePasses) one after another, each top to bottom (Bottom Up:
   bottom first); the head rule carries on across passes (fill-color, cluster-on10 captures). GL358
   draws each pass as its own page, so its grid starts at that pass's own left edge. */
static OROW *BuildRows(PMERCPDEV pm, int depth, LONG padb, ULONG *pn, LONG *headx)
{
    LONG head = 0, padpx = padb * 8 / depth, *iv = NULL;
    ULONG i, k, n = 0, cap = 0, maxb = 0, np = 0, q, niv;
    MPASS *ps = NULL;
    OROW *o = NULL;
    BYTE *buf = NULL;
    int phase;

    *pn = 0;
    *headx = 0;
    if (!pm->nRow)
        return NULL;
    for (i = 0; i < pm->nRow; i++)
        if (pm->Row[i].Bytes > maxb)
            maxb = pm->Row[i].Bytes;
    if (!(buf = (BYTE *)LocalAlloc(LMEM_FIXED, maxb)) || !(ps = MakePasses(pm, &np)) ||
        !(iv = (LONG *)LocalAlloc(LMEM_FIXED, (2 * np + 2) * sizeof(LONG))))
        goto fail;
    for (q = 0; q < np; q++) {
        MPASS *p = &ps[q];
        LONG A = p->l;

        for (phase = p->Rest ? 0 : 1; phase < 2; phase++) {   /* Rest: phase 0 finds its left edge */
            LONG minx = 0x7fffffff;
            for (k = 0; k < pm->nRow; k++) {
                MROW *r = &pm->Row[pm->S.BottomUp ? pm->nRow - 1 - k : k];
                LONG fx = -1, lx = -1, s, e, X, left, right;
                ULONG a, nb, extra;

                if (r->Pen != p->Pen || r->Y < p->t || r->Y >= p->b)
                    continue;
                niv = p->Rest ? Covered(ps, np, p->Pen, r->Y, iv) : 0;
                Unrle(r->Rle, buf);
                if (depth == 1) {
                    for (a = 0; a < r->Bytes * 8; a++)
                        if ((buf[a >> 3] & (0x80 >> (a & 7))) && InPass(p, iv, niv, r->L + (LONG)a)) {
                            if (fx < 0) fx = r->L + (LONG)a;
                            lx = r->L + (LONG)a;
                        }
                } else {
                    for (a = 0; a < r->Bytes; a++)
                        if (buf[a] && InPass(p, iv, niv, r->L + (LONG)a)) {
                            if (fx < 0) fx = r->L + (LONG)a;
                            lx = r->L + (LONG)a;
                        }
                }
                if (fx < 0)
                    continue;
                if (phase == 0) {
                    if (fx < minx) minx = fx;
                    continue;
                }
                if (depth == 1) {
                    s = A + (((fx - A) >> 3) << 3);
                    e = A + ((((lx - A) >> 3) + 1) << 3);
                    nb = (ULONG)((e - s) / 8);
                } else {
                    s = fx;
                    e = lx + 1;
                    nb = (ULONG)(e - s);
                }
                extra = (8 - (nb + 2 * (ULONG)padb) % 8) % 8;
                if (!Grow((void **)&o, &cap, n + 1, sizeof(OROW)) ||
                    !(o[n].D = (BYTE *)LocalAlloc(LPTR, nb + extra)))
                    goto fail;
                if (depth == 1) {
                    for (X = fx; X <= lx; X++) {
                        LONG b = X - r->L;
                        if ((buf[b >> 3] & (0x80 >> (b & 7))) && InPass(p, iv, niv, X))
                            o[n].D[(X - s) >> 3] |= (BYTE)(0x80 >> ((X - s) & 7));
                    }
                } else {
                    for (X = fx; X <= lx; X++)
                        if (InPass(p, iv, niv, X))
                            o[n].D[X - s] = buf[X - r->L];
                }
                o[n].Y = r->Y;
                o[n].Pen = r->Pen;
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
            if (phase == 0) {
                if (minx == 0x7fffffff)
                    break;                              /* no dots outside the clusters */
                A = minx;
            }
        }
    }
    LocalFree(iv);
    LocalFree(ps);
    LocalFree(buf);
    *pn = n;
    *headx = head;
    return o;
fail:
    for (i = 0; i < n; i++)
        LocalFree(o[i].D);
    if (o) LocalFree(o);
    if (iv) LocalFree(iv);
    if (ps) LocalFree(ps);
    if (buf) LocalFree(buf);
    return NULL;
}

static void EncodePage(PPDEV pPDev)
{
    PMERCPDEV pm = MERC(pPDev);
    MERC_MACHINE m;
    MERC_JOB j;
    MERC_WRITER w;
    LONG dx = 0, dy = 0, padpx, padb, minx, maxx, miny, maxy, headx = 0;
    ULONG i, k, nOut = 0;
    int depth = (pm->S.Mode == MERC_MODE_BW || pm->S.Mode == MERC_MODE_COLOR) ? 1 : 8, best = 0;
    OROW *out = NULL;

    if (!pm->nRow && !pm->nVec)
        return;                                         /* nothing to burn: send nothing */

    merc_default_machine(&m);
    ZeroMemory(&j, sizeof(j));
    StringCchCopyA(j.Name, sizeof(j.Name), pm->DocName);
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        j.Pens[i].Speed = pm->S.Pen[i].Speed;
        j.Pens[i].Power = pm->S.Pen[i].Power;
        j.Pens[i].NoRamp = !pm->S.Pen[i].Ramp;
        if (pm->PenHits[i] > pm->PenHits[best])
            best = (int)i;
    }
    j.Ppi = pm->S.Ppi;
    j.Dpi = pm->S.Dpi;
    j.Home = (pm->S.Position == MERC_POS_HOME || pm->S.Position == MERC_POS_NOHOME);
    j.NoPark = (pm->S.Position == MERC_POS_NOHOME);
    j.Depth = depth;
    j.RasterPen = best + 1;
    j.UseRunway = pm->S.UseRunway;
    j.ScaleY = pm->S.Rotary ? merc_rotary_scale(pm->S.RotaryDia, j.Dpi) : 0;
    j.ParkX = (int)(((LONGLONG)pm->S.ParkX * pm->S.Dpi + 1270) / 2540);
    j.ParkY = (int)(((LONGLONG)pm->S.ParkY * pm->S.Dpi + 1270) / 2540);
    padb = pm->S.UseRunway ? merc_runway_bytes(&m, j.Pens[0].Speed, j.Dpi, depth) : 0;
    padpx = padb * 8 / depth;

    if (depth == 1 && pm->S.Mode != MERC_MODE_COLOR && (pm->S.Diffusion || pm->S.Invert) && !ErrDiffusePage(pm))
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
    if (j.Home) {                                       /* at the Scaling resolution, as GL358 (scaling capture) */
        LONG rx = MercScaledDpi(pm->S.Dpi, pm->S.ScaleX);
        dx = (LONG)((LONGLONG)pm->S.LenMax * rx * 10 / 254) +
             (LONG)((LONGLONG)(pm->S.Rotary ? pm->S.RotaryOff : pm->S.MachOff) * rx / 25400);
    }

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
        if (out[0].Pen)
            j.RasterPen = out[0].Pen;                   /* the first pass's pen */
    } else {
        j.StartX = pm->Vec[0].XY[0] + dx - 1;
        j.StartY = pm->Vec[0].XY[1] + dy;
        j.VectorPen0 = pm->Vec[0].Pen;
    }

    merc_init(&w, &m, &j, SinkOut, pPDev);
    merc_begin(&w, nOut > 0);
    for (i = 0; i < nOut && w.Ok; i++) {
        if (out[i].Pen)
            merc_raster_pen(&w, out[i].Pen);
        merc_row(&w, out[i].Y + dy, out[i].Left + dx - padpx, out[i].Dir, out[i].D, out[i].N);
    }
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
