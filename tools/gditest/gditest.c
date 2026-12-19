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
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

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

int wmain(int argc, wchar_t **argv)
{
    HDC dc;
    DOCINFOW di = { sizeof(di) };
    const wchar_t *design = argc > 3 ? argv[3] : L"basic";

    if (argc < 2) {
        fwprintf(stderr, L"usage: gditest \"<printer>\" [output.prn] [basic|box|hair]\n");
        return 2;
    }
    if (!(dc = CreateDCW(L"WINSPOOL", argv[1], NULL, NULL))) {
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
