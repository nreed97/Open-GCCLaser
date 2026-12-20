/*
 * mertest - round-trips GL358 parameter files (*.MER) through mercfile.c.
 *
 *   mertest IN.MER [OUT.MER]
 *
 * Loads IN over the defaults, prints what it got and anything it couldn't apply, writes OUT
 * (default: IN with .out.MER), loads OUT again and checks the settings come back the same.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "mercset.h"

static void Show(const MSET *s)
{
    int i;

    wprintf(L"  mode %d dpi %d ppi %d mirror %d runway %d position %d vector %d\n", s->Mode, s->Dpi, s->Ppi,
            s->Mirror, s->UseRunway, s->Position, s->VectorMode);
    wprintf(L"  contrast %d (bar %d) dither %d diffusion %d matrix %d pattern %d threshold %d\n", s->Contrast,
            MercContrastToBar(s->Contrast), s->Dither, s->Diffusion, s->Matrix, s->Pattern, s->Threshold);
    wprintf(L"  rotary %d dia %d off %d page %d pitch %d shoulder", s->Rotary, s->RotaryDia, s->RotaryOff,
            s->RotaryPage, s->Pitch);
    for (i = 0; i < 16; i++)
        wprintf(L" %d", s->Shoulder[i]);
    wprintf(L"\n");
    for (i = 0; i < MERC_PEN_COUNT; i++) {
        const MPEN *p = &s->Pen[i];
        wprintf(L"  pen %2d  RGB %3d %3d %3d  speed %4d  power %3d  raster %d vector %d ramp %d\n", i + 1,
                p->R, p->G, p->B, p->Speed, p->Power, p->Raster, p->Vector, p->Ramp);
    }
}

int wmain(int argc, wchar_t **argv)
{
    MSET a, b;
    WCHAR notes[4000], out[MAX_PATH], full[MAX_PATH];
    int n;

    if (argc < 2) {
        fwprintf(stderr, L"usage: mertest IN.MER [OUT.MER]\n");
        return 2;
    }
    GetFullPathNameW(argv[1], MAX_PATH, full, NULL);       /* the profile API wants a full path */
    ZeroMemory(&a, sizeof(a));                             /* padding, for memcmp */
    ZeroMemory(&b, sizeof(b));
    MercLoadSettings(&a, NULL);
    n = MercFileRead(full, &a, notes, 4000);
    wprintf(L"%s: %d setting(s) not applied\n%s", full, n, notes);
    if (n < 0)
        return 1;
    Show(&a);

    if (argc >= 3)
        GetFullPathNameW(argv[2], MAX_PATH, out, NULL);
    else {
        wcscpy_s(out, MAX_PATH, full);
        wcscpy_s(wcsrchr(out, L'.') ? wcsrchr(out, L'.') : out + wcslen(out), 16, L".out.MER");
    }
    if (!MercFileWrite(out, &a, 635000, 458000)) {
        wprintf(L"can't write %s (error %lu)\n", out, GetLastError());
        return 1;
    }
    MercLoadSettings(&b, NULL);
    n = MercFileRead(out, &b, notes, 4000);
    wprintf(L"wrote %s; read back: %d not applied\n%s", out, n, notes);
    if (memcmp(&a, &b, sizeof(MSET))) {
        wprintf(L"ROUND TRIP DIFFERS:\n");
        Show(&b);
        return 1;
    }
    wprintf(L"round trip OK\n");
    return 0;
}
