/*
 * mercset.h - Mercury job settings, shared by the render DLL and the UI DLL.
 *
 * The settings live in the private DEVMODE (PLOTDEVMODE.merc), so they are saved with Printing
 * Preferences and travel with each job. A devmode without them (merc.Magic != MERCDM_MAGIC: a new
 * printer, or "Settings from: mercury.ini" chosen in the tree) uses MERCURY.INI in the driver folder.
 * Plain 32-bit fields only: 32-bit applications hand the same bytes to the 64-bit driver.
 */
#ifndef MERCSET_H
#define MERCSET_H

#define MERC_PEN_COUNT      16

#define MERC_MODE_BW        0
#define MERC_MODE_COLOR     1   /* GL358 Manual Color Fill: each fill solid on its nearest pen */
#define MERC_MODE_3D        2
#define MERC_MODE_STAMP     3

#define MERC_VEC_NORMAL     0   /* GL358 [VECTOR] VECT_DEF: hairlines cut, sorted by pen */
#define MERC_VEC_ALLRASTER  1   /* hairlines engraved as raster, no cuts */
#define MERC_VEC_VECTOR     2   /* cuts ordered inside-first (a shape inside another before it) */
#define MERC_VEC_OPTIMIZED  3   /* cuts ordered nearest-first from the head */

#define MERC_POS_HOME       0
#define MERC_POS_NOHOME     1   /* GL358 "Without Home": as Home, but no park move at the end */
#define MERC_POS_RELATIVE   2
#define MERC_POS_CENTER     3

typedef struct _MPEN {
    BYTE    R, G, B;
    int     Speed;          /* 0.1 % */
    int     Power;          /* % */
    int     Raster;
    int     Vector;
    int     Ramp;           /* GL358 Pen Setting "Ramp" (Blow control 1071 on the Mercury): bit in RS, 1 = on */
} MPEN;

typedef struct _MSET {
    int     Dpi;
    int     Ppi;            /* 0 = Auto */
    int     Mode;           /* MERC_MODE_* */
    int     Position;       /* MERC_POS_* */
    int     Mirror;
    int     UseRunway;
    int     Threshold;      /* B/W threshold mode: luminance below this burns (0..256) */
    int     Dither;         /* B/W: 1 = GL358 ordered dither (8x8 Dot), 0 = threshold */
    int     Diffusion;      /* B/W: 0 off, else GL358 error diffusion 1 Floyd, 2 Stucki, 3 Jarvis */
    int     Contrast;       /* GL358 contrast setting, shifts the dither level */
    int     Matrix;         /* dither matrix size 2..8 (GL358 default 8) */
    int     Pattern;        /* 0 Dot, 1 Bayer, 2 Corner (GL358 default Dot) */
    int     ParkX, ParkY;   /* Home park point, 0.01 mm */
    int     LenMax;         /* X origin, part 1: mm (GL358_MER.ini [MACHINE] LEN_MAX = 24), Home and rotary */
    int     MachOff;        /* X origin, part 2: 0.001 mm ([MACHINE] OFFSET = 1000), Home only; rotary uses RotaryOff */
    int     Pitch;          /* stamp: shoulder pitch, 0.001 mm (GL358 [PITCH] PITCH_DEF = 300) */
    int     Shoulder[16];   /* stamp: shoulder level curve, % (GL358 [SHOULDER] LEVEL_1..16) */
    int     VectorMode;     /* MERC_VEC_* */
    int     Rotary;         /* rotary fixture on */
    int     RotaryDia;      /* cylinder diameter, 0.001 mm (GL358 default 50 mm) */
    int     RotaryPage;     /* rotary: report a 440 mm x pi*d page (default, as GL358 does in a real job) */
    int     RotaryOff;      /* rotary: X offset, 0.001 mm; replaces the Home X offset */
    MPEN    Pen[MERC_PEN_COUNT];
    /* 0.3.0.36 (a devmode from before has none of these: MercUpgradeSettings fills them in) */
    int     BottomUp;       /* GL358 Bottom Up: raster rows sent bottom row first */
    int     Invert;         /* GL358 Invert: grey levels inverted inside the raster's box */
    int     Enhance;        /* GL358 Enhance (dithering) */
    int     RotaryWidth;    /* rotary field width (GL358 FIELD_X), 0.001 mm, default 440 mm */
    /* 0.3.0.40 */
    int     Cluster;        /* GL358 Cluster: a pen's raster objects closer than ClusterDist burn as one block */
    int     ClusterDist;    /* 0.001 mm (GL358 [CLUSTER] DIST_DEF = 10000) */
    /* 0.3.0.42 */
    int     ScaleX, ScaleY; /* GL358 Scaling: the job n/1000 bigger in X / Y (-50..50, GL358's slider); see MercScaledDpi */
} MSET;

#define MSET_V1_SIZE        ((DWORD)(size_t)&((MSET *)0)->BottomUp)   /* MSET up to 0.3.0.35 */
#define MSET_V2_SIZE        ((DWORD)(size_t)&((MSET *)0)->Cluster)    /* 0.3.0.36 - 0.3.0.39 */
#define MSET_V3_SIZE        ((DWORD)(size_t)&((MSET *)0)->ScaleX)     /* 0.3.0.40 - 0.3.0.41 */
#define MERC_SCALE_MAX      50

/* GL358 Scaling (ValidatePlotInfo 0x40c5f7): the resolution reported to Windows, so programs draw the
   design n/1000 bigger; the job itself still says dpi. */
#define MercScaledDpi(dpi, n)   ((((1000 + (n)) * (dpi)) + 500) / 1000)

#define MERCDM_MAGIC        0x4352454DUL    /* 'MERC' */

typedef struct _MERCDM {
    DWORD   Magic;          /* MERCDM_MAGIC = S is valid; 0 = use MERCURY.INI */
    DWORD   Size;           /* sizeof(MSET) */
    MSET    S;
} MERCDM;

extern const BYTE MercDefPenRGB[MERC_PEN_COUNT][3];
extern const int  MercDefShoulder[16];           /* GL358 [SHOULDER] LEVEL_1..16, % */
/* GL358's Stamp "Adjusting bar" scroll bars (GL358_MERUI 0x40cdb0): curve 0..20 (10 = straight),
   length 1..15 (15 = the whole ramp). Levels 2..16 follow from them; level 1 is left as it is. */
#define MERC_BAR_CURVE_MAX  20
#define MERC_BAR_CURVE_DEF  10
#define MERC_BAR_LEN_MIN    1
#define MERC_BAR_LEN_MAX    15
void MercShoulderFromBars(int curve, int len, int shoulder[16]);
BOOL MercBarsFromShoulder(const int shoulder[16], int *curve, int *len);   /* FALSE: no bar setting gives it */

void MercLoadSettings(MSET *s, HMODULE hMod);   /* defaults, then MERCURY.INI next to hMod */
void MercClampSettings(MSET *s);                /* force every field into its valid range */
/* A settings block of an older size: TRUE if it can be used (missing fields get defaults). */
BOOL MercUpgradeSettings(MSET *s, DWORD size);

/* GL358 parameter files (*.MER), mercfile.c. Read applies the file's settings over s and returns
   how many of its settings couldn't be applied (listed in notes), or -1 no file, -2 not a MER file. */
int  MercFileRead(PCWSTR path, MSET *s, PWSTR notes, size_t cch);
BOOL MercFileWrite(PCWSTR path, const MSET *s, int fieldX, int fieldY);   /* field: 0.001 mm */
int  MercContrastFromBar(int bar);              /* GL358 contrast bar -50..50 -> our -255..255 */
int  MercContrastToBar(int c);

#endif
