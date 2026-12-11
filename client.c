#include "commands.h"
#include <stddef.h>
#include <ziran_value.h>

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
  if (zxv_equal(reply, zxv_undefined())) {
    zxv_throw(zxv_string("Terminal is unavailable on this host"));
  }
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

zx_value terminal_create(void) {
  return request(TERMINAL_CREATE, NULL, 0);
}

zx_value terminal_request_backdrop(zx_value path) {
  return request(TERMINAL_LOAD_BACKDROP, &path, 1);
}

void terminal_set_backdrop(zx_value pool, zx_value image, zx_value opacity) {
  zx_value args[] = {pool, image, opacity};
  request(TERMINAL_SET_BACKDROP, args, 3);
}

zx_value terminal_read_config(void) {
  return request(TERMINAL_CONFIG_READ, NULL, 0);
}

zx_value terminal_write_config(zx_value contents) {
  return request(TERMINAL_CONFIG_WRITE, &contents, 1);
}

zx_value terminal_read_session(void) {
  return request(TERMINAL_SESSION_READ, NULL, 0);
}

zx_value terminal_write_session(zx_value contents) {
  return request(TERMINAL_SESSION_WRITE, &contents, 1);
}

zx_value terminal_open_session(zx_value pool, zx_value shell, zx_value cwd,
                               zx_value command, zx_value history) {
  zx_value args[] = {pool, shell, cwd, command, history};
  return request(TERMINAL_OPEN, args, 5);
}

void terminal_close_session(zx_value pool, zx_value id) {
  session(pool, id, TERMINAL_CLOSE, NULL, 0);
}

zx_value terminal_poll(zx_value pool, zx_value id) {
  return session(pool, id, TERMINAL_POLL, NULL, 0);
}

zx_value terminal_directory(zx_value pool, zx_value id) {
  return session(pool, id, TERMINAL_DIRECTORY, NULL, 0);
}

static zx_value property(zx_value object, const char *name) {
  return zxv_get(object, zxv_string(name));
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
      property(settings, "allowBold"),
      true_result(property(settings, "ambiguousWidthWide")),
  };
  return true_result(session(pool, id, TERMINAL_PROFILE, values, 11));
}

zx_value terminal_frame(zx_value pool, zx_value id, zx_value width, zx_value height,
                        zx_value blink) {
  zx_value values[] = {width, height, blink};
  return session(pool, id, TERMINAL_FRAME, values, 3);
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
  zx_value values[] = {name, mods, binding};
  return true_result(session(pool, id, TERMINAL_KEY, values, 3));
}

void terminal_paste(zx_value pool, zx_value id, zx_value text) {
  session(pool, id, TERMINAL_PASTE, &text, 1);
}

zx_value terminal_pointer(zx_value pool, zx_value id, zx_value x, zx_value y,
                          zx_value mode, zx_value button, zx_value mods) {
  zx_value values[] = {x, y, mode, button, mods};
  return true_result(session(pool, id, TERMINAL_POINTER, values, 5));
}

void terminal_scroll_session(zx_value pool, zx_value id, zx_value amount,
                             zx_value pages) {
  if (zxv_equal(pages, zxv_undefined())) {
    pages = zxv_boolean(0);
  }
  zx_value values[] = {amount, pages};
  session(pool, id, TERMINAL_SCROLL, values, 2);
}

zx_value terminal_selection_text(zx_value pool, zx_value id) {
  return session(pool, id, TERMINAL_SELECTION, NULL, 0);
}

zx_value terminal_find_text(zx_value pool, zx_value id, zx_value query,
                            zx_value direction) {
  zx_value values[] = {query, direction};
  return true_result(session(pool, id, TERMINAL_FIND, values, 2));
}

zx_value terminal_scroll_offset(zx_value pool, zx_value id) {
  return session(pool, id, TERMINAL_SCROLL_OFFSET, NULL, 0);
}

zx_value terminal_link_at_point(zx_value pool, zx_value id, zx_value x, zx_value y) {
  zx_value values[] = {x, y};
  return session(pool, id, TERMINAL_LINK_AT, values, 2);
}
