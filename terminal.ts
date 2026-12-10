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

export const create = native("terminal.create") as () => SessionPool;
export const loadBackdrop = native("terminal.loadBackdrop") as (
  path: string
) => Backdrop | null;
export const setBackdrop = native("terminal.setBackdrop") as (
  pool: SessionPool,
  image: Backdrop | null,
  opacity: number
) => void;
export const readConfig = native("terminal.configRead") as () => string | null;
export const writeConfig = native("terminal.configWrite") as (
  contents: string
) => boolean;
export const readSession = native("terminal.sessionRead") as () => string | null;
export const writeSession = native("terminal.sessionWrite") as (
  contents: string
) => boolean;
export const open = native("terminal.open") as (
  pool: SessionPool,
  shell: string,
  cwd: string,
  command: string,
  history: number
) => number;
const session = native("terminal.session") as (
  pool: SessionPool,
  id: number,
  operation: number,
  values: (string | number | boolean)[]
) => unknown;

export function close(pool: SessionPool, id: number): void {
  session(pool, id, 0, []);
}

export function poll(pool: SessionPool, id: number): SessionState | null {
  return session(pool, id, 1, []) as SessionState | null;
}

export function directory(pool: SessionPool, id: number): string {
  return session(pool, id, 2, []) as string;
}

export function profile(pool: SessionPool, id: number, settings: Profile): boolean {
  return (
    session(pool, id, 3, [
      settings.font,
      settings.size,
      settings.history,
      settings.foreground,
      settings.background,
      settings.cursor,
      settings.selectionForeground,
      settings.selectionBackground,
      settings.cursorShape,
      settings.allowBold,
      settings.ambiguousWidthWide === true
    ]) === true
  );
}

export function frame(
  pool: SessionPool,
  id: number,
  width: number,
  height: number,
  blink: boolean
): number {
  return session(pool, id, 4, [width, height, blink]) as number;
}

export function image(handle: number): ImageHandle | undefined {
  return handle > 0 ? { __ziranImage: handle, mime: "image/x-ziran-rgba" } : undefined;
}

export function key(
  pool: SessionPool,
  id: number,
  name: string,
  mods: number,
  binding: number
): boolean {
  return session(pool, id, 5, [name, mods, binding]) === true;
}

export function paste(pool: SessionPool, id: number, text: string): void {
  session(pool, id, 6, [text]);
}

export function pointer(
  pool: SessionPool,
  id: number,
  x: number,
  y: number,
  mode: number,
  button: number,
  mods: number
): boolean {
  return session(pool, id, 7, [x, y, mode, button, mods]) === true;
}

export function scroll(
  pool: SessionPool,
  id: number,
  amount: number,
  pages = false
): void {
  session(pool, id, 8, [amount, pages]);
}

export function selection(pool: SessionPool, id: number): string {
  return session(pool, id, 9, []) as string;
}

export function find(
  pool: SessionPool,
  id: number,
  query: string,
  direction: number
): boolean {
  return session(pool, id, 10, [query, direction]) === true;
}

export function scrollOffset(pool: SessionPool, id: number): number {
  return session(pool, id, 11, []) as number;
}

export function linkAt(
  pool: SessionPool,
  id: number,
  x: number,
  y: number
): string | null {
  return session(pool, id, 12, [x, y]) as string | null;
}
