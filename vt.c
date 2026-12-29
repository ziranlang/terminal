#include "engine_access.h"
#include "vterm.h"
#include "vt_state_io.h"
#include "../text/unicode.h"
#include "../text/regex.h"
#include "../text/encoding.h"
#include "../text/ziran_text.h"
#include "../text/charset.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ENGINE_LIMIT 64
#define COLUMN_LIMIT 1024
#define OUTPUT_LIMIT (8 * 1024 * 1024)
#define REQUEST_LIMIT 8192
#define TITLE_LIMIT 10

// Colors besides the 256 of the palette.
enum {
  COLOR_FOREGROUND = 256,
  COLOR_BACKGROUND,
  COLOR_CURSOR,
  COLOR_SELECTION,
  COLOR_SELECTED_TEXT,
  COLOR_COUNT
};

// A stream of short, unwrapped lines shares one pair of cell templates.
// Materialize individual cells only when history becomes visible or is read.
typedef struct {
  int refs;
  VTermScreenCell printed, blank;
} HistoryPen;

typedef struct {
  VTermScreenCell *cells;
  HistoryPen *pen;
  zx_value text;
  uint64_t version;
  int columns;
  bool wrapped;
} HistoryRow;

typedef struct {
  int row, column;
} Point;

typedef struct {
  int id, rows, columns, history_limit, history_capacity, history_count, history_start,
      offset;
  VTerm *vt;
  VTermScreen *screen;
  VTermState *state;
  HistoryRow *history;
  VTermPos cursor;
  bool alternate, cursor_visible, cursor_blink, failed, bell;
  bool ignore_hyperlinks, ignore_urls;
  int track_side;
  uint32_t default_palette[16];
  // One more than each RGB, so zero means none. The program's come first.
  uint32_t profile_colors[COLOR_COUNT], program_colors[COLOR_COUNT];
  char request[REQUEST_LIMIT];
  size_t request_length;
  int focus; // 1 or -1 once the client has told it.
  int cell_width, cell_height;
  // A size that the program asked for, or zero.
  int wanted_rows, wanted_columns;
  int cursor_shape, mouse_mode, pushed_rows, trimmed;
  // A separate row cache lets full-screen scroll updates use one bulk copy.
  VTermLineInfo *lines;
  bool resizing, selected, selecting, dragging_thumb, suppress_history;
  int thumb_grab;
  Point anchor, caret;
  unsigned int dirty[TERMINAL_ROW_LIMIT];
  bool dirty_any;
  // Cell versions are independent of viewport damage (cursor, selection, etc.).
  // Zero means unobserved or modified since the last view read.
  uint64_t last_version, versions[TERMINAL_ROW_LIMIT];
  // Damage since the last row version read. A negative end requires a full
  // reconciliation, zero is clean, a positive end identifies a single row.
  VTermRect row_change;
  char title[512];
  size_t title_length;
  char *titles[TITLE_LIMIT];
  int title_count;
  char *links[128];
  int link_count;
  unsigned char *output;
  size_t output_length, output_capacity;
  char *clipboard;
  size_t clipboard_length;
  bool clipboard_pending;
  VTermSelectionMask clipboard_query;
  int paint_width, paint_height, paint_rows, paint_columns, paint_offset, paint_history;
  bool paint_ready, paint_blink, paint_blink_text, paint_bold, paint_monospace;
  int paint_cw, paint_ch;
  zx_value painted[TERMINAL_ROW_LIMIT];
  // Punctuation that a double-click selects as part of a word.
  uint32_t word_marks[64];
  int word_mark_count;
  // Empty for UTF-8. Only the byte stream of the child uses this set.
  ZxCharset charset;
} Engine;

static Engine *engines[ENGINE_LIMIT];
static int next_id;

static Engine *lookup(int id) {
  for (int i = 0; i < ENGINE_LIMIT; i++) {
    if (engines[i] && engines[i]->id == id) {
      return engines[i];
    }
  }
  return NULL;
}

static void all_dirty(Engine *engine) {
  engine->row_change.end_row = -1;
  engine->dirty_any = true;
  for (int row = 0; row < engine->rows; row++) {
    engine->dirty[row] = true;
    if (engine->paint_ready) {
      engine->painted[row] = zxv_null();
    }
  }
}

static void remember_lines(Engine *engine, int start, int end) {
  if (start < 0) {
    start = 0;
  }
  if (end > engine->rows) {
    end = engine->rows;
  }
  if (end <= start) {
    return;
  }
  const VTermLineInfo *lines = vterm_state_get_lineinfo(engine->state, start);
  memcpy(engine->lines + start, lines, (size_t)(end - start) * sizeof *lines);
}

static void mark_rows(Engine *engine, int start, int end, bool through_margin,
                      bool invalidate) {
  if (!engine->alternate && !engine->resizing) {
    remember_lines(engine, start, end + through_margin);
  }
  start += engine->offset;
  end += engine->offset;
  if (start < 0) {
    start = 0;
  }
  if (end > engine->rows) {
    end = engine->rows;
  }
  if (start >= end) {
    return;
  }
  engine->dirty_any = true;
  if (end == start + 1) {
    engine->dirty[start] = true;
  } else {
    memset(engine->dirty + start, 0xff, (size_t)(end - start) * sizeof *engine->dirty);
  }
  if (invalidate && engine->paint_ready) {
    for (int row = start; row < end; row++) {
      engine->painted[row] = zxv_null();
    }
  }
}

static void invalidate_cells(Engine *engine, VTermRect rect) {
  int start = rect.start_row < 0 ? 0 : rect.start_row;
  int end = rect.end_row > engine->rows ? engine->rows : rect.end_row;
  if (engine->last_version && start < end) {
    VTermRect *change = &engine->row_change;
    if (rect.start_row != start || rect.end_row != end || end != start + 1 ||
        (change->end_row && change->end_row != end)) {
      change->end_row = -1;
    } else if (!change->end_row) {
      *change = rect;
    } else {
      if (rect.start_col < change->start_col) {
        change->start_col = rect.start_col;
      }
      if (rect.end_col > change->end_col) {
        change->end_col = rect.end_col;
      }
    }
    if (end == start + 1) {
      engine->versions[start] = 0;
    } else {
      memset(engine->versions + start, 0,
             (size_t)(end - start) * sizeof *engine->versions);
    }
  }
}

static int damage(VTermRect rect, void *user) {
  Engine *engine = user;
  invalidate_cells(engine, rect);
  mark_rows(engine, rect.start_row, rect.end_row, rect.end_col == engine->columns,
            true);
  return 1;
}

static int move_rect(VTermRect dest, VTermRect source, void *user) {
  Engine *engine = user;
  int rows = dest.end_row - dest.start_row;
  bool whole = !engine->resizing && dest.start_col == 0 && source.start_col == 0 &&
               dest.end_col == engine->columns && source.end_col == engine->columns &&
               dest.start_row >= 0 && source.start_row >= 0 && rows > 0 &&
               rows == source.end_row - source.start_row &&
               dest.end_row <= engine->rows && source.end_row <= engine->rows;
  engine->row_change.end_row = -1;
  if (whole && engine->last_version) {
    // libvterm pushes history before flushing pending damage on the old
    // screen. Transfer versions here, after that flush, even for a full ring.
    int pushed = engine->pushed_rows;
    for (int i = 0; i < pushed && i < engine->history_count; i++) {
      int at = (engine->history_start + engine->history_count - 1 - i) %
               engine->history_capacity;
      engine->history[at].version = engine->versions[pushed - 1 - i];
    }
    memmove(engine->versions + dest.start_row, engine->versions + source.start_row,
            (size_t)rows * sizeof *engine->versions);
  } else if (!whole) {
    invalidate_cells(engine, dest);
  }
  engine->pushed_rows = 0;
  bool reuse_paint = whole && engine->paint_ready && !engine->offset;
  if (reuse_paint) {
    memmove(engine->painted + dest.start_row, engine->painted + source.start_row,
            (size_t)rows * sizeof *engine->painted);
  }
  // Expose the same damage to consumers even when drawing can reuse a row.
  if (source.start_row <= dest.end_row && dest.start_row <= source.end_row) {
    if (source.start_row < dest.start_row) {
      dest.start_row = source.start_row;
    }
    if (source.end_row > dest.end_row) {
      dest.end_row = source.end_row;
    }
    if (source.end_col > dest.end_col) {
      dest.end_col = source.end_col;
    }
  } else {
    mark_rows(engine, source.start_row, source.end_row,
              source.end_col == engine->columns, !reuse_paint);
  }
  mark_rows(engine, dest.start_row, dest.end_row, dest.end_col == engine->columns,
            !reuse_paint);
  return 1;
}

static int move_cursor(VTermPos cursor, VTermPos previous, int visible, void *user) {
  Engine *engine = user;
  engine->cursor = cursor;
  engine->cursor_visible = visible != 0;
  mark_rows(engine, previous.row, previous.row + 1, true, true);
  if (cursor.row != previous.row) {
    mark_rows(engine, cursor.row, cursor.row + 1, true, true);
  }
  return 1;
}

static void output(const char *bytes, size_t length, void *user);

static int property(VTermProp prop, VTermValue *value, void *user) {
  Engine *engine = user;
  switch (prop) {
  case VTERM_PROP_CURSORVISIBLE:
    engine->cursor_visible = value->boolean != 0;
    break;
  case VTERM_PROP_CURSORBLINK:
    engine->cursor_blink = value->boolean != 0;
    break;
  case VTERM_PROP_CURSORSHAPE:
    engine->cursor_shape = value->number;
    break;
  case VTERM_PROP_ALTSCREEN:
    memset(engine->versions, 0, sizeof engine->versions);
    engine->alternate = value->boolean != 0;
    engine->offset = 0;
    engine->selected = engine->selecting = false;
    break;
  case VTERM_PROP_MOUSE:
    engine->mouse_mode = value->number;
    break;
  case VTERM_PROP_FOCUSREPORT:
    if (value->boolean && engine->focus) {
      output(engine->focus > 0 ? "\033[I" : "\033[O", 3, engine);
    }
    break;
  case VTERM_PROP_TITLE: {
    VTermStringFragment part = value->string;
    if (part.initial) {
      engine->title_length = 0;
    }
    size_t available = sizeof engine->title - engine->title_length - 1;
    size_t take = part.len < available ? part.len : available;
    if (take) {
      memcpy(engine->title + engine->title_length, part.str, take);
    }
    engine->title_length += take;
    engine->title[engine->title_length] = 0;
    break;
  }
  default:
    break;
  }
  all_dirty(engine);
  return 1;
}

static void release_row(HistoryRow *row) {
  if (row->pen) {
    if (!--row->pen->refs) {
      free(row->pen);
    }
    row->pen = NULL;
    row->text = zxv_null();
  } else {
    free(row->cells);
    row->cells = NULL;
  }
}

static void read_history_cell(const HistoryRow *row, int column,
                              VTermScreenCell *cell) {
  if (!row->pen) {
    *cell = row->cells[column];
  } else if (column < zxv_length(row->text)) {
    *cell = row->pen->printed;
    cell->chars[0] = (uint32_t)zxv_char_code(row->text, column);
  } else {
    *cell = row->pen->blank;
  }
}

static void copy_history(const HistoryRow *row, VTermScreenCell *cells, int count) {
  if (!row->pen) {
    memcpy(cells, row->cells, (size_t)count * sizeof *cells);
    return;
  }
  for (int i = 0; i < count; i++) {
    read_history_cell(row, i, &cells[i]);
  }
}

static int clear_history(void *user) {
  Engine *engine = user;
  for (int i = 0; i < engine->history_count; i++) {
    int at = (engine->history_start + i) % engine->history_capacity;
    release_row(&engine->history[at]);
  }
  engine->history_start = engine->history_count = engine->offset = 0;
  engine->selected = engine->selecting = false;
  all_dirty(engine);
  return 1;
}

static bool history_capacity(Engine *engine, int capacity) {
  HistoryRow *replacement = calloc((size_t)capacity, sizeof *replacement);
  if (capacity && !replacement) {
    engine->failed = true;
    return false;
  }
  int drop = engine->history_count > capacity ? engine->history_count - capacity : 0;
  for (int i = 0; i < engine->history_count; i++) {
    HistoryRow *row =
        &engine->history[(engine->history_start + i) % engine->history_capacity];
    if (i < drop) {
      release_row(row);
    } else {
      replacement[i - drop] = *row;
    }
  }
  free(engine->history);
  engine->history = replacement;
  engine->history_capacity = capacity;
  engine->history_count -= drop;
  engine->trimmed += drop;
  engine->history_start = 0;
  if (engine->offset > engine->history_count) {
    engine->offset = engine->history_count;
  }
  return true;
}

zx_value terminal_engine_history(int id, int limit) {
  Engine *engine = lookup(id);
  if (!engine || limit < -1 || limit > 100000) {
    return zxv_boolean(false);
  }
  engine->history_limit = limit < 0 ? INT_MAX - TERMINAL_ROW_LIMIT : limit;
  if (engine->history_capacity > engine->history_limit &&
      !history_capacity(engine, engine->history_limit)) {
    return zxv_boolean(false);
  }
  all_dirty(engine);
  return zxv_boolean(true);
}

static int push_line(int columns, const VTermScreenCell *cells, void *user) {
  Engine *engine = user;
  if (engine->suppress_history) {
    return 0;
  }
  if (engine->selected || engine->selecting) {
    engine->anchor.row--;
    engine->caret.row--;
  }
  if (!engine->alternate && !engine->history_limit) {
    engine->trimmed++;
  }
  if (engine->alternate || !engine->history_limit) {
    return 0;
  }
  // Cells contain only integer fields. Store a packed snapshot so collection
  // does not trace every character, color and attribute as a possible pointer.
  VTermScreenCell *copy =
      zxv_copy_words(cells, (size_t)columns * sizeof *copy / sizeof(uint32_t));
  if (!copy) {
    engine->failed = true;
    return 0;
  }
  if (engine->history_count == engine->history_limit) {
    engine->trimmed++;
    release_row(&engine->history[engine->history_start]);
    engine->history_start = (engine->history_start + 1) % engine->history_capacity;
    engine->history_count--;
  }
  if (engine->history_count == engine->history_capacity) {
    long long larger =
        engine->history_capacity ? (long long)engine->history_capacity * 2 : 64;
    int capacity = larger > engine->history_limit ? engine->history_limit : (int)larger;
    if (!history_capacity(engine, capacity)) {
      free(copy);
      return 0;
    }
  }
  int at = (engine->history_start + engine->history_count) % engine->history_capacity;
  bool wrapped = engine->pushed_rows < engine->rows &&
                 engine->lines[engine->pushed_rows].continuation;
  engine->pushed_rows++;
  engine->history[at] =
      (HistoryRow){.cells = copy, .columns = columns, .wrapped = wrapped};
  engine->history_count++;
  if (engine->offset && engine->offset < engine->history_count) {
    engine->offset++;
  }
  if (engine->offset) {
    all_dirty(engine);
  }
  return 1;
}

static int pop_line(int columns, VTermScreenCell *cells, void *user) {
  Engine *engine = user;
  if (engine->alternate || !engine->history_count) {
    return 0;
  }
  int at = (engine->history_start + --engine->history_count) % engine->history_capacity;
  HistoryRow *row = &engine->history[at];
  int count = columns < row->columns ? columns : row->columns;
  copy_history(row, cells, count);
  for (int i = count; i < columns; i++) {
    cells[i] = (VTermScreenCell){.width = 1};
    vterm_state_get_default_colors(engine->state, &cells[i].fg, &cells[i].bg);
  }
  if (count && cells[count - 1].width == 2) {
    cells[count - 1].width = 1;
  }
  release_row(row);
  if (engine->offset > engine->history_count) {
    engine->offset = engine->history_count;
  }
  return 1;
}

static void output(const char *bytes, size_t length, void *user) {
  Engine *engine = user;
  if (!length) {
    return;
  }
  if (length > OUTPUT_LIMIT - engine->output_length) {
    engine->failed = true;
    return;
  }
  size_t required = engine->output_length + length;
  if (required > engine->output_capacity) {
    size_t capacity = required * 2;
    if (capacity > OUTPUT_LIMIT) {
      capacity = OUTPUT_LIMIT;
    }
    unsigned char *replacement = realloc(engine->output, capacity);
    if (!replacement) {
      engine->failed = true;
      return;
    }
    engine->output = replacement;
    engine->output_capacity = capacity;
  }
  memcpy(engine->output + engine->output_length, bytes, length);
  engine->output_length += length;
}

static uint32_t hyperlink(const char *uri, size_t length, void *user) {
  Engine *engine = user;
  if (engine->ignore_hyperlinks || !length || length > 4096 || memchr(uri, 0, length) ||
      !zx_text_utf8_valid((const unsigned char *)uri, length)) {
    return 0;
  }
  size_t scheme = 0;
  while (scheme < length && ((uri[scheme] >= 'a' && uri[scheme] <= 'z') ||
                             (uri[scheme] >= 'A' && uri[scheme] <= 'Z') ||
                             (scheme && ((uri[scheme] >= '0' && uri[scheme] <= '9') ||
                                         strchr("+.-", uri[scheme]))))) {
    scheme++;
  }
  if (!scheme || scheme == length || uri[scheme] != ':') {
    return 0;
  }
  for (int i = 0; i < engine->link_count; i++) {
    if (strlen(engine->links[i]) == length && !memcmp(engine->links[i], uri, length)) {
      return (uint32_t)i + 1;
    }
  }
  if (engine->link_count == 128) {
    return 0;
  }
  char *copy = malloc(length + 1);
  if (!copy) {
    engine->failed = true;
    return 0;
  }
  memcpy(copy, uri, length);
  copy[length] = 0;
  engine->links[engine->link_count++] = copy;
  return (uint32_t)engine->link_count;
}

static int ring_bell(void *user) {
  Engine *engine = user;
  engine->bell = true;
  return 1;
}

bool terminal_engine_take_bell(int id) {
  Engine *engine = lookup(id);
  if (!engine || !engine->bell) {
    return false;
  }
  engine->bell = false;
  return true;
}

#include "requests.h"

static const VTermScreenCallbacks callbacks = {.bell = ring_bell,
                                               .reset = forget_requests,
                                               .damage = damage,
                                               .moverect = move_rect,
                                               .movecursor = move_cursor,
                                               .settermprop = property,
                                               .sb_pushline = push_line,
                                               .sb_popline = pop_line,
                                               .sb_clear = clear_history};

static int selection_set(VTermSelectionMask mask, VTermStringFragment fragment,
                         void *user);
static int selection_query(VTermSelectionMask mask, void *user);
static const VTermSelectionCallbacks selection_callbacks = {.set = selection_set,
                                                            .query = selection_query};

int terminal_engine_create(int rows, int columns, int history) {
  if (rows < 1 || rows > TERMINAL_ROW_LIMIT || columns < 1 || columns > COLUMN_LIMIT ||
      history < -1 || history > 100000 || next_id == INT_MAX) {
    return 0;
  }
  int slot = 0;
  while (slot < ENGINE_LIMIT && engines[slot]) {
    slot++;
  }
  if (slot == ENGINE_LIMIT) {
    return 0;
  }
  Engine *engine = calloc(1, sizeof *engine);
  if (!engine) {
    return 0;
  }
  engine->lines = calloc((size_t)rows, sizeof *engine->lines);
  if (!engine->lines) {
    free(engine);
    return 0;
  }
  engine->rows = rows;
  engine->columns = columns;
  engine->history_limit = history < 0 ? INT_MAX - TERMINAL_ROW_LIMIT : history;
  engine->vt = vterm_new(rows, columns);
  engine->screen = vterm_obtain_screen(engine->vt);
  engine->state = vterm_obtain_state(engine->vt);
  vterm_set_utf8(engine->vt, 1);
  vterm_output_set_callback(engine->vt, output, engine);
  vterm_screen_set_callbacks(engine->screen, &callbacks, engine);
  vterm_state_set_hyperlink_callback(engine->state, hyperlink, engine);
  vterm_state_set_selection_callbacks(engine->state, &selection_callbacks, engine, NULL,
                                      4096);
  vterm_screen_enable_altscreen(engine->screen, 1);
  vterm_screen_enable_reflow(engine->screen, true);
  vterm_screen_keep_cleared(engine->screen, true);
  vterm_screen_enable_scroll_batch(engine->screen, true);
  vterm_screen_set_damage_merge(engine->screen, VTERM_DAMAGE_ROW);
  vterm_state_set_unrecognised_fallbacks(engine->state, &requests, engine);
  vterm_parser_set_emit_nul(engine->vt, true);
  for (int i = 0; i < 16; i++) {
    engine->default_palette[i] = shown_color(engine, i) + 1;
  }
  vterm_screen_reset(engine->screen, 1);
  engine->id = ++next_id;
  engines[slot] = engine;
  return engine->id;
}

void terminal_engine_close(int id) {
  for (int i = 0; i < ENGINE_LIMIT; i++) {
    Engine *engine = engines[i];
    if (!engine || engine->id != id) {
      continue;
    }
    engines[i] = NULL;
    vterm_free(engine->vt);
    clear_history(engine);
    free(engine->history);
    free(engine->lines);
    free(engine->output);
    free(engine->clipboard);
    zx_charset_close(&engine->charset);
    for (int link = 0; link < engine->link_count; link++) {
      free(engine->links[link]);
    }
    while (engine->title_count) {
      free(engine->titles[--engine->title_count]);
    }
    free(engine);
    return;
  }
}

enum { STATE_FORMAT = 2, ROW_CELLS = 0, ROW_TEXT, ROW_PEN };

static void state_text(StateStream *stream, char **text, size_t *length, size_t limit) {
  STATE_IO(stream, *length);
  if (stream->load && !stream->failed && *length) {
    *text = *length <= limit ? malloc(*length + 1) : NULL;
    if (!*text) {
      stream->failed = true;
      return;
    }
    (*text)[*length] = 0;
  }
  state_io(stream, *text, *length);
}

// Rows that share a pen keep sharing it, so moved history needs no more memory.
static void state_row(Engine *engine, StateStream *stream, HistoryRow *row,
                      HistoryPen **pen) {
  int kind = !row->pen ? ROW_CELLS : row->pen == *pen ? ROW_TEXT : ROW_PEN;
  kind = state_byte(stream, kind);
  STATE_IO(stream, row->columns);
  STATE_IO(stream, row->wrapped);
  if (row->columns < 1 || row->columns > COLUMN_LIMIT || kind > ROW_PEN ||
      (kind == ROW_TEXT && stream->load && !*pen)) {
    stream->failed = true;
  }
  if (stream->failed) {
    return;
  }
  if (kind == ROW_CELLS) {
    if (stream->load) {
      static VTermScreenCell cells[COLUMN_LIMIT];
      load_cells(stream, cells, row->columns);
      row->cells = zxv_copy_words(cells, (size_t)row->columns * sizeof *cells /
                                             sizeof(uint32_t));
      stream->failed |= !row->cells;
    } else {
      save_cells(stream, row->cells, row->columns);
    }
    return;
  }
  if (kind == ROW_PEN) {
    HistoryPen *next = stream->load ? calloc(1, sizeof *next) : row->pen;
    if (!next) {
      stream->failed = true;
      return;
    }
    STATE_IO(stream, next->printed);
    STATE_IO(stream, next->blank);
    if (stream->load && *pen && !(*pen)->refs) {
      free(*pen);
    }
    *pen = next;
  }
  uint16_t width = stream->load ? 0 : (uint16_t)zxv_length(row->text);
  STATE_IO(stream, width);
  char text[COLUMN_LIMIT];
  if (width > row->columns) {
    stream->failed = true;
    return;
  }
  for (int i = 0; !stream->load && i < width; i++) {
    text[i] = (char)zxv_char_code(row->text, i);
  }
  state_io(stream, text, width);
  if (stream->load && !stream->failed) {
    row->text = zxv_string_from_utf8(text, width);
    row->pen = *pen;
    row->pen->refs++;
  }
}

static void engine_io(Engine *engine, StateStream *stream) {
  STATE_IO(stream, engine->history_limit);
  int count = engine->history_count;
  STATE_IO(stream, count);
  if (stream->load && (count < 0 || count > engine->history_limit ||
                       (count && !history_capacity(engine, count)))) {
    stream->failed = true;
  }
  HistoryPen *pen = NULL;
  for (int i = 0; i < count && !stream->failed; i++) {
    int at = stream->load ? i : (engine->history_start + i) % engine->history_capacity;
    state_row(engine, stream, &engine->history[at], &pen);
    if (stream->load && !stream->failed) {
      engine->history_count = i + 1;
    }
  }
  if (stream->load && pen && !pen->refs) {
    free(pen);
  }
  terminal_state_io(engine->state, stream);
  terminal_screen_io(engine->screen, stream);
  STATE_IO(stream, engine->offset);
  STATE_IO(stream, engine->cursor);
  STATE_IO(stream, engine->alternate);
  STATE_IO(stream, engine->cursor_visible);
  STATE_IO(stream, engine->cursor_blink);
  STATE_IO(stream, engine->bell);
  STATE_IO(stream, engine->track_side);
  STATE_IO(stream, engine->cursor_shape);
  STATE_IO(stream, engine->mouse_mode);
  STATE_IO(stream, engine->pushed_rows);
  STATE_IO(stream, engine->trimmed);
  state_io(stream, engine->lines, (size_t)engine->rows * sizeof *engine->lines);
  STATE_IO(stream, engine->selected);
  STATE_IO(stream, engine->anchor);
  STATE_IO(stream, engine->caret);
  STATE_IO(stream, engine->title);
  STATE_IO(stream, engine->title_length);
  int titles = engine->title_count;
  STATE_IO(stream, titles);
  for (int i = 0; i < titles && i < TITLE_LIMIT && !stream->failed; i++) {
    size_t length = stream->load ? 0 : strlen(engine->titles[i]);
    state_text(stream, &engine->titles[i], &length, sizeof engine->title - 1);
    if (stream->load && !stream->failed && !length) {
      engine->titles[i] = calloc(1, 1);
      stream->failed = !engine->titles[i];
    }
    engine->title_count = stream->failed ? i : i + 1;
  }
  STATE_IO(stream, engine->program_colors);
  STATE_IO(stream, engine->request_length);
  if (engine->request_length <= REQUEST_LIMIT) {
    state_io(stream, engine->request, engine->request_length);
  }
  int links = engine->link_count;
  STATE_IO(stream, links);
  for (int i = 0; i < links && i < 128 && !stream->failed; i++) {
    size_t length = stream->load ? 0 : strlen(engine->links[i]);
    state_text(stream, &engine->links[i], &length, 4096);
    if (!length) {
      stream->failed = true;
    }
    engine->link_count = stream->failed ? i : i + 1;
  }
  state_text(stream, (char **)&engine->output, &engine->output_length, OUTPUT_LIMIT);
  // An oversized copy is only counted. Its text ends where it was refused.
  const size_t limit = 1024 * 1024;
  if (state_byte(stream, engine->clipboard_length > limit)) {
    engine->clipboard_length = limit + 1;
  } else {
    state_text(stream, &engine->clipboard, &engine->clipboard_length, limit);
  }
  STATE_IO(stream, engine->clipboard_pending);
  STATE_IO(stream, engine->clipboard_query);
  STATE_IO(stream, engine->charset.held);
  STATE_IO(stream, engine->charset.count);
  if (stream->load) {
    engine->output_capacity = engine->output_length;
    stream->failed |= links < 0 || links > 128 || titles < 0 || titles > TITLE_LIMIT ||
                      engine->request_length > REQUEST_LIMIT + 1 ||
                      engine->offset < 0 || engine->offset > engine->history_count ||
                      engine->title_length >= sizeof engine->title ||
                      (unsigned)engine->charset.count > sizeof engine->charset.held;
  }
}

zx_value terminal_engine_save(int id) {
  Engine *engine = lookup(id);
  if (!engine || engine->failed) {
    return zxv_null();
  }
  vterm_screen_flush_damage(engine->screen);
  StateStream stream = {0};
  state_expect(&stream, STATE_FORMAT);
  STATE_IO(&stream, engine->rows);
  STATE_IO(&stream, engine->columns);
  size_t length = engine->charset.set ? strlen(engine->charset.set->name) : 0;
  char *name = engine->charset.set ? (char *)engine->charset.set->name : NULL;
  state_text(&stream, &name, &length, 31);
  engine_io(engine, &stream);
  zx_value state = stream.failed || stream.length > UINT_MAX
                       ? zxv_null()
                       : zxv_bytes_from(stream.data, (unsigned)stream.length);
  free(stream.data);
  return state;
}

int terminal_engine_load(zx_value state) {
  unsigned length = zxv_is_string(state) ? (unsigned)zxv_length(state) : 0;
  unsigned short *units = malloc(((size_t)length + 1) * sizeof *units);
  if (!units) {
    return 0;
  }
  zxv_unit_data(state, units, length);
  // Narrow in place. Each byte lands at or before the unit that it came from.
  unsigned char *bytes = (unsigned char *)units;
  for (unsigned i = 0; i < length; i++) {
    bytes[i] = (unsigned char)units[i];
  }
  StateStream stream = {.data = bytes, .length = length, .load = true};
  int rows = 0, columns = 0;
  size_t used = 0;
  char *name = NULL;
  state_expect(&stream, STATE_FORMAT);
  STATE_IO(&stream, rows);
  STATE_IO(&stream, columns);
  state_text(&stream, &name, &used, 31);
  int id = stream.failed ? 0 : terminal_engine_create(rows, columns, -1);
  if (id) {
    Engine *engine = lookup(id);
    if (!name || zxv_truth(terminal_engine_encoding(id, zxv_string(name)))) {
      engine_io(engine, &stream);
    } else {
      stream.failed = true;
    }
    all_dirty(engine);
    if (stream.failed || stream.at != stream.length || engine->failed) {
      terminal_engine_close(id);
      id = 0;
    }
  }
  free(name);
  free(bytes);
  return id;
}

static bool byte_array(zx_value bytes, size_t limit) {
  if (!zxv_is_array(bytes) || zxv_length(bytes) > limit) {
    return false;
  }
  for (size_t i = 0; i < zxv_length(bytes); i++) {
    zx_value value = zxv_get(bytes, zxv_number(i));
    if (!zxv_is_number(value)) {
      return false;
    }
    double byte = zxv_as_number(value);
    if (!(byte >= 0 && byte <= 255) || (int)byte != byte) {
      return false;
    }
  }
  return true;
}

// Convert legacy input to the UTF-8 that the VT parser reads. An 8-bit control
// becomes its 7-bit form, which the parser also accepts in UTF-8 mode.
static bool parse_bytes(Engine *engine, const char *bytes, size_t length) {
  if (!engine->charset.set) {
    return vterm_input_write(engine->vt, bytes, length) == length;
  }
  unsigned char text[1024];
  size_t used = 0;
  for (size_t i = 0; i < length; i++) {
    uint32_t codes[ZX_CHARSET_OUTPUT];
    int count = zx_charset_decode(&engine->charset, (unsigned char)bytes[i], codes);
    for (int n = 0; n < count; n++) {
      if (codes[n] >= 0x80 && codes[n] < 0xa0) {
        text[used++] = 033;
        text[used++] = (unsigned char)(codes[n] - 0x40);
      } else {
        used += zx_text_utf8_sequence(codes[n], text + used);
      }
    }
    if (used > sizeof text - 4 * ZX_CHARSET_OUTPUT || i + 1 == length) {
      if (vterm_input_write(engine->vt, (const char *)text, used) != used) {
        return false;
      }
      used = 0;
    }
  }
  return true;
}

static bool write_packet(Engine *engine, const char *buffer, size_t length) {
  size_t used = vterm_input_write(engine->vt, buffer, length);
  vterm_screen_flush_damage(engine->screen);
  return used == length && !engine->failed;
}

zx_value terminal_engine_reset(int id, zx_value clear) {
  Engine *engine = lookup(id);
  if (!engine) {
    return zxv_boolean(false);
  }
  // Cancel even an unfinished OSC/CSI, then switch back to the primary
  // screen before resetting modes. A soft reset preserves its visible text.
  static const char cancel[] = "\030\033[?1049l";
  zx_charset_flush(&engine->charset);
  if (!write_packet(engine, cancel, engine->alternate ? sizeof cancel - 1 : 1)) {
    return zxv_boolean(false);
  }
  bool hard = zxv_truth(clear);
  vterm_screen_reset(engine->screen, hard);
  if (hard) {
    clear_history(engine);
    for (int i = 0; i < engine->link_count; i++) {
      free(engine->links[i]);
    }
    engine->link_count = 0;
  }
  vterm_state_get_cursorpos(engine->state, &engine->cursor);
  engine->offset = 0;
  engine->dragging_thumb = engine->selected = engine->selecting = false;
  engine->clipboard_query = 0;
  memset(engine->versions, 0, sizeof engine->versions);
  all_dirty(engine);
  return zxv_boolean(true);
}

bool terminal_engine_palette(int id, zx_value palette) {
  Engine *engine = lookup(id);
  if (!engine || !zxv_is_array(palette) ||
      (zxv_length(palette) && zxv_length(palette) != 16)) {
    return false;
  }
  uint32_t colors[16];
  memcpy(colors, engine->default_palette, sizeof colors);
  for (int i = 0; i < zxv_length(palette); i++) {
    zx_value entry = zxv_get(palette, zxv_number(i));
    double value = zxv_as_number(entry);
    if (!zxv_is_number(entry) || !(value >= 0 && value <= 0xffffff) ||
        (int)value != value) {
      return false;
    }
    colors[i] = (uint32_t)value + 1;
  }
  memcpy(engine->profile_colors, colors, sizeof colors);
  show_colors(engine);
  return true;
}

bool terminal_engine_write(int id, const char *bytes, size_t length) {
  Engine *engine = lookup(id);
  return engine && !engine->failed && length <= 65536 &&
         write_packet(engine, bytes, length);
}

zx_value terminal_engine_feed(int id, zx_value bytes) {
  Engine *engine = lookup(id);
  if (!engine || engine->failed || !zxv_is_array(bytes) || zxv_length(bytes) > 65536) {
    return zxv_boolean(false);
  }
  size_t length = (size_t)zxv_length(bytes);
  char *buffer = malloc(length ? length : 1);
  if (!buffer) {
    return zxv_boolean(false);
  }
  // Reject the whole packet before the parser can consume its valid prefix.
  for (size_t i = 0; i < length; i++) {
    zx_value value = zxv_get(bytes, zxv_number(i));
    if (!zxv_is_number(value)) {
      free(buffer);
      return zxv_boolean(false);
    }
    double byte = zxv_as_number(value);
    if (!(byte >= 0 && byte <= 255) || (int)byte != byte) {
      free(buffer);
      return zxv_boolean(false);
    }
    buffer[i] = (char)byte;
  }
  bool ok = parse_bytes(engine, buffer, length);
  vterm_screen_flush_damage(engine->screen);
  free(buffer);
  return zxv_boolean(ok && !engine->failed);
}

// The parser has already scrolled out the original viewport. Insert only
// complete lines that were printed on blank rows and then fully displaced.
static void append_lines(Engine *engine, zx_value lines, int first, int end,
                         HistoryPen *pen) {
  int added = end - first;
  if (engine->selected || engine->selecting) {
    engine->anchor.row -= added;
    engine->caret.row -= added;
  }
  int limit = engine->history_limit;
  if (!limit) {
    free(pen);
    return;
  }
  int count = engine->history_count;
  int needed = added > limit - count ? limit : count + added;
  if (needed > engine->history_capacity) {
    long long capacity =
        engine->history_capacity ? (long long)engine->history_capacity * 2 : 64;
    if (capacity < needed) {
      capacity = needed;
    }
    if (!history_capacity(engine, capacity > limit ? limit : (int)capacity)) {
      free(pen);
      return;
    }
  }
  // Discard superseded input before touching the ring, even for tiny limits.
  if (added > limit) {
    first = end - limit;
  }
  pen->refs = end - first;
  int at = (engine->history_start + count) % engine->history_capacity;
  for (int i = first; i < end; i++) {
    HistoryRow *row = &engine->history[at];
    if (count == limit) {
      release_row(row);
    } else {
      count++;
    }
    row->version = 0;
    row->pen = pen;
    row->text = zxv_get(lines, zxv_number(i));
    row->columns = engine->columns;
    row->wrapped = false;
    if (++at == engine->history_capacity) {
      at = 0;
    }
  }
  engine->history_count = count;
  if (count == limit) {
    engine->history_start = at;
  }
  if (engine->offset) {
    engine->offset = added > count - engine->offset ? count : engine->offset + added;
    all_dirty(engine);
  }
}

static bool parse_octets(Engine *engine, zx_value bytes, int start, int end) {
  int length = end - start;
  char *buffer = malloc((size_t)length);
  if (!buffer) {
    return false;
  }
  for (int i = 0; i < length; i++) {
    buffer[i] = (char)zxv_char_code(bytes, start + i);
  }
  bool parsed = parse_bytes(engine, buffer, (size_t)length);
  free(buffer);
  return parsed && !engine->failed;
}

// Keep the prefix (including any partial line) and final screenful in the
// VT parser. These displace every old row in order, initialize a blank bottom
// row, and determine the final pen, cursor, REP glyph and damage. Only the
// intervening, fully displaced ASCII rows can go straight to scrollback.
static int scroll_octets(Engine *engine, zx_value bytes, int budget) {
  if (engine->rows < 2 || engine->alternate) {
    return 0;
  }
  zx_value lines = zxv_split(bytes, zxv_string("\r\n"));
  int complete = (int)zxv_length(lines) - 1;
  int first = engine->rows - engine->cursor.row;
  int end = complete - (engine->rows - 1);
  if (end <= first + 1) {
    return 0;
  }
  int prefix = 0, tail = 0, consumed = 0;
  zx_value last = zxv_null();
  for (int i = 0; i < complete; i++) {
    zx_value line = zxv_get(lines, zxv_number(i));
    int width = (int)zxv_length(line);
    if (i == first) {
      prefix = consumed;
    }
    if (i == end) {
      tail = consumed;
    }
    consumed += width + 2;
    if (i < first) {
      if (consumed > budget) {
        return 0;
      }
      continue;
    }
    if (!width || width > engine->columns) {
      return 0;
    }
    if (!zxv_equal(line, last)) {
      for (int col = 0; col < width; col++) {
        int c = (int)zxv_char_code(line, col);
        if (c < 32 || c > 126) {
          return 0;
        }
      }
      last = line;
    }
  }
  if (!parse_octets(engine, bytes, 0, prefix)) {
    return -1;
  }
  HistoryPen *pen = malloc(sizeof *pen);
  if (!pen) {
    return -1;
  }
  if (!vterm_screen_get_scroll_cells(engine->screen, &pen->printed, &pen->blank)) {
    free(pen);
    int count = (int)zxv_length(bytes);
    if (count > budget) {
      count = budget;
    }
    if (count > prefix && !parse_octets(engine, bytes, prefix, count)) {
      return -1;
    }
    return count;
  }
  // Cursor movement in the prefix could have left a pre-existing suffix on
  // the bottom row. Print one validated line there before assuming erasure.
  int next = prefix + (int)zxv_length(zxv_get(lines, zxv_number(first))) + 2;
  if (!parse_octets(engine, bytes, prefix, next) ||
      !parse_octets(engine, bytes, tail, consumed)) {
    free(pen);
    return -1;
  }
  // Keep the validated text for a single fixed-pitch run on each visible
  // line. Flush before filling the row cache so subsequent damage, including
  // a partial suffix from this packet, invalidates it in the usual way.
  if (engine->paint_ready && !engine->offset && engine->paint_monospace &&
      VTERM_COLOR_IS_DEFAULT_BG(&pen->blank.bg)) {
    vterm_screen_flush_damage(engine->screen);
    for (int i = end; i < complete; i++) {
      engine->painted[i - end] = zxv_get(lines, zxv_number(i));
    }
  }
  append_lines(engine, lines, first + 1, end, pen);
  return consumed;
}

int terminal_engine_feed_octets(int id, zx_value bytes, int budget) {
  Engine *engine = lookup(id);
  if (!engine || engine->failed || budget < 1 || !zxv_is_string(bytes) ||
      zxv_length(bytes) > 65536) {
    return 0;
  }
  int length = (int)zxv_length(bytes);
  int used = length >= 512 ? scroll_octets(engine, bytes, budget) : 0;
  if (used < 0) {
    return 0;
  }
  if (!used || length - used <= budget) {
    int end = length - used > budget ? used + budget : length;
    if (end > used && !parse_octets(engine, bytes, used, end)) {
      return 0;
    }
    used = end;
  }
  vterm_screen_flush_damage(engine->screen);
  return engine->failed ? 0 : used;
}

zx_value terminal_engine_resize(int id, int rows, int columns) {
  Engine *engine = lookup(id);
  if (!engine || rows < 1 || rows > TERMINAL_ROW_LIMIT || columns < 1 ||
      columns > COLUMN_LIMIT) {
    return zxv_boolean(false);
  }
  if (rows == engine->rows && columns == engine->columns) {
    return zxv_boolean(!engine->failed);
  }
  VTermLineInfo *lines = engine->lines;
  if (rows != engine->rows) {
    lines = calloc((size_t)rows, sizeof *lines);
    if (!lines) {
      return zxv_boolean(false);
    }
  }
  engine->resizing = true;
  engine->selected = engine->selecting = false;
  vterm_set_size(engine->vt, rows, columns);
  if (lines != engine->lines) {
    free(engine->lines);
    engine->lines = lines;
  }
  engine->rows = rows;
  engine->columns = columns;
  engine->pushed_rows = 0;
  engine->resizing = false;
  memset(engine->versions, 0, sizeof engine->versions);
  if (!engine->alternate) {
    remember_lines(engine, 0, rows);
  }
  vterm_state_get_cursorpos(engine->state, &engine->cursor);
  all_dirty(engine);
  return zxv_boolean(!engine->failed);
}

static void field(zx_value object, const char *name, zx_value value) {
  zxv_set(object, zxv_string(name), value);
}

static uint32_t resolve_rgb(Engine *engine, const VTermColor *color, int known_index,
                            uint32_t known_rgb) {
  if (VTERM_COLOR_IS_INDEXED(color)) {
    if (color->indexed.idx == known_index) {
      return known_rgb;
    }
    if (color->indexed.idx >= 16 && engine->program_colors[color->indexed.idx]) {
      return engine->program_colors[color->indexed.idx] - 1;
    }
    VTermColor resolved = *color;
    vterm_screen_convert_color_to_rgb(engine->screen, &resolved);
    return (uint32_t)resolved.rgb.red << 16 | (uint32_t)resolved.rgb.green << 8 |
           resolved.rgb.blue;
  }
  // A line in the history follows the colors of today.
  if (VTERM_COLOR_IS_DEFAULT_FG(color)) {
    return shown_color(engine, COLOR_FOREGROUND);
  }
  if (VTERM_COLOR_IS_DEFAULT_BG(color)) {
    return shown_color(engine, COLOR_BACKGROUND);
  }
  return (uint32_t)color->rgb.red << 16 | (uint32_t)color->rgb.green << 8 |
         color->rgb.blue;
}

static uint32_t faint_color(uint32_t color) {
  return (color >> 16) * 2 / 3 << 16 | (color >> 8 & 255) * 2 / 3 << 8 |
         (color & 255) * 2 / 3;
}

static uint32_t rgb(Engine *engine, const VTermColor *color) {
  return resolve_rgb(engine, color, -1, 0);
}

static zx_value cell_value(Engine *engine, const VTermScreenCell *cell) {
  zx_value result = zxv_object();
  zx_value chars = zxv_array();
  for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell->chars[i]; i++) {
    zxv_set(chars, zxv_number(i), zxv_number(cell->chars[i]));
  }
  field(result, "chars", chars);
  field(result, "width", zxv_number(cell->width));
  field(result, "foreground", zxv_number(rgb(engine, &cell->fg)));
  field(result, "background", zxv_number(rgb(engine, &cell->bg)));
  field(result, "defaultBackground", zxv_boolean(VTERM_COLOR_IS_DEFAULT_BG(&cell->bg)));
  const VTermScreenCellAttrs *a = &cell->attrs;
  unsigned attrs = a->bold | (a->underline & 3) << 1 | a->italic << 3 | a->blink << 4 |
                   a->reverse << 5 | a->conceal << 6 | a->strike << 7 | a->font << 8 |
                   a->dwl << 12 | a->dhl << 13 | a->small << 15 | a->baseline << 16 |
                   a->faint << 18 | a->overline << 19 | (a->underline >> 2) << 20;
  field(result, "attributes", zxv_number(attrs));
  field(result, "hyperlink",
        cell->hyperlink && cell->hyperlink <= (uint32_t)engine->link_count
            ? zxv_string(engine->links[cell->hyperlink - 1])
            : zxv_null());
  return result;
}

static void get_cell(Engine *engine, Point point, VTermScreenCell *cell) {
  *cell = (VTermScreenCell){.width = 1};
  if (point.column >= 0 && point.row >= 0 && point.row < engine->rows &&
      point.column < engine->columns) {
    vterm_screen_get_cell(engine->screen, (VTermPos){point.row, point.column}, cell);
    return;
  }
  if (point.column >= 0 && point.row < 0 && point.row >= -engine->history_count) {
    int at = (engine->history_start + engine->history_count + point.row) %
             engine->history_capacity;
    HistoryRow *row = &engine->history[at];
    if (point.column < row->columns) {
      read_history_cell(row, point.column, cell);
      return;
    }
  }
  vterm_state_get_default_colors(engine->state, &cell->fg, &cell->bg);
  cell->fg.type |= VTERM_COLOR_DEFAULT_FG;
  cell->bg.type |= VTERM_COLOR_DEFAULT_BG;
}

static bool before(Point a, Point b) {
  return a.row < b.row || (a.row == b.row && a.column < b.column);
}

static void ordered(Engine *engine, Point *first, Point *last) {
  bool forward = before(engine->anchor, engine->caret);
  *first = forward ? engine->anchor : engine->caret;
  *last = forward ? engine->caret : engine->anchor;
}

static bool selected(Engine *engine, Point point) {
  if (!engine->selected) {
    return false;
  }
  Point first, last;
  ordered(engine, &first, &last);
  return !before(point, first) && !before(last, point);
}

static zx_value snapshot(int id, bool changes) {
  Engine *engine = lookup(id);
  if (!engine) {
    return zxv_null();
  }
  zx_value result = zxv_object();
  field(result, "rows", zxv_number(engine->rows));
  field(result, "columns", zxv_number(engine->columns));
  field(result, "title", zxv_string(engine->title));
  field(result, "alternate", zxv_boolean(engine->alternate));
  field(result, "history", zxv_number(engine->history_count));
  field(result, "offset", zxv_number(engine->offset));
  field(result, "failed", zxv_boolean(engine->failed));
  zx_value cursor = zxv_object();
  field(cursor, "row", zxv_number(engine->cursor.row));
  field(cursor, "column", zxv_number(engine->cursor.col));
  field(cursor, "visible", zxv_boolean(engine->cursor_visible));
  field(cursor, "blink", zxv_boolean(engine->cursor_blink));
  field(cursor, "shape", zxv_number(engine->cursor_shape));
  field(result, "cursor", cursor);
  zx_value lines = zxv_array();
  zx_value dirty = zxv_array();
  size_t dirty_count = 0;
  for (int row = 0; row < engine->rows; row++) {
    if (changes && !engine->dirty[row]) {
      zxv_set(lines, zxv_number(row), zxv_null());
      continue;
    }
    zx_value cells = zxv_array();
    int source_row = row - engine->offset;
    for (int column = 0; column < engine->columns; column++) {
      VTermScreenCell cell;
      Point point = {source_row, column};
      get_cell(engine, point, &cell);
      zx_value value = cell_value(engine, &cell);
      field(value, "selected",
            zxv_boolean(selected(engine, point) ||
                        (cell.width == 2 &&
                         selected(engine, (Point){source_row, column + 1}))));
      zxv_set(cells, zxv_number(column), value);
    }
    zxv_set(lines, zxv_number(row), cells);
    if (engine->dirty[row]) {
      zxv_set(dirty, zxv_number(dirty_count++), zxv_number(row));
      engine->dirty[row] = false;
    }
  }
  field(result, "lines", lines);
  field(result, "dirtyRows", dirty);
  engine->dirty_any = false;
  return result;
}

zx_value terminal_engine_snapshot(int id) {
  return snapshot(id, false);
}

zx_value terminal_engine_changes(int id) {
  return snapshot(id, true);
}

zx_value terminal_engine_output(int id) {
  Engine *engine = lookup(id);
  if (!engine) {
    return zxv_null();
  }
  zx_value result = zxv_array();
  size_t count = engine->output_length < 65536 ? engine->output_length : 65536;
  for (size_t i = 0; i < count; i++) {
    zxv_set(result, zxv_number(i), zxv_number(engine->output[i]));
  }
  engine->output_length -= count;
  if (engine->output_length) {
    memmove(engine->output, engine->output + count, engine->output_length);
  }
  return result;
}

zx_value terminal_engine_scroll(int id, int rows) {
  Engine *engine = lookup(id);
  if (!engine) {
    return zxv_boolean(false);
  }
  long long next = (long long)engine->offset + rows;
  int offset = engine->alternate || next < 0  ? 0
               : next > engine->history_count ? engine->history_count
                                              : (int)next;
  if (offset != engine->offset) {
    engine->offset = offset;
    all_dirty(engine);
  }
  return zxv_boolean(true);
}

bool terminal_engine_direct_key(int id) {
  Engine *engine = lookup(id);
  return engine && !engine->failed && !engine->output_length;
}

zx_value terminal_engine_encoding(int id, zx_value name) {
  Engine *engine = lookup(id);
  char text[32];
  if (!engine || !zxv_is_string(name) || zxv_length(name) >= sizeof text) {
    return zxv_boolean(false);
  }
  size_t length = (size_t)zxv_length(name);
  for (size_t i = 0; i < length; i++) {
    int unit = (int)zxv_char_code(name, i);
    text[i] = (char)(unit >= 'a' && unit <= 'z' ? unit - 32 : unit < 128 ? unit : '?');
  }
  text[length] = 0;
  ZxCharset next = {0};
  if (strcmp(text, "UTF-8") && !zx_charset_open(&next, text)) {
    return zxv_boolean(false);
  }
  zx_charset_close(&engine->charset);
  engine->charset = next;
  return zxv_boolean(true);
}

static int encode_scalar(Engine *engine, uint32_t code,
                         unsigned char bytes[ZX_CHARSET_OUTPUT]) {
  return engine->charset.set ? zx_charset_encode(&engine->charset, code, bytes)
                             : (int)zx_text_utf8_sequence(code, bytes);
}

bool terminal_engine_encodable(int id, zx_value text) {
  Engine *engine = lookup(id);
  if (!engine || !zxv_is_string(text)) {
    return false;
  }
  double length = engine->charset.set ? zxv_length(text) : 0;
  for (double at = 0; at < length;) {
    unsigned char bytes[ZX_CHARSET_OUTPUT];
    if (encode_scalar(engine, zx_text_scalar(text, &at, length), bytes) < 0) {
      return false;
    }
  }
  return true;
}

zx_value terminal_engine_key(int id, zx_value name, int modifiers) {
  Engine *engine = lookup(id);
  if (!engine || engine->failed || !zxv_is_string(name) || modifiers < 0 ||
      modifiers > VTERM_ALL_MODS_MASK) {
    return zxv_boolean(false);
  }

  size_t length = (size_t)zxv_length(name);
  // Named keys start at three UTF-16 units. Ordinary characters, including
  // a surrogate pair, need no conversion of the name tables to ZX strings.
  if (length >= 3) {
    // Convert the name table once. Keep actual encoding in the VT, where
    // application cursor mode and the current modifiers are available.
    static zx_value named;
    if (!zxv_truth(named)) {
      named = zxv_record(
          "Enter", zxv_number(VTERM_KEY_ENTER), "Tab", zxv_number(VTERM_KEY_TAB),
          "Backspace", zxv_number(VTERM_KEY_BACKSPACE), "Escape",
          zxv_number(VTERM_KEY_ESCAPE), "ArrowUp", zxv_number(VTERM_KEY_UP),
          "ArrowDown", zxv_number(VTERM_KEY_DOWN), "ArrowLeft",
          zxv_number(VTERM_KEY_LEFT), "ArrowRight", zxv_number(VTERM_KEY_RIGHT),
          "Insert", zxv_number(VTERM_KEY_INS), "Delete", zxv_number(VTERM_KEY_DEL),
          "Home", zxv_number(VTERM_KEY_HOME), "End", zxv_number(VTERM_KEY_END),
          "PageUp", zxv_number(VTERM_KEY_PAGEUP), "PageDown",
          zxv_number(VTERM_KEY_PAGEDOWN));
      zxv_set_prototype(named, zxv_null());
      static const char *ignored[] = {
          "Shift",       "Control",      "Alt",        "Meta",  "AltGraph",
          "CapsLock",    "NumLock",      "ScrollLock", "Pause", "PrintScreen",
          "ContextMenu", "Unidentified", "Dead"};
      for (size_t i = 0; i < sizeof ignored / sizeof ignored[0]; i++) {
        zxv_set(named, zxv_string(ignored[i]), zxv_number(VTERM_KEY_NONE));
      }
    }
    zx_value code = zxv_get(named, name);
    if (zxv_is_number(code)) {
      VTermKey key = (VTermKey)zxv_as_number(code);
      if (key == VTERM_KEY_NONE) {
        return zxv_boolean(false);
      }
      vterm_keyboard_key(engine->vt, key, modifiers);
      return zxv_boolean(!engine->failed);
    }
  }
  if (length >= 2 && length <= 3 && zxv_char_code(name, 0) == 'F') {
    int function = 0;
    for (size_t i = 1; i < length; i++) {
      int digit = (int)zxv_char_code(name, i) - '0';
      if (digit < 0 || digit > 9) {
        return zxv_boolean(false);
      }
      function = function * 10 + digit;
    }
    if (function < 1 || function > 12) {
      return zxv_boolean(false);
    }
    vterm_keyboard_key(engine->vt, VTERM_KEY_FUNCTION(function), modifiers);
    return zxv_boolean(!engine->failed);
  }
  // Never send part of a text, or a substitute for a character that the
  // selected set lacks.
  if (!length || length > 1024 || !terminal_engine_encodable(id, name)) {
    return zxv_boolean(false);
  }
  for (size_t i = 0; i < length; i++) {
    uint32_t code = (uint32_t)zxv_char_code(name, i);
    if (code >= 0xd800 && code <= 0xdbff && i + 1 < length) {
      uint32_t low = (uint32_t)zxv_char_code(name, i + 1);
      if (low >= 0xdc00 && low <= 0xdfff) {
        code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
        i++;
      }
    }
    if (code >= 0xd800 && code <= 0xdfff) {
      code = 0xfffd;
    }
    if (code >= 0x80 && !(modifiers & VTERM_MOD_CTRL)) {
      unsigned char bytes[ZX_CHARSET_OUTPUT];
      if (modifiers & VTERM_MOD_ALT) {
        output("\033", 1, engine);
      }
      output((const char *)bytes, (size_t)encode_scalar(engine, code, bytes), engine);
      continue;
    }
    vterm_keyboard_unichar(engine->vt, code, modifiers & ~VTERM_MOD_SHIFT);
  }
  return zxv_boolean(!engine->failed);
}

// Convert UTF-8 text in place of BUFFER. Two bytes are the least that can grow
// to the four of GB18030.
static bool encode_paste(Engine *engine, unsigned char **buffer, size_t *length) {
  unsigned char *encoded = malloc(*length * 2 + 1);
  size_t used = 0;
  for (size_t at = 0; encoded && at < *length;) {
    unsigned code;
    int count = zx_text_utf8_next(*buffer, *length, &at, &code) == ZX_TEXT_OK
                    ? zx_charset_encode(&engine->charset, code, encoded + used)
                    : -1;
    if (count < 0) {
      free(encoded);
      return false;
    }
    used += (size_t)count;
  }
  if (!encoded || used + engine->output_length + 12 > OUTPUT_LIMIT) {
    free(encoded);
    return false;
  }
  free(*buffer);
  *buffer = encoded;
  *length = used;
  return true;
}

zx_value terminal_engine_paste(int id, zx_value bytes) {
  Engine *engine = lookup(id);
  if (!engine || engine->failed || !byte_array(bytes, 4 * 1024 * 1024) ||
      (size_t)zxv_length(bytes) + engine->output_length + 12 > OUTPUT_LIMIT) {
    return zxv_boolean(false);
  }
  size_t length = (size_t)zxv_length(bytes), used = 0;
  unsigned char *buffer = malloc(length ? length : 1);
  if (!buffer) {
    return zxv_boolean(false);
  }
  for (size_t i = 0; i < zxv_length(bytes); i++) {
    unsigned char byte = (unsigned char)zxv_as_number(zxv_get(bytes, zxv_number(i)));
    if (byte == '\r' && i + 1 < zxv_length(bytes) &&
        zxv_as_number(zxv_get(bytes, zxv_number(i + 1))) == '\n') {
      continue;
    }
    if (byte == '\n') {
      byte = '\r';
    }
    if (byte == '\r' || byte == '\t' || (byte >= 32 && byte != 127)) {
      buffer[used++] = byte;
    }
  }
  if (engine->charset.set && !encode_paste(engine, &buffer, &used)) {
    free(buffer);
    return zxv_boolean(false);
  }
  vterm_keyboard_start_paste(engine->vt);
  output((const char *)buffer, used, engine);
  free(buffer);
  vterm_keyboard_end_paste(engine->vt);
  return zxv_boolean(!engine->failed);
}

static const HistoryRow *history_row(const Engine *engine, int row) {
  int at =
      (engine->history_start + engine->history_count + row) % engine->history_capacity;
  return &engine->history[at];
}

static int row_width(Engine *engine, int row) {
  return row >= 0 ? engine->columns : history_row(engine, row)->columns;
}

static bool continued(Engine *engine, int row) {
  if (row < 0) {
    return history_row(engine, row)->wrapped;
  }
  const VTermLineInfo *info = vterm_state_get_lineinfo(engine->state, row);
  return info && info->continuation;
}

// A double-width glyph can move to the next line with one unused column
// at the right margin. Keep explicitly printed spaces in the selection.
static int logical_width(Engine *engine, int row) {
  int width = row_width(engine, row);
  if (width > 1 && row + 1 < engine->rows && continued(engine, row + 1)) {
    VTermScreenCell cell;
    get_cell(engine, (Point){row, width - 1}, &cell);
    if (!cell.chars[0]) {
      get_cell(engine, (Point){row + 1, 0}, &cell);
      if (cell.width == 2) {
        width--;
      }
    }
  }
  return width;
}

static bool previous_logical_cell(Engine *engine, Point *point) {
  if (point->column > 0) {
    point->column--;
    return true;
  }
  if (point->row <= (engine->alternate ? 0 : -engine->history_count) ||
      !continued(engine, point->row)) {
    return false;
  }
  point->column = logical_width(engine, --point->row) - 1;
  return true;
}

static bool next_logical_cell(Engine *engine, Point *point) {
  if (point->column + 1 < logical_width(engine, point->row)) {
    point->column++;
    return true;
  }
  if (point->row + 1 == engine->rows || !continued(engine, point->row + 1)) {
    return false;
  }
  point->row++;
  point->column = 0;
  return true;
}

static zx_value scalar(uint32_t code) {
  zx_value text = zxv_string("");
  if (code > 0xffff && code <= 0x10ffff) {
    code -= 0x10000;
    text = zxv_char(0xd800 + code / 1024);
    code = 0xdc00 + code % 1024;
  }
  return zxv_concat(text, zxv_char(code));
}

static zx_value cell_text(const VTermScreenCell *cell) {
  if (cell->chars[0] == UINT32_MAX) {
    return zxv_string("");
  }
  if (!cell->chars[0]) {
    return zxv_string(" ");
  }
  zx_value text = zxv_string("");
  for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell->chars[i]; i++) {
    text = zxv_concat(text, scalar(cell->chars[i]));
  }
  return text;
}

// The columns of a tab that starts here, unless a program wrote over some of them.
static int tab_columns(Engine *engine, Point point, const VTermScreenCell *cell) {
  int count = cell->chars[0] ? 0 : (int)cell->chars[1];
  VTermScreenCell next;
  for (int i = 1; i < count; i++) {
    get_cell(engine, (Point){point.row, point.column + i}, &next);
    if (next.chars[0] || next.chars[1]) {
      return 0;
    }
  }
  return count;
}

static int word_class(Engine *engine, Point point, bool marks) {
  VTermScreenCell cell;
  get_cell(engine, point, &cell);
  uint32_t c = cell.chars[0];
  /* Preserve the previous GLib word-selection treatment of VT and NEL. */
  if (!c || (zx_text_is_space(c) && c != 0x0b && c != 0x85)) {
    return 0;
  }
  if (c == UINT32_MAX || c == '_' || zx_text_is_alnum(c)) {
    return 1;
  }
  for (int i = 0; marks && i < engine->word_mark_count; i++) {
    if (engine->word_marks[i] == c) {
      return 1;
    }
  }
  return 2;
}

// Everything but an explicit false leaves a rule on.
static bool rule_on(zx_value rule) {
  return !zxv_equal(rule, zxv_boolean(0));
}

zx_value terminal_engine_text_rules(int id, zx_value marks, zx_value rewrap,
                                    zx_value hyperlinks, zx_value detect_urls) {
  Engine *engine = lookup(id);
  if (!engine) {
    return zxv_boolean(false);
  }
  engine->word_mark_count = 0;
  size_t length = zxv_is_string(marks) ? zxv_length(marks) : 0;
  for (size_t i = 0; i < length && engine->word_mark_count < 64; i++) {
    uint32_t c = (uint32_t)zxv_char_code(marks, i);
    if (c >= 0xd800 && c < 0xdc00 && i + 1 < length) {
      c = 0x10000 + ((c - 0xd800) << 10) +
          ((uint32_t)zxv_char_code(marks, ++i) - 0xdc00);
    }
    engine->word_marks[engine->word_mark_count++] = c;
  }
  vterm_screen_enable_reflow(engine->screen, rule_on(rewrap));
  engine->ignore_hyperlinks = !rule_on(hyperlinks);
  engine->ignore_urls = !rule_on(detect_urls);
  return zxv_boolean(true);
}

// Selection coordinates are relative to the live screen, including negative
// history rows. Only invalidate visible rows touched by a changed endpoint.
static void selection_damage(Engine *engine, Point a, Point b) {
  int first = (a.row < b.row ? a.row : b.row) + engine->offset;
  int last = (a.row > b.row ? a.row : b.row) + engine->offset;
  if (first < 0) {
    first = 0;
  }
  if (last >= engine->rows) {
    last = engine->rows - 1;
  }
  for (int row = first; row <= last; row++) {
    engine->dirty_any = true;
    engine->dirty[row] = true;
  }
}

zx_value terminal_engine_select(int id, int row, int column, int mode) {
  Engine *engine = lookup(id);
  if (!engine || mode < 0 || mode > 7) {
    return zxv_boolean(false);
  }
  if (mode == 4) {
    if (engine->selected) {
      selection_damage(engine, engine->anchor, engine->caret);
    }
    engine->selected = engine->selecting = false;
    return zxv_boolean(true);
  }
  if (row < 0) {
    row = 0;
  }
  if (row >= engine->rows) {
    row = engine->rows - 1;
  }
  if (column < 0) {
    column = 0;
  }
  if (column >= engine->columns) {
    column = engine->columns - 1;
  }
  Point point = {row - engine->offset, column};
  if (mode == 1 || mode == 2) {
    if (engine->selecting) {
      engine->selecting = mode == 1;
      if (point.row != engine->caret.row || point.column != engine->caret.column) {
        selection_damage(engine, engine->caret, point);
        engine->caret = point;
        engine->selected =
            before(engine->anchor, point) || before(point, engine->anchor);
      }
    }
    return zxv_boolean(true);
  }
  if (mode == 5) {
    return zxv_boolean(false);
  }
  if (engine->selected) {
    selection_damage(engine, engine->anchor, engine->caret);
  }
  if (mode == 0) {
    engine->anchor = engine->caret = point;
    engine->selecting = true;
    engine->selected = false;
  } else if (mode == 3) {
    engine->anchor = (Point){engine->alternate ? 0 : -engine->history_count, 0};
    engine->caret = (Point){engine->rows - 1, engine->columns - 1};
    engine->selected = true;
    engine->selecting = false;
  } else if (mode == 6 || mode == 7) {
    int first = column, last = column;
    int start = point.row, end = point.row;
    if (mode == 6) {
      int width = logical_width(engine, point.row);
      if (first >= width) {
        first = width - 1;
      }
      last = first;
      Point left = {start, first}, right = left;
      int category = word_class(engine, left, true);
      while (previous_logical_cell(engine, &left) &&
             word_class(engine, left, true) == category) {
        start = left.row;
        first = left.column;
      }
      while (next_logical_cell(engine, &right) &&
             word_class(engine, right, true) == category) {
        end = right.row;
        last = right.column;
      }
    } else {
      while (start > (engine->alternate ? 0 : -engine->history_count) &&
             continued(engine, start)) {
        start--;
      }
      while (end + 1 < engine->rows && continued(engine, end + 1)) {
        end++;
      }
      first = 0;
      last = row_width(engine, end) - 1;
    }
    engine->anchor = (Point){start, first};
    engine->caret = (Point){end, last};
    engine->selected = true;
    engine->selecting = false;
  }
  if (engine->selected) {
    selection_damage(engine, engine->anchor, engine->caret);
  }
  return zxv_boolean(true);
}

// In an ASCII row string indices are already terminal columns. Rich rows
// still need the per-cell mapping for wide glyphs, combining marks and case
// conversions that change the number of UTF-16 code units.
static zx_value ascii_history(const Engine *engine, int row) {
  if (row >= 0) {
    return zxv_null();
  }
  const HistoryRow *line = history_row(engine, row);
  if (line->pen) {
    return line->text;
  }
  zx_value text = zxv_string("");
  for (int i = 0; i < line->columns; i++) {
    const VTermScreenCell *cell = &line->cells[i];
    uint32_t c = cell->chars[0];
    if (c > 127 || cell->chars[1]) { // Also a tab.
      return zxv_null();
    }
    text = zxv_concat(text, zxv_char(c ? c : ' '));
  }
  return text;
}

/* TEXT padded with spaces to WIDTH code units, like a JavaScript padEnd. */
static zx_value pad_end(zx_value text, double width) {
  double length = zxv_length(text);
  return length >= width
             ? text
             : zxv_concat(text, zxv_repeat(zxv_string(" "), width - length));
}

static zx_value html_color(uint32_t color) {
  char value[8] = "#000000";
  for (int i = 6; i > 0; --i, color >>= 4) {
    value[i] = "0123456789abcdef"[color & 15];
  }
  return zxv_string(value);
}

// Only generated CSS enters attributes. PTY characters are text, even inside
// OSC 8 hyperlinks, so the selection cannot introduce HTML elements or URLs.
static zx_value html_line(Engine *engine, int row, int begin, int end, bool wrapped) {
  VTermScreenCell cell;
  while (!wrapped && end > begin) {
    get_cell(engine, (Point){row, end - 1}, &cell);
    if (cell.chars[0] ? cell.chars[0] != ' ' || cell.chars[1]
                      : tab_columns(engine, (Point){row, end - 1}, &cell)) {
      break;
    }
    end--;
  }
  zx_value parts = zxv_array();
  int count = 0;
  uint32_t fg = 0, bg = 0, style = 0;
  for (int column = begin; column < end; column++) {
    get_cell(engine, (Point){row, column}, &cell);
    if (cell.chars[0] == UINT32_MAX) {
      continue;
    }
    VTermScreenCellAttrs a = cell.attrs;
    uint32_t ink = rgb(engine, a.reverse ? &cell.bg : &cell.fg);
    uint32_t paper = rgb(engine, a.reverse ? &cell.fg : &cell.bg);
    if (a.conceal) {
      ink = paper;
    }
    if (a.faint) {
      ink = faint_color(ink);
    }
    uint32_t attrs = a.bold | a.italic << 1 | a.underline << 2 | a.strike << 5;
    if (!count || ink != fg || paper != bg || style != attrs) {
      fg = ink;
      bg = paper;
      style = attrs;
      zx_value tag =
          zxv_string(count ? "</span><span style=\"color:" : "<span style=\"color:");
      tag = zxv_concat(tag, html_color(fg));
      tag = zxv_concat(tag, zxv_string(";background-color:"));
      tag = zxv_concat(tag, html_color(bg));
      if (a.bold) {
        tag = zxv_concat(tag, zxv_string(";font-weight:bold"));
      }
      if (a.italic) {
        tag = zxv_concat(tag, zxv_string(";font-style:italic"));
      }
      if (a.underline || a.strike) {
        tag = zxv_concat(tag, zxv_string(";text-decoration:"));
        if (a.underline) {
          tag = zxv_concat(tag, zxv_string("underline"));
        }
        if (a.strike) {
          tag = zxv_concat(tag,
                           zxv_string(a.underline ? " line-through" : "line-through"));
        }
      }
      zxv_set(parts, zxv_number(count++), zxv_concat(tag, zxv_string("\">")));
    }
    int tab = tab_columns(engine, (Point){row, column}, &cell);
    zx_value escaped = zxv_string(cell.chars[0] ? "" : tab ? "\t" : " ");
    column += tab ? tab - 1 : 0;
    for (int at = 0; at < VTERM_MAX_CHARS_PER_CELL && cell.chars[at]; at++) {
      uint32_t ch = cell.chars[at];
      escaped = zxv_concat(escaped, ch == '<'   ? zxv_string("&lt;")
                                    : ch == '>' ? zxv_string("&gt;")
                                    : ch == '&' ? zxv_string("&amp;")
                                                : scalar(ch));
    }
    zxv_set(parts, zxv_number(count++), escaped);
  }
  if (count) {
    zxv_set(parts, zxv_number(count), zxv_string("</span>"));
  }
  return zxv_join_items(parts, zxv_string(""));
}

static zx_value selection_text(int id, bool html) {
  Engine *engine = lookup(id);
  if (!engine || !engine->selected) {
    return zxv_string("");
  }
  Point first, last;
  ordered(engine, &first, &last);
  int start = first.row < -engine->history_count ? -engine->history_count : first.row;
  zx_value lines = zxv_array();
  for (int row = start; row <= last.row && row < engine->rows; row++) {
    int begin = row == first.row ? first.column : 0;
    int end = logical_width(engine, row);
    if (row == last.row && last.column + 1 < end) {
      end = last.column + 1;
    }
    bool wrapped = row < last.row && continued(engine, row + 1);
    // Cells that were never written, or erased, do not separate a wrapped line.
    VTermScreenCell cell = {0};
    while (wrapped && end > begin && !cell.chars[0] && !cell.chars[1]) {
      get_cell(engine, (Point){row, end - 1}, &cell);
      end -= !cell.chars[0] && !cell.chars[1];
    }
    zx_value line =
        html ? html_line(engine, row, begin, end, wrapped) : ascii_history(engine, row);
    if (zxv_is_string(line)) {
      if (!html && wrapped) {
        line = pad_end(line, end);
      }
      if (!html && (begin || end < zxv_length(line))) {
        line = zxv_units(line, begin, end - begin);
      }
    } else {
      line = zxv_string("");
      for (int column = begin; column < end; column++) {
        get_cell(engine, (Point){row, column}, &cell);
        int tab = tab_columns(engine, (Point){row, column}, &cell);
        line = zxv_concat(line, tab ? zxv_string("\t") : cell_text(&cell));
        column += tab ? tab - 1 : 0;
      }
    }
    if (!wrapped) {
      size_t length = (size_t)zxv_length(line);
      while (length && zxv_char_code(line, length - 1) == ' ') {
        length--;
      }
      if (length < zxv_length(line)) {
        line = zxv_units(line, 0, length);
      }
      if (row < last.row) {
        line = zxv_concat(line, zxv_string("\n"));
      }
    }
    zxv_set(lines, zxv_number(row - start), line);
  }
  zx_value contents = zxv_join_items(lines, zxv_string(""));
  return html ? zxv_concat(zxv_concat(zxv_string("<pre>"), contents),
                           zxv_string("</pre>"))
              : contents;
}

zx_value terminal_engine_selection(int id) {
  return selection_text(id, false);
}

zx_value terminal_engine_selection_html(int id) {
  return selection_text(id, true);
}

// Regex spans are UTF-8 byte offsets. Literal searches use ZX code units.
// Record the physical cell for every unit of a logical line. Single ASCII
// history rows can use their offsets directly, without allocating a map.
static Point search_point(zx_value cells, int row, int index) {
  if (!zxv_is_array(cells)) {
    return (Point){row, index};
  }
  int64_t offset = (int64_t)zxv_as_number(zxv_get(cells, zxv_number(index)));
  return (Point){row + (int)(offset / COLUMN_LIMIT), (int)(offset % COLUMN_LIMIT)};
}

static int search_rows(Engine *engine, zx_value needle, int direction, bool sensitive,
                       bool whole, bool wrap, bool restart, ZxRegex *pattern,
                       bool legacy) {
  int oldest = engine->alternate ? 0 : -engine->history_count;
  int count = engine->rows - oldest;
  Point first, last;
  ordered(engine, &first, &last);
  bool resume =
      !restart && engine->selected && first.row >= oldest && last.row < engine->rows;
  int origin = resume          ? (direction < 0 ? first.row : last.row)
               : legacy        ? -engine->offset
               : direction < 0 ? engine->rows - 1
                               : oldest;
  int row = origin;
  // Visit each logical line once, then revisit the unrestricted origin on wrap.
  for (long long remaining = count; remaining > 0 || (!remaining && resume && wrap);) {
    if (row < oldest || row >= engine->rows) {
      if (!wrap) {
        break;
      }
      row = direction < 0 ? engine->rows - 1 : oldest;
    }
    int head = row, tail = row;
    while (head > oldest && continued(engine, head)) {
      head--;
    }
    while (tail + 1 < engine->rows && continued(engine, tail + 1)) {
      tail++;
    }
    bool initial = remaining == count;
    remaining -= tail - head + 1;
    row = direction < 0 ? head - 1 : tail + 1;
    zx_value text = head == tail ? ascii_history(engine, head) : zxv_null();
    zx_value cells = zxv_null();
    if (zxv_is_string(text)) {
      if (zxv_char_code(needle, zxv_length(needle) - 1) == ' ') {
        text = pad_end(text, row_width(engine, head));
      }
      if (!sensitive) {
        text = zxv_method0(text, "toLowerCase");
      }
    } else {
      zx_value lines = zxv_array();
      cells = zxv_array();
      int units = 0;
      for (int line = head; line <= tail; line++) {
        int width = logical_width(engine, line);
        zx_value fragment = zxv_string("");
        for (int column = 0; column < width; column++) {
          VTermScreenCell cell;
          get_cell(engine, (Point){line, column}, &cell);
          zx_value part = cell_text(&cell);
          if (!sensitive) {
            part = zxv_method0(part, "toLowerCase");
          }
          fragment = zxv_concat(fragment, part);
          for (int at = 0; at < zxv_length(part); at++) {
            if (units == 1 << 20) {
              return -2;
            }
            zxv_set(cells, zxv_number(units++),
                    zxv_number((double)(line - head) * COLUMN_LIMIT + column));
          }
        }
        zxv_set(lines, zxv_number(line - head), fragment);
      }
      text = zxv_join_items(lines, zxv_string(""));
    }
    size_t length = (size_t)zxv_length(text);
    char *bytes = NULL;
    if (pattern) {
      while (length && zxv_char_code(text, length - 1) == ' ') {
        length--;
      }
      bytes = zxv_utf8(zxv_units(text, 0, length));
      if (!bytes) {
        return -2;
      }
      length = strlen(bytes);
    }
    Point found = {0, -1}, through = {0, -1};
    size_t cursor = 0, byte = 0;
    int unit = 0;
    while (cursor < length) {
      int start, end;
      if (pattern) {
        ZxRegexMatch match;
        if (!zx_regex_search(pattern, bytes, length, cursor, 0, 0, &match)) {
          if (match.error != ZX_REGEX_OK) {
            free(bytes);
            return -2;
          }
          break;
        }
        if (match.end[0] <= match.start[0]) {
          cursor = (size_t)match.start[0];
          if (cursor >= length) {
            break;
          }
          zx_regex_read(bytes, length, &cursor, ZX_REGEX_UTF8);
          continue;
        }
        while (byte < (size_t)match.start[0]) {
          unit += zx_regex_read(bytes, length, &byte, ZX_REGEX_UTF8) > 0xffff ? 2 : 1;
        }
        start = unit;
        while (byte < (size_t)match.end[0]) {
          unit += zx_regex_read(bytes, length, &byte, ZX_REGEX_UTF8) > 0xffff ? 2 : 1;
        }
        end = unit - 1;
        cursor = byte;
      } else {
        start = (int)zxv_find(text, needle, cursor);
        if (start < 0) {
          break;
        }
        end = start + (int)zxv_length(needle) - 1;
        cursor = (size_t)end + 1;
      }
      Point from = search_point(cells, head, start);
      Point to = search_point(cells, head, end);
      if (zxv_is_array(cells) && to.column + 1 < row_width(engine, to.row)) {
        VTermScreenCell cell;
        get_cell(engine, to, &cell);
        if (cell.width == 2) {
          to.column++;
        }
      }
      if (resume && initial &&
          (direction < 0 ? !before(to, first) : !before(last, from))) {
        continue;
      }
      Point left = from, right = to;
      if (whole && ((previous_logical_cell(engine, &left) &&
                     word_class(engine, left, false) == 1) ||
                    (next_logical_cell(engine, &right) &&
                     word_class(engine, right, false) == 1))) {
        continue;
      }
      found = from;
      through = to;
      if (direction > 0) {
        break;
      }
    }
    free(bytes);
    if (found.column >= 0) {
      engine->anchor = found;
      engine->caret = through;
      engine->selected = true;
      engine->offset = found.row < 0 ? -found.row : 0;
      all_dirty(engine);
      return 1;
    }
  }
  return 0;
}

int terminal_engine_search(int id, zx_value query, int direction, zx_value options) {
  Engine *engine = lookup(id);
  if (!engine || !zxv_is_string(query) || !zxv_length(query) ||
      zxv_length(query) > 4096 || (direction != -1 && direction != 1)) {
    return 0;
  }
  bool legacy = zxv_equal(options, zxv_null());
  zx_value folded = zxv_method0(query, "toLowerCase");
  bool sensitive = legacy ? !zxv_equal(query, folded)
                          : zxv_truth(zxv_get(options, zxv_string("matchCase")));
  bool whole = !legacy && zxv_truth(zxv_get(options, zxv_string("wholeWord")));
  bool wrap =
      legacy || !zxv_equal(zxv_get(options, zxv_string("wrap")), zxv_boolean(false));
  bool restart = !legacy && zxv_truth(zxv_get(options, zxv_string("restart")));
  ZxRegex *pattern = NULL;
  if (!legacy && zxv_truth(zxv_get(options, zxv_string("regex")))) {
    char *expression = zxv_utf8(query);
    if (!expression) {
      return -2;
    }
    int flags = ZX_REGEX_UTF8 | ZX_REGEX_UNICODE_CLASSES |
                (sensitive ? 0 : ZX_REGEX_IGNORECASE);
    ZxRegexError error;
    pattern = zx_regex_compile(expression, strlen(expression), flags, &error);
    free(expression);
    if (!pattern) {
      return error == ZX_REGEX_NO_MEMORY ? -2 : -1;
    }
  }
  int result = search_rows(engine, sensitive || pattern ? query : folded, direction,
                           sensitive || pattern, whole, wrap, restart, pattern, legacy);
  if (pattern) {
    zx_regex_free(pattern);
  }
  return result;
}

zx_value terminal_engine_find(int id, zx_value query, int direction) {
  return zxv_boolean(terminal_engine_search(id, query, direction, zxv_null()) == 1);
}

zx_value terminal_engine_mouse(int id, int row, int column, int mode, int button,
                               int modifiers) {
  Engine *engine = lookup(id);
  if (!engine || row < 0 || row >= engine->rows || column < 0 ||
      column >= engine->columns || modifiers < 0 || modifiers > VTERM_ALL_MODS_MASK ||
      mode < 0 || mode > 7 || button < 0 || button > 5) {
    return zxv_boolean(false);
  }
  if (!engine->mouse_mode || engine->offset || (modifiers & VTERM_MOD_SHIFT) ||
      (mode >= 3 && mode != 5)) {
    // A full-screen program has no history. Its lines move with the arrow keys.
    if (mode != 5 || !terminal_state_wheel_keys(engine->state)) {
      return zxv_boolean(false);
    }
    for (int i = 0; i < (engine->rows + 9) / 10; i++) {
      vterm_keyboard_key(engine->vt, button == 4 ? VTERM_KEY_UP : VTERM_KEY_DOWN, 0);
    }
    return zxv_boolean(true);
  }
  vterm_mouse_move(engine->vt, row, column, modifiers);
  if (mode != 1 && button) {
    vterm_mouse_button(engine->vt, button, mode != 2, modifiers);
  }
  return zxv_boolean(true);
}

zx_value terminal_engine_colors(int id, unsigned foreground, unsigned background,
                                zx_value ambiguous) {
  Engine *engine = lookup(id);
  if (!engine || foreground > 0xffffff || background > 0xffffff) {
    return zxv_boolean(false);
  }
  engine->profile_colors[COLOR_FOREGROUND] = foreground + 1;
  engine->profile_colors[COLOR_BACKGROUND] = background + 1;
  vterm_state_set_ambiguous_width(engine->state, zxv_truth(ambiguous));
  show_colors(engine);
  return zxv_boolean(true);
}

// What a program can ask for besides the text colors.
void terminal_engine_look(int id, unsigned cursor, unsigned selection,
                          unsigned selected_text, int cell_width, int cell_height) {
  Engine *engine = lookup(id);
  if (engine) {
    engine->profile_colors[COLOR_CURSOR] = cursor + 1;
    engine->profile_colors[COLOR_SELECTION] = selection + 1;
    engine->profile_colors[COLOR_SELECTED_TEXT] = selected_text + 1;
    engine->cell_width = cell_width;
    engine->cell_height = cell_height;
  }
}

void terminal_engine_focus(int id, bool focused) {
  Engine *engine = lookup(id);
  if (engine && engine->focus != (focused ? 1 : -1)) {
    engine->focus = focused ? 1 : -1;
    if (focused) {
      vterm_state_focus_in(engine->state);
    } else {
      vterm_state_focus_out(engine->state);
    }
  }
}

// The rows and columns that a program asked for, or null.
zx_value terminal_engine_take_size(int id) {
  Engine *engine = lookup(id);
  if (!engine || !engine->wanted_rows) {
    return zxv_null();
  }
  zx_value size = zxv_object();
  field(size, "rows", zxv_number(engine->wanted_rows));
  field(size, "columns", zxv_number(engine->wanted_columns));
  engine->wanted_rows = engine->wanted_columns = 0;
  return size;
}

static bool link_token_cell(Engine *engine, Point point, VTermScreenCell *cell) {
  get_cell(engine, point, cell);
  uint32_t ch = cell->chars[0];
  return ch > ' ' && (ch == UINT32_MAX || ch == 0x85 || !zx_text_is_space(ch));
}

zx_value terminal_engine_link(int id, int row, int column) {
  Engine *engine = lookup(id);
  if (!engine || row < 0 || row >= engine->rows || column < 0 ||
      column >= engine->columns) {
    return zxv_null();
  }
  Point point = {row - engine->offset, column};
  VTermScreenCell cell;
  get_cell(engine, point, &cell);
  if (cell.hyperlink && cell.hyperlink <= (uint32_t)engine->link_count) {
    return zxv_string(engine->links[cell.hyperlink - 1]);
  }
  while (cell.chars[0] == UINT32_MAX && point.column > 0) {
    get_cell(engine, (Point){point.row, --point.column}, &cell);
  }
  if (engine->ignore_urls || !link_token_cell(engine, point, &cell)) {
    return zxv_null();
  }
  Point start = point, previous = point;
  size_t cells = 0;
  while (previous_logical_cell(engine, &previous) &&
         link_token_cell(engine, previous, &cell)) {
    if (++cells == 8192) {
      return zxv_null();
    }
    start = previous;
  }
  zx_value token = zxv_string("");
  size_t pointer = 0, byte_length = 0;
  get_cell(engine, start, &cell);
  do {
    if (start.row == point.row && start.column == point.column) {
      pointer = (size_t)zxv_length(token);
    }
    token = zxv_concat(token, cell_text(&cell));
    for (int i = 0;
         i < VTERM_MAX_CHARS_PER_CELL && cell.chars[i] && cell.chars[i] != UINT32_MAX;
         i++) {
      uint32_t ch = cell.chars[i];
      byte_length += ch < 0x80 ? 1 : ch < 0x800 ? 2 : ch < 0x10000 ? 3 : 4;
    }
    if (byte_length >= 8192) {
      return zxv_null();
    }
  } while (next_logical_cell(engine, &start) && link_token_cell(engine, start, &cell));

  int scheme = -1, scheme_length = 0;
  for (size_t at = 0; at <= pointer; at++) {
    zx_value suffix = zxv_units_after(token, at);
    if (zxv_starts_with(suffix, zxv_string("https://"))) {
      scheme = (int)at;
      scheme_length = 8;
      break;
    }
    if (zxv_starts_with(suffix, zxv_string("http://"))) {
      scheme = (int)at;
      scheme_length = 7;
      break;
    }
  }
  if (scheme >= 0) {
    size_t stop = (size_t)scheme + scheme_length;
    int parentheses = 0;
    while (stop < zxv_length(token)) {
      unsigned ch = (unsigned)zxv_char_code(token, stop);
      if (ch < 128 && strchr("<>\"'`\\", (int)ch)) {
        break;
      }
      if ((ch == '*' || ch == '_') && zxv_char_code(token, stop + 1) == ch) {
        break;
      }
      if (ch == '(') {
        parentheses++;
      } else if (ch == ')' && parentheses-- == 0) {
        break;
      }
      stop++;
    }
    while (stop > (size_t)scheme + scheme_length &&
           strchr(".,;", (int)zxv_char_code(token, stop - 1))) {
      stop--;
    }
    if (stop > (size_t)scheme + scheme_length && pointer < stop) {
      return zxv_units(token, scheme, stop - scheme);
    }
    return zxv_null();
  }
  size_t from = pointer, to = pointer;
  while (from) {
    unsigned c = (unsigned)zxv_char_code(token, from - 1);
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c < 128 && strchr("._%+-@", (int)c)))) {
      break;
    }
    from--;
  }
  while (to < zxv_length(token)) {
    unsigned c = (unsigned)zxv_char_code(token, to);
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c < 128 && strchr("._%+-@", (int)c)))) {
      break;
    }
    to++;
  }
  zx_value email = zxv_units(token, from, to - from);
  double at = zxv_find(email, zxv_string("@"), 0);
  double dot = zxv_find_last(email, zxv_string("."), zxv_length(email));
  if (at > 0 && dot > at + 1 && dot + 1 < zxv_length(email) &&
      zxv_find_last(email, zxv_string("@"), zxv_length(email)) == at) {
    return zxv_concat(zxv_string("mailto:"), email);
  }
  return zxv_null();
}

// Keep the session's idle path independent of the title and output sizes.
bool terminal_engine_dirty(int id) {
  Engine *engine = lookup(id);
  return engine && engine->dirty_any;
}

bool terminal_engine_has_output(int id) {
  Engine *engine = lookup(id);
  return engine && engine->output_length;
}

zx_value terminal_engine_info(int id) {
  Engine *engine = lookup(id);
  if (!engine) {
    return zxv_null();
  }
  zx_value info = zxv_object();
  field(info, "clipboardRequested", zxv_boolean(engine->clipboard_query != 0));
  field(info, "title", zxv_string(engine->title));
  field(info, "rows", zxv_number(engine->rows));
  field(info, "columns", zxv_number(engine->columns));
  field(info, "offset", zxv_number(engine->offset));
  field(info, "failed", zxv_boolean(engine->failed));
  field(info, "pending", zxv_number(engine->output_length));
  field(info, "dirty", zxv_boolean(engine->dirty_any));
  return info;
}

void terminal_engine_redraw(int id) {
  Engine *engine = lookup(id);
  if (engine) {
    all_dirty(engine);
  }
}

zx_value terminal_engine_raw(int id, zx_value bytes) {
  Engine *engine = lookup(id);
  if (!engine || engine->failed || !byte_array(bytes, 65536) ||
      zxv_length(bytes) + engine->output_length > OUTPUT_LIMIT) {
    return zxv_boolean(false);
  }
  size_t length = (size_t)zxv_length(bytes);
  unsigned char *buffer = malloc(length ? length : 1);
  if (!buffer) {
    return zxv_boolean(false);
  }
  for (size_t i = 0; i < length; i++) {
    buffer[i] = (unsigned char)zxv_as_number(zxv_get(bytes, zxv_number(i)));
  }
  output((const char *)buffer, length, engine);
  free(buffer);
  return zxv_boolean(!engine->failed);
}

#include "paint.h"

zx_value terminal_utf8(zx_value text) {
  return zxv_is_string(text) ? zx_text_utf8_bytes(text) : zxv_null();
}

static int selection_set(VTermSelectionMask mask, VTermStringFragment fragment,
                         void *user) {
  Engine *engine = user;
  if (!(mask & (VTERM_SELECTION_CLIPBOARD | VTERM_SELECTION_SELECT))) {
    return 0;
  }
  if (fragment.initial) {
    engine->clipboard_length = 0;
  }
  if (engine->clipboard_length > 1024 * 1024 ||
      fragment.len > 1024 * 1024 - engine->clipboard_length) {
    engine->clipboard_length = 1024 * 1024 + 1;
    return 0;
  }
  char *buffer =
      realloc(engine->clipboard, engine->clipboard_length + fragment.len + 1);
  if (!buffer) {
    engine->failed = true;
    return 0;
  }
  engine->clipboard = buffer;
  if (fragment.len) {
    memcpy(buffer + engine->clipboard_length, fragment.str, fragment.len);
  }
  engine->clipboard_length += fragment.len;
  buffer[engine->clipboard_length] = 0;
  if (fragment.final) {
    engine->clipboard_pending = true;
  }
  return 1;
}

static int selection_query(VTermSelectionMask mask, void *user) {
  Engine *engine = user;
  engine->clipboard_query = mask;
  return 1;
}

zx_value terminal_engine_take_clipboard(int id) {
  Engine *engine = lookup(id);
  if (!engine || !engine->clipboard_pending) {
    return zxv_null();
  }
  engine->clipboard_pending = false;
  return zxv_string(engine->clipboard ? engine->clipboard : "");
}

zx_value terminal_engine_reply_clipboard(int id, zx_value bytes) {
  Engine *engine = lookup(id);
  if (!engine || !engine->clipboard_query || !byte_array(bytes, 1024 * 1024)) {
    return zxv_boolean(false);
  }
  size_t length = (size_t)zxv_length(bytes);
  char *buffer = malloc(length ? length : 1);
  if (!buffer) {
    return zxv_boolean(false);
  }
  for (size_t i = 0; i < length; i++) {
    buffer[i] = (char)zxv_as_number(zxv_get(bytes, zxv_number(i)));
  }
  vterm_state_send_selection(
      engine->state, engine->clipboard_query,
      (VTermStringFragment){.str = buffer, .len = length, .initial = 1, .final = 1});
  free(buffer);
  engine->clipboard_query = 0;
  return zxv_boolean(!engine->failed);
}

VTerm *terminal_engine_vt(int id) {
  Engine *engine = lookup(id);
  return engine ? engine->vt : NULL;
}

int terminal_engine_base(int id) {
  Engine *engine = lookup(id);
  return engine && !engine->alternate ? engine->history_count : 0;
}

int terminal_engine_trimmed(int id) {
  Engine *engine = lookup(id);
  return engine ? engine->trimmed : 0;
}

int terminal_engine_offset(int id) {
  Engine *engine = lookup(id);
  return engine ? engine->offset : 0;
}

void terminal_engine_row_versions(int id, uint64_t versions[TERMINAL_ROW_LIMIT]) {
  Engine *engine = lookup(id);
  if (!engine) {
    return;
  }
  // Low-level clients can also edit the screen outside terminal_engine_feed.
  vterm_screen_flush_damage(engine->screen);
  for (int y = 0; y < engine->rows; y++) {
    int row = y - engine->offset;
    uint64_t *version;
    if (row < 0) {
      int at = (engine->history_start + engine->history_count + row) %
               engine->history_capacity;
      version = &engine->history[at].version;
    } else {
      version = &engine->versions[row];
    }
    if (!*version) {
      *version = ++engine->last_version;
    }
    versions[y] = *version;
  }
  engine->row_change.end_row = engine->offset ? -1 : 0;
}

bool terminal_engine_row_change(int id, uint64_t *latest, VTermRect *change) {
  Engine *engine = lookup(id);
  if (!engine || !*latest || *latest != engine->last_version || engine->offset) {
    return false;
  }
  vterm_screen_flush_damage(engine->screen);
  if (engine->row_change.end_row < 0) {
    return false;
  }
  *change = engine->row_change;
  if (change->end_row) {
    *latest = ++engine->last_version;
    engine->versions[change->start_row] = *latest;
    engine->row_change.end_row = 0;
  }
  return true;
}

bool terminal_engine_wrapped(int id, int row) {
  Engine *engine = lookup(id);
  int relative = row - terminal_engine_base(id);
  return engine && relative >= -engine->history_count && relative < engine->rows &&
         continued(engine, relative);
}

void terminal_engine_cell(int id, int row, int column, VTermScreenCell *cell) {
  Engine *engine = lookup(id);
  if (engine) {
    get_cell(engine, (Point){row - terminal_engine_base(id), column}, cell);
  }
}

const VTermScreenCell *terminal_engine_row(int id, int row, VTermScreenCell *buffer,
                                           int columns) {
  Engine *engine = lookup(id);
  if (!engine || !buffer || columns != engine->columns || row < 0) {
    return NULL;
  }
  int relative = row - terminal_engine_base(id);
  return relative < engine->rows ? paint_row(engine, relative, buffer) : NULL;
}

zx_value terminal_engine_text(const VTermScreenCell *cell) {
  return cell->chars[0] ? cell_text(cell) : zxv_string("");
}

void terminal_engine_clear_history(int id) {
  Engine *engine = lookup(id);
  if (engine) {
    clear_history(engine);
  }
}

bool terminal_engine_selected_range(int id, int *first, int *last) {
  Engine *engine = lookup(id);
  if (!engine || !engine->selected) {
    return false;
  }
  int base = terminal_engine_base(id);
  int a = (engine->anchor.row + base) * engine->columns + engine->anchor.column;
  int b = (engine->caret.row + base) * engine->columns + engine->caret.column;
  *first = a < b ? a : b;
  *last = (a < b ? b : a) + 1;
  return true;
}

void terminal_engine_range(int id, int first, int last) {
  Engine *engine = lookup(id);
  if (!engine) {
    return;
  }
  int base = terminal_engine_base(id);
  engine->selected = first >= 0 && last > first;
  engine->selecting = false;
  if (engine->selected) {
    engine->anchor = (Point){first / engine->columns - base, first % engine->columns};
    engine->caret =
        (Point){(last - 1) / engine->columns - base, (last - 1) % engine->columns};
  }
  all_dirty(engine);
}

void terminal_engine_suppress_history(int id, bool suppress) {
  Engine *engine = lookup(id);
  if (engine) {
    engine->suppress_history = suppress;
  }
}
