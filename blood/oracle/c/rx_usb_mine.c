/* Blood's pretend DAC: rx/usb.c is asked as it is, and only the kernel's answers are pretended. SPDX-License-Identifier: MIT */
#define W(name) c_mine_##name
#include "rx_usb_world.h"
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

int ioctl(int fd, unsigned long req, ...)   /* ahead of libc's */
{
    va_list ap;
    va_start(ap, req);
    void *a = va_arg(ap, void *);
    va_end(ap);
    return _IOC_TYPE(req) == 'U' ? fake_ioctl(fd, req, a) : (int)syscall(SYS_ioctl, fd, req, a);
}
static bool denied;
void c_deny(uint8_t on) { denied = on; }
int open(const char *path, int flags, ...)   /* ahead of libc's: as if udev hadn't handed the DAC over yet, for 2.8.1's C too */
{
    va_list ap;
    va_start(ap, flags);
    int mode = flags & (O_CREAT | O_TMPFILE) ? va_arg(ap, int) : 0;
    va_end(ap);
    if (denied && strstr(path, "/usb/001/")) { errno = EACCES; return -1; }
    return (int)syscall(SYS_openat, AT_FDCWD, path, flags, mode);
}
uint64_t c_mine_mono(void) { return now_ns; }
void c_mine_sleep(uint64_t ns) { now_ns += ns; }

const uint8_t *c_world_heard(void);
int c_same_sound(void) { return !nheard || !memcmp(heard, c_world_heard(), nheard); }
uint32_t c_heard_at(uint64_t i) { return heard[i]; }
