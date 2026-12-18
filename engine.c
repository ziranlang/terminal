#include <ziran_value.h>

static void zx_module_init(void) {
  zxv_load("./vendor/libvterm/src/vterm.c");
  zxv_load("./vendor/libvterm/src/parser.c");
  zxv_load("./vendor/libvterm/src/unicode.c");
  zxv_load("./vendor/libvterm/src/encoding.c");
  zxv_load("./vendor/libvterm/src/pen.c");
  zxv_load("./vendor/libvterm/src/keyboard.c");
  zxv_load("./vendor/libvterm/src/mouse.c");
  zxv_load("./vt_state.c");
  zxv_load("./vt_screen.c");
  zxv_export("create", zxv_import("./vt.c", "terminal_engine_create"));
  zxv_export("close", zxv_import("./vt.c", "terminal_engine_close"));
  zxv_export("feed", zxv_import("./vt.c", "terminal_engine_feed"));
  zxv_export("resize", zxv_import("./vt.c", "terminal_engine_resize"));
  zxv_export("snapshot", zxv_import("./vt.c", "terminal_engine_snapshot"));
  zxv_export("changes", zxv_import("./vt.c", "terminal_engine_changes"));
  zxv_export("paint", zxv_import("./vt.c", "terminal_engine_paint"));
  zxv_export("takeClipboard", zxv_import("./vt.c", "terminal_engine_take_clipboard"));
  zxv_export("replyClipboard", zxv_import("./vt.c", "terminal_engine_reply_clipboard"));
  zxv_export("utf8", zxv_import("./vt.c", "terminal_utf8"));
  zxv_export("output", zxv_import("./vt.c", "terminal_engine_output"));
  zxv_export("key", zxv_import("./vt.c", "terminal_engine_key"));
  zxv_export("paste", zxv_import("./vt.c", "terminal_engine_paste"));
  zxv_export("scroll", zxv_import("./vt.c", "terminal_engine_scroll"));
  zxv_export("history", zxv_import("./vt.c", "terminal_engine_history"));
  zxv_export("select", zxv_import("./vt.c", "terminal_engine_select"));
  zxv_export("selection", zxv_import("./vt.c", "terminal_engine_selection"));
  zxv_export("find", zxv_import("./vt.c", "terminal_engine_find"));
  zxv_export("mouse", zxv_import("./vt.c", "terminal_engine_mouse"));
  zxv_export("colors", zxv_import("./vt.c", "terminal_engine_colors"));
  zxv_export("linkAt", zxv_import("./vt.c", "terminal_engine_link"));
  zxv_export("info", zxv_import("./vt.c", "terminal_engine_info"));
  zxv_export("redraw", zxv_import("./vt.c", "terminal_engine_redraw"));
}
