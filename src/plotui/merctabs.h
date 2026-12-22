/*
 * merctabs.h - Open-GCCLaser: dialog and control IDs of the Mercury's GL358-style tabs
 * (merctabs.c, merctabs.rc). Shared by C and the resource compiler.
 */
#ifndef MERCTABS_H
#define MERCTABS_H

#define IDD_MERC_OPTION     3001
#define IDD_MERC_PEN        3002
#define IDD_MERC_ADVANCE    3003
#define IDD_MERC_RASTER     3004
#define IDD_MERC_STAMP      3005
#define IDD_MERC_PAPER      3006

/* Option Setting */
#define IDC_MODE_BW         3100
#define IDC_MODE_3D         3101
#define IDC_MODE_STAMP      3102
#define IDC_DPI             3103
#define IDC_PPI             3104
#define IDC_PPI_SPIN        3105
#define IDC_MIRROR          3106
#define IDC_RUNWAY          3107
#define IDC_SOURCE          3108
#define IDC_INVERT          3109
#define IDC_FILE_SAVE       3110    /* File Function, as GL358's 1021..1027 */
#define IDC_FILE_LOAD       3111
#define IDC_FILE_ORIGINAL   3112
#define IDC_FILE_SAVEDEF    3113
#define IDC_FILE_DELETE     3114
#define IDC_FILE_HISTORY    3115
#define IDC_MODE_COLOR      3116

/* Pen Setting */
#define IDC_PENLIST         3200
#define IDC_PEN_SPEED       3201
#define IDC_PEN_SPEED_VAL   3202
#define IDC_PEN_POWER       3203
#define IDC_PEN_POWER_VAL   3204
#define IDC_PEN_RASTER      3205
#define IDC_PEN_VECTOR      3206
#define IDC_PEN_RAMP        3207    /* GL358's Blow control, labelled Ramp for the Mercury */
/* 3208 was the greyed Auto Focus box (removed in 0.3.0.44) */
#define IDC_PEN_NOTE        3209
#define IDC_PEN_COLOR       3210

/* Advance Setting */
#define IDC_POS_HOME        3300
#define IDC_POS_RELATIVE    3301
#define IDC_POS_CENTER      3302
#define IDC_POS_NOHOME      3303    /* "Without Home" */
#define IDC_BOTTOMUP        3304
#define IDC_CLUSTER         3305
#define IDC_CLUSTER_DIST    3306
#define IDC_SCALE_X         3307
#define IDC_SCALE_Y         3308
#define IDC_SCALE_X_VAL     3320
#define IDC_SCALE_Y_VAL     3321
#define IDC_ADV_HELP        3322
#define IDC_VEC_NORMAL      3310    /* + MERC_VEC_* */
#define IDC_VEC_ALLRASTER   3311
#define IDC_VEC_VECTOR      3312
#define IDC_VEC_OPTIMIZED   3313

/* Raster Setting */
#define IDC_CONTRAST        3400
#define IDC_CONTRAST_VAL    3401
#define IDC_HT_DITHER       3402
#define IDC_HT_ERRDIF       3403
#define IDC_HT_THRESHOLD    3404
#define IDC_THRESHOLD       3405
#define IDC_THRESHOLD_SPIN  3406
#define IDC_MATRIX          3407
#define IDC_PATTERN         3408
#define IDC_DIFFUSION       3409
#define IDC_GRP_DITHER      3410
#define IDC_GRP_ERRDIF      3411
#define IDC_LBL_MATRIX      3412
#define IDC_LBL_PATTERN     3413
#define IDC_LBL_DIFFUSION   3414
#define IDC_ENHANCE         3415

/* Stamp Parameter */
#define IDC_PITCH           3500
#define IDC_PITCH_SPIN      3501
#define IDC_SHOULDER        3510    /* + 0..15: the level boxes before 0.3.0.45 (now on the Advanced tab only) */
#define IDC_SHOULDER_DEF    3530
#define IDC_SHOULDER_GRAPH  3531
#define IDC_SHOULDER_A      3532    /* Adjusting bar: curve 0..20 */
#define IDC_SHOULDER_B      3533    /* Adjusting bar: length 1..15 */
#define IDC_SHOULDER_HELP   3534

/* Paper / Rotary */
#define IDC_ROTARY          3600
#define IDC_ROTDIA          3601
#define IDC_ROTOFF          3602
#define IDC_ROTPAGE         3603
#define IDC_ROTWIDTH        3604
#define IDC_PAPER_X         3605
#define IDC_PAPER_Y         3606
#define IDC_UNIT_MM         3607
#define IDC_UNIT_INCH       3608
#define IDC_UNIT_L1         3610    /* the five "mm" / "inch" labels: Paper X, Y, Diameter, Offset, Field width */
#define IDC_UNIT_L5         3614
#define IDC_PAPER_HELP      3615

#endif
