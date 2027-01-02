#ifndef ZIRAN_TERMINAL_STYLED_LINE_H
#define ZIRAN_TERMINAL_STYLED_LINE_H
#include "screen.h"

/* Zero inherits a color. Other values are caller-defined palette indices. */
typedef struct {
  uint16_t add, remove;
  uint8_t fg, bg, underline;
} ZxLineStyle;

typedef struct {
  const unsigned char *text;
  size_t size;
  ZxLineStyle style;
} ZxLineSpan;

typedef struct {
  size_t span, start, end;
  uint16_t column;
} ZxLineCell;

enum { ZX_LINE_LEFT, ZX_LINE_CENTER, ZX_LINE_RIGHT };

static inline ZxLineStyle zx_line_patch(ZxLineStyle base, ZxLineStyle top) {
  if (top.fg) {
    base.fg = top.fg;
  }
  if (top.bg) {
    base.bg = top.bg;
  }
  if (top.underline) {
    base.underline = top.underline;
  }
  base.add = (base.add & ~top.remove) | top.add;
  base.remove = (base.remove & ~top.add) | top.remove;
  return base;
}

/* Render one unwrapped row of valid UTF-8 into at most columns cell writes.
 * Only the first column of a wide symbol is written. Styles of visited spans
 * are resolved in place. Each span starts a separate grapheme stream. */
static inline size_t zx_styled_line(ZxLineSpan *spans, size_t count, ZxLineStyle text,
                                    ZxLineStyle line, uint16_t columns, int alignment,
                                    ZxLineCell *cells) {
  ZxLineStyle base = zx_line_patch(text, line);
  size_t used = 0;
  unsigned x = 0;
  for (size_t i = 0; i < count && x < columns; ++i) {
    ZxLineSpan *span = spans + i;
    span->style = zx_line_patch(base, span->style);
    const unsigned char *s = span->text;
    for (size_t at = 0; at < span->size && x < columns;) {
      size_t start = at;
      unsigned width;
      if (s[at] < 128 && (at + 1 == span->size || s[at + 1] < 128)) {
        unsigned c = s[at++];
        if (c < 32 || c == 127) {
          continue;
        }
        width = 1;
      } else {
        at = zx_screen_cluster(s, span->size, start);
        width = (uint16_t)zx_screen_width(s + start, at - start);
        /* Terminals display halfwidth katakana sound marks in their own cells. */
        for (size_t j = start; j + 2 < at && width < UINT16_MAX; ++j) {
          if (s[j] == 0xef && s[j + 1] == 0xbe &&
              (s[j + 2] == 0x9e || s[j + 2] == 0x9f)) {
            ++width;
          }
        }
        if (!width || width > columns) {
          continue;
        }
        if (width > columns - x) {
          goto align;
        }
      }
      cells[used++] = (ZxLineCell){i, start, at, (uint16_t)x};
      x += width;
    }
  }
align:
  if (alignment != ZX_LINE_LEFT) {
    unsigned offset = alignment == ZX_LINE_CENTER ? columns / 2 - x / 2 : columns - x;
    for (size_t i = 0; i < used; ++i) {
      cells[i].column += offset;
    }
  }
  return used;
}
#endif
