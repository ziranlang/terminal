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
  Terminal *session = term;
  terminal_stop(session);
  if (session->surface) {
    cairo_surface_destroy(session->surface);
  }
  g_byte_array_unref(session->output);
  g_free(session->font);
  g_free(session->cwd);
  g_free(session->pixels);
  g_free(session->display);
  g_free(session->display_selection);
  g_free(session);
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
      term->dirty = term->full_dirty = true;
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
  (void)history;
  term->rows = 24;
  term->columns = 80;
  term->fd = term->status = -1;
  term->output = g_byte_array_new();
  bool started = terminal_spawn(term, shell, cwd, command);
  free(shell);
  free(cwd);
  free(command);
  if (!started) {
    release_terminal(term);
    return zx_number(0);
  }
  term->id = ++pool->next_session;
  g_ptr_array_add(pool->sessions, term);
  return zx_number(term->id);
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

  term->foreground = number(args, count, 3, 0, 0xffffff);
  term->background = number(args, count, 4, 0, 0xffffff);
  term->cursor_color = number(args, count, 5, 0, 0xffffff);
  term->selection_foreground = number(args, count, 6, 0, 0xffffff);
  term->selection_background = number(args, count, 7, 0, 0xffffff);
  term->default_shape = number(args, count, 8, 1, 3);
  term->allow_bold = count > 9 && zx_truth(args[9]);
  term->dirty = term->full_dirty = true;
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
    if (term->cursor_blink && term->cursor_visible && !term->offset) {
      term->dirty = true;
      term->dirty_rows[term->cursor.row] = true;
    }
  }
  if (width != term->width || height != term->height) {
    term->width = width;
    term->height = height;
    term->dirty = term->full_dirty = true;
  }
  if (term->dirty && terminal_draw(term, pool->backdrop, pool->opacity)) {
    if (pool->next_image >= ZX_IMAGE_SPAN - 1) {
      pool->next_image = 0;
    }
    term->image = pool->base + ++pool->next_image;
  }
  return zx_number(term->image);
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
    zx_error("terminal session requires an argument array");
  }
  count = args[3].heap->length;
  args = args[3].heap->items;
  switch (op) {
  case TERMINAL_CLOSE:
    g_ptr_array_remove_index_fast(pool->sessions, index);
    return zx_boolean(true);
  case TERMINAL_DIRECTORY:
    return text_value(r, terminal_cwd(term));
  case TERMINAL_PROFILE:
    return profile(r, term, args, count);
  default:
    zx_error("terminal model operation requires the portable terminal entry");
  }
}

static ZxValue property(ZxRuntime *r, ZxValue object, const char *name) {
  return zx_get(r, object, zx_utf8(r, name));
}

static int integer_property(ZxRuntime *r, ZxValue object, const char *name, int low,
                            int high) {
  ZxValue value = property(r, object, name);
  return number(&value, 1, 0, low, high);
}

__attribute__((weak)) const char *platform_clipboard_read_sync(void);

static ZxValue transport(ZxRuntime *r, const ZxValue *args, size_t count) {
  Pool *pool = get_pool(args, count);
  int id = number(args, count, 1, 0, G_MAXINT);
  if (count != 5 || args[2].type != ZX_NUMBER ||
      args[2].number != TERMINAL_TRANSPORT_VERSION || args[4].type != ZX_ARRAY) {
    zx_error("unsupported terminal transport version or payload");
  }
  int op = number(args, count, 3, TERMINAL_IO_READ, TERMINAL_IO_CLIPBOARD);
  guint index;
  Terminal *term = get_session(pool, id, &index);
  if (!term) {
    return zx_null();
  }
  count = args[4].heap->length;
  args = args[4].heap->items;
  switch (op) {
  case TERMINAL_IO_READ: {
    GByteArray *bytes = terminal_read(term);
    ZxValue result = zx_object(r, NULL, NULL, 0);
    ZxValue payload = zx_array(r, NULL, 0);
    for (guint i = 0; i < bytes->len; i++) {
      zx_set(r, payload, zx_number(i), zx_number(bytes->data[i]));
    }
    zx_set(r, result, zx_utf8(r, "bytes"), payload);
    zx_set(r, result, zx_utf8(r, "status"), zx_number(term->status));
    zx_set(r, result, zx_utf8(r, "writable"), zx_boolean(term->fd >= 0));
    zx_set(r, result, zx_utf8(r, "pending"), zx_number(term->output->len));
    g_byte_array_unref(bytes);
    return result;
  }
  case TERMINAL_IO_WRITE: {
    if (!count || args[0].type != ZX_ARRAY ||
        args[0].heap->length > TERMINAL_TRANSFER_LIMIT) {
      zx_error("terminal write requires at most 65536 bytes");
    }
    ZxHeap *array = args[0].heap;
    unsigned char bytes[TERMINAL_TRANSFER_LIMIT];
    for (size_t i = 0; i < array->length; i++) {
      double byte = zx_check_number(array->items, array->length, i, "terminal byte");
      if (!(byte >= 0 && byte <= 255) || floor(byte) != byte) {
        zx_error("invalid terminal byte");
      }
      bytes[i] = (unsigned char)byte;
    }
    if (term->fd < 0 || array->length > 8 * 1024 * 1024 - term->output->len) {
      return zx_boolean(false);
    }
    terminal_queue(term, (const char *)bytes, array->length);
    return zx_boolean(true);
  }
  case TERMINAL_IO_RESIZE:
    terminal_resize(term, number(args, count, 0, 1, TERMINAL_MAX_ROWS),
                    number(args, count, 1, 1, 1024));
    return zx_boolean(true);
  case TERMINAL_IO_CLIPBOARD: {
    const char *text =
        platform_clipboard_read_sync ? platform_clipboard_read_sync() : NULL;
    return text ? zx_utf8(r, text) : zx_null();
  }
  case TERMINAL_IO_MEASURE: {
    ZxValue result = zx_array(r, NULL, 0);
    zx_set(r, result, zx_number(0), zx_number(term->cell_width));
    zx_set(r, result, zx_number(1), zx_number(term->cell_height));
    return result;
  }
  case TERMINAL_IO_DRAW: {
    if (count != 4) {
      zx_error("terminal draw requires dimensions, blink and a snapshot");
    }
    ZxValue view = args[3];
    if (view.type != ZX_NULL) {
      int rows = integer_property(r, view, "rows", 1, TERMINAL_MAX_ROWS);
      int columns = integer_property(r, view, "columns", 1, 1024);
      size_t length = (size_t)rows * columns;
      if (rows != term->display_rows || columns != term->display_columns ||
          !term->display) {
        term->full_dirty = true;
        term->display = g_realloc_n(term->display, length, sizeof *term->display);
        term->display_selection = g_realloc_n(term->display_selection, length,
                                              sizeof *term->display_selection);
      }
      term->display_length = length;
      term->display_rows = rows;
      term->display_columns = columns;
      term->rows = rows;
      term->columns = columns;
      term->offset = integer_property(r, view, "offset", 0, G_MAXINT);
      term->history_count = integer_property(r, view, "history", 0, G_MAXINT);
      ZxValue cursor = property(r, view, "cursor");
      term->cursor = (VTermPos){integer_property(r, cursor, "row", 0, rows - 1),
                                integer_property(r, cursor, "column", 0, columns - 1)};
      term->cursor_visible = zx_truth(property(r, cursor, "visible"));
      term->cursor_blink = zx_truth(property(r, cursor, "blink"));
      term->cursor_shape = integer_property(r, cursor, "shape", 0, 3);
      ZxValue lines = property(r, view, "lines");
      if (lines.type != ZX_ARRAY || lines.heap->length != (size_t)rows) {
        zx_error("invalid terminal display rows");
      }
      for (int row = 0; row < rows; row++) {
        ZxValue line = lines.heap->items[row];
        if (line.type == ZX_NULL) {
          continue;
        }
        term->dirty_rows[row] = true;
        if (line.type != ZX_ARRAY || line.heap->length != (size_t)columns) {
          zx_error("invalid terminal display columns");
        }
        for (int col = 0; col < columns; col++) {
          size_t at = (size_t)row * columns + col;
          VTermScreenCell *cell = &term->display[at];
          *cell = (VTermScreenCell){0};
          ZxValue value = line.heap->items[col];
          ZxValue chars = property(r, value, "chars");
          if (chars.type != ZX_ARRAY || chars.heap->length > VTERM_MAX_CHARS_PER_CELL) {
            zx_error("invalid terminal cell text");
          }
          for (size_t c = 0; c < chars.heap->length; c++) {
            cell->chars[c] = (uint32_t)zx_check_number(
                chars.heap->items, chars.heap->length, c, "terminal scalar");
          }
          cell->width = integer_property(r, value, "width", 0, 2);
          unsigned fg = integer_property(r, value, "foreground", 0, 0xffffff),
                   bg = integer_property(r, value, "background", 0, 0xffffff);
          cell->fg =
              (VTermColor){.rgb = {.red = fg >> 16, .green = fg >> 8, .blue = fg}};
          cell->bg =
              (VTermColor){.rgb = {.red = bg >> 16, .green = bg >> 8, .blue = bg}};
          if (zx_truth(property(r, value, "defaultBackground"))) {
            cell->bg.type |= VTERM_COLOR_DEFAULT_BG;
          }
          unsigned attrs = integer_property(r, value, "attributes", 0, 0x3ffff);
          cell->attrs.bold = attrs & 1;
          cell->attrs.underline = (attrs >> 1) & 3;
          cell->attrs.italic = (attrs >> 3) & 1;
          cell->attrs.blink = (attrs >> 4) & 1;
          cell->attrs.reverse = (attrs >> 5) & 1;
          cell->attrs.conceal = (attrs >> 6) & 1;
          cell->attrs.strike = (attrs >> 7) & 1;
          cell->hyperlink = property(r, value, "hyperlink").type != ZX_NULL;
          term->display_selection[at] = zx_truth(property(r, value, "selected"));
        }
      }
      term->dirty = true;
    }
    return frame(pool, term, args, 3);
  }
  }
  return zx_null();
}

static ZxValue call(ZxRuntime *r, void *state, ZxValue request) {
  (void)state;
  if (request.type != ZX_ARRAY || !request.heap->length) {
    zx_error("terminal service requires a command array");
  }
  const ZxValue *items = request.heap->items;
  double command = zx_check_number(items, request.heap->length, 0, "terminal service");
  if (!(command >= TERMINAL_CREATE && command <= TERMINAL_CAPABILITIES) ||
      floor(command) != command) {
    zx_error("invalid terminal service command");
  }
  const ZxValue *args = items + 1;
  size_t count = request.heap->length - 1;
  switch ((TerminalCommand)command) {
  case TERMINAL_CAPABILITIES: {
    ZxValue result = zx_object(r, NULL, NULL, 0);
    zx_set(r, result, zx_utf8(r, "version"), zx_number(TERMINAL_TRANSPORT_VERSION));
    zx_set(r, result, zx_utf8(r, "pty"), zx_boolean(true));
    zx_set(r, result, zx_utf8(r, "drawing"), zx_boolean(true));
    zx_set(r, result, zx_utf8(r, "clipboard"),
           zx_boolean(platform_clipboard_read_sync != NULL));
    zx_set(r, result, zx_utf8(r, "reason"), zx_utf8(r, ""));
    return result;
  }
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
  case TERMINAL_TRANSPORT:
    return transport(r, args, count);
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
