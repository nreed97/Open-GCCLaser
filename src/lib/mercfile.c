/*
 * mercfile.c - GL358 parameter files (*.MER): the Option Setting tab's File Function box saves and
 * loads them, so settings files made with GL358 work here and the other way round.
 *
 * The format is an ini file, as GL358_MERUI.dll's devcaps.c writes it (0x412883) and reads it
 * (0x412131): [VERSION] [OPTION] [PEN] [ADVANCE] [PAPER] [RASTER] [STAMP] [LASER_TUNING]
 * [IMAGE_TUNING] [LANGUAGE]. Values are GL358's devmode fields as they are:
 *   MARK_MODE     1 B/W, 2 Manual Color Fill, 3 3D, 4 Stamp (our Mode + 1)
 *   CONTRAST      the Raster tab's bar, -50..50 (GL358 stores the bar; ours is -255..255)
 *   PENnSPEED     0.1 %; PENnPOWER %; PENnBLOWR the pen's Ramp box
 *   POSITION      0 Home, 1 Without Home, 2 Relative, 3 Center
 *   HALFTONE      0 dithering, 1 error diffusion; ERR_DIFFU_TYPE 0 Floyd, 1 Stucki, 2 Jarvis
 *   PITCH, RO_DIAM, RO_OFFS, FIELD_X/Y   0.001 mm
 * Settings we have that GL358 doesn't (threshold halftone, the rotary page switch) go in an
 * [OPENGCCLASER] section, which GL358 doesn't read.
 */
#include <windows.h>
#include <strsafe.h>
#include <stdarg.h>
#include <stdlib.h>
#include <wchar.h>
#include "mercset.h"

static const int LaserTuning[32] = {     /* written as GL358 3.58 writes it by default */
    100, 0, 0, 0, 20, 30, 30, 30, 30, 40, 50, 62, 70, 80, 90, 100,
    100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100
};

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

int MercContrastFromBar(int v) { v = Clamp(v, -50, 50); return Clamp((v >= 0 ? v * 255 + 25 : v * 255 - 25) / 50, -255, 255); }
int MercContrastToBar(int c)   { return Clamp((c >= 0 ? c * 50 + 127 : c * 50 - 127) / 255, -50, 50); }

/* ---------------------------------------------------------------- read */

typedef struct {
    PCWSTR  path;
    PWSTR   notes;
    size_t  cch;
    int     n;
} MRD;

static BOOL Get(MRD *r, PCWSTR sec, PCWSTR key, int *v)
{
    WCHAR buf[32], *end;
    long x;

    if (!GetPrivateProfileStringW(sec, key, L"", buf, 32, r->path) || !buf[0])
        return FALSE;
    x = wcstol(buf, &end, 10);
    if (end == buf)
        return FALSE;
    *v = (int)x;
    return TRUE;
}

static void Note(MRD *r, PCWSTR fmt, ...)
{
    WCHAR line[200];
    va_list ap;

    va_start(ap, fmt);
    StringCchVPrintfW(line, 200, fmt, ap);
    va_end(ap);
    if (r->notes && r->cch) {
        StringCchCatW(r->notes, r->cch, L"\u2022 ");
        StringCchCatW(r->notes, r->cch, line);
        StringCchCatW(r->notes, r->cch, L"\r\n");
    }
    r->n++;
}

/* A setting we can't do: note it when the file turns it on. */
static void Unsupported(MRD *r, PCWSTR sec, PCWSTR key, PCWSTR what)
{
    int v;

    if (Get(r, sec, key, &v) && v)
        Note(r, L"%s (%s=%d)", what, key, v);
}

int MercFileRead(PCWSTR path, MSET *s, PWSTR notes, size_t cch)
{
    MRD r = { path, notes, cch, 0 };
    WCHAR name[64], k[32];
    int v, i, ht = -1, edt = 0;

    if (notes && cch)
        notes[0] = 0;
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return -1;
    GetPrivateProfileStringW(L"VERSION", L"MACH_NAME", L"", name, 64, path);
    if (!name[0] && !GetPrivateProfileStringW(L"PEN", L"PEN1POWER", L"", k, 32, path))
        return -2;                                  /* not a parameter file */
    if (name[0] && _wcsicmp(name, L"Mercury"))
        Note(&r, L"the file is for a %s, not a Mercury; its settings were loaded anyway", name);

    /* [OPTION] */
    if (Get(&r, L"OPTION", L"MARK_MODE", &v)) {
        s->Mode = v == 2 ? MERC_MODE_COLOR : v == 3 ? MERC_MODE_3D : v == 4 ? MERC_MODE_STAMP : MERC_MODE_BW;
    }
    if (Get(&r, L"OPTION", L"RESOLUTION", &v)) s->Dpi = v;
    if (Get(&r, L"OPTION", L"PPI", &v)) s->Ppi = v;
    if (Get(&r, L"OPTION", L"MIRROR", &v)) s->Mirror = v != 0;
    if (Get(&r, L"OPTION", L"USE_ACC_AREA", &v)) s->UseRunway = v != 0;
    if (Get(&r, L"OPTION", L"INVERT", &v)) s->Invert = v != 0;
    Unsupported(&r, L"OPTION", L"IMMEDIATE", L"Immediately isn't supported");

    /* [PEN] */
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        MPEN *p = &s->Pen[i];
#define PK(fmt) (StringCchPrintfW(k, 32, fmt, i + 1), k)
        if (Get(&r, L"PEN", PK(L"PEN%dR"), &v)) p->R = (BYTE)Clamp(v, 0, 255);
        if (Get(&r, L"PEN", PK(L"PEN%dG"), &v)) p->G = (BYTE)Clamp(v, 0, 255);
        if (Get(&r, L"PEN", PK(L"PEN%dB"), &v)) p->B = (BYTE)Clamp(v, 0, 255);
        if (Get(&r, L"PEN", PK(L"PEN%dPOWER"), &v)) p->Power = v;
        if (Get(&r, L"PEN", PK(L"PEN%dSPEED"), &v)) p->Speed = v;
        if (Get(&r, L"PEN", PK(L"PEN%dRAST"), &v)) p->Raster = v != 0;
        if (Get(&r, L"PEN", PK(L"PEN%dVECT"), &v)) p->Vector = v != 0;
        if (Get(&r, L"PEN", PK(L"PEN%dBLOWR"), &v)) p->Ramp = v != 0;
        if (Get(&r, L"PEN", PK(L"PEN%dBLOWV"), &v) && v)
            Note(&r, L"pen %d: vector Blow isn't supported (PEN%dBLOWV=%d)", i + 1, i + 1, v);
        if (Get(&r, L"PEN", PK(L"PEN%dAUTOFOCUS"), &v) && v)
            Note(&r, L"pen %d: Auto Focus isn't supported (PEN%dAUTOFOCUS=%d)", i + 1, i + 1, v);
#undef PK
    }

    /* [ADVANCE] */
    if (Get(&r, L"ADVANCE", L"POSITION", &v))
        s->Position = v;                            /* same values; MercClampSettings checks it */
    if (Get(&r, L"ADVANCE", L"BOTTOM_UP", &v)) s->BottomUp = v != 0;
    if (Get(&r, L"ADVANCE", L"VECTOR_FUNCTION", &v)) s->VectorMode = v;
    if (Get(&r, L"ADVANCE", L"SCALING_X", &v)) {
        if (v < -MERC_SCALE_MAX || v > MERC_SCALE_MAX)
            Note(&r, L"X scaling %d/1000 is outside %d..%d here (SCALING_X)", v, -MERC_SCALE_MAX, MERC_SCALE_MAX);
        s->ScaleX = Clamp(v, -MERC_SCALE_MAX, MERC_SCALE_MAX);
    }
    if (Get(&r, L"ADVANCE", L"SCALING_Y", &v)) {
        if (v < -MERC_SCALE_MAX || v > MERC_SCALE_MAX)
            Note(&r, L"Y scaling %d/1000 is outside %d..%d here (SCALING_Y)", v, -MERC_SCALE_MAX, MERC_SCALE_MAX);
        s->ScaleY = Clamp(v, -MERC_SCALE_MAX, MERC_SCALE_MAX);
    }
    Unsupported(&r, L"ADVANCE", L"BORDER_CHECK", L"Border isn't supported");
    if (Get(&r, L"ADVANCE", L"CLUSTER_CHECK", &v)) s->Cluster = v != 0;
    if (Get(&r, L"ADVANCE", L"CLUSTER_DIST", &v)) s->ClusterDist = v;
    Unsupported(&r, L"ADVANCE", L"NO_SKIP_WHITE", L"No Skip White isn't supported");
    Unsupported(&r, L"ADVANCE", L"LOW_SPEED", L"Low Speed isn't supported");
    Unsupported(&r, L"ADVANCE", L"USE_ORIGINAL", L"Original point isn't supported");
    Unsupported(&r, L"ADVANCE", L"USE_smartcenter", L"SmartCenter isn't supported");

    /* [PAPER] */
    if (Get(&r, L"PAPER", L"ROTARY", &v)) s->Rotary = v != 0;
    if (Get(&r, L"PAPER", L"RO_DIAM", &v)) s->RotaryDia = v;
    if (Get(&r, L"PAPER", L"RO_OFFS", &v)) s->RotaryOff = v;
    Unsupported(&r, L"PAPER", L"DUAL_HEAD", L"Dual Head isn't supported");
    Unsupported(&r, L"PAPER", L"EXTEND", L"Extend isn't supported");
    {
        int fx, fy;
        if (Get(&r, L"PAPER", L"FIELD_X", &fx) && Get(&r, L"PAPER", L"FIELD_Y", &fy)) {
            if (s->Rotary)
                s->RotaryWidth = fx;                /* rotary: FIELD_X is the field width */
            else if (fx != 635000 || fy != 458000)
                Note(&r, L"page size %d.%03d x %d.%03d mm isn't loaded: set it in the program or on the Advanced tab",
                     fx / 1000, fx % 1000, fy / 1000, fy % 1000);
        }
    }

    /* [RASTER] */
    if (Get(&r, L"RASTER", L"CONTRAST", &v)) s->Contrast = MercContrastFromBar(v);
    if (Get(&r, L"RASTER", L"DITHER_MX", &v)) s->Matrix = v;
    if (Get(&r, L"RASTER", L"DITHER_PT", &v)) s->Pattern = v;
    Get(&r, L"RASTER", L"HALFTONE", &ht);
    Get(&r, L"RASTER", L"ERR_DIFFU_TYPE", &edt);
    if (ht == 1) {
        s->Dither = 1;
        s->Diffusion = Clamp(edt, 0, 2) + 1;
    } else if (ht == 0) {
        s->Dither = 1;
        s->Diffusion = 0;
    }
    if (Get(&r, L"RASTER", L"DITHER_ENHANCE", &v)) s->Enhance = v != 0;

    /* [STAMP] */
    if (Get(&r, L"STAMP", L"PITCH", &v)) s->Pitch = v;
    for (i = 0; i < 16; i++) {
        StringCchPrintfW(k, 32, L"LEVEL_%d", i + 1);
        if (Get(&r, L"STAMP", k, &v)) s->Shoulder[i] = v;
    }

    /* ours */
    if (Get(&r, L"OPENGCCLASER", L"THRESHOLD_HALFTONE", &v) && v) { s->Dither = 0; s->Diffusion = 0; }
    if (Get(&r, L"OPENGCCLASER", L"THRESHOLD", &v)) s->Threshold = v;
    if (Get(&r, L"OPENGCCLASER", L"ROTARY_PAGE", &v)) s->RotaryPage = v != 0;

    MercClampSettings(s);
    return r.n;
}

/* ---------------------------------------------------------------- write */

static BOOL Put(PCWSTR path, PCWSTR sec, PCWSTR key, int v)
{
    WCHAR buf[16];

    StringCchPrintfW(buf, 16, L"%d", v);
    return WritePrivateProfileStringW(sec, key, buf, path);
}

BOOL MercFileWrite(PCWSTR path, const MSET *s, int fieldX, int fieldY)   /* field: the page, unless rotary */
{
    WCHAR k[32];
    int i;
    BOOL ok;

    DeleteFileW(path);                              /* a fresh file, not merged into an old one */
    ok = WritePrivateProfileStringW(L"VERSION", L"MACH_NAME", L"Mercury", path);
    if (!ok)
        return FALSE;
    Put(path, L"VERSION", L"VERSION", 358);

    Put(path, L"OPTION", L"MARK_MODE", s->Mode + 1);
    Put(path, L"OPTION", L"RESOLUTION", s->Dpi);
    Put(path, L"OPTION", L"PPI", s->Ppi);
    Put(path, L"OPTION", L"MIRROR", s->Mirror);
    Put(path, L"OPTION", L"INVERT", s->Invert);
    Put(path, L"OPTION", L"IMMEDIATE", 0);
    Put(path, L"OPTION", L"USE_ACC_AREA", s->UseRunway);

    for (i = 0; i < MERC_PEN_COUNT; i++) {
        const MPEN *p = &s->Pen[i];
#define PP(fmt, v) (StringCchPrintfW(k, 32, fmt, i + 1), Put(path, L"PEN", k, (v)))
        PP(L"PEN%dR", p->R); PP(L"PEN%dG", p->G); PP(L"PEN%dB", p->B);
        PP(L"PEN%dPOWER", p->Power); PP(L"PEN%dSPEED", p->Speed);
        PP(L"PEN%dRAST", p->Raster); PP(L"PEN%dVECT", p->Vector);
        PP(L"PEN%dPPI", 762); PP(L"PEN%dBLOWR", p->Ramp); PP(L"PEN%dBLOWV", 0);
#undef PP
    }
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        StringCchPrintfW(k, 32, L"PEN%dAUTOFOCUS", i + 1);
        Put(path, L"PEN", k, 0);
    }

    Put(path, L"ADVANCE", L"SCALING_X", s->ScaleX);
    Put(path, L"ADVANCE", L"SCALING_Y", s->ScaleY);
    Put(path, L"ADVANCE", L"BORDER_CHECK", 0);
    Put(path, L"ADVANCE", L"BORDER_THICK", 10000);
    Put(path, L"ADVANCE", L"POSITION", s->Position);
    Put(path, L"ADVANCE", L"VECTOR_FUNCTION", s->VectorMode);
    Put(path, L"ADVANCE", L"BOTTOM_UP", s->BottomUp);
    Put(path, L"ADVANCE", L"CLUSTER_CHECK", s->Cluster);
    Put(path, L"ADVANCE", L"CLUSTER_DIST", s->ClusterDist);
    Put(path, L"ADVANCE", L"NO_SKIP_WHITE", 0);
    Put(path, L"ADVANCE", L"LOW_SPEED", 0);
    Put(path, L"ADVANCE", L"USE_ORIGINAL", 0);
    Put(path, L"ADVANCE", L"USE_smartcenter", 0);
    Put(path, L"ADVANCE", L"POSX", 0);
    Put(path, L"ADVANCE", L"POSY", 0);

    if (s->Rotary) {                                /* GL358: field width, pi x diameter long */
        fieldX = s->RotaryWidth;
        fieldY = (int)(3.14159265358979 * s->RotaryDia + 0.5);
    }
    Put(path, L"PAPER", L"FIELD_X", fieldX);
    Put(path, L"PAPER", L"FIELD_Y", fieldY);
    Put(path, L"PAPER", L"UNIT", 0);
    Put(path, L"PAPER", L"DUAL_HEAD", 0);
    Put(path, L"PAPER", L"ROTARY", s->Rotary);
    Put(path, L"PAPER", L"RO_OFFS", s->RotaryOff);
    Put(path, L"PAPER", L"RO_DIAM", s->RotaryDia);
    Put(path, L"PAPER", L"EXTEND", 0);
    Put(path, L"PAPER", L"IMAGETUNING_CHECK", 0);
    Put(path, L"PAPER", L"IMAGETUNING_FACTOR", 0);

    Put(path, L"RASTER", L"CONTRAST", MercContrastToBar(s->Contrast));
    Put(path, L"RASTER", L"HALFTONE", s->Diffusion ? 1 : 0);
    Put(path, L"RASTER", L"DITHER_MX", s->Matrix);
    Put(path, L"RASTER", L"DITHER_PT", s->Pattern);
    Put(path, L"RASTER", L"DITHER_ENHANCE", s->Enhance);
    Put(path, L"RASTER", L"ERR_DIFFU_TYPE", s->Diffusion ? s->Diffusion - 1 : 0);

    Put(path, L"STAMP", L"PITCH", s->Pitch);
    for (i = 0; i < 16; i++) {
        StringCchPrintfW(k, 32, L"LEVEL_%d", i + 1);
        Put(path, L"STAMP", k, s->Shoulder[i]);
    }
    for (i = 0; i < 32; i++) {
        StringCchPrintfW(k, 32, L"LEVEL1_%d", i + 1);
        Put(path, L"LASER_TUNING", k, LaserTuning[i]);
    }
    Put(path, L"IMAGE_TUNING", L"FACTOR", 0);
    WritePrivateProfileStringW(L"LANGUAGE", L"LANGUAGE", L"English", path);

    Put(path, L"OPENGCCLASER", L"THRESHOLD_HALFTONE", !s->Dither && !s->Diffusion);
    Put(path, L"OPENGCCLASER", L"THRESHOLD", s->Threshold);
    Put(path, L"OPENGCCLASER", L"ROTARY_PAGE", s->RotaryPage);
    return WritePrivateProfileStringW(NULL, NULL, NULL, path) || TRUE;   /* flush */
}
