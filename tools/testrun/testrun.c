/*
 * testrun - the docs/TEST_PLAN.md comparison tests: our driver automatically, GL358 from CorelDRAW.
 *
 *   testrun run [outdir] [codes...|star|all]     print our side of the tests, drawn by testrun itself
 *   testrun corel [outdir] [codes...|star|all]   walk through the tests in CorelDRAW: for each one it
 *                                                sets our mercury.ini, says what to set in GL358 and
 *                                                what to name the files, and waits while you print
 *   testrun list                                 show the tests
 *   testrun caps                                 page geometry of GL358 (file) and our printer
 *                                                (device contexts only: no job is printed)
 *
 * GL358 is never driven by testrun: it crashes the Windows 7 spooler when anything but CorelDRAW prints
 * through it (even with advanced printing features off), so its side is always printed from CorelDRAW.
 *
 * "run" prints only to our printer, always with an output file name, so nothing reaches a port.
 * mercury.ini is put back the way it was at the end, on Ctrl+C or when the window is closed (a copy is
 * kept in <outdir>\mercury.ini.orig).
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

typedef enum { D_GREY, D_VECTEST, D_GRAD3D, D_STAMP, D_ROTARY50, D_WIDTHS } DESIGN;
typedef enum { P_BED, P_ROTARY50 } PAGE;
enum { BOTH = 0, OGL_ONLY = 1, GL_ONLY = 2, ASK_CONTRAST = 4, STAR = 8 };

typedef struct { const wchar_t *sec, *key, *val; } SET;
typedef struct {
    const wchar_t *code, *name;
    DESIGN design;
    PAGE page;
    int flags;
    const wchar_t *gl358;        /* what to change in GL358's Properties */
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

static BOOL WINAPI OnCtrl(DWORD ev)
{
    (void)ev;
    RestoreIni();
    return FALSE;
}

/* ------------------------------------------------------------------ printers */

/* The printer's default settings with our page size. */
static DEVMODEW *Devmode(const wchar_t *printer, PAGE page)
{
    HANDLE h;
    LONG n;
    DEVMODEW *dm = NULL, *out;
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
    if ((int)page < 0) {                                /* the printer's saved settings, unchanged */
        free(out);
        ClosePrinter(h);
        return dm;
    }
    dm->dmPaperSize = DMPAPER_USER;
    dm->dmPaperWidth = page == P_ROTARY50 ? 4400 : 6350;          /* 0.1 mm */
    dm->dmPaperLength = page == P_ROTARY50 ? 1571 : 4580;
    dm->dmOrientation = DMORIENT_PORTRAIT;
    dm->dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH | DM_ORIENTATION;
    if (DocumentPropertiesW(NULL, h, (LPWSTR)printer, out, dm, DM_IN_BUFFER | DM_OUT_BUFFER) != IDOK)
        goto fail;
    memcpy(dm, out, n);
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

/* Wait until the printer has no jobs left (the spooler may still be writing after EndDoc). */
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
    if (!_wcsicmp(a, L"all") || !_wcsicmp(a, L"star"))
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

/* Shared start of "run" and "corel": arguments, log, mercury.ini backup. Returns the first selector
   argument, or -1 (error, already reported). */
static int Prepare(int argc, wchar_t **argv, const wchar_t **outdir)
{
    wchar_t path[MAX_PATH];
    int first = 2, i;
    *outdir = L"testrun-out";
    if (argc > 2 && !IsSelector(argv[2])) {  /* not a test code: the output folder */
        *outdir = argv[2];
        first = 3;
    }
    for (i = first; i < argc; i++)
        if (!IsSelector(argv[i])) {
            Say(L"Unknown test \"%s\". Try: testrun list\n", argv[i]);
            return -1;
        }
    CreateDirectoryW(*outdir, NULL);
    swprintf(path, MAX_PATH, L"%s\\testrun.log", *outdir);
    gLog = _wfopen(path, L"a, ccs=UTF-8");

    if (!FindIni()) {
        Say(L"Can't find our mercury.ini (looked for %s).\n", gIni);
        return -1;
    }
    swprintf(gIniOrig, MAX_PATH, L"%s\\mercury.ini.orig", *outdir);
    if (!CopyFileW(gIni, gIniOrig, FALSE)) {
        Say(L"Can't copy %s (%lu). Run as administrator.\n", gIni, GetLastError());
        return -1;
    }
    gIniSaved = TRUE;
    SetConsoleCtrlHandler(OnCtrl, TRUE);
    if (!WritePrivateProfileStringW(L"Job", L"Dpi", L"500", gIni)) {    /* writable? */
        Say(L"Can't write %s (%lu). Run as administrator.\n", gIni, GetLastError());
        RestoreIni();
        return -1;
    }
    CopyFileW(gIniOrig, gIni, FALSE);
    return first;
}

/* The test's mercury.ini changes, plus the contrast number for 1i. */
static void TestSet(const TEST *t, SET *set, wchar_t *num, int nnum, BOOL ask)
{
    int k;
    memcpy(set, t->set, sizeof(t->set));
    set[3].sec = NULL;
    if (t->flags & ASK_CONTRAST) {
        if (ask) {
            wprintf(L"  What number does GL358's Contrast slider show? ");
            Line(num, nnum);
        } else {
            wcscpy(num, L"0");
        }
        if (!num[0])
            wcscpy(num, L"0");
        Say(L"  contrast: %s\n", num);
        for (k = 0; set[k].sec; k++)
            ;
        set[k].sec = L"Job"; set[k].key = L"Contrast"; set[k].val = num;
    }
}

static const wchar_t *DesignFile(DESIGN d)
{
    static const wchar_t *Name[] = { L"greystep", L"vectest", L"gradient3d", L"stamp", L"rotary50", L"widths" };
    return Name[d];
}

/* Our side of the tests, drawn by testrun, printed to files. */
static int Run(int argc, wchar_t **argv)
{
    const wchar_t *outdir;
    wchar_t path[MAX_PATH], num[16];
    int first, i, done = 0, failed = 0;

    if ((first = Prepare(argc, argv, &outdir)) < 0)
        return 1;
    Say(L"\n==== testrun run %s\n", outdir);
    Say(L"our printer: %s, settings %s\n", OGL_PRINTER, gIni);
    Say(L"(GL358's side is printed from CorelDRAW: testrun corel)\n");

    for (i = 0; i < (int)NTESTS; i++) {
        const TEST *t = &Tests[i];
        SET set[4];
        DEVMODEW *dm;
        if (!Wanted(t, argc, argv, first) || (t->flags & GL_ONLY))
            continue;
        Say(L"\n---- %s  %s\n", t->code, t->name);
        TestSet(t, set, num, 16, FALSE);
        if (t->flags & ASK_CONTRAST)
            Say(L"  (contrast 0 here; testrun corel asks for GL358's number)\n");
        dm = Devmode(OGL_PRINTER, t->page);
        SetIni(set, 4);
        swprintf(path, MAX_PATH, L"%s\\%s-ogl.prn", outdir, t->code);
        if (!Print(OGL_PRINTER, dm, t->design, path))
            failed++;
        free(dm);
        CopyFileW(gIniOrig, gIni, FALSE);
        done++;
    }
    RestoreIni();
    Say(L"\n%d test(s) run, %d problem(s). Files are in %s\n", done, failed, outdir);
    if (gLog)
        fclose(gLog);
    return failed ? 1 : 0;
}

/* Walk through the tests in CorelDRAW. testrun prints nothing here: it only switches our mercury.ini
   and tells you what to set and how to name the files. */
static int Corel(int argc, wchar_t **argv)
{
    const wchar_t *outdir;
    wchar_t buf[16], num[16], full[MAX_PATH];
    int first, i, done = 0;
    BOOL afterPen = FALSE;

    if ((first = Prepare(argc, argv, &outdir)) < 0)
        return 1;
    if (!GetFullPathNameW(outdir, MAX_PATH, full, NULL))
        wcscpy(full, outdir);
    Say(L"\n==== testrun corel %s\n", full);
    Say(L"For each test: open the design in CorelDRAW (the same file for both drivers), print it with\n"
        L"\"Print to file\" ticked, and save into %s under the names shown.\n"
        L"Our settings come from mercury.ini, which testrun switches for you; GL358's come from its\n"
        L"Properties button in CorelDRAW's print dialog. Type q and Enter to stop.\n", full);

    for (i = 0; i < (int)NTESTS; i++) {
        const TEST *t = &Tests[i];
        SET set[4];
        if (!Wanted(t, argc, argv, first))
            continue;
        Say(L"\n---- %s  %s    design: %s (.cdr / .pdf)%s\n", t->code, t->name, DesignFile(t->design),
            t->page == P_ROTARY50 ? L", page 440 x 157.08 mm, centred (Ctrl+A, P)" : L"");
        if (!(t->flags & OGL_ONLY)) {
            Say(L"  1. GL358 printer > Properties:  %s\n", t->gl358);
            Say(L"     Everything else at the default.%s  Save as  %s-gl358.prn\n",
                afterPen ? L" Pen 1 Power back at 50 % (3a changed it)." : L"", t->code);
            if (!wcscmp(t->code, L"3a"))
                afterPen = TRUE;
        }
        TestSet(t, set, num, 16, TRUE);
        if (!(t->flags & GL_ONLY)) {
            SetIni(set, 4);
            Say(L"  %s. %s > Properties: nothing to change (mercury.ini is set).  Save as  %s-ogl.prn\n",
                (t->flags & OGL_ONLY) ? L"1" : L"2", OGL_PRINTER, t->code);
        } else {
            Say(L"  (GL358 only: nothing to print to ours)\n");
        }
        wprintf(L"  Press Enter when done (s = skip, q = stop)... ");
        Line(buf, 16);
        if (!WaitIdle(OGL_PRINTER))          /* the spooler may still be rendering with these settings */
            Say(L"  our job is still in the queue after 5 minutes\n");
        CopyFileW(gIniOrig, gIni, FALSE);
        if (buf[0] == L'q' || buf[0] == L'Q')
            break;
        if (buf[0] == L's' || buf[0] == L'S') {
            Say(L"  skipped\n");
            continue;
        } else {
            WIN32_FILE_ATTRIBUTE_DATA fa;
            int k;
            for (k = 0; k < 2; k++) {
                const wchar_t *who = k ? L"ogl" : L"gl358";
                wchar_t f[MAX_PATH];
                if ((k == 0 && (t->flags & OGL_ONLY)) || (k == 1 && (t->flags & GL_ONLY)))
                    continue;
                swprintf(f, MAX_PATH, L"%s\\%s-%s.prn", full, t->code, who);
                if (GetFileAttributesExW(f, GetFileExInfoStandard, &fa) && fa.nFileSizeLow)
                    Say(L"  %s-%s.prn: %lu bytes\n", t->code, who, fa.nFileSizeLow);
                else
                    Say(L"  %s-%s.prn: not in %s (or empty)\n", t->code, who, full);
            }
        }
        done++;
    }
    RestoreIni();
    Say(L"\n%d test(s) done. Send me the files in %s (and testrun.log).\n", done, full);
    if (gLog)
        fclose(gLog);
    return 0;
}

/* Page geometry as each driver reports it, for the bed and the rotary page. Only creates device
   contexts (the driver's DrvEnablePDEV runs in this process); nothing is printed or spooled. The
   real GCC printer is never opened: only "GL358 (file)", which setup put on FILE:. */
static int Caps(void)
{
    static const wchar_t *Names[] = { L"GL358 (file)", OGL_PRINTER };
    static const struct { const wchar_t *n; int i; } C[] = {
        { L"HORZRES", HORZRES }, { L"VERTRES", VERTRES }, { L"PHYSICALWIDTH", PHYSICALWIDTH },
        { L"PHYSICALHEIGHT", PHYSICALHEIGHT }, { L"PHYSICALOFFSETX", PHYSICALOFFSETX },
        { L"PHYSICALOFFSETY", PHYSICALOFFSETY }, { L"LOGPIXELSX", LOGPIXELSX }, { L"LOGPIXELSY", LOGPIXELSY },
        { L"HORZSIZE", HORZSIZE }, { L"VERTSIZE", VERTSIZE },
    };
    int i, p, k;
    gLog = _wfopen(L"testrun-caps.txt", L"w, ccs=UTF-8");
    for (i = 0; i < 2; i++)
        for (p = 0; p < 3; p++) {
            /* p = 2: the printer's own saved settings (Printing Preferences), e.g. GL358's Rotary box */
            DEVMODEW *dm = p < 2 ? Devmode(Names[i], p ? P_ROTARY50 : P_BED) : Devmode(Names[i], (PAGE)-1);
            HDC dc = dm ? CreateDCW(L"WINSPOOL", Names[i], NULL, dm) : NULL;
            Say(L"\n%s, %s:\n", Names[i], p == 2 ? L"its saved Printing Preferences" :
                p ? L"rotary 440 x 157.1 mm page" : L"bed 635 x 458 mm page");
            if (!dc) {
                Say(L"  can't open it (%lu)\n", GetLastError());
            } else {
                for (k = 0; k < (int)(sizeof(C) / sizeof(C[0])); k++)
                    Say(L"  %-16s %d\n", C[k].n, GetDeviceCaps(dc, C[k].i));
                Say(L"  paper in DEVMODE: %d x %d (0.1 mm), size code %d\n", dm->dmPaperWidth, dm->dmPaperLength, dm->dmPaperSize);
                DeleteDC(dc);
            }
            free(dm);
        }
    Say(L"\nSaved in testrun-caps.txt\n");
    fclose(gLog);
    return 0;
}

static int Main(int argc, wchar_t **argv)
{
    int i;
    if (argc >= 2 && !_wcsicmp(argv[1], L"run"))
        return Run(argc, argv);
    if (argc >= 2 && !_wcsicmp(argv[1], L"corel"))
        return Corel(argc, argv);
    if (argc >= 2 && !_wcsicmp(argv[1], L"caps"))
        return Caps();
    if (argc >= 2 && !_wcsicmp(argv[1], L"setup")) {
        Say(L"setup isn't needed any more: GL358 is printed from CorelDRAW (testrun corel).\n"
            L"Keep the \"GL358 (file)\" printer it made: testrun caps reads it (and prints nothing).\n");
        return 0;
    }
    if (argc >= 2 && !_wcsicmp(argv[1], L"list")) {
        for (i = 0; i < (int)NTESTS; i++)
            wprintf(L"%s%s %-16s %-11s %s\n", Tests[i].code, (Tests[i].flags & STAR) ? L"*" : L" ", Tests[i].name,
                    DesignFile(Tests[i].design), Tests[i].flags & OGL_ONLY ? L"(ours only)" : Tests[i].gl358);
        return 0;
    }
    Say(
             L"usage:\n"
             L"  testrun corel [outdir] [codes|1|2|star|all]   step through the tests in CorelDRAW (both drivers)\n"
             L"  testrun run [outdir] [codes|1|2|star|all]     print our side automatically\n"
             L"  testrun list\n"
             L"  testrun caps                                  page geometry of GL358 (file) and ours\n"
             L"  e.g.  testrun corel star    or  testrun corel 1a 2b\n");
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
