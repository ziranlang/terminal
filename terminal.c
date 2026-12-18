#include <ziran_value.h>

static void zx_module_init(void) {
  zxv_load("./engine");
  zxv_export("dispose", zxv_import("./client.c", "terminal_dispose"));
  zxv_export("create", zxv_import("./client.c", "terminal_create"));
  zxv_export("loadBackdrop", zxv_import("./client.c", "terminal_request_backdrop"));
  zxv_export("setBackdrop", zxv_import("./client.c", "terminal_set_backdrop"));
  zxv_export("readConfig", zxv_import("./client.c", "terminal_read_config"));
  zxv_export("writeConfig", zxv_import("./client.c", "terminal_write_config"));
  zxv_export("readSession", zxv_import("./client.c", "terminal_read_session"));
  zxv_export("writeSession", zxv_import("./client.c", "terminal_write_session"));
  zxv_export("open", zxv_import("./client.c", "terminal_open_session"));
  zxv_export("close", zxv_import("./client.c", "terminal_close_session"));
  zxv_export("poll", zxv_import("./client.c", "terminal_poll"));
  zxv_export("directory", zxv_import("./client.c", "terminal_directory"));
  zxv_export("profile", zxv_import("./client.c", "terminal_profile"));
  zxv_export("frame", zxv_import("./client.c", "terminal_frame"));
  zxv_export("image", zxv_import("./client.c", "terminal_image"));
  zxv_export("key", zxv_import("./client.c", "terminal_key"));
  zxv_export("paste", zxv_import("./client.c", "terminal_paste"));
  zxv_export("pointer", zxv_import("./client.c", "terminal_pointer"));
  zxv_export("selection", zxv_import("./client.c", "terminal_selection_text"));
  zxv_export(
      "find", zxv_import("./client.c", "terminal_find_text"));
  zxv_export("scrollOffset", zxv_import("./client.c", "terminal_scroll_offset"));
  zxv_export("linkAt", zxv_import("./client.c", "terminal_link_at_point"));
  zxv_export("capabilities", zxv_import("./client.c", "terminal_capabilities"));
  zxv_export(
      "scroll", zxv_import("./client.c", "terminal_scroll_session"));
}
