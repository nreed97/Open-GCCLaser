/*
 * merctabs.c - Open-GCCLaser: the Mercury's GL358-style tabs in Printing Preferences.
 *
 * Six plain property sheet pages (Option, Pens, Advance, Raster (B/W only), Stamp (Stamp mode only),
 * Paper / Rotary) go in front of the settings tree, which becomes the "Advanced"
 * tab. The tree's OPTITEMs (mercui.c) hold the settings while the dialog is open, so there is one
 * copy: a tab reads them when it comes to the front (MercUIGet) and writes each change straight
 * back (MercUIPut), and the tree shows the change when it comes to the front. OK/Apply on a tab
 * saves and sends CPSUI_OK through CPSFUNC_SET_RESULT, so the settings are saved even if the
 * Advanced tab was never opened.
 *
 * Layouts are our own, after the control lists in docs/re/GL358_MERUI.dialogs.md (merctabs.rc).
 */
#include "precomp.h"
#pragma hdrstop

#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <strsafe.h>
#include <stdlib.h>
#include <wchar.h>
#include "merctabs.h"

extern HMODULE  hPlotUIModule;
VOID SaveDPOptItems(PPRINTERINFO pPI);                      /* docprop.c */

DLGPAGE MercTreePage = {
    sizeof(DLGPAGE), 0, NULL, (LPTSTR)L"Advanced", IDI_CPSUI_EMPTY, { DP_STD_TREEVIEWPAGE }
};

typedef struct _MTAB {
    PPRINTERINFO    pPI;
    PFNCOMPROPSHEET pfnComPropSheet;
    HANDLE          hComPropSheet;
    int             Loading;                /* > 0 while the page fills its own controls */
    int             Page;
} MTAB, *PMTAB;

static const int    DpiVal[]  = { 200, 250, 300, 500, 600, 1000 };
static PCWSTR       Patterns[]   = { L"Dot", L"Bayer", L"Corner" };
static PCWSTR       Diffusions[] = { L"Floyd-Steinberg", L"Stucki", L"Jarvis" };
static PCWSTR       PenColour[MERC_PEN_COUNT] = {
    L"Black", L"Red", L"Green", L"Yellow", L"Blue", L"Magenta", L"Cyan", L"Light red",
    L"Light green", L"Light yellow", L"Light blue", L"Light magenta", L"Light cyan", L"Grey",
    L"Teal", L"Olive"
};

#define COUNTOF(a)  (sizeof(a) / sizeof((a)[0]))

static void PageLoad(PMTAB t, HWND hDlg);
static void HisFill(HWND hDlg);
static void FileCommand(PMTAB t, HWND hDlg, int id, int code);

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* GL358's contrast slider runs -50..+50; the setting is -255..255 (darkness - Contrast). */
static int ContrastToSlider(int c)  { return Clamp((c >= 0 ? c * 50 + 127 : c * 50 - 127) / 255, -50, 50); }
static int SliderToContrast(int v)  { return Clamp((v >= 0 ? v * 255 + 25 : v * 255 - 25) / 50, -255, 255); }


/* "12.345" -> 12345 with dec = 3. FALSE when the text isn't a number. */
static BOOL ParseFixed(HWND hDlg, int id, int dec, int *pOut)
{
    WCHAR buf[32], *end;
    double d, m = 1.0;

    GetDlgItemTextW(hDlg, id, buf, (int)COUNTOF(buf));
    d = wcstod(buf, &end);
    while (*end == L' ')
        end++;
    if (end == buf || *end || d < 0 || d > 1e6)
        return FALSE;
    while (dec--)
        m *= 10.0;
    *pOut = (int)(d * m + 0.5);
    return TRUE;
}

static void SetFixed(HWND hDlg, int id, int v, int dec)
{
    WCHAR buf[32];
    int m = dec == 3 ? 1000 : dec == 2 ? 100 : 10;

    StringCchPrintfW(buf, COUNTOF(buf), L"%d.%0*d", v / m, dec, v % m);
    SetDlgItemTextW(hDlg, id, buf);
}

static int GetInt(HWND hDlg, int id, BOOL *pOk)
{
    return (int)GetDlgItemInt(hDlg, id, pOk, TRUE);
}

static void Check(HWND hDlg, int id, BOOL on)
{
    CheckDlgButton(hDlg, id, on ? BST_CHECKED : BST_UNCHECKED);
}

static BOOL IsOn(HWND hDlg, int id)
{
    return IsDlgButtonChecked(hDlg, id) == BST_CHECKED;
}

static void ComboFill(HWND hDlg, int id, PCWSTR *items, int n)
{
    int i;

    for (i = 0; i < n; i++)
        SendDlgItemMessageW(hDlg, id, CB_ADDSTRING, 0, (LPARAM)items[i]);
}

static int ComboSel(HWND hDlg, int id)
{
    return (int)SendDlgItemMessageW(hDlg, id, CB_GETCURSEL, 0, 0);
}

static void ComboSet(HWND hDlg, int id, int i)
{
    SendDlgItemMessageW(hDlg, id, CB_SETCURSEL, (WPARAM)i, 0);
}


/* ---------------------------------------------------------------- Option Setting */

static void OptionInit(HWND hDlg)
{
    static PCWSTR Dpis[]   = { L"200", L"250", L"300", L"500", L"600", L"1000" };
    static PCWSTR Source[] = { L"These settings", L"mercury.ini (driver folder)" };

    ComboFill(hDlg, IDC_DPI, Dpis, (int)COUNTOF(Dpis));
    ComboFill(hDlg, IDC_SOURCE, Source, 2);
    SendDlgItemMessageW(hDlg, IDC_PPI_SPIN, UDM_SETRANGE32, 0, 1500);
    SendDlgItemMessageW(hDlg, IDC_PPI, EM_LIMITTEXT, 4, 0);
    HisFill(hDlg);
}

static void OptionLoad(PMTAB t, HWND hDlg, const MSET *s)
{
    int i, d = 3;

    for (i = 0; i < (int)COUNTOF(DpiVal); i++)
        if (DpiVal[i] == s->Dpi)
            d = i;
    CheckDlgButton(hDlg, IDC_MODE_BW, s->Mode == MERC_MODE_BW ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hDlg, IDC_MODE_COLOR, s->Mode == MERC_MODE_COLOR ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hDlg, IDC_MODE_3D, s->Mode == MERC_MODE_3D ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hDlg, IDC_MODE_STAMP, s->Mode == MERC_MODE_STAMP ? BST_CHECKED : BST_UNCHECKED);
    ComboSet(hDlg, IDC_DPI, d);
    SetDlgItemInt(hDlg, IDC_PPI, (UINT)s->Ppi, FALSE);
    Check(hDlg, IDC_MIRROR, s->Mirror);
    Check(hDlg, IDC_RUNWAY, s->UseRunway);
    Check(hDlg, IDC_INVERT, s->Invert);
    ComboSet(hDlg, IDC_SOURCE, MercUISourceIsIni(t->pPI) ? 1 : 0);
}

static BOOL OptionChange(PMTAB t, HWND hDlg, int id, int code, MSET *s)
{
    BOOL ok;
    int v;

    switch (id) {
    case IDC_MODE_BW:
    case IDC_MODE_COLOR:
    case IDC_MODE_3D:
    case IDC_MODE_STAMP:
        if (code != BN_CLICKED)
            return FALSE;
        s->Mode = IsOn(hDlg, IDC_MODE_3D) ? MERC_MODE_3D : IsOn(hDlg, IDC_MODE_STAMP) ? MERC_MODE_STAMP :
                  IsOn(hDlg, IDC_MODE_COLOR) ? MERC_MODE_COLOR : MERC_MODE_BW;
        return TRUE;
    case IDC_DPI:
        if (code != CBN_SELCHANGE || (v = ComboSel(hDlg, IDC_DPI)) < 0)
            return FALSE;
        s->Dpi = DpiVal[v];
        return TRUE;
    case IDC_PPI:
        if (code != EN_CHANGE)
            return FALSE;
        v = GetInt(hDlg, IDC_PPI, &ok);
        if (!ok || v < 0 || v > 1500)
            return FALSE;
        s->Ppi = v;
        return TRUE;
    case IDC_MIRROR:
        s->Mirror = IsOn(hDlg, IDC_MIRROR);
        return code == BN_CLICKED;
    case IDC_RUNWAY:
        s->UseRunway = IsOn(hDlg, IDC_RUNWAY);
        return code == BN_CLICKED;
    case IDC_INVERT:
        s->Invert = IsOn(hDlg, IDC_INVERT);
        return code == BN_CLICKED;
    case IDC_FILE_SAVE: case IDC_FILE_LOAD: case IDC_FILE_ORIGINAL:
    case IDC_FILE_SAVEDEF: case IDC_FILE_DELETE: case IDC_FILE_HISTORY:
        FileCommand(t, hDlg, id, code);     /* puts what it loads itself */
        return FALSE;
    case IDC_SOURCE:
        if (code == CBN_SELCHANGE) {
            MercUISetSource(t->pPI, ComboSel(hDlg, IDC_SOURCE) == 1);
            MercUIGet(t->pPI, s);
            t->Loading++;
            OptionLoad(t, hDlg, s);         /* mercury.ini: show what the driver will use */
            t->Loading--;
        }
        return FALSE;
    }
    return FALSE;
}



/* ---------------------------------------------------------------- File Function (Option Setting) */

/* GL358's File Function box: settings files (*.MER, GL358's format, mercfile.c), a history of the
   last files, and a default file. GL358 kept the history in System32\<name>.HIS; ours, and the
   default file, are in %APPDATA%\Open-GCCLaser, which the dialog can write as the user. */

static void PageSize(PPRINTERINFO pPI, int *cx, int *cy);
static BOOL SetPageSize(PPRINTERINFO pPI, int cx, int cy);

#define HIS_MAX 10

static BOOL AppDir(PWSTR dir, size_t cch)
{
    PWSTR p = NULL;
    BOOL ok;

    if (FAILED(SHGetKnownFolderPath(&FOLDERID_RoamingAppData, KF_FLAG_CREATE, NULL, &p)))
        return FALSE;
    ok = SUCCEEDED(StringCchPrintfW(dir, cch, L"%s\\Open-GCCLaser", p));
    CoTaskMemFree(p);
    if (ok)
        CreateDirectoryW(dir, NULL);
    return ok;
}

static BOOL AppFile(PCWSTR name, PWSTR path, size_t cch)
{
    WCHAR dir[MAX_PATH];

    return AppDir(dir, MAX_PATH) && SUCCEEDED(StringCchPrintfW(path, cch, L"%s\\%s", dir, name));
}

static int HisRead(WCHAR list[HIS_MAX][MAX_PATH])
{
    WCHAR ini[MAX_PATH], key[16];
    int i, n = 0;

    if (!AppFile(L"history.ini", ini, MAX_PATH))
        return 0;
    for (i = 0; i < HIS_MAX; i++) {
        StringCchPrintfW(key, 16, L"FILE%d", i + 1);
        if (GetPrivateProfileStringW(L"HIS_LIST", key, L"", list[n], MAX_PATH, ini) && list[n][0])
            n++;
    }
    return n;
}

static void HisWrite(WCHAR list[HIS_MAX][MAX_PATH], int n)
{
    WCHAR ini[MAX_PATH], key[16];
    int i;

    if (!AppFile(L"history.ini", ini, MAX_PATH))
        return;
    WritePrivateProfileStringW(L"HIS_LIST", NULL, NULL, ini);
    for (i = 0; i < n && i < HIS_MAX; i++) {
        StringCchPrintfW(key, 16, L"FILE%d", i + 1);
        WritePrivateProfileStringW(L"HIS_LIST", key, list[i], ini);
    }
}

/* path to the top of the history (add = TRUE), or out of it */
static void HisUpdate(PCWSTR path, BOOL add)
{
    WCHAR list[HIS_MAX][MAX_PATH], out[HIS_MAX][MAX_PATH];
    int i, n = HisRead(list), m = 0;

    if (add)
        StringCchCopyW(out[m++], MAX_PATH, path);
    for (i = 0; i < n && m < HIS_MAX; i++)
        if (_wcsicmp(list[i], path))
            StringCchCopyW(out[m++], MAX_PATH, list[i]);
    HisWrite(out, m);
}

static void HisFill(HWND hDlg)
{
    WCHAR list[HIS_MAX][MAX_PATH];
    int i, n = HisRead(list);
    PCWSTR name;

    SendDlgItemMessageW(hDlg, IDC_FILE_HISTORY, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < n; i++) {
        name = wcsrchr(list[i], L'\\');
        SendDlgItemMessageW(hDlg, IDC_FILE_HISTORY, LB_ADDSTRING, 0, (LPARAM)(name ? name + 1 : list[i]));
    }
    EnableWindow(GetDlgItem(hDlg, IDC_FILE_DELETE), FALSE);
}

static BOOL HisSelected(HWND hDlg, PWSTR path)
{
    WCHAR list[HIS_MAX][MAX_PATH];
    int n = HisRead(list), k = (int)SendDlgItemMessageW(hDlg, IDC_FILE_HISTORY, LB_GETCURSEL, 0, 0);

    if (k < 0 || k >= n)
        return FALSE;
    StringCchCopyW(path, MAX_PATH, list[k]);
    return TRUE;
}

/* Settings s go into the dialog, as if typed on the tabs (colours aren't tree items). */
static void ApplySettings(PMTAB t, HWND hDlg, const MSET *s)
{
    int k;

    MercUISetSource(t->pPI, FALSE);
    MercUIPut(t->pPI, s);
    for (k = 0; k < MERC_PEN_COUNT; k++)
        MercUISetPenColour(t->pPI, k, s->Pen[k].R, s->Pen[k].G, s->Pen[k].B);
    PageLoad(t, hDlg);
}

static void FileLoad(PMTAB t, HWND hDlg, PCWSTR path)
{
    WCHAR notes[3000], msg[3400];
    MSET s;
    int n;

    MercUIGet(t->pPI, &s);                  /* the file's settings over the current ones */
    n = MercFileRead(path, &s, notes, COUNTOF(notes));
    if (n < 0) {
        StringCchPrintfW(msg, COUNTOF(msg), n == -1 ? L"Can't find %s." : L"%s isn't a settings (.MER) file.", path);
        MessageBoxW(hDlg, msg, L"Load", MB_OK | MB_ICONWARNING);
        if (n == -1)
            HisUpdate(path, FALSE);
        HisFill(hDlg);
        return;
    }
    if (!s.Rotary) {                        /* GL358's FIELD_X / FIELD_Y: the page (rotary: field width) */
        int fx = (int)GetPrivateProfileIntW(L"PAPER", L"FIELD_X", 0, path);
        int fy = (int)GetPrivateProfileIntW(L"PAPER", L"FIELD_Y", 0, path);
        if (fx > 0 && fy > 0)
            SetPageSize(t->pPI, fx, fy);
    }
    ApplySettings(t, hDlg, &s);
    HisUpdate(path, TRUE);
    HisFill(hDlg);
    if (n > 0) {
        StringCchPrintfW(msg, COUNTOF(msg), L"Loaded %s.\r\n\r\nNot applied (this driver doesn't do these yet):\r\n%s",
                         path, notes);
        MessageBoxW(hDlg, msg, L"Load", MB_OK | MB_ICONINFORMATION);
    }
}

static BOOL FileName(HWND hDlg, PWSTR path, BOOL save)
{
    OPENFILENAMEW ofn;
    WCHAR list[HIS_MAX][MAX_PATH], dir[MAX_PATH], *p;

    dir[0] = 0;
    if (HisRead(list)) {                    /* start where the last file was */
        StringCchCopyW(dir, MAX_PATH, list[0]);
        if ((p = wcsrchr(dir, L'\\')) != NULL)
            *p = 0;
    }
    if (!save)
        path[0] = 0;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = hDlg;
    ofn.lpstrFilter     = L"Parameter Files (*.MER)\0*.MER\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile       = path;
    ofn.nMaxFile        = MAX_PATH;
    ofn.lpstrInitialDir = dir[0] ? dir : NULL;
    ofn.lpstrDefExt     = L"MER";
    if (save) {
        ofn.lpstrTitle = L"Save File";
        ofn.Flags      = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
        return GetSaveFileNameW(&ofn);
    }
    ofn.lpstrTitle = L"Open File";
    ofn.Flags      = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    return GetOpenFileNameW(&ofn);
}

/* The page for the file: the job's paper, or the bed. */
static void FieldSize(PMTAB t, int *fx, int *fy)
{
    PageSize(t->pPI, fx, fy);
}

static void FileCommand(PMTAB t, HWND hDlg, int id, int code)
{
    WCHAR path[MAX_PATH], msg[600];
    MSET s;
    int fx, fy;

    switch (id) {
    case IDC_FILE_SAVE:
        if (code != BN_CLICKED)
            return;
        path[0] = 0;
        if (!FileName(hDlg, path, TRUE))
            return;
        MercUIGet(t->pPI, &s);
        FieldSize(t, &fx, &fy);
        if (!MercFileWrite(path, &s, fx, fy)) {
            StringCchPrintfW(msg, COUNTOF(msg), L"Can't write %s (error %lu).", path, GetLastError());
            MessageBoxW(hDlg, msg, L"Save", MB_OK | MB_ICONWARNING);
            return;
        }
        HisUpdate(path, TRUE);
        HisFill(hDlg);
        return;
    case IDC_FILE_LOAD:
        if (code == BN_CLICKED && FileName(hDlg, path, FALSE))
            FileLoad(t, hDlg, path);
        return;
    case IDC_FILE_HISTORY:
        if (code == LBN_SELCHANGE)
            EnableWindow(GetDlgItem(hDlg, IDC_FILE_DELETE),
                         SendDlgItemMessageW(hDlg, IDC_FILE_HISTORY, LB_GETCURSEL, 0, 0) >= 0);
        else if (code == LBN_DBLCLK && HisSelected(hDlg, path))
            FileLoad(t, hDlg, path);
        return;
    case IDC_FILE_DELETE:
        /* as GL358: takes the file off the list; the file itself stays */
        if (code == BN_CLICKED && HisSelected(hDlg, path)) {
            HisUpdate(path, FALSE);
            HisFill(hDlg);
        }
        return;
    case IDC_FILE_SAVEDEF:
        if (code != BN_CLICKED || !AppFile(L"Default.MER", path, MAX_PATH))
            return;
        MercUIGet(t->pPI, &s);
        FieldSize(t, &fx, &fy);
        if (MercFileWrite(path, &s, fx, fy))
            MessageBoxW(hDlg, L"These settings are now the default: Original loads them.", L"Save To Default",
                        MB_OK | MB_ICONINFORMATION);
        else {
            StringCchPrintfW(msg, COUNTOF(msg), L"Can't write %s (error %lu).", path, GetLastError());
            MessageBoxW(hDlg, msg, L"Save To Default", MB_OK | MB_ICONWARNING);
        }
        return;
    case IDC_FILE_ORIGINAL:
        if (code != BN_CLICKED)
            return;
        if (AppFile(L"Default.MER", path, MAX_PATH) && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
            if (MessageBoxW(hDlg, L"Load the default settings (saved with Save To Default)?", L"Original",
                            MB_YESNO | MB_ICONQUESTION) != IDYES)
                return;
            MercUIGet(t->pPI, &s);
            MercFileRead(path, &s, NULL, 0);
        } else {
            if (MessageBoxW(hDlg, L"Load the driver's original settings?", L"Original",
                            MB_YESNO | MB_ICONQUESTION) != IDYES)
                return;
            MercLoadSettings(&s, hPlotUIModule);
        }
        ApplySettings(t, hDlg, &s);
        return;
    }
}

/* ---------------------------------------------------------------- Pen Setting */

static void PenRowText(HWND hList, int k, const MPEN *p)
{
    WCHAR buf[32];

    StringCchPrintfW(buf, COUNTOF(buf), L"%d.%d %%", p->Speed / 10, p->Speed % 10);
    ListView_SetItemText(hList, k, 2, buf);
    if (p->Power)
        StringCchPrintfW(buf, COUNTOF(buf), L"%d %%", p->Power);
    else
        StringCchCopyW(buf, COUNTOF(buf), L"0 (OFF)");
    ListView_SetItemText(hList, k, 3, buf);
    ListView_SetItemText(hList, k, 4, (LPWSTR)(p->Raster ? L"Yes" : L"-"));
    ListView_SetItemText(hList, k, 5, (LPWSTR)(p->Vector ? L"Yes" : L"-"));
    ListView_SetItemText(hList, k, 6, (LPWSTR)(p->Ramp ? L"Yes" : L"-"));
}

static void PenInit(HWND hDlg)
{
    static const struct { PCWSTR Name; int Width; } Col[] = {
        { L"Pen No.", 46 }, { L"Color", 84 }, { L"Speed", 56 }, { L"Power", 56 }, { L"Raster", 44 }, { L"Vector", 44 },
        { L"Ramp", 40 }
    };
    HWND hList = GetDlgItem(hDlg, IDC_PENLIST);
    LVCOLUMNW c;
    LVITEMW it;
    WCHAR buf[16];
    RECT r = { 0, 0, 4, 8 };
    int i;

    MapDialogRect(hDlg, &r);                /* column widths in dialog units -> pixels */
    ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    ZeroMemory(&c, sizeof(c));
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    for (i = 0; i < (int)COUNTOF(Col); i++) {
        c.pszText = (LPWSTR)Col[i].Name;
        c.cx      = Col[i].Width * r.right / 4 * 3 / 4;
        ListView_InsertColumn(hList, i, &c);
    }
    ZeroMemory(&it, sizeof(it));
    it.mask = LVIF_TEXT;
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        StringCchPrintfW(buf, COUNTOF(buf), L"%d", i + 1);
        it.iItem   = i;
        it.pszText = buf;
        ListView_InsertItem(hList, &it);
    }
    ListView_SetItemState(hList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    SendDlgItemMessageW(hDlg, IDC_PEN_SPEED, TBM_SETRANGE, FALSE, MAKELPARAM(1, 1000));
    SendDlgItemMessageW(hDlg, IDC_PEN_SPEED, TBM_SETPAGESIZE, 0, 50);
    SendDlgItemMessageW(hDlg, IDC_PEN_POWER, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
    SendDlgItemMessageW(hDlg, IDC_PEN_POWER, TBM_SETPAGESIZE, 0, 5);
}

static void PenValueText(HWND hDlg, int speed, int power)
{
    WCHAR buf[32];

    StringCchPrintfW(buf, COUNTOF(buf), L"%d.%d %%", speed / 10, speed % 10);
    SetDlgItemTextW(hDlg, IDC_PEN_SPEED_VAL, buf);
    if (power)
        StringCchPrintfW(buf, COUNTOF(buf), L"%d %%", power);
    else
        StringCchCopyW(buf, COUNTOF(buf), L"0 = OFF");
    SetDlgItemTextW(hDlg, IDC_PEN_POWER_VAL, buf);
}

/* The controls under the list show the selected pens (the first one's bars; mixed boxes grey). */
static void PenShowSel(HWND hDlg, const MSET *s)
{
    HWND hList = GetDlgItem(hDlg, IDC_PENLIST);
    int k, first = -1, ras = -1, vec = -1, rmp = -1;

    for (k = -1; (k = ListView_GetNextItem(hList, k, LVNI_SELECTED)) >= 0; ) {
        if (first < 0) {
            first = k;
            ras = s->Pen[k].Raster;
            vec = s->Pen[k].Vector;
            rmp = s->Pen[k].Ramp;
        } else {
            if (ras != s->Pen[k].Raster) ras = 2;
            if (vec != s->Pen[k].Vector) vec = 2;
            if (rmp != s->Pen[k].Ramp)   rmp = 2;
        }
    }
    EnableWindow(GetDlgItem(hDlg, IDC_PEN_SPEED),  first >= 0);
    EnableWindow(GetDlgItem(hDlg, IDC_PEN_POWER),  first >= 0);
    EnableWindow(GetDlgItem(hDlg, IDC_PEN_RASTER), first >= 0);
    EnableWindow(GetDlgItem(hDlg, IDC_PEN_VECTOR), first >= 0);
    EnableWindow(GetDlgItem(hDlg, IDC_PEN_RAMP),   first >= 0);
    if (first < 0)
        return;
    SendDlgItemMessageW(hDlg, IDC_PEN_SPEED, TBM_SETPOS, TRUE, s->Pen[first].Speed);
    SendDlgItemMessageW(hDlg, IDC_PEN_POWER, TBM_SETPOS, TRUE, s->Pen[first].Power);
    PenValueText(hDlg, s->Pen[first].Speed, s->Pen[first].Power);
    CheckDlgButton(hDlg, IDC_PEN_RASTER, ras == 2 ? BST_INDETERMINATE : ras ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hDlg, IDC_PEN_VECTOR, vec == 2 ? BST_INDETERMINATE : vec ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hDlg, IDC_PEN_RAMP,   rmp == 2 ? BST_INDETERMINATE : rmp ? BST_CHECKED : BST_UNCHECKED);
}

static void PenLoad(HWND hDlg, const MSET *s)
{
    HWND hList = GetDlgItem(hDlg, IDC_PENLIST);
    WCHAR buf[40];
    int k;

    for (k = 0; k < MERC_PEN_COUNT; k++) {
        const MPEN *p = &s->Pen[k];

        if (p->R == MercDefPenRGB[k][0] && p->G == MercDefPenRGB[k][1] && p->B == MercDefPenRGB[k][2])
            StringCchCopyW(buf, COUNTOF(buf), PenColour[k]);
        else
            StringCchPrintfW(buf, COUNTOF(buf), L"R%u G%u B%u", p->R, p->G, p->B);
        ListView_SetItemText(hList, k, 1, buf);
        PenRowText(hList, k, p);
    }
    InvalidateRect(hList, NULL, FALSE);
    PenShowSel(hDlg, s);
}

/* Apply f to every selected pen: 0 speed, 1 power, 2 raster, 3 vector, 4 ramp. */
static void PenSet(HWND hDlg, MSET *s, int f, int v)
{
    HWND hList = GetDlgItem(hDlg, IDC_PENLIST);
    int k;

    for (k = -1; (k = ListView_GetNextItem(hList, k, LVNI_SELECTED)) >= 0; ) {
        MPEN *p = &s->Pen[k];

        switch (f) {
        case 0:  p->Speed  = v; break;
        case 1:  p->Power  = v; break;
        case 2:  p->Raster = v; break;
        case 3:  p->Vector = v; break;
        default: p->Ramp   = v; break;
        }
        PenRowText(hList, k, p);
    }
}

/* Pick a new colour for the focused (else first selected) pen. The colour is what selects the pen in
   a job, so a colour another pen already has is refused. */
static void PenPickColour(PMTAB t, HWND hDlg)
{
    static COLORREF Custom[16];
    HWND hList = GetDlgItem(hDlg, IDC_PENLIST);
    CHOOSECOLORW cc;
    WCHAR msg[96];
    MSET s;
    int k, i;

    if ((k = ListView_GetNextItem(hList, -1, LVNI_FOCUSED | LVNI_SELECTED)) < 0 &&
        (k = ListView_GetNextItem(hList, -1, LVNI_SELECTED)) < 0)
        return;
    MercUIGet(t->pPI, &s);
    ZeroMemory(&cc, sizeof(cc));
    cc.lStructSize  = sizeof(cc);
    cc.hwndOwner    = hDlg;
    cc.rgbResult    = RGB(s.Pen[k].R, s.Pen[k].G, s.Pen[k].B);
    cc.lpCustColors = Custom;
    cc.Flags        = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR;
    if (!ChooseColorW(&cc))
        return;
    for (i = 0; i < MERC_PEN_COUNT; i++)
        if (i != k && RGB(s.Pen[i].R, s.Pen[i].G, s.Pen[i].B) == cc.rgbResult) {
            StringCchPrintfW(msg, COUNTOF(msg), L"Pen %d already has this colour. Each pen needs its own colour.", i + 1);
            MessageBoxW(hDlg, msg, L"Pens", MB_OK | MB_ICONEXCLAMATION);
            return;
        }
    MercUISetPenColour(t->pPI, k, GetRValue(cc.rgbResult), GetGValue(cc.rgbResult), GetBValue(cc.rgbResult));
    PageLoad(t, hDlg);
}

/* Colour swatch in the Color column. */
static LRESULT PenCustomDraw(HWND hDlg, LPNMLVCUSTOMDRAW cd)
{
    PMTAB t = (PMTAB)GetWindowLongPtr(hDlg, DWLP_USER);
    MSET s;
    int k;

    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT:
        return CDRF_NOTIFYSUBITEMDRAW;
    case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
        k = (int)cd->nmcd.dwItemSpec;
        if (cd->iSubItem == 1 && t && k >= 0 && k < MERC_PEN_COUNT) {
            const MPEN *p;
            COLORREF bk;
            MercUIGet(t->pPI, &s);
            p = &s.Pen[k];
            bk = RGB(p->R, p->G, p->B);
            cd->clrTextBk = bk;
            cd->clrText   = (p->R * 3 + p->G * 6 + p->B) / 10 < 128 ? RGB(255, 255, 255) : RGB(0, 0, 0);
        } else {
            cd->clrTextBk = CLR_DEFAULT;
            cd->clrText   = CLR_DEFAULT;
        }
        return CDRF_DODEFAULT;
    }
    return CDRF_DODEFAULT;
}


/* ---------------------------------------------------------------- Advance Setting */

/* Scaling sliders, -50..50 (/ 1000), as GL358's. The help is set here: dialog text stops at 255 characters. */
static void AdvanceInit(HWND hDlg)
{
    int i;

    for (i = IDC_SCALE_X; i <= IDC_SCALE_Y; i++) {
        SendDlgItemMessageW(hDlg, i, TBM_SETRANGE, FALSE, MAKELPARAM(-MERC_SCALE_MAX, MERC_SCALE_MAX));
        SendDlgItemMessageW(hDlg, i, TBM_SETTICFREQ, 10, 0);
        SendDlgItemMessageW(hDlg, i, TBM_SETPAGESIZE, 0, 5);
    }
    SetDlgItemTextW(hDlg, IDC_ADV_HELP,
        L"Without Home skips the park move; Relative starts where the head is; Center centres the job on "
        L"the head. Bottom Up engraves the bottom row first. All Raster engraves hairlines instead of "
        L"cutting them; Vector Sorting cuts inner shapes first, Optimization Sorting the nearest next. "
        L"Cluster engraves a pen's shapes closer than the distance as one block. Scaling makes the job "
        L"n/1000 bigger (+) or smaller (-).");
}

static void ScaleText(HWND hDlg, int id, int v)
{
    WCHAR buf[16];

    StringCchPrintfW(buf, COUNTOF(buf), v > 0 ? L"+%d" : L"%d", v);
    SetDlgItemTextW(hDlg, id == IDC_SCALE_X ? IDC_SCALE_X_VAL : IDC_SCALE_Y_VAL, buf);
}

static void AdvanceLoad(HWND hDlg, const MSET *s)
{
    CheckRadioButton(hDlg, IDC_POS_HOME, IDC_POS_NOHOME,
                     s->Position == MERC_POS_RELATIVE ? IDC_POS_RELATIVE :
                     s->Position == MERC_POS_CENTER ? IDC_POS_CENTER :
                     s->Position == MERC_POS_NOHOME ? IDC_POS_NOHOME : IDC_POS_HOME);
    Check(hDlg, IDC_BOTTOMUP, s->BottomUp);
    CheckRadioButton(hDlg, IDC_VEC_NORMAL, IDC_VEC_OPTIMIZED, IDC_VEC_NORMAL + s->VectorMode);
    Check(hDlg, IDC_CLUSTER, s->Cluster);
    SetFixed(hDlg, IDC_CLUSTER_DIST, (s->ClusterDist + 5) / 10, 2);
    SendDlgItemMessageW(hDlg, IDC_SCALE_X, TBM_SETPOS, TRUE, s->ScaleX);
    SendDlgItemMessageW(hDlg, IDC_SCALE_Y, TBM_SETPOS, TRUE, s->ScaleY);
    ScaleText(hDlg, IDC_SCALE_X, s->ScaleX);
    ScaleText(hDlg, IDC_SCALE_Y, s->ScaleY);
}

static BOOL AdvanceChange(HWND hDlg, int id, int code, MSET *s)
{
    int i, v;

    if (id == IDC_CLUSTER_DIST) {
        if (code != EN_CHANGE || !ParseFixed(hDlg, IDC_CLUSTER_DIST, 2, &v) || v < 10 || v > 63500)
            return FALSE;
        s->ClusterDist = v * 10;
        return TRUE;
    }
    if (code != BN_CLICKED)
        return FALSE;
    if (id == IDC_CLUSTER) {
        s->Cluster = IsOn(hDlg, IDC_CLUSTER);
        return TRUE;
    }
    if (id >= IDC_POS_HOME && id <= IDC_POS_NOHOME) {
        s->Position = IsOn(hDlg, IDC_POS_RELATIVE) ? MERC_POS_RELATIVE :
                      IsOn(hDlg, IDC_POS_CENTER) ? MERC_POS_CENTER :
                      IsOn(hDlg, IDC_POS_NOHOME) ? MERC_POS_NOHOME : MERC_POS_HOME;
        return TRUE;
    }
    if (id == IDC_BOTTOMUP) {
        s->BottomUp = IsOn(hDlg, IDC_BOTTOMUP);
        return TRUE;
    }
    if (id >= IDC_VEC_NORMAL && id <= IDC_VEC_OPTIMIZED) {
        for (i = MERC_VEC_NORMAL; i <= MERC_VEC_OPTIMIZED; i++)
            if (IsOn(hDlg, IDC_VEC_NORMAL + i))
                s->VectorMode = i;
        return TRUE;
    }
    return FALSE;
}


/* ---------------------------------------------------------------- Raster Setting */

static void RasterInit(HWND hDlg)
{
    static PCWSTR Matrix[] = { L"2 x 2", L"3 x 3", L"4 x 4", L"5 x 5", L"6 x 6", L"7 x 7", L"8 x 8" };

    ComboFill(hDlg, IDC_MATRIX, Matrix, (int)COUNTOF(Matrix));
    ComboFill(hDlg, IDC_PATTERN, Patterns, (int)COUNTOF(Patterns));
    ComboFill(hDlg, IDC_DIFFUSION, Diffusions, (int)COUNTOF(Diffusions));
    SendDlgItemMessageW(hDlg, IDC_CONTRAST, TBM_SETRANGE, FALSE, MAKELPARAM(-50, 50));
    SendDlgItemMessageW(hDlg, IDC_CONTRAST, TBM_SETTICFREQ, 10, 0);
    SendDlgItemMessageW(hDlg, IDC_CONTRAST, TBM_SETPAGESIZE, 0, 5);
    SendDlgItemMessageW(hDlg, IDC_THRESHOLD_SPIN, UDM_SETRANGE32, 0, 256);
    SendDlgItemMessageW(hDlg, IDC_THRESHOLD, EM_LIMITTEXT, 3, 0);
}

static void RasterEnable(HWND hDlg)
{
    BOOL dit = IsOn(hDlg, IDC_HT_DITHER), err = IsOn(hDlg, IDC_HT_ERRDIF), thr = IsOn(hDlg, IDC_HT_THRESHOLD);
    static const int DitIds[] = { IDC_GRP_DITHER, IDC_LBL_MATRIX, IDC_MATRIX, IDC_LBL_PATTERN, IDC_PATTERN, IDC_ENHANCE };
    static const int ErrIds[] = { IDC_GRP_ERRDIF, IDC_LBL_DIFFUSION, IDC_DIFFUSION };
    int i;

    for (i = 0; i < (int)COUNTOF(DitIds); i++)
        EnableWindow(GetDlgItem(hDlg, DitIds[i]), dit);
    for (i = 0; i < (int)COUNTOF(ErrIds); i++)
        EnableWindow(GetDlgItem(hDlg, ErrIds[i]), err);
    EnableWindow(GetDlgItem(hDlg, IDC_THRESHOLD), thr);
    EnableWindow(GetDlgItem(hDlg, IDC_THRESHOLD_SPIN), thr);
}

static void ContrastText(HWND hDlg, int v)
{
    WCHAR buf[16];

    StringCchPrintfW(buf, COUNTOF(buf), v > 0 ? L"+%d" : L"%d", v);
    SetDlgItemTextW(hDlg, IDC_CONTRAST_VAL, buf);
}

static void RasterLoad(HWND hDlg, const MSET *s, int diffusionSel)
{
    int v = ContrastToSlider(s->Contrast);

    SendDlgItemMessageW(hDlg, IDC_CONTRAST, TBM_SETPOS, TRUE, v);
    ContrastText(hDlg, v);
    CheckRadioButton(hDlg, IDC_HT_DITHER, IDC_HT_THRESHOLD,
                     !s->Dither ? IDC_HT_THRESHOLD : s->Diffusion ? IDC_HT_ERRDIF : IDC_HT_DITHER);
    SetDlgItemInt(hDlg, IDC_THRESHOLD, (UINT)s->Threshold, FALSE);
    ComboSet(hDlg, IDC_MATRIX, s->Matrix - 2);
    ComboSet(hDlg, IDC_PATTERN, s->Pattern);
    Check(hDlg, IDC_ENHANCE, s->Enhance);
    ComboSet(hDlg, IDC_DIFFUSION, s->Diffusion ? s->Diffusion - 1 : diffusionSel);
    RasterEnable(hDlg);
}

static BOOL RasterChange(HWND hDlg, int id, int code, MSET *s)
{
    BOOL ok;
    int v;

    switch (id) {
    case IDC_HT_DITHER:
    case IDC_HT_ERRDIF:
    case IDC_HT_THRESHOLD:
        if (code != BN_CLICKED)
            return FALSE;
        RasterEnable(hDlg);
        s->Dither    = !IsOn(hDlg, IDC_HT_THRESHOLD);
        s->Diffusion = IsOn(hDlg, IDC_HT_ERRDIF) ? Clamp(ComboSel(hDlg, IDC_DIFFUSION), 0, 2) + 1 : 0;
        return TRUE;
    case IDC_THRESHOLD:
        if (code != EN_CHANGE)
            return FALSE;
        v = GetInt(hDlg, IDC_THRESHOLD, &ok);
        if (!ok || v < 0 || v > 256)
            return FALSE;
        s->Threshold = v;
        return TRUE;
    case IDC_MATRIX:
        if (code != CBN_SELCHANGE || (v = ComboSel(hDlg, IDC_MATRIX)) < 0)
            return FALSE;
        s->Matrix = v + 2;
        return TRUE;
    case IDC_PATTERN:
        if (code != CBN_SELCHANGE || (v = ComboSel(hDlg, IDC_PATTERN)) < 0)
            return FALSE;
        s->Pattern = v;
        return TRUE;
    case IDC_ENHANCE:
        s->Enhance = IsOn(hDlg, IDC_ENHANCE);
        return code == BN_CLICKED;
    case IDC_DIFFUSION:
        if (code != CBN_SELCHANGE || (v = ComboSel(hDlg, IDC_DIFFUSION)) < 0 || !IsOn(hDlg, IDC_HT_ERRDIF))
            return FALSE;
        s->Diffusion = v + 1;
        return TRUE;
    }
    return FALSE;
}


/* ---------------------------------------------------------------- Stamp Parameter */

/* GL358's two "Adjusting bar" scroll bars set the shoulder curve (MercShoulderFromBars); the 16
   levels themselves are on the Advanced tab. GL358 opens the page with the bars at 10 / 15; here they
   show the setting that gives the current curve, when there is one. */
static void StampInit(HWND hDlg)
{
    SetScrollRange(GetDlgItem(hDlg, IDC_SHOULDER_A), SB_CTL, 0, MERC_BAR_CURVE_MAX, FALSE);
    SetScrollRange(GetDlgItem(hDlg, IDC_SHOULDER_B), SB_CTL, MERC_BAR_LEN_MIN, MERC_BAR_LEN_MAX, FALSE);
    SendDlgItemMessageW(hDlg, IDC_PITCH, EM_LIMITTEXT, 8, 0);
    SetDlgItemTextW(hDlg, IDC_SHOULDER_HELP,
        L"Curve: left of centre the ramp rises fast at the edge, right of centre slowly. Length: further "
        L"left, the ramp reaches full power sooner. The 16 levels are also on the Advanced tab.");
}

static void StampLoad(HWND hDlg, const MSET *s)
{
    int c, l;

    SetFixed(hDlg, IDC_PITCH, s->Pitch, 3);
    MercBarsFromShoulder(s->Shoulder, &c, &l);
    SetScrollPos(GetDlgItem(hDlg, IDC_SHOULDER_A), SB_CTL, c, TRUE);
    SetScrollPos(GetDlgItem(hDlg, IDC_SHOULDER_B), SB_CTL, l, TRUE);
    InvalidateRect(GetDlgItem(hDlg, IDC_SHOULDER_GRAPH), NULL, TRUE);
}

static BOOL StampChange(HWND hDlg, int id, int code, MSET *s)
{
    int v;

    if (id == IDC_PITCH && code == EN_CHANGE) {
        if (!ParseFixed(hDlg, IDC_PITCH, 3, &v) || v < 1 || v > 30000)
            return FALSE;
        s->Pitch = v;
        return TRUE;
    }
    if (id == IDC_SHOULDER_DEF && code == BN_CLICKED) {
        for (v = 0; v < 16; v++)
            s->Shoulder[v] = MercDefShoulder[v];
        return TRUE;                        /* the caller reloads the page */
    }
    return FALSE;
}

/* A bar moved: GL358 steps 1 for the arrows, 5 for the page area (0x40cdb0). */
static void StampScroll(PMTAB t, HWND hDlg, int code, int thumb, HWND hBar)
{
    int id = GetDlgCtrlID(hBar), lo, hi, pos;
    MSET s;

    if (id != IDC_SHOULDER_A && id != IDC_SHOULDER_B)
        return;
    GetScrollRange(hBar, SB_CTL, &lo, &hi);
    pos = GetScrollPos(hBar, SB_CTL);
    switch (code) {
    case SB_LINELEFT:      pos--; break;
    case SB_LINERIGHT:     pos++; break;
    case SB_PAGELEFT:      pos -= 5; break;
    case SB_PAGERIGHT:     pos += 5; break;
    case SB_LEFT:          pos = lo; break;
    case SB_RIGHT:         pos = hi; break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: pos = thumb; break;
    default:               return;
    }
    pos = Clamp(pos, lo, hi);
    SetScrollPos(hBar, SB_CTL, pos, TRUE);
    if (t->Loading)
        return;
    MercUIGet(t->pPI, &s);
    MercShoulderFromBars(GetScrollPos(GetDlgItem(hDlg, IDC_SHOULDER_A), SB_CTL),
                         GetScrollPos(GetDlgItem(hDlg, IDC_SHOULDER_B), SB_CTL), s.Shoulder);
    MercUIPut(t->pPI, &s);
    InvalidateRect(GetDlgItem(hDlg, IDC_SHOULDER_GRAPH), NULL, TRUE);
}

/* The shoulder as GL358 shows it: both edges of a stamp line, level 1 at the outsides rising to
   level 16 in the middle (black), one bar per level. */
static void StampDrawCurve(PMTAB t, LPDRAWITEMSTRUCT di)
{
    RECT r = di->rcItem, b;
    HDC hdc = di->hDC;
    HBRUSH blue, black;
    MSET s;
    int i, w, h, lv;

    MercUIGet(t->pPI, &s);
    FillRect(hdc, &r, GetSysColorBrush(COLOR_WINDOW));
    FrameRect(hdc, &r, GetSysColorBrush(COLOR_BTNSHADOW));
    InflateRect(&r, -6, -6);
    w = r.right - r.left;
    h = r.bottom - r.top;
    blue = CreateSolidBrush(RGB(96, 96, 255));
    black = CreateSolidBrush(RGB(0, 0, 0));
    for (i = 0; i < 32; i++) {
        lv = i < 16 ? i : 31 - i;
        b.left = r.left + w * i / 32 + 1;
        b.right = r.left + w * (i + 1) / 32;
        b.bottom = r.bottom;
        b.top = r.bottom - h * Clamp(s.Shoulder[lv], 0, 100) / 100;
        FillRect(hdc, &b, lv == 15 ? black : blue);
    }
    DeleteObject(blue);
    DeleteObject(black);
}


/* ---------------------------------------------------------------- Paper / Rotary */

static void PageLoad(PMTAB t, HWND hDlg);

/* GL358's Paper tab: Paper Size X / Y, Unit, and the rotary boxes. Paper Size is the job's page, the
   same devmode fields the Advanced tab's paper list sets (a custom size, as gditest's page=bed). Unit
   is how this tab shows lengths; it is kept per user in %APPDATA%\Open-GCCLaser\prefs.ini. */
#define PAPER_MIN   10000                   /* 0.001 mm: 10 mm, the smallest form the driver takes */

static BOOL UnitInch(void)
{
    WCHAR ini[MAX_PATH];
    return AppFile(L"prefs.ini", ini, MAX_PATH) && GetPrivateProfileIntW(L"PAPER", L"UNIT", 0, ini) == 1;
}

static void UnitSave(BOOL inch)
{
    WCHAR ini[MAX_PATH];
    if (AppFile(L"prefs.ini", ini, MAX_PATH))
        WritePrivateProfileStringW(L"PAPER", L"UNIT", inch ? L"1" : L"0", ini);
}

static void SetLen(HWND hDlg, int id, int um, BOOL inch)      /* mm with 2 decimals, inch with 3 */
{
    if (inch)
        SetFixed(hDlg, id, (int)(((LONGLONG)um * 10 + 127) / 254), 3);
    else
        SetFixed(hDlg, id, (um + 5) / 10, 2);
}

static BOOL ParseLen(HWND hDlg, int id, BOOL inch, int *um)
{
    int v;
    if (!ParseFixed(hDlg, id, inch ? 3 : 2, &v))
        return FALSE;
    *um = inch ? (int)(((LONGLONG)v * 254 + 5) / 10) : v * 10;
    return TRUE;
}

static POPTITEM FormItem(PPRINTERINFO pPI)
{
    UINT i;
    for (i = 0; pPI->pOptItem && i < pPI->cOptItem; i++)
        if (pPI->pOptItem[i].DMPubID == DMPUB_FORMNAME)
            return &pPI->pOptItem[i];
    return NULL;
}

/* The job's page now: a paper just picked on the Advanced tab, else the devmode's. 0.001 mm. */
static void PageSize(PPRINTERINFO pPI, int *cx, int *cy)
{
    POPTITEM pOI = FormItem(pPI);
    const DEVMODEW *dm = &pPI->PlotDM.dm;

    if (pOI && (pOI->Flags & OPTIF_CHANGEONCE) && pPI->pFI1Base && pOI->pOptType &&
        pOI->Sel >= 0 && pOI->Sel < pOI->pOptType->Count) {
        const FORM_INFO_1 *f = pPI->pFI1Base + pOI->pOptType->pOptParam[pOI->Sel].lParam;
        *cx = f->Size.cx;
        *cy = f->Size.cy;
        return;
    }
    *cx = 635000;
    *cy = 458000;
    if (dm->dmPaperWidth > 0 && dm->dmPaperLength > 0) {
        *cx = dm->dmPaperWidth * 100;       /* 0.1 mm -> 0.001 mm */
        *cy = dm->dmPaperLength * 100;
    }
}

/* Paper Size typed in: a custom page of that size, as GL358 sets it. The Advanced tab's paper list
   isn't applied over it unless a paper is picked there again. */
static BOOL SetPageSize(PPRINTERINFO pPI, int cx, int cy)
{
    DEVMODEW *dm = &pPI->PlotDM.dm;
    POPTITEM pOI = FormItem(pPI);
    LONG dx = pPI->pPlotGPC ? pPI->pPlotGPC->DeviceSize.cx : 635000;
    LONG dy = pPI->pPlotGPC ? pPI->pPlotGPC->DeviceSize.cy : 458000;

    if (!(pPI->Flags & PIF_DOCPROP) || cx < PAPER_MIN || cy < PAPER_MIN ||
        !((cx <= dx && cy <= dy) || (cy <= dx && cx <= dy)))
        return FALSE;
    dm->dmFields     |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH;
    dm->dmFields     &= ~DM_FORMNAME;
    dm->dmPaperSize   = DMPAPER_USER;
    dm->dmPaperWidth  = (short)((cx + 50) / 100);
    dm->dmPaperLength = (short)((cy + 50) / 100);
    dm->dmFormName[0] = 0;
    if (pOI)
        pOI->Flags &= ~OPTIF_CHANGEONCE;
    return TRUE;
}

static void PaperLoad(PMTAB t, HWND hDlg, const MSET *s)
{
    BOOL inch = UnitInch();
    BOOL rotPage = s->Rotary && s->RotaryPage;
    int cx, cy, k;

    PageSize(t->pPI, &cx, &cy);
    if (rotPage) {                          /* the page the job gets: field width x pi x diameter */
        cx = s->RotaryWidth;
        cy = (int)(((LONGLONG)s->RotaryDia * 31416 + 5000) / 10000);
    }
    SetLen(hDlg, IDC_PAPER_X, cx, inch);
    SetLen(hDlg, IDC_PAPER_Y, cy, inch);
    EnableWindow(GetDlgItem(hDlg, IDC_PAPER_X), !rotPage && (t->pPI->Flags & PIF_DOCPROP));
    EnableWindow(GetDlgItem(hDlg, IDC_PAPER_Y), !rotPage && (t->pPI->Flags & PIF_DOCPROP));
    CheckRadioButton(hDlg, IDC_UNIT_MM, IDC_UNIT_INCH, inch ? IDC_UNIT_INCH : IDC_UNIT_MM);
    for (k = IDC_UNIT_L1; k <= IDC_UNIT_L5; k++)
        SetDlgItemTextW(hDlg, k, inch ? L"inch" : L"mm");
    Check(hDlg, IDC_ROTARY, s->Rotary);
    SetLen(hDlg, IDC_ROTDIA, s->RotaryDia, inch);
    SetLen(hDlg, IDC_ROTOFF, s->RotaryOff, inch);
    Check(hDlg, IDC_ROTPAGE, s->RotaryPage);
    SetLen(hDlg, IDC_ROTWIDTH, s->RotaryWidth, inch);
    SetDlgItemTextW(hDlg, IDC_PAPER_HELP,
        L"Paper Size is the job's page, as picking a paper on the Advanced tab is (the bed is 635 x 458 mm). "
        L"With Rotary Fixture and Page on, the page is the field width x pi x the diameter.");
}

static BOOL PaperChange(PMTAB t, HWND hDlg, int id, int code, MSET *s)
{
    BOOL inch = UnitInch();
    int v, cx, cy;

    switch (id) {
    case IDC_UNIT_MM:
    case IDC_UNIT_INCH:
        if (code == BN_CLICKED && IsOn(hDlg, id) && (id == IDC_UNIT_INCH) != inch) {
            UnitSave(id == IDC_UNIT_INCH);
            PageLoad(t, hDlg);              /* the same lengths in the other unit */
        }
        return FALSE;
    case IDC_PAPER_X:
    case IDC_PAPER_Y:
        if (code == EN_CHANGE && ParseLen(hDlg, IDC_PAPER_X, inch, &cx) && ParseLen(hDlg, IDC_PAPER_Y, inch, &cy))
            SetPageSize(t->pPI, cx, cy);
        return FALSE;
    case IDC_ROTARY:
        s->Rotary = IsOn(hDlg, IDC_ROTARY);
        return code == BN_CLICKED;
    case IDC_ROTPAGE:
        s->RotaryPage = IsOn(hDlg, IDC_ROTPAGE);
        return code == BN_CLICKED;
    case IDC_ROTDIA:
        if (code != EN_CHANGE || !ParseLen(hDlg, IDC_ROTDIA, inch, &v) || v < 1000 || v > 300000)
            return FALSE;
        s->RotaryDia = v;
        return TRUE;
    case IDC_ROTOFF:
        if (code != EN_CHANGE || !ParseLen(hDlg, IDC_ROTOFF, inch, &v) || v > 300000)
            return FALSE;
        s->RotaryOff = v;
        return TRUE;
    case IDC_ROTWIDTH:
        if (code != EN_CHANGE || !ParseLen(hDlg, IDC_ROTWIDTH, inch, &v) || v < 10000 || v > 1000000)
            return FALSE;
        s->RotaryWidth = v;
        return TRUE;
    }
    return FALSE;
}


/* ---------------------------------------------------------------- common */

static void PageLoad(PMTAB t, HWND hDlg)
{
    MSET s;

    MercUIGet(t->pPI, &s);
    t->Loading++;
    switch (t->Page) {
    case IDD_MERC_OPTION:  OptionLoad(t, hDlg, &s); break;
    case IDD_MERC_PEN:     PenLoad(hDlg, &s); break;
    case IDD_MERC_ADVANCE: AdvanceLoad(hDlg, &s); break;
    case IDD_MERC_RASTER:  RasterLoad(hDlg, &s, Clamp(MercUIDiffusionSel(t->pPI), 0, 2)); break;
    case IDD_MERC_STAMP:   StampLoad(hDlg, &s); break;
    case IDD_MERC_PAPER:   PaperLoad(t, hDlg, &s); break;
    }
    t->Loading--;
}

static void SyncModePages(PPRINTERINFO pPI);

static void PageCommand(PMTAB t, HWND hDlg, int id, int code)
{
    MSET s;
    BOOL put = FALSE;

    if (t->Loading)
        return;
    MercUIGet(t->pPI, &s);
    switch (t->Page) {
    case IDD_MERC_OPTION:  put = OptionChange(t, hDlg, id, code, &s); break;
    case IDD_MERC_ADVANCE: put = AdvanceChange(hDlg, id, code, &s); break;
    case IDD_MERC_RASTER:  put = RasterChange(hDlg, id, code, &s); break;
    case IDD_MERC_STAMP:   put = StampChange(hDlg, id, code, &s); break;
    case IDD_MERC_PAPER:   put = PaperChange(t, hDlg, id, code, &s); break;
    case IDD_MERC_PEN:
        if (code == BN_CLICKED && id == IDC_PEN_COLOR) {
            PenPickColour(t, hDlg);
            return;
        }
        if (code == BN_CLICKED && (id == IDC_PEN_RASTER || id == IDC_PEN_VECTOR || id == IDC_PEN_RAMP)) {
            /* a mixed or clear box turns on, an on box turns off */
            int on = IsDlgButtonChecked(hDlg, id) != BST_CHECKED;
            Check(hDlg, id, on);
            PenSet(hDlg, &s, id == IDC_PEN_RASTER ? 2 : id == IDC_PEN_VECTOR ? 3 : 4, on);
            put = TRUE;
        }
        break;
    }
    if (put) {
        MercUIPut(t->pPI, &s);
        if (id == IDC_SHOULDER_DEF)
            PageLoad(t, hDlg);
        if (t->Page == IDD_MERC_OPTION)
            SyncModePages(t->pPI);          /* the mode's pages: Raster (B/W), Stamp */
    }
}

static void PenScroll(PMTAB t, HWND hDlg, HWND hCtl)
{
    MSET s;
    int id = GetDlgCtrlID(hCtl), v;

    if (t->Loading || (id != IDC_PEN_SPEED && id != IDC_PEN_POWER))
        return;
    v = (int)SendMessageW(hCtl, TBM_GETPOS, 0, 0);
    MercUIGet(t->pPI, &s);
    PenSet(hDlg, &s, id == IDC_PEN_SPEED ? 0 : 1, v);
    MercUIPut(t->pPI, &s);
    PenValueText(hDlg, (int)SendDlgItemMessageW(hDlg, IDC_PEN_SPEED, TBM_GETPOS, 0, 0),
                       (int)SendDlgItemMessageW(hDlg, IDC_PEN_POWER, TBM_GETPOS, 0, 0));
}

static void ScaleScroll(PMTAB t, HWND hDlg, HWND hCtl)
{
    MSET s;
    int id = GetDlgCtrlID(hCtl), v;

    if (id != IDC_SCALE_X && id != IDC_SCALE_Y)
        return;
    v = (int)SendMessageW(hCtl, TBM_GETPOS, 0, 0);
    ScaleText(hDlg, id, v);
    if (t->Loading)
        return;
    MercUIGet(t->pPI, &s);
    if (id == IDC_SCALE_X) s.ScaleX = v; else s.ScaleY = v;
    MercUIPut(t->pPI, &s);
}

static void ContrastScroll(PMTAB t, HWND hDlg)
{
    MSET s;
    int v = (int)SendDlgItemMessageW(hDlg, IDC_CONTRAST, TBM_GETPOS, 0, 0);

    ContrastText(hDlg, v);
    if (t->Loading)
        return;
    MercUIGet(t->pPI, &s);
    if (ContrastToSlider(s.Contrast) == v)
        return;                             /* keep a finer value set on the Advanced tab */
    s.Contrast = SliderToContrast(v);
    MercUIPut(t->pPI, &s);
}

/* Pitch spin: 0.01 mm a click. */
static void PitchSpin(PMTAB t, HWND hDlg, LPNMUPDOWN ud)
{
    MSET s;

    MercUIGet(t->pPI, &s);
    s.Pitch = Clamp(s.Pitch - ud->iDelta * 10, 1, 30000);
    MercUIPut(t->pPI, &s);
    t->Loading++;
    SetFixed(hDlg, IDC_PITCH, s.Pitch, 3);
    t->Loading--;
}

static INT_PTR CALLBACK MercTabProcInner(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam);

/* Any message that changes a setting lights the sheet's Apply button. */
static INT_PTR CALLBACK MercTabProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    PMTAB t = (PMTAB)GetWindowLongPtr(hDlg, DWLP_USER);
    UINT code = (msg == WM_NOTIFY && lParam) ? ((LPNMHDR)lParam)->code : 0;
    BOOL watch = t && !t->Loading &&
                 (msg == WM_COMMAND || msg == WM_HSCROLL ||
                  code == UDN_DELTAPOS || code == NM_CLICK || code == NM_DBLCLK);
    MSET before, after;
    INT_PTR r;

    if (watch) {
        ZeroMemory(&before, sizeof(before));
        MercUIGet(t->pPI, &before);
    }
    r = MercTabProcInner(hDlg, msg, wParam, lParam);
    if (watch && (PMTAB)GetWindowLongPtr(hDlg, DWLP_USER) == t) {
        ZeroMemory(&after, sizeof(after));
        MercUIGet(t->pPI, &after);
        if (memcmp(&before, &after, sizeof(MSET)))
            PropSheet_Changed(GetParent(hDlg), hDlg);
    }
    return r;
}

static INT_PTR CALLBACK MercTabProcInner(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    PMTAB t = (PMTAB)GetWindowLongPtr(hDlg, DWLP_USER);
    LPNMHDR nm;

    switch (msg) {
    case WM_INITDIALOG: {
        LPPROPSHEETPAGEW psp = (LPPROPSHEETPAGEW)lParam;
        PPSPINFO pi = PPSPINFO_FROM_WM_INITDIALOG_LPARAM(lParam);

        if (!(t = (PMTAB)LocalAlloc(LPTR, sizeof(MTAB))))
            return TRUE;
        t->pPI             = (PPRINTERINFO)psp->lParam;
        t->Page            = (int)(ULONG_PTR)psp->pszTemplate;
        t->pfnComPropSheet = pi->pfnComPropSheet;
        t->hComPropSheet   = pi->hComPropSheet;
        SetWindowLongPtr(hDlg, DWLP_USER, (LONG_PTR)t);
        switch (t->Page) {
        case IDD_MERC_OPTION: OptionInit(hDlg); break;
        case IDD_MERC_PEN:    PenInit(hDlg); break;
        case IDD_MERC_RASTER: RasterInit(hDlg); break;
        case IDD_MERC_ADVANCE: AdvanceInit(hDlg); break;
        case IDD_MERC_STAMP:  StampInit(hDlg); break;
        }
        PageLoad(t, hDlg);
        return TRUE;
    }

    case WM_DESTROY:
        if (t) {
            SetWindowLongPtr(hDlg, DWLP_USER, 0);
            LocalFree(t);
        }
        break;

    case WM_COMMAND:
        if (t)
            PageCommand(t, hDlg, LOWORD(wParam), HIWORD(wParam));
        break;

    case WM_HSCROLL:
        if (t && lParam) {
            if (t->Page == IDD_MERC_PEN)
                PenScroll(t, hDlg, (HWND)lParam);
            else if (t->Page == IDD_MERC_ADVANCE)
                ScaleScroll(t, hDlg, (HWND)lParam);
            else if (t->Page == IDD_MERC_STAMP)
                StampScroll(t, hDlg, LOWORD(wParam), (short)HIWORD(wParam), (HWND)lParam);
            else if (t->Page == IDD_MERC_RASTER && GetDlgCtrlID((HWND)lParam) == IDC_CONTRAST)
                ContrastScroll(t, hDlg);
        }
        break;

    case WM_DRAWITEM:
        if (t && wParam == IDC_SHOULDER_GRAPH) {
            StampDrawCurve(t, (LPDRAWITEMSTRUCT)lParam);
            return TRUE;
        }
        break;

    case WM_NOTIFY:
        if (!t || !(nm = (LPNMHDR)lParam))
            break;
        switch (nm->code) {
        case PSN_SETACTIVE:
            if (t->Page != IDD_MERC_STAMP && t->Page != IDD_MERC_RASTER)
                SyncModePages(t->pPI);      /* the mode may have changed on the Advanced tab */
            PageLoad(t, hDlg);              /* the Advanced tab may have changed something */
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, 0);
            return TRUE;
        case PSN_KILLACTIVE:
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, FALSE);
            return TRUE;
        case PSN_APPLY:
            MercUITrace("tab %d PSN_APPLY: permission %d pPlotDMOut %s", t->Page,
                        (t->pPI->Flags & PIF_UPDATE_PERMISSION) != 0, t->pPI->pPlotDMOut ? "yes" : "NULL");
            /* Save here, as DPCallBack's APPLYNOW does: the Advanced (tree) page only applies once
               it has been opened, and only its result used to reach the caller. */
            if ((t->pPI->Flags & PIF_UPDATE_PERMISSION) && t->pPI->pPlotDMOut) {
                SaveDPOptItems(t->pPI);
                ConvertDevmodeOut((PDEVMODE)&(t->pPI->PlotDM),
                                  (PDEVMODE)t->pPI->pPlotDMIn,
                                  (PDEVMODE)t->pPI->pPlotDMOut);
                /* Tell CPSUI the way the tree's APPLYNOW does: a result for the tree's handle,
                   which reaches DrvDocumentPropertySheets (SET_RESULT) and from there the caller
                   (Printing Preferences saves the devmode only on CPSUI_OK). 0.3.0.29 wrote
                   Result through the PROPSHEETUI_INFO pointer from INIT, which doesn't last, so
                   changes only stuck once the tree had applied. */
                if (!t->pPI->MercApplied)    /* every visited tab gets PSN_APPLY: save once */
                    MercUISaveDefault(t->pPI);
                t->pPI->MercApplied = TRUE;
                {
                    char b1[96];
                    LONG_PTR r = -99;
                    if (t->pPI->pfnCPS && t->pPI->hCPSUI)
                        r = t->pPI->pfnCPS(t->pPI->hCPS, CPSFUNC_SET_RESULT,
                                           (LPARAM)t->pPI->hCPSUI, (LPARAM)CPSUI_OK);
                    MercUITrace("tab PSN_APPLY: SET_RESULT returned %ld, out: %s", (long)r,
                                MercUIDmInfo(t->pPI->pPlotDMOut, b1, sizeof(b1)));
                }
            }
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, PSNRET_NOERROR);
            return TRUE;
        case LVN_ITEMCHANGED:
            if (nm->idFrom == IDC_PENLIST && (((LPNMLISTVIEW)lParam)->uChanged & LVIF_STATE) && !t->Loading) {
                MSET s;
                MercUIGet(t->pPI, &s);
                t->Loading++;
                PenShowSel(hDlg, &s);
                t->Loading--;
            }
            break;
        case NM_DBLCLK:
            if (nm->idFrom == IDC_PENLIST && ((LPNMITEMACTIVATE)lParam)->iItem >= 0 &&
                ((LPNMITEMACTIVATE)lParam)->iSubItem != 1)
                PenPickColour(t, hDlg);     /* (the swatch already opened it on the first click) */
            break;
        case NM_CLICK:
            if (nm->idFrom == IDC_PENLIST && ((LPNMITEMACTIVATE)lParam)->iItem >= 0 &&
                ((LPNMITEMACTIVATE)lParam)->iSubItem == 1)
                PenPickColour(t, hDlg);     /* a click on the swatch */
            break;
        case NM_CUSTOMDRAW:
            if (nm->idFrom == IDC_PENLIST) {
                SetWindowLongPtr(hDlg, DWLP_MSGRESULT, PenCustomDraw(hDlg, (LPNMLVCUSTOMDRAW)lParam));
                return TRUE;
            }
            break;
        case UDN_DELTAPOS:
            if (nm->idFrom == IDC_PITCH_SPIN) {
                PitchSpin(t, hDlg, (LPNMUPDOWN)lParam);
                SetWindowLongPtr(hDlg, DWLP_MSGRESULT, TRUE);   /* we moved it */
                return TRUE;
            }
            break;
        }
        break;
    }
    return FALSE;
}


static void FillPage(PROPSHEETPAGEW *psp, PPRINTERINFO pPI, WORD id)
{
    ZeroMemory(psp, sizeof(*psp));
    psp->dwSize      = sizeof(*psp);
    psp->dwFlags     = PSP_DEFAULT;
    psp->hInstance   = (HINSTANCE)hPlotUIModule;
    psp->pszTemplate = MAKEINTRESOURCEW(id);
    psp->pfnDlgProc  = MercTabProc;
    psp->lParam      = (LPARAM)pPI;
}

/* As GL358, Raster Setting is there only in Black & White mode and Stamp Parameter only in Stamp
   mode, each last of the Mercury tabs as in GL358's sheet: when the mode changes CPSUI deletes the
   page or adds it again. A page added while the dialog is open goes at the very end of the sheet
   (after the Advanced tree) whatever position is asked for; it is back in place at the next open. */
static BOOL PageShown(const MSET *s, WORD id)
{
    return id == IDD_MERC_RASTER ? s->Mode == MERC_MODE_BW :
           id == IDD_MERC_STAMP  ? s->Mode == MERC_MODE_STAMP : TRUE;
}

static void SyncOnePage(PPRINTERINFO pPI, const MSET *s, WORD id, HANDLE *ph)
{
    BOOL show = PageShown(s, id);

    if (show && !*ph) {
        PROPSHEETPAGEW psp;
        INSERTPSUIPAGE_INFO ins;
        LONG_PTR h;
        FillPage(&psp, pPI, id);
        ZeroMemory(&ins, sizeof(ins));
        ins.cbSize  = sizeof(ins);
        ins.Type    = PSUIPAGEINSERT_PROPSHEETPAGE;
        ins.Mode    = INSPSUIPAGE_MODE_BEFORE;
        ins.dwData1 = (ULONG_PTR)&psp;
        h = pPI->pfnCPS(pPI->hCPS, CPSFUNC_INSERT_PSUIPAGE, (LPARAM)pPI->hMercPaper, (LPARAM)&ins);
        if (h > 0)
            *ph = (HANDLE)h;
    } else if (!show && *ph) {
        if (pPI->pfnCPS(pPI->hCPS, CPSFUNC_DELETE_HCOMPROPSHEET, (LPARAM)*ph, 0) > 0)
            *ph = NULL;
    }
}

static void SyncModePages(PPRINTERINFO pPI)
{
    MSET s;

    if (!pPI || !pPI->pfnCPS || !pPI->hCPS || !pPI->hMercPaper)
        return;
    MercUIGet(pPI, &s);
    SyncOnePage(pPI, &s, IDD_MERC_RASTER, &pPI->hMercRaster);   /* delete first, then insert */
    SyncOnePage(pPI, &s, IDD_MERC_STAMP, &pPI->hMercStamp);
    SyncOnePage(pPI, &s, IDD_MERC_RASTER, &pPI->hMercRaster);
}

VOID MercUIAddPages(PPRINTERINFO pPI, PPROPSHEETUI_INFO pPSUIInfo)
{
    static const WORD Pages[] = {
        IDD_MERC_OPTION, IDD_MERC_PEN, IDD_MERC_ADVANCE, IDD_MERC_PAPER, IDD_MERC_RASTER, IDD_MERC_STAMP
    };                                      /* GL358's order: the mode's own tab comes last */
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_UPDOWN_CLASS };
    PROPSHEETPAGEW psp;
    MSET s;
    LONG_PTR h;
    UINT i;

    InitCommonControlsEx(&icc);
    pPI->pfnCPS = pPSUIInfo->pfnComPropSheet;
    pPI->hCPS   = pPSUIInfo->hComPropSheet;
    pPI->hMercAdvance = pPI->hMercRaster = pPI->hMercStamp = pPI->hMercPaper = NULL;
    MercUIGet(pPI, &s);
    for (i = 0; i < COUNTOF(Pages); i++) {
        if (!PageShown(&s, Pages[i]))
            continue;
        FillPage(&psp, pPI, Pages[i]);
        h = pPSUIInfo->pfnComPropSheet(pPSUIInfo->hComPropSheet, CPSFUNC_ADD_PROPSHEETPAGE, (LPARAM)&psp, 0);
        if (h > 0 && Pages[i] == IDD_MERC_ADVANCE) pPI->hMercAdvance = (HANDLE)h;
        if (h > 0 && Pages[i] == IDD_MERC_RASTER)  pPI->hMercRaster = (HANDLE)h;
        if (h > 0 && Pages[i] == IDD_MERC_STAMP)   pPI->hMercStamp = (HANDLE)h;
        if (h > 0 && Pages[i] == IDD_MERC_PAPER)   pPI->hMercPaper = (HANDLE)h;
    }
}
