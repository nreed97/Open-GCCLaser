/*
 * merc.c - GCC Mercury LaserPro stream encoder. See merc.h.
 *
 * Integer arithmetic follows GL358_MER.dll exactly (C division truncates; all operands here
 * are non-negative, so this matches the original's unsigned/positive divisions).
 */
#define _CRT_SECURE_NO_WARNINGS  /* portable C; buffer sizes are checked */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "merc.h"

static const unsigned char BitRev[256] = {
#define R2(n) n, n + 2*64, n + 1*64, n + 3*64
#define R4(n) R2(n), R2(n + 2*16), R2(n + 1*16), R2(n + 3*16)
#define R6(n) R4(n), R4(n + 2*4 ), R4(n + 1*4 ), R4(n + 3*4 )
    R6(0), R6(2), R6(1), R6(3)
#undef R2
#undef R4
#undef R6
};

void merc_default_machine(MERC_MACHINE *m)
{
    m->SpeedMax = 1067;
    m->Acc = 3;
    m->LenMin = 3;
    m->LenMax = 24;
    m->MaxFreqRast = 200;
    m->MaxFreqVect = 200;
    m->MinFreq = 4300;
}

/* Pulse frequencies for ESC*U..R, ESC*U..V, ESC*M..F (GL358 0x40ce0f), from pen 1's speed. */
void merc_freqs(const MERC_MACHINE *m, int ppi, int speed, int *r, int *v, int *f)
{
    int fv, fm;

    if (ppi < 30 || ppi > 1500) {
        *r = m->MaxFreqRast; *v = m->MaxFreqVect; *f = m->MinFreq;
        return;
    }
    if (speed < 40) {
        *r = *v = *f = 600;
        return;
    }
    fv = 3000000 / speed / 42 * 1000 / ppi;
    if (fv > 6000)
        fm = fv;
    else if (fv <= 300)
        fm = 3000000 / ((3000000 / fv * 1000 - 10000000) / 30000 + 500);
    else
        fm = 6000;
    *r = (ppi < 500) ? 3000000 / speed / 42 * 1000 / 500 : fv;
    *v = fv;
    *f = fm;
}

/* Blank bytes at each end of a raster row so the head is at speed (GL358 0x40a4c7). */
int merc_runway_bytes(const MERC_MACHINE *m, int speed, int dpi, int depth)
{
    long v = (long)m->SpeedMax * speed / 1000;                  /* mm/s */
    long mm = (v * v * 10 / ((long)m->Acc * 19600) + 5) / 10 + 2;
    long px;

    if (mm < m->LenMin) mm = m->LenMin;
    if (mm > m->LenMax) mm = m->LenMax;
    px = (mm * dpi * 1000 / 2540 + 5) / 10;
    return (int)((px * depth + 7) >> 3);
}

/* Compression mode 1 row: u16 BE length, (count, byte) runs of at most 128, then 00 00. */
unsigned long merc_rle(const unsigned char *in, unsigned long n, unsigned char *out)
{
    unsigned long i = 0, o = 2, j;

    out[0] = (unsigned char)(n >> 8);
    out[1] = (unsigned char)n;
    while (i < n) {
        j = i;
        while (j < n && in[j] == in[i] && j - i < 128)
            j++;
        out[o++] = (unsigned char)(j - i);
        out[o++] = in[i];
        i = j;
    }
    out[o++] = 0;
    out[o++] = 0;
    return o;
}

static void put(MERC_WRITER *w, const void *p, unsigned long n)
{
    if (w->Ok && n && !w->Sink(w->Ctx, p, n))
        w->Ok = 0;
}

static void putf(MERC_WRITER *w, const char *fmt, ...)
{
    char b[256];
    int n;
    va_list ap;

    va_start(ap, fmt);
    n = _vsnprintf(b, sizeof(b) - 1, fmt, ap);
    va_end(ap);
    if (n > 0)
        put(w, b, (unsigned long)n);
    else
        w->Ok = 0;
}

int merc_init(MERC_WRITER *w, const MERC_MACHINE *m, const MERC_JOB *j, MERC_SINK sink, void *ctx)
{
    memset(w, 0, sizeof(*w));
    w->M = *m;
    w->J = *j;
    w->Sink = sink;
    w->Ctx = ctx;
    w->Ok = 1;
    if (w->J.Depth != 8)
        w->J.Depth = 1;
    if (w->J.RasterPen < 1 || w->J.RasterPen > MERC_PENS)
        w->J.RasterPen = 1;
    w->PadBytes = w->J.UseRunway ? merc_runway_bytes(m, j->Pens[0].Speed, j->Dpi, w->J.Depth) : 0;
    return 1;
}

int merc_begin(MERC_WRITER *w, int has_raster)
{
    const MERC_JOB *j = &w->J;
    const char *mv = j->Home ? "PA" : "PR";
    char ppi[16];
    unsigned ramp;
    int i, r, v, f;

    w->HasRaster = has_raster;
    w->RasPen = j->RasterPen;
    put(w, "\x1b%N", 3);
    put(w, j->Name, (unsigned long)strlen(j->Name));
    put(w, "\x1bIN;", 4);
    for (i = 0; i < MERC_PENS; i++)
        putf(w, "VS%d;FS%d;", j->Pens[i].Speed, j->Pens[i].Power);
    if (j->Ppi >= 30 && j->Ppi <= 1500)
        sprintf(ppi, "%d", j->Ppi);
    else
        strcpy(ppi, "Auto");
    for (i = 0, ramp = 0; i < MERC_PENS; i++)            /* RS: bit i = pen i+1's Ramp checkbox */
        if (!j->Pens[i].NoRamp)
            ramp |= 1u << i;
    putf(w, "RS%u;PI%s;IP0,0,2032,2032;SC0,%d,0,%d;", ramp, ppi, j->Dpi, j->ScaleY ? j->ScaleY : j->Dpi);
    if (has_raster)
        putf(w, "%s%d,%d;SP%d;PR1,0;", mv, j->StartX, j->StartY, j->RasterPen);
    /* The original always counts the PR1,0 nudge, even in vector-only jobs where it never sends it. */
    w->HeadX = j->StartX + 1;
    w->HeadY = j->StartY;
    merc_freqs(&w->M, j->Ppi, j->Pens[0].Speed, &r, &v, &f);
    putf(w, "\x1b*t%dR;\x1b*U%dR;\x1b*U%dV;\x1b*M%dF;\x1b*b1M;", j->Dpi, r, v, f);
    if (has_raster)
        put(w, j->Depth == 1 ? "\x1b%A;" : "\x1b%D;", 4);
    else
        putf(w, "PU;%s%d,%d;SP%d;", mv, j->StartX, j->StartY, j->VectorPen0 ? j->VectorPen0 : 1);
    return w->Ok;
}

/*
 * One raster row. obj = the object's bytes, left to right, without the runway (n bytes; 1 bit
 * per dot MSB first for depth 1, one level per dot for depth 8). left = x of the first runway
 * dot; dir = +1 (burn left to right) or -1. The first row starts wherever the head is.
 */
int merc_row(MERC_WRITER *w, int y, int left, int dir, const unsigned char *obj, unsigned long n)
{
    unsigned long total = n + 2UL * w->PadBytes, i, plen;
    unsigned long need = total + 2 * total + 8;
    unsigned char *row, *rle;
    int px, tx;
    char hdr[32];

    if (need > w->BufSize) {
        free(w->Buf);
        w->Buf = (unsigned char *)malloc(need);
        w->BufSize = w->Buf ? need : 0;
        if (!w->Buf)
            return w->Ok = 0;
    }
    row = w->Buf;
    rle = w->Buf + total;
    memset(row, 0, w->PadBytes);
    if (dir >= 0) {
        memcpy(row + w->PadBytes, obj, n);
    } else {                                    /* stored in travel order */
        for (i = 0; i < n; i++)
            row[w->PadBytes + i] = (w->J.Depth == 1) ? BitRev[obj[n - 1 - i]] : obj[n - 1 - i];
    }
    memset(row + w->PadBytes + n, 0, w->PadBytes);
    px = (int)(total * 8 / w->J.Depth);

    if (w->Rows) {
        tx = (dir >= 0) ? left : left + px;
        putf(w, "PR%d,%d;", tx - w->HeadX, y - w->PrevY);
        w->HeadX = tx;
        w->HeadY = y;
    }
    plen = merc_rle(row, total, rle);
    sprintf(hdr, "\x1b*b%luW", plen);
    put(w, hdr, (unsigned long)strlen(hdr));
    put(w, rle, plen);
    putf(w, "PR%d,0;", dir >= 0 ? px : -px);
    w->HeadX += dir >= 0 ? px : -px;
    w->PrevY = y;
    w->Rows++;
    return w->Ok;
}

int merc_raster_pen(MERC_WRITER *w, int pen)
{
    if (pen != w->RasPen) {
        putf(w, "SP%d;", pen);
        w->RasPen = pen;
    }
    return w->Ok;
}

int merc_end_raster(MERC_WRITER *w)
{
    put(w, "\x1b%E;", 4);
    return w->Ok;
}

/* One vector path: npts points (x, y pairs), absolute dots. Moves to the start pen-up if needed. */
int merc_path(MERC_WRITER *w, int pen, const int *xy, unsigned long npts)
{
    unsigned long i;
    int pr = 0;

    if (!npts)
        return w->Ok;
    /* GL358: PR; after the section's first SP and before every pen-up move (vectest, Dec 20) */
    if (pen != w->CurPen) {
        putf(w, w->CurPen ? "SP%d;" : "SP%d;PR;", pen);
        pr = !w->CurPen;
        w->CurPen = pen;
    }
    if (xy[0] != w->HeadX || xy[1] != w->HeadY)
        putf(w, pr ? "PU%d,%d;" : "PR;PU%d,%d;", xy[0] - w->HeadX, xy[1] - w->HeadY);
    w->HeadX = xy[0];
    w->HeadY = xy[1];
    for (i = 1; i < npts; i++) {
        putf(w, "PD%d,%d;", xy[2 * i] - w->HeadX, xy[2 * i + 1] - w->HeadY);
        w->HeadX = xy[2 * i];
        w->HeadY = xy[2 * i + 1];
    }
    w->Paths++;
    return w->Ok;
}

static long find_row(const MERC_LROW *r, long n, long i, long y)
{
    while (i > 0 && r[i].Y > y)
        i--;
    while (i + 1 < n && r[i].Y < y)
        i++;
    return r[i].Y == y ? i : -1;
}

int merc_stamp_shoulder(MERC_LROW *rows, long nrows, int pitch_um, int dpi, int full, const int curve[16])
{
    long P = (long)((long long)pitch_um * dpi / 25400);              /* pitch in whole dots (GL358 0x40c7f9) */
    long n = P - 1, c, i, x, dy, d, k;
    int lvl[256], ok = 0;
    unsigned char **h;

    if (n < 1 || nrows < 1)
        return 1;
    for (i = 1; i < nrows; i++)
        if (rows[i].Y <= rows[i - 1].Y)
            return 0;
    if (n > 254)
        n = 254;
    c = n + 1;
    for (k = 1; k <= n; k++)                            /* GL358 0x40f189: curve[d * 14 / P + 1] */
        lvl[k] = full * curve[k * 14 / P + 1] / 100;
    if (!(h = (unsigned char **)calloc(nrows, sizeof(*h))))
        return 0;
    for (i = 0; i < nrows; i++) {                       /* 1-D distance to the nearest unburned dot */
        long run;
        if (!(h[i] = (unsigned char *)malloc(rows[i].N ? rows[i].N : 1)))
            goto out;
        for (x = 0, run = 0; x < (long)rows[i].N; x++) {
            run = rows[i].Lv[x] ? (run < c ? run + 1 : c) : 0;
            h[i][x] = (unsigned char)run;
        }
        for (x = (long)rows[i].N - 1, run = 0; x >= 0; x--) {
            run = rows[i].Lv[x] ? (run < c ? run + 1 : c) : 0;
            if (run < h[i][x])
                h[i][x] = (unsigned char)run;
        }
    }
    for (i = 0; i < nrows; i++)                         /* chessboard: min over dy of max(|dy|, h) */
        for (x = 0; x < (long)rows[i].N; x++) {
            if (!rows[i].Lv[x])
                continue;
            d = h[i][x];
            for (dy = 1; dy < d; dy++) {
                long sgn;
                for (sgn = -1; sgn <= 1; sgn += 2) {
                    long ii = find_row(rows, nrows, i, rows[i].Y + sgn * dy), hv = 0, xo;
                    if (ii >= 0) {
                        xo = rows[i].L + x - rows[ii].L;
                        hv = (xo >= 0 && xo < (long)rows[ii].N) ? h[ii][xo] : 0;
                    }
                    if ((dy > hv ? dy : hv) < d)
                        d = dy > hv ? dy : hv;
                }
            }
            if (d <= n)
                rows[i].Lv[x] = (unsigned char)lvl[d];
        }
    ok = 1;
out:
    for (i = 0; i < nrows; i++)
        free(h[i]);
    free(h);
    return ok;
}

int merc_rotary_scale(int diameter_um, int dpi)
{
    return diameter_um > 0 ? (int)((unsigned long long)diameter_um * (unsigned)dpi / 88973u) : 0;
}

int merc_finish(MERC_WRITER *w)
{
    if (w->Paths)
        put(w, "PU;", 3);
    if (w->J.Home && (w->J.ScaleY || w->J.NoPark))  /* rotary, Without Home: no park move (captures) */
        put(w, "PG;", 3);
    else if (w->J.Home)
        putf(w, "PR%d,%d;PG;", w->J.ParkX - w->HeadX, w->J.ParkY - w->HeadY);
    else
        putf(w, "PR%d,%d;PG;", -w->HeadX, -w->HeadY);
    return w->Ok;
}

void merc_free(MERC_WRITER *w)
{
    free(w->Buf);
    w->Buf = NULL;
    w->BufSize = 0;
}
