#include <ziran_value.h>

static void zx_module_init(void) {
  zxv_types("./engine.types.d.ts");
  zxv_load("./vendor/libvterm/src/vterm.c");
  zxv_load("./vendor/libvterm/src/parser.c");
  zxv_load("./vendor/libvterm/src/unicode.c");
  zxv_load("./vendor/libvterm/src/encoding.c");
  zxv_load("./vendor/libvterm/src/pen.c");
  zxv_load("./vendor/libvterm/src/keyboard.c");
  zxv_load("./vendor/libvterm/src/mouse.c");
  zxv_load("./vt_state.c");
  zxv_load("./vt_screen.c");
  zxv_export("create", zxv_import("./vt.c", "terminal_engine_create"),
             "(rows: number, columns: number, history: number) => number");
  zxv_export("close", zxv_import("./vt.c", "terminal_engine_close"),
             "(id: number) => void");
  zxv_export("feed", zxv_import("./vt.c", "terminal_engine_feed"),
             "(id: number, bytes: number[]) => boolean");
  zxv_export("resize", zxv_import("./vt.c", "terminal_engine_resize"),
             "(id: number, rows: number, columns: number) => boolean");
  zxv_export("snapshot", zxv_import("./vt.c", "terminal_engine_snapshot"),
             "(id: number) => Snapshot | null");
  zxv_export("changes", zxv_import("./vt.c", "terminal_engine_changes"),
             "(id: number) => Changes | null");
  zxv_export("paint", zxv_import("./vt.c", "terminal_engine_paint"),
             "(id: number, options: PaintOptions) => PaintCommand[] | null");
  zxv_export("takeClipboard", zxv_import("./vt.c", "terminal_engine_take_clipboard"),
             "(id: number) => string | null");
  zxv_export("replyClipboard", zxv_import("./vt.c", "terminal_engine_reply_clipboard"),
             "(id: number, bytes: number[]) => boolean");
  zxv_export("utf8", zxv_import("./vt.c", "terminal_utf8"),
             "(text: string) => number[]");
  zxv_export("output", zxv_import("./vt.c", "terminal_engine_output"),
             "(id: number) => number[] | null");
  zxv_export("key", zxv_import("./vt.c", "terminal_engine_key"),
             "(id: number, name: string, modifiers: number) => boolean");
  zxv_export("paste", zxv_import("./vt.c", "terminal_engine_paste"),
             "(id: number, bytes: number[]) => boolean");
  zxv_export("scroll", zxv_import("./vt.c", "terminal_engine_scroll"),
             "(id: number, rows: number) => boolean");
  zxv_export("history", zxv_import("./vt.c", "terminal_engine_history"),
             "(id: number, limit: number) => boolean");
  zxv_export("select", zxv_import("./vt.c", "terminal_engine_select"),
             "(id: number, row: number, column: number, mode: number) => boolean");
  zxv_export("selection", zxv_import("./vt.c", "terminal_engine_selection"),
             "(id: number) => string");
  zxv_export("find", zxv_import("./vt.c", "terminal_engine_find"),
             "(id: number, query: string, direction: number) => boolean");
  zxv_export("mouse", zxv_import("./vt.c", "terminal_engine_mouse"),
             "(id: number, row: number, column: number, mode: number, button: number, "
             "modifiers: number) => boolean");
  zxv_export("colors", zxv_import("./vt.c", "terminal_engine_colors"),
             "(id: number, foreground: number, background: number, ambiguous: boolean) "
             "=> boolean");
  zxv_export("linkAt", zxv_import("./vt.c", "terminal_engine_link"),
             "(id: number, row: number, column: number) => string | null");
  zxv_export("info", zxv_import("./vt.c", "terminal_engine_info"),
             "(id: number) => { title: string; rows: number; columns: number; offset: "
             "number; failed: boolean; pending: number; clipboardRequested: boolean; "
             "dirty: boolean; } | null");
  zxv_export("redraw", zxv_import("./vt.c", "terminal_engine_redraw"),
             "(id: number) => void");
}
