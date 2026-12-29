#include <ziran_value.h>

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const parseColor: (text: string) => number;\n"
      "export type SessionPool = { readonly __terminalPool: true; };\n"
      "export type Backdrop = { readonly __terminalBackdrop: true; };\n"
      "export interface SessionState { title: string; status: number; "
      "clipboard: string | null; activity: boolean; bell: boolean; "
      "resize: { rows: number; columns: number } | null; }\n"
      "export interface Profile { font: string; size: number; history: number; "
      "foreground: number; background: number; cursor: number; "
      "selectionForeground: number; selectionBackground: number; cursorShape: "
      "number; allowBold: boolean; ambiguousWidthWide?: boolean; palette?: number[]; "
      "boldColor?: number; boldIsBright?: boolean; cursorForeground?: number; "
      "wordCharacters?: string; rewrap?: boolean; hyperlinks?: boolean; "
      "detectUrls?: boolean; cellWidthScale?: number; "
      "cellHeightScale?: number; scrollOnOutput?: boolean; scrollbar?: \"left\" | "
      "\"right\" | \"hidden\"; }\n"
      "export interface TerminalCapabilities { version: number; pty: boolean; "
      "drawing: boolean; clipboard: boolean; reason: string; }\n"
      "export declare const dispose: (pool: SessionPool) => void;\n"
      "export declare const create: () => SessionPool;\n"
      "export declare const loadBackdrop: (path: string) => Backdrop | null;\n"
      "export declare const setBackdrop: (pool: SessionPool, image: Backdrop | "
      "null, opacity: number, style?: \"filled\" | \"tiled\" | \"centered\" | "
      "\"scaled\" | \"stretched\" | \"transparent\") => void;\n"
      "export declare const readConfig: () => string | null;\n"
      "export declare const writeConfig: (contents: string) => boolean;\n"
      "export declare const readSession: () => string | null;\n"
      "export declare const writeSession: (contents: string) => boolean;\n"
      "export declare const open: (pool: SessionPool, shell: string, cwd: "
      "string, command: string, history: number) => number;\n"
      "export declare const launch: (pool: SessionPool, shell: string, cwd: string, "
      "command: string, history: number, options: { direct?: boolean; login?: boolean; "
      "encoding?: string; }) => number;\n"
      "export type WindowPort = { readonly __terminalWindow: true; };\n"
      "export interface WindowMessage { text: string; session: number; }\n"
      "export declare const openPort: (group: string) => WindowPort | null;\n"
      "export declare const touchPort: (port: WindowPort) => void;\n"
      "export declare const closePort: (port: WindowPort) => void;\n"
      "export declare const receiveMessage: (port: WindowPort, pool: SessionPool, "
      "accept?: (text: string) => boolean) => WindowMessage | null;\n"
      "export declare const sendMessage: (group: string, text: string) => boolean;\n"
      "export declare const moveSession: (pool: SessionPool, id: number, group: "
      "string, "
      "text: string) => boolean;\n"
      "export declare const startProgram: (argv: string[], directory: string) => "
      "string;\n"
      "export declare const setEncoding: (pool: SessionPool, id: number, name: string) "
      "=> boolean;\n"
      "export declare const encodable: (pool: SessionPool, id: number, text: string) "
      "=> boolean;\n"
      "export declare const hasForegroundJob: (pool: SessionPool, id: number) => "
      "boolean;\n"
      "export declare const sendSignal: (pool: SessionPool, id: number, signal: "
      "string) => boolean;\n"
      "export declare const relaunch: (pool: SessionPool, id: number) => boolean;\n"
      "export declare const reset: (pool: SessionPool, id: number, clear: boolean) => "
      "boolean;\n"
      "export declare const measure: (font: string, size: number, widthScale?: number, "
      "heightScale?: number) => { width: number; "
      "height: number } | null;\n"
      "export declare const close: (pool: SessionPool, id: number) => void;\n"
      "export declare const poll: (pool: SessionPool, id: number) => "
      "SessionState | null;\n"
      "export declare const focus: (pool: SessionPool, id: number, focused: boolean) "
      "=> "
      "void;\n"
      "export declare const directory: (pool: SessionPool, id: number) => "
      "string;\n"
      "export declare const profile: (pool: SessionPool, id: number, settings: "
      "Profile) => boolean;\n"
      "export declare const frame: (pool: SessionPool, id: number, width: "
      "number, height: number, blink: boolean, textVisible?: boolean) => number;\n"
      "export declare const image: (handle: number) => ImageHandle | undefined;\n"
      "export declare const key: (pool: SessionPool, id: number, name: string, "
      "mods: number, binding: number) => boolean;\n"
      "export declare const paste: (pool: SessionPool, id: number, text: "
      "string) => boolean;\n"
      "export declare const pointer: (pool: SessionPool, id: number, x: number, "
      "y: number, mode: number, button: number, mods: number) => boolean;\n"
      "export declare const selection: (pool: SessionPool, id: number) => "
      "string;\n"
      "export declare const selectionHtml: (pool: SessionPool, id: number) => "
      "string;\n"
      "export declare const search: (pool: SessionPool, id: number, query: string, "
      "direction: number, options: { matchCase?: boolean; wholeWord?: boolean; regex?: "
      "boolean; wrap?: boolean; restart?: boolean }) => number;\n"
      "export declare const find: (pool: SessionPool, id: number, query: "
      "string, direction: number) => boolean;\n"
      "export declare const scrollOffset: (pool: SessionPool, id: number) => "
      "number;\n"
      "export declare const linkAt: (pool: SessionPool, id: number, x: number, "
      "y: number) => string | null;\n"
      "export declare const capabilities: () => TerminalCapabilities;\n"
      "export declare const scroll: (pool: SessionPool, id: number, amount: "
      "number, pages?: boolean) => void;\n");
  zxv_load("./engine");
  zxv_export("dispose", zxv_import("./client.c", "terminal_dispose"));
  zxv_export("create", zxv_import("./client.c", "terminal_create"));
  zxv_export("loadBackdrop", zxv_import("./client.c", "terminal_request_backdrop"));
  zxv_export("setBackdrop", zxv_import("./client.c", "terminal_set_backdrop"));
  zxv_export("readConfig", zxv_import("./client.c", "terminal_read_config"));
  zxv_export("writeConfig", zxv_import("./client.c", "terminal_write_config"));
  zxv_export("readSession", zxv_import("./client.c", "terminal_read_session"));
  zxv_export("writeSession", zxv_import("./client.c", "terminal_write_session"));
  zxv_export("open", zxv_import("./client.c", "terminal_open_session"));
  zxv_export("launch", zxv_import("./client.c", "terminal_launch"));
  zxv_export("hasForegroundJob", zxv_import("./client.c", "terminal_has_job"));
  zxv_export("sendSignal", zxv_import("./client.c", "terminal_send_signal"));
  zxv_export("relaunch", zxv_import("./client.c", "terminal_relaunch"));
  zxv_export("openPort", zxv_import("./client.c", "terminal_open_port"));
  zxv_export("touchPort", zxv_import("./client.c", "terminal_touch_port"));
  zxv_export("closePort", zxv_import("./client.c", "terminal_close_port"));
  zxv_export("receiveMessage", zxv_import("./client.c", "terminal_receive_message"));
  zxv_export("sendMessage", zxv_import("./client.c", "terminal_send_message"));
  zxv_export("moveSession", zxv_import("./client.c", "terminal_move_session"));
  zxv_export("startProgram", zxv_import("./client.c", "terminal_start_program"));
  zxv_export("setEncoding", zxv_import("./client.c", "terminal_set_encoding"));
  zxv_export("encodable", zxv_import("./client.c", "terminal_encodable"));
  zxv_export("reset", zxv_import("./client.c", "terminal_reset"));
  zxv_export("measure", zxv_import("./client.c", "terminal_measure_font"));
  zxv_export("close", zxv_import("./client.c", "terminal_close_session"));
  zxv_export("poll", zxv_import("./client.c", "terminal_poll"));
  zxv_export("focus", zxv_import("./client.c", "terminal_focus"));
  zxv_export("directory", zxv_import("./client.c", "terminal_directory"));
  zxv_export("profile", zxv_import("./client.c", "terminal_profile"));
  zxv_export("frame", zxv_import("./client.c", "terminal_frame"));
  zxv_export("image", zxv_import("./client.c", "terminal_image"));
  zxv_export("key", zxv_import("./client.c", "terminal_key"));
  zxv_export("paste", zxv_import("./client.c", "terminal_paste"));
  zxv_export("pointer", zxv_import("./client.c", "terminal_pointer"));
  zxv_export("parseColor", zxv_import("./client.c", "terminal_parse_color"));
  zxv_export("selection", zxv_import("./client.c", "terminal_selection_text"));
  zxv_export("selectionHtml", zxv_import("./client.c", "terminal_selection_html"));
  zxv_export("search", zxv_import("./client.c", "terminal_search"));
  zxv_export("find", zxv_import("./client.c", "terminal_find_text"));
  zxv_export("scrollOffset", zxv_import("./client.c", "terminal_scroll_offset"));
  zxv_export("linkAt", zxv_import("./client.c", "terminal_link_at_point"));
  zxv_export("capabilities", zxv_import("./client.c", "terminal_capabilities"));
  zxv_export("scroll", zxv_import("./client.c", "terminal_scroll_session"));
}
