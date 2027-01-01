// Generated from the ZX01 image descriptor table.
export interface InputEvent {
  kind: string;
  key: string;
  text: string;
  shift: boolean;
  alt: boolean;
  ctrl: boolean;
  x: number;
  y: number;
  button: number;
}

export interface Style {
  color?: number | string;
  background?: number | string;
  bold?: boolean;
  dim?: boolean;
  italic?: boolean;
  underline?: boolean;
  reverse?: boolean;
  strike?: boolean;
}

export declare function flush(arg0: number): InputEvent[];

export declare function read(arg0: number, arg1: string): InputEvent[];

export declare function closeInput(arg0: number): void;

export declare function createInput(): number;

export declare function wrap(arg0: string, arg1: number): string[];

export declare function cut(arg0: string, arg1: number): string;

export declare function columnsOf(arg0: string): number;

export declare function leave(): string;

export declare function enter(arg0?: boolean): string;

export declare function contents(arg0: number): string[];

export declare function frame(arg0: number): string;

export declare function redraw(arg0: number): void;

export declare function cursor(arg0: number, arg1: number, arg2: number): void;

export declare function box(
  arg0: number,
  arg1: number,
  arg2: number,
  arg3: number,
  arg4: number,
  arg5?: string,
  arg6?: Style | null
): void;

export declare function fill(
  arg0: number,
  arg1: number,
  arg2: number,
  arg3: number,
  arg4: number,
  arg5?: string,
  arg6?: Style | null
): void;

export declare function put(
  arg0: number,
  arg1: number,
  arg2: number,
  arg3: string,
  arg4?: Style | null,
  arg5?: number
): number;

export declare function clear(arg0: number): void;

export declare function resize(arg0: number, arg1: number, arg2: number): void;

export declare function closeScreen(arg0: number): void;

export declare function createScreen(arg0: number, arg1: number, arg2?: number): number;
