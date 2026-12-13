#include <ziran_value.h>

static void zx_module_init(void) {
  zxv_types("./view.types.d.ts");
  zxv_load("./terminal");
  zxv_load("./view.css");
  zxv_export("TerminalView", zxv_import("./surface.c", "terminal_view"),
             "(props: TerminalViewProps) => Element");
}
