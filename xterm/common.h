#ifndef ZIRAN_XTERM_COMMON_H
#define ZIRAN_XTERM_COMMON_H
#include "../engine_access.h"
#include "../vendor/libvterm/src/vterm_internal.h"
#include "../../ui/components.h"
#include <stdlib.h>

// A suspended extension retains just the decoded command. The engine has
// already consumed its terminator and owns all parsing of subsequent bytes.
typedef struct {
  int kind, index, count, final;
  bool waiting, resuming;
  char leader[CSI_LEADER_MAX + 1], middle[INTERMED_MAX + 2];
  long params[CSI_ARGS_MAX];
  zx_value rest;
} ParserContinuation;

// A terminal owns one common engine. No separate cursor, screen or VT parser.
typedef struct {
  ParserContinuation suspended;
  int id, trimmed, tab_width, scrollback;
  VTerm *vt;
  VTermState *state;
  const VTermParserCallbacks *next;
  zx_value term, options, events, modes, buffer, unicode, handlers, markers, addons;
  zx_value decorations, links, joiners, hovered, overrides;
  zx_value title, title_stack, pending, queue;
  zx_value selection, cached_rows;
  struct XTermView *view;
  int start, end, anchor, joiner_id, serial, cursor_style, depth;
  double last_press;
  int clicks;
  bool reverse_wrap, synchronized, x10, pixel_mouse, blink_hidden, writing, disposed,
      focused, dragging, check_extended;
  char *fragment;
  size_t used, capacity;
  VTermScreenCell *normal;
  bool *wrapped;
  int saved_rows, saved_cols, preceding;
  char input[256];
  unsigned char carry[4];
  int carry_length;
} XTerm;

static XTerm *instances[64];
static int next_marker;
static zx_value strings;
zx_value xterm_strings(void);
static int initialized;

static XTerm *instance(zx_value term) {
  int n = (int)u_num(term, "_slot");
  if (n < 0 || n >= 64 || !instances[n] || !zxv_equal(instances[n]->term, term)) {
    return NULL;
  }
  return instances[n];
}

static int number_at(zx_value args, int i, int initial) {
  return zxv_is_number(u_at(args, i)) ? u_int(args, i) : initial;
}

static int clamp(int n, int low, int high) {
  return n < low ? low : n > high ? high : n;
}

/* The code units of a string, or the items of an array, from FIRST up to END. */
static zx_value part(zx_value s, int first, int end) {
  return zxv_is_string(s) ? zxv_units(s, first, end - first)
                          : zxv_range(s, first, end - first);
}

static void merge(zx_value dest, zx_value src) {
  if (!u_is_object(src)) {
    return;
  }
  zx_value keys = zxv_keys(src);
  for (int i = 0; i < (int)u_length(keys); i++) {
    zx_value key = u_at(keys, i);
    zxv_set(dest, key, zxv_get(src, key));
  }
}

static void remove_item(zx_value items, zx_value item) {
  for (int i = 0; i < (int)u_length(items); i++) {
    if (zxv_equal(u_at(items, i), item)) {
      zxv_splice(items, i, 1, zxv_undefined());
      break;
    }
  }
}

static zx_value dispose_entry(zx_value context, zx_value args) {
  zx_value item = u_at(context, 1);
  if (!zxv_truth(u_get(item, "isDisposed"))) {
    u_set(item, "isDisposed", zxv_boolean(1));
    remove_item(u_at(context, 0), item);
    if (zxv_is_number(u_get(item, "line"))) {
      u_number(item, "line", -1);
    }
    zx_value listeners = u_get(item, "_dispose");
    while (u_length(listeners)) {
      zx_value listener = u_at(zxv_splice(listeners, 0, 1, zxv_undefined()), 0);
      zxv_call0(u_get(listener, "callback"));
    }
  }
  return zxv_undefined();
}

static zx_value registration(zx_value items, zx_value item) {
  u_push(items, item);
  u_set(item, "isDisposed", zxv_boolean(0));
  u_set(item, "dispose", zxv_bind(dispose_entry, zxv_list(items, item)));
  return item;
}

static zx_value subscribe(zx_value items, zx_value args) {
  zx_value item = registration(items, zxv_record("callback", u_at(args, 0)));
  if (zxv_is_array(u_at(args, 2))) {
    u_push(u_at(args, 2), item);
  }
  return item;
}

static void emit_list(zx_value items, zx_value value) {
  int n = (int)u_length(items);
  if (!n) {
    return;
  }
  // A single listener is already a stable snapshot across its callback.
  zx_value copy = n == 1 ? items : part(items, 0, n);
  for (int i = 0; i < n; i++) {
    zx_value item = u_at(copy, i);
    if (!zxv_truth(u_get(item, "isDisposed"))) {
      zxv_call1(u_get(item, "callback"), value);
    }
  }
}

static void event(zx_value target, zx_value events, const char *name) {
  zx_value items = zxv_array();
  u_set(events, name, items);
  u_set(target, name, zxv_bind(subscribe, items));
}

static void emit(XTerm *t, const char *name, zx_value value) {
  emit_list(u_get(t->events, name), value);
}

static void dispose_all(zx_value items) {
  while (u_length(items)) {
    zxv_call0(u_get(u_at(items, 0), "dispose"));
  }
}

static void sync_buffer(XTerm *t);
static void set_selection(XTerm *t, int first, int last);
static void render(XTerm *t, int first, int last);
static void render_changes(XTerm *t);
static void destroy_view(XTerm *t);
static void refresh_options(XTerm *t);
static void send(XTerm *t, zx_value data, bool user);
static void drain(XTerm *t, bool binary);
static void scroll_to(XTerm *t, int row);
static void set_focus(XTerm *t, bool focus);
static zx_value open_view(XTerm *t, zx_value parent);
static void reset_terminal(XTerm *t);
static zx_value resume_handler(zx_value term, zx_value result);
static zx_value failed_handler(zx_value term, zx_value error);
static void destroy(XTerm *t);
static void leave_link(XTerm *t, zx_value event);

static void release_call(XTerm *t) {
  if (!--t->depth && t->disposed) {
    destroy(t);
  }
}
#endif
