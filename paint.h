/* Portable terminal presentation. Included after the engine's cell helpers;
 * only pixel rectangles and shaped-text requests leave the image. */
#include "commands.h"

typedef struct {
  int width, height, cw, ch, shape;
  uint32_t cursor, selection_fg, selection_bg;
  bool blink, bold, monospace;
  int text_x;
  int bold_color, cursor_text; /* Negative without a color of their own. */
  bool bold_bright, blink_text;
  int line;  /* The thickness of light box lines. */
  int decor; /* The thickness of the lines below, over and through text. */
  int underline, doubled, wave, link, strike, overline; /* Their first rows. */
} TerminalPaint;

static int paint_number(zx_value options, const char *name, int low, int high) {
  zx_value value = zxv_get(options, zxv_string(name));
  double number = zxv_as_number(value);
  return zxv_is_number(value) && number >= low && number <= high &&
                 number == (int)number
             ? (int)number
             : -1;
}

/* DETAIL is the weight of a text or the opacity of a rectangle. */
static void paint_command(zx_value commands, TerminalPaintOperation operation, int x,
                          int y, int width, int height, unsigned color, int detail,
                          bool italic, zx_value text) {
  zx_value command = zxv_array();
  int values[] = {operation, x, y, width, height, (int)color, detail};
  int count = operation == TERMINAL_PAINT_BACKGROUND ? 6 : 7;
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
  paint_command(commands, TERMINAL_PAINT_RECT, x, y, width, height, color, 255, false,
                zxv_null());
}

#include "boxes.h"

static bool paint_cursor(Engine *engine, int row, int column, bool blink) {
  return !engine->offset && engine->cursor_visible &&
         (!engine->cursor_blink || blink) && engine->cursor.row == row &&
         engine->cursor.col == column;
}

static void paint_background(zx_value commands, Engine *engine, int y, int width,
                             int height) {
  // One more than the color of the program, or zero for the profile's background.
  paint_command(commands, TERMINAL_PAINT_BACKGROUND, 0, y, width, height,
                engine->program_colors[COLOR_BACKGROUND], 0, false, zxv_null());
}

/* A wave with one period per cell, from the two arcs of a circle. Each column of
 * pixels covers its first and last row only partly. TOP_ROW
 * is where it starts in a high cell. It stays inside its row, which is redrawn
 * alone. */
static void paint_wave(zx_value commands, unsigned color, int x, int y, int width,
                       int height, int top_row, int thickness) {
  double radius = width * sqrt(2) / 4;
  double tall = 2 * (radius - width / 4.0) + thickness;
  double middle = top_row + (ceil(tall) + 1) / 2;
  middle = middle < height - tall / 2 ? middle : height - tall / 2;
  for (int i = 0; i < width; i++) {
    double at = i + 0.5,
           across = at < width / 2.0 ? at - width / 4.0 : at - width * 3 / 4.0;
    double down = sqrt(radius * radius - across * across);
    double rise = down - width / 4.0, half = thickness * radius / down / 2;
    double center = middle + (at < width / 2.0 ? -rise : rise);
    double top = center - half, bottom = center + half;
    for (int row = (int)floor(top); row < bottom && row < height; row++) {
      double cover = (bottom < row + 1 ? bottom : row + 1) - (top > row ? top : row);
      if (row >= 0) {
        paint_command(commands, TERMINAL_PAINT_RECT, x + i, y + row, 1, 1, color,
                      (int)(cover * 255 + 0.5), false, zxv_null());
      }
    }
  }
}

static void paint_underline(const TerminalPaint *paint, zx_value commands, int style,
                            unsigned color, int x, int y, int cells) {
  int cw = paint->cw, width = cw * cells, line = paint->decor;
  int top = y + (style == VTERM_UNDERLINE_DOUBLE ? paint->doubled : paint->underline);
  if (style == VTERM_UNDERLINE_CURLY) {
    for (int i = 0; i < cells; i++) {
      paint_wave(commands, color, x + i * cw, y, cw, paint->ch, paint->wave, line);
    }
  } else if (style == VTERM_UNDERLINE_DOTTED) {
    int dots = cw / (2 * line) > 0 ? cw / (2 * line) : 1;
    for (int i = 0; i < dots * cells; i++) {
      paint_rect(commands, color, x + i * cw / dots, top, line, line);
    }
  } else if (style == VTERM_UNDERLINE_DASHED) {
    for (int i = 0; i < cells; i++) {
      int end = cw / 2 + 1 - cw / 4;
      paint_rect(commands, color, x + i * cw, top, cw / 4, line);
      paint_rect(commands, color, x + (i + 1) * cw - end, top, end, line);
    }
  } else {
    paint_rect(commands, color, x, top, width, line);
    if (style == VTERM_UNDERLINE_DOUBLE) {
      paint_rect(commands, color, x, top + 2 * line, width, line);
    }
  }
}

// Two dots per cell on the last row of the font mark a hyperlink.
static void paint_link(const TerminalPaint *paint, zx_value commands, unsigned color,
                       int x, int y, int cells) {
  int cw = paint->cw, size = (cw + 4) / 8 > 1 ? (cw + 4) / 8 : 1;
  y += paint->link;
  for (int i = 0; i < cells; i++) {
    paint_rect(commands, color, x + i * cw + (cw + 4) / 8, y, size, 1);
    paint_rect(commands, color, x + i * cw + (cw * 5 + 4) / 8, y, size, 1);
  }
}

/* The displayed text color. KNOWN is the result for palette entry INDEX. Faint
 * text is dimmed afterwards. */
static unsigned paint_foreground(Engine *engine, const TerminalPaint *paint,
                                 const VTermScreenCell *cell, int index,
                                 unsigned known) {
  VTermColor color = cell->fg;
  if (cell->attrs.bold && VTERM_COLOR_IS_DEFAULT_FG(&color) && paint->bold_color >= 0) {
    return (unsigned)paint->bold_color;
  }
  if (cell->attrs.bold && paint->bold_bright && VTERM_COLOR_IS_INDEXED(&color) &&
      color.indexed.idx < 8 && color.indexed.idx != index) {
    color.indexed.idx += 8;
    return rgb(engine, &color);
  }
  return resolve_rgb(engine, &color, index, known);
}

static bool paint_plain(const VTermScreenCell *cell, int column, int cursor) {
  uint32_t code = cell->chars[0];
  return code >= 32 && code <= 126 && column != cursor && cell->width == 1 &&
         !cell->chars[1] && !cell->hyperlink && !cell->attrs.reverse &&
         !cell->attrs.conceal && !cell->attrs.underline && !cell->attrs.strike &&
         !cell->attrs.overline && !cell->attrs.blink;
}

static int paint_run(Engine *engine, const TerminalPaint *paint,
                     const VTermScreenCell *cells, int row, int column, int cursor,
                     int end, bool highlight, zx_value commands) {
  const VTermScreenCell *first = &cells[column];
  if (!paint->monospace || !paint_plain(first, column, cursor)) {
    return 0;
  }
  unsigned fg = paint_foreground(engine, paint, first, -1, 0);
  unsigned bg = rgb(engine, &first->bg);
  // Resolve a repeated palette index once per run. Other indices and direct
  // colors can still join the run when their displayed colors agree.
  int fg_index = VTERM_COLOR_IS_INDEXED(&first->fg) ? first->fg.indexed.idx : -1;
  int bg_index = VTERM_COLOR_IS_INDEXED(&first->bg) ? first->bg.indexed.idx : -1;
  bool default_bg = VTERM_COLOR_IS_DEFAULT_BG(&first->bg);
  bool bold = first->attrs.bold, italic = first->attrs.italic;
  bool faint = first->attrs.faint;
  // Plain cells are already single ASCII scalars. Build the ZX string
  // directly, without encoding a temporary byte buffer and decoding it again.
  zx_value letters = zxv_array();
  zxv_set(letters, zxv_number(0), zxv_char(first->chars[0]));
  int count = 1;
  for (int col = column + 1; col < end; col++) {
    const VTermScreenCell *cell = &cells[col];
    if (!paint_plain(cell, col, cursor) || cell->attrs.bold != bold ||
        cell->attrs.italic != italic || cell->attrs.faint != faint ||
        VTERM_COLOR_IS_DEFAULT_BG(&cell->bg) != default_bg ||
        paint_foreground(engine, paint, cell, fg_index, fg) != fg ||
        resolve_rgb(engine, &cell->bg, bg_index, bg) != bg) {
      break;
    }
    zxv_set(letters, zxv_number(count), zxv_char(cell->chars[0]));
    count++;
  }
  if (count < 2) {
    return 0;
  }
  int x = paint->text_x + column * paint->cw, y = 4 + row * paint->ch;
  fg = faint ? faint_color(fg) : fg;
  if (highlight) {
    fg = paint->selection_fg;
    bg = paint->selection_bg;
    default_bg = false;
  }
  if (!default_bg) {
    paint_rect(commands, bg, x, y, count * paint->cw, paint->ch);
  }
  paint_command(commands, TERMINAL_PAINT_TEXT, x, y, count * paint->cw, paint->ch, fg,
                bold && paint->bold ? 700 : 400, italic,
                zxv_join_items(letters, zxv_string("")));
  return count;
}

static void paint_cell(Engine *engine, const TerminalPaint *paint,
                       const VTermScreenCell *cell, int row, int column,
                       zx_value commands) {
  if (cell->chars[0] == UINT32_MAX) {
    return;
  }
  int x = paint->text_x + column * paint->cw, y = 4 + row * paint->ch;
  int cells = cell->width > 0 ? cell->width : 1;
  int width = paint->cw * cells, height = paint->ch;
  unsigned fg = paint_foreground(engine, paint, cell, -1, 0);
  fg = cell->attrs.faint ? faint_color(fg) : fg;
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
    fg = paint->cursor_text < 0 ? bg : (unsigned)paint->cursor_text;
    bg = paint->cursor;
    opaque = true;
  }
  if (opaque) {
    paint_rect(commands, bg, x, y, width, height);
  }
  bool shown = !cell->attrs.conceal && (!cell->attrs.blink || paint->blink_text);
  if (cell->chars[0] && cell->chars[0] != ' ' && shown &&
      (cell->chars[1] ||
       !paint_box(commands, cell->chars[0], fg, x, y, width, height, paint->line))) {
    paint_command(commands, TERMINAL_PAINT_TEXT, x, y, width, height, fg,
                  cell->attrs.bold && paint->bold ? 700 : 400, cell->attrs.italic,
                  cell_text(cell));
  }
  if (cell->attrs.underline && shown) {
    unsigned color = fg;
    if (cell->attrs.underline_color) {
      VTermColor own;
      vterm_underline_rgb(cell->attrs.underline_color, &own);
      color = rgb(engine, &own);
    }
    paint_underline(paint, commands, cell->attrs.underline, color, x, y, cells);
  }
  if (cell->hyperlink && shown) {
    paint_link(paint, commands, fg, x, y, cells);
  }
  if (cell->attrs.strike && shown) {
    paint_rect(commands, fg, x, y + paint->strike, width, paint->decor);
  }
  if (cell->attrs.overline && shown) {
    paint_rect(commands, fg, x, y + paint->overline, width, paint->decor);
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
    zx_value copy = zxv_range(command, 0, zxv_length(command));
    double y = zxv_as_number(zxv_get(command, zxv_number(2)));
    zxv_set(copy, zxv_number(2), zxv_number(y + dy));
    zxv_set(dest, zxv_number(zxv_length(dest)), copy);
  }
}

// Reuse shaped text commands when the selection crosses an entire row.
// A fill or decoration needs normal per-cell processing to retain its style.
static bool highlight_row(zx_value commands, zx_value cached,
                          const TerminalPaint *paint, int row, int columns) {
  for (size_t i = 0; i < zxv_length(cached); i++) {
    zx_value cmd = zxv_get(cached, zxv_number(i));
    if (zxv_as_number(zxv_get(cmd, zxv_number(0))) != TERMINAL_PAINT_TEXT) {
      return false;
    }
  }
  paint_rect(commands, paint->selection_bg, paint->text_x, 4 + row * paint->ch,
             columns * paint->cw, paint->ch);
  size_t start = zxv_length(commands);
  copy_commands(commands, cached, 0, row * paint->ch);
  for (size_t i = start; i < zxv_length(commands); i++) {
    zx_value cmd = zxv_get(commands, zxv_number(i));
    zxv_set(cmd, zxv_number(5), zxv_number(paint->selection_fg));
  }
  return true;
}

// The same pixel range drives painting and dragging. Keep the pointer's
// original distance from the top of the thumb, even outside the track.
static int scroll_thumb(Engine *engine, int height, int *top) {
  int history = engine->alternate ? 0 : engine->history_count;
  int length = (int)((long long)height * engine->rows / (history + engine->rows));
  if (length < 18) {
    length = height < 18 ? height : 18;
  }
  *top =
      history
          ? (int)((long long)(height - length) * (history - engine->offset) / history)
          : 0;
  return length;
}

bool terminal_engine_track(int id, int x, int y, int mode, int button) {
  Engine *engine = lookup(id);
  if (!engine || !engine->paint_ready || mode > 2) {
    return false;
  }
  bool on_track = engine->track_side < 0
                      ? x >= 0 && x < TERMINAL_TRACK_WIDTH
                      : engine->track_side > 0 &&
                            x >= engine->paint_width - TERMINAL_TRACK_WIDTH &&
                            x < engine->paint_width;
  if (!engine->dragging_thumb && (mode || button != 1 || !on_track)) {
    return false;
  }
  int top;
  int length = scroll_thumb(engine, engine->paint_height, &top);
  if (mode == 0 && button == 1) {
    engine->dragging_thumb = on_track;
    if (engine->dragging_thumb) {
      engine->thumb_grab = y >= top && y < top + length ? y - top : length / 2;
    }
  }
  if (!engine->dragging_thumb) {
    return false;
  }
  int travel = engine->paint_height - length;
  if (travel > 0 && !engine->alternate) {
    int pos = y - engine->thumb_grab;
    pos = pos < 0 ? 0 : pos > travel ? travel : pos;
    int offset =
        (int)(((long long)(travel - pos) * engine->history_count + travel / 2) /
              travel);
    if (offset != engine->offset) {
      zxv_truth(terminal_engine_scroll(id, offset - engine->offset));
    }
  }
  if (mode == 2) {
    engine->dragging_thumb = false;
  }
  return true;
}

static bool row_blinks(const VTermScreenCell *cells, int columns) {
  for (int col = 0; col < columns; col++) {
    if (cells[col].attrs.blink) {
      return true;
    }
  }
  return false;
}

// Blinking text changes twice a second. Only its own rows are drawn again.
static void damage_blinking(Engine *engine, VTermScreenCell *buffer) {
  for (int row = 0; row < engine->rows; row++) {
    const VTermScreenCell *cells = paint_row(engine, row - engine->offset, buffer);
    if (cells && row_blinks(cells, engine->columns)) {
      engine->dirty[row] = true;
      engine->painted[row] = zxv_null();
      engine->dirty_any = true;
    }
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
  // Colors that the program chose cover those of the profile.
  cursor = engine->program_colors[COLOR_CURSOR] ? (int)shown_color(engine, COLOR_CURSOR)
                                                : cursor;
  bg = engine->program_colors[COLOR_SELECTION]
           ? (int)shown_color(engine, COLOR_SELECTION)
           : bg;
  fg = engine->program_colors[COLOR_SELECTED_TEXT]
           ? (int)shown_color(engine, COLOR_SELECTED_TEXT)
           : fg;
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
  int side = !zxv_truth(zxv_get(options, zxv_string("scrollbar")))      ? 0
             : zxv_truth(zxv_get(options, zxv_string("scrollbarLeft"))) ? -1
                                                                        : 1;
  if (side != engine->track_side) {
    engine->track_side = side;
    engine->dragging_thumb = false;
    full = true;
  }
  TerminalPaint paint = {
      width,
      height,
      cw,
      ch,
      shape,
      (unsigned)cursor,
      (unsigned)fg,
      (unsigned)bg,
      blink,
      zxv_truth(zxv_get(options, zxv_string("allowBold"))),
      zxv_truth(zxv_get(options, zxv_string("monospace"))),
      6 + (side < 0 ? TERMINAL_TRACK_WIDTH : 0),
      paint_number(options, "boldColor", 0, 0xffffff),
      paint_number(options, "cursorForeground", 0, 0xffffff),
      zxv_truth(zxv_get(options, zxv_string("boldIsBright"))),
      !zxv_equal(zxv_get(options, zxv_string("textVisible")), zxv_boolean(0)),
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0};
  // Wider cells keep the lines of their font.
  int font = paint_number(options, "fontWidth", 1, 4096);
  font = font < 0 ? cw : font;
  paint.line = font / 5 > 1 ? font / 5 : 1;
  int font_height = paint_number(options, "fontHeight", 1, 4096);
  font_height = font_height < 0 ? ch : font_height;
  int ascent = paint_number(options, "fontAscent", 1, 4096);
  ascent = ascent < 0 ? font_height * 4 / 5 : ascent;
  int above = paint_number(options, "fontTop", 0, 4096);
  above = above < 0 ? 0 : above;
  int line = (font_height - ascent) / 2 < font_height / 14 ? (font_height - ascent) / 2
                                                           : font_height / 14;
  line = line < 1 ? 1 : line;
  int below = above + ascent + line;
  paint.decor = line;
  paint.underline = below < ch - line ? below : ch - line;
  paint.doubled = below < ch - 3 * line ? below : ch - 3 * line;
  paint.wave = below;
  paint.link = above + font_height - 1;
  paint.strike = above + ascent - font_height / 4;
  paint.overline = above;
  if (engine->paint_bold != paint.bold || engine->paint_monospace != paint.monospace ||
      engine->paint_cw != cw || engine->paint_ch != ch) {
    full = true;
  }
  VTermScreenCell *buffer = malloc((size_t)engine->columns * sizeof *buffer);
  if (!buffer) {
    engine->failed = true;
    return zxv_null();
  }
  if (!full && paint.blink_text != engine->paint_blink_text) {
    damage_blinking(engine, buffer);
  }
  if (!full && !engine->dirty_any) {
    free(buffer);
    engine->paint_blink = blink;
    engine->paint_blink_text = paint.blink_text;
    return zxv_null();
  }
  zx_value commands = zxv_array();
  if (full) {
    paint_background(commands, engine, 0, width, height);
  }
  Point first_selected, last_selected;
  ordered(engine, &first_selected, &last_selected);
  for (int row = 0; row < engine->rows; row++) {
    if (!full && !engine->dirty[row]) {
      continue;
    }
    if (!full) {
      paint_background(commands, engine, 4 + row * ch, width, ch);
    }
    // Split text runs at selection boundaries. Painting a highlighted range
    // costs one fill and one shaped run per style, not two commands per cell.
    int source = row - engine->offset;
    bool overlaps =
        engine->selected && source >= first_selected.row && source <= last_selected.row;
    int start = !overlaps                      ? engine->columns
                : source == first_selected.row ? first_selected.column
                                               : 0;
    int stop = !overlaps                     ? engine->columns
               : source == last_selected.row ? last_selected.column + 1
                                             : engine->columns;
    bool stable =
        !engine->offset && (!engine->cursor_visible || engine->cursor.row != row);
    if (stable && !full && start == 0 && stop == engine->columns &&
        zxv_is_array(engine->painted[row]) &&
        highlight_row(commands, engine->painted[row], &paint, row, engine->columns)) {
      engine->dirty[row] = false;
      continue;
    }
    bool reusable = stable && !overlaps;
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
          VTERM_COLOR_IS_DEFAULT_BG(&first.bg) && paint_plain(&first, 0, -1)) {
        unsigned ink = paint_foreground(engine, &paint, &first, -1, 0);
        paint_command(
            commands, TERMINAL_PAINT_TEXT, paint.text_x, 4 + row * ch,
            (int)zxv_length(line) * cw, ch, first.attrs.faint ? faint_color(ink) : ink,
            first.attrs.bold && paint.bold ? 700 : 400, first.attrs.italic, line);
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
      bool highlight = col >= start && col < stop;
      int end = col < start ? start : highlight ? stop : engine->columns;
      if (end > engine->columns) {
        end = engine->columns;
      }
      if (!cell->chars[0] && col != cursor && !cell->hyperlink &&
          VTERM_COLOR_IS_DEFAULT_BG(&cell->bg) && !cell->attrs.reverse &&
          !cell->attrs.underline && !cell->attrs.strike && !cell->attrs.overline) {
        int from = col++;
        if (highlight) {
          while (col < end && col != cursor && !cells[col].chars[0] &&
                 !cells[col].hyperlink && !cells[col].attrs.underline &&
                 !cells[col].attrs.strike && !cells[col].attrs.overline) {
            col++;
          }
          paint_rect(commands, paint.selection_bg, paint.text_x + from * cw,
                     4 + row * ch, (col - from) * cw, ch);
        }
        continue;
      }
      int count =
          paint_run(engine, &paint, cells, row, col, cursor, end, highlight, commands);
      if (count) {
        col += count;
      } else {
        paint_cell(engine, &paint, &cells[col], row, col, commands);
        col++;
      }
    }
    if (full || !overlaps) {
      engine->painted[row] = zxv_null();
    }
    if (reusable && zxv_length(commands) - first <= 16 &&
        !row_blinks(cells, engine->columns)) {
      engine->painted[row] = zxv_array();
      copy_commands(engine->painted[row], commands, first, -row * ch);
    }
    engine->dirty[row] = false;
  }
  free(buffer);
  if (zxv_length(commands) && side) {
    int top;
    int length = scroll_thumb(engine, height, &top);
    int left = side < 0 ? 0 : width - TERMINAL_TRACK_WIDTH;
    paint_rect(commands, 0xd8d8d8, left, 0, TERMINAL_TRACK_WIDTH, height);
    paint_rect(commands, 0x888888, left + 2, top, TERMINAL_TRACK_WIDTH - 4, length);
  } else if (zxv_length(commands) && engine->history_count && engine->offset &&
             !zxv_truth(zxv_get(options, zxv_string("hideIndicator")))) {
    int top;
    int length = scroll_thumb(engine, height, &top);
    paint_rect(commands, paint.selection_bg, width - 3, top, 3, length);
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
  engine->paint_blink_text = paint.blink_text;
  engine->dirty_any = false;
  return zxv_length(commands) ? commands : zxv_null();
}
