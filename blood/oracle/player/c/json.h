/* The little JSON that the player needs: flat objects, found by a key's name. Of eta-send, the listening log and the suggestions add-on. Portable: tests/test_listening.c. SPDX-License-Identifier: MIT */
#ifndef JSON_H
#define JSON_H
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
const char *jfind(const char *j, const char *key);   /* its value; NULL: not there */
const char *jend(const char *p);                     /* one past the end of the value at p */
double jnum(const char *j, const char *key);         /* NAN: not there */
double jnum_or(const char *j, const char *key, double otherwise);
bool jbool(const char *j, const char *key);
char *jtext(const char *j, const char *key);         /* to free; NULL: not there, or no text */
bool jnext(const char **p, const char *end, char *out, size_t cap);   /* the next object of the array text at *p (ending at end), copied to out; false at the end */
char *jquote(const char *text);                      /* in its quotes; to free. What isn't UTF-8 becomes U+FFFD: it would spoil the whole file */
void jput(FILE *f, const char *text);
#endif
