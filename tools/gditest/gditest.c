/*
 * gditest - print a small GDI test design to a printer, optionally into a file.
 *
 *   gditest "<printer>" [output.prn] [design]
 *
 * Designs (all in millimetres from the page's top-left corner):
 *   basic    (default) black 40x20 filled box, "GCC" text, a 50 % grey box, red hairline
 *            rectangle and circle, blue hairline cross
 *   box      one black 20x10 box at (10,10)
 *   hair     one red hairline rectangle 30x15 at (10,10), nothing else
 *   pensoff  as pens, in colours near but not equal to the pen colours (CorelDRAW's CMYK primaries)
 *   grey     grey steps for checking the halftone: 15x15 squares on a 20 mm pitch from x = 10.
 *            Row 1 (y = 10): greys 10 % .. 90 % dark, RGB 255 - round(2.55 * p) each channel.
 *            Row 2 (y = 30): greys 5 % .. 95 % dark in 10 % steps.
 *            Row 3 (y = 50): muted colours of mid darkness, for the colour -> grey weights:
 *            (200,100,50) (50,100,200) (100,200,50) (150,150,50) (50,150,150) (150,50,150).
 *            Analyse the output with tools/gditest/greystep.py.
 *   fill     green, blue and cyan solid rectangles, in dots at 500 DPI, where the user's GL358
 *            Manual Color Fill print (fill-color) burned them; for comparing with that print.
 *
 * A 4th argument picks the page settings handed to the driver:
 *   page=bed      (default) the printer's settings with the page set to 635 x 458 mm
 *   page=default  the printer's settings unchanged (whatever its Printing Preferences say)
 *   page=none     no settings at all (CreateDC with no DEVMODE)
 * Further arguments switch Mercury settings on in that DEVMODE (Open-GCCLaser driver only):
 *   invert enhance bottomup nohome errdif color
 */
#include <windows.h>
#include <winspool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mercset.h"

/* The Mercury settings block in an Open-GCCLaser DEVMODE: after PrivID, PrivVer, Flags and the
   COLORADJUSTMENT (plotdm.h PLOTDEVMODE). */
static MSET *MercBlock(DEVMODEW *dm)
{
    MERCDM *m;
    size_t off = 3 * sizeof(DWORD) + sizeof(COLORADJUSTMENT);

    if (dm->dmDriverExtra < off + sizeof(MERCDM)) {
        fwprintf(stderr, L"devmode size %u, driver extra %u, need %u\n", dm->dmSize, dm->dmDriverExtra,
                 (unsigned)(off + sizeof(MERCDM)));
        return NULL;
    }
    m = (MERCDM *)((BYTE *)dm + dm->dmSize + off);
    if (m->Magic != MERCDM_MAGIC || m->Size != sizeof(MSET)) {
        MercLoadSettings(&m->S, NULL);
        m->Magic = MERCDM_MAGIC;
        m->Size = sizeof(MSET);
    }
    return &m->S;
}

static int MM(HDC dc, double mm, int axis)
{
    return (int)(mm * GetDeviceCaps(dc, axis ? LOGPIXELSY : LOGPIXELSX) / 25.4 + 0.5);
}
#define X(v) MM(dc, v, 0)
#define Y(v) MM(dc, v, 1)

static void Box(HDC dc, COLORREF c, double x, double y, double w, double h)
{
    HBRUSH b = CreateSolidBrush(c);
    RECT r = { X(x), Y(y), X(x + w), Y(y + h) };
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static void Hairline(HDC dc, COLORREF c)
{
    LOGBRUSH lb = { BS_SOLID, c, 0 };
    HPEN p = ExtCreatePen(PS_COSMETIC | PS_SOLID, 1, &lb, 0, NULL);
    DeleteObject(SelectObject(dc, p));
    SelectObject(dc, GetStockObject(NULL_BRUSH));
}

/* The printer's own default settings with the page set to the Mercury bed (635 x 458 mm),
   the way CorelDRAW passes them. Some drivers (GL358) print nothing when CreateDC gets no DEVMODE. */
static DEVMODEW *BedDevmode(wchar_t *printer, BOOL bed)
{
    HANDLE h;
    LONG n;
    DEVMODEW *dm = NULL;

    if (!OpenPrinterW(printer, &h, NULL))
        return NULL;
    n = DocumentPropertiesW(NULL, h, printer, NULL, NULL, 0);
    if (n > 0 && (dm = (DEVMODEW *)calloc(1, n)) != NULL) {
        if (DocumentPropertiesW(NULL, h, printer, dm, NULL, DM_OUT_BUFFER) != IDOK) {
            free(dm);
            dm = NULL;
        } else if (bed) {
            dm->dmPaperSize = DMPAPER_USER;
            dm->dmPaperWidth = 6350;            /* 0.1 mm */
            dm->dmPaperLength = 4580;
            dm->dmOrientation = DMORIENT_PORTRAIT;
            dm->dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH | DM_ORIENTATION;
            DocumentPropertiesW(NULL, h, printer, dm, dm, DM_IN_BUFFER | DM_OUT_BUFFER);
        }
    }
    ClosePrinter(h);
    return dm;
}

int wmain(int argc, wchar_t **argv)
{
    DEVMODEW *dm;
    HDC dc;
    DOCINFOW di = { sizeof(di) };
    const wchar_t *design = argc > 3 ? argv[3] : L"basic";

    if (argc < 2) {
        fwprintf(stderr, L"usage: gditest \"<printer>\" [output.prn] [basic|box|hair|grey|fill] [page=bed|default|none] [invert|enhance|bottomup|nohome|errdif|color|stamp|3d|cluster ...]\n");
        return 2;
    }
    {
        const wchar_t *page = argc > 4 ? argv[4] : L"page=bed";
        if (!_wcsicmp(page, L"page=none"))
            dm = NULL;
        else if (!(dm = BedDevmode(argv[1], _wcsicmp(page, L"page=default") != 0)))
            fwprintf(stderr, L"note: couldn't read the printer's settings (%lu), using none\n", GetLastError());
        wprintf(L"page settings: %s\n", page);
        if (argc > 5 && dm) {
            MSET *s = MercBlock(dm);
            HANDLE h;
            int k;
            if (!s) {
                fwprintf(stderr, L"not an Open-GCCLaser printer: settings ignored\n");
            } else {
                for (k = 5; k < argc; k++) {
                    if (!_wcsicmp(argv[k], L"invert")) s->Invert = 1;
                    else if (!_wcsicmp(argv[k], L"enhance")) s->Enhance = 1;
                    else if (!_wcsicmp(argv[k], L"bottomup")) s->BottomUp = 1;
                    else if (!_wcsicmp(argv[k], L"nohome")) s->Position = MERC_POS_NOHOME;
                    else if (!_wcsicmp(argv[k], L"errdif")) { s->Dither = 1; s->Diffusion = 1; }
                    else if (!_wcsicmp(argv[k], L"color")) s->Mode = MERC_MODE_COLOR;
                    else if (!_wcsicmp(argv[k], L"stamp")) s->Mode = MERC_MODE_STAMP;
                    else if (!_wcsicmp(argv[k], L"3d")) s->Mode = MERC_MODE_3D;
                    else if (!_wcsicmp(argv[k], L"cluster")) { s->Cluster = 1; s->ClusterDist = 10000; }
                    else if (!_wcsicmp(argv[k], L"allraster")) s->VectorMode = MERC_VEC_ALLRASTER;
                    else if (!_wcsicmp(argv[k], L"mirror")) s->Mirror = 1;
                    else if (!_wcsnicmp(argv[k], L"sx=", 3)) s->ScaleX = _wtoi(argv[k] + 3);
                    else if (!_wcsnicmp(argv[k], L"sy=", 3)) s->ScaleY = _wtoi(argv[k] + 3);
                    else fwprintf(stderr, L"unknown setting %s\n", argv[k]);
                    wprintf(L"setting: %s\n", argv[k]);
                }
                if (OpenPrinterW(argv[1], &h, NULL)) {
                    DocumentPropertiesW(NULL, h, argv[1], dm, dm, DM_IN_BUFFER | DM_OUT_BUFFER);
                    ClosePrinter(h);
                }
            }
        }
    }
    if (!(dc = CreateDCW(L"WINSPOOL", argv[1], NULL, dm))) {
        fwprintf(stderr, L"CreateDC failed (%lu)\n", GetLastError());
        return 1;
    }
    wprintf(L"%d x %d dpi, page %d x %d dots\n", GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY),
            GetDeviceCaps(dc, HORZRES), GetDeviceCaps(dc, VERTRES));
    di.lpszDocName = L"gditest";
    di.lpszOutput = (argc > 2 && argv[2][0]) ? argv[2] : NULL;
    if (StartDocW(dc, &di) <= 0 || StartPage(dc) <= 0) {
        fwprintf(stderr, L"StartDoc/StartPage failed (%lu)\n", GetLastError());
        return 1;
    }
    if (!wcscmp(design, L"box")) {
        Box(dc, RGB(0, 0, 0), 10, 10, 20, 10);
    } else if (!wcscmp(design, L"grey")) {
        static const COLORREF Tint[6] = {
            RGB(200, 100, 50), RGB(50, 100, 200), RGB(100, 200, 50),
            RGB(150, 150, 50), RGB(50, 150, 150), RGB(150, 50, 150),
        };
        int i;
        for (i = 0; i < 9; i++) {
            int g1 = 255 - (int)(2.55 * (10 * (i + 1)) + 0.5);
            Box(dc, RGB(g1, g1, g1), 10 + 20 * i, 10, 15, 15);
        }
        for (i = 0; i < 10; i++) {
            int g2 = 255 - (int)(2.55 * (10 * i + 5) + 0.5);
            Box(dc, RGB(g2, g2, g2), 10 + 20 * i, 30, 15, 15);
        }
        for (i = 0; i < 6; i++)
            Box(dc, Tint[i], 10 + 20 * i, 50, 15, 15);
    } else if (!wcscmp(design, L"fill")) {
        /* device dots = the capture's job dots minus 347 (a box at x = 10 mm, 197 dots, comes out at 544) */
        static const struct { COLORREF c; int l, t, r, b; } F[3] = {
            { RGB(0, 255, 0),   5223, 1761, 6268, 2816 },
            { RGB(0, 0, 255),   3116, 2296, 4674, 3293 },
            { RGB(0, 255, 255), 1061, 2050, 2318, 3033 },
        };
        int i;
        for (i = 0; i < 3; i++) {
            RECT r = { F[i].l, F[i].t, F[i].r, F[i].b };
            HBRUSH b = CreateSolidBrush(F[i].c);
            FillRect(dc, &r, b);
            DeleteObject(b);
        }
    } else if (!wcscmp(design, L"cluster")) {
        /* cluster.pdf as GL358 printed it (cluster-off / cluster-on10 captures, X minus 347): four black
           10 mm squares; A and B 5 mm apart, C 45 mm right of B, D 30 mm below A */
        static const RECT Q[4] = {
            { 2600, 1678, 2796, 1874 }, { 2895, 1678, 3092, 1874 },
            { 3978, 1678, 4174, 1874 }, { 2600, 2465, 2796, 2662 },
        };
        int i;
        for (i = 0; i < 4; i++)
            FillRect(dc, &Q[i], (HBRUSH)GetStockObject(BLACK_BRUSH));
    } else if (!wcscmp(design, L"pens")) {
        /* All Raster / one pass per pen: a black square (pen 1) and hairlines in pen 2, 3 and 5 colours */
        Box(dc, RGB(0, 0, 0), 10, 10, 20, 20);
        Hairline(dc, RGB(255, 0, 0));
        Rectangle(dc, X(40), Y(10), X(80), Y(40));
        Hairline(dc, RGB(0, 255, 0));
        Rectangle(dc, X(50), Y(20), X(60), Y(30));
        Hairline(dc, RGB(0, 0, 255));
        Rectangle(dc, X(45), Y(15), X(75), Y(35));
    } else if (!wcscmp(design, L"pensoff")) {           /* pens in colours near, not equal to, the pens' */
        Box(dc, RGB(0, 0, 0), 10, 10, 20, 20);
        Hairline(dc, RGB(237, 28, 36));
        Rectangle(dc, X(40), Y(10), X(80), Y(40));
        Hairline(dc, RGB(0, 166, 81));
        Rectangle(dc, X(50), Y(20), X(60), Y(30));
        Hairline(dc, RGB(46, 49, 146));
        Rectangle(dc, X(45), Y(15), X(75), Y(35));
    } else if (!wcscmp(design, L"hair")) {
        Hairline(dc, RGB(255, 0, 0));
        Rectangle(dc, X(10), Y(10), X(40), Y(25));
    } else {
        HFONT f;
        Box(dc, RGB(0, 0, 0), 10, 10, 40, 20);
        Box(dc, RGB(128, 128, 128), 60, 10, 20, 20);
        f = CreateFontW(-Y(12), 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Arial");
        SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 0, 0));
        TextOutW(dc, X(10), Y(35), L"GCC", 3);
        Hairline(dc, RGB(255, 0, 0));
        Rectangle(dc, X(5), Y(5), X(90), Y(55));
        Ellipse(dc, X(95), Y(10), X(125), Y(40));
        Hairline(dc, RGB(0, 0, 255));
        MoveToEx(dc, X(100), Y(50), NULL); LineTo(dc, X(120), Y(50));
        MoveToEx(dc, X(110), Y(45), NULL); LineTo(dc, X(110), Y(55));
    }
    if (EndPage(dc) <= 0 || EndDoc(dc) <= 0) {
        fwprintf(stderr, L"EndPage/EndDoc failed (%lu)\n", GetLastError());
        return 1;
    }
    DeleteDC(dc);
    wprintf(L"printed\n");
    return 0;
}
