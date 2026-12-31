// Generated from the ZX01 image descriptor table.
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
  boldColor?: number;
  boldIsBright?: boolean;
  cursorForeground?: number;
  textVisible?: boolean;
  fontWidth?: number;
  fontHeight?: number;
  fontAscent?: number;
  fontTop?: number;
}

export type PaintCommand = (number | boolean | string)[];

export interface Changes {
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
  lines: (Cell[] | null)[];
}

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

export interface Snapshot {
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
  lines: Cell[][];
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

export declare function redraw(arg0: number): void;

export declare function info(arg0: number): {
  title: string;
  rows: number;
  columns: number;
  offset: number;
  failed: boolean;
  pending: number;
  clipboardRequested: boolean;
  dirty: boolean;
} | null;

export declare function linkAt(arg0: number, arg1: number, arg2: number): string | null;

export declare function colors(
  arg0: number,
  arg1: number,
  arg2: number,
  arg3: boolean
): boolean;

export declare function mouse(
  arg0: number,
  arg1: number,
  arg2: number,
  arg3: number,
  arg4: number,
  arg5: number
): boolean;

export declare function find(arg0: number, arg1: string, arg2: number): boolean;

export declare function search(
  arg0: number,
  arg1: string,
  arg2: number,
  arg3: {
    matchCase?: boolean;
    wholeWord?: boolean;
    regex?: boolean;
    wrap?: boolean;
    restart?: boolean;
  }
): number;

export declare function selectionHtml(arg0: number): string;

export declare function selection(arg0: number): string;

export declare function select(
  arg0: number,
  arg1: number,
  arg2: number,
  arg3: number
): boolean;

export declare function history(arg0: number, arg1: number): boolean;

export declare function scroll(arg0: number, arg1: number): boolean;

export declare function load(arg0: string): number;

export declare function save(arg0: number): string | null;

export declare function textRules(
  arg0: number,
  arg1: string,
  arg2: boolean,
  arg3?: boolean,
  arg4?: boolean
): boolean;

export declare function setEncoding(arg0: number, arg1: string): boolean;

export declare function paste(arg0: number, arg1: number[]): boolean;

export declare function key(arg0: number, arg1: string, arg2: number): boolean;

export declare function output(arg0: number): number[] | null;

export declare function utf8(arg0: string): number[];

export declare function replyClipboard(arg0: number, arg1: number[]): boolean;

export declare function takeClipboard(arg0: number): string | null;

export declare function paint(arg0: number, arg1: PaintOptions): PaintCommand[] | null;

export declare function changes(arg0: number): Changes | null;

export declare function snapshot(arg0: number): Snapshot | null;

export declare function resize(arg0: number, arg1: number, arg2: number): boolean;

export declare function feed(arg0: number, arg1: number[]): boolean;

export declare function close(arg0: number): void;

export declare function create(arg0: number, arg1: number, arg2: number): number;

export declare function colorLevel(
  arg0: Record<string, string>,
  arg1: boolean,
  arg2: boolean
): number;

export declare function visibleText(arg0: string): string;

export declare function columns16(arg0: string): number;

export declare function wrapEnds(
  arg0: number[],
  arg1: number,
  arg2: number,
  arg3: boolean
): number[] | null;

export declare function wrapWords(arg0: string, arg1: boolean): number[];
