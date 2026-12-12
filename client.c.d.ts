import type { ImageHandle } from "ziran";
import type {
  Backdrop,
  Profile,
  SessionPool,
  SessionState,
  TerminalCapabilities
} from "./terminal";

export declare function terminal_create(): SessionPool;

export declare function terminal_request_backdrop(path: string): Backdrop | null;

export declare function terminal_set_backdrop(
  pool: SessionPool,
  image: Backdrop | null,
  opacity: number
): void;

export declare function terminal_read_config(): string | null;

export declare function terminal_write_config(contents: string): boolean;

export declare function terminal_read_session(): string | null;

export declare function terminal_write_session(contents: string): boolean;

export declare function terminal_open_session(
  pool: SessionPool,
  shell: string,
  cwd: string,
  command: string,
  history: number
): number;

export declare function terminal_close_session(pool: SessionPool, id: number): void;

export declare function terminal_poll(
  pool: SessionPool,
  id: number
): SessionState | null;

export declare function terminal_directory(pool: SessionPool, id: number): string;

export declare function terminal_profile(
  pool: SessionPool,
  id: number,
  settings: Profile
): boolean;

export declare function terminal_frame(
  pool: SessionPool,
  id: number,
  width: number,
  height: number,
  blink: boolean
): number;

export declare function terminal_image(handle: number): ImageHandle | undefined;

export declare function terminal_key(
  pool: SessionPool,
  id: number,
  name: string,
  mods: number,
  binding: number
): boolean;

export declare function terminal_paste(
  pool: SessionPool,
  id: number,
  text: string
): void;

export declare function terminal_pointer(
  pool: SessionPool,
  id: number,
  x: number,
  y: number,
  mode: number,
  button: number,
  mods: number
): boolean;

export declare function terminal_scroll_session(
  pool: SessionPool,
  id: number,
  amount: number,
  pages: boolean | undefined
): void;

export declare function terminal_selection_text(pool: SessionPool, id: number): string;

export declare function terminal_find_text(
  pool: SessionPool,
  id: number,
  query: string,
  direction: number
): boolean;

export declare function terminal_scroll_offset(pool: SessionPool, id: number): number;

export declare function terminal_link_at_point(
  pool: SessionPool,
  id: number,
  x: number,
  y: number
): string | null;

export declare function terminal_capabilities(): TerminalCapabilities;

export declare function terminal_dispose(pool: SessionPool): void;
