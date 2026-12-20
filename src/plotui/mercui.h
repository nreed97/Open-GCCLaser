/*
 * mercui.h - Open-GCCLaser: the Mercury settings tree. See mercui.c.
 */
#ifndef MERCUI_H
#define MERCUI_H

BOOL MercUIIsMercury(PPRINTERINFO pPI);
VOID MercUITrace(const char *fmt, ...);
VOID MercUISaveDefault(PPRINTERINFO pPI);
const char *MercUIDmInfo(const VOID *pdm, char *buf, size_t cb);
UINT MercUICreateItems(PPRINTERINFO pPI, POPTITEM pOI);    /* pOI NULL: count only */
LONG MercUICallBack(PPRINTERINFO pPI, PCPSUICBPARAM pCB);
VOID MercUISave(PPRINTERINFO pPI);
VOID MercUIGet(PPRINTERINFO pPI, MSET *s);                 /* the tree's items -> s */
VOID MercUIPut(PPRINTERINFO pPI, const MSET *s);           /* s -> the tree's items */
BOOL MercUISourceIsIni(PPRINTERINFO pPI);
VOID MercUISetSource(PPRINTERINFO pPI, BOOL fromIni);
LONG MercUIDiffusionSel(PPRINTERINFO pPI);
VOID MercUISetPenColour(PPRINTERINFO pPI, int k, BYTE r, BYTE g, BYTE b);

/* merctabs.c: the GL358-style tabs */
VOID MercUIAddPages(PPRINTERINFO pPI, PPROPSHEETUI_INFO pPSUIInfo);
extern DLGPAGE MercTreePage;                               /* the tree, as the "Advanced" tab */

#endif
