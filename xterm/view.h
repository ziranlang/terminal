// Portable UI events are the host boundary. All coordinates below this point
// are buffer cells, including a scrolled viewport and wide characters.
enum {
  KEY_EVENT,
  WHEEL_EVENT,
  DOWN_EVENT,
  MOVE_EVENT,
  UP_EVENT,
  CLICK_EVENT,
  FOCUS_EVENT,
  BLUR_EVENT,
  LEAVE_EVENT
};

static zx_value themed(XTerm *t, const char *key, zx_value initial) {
  zx_value value = u_get(u_get(t->options, "theme"), key);
  return zxv_is_string(value) ? value : initial;
}

static bool contains_link(zx_value link, int x, int y) {
  if (!u_is_object(link)) {
    return false;
  }
  zx_value range = u_get(link, "range"), start = u_get(range, "start"),
           end = u_get(range, "end");
  x++;
  y++;
  return y >= u_num(start, "y") && y <= u_num(end, "y") &&
         (y != u_num(start, "y") || x >= u_num(start, "x")) &&
         (y != u_num(end, "y") || x <= u_num(end, "x"));
}

static bool blink_enabled(XTerm *t) {
  return t->cursor_style ? t->cursor_style % 2
                         : zxv_truth(u_get(t->options, "cursorBlink"));
}

#include "rows.h"

static zx_value cell_style(XTerm *t, ViewRow *row, const VTermScreenCell *cell, int x) {
  const RowOverlay *overlay = &row->overlay;
  int fg = color_number(cell->fg), bg = color_number(cell->bg);
  if (fg >= 0 && fg < 8 && cell->attrs.bold &&
      zxv_truth(row_style(t, row, BRIGHT_BOLD))) {
    fg += 8;
  }
  zx_value ink =
      color_mode(cell->fg) == 3 ? hex_color(fg) : row_style(t, row, fg < 0 ? 256 : fg);
  zx_value paper =
      color_mode(cell->bg) == 3 ? hex_color(bg) : row_style(t, row, bg < 0 ? 257 : bg);
  if (cell->attrs.reverse) {
    zx_value tmp = ink;
    ink = paper;
    paper = tmp;
  }
  zx_value decorations = row->decorations;
  for (size_t i = 0; i < u_length(decorations); i += 4) {
    if (x >= u_int(decorations, i) && x < u_int(decorations, i + 1)) {
      if (zxv_is_string(u_at(decorations, i + 2))) {
        ink = u_at(decorations, i + 2);
      }
      if (zxv_is_string(u_at(decorations, i + 3))) {
        paper = u_at(decorations, i + 3);
      }
    }
  }
  if (x >= overlay->start && x < overlay->end) {
    zx_value selection = row_style(t, row, SELECTION_INK);
    if (zxv_is_string(selection)) {
      ink = selection;
    }
    paper = row_style(t, row, SELECTION_PAPER);
    if (overlay->inactive) {
      zx_value inactive = row_style(t, row, INACTIVE_PAPER);
      if (zxv_is_string(inactive)) {
        paper = inactive;
      }
    }
  }
  zx_value style = zxv_string("");
  if (overlay->shape && x == overlay->cursor) {
    zx_value cursor = row_style(t, row, 258);
    if (overlay->shape == BLOCK_CURSOR) {
      zx_value accent = row_style(t, row, CURSOR_ACCENT);
      ink = zxv_is_string(accent) ? accent : row_style(t, row, 257);
      paper = cursor;
    } else {
      zx_value rule =
          overlay->shape == BAR_CURSOR
              ? u_pixels("border-left:",
                         u_value_number(row_style(t, row, CURSOR_WIDTH)), "px solid ")
              : zxv_string(overlay->shape == UNDERLINE_CURSOR
                               ? "border-bottom:2px solid "
                               : "outline:1px solid ");
      style = u_suffix(zxv_concat(rule, cursor), ";");
    }
  }
  style = zxv_concat(u_suffix(style, "color:"), cell->attrs.conceal ? paper : ink);
  style = zxv_concat(u_suffix(style, ";background:"), paper);
  style = zxv_concat(
      u_suffix(style, ";font-weight:"),
      zxv_to_string(row_style(t, row, cell->attrs.bold ? BOLD_WEIGHT : NORMAL_WEIGHT)));
  if (cell->attrs.italic) {
    style = u_suffix(style, ";font-style:italic");
  }
  if (cell->fg.type & DIM) {
    style = u_suffix(style, ";opacity:0.5");
  }
  bool underline = cell->attrs.underline || cell->hyperlink;
  if (x >= overlay->hover_start && x < overlay->hover_end) {
    if (overlay->pointer) {
      style = u_suffix(style, ";cursor:pointer");
    }
    underline = underline || overlay->underline;
  }
  if (underline || cell->attrs.strike || cell->fg.type & OVERLINE) {
    style = u_suffix(style, ";text-decoration:");
    if (underline) {
      style = u_suffix(style, "underline ");
    }
    if (cell->attrs.strike) {
      style = u_suffix(style, "line-through ");
    }
    if (cell->fg.type & OVERLINE) {
      style = u_suffix(style, "overline");
    }
  }
  return style;
}

static void span(zx_value children, zx_value text, zx_value style) {
  if (!u_length(text)) {
    return;
  }
  zx_value node = u_node("span", "", text);
  u_attr(node, "style", style);
  u_push(children, node);
}

static bool joined_at(zx_value joins, int offset) {
  for (size_t i = 0; i < u_length(joins); i += 2) {
    if (offset >= u_int(joins, i) && offset < u_int(joins, i + 1)) {
      return true;
    }
  }
  return false;
}

// A contiguous run normally shares one pen. Resolve its CSS once, including
// boundaries introduced by overlays and UTF-16 character join ranges.
static bool same_pen(const VTermScreenCell *a, const VTermScreenCell *b) {
  return !memcmp(&a->fg, &b->fg, sizeof a->fg) &&
         !memcmp(&a->bg, &b->bg, sizeof a->bg) &&
         !memcmp(&a->attrs, &b->attrs, sizeof a->attrs) && a->hyperlink == b->hyperlink;
}

static zx_value row_node(zx_value runs) {
  zx_value node = u_node("div", "xterm-row", runs);
  // A new row always owns a fresh run list. Its identity also invalidates
  // retained native spans on cursor, selection, theme and text changes.
  zxv_set(node, zxv_string("nativeMemo"), runs);
  u_attr(node, "style", zxv_string("white-space:pre;flex-shrink:0"));
  return node;
}

// Never mutate a node handed to the renderer. Only reuse the text outside
// the damaged columns when cell and UTF-16 offsets still correspond exactly.
static zx_value patch_row(XTerm *t, ViewRow *row, VTermRect area) {
  zx_value text = part(row->text, 0, area.start_col);
  VTermScreenCell *cell = t->view->cells;
  for (int x = area.start_col; x < area.end_col; x++) {
    if (!vterm_screen_get_cell(t->vt->screen, (VTermPos){area.start_row, x}, cell) ||
        cell->width != 1 || cell->chars[0] > 0xffff || cell->chars[1] ||
        !same_pen(&row->pen, cell)) {
      return zxv_undefined();
    }
    text = zxv_concat(text, zxv_char(cell->chars[0] ? cell->chars[0] : 160));
  }
  row->text = zxv_concat(text, part(row->text, area.end_col, t->view->columns));
  zx_value runs = zxv_array();
  RowOverlay *o = &row->overlay;
  if (o->shape && !zxv_equal(row->style, row->cursor_style)) {
    int x = o->cursor;
    span(runs, part(row->text, 0, x), row->style);
    span(runs, part(row->text, x, x + 1), row->cursor_style);
    span(runs, part(row->text, x + 1, t->view->columns), row->style);
  } else {
    span(runs, row->text, row->style);
  }
  return row_node(runs);
}

static zx_value build_row(XTerm *t, ViewRow *row, int y) {
  zx_value runs = zxv_array(), style = zxv_string(""), text = zxv_string("");
  int offset = 0, last_flags = -1;
  // Export once per invalidated row. Resolving each column independently also
  // copied its complete grapheme and pen into a temporary cell each time.
  const VTermScreenCell *cells =
      terminal_engine_row(t->id, y, t->view->cells, t->view->columns);
  if (!cells) {
    zxv_throw(zxv_string("Invalid terminal viewport row"));
  }
  const VTermScreenCell *previous = cells;
  bool has_joins = u_length(row->joins) != 0;
  bool decorated = u_length(row->decorations) != 0;
  RowOverlay *o = &row->overlay;
  bool uniform = !has_joins && !decorated && !o->end && !o->hover_end;
  zx_value prefix = zxv_string("");
  memset(row->styles, 0, sizeof row->styles);
  for (int x = 0; x < t->state->cols; x++) {
    const VTermScreenCell *cell = &cells[x];
    if (cell->width != 1 || cell->chars[0] > 0xffff || cell->chars[1]) {
      uniform = false;
    }
    if (cell->chars[0] == UINT32_MAX) {
      continue;
    }
    bool joined = has_joins && joined_at(row->joins, offset);
    int flags = joined | ((x >= o->start && x < o->end) << 1) |
                ((x >= o->hover_start && x < o->hover_end) << 2) |
                ((o->shape && x == o->cursor) << 3);
    if (flags != last_flags || decorated || !same_pen(previous, cell)) {
      zx_value next = cell_style(t, row, cell, x);
      if (uniform) {
        // A cursor can split a uniform pen into three styled spans.
        if (x && (flags == last_flags || !same_pen(cells, cell))) {
          uniform = false;
        } else if (o->shape && x == o->cursor) {
          row->cursor_style = next;
        } else {
          row->style = next;
        }
      }
      if (joined) {
        next = u_suffix(next, ";font-variant-ligatures:common-ligatures contextual");
      }
      if (!zxv_equal(next, style)) {
        if (uniform && x) {
          prefix = zxv_concat(prefix, text);
        }
        span(runs, text, style);
        text = zxv_string("");
        style = next;
      }
      previous = cell;
      last_flags = flags;
    }
    uint32_t code = cell->chars[0];
    zx_value glyph = !code                               ? zxv_char(160)
                     : code <= 0xffff && !cell->chars[1] ? zxv_char(code)
                                                         : terminal_engine_text(cell);
    if (has_joins) {
      offset += u_length(glyph);
    }
    text = zxv_concat(text, glyph);
  }
  span(runs, text, style);
  row->text = uniform ? zxv_concat(prefix, text) : zxv_undefined();
  if (uniform) {
    row->pen = cells[0];
  }
  return row_node(runs);
}

static zx_value join_row(XTerm *t, int y) {
  if (!u_length(t->joiners)) {
    return zxv_undefined();
  }
  zx_value line =
      zxv_call1(u_get(u_get(t->buffer, "active"), "getLine"), zxv_number(y));
  zx_value text = zxv_call1(u_get(line, "translateToString"), zxv_boolean(1));
  zx_value joins = zxv_array();
  for (size_t i = 0; !t->disposed && i < u_length(t->joiners); i++) {
    zx_value ranges = zxv_call1(u_get(u_at(t->joiners, i), "callback"), text);
    for (size_t j = 0; j < u_length(ranges); j++) {
      zx_value range = u_at(ranges, j);
      u_push(joins, u_at(range, 0));
      u_push(joins, u_at(range, 1));
    }
  }
  return joins;
}

// Joiners can call back into the public API. Resolve them before overlays so
// a resize or scroll during a callback cannot mix two viewports in one frame.
static bool update_joins(XTerm *t, int top) {
  XTermView *view = t->view;
  int count = (int)u_length(t->joiners), id = t->joiner_id;
  bool rejoin = view->joiner_id != id || view->joiner_count != count;
  for (int y = 0; y < view->count; y++) {
    ViewRow *row = &view->rows[y];
    if (!row->rejoin && !rejoin && !view->refresh[y]) {
      continue;
    }
    bool force = view->refresh[y];
    view->refresh[y] = false;
    zx_value joins = join_row(t, top + y);
    if (force || !same_values(row->joins, joins)) {
      row->dirty = true;
      row->joins = joins;
    }
    row->rejoin = false;
    if (count && (t->disposed || t->synchronized || view->count != t->state->rows ||
                  view->columns != t->state->cols ||
                  top != terminal_engine_base(t->id) - terminal_engine_offset(t->id))) {
      return false;
    }
  }
  view->joiner_id = id;
  view->joiner_count = count;
  return true;
}

static void update_surface(XTerm *t, zx_value node);

// Writes notify extensions synchronously, while UI consumers request nodes
// lazily. Keep invalidations until a draw, even across several writes.
static void update_all(XTerm *t, bool notify) {
  XTermView *view = t->view;
  view->patch.end_row = 0;
  int top;
  do {
    if (t->disposed || t->synchronized) {
      view->updating = false;
      return;
    }
    reconcile_rows(t);
    top = terminal_engine_base(t->id) - terminal_engine_offset(t->id);
  } while (!update_joins(t, top));
  update_surface(t, u_get(t->term, "element"));
  int cursor_row = terminal_engine_base(t->id) + t->state->pos.row,
      shape = cursor_shape(t);
  update_styles(t);
  if (view->decorated || u_length(t->decorations)) {
    update_decorations(t, top);
    view->decorated = u_length(t->decorations) != 0;
  }
  view->cursor_row = shape ? cursor_row - top : -1;
  view->simple =
      !t->end && !u_is_object(t->hovered) && !view->decorated && !view->joiner_count;
  bool affected[TERMINAL_ROW_LIMIT];
  int start = view->count, end = -1;
  for (int y = 0; y < view->count; y++) {
    ViewRow *row = &view->rows[y];
    if (view->refresh[y]) {
      view->simple = false;
    }
    RowOverlay current = overlay(t, top + y, cursor_row, shape);
    if (memcmp(&row->overlay, &current, sizeof current)) {
      row->overlay = current;
      row->dirty = true;
    }
    affected[y] = row->dirty || row->moved;
    if (affected[y]) {
      if (start > y) {
        start = y;
      }
      end = y;
      view->changed = true;
      if (row->dirty) {
        row->ready = false;
      }
      row->dirty = row->moved = false;
    }
  }
  view->updating = false;
  if (!notify || end < start || t->disposed) {
    return;
  }
  for (size_t i = 0; i < u_length(t->decorations); i++) {
    zx_value d = u_at(t->decorations, i);
    int y = (int)u_num(u_get(d, "marker"), "line") - top;
    int height = (int)u_num(u_get(d, "options"), "height");
    int limit = y + (height ? height : 1);
    int line = y < start ? start : y;
    while (line <= end && line < limit && !affected[line]) {
      line++;
    }
    if (line > end || line >= limit) {
      continue;
    }
    if (!u_is_object(u_get(d, "element"))) {
      u_set(d, "element", u_node("div", "xterm-decoration", zxv_undefined()));
    }
    emit_list(u_get(d, "_render"), u_get(d, "element"));
  }
  emit(t, "onRender", zxv_record("start", zxv_number(start), "end", zxv_number(end)));
}

// A cursor moving within a row only changes the split between spans. Other
// overlays, a new cursor row or shape, and viewport moves need reconciliation.
static bool update_single(XTerm *t, bool notify) {
  XTermView *view = t->view;
  int shape = cursor_shape(t), cursor = shape ? t->state->pos.row : -1;
  if (cursor != view->cursor_row || cursor >= view->count ||
      (shape && view->rows[cursor].overlay.shape != shape)) {
    return false;
  }
  update_surface(t, u_get(t->term, "element"));
  update_styles(t);
  VTermRect area;
  if (!view->simple || !terminal_engine_row_change(t->id, &view->latest, &area)) {
    return false;
  }
  bool moved = shape && view->rows[cursor].overlay.cursor != t->state->pos.col;
  if (area.end_row) {
    if (moved && area.start_row != cursor) {
      return false;
    }
    view->rows[area.start_row].version = view->latest;
  } else if (moved) {
    area = (VTermRect){cursor, cursor + 1, 0, 0};
  }
  if (moved) {
    view->rows[cursor].overlay.cursor = t->state->pos.col;
  }
  view->updating = false;
  if (!area.end_row) {
    return true;
  }
  int y = area.start_row;
  if (!view->changed) {
    view->patch = area;
  } else if (view->patch.end_row != area.end_row) {
    view->patch.end_row = 0;
  } else if (area.end_col) {
    if (!view->patch.end_col || area.start_col < view->patch.start_col) {
      view->patch.start_col = area.start_col;
    }
    if (area.end_col > view->patch.end_col) {
      view->patch.end_col = area.end_col;
    }
  }
  view->rows[y].ready = false;
  view->changed = true;
  if (notify && !t->disposed) {
    emit(t, "onRender", zxv_record("start", zxv_number(y), "end", zxv_number(y)));
  }
  return true;
}

static void update_view(XTerm *t, bool notify) {
  XTermView *view = t->view;
  if (view->updating || t->synchronized || t->disposed) {
    return;
  }
  view->updating = true;
  if (view->simple && !t->end && !u_is_object(t->hovered) && !u_length(t->joiners) &&
      !u_length(t->decorations) && update_single(t, notify)) {
    return;
  }
  update_all(t, notify);
}

static zx_value screen_rows(zx_value term, zx_value args) {
  XTerm *t = instance(term);
  if (!t || t->disposed) {
    return zxv_array();
  }
  XTermView *view = t->view;
  if (t->synchronized || view->updating) {
    return t->cached_rows;
  }
  view->pending_frame = false;
  t->depth++;
  refresh_options(t);
  update_view(t, false);
  if (view->changed && !t->disposed && !t->synchronized) {
    int top = terminal_engine_base(t->id) - terminal_engine_offset(t->id);
    VTermRect area = view->patch;
    bool single = area.end_row != 0;
    int first = single ? area.start_row : 0, end = single ? area.end_row : view->count;
    // Keep the writable list private. Previously returned arrays are snapshots.
    if (!single) {
      view->nodes = zxv_array();
    }
    for (int y = first; y < end; y++) {
      ViewRow *row = &view->rows[y];
      if (!row->ready) {
        zx_value node = zxv_undefined();
        // For broad edits a bulk row export is cheaper than individual cells.
        if (single && zxv_is_string(row->text) && area.start_col >= 0 &&
            area.end_col - area.start_col <= view->columns / 2 &&
            area.end_col <= view->columns && area.end_col >= area.start_col) {
          node = patch_row(t, row, area);
        }
        row->node = u_is_undefined(node) ? build_row(t, row, top + y) : node;
        row->ready = true;
      }
      zxv_set(view->nodes, zxv_number(y), row->node);
    }
    t->cached_rows = part(view->nodes, 0, view->count);
    view->changed = false;
  }
  zx_value result = t->cached_rows;
  release_call(t);
  return result;
}

static zx_value blink_frame(zx_value term, zx_value args) {
  XTerm *t = instance(term);
  if (!t) {
    return zxv_boolean(0);
  }
  bool hidden =
      t->focused && blink_enabled(t) && ((long long)u_at_number(args, 0) / 600) % 2;
  bool changed = hidden != t->blink_hidden;
  t->blink_hidden = hidden;
  // A write may land in an ancestor's frame callback. Publish a local
  // text change when the VT reconciled exactly one existing row.
  if (!changed && t->view && t->view->pending_frame && !t->synchronized &&
      !t->view->updating && t->view->simple && !t->end && !u_length(t->joiners) &&
      !u_length(t->decorations)) {
    zx_value before = t->cached_rows;
    zx_value after = screen_rows(term, args);
    t = instance(term);
    if (!t || !t->view) {
      return zxv_boolean(1);
    }
    if (zxv_equal(before, after)) {
      return zxv_boolean(0);
    }
    VTermRect patch = t->view->patch;
    if (patch.end_row && u_length(before) == u_length(after)) {
      int y = patch.start_row;
      return zxv_record("textRow", zxv_number(y), "previousRuns",
                        u_get(u_at(before, y), "nativeMemo"), "runs",
                        u_get(u_at(after, y), "nativeMemo"));
    }
    return zxv_boolean(1);
  }
  return zxv_boolean(changed ||
                     (t->view && t->view->pending_frame && !t->synchronized));
}

static void render(XTerm *t, int first, int last) {
  if (t->view) {
    t->view->simple = false;
    // Explicit refreshes must survive synchronized output, including those
    // needed by character joiners whose state is external to the terminal.
    for (int y = first < 0 ? 0 : first; y <= last && y < t->state->rows; y++) {
      t->view->refresh[y] = true;
    }
    update_view(t, true);
  }
}

static void render_changes(XTerm *t) {
  if (t->view) {
    t->view->pending_frame = true;
  }
  if (t->view && (u_length(t->joiners) || u_length(t->decorations) ||
                  u_length(u_get(t->events, "onRender")))) {
    update_view(t, true);
  }
}

static void link_event(zx_value link, const char *name, zx_value event) {
  if (!u_is_object(link)) {
    return;
  }
  zx_value fn = u_get(link, name);
  if (u_is_function(fn)) {
    if (zxv_truth(u_get(link, "_osc"))) {
      zxv_call3(fn, event, u_get(link, "text"), u_get(link, "range"));
    } else {
      zxv_call2(fn, event, u_get(link, "text"));
    }
  }
}

static zx_value accept_links(zx_value context, zx_value args) {
  XTerm *t = instance(u_at(context, 0));
  if (!t) {
    return zxv_undefined();
  }
  zx_value links = u_at(args, 0);
  if (u_int(context, 4) != t->serial) {
    return zxv_undefined();
  }
  int x = u_int(context, 1), y = u_int(context, 2);
  for (size_t i = 0; i < u_length(links); i++) {
    zx_value link = u_at(links, i);
    if (!contains_link(link, x, y)) {
      continue;
    }
    t->hovered = link;
    link_event(link, "hover", u_at(context, 3));
    break;
  }
  return zxv_undefined();
}

static void leave_link(XTerm *t, zx_value event) {
  t->serial++;
  link_event(t->hovered, "leave", event);
  if (u_is_object(t->hovered) && u_is_function(u_get(t->hovered, "dispose"))) {
    zxv_call0(u_get(t->hovered, "dispose"));
  }
  t->hovered = zxv_undefined();
}

static void inspect_links(XTerm *t, int x, int y, zx_value e) {
  if (contains_link(t->hovered, x, y)) {
    return;
  }
  leave_link(t, e);
  zx_value handler = u_get(t->options, "linkHandler");
  if (u_is_object(handler)) {
    int relative = y - terminal_engine_base(t->id) + terminal_engine_offset(t->id);
    zx_value uri = terminal_engine_link(t->id, relative, x);
    if (zxv_is_string(uri) &&
        (zxv_truth(u_get(handler, "allowNonHttpProtocols")) ||
         u_is(part(uri, 0, 7), "http://") || u_is(part(uri, 0, 8), "https://"))) {
      int left = x, right = x;
      while (left > 0 &&
             zxv_equal(terminal_engine_link(t->id, relative, left - 1), uri)) {
        left--;
      }
      while (right + 1 < t->state->cols &&
             zxv_equal(terminal_engine_link(t->id, relative, right + 1), uri)) {
        right++;
      }
      zx_value range = zxv_record(
          "start", zxv_record("x", zxv_number(left + 1), "y", zxv_number(y + 1)), "end",
          zxv_record("x", zxv_number(right + 1), "y", zxv_number(y + 1)));
      t->hovered = zxv_record("_osc", zxv_boolean(1), "range", range, "text", uri);
      merge(t->hovered, handler);
      link_event(t->hovered, "hover", e);
      return;
    }
  }
  for (size_t i = 0; i < u_length(t->links); i++) {
    zx_value provider = u_get(u_at(t->links, i), "provider");
    zx_value context =
        zxv_list(t->term, zxv_number(x), zxv_number(y), e, zxv_number(t->serial));
    zxv_call2(u_get(provider, "provideLinks"), zxv_number(y + 1),
              zxv_bind(accept_links, context));
    if (u_is_object(t->hovered)) {
      break;
    }
  }
}

static zx_value dispatch_view(XTerm *t, zx_value context, zx_value args) {
  int op = u_int(context, 1);
  zx_value e = u_at(args, 0);
  if (op == FOCUS_EVENT || op == BLUR_EVENT) {
    set_focus(t, op == FOCUS_EVENT);
    return zxv_boolean(1);
  }
  if (op == LEAVE_EVENT) {
    leave_link(t, e);
    return zxv_boolean(1);
  }
  int mods = (zxv_truth(u_get(e, "shiftKey")) ? 1 : 0) |
             (zxv_truth(u_get(e, "altKey")) ? 2 : 0) |
             (zxv_truth(u_get(e, "ctrlKey")) ? 4 : 0);
  if (op == KEY_EVENT || op == WHEEL_EVENT) {
    zx_value filter = u_get(t->term, op == KEY_EVENT ? "_key" : "_wheel");
    if (u_is_function(filter) && !zxv_truth(zxv_call1(filter, e))) {
      return zxv_boolean(0);
    }
    if (op == KEY_EVENT) {
      zx_value key = u_get(e, "key");
      // Shift is already reflected in the DOM text. A lone surrogate must
      // still be replaced by the encoder, and pending replies drain first.
      bool direct = !(mods & 6) && zxv_is_string(key) && zxv_length(key) == 1;
      if (direct) {
        int code = zxv_char_code(key, 0);
        direct = (code < 0xd800 || code > 0xdfff) && terminal_engine_direct_key(t->id);
      }
      if (!direct) {
        if (!zxv_truth(terminal_engine_key(t->id, key, mods))) {
          return zxv_boolean(0);
        }
        key = output_string(t, false);
      }
      zx_value listeners = u_get(t->events, "onKey");
      if (zxv_length(listeners)) {
        emit_list(listeners, zxv_record("key", key, "domEvent", e));
      }
      send(t, key, true);
      return zxv_boolean(1);
    }
    if (!t->state->mouse_flags) {
      int step = (int)(3 * u_num(t->options, "scrollSensitivity"));
      zx_value modifier = u_get(t->options, "fastScrollModifier");
      if ((u_is(modifier, "alt") && (mods & 2)) ||
          (u_is(modifier, "ctrl") && (mods & 4)) ||
          (u_is(modifier, "shift") && (mods & 1))) {
        step *= u_num(t->options, "fastScrollSensitivity");
      }
      scroll_to(t, terminal_engine_base(t->id) - terminal_engine_offset(t->id) +
                       (u_num(e, "deltaY") < 0 ? -step : step));
      return zxv_boolean(1);
    }
  }
  zx_value id = u_get(u_get(u_get(t->term, "element"), "props"), "id");
  int x = (int)u_num(e, "column"), y = (int)u_num(e, "row");
  if (!zxv_is_number(u_get(e, "column")) &&
      zxv_truth(u_get(zxv_ui_capabilities(), "bounds"))) {
    zx_value bounds = zxv_bounds(id);
    double size = u_num(t->options, "fontSize");
    x = (int)((u_num(e, "clientX") - u_num(bounds, "x")) /
              (size * 0.602 + u_num(t->options, "letterSpacing")));
    y = (int)((u_num(e, "clientY") - u_num(bounds, "y")) /
              (size * 1.2 * u_num(t->options, "lineHeight")));
  }
  x = clamp(x, 0, t->state->cols - 1);
  y = clamp(y, 0, t->state->rows - 1);
  if (op == DOWN_EVENT) {
    if (zxv_truth(u_get(zxv_ui_capabilities(), "focus"))) {
      zxv_focus(id);
    }
    set_focus(t, true);
  }
  int button = op == WHEEL_EVENT ? (u_num(e, "deltaY") < 0 ? 4 : 5)
                                 : (int)u_num(e, "button") + 1;
  int mode = op == MOVE_EVENT ? 1 : op == UP_EVENT ? 2 : 0;
  if (t->x10 && t->state->mouse_flags && op != CLICK_EVENT) {
    if (op != DOWN_EVENT) {
      return zxv_boolean(1);
    }
    mods = 0;
  }
  if (op != CLICK_EVENT &&
      zxv_truth(terminal_engine_mouse(t->id, y, x, mode, button, mods))) {
    drain(t, t->state->mouse_protocol == MOUSE_X10);
    return zxv_boolean(1);
  }
  // Secondary buttons belong to the host context-menu/clipboard gesture.
  // Process VT mouse reporting above, but never replace a text selection.
  if ((op == DOWN_EVENT || op == UP_EVENT || op == CLICK_EVENT) && button != 1) {
    return zxv_boolean(1);
  }
  int viewport_row = y;
  y += terminal_engine_base(t->id) - terminal_engine_offset(t->id);
  int pos = y * t->state->cols + x;
  if (op == DOWN_EVENT) {
    double now = zxv_now();
    t->clicks = pos == t->anchor && now - t->last_press < 400 && t->clicks < 3
                    ? t->clicks + 1
                    : 1;
    t->last_press = now;
    t->anchor = pos;
    if (t->clicks > 1) {
      int first, last;
      terminal_engine_select(t->id, viewport_row, x, t->clicks == 2 ? 6 : 7);
      if (terminal_engine_selected_range(t->id, &first, &last)) {
        t->dragging = false;
        set_selection(t, first, last);
        return zxv_boolean(1);
      }
    }
    t->dragging = true;
    set_selection(t, 0, 0);
  }
  if (op == MOVE_EVENT && !t->dragging) {
    inspect_links(t, x, y, e);
  }
  if ((op == MOVE_EVENT || op == UP_EVENT) && t->dragging) {
    if (t->anchor != pos) {
      t->clicks = 0;
      set_selection(t, pos < t->anchor ? pos : t->anchor,
                    (pos < t->anchor ? t->anchor : pos) + 1);
    } else {
      set_selection(t, 0, 0);
    }
    if (op == UP_EVENT) {
      t->dragging = false;
    }
  }
  if (op == CLICK_EVENT && !t->end) {
    link_event(t->hovered, "activate", e);
  }
  return zxv_boolean(1);
}

static zx_value view_event(zx_value context, zx_value args) {
  XTerm *t = instance(u_at(context, 0));
  if (!t || t->disposed) {
    return zxv_boolean(0);
  }
  t->depth++;
  zx_value result = dispatch_view(t, context, args);
  release_call(t);
  return result;
}

static void update_surface(XTerm *t, zx_value node) {
  XTermView *view = t->view;
  zx_value opts = t->options, props = u_get(node, "props");
  zx_value live = zxv_truth(u_get(opts, "screenReaderMode")) ? zxv_string("polite")
                                                             : zxv_undefined();
  if (!zxv_equal(live, u_get(props, "aria-live"))) {
    u_set(props, "aria-live", live);
  }
  zx_value background = palette(t, 257), family = u_get(opts, "fontFamily");
  double size = u_num(opts, "fontSize"), spacing = u_num(opts, "letterSpacing");
  double height = 1.2 * size * u_num(opts, "lineHeight");
  if (zxv_is_string(u_get(props, "style")) && zxv_equal(view->background, background) &&
      zxv_equal(view->family, family) && view->size == size &&
      view->spacing == spacing && view->line_height == height) {
    return;
  }
  view->background = background;
  view->family = family;
  view->size = size;
  view->spacing = spacing;
  view->line_height = height;
  zx_value style =
      zxv_concat(zxv_string("display:flex;flex-direction:column;overflow:hidden;text-"
                            "align:left;white-space:pre;background:"),
                 background);
  style = zxv_concat(u_suffix(style, ";font-family:"), family);
  style = u_number_suffix(u_suffix(style, ";font-size:"), size, "px;");
  style = u_number_suffix(u_suffix(style, "letter-spacing:"), spacing, "px;");
  style = u_number_suffix(u_suffix(style, "line-height:"), height, "px;");
  u_set(props, "style", style);
}

static zx_value open_view(XTerm *t, zx_value parent) {
  if (!t->view) {
    t->view = calloc(1, sizeof *t->view);
    if (!t->view) {
      zxv_throw(zxv_string("Cannot allocate terminal view"));
    }
  }
  zx_value node = u_node("div", "xterm", zxv_bind(screen_rows, t->term));
  if (t->synchronized) {
    update_surface(t, node);
  }
  u_attr(node, "id", u_pixels("xterm-", t->id, ""));
  u_attr(node, "tabIndex", zxv_number(0));
  u_attr(node, "onFrame", zxv_bind(blink_frame, t->term));
  u_attr(node, "role", zxv_string("textbox"));
  u_attr(node, "aria-label", u_get(xterm_strings(), "promptLabel"));
  const char *names[] = {"onKeyDown",     "onWheel",     "onPointerDown",
                         "onPointerMove", "onPointerUp", "onClick",
                         "onFocus",       "onBlur",      "onPointerLeave"};
  for (size_t i = 0; i < u_count(names); i++) {
    u_attr(node, names[i], u_bind(view_event, t->term, i, 0));
  }
  u_set(t->term, "element", node);
  u_set(t->term, "textarea", node);
  if (u_is_object(parent) && zxv_is_array(u_get(parent, "children"))) {
    u_push(u_get(parent, "children"), node);
  }
  render(t, 0, t->state->rows - 1);
  return node;
}
