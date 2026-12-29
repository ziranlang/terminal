#include "commands.h"
#include "engine.h"
#include <stddef.h>
#include <ziran_value.h>

zx_value terminal_utf8(zx_value text);

// A desktop color name, #RGB with 1 to 4 digits per component or rgb:R/G/B.
zx_value terminal_parse_color(zx_value text) {
  if (!zxv_is_string(text) || !zxv_length(text) || zxv_length(text) > 128) {
    return zxv_number(-1);
  }
  int length = (int)zxv_length(text);
  char name[128];
  for (int i = 0; i < length; i++) {
    int ch = (int)zxv_char_code(text, i);
    if (!ch || ch > 127) {
      return zxv_number(-1);
    }
    name[i] = (char)ch;
  }
  return zxv_number(terminal_engine_color(name, (size_t)length));
}

static zx_value array(const zx_value *values, size_t count) {
  zx_value result = zxv_array();
  for (size_t i = 0; i < count; i++) {
    zxv_set(result, zxv_number(i), values[i]);
  }
  return result;
}

static zx_value request(TerminalCommand command, const zx_value *args, size_t count) {
  zx_value message = zxv_array();
  zxv_set(message, zxv_number(0), zxv_number(command));
  for (size_t i = 0; i < count; i++) {
    zxv_set(message, zxv_number(i + 1), args[i]);
  }
  zx_value reply = zxv_call1(zxv_value_service("terminal"), message);
  return reply;
}

static zx_value session(zx_value pool, zx_value id, TerminalSessionOperation operation,
                        const zx_value *values, size_t count) {
  zx_value args[] = {pool, id, zxv_number(operation), array(values, count)};
  return request(TERMINAL_SESSION, args, 4);
}

static zx_value true_result(zx_value result) {
  return zxv_boolean(zxv_equal(result, zxv_boolean(1)));
}

static zx_value property(zx_value object, const char *name) {
  return zxv_get(object, zxv_string(name));
}

static void field(zx_value object, const char *name, zx_value value) {
  zxv_set(object, zxv_string(name), value);
}

static int numeric(zx_value object, const char *name) {
  return (int)zxv_as_number(property(object, name));
}

static zx_value host_pool(zx_value pool) {
  return property(pool, "host");
}

static zx_value record(zx_value pool, zx_value id) {
  zx_value sessions = property(pool, "sessions");
  for (size_t i = 0; i < zxv_length(sessions); i++) {
    zx_value item = zxv_get(sessions, zxv_number(i));
    if (!zxv_equal(item, zxv_null()) && zxv_equal(property(item, "id"), id)) {
      return item;
    }
  }
  return zxv_null();
}

static int engine_id(zx_value entry) {
  return numeric(entry, "engine");
}

static zx_value transport(zx_value pool, zx_value id, TerminalTransportOperation op,
                          const zx_value *values, size_t count) {
  zx_value args[] = {host_pool(pool), id, zxv_number(TERMINAL_TRANSPORT_VERSION),
                     zxv_number(op), array(values, count)};
  return request(TERMINAL_TRANSPORT, args, 5);
}

static bool flush(zx_value pool, zx_value id, zx_value entry) {
  zx_value pending = property(entry, "pending");
  if (!zxv_length(pending)) {
    int engine = engine_id(entry);
    if (!terminal_engine_has_output(engine)) {
      return true;
    }
    pending = terminal_engine_output(engine);
    field(entry, "pending", pending);
  }
  zx_value sent = transport(pool, id, TERMINAL_IO_WRITE, &pending, 1);
  if (!zxv_truth(sent)) {
    return false;
  }
  field(entry, "pending", zxv_array());
  return true;
}

zx_value terminal_capabilities(void) {
  zx_value result = request(TERMINAL_CAPABILITIES, NULL, 0);
  if (!zxv_equal(result, zxv_undefined())) {
    return result;
  }
  result = zxv_object();
  field(result, "version", zxv_number(TERMINAL_TRANSPORT_VERSION));
  field(result, "pty", zxv_boolean(0));
  field(result, "drawing", zxv_boolean(0));
  field(result, "clipboard", zxv_boolean(0));
  field(result, "reason",
        zxv_string("Local terminal sessions require a PTY and drawing provider, which "
                   "this host does not supply."));
  return result;
}

static zx_value optional_text(TerminalCommand command) {
  zx_value result = request(command, NULL, 0);
  return zxv_is_string(result) ? result : zxv_null();
}

zx_value terminal_create(void) {
  zx_value pool = zxv_object();
  field(pool, "host", request(TERMINAL_CREATE, NULL, 0));
  field(pool, "sessions", zxv_array());
  return pool;
}

zx_value terminal_request_backdrop(zx_value path) {
  zx_value result = request(TERMINAL_LOAD_BACKDROP, &path, 1);
  return zxv_equal(result, zxv_undefined()) ? zxv_null() : result;
}

void terminal_set_backdrop(zx_value pool, zx_value image, zx_value opacity,
                           zx_value style) {
  zx_value args[] = {host_pool(pool), image, opacity, style};
  request(TERMINAL_SET_BACKDROP, args, 4);
  zx_value sessions = property(pool, "sessions");
  for (size_t i = 0; i < zxv_length(sessions); i++) {
    zx_value entry = zxv_get(sessions, zxv_number(i));
    if (!zxv_equal(entry, zxv_null())) {
      field(entry, "redraw", zxv_boolean(1));
    }
  }
}

zx_value terminal_read_config(void) {
  return optional_text(TERMINAL_CONFIG_READ);
}

zx_value terminal_write_config(zx_value contents) {
  return true_result(request(TERMINAL_CONFIG_WRITE, &contents, 1));
}

zx_value terminal_read_session(void) {
  return optional_text(TERMINAL_SESSION_READ);
}

zx_value terminal_write_session(zx_value contents) {
  return true_result(request(TERMINAL_SESSION_WRITE, &contents, 1));
}

// Cells can be up to twice as large as the font asks for.
static zx_value cell_percent(zx_value scale) {
  double value = zxv_is_number(scale) ? zxv_as_number(scale) : 1;
  value = value >= 1 && value <= 2 ? value : value > 2 ? 2 : 1;
  return zxv_number((int)(value * 100 + 0.5));
}

zx_value terminal_measure_font(zx_value font, zx_value size, zx_value width,
                               zx_value height) {
  zx_value args[] = {font, size, cell_percent(width), cell_percent(height)};
  zx_value result = request(TERMINAL_MEASURE, args, 4);
  return zxv_equal(result, zxv_undefined()) ? zxv_null() : result;
}

static void add_entry(zx_value pool, zx_value id, int engine) {
  zx_value entry = zxv_object();
  field(entry, "id", id);
  field(entry, "engine", zxv_number(engine));
  field(entry, "pending", zxv_array());
  field(entry, "readLimit", zxv_number(1024));
  field(entry, "incoming", zxv_null());
  field(entry, "title", property(terminal_engine_info(engine), "title"));
  field(entry, "cellWidth", zxv_number(0));
  field(entry, "cellHeight", zxv_number(0));
  field(entry, "writable", zxv_boolean(1));
  zx_value sessions = property(pool, "sessions");
  size_t index = 0;
  while (index < zxv_length(sessions) &&
         !zxv_equal(zxv_get(sessions, zxv_number(index)), zxv_null())) {
    index++;
  }
  zxv_set(sessions, zxv_number(index), entry);
}

zx_value terminal_launch(zx_value pool, zx_value shell, zx_value cwd, zx_value command,
                         zx_value history, zx_value options) {
  if (zxv_equal(host_pool(pool), zxv_undefined())) {
    return zxv_number(0);
  }
  int engine = terminal_engine_create(24, 80, (int)zxv_as_number(history));
  if (!engine) {
    return zxv_number(0);
  }
  zx_value encoding = property(options, "encoding");
  if (zxv_equal(encoding, zxv_undefined())) {
    encoding = zxv_string("UTF-8");
  }
  if (!zxv_truth(terminal_engine_encoding(engine, encoding))) {
    terminal_engine_close(engine);
    return zxv_number(0);
  }
  zx_value args[] = {host_pool(pool),
                     shell,
                     cwd,
                     command,
                     history,
                     true_result(property(options, "direct")),
                     true_result(property(options, "login")),
                     encoding};
  zx_value id = request(TERMINAL_OPEN, args, 8);
  if (!zxv_truth(id)) {
    terminal_engine_close(engine);
    return id;
  }
  add_entry(pool, id, engine);
  return id;
}

zx_value terminal_open_session(zx_value pool, zx_value shell, zx_value cwd,
                               zx_value command, zx_value history) {
  return terminal_launch(pool, shell, cwd, command, history, zxv_object());
}

zx_value terminal_has_job(zx_value pool, zx_value id) {
  return true_result(session(host_pool(pool), id, TERMINAL_FOREGROUND, NULL, 0));
}

zx_value terminal_send_signal(zx_value pool, zx_value id, zx_value name) {
  const char *names[] = {"HUP", "INT", "QUIT", "KILL", "TERM", "STOP", "CONT"};
  for (int i = 0; i < 7; i++) {
    if (zxv_equal(name, zxv_string(names[i]))) {
      zx_value index = zxv_number(i);
      return true_result(session(host_pool(pool), id, TERMINAL_SIGNAL, &index, 1));
    }
  }
  return zxv_boolean(0);
}

zx_value terminal_set_encoding(zx_value pool, zx_value id, zx_value name) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null()) ||
      !zxv_truth(terminal_engine_encoding(engine_id(entry), name))) {
    return zxv_boolean(0);
  }
  return true_result(session(host_pool(pool), id, TERMINAL_ENCODING, &name, 1));
}

zx_value terminal_encodable(zx_value pool, zx_value id, zx_value text) {
  zx_value entry = record(pool, id);
  return zxv_boolean(!zxv_equal(entry, zxv_null()) &&
                     terminal_engine_encodable(engine_id(entry), text));
}

zx_value terminal_reset(zx_value pool, zx_value id, zx_value clear) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null())) {
    return zxv_boolean(0);
  }
  field(entry, "redraw", zxv_boolean(1));
  return terminal_engine_reset(engine_id(entry), clear);
}

zx_value terminal_relaunch(zx_value pool, zx_value id) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null()) ||
      !zxv_equal(property(entry, "incoming"), zxv_null()) ||
      !zxv_truth(
          true_result(session(host_pool(pool), id, TERMINAL_RELAUNCH, NULL, 0)))) {
    return zxv_boolean(0);
  }
  // Do not deliver the previous child's pending replies to its successor.
  terminal_engine_output(engine_id(entry));
  field(entry, "pending", zxv_array());
  field(entry, "clipboardRequested", zxv_boolean(0));
  field(entry, "writable", zxv_boolean(1));
  return terminal_reset(pool, id, zxv_boolean(0));
}

static void drop_entry(zx_value pool, zx_value entry) {
  terminal_engine_close(engine_id(entry));
  zx_value sessions = property(pool, "sessions");
  for (size_t i = 0; i < zxv_length(sessions); i++) {
    if (zxv_equal(zxv_get(sessions, zxv_number(i)), entry)) {
      zxv_set(sessions, zxv_number(i), zxv_null());
    }
  }
}

void terminal_close_session(zx_value pool, zx_value id) {
  zx_value entry = record(pool, id);
  if (!zxv_equal(entry, zxv_null())) {
    session(host_pool(pool), id, TERMINAL_CLOSE, NULL, 0);
    drop_entry(pool, entry);
  }
}

// Windows of the same user reach each other through named groups. A message goes
// to the window of a group that had the focus last.
zx_value terminal_open_port(zx_value group) {
  zx_value port = request(TERMINAL_PORT_OPEN, &group, 1);
  return zxv_equal(port, zxv_undefined()) ? zxv_null() : port;
}

void terminal_touch_port(zx_value port) {
  request(TERMINAL_PORT_TOUCH, &port, 1);
}

void terminal_close_port(zx_value port) {
  request(TERMINAL_PORT_CLOSE, &port, 1);
}

zx_value terminal_send_message(zx_value group, zx_value text) {
  zx_value args[] = {group, text};
  return true_result(request(TERMINAL_PORT_SEND, args, 2));
}

// Start a program without a terminal, such as another window. The result is empty
// or says why it could not start.
zx_value terminal_start_program(zx_value argv, zx_value directory) {
  zx_value args[] = {argv, directory};
  return request(TERMINAL_START, args, 2);
}

// Hand a session with its running program, screen and history to another window.
// It stays here unless that window confirms that it took over.
zx_value terminal_move_session(zx_value pool, zx_value id, zx_value group,
                               zx_value text) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null()) ||
      !zxv_truth(true_result(request(TERMINAL_PORT_FIND, &group, 1)))) {
    return zxv_boolean(0);
  }
  int engine = engine_id(entry);
  zx_value incoming = property(entry, "incoming");
  zx_value bytes =
      zxv_equal(incoming, zxv_null()) ? zxv_string("") : property(incoming, "bytes");
  while (zxv_length(bytes)) {
    int used = terminal_engine_feed_octets(engine, bytes, TERMINAL_TRANSFER_LIMIT);
    if (!used) {
      return zxv_boolean(0);
    }
    bytes = zxv_units_after(bytes, used);
  }
  field(entry, "incoming", zxv_null());
  while (terminal_engine_has_output(engine) || zxv_length(property(entry, "pending"))) {
    if (!flush(pool, id, entry)) {
      return zxv_boolean(0);
    }
  }
  zx_value state = terminal_engine_save(engine);
  if (zxv_equal(state, zxv_null())) {
    return zxv_boolean(0);
  }
  zx_value values[] = {group, text, state};
  if (!zxv_truth(true_result(session(host_pool(pool), id, TERMINAL_MOVE, values, 3)))) {
    return zxv_boolean(0);
  }
  drop_entry(pool, entry);
  return zxv_boolean(1);
}

// ACCEPT decides from the text whether this window takes the message. A refused
// message goes on to the next window of its group.
zx_value terminal_receive_message(zx_value port, zx_value pool, zx_value accept) {
  zx_value message = request(TERMINAL_PORT_RECEIVE, &port, 1);
  if (zxv_equal(message, zxv_null())) {
    return message;
  }
  zx_value state = property(message, "state");
  int engine = 0;
  bool moved = !zxv_equal(state, zxv_undefined());
  bool wanted = zxv_equal(accept, zxv_undefined()) ||
                zxv_truth(zxv_call1(accept, property(message, "text")));
  if (moved && wanted) {
    engine = terminal_engine_load(state);
  }
  zx_value args[] = {port, host_pool(pool), zxv_boolean(wanted && (!moved || engine))};
  zx_value taken = request(TERMINAL_PORT_CONFIRM, args, 3);
  if (!zxv_truth(taken)) {
    if (engine) {
      terminal_engine_close(engine);
    }
    return zxv_null();
  }
  if (moved) {
    add_entry(pool, taken, engine);
  }
  zx_value result = zxv_object();
  field(result, "text", property(message, "text"));
  field(result, "session", moved ? taken : zxv_number(0));
  return result;
}

void terminal_dispose(zx_value pool) {
  zx_value sessions = property(pool, "sessions");
  for (size_t i = 0; i < zxv_length(sessions); i++) {
    zx_value entry = zxv_get(sessions, zxv_number(i));
    if (!zxv_equal(entry, zxv_null())) {
      terminal_close_session(pool, property(entry, "id"));
    }
  }
  field(pool, "host", zxv_undefined());
}

zx_value terminal_poll(zx_value pool, zx_value id) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null())) {
    return zxv_null();
  }
  flush(pool, id, entry);
  int engine = engine_id(entry);
  zx_value clipboard = zxv_null();
  zx_value read = property(entry, "incoming");
  int budget = numeric(entry, "readLimit");
  int total = 0;
  bool pending = false;
  double start = zxv_now();
  // One bounded transport packet may contain thousands of complete lines or
  // expensive interactive control sequences. Time-slice the latter in ZX and
  // keep the exit status with the unread suffix until it has been consumed.
  for (int batch = 0; batch < 4; batch++) {
    if (zxv_equal(read, zxv_null())) {
      read = transport(pool, id, TERMINAL_IO_READ, NULL, 0);
      if (zxv_equal(read, zxv_null())) {
        return read;
      }
      field(entry, "writable", property(read, "writable"));
    }
    zx_value bytes = property(read, "bytes");
    int length = (int)zxv_length(bytes);
    if (!length) {
      break;
    }
    double before = zxv_now();
    int used = terminal_engine_feed_octets(engine, bytes, budget);
    if (!used) {
      zxv_throw(zxv_string("Terminal engine could not consume PTY output"));
    }
    total += used;
    double now = zxv_now();
    if (used <= budget && now - before > 32 && budget > 64) {
      budget /= 2;
    } else if (used == budget && now - before < 12 && budget < 4096) {
      budget *= 2;
    }
    if (used < length) {
      field(read, "bytes", zxv_units_after(bytes, used));
      pending = true;
      break;
    }
    if (length < 4096 || numeric(read, "status") >= 0 ||
        total >= TERMINAL_TRANSFER_LIMIT || now - start >= 12 || batch == 3) {
      break;
    }
    read = zxv_null();
  }
  field(entry, "incoming", pending ? read : zxv_null());
  field(entry, "readLimit", zxv_number(budget));
  field(entry, "saturated",
        zxv_boolean(pending || (total >= 4096 && numeric(read, "status") < 0)));
  if (total) {
    if (zxv_truth(property(entry, "scrollOutput"))) {
      terminal_engine_scroll(engine, -numeric(terminal_engine_info(engine), "offset"));
    }
    flush(pool, id, entry);
    zx_value info = terminal_engine_info(engine);
    field(entry, "title", property(info, "title"));
    field(entry, "clipboardRequested", property(info, "clipboardRequested"));
    clipboard = terminal_engine_take_clipboard(engine);
  }
  if (zxv_truth(property(entry, "clipboardRequested"))) {
    zx_value text = transport(pool, id, TERMINAL_IO_CLIPBOARD, NULL, 0);
    if (zxv_is_string(text) &&
        zxv_truth(terminal_engine_reply_clipboard(engine, terminal_utf8(text)))) {
      field(entry, "clipboardRequested", zxv_boolean(0));
    }
    flush(pool, id, entry);
  }
  zx_value result = zxv_object();
  field(result, "title", property(entry, "title"));
  field(result, "status", pending ? zxv_number(-1) : property(read, "status"));
  field(result, "activity", zxv_boolean(total > 0));
  field(result, "bell", zxv_boolean(total && terminal_engine_take_bell(engine)));
  field(result, "clipboard", clipboard);
  field(result, "resize", terminal_engine_take_size(engine));
  return result;
}

void terminal_focus(zx_value pool, zx_value id, zx_value focused) {
  zx_value entry = record(pool, id);
  if (!zxv_equal(entry, zxv_null())) {
    terminal_engine_focus(engine_id(entry), zxv_truth(focused));
    flush(pool, id, entry);
  }
}

zx_value terminal_directory(zx_value pool, zx_value id) {
  return session(host_pool(pool), id, TERMINAL_DIRECTORY, NULL, 0);
}

zx_value terminal_profile(zx_value pool, zx_value id, zx_value settings) {
  zx_value values[] = {
      property(settings, "font"),
      property(settings, "size"),
      property(settings, "history"),
      property(settings, "foreground"),
      property(settings, "background"),
      property(settings, "cursor"),
      property(settings, "selectionForeground"),
      property(settings, "selectionBackground"),
      property(settings, "cursorShape"),
      cell_percent(property(settings, "cellWidthScale")),
      cell_percent(property(settings, "cellHeightScale")),
  };
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null())) {
    return zxv_boolean(0);
  }
  zx_value palette = property(settings, "palette");
  if (!zxv_equal(palette, zxv_undefined()) &&
      !terminal_engine_palette(engine_id(entry), palette)) {
    return zxv_boolean(0);
  }
  zx_value applied =
      true_result(session(host_pool(pool), id, TERMINAL_PROFILE, values, 11));
  if (!zxv_truth(applied)) {
    return applied;
  }
  int engine = engine_id(entry);
  if (!zxv_truth(terminal_engine_history(engine, (int)zxv_as_number(values[2]))) ||
      !zxv_truth(terminal_engine_colors(
          engine, (unsigned)zxv_as_number(values[3]),
          (unsigned)zxv_as_number(values[4]),
          true_result(property(settings, "ambiguousWidthWide"))))) {
    return zxv_boolean(0);
  }
  terminal_engine_text_rules(
      engine, property(settings, "wordCharacters"), property(settings, "rewrap"),
      property(settings, "hyperlinks"), property(settings, "detectUrls"));
  zx_value metrics = transport(pool, id, TERMINAL_IO_MEASURE, NULL, 0);
  terminal_engine_look(engine, (unsigned)zxv_as_number(values[5]),
                       (unsigned)zxv_as_number(values[7]),
                       (unsigned)zxv_as_number(values[6]),
                       (int)zxv_as_number(zxv_get(metrics, zxv_number(0))),
                       (int)zxv_as_number(zxv_get(metrics, zxv_number(1))));
  field(entry, "cellWidth", zxv_get(metrics, zxv_number(0)));
  field(entry, "cellHeight", zxv_get(metrics, zxv_number(1)));
  zx_value paint = zxv_object();
  const char *names[] = {"cursor",      "selectionForeground", "selectionBackground",
                         "cursorShape", "allowBold",           "boldIsBright",
                         "boldColor",   "cursorForeground"};
  for (int i = 0; i < 8; i++) {
    field(paint, names[i], property(settings, names[i]));
  }
  field(paint, "cellWidth", zxv_get(metrics, zxv_number(0)));
  field(paint, "cellHeight", zxv_get(metrics, zxv_number(1)));
  field(paint, "fontWidth", zxv_get(metrics, zxv_number(3)));
  field(paint, "fontAscent", zxv_get(metrics, zxv_number(4)));
  field(paint, "fontHeight", zxv_get(metrics, zxv_number(5)));
  field(paint, "fontTop", zxv_get(metrics, zxv_number(6)));
  zx_value bar = property(settings, "scrollbar");
  bool left = zxv_equal(bar, zxv_string("left"));
  bool visible = !zxv_equal(bar, zxv_string("hidden"));
  field(entry, "scrollOutput", true_result(property(settings, "scrollOnOutput")));
  field(entry, "trackWidth", zxv_number(visible ? TERMINAL_TRACK_WIDTH : 0));
  field(entry, "textX", zxv_number(6 + (left ? TERMINAL_TRACK_WIDTH : 0)));
  field(paint, "scrollbar", zxv_boolean(visible));
  field(paint, "scrollbarLeft", zxv_boolean(left));
  field(paint, "hideIndicator", zxv_boolean(!visible));
  field(paint, "monospace", zxv_get(metrics, zxv_number(2)));
  field(entry, "paint", paint);
  field(entry, "redraw", zxv_boolean(1));
  return zxv_boolean(1);
}

zx_value terminal_frame(zx_value pool, zx_value id, zx_value width, zx_value height,
                        zx_value blink, zx_value text_visible) {
  text_visible = zxv_boolean(!zxv_equal(text_visible, zxv_boolean(0)));
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null()) || !numeric(entry, "cellWidth") ||
      !numeric(entry, "cellHeight")) {
    return zxv_number(0);
  }
  int rows = ((int)zxv_as_number(height) - 8) / numeric(entry, "cellHeight");
  int columns = ((int)zxv_as_number(width) - 8 - numeric(entry, "trackWidth")) /
                numeric(entry, "cellWidth");
  rows = rows < 1 ? 1 : rows > 512 ? 512 : rows;
  columns = columns < 1 ? 1 : columns > 1024 ? 1024 : columns;
  int engine = engine_id(entry);
  if (!zxv_truth(property(entry, "redraw")) &&
      zxv_equal(width, property(entry, "width")) &&
      zxv_equal(height, property(entry, "height"))) {
    if (!terminal_engine_dirty(engine) && zxv_equal(blink, property(entry, "blink")) &&
        zxv_equal(text_visible, property(entry, "textVisible"))) {
      return property(entry, "image");
    }
    // During sustained output, combine adjacent reads into one drawing. Keep
    // processing every byte, reply and input event between refreshes. A short
    // read, exit, resize or profile change always shows the latest frame.
    if (zxv_truth(property(entry, "saturated")) &&
        !zxv_truth(property(entry, "inputPending"))) {
      double age = zxv_now() - zxv_as_number(property(entry, "drawnAt"));
      if (age >= 0 && age < 80) {
        return property(entry, "image");
      }
    }
  }
  zx_value info = terminal_engine_info(engine);
  if (rows != numeric(info, "rows") || columns != numeric(info, "columns")) {
    if (!zxv_truth(terminal_engine_resize(engine, rows, columns))) {
      return zxv_number(0);
    }
    zx_value dimensions[] = {zxv_number(rows), zxv_number(columns)};
    transport(pool, id, TERMINAL_IO_RESIZE, dimensions, 2);
  }
  zx_value paint = property(entry, "paint");
  field(paint, "width", width);
  field(paint, "height", height);
  field(paint, "blink", blink);
  field(paint, "textVisible", text_visible);
  field(paint, "full", property(entry, "redraw"));
  zx_value commands = terminal_engine_paint(engine, paint);
  field(entry, "width", width);
  field(entry, "height", height);
  field(entry, "blink", blink);
  field(entry, "textVisible", text_visible);
  if (zxv_equal(commands, zxv_null())) {
    if (zxv_truth(property(terminal_engine_info(engine), "failed"))) {
      zxv_throw(zxv_string("Terminal engine could not prepare a drawing frame"));
    }
    zx_value image = property(entry, "image");
    return zxv_is_number(image) ? image : zxv_number(0);
  }
  zx_value values[] = {width, height, commands};
  zx_value image = transport(pool, id, TERMINAL_IO_DRAW, values, 3);
  field(entry, "redraw", zxv_boolean(0));
  field(entry, "inputPending", zxv_boolean(0));
  field(entry, "drawnAt", zxv_number(zxv_now()));
  field(entry, "image", image);
  return image;
}

zx_value terminal_image(double handle) {
  if (!(handle > 0)) {
    return zxv_undefined();
  }
  zx_value image = zxv_object();
  zxv_set(image, zxv_string("__ziranImage"), zxv_number(handle));
  zxv_set(image, zxv_string("mime"), zxv_string("image/x-ziran-rgba"));
  return image;
}

zx_value terminal_key(zx_value pool, zx_value id, zx_value name, zx_value mods,
                      zx_value binding) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null()) || !zxv_truth(property(entry, "writable"))) {
    return zxv_boolean(0);
  }
  int engine = engine_id(entry), mode = (int)zxv_as_number(binding);
  bool accepted;
  if (mode == 1 || mode == 2) {
    zx_value bytes = zxv_array();
    zxv_set(bytes, zxv_number(0), zxv_number(mode == 1 ? 8 : 127));
    accepted = zxv_truth(terminal_engine_raw(engine, bytes));
  } else {
    accepted = zxv_truth(terminal_engine_key(
        engine, mode == 3 ? zxv_string("Delete") : name, (int)zxv_as_number(mods)));
  }
  if (accepted) {
    zxv_truth(terminal_engine_scroll(engine,
                                     -numeric(terminal_engine_info(engine), "offset")));
    zxv_truth(terminal_engine_select(engine, 0, 0, 4));
  }
  flush(pool, id, entry);
  return zxv_boolean(accepted);
}

zx_value terminal_paste(zx_value pool, zx_value id, zx_value text) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null()) || !zxv_truth(property(entry, "writable")) ||
      !terminal_engine_encodable(engine_id(entry), text)) {
    return zxv_boolean(0);
  }
  int engine = engine_id(entry);
  zxv_truth(
      terminal_engine_scroll(engine, -numeric(terminal_engine_info(engine), "offset")));
  zxv_truth(terminal_engine_select(engine, 0, 0, 4));
  if (!zxv_truth(terminal_engine_paste(engine, terminal_utf8(text)))) {
    zxv_throw(zxv_string("Terminal paste exceeds the available output buffer"));
  }
  flush(pool, id, entry);
  return zxv_boolean(1);
}

zx_value terminal_pointer(zx_value pool, zx_value id, zx_value x, zx_value y,
                          zx_value mode, zx_value button, zx_value mods) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null())) {
    return zxv_boolean(0);
  }
  int cw = numeric(entry, "cellWidth"), ch = numeric(entry, "cellHeight");
  if (!cw || !ch) {
    return zxv_boolean(0);
  }
  int row = ((int)zxv_as_number(y) - 4) / ch,
      column = ((int)zxv_as_number(x) - numeric(entry, "textX")) / cw;
  int engine = engine_id(entry);
  int operation = (int)zxv_as_number(mode), pressed = (int)zxv_as_number(button);
  if (terminal_engine_track(engine, (int)zxv_as_number(x), (int)zxv_as_number(y),
                            operation, pressed)) {
    field(entry, "inputPending", zxv_boolean(1));
    return zxv_boolean(1);
  }
  zx_value info = terminal_engine_info(engine);
  row = row < 0 ? 0 : row >= numeric(info, "rows") ? numeric(info, "rows") - 1 : row;
  column = column < 0                           ? 0
           : column >= numeric(info, "columns") ? numeric(info, "columns") - 1
                                                : column;
  bool reported = zxv_truth(terminal_engine_mouse(engine, row, column, operation,
                                                  pressed, (int)zxv_as_number(mods)));
  if (!reported && operation != 5 &&
      (operation >= 3 || pressed == 1 || operation == 1)) {
    zxv_truth(terminal_engine_select(engine, row, column, operation));
    if (terminal_engine_dirty(engine)) {
      field(entry, "inputPending", zxv_boolean(1));
    }
  }
  flush(pool, id, entry);
  return zxv_boolean(reported);
}

void terminal_scroll_session(zx_value pool, zx_value id, zx_value amount,
                             zx_value pages) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null())) {
    return;
  }
  int engine = engine_id(entry);
  double rows = zxv_as_number(amount);
  if (zxv_truth(pages)) {
    rows *= numeric(terminal_engine_info(engine), "rows") - 1;
  }
  rows = rows < -1000000000 ? -1000000000 : rows > 1000000000 ? 1000000000 : rows;
  zxv_truth(terminal_engine_scroll(engine, (int)rows));
}

zx_value terminal_selection_text(zx_value pool, zx_value id) {
  zx_value entry = record(pool, id);
  return zxv_equal(entry, zxv_null()) ? zxv_string("")
                                      : terminal_engine_selection(engine_id(entry));
}

zx_value terminal_selection_html(zx_value pool, zx_value id) {
  zx_value entry = record(pool, id);
  return zxv_equal(entry, zxv_null())
             ? zxv_string("")
             : terminal_engine_selection_html(engine_id(entry));
}

zx_value terminal_find_text(zx_value pool, zx_value id, zx_value query,
                            zx_value direction) {
  zx_value entry = record(pool, id);
  return zxv_boolean(
      !zxv_equal(entry, zxv_null()) &&
      zxv_truth(terminal_engine_find(engine_id(entry), query,
                                     zxv_as_number(direction) < 0 ? -1 : 1)));
}

zx_value terminal_search(zx_value pool, zx_value id, zx_value query, zx_value direction,
                         zx_value options) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null())) {
    return zxv_number(0);
  }
  return zxv_number(terminal_engine_search(
      engine_id(entry), query, zxv_as_number(direction) < 0 ? -1 : 1, options));
}

zx_value terminal_scroll_offset(zx_value pool, zx_value id) {
  zx_value entry = record(pool, id);
  return zxv_equal(entry, zxv_null())
             ? zxv_number(0)
             : property(terminal_engine_info(engine_id(entry)), "offset");
}

zx_value terminal_link_at_point(zx_value pool, zx_value id, zx_value x, zx_value y) {
  zx_value entry = record(pool, id);
  if (zxv_equal(entry, zxv_null())) {
    return zxv_null();
  }
  int cw = numeric(entry, "cellWidth"), ch = numeric(entry, "cellHeight");
  if (!cw || !ch || zxv_as_number(x) < numeric(entry, "textX") ||
      zxv_as_number(y) < 4) {
    return zxv_null();
  }
  return terminal_engine_link(engine_id(entry), ((int)zxv_as_number(y) - 4) / ch,
                              ((int)zxv_as_number(x) - numeric(entry, "textX")) / cw);
}
