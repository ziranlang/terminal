import type { Changes, PaintCommand, PaintOptions, Snapshot } from "./engine";

export declare const terminal_engine_create: (
  rows: number,
  columns: number,
  history: number
) => number;

export declare const terminal_engine_close: (id: number) => void;

export declare const terminal_engine_feed: (id: number, bytes: number[]) => boolean;

export declare const terminal_engine_resize: (
  id: number,
  rows: number,
  columns: number
) => boolean;

export declare const terminal_engine_snapshot: (id: number) => Snapshot | null;

export declare const terminal_engine_changes: (id: number) => Changes | null;

export declare const terminal_engine_paint: (
  id: number,
  options: PaintOptions
) => PaintCommand[] | null;

export declare const terminal_engine_take_clipboard: (id: number) => string | null;

export declare const terminal_engine_reply_clipboard: (
  id: number,
  bytes: number[]
) => boolean;

export declare const terminal_utf8: (text: string) => number[];

export declare const terminal_engine_output: (id: number) => number[] | null;

export declare const terminal_engine_key: (
  id: number,
  name: string,
  modifiers: number
) => boolean;

export declare const terminal_engine_paste: (id: number, bytes: number[]) => boolean;

export declare const terminal_engine_scroll: (id: number, rows: number) => boolean;

export declare const terminal_engine_history: (id: number, limit: number) => boolean;

export declare const terminal_engine_select: (
  id: number,
  row: number,
  column: number,
  mode: number
) => boolean;

export declare const terminal_engine_selection: (id: number) => string;

export declare const terminal_engine_find: (
  id: number,
  query: string,
  direction: number
) => boolean;

export declare const terminal_engine_mouse: (
  id: number,
  row: number,
  column: number,
  mode: number,
  button: number,
  modifiers: number
) => boolean;

export declare const terminal_engine_colors: (
  id: number,
  foreground: number,
  background: number,
  ambiguous: boolean
) => boolean;

export declare const terminal_engine_link: (
  id: number,
  row: number,
  column: number
) => string | null;

export declare const terminal_engine_info: (id: number) => {
  title: string;
  rows: number;
  columns: number;
  offset: number;
  failed: boolean;
  pending: number;
  clipboardRequested: boolean;
  dirty: boolean;
} | null;

export declare const terminal_engine_redraw: (id: number) => void;
