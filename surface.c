#include <stdbool.h>
#include "../ui/components.h"

zx_value terminal_poll(zx_value pool, zx_value id);

zx_value terminal_frame(zx_value pool, zx_value id, zx_value width, zx_value height,
                        zx_value blink, zx_value text_visible);
zx_value terminal_image(double handle);
zx_value terminal_key(zx_value pool, zx_value id, zx_value name, zx_value mods,
                      zx_value binding);
zx_value terminal_pointer(zx_value pool, zx_value id, zx_value x, zx_value y,
                          zx_value mode, zx_value button, zx_value mods);
void terminal_scroll_session(zx_value pool, zx_value id, zx_value amount,
                             zx_value pages);
zx_value terminal_link_at_point(zx_value pool, zx_value id, zx_value x, zx_value y);

enum {
  FRAME,
  IMAGE_FRAME,
  IMAGE,
  IMAGE_VISIBLE,
  KEY,
  DOWN,
  MOVE,
  UP,
  WHEEL,
  OPEN_LINK
};

static int modifiers(zx_value event) {
  return (zxv_truth(u_get(event, "shiftKey")) ? 1 : 0) |
         (zxv_truth(u_get(event, "altKey")) ? 2 : 0) |
         (zxv_truth(u_get(event, "ctrlKey")) ? 4 : 0);
}

static zx_value view_event(zx_value context, zx_value args) {
  zx_value props = u_at(context, 0), state = u_get(props, "_terminalView");
  int op = u_int(context, 1);
  if (op == IMAGE) {
    return terminal_image(u_num(state, "image"));
  }
  if (op == IMAGE_VISIBLE) {
    return zxv_boolean(u_num(state, "image") > 0);
  }
  // Only the container can schedule the first frame while the image is
  // hidden. Once mounted the image publishes replacement handles directly,
  // leaving focus, pointer capture and the rest of the UI tree intact.
  if (op == FRAME && u_num(state, "image") > 0) {
    return zxv_boolean(0);
  }
  zx_value session = u_read(props, "session");
  if (u_is_null(session) || u_is_undefined(session)) {
    bool changed = u_num(state, "image") != 0;
    u_number(state, "image", 0);
    return zxv_boolean((op == FRAME || op == IMAGE_FRAME) && changed);
  }
  zx_value pool = u_get(session, "pool"), id = u_get(session, "id");
  zx_value event = u_at(args, 0);
  zx_value bounds = zxv_bounds(u_read(props, "id"));
  if (op == FRAME || op == IMAGE_FRAME) {
    bool rebuild = false;
    if (!zxv_equal(u_get(props, "poll"), zxv_boolean(0))) {
      zx_value result = terminal_poll(pool, id);
      if (!u_is_null(result)) {
        zx_value title = u_get(result, "title"), status = u_get(result, "status");
        zx_value callback = u_get(props, "onTitleChange");
        if (!zxv_equal(title, u_get(state, "title")) && u_is_function(callback)) {
          zxv_call1(callback, title);
          rebuild = true;
        }
        u_set(state, "title", title);
        callback = u_get(props, "onExit");
        if (u_value_number(status) >= 0 && !zxv_equal(status, u_get(state, "status")) &&
            u_is_function(callback)) {
          zxv_call1(callback, status);
          rebuild = true;
        }
        u_set(state, "status", status);
      }
    }
    zx_value blink = u_read(props, "blink");
    if (u_is_undefined(blink)) {
      blink = zxv_boolean(((long long)u_value_number(event) / 500) % 2 == 0);
    }
    zx_value image =
        terminal_frame(pool, id, u_get(bounds, "width"), u_get(bounds, "height"), blink,
                       u_read(props, "textVisible"));
    bool changed =
        !zxv_equal(image, u_get(state, "image")) || !zxv_equal(id, u_get(state, "id"));
    u_set(state, "image", image);
    u_set(state, "id", id);
    if (op == IMAGE_FRAME && changed && !rebuild && zxv_as_number(image) > 0) {
      return terminal_image(zxv_as_number(image));
    }
    return zxv_boolean(changed || rebuild);
  }
  int mods = modifiers(event);
  if (op == KEY) {
    return terminal_key(pool, id, u_get(event, "key"), zxv_number(mods), zxv_number(0));
  }
  double x = u_num(event, "clientX") - u_num(bounds, "x"),
         y = u_num(event, "clientY") - u_num(bounds, "y");
  if (op == OPEN_LINK) {
    if (!(mods & 4)) {
      return zxv_boolean(0);
    }
    zx_value link = terminal_link_at_point(pool, id, zxv_number(x), zxv_number(y));
    zx_value callback = u_get(props, "onOpenLink");
    if (!u_is_null(link) && u_is_function(callback)) {
      zxv_call1(callback, link);
      return zxv_boolean(1);
    }
    return zxv_boolean(0);
  }
  if (op == WHEEL) {
    double delta = u_num(event, "deltaY");
    if (delta) {
      terminal_scroll_session(pool, id, zxv_number(delta < 0 ? 3 : -3), zxv_boolean(0));
    }
    return zxv_boolean(delta != 0);
  }
  if (op == DOWN) {
    zxv_focus(u_read(props, "id"));
  }
  int mode = op == DOWN ? 0 : op == MOVE ? 1 : 2;
  int button = (int)u_num(event, "button") + 1;
  return terminal_pointer(pool, id, zxv_number(x), zxv_number(y), zxv_number(mode),
                          zxv_number(button), zxv_number(mods));
}

zx_value terminal_view(zx_value props) {
  zx_value state = zxv_object();
  u_number(state, "image", 0);
  u_set(props, "_terminalView", state);
  zx_value image = u_node("img", "terminal-view-image", zxv_undefined());
  u_attr(image, "onFrame", u_bind(view_event, props, IMAGE_FRAME, 0));
  u_attr(image, "src", u_bind(view_event, props, IMAGE, 0));
  u_attr(image, "when", u_bind(view_event, props, IMAGE_VISIBLE, 0));
  u_attr(image, "alt", zxv_string(""));
  u_attr(
      image, "style",
      zxv_string(
          "position:absolute;left:0;top:0;width:100%;height:100%;pointer-events:none"));
  zx_value children[] = {image, u_get(props, "children")};
  zx_value node = u_node("div", "terminal-view", u_array(children, 2));
  const char *attrs[] = {"id",   "className",      "style",          "aria-label",
                         "role", "onPointerEnter", "onPointerLeave", "onContextMenu"};
  u_copy_attrs(node, props, attrs, u_count(attrs));
  if (u_is_undefined(u_get(props, "role"))) {
    u_attr(node, "role", zxv_string("region"));
  }
  u_attr(node, "tabIndex", zxv_number(0));
  u_attr(node, "pointerMiddle", zxv_boolean(1));
  u_attr(node, "onFrame", u_bind(view_event, props, FRAME, 0));
  const char *events[] = {"onKeyDown",   "onPointerDown",   "onPointerMove",
                          "onPointerUp", "onPointerCancel", "onWheel",
                          "onClick"};
  const int operations[] = {KEY, DOWN, MOVE, UP, UP, WHEEL, OPEN_LINK};
  bool interactive = !zxv_equal(u_get(props, "interactive"), zxv_boolean(0));
  for (size_t i = 0; i < u_count(events); i++) {
    zx_value handler = u_get(props, events[i]);
    if (u_is_function(handler)) {
      u_attr(node, events[i], handler);
    } else if (interactive) {
      u_attr(node, events[i], u_bind(view_event, props, operations[i], 0));
    }
  }
  return node;
}
