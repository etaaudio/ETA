/* ETA speaker driver <-> eta-send. SPDX-License-Identifier: MIT
 *
 * Plain C, shared by the kernel driver and user mode. eta-send opens the
 * speaker's wave filter (a KSCATEGORY_AUDIO interface ending in "wavespeaker")
 * and sends IOCTL_KS_PROPERTY requests in this property set:
 *
 *   ETA_PROP_READ (GET): input after the KSPROPERTY is a 64-bit stream byte
 *   position to read from (~0 = just report). Output is eta_drv_read followed
 *   by up to the rest of the buffer of played audio, in the stream's format,
 *   starting at `start`. A position outside the ring returns no data and
 *   start = write_pos.
 *
 *   ETA_PROP_PPB (SET): a 32-bit rate offset in parts per billion, clamped to
 *   +-ETA_DRV_PPB_CAP. The device's clock (the rate Windows plays at) runs at
 *   nominal * (1 + ppb / 1e9) of QPC time, so eta-send makes it follow the DAC. */
#ifndef ETA_DRV_H
#define ETA_DRV_H

/* {5A1F6E3C-9B0D-4E57-A2C1-7D3B9E0F4A61} */
#define ETA_DRV_PROPSET 0x5a1f6e3c, 0x9b0d, 0x4e57, { 0xa2, 0xc1, 0x7d, 0x3b, 0x9e, 0x0f, 0x4a, 0x61 }
#define ETA_PROP_READ 1
#define ETA_PROP_PPB  2
#define ETA_PROP_DIAG 3   /* DIAG BUILD: GET, ETA_D_N LONG counters for the current stream */
enum { ETA_D_TICK, ETA_D_RUN, ETA_D_STOP, ETA_D_NPB, ETA_D_DMA, ETA_D_SW, ETA_D_SW_OK, ETA_D_SW_LATE,
       ETA_D_SW_OVER, ETA_D_SW_NOTRUN, ETA_D_SW_SAME, ETA_D_SW_NEXT, ETA_D_LASTDELTA, ETA_D_FIRST_PKT,
       ETA_D_FIRST_CNT, ETA_D_INTO_MIN, ETA_D_INTO_MAX, ETA_D_GPC, ETA_D_EVT, ETA_D_POS, ETA_D_N };

#define ETA_DRV_RING_BYTES (8u << 20)   /* power of two: 0.74 s at 1,411.2 kHz x 8 bytes */
#define ETA_DRV_PPB_CAP    500000

typedef struct {
    unsigned long long start;       /* stream byte position of the first data byte */
    unsigned long long write_pos;   /* bytes played since the stream started */
    unsigned int gen;               /* changes when a stream is created or stopped */
    unsigned int running;           /* 1 while Windows is playing */
    unsigned int rate;
    unsigned short channels, block_align, bits, valid_bits, is_float, pad;
    unsigned int bytes;             /* data bytes that follow */
} eta_drv_read;

#endif
