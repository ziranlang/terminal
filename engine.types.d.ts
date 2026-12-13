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

export interface Changes extends ScreenState {
  lines: (Cell[] | null)[];
}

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

export type PaintCommand = (number | boolean | string)[];
