#include <ziran_value.h>

static void zx_module_init(void) {
  zxv_types("./terminal.types.d.ts");
  zxv_load("./engine");
  zxv_export("dispose", zxv_import("./client.c", "terminal_dispose"),
             "(pool: SessionPool) => void");
  zxv_export("create", zxv_import("./client.c", "terminal_create"),
             "() => SessionPool");
  zxv_export("loadBackdrop", zxv_import("./client.c", "terminal_request_backdrop"),
             "(path: string) => Backdrop | null");
  zxv_export("setBackdrop", zxv_import("./client.c", "terminal_set_backdrop"),
             "(pool: SessionPool, image: Backdrop | null, opacity: number) => void");
  zxv_export("readConfig", zxv_import("./client.c", "terminal_read_config"),
             "() => string | null");
  zxv_export("writeConfig", zxv_import("./client.c", "terminal_write_config"),
             "(contents: string) => boolean");
  zxv_export("readSession", zxv_import("./client.c", "terminal_read_session"),
             "() => string | null");
  zxv_export("writeSession", zxv_import("./client.c", "terminal_write_session"),
             "(contents: string) => boolean");
  zxv_export("open", zxv_import("./client.c", "terminal_open_session"),
             "(pool: SessionPool, shell: string, cwd: string, command: string, "
             "history: number) => number");
  zxv_export("close", zxv_import("./client.c", "terminal_close_session"),
             "(pool: SessionPool, id: number) => void");
  zxv_export("poll", zxv_import("./client.c", "terminal_poll"),
             "(pool: SessionPool, id: number) => SessionState | null");
  zxv_export("directory", zxv_import("./client.c", "terminal_directory"),
             "(pool: SessionPool, id: number) => string");
  zxv_export("profile", zxv_import("./client.c", "terminal_profile"),
             "(pool: SessionPool, id: number, settings: Profile) => boolean");
  zxv_export("frame", zxv_import("./client.c", "terminal_frame"),
             "(pool: SessionPool, id: number, width: number, height: number, blink: "
             "boolean) => number");
  zxv_export("image", zxv_import("./client.c", "terminal_image"),
             "(handle: number) => ImageHandle | undefined");
  zxv_export("key", zxv_import("./client.c", "terminal_key"),
             "(pool: SessionPool, id: number, name: string, mods: number, binding: "
             "number) => boolean");
  zxv_export("paste", zxv_import("./client.c", "terminal_paste"),
             "(pool: SessionPool, id: number, text: string) => void");
  zxv_export("pointer", zxv_import("./client.c", "terminal_pointer"),
             "(pool: SessionPool, id: number, x: number, y: number, mode: number, "
             "button: number, mods: number) => boolean");
  zxv_export("selection", zxv_import("./client.c", "terminal_selection_text"),
             "(pool: SessionPool, id: number) => string");
  zxv_export(
      "find", zxv_import("./client.c", "terminal_find_text"),
      "(pool: SessionPool, id: number, query: string, direction: number) => boolean");
  zxv_export("scrollOffset", zxv_import("./client.c", "terminal_scroll_offset"),
             "(pool: SessionPool, id: number) => number");
  zxv_export("linkAt", zxv_import("./client.c", "terminal_link_at_point"),
             "(pool: SessionPool, id: number, x: number, y: number) => string | null");
  zxv_export("capabilities", zxv_import("./client.c", "terminal_capabilities"),
             "() => TerminalCapabilities");
  zxv_export(
      "scroll", zxv_import("./client.c", "terminal_scroll_session"),
      "(pool: SessionPool, id: number, amount: number, pages?: boolean) => void");
}
