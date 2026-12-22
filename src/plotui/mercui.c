/*
 * mercui.c - Open-GCCLaser: the Mercury settings tree in Printing Preferences (and in an
 * application's printer Properties).
 *
 * Every Mercury setting is an OPTITEM in the common property sheet tree. The values live in the
 * private DEVMODE (PLOTDEVMODE.merc, see mercset.h), so they are saved with Printing Preferences and
 * travel with each job. "Settings from: mercury.ini" clears the block, and the driver then reads
 * MERCURY.INI as before. Changing any other item switches the source back to "these settings".
 *
 * Each item's UserData is a MUIITEM allocated here (ptrinfo.c frees every UserData).
 */
#include "precomp.h"
#pragma hdrstop

#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "mercui.h"

extern HMODULE  hPlotUIModule;

#define MUI_MAGIC       0x3149554DUL        /* 'MUI1' */
#define MUI_MAXPARAM    8

enum {
    K_HDR, K_LIST, K_UD
};

enum {
    ID_NONE = 0,
    ID_SOURCE,
    ID_DPI, ID_PPI, ID_MODE, ID_POSITION, ID_MIRROR, ID_RUNWAY, ID_VECTOR,
    ID_HALFTONE, ID_MATRIX, ID_PATTERN, ID_DIFFUSION, ID_CONTRAST, ID_THRESHOLD,
    ID_PITCH,
    ID_ROTARY, ID_ROTDIA, ID_ROTOFF, ID_ROTPAGE,
    ID_INVERT, ID_BOTTOMUP, ID_ENHANCE, ID_ROTWIDTH, ID_CLUSTER, ID_CLUSTDIST, ID_SCALEX, ID_SCALEY,
    ID_LENMAX, ID_MACHOFF,
    ID_SHOULDER = 100,                      /* + 0..15 */
    ID_PEN      = 200                       /* + pen * PF_COUNT + PF_* */
};

#define PF_SPEED    0
#define PF_POWER    1
#define PF_RASTER   2
#define PF_VECTOR   3
#define PF_RAMP     4
#define PF_COUNT    5

typedef struct _MUIITEM {
    DWORD       Magic;
    int         Id;
    OPTTYPE     ot;
    OPTPARAM    op[MUI_MAXPARAM];
    WCHAR       Name[64];
    int         Pen;                        /* pen headers: 1..16 */
    LONG        Exact;                      /* ID_ROTWIDTH: the width in 0.001 mm while Sel still shows it */
} MUIITEM, *PMUIITEM;

static PCWSTR NoYes[]      = { L"No", L"Yes", NULL };
static PCWSTR Source[]     = { L"These settings", L"mercury.ini (driver folder)", NULL };
static PCWSTR Dpis[]       = { L"200", L"250", L"300", L"500", L"600", L"1000", NULL };
static const int DpiVal[]  = { 200, 250, 300, 500, 600, 1000 };
static PCWSTR Modes[]      = { L"Black & White", L"Manual Color Fill", L"3D", L"Stamp", NULL };   /* = MERC_MODE_* */
static PCWSTR Positions[]  = { L"Home", L"Without Home", L"Relative", L"Center", NULL };
static PCWSTR Vectors[]    = { L"Normal", L"All Raster", L"Vector Sorting", L"Optimization Sorting", NULL };
static PCWSTR Halftones[]  = { L"Dithering", L"Error Diffusion", L"Threshold", NULL };
static PCWSTR Patterns[]   = { L"Dot", L"Bayer", L"Corner", NULL };
static PCWSTR Diffusions[] = { L"Floyd-Steinberg", L"Stucki", L"Jarvis", NULL };

static PCWSTR PenColour[MERC_PEN_COUNT] = {
    L"black", L"red", L"green", L"yellow", L"blue", L"magenta", L"cyan", L"light red",
    L"light green", L"light yellow", L"light blue", L"light magenta", L"light cyan", L"grey",
    L"teal", L"olive"
};

typedef struct _MSPEC {
    BYTE        Level;
    BYTE        Kind;
    BYTE        Collapse;
    int         Id;
    PCWSTR      Name;
    PCWSTR     *List;                       /* K_LIST */
    int         Lo, Hi;                     /* K_UD */
    PCWSTR      Unit;                       /* K_UD */
} MSPEC;

/* Fixed items; the shoulder levels and the 16 pens are generated after "Stamp" / "Pens". */
static const MSPEC Spec[] = {
    { 0, K_HDR,  0, ID_NONE,      L"Mercury laser",               NULL,       0, 0,     NULL },
    { 1, K_LIST, 0, ID_SOURCE,    L"Settings from",               Source,     0, 0,     NULL },
    { 1, K_HDR,  0, ID_NONE,      L"Job",                         NULL,       0, 0,     NULL },
    { 2, K_LIST, 0, ID_DPI,       L"Resolution (DPI)",            Dpis,       0, 0,     NULL },
    { 2, K_UD,   0, ID_PPI,       L"PPI (0 = Auto)",              NULL,       0, 1500,  L"PPI" },
    { 2, K_LIST, 0, ID_MODE,      L"Mode",                        Modes,      0, 0,     NULL },
    { 2, K_LIST, 0, ID_POSITION,  L"Position",                    Positions,  0, 0,     NULL },
    { 2, K_LIST, 0, ID_MIRROR,    L"Mirror",                      NoYes,      0, 0,     NULL },
    { 2, K_LIST, 0, ID_BOTTOMUP,  L"Bottom up",                   NoYes,      0, 0,     NULL },
    { 2, K_LIST, 0, ID_RUNWAY,    L"Use acceleration area",       NoYes,      0, 0,     NULL },
    { 2, K_LIST, 0, ID_VECTOR,    L"Vector function",             Vectors,    0, 0,     NULL },
    { 2, K_LIST, 0, ID_CLUSTER,   L"Cluster",                     NoYes,      0, 0,     NULL },
    { 2, K_UD,   0, ID_CLUSTDIST, L"Cluster distance",            NULL,       1, 6350,  L"x 0.1 mm" },
    { 2, K_UD,   0, ID_SCALEX,    L"Scaling X",                   NULL,    -MERC_SCALE_MAX, MERC_SCALE_MAX, L"/ 1000" },
    { 2, K_UD,   0, ID_SCALEY,    L"Scaling Y",                   NULL,    -MERC_SCALE_MAX, MERC_SCALE_MAX, L"/ 1000" },
    { 1, K_HDR,  0, ID_NONE,      L"Raster (Black & White)",      NULL,       0, 0,     NULL },
    { 2, K_LIST, 0, ID_HALFTONE,  L"Halftone",                    Halftones,  0, 0,     NULL },
    { 2, K_UD,   0, ID_MATRIX,    L"Dithering matrix",            NULL,       2, 8,     L"x n" },
    { 2, K_LIST, 0, ID_PATTERN,   L"Pattern type",                Patterns,   0, 0,     NULL },
    { 2, K_LIST, 0, ID_ENHANCE,   L"Enhance (dithering)",         NoYes,      0, 0,     NULL },
    { 2, K_LIST, 0, ID_DIFFUSION, L"Diffusion type",              Diffusions, 0, 0,     NULL },
    { 2, K_UD,   0, ID_CONTRAST,  L"Contrast",                    NULL,    -255, 255,   L"" },
    { 2, K_UD,   0, ID_THRESHOLD, L"Threshold (Threshold only)",  NULL,       0, 256,   L"" },
    { 2, K_LIST, 0, ID_INVERT,    L"Invert",                      NoYes,      0, 0,     NULL },
    { 1, K_HDR,  0, ID_NONE,      L"Stamp",                       NULL,       0, 0,     NULL },
    { 2, K_UD,   0, ID_PITCH,     L"Pitch",                       NULL,       1, 30000, L"\x00B5m" },
    { 1, K_HDR,  0, ID_NONE,      L"Rotary fixture",              NULL,       0, 0,     NULL },
    { 2, K_LIST, 0, ID_ROTARY,    L"Rotary fixture",              NoYes,      0, 0,     NULL },
    { 2, K_UD,   0, ID_ROTDIA,    L"Diameter",                    NULL,     100, 30000, L"x 0.01 mm" },
    { 2, K_UD,   0, ID_ROTOFF,    L"Offset",                      NULL,       0, 30000, L"x 0.01 mm" },
    /* x 0.1 mm: an up-down range must fit in 16 bits (x 0.01 mm, 1000 mm = 100000 pinned it at 10 mm) */
    { 2, K_UD,   0, ID_ROTWIDTH,  L"Field width",                 NULL,     100, 10000, L"x 0.1 mm" },
    { 2, K_LIST, 0, ID_ROTPAGE,   L"Page: field width \x00D7 \x03C0 \x00D7 diameter", NoYes, 0, 0, NULL },
    { 1, K_HDR,  1, ID_NONE,      L"Machine origin (GL358_MER.ini [MACHINE])", NULL, 0, 0, NULL },
    { 2, K_UD,   0, ID_LENMAX,    L"LEN_MAX",                     NULL,       0, 1000,  L"mm" },
    { 2, K_UD,   0, ID_MACHOFF,   L"OFFSET",                      NULL,       0, 30000, L"\x00B5m" },
    { 1, K_HDR,  0, ID_NONE,      L"Pens",                        NULL,       0, 0,     NULL },
};

#define SPEC_COUNT      (sizeof(Spec) / sizeof(Spec[0]))
#define IDX_AFTER_PITCH 26                  /* shoulder header goes before Spec[26] ("Rotary fixture") */
#define ITEM_COUNT      (SPEC_COUNT + 1 + 16 + MERC_PEN_COUNT * (1 + PF_COUNT))

static const MSPEC ShoulderHdr = { 2, K_HDR, 1, ID_NONE, L"Shoulder level curve", NULL, 0, 0, NULL };


BOOL MercUIIsMercury(PPRINTERINFO pPI)
{
    PPLOTGPC pPlotGPC = pPI ? pPI->pPlotGPC : NULL;

    return pPlotGPC && pPlotGPC->Forms.pData && pPlotGPC->Forms.Count &&
           !strncmp(((PFORMSRC)pPlotGPC->Forms.pData)->Name, "Mercury", 7);
}


static PMUIITEM MuiOf(POPTITEM pOI)
{
    PMUIITEM p = pOI ? (PMUIITEM)pOI->UserData : NULL;

    return (p && p->Magic == MUI_MAGIC) ? p : NULL;
}


static int ListIndex(const int *v, int n, int x)
{
    int i;

    for (i = 0; i < n; i++)
        if (v[i] == x)
            return i;
    return 3;                               /* 500 DPI */
}


static LONG GetVal(const MSET *s, int id)
{
    if (id >= ID_PEN) {
        const MPEN *p = &s->Pen[(id - ID_PEN) / PF_COUNT];
        switch ((id - ID_PEN) % PF_COUNT) {
        case PF_SPEED:  return p->Speed;
        case PF_POWER:  return p->Power;
        case PF_RASTER: return p->Raster;
        case PF_VECTOR: return p->Vector;
        default:        return p->Ramp;
        }
    }
    if (id >= ID_SHOULDER)
        return s->Shoulder[id - ID_SHOULDER];

    switch (id) {
    case ID_DPI:       return ListIndex(DpiVal, 6, s->Dpi);
    case ID_PPI:       return s->Ppi;
    case ID_MODE:      return s->Mode;
    case ID_POSITION:  return s->Position;     /* list = MERC_POS_*: Home, Without Home, Relative, Center */
    case ID_MIRROR:    return s->Mirror;
    case ID_RUNWAY:    return s->UseRunway;
    case ID_VECTOR:    return s->VectorMode;
    case ID_HALFTONE:  return !s->Dither ? 2 : s->Diffusion ? 1 : 0;
    case ID_MATRIX:    return s->Matrix;
    case ID_PATTERN:   return s->Pattern;
    case ID_DIFFUSION: return s->Diffusion ? s->Diffusion - 1 : 0;
    case ID_CONTRAST:  return s->Contrast;
    case ID_THRESHOLD: return s->Threshold;
    case ID_PITCH:     return s->Pitch;
    case ID_ROTARY:    return s->Rotary;
    case ID_ROTDIA:    return (s->RotaryDia + 5) / 10;
    case ID_ROTOFF:    return (s->RotaryOff + 5) / 10;
    case ID_ROTPAGE:   return s->RotaryPage;
    case ID_ROTWIDTH:  return (s->RotaryWidth + 50) / 100;
    case ID_INVERT:    return s->Invert;
    case ID_BOTTOMUP:  return s->BottomUp;
    case ID_ENHANCE:   return s->Enhance;
    case ID_CLUSTER:   return s->Cluster;
    case ID_CLUSTDIST: return (s->ClusterDist + 50) / 100;
    case ID_SCALEX:    return s->ScaleX;
    case ID_SCALEY:    return s->ScaleY;
    case ID_LENMAX:    return s->LenMax;
    case ID_MACHOFF:   return s->MachOff;
    }
    return 0;
}


/* Halftone and Diffusion type share MSET fields, so Save sets them in a fixed order. */
static void SetVal(MSET *s, int id, LONG v, LONG halftone)
{
    if (id >= ID_PEN) {
        MPEN *p = &s->Pen[(id - ID_PEN) / PF_COUNT];
        switch ((id - ID_PEN) % PF_COUNT) {
        case PF_SPEED:  p->Speed  = v; break;
        case PF_POWER:  p->Power  = v; break;
        case PF_RASTER: p->Raster = v; break;
        case PF_VECTOR: p->Vector = v; break;
        default:        p->Ramp   = v; break;
        }
        return;
    }
    if (id >= ID_SHOULDER) {
        s->Shoulder[id - ID_SHOULDER] = v;
        return;
    }

    switch (id) {
    case ID_DPI:       s->Dpi = DpiVal[(v >= 0 && v < 6) ? v : 3]; break;
    case ID_PPI:       s->Ppi = v; break;
    case ID_MODE:      s->Mode = (v >= MERC_MODE_BW && v <= MERC_MODE_STAMP) ? v : MERC_MODE_BW; break;
    case ID_POSITION:  s->Position = v; break;   /* MercClampSettings checks it */
    case ID_MIRROR:    s->Mirror = v; break;
    case ID_RUNWAY:    s->UseRunway = v; break;
    case ID_VECTOR:    s->VectorMode = v; break;
    case ID_HALFTONE:  s->Dither = (v != 2); if (v != 1) s->Diffusion = 0; break;
    case ID_MATRIX:    s->Matrix = v; break;
    case ID_PATTERN:   s->Pattern = v; break;
    case ID_DIFFUSION: if (halftone == 1) s->Diffusion = v + 1; break;
    case ID_CONTRAST:  s->Contrast = v; break;
    case ID_THRESHOLD: s->Threshold = v; break;
    case ID_PITCH:     s->Pitch = v; break;
    case ID_ROTARY:    s->Rotary = v; break;
    case ID_ROTDIA:    s->RotaryDia = v * 10; break;
    case ID_ROTOFF:    s->RotaryOff = v * 10; break;
    case ID_ROTPAGE:   s->RotaryPage = v; break;
    case ID_ROTWIDTH:  s->RotaryWidth = v * 100; break;
    case ID_INVERT:    s->Invert = v; break;
    case ID_BOTTOMUP:  s->BottomUp = v; break;
    case ID_ENHANCE:   s->Enhance = v; break;
    case ID_CLUSTER:   s->Cluster = v; break;
    case ID_CLUSTDIST: s->ClusterDist = v * 100; break;
    case ID_SCALEX:    s->ScaleX = v; break;
    case ID_SCALEY:    s->ScaleY = v; break;
    case ID_LENMAX:    s->LenMax = v; break;
    case ID_MACHOFF:   s->MachOff = v; break;
    }
}


/* The settings the tree starts from: the devmode's, else MERCURY.INI's. */
static void CurrentSettings(PPRINTERINFO pPI, MSET *s, BOOL *pFromIni)
{
    MERCDM *m = &(pPI->PlotDM.merc);

    if (m->Magic == MERCDM_MAGIC && m->Size == sizeof(MSET)) {
        *s = m->S;
        *pFromIni = FALSE;
    } else {
        MercLoadSettings(s, hPlotUIModule);
        *pFromIni = TRUE;
    }
}


static BOOL FillItem(POPTITEM pOI, const MSPEC *sp, int id, PCWSTR name, LONG sel)
{
    PMUIITEM p;
    UINT n = 0;

    ZeroMemory(pOI, sizeof(OPTITEM));
    pOI->cbSize = sizeof(OPTITEM);
    pOI->Level  = sp->Level;
    pOI->Flags  = (sp->Collapse ? OPTIF_COLLAPSE : 0);

    if (!(p = (PMUIITEM)LocalAlloc(LPTR, sizeof(MUIITEM))))
        return FALSE;
    p->Magic = MUI_MAGIC;
    p->Id    = id;
    StringCchCopyW(p->Name, CCHOF(p->Name), name);
    pOI->UserData = (ULONG_PTR)p;
    pOI->pName    = p->Name;

    if (sp->Kind == K_HDR)
        return TRUE;                        /* pOptType NULL: a header */

    pOI->Flags |= OPTIF_CALLBACK;
    pOI->Sel    = sel;
    p->ot.cbSize    = sizeof(OPTTYPE);
    p->ot.pOptParam = p->op;

    if (sp->Kind == K_LIST) {
        p->ot.Type = TVOT_LISTBOX;
        while (sp->List[n] && n < MUI_MAXPARAM) {
            p->op[n].cbSize = sizeof(OPTPARAM);
            p->op[n].pData  = (LPTSTR)sp->List[n];
            p->op[n].IconID = IDI_CPSUI_EMPTY;
            n++;
        }
        p->ot.Count = (WORD)n;
        if (sel < 0 || sel >= (LONG)n)
            pOI->Sel = 0;
    } else {
        p->ot.Type  = TVOT_UDARROW;
        p->ot.Count = 2;
        p->op[0].cbSize = sizeof(OPTPARAM);
        p->op[0].pData  = (LPTSTR)sp->Unit;
        p->op[0].IconID = IDI_CPSUI_EMPTY;
        p->op[1].cbSize = sizeof(OPTPARAM);
        p->op[1].IconID = (ULONG_PTR)(LONG_PTR)sp->Lo;
        p->op[1].lParam = (LPARAM)sp->Hi;
        if (sel < sp->Lo) pOI->Sel = sp->Lo;
        if (sel > sp->Hi) pOI->Sel = sp->Hi;
    }
    pOI->pOptType = &p->ot;
    return TRUE;
}


static VOID PenHdrName(PWSTR name, size_t cch, UINT k, const MPEN *p)
{
    if (p->R == MercDefPenRGB[k][0] && p->G == MercDefPenRGB[k][1] && p->B == MercDefPenRGB[k][2])
        StringCchPrintfW(name, cch, L"Pen %u (%s)", k + 1, PenColour[k]);
    else
        StringCchPrintfW(name, cch, L"Pen %u (R%u G%u B%u)", k + 1, p->R, p->G, p->B);
}


UINT MercUICreateItems(PPRINTERINFO pPI, POPTITEM pOI)
{
    static const MSPEC PenHdr   = { 2, K_HDR,  1, ID_NONE, NULL, NULL,  0, 0,    NULL };
    static const MSPEC PenSpeed = { 3, K_UD,   0, 0,       NULL, NULL,  1, 1000, L"x 0.1 %" };
    static const MSPEC PenPower = { 3, K_UD,   0, 0,       NULL, NULL,  0, 100,  L"%" };
    static const MSPEC PenOnOff = { 3, K_LIST, 0, 0,       NULL, NoYes, 0, 0,    NULL };
    static const MSPEC Level    = { 3, K_UD,   0, 0,       NULL, NULL,  0, 100,  L"%" };
    POPTITEM pFirst = pOI;
    MSET s;
    BOOL fromIni;
    WCHAR name[64];
    UINT i, k;

    if (!pOI)
        return ITEM_COUNT;

    CurrentSettings(pPI, &s, &fromIni);

    for (i = 0; i < SPEC_COUNT; i++) {
        if (i == IDX_AFTER_PITCH) {
            FillItem(pOI++, &ShoulderHdr, ID_NONE, ShoulderHdr.Name, 0);
            for (k = 0; k < 16; k++) {
                StringCchPrintfW(name, CCHOF(name), L"Level %u", k + 1);
                FillItem(pOI++, &Level, ID_SHOULDER + k, name, s.Shoulder[k]);
            }
        }
        FillItem(pOI, &Spec[i], Spec[i].Id, Spec[i].Name,
                 Spec[i].Id == ID_SOURCE ? (LONG)fromIni : GetVal(&s, Spec[i].Id));
        if (Spec[i].Id == ID_ROTWIDTH && MuiOf(pOI))
            MuiOf(pOI)->Exact = s.RotaryWidth;
        pOI++;
    }

    for (k = 0; k < MERC_PEN_COUNT; k++) {
        const MPEN *p = &s.Pen[k];
        int id = ID_PEN + k * PF_COUNT;

        PenHdrName(name, CCHOF(name), k, p);
        FillItem(pOI, &PenHdr, ID_NONE, name, 0);
        if (MuiOf(pOI))
            MuiOf(pOI)->Pen = k + 1;
        pOI++;
        FillItem(pOI++, &PenSpeed, id + PF_SPEED,  L"Speed",                   p->Speed);
        FillItem(pOI++, &PenPower, id + PF_POWER,  L"Power (0 = pen off)",     p->Power);
        FillItem(pOI++, &PenOnOff, id + PF_RASTER, L"Raster (engrave fills)",  p->Raster);
        FillItem(pOI++, &PenOnOff, id + PF_VECTOR, L"Vector (cut hairlines)",  p->Vector);
        FillItem(pOI++, &PenOnOff, id + PF_RAMP,   L"Ramp",                    p->Ramp);
    }

    return (UINT)(pOI - pFirst);
}


static POPTITEM FindId(PPRINTERINFO pPI, int id)
{
    POPTITEM pOI = pPI->pOptItem;
    UINT n = pPI->cOptItem;
    PMUIITEM p;

    for (; n--; pOI++)
        if ((p = MuiOf(pOI)) && p->Id == id)
            return pOI;
    return NULL;
}


/* Back to mercury.ini: show what the driver will use. */
static VOID ShowIni(PPRINTERINFO pPI)
{
    POPTITEM pOI;
    PMUIITEM p;
    MSET s;
    UINT n;

    MercLoadSettings(&s, hPlotUIModule);
    for (pOI = pPI->pOptItem, n = pPI->cOptItem; n--; pOI++)
        if ((p = MuiOf(pOI)) && p->Id != ID_NONE && p->Id != ID_SOURCE) {
            pOI->Sel    = GetVal(&s, p->Id);
            pOI->Flags |= OPTIF_CHANGED;
            if (p->Id == ID_ROTWIDTH)
                p->Exact = s.RotaryWidth;
        }
}


BOOL MercUISourceIsIni(PPRINTERINFO pPI)
{
    POPTITEM pSrc = FindId(pPI, ID_SOURCE);

    return pSrc && pSrc->Sel == 1;
}


VOID MercUISetSource(PPRINTERINFO pPI, BOOL fromIni)
{
    POPTITEM pSrc = FindId(pPI, ID_SOURCE);

    if (!pSrc || pSrc->Sel == (LONG)fromIni)
        return;
    pSrc->Sel    = fromIni;
    pSrc->Flags |= OPTIF_CHANGED;
    if (fromIni)
        ShowIni(pPI);
}


/* The tree's Diffusion type choice, kept while the halftone isn't error diffusion. */
LONG MercUIDiffusionSel(PPRINTERINFO pPI)
{
    POPTITEM pOI = FindId(pPI, ID_DIFFUSION);

    return pOI ? pOI->Sel : 0;
}


LONG MercUICallBack(PPRINTERINFO pPI, PCPSUICBPARAM pCB)
{
    PMUIITEM p = MuiOf(pCB->pCurItem);
    POPTITEM pSrc, pOI;
    UINT n;

    if (pCB->Reason == CPSUICB_REASON_SETACTIVE) {
        /* the tree is coming to the front: show what the tabs changed (MercUIPut flagged it) */
        for (pOI = pPI->pOptItem, n = pPI->cOptItem; n--; pOI++)
            if (MuiOf(pOI) && (pOI->Flags & OPTIF_CHANGED))
                return CPSUICB_ACTION_OPTIF_CHANGED;
        return CPSUICB_ACTION_NONE;
    }
    if (pCB->Reason != CPSUICB_REASON_SEL_CHANGED || !p || p->Id == ID_NONE)
        return CPSUICB_ACTION_NONE;
    if (!(pSrc = FindId(pPI, ID_SOURCE)))
        return CPSUICB_ACTION_NONE;

    if (p->Id == ID_SOURCE) {
        if (pSrc->Sel != 1)
            return CPSUICB_ACTION_NONE;
        ShowIni(pPI);
        return CPSUICB_ACTION_OPTIF_CHANGED;
    }

    if (pSrc->Sel == 0)
        return CPSUICB_ACTION_NONE;
    pSrc->Sel    = 0;                       /* an edited value means "these settings" */
    pSrc->Flags |= OPTIF_CHANGED;
    return CPSUICB_ACTION_OPTIF_CHANGED;
}


/* The settings as the tree's items stand now (the tabs read them here). */
static VOID ItemsToSettings(PPRINTERINFO pPI, MSET *s)
{
    POPTITEM pOI;
    PMUIITEM p;
    BOOL fromIni;
    LONG halftone;
    UINT n;

    CurrentSettings(pPI, s, &fromIni);      /* keeps what the tree doesn't show (pen colours, park point) */
    if (!fromIni && MercUISourceIsIni(pPI))
        MercLoadSettings(s, hPlotUIModule); /* switched to mercury.ini in this dialog: its colours too */
    pOI = FindId(pPI, ID_HALFTONE);
    halftone = pOI ? pOI->Sel : 0;
    for (pOI = pPI->pOptItem, n = pPI->cOptItem; n--; pOI++)
        if ((p = MuiOf(pOI)) && p->Id != ID_NONE && p->Id != ID_SOURCE && p->Id != ID_DIFFUSION) {
            if (p->Id == ID_ROTWIDTH && p->Exact && pOI->Sel == (p->Exact + 50) / 100)
                s->RotaryWidth = p->Exact;      /* not edited in the tree: keep the exact width */
            else
                SetVal(s, p->Id, pOI->Sel, halftone);
        }
    if ((pOI = FindId(pPI, ID_DIFFUSION)) != NULL)
        SetVal(s, ID_DIFFUSION, pOI->Sel, halftone);
    MercClampSettings(s);
}


VOID MercUIGet(PPRINTERINFO pPI, MSET *s)
{
    ItemsToSettings(pPI, s);
}


/* A tab changed s: move it into the tree's items. Changed items are flagged OPTIF_CHANGED, and the
   tree shows them when it next comes to the front (MercUICallBack, CPSUICB_REASON_SETACTIVE). */
VOID MercUIPut(PPRINTERINFO pPI, const MSET *s)
{
    POPTITEM pOI, pSrc;
    PMUIITEM p;
    MSET c = *s;
    BOOL changed = FALSE;
    LONG v;
    UINT n;

    MercClampSettings(&c);
    for (pOI = pPI->pOptItem, n = pPI->cOptItem; n--; pOI++) {
        if (!(p = MuiOf(pOI)) || p->Id == ID_NONE || p->Id == ID_SOURCE)
            continue;
        if (p->Id == ID_DIFFUSION && !c.Diffusion)
            continue;                       /* not error diffusion: the type keeps its last choice */
        v = GetVal(&c, p->Id);
        if (p->Id == ID_ROTWIDTH)
            p->Exact = c.RotaryWidth;
        if (p->ot.Type == TVOT_UDARROW) {
            LONG lo = (LONG)(LONG_PTR)p->op[1].IconID, hi = (LONG)p->op[1].lParam;
            if (v < lo) v = lo;
            if (v > hi) v = hi;
        }
        if (pOI->Sel != v) {
            pOI->Sel    = v;
            pOI->Flags |= OPTIF_CHANGED;
            changed = TRUE;
        }
    }
    if (changed && (pSrc = FindId(pPI, ID_SOURCE)) != NULL && pSrc->Sel != 0) {
        pSrc->Sel    = 0;                   /* an edited value means "these settings" */
        pSrc->Flags |= OPTIF_CHANGED;
    }
}


/* The Pen tab changed pen k's colour. Colours aren't tree items, so they go straight into the working
   devmode's block (made from MERCURY.INI first if it has none); Cancel throws the working copy away. */
VOID MercUISetPenColour(PPRINTERINFO pPI, int k, BYTE r, BYTE g, BYTE b)
{
    MERCDM *m = &(pPI->PlotDM.merc);
    POPTITEM pOI;
    PMUIITEM p;
    UINT n;

    if (k < 0 || k >= MERC_PEN_COUNT)
        return;
    if (m->Magic != MERCDM_MAGIC || m->Size != sizeof(MSET)) {
        MercLoadSettings(&m->S, hPlotUIModule);
        m->Magic = MERCDM_MAGIC;
        m->Size  = sizeof(MSET);
    }
    m->S.Pen[k].R = r;
    m->S.Pen[k].G = g;
    m->S.Pen[k].B = b;
    MercUISetSource(pPI, FALSE);            /* a colour of its own means "these settings" */
    for (pOI = pPI->pOptItem, n = pPI->cOptItem; n--; pOI++)
        if ((p = MuiOf(pOI)) && p->Pen == k + 1) {
            PenHdrName(p->Name, CCHOF(p->Name), (UINT)k, &m->S.Pen[k]);
            pOI->Flags |= OPTIF_CHANGED;
        }
}


VOID MercUISave(PPRINTERINFO pPI)
{
    MERCDM *m = &(pPI->PlotDM.merc);
    POPTITEM pSrc;
    MSET s;

    if (!(pSrc = FindId(pPI, ID_SOURCE)))
        return;
    if (pSrc->Sel == 1) {
        ZeroMemory(m, sizeof(*m));          /* the driver reads MERCURY.INI */
        return;
    }

    ItemsToSettings(pPI, &s);
    m->Magic = MERCDM_MAGIC;
    m->Size  = sizeof(MSET);
    m->S     = s;
}


/* Opt-in trace of the dialog's life, for programs whose settings don't stick: writes only if
   %TEMP%\ogl-ui.log exists (the dialog runs as the user, often in splwow64 for 32-bit programs). */
VOID MercUITrace(const char *fmt, ...)
{
    char buf[600];
    WCHAR path[MAX_PATH], exe[MAX_PATH], *b;
    va_list ap;
    HANDLE h;
    DWORD n;
    int len;

    if (!GetTempPathW(MAX_PATH - 16, path))
        return;
    wcscat_s(path, MAX_PATH, L"ogl-ui.log");
    h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;
    exe[0] = 0;
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    b = wcsrchr(exe, L'\\');
    len = _snprintf_s(buf, sizeof(buf), _TRUNCATE, "[%lu %ls %lu] ", GetCurrentProcessId(), b ? b + 1 : exe, GetTickCount());
    if (len < 0) len = 0;
    va_start(ap, fmt);
    _vsnprintf_s(buf + len, sizeof(buf) - len - 2, _TRUNCATE, fmt, ap);
    va_end(ap);
    strcat_s(buf, sizeof(buf), "\r\n");
    WriteFile(h, buf, (DWORD)strlen(buf), &n, NULL);
    CloseHandle(h);
}

/* "merc=ok pen1 34%/12.3" for a devmode, for the trace */
const char *MercUIDmInfo(const VOID *pv, char *buf, size_t cb)
{
    const DEVMODEW *dm = (const DEVMODEW *)pv;
    const MERCDM *m;
    size_t off = offsetof(PLOTDEVMODE, merc) - sizeof(DEVMODEW);

    if (!dm)
        return "null";
    if (dm->dmDriverExtra < off + sizeof(MERCDM)) {
        _snprintf_s(buf, cb, _TRUNCATE, "size %u extra %u (no room for merc)", dm->dmSize, dm->dmDriverExtra);
        return buf;
    }
    m = (const MERCDM *)((const BYTE *)dm + dm->dmSize + off);
    if (m->Magic != MERCDM_MAGIC || m->Size != sizeof(MSET))
        _snprintf_s(buf, cb, _TRUNCATE, "size %u extra %u merc=none(ini)", dm->dmSize, dm->dmDriverExtra);
    else
        _snprintf_s(buf, cb, _TRUNCATE, "size %u extra %u merc=ok pen1 power %d speed %d", dm->dmSize, dm->dmDriverExtra,
                    m->S.Pen[0].Power, m->S.Pen[0].Speed);
    return buf;
}


/* Sticky settings, like GL358 (which kept them in its ini): OK also stores the Mercury block in the
   user's default devmode for this printer, so a change made in a program's Properties (CorelDRAW
   keeps those for the one job only) is there next time. Only the Mercury settings: the default's
   paper, orientation and copies stay as they were. */
VOID MercUISaveDefault(PPRINTERINFO pPI)
{
    MERCDM *m = &(pPI->PlotDM.merc);
    size_t off = offsetof(PLOTDEVMODE, merc) - sizeof(DEVMODEW);
    PRINTER_INFO_9W *p9 = NULL;
    PRINTER_INFO_2W *p2 = NULL;
    PRINTER_INFO_9W set;
    DEVMODEW *base = NULL, *dm = NULL;
    DWORD cb = 0, size;
    BOOL ok = FALSE;

    if (!pPI->hPrinter)                 /* m is valid, or all zero for "Settings from: mercury.ini" */
        return;
    GetPrinterW(pPI->hPrinter, 9, NULL, 0, &cb);
    if (cb && (p9 = (PRINTER_INFO_9W *)LocalAlloc(LPTR, cb)) && GetPrinterW(pPI->hPrinter, 9, (LPBYTE)p9, cb, &cb))
        base = p9->pDevMode;
    if (!base) {
        cb = 0;
        GetPrinterW(pPI->hPrinter, 2, NULL, 0, &cb);
        if (cb && (p2 = (PRINTER_INFO_2W *)LocalAlloc(LPTR, cb)) && GetPrinterW(pPI->hPrinter, 2, (LPBYTE)p2, cb, &cb))
            base = p2->pDevMode;
    }
    /* patch only a default of the current layout: the driver ignores the Mercury block of an older
       one (ValidateSetPLOTDM merges private data only when PrivID/PrivVer match) */
    if (base && (base->dmDriverExtra != PLOTDM_PRIV_SIZE ||
                 ((PPLOTDEVMODE)base)->PrivID != PLOTDM_PRIV_ID || ((PPLOTDEVMODE)base)->PrivVer != PLOTDM_PRIV_VER ||
                 base->dmSize != sizeof(DEVMODEW))) {
        MercUITrace("save default: stored default is an older layout (size %u extra %u), replacing it",
                    base->dmSize, base->dmDriverExtra);
        base = NULL;
    }
    if (base) {
        size = base->dmSize + base->dmDriverExtra;
        if ((dm = (DEVMODEW *)LocalAlloc(LPTR, size)) != NULL) {
            CopyMemory(dm, base, size);
            *(MERCDM *)((BYTE *)dm + dm->dmSize + off) = *m;
        }
    } else if (pPI->pPlotDMOut) {
        /* no default to patch: store the whole devmode from this dialog */
        size = pPI->pPlotDMOut->dm.dmSize + pPI->pPlotDMOut->dm.dmDriverExtra;
        if ((dm = (DEVMODEW *)LocalAlloc(LPTR, size)) != NULL)
            CopyMemory(dm, pPI->pPlotDMOut, size);
    }
    if (dm) {
        char b1[96], b2[96];
        set.pDevMode = dm;
        ok = SetPrinterW(pPI->hPrinter, 9, (LPBYTE)&set, 0);
        MercUITrace("save default: wrote %s", MercUIDmInfo(dm, b1, sizeof(b1)));
        cb = 0;
        GetPrinterW(pPI->hPrinter, 9, NULL, 0, &cb);
        if (p9) { LocalFree(p9); p9 = NULL; }
        if (cb && (p9 = (PRINTER_INFO_9W *)LocalAlloc(LPTR, cb)) && GetPrinterW(pPI->hPrinter, 9, (LPBYTE)p9, cb, &cb))
            MercUITrace("save default: read back %s", MercUIDmInfo(p9->pDevMode, b2, sizeof(b2)));
        base = NULL;
    }
    MercUITrace("save default: %s (base %s, error %lu)", ok ? "ok" : "FAILED",
                p2 ? "printer's" : "user's", ok ? 0 : GetLastError());
    if (dm) LocalFree(dm);
    if (p9) LocalFree(p9);
    if (p2) LocalFree(p2);
}
