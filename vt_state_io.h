#ifndef ZIRAN_TERMINAL_STATE_IO_H
#define ZIRAN_TERMINAL_STATE_IO_H

#include "vterm.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* One description serves both directions. When LOAD is set, state_io() copies the
 * next bytes to VALUE. Otherwise it appends the bytes of VALUE. Both ends run the
 * same image, so fixed-size fields keep their layout. Pointers never cross. */
typedef struct {
  unsigned char *data;
  size_t length, capacity, at;
  bool load, failed;
} StateStream;

static inline void state_io(StateStream *stream, void *value, size_t size) {
  if (stream->failed || !size) {
    return;
  }
  if (stream->load) {
    if (size > stream->length - stream->at) {
      stream->failed = true;
      return;
    }
    memcpy(value, stream->data + stream->at, size);
    stream->at += size;
    return;
  }
  if (size > stream->capacity - stream->length) {
    size_t capacity = (stream->length + size) * 2;
    unsigned char *data = realloc(stream->data, capacity);
    if (!data) {
      stream->failed = true;
      return;
    }
    stream->data = data;
    stream->capacity = capacity;
  }
  memcpy(stream->data + stream->length, value, size);
  stream->length += size;
}

#define STATE_IO(stream, field) state_io(stream, &(field), sizeof(field))

static inline int state_byte(StateStream *stream, int value) {
  unsigned char byte = (unsigned char)value;
  state_io(stream, &byte, 1);
  return stream->failed ? 0 : byte;
}

/* Both sides must agree on VALUE. */
static inline void state_expect(StateStream *stream, uint32_t value) {
  uint32_t seen = value;
  STATE_IO(stream, seen);
  stream->failed |= seen != value;
}

typedef struct {
  VTermScreenCellAttrs attrs;
  VTermColor fg, bg;
  uint32_t hyperlink;
} StatePen;

/* The codes that precede a cell. Printable ASCII in the current pen is its own code. */
enum { STATE_PEN = 1, STATE_BLANKS, STATE_CELL };

static inline bool state_blank(const VTermScreenCell *cell) {
  return !cell->chars[0] && !cell->chars[1] && cell->width == 1;
}

static inline void save_cells(StateStream *stream, const VTermScreenCell *cells,
                              int count) {
  StatePen last;
  memset(&last, 0xff, sizeof last);
  for (int i = 0; i < count;) {
    const VTermScreenCell *cell = &cells[i];
    StatePen pen = {cell->attrs, cell->fg, cell->bg, cell->hyperlink};
    if (memcmp(&pen, &last, sizeof pen)) {
      state_byte(stream, STATE_PEN);
      STATE_IO(stream, pen);
      last = pen;
    }
    uint32_t code = cell->chars[0];
    if (state_blank(cell)) {
      uint16_t blanks = 1;
      while (i + blanks < count && blanks < UINT16_MAX &&
             state_blank(&cells[i + blanks])) {
        const VTermScreenCell *next = &cells[i + blanks];
        StatePen other = {next->attrs, next->fg, next->bg, next->hyperlink};
        if (memcmp(&other, &last, sizeof other)) {
          break;
        }
        blanks++;
      }
      state_byte(stream, STATE_BLANKS);
      STATE_IO(stream, blanks);
      i += blanks;
      continue;
    }
    i++;
    if (code >= 32 && code < 127 && !cell->chars[1] && cell->width == 1) {
      state_byte(stream, (int)code);
      continue;
    }
    int used = 1;
    while (used < VTERM_MAX_CHARS_PER_CELL && cell->chars[used]) {
      used++;
    }
    state_byte(stream, STATE_CELL);
    state_byte(stream, cell->width);
    state_byte(stream, used);
    state_io(stream, (void *)cell->chars, (size_t)used * sizeof *cell->chars);
  }
}

static inline void load_cells(StateStream *stream, VTermScreenCell *cells, int count) {
  VTermScreenCell blank = {.width = 1};
  for (int i = 0; i < count && !stream->failed;) {
    int code = state_byte(stream, 0);
    if (code == STATE_PEN) {
      StatePen pen;
      STATE_IO(stream, pen);
      if (!stream->failed) {
        blank.attrs = pen.attrs;
        blank.fg = pen.fg;
        blank.bg = pen.bg;
        blank.hyperlink = pen.hyperlink;
      }
    } else if (code == STATE_BLANKS) {
      uint16_t blanks = 0;
      STATE_IO(stream, blanks);
      if (!blanks || blanks > count - i) {
        stream->failed = true;
        return;
      }
      while (blanks--) {
        cells[i++] = blank;
      }
    } else if (code == STATE_CELL) {
      VTermScreenCell cell = blank;
      cell.width = (char)state_byte(stream, 0);
      int used = state_byte(stream, 0);
      if (used < 1 || used > VTERM_MAX_CHARS_PER_CELL) {
        stream->failed = true;
        return;
      }
      state_io(stream, cell.chars, (size_t)used * sizeof *cell.chars);
      cells[i++] = cell;
    } else if (code >= 32 && code < 127) {
      cells[i] = blank;
      cells[i++].chars[0] = (uint32_t)code;
    } else {
      stream->failed = true;
    }
  }
}

static inline void state_cells(StateStream *stream, VTermScreenCell *cells, int count) {
  if (stream->load) {
    load_cells(stream, cells, count);
  } else {
    save_cells(stream, cells, count);
  }
}

/* The parser, modes, pen and cursor, and the cells of both screens. The sizes of
 * both terminals must match. */
void terminal_state_io(VTermState *state, StateStream *stream);
/* Whether the wheel sends arrow keys in this full-screen program. */
bool terminal_state_wheel_keys(const VTermState *state);
void terminal_screen_io(VTermScreen *screen, StateStream *stream);

#endif
