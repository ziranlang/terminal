/// <reference path="./vterm-sources.d.ts" />
import "./vendor/libvterm/src/vterm.c";
import "./vendor/libvterm/src/parser.c";
import "./vendor/libvterm/src/unicode.c";
import "./vendor/libvterm/src/encoding.c";
import "./vendor/libvterm/src/pen.c";
import "./vendor/libvterm/src/keyboard.c";
import "./vendor/libvterm/src/mouse.c";
import "./vendor/libvterm/src/state.c";
import "./vendor/libvterm/src/screen.c";
import {
  terminal_engine_create,
  terminal_engine_close,
  terminal_engine_feed,
  terminal_engine_resize,
  terminal_engine_snapshot,
  terminal_engine_changes,
  terminal_engine_paint,
  terminal_engine_take_clipboard,
  terminal_engine_reply_clipboard,
  terminal_utf8,
  terminal_engine_output,
  terminal_engine_key,
  terminal_engine_paste,
  terminal_engine_scroll,
  terminal_engine_history,
  terminal_engine_select,
  terminal_engine_selection,
  terminal_engine_find,
  terminal_engine_mouse,
  terminal_engine_colors,
  terminal_engine_link,
  terminal_engine_info,
  terminal_engine_redraw
} from "./engine.c";

export interface Cell {
  chars: number[];
  width: number;
  foreground: number;
  background: number;
  attributes: number;
  hyperlink: string | null;
  selected: boolean;
  defaultBackground: boolean;
}

export interface ScreenState {
  rows: number;
  columns: number;
  title: string;
  alternate: boolean;
  history: number;
  offset: number;
  failed: boolean;
  cursor: {
    row: number;
    column: number;
    visible: boolean;
    blink: boolean;
    shape: number;
  };
  dirtyRows: number[];
}

export interface Snapshot extends ScreenState {
  lines: Cell[][];
}

export const create = terminal_engine_create as (
  rows: number,
  columns: number,
  history: number
) => number;
export const close = terminal_engine_close as (id: number) => void;
export const feed = terminal_engine_feed as (id: number, bytes: number[]) => boolean;
export const resize = terminal_engine_resize as (
  id: number,
  rows: number,
  columns: number
) => boolean;
export const snapshot = terminal_engine_snapshot as (id: number) => Snapshot | null;

export interface Changes extends ScreenState {
  lines: (Cell[] | null)[];
}

export const changes = terminal_engine_changes as (id: number) => Changes | null;

export interface PaintOptions {
  width: number;
  height: number;
  cellWidth: number;
  cellHeight: number;
  cursor: number;
  selectionForeground: number;
  selectionBackground: number;
  cursorShape: number;
  allowBold: boolean;
  monospace: boolean;
  blink: boolean;
  full?: boolean;
  scrollbar?: boolean;
}

/** Pixel clip x/y/width/height follows the operation: 0 restores background;
 * 1 adds RGB; 2 adds RGB, font weight, italic and Unicode text. */
export type PaintCommand = (number | boolean | string)[];

export const paint = terminal_engine_paint as (
  id: number,
  options: PaintOptions
) => PaintCommand[] | null;
export const takeClipboard = terminal_engine_take_clipboard as (
  id: number
) => string | null;
export const replyClipboard = terminal_engine_reply_clipboard as (
  id: number,
  bytes: number[]
) => boolean;
export const utf8 = terminal_utf8 as (text: string) => number[];
export const output = terminal_engine_output as (id: number) => number[] | null;
export const key = terminal_engine_key as (
  id: number,
  name: string,
  modifiers: number
) => boolean;
export const paste = terminal_engine_paste as (id: number, bytes: number[]) => boolean;
export const scroll = terminal_engine_scroll as (id: number, rows: number) => boolean;

export const history = terminal_engine_history as (
  id: number,
  limit: number
) => boolean;
export const select = terminal_engine_select as (
  id: number,
  row: number,
  column: number,
  mode: number
) => boolean;
export const selection = terminal_engine_selection as (id: number) => string;
export const find = terminal_engine_find as (
  id: number,
  query: string,
  direction: number
) => boolean;
export const mouse = terminal_engine_mouse as (
  id: number,
  row: number,
  column: number,
  mode: number,
  button: number,
  modifiers: number
) => boolean;
export const colors = terminal_engine_colors as (
  id: number,
  foreground: number,
  background: number,
  ambiguous: boolean
) => boolean;
export const linkAt = terminal_engine_link as (
  id: number,
  row: number,
  column: number
) => string | null;
export const info = terminal_engine_info as (id: number) => {
  title: string;
  rows: number;
  columns: number;
  offset: number;
  failed: boolean;
  pending: number;
  clipboardRequested: boolean;
  dirty: boolean;
} | null;
export const redraw = terminal_engine_redraw as (id: number) => void;
