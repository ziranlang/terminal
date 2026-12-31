#ifndef ZIRAN_TERMINAL_WIDTH16_H
#define ZIRAN_TERMINAL_WIDTH16_H
#include "width16-data.h"

/* Unicode 16 narrow profile for measuring text before terminal layout. */
static inline unsigned zx_w16_class_of(unsigned c) {
  if (c > 0x10ffff) {
    c = 0xfffd;
  }
  return zx_w16_class[256 * zx_w16_page[c >> 8] + (c & 255)];
}

/* Controls have no standalone terminal width. */
static inline int zx_terminal_scalar16(unsigned c) {
  unsigned width = zx_w16_scalar[zx_w16_class_of(c)];
  return width == 255 ? -1 : (int)width;
}

/* Start at zero and feed scalars right to left. Keep state between chunks.
 * The low bits encode the signed change in columns, biased by one. A Khmer
 * coeng or Tifinagh joiner can remove a column already counted on the right. */
static inline int zx_terminal_prepend16(unsigned c, unsigned *state) {
  unsigned index = zx_w16_class_of(c) * ZX_W16_STATES + *state;
  unsigned step = zx_w16_step[index];
  *state = step >> 3;
  return (int)(step & 7) - 1;
}
#endif
