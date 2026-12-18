/* ETA additions to the driver (Main/eta.cpp). SPDX-License-Identifier: MIT */
#ifndef ETA_H
#define ETA_H

NTSTATUS EtaInit(void);
void EtaFree(void);
LONG EtaPpb(void);
void EtaStreamFormat(const WAVEFORMATEX *f);
void EtaStreamState(BOOLEAN running, BOOLEAN stopped);
void EtaWrite(const UCHAR *dma, ULONG dma_size, ULONG off, ULONG n);
NTSTATUS EtaProperty(PPCPROPERTY_REQUEST r);
BOOLEAN EtaIsPropset(const GUID *set);
#include "eta_drv.h"
extern volatile LONG EtaD[];   /* DIAG BUILD */
#define ETA_D(i) InterlockedIncrement(&EtaD[i])

#endif
