// Generated from the ZX01 image descriptor table.
export interface TerminalViewProps {
  id: string;
  session: TerminalSession | null | (() => TerminalSession | null);
  className?: string;
  style?: string;
  role?: string;
  "aria-label"?: string;
  blink?: boolean | (() => boolean);
  textVisible?: boolean | (() => boolean);
  interactive?: boolean;
  poll?: boolean;
  onTitleChange?: (arg0: string) => void;
  onExit?: (arg0: number) => void;
  onOpenLink?: (arg0: string) => void;
  onKeyDown?: (arg0: import("ziran").KeyEvent) => void;
  onPointerDown?: (arg0: import("ziran").PointerEvent) => void;
  onPointerMove?: (arg0: import("ziran").PointerEvent) => void;
  onPointerUp?: (arg0: import("ziran").PointerEvent) => void;
  onPointerCancel?: (arg0: import("ziran").PointerEvent) => void;
  onPointerEnter?: (arg0: import("ziran").PointerEvent) => void;
  onPointerLeave?: (arg0: import("ziran").PointerEvent) => void;
  onContextMenu?: (arg0: import("ziran").PointerEvent) => void;
  onWheel?: (arg0: import("ziran").WheelEvent) => void;
  children?: unknown;
}

export interface TerminalSession {
  pool: SessionPool;
  id: number;
}

export type SessionPool = { readonly __terminalPool: true };

export declare function TerminalView(arg0: TerminalViewProps): import("ziran").Element;
