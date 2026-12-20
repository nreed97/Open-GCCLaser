/*
 * mercui.h - Open-GCCLaser: the Mercury settings tree. See mercui.c.
 */
#ifndef MERCUI_H
#define MERCUI_H

BOOL MercUIIsMercury(PPRINTERINFO pPI);
UINT MercUICreateItems(PPRINTERINFO pPI, POPTITEM pOI);    /* pOI NULL: count only */
LONG MercUICallBack(PPRINTERINFO pPI, PCPSUICBPARAM pCB);
VOID MercUISave(PPRINTERINFO pPI);

#endif
