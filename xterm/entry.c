#include "common.h"
#include "buffer.h"
#include "options.h"
#include "parser.h"
#include "lifecycle.h"
#include "view.h"

enum {
  WRITE,
  WRITELN,
  INPUT,
  PASTE,
  RESIZE,
  RESET,
  CLEAR,
  DISPOSE,
  SCROLL_LINES,
  SCROLL_PAGES,
  SCROLL_TOP,
  SCROLL_BOTTOM,
  SCROLL_LINE,
  SELECT,
  SELECT_ALL,
  SELECT_LINES,
  CLEAR_SELECTION,
  GET_SELECTION,
  GET_POSITION,
  HAS_SELECTION,
  MARKER,
  DECORATION,
  LOAD_ADDON,
  OPEN,
  FOCUS,
  BLUR,
  KEY_HANDLER,
  WHEEL_HANDLER,
  LINK_PROVIDER,
  JOINER,
  REMOVE_JOINER,
  REFRESH,
  ATLAS,
  UNICODE
};

static const char *methods[] = {"write",
                                "writeln",
                                "input",
                                "paste",
                                "resize",
                                "reset",
                                "clear",
                                "dispose",
                                "scrollLines",
                                "scrollPages",
                                "scrollToTop",
                                "scrollToBottom",
                                "scrollToLine",
                                "select",
                                "selectAll",
                                "selectLines",
                                "clearSelection",
                                "getSelection",
                                "getSelectionPosition",
                                "hasSelection",
                                "registerMarker",
                                "registerDecoration",
                                "loadAddon",
                                "open",
                                "focus",
                                "blur",
                                "attachCustomKeyEventHandler",
                                "attachCustomWheelEventHandler",
                                "registerLinkProvider",
                                "registerCharacterJoiner",
                                "deregisterCharacterJoiner",
                                "refresh",
                                "clearTextureAtlas"};

static zx_value dispatch(XTerm *t, zx_value context, zx_value args) {
  int op = u_int(context, 1);
  zx_value value = u_at(args, 0);
  int a = u_int(args, 0), b = u_int(args, 1);
  refresh_options(t);
  int cols = t->state->cols, rows = t->state->rows, base = terminal_engine_base(t->id);
  int top = base - terminal_engine_offset(t->id);
  switch (op) {
  case WRITE:
  case WRITELN:
    u_push(t->queue, zxv_list(value, u_at(args, 1), zxv_boolean(op == WRITELN)));
    if (!t->writing) {
      process_writes(t, false);
    }
    break;
  case INPUT:
    send(t, value, !zxv_equal(u_at(args, 1), zxv_boolean(0)));
    break;
  case PASTE: {
    zx_value data =
        zxv_method2(value, "replaceAll", zxv_string("\r\n"), zxv_string("\r"));
    data = zxv_method2(data, "replaceAll", zxv_string("\n"), zxv_string("\r"));
    if (t->state->mode.bracketpaste &&
        !zxv_truth(u_get(t->options, "ignoreBracketedPasteMode"))) {
      data = u_suffix(zxv_concat(zxv_string("\033[200~"), data), "\033[201~");
    }
    send(t, data, true);
    break;
  }
  case DISPOSE:
    t->disposed = true;
    break;
  case RESIZE:
    a = a < 2 ? 2 : a;
    b = b < 1 ? 1 : b;
    if (a == cols && b == rows) {
      break;
    }
    if (!zxv_truth(terminal_engine_resize(t->id, b, a))) {
      zxv_throw(zxv_string("Invalid terminal dimensions"));
    }
    t->tab_width = 0;
    refresh_options(t);
    sync_buffer(t);
    set_selection(t, 0, 0);
    emit(t, "onResize",
         zxv_record("cols", zxv_number(a), "rows", zxv_number(b), "colsChanged",
                    zxv_boolean(a != cols), "rowsChanged", zxv_boolean(b != rows)));
    render(t, 0, b - 1);
    break;
  case RESET:
    reset_terminal(t);
    render(t, 0, rows - 1);
    break;
  case CLEAR:
    clear_buffer(t);
    render(t, 0, rows - 1);
    break;
  case SCROLL_LINES:
    scroll_to(t, top + a);
    break;
  case SCROLL_PAGES:
    scroll_to(t, top + a * (rows - 1));
    break;
  case SCROLL_TOP:
    scroll_to(t, 0);
    break;
  case SCROLL_BOTTOM:
    scroll_to(t, base);
    break;
  case SCROLL_LINE:
    scroll_to(t, a);
    break;
  case SELECT:
    set_selection(t, b * cols + a, b * cols + a + u_int(args, 2));
    break;
  case SELECT_ALL:
    set_selection(t, 0, (base + rows) * cols);
    break;
  case SELECT_LINES:
    set_selection(t, a * cols, (b + 1) * cols);
    break;
  case CLEAR_SELECTION:
    set_selection(t, 0, 0);
    break;
  case HAS_SELECTION:
    return zxv_boolean(t->end > t->start);
  case GET_SELECTION:
    return terminal_engine_selection(t->id);
  case GET_POSITION:
    return t->selection;
  case MARKER:
    return marker(t, a);
  case DECORATION:
    return decoration(t, value);
  case LOAD_ADDON:
    u_push(t->addons, value);
    zxv_call1(u_get(value, "activate"), t->term);
    break;
  case OPEN:
    return open_view(t, value);
  case FOCUS:
  case BLUR: {
    zx_value el = u_get(t->term, "element");
    if (u_is_object(el)) {
      set_focus(t, op == FOCUS);
      if (zxv_truth(u_get(zxv_ui_capabilities(), "focus"))) {
        zxv_focus(op == FOCUS ? u_get(u_get(el, "props"), "id") : zxv_string(""));
      }
    }
    break;
  }
  case KEY_HANDLER:
    u_set(t->term, "_key", value);
    break;
  case WHEEL_HANDLER:
    u_set(t->term, "_wheel", value);
    break;
  case LINK_PROVIDER:
    return registration(t->links, zxv_record("provider", value));
  case JOINER: {
    int id = t->joiner_id++;
    u_push(t->joiners,
           zxv_record("callback", value, "id", zxv_number(id), "ranges", zxv_array()));
    return zxv_number(id);
  }
  case REMOVE_JOINER:
    for (size_t i = 0; i < u_length(t->joiners); i++) {
      zx_value item = u_at(t->joiners, i);
      if (u_num(item, "id") == a) {
        remove_item(t->joiners, item);
        return zxv_undefined();
      }
    }
    return zxv_undefined();
  case REFRESH:
    render(t, a, b);
    break;
  case ATLAS:
    terminal_engine_redraw(t->id);
    render(t, 0, rows - 1);
    break;
  case UNICODE: {
    zx_value versions = u_get(t->unicode, "versions"),
             version = u_get(value, "version");
    if (u_is_undefined(zxv_get(t->unicode, version))) {
      u_push(versions, version);
    }
    zxv_set(t->unicode, version, value);
    break;
  }
  }
  return zxv_undefined();
}

static zx_value method(zx_value context, zx_value args) {
  XTerm *t = instance(u_at(context, 0));
  if (!t || t->disposed) {
    return zxv_undefined();
  }
  t->depth++;
  zx_value result = dispatch(t, context, args);
  release_call(t);
  return result;
}

zx_value xterm_strings(void) {
  if (!initialized) {
    strings = zxv_record(
        "promptLabel", zxv_string("Terminal input"), "tooMuchOutput",
        zxv_string("Too much output to announce, navigate to rows manually to read"));
    initialized = 1;
  }
  return strings;
}

zx_value xterm_create(zx_value options) {
  int slot = 0;
  while (slot < 64 && instances[slot]) {
    slot++;
  }
  if (slot == 64) {
    zxv_throw(zxv_string("Too many terminals"));
  }
  zx_value opts = defaults();
  merge(opts, options);
  int cols = (int)u_num(opts, "cols"), rows = (int)u_num(opts, "rows"),
      limit = (int)u_num(opts, "scrollback");
  int id = terminal_engine_create(rows < 1 ? 1 : rows, cols < 2 ? 2 : cols, limit);
  if (!id) {
    zxv_throw(zxv_string("Cannot create terminal"));
  }
  XTerm *t = calloc(1, sizeof *t);
  if (!t) {
    terminal_engine_close(id);
    zxv_throw(zxv_string("Cannot allocate terminal"));
  }
  instances[slot] = t;
  t->id = id;
  t->vt = terminal_engine_vt(id);
  t->state = t->vt->state;
  t->options = opts;
  t->scrollback = limit;
  t->events = zxv_object();
  t->queue = zxv_array();
  t->pending = zxv_string("");
  t->title = zxv_string("");
  t->title_stack = zxv_array();
  t->markers = zxv_array();
  t->selection = zxv_undefined();
  t->addons = zxv_array();
  t->decorations = zxv_array();
  t->links = zxv_array();
  t->hovered = zxv_undefined();
  t->joiners = zxv_array();
  t->cached_rows = zxv_array();
  t->overrides = zxv_array();
  t->term =
      zxv_record("_slot", zxv_number(slot), "options", opts, "markers", t->markers);
  t->unicode = zxv_record("register", u_bind(method, t->term, UNICODE, 0), "versions",
                          zxv_list(zxv_string("6")), "activeVersion", zxv_string("6"));
  u_set(t->term, "unicode", t->unicode);
  const char *events[] = {
      "onBell",   "onBinary",   "onCursorMove",      "onData",
      "onKey",    "onLineFeed", "onRender",          "onWriteParsed",
      "onResize", "onScroll",   "onSelectionChange", "onTitleChange"};
  for (size_t i = 0; i < u_count(events); i++) {
    event(t->term, t->events, events[i]);
  }
  for (size_t i = 0; i < u_count(methods); i++) {
    u_set(t->term, methods[i], u_bind(method, t->term, i, 0));
  }
  init_parser(t);
  init_buffers(t);
  refresh_options(t);
  sync_buffer(t);
  return t->term;
}
