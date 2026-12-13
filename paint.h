/* Portable terminal presentation. Included after the engine's cell helpers;
 * only pixel rectangles and shaped-text requests leave the image. */
#include "commands.h"

typedef struct {
  int width, height, cw, ch, shape;
  uint32_t cursor, selection_fg, selection_bg;
  bool blink, bold, monospace;
} TerminalPaint;

static int paint_number(zx_value options, const char *name, int low, int high) {
  zx_value value = zxv_get(options, zxv_string(name));
  double number = zxv_as_number(value);
  return zxv_is_number(value) && number >= low && number <= high &&
                 number == (int)number
             ? (int)number
             : -1;
}

static void paint_command(zx_value commands, TerminalPaintOperation operation, int x,
                          int y, int width, int height, unsigned color, int weight,
                          bool italic, zx_value text) {
  zx_value command = zxv_array();
  int values[] = {operation, x, y, width, height, (int)color, weight};
  int count = operation == TERMINAL_PAINT_TEXT   ? 7
              : operation == TERMINAL_PAINT_RECT ? 6
                                                 : 5;
  for (int i = 0; i < count; i++) {
    zxv_set(command, zxv_number(i), zxv_number(values[i]));
  }
  if (operation == TERMINAL_PAINT_TEXT) {
    zxv_set(command, zxv_number(7), zxv_boolean(italic));
    zxv_set(command, zxv_number(8), text);
  }
  zxv_set(commands, zxv_number(zxv_length(commands)), command);
}

static void paint_rect(zx_value commands, unsigned color, int x, int y, int width,
                       int height) {
  paint_command(commands, TERMINAL_PAINT_RECT, x, y, width, height, color, 0, false,
                zxv_null());
}

static bool paint_cursor(Engine *engine, int row, int column, bool blink) {
  return !engine->offset && engine->cursor_visible &&
         (!engine->cursor_blink || blink) && engine->cursor.row == row &&
         engine->cursor.col == column;
}

static bool paint_plain(Engine *engine, const VTermScreenCell *cell, int row,
                        int column, int cursor) {
  uint32_t code = cell->chars[0];
  return code >= 32 && code <= 126 && column != cursor && cell->width == 1 &&
         !cell->chars[1] && !cell->hyperlink && !cell->attrs.reverse &&
         !cell->attrs.conceal && !cell->attrs.underline && !cell->attrs.strike &&
         !(engine->selected && selected(engine, (Point){row - engine->offset, column}));
}

static int paint_run(Engine *engine, const TerminalPaint *paint,
                     const VTermScreenCell *cells, int row, int column, int cursor,
                     zx_value commands) {
  const VTermScreenCell *first = &cells[column];
  if (!paint->monospace || !paint_plain(engine, first, row, column, cursor)) {
    return 0;
  }
  unsigned fg = rgb(engine, &first->fg), bg = rgb(engine, &first->bg);
  // Resolve a repeated palette index once per run. Other indices and direct
  // colors can still join the run when their displayed colors agree.
  int fg_index = VTERM_COLOR_IS_INDEXED(&first->fg) ? first->fg.indexed.idx : -1;
  int bg_index = VTERM_COLOR_IS_INDEXED(&first->bg) ? first->bg.indexed.idx : -1;
  bool default_bg = VTERM_COLOR_IS_DEFAULT_BG(&first->bg);
  bool bold = first->attrs.bold, italic = first->attrs.italic;
  // Plain cells are already single ASCII scalars. Build the ZX string
  // directly, without encoding a temporary byte buffer and decoding it again.
  zx_value letters = zxv_array();
  zxv_set(letters, zxv_number(0), zxv_char(first->chars[0]));
  int count = 1;
  for (int col = column + 1; col < engine->columns; col++) {
    const VTermScreenCell *cell = &cells[col];
    if (!paint_plain(engine, cell, row, col, cursor) || cell->attrs.bold != bold ||
        cell->attrs.italic != italic ||
        VTERM_COLOR_IS_DEFAULT_BG(&cell->bg) != default_bg ||
        resolve_rgb(engine, &cell->fg, fg_index, fg) != fg ||
        resolve_rgb(engine, &cell->bg, bg_index, bg) != bg) {
      break;
    }
    zxv_set(letters, zxv_number(count), zxv_char(cell->chars[0]));
    count++;
  }
  if (count < 2) {
    return 0;
  }
  int x = 6 + column * paint->cw, y = 4 + row * paint->ch;
  if (!default_bg) {
    paint_rect(commands, bg, x, y, count * paint->cw, paint->ch);
  }
  paint_command(commands, TERMINAL_PAINT_TEXT, x, y, count * paint->cw, paint->ch, fg,
                bold && paint->bold ? 700 : 400, italic,
                zxv_method1(letters, "join", zxv_string("")));
  return count;
}

static void paint_cell(Engine *engine, const TerminalPaint *paint,
                       const VTermScreenCell *cell, int row, int column,
                       zx_value commands) {
  if (cell->chars[0] == UINT32_MAX) {
    return;
  }
  int x = 6 + column * paint->cw, y = 4 + row * paint->ch;
  int width = paint->cw * (cell->width > 0 ? cell->width : 1), height = paint->ch;
  unsigned fg = cell->hyperlink ? 0x5a8fd8 : rgb(engine, &cell->fg);
  unsigned bg = rgb(engine, &cell->bg);
  bool opaque = !VTERM_COLOR_IS_DEFAULT_BG(&cell->bg);
  if (cell->attrs.reverse) {
    unsigned swap = fg;
    fg = bg;
    bg = swap;
    opaque = true;
  }
  Point point = {row - engine->offset, column};
  if (selected(engine, point) ||
      (cell->width == 2 && selected(engine, (Point){point.row, column + 1}))) {
    fg = paint->selection_fg;
    bg = paint->selection_bg;
    opaque = true;
  }
  bool cursor = paint_cursor(engine, row, column, paint->blink);
  int shape = engine->cursor_shape ? engine->cursor_shape : paint->shape;
  if (cursor && shape == VTERM_PROP_CURSORSHAPE_BLOCK) {
    fg = bg;
    bg = paint->cursor;
    opaque = true;
  }
  if (opaque) {
    paint_rect(commands, bg, x, y, width, height);
  }
  if (cell->chars[0] && cell->chars[0] != ' ' && !cell->attrs.conceal) {
    paint_command(commands, TERMINAL_PAINT_TEXT, x, y, width, height, fg,
                  cell->attrs.bold && paint->bold ? 700 : 400, cell->attrs.italic,
                  cell_text(cell));
  }
  if ((cell->attrs.underline || cell->hyperlink) && !cell->attrs.conceal) {
    paint_rect(commands, fg, x, y + height - 2, width, 1);
    if (cell->attrs.underline == VTERM_UNDERLINE_DOUBLE) {
      paint_rect(commands, fg, x, y + height - 4, width, 1);
    }
  }
  if (cell->attrs.strike && !cell->attrs.conceal) {
    paint_rect(commands, fg, x, y + height / 2, width, 1);
  }
  if (cursor && shape == VTERM_PROP_CURSORSHAPE_UNDERLINE) {
    paint_rect(commands, paint->cursor, x, y + height - 2, width, 2);
  } else if (cursor && shape == VTERM_PROP_CURSORSHAPE_BAR_LEFT) {
    paint_rect(commands, paint->cursor, x, y, 2, height);
  }
}

// A history line can predate a resize. Only its missing suffix needs the
// current default colors. Complete history rows are already immutable here.
static const VTermScreenCell *paint_row(Engine *engine, int row,
                                        VTermScreenCell *buffer) {
  if (row >= 0) {
    return vterm_screen_get_row(engine->screen, row, buffer, engine->columns) ? buffer
                                                                              : NULL;
  }
  int at =
      (engine->history_start + engine->history_count + row) % engine->history_capacity;
  const HistoryRow *line = &engine->history[at];
  if (!line->pen && line->columns >= engine->columns) {
    return line->cells;
  }
  copy_history(line, buffer,
               line->columns < engine->columns ? line->columns : engine->columns);
  for (int col = line->columns; col < engine->columns; col++) {
    get_cell(engine, (Point){row, col}, &buffer[col]);
  }
  return buffer;
}

/* Save short runs relative to the row, independently of the caller's mutable
 * frame. The background is always restored at its new pixel position. */
static void copy_commands(zx_value dest, zx_value source, size_t first, int dy) {
  size_t count = (size_t)zxv_length(source);
  for (size_t i = first; i < count; i++) {
    zx_value command = zxv_get(source, zxv_number(i));
    zx_value copy = zxv_method1(command, "slice", zxv_number(0));
    double y = zxv_as_number(zxv_get(command, zxv_number(2)));
    zxv_set(copy, zxv_number(2), zxv_number(y + dy));
    zxv_set(dest, zxv_number(zxv_length(dest)), copy);
  }
}

zx_value terminal_engine_paint(int id, zx_value options) {
  Engine *engine = lookup(id);
  int width = paint_number(options, "width", 1, 4096);
  int height = paint_number(options, "height", 1, 4096);
  int cw = paint_number(options, "cellWidth", 1, 4096);
  int ch = paint_number(options, "cellHeight", 1, 4096);
  int cursor = paint_number(options, "cursor", 0, 0xffffff);
  int fg = paint_number(options, "selectionForeground", 0, 0xffffff);
  int bg = paint_number(options, "selectionBackground", 0, 0xffffff);
  int shape = paint_number(options, "cursorShape", 1, 3);
  if (!engine || width < 0 || height < 0 || cw < 0 || ch < 0 || cursor < 0 || fg < 0 ||
      bg < 0 || shape < 0) {
    return zxv_null();
  }
  bool blink = zxv_truth(zxv_get(options, zxv_string("blink")));
  bool full = zxv_truth(zxv_get(options, zxv_string("full"))) || !engine->paint_ready ||
              width != engine->paint_width || height != engine->paint_height ||
              engine->rows != engine->paint_rows ||
              engine->columns != engine->paint_columns ||
              engine->offset != engine->paint_offset ||
              (engine->offset && engine->history_count != engine->paint_history);
  if (blink != engine->paint_blink && engine->cursor_visible && engine->cursor_blink &&
      !engine->offset) {
    engine->dirty[engine->cursor.row] = true;
    engine->dirty_any = true;
  }
  TerminalPaint paint = {width,
                         height,
                         cw,
                         ch,
                         shape,
                         (unsigned)cursor,
                         (unsigned)fg,
                         (unsigned)bg,
                         blink,
                         zxv_truth(zxv_get(options, zxv_string("allowBold"))),
                         zxv_truth(zxv_get(options, zxv_string("monospace")))};
  if (engine->paint_bold != paint.bold || engine->paint_monospace != paint.monospace ||
      engine->paint_cw != cw || engine->paint_ch != ch) {
    full = true;
  }
  if (!full && !engine->dirty_any) {
    engine->paint_blink = blink;
    return zxv_null();
  }
  zx_value commands = zxv_array();
  if (full) {
    paint_command(commands, TERMINAL_PAINT_BACKGROUND, 0, 0, width, height, 0, 0, false,
                  zxv_null());
  }
  VTermScreenCell *buffer = malloc((size_t)engine->columns * sizeof *buffer);
  if (!buffer) {
    engine->failed = true;
    return zxv_null();
  }
  for (int row = 0; row < engine->rows; row++) {
    if (!full && !engine->dirty[row]) {
      continue;
    }
    if (!full) {
      paint_command(commands, TERMINAL_PAINT_BACKGROUND, 0, 4 + row * ch, width, ch, 0,
                    0, false, zxv_null());
    }
    bool reusable = !engine->offset && !engine->selected && !engine->selecting &&
                    (!engine->cursor_visible || engine->cursor.row != row);
    if (reusable && !full && zxv_is_array(engine->painted[row])) {
      copy_commands(commands, engine->painted[row], 0, row * ch);
      engine->dirty[row] = false;
      continue;
    }
    if (reusable && !full && paint.monospace && zxv_is_string(engine->painted[row])) {
      zx_value line = engine->painted[row];
      VTermScreenCell first;
      if (zxv_length(line) >= 2 &&
          vterm_screen_get_cell(engine->screen, (VTermPos){row, 0}, &first) &&
          VTERM_COLOR_IS_DEFAULT_BG(&first.bg) &&
          paint_plain(engine, &first, row, 0, -1)) {
        paint_command(commands, TERMINAL_PAINT_TEXT, 6, 4 + row * ch,
                      (int)zxv_length(line) * cw, ch, rgb(engine, &first.fg),
                      first.attrs.bold && paint.bold ? 700 : 400, first.attrs.italic,
                      line);
        engine->dirty[row] = false;
        continue;
      }
    }
    size_t first = (size_t)zxv_length(commands);
    const VTermScreenCell *cells = paint_row(engine, row - engine->offset, buffer);
    if (!cells) {
      free(buffer);
      engine->failed = true;
      return zxv_null();
    }
    int cursor = !engine->offset && engine->cursor_visible && engine->cursor.row == row
                     ? engine->cursor.col
                     : -1;
    for (int col = 0; col < engine->columns;) {
      // The row background already covered undecorated empty cells.
      const VTermScreenCell *cell = &cells[col];
      if (!cell->chars[0] && !engine->selected && col != cursor && !cell->hyperlink &&
          VTERM_COLOR_IS_DEFAULT_BG(&cell->bg) && !cell->attrs.reverse &&
          !cell->attrs.underline && !cell->attrs.strike) {
        col++;
        continue;
      }
      int count = paint_run(engine, &paint, cells, row, col, cursor, commands);
      if (count) {
        col += count;
      } else {
        paint_cell(engine, &paint, &cells[col], row, col, commands);
        col++;
      }
    }
    engine->painted[row] = zxv_null();
    if (reusable && zxv_length(commands) - first <= 16) {
      engine->painted[row] = zxv_array();
      copy_commands(engine->painted[row], commands, first, -row * ch);
    }
    engine->dirty[row] = false;
  }
  free(buffer);
  if (zxv_length(commands) && engine->history_count && engine->offset) {
    int total = engine->history_count + engine->rows;
    int thumb = (int)((long long)height * engine->rows / total);
    thumb = thumb < 7 ? 7 : thumb;
    int start = (int)((long long)(height - thumb) *
                      (engine->history_count - engine->offset) / engine->history_count);
    paint_rect(commands, paint.selection_bg, width - 3, start, 3, thumb);
  }
  engine->paint_ready = true;
  engine->paint_cw = cw;
  engine->paint_ch = ch;
  engine->paint_bold = paint.bold;
  engine->paint_monospace = paint.monospace;
  engine->paint_width = width;
  engine->paint_height = height;
  engine->paint_rows = engine->rows;
  engine->paint_columns = engine->columns;
  engine->paint_offset = engine->offset;
  engine->paint_history = engine->history_count;
  engine->paint_blink = blink;
  engine->dirty_any = false;
  return zxv_length(commands) ? commands : zxv_null();
}
