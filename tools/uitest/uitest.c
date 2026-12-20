/*
 * uitest.c - Open-GCCLaser: drives the Mercury's Printing Preferences tabs with window messages
 * and checks that the values come back in the devmode and survive a reopen.
 *
 *   uitest "<printer>" set       open the dialog, change values on the tabs, OK; save the result as
 *                                the user's default devmode (as Printing Preferences does); the old
 *                                default goes to uitest-saved.dm
 *   uitest "<printer>" check     open the dialog with the default devmode and print what the tabs show
 *   uitest "<printer>" restore   put uitest-saved.dm back as the user's default
 *   uitest "<printer>" prefs     the same changes through Printing Preferences itself (printui.dll,
 *                                as from Settings > Printers), on the tabs only - the Advanced tab is
 *                                never opened - then OK; printui saves the default. Then run "check".
 *
 * Values set: Option: DPI 250, Mirror on. Pen: pen 1 speed 12.3 %, power 37 %. Raster: contrast +10
 * (setting 51). Pen 2 power 0 (shows OFF). Pens 1-2 Ramp off (a print gives RS65532). Pen 3 colour
 * R10 G20 B30 through the Color... button.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <winspool.h>
#include <commctrl.h>
#include <stdio.h>
#include "mercset.h"

static const wchar_t *Printer;
static int Mode;                            /* 0 set, 1 check, 2 restore, 3 prefs */
static int Failures;

static BOOL CALLBACK FindSheet(HWND h, LPARAM lp)
{
    DWORD pid;
    wchar_t cls[64];

    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && GetClassNameW(h, cls, 64) &&
        !wcscmp(cls, L"#32770") && FindWindowExW(h, NULL, L"SysTabControl32", NULL)) {
        *(HWND *)lp = h;
        return FALSE;
    }
    return TRUE;
}

static HWND Page(HWND sheet, int i)
{
    PropSheet_SetCurSel(sheet, NULL, i);
    Sleep(300);
    return PropSheet_GetCurrentPageHwnd(sheet);
}

static void Expect(const wchar_t *what, const wchar_t *got, const wchar_t *want)
{
    int ok = !wcscmp(got, want);
    wprintf(L"  %-34s %-14s %s\n", what, got, ok ? L"ok" : L"MISMATCH");
    if (!ok) {
        wprintf(L"    expected %s\n", want);
        Failures++;
    }
}

static void Click(HWND page, int id)
{
    SendMessageW(page, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), (LPARAM)GetDlgItem(page, id));
}

static void Combo(HWND page, int id, int i)
{
    SendDlgItemMessageW(page, id, CB_SETCURSEL, i, 0);
    SendMessageW(page, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), (LPARAM)GetDlgItem(page, id));
}

static void Track(HWND page, int id, int v)
{
    HWND t = GetDlgItem(page, id);
    SendMessageW(t, TBM_SETPOS, TRUE, v);
    SendMessageW(page, WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, v), (LPARAM)t);
}

static void SelectPen(HWND list, int k)
{
    ListView_SetItemState(list, -1, 0, LVIS_SELECTED);
    ListView_SetItemState(list, k, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

static void Row(HWND list, int k, int col, wchar_t *buf)
{
    ListView_GetItemText(list, k, col, buf, 64);
}

/* Dump tree lines that contain s (the Advanced tab). */
static void TreeLines(HWND tv, HTREEITEM it, const wchar_t *s, int *n)
{
    wchar_t buf[256];
    TVITEMW ti;

    for (; it && *n < 6; it = TreeView_GetNextSibling(tv, it)) {
        ZeroMemory(&ti, sizeof(ti));
        ti.mask = TVIF_TEXT; ti.hItem = it; ti.pszText = buf; ti.cchTextMax = 256;
        if (TreeView_GetItem(tv, &ti) && wcsstr(buf, s)) {
            wprintf(L"  tree: %s\n", buf);
            (*n)++;
        }
        TreeView_Expand(tv, it, TVE_EXPAND);
        TreeLines(tv, TreeView_GetChild(tv, it), s, n);
    }
}

static BOOL CALLBACK FindColour(HWND h, LPARAM lp)
{
    DWORD pid;

    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && GetDlgItem(h, 706) && GetDlgItem(h, 708)) {
        *(HWND *)lp = h;
        return FALSE;
    }
    return TRUE;
}

/* Pen 3 -> R10 G20 B30 with the Color... button and the colour dialog's Red/Green/Blue boxes. */
static void SetPen3Colour(HWND pg, HWND list)
{
    HWND cd = NULL;
    int i;

    SelectPen(list, 2);
    PostMessageW(pg, WM_COMMAND, MAKEWPARAM(3210, BN_CLICKED), (LPARAM)GetDlgItem(pg, 3210));
    for (i = 0; i < 50 && !cd; i++) {
        Sleep(100);
        EnumWindows(FindColour, (LPARAM)&cd);
    }
    if (!cd) {
        wprintf(L"  no colour dialog\n");
        Failures++;
        return;
    }
    SetDlgItemInt(cd, 706, 10, FALSE);
    SetDlgItemInt(cd, 707, 20, FALSE);
    SetDlgItemInt(cd, 708, 30, FALSE);
    Sleep(200);
    PostMessageW(cd, WM_COMMAND, IDOK, 0);
    Sleep(500);
}

static DWORD WINAPI Driver(LPVOID unused)
{
    HWND sheet = NULL, pg, tab, list, tv;
    wchar_t buf[64];
    int i, n;
    TCITEMW ti;

    (void)unused;
    for (i = 0; i < 100 && !sheet; i++) {
        Sleep(200);
        EnumWindows(FindSheet, (LPARAM)&sheet);
    }
    if (!sheet) {
        wprintf(L"no property sheet\n");
        Failures++;
        return 0;
    }
    Sleep(500);
    tab = PropSheet_GetTabControl(sheet);
    wprintf(L"tabs:");
    for (i = 0; i < TabCtrl_GetItemCount(tab); i++) {
        ZeroMemory(&ti, sizeof(ti));
        ti.mask = TCIF_TEXT; ti.pszText = buf; ti.cchTextMax = 64;
        TabCtrl_GetItem(tab, i, &ti);
        wprintf(L" [%s]", buf);
    }
    wprintf(L"\n");

    if (Mode == 0 || Mode == 3) {
        pg = Page(sheet, 0);                                    /* Option Setting */
        Combo(pg, 3103, 1);                                     /* DPI 250 */
        if (IsDlgButtonChecked(pg, 3106) != BST_CHECKED) {      /* Mirror on */
            CheckDlgButton(pg, 3106, BST_CHECKED);
            Click(pg, 3106);
        }
        pg = Page(sheet, 1);                                    /* Pen Setting */
        list = GetDlgItem(pg, 3200);
        SelectPen(list, 0);
        Track(pg, 3201, 123);
        Track(pg, 3203, 37);
        SelectPen(list, 1);
        Track(pg, 3203, 0);
        GetDlgItemTextW(pg, 3204, buf, 64); Expect(L"power label at 0", buf, L"0 = OFF");
        SelectPen(list, 0);                                     /* pens 1-2: Ramp off */
        ListView_SetItemState(list, 1, LVIS_SELECTED, LVIS_SELECTED);
        Expect(L"Ramp box for pens 1-2", IsDlgButtonChecked(pg, 3207) == BST_CHECKED ? L"on" : L"not on", L"on");
        Click(pg, 3207);
        Row(list, 0, 6, buf); Expect(L"pen 1 ramp in list", buf, L"-");
        Row(list, 2, 6, buf); Expect(L"pen 3 ramp in list", buf, L"Yes");
        SetPen3Colour(pg, list);
        Row(list, 2, 1, buf); Expect(L"pen 3 colour in list", buf, L"R10 G20 B30");
        Row(list, 0, 3, buf); Expect(L"pen 1 power in list", buf, L"37 %");
        Row(list, 1, 3, buf); Expect(L"pen 2 power in list", buf, L"0 (OFF)");
        pg = Page(sheet, 3);                                    /* Raster Setting */
        Track(pg, 3400, 10);
        pg = Mode == 3 ? NULL : Page(sheet, 6);                 /* Advanced (tree); not in prefs */
        if (!pg)
            wprintf(L"  (Advanced tab not opened)\n");
        else if ((tv = FindWindowExW(pg, NULL, L"SysTreeView32", NULL)) != NULL) {
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Resolution", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Mirror", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Contrast", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Power", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Ramp", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Pen 3", &n);
        } else
            wprintf(L"  no tree on tab 6\n");
        pg = Page(sheet, 1);                                    /* back to Pen: still there? */
        Row(GetDlgItem(pg, 3200), 0, 2, buf); Expect(L"pen 1 speed after tree", buf, L"12.3 %");
        PropSheet_PressButton(sheet, PSBTN_OK);
    } else {
        pg = Page(sheet, 0);
        GetDlgItemTextW(pg, 3103, buf, 64); Expect(L"DPI", buf, L"250");
        Expect(L"Mirror", IsDlgButtonChecked(pg, 3106) == BST_CHECKED ? L"on" : L"off", L"on");
        pg = Page(sheet, 1);
        list = GetDlgItem(pg, 3200);
        Row(list, 0, 2, buf); Expect(L"pen 1 speed", buf, L"12.3 %");
        Row(list, 0, 3, buf); Expect(L"pen 1 power", buf, L"37 %");
        Row(list, 1, 3, buf); Expect(L"pen 2 power", buf, L"0 (OFF)");
        Row(list, 1, 6, buf); Expect(L"pen 2 ramp", buf, L"-");
        Row(list, 2, 6, buf); Expect(L"pen 3 ramp", buf, L"Yes");
        Row(list, 2, 1, buf); Expect(L"pen 3 colour", buf, L"R10 G20 B30");
        pg = Page(sheet, 3);
        GetDlgItemTextW(pg, 3401, buf, 64); Expect(L"contrast", buf, L"+10");
        PropSheet_PressButton(sheet, PSBTN_CANCEL);
    }
    return 0;
}

static MSET *FindMerc(DEVMODEW *dm)
{
    BYTE *p = (BYTE *)dm + dm->dmSize, *end = p + dm->dmDriverExtra;
    MERCDM *m;

    for (; p + sizeof(MERCDM) <= end; p += 4) {
        m = (MERCDM *)p;
        if (m->Magic == MERCDM_MAGIC && m->Size == sizeof(MSET))
            return &m->S;
    }
    return NULL;
}

int wmain(int argc, wchar_t **argv)
{
    HANDLE h, th;
    DEVMODEW *in, *out;
    LONG n, r;
    PRINTER_INFO_9W pi9;
    PRINTER_DEFAULTSW pd = { NULL, NULL, PRINTER_ACCESS_USE };
    FILE *f;
    MSET *s;

    if (argc < 3) {
        fwprintf(stderr, L"usage: uitest \"<printer>\" set|check|restore|prefs\n");
        return 2;
    }
    Printer = argv[1];
    Mode = !_wcsicmp(argv[2], L"check") ? 1 : !_wcsicmp(argv[2], L"restore") ? 2 : !_wcsicmp(argv[2], L"prefs") ? 3 : 0;
    if (!OpenPrinterW((LPWSTR)Printer, &h, &pd)) {
        wprintf(L"OpenPrinter failed %lu\n", GetLastError());
        return 1;
    }
    n = DocumentPropertiesW(NULL, h, (LPWSTR)Printer, NULL, NULL, 0);
    in = (DEVMODEW *)calloc(1, n * 2);
    out = (DEVMODEW *)calloc(1, n * 2);
    if (Mode == 2) {
        if (!(f = _wfopen(L"uitest-saved.dm", L"rb")) || fread(in, 1, n, f) != (size_t)n) {
            wprintf(L"no uitest-saved.dm\n");
            return 1;
        }
        fclose(f);
        pi9.pDevMode = in;
        r = SetPrinterW(h, 9, (LPBYTE)&pi9, 0);
        wprintf(L"restore: %s\n", r ? L"ok" : L"failed");
        return !r;
    }
    DocumentPropertiesW(NULL, h, (LPWSTR)Printer, in, NULL, DM_OUT_BUFFER);
    if (Mode == 0 && (f = _wfopen(L"uitest-saved.dm", L"wb")) != NULL) {
        fwrite(in, 1, n, f);
        fclose(f);
    }
    if (Mode == 3) {
        typedef void (WINAPI *PFNPRINTUI)(HWND, HINSTANCE, LPCWSTR, int);
        HMODULE pui = LoadLibraryW(L"printui.dll");
        PFNPRINTUI entry = pui ? (PFNPRINTUI)GetProcAddress(pui, "PrintUIEntryW") : NULL;
        wchar_t cmd[512];

        if ((f = _wfopen(L"uitest-saved.dm", L"wb")) != NULL) {
            fwrite(in, 1, n, f);
            fclose(f);
        }
        ClosePrinter(h);
        if (!entry) {
            wprintf(L"no PrintUIEntryW\n");
            return 1;
        }
        swprintf(cmd, 512, L"/e /n \"%s\"", Printer);
        th = CreateThread(NULL, 0, Driver, NULL, 0, NULL);
        entry(NULL, pui, cmd, SW_SHOWNORMAL);
        WaitForSingleObject(th, 10000);
        if (Failures)
            wprintf(L"FAILED (%d)\n", Failures);
        else
            wprintf(L"prefs closed with OK; now run: uitest \"%s\" check\n", Printer);
        return Failures != 0;
    }
    th = CreateThread(NULL, 0, Driver, NULL, 0, NULL);
    r = DocumentPropertiesW(NULL, h, (LPWSTR)Printer, out, in, DM_IN_BUFFER | DM_OUT_BUFFER | DM_IN_PROMPT);
    WaitForSingleObject(th, 10000);
    wprintf(L"dialog returned %ld (%s)\n", r, r == IDOK ? L"OK" : L"Cancel");
    if (Mode == 0) {
        if (r != IDOK || !(s = FindMerc(out))) {
            wprintf(L"no Mercury settings in the returned devmode\n");
            return 1;
        }
        wprintf(L"devmode: Dpi %d Mirror %d Contrast %d Pen1 speed %d power %d Pen2 power %d Ramp %d%d%d\n",
                s->Dpi, s->Mirror, s->Contrast, s->Pen[0].Speed, s->Pen[0].Power, s->Pen[1].Power,
                s->Pen[0].Ramp, s->Pen[1].Ramp, s->Pen[2].Ramp);
        wprintf(L"devmode: Pen3 colour R%u G%u B%u\n", s->Pen[2].R, s->Pen[2].G, s->Pen[2].B);
        if (s->Pen[2].R != 10 || s->Pen[2].G != 20 || s->Pen[2].B != 30)
            Failures++;
        if (s->Dpi != 250 || !s->Mirror || s->Contrast != 51 || s->Pen[0].Speed != 123 ||
            s->Pen[0].Power != 37 || s->Pen[1].Power != 0 || s->Pen[0].Ramp || s->Pen[1].Ramp || !s->Pen[2].Ramp)
            Failures++;
        pi9.pDevMode = out;
        if (!SetPrinterW(h, 9, (LPBYTE)&pi9, 0)) {
            wprintf(L"SetPrinter 9 failed %lu\n", GetLastError());
            Failures++;
        }
    }
    ClosePrinter(h);
    wprintf(Failures ? L"FAILED (%d)\n" : L"PASS\n", Failures);
    return Failures != 0;
}
