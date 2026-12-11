#include "commands.h"
#include "terminal.h"
#include "services.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  ZxRuntime *runtime;
  GPtrArray *sessions;
  int base, next_image, next_session;
  cairo_surface_t *backdrop;
  int opacity;
} Pool;

static void release_terminal(void *term) {
  terminal_close(term);
}

static void dispose(void *data) {
  Pool *pool = data;
  zx_image_provider_close(pool->runtime, pool);
  g_ptr_array_unref(pool->sessions);
  if (pool->backdrop) {
    cairo_surface_destroy(pool->backdrop);
  }
  g_free(pool);
}

static const ZxClass pool_class = {"TerminalSessions", dispose, NULL};

static void dispose_backdrop(void *image) {
  cairo_surface_destroy(image);
}

static const ZxClass backdrop_class = {"TerminalBackdrop", dispose_backdrop, NULL};

static ZxValue read_text(ZxRuntime *r, const char *base, const char *name) {
  char *path = g_build_filename(base, "terminal", name, NULL);
  char *contents = NULL;
  gsize length = 0;
  ZxValue result = zx_null();
  if (g_file_get_contents(path, &contents, &length, NULL)) {
    if (length <= 1024 * 1024 && g_utf8_validate(contents, length, NULL)) {
      result = zx_utf8(r, contents);
    }
  } else if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
    result = zx_utf8(r, "");
  }
  g_free(contents);
  g_free(path);
  return result;
}

static ZxValue write_text(ZxRuntime *r, const ZxValue *args, size_t count,
                          const char *base, const char *name, const char *operation) {
  size_t length;
  char *contents = zx_check_string(r, args, count, 0, &length, operation);
  char *directory = g_build_filename(base, "terminal", NULL);
  char *path = g_build_filename(directory, name, NULL);
  bool written = length <= 1024 * 1024 && g_mkdir_with_parents(directory, 0700) == 0 &&
                 g_file_set_contents_full(path, contents, length,
                                          G_FILE_SET_CONTENTS_CONSISTENT, 0600, NULL);
  g_free(path);
  g_free(directory);
  free(contents);
  return zx_boolean(written);
}

static int image_load(void *data, int id, const unsigned char **bytes, size_t *length,
                      const char **mime, int *edge) {
  Pool *pool = data;
  for (guint i = 0; i < pool->sessions->len; i++) {
    Terminal *term = g_ptr_array_index(pool->sessions, i);
    if (term->image == id && term->pixels) {
      *bytes = term->pixels;
      *length = term->pixels_length;
      *mime = "image/x-ziran-rgba";
      *edge = 0;
      return 1;
    }
  }
  return 0;
}

static Pool *get_pool(const ZxValue *args, size_t count) {
  return zx_check_userdata(args, count, 0, &pool_class, "terminal session pool");
}

static int number(const ZxValue *args, size_t count, size_t index, int low, int high) {
  double value = zx_check_number(args, count, index, "terminal");
  return isfinite(value) ? (int)CLAMP(value, low, high) : low;
}

static Terminal *get_session(Pool *pool, int id, guint *index) {
  for (guint i = 0; i < pool->sessions->len; i++) {
    Terminal *term = g_ptr_array_index(pool->sessions, i);
    if (term->id == id) {
      *index = i;
      return term;
    }
  }
  return NULL;
}

static ZxValue create(ZxRuntime *r) {
  Pool *pool = g_new0(Pool, 1);
  pool->runtime = r;
  pool->sessions = g_ptr_array_new_with_free_func(release_terminal);
  pool->opacity = 100;
  pool->base = zx_image_provider(r, image_load, NULL, pool);
  return zx_userdata(r, &pool_class, pool, zx_object(r, NULL, NULL, 0));
}

static ZxValue load_backdrop(ZxRuntime *r, const ZxValue *args, size_t count) {
  size_t length;
  char *path = zx_check_string(r, args, count, 0, &length, "terminal.loadBackdrop");
  cairo_surface_t *image = NULL;
  if (length && !memchr(path, '\0', length)) {
    image = terminal_load_backdrop(path);
  }
  free(path);
  return image ? zx_userdata(r, &backdrop_class, image, zx_object(r, NULL, NULL, 0))
               : zx_null();
}

static void set_backdrop(const ZxValue *args, size_t count) {
  Pool *pool = get_pool(args, count);
  int opacity = number(args, count, 2, 0, 100);
  cairo_surface_t *image =
      args[1].type == ZX_NULL
          ? NULL
          : zx_check_userdata(args, count, 1, &backdrop_class, "terminal backdrop");
  if (image != pool->backdrop || opacity != pool->opacity) {
    if (image) {
      cairo_surface_reference(image);
    }
    if (pool->backdrop) {
      cairo_surface_destroy(pool->backdrop);
    }
    pool->backdrop = image;
    pool->opacity = opacity;
    for (guint index = 0; index < pool->sessions->len; index++) {
      Terminal *term = g_ptr_array_index(pool->sessions, index);
      term->dirty = true;
    }
  }
}

static ZxValue open_session(ZxRuntime *r, const ZxValue *args, size_t count) {
  Pool *pool = get_pool(args, count);
  if (pool->sessions->len >= 64 || pool->next_session == G_MAXINT) {
    return zx_number(0);
  }
  char *shell = zx_check_string(r, args, count, 1, NULL, "terminal.open");
  char *cwd = zx_check_string(r, args, count, 2, NULL, "terminal.open");
  char *command = zx_check_string(r, args, count, 3, NULL, "terminal.open");
  int history = number(args, count, 4, -1, 100000);
  Terminal *term = g_new0(Terminal, 1);
  bool started = terminal_open(term, shell, cwd, command, history);
  free(shell);
  free(cwd);
  free(command);
  if (!started) {
    terminal_close(term);
    return zx_number(0);
  }
  term->id = ++pool->next_session;
  g_ptr_array_add(pool->sessions, term);
  return zx_number(term->id);
}

static ZxValue state(ZxRuntime *r, Terminal *term) {
  terminal_pump(term);
  char *title = g_utf8_make_valid(term->title, term->title_length);
  ZxValue keys[] = {zx_utf8(r, "title"), zx_utf8(r, "status"), zx_utf8(r, "clipboard")};
  ZxValue values[] = {zx_utf8(r, title), zx_number(term->status),
                      term->clipboard_write ? zx_utf8(r, term->clipboard_write)
                                            : zx_null()};
  g_free(title);
  g_clear_pointer(&term->clipboard_write, g_free);
  return zx_object(r, keys, values, G_N_ELEMENTS(keys));
}

static ZxValue profile(ZxRuntime *r, Terminal *term, const ZxValue *args,
                       size_t count) {
  char *requested_font = zx_check_string(r, args, count, 0, NULL, "terminal.profile");
  char *font = terminal_font(requested_font);
  free(requested_font);
  if (!font) {
    return zx_boolean(false);
  }
  g_free(term->font);
  term->font = font;
  term->font_size = number(args, count, 1, 8, 72);
  terminal_history_limit(term, number(args, count, 2, -1, 100000));
  term->foreground = number(args, count, 3, 0, 0xffffff);
  term->background = number(args, count, 4, 0, 0xffffff);
  term->cursor_color = number(args, count, 5, 0, 0xffffff);
  term->selection_foreground = number(args, count, 6, 0, 0xffffff);
  term->selection_background = number(args, count, 7, 0, 0xffffff);
  term->default_shape = number(args, count, 8, 1, 3);
  term->allow_bold = count > 9 && zx_truth(args[9]);
  vterm_state_set_ambiguous_width(term->state, count > 10 && zx_truth(args[10]));
  terminal_colors(term);
  terminal_measure(term);
  return zx_boolean(true);
}

static ZxValue frame(Pool *pool, Terminal *term, const ZxValue *args, size_t count) {
  if (!term->font) {
    return zx_number(0);
  }
  int width = number(args, count, 0, 1, 4096);
  int height = number(args, count, 1, 1, 4096);
  bool blink = count > 2 && zx_truth(args[2]);
  if (blink != term->blink_on) {
    term->blink_on = blink;
    term->dirty |= term->cursor_blink && term->cursor_visible && !term->offset;
  }
  if (width != term->width || height != term->height) {
    term->width = width;
    term->height = height;
    term->dirty = true;
  }
  int rows = CLAMP((height - 8) / term->cell_height, 1, TERMINAL_MAX_ROWS);
  int columns = CLAMP((width - 12) / term->cell_width, 1, 1024);
  terminal_resize(term, rows, columns);
  if (term->dirty && terminal_draw(term, pool->backdrop, pool->opacity)) {
    if (pool->next_image >= ZX_IMAGE_SPAN - 1) {
      pool->next_image = 0;
    }
    term->image = pool->base + ++pool->next_image;
  }
  return zx_number(term->image);
}

static VTermKey key_code(const char *name) {
  const struct {
    const char *name;
    VTermKey code;
  } keys[] = {
      {"Enter", VTERM_KEY_ENTER},         {"Tab", VTERM_KEY_TAB},
      {"Backspace", VTERM_KEY_BACKSPACE}, {"Escape", VTERM_KEY_ESCAPE},
      {"ArrowUp", VTERM_KEY_UP},          {"ArrowDown", VTERM_KEY_DOWN},
      {"ArrowLeft", VTERM_KEY_LEFT},      {"ArrowRight", VTERM_KEY_RIGHT},
      {"Insert", VTERM_KEY_INS},          {"Delete", VTERM_KEY_DEL},
      {"Home", VTERM_KEY_HOME},           {"End", VTERM_KEY_END},
      {"PageUp", VTERM_KEY_PAGEUP},       {"PageDown", VTERM_KEY_PAGEDOWN},
  };

  for (size_t i = 0; i < G_N_ELEMENTS(keys); i++) {
    if (!strcmp(name, keys[i].name)) {
      return keys[i].code;
    }
  }
  if (name[0] == 'F' && g_ascii_isdigit(name[1])) {
    int function = atoi(name + 1);
    if (function >= 1 && function <= 12) {
      return VTERM_KEY_FUNCTION(function);
    }
  }
  return VTERM_KEY_NONE;
}

static ZxValue input(ZxRuntime *r, Terminal *term, const ZxValue *args, size_t count) {
  if (term->fd < 0) {
    return zx_boolean(false);
  }
  char *key = zx_check_string(r, args, count, 0, NULL, "terminal.key");
  VTermModifier mods = number(args, count, 1, 0, VTERM_ALL_MODS_MASK);
  int binding = number(args, count, 2, 0, 3);
  VTermKey code = key_code(key);
  bool accepted = *key && (code || g_utf8_validate(key, -1, NULL));
  if (accepted) {
    terminal_scroll(term, -term->offset);
    terminal_select(term, 0, 0, 4);
    if (binding == 1) {
      terminal_queue(term, "\b", 1);
    } else if (binding == 2) {
      terminal_queue(term, "\177", 1);
    } else if (binding == 3) {
      vterm_keyboard_key(term->vt, VTERM_KEY_DEL, mods);
    } else if (code) {
      vterm_keyboard_key(term->vt, code, mods);
    } else {
      for (const char *p = key; *p; p = g_utf8_next_char(p)) {
        vterm_keyboard_unichar(term->vt, g_utf8_get_char(p), mods & ~VTERM_MOD_SHIFT);
      }
    }
  }
  free(key);
  return zx_boolean(accepted);
}

static ZxValue paste(ZxRuntime *r, Terminal *term, const ZxValue *args, size_t count) {
  size_t length;
  char *text = zx_check_string(r, args, count, 0, &length, "terminal.paste");
  terminal_scroll(term, -term->offset);
  terminal_select(term, 0, 0, 4);
  // Prevent pasted control bytes from ending a bracketed paste early.
  size_t used = 0;
  for (size_t i = 0; i < length; i++) {
    unsigned char ch = text[i];
    if (ch == '\r' && i + 1 < length && text[i + 1] == '\n') {
      continue;
    }
    if (ch == '\n' || ch == '\r') {
      text[used++] = '\r';
    } else if (ch == '\t' || (ch >= ' ' && ch != 127)) {
      text[used++] = ch;
    }
  }
  if (used <= 4 * 1024 * 1024 && used + term->output->len + 12 <= 8 * 1024 * 1024) {
    vterm_keyboard_start_paste(term->vt);
    terminal_queue(term, text, used);
    vterm_keyboard_end_paste(term->vt);
  }
  free(text);
  return zx_void();
}

static ZxValue pointer(Terminal *term, const ZxValue *args, size_t count) {
  if (!term->cell_width || !term->cell_height) {
    return zx_boolean(false);
  }
  int x = number(args, count, 0, -32768, 32768),
      y = number(args, count, 1, -32768, 32768);
  int mode = number(args, count, 2, 0, 7), button = number(args, count, 3, 0, 5);
  VTermModifier mods = number(args, count, 4, 0, VTERM_ALL_MODS_MASK);
  if (term->mouse_mode && !term->offset && !(mods & VTERM_MOD_SHIFT) &&
      (mode < 3 || mode == 5)) {
    int row = CLAMP((y - 4) / term->cell_height, 0, term->rows - 1);
    int col = CLAMP((x - 6) / term->cell_width, 0, term->columns - 1);
    vterm_mouse_move(term->vt, row, col, mods);
    if (mode != 1 && button) {
      vterm_mouse_button(term->vt, button, mode != 2, mods);
    }
    return zx_boolean(true);
  }
  if (mode != 5 && (mode >= 3 || button == 1 || mode == 1)) {
    terminal_select(term, x, y, mode);
  }
  return zx_boolean(false);
}

static ZxValue text_value(ZxRuntime *r, char *text) {
  ZxValue value = zx_utf8(r, text ? text : "");
  g_free(text);
  return value;
}

static ZxValue session(ZxRuntime *r, const ZxValue *args, size_t count) {
  Pool *pool = get_pool(args, count);
  int id = number(args, count, 1, 0, G_MAXINT);
  int op = number(args, count, 2, TERMINAL_CLOSE, TERMINAL_LINK_AT);
  guint index;
  Terminal *term = get_session(pool, id, &index);
  if (!term) {
    return zx_null();
  }
  if (count != 4 || args[3].type != ZX_ARRAY) {
    zx_error("terminal session operation requires an argument array");
  }
  count = args[3].heap->length;
  args = args[3].heap->items;
  switch (op) {
  case TERMINAL_CLOSE:
    g_ptr_array_remove_index_fast(pool->sessions, index);
    break;
  case TERMINAL_POLL:
    return state(r, term);
  case TERMINAL_DIRECTORY:
    return text_value(r, terminal_cwd(term));
  case TERMINAL_PROFILE:
    return profile(r, term, args, count);
  case TERMINAL_FRAME:
    return frame(pool, term, args, count);
  case TERMINAL_KEY:
    return input(r, term, args, count);
  case TERMINAL_PASTE:
    return paste(r, term, args, count);
  case TERMINAL_POINTER:
    return pointer(term, args, count);
  case TERMINAL_SCROLL: {
    int rows = number(args, count, 0, -100000, 100000);
    if (count > 1 && zx_truth(args[1])) {
      rows *= MAX(1, term->rows - 1);
    }
    terminal_scroll(term, rows);
    break;
  }
  case TERMINAL_SELECTION:
    return text_value(r, terminal_selection(term));
  case TERMINAL_FIND: {
    char *query = zx_check_string(r, args, count, 0, NULL, "terminal.find");
    int direction = number(args, count, 1, -1, 1);
    bool found = terminal_find(term, query, direction < 0 ? -1 : 1);
    free(query);
    return zx_boolean(found);
  }
  case TERMINAL_SCROLL_OFFSET:
    return zx_number(term->offset);
  case TERMINAL_LINK_AT: {
    int x = number(args, count, 0, -32768, 32768);
    int y = number(args, count, 1, -32768, 32768);
    char *link = terminal_link_at(term, x, y);
    return link ? text_value(r, link) : zx_null();
  }
  }
  return zx_void();
}

static ZxValue call(ZxRuntime *r, void *state, ZxValue request) {
  (void)state;
  if (request.type != ZX_ARRAY || !request.heap->length) {
    zx_error("terminal service requires a command array");
  }
  const ZxValue *items = request.heap->items;
  double command = zx_check_number(items, request.heap->length, 0, "terminal service");
  if (!(command >= TERMINAL_CREATE && command <= TERMINAL_SESSION) ||
      floor(command) != command) {
    zx_error("invalid terminal service command");
  }
  const ZxValue *args = items + 1;
  size_t count = request.heap->length - 1;
  switch ((TerminalCommand)command) {
  case TERMINAL_CREATE:
    return create(r);
  case TERMINAL_LOAD_BACKDROP:
    return load_backdrop(r, args, count);
  case TERMINAL_SET_BACKDROP:
    set_backdrop(args, count);
    return zx_boolean(true);
  case TERMINAL_CONFIG_READ:
    return read_text(r, g_get_user_config_dir(), "config");
  case TERMINAL_CONFIG_WRITE:
    return write_text(r, args, count, g_get_user_config_dir(), "config",
                      "terminal.configWrite");
  case TERMINAL_SESSION_READ:
    return read_text(r, g_get_user_state_dir(), "session");
  case TERMINAL_SESSION_WRITE:
    return write_text(r, args, count, g_get_user_state_dir(), "session",
                      "terminal.sessionWrite");
  case TERMINAL_OPEN:
    return open_session(r, args, count);
  case TERMINAL_SESSION: {
    ZxValue result = session(r, args, count);
    return result.type == ZX_VOID ? zx_boolean(true) : result;
  }
  }
  zx_error("invalid terminal service command");
}

void zx_terminal_prepare(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_value_service(r, "terminal", call, NULL, NULL);
}
