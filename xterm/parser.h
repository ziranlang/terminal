#include "charsets.h"

// Chain the parser already driving VTermState. Interceptors run newest first,
// and consume a sequence only when they return true.
enum { CSI_HANDLER, DCS_HANDLER, ESC_HANDLER, OSC_HANDLER, CONTROL_HANDLER };

static zx_value identifier(zx_value id) {
  zx_value prefix = u_get(id, "prefix"), mid = u_get(id, "intermediates");
  return zxv_concat(zxv_concat(zxv_is_string(prefix) ? prefix : zxv_string(""),
                               zxv_is_string(mid) ? mid : zxv_string("")),
                    u_get(id, "final"));
}

static zx_value add_handler(zx_value context, zx_value args) {
  int kind = u_int(context, 1);
  zx_value id = u_at(args, 0);
  if (kind != OSC_HANDLER) {
    id = identifier(id);
  }
  return registration(u_at(context, 0), zxv_record("kind", zxv_number(kind), "id", id,
                                                   "callback", u_at(args, 1)));
}

static bool handle(XTerm *t, int kind, zx_value id, zx_value args) {
  ParserContinuation *pending = &t->suspended;
  int start = (int)u_length(t->handlers);
  if (pending->resuming) {
    start = clamp(pending->index, 0, start);
    pending->resuming = false;
  }
  for (int i = start - 1; i >= 0; i--) {
    zx_value item = u_at(t->handlers, i);
    if ((int)u_num(item, "kind") == kind && zxv_equal(u_get(item, "id"), id)) {
      sync_buffer(t);
      zx_value response = zxv_call(u_get(item, "callback"), args);
      zx_value info = zxv_promise_info(response);
      if (zxv_is_array(info)) {
        if (u_is(u_at(info, 0), "pending")) {
          pending->waiting = true;
          pending->kind = kind;
          pending->index = i;
          zxv_awaitable_react(response, zxv_callback(resume_handler),
                              zxv_callback(failed_handler), t->term);
          return true;
        }
        if (u_is(u_at(info, 0), "rejected")) {
          zxv_throw(u_at(info, 1));
        }
        response = u_at(info, 1);
      }
      if (zxv_truth(response)) {
        return true;
      }
    }
  }
  return false;
}

static zx_value parameters(const long *args, int count) {
  zx_value params = zxv_array();
  for (int i = 0; i < count; i++) {
    u_push(params, zxv_number(CSI_ARG_OR(args[i], 0)));
    if (CSI_ARG_HAS_MORE(args[i])) {
      zx_value sub = zxv_array();
      while (i + 1 < count && CSI_ARG_HAS_MORE(args[i])) {
        i++;
        u_push(sub,
               zxv_number(CSI_ARG_IS_MISSING(args[i]) ? -1 : (int)CSI_ARG(args[i])));
      }
      u_push(params, sub);
    }
  }
  return params;
}

static int control(unsigned char code, void *user) {
  XTerm *t = user;
  VTermState *s = t->state;
  if (code >= 0x80 && code <= 0x9f && u_length(t->handlers) &&
      handle(t, ESC_HANDLER, zxv_char(code - 0x40), zxv_array())) {
    if (t->suspended.waiting) {
      t->suspended.final = code;
      t->suspended.kind = CONTROL_HANDLER;
    }
    return 1;
  }
  if (code == 8 && s->at_phantom) {
    s->at_phantom = 0;
    return 1;
  }
  if (code == 8 && t->reverse_wrap && s->mode.autowrap && !s->pos.col &&
      s->pos.row > s->scrollregion_top && s->lineinfo[s->pos.row].continuation) {
    s->lineinfo[s->pos.row].continuation = 0;
    s->pos.row--;
    s->pos.col = s->cols - 1;
    return 1;
  }
  int result = t->next->control(code, s);
  if (code == 7) {
    emit(t, "onBell", zxv_undefined());
  }
  if (code >= 10 && code <= 12) {
    emit(t, "onLineFeed", zxv_undefined());
  }
  return result;
}

static int escape(const char *bytes, size_t n, void *user) {
  XTerm *t = user;
  if (u_length(t->handlers) && handle(t, ESC_HANDLER, zxv_string(bytes), zxv_array())) {
    if (t->suspended.waiting) {
      if (bytes != t->suspended.middle) {
        memcpy(t->suspended.middle, bytes, n + 1);
      }
      t->suspended.count = n;
    }
    return 1;
  }
  if (n == 1 && bytes[0] == 'c') {
    reset_terminal(t);
    return 1;
  }
  if (n == 1 && strchr("|}~", bytes[0])) {
    t->state->gl_set = 127 - bytes[0];
    return 1;
  }
  if (n == 2 && bytes[0] == '%' && (bytes[1] == '@' || bytes[1] == 'G')) {
    t->state->gl_set = 0;
    return t->next->escape("(B", 2, t->state);
  }
  if (n == 2 && strchr("()*+-./", bytes[0])) {
    return designate(t, bytes);
  }
  int result = t->next->escape(bytes, n, t->state);
  if (n == 2 && !strcmp(bytes, "#8")) {
    t->state->pos = (VTermPos){0, 0};
    t->state->at_phantom = 0;
  }
  return result;
}

static void update_pen(XTerm *t, const long *args, int count, unsigned previous,
                       unsigned background) {
  VTermState *s = t->state;
  int fg = previous & (DIM | OVERLINE | PALETTE_256), bg = background & PALETTE_256;
  for (int i = 0; i < count; i++) {
    int p = CSI_ARG_OR(args[i], 0);
    if (!p) {
      fg = bg = 0;
    }
    if (p == 2) {
      fg |= DIM;
    }
    if (p == 22) {
      fg &= ~DIM;
    }
    if (p == 53) {
      fg |= OVERLINE;
    }
    if (p == 55) {
      fg &= ~OVERLINE;
    }
    if ((p >= 30 && p <= 39) || (p >= 90 && p <= 97)) {
      fg &= ~PALETTE_256;
    }
    if ((p >= 40 && p <= 49) || (p >= 100 && p <= 107)) {
      bg &= ~PALETTE_256;
    }
    if ((p == 38 || p == 48 || p == 58) && i + 1 < count) {
      int mode = CSI_ARG_OR(args[i + 1], 0);
      if (mode == 5 && p == 38) {
        fg |= PALETTE_256;
      }
      if (mode == 5 && p == 48) {
        bg |= PALETTE_256;
      }
      if (!CSI_ARG_HAS_MORE(args[i])) {
        i += mode == 5 ? 2 : 4;
      }
    }
    while (i < count && CSI_ARG_HAS_MORE(args[i])) {
      i++;
    }
  }
  s->pen.fg.type = (s->pen.fg.type & 7) | fg;
  s->pen.bg.type = (s->pen.bg.type & 7) | bg;
  VTermValue value = {.color = s->pen.fg};
  s->callbacks->setpenattr(VTERM_ATTR_FOREGROUND, &value, s->cbdata);
  value.color = s->pen.bg;
  s->callbacks->setpenattr(VTERM_ATTR_BACKGROUND, &value, s->cbdata);
}

static void title_changed(XTerm *t, zx_value title) {
  t->title = title;
  emit(t, "onTitleChange", title);
}

// DECRPM distinguishes mutable flags (1 or 2), permanently set/reset modes
// (3 or 4), and unsupported modes (0). Query the current engine state.
static int mode_report(XTerm *t, int mode, bool dec) {
  VTermState *s = t->state;
  if (!dec) {
    switch (mode) {
    case 2:
      return 4;
    case 4:
      return s->mode.insert ? 1 : 2;
    case 12:
      return 3;
    case 20:
      return s->mode.newline ? 1 : 2;
    default:
      return 0;
    }
  }
  switch (mode) {
  case 1:
    return s->mode.cursor ? 1 : 2;
  case 3:
    if (!zxv_truth(u_get(u_get(t->options, "windowOptions"), "setWinLines"))) {
      return 0;
    }
    return s->cols == 80 ? 2 : s->cols == 132 ? 1 : 0;
  case 6:
    return s->mode.origin ? 1 : 2;
  case 7:
    return s->mode.autowrap ? 1 : 2;
  case 8:
    return 3;
  case 9:
    return t->x10 ? 1 : 2;
  case 12:
    return zxv_truth(u_get(t->options, "cursorBlink")) ? 1 : 2;
  case 25:
    return s->mode.cursor_visible ? 1 : 2;
  case 45:
    return t->reverse_wrap ? 1 : 2;
  case 66:
    return s->mode.keypad ? 1 : 2;
  case 67:
  case 1005:
  case 1015:
    return 4;
  case 1000:
    return !t->x10 && s->mouse_flags == MOUSE_WANT_CLICK ? 1 : 2;
  case 1002:
    return (s->mouse_flags & MOUSE_WANT_DRAG) && !(s->mouse_flags & MOUSE_WANT_MOVE)
               ? 1
               : 2;
  case 1003:
    return s->mouse_flags & MOUSE_WANT_MOVE ? 1 : 2;
  case 1004:
    return s->mode.report_focus ? 1 : 2;
  case 1006:
    return s->mouse_protocol == MOUSE_SGR && !t->pixel_mouse ? 1 : 2;
  case 1016:
    return t->pixel_mouse ? 1 : 2;
  case 1048:
    return 1;
  case 47:
  case 1047:
  case 1049:
    return s->mode.alt_screen ? 1 : 2;
  case 2004:
    return s->mode.bracketpaste ? 1 : 2;
  case 2026:
    return t->synchronized ? 1 : 2;
  default:
    return 0;
  }
}

static void scroll_on_erase(XTerm *t) {
  VTermState *s = t->state;
  int lines = s->rows;
  while (lines > 0) {
    VTermScreenCell cell;
    int x = s->cols;
    while (x > 0) {
      vterm_screen_get_cell(t->vt->screen, (VTermPos){lines - 1, x - 1}, &cell);
      if (cell.chars[0]) {
        break;
      }
      x--;
    }
    if (x) {
      break;
    }
    lines--;
  }
  VTermRect area = {0, s->rows, 0, s->cols};
  for (int i = 0; i < lines; i++) {
    s->callbacks->scrollrect(area, 1, 0, s->cbdata);
    memmove(s->lineinfo, s->lineinfo + 1, (s->rows - 1) * sizeof *s->lineinfo);
    s->lineinfo[s->rows - 1] = (VTermLineInfo){0};
  }
}

static int csi(const char *leader, const long *args, int count, const char *mid,
               char cmd, void *user) {
  XTerm *t = user;
  VTermState *s = t->state;
  int p = CSI_ARG_OR(args[0], 0);
  if (u_length(t->handlers)) {
    zx_value id = zxv_concat(
        zxv_concat(zxv_string(leader ? leader : ""), zxv_string(mid ? mid : "")),
        zxv_char(cmd));
    if (handle(t, CSI_HANDLER, id, zxv_list(parameters(args, count)))) {
      ParserContinuation *pending = &t->suspended;
      if (pending->waiting) {
        pending->final = cmd;
        pending->count = count;
        if (pending->params != args) {
          memcpy(pending->params, args, count * sizeof *args);
        }
        if (pending->leader != leader) {
          strcpy(pending->leader, leader ? leader : "");
        }
        if (pending->middle != mid) {
          strcpy(pending->middle, mid ? mid : "");
        }
      }
      return 1;
    }
  }
  // Pure cursor positioning has no xterm-specific side effects or reply.
  if (!leader && !mid && (cmd == 'H' || cmd == 'f') &&
      !terminal_engine_has_output(t->id)) {
    return t->next->csi(NULL, args, count, NULL, cmd, s);
  }
  if (!mid && !leader && (cmd == 's' || cmd == 'u')) {
    return t->next->escape(cmd == 's' ? "7" : "8", 1, s);
  }
  if (!mid && cmd == 'c' && !p && (!leader || leader[0] == '>')) {
    send(t, zxv_string(leader ? "\033[>0;276;0c" : "\033[?1;2c"), false);
    return 1;
  }
  if (!mid && leader && leader[0] == '?' && cmd == 'n') {
    if (p == 6) {
      send(
          t,
          u_number_suffix(u_pixels("\033[?", s->pos.row + 1, ";"), s->pos.col + 1, "R"),
          false);
    }
    return 1;
  }
  if (!mid && !leader && cmd == 't') {
    zx_value opts = u_get(t->options, "windowOptions");
    if (p == 22 && zxv_truth(u_get(opts, "pushTitle"))) {
      u_push(t->title_stack, t->title);
    }
    if (p == 23 && zxv_truth(u_get(opts, "popTitle")) && u_length(t->title_stack)) {
      title_changed(t, u_at(zxv_splice(t->title_stack, u_length(t->title_stack) - 1, 1,
                                       zxv_undefined()),
                            0));
    }
    if (p == 18 && zxv_truth(u_get(opts, "getWinSizeChars"))) {
      send(t, u_number_suffix(u_pixels("\033[8;", s->rows, ";"), s->cols, "t"), false);
    }
    return 1;
  }
  if (leader && leader[0] == '?' && !mid && (cmd == 'h' || cmd == 'l')) {
    bool on = cmd == 'h';
    for (int i = 0; i < count; i++) {
      long value = CSI_ARG_OR(args[i], 0);
      if (value == 3) {
        if (zxv_truth(u_get(u_get(t->options, "windowOptions"), "setWinLines"))) {
          zxv_call2(u_get(t->term, "resize"), zxv_number(on ? 132 : 80),
                    zxv_number(s->rows));
          reset_terminal(t);
        }
        continue;
      }
      if (value == 12) {
        u_set(t->options, "cursorBlink", zxv_boolean(on));
      }
      if (value == 1005 || value == 1015) {
        continue;
      }
      if (value == 1006 || value == 1016) {
        t->pixel_mouse = on && value == 1016;
        value = 1006;
      }
      if (value == 45) {
        t->reverse_wrap = on;
      }
      if (value == 66) {
        s->mode.keypad = on;
      }
      if (value == 2026) {
        t->synchronized = on;
      }
      if (value == 9 || value == 1000 || value == 1002 || value == 1003) {
        t->x10 = value == 9 && on;
        if (value == 9) {
          value = 1000;
        }
      }
      if (value == 47) {
        value = 1047;
      }
      bool alt = value == 1047 || value == 1049;
      if (alt && on == s->mode.alt_screen) {
        continue;
      }
      if (alt && on) {
        sync_buffer(t);
        save_normal(t);
      }
      t->next->csi(leader, &value, 1, NULL, cmd, s);
      if (alt) {
        if (!on) {
          release_normal(t);
        }
        sync_buffer(t);
      }
    }
    return 1;
  }
  if (!leader && mid && mid[0] == ' ' && (cmd == 'A' || cmd == '@')) {
    VTermRect rect = {s->scrollregion_top, SCROLLREGION_BOTTOM(s), 0, s->cols};
    if (s->pos.row >= rect.start_row && s->pos.row < rect.end_row) {
      int amount = clamp(p, 1, s->cols);
      s->callbacks->scrollrect(rect, 0, cmd == 'A' ? -amount : amount, s->cbdata);
      for (int y = rect.start_row; y < rect.end_row; y++) {
        s->lineinfo[y].continuation = 0;
      }
    }
    return 1;
  }
  if ((!leader || leader[0] == '?') && mid && mid[0] == '$' && cmd == 'p') {
    int reply = mode_report(t, p, leader != NULL);
    send(t, u_number_suffix(u_pixels(leader ? "\033[?" : "\033[", p, ";"), reply, "$y"),
         false);
    return 1;
  }
  if (!mid && cmd == 'J' && p == 2 &&
      zxv_truth(u_get(t->options, "scrollOnEraseInDisplay"))) {
    scroll_on_erase(t);
    return 1;
  }
  if (!leader && mid && mid[0] == ' ' && cmd == 'q' && p <= 6) {
    t->cursor_style = p;
  }
  bool suppress = !leader && !mid && (cmd == 'S' || cmd == 'M');
  if (suppress) {
    terminal_engine_suppress_history(t->id, true);
  }
  unsigned fg = s->pen.fg.type, bg = s->pen.bg.type;
  int result = t->next->csi(leader, args, count, mid, cmd, s);
  if (suppress) {
    terminal_engine_suppress_history(t->id, false);
  }
  if (!mid && !leader && cmd == 'm') {
    update_pen(t, args, count, fg, bg);
  }
  if (!mid && !leader && cmd == 'J' && p == 3) {
    terminal_engine_clear_history(t->id);
    dispose_all(t->markers);
  }
  if (!mid && !leader && (cmd == 'L' || cmd == 'M') &&
      s->pos.row >= s->scrollregion_top && s->pos.row < SCROLLREGION_BOTTOM(s)) {
    s->pos.col = 0;
  }
  if (!mid && !leader && cmd == 'h' && p == 20) {
    u_set(t->options, "convertEol", zxv_boolean(1));
  }
  if (!mid && !leader && cmd == 'l' && p == 20) {
    u_set(t->options, "convertEol", zxv_boolean(0));
  }
  if (terminal_engine_has_output(t->id)) {
    drain(t, false);
  }
  return result;
}

static bool collect(XTerm *t, VTermStringFragment frag) {
  if (frag.initial) {
    t->used = 0;
  }
  size_t needed = t->used + frag.len + 1;
  if (needed > t->capacity) {
    size_t size = needed * 2;
    char *bytes = realloc(t->fragment, size);
    if (!bytes) {
      zxv_throw(zxv_string("Cannot collect terminal string"));
      return false;
    }
    t->fragment = bytes;
    t->capacity = size;
  }
  if (frag.len) {
    memcpy(t->fragment + t->used, frag.str, frag.len);
  }
  t->used += frag.len;
  t->fragment[t->used] = 0;
  return frag.final;
}

static int osc(int command, VTermStringFragment frag, void *user) {
  XTerm *t = user;
  if (!collect(t, frag)) {
    return 1;
  }
  zx_value text = zxv_string(t->fragment);
  if (handle(t, OSC_HANDLER, zxv_number(command), zxv_list(text))) {
    if (t->suspended.waiting) {
      t->suspended.final = command;
    }
    return 1;
  }
  if (command == 0 || command == 2) {
    title_changed(t, text);
  }
  if (command == 4 || (command >= 10 && command <= 12) || command == 104 ||
      (command >= 110 && command <= 112)) {
    return color_sequence(t, command, text);
  }
  VTermStringFragment whole = {
      .str = t->fragment, .len = t->used, .initial = 1, .final = 1};
  return t->next->osc(command, whole, t->state);
}

static int dcs(const char *cmd, size_t length, VTermStringFragment frag, void *user) {
  XTerm *t = user;
  if (!collect(t, frag)) {
    return 1;
  }
  char id[CSI_LEADER_MAX + 1] = {0};
  int n = 0, count = 1;
  long params[CSI_LEADER_MAX + 1] = {0};
  for (size_t i = 0; i < length; i++) {
    if (cmd[i] >= '0' && cmd[i] <= '9') {
      params[count - 1] = params[count - 1] * 10 + cmd[i] - '0';
    } else if (cmd[i] == ';') {
      count++;
    } else {
      id[n++] = cmd[i];
    }
  }
  zx_value text = zxv_string(t->fragment);
  if (handle(t, DCS_HANDLER, zxv_string(id),
             zxv_list(text, parameters(params, count)))) {
    if (t->suspended.waiting) {
      t->suspended.count = length;
      if (t->suspended.leader != cmd) {
        memcpy(t->suspended.leader, cmd, length);
      }
    }
    return 1;
  }
  if (!strcmp(id, "$q") && u_is(text, " q")) {
    zx_value style = u_get(t->options, "cursorStyle");
    int shape = u_is(style, "block") ? 2 : u_is(style, "underline") ? 4 : 6;
    if (zxv_truth(u_get(t->options, "cursorBlink"))) {
      shape--;
    }
    send(t, u_pixels("\033P1$r", shape, " q\033\\"), false);
    return 1;
  }
  if (!strcmp(id, "$q") && u_is(text, "m")) {
    send(t, zxv_string("\033P1$r0m\033\\"), false);
    return 1;
  }
  VTermStringFragment whole = {
      .str = t->fragment, .len = t->used, .initial = 1, .final = 1};
  int result = t->next->dcs(cmd, length, whole, t->state);
  drain(t, false);
  return result;
}

static void continue_command(XTerm *t) {
  ParserContinuation *p = &t->suspended;
  VTermStringFragment end = {.final = 1};
  p->resuming = true;
  switch (p->kind) {
  case CSI_HANDLER:
    csi(p->leader[0] ? p->leader : NULL, p->params, p->count,
        p->middle[0] ? p->middle : NULL, p->final, t);
    break;
  case OSC_HANDLER:
    osc(p->final, end, t);
    break;
  case DCS_HANDLER:
    dcs(p->leader, p->count, end, t);
    break;
  case ESC_HANDLER:
    escape(p->middle, p->count, t);
    break;
  default:
    control(p->final, t);
    break;
  }
  p->resuming = false;
}

#include "unicode.h"

static int parse_resize(int rows, int cols, void *user) {
  XTerm *t = user;
  return t->next->resize(rows, cols, t->state);
}

static const VTermParserCallbacks intercept = {.text = parse_text,
                                               .control = control,
                                               .escape = escape,
                                               .csi = csi,
                                               .dcs = dcs,
                                               .osc = osc,
                                               .resize = parse_resize};

static void init_parser(XTerm *t) {
  vterm_screen_enable_scroll_batch(t->vt->screen, false);
  t->next = t->vt->parser.callbacks;
  vterm_parser_set_callbacks(t->vt, &intercept, t);
  // xterm.js has its own answers to color and window requests.
  vterm_state_set_unrecognised_fallbacks(t->state, NULL, NULL);
  vterm_parser_set_emit_nul(t->vt, false);
  vterm_screen_keep_cleared(t->vt->screen, false);
  t->handlers = zxv_array();
  zx_value parser = zxv_object();
  const char *names[] = {"registerCsiHandler", "registerDcsHandler",
                         "registerEscHandler", "registerOscHandler"};
  for (int i = 0; i < 4; i++) {
    u_set(parser, names[i], u_bind(add_handler, t->handlers, i, 0));
  }
  u_set(t->term, "parser", parser);
}
