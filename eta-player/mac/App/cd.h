/* A compact disc, drawn by arithmetic in any size. SPDX-License-Identifier: MIT */
#ifndef CD_H
#define CD_H
#include <stdint.h>
/* One above the other. Only the disc turns: light and shadow stay where the lamp is. */
typedef enum { CD_SHADOW, CD_DISC, CD_SHINE, CD_LAYERS } cd_layer;
/* px: side * side * 4 bytes, blue green red alpha, premultiplied. The disc is CD_PART of the side wide, in the middle: the rest is for the shadow. */
#define CD_PART 0.88f
void cd_draw(uint8_t *px, int side, cd_layer which);
#endif
