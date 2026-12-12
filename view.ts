import type { Element, KeyEvent, PointerEvent, WheelEvent } from "ziran";
import type { SessionPool } from "./terminal";
import "./terminal";
import { terminal_view } from "./view.c";
import "./view.css";

export interface TerminalSession {
  pool: SessionPool;
  id: number;
}

export interface TerminalViewProps {
  id: string;
  session: TerminalSession | null | (() => TerminalSession | null);
  className?: string;
  style?: string;
  role?: string;
  "aria-label"?: string;
  blink?: boolean | (() => boolean);
  interactive?: boolean;
  poll?: boolean;
  onTitleChange?: (title: string) => void;
  onExit?: (status: number) => void;
  onOpenLink?: (uri: string) => void;
  onKeyDown?: (event: KeyEvent) => void;
  onPointerDown?: (event: PointerEvent) => void;
  onPointerMove?: (event: PointerEvent) => void;
  onPointerUp?: (event: PointerEvent) => void;
  onPointerCancel?: (event: PointerEvent) => void;
  onPointerEnter?: (event: PointerEvent) => void;
  onPointerLeave?: (event: PointerEvent) => void;
  onContextMenu?: (event: PointerEvent) => void;
  onWheel?: (event: WheelEvent) => void;
  children?: unknown;
}

export const TerminalView = terminal_view as (props: TerminalViewProps) => Element;
