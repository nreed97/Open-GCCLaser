/*
 * mercset.c - Mercury job settings: GL358 defaults, MERCURY.INI, range checks. Used by the render
 * DLL (job start) and the UI DLL (the settings tree). See mercset.h.
 */
#include <windows.h>
#include <strsafe.h>
#include <stdlib.h>
#include <wchar.h>
#include "mercset.h"

const BYTE MercDefPenRGB[MERC_PEN_COUNT][3] = {     /* GL358_MER.ini [PEN] */
    {0,0,0}, {255,0,0}, {0,255,0}, {255,255,0}, {0,0,255}, {255,0,255}, {0,255,255}, {255,128,128},
    {128,255,128}, {255,255,128}, {128,128,255}, {255,128,255}, {128,255,255}, {128,128,128},
    {0,128,128}, {128,128,0}
};

const int MercDefShoulder[16] = {                   /* GL358_MER.ini [SHOULDER] LEVEL_1..16, % */
    0, 6, 13, 19, 26, 33, 39, 46, 53, 59, 66, 73, 79, 86, 93, 100
};

/* GL358_MERUI 0x40cdb0, after a scroll: for k = 1..15, v = 100 k / len; curve > 10: (curve - 10) times
   v = v k / len + 2; curve < 10: v = 100 (16 - k) / len, (10 - curve) times v = (16 - k) v / len - 2, then
   100 - v; at most 100 each time. Integer division as GL358's (toward zero). The user's stamp1 capture
   is curve 13, length 15 exactly. */
void MercShoulderFromBars(int curve, int len, int shoulder[16])
{
    int k, i, v;

    if (len < MERC_BAR_LEN_MIN) len = MERC_BAR_LEN_MIN;
    if (len > MERC_BAR_LEN_MAX) len = MERC_BAR_LEN_MAX;
    if (curve < 0) curve = 0;
    if (curve > MERC_BAR_CURVE_MAX) curve = MERC_BAR_CURVE_MAX;
    for (k = 1; k <= 15; k++) {
        v = 100 * k / len;
        if (curve > 10) {
            for (i = 0; i < curve - 10; i++)
                if ((v = v * k / len + 2) > 100)
                    v = 100;
        } else if (curve < 10) {
            v = 100 * (16 - k) / len;
            for (i = 0; i < 10 - curve; i++)
                if ((v = (16 - k) * v / len - 2) > 100)
                    v = 100;
            v = 100 - v;
        }
        shoulder[k] = v > 100 ? 100 : v;
    }
}

BOOL MercBarsFromShoulder(const int shoulder[16], int *curve, int *len)
{
    int c, l, k, t[16];

    for (l = MERC_BAR_LEN_MAX; l >= MERC_BAR_LEN_MIN; l--)
        for (c = 0; c <= MERC_BAR_CURVE_MAX; c++) {
            MercShoulderFromBars(c, l, t);
            for (k = 1; k <= 15 && t[k] == shoulder[k]; k++)
                ;
            if (k > 15) {
                *curve = c;
                *len = l;
                return TRUE;
            }
        }
    *curve = MERC_BAR_CURVE_DEF;                        /* GL358 opens the page at 10 / 15 */
    *len = MERC_BAR_LEN_MAX;
    return FALSE;
}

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

void MercLoadSettings(MSET *s, HMODULE hMod)
{
    WCHAR ini[MAX_PATH], sec[16], buf[32];
    DWORD n;
    int i;

    s->Dpi = 500; s->Ppi = 0; s->Mode = MERC_MODE_BW; s->Position = MERC_POS_HOME;
    s->Mirror = 0; s->UseRunway = 1; s->Threshold = 128; s->Dither = 1; s->Contrast = 0; s->Matrix = 8; s->Pattern = 0; s->ParkX = 65994; s->ParkY = 5;
    s->LenMax = 24;
    s->MachOff = 1000;
    s->Rotary = 0; s->RotaryDia = 50000; s->RotaryOff = 0; s->RotaryPage = 1;
    s->BottomUp = 0; s->Invert = 0; s->Enhance = 0; s->RotaryWidth = 440000;
    s->Cluster = 0; s->ClusterDist = 10000;
    s->ScaleX = 0; s->ScaleY = 0;
    s->Pitch = 300;
    s->VectorMode = MERC_VEC_NORMAL;
    for (i = 0; i < 16; i++)
        s->Shoulder[i] = MercDefShoulder[i];
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        s->Pen[i].R = MercDefPenRGB[i][0]; s->Pen[i].G = MercDefPenRGB[i][1]; s->Pen[i].B = MercDefPenRGB[i][2];
        s->Pen[i].Speed = 500; s->Pen[i].Power = 50; s->Pen[i].Raster = 1; s->Pen[i].Vector = 1; s->Pen[i].Ramp = 1;
    }

    n = GetModuleFileNameW(hMod, ini, MAX_PATH);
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
    else if (!_wcsicmp(buf, L"COLOR"))
        s->Mode = MERC_MODE_COLOR;
    else if (!_wcsicmp(buf, L"STAMP"))
        s->Mode = MERC_MODE_STAMP;
    IniStr(L"Job", L"Position", L"HOME", buf, 32, ini);
    if (!_wcsicmp(buf, L"RELATIVE"))
        s->Position = MERC_POS_RELATIVE;
    else if (!_wcsicmp(buf, L"CENTER"))
        s->Position = MERC_POS_CENTER;
    else if (!_wcsicmp(buf, L"NOHOME"))
        s->Position = MERC_POS_NOHOME;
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
    s->RotaryWidth = GetPrivateProfileIntW(L"Rotary", L"Width", s->RotaryWidth, ini);
    s->BottomUp  = GetPrivateProfileIntW(L"Job", L"BottomUp", s->BottomUp, ini);
    s->Invert    = GetPrivateProfileIntW(L"Job", L"Invert", s->Invert, ini);
    s->Enhance   = GetPrivateProfileIntW(L"Job", L"Enhance", s->Enhance, ini);
    s->Cluster   = GetPrivateProfileIntW(L"Job", L"Cluster", s->Cluster, ini);
    s->ClusterDist = GetPrivateProfileIntW(L"Job", L"ClusterDistance", s->ClusterDist, ini);
    s->ScaleX    = GetPrivateProfileIntW(L"Job", L"ScaleX", s->ScaleX, ini);
    s->ScaleY    = GetPrivateProfileIntW(L"Job", L"ScaleY", s->ScaleY, ini);
    s->RotaryOff = GetPrivateProfileIntW(L"Rotary", L"Offset", s->RotaryOff, ini);
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        StringCchPrintfW(sec, 16, L"Pen%d", i + 1);
        s->Pen[i].Speed  = GetPrivateProfileIntW(sec, L"Speed",  s->Pen[i].Speed, ini);
        s->Pen[i].Power  = GetPrivateProfileIntW(sec, L"Power",  s->Pen[i].Power, ini);
        s->Pen[i].Raster = GetPrivateProfileIntW(sec, L"Raster", s->Pen[i].Raster, ini);
        s->Pen[i].Vector = GetPrivateProfileIntW(sec, L"Vector", s->Pen[i].Vector, ini);
        s->Pen[i].Ramp   = GetPrivateProfileIntW(sec, L"Ramp",   s->Pen[i].Ramp, ini);
        s->Pen[i].R = (BYTE)GetPrivateProfileIntW(sec, L"R", s->Pen[i].R, ini);
        s->Pen[i].G = (BYTE)GetPrivateProfileIntW(sec, L"G", s->Pen[i].G, ini);
        s->Pen[i].B = (BYTE)GetPrivateProfileIntW(sec, L"B", s->Pen[i].B, ini);
    }
    MercClampSettings(s);
}

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void MercClampSettings(MSET *s)
{
    int i;

    if (s->Dpi < 100 || s->Dpi > 1200) s->Dpi = 500;
    if (s->Ppi < 0 || s->Ppi > 1500) s->Ppi = 0;
    if (s->Mode != MERC_MODE_3D && s->Mode != MERC_MODE_STAMP && s->Mode != MERC_MODE_COLOR) s->Mode = MERC_MODE_BW;
    if (s->Position != MERC_POS_NOHOME && s->Position != MERC_POS_RELATIVE && s->Position != MERC_POS_CENTER)
        s->Position = MERC_POS_HOME;
    s->Mirror    = !!s->Mirror;
    s->UseRunway = !!s->UseRunway;
    s->Threshold = Clamp(s->Threshold, 0, 256);
    s->Dither    = !!s->Dither;
    s->Diffusion = Clamp(s->Diffusion, 0, 3);
    s->Contrast  = Clamp(s->Contrast, -255, 255);
    if (s->Matrix < 2 || s->Matrix > 8) s->Matrix = 8;
    s->Pattern   = Clamp(s->Pattern, 0, 2);
    s->Pitch     = Clamp(s->Pitch, 1, 100000);
    for (i = 0; i < 16; i++)
        s->Shoulder[i] = Clamp(s->Shoulder[i], 0, 100);
    s->VectorMode = Clamp(s->VectorMode, MERC_VEC_NORMAL, MERC_VEC_OPTIMIZED);
    s->Rotary    = !!s->Rotary;
    s->RotaryDia = Clamp(s->RotaryDia, 1000, 1000000);
    s->RotaryPage = !!s->RotaryPage;
    if (s->RotaryWidth == 10000)        /* 10 mm exactly: what 0.3.0.36-38's tree pinned it to (a bug) */
        s->RotaryWidth = 440000;
    s->RotaryWidth = Clamp(s->RotaryWidth, 10000, 1000000);
    s->BottomUp  = !!s->BottomUp;
    s->Invert    = !!s->Invert;
    s->Enhance   = !!s->Enhance;
    s->Cluster   = !!s->Cluster;
    s->ClusterDist = Clamp(s->ClusterDist, 100, 635000);
    s->ScaleX    = Clamp(s->ScaleX, -MERC_SCALE_MAX, MERC_SCALE_MAX);
    s->ScaleY    = Clamp(s->ScaleY, -MERC_SCALE_MAX, MERC_SCALE_MAX);
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        s->Pen[i].Speed  = Clamp(s->Pen[i].Speed, 1, 1000);
        s->Pen[i].Power  = Clamp(s->Pen[i].Power, 0, 100);
        s->Pen[i].Raster = !!s->Pen[i].Raster;
        s->Pen[i].Vector = !!s->Pen[i].Vector;
        s->Pen[i].Ramp   = !!s->Pen[i].Ramp;
    }
}

BOOL MercUpgradeSettings(MSET *s, DWORD size)
{
    if (size == sizeof(MSET))
        return TRUE;
    if (size != MSET_V1_SIZE && size != MSET_V2_SIZE && size != MSET_V3_SIZE)
        return FALSE;
    s->ScaleX = 0;
    s->ScaleY = 0;
    if (size == MSET_V3_SIZE)
        return TRUE;
    if (size == MSET_V1_SIZE) {
        s->BottomUp = 0;
        s->Invert = 0;
        s->Enhance = 0;
        s->RotaryWidth = 440000;
    }
    s->Cluster = 0;
    s->ClusterDist = 10000;
    return TRUE;
}
