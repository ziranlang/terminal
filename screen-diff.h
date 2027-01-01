#ifndef ZIRAN_TERMINAL_SCREEN_DIFF_H
#define ZIRAN_TERMINAL_SCREEN_DIFF_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Decides what to send to the terminal when one screen replaces another. A wide character
 * covers the cells after it, whose own content does not show. */
enum {
  ZX_CELL_SAME = 1, /* Equal in every way. */
  ZX_CELL_SAME_TEXT = 2,
  ZX_CELL_BLANK = 4,
  ZX_CELL_OLD_BLANK = 8,
  ZX_CELL_STYLED = 16,      /* Bold, underlined and so on. */
  ZX_CELL_OLD_VISIBLE = 32, /* The old style shows even on a blank. */
  ZX_CELL_EMOJI = 64,       /* Some terminals do not clear the second column of these. */
  ZX_CELL_SKIP = 128,       /* Never send: an image is here. */
  ZX_CELL_FORCED = 256,     /* The width does not follow from the text. */
  ZX_CELL_ALWAYS = 512,     /* Send also when it is the same. */
  ZX_CELL_OTHER_BACK = 1024 /* Another background than at the end of the row. */
};
typedef struct ZxScreenPair {
  uint16_t width, old_width, flags;
} ZxScreenPair;

static inline size_t zx_screen_diff_columns(uint16_t width) { return width ? width : 1; }

/* The last column with something to draw. After it, one command can clear the row. */
static inline size_t zx_screen_diff_drawn(const ZxScreenPair *row, size_t width) {
  size_t last = 0;
  for (size_t x = 0; x < width; x += zx_screen_diff_columns(row[x].width))
    if (!(row[x].flags & ZX_CELL_BLANK) ||
        row[x].flags & (ZX_CELL_OTHER_BACK | ZX_CELL_STYLED | ZX_CELL_ALWAYS))
      last = x + zx_screen_diff_columns(row[x].width) - 1;
  return last;
}

/* Whether the rest of a row still shows something else. */
static inline int zx_screen_diff_stale(const ZxScreenPair *row, size_t width, size_t start) {
  for (size_t x = start; x < width; ++x)
    if (!(row[x].flags & ZX_CELL_SAME))
      return 1;
  for (size_t x = start; x--;)
    if (!(row[x].flags & ZX_CELL_OLD_BLANK) || row[x].old_width > 1)
      return x + row[x].old_width > start;
  return 0;
}

/* The cells that a wide character covered, or covers now. Returns where to go on. */
static inline size_t zx_screen_diff_covered(const ZxScreenPair *cells, size_t count, size_t at,
                                            size_t end, int all, uint8_t *put) {
  if (end > count)
    end = count;
  while (at < end) {
    size_t next = at + zx_screen_diff_columns(cells[at].width);
    if (!(cells[at].flags & ZX_CELL_SKIP) && (all || !(cells[at].flags & ZX_CELL_SAME_TEXT)))
      put[at] = 1;
    if (next > end)
      end = next < count ? next : count;
    at = next;
  }
  return end;
}

static inline void zx_screen_diff_changed(const ZxScreenPair *cells, size_t count, uint8_t *put) {
  for (size_t at = 0; at < count;) {
    const ZxScreenPair *cell = cells + at;
    size_t next = at + zx_screen_diff_columns(cell->width);
    int same = cell->flags & ZX_CELL_SAME;
    if (cell->flags & ZX_CELL_SKIP) {
      ++at;
    } else if (cell->flags & ZX_CELL_FORCED) {
      if (!same)
        put[at] = 1;
      at = next;
    } else if (same && !(cell->flags & ZX_CELL_ALWAYS)) {
      at = next;
    } else {
      put[at] = 1;
      if (cell->width > 1 && cell->flags & ZX_CELL_EMOJI)
        at = zx_screen_diff_covered(cells, count, at + 1, next, 0, put);
      else if (cell->width <= 1 && cell->old_width > cell->width &&
               cell->flags & ZX_CELL_OLD_VISIBLE)
        at = zx_screen_diff_covered(cells, count, at + 1, at + cell->old_width, 1, put);
      else
        at = next;
    }
  }
  /* Forced widths can leave old columns visible even when a new wide
   * character covers the forced cell. */
  for (size_t at = 0; at < count; ++at) {
    const ZxScreenPair *cell = cells + at;
    if (!(cell->flags & ZX_CELL_FORCED) || cell->old_width <= cell->width ||
        !(cell->flags & ZX_CELL_OLD_VISIBLE))
      continue;
    for (size_t i = at + cell->width; i < at + cell->old_width && i < count; ++i)
      if (!(cells[i].flags & ZX_CELL_SKIP))
        put[i] = 1;
  }
}

/* Borrow width * height row-major pairs. clear has one entry for each row: the column from which to
 * clear it, or width. put has one for each cell: whether to send it. Clear first, then send. */
static inline void zx_screen_diff(const ZxScreenPair *cells, size_t width, size_t height,
                                  uint32_t *clear, uint8_t *put) {
  if (!height)
    return;
  if (!width) {
    memset(clear, 0, height * sizeof(*clear));
    return;
  }
  memset(put, 0, width * height);
  zx_screen_diff_changed(cells, width * height, put);
  for (size_t y = 0; y < height; ++y, cells += width, put += width) {
    size_t last = zx_screen_diff_drawn(cells, width), start = last + 1;
    clear[y] =
        (uint32_t)(start < width && zx_screen_diff_stale(cells, width, start) ? start : width);
    if (start < width)
      memset(put + start, 0, width - start);
  }
}

#endif
