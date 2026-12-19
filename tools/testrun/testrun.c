/*
 * testrun - print the docs/TEST_PLAN.md comparison tests through GL358 and our driver, to files.
 *
 *   testrun setup "<GL358 printer>"            make "GL358 (file)": GL358's driver on the FILE: port
 *   testrun run [outdir] [codes...|star|all]   run tests (default: all, into .\testrun-out)
 *   testrun list                               show the tests
 *
 * For each test it draws the design itself (no CorelDRAW), then
 *   GL358: opens GL358's own settings dialog, you change the one setting it names and press OK,
 *          and it prints to <outdir>\<code>-gl358.prn. GL358's settings block is saved next to it
 *          (<code>-gl358.devmode) so the settings can be decoded later.
 *   ours:  rewrites mercury.ini with the test's settings and prints to <outdir>\<code>-ogl.prn.
 * mercury.ini is put back the way it was at the end (a copy is kept in <outdir>\mercury.ini.orig).
 *
 * Safety: every job is printed with an output file name, so nothing goes to a port. On top of that
 * the GL358 printer must be "GL358 (file)" or another printer whose port is FILE:/a file/NUL; a
 * printer on LPT, USB or a network port is refused. The real GCC printer is only read (by "setup",
 * to find its driver name), never printed to.
 *
 * Needs administrator rights (to write mercury.ini in the driver folder); the exe asks for them.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <winspool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#define OGL_DRIVER  L"Open-GCCLaser GCC Mercury LaserPro I"
#define OGL_PRINTER L"Open-GCCLaser Mercury (file)"
#define GL_PRINTER  L"GL358 (file)"

typedef enum { D_GREY, D_VECTEST, D_GRAD3D, D_STAMP, D_ROTARY50, D_WIDTHS } DESIGN;
typedef enum { P_BED, P_ROTARY50 } PAGE;
enum { BOTH = 0, OGL_ONLY = 1, GL_ONLY = 2, ASK_CONTRAST = 4, STAR = 8 };

typedef struct { const wchar_t *sec, *key, *val; } SET;
typedef struct {
    const wchar_t *code, *name;
    DESIGN design;
    PAGE page;
    int flags;
    const wchar_t *gl358;        /* what to change in GL358's dialog */
    SET set[3];                  /* mercury.ini changes */
} TEST;

static const TEST Tests[] = {
    { L"0a", L"grey regression", D_GREY, P_BED, OGL_ONLY, NULL, {{0}} },
    { L"1a", L"floyd", D_GREY, P_BED, STAR, L"Halftone: Error Diffusion, type Floyd",
      {{L"Job", L"Halftone", L"ERRDIF"}} },
    { L"1b", L"stucki", D_GREY, P_BED, 0, L"Halftone: Error Diffusion, type Stucki",
      {{L"Job", L"Halftone", L"ERRDIF"}, {L"Job", L"Diffusion", L"STUCKI"}} },
    { L"1c", L"jarvis", D_GREY, P_BED, 0, L"Halftone: Error Diffusion, type Jarvis",
      {{L"Job", L"Halftone", L"ERRDIF"}, {L"Job", L"Diffusion", L"JARVIS"}} },
    { L"1d", L"matrix7-dot", D_GREY, P_BED, STAR, L"Dithering Matrix 7x7, Pattern Dot",
      {{L"Job", L"Matrix", L"7"}} },
    { L"1e", L"matrix4-bayer", D_GREY, P_BED, 0, L"Dithering Matrix 4x4, Pattern Bayer",
      {{L"Job", L"Matrix", L"4"}, {L"Job", L"Pattern", L"BAYER"}} },
    { L"1f", L"matrix8-bayer", D_GREY, P_BED, 0, L"Dithering Matrix 8x8, Pattern Bayer",
      {{L"Job", L"Pattern", L"BAYER"}} },
    { L"1g", L"matrix6-corner", D_GREY, P_BED, 0, L"Dithering Matrix 6x6, Pattern Corner",
      {{L"Job", L"Matrix", L"6"}, {L"Job", L"Pattern", L"CORNER"}} },
    { L"1h", L"matrix2-dot", D_GREY, P_BED, 0, L"Dithering Matrix 2x2, Pattern Dot",
      {{L"Job", L"Matrix", L"2"}} },
    { L"1i", L"contrast+", D_GREY, P_BED, ASK_CONTRAST,
      L"Contrast slider moved to the right (note the number it shows)", {{0}} },
    { L"2a", L"vec-normal", D_VECTEST, P_BED, STAR, L"nothing (Vector Function: Normal)", {{0}} },
    { L"2b", L"vec-optimized", D_VECTEST, P_BED, STAR, L"Vector Function: Optimization Sorting",
      {{L"Job", L"VectorMode", L"OPTIMIZED"}} },
    { L"2c", L"vec-vector", D_VECTEST, P_BED, 0, L"Vector Function: Vector Sorting",
      {{L"Job", L"VectorMode", L"VECTOR"}} },
    { L"2d", L"vec-allraster", D_VECTEST, P_BED, 0, L"Vector Function: All Raster",
      {{L"Job", L"VectorMode", L"ALLRASTER"}} },
    { L"3a", L"3d", D_GRAD3D, P_BED, STAR, L"3D Mode on, and pen 1 Power 80 %",
      {{L"Job", L"Mode", L"3D"}, {L"Pen1", L"Power", L"80"}} },
    { L"3b", L"stamp03", D_STAMP, P_BED, STAR, L"Stamp Mode on, Pitch 0.3 mm",
      {{L"Job", L"Mode", L"STAMP"}} },
    { L"3c", L"stamp10", D_STAMP, P_BED, 0, L"Stamp Mode on, Pitch 1.0 mm",
      {{L"Job", L"Mode", L"STAMP"}, {L"Stamp", L"Pitch", L"1000"}} },
    { L"3d", L"mirror", D_VECTEST, P_BED, 0, L"Mirror on", {{L"Job", L"Mirror", L"1"}} },
    { L"3e", L"relative", D_VECTEST, P_BED, 0, L"Position: Relative", {{L"Job", L"Position", L"RELATIVE"}} },
    { L"3f", L"center", D_VECTEST, P_BED, 0, L"Position: Center", {{L"Job", L"Position", L"CENTER"}} },
    { L"3g", L"rotary50", D_ROTARY50, P_ROTARY50, STAR, L"Rotary Fixture on, Diameter 50 mm",
      {{L"Rotary", L"Enable", L"1"}} },
    { L"4a", L"widths", D_WIDTHS, P_BED, GL_ONLY, L"nothing (defaults)", {{0}} },
};
#define NTESTS (sizeof(Tests) / sizeof(Tests[0]))

static FILE *gLog;
static wchar_t gIni[MAX_PATH], gIniOrig[MAX_PATH];
static BOOL gIniSaved;

static void Say(const wchar_t *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfwprintf(stdout, fmt, ap);
    va_end(ap);
    if (gLog) {
        va_start(ap, fmt);
        vfwprintf(gLog, fmt, ap);
        va_end(ap);
        fflush(gLog);
    }
}

static void Line(wchar_t *buf, int n)
{
    if (!fgetws(buf, n, stdin))
        buf[0] = 0;
    buf[wcscspn(buf, L"\r\n")] = 0;
}

static void RestoreIni(void)
{
    if (gIniSaved && CopyFileW(gIniOrig, gIni, FALSE))
        Say(L"mercury.ini put back as it was.\n");
}

/* GL358 crashes the spooler when it renders a spooled (EMF) job from anything but CorelDRAW. With
   RAW_ONLY ("Enable advanced printing features" off) it renders inside this process instead, so a
   crash takes down testrun, not the spooler. Put mercury.ini back if that happens. */
static LONG WINAPI OnCrash(EXCEPTION_POINTERS *ep)
{
    Say(L"\n  CRASH 0x%08lx at %p while printing. If this was a GL358 print, GL358 crashed inside\n"
        L"  testrun (the spooler is fine).\n", ep->ExceptionRecord->ExceptionCode,
        ep->ExceptionRecord->ExceptionAddress);
    RestoreIni();
    return EXCEPTION_CONTINUE_SEARCH;
}

static BOOL WINAPI OnCtrl(DWORD ev)
{
    (void)ev;
    RestoreIni();
    return FALSE;
}

/* ------------------------------------------------------------------ printers */

static PRINTER_INFO_2W *GetInfo2(const wchar_t *name)
{
    HANDLE h;
    DWORD need = 0;
    PRINTER_INFO_2W *pi = NULL;
    if (!OpenPrinterW((LPWSTR)name, &h, NULL))
        return NULL;
    GetPrinterW(h, 2, NULL, 0, &need);
    if (need && (pi = (PRINTER_INFO_2W *)calloc(1, need)) && !GetPrinterW(h, 2, (LPBYTE)pi, need, &need)) {
        free(pi);
        pi = NULL;
    }
    ClosePrinter(h);
    return pi;
}

/* A port that can't reach a machine: FILE:, NUL, or a file path. */
static BOOL FilePort(const wchar_t *port)
{
    if (!port)
        return FALSE;
    if (!_wcsicmp(port, L"FILE:") || !_wcsicmp(port, L"PORTPROMPT:") || !_wcsicmp(port, L"NUL") || !_wcsicmp(port, L"NUL:") || !_wcsicmp(port, L"nul:"))
        return TRUE;
    return (wcslen(port) > 2 && port[1] == L':' && port[2] == L'\\');   /* C:\... */
}

/* Turn off "Enable advanced printing features" on GL358 (file) and check it stuck. */
static int EnsureRawOnly(void)
{
    PRINTER_INFO_2W *cur = GetInfo2(GL_PRINTER);
    PRINTER_DEFAULTSW pd = { NULL, NULL, PRINTER_ALL_ACCESS };
    HANDLE h;
    if (!cur) {
        Say(L"Can't read \"%s\" (%lu).\n", GL_PRINTER, GetLastError());
        return 1;
    }
    if (!(cur->Attributes & PRINTER_ATTRIBUTE_RAW_ONLY)) {
        if (!OpenPrinterW(GL_PRINTER, &h, &pd)) {
            Say(L"Can't open \"%s\" for changes (%lu). Run as administrator.\n", GL_PRINTER, GetLastError());
            return 1;
        }
        cur->Attributes |= PRINTER_ATTRIBUTE_RAW_ONLY;
        cur->pSecurityDescriptor = NULL;
        if (!SetPrinterW(h, 2, (LPBYTE)cur, 0))
            Say(L"SetPrinter failed (%lu).\n", GetLastError());
        ClosePrinter(h);
        free(cur);
        cur = GetInfo2(GL_PRINTER);
    }
    if (cur && (cur->Attributes & PRINTER_ATTRIBUTE_RAW_ONLY)) {
        Say(L"\"%s\" is ready: port %s, advanced printing features OFF (attributes 0x%lx).\n",
            GL_PRINTER, cur->pPortName, cur->Attributes);
        return 0;
    }
    Say(L"Couldn't turn off advanced printing features on \"%s\" (attributes 0x%lx).\n"
        L"Do it by hand: printer Properties > Advanced > untick \"Enable advanced printing features\".\n",
        GL_PRINTER, cur ? cur->Attributes : 0);
    return 1;
}

static int Setup(const wchar_t *real)
{
    PRINTER_INFO_2W *src = GetInfo2(real), pi;
    HANDLE h;
    if (!src) {
        Say(L"Can't find a printer called \"%s\" (%lu).\n", real, GetLastError());
        return 1;
    }
    wprintf(L"Using the driver of \"%s\": %s\n", real, src->pDriverName);
    if (!_wcsicmp(src->pDriverName, OGL_DRIVER)) {
        Say(L"That's our driver, not GL358's. Name GCC's printer instead.\n");
        return 1;
    }
    if (GetInfo2(GL_PRINTER)) {
        return EnsureRawOnly();
    }
    memset(&pi, 0, sizeof(pi));
    pi.pPrinterName = GL_PRINTER;
    pi.pPortName = L"FILE:";
    pi.pDriverName = src->pDriverName;
    pi.pPrintProcessor = src->pPrintProcessor ? src->pPrintProcessor : L"WinPrint";
    pi.pDatatype = L"RAW";
    pi.pComment = L"Open-GCCLaser test runner: GL358 printing to files only";
    pi.Attributes = PRINTER_ATTRIBUTE_LOCAL | PRINTER_ATTRIBUTE_RAW_ONLY;   /* see OnCrash */
    if (!(h = AddPrinterW(NULL, 2, (LPBYTE)&pi))) {
        Say(L"AddPrinter failed (%lu).\n", GetLastError());
        return 1;
    }
    ClosePrinter(h);
    wprintf(L"Added \"%s\" on FILE:. The real printer was not changed.\n", GL_PRINTER);
    return EnsureRawOnly();
}

/* The printer's default settings with our page size; optionally GL358's dialog on top. */
static DEVMODEW *Devmode(const wchar_t *printer, PAGE page, BOOL prompt, BOOL *cancelled)
{
    HANDLE h;
    LONG n;
    DEVMODEW *dm = NULL, *out;
    if (cancelled)
        *cancelled = FALSE;
    if (!OpenPrinterW((LPWSTR)printer, &h, NULL))
        return NULL;
    n = DocumentPropertiesW(NULL, h, (LPWSTR)printer, NULL, NULL, 0);
    if (n <= 0 || !(dm = (DEVMODEW *)calloc(1, n)) || !(out = (DEVMODEW *)calloc(1, n))) {
        ClosePrinter(h);
        free(dm);
        return NULL;
    }
    if (DocumentPropertiesW(NULL, h, (LPWSTR)printer, dm, NULL, DM_OUT_BUFFER) != IDOK)
        goto fail;
    dm->dmPaperSize = DMPAPER_USER;
    dm->dmPaperWidth = page == P_ROTARY50 ? 4400 : 6350;          /* 0.1 mm */
    dm->dmPaperLength = page == P_ROTARY50 ? 1571 : 4580;
    dm->dmOrientation = DMORIENT_PORTRAIT;
    dm->dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH | DM_ORIENTATION;
    if (DocumentPropertiesW(NULL, h, (LPWSTR)printer, out, dm, DM_IN_BUFFER | DM_OUT_BUFFER) != IDOK)
        goto fail;
    memcpy(dm, out, n);
    if (prompt) {
        LONG r = DocumentPropertiesW(GetConsoleWindow(), h, (LPWSTR)printer, out, dm,
                                     DM_IN_BUFFER | DM_IN_PROMPT | DM_OUT_BUFFER);
        if (r != IDOK) {
            if (cancelled)
                *cancelled = TRUE;
            goto fail;
        }
        memcpy(dm, out, n);
    }
    free(out);
    ClosePrinter(h);
    return dm;
fail:
    free(out);
    free(dm);
    ClosePrinter(h);
    return NULL;
}

static void SaveBlob(const wchar_t *path, const DEVMODEW *dm)
{
    FILE *f = _wfopen(path, L"wb");
    if (f) {
        fwrite(dm, 1, dm->dmSize + dm->dmDriverExtra, f);
        fclose(f);
    }
}

/* Wait until the printer has no jobs left (the spooler renders after EndDoc). */
static BOOL WaitIdle(const wchar_t *printer)
{
    HANDLE h;
    int i;
    if (!OpenPrinterW((LPWSTR)printer, &h, NULL))
        return FALSE;
    for (i = 0; i < 600; i++) {
        DWORD need = 0, count = 0;
        EnumJobsW(h, 0, 16, 1, NULL, 0, &need, &count);
        if (!need) {
            ClosePrinter(h);
            return TRUE;
        }
        Sleep(500);
    }
    ClosePrinter(h);
    return FALSE;
}

/* ------------------------------------------------------------------ designs (mm from top-left) */

static HDC gDC;
static int MM(double mm, int axis)
{
    return (int)floor(mm * GetDeviceCaps(gDC, axis ? LOGPIXELSY : LOGPIXELSX) / 25.4 + 0.5);
}
#define X(v) MM(v, 0)
#define Y(v) MM(v, 1)

static void Box(COLORREF c, double x, double y, double w, double h)
{
    HBRUSH b = CreateSolidBrush(c);
    RECT r = { X(x), Y(y), X(x + w), Y(y + h) };
    FillRect(gDC, &r, b);
    DeleteObject(b);
}

static void Hair(COLORREF c)
{
    LOGBRUSH lb = { BS_SOLID, c, 0 };
    DeleteObject(SelectObject(gDC, ExtCreatePen(PS_COSMETIC | PS_SOLID, 1, &lb, 0, NULL)));
    SelectObject(gDC, GetStockObject(NULL_BRUSH));
}

static void Solid(COLORREF c)
{
    SelectObject(gDC, GetStockObject(NULL_PEN));
    DeleteObject(SelectObject(gDC, CreateSolidBrush(c)));
}

static void Draw(DESIGN d)
{
    int i;
    switch (d) {
    case D_GREY: {
        static const COLORREF Tint[6] = {
            RGB(200, 100, 50), RGB(50, 100, 200), RGB(100, 200, 50),
            RGB(150, 150, 50), RGB(50, 150, 150), RGB(150, 50, 150),
        };
        for (i = 0; i < 9; i++) {
            int g = 255 - (int)(2.55 * (10 * (i + 1)) + 0.5);
            Box(RGB(g, g, g), 10 + 20 * i, 10, 15, 15);
        }
        for (i = 0; i < 10; i++) {
            int g = 255 - (int)(2.55 * (10 * i + 5) + 0.5);
            Box(RGB(g, g, g), 10 + 20 * i, 30, 15, 15);
        }
        for (i = 0; i < 6; i++)
            Box(Tint[i], 10 + 20 * i, 50, 15, 15);
        break;
    }
    case D_VECTEST:                       /* same as tools/gditest/vectest.svg; order matters */
        Box(RGB(0, 0, 0), 20, 20, 20, 20);
        Hair(RGB(0, 255, 0)); Rectangle(gDC, X(80), Y(40), X(100), Y(55));    /* inner, pen 3 */
        Hair(RGB(255, 0, 0)); Rectangle(gDC, X(50), Y(20), X(130), Y(75));    /* outer, pen 2 */
        Hair(RGB(0, 0, 255)); Rectangle(gDC, X(65), Y(30), X(115), Y(65));    /* middle, pen 5 */
        Hair(RGB(255, 0, 0)); Ellipse(gDC, X(150), Y(25), X(170), Y(45));     /* circle, pen 2 */
        break;
    case D_GRAD3D:                        /* 21 bars, 0 % .. 100 % black */
        for (i = 0; i <= 20; i++) {
            int v = (255 * (100 - 5 * i) + 50) / 100;
            Box(RGB(v, v, v), 20 + 5 * i, 20, 5, 20);
        }
        break;
    case D_STAMP: {
        POINT tri[3];
        Box(RGB(0, 0, 0), 20, 20, 15, 15);
        Solid(RGB(0, 0, 0));
        SetPolyFillMode(gDC, ALTERNATE);
        BeginPath(gDC);
        Ellipse(gDC, X(47), Y(20), X(63), Y(36));
        Ellipse(gDC, X(51), Y(24), X(59), Y(32));
        EndPath(gDC);
        FillPath(gDC);
        Box(RGB(0, 0, 0), 70, 20, 1, 15);
        tri[0].x = X(80); tri[0].y = Y(35);
        tri[1].x = X(100); tri[1].y = Y(35);
        tri[2].x = X(80); tri[2].y = Y(20);
        Polygon(gDC, tri, 3);
        break;
    }
    case D_ROTARY50:                      /* page 440 x 157.08, centred */
        Box(RGB(0, 0, 0), 210, 68.54, 20, 20);
        Hair(RGB(255, 0, 0)); Rectangle(gDC, X(200), Y(58.54), X(240), Y(98.54));
        break;
    case D_WIDTHS: {
        static const double W[7] = { 10.0, 10.1, 10.2, 10.5, 12.8, 13.0, 16.0 };
        for (i = 0; i < 7; i++)
            Box(RGB(0, 0, 0), 20, 20 + 10 * i, W[i], 5);
        break;
    }
    }
}

static BOOL Print(const wchar_t *printer, DEVMODEW *dm, DESIGN d, const wchar_t *path)
{
    DOCINFOW di = { sizeof(di) };
    BOOL ok;
    DeleteFileW(path);
    if (!(gDC = CreateDCW(L"WINSPOOL", printer, NULL, dm))) {
        Say(L"  CreateDC failed (%lu)\n", GetLastError());
        return FALSE;
    }
    di.lpszDocName = L"Open-GCCLaser testrun";
    di.lpszOutput = path;                 /* always to a file: the job never reaches a port */
    ok = StartDocW(gDC, &di) > 0 && StartPage(gDC) > 0;
    if (ok) {
        Draw(d);
        ok = EndPage(gDC) > 0 && EndDoc(gDC) > 0;
    }
    if (!ok)
        Say(L"  printing failed (%lu)\n", GetLastError());
    DeleteDC(gDC);
    if (ok && !WaitIdle(printer))
        Say(L"  the job is still in the queue after 5 minutes\n");
    if (ok) {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(path, GetFileExInfoStandard, &fa) && fa.nFileSizeLow) {
            Say(L"  wrote %s (%lu bytes)\n", path, fa.nFileSizeLow);
        } else {
            Say(L"  NO OUTPUT in %s\n", path);
            ok = FALSE;
        }
    }
    return ok;
}

/* ------------------------------------------------------------------ run */

static void SetIni(const SET *s, int n)
{
    int i;
    CopyFileW(gIniOrig, gIni, FALSE);
    for (i = 0; i < n && s[i].sec; i++) {
        WritePrivateProfileStringW(s[i].sec, s[i].key, s[i].val, gIni);
        Say(L"  mercury.ini: [%s] %s=%s\n", s[i].sec, s[i].key, s[i].val);
    }
    WritePrivateProfileStringW(NULL, NULL, NULL, gIni);          /* flush */
}

static BOOL Wanted(const TEST *t, int argc, wchar_t **argv, int first)
{
    int i;
    if (argc <= first)
        return TRUE;
    for (i = first; i < argc; i++) {
        if (!_wcsicmp(argv[i], L"--no-dialog") && argc == first + 1)
            return TRUE;
        if (!_wcsicmp(argv[i], L"all") || !_wcsicmp(argv[i], t->code))
            return TRUE;
        if (!_wcsicmp(argv[i], L"star") && (t->flags & STAR))
            return TRUE;
        if (wcslen(argv[i]) == 1 && argv[i][0] == t->code[0])   /* a whole section: "1" */
            return TRUE;
    }
    return FALSE;
}

static BOOL IsSelector(const wchar_t *a)
{
    int i;
    if (!_wcsicmp(a, L"all") || !_wcsicmp(a, L"star") || !_wcsicmp(a, L"--no-dialog"))
        return TRUE;
    if (wcslen(a) == 1 && a[0] >= L'0' && a[0] <= L'4')
        return TRUE;
    for (i = 0; i < (int)NTESTS; i++)
        if (!_wcsicmp(a, Tests[i].code))
            return TRUE;
    return FALSE;
}

static int FindIni(void)
{
    HANDLE h;
    DWORD need = 0;
    DRIVER_INFO_2W *di;
    wchar_t *slash;
    if (!OpenPrinterW(OGL_PRINTER, &h, NULL)) {
        Say(L"Our printer \"%s\" isn't installed (%lu).\n", OGL_PRINTER, GetLastError());
        return 0;
    }
    GetPrinterDriverW(h, NULL, 2, NULL, 0, &need);
    di = (DRIVER_INFO_2W *)calloc(1, need ? need : 1);
    if (!di || !GetPrinterDriverW(h, NULL, 2, (LPBYTE)di, need, &need)) {
        Say(L"Can't read our printer's driver (%lu).\n", GetLastError());
        ClosePrinter(h);
        return 0;
    }
    ClosePrinter(h);
    if (_wcsicmp(di->pName, OGL_DRIVER)) {
        Say(L"\"%s\" uses driver \"%s\", not ours.\n", OGL_PRINTER, di->pName);
        return 0;
    }
    wcsncpy(gIni, di->pDriverPath, MAX_PATH - 1);
    if (!(slash = wcsrchr(gIni, L'\\')))
        return 0;
    wcscpy(slash + 1, L"MERCURY.INI");
    return GetFileAttributesW(gIni) != INVALID_FILE_ATTRIBUTES;
}

static int Run(int argc, wchar_t **argv)
{
    const wchar_t *outdir = L"testrun-out";
    wchar_t path[MAX_PATH], buf[64];
    PRINTER_INFO_2W *gl;
    int first = 2, i, done = 0, failed = 0;
    BOOL afterPen = FALSE, dialog = TRUE;

    if (argc > 2 && !IsSelector(argv[2])) {  /* not a test code: the output folder */
        outdir = argv[2];
        first = 3;
    }
    for (i = first; i < argc; i++)
        if (!IsSelector(argv[i])) {
            Say(L"Unknown test \"%s\". Try: testrun list\n", argv[i]);
            return 2;
        }
    for (i = first; i < argc; i++)
        if (!_wcsicmp(argv[i], L"--no-dialog"))
            dialog = FALSE;             /* GL358 with its defaults, no questions: for checking the runner */
    CreateDirectoryW(outdir, NULL);
    swprintf(path, MAX_PATH, L"%s\\testrun.log", outdir);
    gLog = _wfopen(path, L"a, ccs=UTF-8");

    gl = GetInfo2(GL_PRINTER);
    if (!gl) {
        Say(L"No \"%s\" printer. Run:  testrun setup \"<name of GCC's printer>\"\n", GL_PRINTER);
        return 1;
    }
    if (!FilePort(gl->pPortName)) {
        Say(L"\"%s\" is on port %s, not a file port. Refusing to print to it.\n",
                 GL_PRINTER, gl->pPortName);
        return 1;
    }
    if (!FindIni()) {
        Say(L"Can't find our mercury.ini (looked for %s).\n", gIni);
        return 1;
    }
    swprintf(gIniOrig, MAX_PATH, L"%s\\mercury.ini.orig", outdir);
    if (!CopyFileW(gIni, gIniOrig, FALSE)) {
        Say(L"Can't copy %s (%lu). Run as administrator.\n", gIni, GetLastError());
        return 1;
    }
    gIniSaved = TRUE;
    SetConsoleCtrlHandler(OnCtrl, TRUE);
    SetUnhandledExceptionFilter(OnCrash);
    if (!(gl->Attributes & PRINTER_ATTRIBUTE_RAW_ONLY)) {
        Say(L"\"%s\" still has advanced printing features on, so GL358 would render in the\n"
                         L"spooler and crash it. Run  testrun setup \"<GCC's printer>\"  again to turn them off.\n", GL_PRINTER);
        RestoreIni();
        return 1;
    }
    {   /* writable? */
        SetIni(NULL, 0);
        if (!WritePrivateProfileStringW(L"Job", L"Dpi", L"500", gIni)) {
            Say(L"Can't write %s (%lu). Run as administrator.\n", gIni, GetLastError());
            return 1;
        }
        CopyFileW(gIniOrig, gIni, FALSE);
    }

    Say(L"\n==== testrun %s\n", outdir);
    Say(L"GL358 printer: %s (driver %s, port %s)\n", GL_PRINTER, gl->pDriverName, gl->pPortName);
    Say(L"our printer:   %s, settings %s\n", OGL_PRINTER, gIni);
    {
        DEVMODEW *dm = Devmode(GL_PRINTER, P_BED, FALSE, NULL);
        if (dm) {
            swprintf(path, MAX_PATH, L"%s\\gl358-default.devmode", outdir);
            SaveBlob(path, dm);
            free(dm);
        }
    }

    for (i = 0; i < (int)NTESTS; i++) {
        const TEST *t = &Tests[i];
        SET set[4] = {{0}};
        int k;
        if (!Wanted(t, argc, argv, first))
            continue;
        memcpy(set, t->set, sizeof(t->set));
        Say(L"\n---- %s  %s\n", t->code, t->name);

        if (!(t->flags & OGL_ONLY)) {
            BOOL cancel;
            DEVMODEW *dm;
            Say(L"  GL358: in the dialog that opens, set:  %s\n", t->gl358);
            Say(L"         Leave everything else at the default. Then press OK (Cancel skips GL358).\n");
            if (afterPen)
                Say(L"         Check pen 1 Power is back at 50 %% (3a changed it).\n");
            if (dialog) {
                wprintf(L"  Press Enter to open GL358's settings... ");
                Line(buf, 64);
            }
            dm = Devmode(GL_PRINTER, t->page, dialog, &cancel);
            if (!dm) {
                Say(cancel ? L"  GL358 skipped (Cancel)\n" : L"  couldn't open GL358's settings (%lu)\n", GetLastError());
                failed++;
            } else {
                swprintf(path, MAX_PATH, L"%s\\%s-gl358.devmode", outdir, t->code);
                SaveBlob(path, dm);
                swprintf(path, MAX_PATH, L"%s\\%s-gl358.prn", outdir, t->code);
                if (!Print(GL_PRINTER, dm, t->design, path))
                    failed++;
                free(dm);
            }
            if (t->flags & ASK_CONTRAST) {
                static wchar_t num[16];
                wprintf(L"  What number did the Contrast slider show? ");
                if (dialog)
                    Line(num, 16);
                else
                    wcscpy(num, L"0");
                Say(L"  contrast: %s\n", num);
                for (k = 0; set[k].sec; k++)
                    ;
                set[k].sec = L"Job"; set[k].key = L"Contrast"; set[k].val = num;
            }
            if (!wcscmp(t->code, L"3a"))
                afterPen = TRUE;
        }
        if (!(t->flags & GL_ONLY)) {
            DEVMODEW *dm = Devmode(OGL_PRINTER, t->page, FALSE, NULL);
            Say(L"  ours:\n");
            SetIni(set, 4);
            swprintf(path, MAX_PATH, L"%s\\%s-ogl.prn", outdir, t->code);
            if (!Print(OGL_PRINTER, dm, t->design, path))
                failed++;
            free(dm);
            CopyFileW(gIniOrig, gIni, FALSE);
        }
        done++;
    }
    RestoreIni();
    Say(L"\n%d test(s) run, %d problem(s). Files are in %s\n", done, failed, outdir);
    if (gLog)
        fclose(gLog);
    return failed ? 1 : 0;
}

static int Main(int argc, wchar_t **argv)
{
    int i;
    if (argc >= 3 && !_wcsicmp(argv[1], L"setup"))
        return Setup(argv[2]);
    if (argc >= 2 && !_wcsicmp(argv[1], L"run"))
        return Run(argc, argv);
    if (argc >= 2 && !_wcsicmp(argv[1], L"list")) {
        for (i = 0; i < (int)NTESTS; i++)
            wprintf(L"%s%s %-16s %s\n", Tests[i].code, (Tests[i].flags & STAR) ? L"*" : L" ", Tests[i].name,
                    Tests[i].flags & OGL_ONLY ? L"(ours only)" : Tests[i].gl358);
        return 0;
    }
    Say(
             L"usage:\n"
             L"  testrun setup \"<GCC's printer>\"        add \"GL358 (file)\" (GL358's driver on FILE:)\n"
             L"  testrun run [outdir] [codes|1|2|star|all]   e.g.  testrun run   or  testrun run star  or  testrun run 1a 2b\n"
             L"  testrun list\n");
    return 2;
}

/* The exe asks for admin rights, so from a normal prompt Windows runs it in a new window that would
   close as soon as it ends. Keep that window open. */
int wmain(int argc, wchar_t **argv)
{
    DWORD procs[2];
    int r = Main(argc, argv);
    if (GetConsoleProcessList(procs, 2) <= 1) {
        wprintf(L"\nPress Enter to close this window.");
        getwchar();
    }
    return r;
}
