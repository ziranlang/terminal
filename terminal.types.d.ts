import type { ImageHandle } from "ziran";

export type SessionPool = { readonly __terminalPool: true };

export type Backdrop = { readonly __terminalBackdrop: true };

export interface SessionState {
  title: string;
  status: number;
  clipboard: string | null;
}

export interface Profile {
  font: string;
  size: number;
  history: number;
  foreground: number;
  background: number;
  cursor: number;
  selectionForeground: number;
  selectionBackground: number;
  cursorShape: number;
  allowBold: boolean;
  ambiguousWidthWide?: boolean;
}

export interface TerminalCapabilities {
  version: number;
  pty: boolean;
  drawing: boolean;
  clipboard: boolean;
  reason: string;
}
