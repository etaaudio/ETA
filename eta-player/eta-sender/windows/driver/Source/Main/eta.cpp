/* ETA: the ring of played audio that eta-send reads, and the clock
 * offset it sets. SPDX-License-Identifier: MIT (new code, not from the sample)
 *
 * One render stream at a time (the speaker pin allows one instance). The
 * stream copies each block it "plays" into the ring at DISPATCH_LEVEL; the
 * property handler copies it out at PASSIVE_LEVEL. One spinlock covers both.
 * Everything here is nonpaged: it runs with the lock held. */
#include <portcls.h>
#include <ks.h>
#include <ksmedia.h>
#include "eta_drv.h"
#include "eta.h"

#define ETA_POOLTAG 'TFWW'

static const GUID EtaPropset = { ETA_DRV_PROPSET };

static struct {
    KSPIN_LOCK lock;
    UCHAR *ring;
    ULONGLONG wpos;
    ULONG gen, running, rate;
    USHORT channels, block_align, bits, valid_bits, is_float;
    volatile LONG ppb;
} g;

#pragma code_seg("PAGE")
NTSTATUS EtaInit(void)
{
    PAGED_CODE();
    KeInitializeSpinLock(&g.lock);
    g.ring = (UCHAR *)ExAllocatePool2(POOL_FLAG_NON_PAGED, ETA_DRV_RING_BYTES, ETA_POOLTAG);
    return g.ring ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

void EtaFree(void)
{
    PAGED_CODE();
    if (g.ring) ExFreePoolWithTag(g.ring, ETA_POOLTAG);
    g.ring = NULL;
}
#pragma code_seg()

LONG EtaPpb(void) { return g.ppb; }

void EtaStreamFormat(const WAVEFORMATEX *f)
{
    KIRQL irql;
    KeAcquireSpinLock(&g.lock, &irql);
    g.gen++;
    g.wpos = 0;
    g.running = 0;
    g.rate = f->nSamplesPerSec;
    g.channels = f->nChannels;
    g.block_align = f->nBlockAlign;
    g.bits = f->wBitsPerSample;
    g.valid_bits = f->wBitsPerSample;
    g.is_float = f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
    if (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE && f->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
        const WAVEFORMATEXTENSIBLE *x = (const WAVEFORMATEXTENSIBLE *)f;
        g.valid_bits = x->Samples.wValidBitsPerSample;
        g.is_float = x->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT;   /* EXTRACT_WAVEFORMATEX_ID: no ksguid link needed */
    }
    KeReleaseSpinLock(&g.lock, irql);
}

void EtaStreamState(BOOLEAN running, BOOLEAN stopped)
{
    KIRQL irql;
    KeAcquireSpinLock(&g.lock, &irql);
    g.running = running;
    if (stopped) { g.gen++; g.wpos = 0; }
    KeReleaseSpinLock(&g.lock, irql);
}

/* `n` bytes the device just played, from the cyclic DMA buffer at `off`. */
void EtaWrite(const UCHAR *dma, ULONG dma_size, ULONG off, ULONG n)
{
    KIRQL irql;
    if (!g.ring || !dma_size) return;
    KeAcquireSpinLock(&g.lock, &irql);
    while (n) {
        ULONG run = min(n, dma_size - off);
        /* The client picks dma_size, so a run can outsize the ring: only its last
         * ring's worth can be read back anyway, so skip the rest. */
        if (run > ETA_DRV_RING_BYTES) {
            ULONG skip = run - ETA_DRV_RING_BYTES;
            g.wpos += skip;
            off += skip;
            n -= skip;
            run = ETA_DRV_RING_BYTES;
        }
        ULONG w = (ULONG)(g.wpos & (ETA_DRV_RING_BYTES - 1)), k = min(run, ETA_DRV_RING_BYTES - w);
        RtlCopyMemory(g.ring + w, dma + off, k);
        if (k < run) RtlCopyMemory(g.ring, dma + off + k, run - k);
        g.wpos += run;
        off = (off + run) % dma_size;
        n -= run;
    }
    KeReleaseSpinLock(&g.lock, irql);
}

/* The client wrote the last `n` bytes the device played only after they were
 * played (issue #52: event-mode players that fill the playing packet). Copy them
 * again from the DMA buffer, where they end at `end`, over what EtaWrite put in
 * the ring. eta-send reads several ms behind the ring's end, so it hasn't read
 * them yet. Call with the stream's position lock held, so no EtaWrite runs between. */
void EtaRewrite(const UCHAR *dma, ULONG dma_size, ULONG end, ULONG n)
{
    KIRQL irql;
    if (!g.ring || !dma_size || n > dma_size || n > ETA_DRV_RING_BYTES) return;
    KeAcquireSpinLock(&g.lock, &irql);
    if (n <= g.wpos) {
        ULONGLONG pos = g.wpos - n;
        ULONG off = (end + dma_size - n) % dma_size;
        while (n) {
            ULONG run = min(n, dma_size - off);
            ULONG w = (ULONG)(pos & (ETA_DRV_RING_BYTES - 1)), k = min(run, ETA_DRV_RING_BYTES - w);
            RtlCopyMemory(g.ring + w, dma + off, k);
            if (k < run) RtlCopyMemory(g.ring, dma + off + k, run - k);
            pos += run;
            off = (off + run) % dma_size;
            n -= run;
        }
    }
    KeReleaseSpinLock(&g.lock, irql);
}

static NTSTATUS Read(PPCPROPERTY_REQUEST r)
{
    if (r->ValueSize < sizeof(eta_drv_read) || !r->Value) {
        r->ValueSize = sizeof(eta_drv_read);
        return STATUS_BUFFER_OVERFLOW;
    }
    ULONGLONG want = r->InstanceSize >= sizeof(ULONGLONG) && r->Instance ? *(const ULONGLONG *)r->Instance : ~0ull;
    eta_drv_read *h = (eta_drv_read *)r->Value;
    UCHAR *out = (UCHAR *)(h + 1);
    ULONG cap = r->ValueSize - sizeof *h;
    KIRQL irql;
    KeAcquireSpinLock(&g.lock, &irql);
    RtlZeroMemory(h, sizeof *h);
    h->write_pos = g.wpos;
    h->gen = g.gen;
    h->running = g.running;
    h->rate = g.rate;
    h->channels = g.channels;
    h->block_align = g.block_align;
    h->bits = g.bits;
    h->valid_bits = g.valid_bits;
    h->is_float = g.is_float;
    ULONGLONG keep = ETA_DRV_RING_BYTES / 2;   /* the writer may be mid-way through the rest */
    if (want > g.wpos || g.wpos - want > keep || !g.block_align) want = g.wpos;
    ULONG n = (ULONG)min((ULONGLONG)cap, g.wpos - want);
    if (g.block_align) n -= n % g.block_align;
    h->start = want;
    h->bytes = n;
    ULONG rpos = (ULONG)(want & (ETA_DRV_RING_BYTES - 1)), k = min(n, ETA_DRV_RING_BYTES - rpos);
    if (n) RtlCopyMemory(out, g.ring + rpos, k);
    if (k < n) RtlCopyMemory(out + k, g.ring, n - k);
    KeReleaseSpinLock(&g.lock, irql);
    r->ValueSize = sizeof *h + n;
    return STATUS_SUCCESS;
}

/* Called from the wave filter's property handler for EtaPropset. */
NTSTATUS EtaProperty(PPCPROPERTY_REQUEST r)
{
    if (!g.ring) return STATUS_DEVICE_NOT_READY;
    switch (r->PropertyItem->Id) {
    case ETA_PROP_READ:
        if (!(r->Verb & KSPROPERTY_TYPE_GET)) return STATUS_INVALID_DEVICE_REQUEST;
        return Read(r);
    case ETA_PROP_PPB: {
        if (!(r->Verb & KSPROPERTY_TYPE_SET)) return STATUS_INVALID_DEVICE_REQUEST;
        if (r->ValueSize < sizeof(LONG) || !r->Value) return STATUS_BUFFER_TOO_SMALL;
        LONG v = *(const LONG *)r->Value;
        if (v > ETA_DRV_PPB_CAP) v = ETA_DRV_PPB_CAP;
        if (v < -ETA_DRV_PPB_CAP) v = -ETA_DRV_PPB_CAP;
        InterlockedExchange(&g.ppb, v);
        return STATUS_SUCCESS;
    }
    }
    return STATUS_INVALID_DEVICE_REQUEST;
}

BOOLEAN EtaIsPropset(const GUID *set) { return (BOOLEAN)IsEqualGUIDAligned(*set, EtaPropset); }
