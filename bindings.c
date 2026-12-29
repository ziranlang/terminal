#include "commands.h"
#include "terminal.h"
#include "windows.h"
#include "services.h"

#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  ZxRuntime *runtime;
  GPtrArray *sessions;
  int base, next_image, next_session;
  Backdrop backdrop;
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
  g_free(session->encoding);
  g_free(session->program);
  g_strfreev(session->argv);
  g_free(session->pixels);
  g_free(session);
}

static void dispose(void *data) {
  Pool *pool = data;
  zx_image_provider_close(pool->runtime, pool);
  g_ptr_array_unref(pool->sessions);
  if (pool->backdrop.image) {
    cairo_surface_destroy(pool->backdrop.image);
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

static double font_size(const ZxValue *args, size_t count, size_t index) {
  double value = zx_check_number(args, count, index, "terminal font size");
  return value >= 8 && value <= 72 ? value : value > 72 ? 72 : 8;
}

static int exact_integer(const ZxValue *args, size_t count, size_t index, int low,
                         int high) {
  double value = zx_check_number(args, count, index, "terminal protocol integer");
  if (!(value >= low && value <= high) || floor(value) != value) {
    zx_error("invalid terminal protocol integer");
  }
  return (int)value;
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
  pool->backdrop.opacity = 100;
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
  static const char *const styles[] = {"filled", "tiled",     "centered",
                                       "scaled", "stretched", "transparent"};
  int style = FILLED;
  if (count > 3 && args[3].type == ZX_STRING) {
    char *name = zx_to_utf8(pool->runtime, args[3]);
    while (style < TRANSPARENT && strcmp(styles[style], name)) {
      style++;
    }
    bool known = !strcmp(styles[style], name);
    free(name);
    if (!known) {
      zx_error("unknown terminal backdrop style");
    }
  }
  if (image) {
    cairo_surface_reference(image);
  }
  if (pool->backdrop.image) {
    cairo_surface_destroy(pool->backdrop.image);
  }
  pool->backdrop = (Backdrop){image, opacity, style};
}

static ZxValue open_session(ZxRuntime *r, const ZxValue *args, size_t count) {
  Pool *pool = get_pool(args, count);
  if (pool->sessions->len >= 64 || pool->next_session == G_MAXINT) {
    return zx_number(0);
  }
  char *shell = zx_check_string(r, args, count, 1, NULL, "terminal.open");
  char *cwd = zx_check_string(r, args, count, 2, NULL, "terminal.open");
  char *command = zx_check_string(r, args, count, 3, NULL, "terminal.open");
  (void)number(args, count, 4, -1, 100000);
  Terminal *term = g_new0(Terminal, 1);
  term->rows = 24;
  term->columns = 80;
  term->fd = term->directory_fd = term->process_fd = term->status = -1;
  term->output = g_byte_array_new();
  const char *root = getenv("TAIJI_ROOT");
  term->guest = root && *root;
  const char *directory = term->guest && !*cwd ? getenv("TAIJI_DIRECTORY") : cwd;
  term->cwd = g_strdup(directory ? directory : "");
  term->direct = *command && count > 5 && args[5].type == ZX_BOOLEAN && args[5].number;
  if (term->direct) {
    // Xfce's -e accepts shell quoting without expansion or redirections.
    if (g_shell_parse_argv(command, NULL, &term->argv, NULL)) {
      term->program = g_strdup(term->argv[0]);
    }
  } else {
    term->program = g_strdup(shell);
    term->argv = g_new0(char *, 4);
    if (count > 6 && args[6].type == ZX_BOOLEAN && args[6].number) {
      char *name = g_path_get_basename(shell);
      term->argv[0] = g_strconcat("-", name, NULL);
      g_free(name);
    } else {
      term->argv[0] = g_strdup(shell);
    }
    if (*command) {
      term->argv[1] = g_strdup("-c");
      term->argv[2] = g_strdup(command);
    }
  }
  char *encoding = zx_check_string(r, args, count, 7, NULL, "terminal.open");
  (void)terminal_encoding(term, encoding);
  free(encoding);
  bool started = term->program && *term->program && terminal_spawn(term);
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
  term->font_size = font_size(args, count, 1);

  // Validate the shared profile, but only keep the background for rasterization.
  for (size_t i = 3; i <= 7; i++) {
    int color = number(args, count, i, 0, 0xffffff);
    if (i == 4) {
      term->background = color;
    }
  }
  (void)number(args, count, 8, 1, 3);
  term->width_scale = number(args, count, 9, 100, 200);
  term->height_scale = number(args, count, 10, 100, 200);
  terminal_measure(term);
  return zx_boolean(true);
}

static ZxValue frame(ZxRuntime *r, Pool *pool, Terminal *term, const ZxValue *args,
                     size_t count) {
  if (!term->font) {
    return zx_number(0);
  }
  int width = number(args, count, 0, 1, 4096);
  int height = number(args, count, 1, 1, 4096);
  term->width = width;
  term->height = height;
  if (terminal_draw(term, &pool->backdrop, r, args[2])) {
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

/* A string with one byte in each code unit. */
static bool byte_string(const ZxValue *args, size_t count, size_t index,
                        GByteArray *bytes) {
  if (index >= count || args[index].type != ZX_STRING) {
    return false;
  }
  const ZxHeap *text = args[index].heap;
  g_byte_array_set_size(bytes, (guint)text->length);
  for (size_t i = 0; i < text->length; i++) {
    if (text->text[i] > 255) {
      return false;
    }
    bytes->data[i] = (guint8)text->text[i];
  }
  return true;
}

static ZxValue octet_string(ZxRuntime *r, const guint8 *bytes, size_t length) {
  uint16_t *units = g_new(uint16_t, length + 1);
  for (size_t i = 0; i < length; i++) {
    units[i] = bytes[i];
  }
  ZxValue text = zx_string(r, units, length);
  g_free(units);
  return text;
}

typedef struct {
  ZxRuntime *runtime;
  WindowPort *port;
  Terminal *arrived; /* Waits for the portable engine to accept its state. */
  bool woken;
} Port;

static void close_port(Port *port) {
  if (!port->port) {
    return;
  }
  if (port->woken && port->runtime->wake) {
    port->runtime->wake(port->runtime, window_port_descriptor(port->port), 0);
  }
  if (port->arrived) {
    /* The sender keeps the session, so only the copies of its descriptors close. */
    window_forget(port->arrived);
    release_terminal(port->arrived);
  }
  window_port_close(port->port);
  port->port = NULL;
}

static void dispose_port(void *data) {
  close_port(data);
  g_free(data);
}

static const ZxClass port_class = {"TerminalWindowPort", dispose_port, NULL};

static ZxValue open_port(ZxRuntime *r, const ZxValue *args, size_t count) {
  char *group = zx_check_string(r, args, count, 0, NULL, "terminal.openPort");
  WindowPort *opened = window_port_open(group);
  free(group);
  if (!opened) {
    return zx_null();
  }
  Port *port = g_new0(Port, 1);
  port->runtime = r;
  port->port = opened;
  return zx_userdata(r, &port_class, port, zx_object(r, NULL, NULL, 0));
}

static Port *check_port(const ZxValue *args, size_t count) {
  Port *port = zx_check_userdata(args, count, 0, &port_class, "terminal window port");
  if (!port->port) {
    zx_error("terminal: window port is closed");
  }
  return port;
}

static ZxValue receive(ZxRuntime *r, const ZxValue *args, size_t count) {
  Port *port = check_port(args, count);
  if (!port->woken && r->wake) {
    port->woken = r->wake(r, window_port_descriptor(port->port), 1) == 0;
  }
  WindowMessage message;
  if (port->arrived || !window_port_receive(port->port, &message)) {
    return zx_null();
  }
  ZxValue result = zx_object(r, NULL, NULL, 0);
  zx_set(r, result, zx_utf8(r, "text"), text_value(r, message.text));
  if (message.session) {
    gsize length;
    const guint8 *bytes = g_variant_get_fixed_array(message.state, &length, 1);
    zx_set(r, result, zx_utf8(r, "state"), octet_string(r, bytes, length));
    g_variant_unref(message.state);
    port->arrived = message.session;
  }
  return result;
}

/* Returns the new session's identifier, true for a plain message, or false. */
static ZxValue confirm(const ZxValue *args, size_t count) {
  Port *port = check_port(args, count);
  Pool *pool = zx_check_userdata(args, count, 1, &pool_class, "terminal session pool");
  bool accepted = count > 2 && args[2].type == ZX_BOOLEAN && args[2].number;
  Terminal *term = port->arrived;
  port->arrived = NULL;
  if (term && (pool->sessions->len >= 64 || pool->next_session == G_MAXINT)) {
    accepted = false;
  }
  accepted = window_port_confirm(port->port, accepted);
  if (!term || !accepted) {
    if (term) {
      window_forget(term);
      release_terminal(term);
    }
    return zx_boolean(accepted);
  }
  term->id = ++pool->next_session;
  g_ptr_array_add(pool->sessions, term);
  return zx_number(term->id);
}

static ZxValue start_program(ZxRuntime *r, const ZxValue *args, size_t count) {
  if (!count || args[0].type != ZX_ARRAY || !args[0].heap->length) {
    zx_error("terminal.startProgram requires a program and its arguments");
  }
  const ZxValue *words = args[0].heap->items;
  size_t length = args[0].heap->length;
  char *directory = zx_check_string(r, args, count, 1, NULL, "terminal.startProgram");
  char **argv = g_new0(char *, length + 1);
  for (size_t i = 0; i < length; i++) {
    char *word = zx_check_string(r, words, length, i, NULL, "terminal.startProgram");
    argv[i] = g_strdup(word);
    free(word);
  }
  char *problem = terminal_start(argv, directory);
  g_strfreev(argv);
  free(directory);
  return problem ? text_value(r, problem) : zx_utf8(r, "");
}

static ZxValue session(ZxRuntime *r, const ZxValue *args, size_t count) {
  Pool *pool = get_pool(args, count);
  int id = exact_integer(args, count, 1, 0, G_MAXINT);
  int op = exact_integer(args, count, 2, TERMINAL_CLOSE, TERMINAL_MOVE);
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
  case TERMINAL_FOREGROUND:
    return zx_boolean(terminal_foreground(term));
  case TERMINAL_SIGNAL: {
    static const int signals[] = {SIGHUP,  SIGINT,  SIGQUIT, SIGKILL,
                                  SIGTERM, SIGSTOP, SIGCONT};
    int index = exact_integer(args, count, 0, 0, G_N_ELEMENTS(signals) - 1);
    return zx_boolean(terminal_signal(term, signals[index]));
  }
  case TERMINAL_ENCODING: {
    char *name = zx_check_string(r, args, count, 0, NULL, "terminal.setEncoding");
    bool changed = terminal_encoding(term, name);
    free(name);
    return zx_boolean(changed);
  }
  case TERMINAL_MOVE: {
    char *group = zx_check_string(r, args, count, 0, NULL, "terminal.moveSession");
    char *text = zx_check_string(r, args, count, 1, NULL, "terminal.moveSession");
    GByteArray *state = g_byte_array_new();
    bool moved = byte_string(args, count, 2, state) &&
                 window_send_session(group, text, term, state->data, state->len);
    g_byte_array_unref(state);
    free(text);
    free(group);
    if (moved) {
      g_ptr_array_remove_index_fast(pool->sessions, index);
    }
    return zx_boolean(moved);
  }
  case TERMINAL_RELAUNCH:
    return zx_boolean(term->status >= 0 && terminal_spawn(term));
  case TERMINAL_DIRECTORY:
    return text_value(r, terminal_cwd(term));
  case TERMINAL_PROFILE:
    return profile(r, term, args, count);
  default:
    zx_error("terminal model operation requires the portable terminal entry");
  }
}

__attribute__((weak)) const char *platform_clipboard_read_sync(void);

static ZxValue transport(ZxRuntime *r, const ZxValue *args, size_t count) {
  Pool *pool = get_pool(args, count);
  int id = exact_integer(args, count, 1, 0, G_MAXINT);
  if (count != 5 || args[2].type != ZX_NUMBER ||
      args[2].number != TERMINAL_TRANSPORT_VERSION || args[4].type != ZX_ARRAY) {
    zx_error("unsupported terminal transport version or payload");
  }
  int op = exact_integer(args, count, 3, TERMINAL_IO_READ, TERMINAL_IO_CLIPBOARD);
  guint index;
  Terminal *term = get_session(pool, id, &index);
  if (!term) {
    return zx_null();
  }
  count = args[4].heap->length;
  args = args[4].heap->items;
  switch (op) {
  case TERMINAL_IO_READ: {
    if (count > 1) {
      zx_error("terminal read accepts one optional byte limit");
    }
    int limit = count ? exact_integer(args, count, 0, 1, TERMINAL_TRANSFER_LIMIT)
                      : TERMINAL_TRANSFER_LIMIT;
    GByteArray *bytes = terminal_read(term, (size_t)limit);
    ZxValue result = zx_object(r, NULL, NULL, 0);
    // Use one string code unit per octet. The ZX parser owns decoding across
    // read boundaries, including split UTF-8, escape sequences and NULs.
    ZxValue payload = octet_string(r, bytes->data, bytes->len);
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
    zx_set(r, result, zx_number(2), zx_boolean(term->monospace));
    zx_set(r, result, zx_number(3), zx_number(term->font_width));
    zx_set(r, result, zx_number(4), zx_number(term->font_ascent));
    zx_set(r, result, zx_number(5), zx_number(term->font_height));
    zx_set(r, result, zx_number(6), zx_number(term->pad_y));
    return result;
  }
  case TERMINAL_IO_DRAW: {
    if (count != 3 || args[2].type != ZX_ARRAY) {
      zx_error("terminal draw requires dimensions and drawing commands");
    }
    return frame(r, pool, term, args, 3);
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
  if (!(command >= TERMINAL_CREATE && command <= TERMINAL_START) ||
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
  case TERMINAL_MEASURE: {
    char *font = zx_check_string(r, args, count, 0, NULL, "terminal.measure");
    Terminal metrics = {.font = terminal_font(font),
                        .font_size = font_size(args, count, 1),
                        .width_scale = number(args, count, 2, 100, 200),
                        .height_scale = number(args, count, 3, 100, 200)};
    free(font);
    if (!metrics.font) {
      return zx_null();
    }
    terminal_measure(&metrics);
    g_free(metrics.font);
    ZxValue result = zx_object(r, NULL, NULL, 0);
    zx_set(r, result, zx_utf8(r, "width"), zx_number(metrics.cell_width));
    zx_set(r, result, zx_utf8(r, "height"), zx_number(metrics.cell_height));
    return result;
  }
  case TERMINAL_PORT_OPEN:
    return open_port(r, args, count);
  case TERMINAL_PORT_TOUCH:
    window_port_touch(check_port(args, count)->port);
    return zx_boolean(true);
  case TERMINAL_PORT_CLOSE:
    close_port(check_port(args, count));
    return zx_boolean(true);
  case TERMINAL_PORT_FIND: {
    char *group = zx_check_string(r, args, count, 0, NULL, "terminal.moveSession");
    bool found = window_find(group);
    free(group);
    return zx_boolean(found);
  }
  case TERMINAL_PORT_RECEIVE:
    return receive(r, args, count);
  case TERMINAL_PORT_CONFIRM:
    return confirm(args, count);
  case TERMINAL_PORT_SEND: {
    char *group = zx_check_string(r, args, count, 0, NULL, "terminal.sendMessage");
    char *text = zx_check_string(r, args, count, 1, NULL, "terminal.sendMessage");
    bool sent = window_send(group, text);
    free(text);
    free(group);
    return zx_boolean(sent);
  }
  case TERMINAL_START:
    return start_program(r, args, count);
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
