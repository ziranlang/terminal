// Generated from the ZX01 image descriptor table.
export type SessionPool = { readonly __terminalPool: true };

export interface TerminalCapabilities {
  version: number;
  pty: boolean;
  drawing: boolean;
  clipboard: boolean;
  reason: string;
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
  palette?: number[];
  boldColor?: number;
  boldIsBright?: boolean;
  cursorForeground?: number;
  wordCharacters?: string;
  rewrap?: boolean;
  hyperlinks?: boolean;
  detectUrls?: boolean;
  cellWidthScale?: number;
  cellHeightScale?: number;
  scrollOnOutput?: boolean;
  scrollbar?: "left" | "right" | "hidden";
}

export interface SessionState {
  title: string;
  status: number;
  clipboard: string | null;
  activity: boolean;
  bell: boolean;
  resize: { rows: number; columns: number } | null;
}

export type WindowPort = { readonly __terminalWindow: true };

export interface WindowMessage {
  text: string;
  session: number;
}

export type Backdrop = { readonly __terminalBackdrop: true };

export declare function scroll(
  arg0: SessionPool,
  arg1: number,
  arg2: number,
  arg3?: boolean
): void;

export declare function capabilities(): TerminalCapabilities;

export declare function linkAt(
  arg0: SessionPool,
  arg1: number,
  arg2: number,
  arg3: number
): string | null;

export declare function scrollOffset(arg0: SessionPool, arg1: number): number;

export declare function find(
  arg0: SessionPool,
  arg1: number,
  arg2: string,
  arg3: number
): boolean;

export declare function search(
  arg0: SessionPool,
  arg1: number,
  arg2: string,
  arg3: number,
  arg4: {
    matchCase?: boolean;
    wholeWord?: boolean;
    regex?: boolean;
    wrap?: boolean;
    restart?: boolean;
  }
): number;

export declare function selectionHtml(arg0: SessionPool, arg1: number): string;

export declare function selection(arg0: SessionPool, arg1: number): string;

export declare function parseColor(arg0: string): number;

export declare function pointer(
  arg0: SessionPool,
  arg1: number,
  arg2: number,
  arg3: number,
  arg4: number,
  arg5: number,
  arg6: number
): boolean;

export declare function paste(arg0: SessionPool, arg1: number, arg2: string): boolean;

export declare function key(
  arg0: SessionPool,
  arg1: number,
  arg2: string,
  arg3: number,
  arg4: number
): boolean;

export declare function image(arg0: number): import("ziran").ImageHandle | undefined;

export declare function frame(
  arg0: SessionPool,
  arg1: number,
  arg2: number,
  arg3: number,
  arg4: boolean,
  arg5?: boolean
): number;

export declare function profile(
  arg0: SessionPool,
  arg1: number,
  arg2: Profile
): boolean;

export declare function directory(arg0: SessionPool, arg1: number): string;

export declare function focus(arg0: SessionPool, arg1: number, arg2: boolean): void;

export declare function poll(arg0: SessionPool, arg1: number): SessionState | null;

export declare function close(arg0: SessionPool, arg1: number): void;

export declare function measure(
  arg0: string,
  arg1: number,
  arg2?: number,
  arg3?: number
): { width: number; height: number } | null;

export declare function reset(arg0: SessionPool, arg1: number, arg2: boolean): boolean;

export declare function encodable(
  arg0: SessionPool,
  arg1: number,
  arg2: string
): boolean;

export declare function setEncoding(
  arg0: SessionPool,
  arg1: number,
  arg2: string
): boolean;

export declare function startProgram(arg0: string[], arg1: string): string;

export declare function moveSession(
  arg0: SessionPool,
  arg1: number,
  arg2: string,
  arg3: string
): boolean;

export declare function sendMessage(arg0: string, arg1: string): boolean;

export declare function receiveMessage(
  arg0: WindowPort,
  arg1: SessionPool,
  arg2?: (arg0: string) => boolean
): WindowMessage | null;

export declare function closePort(arg0: WindowPort): void;

export declare function touchPort(arg0: WindowPort): void;

export declare function openPort(arg0: string): WindowPort | null;

export declare function relaunch(arg0: SessionPool, arg1: number): boolean;

export declare function sendSignal(
  arg0: SessionPool,
  arg1: number,
  arg2: string
): boolean;

export declare function hasForegroundJob(arg0: SessionPool, arg1: number): boolean;

export declare function launch(
  arg0: SessionPool,
  arg1: string,
  arg2: string,
  arg3: string,
  arg4: number,
  arg5: { direct?: boolean; login?: boolean; encoding?: string }
): number;

export declare function open(
  arg0: SessionPool,
  arg1: string,
  arg2: string,
  arg3: string,
  arg4: number
): number;

export declare function writeSession(arg0: string): boolean;

export declare function readSession(): string | null;

export declare function writeConfig(arg0: string): boolean;

export declare function readConfig(): string | null;

export declare function setBackdrop(
  arg0: SessionPool,
  arg1: Backdrop | null,
  arg2: number,
  arg3?: "filled" | "tiled" | "centered" | "scaled" | "stretched" | "transparent"
): void;

export declare function loadBackdrop(arg0: string): Backdrop | null;

export declare function create(): SessionPool;

export declare function dispose(arg0: SessionPool): void;
