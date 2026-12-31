#ifndef ZIRAN_TERMINAL_WRAP_WORDS_H
#define ZIRAN_TERMINAL_WRAP_WORDS_H
#include "width16.h"
#ifndef ZIRAN_TEXT_H
#include "../text/ziran_text.h"
#endif
#ifndef ZIRAN_TEXT_LINEBREAK15_H
#include "../text/linebreak15.h"
#endif

/* The wrapping contract ignores CSI and OSC, and consumes one scalar after
 * any other ESC. An unterminated sequence extends to the end of the line. */
static inline void zx_wrap_skip_escape(const unsigned char *bytes, size_t len,
                                       size_t *cursor) {
  unsigned kind;
  if (*cursor == len || zx_text_utf8_next(bytes, len, cursor, &kind) != ZX_TEXT_OK) {
    *cursor = len;
    return;
  }
  if (kind == '[') {
    while (*cursor < len) {
      unsigned char c = bytes[(*cursor)++];
      if (c >= 0x40 && c <= 0x7e) {
        break;
      }
    }
  } else if (kind == ']') {
    while (*cursor < len) {
      unsigned char c = bytes[(*cursor)++];
      if (c == 7 || (c == '\\' && bytes[*cursor - 2] == 27)) {
        break;
      }
    }
  }
}

/* Preserve original byte ranges. Escapes between words belong to the next
 * word. Hyphens are handled by the caller's word splitter. */
static inline size_t zx_wrap_opportunity(const unsigned char *bytes, size_t len,
                                         size_t *cursor, uint8_t *state,
                                         uint8_t *hyphen) {
  while (*cursor < len) {
    size_t at = *cursor;
    unsigned scalar;
    while (*cursor < len && bytes[*cursor] == 27) {
      ++*cursor;
      zx_wrap_skip_escape(bytes, len, cursor);
    }
    if (*cursor == len ||
        zx_text_utf8_next(bytes, len, cursor, &scalar) != ZX_TEXT_OK) {
      *cursor = len;
      break;
    }
    int allowed = zx_text_line15(state, scalar) != ZX_LB15_NONE && !*hyphen;
    *hyphen = scalar == '-' || scalar == 0xad;
    if (allowed) {
      return at;
    }
  }
  return len;
}

/* Width for wrap fragments is additive over visible scalars. It deliberately
 * differs from the contextual width of a rendered grapheme. Consume escapes
 * before a break so their byte ranges remain attached to the preceding row. */
static inline size_t zx_terminal_wrap_prefix(const unsigned char *bytes, size_t len,
                                             size_t limit, size_t *cells) {
  size_t cursor = 0, width = 0;
  while (cursor < len) {
    size_t start = cursor;
    unsigned code = bytes[cursor];
    if (code < 128) {
      cursor++;
      if (code == 27) {
        zx_wrap_skip_escape(bytes, len, &cursor);
        continue;
      }
    } else if (zx_text_utf8_next(bytes, len, &cursor, &code) != ZX_TEXT_OK) {
      break;
    }
    int advance = zx_terminal_scalar16(code);
    size_t next = width + (advance > 0 ? (size_t)advance : 0);
    if (width && next > limit) {
      cursor = start;
      break;
    }
    width = next;
  }
  *cells = width;
  return cursor;
}

/* Zero-initialize once per complete UTF-8 line. Offsets refer to the original
 * bytes, including escapes. The scanner looks ahead one opportunity so a
 * trailing hyphen can suppress the final split. */
typedef struct {
  size_t cursor, pending, end;
  uint8_t state, hyphen;
} ZxWrapCursor;

typedef struct {
  size_t start, end, cells;
} ZxWrapWord;

static inline int zx_terminal_wrap_word(const unsigned char *s, size_t n, int ascii,
                                        ZxWrapCursor *it, ZxWrapWord *word) {
  if (it->end >= n) {
    return 0;
  }
  word->start = it->end;
  if (ascii) {
    while (it->end < n && s[it->end] != ' ') {
      it->end++;
    }
    while (it->end < n && s[it->end] == ' ') {
      it->end++;
    }
  } else {
    for (;;) {
      size_t at = zx_wrap_opportunity(s, n, &it->cursor, &it->state, &it->hyphen);
      if (at == n) {
        it->end = !it->hyphen && it->pending ? it->pending : n;
        it->pending = 0;
        break;
      }
      size_t previous = it->pending;
      it->pending = at;
      if (previous) {
        it->end = previous;
        break;
      }
    }
  }
  word->end = it->end;
  while (word->end > word->start && s[word->end - 1] == ' ') {
    word->end--;
  }
  zx_terminal_wrap_prefix(s + word->start, word->end - word->start, SIZE_MAX,
                          &word->cells);
  return 1;
}
#endif
