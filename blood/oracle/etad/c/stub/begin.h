/* Before every file of etad's C here: its variables go to sections of their own, so that shim.c can put them all back for the next test, and
 * what it logs is kept instead of written to stderr. SPDX-License-Identifier: MIT */
#ifndef BEGIN_H
#define BEGIN_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int c_log(FILE *f, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void c_exit(int code);
#define fprintf c_log
#define exit c_exit
/* the state's files, the clock, the name and chance are the test's */
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
FILE *c_fopen(const char *path, const char *how);
int c_fclose(FILE *f);
int c_unlink(const char *path);
int c_clock(int clock, struct timespec *t);
void c_random(void *b, size_t n);
int c_host_id(uint8_t *id);
#define fopen c_fopen
#define fclose c_fclose
#define unlink c_unlink
#define clock_gettime c_clock
#define arc4random_buf c_random
#define gethostname(name, n) (strcpy(name, "studio"), 0)
#define eta_state_save c_state_save
#define eta_state_load c_state_load
#define eta_device_id c_device_id
#define eta_host_id c_host_id
#if defined(__APPLE__)
/* Mach-O wants a segment and a section. shim.c reads them back with getsectiondata. */
#pragma clang section bss="__DATA,etad_bss" data="__DATA,etad_data"
#else
#pragma clang section bss="etad_bss" data="etad_data"
#endif
#endif
