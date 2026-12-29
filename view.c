#include <ziran_value.h>

static void zx_module_init(void) {
  zxv_type_source(
      "type SessionPool = { readonly __terminalPool: true; };\n"
      "export interface TerminalSession { pool: SessionPool; id: number; }\n"
      "export interface TerminalViewProps { id: string; session: "
      "TerminalSession | null | (() => TerminalSession | null); className?: "
      "string; style?: string; role?: string; \"aria-label\"?: string; blink?: "
      "boolean | (() => boolean); textVisible?: boolean | (() => boolean); "
      "interactive?: boolean; poll?: boolean; "
      "onTitleChange?: (title: string) => void; onExit?: (status: number) => "
      "void; onOpenLink?: (uri: string) => void; onKeyDown?: (event: KeyEvent) "
      "=> void; onPointerDown?: (event: PointerEvent) => void; onPointerMove?: "
      "(event: PointerEvent) => void; onPointerUp?: (event: PointerEvent) => "
      "void; onPointerCancel?: (event: PointerEvent) => void; onPointerEnter?: "
      "(event: PointerEvent) => void; onPointerLeave?: (event: PointerEvent) => "
      "void; onContextMenu?: (event: PointerEvent) => void; onWheel?: (event: "
      "WheelEvent) => void; children?: unknown; }\n"
      "export declare const TerminalView: (props: TerminalViewProps) => "
      "Element;\n");
  zxv_load("./terminal");
  zxv_load("./view.css");
  zxv_export("TerminalView", zxv_import("./surface.c", "terminal_view"));
}
