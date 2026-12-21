/*
 * merctest - replay a job spec through src/gcc/merc.c and write the stream.
 *
 *   merctest SPEC OUT.prn [--shoulder PITCH_UM]
 *
 * --shoulder: stamp check. Every 8-bit row is flattened to full power (the highest level in the job),
 * then merc_stamp_shoulder() re-applies the ramp for the given pitch (0.001 mm) with GL358's default
 * curve. A byte-exact result means the C shoulder reproduces GL358's.
 *
 * SPEC is the text format printed by `python -I mercref.py --spec CAPTURE.prn`. run.ps1 checks
 * every golden capture: extract spec -> merctest -> compare with the capture byte for byte.
 */
#define _CRT_SECURE_NO_WARNINGS  /* portable C; buffer sizes are checked */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "merc.h"

static int sink(void *ctx, const void *p, unsigned long n)
{
    return fwrite(p, 1, n, (FILE *)ctx) == n;
}

static int hexval(int c)
{
    return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
}

int main(int argc, char **argv)
{
    FILE *in, *out;
    static char line[1 << 22];
    MERC_MACHINE m;
    MERC_JOB j;
    MERC_WRITER w;
    int npen = 0, begun = 0, rasterdone = 0, nrows = 0, *xy = NULL;
    unsigned char *obj = NULL;
    static const int curve[16] = { 0, 6, 13, 19, 26, 33, 39, 46, 53, 59, 66, 73, 79, 86, 93, 100 };
    int pitch = 0, full = 0;
    long nlr = 0, ri = 0;
    MERC_LROW *lr = NULL;

    if (argc == 5 && !strcmp(argv[3], "--shoulder"))
        pitch = atoi(argv[4]);
    else if (argc != 3) {
        fprintf(stderr, "usage: merctest SPEC OUT.prn [--shoulder PITCH_UM]\n");
        return 2;
    }
    in = fopen(argv[1], "r");
    out = fopen(argv[2], "wb");
    if (!in || !out) {
        fprintf(stderr, "cannot open files\n");
        return 2;
    }
    merc_default_machine(&m);
    memset(&j, 0, sizeof(j));
    j.Depth = 1;
    j.RasterPen = 1;
    j.UseRunway = 1;

    /* first pass: settings and whether there are rows */
    while (fgets(line, sizeof(line), in)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "name ", 5)) {
            strncpy(j.Name, line + 5, sizeof(j.Name) - 1);
        } else if (!strncmp(line, "pen ", 4) && npen < MERC_PENS) {
            sscanf(line + 4, "%d %d", &j.Pens[npen].Speed, &j.Pens[npen].Power);
            npen++;
        } else if (!strncmp(line, "ppi ", 4)) {
            j.Ppi = atoi(line + 4);             /* "Auto" -> 0 */
        } else if (!strncmp(line, "dpi ", 4)) {
            j.Dpi = atoi(line + 4);
        } else if (!strncmp(line, "start ", 6)) {
            char mode[8];
            sscanf(line + 6, "%7s %d %d", mode, &j.StartX, &j.StartY);
            j.Home = !strcmp(mode, "home");
        } else if (!strncmp(line, "park ", 5)) {
            sscanf(line + 5, "%d %d", &j.ParkX, &j.ParkY);
        } else if (!strcmp(line, "nopark")) {
            j.NoPark = 1;
        } else if (!strncmp(line, "scaley ", 7)) {
            j.ScaleY = atoi(line + 7);
        } else if (!strncmp(line, "depth ", 6)) {
            j.Depth = atoi(line + 6);
        } else if (!strncmp(line, "rasterpen ", 10)) {
            j.RasterPen = atoi(line + 10);
        } else if (!strncmp(line, "vectorpen0 ", 11)) {
            j.VectorPen0 = atoi(line + 11);
        } else if (!strncmp(line, "row ", 4)) {
            nrows++;
            if (pitch) {
                int y, left, dir, pos;
                unsigned long n, i;
                const char *h;
                sscanf(line + 4, "%d %d %d %n", &y, &left, &dir, &pos);
                h = line + 4 + pos;
                n = (unsigned long)strlen(h) / 2;
                lr = (MERC_LROW *)realloc(lr, sizeof(*lr) * (nlr + 1));
                lr[nlr].Y = y;
                lr[nlr].L = left;
                lr[nlr].N = n;
                lr[nlr].Lv = (unsigned char *)malloc(n + 1);
                for (i = 0; i < n; i++) {
                    lr[nlr].Lv[i] = (unsigned char)(hexval(h[2 * i]) << 4 | hexval(h[2 * i + 1]));
                    if (lr[nlr].Lv[i] > full)
                        full = lr[nlr].Lv[i];
                }
                nlr++;
            }
        }
    }
    if (pitch) {
        long r;
        unsigned long i;
        for (r = 0; r < nlr; r++)
            for (i = 0; i < lr[r].N; i++)
                if (lr[r].Lv[i])
                    lr[r].Lv[i] = (unsigned char)full;
        if (!merc_stamp_shoulder(lr, nlr, pitch, j.Dpi, full, curve)) {
            fprintf(stderr, "merc_stamp_shoulder failed\n");
            return 1;
        }
    }
    rewind(in);
    merc_init(&w, &m, &j, sink, out);
    while (fgets(line, sizeof(line), in)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!begun && (!strncmp(line, "row ", 4) || !strncmp(line, "vec ", 4) || !strcmp(line, "end"))) {
            merc_begin(&w, nrows > 0);
            begun = 1;
        }
        if (!strncmp(line, "rpen ", 5)) {
            merc_raster_pen(&w, atoi(line + 5));
        } else if (!strncmp(line, "row ", 4)) {
            int y, left, dir, pos;
            unsigned long n, i;
            const char *h;
            sscanf(line + 4, "%d %d %d %n", &y, &left, &dir, &pos);
            h = line + 4 + pos;
            n = (unsigned long)strlen(h) / 2;
            obj = (unsigned char *)realloc(obj, n + 1);
            for (i = 0; i < n; i++)
                obj[i] = (unsigned char)(hexval(h[2 * i]) << 4 | hexval(h[2 * i + 1]));
            if (pitch && ri < nlr)
                merc_row(&w, y, left, dir, lr[ri].Lv, lr[ri].N), ri++;
            else
                merc_row(&w, y, left, dir, obj, n);
        } else if (!strncmp(line, "vec ", 4) || !strcmp(line, "end")) {
            if (!rasterdone) {
                merc_end_raster(&w);
                rasterdone = 1;
            }
            if (line[0] == 'v') {
                int pen, pos, k;
                unsigned long npts, i;
                char *p;
                sscanf(line + 4, "%d %lu %n", &pen, &npts, &pos);
                xy = (int *)realloc(xy, sizeof(int) * 2 * (npts + 1));
                p = line + 4 + pos;
                for (i = 0; i < 2 * npts; i++) {
                    xy[i] = (int)strtol(p, &p, 10);
                }
                (void)k;
                merc_path(&w, pen, xy, npts);
            } else {
                merc_finish(&w);
            }
        }
    }
    merc_free(&w);
    free(obj);
    free(xy);
    fclose(in);
    if (fclose(out) || !w.Ok) {
        fprintf(stderr, "write failed\n");
        return 1;
    }
    return 0;
}
