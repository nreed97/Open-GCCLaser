/*
 * mercury.h - GCC Mercury LaserPro render path for the MSPLOT-based driver.
 *
 * Active when the data file is MERCURY.PCD (MSPLOT overwrites the PCD's DeviceName). GDI renders each page into a
 * 24-bit RGB band surface at the job DPI. The drawing hooks record every object's bounds (row
 * spans come from object bounds, like GL358) and let GDI draw; hairline strokes are captured as
 * vectors instead of drawn. Each finished band is converted into raster rows; at the end of the
 * page src/gcc/merc.c writes the Mercury stream.
 *
 * Settings come from MERCURY.INI in the driver directory (defaults = GL358's defaults) until the
 * Phase 4 property pages exist.
 */
#ifndef MERCURY_H
#define MERCURY_H

#define MERC_MODE_BW        0
#define MERC_MODE_3D        2
#define MERC_MODE_STAMP     3

#define MERC_VEC_NORMAL     0   /* GL358 [VECTOR] VECT_DEF: hairlines cut, sorted by pen */
#define MERC_VEC_ALLRASTER  1   /* hairlines engraved as raster, no cuts */
#define MERC_VEC_VECTOR     2   /* cuts ordered inside-first (a shape inside another before it) */
#define MERC_VEC_OPTIMIZED  3   /* cuts ordered nearest-first from the head */

#define MERC_POS_HOME       0
#define MERC_POS_RELATIVE   2
#define MERC_POS_CENTER     3

void  MercTrace(const char *fmt, ...);
BOOL  MercIsMercury(PPDEV pPDev);
BOOL  MercIsMercuryDataFile(PCWSTR pwszDataFile);  /* ...\\MERCURY.PCD */
PPDEV MercPdev(SURFOBJ *pso);               /* the PDEV if pso is a Mercury surface, else NULL */
BOOL  MercCreate(PPDEV pPDev);              /* allocate state, load settings */
void  MercDestroy(PPDEV pPDev);
LONG  MercDpi(PPDEV pPDev);
void  MercRotaryForm(PPDEV pPDev);          /* rotary: page 440 mm x pi * diameter */
void  MercPatchCaps(PPDEV pPDev, GDIINFO *pGdi, DEVINFO *pDev);
void  MercSetDocName(PPDEV pPDev, PCWSTR pwDocName);
void  MercResetPDEV(PPDEV pOld, PPDEV pNew);

HSURF MercEnableSurface(PPDEV pPDev);
void  MercDisableSurface(PPDEV pPDev);
BOOL  MercStartPage(PPDEV pPDev);
BOOL  MercSendPage(PPDEV pPDev);
BOOL  MercStartBanding(PPDEV pPDev, POINTL *pptl);
BOOL  MercNextBand(PPDEV pPDev, POINTL *pptl);

BOOL MercBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush,
                ROP4 rop4);
BOOL MercStretchBlt(SURFOBJ *psoDest, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                    COLORADJUSTMENT *pca, POINTL *pptlHTOrg, RECTL *prclDest, RECTL *prclSrc,
                    POINTL *pptlMask, ULONG iMode);
BOOL MercCopyBits(SURFOBJ *psoDest, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclDest,
                  POINTL *pptlSrc);
BOOL MercFillPath(SURFOBJ *pso, PATHOBJ *ppo, CLIPOBJ *pco, BRUSHOBJ *pbo, POINTL *pptlBrushOrg,
                  MIX mix, FLONG flOptions);
BOOL MercStrokeAndFillPath(SURFOBJ *pso, PATHOBJ *ppo, CLIPOBJ *pco, XFORMOBJ *pxo, BRUSHOBJ *pboStroke,
                           LINEATTRS *plineattrs, BRUSHOBJ *pboFill, POINTL *pptlBrushOrg, MIX mixFill,
                           FLONG flOptions);
BOOL MercStrokePath(SURFOBJ *pso, PATHOBJ *ppo, CLIPOBJ *pco, XFORMOBJ *pxo, BRUSHOBJ *pbo,
                    POINTL *pptlBrushOrg, LINEATTRS *plineattrs, MIX mix);
BOOL MercPaint(SURFOBJ *pso, CLIPOBJ *pco, BRUSHOBJ *pbo, POINTL *pptlBrushOrg, MIX mix);
BOOL MercTextOut(SURFOBJ *pso, STROBJ *pstro, FONTOBJ *pfo, CLIPOBJ *pco, RECTL *prclExtra,
                 RECTL *prclOpaque, BRUSHOBJ *pboFore, BRUSHOBJ *pboOpaque, POINTL *pptlOrg, MIX mix);

#endif
