/*
 * uitest.c - Open-GCCLaser: drives the Mercury's Printing Preferences tabs with window messages
 * and checks that the values come back in the devmode and survive a reopen.
 *
 *   uitest "<printer>" set       open the dialog, change values on the tabs, OK; save the result as
 *                                the user's default devmode (as Printing Preferences does); the old
 *                                default goes to uitest-saved.dm
 *   uitest "<printer>" check     open the dialog with the default devmode and print what the tabs show
 *   uitest "<printer>" restore   put uitest-saved.dm back as the user's default
 *   uitest "<printer>" app       as set, but the Advanced tab is never opened (a program's print
 *                                dialog > Properties, e.g. CorelDRAW)
 * The 32-bit build tests what a 32-bit program (CorelDRAW 12) gets on 64-bit Windows: the dialog
 * then runs in splwow64.exe, so app/check start the 64-bit uitest next to it ("drive") to work it.
 *   uitest "<printer>" file X.MER  File Function: put X.MER in the history, double-click it (loads it),
 *                                show the Pen tab's pens 1-2, Save To Default, OK; print the devmode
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
static int Mode;                            /* 0 set, 1 check, 2 restore, 3 prefs, 4 app, 5 file */
static int Failures;
static const wchar_t *MerFile;

static int     Drive;                      /* this process works a dialog in another (splwow64) */
static DWORD   SheetPid;
static HANDLE  RProc;                       /* that process, and a buffer in it for list/tab calls */
static BYTE   *RMem;

static BOOL CALLBACK FindSheet(HWND h, LPARAM lp)
{
    DWORD pid;
    wchar_t cls[64], title[256];

    GetWindowThreadProcessId(h, &pid);
    title[0] = 0;
    GetWindowTextW(h, title, 256);
    if ((Drive ? !wcsncmp(title, Printer, wcslen(Printer)) : pid == GetCurrentProcessId()) &&
        IsWindowVisible(h) && GetClassNameW(h, cls, 64) &&
        !wcscmp(cls, L"#32770") && FindWindowExW(h, NULL, L"SysTabControl32", NULL)) {
        SheetPid = pid;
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

/* Messages that carry a pointer, sent to a control in another process: the struct goes through a
   buffer in that process (both 64-bit here; Drive is only used by the 64-bit build). */
static LRESULT RSend(HWND h, UINT msg, WPARAM wp, void *st, size_t cb, wchar_t *text, int cch, void **pText)
{
    LRESULT r;
    SIZE_T n;

    if (!Drive) {
        if (pText) *pText = text;
        return SendMessageW(h, msg, wp, (LPARAM)st);
    }
    if (pText) *pText = RMem + 1024;
    WriteProcessMemory(RProc, RMem, st, cb, &n);
    r = SendMessageW(h, msg, wp, (LPARAM)RMem);
    if (text) {
        ReadProcessMemory(RProc, RMem + 1024, text, cch * sizeof(wchar_t), &n);
        text[cch - 1] = 0;
    }
    return r;
}

static void SetState(HWND list, int k, UINT state, UINT mask)
{
    LVITEMW it = { 0 };
    it.state = state; it.stateMask = mask;
    RSend(list, LVM_SETITEMSTATE, (WPARAM)k, &it, sizeof(it), NULL, 0, NULL);
}

static void SelectPen(HWND list, int k)
{
    SetState(list, -1, 0, LVIS_SELECTED);
    SetState(list, k, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

static void Row(HWND list, int k, int col, wchar_t *buf)
{
    LVITEMW it = { 0 };
    void *pt;

    it.iSubItem = col; it.cchTextMax = 64;
    if (!Drive) { it.pszText = buf; SendMessageW(list, LVM_GETITEMTEXTW, (WPARAM)k, (LPARAM)&it); return; }
    RSend(list, LVM_GETITEMTEXTW, (WPARAM)k, &it, 0, NULL, 0, &pt);
    it.pszText = (LPWSTR)pt;
    RSend(list, LVM_GETITEMTEXTW, (WPARAM)k, &it, sizeof(it), buf, 64, NULL);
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
    if (pid == (Drive ? SheetPid : GetCurrentProcessId()) && IsWindowVisible(h) && GetDlgItem(h, 706) && GetDlgItem(h, 708)) {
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

static BOOL CALLBACK FindMsgBox(HWND h, LPARAM lp)
{
    DWORD pid;
    wchar_t cls[64];

    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && GetClassNameW(h, cls, 64) && !wcscmp(cls, L"#32770") &&
        !FindWindowExW(h, NULL, L"SysTabControl32", NULL) && GetDlgItem(h, 0xFFFF)) {
        *(HWND *)lp = h;
        return FALSE;
    }
    return TRUE;
}

/* Wait for a message box, print its text, press button id (IDOK/IDYES). */
static void AnswerMsgBox(int id)
{
    HWND mb = NULL;
    wchar_t text[1024];
    int i;

    for (i = 0; i < 50 && !mb; i++) {
        Sleep(100);
        EnumWindows(FindMsgBox, (LPARAM)&mb);
    }
    if (!mb) {
        wprintf(L"  (no message box)\n");
        return;
    }
    GetDlgItemTextW(mb, 0xFFFF, text, 1024);
    wprintf(L"  message box: %s\n", text);
    PostMessageW(mb, WM_COMMAND, id, 0);
    Sleep(400);
}


/* Index of the sheet's tab with this title, or -1 (the Stamp tab is there only in Stamp mode). */
static int TabIndex(HWND sheet, const wchar_t *title)
{
    HWND tab = PropSheet_GetTabControl(sheet);
    TCITEMW ti;
    wchar_t buf[64];
    int i;

    for (i = 0; i < TabCtrl_GetItemCount(tab); i++) {
        void *pt;
        ZeroMemory(&ti, sizeof(ti));
        ti.mask = TCIF_TEXT; ti.pszText = buf; ti.cchTextMax = 64;
        if (Drive) {
            RSend(tab, TCM_GETITEMW, i, &ti, 0, NULL, 0, &pt);
            ti.pszText = (LPWSTR)pt;
        }
        buf[0] = 0;
        RSend(tab, TCM_GETITEMW, i, &ti, sizeof(ti), Drive ? buf : NULL, 64, NULL);
        if (!wcscmp(buf, title))
            return i;
    }
    return -1;
}

static HWND Tab(HWND sheet, const wchar_t *title)
{
    int i = TabIndex(sheet, title);
    if (i < 0) {
        wprintf(L"  no tab [%s]\n", title);
        Failures++;
        return NULL;
    }
    return Page(sheet, i);
}

static void SetMode(HWND sheet, int id)                     /* Option Setting: B/W 3100, Stamp 3102 */
{
    HWND pg = Tab(sheet, L"Option");
    static const int Ids[] = { 3100, 3101, 3102, 3116 };
    int k;
    for (k = 0; k < 4; k++)
        CheckDlgButton(pg, Ids[k], Ids[k] == id ? BST_CHECKED : BST_UNCHECKED);
    Click(pg, id);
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
    if (Drive) {
        RProc = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, SheetPid);
        RMem = RProc ? (BYTE *)VirtualAllocEx(RProc, NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) : NULL;
        if (!RMem) {
            wprintf(L"can't reach the dialog's process %lu (error %lu)\n", SheetPid, GetLastError());
            Failures++;
            return 0;
        }
        wprintf(L"dialog is in process %lu\n", SheetPid);
    }
    tab = PropSheet_GetTabControl(sheet);
    wprintf(L"tabs:");
    for (i = 0; i < TabCtrl_GetItemCount(tab); i++) {
        void *pt;
        ZeroMemory(&ti, sizeof(ti));
        ti.mask = TCIF_TEXT; ti.pszText = buf; ti.cchTextMax = 64;
        if (Drive) {
            RSend(tab, TCM_GETITEMW, i, &ti, 0, NULL, 0, &pt);
            ti.pszText = (LPWSTR)pt;
        }
        RSend(tab, TCM_GETITEMW, i, &ti, sizeof(ti), Drive ? buf : NULL, 64, NULL);
        wprintf(L" [%s]", buf);
    }
    wprintf(L"\n");

    if (Mode == 5) {
        pg = Tab(sheet, L"Option");                                    /* Option Setting: File Function */
        SendDlgItemMessageW(pg, 3115, LB_SETCURSEL, 0, 0);
        PostMessageW(pg, WM_COMMAND, MAKEWPARAM(3115, LBN_DBLCLK), (LPARAM)GetDlgItem(pg, 3115));
        AnswerMsgBox(IDOK);                                     /* "not applied" list, if any */
        GetDlgItemTextW(pg, 3103, buf, 64); wprintf(L"  DPI after load: %s\n", buf);
        pg = Tab(sheet, L"Pens");
        list = GetDlgItem(pg, 3200);
        for (i = 0; i < 2; i++) {
            wchar_t sp[64], pw[64], rp[64], co[64];
            Row(list, i, 1, co); Row(list, i, 2, sp); Row(list, i, 3, pw); Row(list, i, 6, rp);
            wprintf(L"  pen %d: colour %s speed %s power %s ramp %s\n", i + 1, co, sp, pw, rp);
        }
        pg = Tab(sheet, L"Option");
        PostMessageW(pg, WM_COMMAND, MAKEWPARAM(3113, BN_CLICKED), (LPARAM)GetDlgItem(pg, 3113));
        AnswerMsgBox(IDOK);
        PropSheet_PressButton(sheet, PSBTN_OK);
        return 0;
    }
    if (Mode == 0 || Mode == 3 || Mode == 4) {
        pg = Tab(sheet, L"Option");                                    /* Option Setting */
        Combo(pg, 3103, 1);                                     /* DPI 250 */
        if (IsDlgButtonChecked(pg, 3106) != BST_CHECKED) {      /* Mirror on */
            CheckDlgButton(pg, 3106, BST_CHECKED);
            Click(pg, 3106);
        }
        pg = Tab(sheet, L"Pens");                                    /* Pen Setting */
        list = GetDlgItem(pg, 3200);
        SelectPen(list, 0);
        Track(pg, 3201, 123);
        Track(pg, 3203, 37);
        SelectPen(list, 1);
        Track(pg, 3203, 0);
        GetDlgItemTextW(pg, 3204, buf, 64); Expect(L"power label at 0", buf, L"0 = OFF");
        SelectPen(list, 0);                                     /* pens 1-2: Ramp off */
        SetState(list, 1, LVIS_SELECTED, LVIS_SELECTED);
        Expect(L"Ramp box for pens 1-2", IsDlgButtonChecked(pg, 3207) == BST_CHECKED ? L"on" : L"not on", L"on");
        Click(pg, 3207);
        Row(list, 0, 6, buf); Expect(L"pen 1 ramp in list", buf, L"-");
        Row(list, 2, 6, buf); Expect(L"pen 3 ramp in list", buf, L"Yes");
        SetPen3Colour(pg, list);
        Row(list, 2, 1, buf); Expect(L"pen 3 colour in list", buf, L"R10 G20 B30");
        Row(list, 0, 3, buf); Expect(L"pen 1 power in list", buf, L"37 %");
        Row(list, 1, 3, buf); Expect(L"pen 2 power in list", buf, L"0 (OFF)");
        pg = Tab(sheet, L"Advance");                                    /* Advance Setting: Cluster 15.5 mm */
        if (IsDlgButtonChecked(pg, 3305) != BST_CHECKED) {
            CheckDlgButton(pg, 3305, BST_CHECKED);
            Click(pg, 3305);
        }
        SetDlgItemTextW(pg, 3306, L"15.50");
        Track(pg, 3307, 10);                                    /* Scaling sliders X +10, Y -10 */
        Track(pg, 3308, -10);
        GetDlgItemTextW(pg, 3320, buf, 64); Expect(L"scaling X label", buf, L"+10");
        GetDlgItemTextW(pg, 3321, buf, 64); Expect(L"scaling Y label", buf, L"-10");
        Expect(L"scaling slider range", SendDlgItemMessageW(pg, 3307, TBM_GETRANGEMAX, 0, 0) == 50 &&
               (int)SendDlgItemMessageW(pg, 3307, TBM_GETRANGEMIN, 0, 0) == -50 ? L"-50..50" : L"other", L"-50..50");
        {
            WCHAR help[600];
            GetDlgItemTextW(pg, 3322, help, 600);
            Expect(L"advance help ends", wcsstr(help, L"smaller (-).") ? L"whole" : L"cut", L"whole");
        }
        pg = Tab(sheet, L"Raster");                                    /* Raster Setting */
        Track(pg, 3400, 10);
        Expect(L"no Stamp tab in B/W mode", TabIndex(sheet, L"Stamp") < 0 ? L"none" : L"shown", L"none");
        SetMode(sheet, 3102);                                   /* Stamp Mode: the tab comes back */
        Expect(L"Stamp tab in Stamp mode", TabIndex(sheet, L"Stamp") >= 0 ? L"shown" : L"not there", L"shown");
        Expect(L"no Raster tab in Stamp mode", TabIndex(sheet, L"Raster") < 0 ? L"none" : L"shown", L"none");
        pg = Tab(sheet, L"Stamp");                    /* Stamp: GL358's stamp1 bars, 13 / 15 */
        SendMessageW(pg, WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 13), (LPARAM)GetDlgItem(pg, 3532));
        swprintf(buf, 64, L"%d", GetScrollPos(GetDlgItem(pg, 3532), SB_CTL)); Expect(L"stamp curve bar", buf, L"13");
        SetMode(sheet, 3100);                                   /* back to B/W: the tab goes again */
        Expect(L"Stamp tab gone in B/W", TabIndex(sheet, L"Stamp") < 0 ? L"gone" : L"still there", L"gone");
        Expect(L"Raster tab back in B/W", TabIndex(sheet, L"Raster") >= 0 ? L"shown" : L"not there", L"shown");
        pg = Tab(sheet, L"Paper / Rotary");                     /* Paper / Rotary: field width over */
        SetDlgItemTextW(pg, 3604, L"142.88");                   /* the tree's old 16-bit range */
        CheckRadioButton(pg, 3607, 3608, 3608); Click(pg, 3608);  /* Unit: inch */
        GetDlgItemTextW(pg, 3604, buf, 64); Expect(L"field width in inch", buf, L"5.625");
        GetDlgItemTextW(pg, 3610, buf, 64); Expect(L"unit label", buf, L"inch");
        CheckRadioButton(pg, 3607, 3608, 3607); Click(pg, 3607);  /* back to mm */
        GetDlgItemTextW(pg, 3604, buf, 64); Expect(L"field width in mm", buf, L"142.88");
        SetDlgItemTextW(pg, 3605, L"600.00");                   /* Paper Size: a 600 x 400 mm page */
        SetDlgItemTextW(pg, 3606, L"400.00");
        pg = Mode >= 3 ? NULL : Tab(sheet, L"Advanced");                 /* Advanced (tree); not in prefs */
        if (!pg)
            wprintf(L"  (Advanced tab not opened)\n");
        else if ((tv = FindWindowExW(pg, NULL, L"SysTreeView32", NULL)) != NULL) {
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Resolution", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Mirror", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Contrast", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Power", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Ramp", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Pen 3", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Field width", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Cluster", &n);
            n = 0; TreeLines(tv, TreeView_GetRoot(tv), L"Scaling", &n);
        } else
            wprintf(L"  no tree on tab 6\n");
        pg = Tab(sheet, L"Pens");                                    /* back to Pen: still there? */
        Row(GetDlgItem(pg, 3200), 0, 2, buf); Expect(L"pen 1 speed after tree", buf, L"12.3 %");
        PropSheet_PressButton(sheet, PSBTN_OK);
    } else {
        pg = Tab(sheet, L"Option");
        GetDlgItemTextW(pg, 3103, buf, 64); Expect(L"DPI", buf, L"250");
        Expect(L"Mirror", IsDlgButtonChecked(pg, 3106) == BST_CHECKED ? L"on" : L"off", L"on");
        pg = Tab(sheet, L"Pens");
        list = GetDlgItem(pg, 3200);
        Row(list, 0, 2, buf); Expect(L"pen 1 speed", buf, L"12.3 %");
        Row(list, 0, 3, buf); Expect(L"pen 1 power", buf, L"37 %");
        Row(list, 1, 3, buf); Expect(L"pen 2 power", buf, L"0 (OFF)");
        Row(list, 1, 6, buf); Expect(L"pen 2 ramp", buf, L"-");
        Row(list, 2, 6, buf); Expect(L"pen 3 ramp", buf, L"Yes");
        Row(list, 2, 1, buf); Expect(L"pen 3 colour", buf, L"R10 G20 B30");
        pg = Tab(sheet, L"Advance");
        Expect(L"Cluster", IsDlgButtonChecked(pg, 3305) == BST_CHECKED ? L"on" : L"off", L"on");
        GetDlgItemTextW(pg, 3306, buf, 64); Expect(L"cluster distance", buf, L"15.50");
        swprintf(buf, 64, L"%d", (int)SendDlgItemMessageW(pg, 3307, TBM_GETPOS, 0, 0)); Expect(L"scaling X slider", buf, L"10");
        swprintf(buf, 64, L"%d", (int)SendDlgItemMessageW(pg, 3308, TBM_GETPOS, 0, 0)); Expect(L"scaling Y slider", buf, L"-10");
        GetDlgItemTextW(pg, 3320, buf, 64); Expect(L"scaling X label", buf, L"+10");
        pg = Tab(sheet, L"Raster");
        GetDlgItemTextW(pg, 3401, buf, 64); Expect(L"contrast", buf, L"+10");
        SetMode(sheet, 3102);                                   /* Stamp Mode to see the tab (then Cancel) */
        pg = Tab(sheet, L"Stamp");
        swprintf(buf, 64, L"%d", GetScrollPos(GetDlgItem(pg, 3532), SB_CTL)); Expect(L"stamp curve bar", buf, L"13");
        swprintf(buf, 64, L"%d", GetScrollPos(GetDlgItem(pg, 3533), SB_CTL)); Expect(L"stamp length bar", buf, L"15");
        pg = Tab(sheet, L"Paper / Rotary");
        GetDlgItemTextW(pg, 3604, buf, 64); Expect(L"field width", buf, L"142.88");
        GetDlgItemTextW(pg, 3605, buf, 64); Expect(L"paper size X", buf, L"600.00");
        GetDlgItemTextW(pg, 3606, buf, 64); Expect(L"paper size Y", buf, L"400.00");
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
        fwprintf(stderr, L"usage: uitest \"<printer>\" set|app|prefs|check|restore\n");
        return 2;
    }
    Printer = argv[1];
    if (argc >= 4 && !_wcsicmp(argv[2], L"drive")) {     /* 64-bit helper for the 32-bit build */
        Drive = 1;
        Mode = !_wcsicmp(argv[3], L"check") ? 1 : 4;
        Driver(NULL);
        if (RMem) VirtualFreeEx(RProc, RMem, 0, MEM_RELEASE);
        return Failures;
    }
    Mode = !_wcsicmp(argv[2], L"check") ? 1 : !_wcsicmp(argv[2], L"restore") ? 2 : !_wcsicmp(argv[2], L"prefs") ? 3 : !_wcsicmp(argv[2], L"app") ? 4 : !_wcsicmp(argv[2], L"file") ? 5 : 0;
    if (Mode == 5) {
        if (argc < 4) { fwprintf(stderr, L"file mode needs a .MER file\n"); return 2; }
        MerFile = argv[3];
    }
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
    if ((Mode == 0 || Mode == 4) && (f = _wfopen(L"uitest-saved.dm", L"wb")) != NULL) {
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
#ifndef _WIN64
    {
        BOOL wow = FALSE;
        IsWow64Process(GetCurrentProcess(), &wow);
        if (wow && (Mode == 1 || Mode == 4)) {
            /* the dialog will be in splwow64: the 64-bit uitest beside build\x86 works it */
            wchar_t exe[MAX_PATH], cmd[1024], *e;
            STARTUPINFOW si = { sizeof(si) };
            PROCESS_INFORMATION pi;
            DWORD code = 1;

            GetModuleFileNameW(NULL, exe, MAX_PATH);
            if ((e = wcsstr(exe, L"\\x86\\")) != NULL)
                memcpy(e, L"\\x64\\", 5 * sizeof(wchar_t));
            swprintf(cmd, 1024, L"\"%s\" \"%s\" drive %s", exe, Printer, Mode == 1 ? L"check" : L"app");
            wprintf(L"32-bit caller: the dialog runs in splwow64; driving it with %s\n", exe);
            fflush(stdout);
            if (!CreateProcessW(exe, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {   /* shares our console/pipe */
                wprintf(L"can't start the 64-bit uitest (error %lu)\n", GetLastError());
                return 1;
            }
            r = DocumentPropertiesW(NULL, h, (LPWSTR)Printer, out, in, DM_IN_BUFFER | DM_OUT_BUFFER | DM_IN_PROMPT);
            WaitForSingleObject(pi.hProcess, 30000);
            GetExitCodeProcess(pi.hProcess, &code);
            Failures += (int)code;
            CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
            goto done;
        }
    }
#endif
    if (Mode == 5) {
        wchar_t ini[MAX_PATH], full[MAX_PATH];
        ExpandEnvironmentStringsW(L"%APPDATA%\\Open-GCCLaser", ini, MAX_PATH);
        CreateDirectoryW(ini, NULL);
        wcscat_s(ini, MAX_PATH, L"\\history.ini");
        GetFullPathNameW(MerFile, MAX_PATH, full, NULL);
        WritePrivateProfileStringW(L"HIS_LIST", NULL, NULL, ini);
        WritePrivateProfileStringW(L"HIS_LIST", L"FILE1", full, ini);
    }
    th = CreateThread(NULL, 0, Driver, NULL, 0, NULL);
    r = DocumentPropertiesW(NULL, h, (LPWSTR)Printer, out, in, DM_IN_BUFFER | DM_OUT_BUFFER | DM_IN_PROMPT);
    WaitForSingleObject(th, 10000);
#ifndef _WIN64
done:
#endif
    wprintf(L"dialog returned %ld (%s)\n", r, r == IDOK ? L"OK" : L"Cancel");
    if (Mode == 5 && r == IDOK && (s = FindMerc(out)) != NULL)
        wprintf(L"devmode: Dpi %d Rotary %d dia %d Contrast %d Pen1 speed %d power %d ramp %d Pen2 speed %d power %d\n",
                s->Dpi, s->Rotary, s->RotaryDia, s->Contrast, s->Pen[0].Speed, s->Pen[0].Power, s->Pen[0].Ramp,
                s->Pen[1].Speed, s->Pen[1].Power);
    if (Mode == 0 || Mode == 4) {
        if (r != IDOK || !(s = FindMerc(out))) {
            wprintf(L"no Mercury settings in the returned devmode\n");
            return 1;
        }
        wprintf(L"devmode: Dpi %d Mirror %d Contrast %d Pen1 speed %d power %d Pen2 power %d Ramp %d%d%d\n",
                s->Dpi, s->Mirror, s->Contrast, s->Pen[0].Speed, s->Pen[0].Power, s->Pen[1].Power,
                s->Pen[0].Ramp, s->Pen[1].Ramp, s->Pen[2].Ramp);
        wprintf(L"devmode: Pen3 colour R%u G%u B%u, field width %d\n", s->Pen[2].R, s->Pen[2].G, s->Pen[2].B,
                s->RotaryWidth);
        wprintf(L"devmode: Cluster %d distance %d, scaling %d %d\n", s->Cluster, s->ClusterDist, s->ScaleX, s->ScaleY);
        wprintf(L"devmode: shoulder %d %d %d %d %d %d (stamp1: 0 2 16 45 60 100)\n", s->Shoulder[0], s->Shoulder[1],
                s->Shoulder[9], s->Shoulder[12], s->Shoulder[13], s->Shoulder[15]);
        if (s->Shoulder[1] != 2 || s->Shoulder[9] != 16 || s->Shoulder[12] != 45 || s->Shoulder[13] != 60 ||
            s->Shoulder[15] != 100)
            Failures++;
        if (s->RotaryWidth != 142880 || !s->Cluster || s->ClusterDist != 15500 || s->ScaleX != 10 || s->ScaleY != -10)
            Failures++;
        if (s->Pen[2].R != 10 || s->Pen[2].G != 20 || s->Pen[2].B != 30)
            Failures++;
        wprintf(L"devmode: paper %d x %d (0.1 mm), size %d\n", out->dmPaperWidth, out->dmPaperLength, out->dmPaperSize);
        if (out->dmPaperWidth != 6000 || out->dmPaperLength != 4000 || out->dmPaperSize != DMPAPER_USER)
            Failures++;
        if (s->Dpi != 250 || !s->Mirror || s->Contrast != 51 || s->Pen[0].Speed != 123 ||
            s->Pen[0].Power != 37 || s->Pen[1].Power != 0 || s->Pen[0].Ramp || s->Pen[1].Ramp || !s->Pen[2].Ramp)
            Failures++;
        pi9.pDevMode = out;
        if (Mode == 0 && !SetPrinterW(h, 9, (LPBYTE)&pi9, 0)) {   /* app: a program doesn't; the driver should */
            wprintf(L"SetPrinter 9 failed %lu\n", GetLastError());
            Failures++;
        }
    }
    ClosePrinter(h);
    wprintf(Failures ? L"FAILED (%d)\n" : L"PASS\n", Failures);
    return Failures != 0;
}
