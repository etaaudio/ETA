/* ETA Player's side of ETA Meta, for Windows: starts it, sends orders, hears answers. ETA Meta is a program of its own. SPDX-License-Identifier: MIT */
#ifndef ENGINE_H
#define ENGINE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

typedef struct engine engine;
/* An answer: its n fields, and the picture if it has one. On a thread of its own, so copy what you need and post it to the window. n 0: the engine is gone. */
typedef void engine_hears(void *with, char **field, int n, const uint8_t *body, size_t size);
engine *engine_start(const wchar_t *exe, engine_hears *hears, void *with);   /* Only when the user pressed Start. NULL: it isn't there, so don't show its buttons */
bool engine_send(engine *e, ...);   /* fields, up to a NULL: engine_send(e, "save", "12", NULL) */
void *engine_end(engine *e);        /* stops what it does, and hears no more; not from hears. Its process, for you to close: it may still be putting files back */
#endif
