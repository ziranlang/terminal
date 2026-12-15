// The engine tracks cell content. The view independently tracks everything
// painted over it. A version, its joins and its node travel together on scroll.
enum {
  NORMAL_WEIGHT = 259, // 0..258 are palette entries, including default colors.
  BOLD_WEIGHT,
  BRIGHT_BOLD,
  SELECTION_INK,
  SELECTION_PAPER,
  INACTIVE_PAPER,
  CURSOR_ACCENT,
  CURSOR_WIDTH,
  STYLE_COUNT,
  STYLE_WORDS = (STYLE_COUNT + 31) / 32
};

enum { NO_CURSOR, BLOCK_CURSOR, BAR_CURSOR, UNDERLINE_CURSOR, OUTLINE_CURSOR };

typedef struct {
  int cursor, shape;
  int start, end, inactive;
  int hover_start, hover_end, pointer, underline;
} RowOverlay;

typedef struct {
  uint64_t version;
  zx_value node, joins, decorations;
  // A uniform row of single UTF-16 units can be patched by cell offset.
  zx_value text, style, cursor_style;
  VTermScreenCell pen;
  RowOverlay overlay;
  uint32_t styles[STYLE_WORDS];
  bool dirty, rejoin, moved, ready;
} ViewRow;

typedef struct XTermView {
  ViewRow *rows;
  VTermScreenCell *cells;
  uint64_t latest;
  int count, columns, joiner_id, joiner_count;
  bool updating, changed, decorated, simple, pending_frame;
  int cursor_row;
  VTermRect patch;
  zx_value nodes;
  bool refresh[TERMINAL_ROW_LIMIT];
  zx_value background, family;
  double size, spacing, line_height;
  zx_value styles[STYLE_COUNT];
  int used[STYLE_COUNT], used_count, extended_count;
  uint32_t known[STYLE_WORDS];
} XTermView;

static void destroy_view(XTerm *t) {
  if (t->view) {
    free(t->view->cells);
    free(t->view->rows);
    free(t->view);
  }
}

static zx_value style_value(XTerm *t, int index) {
  switch (index) {
  case NORMAL_WEIGHT:
    return u_get(t->options, "fontWeight");
  case BOLD_WEIGHT:
    return u_get(t->options, "fontWeightBold");
  case BRIGHT_BOLD:
    return u_get(t->options, "drawBoldTextInBrightColors");
  case SELECTION_INK:
    return themed(t, "selectionForeground", zxv_undefined());
  case SELECTION_PAPER:
    return themed(t, "selectionBackground", zxv_string("#384969"));
  case INACTIVE_PAPER:
    return themed(t, "selectionInactiveBackground", zxv_undefined());
  case CURSOR_ACCENT:
    return themed(t, "cursorAccent", zxv_undefined());
  case CURSOR_WIDTH:
    return u_get(t->options, "cursorWidth");
  default:
    return palette(t, index);
  }
}

// Remember only styles read by this row. Resolve each used palette entry once
// per frame, including in-place theme edits and OSC color changes.
static zx_value row_style(XTerm *t, ViewRow *row, int index) {
  XTermView *view = t->view;
  uint32_t bit = 1u << (index % 32);
  row->styles[index / 32] |= bit;
  if (!(view->known[index / 32] & bit)) {
    view->known[index / 32] |= bit;
    // Keep extended colors at the end. Without theme overrides these
    // cannot change between OSC 4/104 commands, even on a colorful screen.
    if (index >= 16 && index < 256) {
      view->used[STYLE_COUNT - ++view->extended_count] = index;
      t->check_extended = true;
    } else {
      view->used[view->used_count++] = index;
    }
    view->styles[index] = style_value(t, index);
  }
  return view->styles[index];
}

static void update_styles(XTerm *t) {
  XTermView *view = t->view;
  bool custom = view->extended_count &&
                u_length(u_get(u_get(t->options, "theme"), "extendedAnsi"));
  int extra = custom || t->check_extended ? view->extended_count : 0;
  // Check again after the user removes an array, including in-place edits.
  t->check_extended = custom;
  for (int i = -extra; i < view->used_count; i++) {
    int index = view->used[i < 0 ? STYLE_COUNT + i : i];
    zx_value value = style_value(t, index);
    if (!zxv_equal(value, view->styles[index])) {
      view->simple = false;
      view->styles[index] = value;
      for (int y = 0; y < view->count; y++) {
        ViewRow *row = &view->rows[y];
        if (row->styles[index / 32] & (1u << (index % 32))) {
          row->dirty = true;
        }
      }
    }
  }
}

static int cursor_shape(XTerm *t) {
  if (!t->state->mode.cursor_visible ||
      (t->focused && t->blink_hidden && blink_enabled(t))) {
    return NO_CURSOR;
  }
  if (t->focused && t->cursor_style) {
    return t->cursor_style <= 2   ? BLOCK_CURSOR
           : t->cursor_style <= 4 ? UNDERLINE_CURSOR
                                  : BAR_CURSOR;
  }
  zx_value shape =
      u_get(t->options, t->focused ? "cursorStyle" : "cursorInactiveStyle");
  return u_is(shape, "none")        ? NO_CURSOR
         : u_is(shape, "block")     ? BLOCK_CURSOR
         : u_is(shape, "bar")       ? BAR_CURSOR
         : u_is(shape, "underline") ? UNDERLINE_CURSOR
                                    : OUTLINE_CURSOR;
}

static RowOverlay overlay(XTerm *t, int y, int cursor_row, int shape) {
  RowOverlay result = {0};
  int cols = t->state->cols;
  if (shape && y == cursor_row) {
    result.cursor = t->state->pos.col;
    result.shape = shape;
  }
  if (t->end > y * cols && t->start < (y + 1) * cols) {
    result.start = clamp(t->start - y * cols, 0, cols);
    result.end = clamp(t->end - y * cols, 0, cols);
    result.inactive = !t->focused;
  }
  if (u_is_object(t->hovered)) {
    zx_value range = u_get(t->hovered, "range"), start = u_get(range, "start"),
             end = u_get(range, "end");
    int first = (int)u_num(start, "y") - 1, last = (int)u_num(end, "y") - 1;
    if (first <= y && y <= last) {
      zx_value decor = u_get(t->hovered, "decorations");
      result.hover_start = y == first ? (int)u_num(start, "x") - 1 : 0;
      result.hover_end = y == last ? (int)u_num(end, "x") : cols;
      result.pointer = !u_is_object(decor) || zxv_truth(u_get(decor, "pointerCursor"));
      result.underline = !u_is_object(decor) || zxv_truth(u_get(decor, "underline"));
    }
  }
  return result;
}

// Snapshot scalar values so in-place edits to extension objects are visible.
static bool same_values(zx_value previous, zx_value current) {
  size_t size = u_length(current);
  if (u_length(previous) != size) {
    return false;
  }
  for (size_t i = 0; i < size; i++) {
    if (!zxv_equal(u_at(previous, i), u_at(current, i))) {
      return false;
    }
  }
  return true;
}

// Preserve paint order when multiple decorations overlap.
static void update_decorations(XTerm *t, int top) {
  XTermView *view = t->view;
  zx_value lines = zxv_array();
  for (size_t i = 0; i < u_length(t->decorations); i++) {
    zx_value item = u_at(t->decorations, i), opts = u_get(item, "options");
    int left = (int)u_num(opts, "x");
    int first = (int)u_num(u_get(item, "marker"), "line") - top;
    int width = (int)u_num(opts, "width"), height = (int)u_num(opts, "height");
    if (!width) {
      width = 1;
    }
    if (!height) {
      height = 1;
    }
    if (u_is(u_get(opts, "anchor"), "right")) {
      left = view->columns - left - width;
    }
    for (int y = first < 0 ? 0 : first; y < view->count && y < first + height; y++) {
      zx_value line = u_at(lines, y);
      if (!zxv_is_array(line)) {
        line = zxv_array();
        zxv_set(lines, zxv_number(y), line);
      }
      u_push(line, zxv_number(left));
      u_push(line, zxv_number(left + width));
      u_push(line, u_get(opts, "foregroundColor"));
      u_push(line, u_get(opts, "backgroundColor"));
    }
  }
  for (int y = 0; y < view->count; y++) {
    ViewRow *row = &view->rows[y];
    zx_value line = u_at(lines, y);
    if (!same_values(row->decorations, line)) {
      row->dirty = true;
      row->decorations = line;
    }
  }
}

// A viewport can move independently of the live screen, including while
// history is trimming. Match exact versions instead of inferring a scroll
// distance from baseY. Ordinary single-row edits update the cache in place.
static void reconcile_rows(XTerm *t) {
  XTermView *view = t->view;
  uint64_t versions[TERMINAL_ROW_LIMIT];
  terminal_engine_row_versions(t->id, versions);
  int count = t->state->rows, columns = t->state->cols;
  bool resize = count != view->count || columns != view->columns;
  bool moved = false;
  uint64_t latest = view->latest;
  for (int y = 0; y < count; y++) {
    if (!resize && versions[y] != view->rows[y].version &&
        versions[y] <= view->latest) {
      moved = true;
    }
    if (versions[y] > latest) {
      latest = versions[y];
    }
  }
  view->latest = latest;
  if (columns != view->columns) {
    VTermScreenCell *cells = malloc((size_t)columns * sizeof *cells);
    if (!cells) {
      zxv_throw(zxv_string("Cannot allocate terminal row buffer"));
    }
    free(view->cells);
    view->cells = cells;
  }
  if (resize || moved) {
    ViewRow *rows = calloc(count, sizeof *rows);
    if (!rows) {
      zxv_throw(zxv_string("Cannot allocate terminal rows"));
    }
    if (moved) {
      int buckets[TERMINAL_ROW_LIMIT], next[TERMINAL_ROW_LIMIT];
      memset(buckets, 0, count * sizeof *buckets);
      for (int i = 0; i < count; i++) {
        int bucket = view->rows[i].version % count;
        next[i] = buckets[bucket];
        buckets[bucket] = i + 1;
      }
      for (int y = 0; y < count; y++) {
        for (int k = buckets[versions[y] % count]; k; k = next[k - 1]) {
          if (view->rows[k - 1].version == versions[y]) {
            rows[y] = view->rows[k - 1];
            rows[y].moved = k - 1 != y;
            break;
          }
        }
      }
    }
    free(view->rows);
    view->rows = rows;
    view->count = count;
    view->columns = columns;
  }
  for (int y = 0; y < count; y++) {
    if (versions[y] != view->rows[y].version) {
      view->rows[y] = (ViewRow){.version = versions[y], .rejoin = true, .dirty = true};
    }
  }
}
