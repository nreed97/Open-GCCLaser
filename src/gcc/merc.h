/*
 * merc.h - GCC Mercury LaserPro stream encoder (MACH_TYPE 0: HP-GL/2 with embedded raster rows).
 *
 * Portable C (no Windows headers) so the driver and tools/merctest share it. Every rule here is
 * checked byte for byte against the captures in tests/golden/ by tools/merctest. See
 * docs/REBUILD_SCOPE.md section 2 for the protocol.
 *
 * Call order for one page:
 *   merc_init(&w, &machine, &job, sink, ctx)
 *   merc_begin(&w, has_raster)          header, start move, raster setup
 *   merc_row(&w, y, left, dir, obj, n)  zero or more rows, top to bottom (or bottom to top)
 *   merc_raster_pen(&w, pen)            between rows: the following rows burn with another pen
 *   merc_end_raster(&w)                 ESC%E (also needed when there are no rows)
 *   merc_path(&w, pen, pts, n)          zero or more vector paths, in output order
 *   merc_finish(&w)                     end move + PG
 * All coordinates are dots at the job DPI, relative to the job origin (the head's position
 * when the job starts; for Home jobs the machine origin).
 */
#ifndef MERC_H
#define MERC_H

#ifdef __cplusplus
extern "C" {
#endif

#define MERC_PENS       16
#define MERC_PPI_AUTO   0

typedef struct _MERC_MACHINE {      /* [MACHINE] in GL358_MER.ini */
    int SpeedMax;                   /* SPEED_MAX, mm/s at 100 % (1067) */
    int Acc;                        /* ACC, g (3) */
    int LenMin, LenMax;             /* LEN_MIN, LEN_MAX, mm (3, 24) */
    int MaxFreqRast, MaxFreqVect;   /* MAX_FREQ_RAST, MAX_FREQ_VECT (200, 200) */
    int MinFreq;                    /* MIN_FREQ (4300) */
} MERC_MACHINE;

typedef struct _MERC_PEN {
    int Speed;                      /* 0.1 % units (VS), 1..1000 */
    int Power;                      /* % (FS), 0..100 */
    int NoRamp;                     /* 1 = Ramp off: clears this pen's bit in RS (0 = on, GL358's default) */
} MERC_PEN;

typedef struct _MERC_JOB {
    char        Name[128];          /* ESC%N job name (Latin-1) */
    MERC_PEN    Pens[MERC_PENS];
    int         Ppi;                /* 30..1500, or MERC_PPI_AUTO */
    int         Dpi;
    int         Home;               /* 1: PA start and park at the end; 0: PR start, return to origin */
    int         StartX, StartY;     /* first raster row's start (or vector start) */
    int         ParkX, ParkY;       /* Home only: where the head parks at the end */
    int         Depth;              /* 1: ESC%A 1-bit rows; 8: ESC%D 8-bit levels (3D / stamp) */
    int         RasterPen;          /* pen selected for the raster block (1..16) */
    int         VectorPen0;         /* vector-only jobs: pen selected before ESC%E */
    int         UseRunway;          /* "Use Acceleration Area"; 1 in every capture so far */
    int         ScaleY;             /* rotary: SC Y value (merc_rotary_scale), 0 = flat bed (SC Y = Dpi).
                                       A rotary Home job also ends without the park move. */
    int         NoPark;             /* Home only: end without the park move (GL358 "Without Home") */
} MERC_JOB;

typedef int (*MERC_SINK)(void *ctx, const void *data, unsigned long len);   /* nonzero = ok */

typedef struct _MERC_WRITER {
    MERC_MACHINE    M;
    MERC_JOB        J;
    MERC_SINK       Sink;
    void           *Ctx;
    int             Ok;
    int             HeadX, HeadY;   /* where the driver believes the head is */
    int             Rows;           /* rows written so far */
    int             PrevY;
    int             PadBytes;       /* runway bytes at each end of a row */
    int             CurPen;         /* last SP in the vector section, 0 = none yet */
    int             Paths;
    int             HasRaster;
    int             RasPen;         /* pen the raster rows burn with now */
    unsigned char  *Buf;            /* row scratch: padded row + RLE output */
    unsigned long   BufSize;
} MERC_WRITER;

void merc_default_machine(MERC_MACHINE *m);
void merc_freqs(const MERC_MACHINE *m, int ppi, int speed, int *r, int *v, int *f);
int  merc_runway_bytes(const MERC_MACHINE *m, int speed, int dpi, int depth);
/* Rotary fixture: SC Y value for a cylinder of diameter_um (0.001 mm). GL358: diameter * dpi / 88973,
   rounded down, so an 88.973 mm cylinder needs no scaling (50 mm -> 280, 75 mm -> 421 at 500 DPI). */
int  merc_rotary_scale(int diameter_um, int dpi);

/* Stamp shoulder. Rows of one level byte per dot (byte i at x = L + i), sorted by Y ascending; a missing
   row or a dot outside a row is unburned. Every burned dot whose chessboard distance k to the nearest
   unburned dot is 1..N, N = floor(P) - 1 with P = pitch in dots, gets full * LEVEL((k + 0.6) / P) / 100,
   LEVEL(f) = the largest curve entry <= f %. Fitted to GL358's 0.3 mm and 1 mm stamp captures (every
   dot matches). Returns 0 if rows are out of order or memory runs out (rows then unchanged). */
typedef struct _MERC_LROW {
    long            Y, L;
    unsigned long   N;
    unsigned char  *Lv;
} MERC_LROW;
int  merc_stamp_shoulder(MERC_LROW *rows, long nrows, int pitch_um, int dpi, int full, const int curve[16]);
unsigned long merc_rle(const unsigned char *in, unsigned long n, unsigned char *out);

int  merc_init(MERC_WRITER *w, const MERC_MACHINE *m, const MERC_JOB *j, MERC_SINK sink, void *ctx);
int  merc_begin(MERC_WRITER *w, int has_raster);
int  merc_row(MERC_WRITER *w, int y, int left, int dir, const unsigned char *obj, unsigned long n);
/* Manual Color Fill: GL358 keeps one raster block and sends SP<pen>; before the move to the first row
   of each pen's pass (fill-color capture). Does nothing if pen is already the raster pen. */
int  merc_raster_pen(MERC_WRITER *w, int pen);
int  merc_end_raster(MERC_WRITER *w);
int  merc_path(MERC_WRITER *w, int pen, const int *xy, unsigned long npts);
int  merc_finish(MERC_WRITER *w);
void merc_free(MERC_WRITER *w);

#ifdef __cplusplus
}
#endif
#endif
