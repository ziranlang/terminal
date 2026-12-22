static void scroll_to(XTerm *t, int row) {
  int base = terminal_engine_base(t->id),
      current = base - terminal_engine_offset(t->id);
  row = clamp(row, 0, base);
  if (current != row) {
    terminal_engine_scroll(t->id, current - row);
    sync_buffer(t);
    emit(t, "onScroll", zxv_number(row));
    render_changes(t);
  }
}

static void log_data(XTerm *t, zx_value data, bool sending) {
  zx_value logger = u_get(t->options, "logger"), level = u_get(t->options, "logLevel");
  if (!u_is_object(logger) || !(u_is(level, "trace") || u_is(level, "debug"))) {
    return;
  }
  zx_value codes = zxv_array(), text = zxv_is_string(data) ? data : zxv_string("");
  for (int i = 0; i < (int)u_length(data); i++) {
    int code = zxv_is_string(data) ? u_code(data, i) : u_int(data, i);
    u_push(codes, zxv_number(code));
    if (!zxv_is_string(data)) {
      text = zxv_concat(text, zxv_char(code));
    }
  }
  zx_value prefix = zxv_string(sending ? "sending data \"" : "parsing data  \"");
  zxv_call1(u_get(logger, "debug"), u_suffix(zxv_concat(prefix, text), "\""));
  if (u_is(level, "trace")) {
    zxv_call2(u_get(logger, "trace"),
              zxv_string(sending ? "sending data (codes)" : "parsing data (codes)"),
              codes);
  }
}

static void send(XTerm *t, zx_value data, bool user) {
  if (zxv_truth(u_get(t->options, "disableStdin"))) {
    return;
  }
  if (user) {
    if (zxv_truth(u_get(t->options, "scrollOnUserInput")) &&
        terminal_engine_offset(t->id)) {
      scroll_to(t, terminal_engine_base(t->id));
    }
    if (t->end) {
      set_selection(t, 0, 0);
    }
  }
  log_data(t, data, true);
  emit(t, "onData", data);
}

static zx_value output_string(XTerm *t, bool binary) {
  zx_value result = zxv_string("");
  while (terminal_engine_has_output(t->id)) {
    zx_value bytes = terminal_engine_output(t->id);
    for (int i = 0; i < (int)u_length(bytes); i++) {
      unsigned c = u_int(bytes, i);
      if (!binary && c >= 192) {
        int n = c < 224 ? 1 : c < 240 ? 2 : 3;
        c &= 127 >> (n + 1);
        while (n-- && i + 1 < (int)u_length(bytes)) {
          i++;
          c = (c << 6) | (u_int(bytes, i) & 63);
        }
        if (c > 65535) {
          c -= 65536;
          result = zxv_concat(result, zxv_char(0xd800 + (c >> 10)));
          c = 0xdc00 + (c & 1023);
        }
      }
      result = zxv_concat(result, zxv_char(c));
    }
  }
  return result;
}

static void drain(XTerm *t, bool binary) {
  zx_value value = output_string(t, binary);
  if (u_length(value)) {
    if (binary) {
      emit(t, "onBinary", value);
    } else {
      send(t, value, false);
    }
  }
}

static void set_focus(XTerm *t, bool focus) {
  if (t->focused == focus) {
    return;
  }
  t->focused = focus;
  if (t->state->mode.report_focus) {
    send(t, zxv_string(focus ? "\033[I" : "\033[O"), false);
  }
}

static zx_value marker(XTerm *t, int offset) {
  zx_value listeners = zxv_array();
  int row = terminal_engine_base(t->id) + t->state->pos.row + offset;
  return registration(t->markers, zxv_record("line", zxv_number(row), "id",
                                             zxv_number(++next_marker), "onDispose",
                                             zxv_bind(subscribe, listeners), "_dispose",
                                             listeners));
}

static zx_value decoration(XTerm *t, zx_value options) {
  zx_value mark = u_get(options, "marker");
  if (zxv_truth(u_get(mark, "isDisposed"))) {
    return zxv_undefined();
  }
  zx_value renderers = zxv_array(), listeners = zxv_array();
  zx_value item = registration(
      t->decorations,
      zxv_record("marker", mark, "options", options, "onRender",
                 zxv_bind(subscribe, renderers), "_render", renderers, "onDispose",
                 zxv_bind(subscribe, listeners), "_dispose", listeners));
  zxv_call1(u_get(mark, "onDispose"), u_get(item, "dispose"));
  return item;
}

static void reset_terminal(XTerm *t) {
  if (t->state->mode.alt_screen) {
    long mode = 1049;
    t->next->csi("?", &mode, 1, NULL, 'l', t->state);
    release_normal(t);
  }
  vterm_screen_reset(t->vt->screen, 1);
  terminal_engine_clear_history(t->id);
  t->tab_width = 0;
  t->carry_length = 0;
  t->preceding = 0;
  t->cursor_style = 0;
  t->pixel_mouse = t->x10 = t->reverse_wrap = t->synchronized = false;
  t->pending = zxv_string("");
  t->title_stack = zxv_array();
  dispose_all(t->markers);
  set_selection(t, 0, 0);
  refresh_options(t);
  sync_buffer(t);
}

static void clear_buffer(XTerm *t) {
  VTermState *s = t->state;
  if (!s->pos.row && !terminal_engine_base(t->id)) {
    return;
  }
  VTermRect area = {0, s->rows, 0, s->cols};
  if (s->pos.row) {
    s->callbacks->scrollrect(area, s->pos.row, 0, s->cbdata);
    s->lineinfo[0] = s->lineinfo[s->pos.row];
    s->pos.row = 0;
  }
  area.start_row = 1;
  if (s->rows > 1) {
    s->callbacks->erase(area, 0, s->cbdata);
    memset(s->lineinfo + 1, 0, (s->rows - 1) * sizeof *s->lineinfo);
  }
  terminal_engine_clear_history(t->id);
  dispose_all(t->markers);
  set_selection(t, 0, 0);
  sync_buffer(t);
  emit(t, "onScroll", zxv_number(0));
}

// Reentrant writes stay queued, so this packet owns the scratch buffer until
// the VT returns. Leave split scalars and suspendable commands to feed_ready.
static int prepare_data(XTerm *t, zx_value data) {
  log_data(t, data, false);
  bool text = zxv_is_string(data);
  int size =
      text || zxv_is_array(data) ? (int)zxv_length(data) : (int)u_num(data, "length");
  bool small = size > 0 && size <= (int)sizeof t->input && !t->carry_length &&
               !zxv_length(t->handlers);
  if (text) {
    if (small && !zxv_length(t->pending)) {
      int i = 0;
      for (; i < size; i++) {
        unsigned code = zxv_char_code(data, i);
        if (code >= 128) {
          break;
        }
        t->input[i] = (char)code;
      }
      if (i == size) {
        return size;
      }
    }
    data = zxv_concat(t->pending, data);
    t->pending = zxv_string("");
    int n = (int)u_length(data);
    if (n && u_code(data, n - 1) >= 0xd800 && u_code(data, n - 1) <= 0xdbff) {
      t->pending = part(data, n - 1, n);
      data = part(data, 0, n - 1);
    }
    prepare_bytes(t, terminal_utf8(data));
  } else {
    // Read caller-owned arrays and typed arrays once. Preserve invalid values
    // for whole-packet validation, and never rewrite C1 bytes in the source.
    zx_value bytes = zxv_array();
    for (int i = 0; i < size; i++) {
      zx_value value = u_at(data, i);
      zxv_set(bytes, zxv_number(i), value);
      if (small) {
        double byte = zxv_is_number(value) ? zxv_as_number(value) : -1;
        if (byte >= 0 && byte < 128 && (int)byte == byte) {
          t->input[i] = (char)byte;
        } else {
          small = false;
        }
      }
    }
    if (small && !zxv_length(t->handlers)) {
      return size;
    }
    prepare_bytes(t, bytes);
  }
  return 0;
}

static void write_data(XTerm *t, bool newline, int size) {
  VTermState *s = t->state;
  int x = (s->at_phantom ? s->cols : s->pos.col), y = s->pos.row;
  int top = terminal_engine_base(t->id) - terminal_engine_offset(t->id);
  if (size) {
    if (!terminal_engine_write(t->id, t->input, size)) {
      zxv_throw(zxv_string("Cannot write terminal bytes"));
    }
  } else {
    feed_ready(t);
  }
  if (t->suspended.waiting) {
    return;
  }
  if (newline) {
    terminal_engine_write(t->id, "\r\n", 2);
  }
  sync_buffer(t);
  if (x != (s->at_phantom ? s->cols : s->pos.col) || y != s->pos.row) {
    emit(t, "onCursorMove", zxv_undefined());
  }
  int next = terminal_engine_base(t->id) - terminal_engine_offset(t->id);
  if (top != next) {
    emit(t, "onScroll", zxv_number(next));
  }
  drain(t, false);
  render_changes(t);
}

// Keep the packet at the head of the queue until its parser callbacks settle.
// Reentrant writes append packets without interrupting the active VT call.
static void process_writes(XTerm *t, bool resume) {
  t->writing = true;
  while (!t->disposed && u_length(t->queue)) {
    zx_value packet = u_at(t->queue, 0);
    int size = resume ? 0 : prepare_data(t, u_at(packet, 0));
    resume = false;
    write_data(t, zxv_truth(u_at(packet, 2)), size);
    if (t->suspended.waiting) {
      return;
    }
    zxv_splice(t->queue, 0, 1, zxv_undefined());
    if (u_is_function(u_at(packet, 1))) {
      zxv_call0(u_at(packet, 1));
    }
    emit(t, "onWriteParsed", zxv_undefined());
  }
  t->writing = false;
}

static zx_value failed_handler(zx_value term, zx_value error) {
  (void)term;
  zxv_throw(error);
  return zxv_undefined();
}

static zx_value resume_handler(zx_value term, zx_value result) {
  XTerm *t = instance(term);
  if (t && !t->disposed && t->suspended.waiting) {
    t->depth++;
    t->suspended.waiting = false;
    if (!zxv_truth(result)) {
      continue_command(t);
    }
    if (!t->suspended.waiting) {
      process_writes(t, true);
    }
    release_call(t);
  }
  return zxv_undefined();
}

static void destroy(XTerm *t) {
  leave_link(t, zxv_undefined());
  dispose_all(t->markers);
  dispose_all(t->links);
  dispose_all(t->handlers);
  while (u_length(t->addons)) {
    zx_value addon =
        u_at(zxv_splice(t->addons, u_length(t->addons) - 1, 1, zxv_undefined()), 0);
    zxv_call0(u_get(addon, "dispose"));
  }
  terminal_engine_close(t->id);
  instances[(int)u_num(t->term, "_slot")] = NULL;
  release_normal(t);
  destroy_view(t);
  free(t->fragment);
  free(t);
}
