#ifndef ZIRAN_TERMINAL_SCREEN_H
#define ZIRAN_TERMINAL_SCREEN_H
#include "width16.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef ZIRAN_TEXT_H
#include "../text/ziran_text.h"
#endif
#ifndef ZIRAN_TEXT_GRAPHEME16_UTF8_H
#include "../text/grapheme16-utf8.h"
#endif

/* A screen of text cells for programs that draw in a terminal. Draw the whole
 * picture each time, then send what zx_screen_frame returns: only the cells that
 * changed since the frame before. Nothing drawn can reach the terminal as a command. */

enum {
  ZX_SCREEN_BOLD = 1,
  ZX_SCREEN_DIM = 2,
  ZX_SCREEN_ITALIC = 4,
  ZX_SCREEN_UNDERLINE = 8,
  ZX_SCREEN_REVERSE = 16,
  ZX_SCREEN_STRIKE = 32,
  ZX_SCREEN_SLOW_BLINK = 64,
  ZX_SCREEN_RAPID_BLINK = 128,
  /* Select one underline form. Plain ZX_SCREEN_UNDERLINE uses SGR 4. */
  ZX_SCREEN_UNDERLINE_DOUBLE = 256,
  ZX_SCREEN_UNDERLINE_CURLY = 512,
  ZX_SCREEN_UNDERLINE_DOTTED = 1024,
  ZX_SCREEN_UNDERLINE_DASHED = 2048,
  ZX_SCREEN_MAX = 4096,  /* Columns and rows. */
  ZX_SCREEN_CLUSTER = 20 /* Bytes of one character with its marks. */
};

#define ZX_SCREEN_RGB 0x1000000 /* Added to a color that is not one of the 256. */
#define ZX_SCREEN_PLAIN (-1)    /* The terminal's own color. */

typedef struct {
  int32_t color, background;
  uint32_t marks;
} ZxScreenStyle;

/* A wide character has its width in the first cell, and zero in those it covers. */
typedef struct {
  unsigned char text[ZX_SCREEN_CLUSTER];
  uint8_t size, width;
  ZxScreenStyle style;
} ZxScreenCell;

typedef struct {
  int columns, rows, colors;   /* Colors: 0 none, 1 for 16, 2 for 256, 3 for all. */
  int cursor_x, cursor_y;      /* Below zero: hidden. */
  int shown_x, shown_y, known; /* Known: what the terminal shows. */
  ZxScreenCell *cells, *shown;
  char *out;
  size_t size, room;
  int failed;
} ZxScreen;

static const ZxScreenStyle zx_screen_plain = {ZX_SCREEN_PLAIN, ZX_SCREEN_PLAIN, 0};

static inline ZxScreenCell zx_screen_blank(ZxScreenStyle style) {
  ZxScreenCell cell;
  memset(&cell, 0, sizeof cell);
  cell.text[0] = ' ';
  cell.size = cell.width = 1;
  cell.style = style;
  return cell;
}

static inline void zx_screen_clear(ZxScreen *s) {
  ZxScreenCell blank = zx_screen_blank(zx_screen_plain);
  for (size_t i = 0; i < (size_t)s->columns * (size_t)s->rows; i++) {
    s->cells[i] = blank;
  }
}

/* Also empties the screen. Zero when the size is not possible; then nothing changes. */
static inline int zx_screen_resize(ZxScreen *s, int columns, int rows) {
  if (columns < 1 || rows < 1 || columns > ZX_SCREEN_MAX || rows > ZX_SCREEN_MAX) {
    return 0;
  }
  size_t bytes = (size_t)columns * (size_t)rows * sizeof(ZxScreenCell);
  ZxScreenCell *cells = malloc(bytes), *shown = malloc(bytes);
  if (!cells || !shown) {
    free(cells);
    free(shown);
    return 0;
  }
  free(s->cells);
  free(s->shown);
  s->cells = cells;
  s->shown = shown;
  s->columns = columns;
  s->rows = rows;
  s->known = 0;
  zx_screen_clear(s);
  return 1;
}

static inline void zx_screen_free(ZxScreen *s) {
  free(s->cells);
  free(s->shown);
  free(s->out);
  memset(s, 0, sizeof *s);
}

/* The end of the character with its marks that begins at AT, in valid UTF-8. */
static inline size_t zx_screen_cluster(const unsigned char *text, size_t size,
                                       size_t at) {
  do {
    at++;
  } while (at < size && ((text[at] & 0xc0) == 0x80 ||
                         !zx_text_grapheme16_boundary(text, size, at, 1)));
  return at;
}

/* The columns of some text. */
static inline int zx_screen_width(const unsigned char *text, size_t size) {
  unsigned state = 0;
  int width = 0;
  while (size) {
    size_t start = size;
    while (--start && (text[start] & 0xc0) == 0x80) {
    }
    unsigned code = text[start];
    size_t at = start;
    if (code >= 128) {
      zx_text_utf8_next(text, size, &at, &code);
    }
    if (code >= 32 && (code < 127 || code >= 160)) {
      width += zx_terminal_prepend16(code, &state);
    }
    size = start;
  }
  return width;
}

/* Blanks the rest of the wide characters that lose some of the cells from X to END. */
static inline void zx_screen_split(ZxScreen *s, ZxScreenCell *row, int x, int end) {
  int first = x, last = end;
  while (first > 0 && !row[first].width) {
    first--;
  }
  while (last < s->columns && !row[last].width) {
    last++;
  }
  for (int i = first; i < last; i++) {
    if (i < x || i >= end) {
      row[i] = zx_screen_blank(row[i].style);
    }
  }
}

/* Draws one line of valid UTF-8 from X, in cells from LEFT up to RIGHT, and returns the
 * column after it. Tabs and line ends become a space, other control characters nothing.
 */
static inline int zx_screen_put(ZxScreen *s, int x, int y, int left, int right,
                                const unsigned char *text, size_t size,
                                ZxScreenStyle style) {
  left = left < 0 ? 0 : left;
  right = right > s->columns ? s->columns : right;
  int visible = y >= 0 && y < s->rows;
  ZxScreenCell *row = visible ? s->cells + (size_t)y * (size_t)s->columns : NULL;
  for (size_t at = 0, next; at < size && x < right; at = next) {
    next = zx_screen_cluster(text, size, at);
    ZxScreenCell cell = zx_screen_blank(style);
    size_t from = at;
    unsigned code = text[at];
    if (code >= 128) {
      size_t end = at;
      zx_text_utf8_next(text, size, &end, &code);
    }
    if (code < 32 || (code >= 127 && code < 160)) {
      if (code != '\t' && code != '\n') {
        continue;
      }
    } else {
      /* Marks that do not fit are left out. */
      size_t end = next;
      while (end - from > ZX_SCREEN_CLUSTER) {
        while ((text[--end] & 0xc0) == 0x80) {
        }
      }
      int width = zx_screen_width(text + from, end - from);
      if (width < 1) {
        continue;
      }
      cell.size = (uint8_t)(end - from);
      cell.width = (uint8_t)width;
      memcpy(cell.text, text + from, cell.size);
    }
    int after = x + cell.width;
    if (after > right) {
      /* Half of a wide character cannot be shown. */
      cell = zx_screen_blank(style);
      after = right;
    }
    if (visible && after > left) {
      int start = x < left ? left : x;
      if (x < left) {
        cell = zx_screen_blank(style);
      }
      zx_screen_split(s, row, start, after);
      row[start] = cell;
      for (int i = start + 1; i < after; i++) {
        row[i] = zx_screen_blank(style);
        row[i].width = cell.width > 1 ? 0 : 1;
      }
    }
    x = after;
  }
  return x;
}

/* Fills an area with one character. */
static inline void zx_screen_fill(ZxScreen *s, int x, int y, int columns, int rows,
                                  const unsigned char *text, size_t size,
                                  ZxScreenStyle style) {
  long right = (long)x + columns, bottom = (long)y + rows;
  right = right > s->columns ? s->columns : right;
  bottom = bottom > s->rows ? s->rows : bottom;
  size = size ? zx_screen_cluster(text, size, 0) : 0;
  int width = zx_screen_width(text, size);
  if (width < 1) {
    text = (const unsigned char *)" ";
    size = 1;
  }
  for (int row = y < 0 ? 0 : y; row < bottom; row++) {
    for (int at = x; at < right;) {
      at = zx_screen_put(s, at, row, x, (int)right, text, size, style);
    }
  }
}

enum { ZX_SCREEN_SINGLE, ZX_SCREEN_ROUND, ZX_SCREEN_HEAVY, ZX_SCREEN_DOUBLE };

/* Draws a frame around an area. Its inside stays as it is. */
static inline void zx_screen_box(ZxScreen *s, int x, int y, int columns, int rows,
                                 int line, ZxScreenStyle style) {
  /* The corners from the upper left, then the lines. */
  static const char *const parts[4][6] = {{"┌", "┐", "└", "┘", "─", "│"},
                                          {"╭", "╮", "╰", "╯", "─", "│"},
                                          {"┏", "┓", "┗", "┛", "━", "┃"},
                                          {"╔", "╗", "╚", "╝", "═", "║"}};
  if (columns < 2 || rows < 2) {
    return;
  }
#define ZX_SCREEN_PART(n) (const unsigned char *)parts[line][n], strlen(parts[line][n])
  for (int i = 0; i < 2; i++) {
    int edge = i ? y + rows - 1 : y;
    zx_screen_fill(s, x + 1, edge, columns - 2, 1, ZX_SCREEN_PART(4), style);
    zx_screen_fill(s, i ? x + columns - 1 : x, y + 1, 1, rows - 2, ZX_SCREEN_PART(5),
                   style);
    zx_screen_fill(s, x, edge, 1, 1, ZX_SCREEN_PART(2 * i), style);
    zx_screen_fill(s, x + columns - 1, edge, 1, 1, ZX_SCREEN_PART(2 * i + 1), style);
  }
#undef ZX_SCREEN_PART
}

static inline void zx_screen_send(ZxScreen *s, const void *bytes, size_t size) {
  if (!size || s->failed) {
    return;
  }
  if (size > SIZE_MAX / 2 - s->size) {
    s->failed = 1;
    return;
  }
  if (s->room - s->size < size) {
    size_t room = (s->size + size) * 2;
    char *grown = realloc(s->out, room);
    if (!grown) {
      s->failed = 1;
      return;
    }
    s->out = grown;
    s->room = room;
  }
  memcpy(s->out + s->size, bytes, size);
  s->size += size;
}

static inline void zx_screen_send_text(ZxScreen *s, const char *text) {
  zx_screen_send(s, text, strlen(text));
}

/* The distance between two colors. */
static inline long zx_screen_distance(int32_t a, int32_t b) {
  long sum = 0;
  for (int shift = 0; shift < 24; shift += 8) {
    long d = (long)(a >> shift & 255) - (b >> shift & 255);
    sum += d * d;
  }
  return sum;
}

/* The nearest of the 256 colors, or of the first 16. */
static inline int32_t zx_screen_nearest(int32_t color, int colors) {
  static const int32_t first[16] = {
      0x000000, 0xcd0000, 0x00cd00, 0xcdcd00, 0x0000ee, 0xcd00cd, 0x00cdcd, 0xe5e5e5,
      0x7f7f7f, 0xff0000, 0x00ff00, 0xffff00, 0x5c5cff, 0xff00ff, 0x00ffff, 0xffffff};
  static const uint8_t steps[6] = {0, 95, 135, 175, 215, 255};
  int32_t best = 0;
  long distance = -1;
  for (int32_t i = colors == 1 ? 0 : 16; i < (colors == 1 ? 16 : 256); i++) {
    int32_t c = i - 16;
    int32_t value = i < 16    ? first[i]
                    : i < 232 ? (int32_t)steps[c / 36] << 16 |
                                    (int32_t)steps[c / 6 % 6] << 8 | steps[c % 6]
                              : (8 + 10 * (i - 232)) * 0x10101;
    long d = zx_screen_distance(value, color);
    if (distance < 0 || d < distance) {
      best = i;
      distance = d;
    }
  }
  return best;
}

static inline void zx_screen_send_color(ZxScreen *s, int32_t color, int base) {
  char text[32];
  if (color < 0 || !s->colors) {
    return;
  }
  if (color & ZX_SCREEN_RGB) {
    if (s->colors == 3) {
      snprintf(text, sizeof text, ";%d;2;%d;%d;%d", base + 8, (int)(color >> 16 & 255),
               (int)(color >> 8 & 255), (int)(color & 255));
      zx_screen_send_text(s, text);
      return;
    }
    color = zx_screen_nearest(color & 0xffffff, s->colors);
  } else if (color > 15 && s->colors == 1) {
    int32_t c = color - 16;
    static const uint8_t steps[6] = {0, 95, 135, 175, 215, 255};
    color = color < 232 ? (int32_t)steps[c / 36] << 16 |
                              (int32_t)steps[c / 6 % 6] << 8 | steps[c % 6]
                        : (8 + 10 * (color - 232)) * 0x10101;
    color = zx_screen_nearest(color, 1);
  }
  if (color < 16) {
    snprintf(text, sizeof text, ";%d", base + (int)color + (color > 7 ? 52 : 0));
  } else {
    snprintf(text, sizeof text, ";%d;5;%d", base + 8, (int)color);
  }
  zx_screen_send_text(s, text);
}

static inline int zx_screen_same_style(ZxScreenStyle a, ZxScreenStyle b) {
  return a.color == b.color && a.background == b.background && a.marks == b.marks;
}

static inline void zx_screen_send_style(ZxScreen *s, ZxScreenStyle style) {
  static const char *const marks[] = {";1", ";2", ";3",   ";4",   ";7",   ";9",
                                      ";5", ";6", ";4:2", ";4:3", ";4:4", ";4:5"};
  zx_screen_send_text(s, "\033[0");
  for (int i = 0; i < 12; i++) {
    if (style.marks >> i & 1) {
      zx_screen_send_text(s, marks[i]);
    }
  }
  zx_screen_send_color(s, style.color, 30);
  zx_screen_send_color(s, style.background, 40);
  zx_screen_send_text(s, "m");
}

static inline int zx_screen_same(const ZxScreenCell *a, const ZxScreenCell *b) {
  return a->width == b->width && a->size == b->size &&
         !memcmp(a->text, b->text, a->size) && zx_screen_same_style(a->style, b->style);
}

static inline void zx_screen_send_move(ZxScreen *s, int from_x, int from_y, int x,
                                       int y) {
  char text[32];
  if (y == from_y && x == from_x) {
    return;
  }
  if (y == from_y && x > from_x && from_x >= 0) {
    snprintf(text, sizeof text, "\033[%dC", x - from_x);
  } else {
    snprintf(text, sizeof text, "\033[%d;%dH", y + 1, x + 1);
  }
  zx_screen_send_text(s, text);
}

/* Terminals agree on the width of single letters, lines and CJK characters. They do not
 * on emoji, symbols and characters with marks. */
static inline int zx_screen_agreed(const ZxScreenCell *cell) {
  if (cell->size == 1) {
    return 1;
  }
  unsigned code = 0;
  size_t at = 0;
  zx_text_utf8_next(cell->text, cell->size, &at, &code);
  return at == cell->size && (code < 0x2600 || (code >= 0x2e80 && code < 0xfe00) ||
                              (code >= 0xff00 && code < 0xffe0));
}

/* What to send to the terminal so that it shows the screen: SIZE bytes at OUT, which
 * stay valid until the next call. Nothing when all is the same. Zero without memory;
 * the next frame then sends everything. */
static inline int zx_screen_frame(ZxScreen *s) {
  const ZxScreenCell blank = zx_screen_blank(zx_screen_plain);
  ZxScreenStyle style = zx_screen_plain;
  int at_x = -1, at_y = -1;
  s->size = 0;
  s->failed = 0;
  /* Terminals that know mode 2026 show the whole frame at once. */
  static const char begin[] = "\033[?2026h\033[?25l";
  if (!s->known) {
    zx_screen_send_text(s, begin);
    zx_screen_send_text(s, "\033[0m\033[2J");
    for (size_t i = 0; i < (size_t)s->columns * (size_t)s->rows; i++) {
      s->shown[i] = blank;
    }
  }
  for (int y = 0; y < s->rows; y++) {
    const ZxScreenCell *row = s->cells + (size_t)y * (size_t)s->columns;
    ZxScreenCell *old = s->shown + (size_t)y * (size_t)s->columns;
    /* A plain end of the row that takes more than a few cells is cleared at once. */
    int end = s->columns, stale = 0;
    while (end && zx_screen_same(row + end - 1, &blank)) {
      end--;
      stale += !zx_screen_same(old + end, &blank);
    }
    if (stale < 4) {
      end = s->columns;
    }
    for (int x = 0; x < end; x++) {
      if (!row[x].width || zx_screen_same(row + x, old + x)) {
        continue;
      }
      if (!s->size) {
        zx_screen_send_text(s, begin);
      }
      zx_screen_send_move(s, at_x, at_y, x, y);
      if (!zx_screen_same_style(style, row[x].style)) {
        style = row[x].style;
        zx_screen_send_style(s, style);
      }
      zx_screen_send(s, row[x].text, row[x].size);
      /* After a doubtful width or the last column, the next cell gets its own position.
       */
      at_y = y;
      at_x = x + row[x].width;
      if (!zx_screen_agreed(row + x) || at_x >= s->columns) {
        at_x = at_y = -1;
      }
    }
    if (end < s->columns) {
      if (!s->size) {
        zx_screen_send_text(s, begin);
      }
      zx_screen_send_move(s, at_x, at_y, end, y);
      if (!zx_screen_same_style(style, zx_screen_plain)) {
        style = zx_screen_plain;
        zx_screen_send_style(s, style);
      }
      zx_screen_send_text(s, "\033[K");
      at_x = end;
      at_y = y;
    }
    memcpy(old, row, (size_t)s->columns * sizeof *row);
  }
  if (!s->size && s->shown_x == s->cursor_x && s->shown_y == s->cursor_y) {
    return 1;
  }
  if (!s->size) {
    zx_screen_send_text(s, begin);
  }
  if (!zx_screen_same_style(style, zx_screen_plain)) {
    zx_screen_send_text(s, "\033[0m");
  }
  s->shown_x = s->cursor_x;
  s->shown_y = s->cursor_y;
  if (s->cursor_x >= 0 && s->cursor_x < s->columns && s->cursor_y >= 0 &&
      s->cursor_y < s->rows) {
    zx_screen_send_move(s, at_x, at_y, s->cursor_x, s->cursor_y);
    zx_screen_send_text(s, "\033[?25h");
  }
  zx_screen_send_text(s, "\033[?2026l");
  s->known = !s->failed;
  return !s->failed;
}

#include "screen-diff.h"
#include "screen-output.h"
#endif
