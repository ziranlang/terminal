// xterm distinguishes the two indexed color encodings and extra renditions.
// The pinned VTermColor uses bits 0..2. Carry the additional metadata in its
// unused tag bits so insert, copy, history and reflow preserve it with the pen.
enum { PALETTE_256 = 8, DIM = 16, OVERLINE = 32 };

static int color_mode(VTermColor color) {
  if (color.type & VTERM_COLOR_DEFAULT_MASK) {
    return 0;
  }
  if (!VTERM_COLOR_IS_INDEXED(&color)) {
    return 3;
  }
  return color.type & PALETTE_256 || color.indexed.idx >= 16 ? 2 : 1;
}

static int color_number(VTermColor color) {
  int mode = color_mode(color);
  if (!mode) {
    return -1;
  }
  if (mode < 3) {
    return color.indexed.idx;
  }
  return (color.rgb.red << 16) | (color.rgb.green << 8) | color.rgb.blue;
}

static const char *cell_methods[] = {
    "getWidth",       "getChars",    "getCode",           "getFgColorMode",
    "getBgColorMode", "getFgColor",  "getBgColor",        "isBold",
    "isItalic",       "isDim",       "isUnderline",       "isBlink",
    "isInverse",      "isInvisible", "isStrikethrough",   "isOverline",
    "isFgRGB",        "isBgRGB",     "isFgPalette",       "isBgPalette",
    "isFgDefault",    "isBgDefault", "isAttributeDefault"};

static zx_value cell_method(zx_value context, zx_value args) {
  return u_at(u_get(u_at(context, 0), "_values"), u_int(context, 1));
}

static zx_value make_cell(VTermScreenCell *cell, zx_value reuse) {
  zx_value result = reuse;
  if (!u_is_object(result) || u_is_undefined(u_get(result, "_values"))) {
    result = zxv_object();
    for (size_t i = 0; i < u_count(cell_methods); i++) {
      u_set(result, cell_methods[i], u_bind(cell_method, result, i, 0));
    }
  }
  int fg = color_mode(cell->fg), bg = color_mode(cell->bg);
  zx_value text = terminal_engine_text(cell);
  int code = cell->chars[0] == UINT32_MAX ? 0 : (int)cell->chars[0];
  if (cell->chars[1] && u_length(text)) {
    code = u_code(text, u_length(text) - 1);
  }
  VTermScreenCellAttrs a = cell->attrs;
  int dim = cell->fg.type & DIM, over = cell->fg.type & OVERLINE;
  bool plain = !(a.bold || a.italic || a.underline || a.blink || a.reverse ||
                 a.conceal || a.strike || dim || over || fg || bg || cell->hyperlink);
  zx_value values = zxv_list(
      zxv_number(cell->chars[0] == UINT32_MAX ? 0 : cell->width), text,
      zxv_number(code), zxv_number(fg << 24), zxv_number(bg << 24),
      zxv_number(color_number(cell->fg)), zxv_number(color_number(cell->bg)),
      zxv_number(a.bold ? 0x8000000 : 0), zxv_number(a.italic ? 0x4000000 : 0),
      zxv_number(dim ? 0x8000000 : 0),
      zxv_number(cell->hyperlink || a.underline ? 1 : 0),
      zxv_number(a.blink ? 0x20000000 : 0), zxv_number(a.reverse ? 0x4000000 : 0),
      zxv_number(a.conceal ? 0x40000000 : 0), zxv_number(a.strike ? -2147483648.0 : 0),
      zxv_number(over ? 0x40000000 : 0), zxv_boolean(fg == 3), zxv_boolean(bg == 3),
      zxv_boolean(fg == 1 || fg == 2), zxv_boolean(bg == 1 || bg == 2),
      zxv_boolean(!fg), zxv_boolean(!bg), zxv_boolean(plain));
  u_set(result, "_values", values);
  return result;
}

// libvterm exposes only its active screen. Retain the visible normal rows
// across an alternate-screen visit. History remains owned by the engine.
static void save_normal(XTerm *t) {
  int rows = t->vt->rows, cols = t->vt->cols;
  t->normal = calloc(rows * cols, sizeof *t->normal);
  t->wrapped = calloc(rows, sizeof *t->wrapped);
  if (!t->normal || !t->wrapped) {
    zxv_throw(zxv_string("Cannot retain normal screen"));
  }
  t->saved_rows = rows;
  t->saved_cols = cols;
  for (int y = 0; y < rows; y++) {
    vterm_screen_get_row(t->vt->screen, y, t->normal + y * cols, cols);
    t->wrapped[y] = t->state->lineinfo[y].continuation;
  }
}

static void release_normal(XTerm *t) {
  free(t->normal);
  free(t->wrapped);
  t->normal = NULL;
  t->wrapped = NULL;
}

static void read_cell(XTerm *t, bool alt, int row, int col, VTermScreenCell *cell) {
  if (!alt && t->normal) {
    int y = row - (int)u_num(u_get(t->buffer, "normal"), "baseY");
    if (y >= 0) {
      if (y < t->saved_rows && col < t->saved_cols) {
        *cell = t->normal[y * t->saved_cols + col];
      } else {
        *cell = (VTermScreenCell){.width = 1};
      }
      return;
    }
    row = y;
  }
  terminal_engine_cell(t->id, row, col, cell);
}

static zx_value line_method(zx_value context, zx_value args) {
  XTerm *t = instance(u_at(context, 0));
  if (!t) {
    return zxv_undefined();
  }
  int row = u_int(context, 1), cols = t->vt->cols;
  bool alt = zxv_truth(u_at(context, 2));
  VTermScreenCell cell;
  if (u_int(context, 3) == 0) {
    int col = u_int(args, 0);
    if (col < 0 || col >= cols) {
      return zxv_undefined();
    }
    read_cell(t, alt, row, col, &cell);
    return make_cell(&cell, u_at(args, 1));
  }
  int first = clamp(u_int(args, 1), 0, cols),
      end = clamp(number_at(args, 2, cols), 0, cols);
  if (zxv_truth(u_at(args, 0))) {
    while (end > first) {
      read_cell(t, alt, row, end - 1, &cell);
      if (cell.chars[0]) {
        break;
      }
      end--;
    }
  }
  zx_value text = zxv_array();
  for (int col = first; col < end; col++) {
    read_cell(t, alt, row, col, &cell);
    u_push(text, cell.chars[0] ? terminal_engine_text(&cell) : zxv_string(" "));
  }
  return zxv_method1(text, "join", zxv_string(""));
}

static zx_value buffer_method(zx_value context, zx_value args) {
  XTerm *t = instance(u_at(context, 0));
  if (!t) {
    return zxv_undefined();
  }
  if (u_int(context, 1)) {
    VTermScreenCell cell = {0};
    cell.fg.type = VTERM_COLOR_DEFAULT_FG;
    cell.bg.type = VTERM_COLOR_DEFAULT_BG;
    return make_cell(&cell, zxv_undefined());
  }
  bool alt = u_int(context, 2);
  zx_value buffer = u_get(t->buffer, alt ? "alternate" : "normal");
  int row = u_int(args, 0);
  if (row < 0 || row >= u_num(buffer, "length")) {
    return zxv_undefined();
  }
  bool wrapped = terminal_engine_wrapped(t->id, row);
  if (!alt && t->normal) {
    int y = row - (int)u_num(buffer, "baseY");
    wrapped =
        y < 0 ? terminal_engine_wrapped(t->id, y) : y < t->saved_rows && t->wrapped[y];
  }
  zx_value ctx = zxv_list(t->term, zxv_number(row), zxv_boolean(alt), zxv_number(0));
  zx_value text = zxv_list(t->term, zxv_number(row), zxv_boolean(alt), zxv_number(1));
  return zxv_record("length", zxv_number(t->vt->cols), "isWrapped",
                    zxv_boolean(wrapped), "getCell", zxv_bind(line_method, ctx),
                    "translateToString", zxv_bind(line_method, text));
}

static void init_buffers(XTerm *t) {
  t->buffer = zxv_object();
  for (int alt = 0; alt <= 1; alt++) {
    const char *name = alt ? "alternate" : "normal";
    zx_value buffer = zxv_record("type", zxv_string(name), "cursorX", zxv_number(0),
                                 "cursorY", zxv_number(0), "length", zxv_number(0),
                                 "viewportY", zxv_number(0), "baseY", zxv_number(0),
                                 "getLine", u_bind(buffer_method, t->term, 0, alt),
                                 "getNullCell", u_bind(buffer_method, t->term, 1, alt));
    u_set(t->buffer, name, buffer);
  }
  u_set(t->term, "buffer", t->buffer);
  event(t->buffer, t->events, "onBufferChange");
  t->modes = zxv_object();
  u_set(t->term, "modes", t->modes);
}

static void sync_buffer(XTerm *t) {
  VTermState *s = t->state;
  bool alt = s->mode.alt_screen;
  int base = terminal_engine_base(t->id);
  zx_value b = u_get(t->buffer, alt ? "alternate" : "normal");
  zx_value previous = u_get(t->buffer, "active");
  u_number(t->term, "cols", s->cols);
  u_number(t->term, "rows", s->rows);
  u_set(t->buffer, "active", b);
  u_number(b, "length", base + s->rows);
  u_number(b, "cursorX", (s->at_phantom ? s->cols : s->pos.col));
  u_number(b, "cursorY", s->pos.row);
  u_number(b, "baseY", base);
  u_number(b, "viewportY", base - terminal_engine_offset(t->id));
  if (!alt) {
    u_number(u_get(t->buffer, "alternate"), "length", 0);
  }
  u_set(t->modes, "applicationCursorKeysMode", zxv_boolean(s->mode.cursor));
  u_set(t->modes, "applicationKeypadMode", zxv_boolean(s->mode.keypad));
  u_set(t->modes, "bracketedPasteMode", zxv_boolean(s->mode.bracketpaste));
  u_set(t->modes, "insertMode", zxv_boolean(s->mode.insert));
  u_set(t->modes, "originMode", zxv_boolean(s->mode.origin));
  u_set(t->modes, "wraparoundMode", zxv_boolean(s->mode.autowrap));
  u_set(t->modes, "sendFocusMode", zxv_boolean(s->mode.report_focus));
  u_set(t->modes, "reverseWraparoundMode", zxv_boolean(t->reverse_wrap));
  u_set(t->modes, "synchronizedOutputMode", zxv_boolean(t->synchronized));
  u_set(t->modes, "mouseTrackingMode",
        zxv_string(t->x10                             ? "x10"
                   : s->mouse_flags & MOUSE_WANT_MOVE ? "any"
                   : s->mouse_flags & MOUSE_WANT_DRAG ? "drag"
                   : s->mouse_flags                   ? "vt200"
                                                      : "none"));
  int trim = terminal_engine_trimmed(t->id) - t->trimmed;
  if (trim > 0) {
    t->trimmed += trim;
    for (int i = (int)u_length(t->markers) - 1; i >= 0; i--) {
      zx_value marker = u_at(t->markers, i);
      int line = (int)u_num(marker, "line") - trim;
      u_number(marker, "line", line);
      if (line < 0) {
        zxv_call0(u_get(marker, "dispose"));
      }
    }
    if (t->end) {
      set_selection(t, t->start - trim * s->cols, t->end - trim * s->cols);
    }
  }
  if (!u_is_undefined(previous) && !zxv_equal(b, previous)) {
    set_selection(t, 0, 0);
    emit(t, "onBufferChange", b);
  }
}

static void set_selection(XTerm *t, int first, int last) {
  int cols = t->state->cols,
      limit = (terminal_engine_base(t->id) + t->state->rows) * cols;
  first = clamp(first, 0, limit);
  last = clamp(last, first, limit);
  if (first == last) {
    first = last = 0;
  }
  if (t->start == first && t->end == last) {
    return;
  }
  t->start = first;
  t->end = last;
  terminal_engine_range(t->id, first, last);
  t->selection = zxv_undefined();
  if (last > first) {
    zx_value start =
        zxv_record("x", zxv_number(first % cols), "y", zxv_number(first / cols));
    zx_value end = zxv_record("x", zxv_number((last - 1) % cols + 1), "y",
                              zxv_number((last - 1) / cols));
    t->selection = zxv_record("start", start, "end", end);
  }
  render_changes(t);
  emit(t, "onSelectionChange", zxv_undefined());
}
