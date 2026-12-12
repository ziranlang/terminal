import "./engine";
import type { ImageHandle } from "ziran";
import {
  terminal_create,
  terminal_dispose,
  terminal_capabilities,
  terminal_request_backdrop,
  terminal_set_backdrop,
  terminal_read_config,
  terminal_write_config,
  terminal_read_session,
  terminal_write_session,
  terminal_open_session,
  terminal_close_session,
  terminal_poll,
  terminal_directory,
  terminal_profile,
  terminal_frame,
  terminal_image,
  terminal_key,
  terminal_paste,
  terminal_pointer,
  terminal_selection_text,
  terminal_find_text,
  terminal_scroll_offset,
  terminal_link_at_point,
  terminal_scroll_session
} from "./client.c";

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

export const dispose = terminal_dispose as (pool: SessionPool) => void;
export const create = terminal_create as () => SessionPool;
export const loadBackdrop = terminal_request_backdrop as (
  path: string
) => Backdrop | null;
export const setBackdrop = terminal_set_backdrop as (
  pool: SessionPool,
  image: Backdrop | null,
  opacity: number
) => void;
export const readConfig = terminal_read_config as () => string | null;
export const writeConfig = terminal_write_config as (contents: string) => boolean;
export const readSession = terminal_read_session as () => string | null;
export const writeSession = terminal_write_session as (contents: string) => boolean;
export const open = terminal_open_session as (
  pool: SessionPool,
  shell: string,
  cwd: string,
  command: string,
  history: number
) => number;
export const close = terminal_close_session as (pool: SessionPool, id: number) => void;
export const poll = terminal_poll as (
  pool: SessionPool,
  id: number
) => SessionState | null;
export const directory = terminal_directory as (
  pool: SessionPool,
  id: number
) => string;
export const profile = terminal_profile as (
  pool: SessionPool,
  id: number,
  settings: Profile
) => boolean;
export const frame = terminal_frame as (
  pool: SessionPool,
  id: number,
  width: number,
  height: number,
  blink: boolean
) => number;
export const image = terminal_image as (handle: number) => ImageHandle | undefined;
export const key = terminal_key as (
  pool: SessionPool,
  id: number,
  name: string,
  mods: number,
  binding: number
) => boolean;
export const paste = terminal_paste as (
  pool: SessionPool,
  id: number,
  text: string
) => void;
export const pointer = terminal_pointer as (
  pool: SessionPool,
  id: number,
  x: number,
  y: number,
  mode: number,
  button: number,
  mods: number
) => boolean;
export const selection = terminal_selection_text as (
  pool: SessionPool,
  id: number
) => string;
export const find = terminal_find_text as (
  pool: SessionPool,
  id: number,
  query: string,
  direction: number
) => boolean;
export const scrollOffset = terminal_scroll_offset as (
  pool: SessionPool,
  id: number
) => number;
export const linkAt = terminal_link_at_point as (
  pool: SessionPool,
  id: number,
  x: number,
  y: number
) => string | null;

export function scroll(
  pool: SessionPool,
  id: number,
  amount: number,
  pages?: boolean
): void {
  terminal_scroll_session(pool, id, amount, pages);
}

export interface TerminalCapabilities {
  version: number;
  pty: boolean;
  drawing: boolean;
  clipboard: boolean;
  reason: string;
}

export const capabilities = terminal_capabilities as () => TerminalCapabilities;
