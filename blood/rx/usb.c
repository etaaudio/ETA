/* Linux's usbfs, for usb.blood and usb_dac.blood: its requests and transfers are C structs, unions and macros, and the kernel writes into a
 * transfer long after the call that handed it over, so it can't be Blood's memory. Only that; what is sent, and what it means, is Blood's.
 * One DAC at a time. Not for two threads at once: whoever holds the DAC's lock (state.blood). SPDX-License-Identifier: MIT */
#include <errno.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define TRANSFERS  12   /* as in usb.blood */
#define MAX_PACKS  32
#define XFER_BYTES (MAX_PACKS * 1024)
#define MEM_BYTES  ((size_t)TRANSFERS * XFER_BYTES)
#define HIGH_SPEED 3

static int fd = -1;
static uint8_t *mem;   /* the USB controller reads it itself: nothing is copied on the way */
static union { struct usbdevfs_urb u; uint8_t room[sizeof(struct usbdevfs_urb) + MAX_PACKS * sizeof(struct usbdevfs_iso_packet_desc)]; } x[TRANSFERS];

/* As rx.Reaped in usb_dac.blood. */
struct etarx_reaped { uint32_t which, bad, count, actual[MAX_PACKS]; uint8_t data[4 * MAX_PACKS]; };

/* Its descriptors into b: how many bytes, 0 if it isn't a high speed device, or -errno: it can't be opened. */
int etarx_usb_open(const char *path, uint8_t *b, size_t cap)
{
    if ((fd = open(path, O_RDWR | O_CLOEXEC)) < 0) return -errno;
    ssize_t n = read(fd, b, cap);
    return n > 0 && ioctl(fd, USBDEVFS_GET_SPEED) == HIGH_SPEED ? (int)n : 0;
}

/* 0: no USB memory. */
int etarx_usb_map(void)
{
    void *m = mmap(NULL, MEM_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    mem = m == MAP_FAILED ? NULL : m;
    return mem != NULL;
}

void etarx_usb_close(void)
{
    if (mem) munmap(mem, MEM_BYTES);
    if (fd >= 0) close(fd);
    mem = NULL;
    fd = -1;
}

/* From snd-usb-audio: 0 or an errno. */
int etarx_usb_claim(int interface)
{
    struct usbdevfs_disconnect_claim c = { .interface = (unsigned)interface };
    return ioctl(fd, USBDEVFS_DISCONNECT_CLAIM, &c) ? errno : 0;
}

/* Back to it: the control interface first, snd-usb-audio takes the other with it. */
void etarx_usb_give_back(int control, int sound)
{
    unsigned is[2] = { (unsigned)control, (unsigned)sound };
    for (int i = 0; i < 2; i++) ioctl(fd, USBDEVFS_RELEASEINTERFACE, &is[i]);
    for (int i = 0; i < 2; i++) {
        struct usbdevfs_ioctl c = { .ifno = (int)is[i], .ioctl_code = USBDEVFS_CONNECT };
        ioctl(fd, USBDEVFS_IOCTL, &c);
    }
    etarx_usb_close();
}

/* A request to the DAC, a second at most: how many bytes went, or -errno. */
int etarx_usb_control(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint8_t *data, uint16_t len)
{
    struct usbdevfs_ctrltransfer c = { type, request, value, index, len, 1000, data };
    int n = ioctl(fd, USBDEVFS_CONTROL, &c);
    return n < 0 ? -errno : n;
}

/* 0 or an errno. */
int etarx_usb_setting(int interface, uint32_t alt)
{
    return ioctl(fd, USBDEVFS_SETINTERFACE, &(struct usbdevfs_setinterface){ (unsigned)interface, alt }) ? errno : 0;
}

/* Transfer i will have these packets. */
void etarx_usb_prepare(uint32_t i, uint8_t endpoint, const uint32_t *length, uint32_t count)
{
    if (i >= TRANSFERS || count > MAX_PACKS) return;
    struct usbdevfs_urb *u = &x[i].u;
    *u = (struct usbdevfs_urb){ .type = USBDEVFS_URB_TYPE_ISO, .endpoint = endpoint, .flags = USBDEVFS_URB_ISO_ASAP,
                                .buffer = mem + (size_t)i * XFER_BYTES, .number_of_packets = (int)count };
    for (uint32_t k = 0; k < count; k++) {
        u->iso_frame_desc[k] = (struct usbdevfs_iso_packet_desc){ .length = length[k] };
        u->buffer_length += (int)length[k];
    }
}

/* Sound for it, `at` bytes from its start. */
void etarx_usb_put(uint32_t i, uint32_t at, const uint8_t *b, size_t n)
{
    if (mem && i < TRANSFERS && at <= XFER_BYTES && n <= XFER_BYTES - at) memcpy(mem + (size_t)i * XFER_BYTES + at, b, n);
}

/* 0 or an errno. */
int etarx_usb_submit(uint32_t i) { return i < TRANSFERS && !ioctl(fd, USBDEVFS_SUBMITURB, &x[i].u) ? 0 : errno; }
void etarx_usb_discard(uint32_t i) { if (i < TRANSFERS) ioctl(fd, USBDEVFS_DISCARDURB, &x[i].u); }

/* A finished transfer: 0, or an errno: none (EAGAIN), or the DAC is gone (ENODEV). actual: 0 for a packet that failed. data: the first 4
 * bytes of each packet that the DAC sent. */
int etarx_usb_reap(struct etarx_reaped *r)
{
    struct usbdevfs_urb *u;
    if (ioctl(fd, USBDEVFS_REAPURBNDELAY, &u)) return errno;
    const uint8_t *b = u->buffer;
    r->which = (uint32_t)(((uint8_t *)u - (uint8_t *)x) / sizeof x[0]);
    r->bad = u->status != 0;
    r->count = (uint32_t)u->number_of_packets;
    for (uint32_t k = 0; k < r->count; b += u->iso_frame_desc[k++].length) {
        const struct usbdevfs_iso_packet_desc *p = &u->iso_frame_desc[k];
        r->bad += p->status != 0;
        r->actual[k] = p->status ? 0 : p->actual_length;
        if (u->endpoint & 0x80) memcpy(r->data + 4 * k, b, p->length < 4 ? p->length : 4);
    }
    return 0;
}
