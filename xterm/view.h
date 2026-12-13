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

static zx_value blink_frame(zx_value term, zx_value args) {
  XTerm *t = instance(term);
  if (!t) {
    return zxv_boolean(0);
  }
  bool hidden =
      t->focused && blink_enabled(t) && ((long long)u_at_number(args, 0) / 600) % 2;
  bool changed = hidden != t->blink_hidden;
  t->blink_hidden = hidden;
  return zxv_boolean(changed);
}

static zx_value cell_style(XTerm *t, VTermScreenCell *cell, int x, int y) {
  int fg = color_number(cell->fg), bg = color_number(cell->bg);
  if (fg >= 0 && fg < 8 && cell->attrs.bold &&
      zxv_truth(u_get(t->options, "drawBoldTextInBrightColors"))) {
    fg += 8;
  }
  zx_value ink =
      color_mode(cell->fg) == 3 ? hex_color(fg) : palette(t, fg < 0 ? 256 : fg);
  zx_value paper =
      color_mode(cell->bg) == 3 ? hex_color(bg) : palette(t, bg < 0 ? 257 : bg);
  if (cell->attrs.reverse) {
    zx_value tmp = ink;
    ink = paper;
    paper = tmp;
  }
  for (size_t i = 0; i < u_length(t->decorations); i++) {
    zx_value item = u_at(t->decorations, i), opts = u_get(item, "options");
    int left = (int)u_num(opts, "x"), top = (int)u_num(u_get(item, "marker"), "line");
    int width = (int)u_num(opts, "width"), height = (int)u_num(opts, "height");
    if (!width) {
      width = 1;
    }
    if (!height) {
      height = 1;
    }
    if (u_is(u_get(opts, "anchor"), "right")) {
      left = t->state->cols - left - width;
    }
    if (x >= left && x < left + width && y >= top && y < top + height) {
      if (zxv_is_string(u_get(opts, "foregroundColor"))) {
        ink = u_get(opts, "foregroundColor");
      }
      if (zxv_is_string(u_get(opts, "backgroundColor"))) {
        paper = u_get(opts, "backgroundColor");
      }
    }
  }
  int pos = y * t->state->cols + x;
  if (pos >= t->start && pos < t->end) {
    ink = themed(t, "selectionForeground", ink);
    paper = themed(t, "selectionBackground", zxv_string("#384969"));
    if (!t->focused) {
      paper = themed(t, "selectionInactiveBackground", paper);
    }
  }
  zx_value style = zxv_string("");
  if (y == terminal_engine_base(t->id) + t->state->pos.row && x == t->state->pos.col &&
      t->state->mode.cursor_visible && !(t->focused && t->blink_hidden)) {
    zx_value shape =
        u_get(t->options, t->focused ? "cursorStyle" : "cursorInactiveStyle");
    if (t->focused && t->cursor_style) {
      shape = zxv_string(t->cursor_style <= 2   ? "block"
                         : t->cursor_style <= 4 ? "underline"
                                                : "bar");
    }
    zx_value cursor = palette(t, 258);
    if (u_is(shape, "block")) {
      ink = themed(t, "cursorAccent", palette(t, 257));
      paper = cursor;
    } else if (!u_is(shape, "none")) {
      zx_value rule =
          u_is(shape, "bar")
              ? u_pixels("border-left:", u_num(t->options, "cursorWidth"), "px solid ")
              : zxv_string(u_is(shape, "underline") ? "border-bottom:2px solid "
                                                    : "outline:1px solid ");
      style = u_suffix(zxv_concat(rule, cursor), ";");
    }
  }
  style = zxv_concat(u_suffix(style, "color:"), cell->attrs.conceal ? paper : ink);
  style = zxv_concat(u_suffix(style, ";background:"), paper);
  style = zxv_concat(u_suffix(style, ";font-weight:"),
                     zxv_to_string(u_get(t->options, cell->attrs.bold ? "fontWeightBold"
                                                                      : "fontWeight")));
  if (cell->attrs.italic) {
    style = u_suffix(style, ";font-style:italic");
  }
  if (cell->fg.type & DIM) {
    style = u_suffix(style, ";opacity:0.5");
  }
  bool underline = cell->attrs.underline || cell->hyperlink;
  if (contains_link(t->hovered, x, y)) {
    zx_value decor = u_get(t->hovered, "decorations");
    if (!u_is_object(decor) || zxv_truth(u_get(decor, "pointerCursor"))) {
      style = u_suffix(style, ";cursor:pointer");
    }
    if (!u_is_object(decor) || zxv_truth(u_get(decor, "underline"))) {
      underline = true;
    }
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

static zx_value screen_rows(zx_value term, zx_value args) {
  XTerm *t = instance(term);
  zx_value rows = zxv_array();
  if (!t) {
    return rows;
  }
  if (t->synchronized) {
    return t->cached_rows;
  }
  int top = terminal_engine_base(t->id) - terminal_engine_offset(t->id);
  for (int y = 0; y < t->state->rows; y++) {
    zx_value runs = zxv_array(), style = zxv_string(""), text = zxv_string("");
    int offset = 0;
    for (int x = 0; x < t->state->cols; x++) {
      VTermScreenCell cell;
      terminal_engine_cell(t->id, top + y, x, &cell);
      if (cell.chars[0] == UINT32_MAX) {
        continue;
      }
      zx_value next = cell_style(t, &cell, x, top + y);
      bool joined = false;
      for (size_t i = 0; i < u_length(t->joiners); i++) {
        zx_value ranges = u_at(u_get(u_at(t->joiners, i), "ranges"), y);
        for (size_t j = 0; j < u_length(ranges); j++) {
          zx_value range = u_at(ranges, j);
          if (offset >= u_int(range, 0) && offset < u_int(range, 1)) {
            joined = true;
            break;
          }
        }
      }
      if (joined) {
        next = u_suffix(next, ";font-variant-ligatures:common-ligatures contextual");
      }
      if (!zxv_equal(next, style)) {
        span(runs, text, style);
        text = zxv_string("");
        style = next;
      }
      zx_value glyph = cell.chars[0] ? terminal_engine_text(&cell) : zxv_char(160);
      offset += u_length(glyph);
      text = zxv_concat(text, glyph);
    }
    span(runs, text, style);
    zx_value row = u_node("div", "xterm-row", runs);
    u_attr(row, "style", zxv_string("white-space:pre;flex-shrink:0"));
    u_push(rows, row);
  }
  t->cached_rows = rows;
  return rows;
}

static void render(XTerm *t, int first, int last) {
  if (!u_is_object(u_get(t->term, "element")) || t->synchronized) {
    return;
  }
  int top = terminal_engine_base(t->id) - terminal_engine_offset(t->id);
  for (int y = first; y <= last && y < t->state->rows && u_length(t->joiners); y++) {
    if (y < 0) {
      continue;
    }
    zx_value line =
        zxv_call1(u_get(u_get(t->buffer, "active"), "getLine"), zxv_number(y + top));
    zx_value text = zxv_call1(u_get(line, "translateToString"), zxv_boolean(1));

    for (size_t i = 0; i < u_length(t->joiners); i++) {
      zx_value joiner = u_at(t->joiners, i);
      zx_value ranges = zxv_call1(u_get(joiner, "callback"), text);
      zxv_set(u_get(joiner, "ranges"), zxv_number(y), ranges);
    }
  }
  for (size_t i = 0; i < u_length(t->decorations); i++) {
    zx_value d = u_at(t->decorations, i);
    int y = (int)u_num(u_get(d, "marker"), "line") - top;
    if (y < first || y > last) {
      continue;
    }
    if (!u_is_object(u_get(d, "element"))) {
      u_set(d, "element", u_node("div", "xterm-decoration", zxv_undefined()));
    }
    emit_list(u_get(d, "_render"), u_get(d, "element"));
  }
  emit(t, "onRender", zxv_record("start", zxv_number(first), "end", zxv_number(last)));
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
  zx_value e = u_at(args, 0),
           id = u_get(u_get(u_get(t->term, "element"), "props"), "id");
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
      if (!zxv_truth(terminal_engine_key(t->id, u_get(e, "key"), mods))) {
        return zxv_boolean(0);
      }
      zx_value key = output_string(t, false);
      emit(t, "onKey", zxv_record("key", key, "domEvent", e));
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
  y += terminal_engine_base(t->id) - terminal_engine_offset(t->id);
  int pos = y * t->state->cols + x;
  if (op == DOWN_EVENT) {
    t->anchor = pos;
    t->dragging = true;
    set_selection(t, 0, 0);
  }
  if (op == MOVE_EVENT && !t->dragging) {
    inspect_links(t, x, y, e);
  }
  if ((op == MOVE_EVENT || op == UP_EVENT) && t->dragging) {
    if (t->anchor != pos) {
      set_selection(t, pos < t->anchor ? pos : t->anchor,
                    (pos < t->anchor ? t->anchor : pos) + 1);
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

static zx_value open_view(XTerm *t, zx_value parent) {
  zx_value node = u_node("div", "xterm", zxv_bind(screen_rows, t->term));
  zx_value opts = t->options;
  zx_value style =
      zxv_concat(zxv_string("display:flex;flex-direction:column;overflow:hidden;text-"
                            "align:left;white-space:pre;background:"),
                 palette(t, 257));
  style = zxv_concat(u_suffix(style, ";font-family:"), u_get(opts, "fontFamily"));
  style =
      u_number_suffix(u_suffix(style, ";font-size:"), u_num(opts, "fontSize"), "px;");
  style = u_number_suffix(u_suffix(style, "letter-spacing:"),
                          u_num(opts, "letterSpacing"), "px;");
  style =
      u_number_suffix(u_suffix(style, "line-height:"),
                      1.2 * u_num(opts, "fontSize") * u_num(opts, "lineHeight"), "px;");
  u_attr(node, "id", u_pixels("xterm-", t->id, ""));
  u_attr(node, "style", style);
  u_attr(node, "tabIndex", zxv_number(0));
  u_attr(node, "onFrame", zxv_bind(blink_frame, t->term));
  if (zxv_truth(u_get(opts, "screenReaderMode"))) {
    u_attr(node, "aria-live", zxv_string("polite"));
  }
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
