#include <ziran_value.h>
#include <stdlib.h>
#include "color-level.h"
#include "visible.h"
#include "width16.h"
#include "wrap.h"
#include "wrap-words.h"
#include "../text/encoding.h"

static int wrap_dimension(zx_value value, size_t *out) {
  if (!zxv_is_number(value)) {
    return 0;
  }
  double n = zxv_as_number(value);
  if (!(n >= 0 && n <= 4294967295.0) || (double)(size_t)n != n) {
    return 0;
  }
  *out = (size_t)n;
  return 1;
}

static zx_value wrap_ends(zx_value metrics, zx_value first, zx_value rest,
                          zx_value optimal) {
  size_t initial, subsequent;
  if (!zxv_is_array(metrics) || !wrap_dimension(first, &initial) ||
      !wrap_dimension(rest, &subsequent)) {
    return zxv_null();
  }
  double length = zxv_length(metrics);
  if (length > SIZE_MAX / sizeof(ZxWrapFragment) || (size_t)length % 3) {
    return zxv_null();
  }
  size_t count = (size_t)length / 3;
  size_t capacity = count ? count : 1;
  ZxWrapFragment *words = malloc(capacity * sizeof(ZxWrapFragment));
  size_t *ends = malloc(capacity * sizeof(size_t));
  if (!words || !ends) {
    free(words);
    free(ends);
    return zxv_null();
  }
  for (size_t i = 0; i < count; i++) {
    if (!wrap_dimension(zxv_get(metrics, zxv_number(i * 3)), &words[i].cells) ||
        !wrap_dimension(zxv_get(metrics, zxv_number(i * 3 + 1)), &words[i].gap) ||
        !wrap_dimension(zxv_get(metrics, zxv_number(i * 3 + 2)), &words[i].suffix)) {
      free(words);
      free(ends);
      return zxv_null();
    }
  }
  size_t n =
      zx_terminal_wrap(words, count, initial, subsequent, zxv_truth(optimal), ends);
  free(words);
  zx_value out = n ? zxv_array() : zxv_null();
  for (size_t i = 0; i < n; i++) {
    zxv_set(out, zxv_number(i), zxv_number(ends[i]));
  }
  free(ends);
  return out;
}

static zx_value columns16(zx_value text) {
  if (!zxv_is_string(text)) {
    zxv_throw(zxv_string("Expected terminal text"));
  }
  unsigned state = 0;
  double width = 0;
  for (double i = zxv_length(text); i > 0;) {
    unsigned code = (unsigned)zxv_char_code(text, --i);
    if (code >= 0xdc00 && code <= 0xdfff && i > 0) {
      unsigned high = (unsigned)zxv_char_code(text, i - 1);
      if (high >= 0xd800 && high <= 0xdbff) {
        code = zx_text_join_pair(high, code);
        i--;
      }
    }
    width += zx_terminal_prepend16(code, &state);
  }
  return zxv_number(width);
}

static unsigned char *terminal_bytes(zx_value text, size_t *size) {
  if (!zxv_is_string(text)) {
    zxv_throw(zxv_string("Expected terminal text"));
  }
  double length = zxv_length(text);
  if (length > (SIZE_MAX - 1) / 3) {
    zxv_throw(zxv_string("Terminal text too large"));
  }
  unsigned char *bytes = malloc((size_t)length * 3 + 1);
  if (!bytes) {
    zxv_throw(zxv_string("Terminal text allocation failed"));
  }
  size_t used = 0;
  for (double at = 0; at < length;) {
    unsigned code = zx_text_scalar(text, &at, length);
    if (code >= 0xd800 && code <= 0xdfff) {
      code = 0xfffd;
    }
    used += zx_text_utf8_sequence(code, bytes + used);
  }
  *size = used;
  return bytes;
}

static zx_value wrap_words(zx_value text, zx_value ascii) {
  size_t used;
  unsigned char *bytes = terminal_bytes(text, &used);
  ZxWrapCursor it = {0};
  ZxWrapWord word;
  zx_value out = zxv_array();
  double i = 0;
  while (zx_terminal_wrap_word(bytes, used, zxv_truth(ascii), &it, &word)) {
    zxv_set(out, zxv_number(i++), zxv_number(word.cells));
    zxv_set(out, zxv_number(i++), zxv_number(it.end - word.end));
    zxv_set(out, zxv_number(i++), zxv_number(0));
  }
  free(bytes);
  return out;
}

static zx_value visible_text(zx_value text) {
  size_t used;
  unsigned char *bytes = terminal_bytes(text, &used);
  size_t count = zx_terminal_visible(bytes, used);
  zx_value result = zxv_string_from_utf8((const char *)bytes, count);
  free(bytes);
  return result;
}

typedef struct {
  zx_value values;
  char *last;
} ColorEnvironment;

static const char *color_lookup(void *context, const char *name) {
  ColorEnvironment *env = context;
  free(env->last);
  zx_value value = zxv_get(env->values, zxv_string(name));
  env->last = zxv_is_string(value) ? zxv_utf8(value) : NULL;
  return env->last;
}

static zx_value color_level(zx_value values, zx_value tty, zx_value windows) {
  ColorEnvironment env = {values, NULL};
  int level =
      zx_terminal_color_level(zxv_truth(tty), zxv_truth(windows), color_lookup, &env);
  free(env.last);
  return zxv_number(level);
}

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const wrapWords: (text: string, ascii: boolean) => number[];\n"
      "export declare const wrapEnds: (metrics: number[], first: number, rest: number, "
      "optimal: boolean) => number[] | null;\n"
      "export declare const columns16: (text: string) => number;\n"
      "export declare const visibleText: (text: string) => string;\n"
      "export declare const colorLevel: (env: Record<string, string>, tty: boolean, "
      "windows: boolean) => number;\n"
      "export interface Cell { chars: number[]; width: number; foreground: "
      "number; background: number; attributes: number; hyperlink: string | "
      "null; selected: boolean; defaultBackground: boolean; }\n"
      "export interface ScreenState { rows: number; columns: number; title: "
      "string; alternate: boolean; history: number; offset: number; failed: "
      "boolean; cursor: { row: number; column: number; visible: boolean; blink: "
      "boolean; shape: number; }; dirtyRows: number[]; }\n"
      "export interface Snapshot extends ScreenState { lines: Cell[][]; }\n"
      "export interface Changes extends ScreenState { lines: (Cell[] | null)[]; "
      "}\n"
      "export interface PaintOptions { width: number; height: number; "
      "cellWidth: number; cellHeight: number; cursor: number; "
      "selectionForeground: number; selectionBackground: number; cursorShape: "
      "number; allowBold: boolean; monospace: boolean; blink: boolean; full?: "
      "boolean; scrollbar?: boolean; boldColor?: number; boldIsBright?: boolean; "
      "cursorForeground?: number; textVisible?: boolean; fontWidth?: number; "
      "fontHeight?: number; fontAscent?: number; fontTop?: number; }\n"
      "export declare const textRules: (id: number, wordCharacters: string, rewrap: "
      "boolean, hyperlinks?: boolean, detectUrls?: boolean) => boolean;\n"
      "export type PaintCommand = (number | boolean | string)[];\n"
      "export declare const create: (rows: number, columns: number, history: "
      "number) => number;\n"
      "export declare const close: (id: number) => void;\n"
      "export declare const feed: (id: number, bytes: number[]) => boolean;\n"
      "export declare const resize: (id: number, rows: number, columns: number) "
      "=> boolean;\n"
      "export declare const snapshot: (id: number) => Snapshot | null;\n"
      "export declare const changes: (id: number) => Changes | null;\n"
      "export declare const paint: (id: number, options: PaintOptions) => "
      "PaintCommand[] | null;\n"
      "export declare const takeClipboard: (id: number) => string | null;\n"
      "export declare const replyClipboard: (id: number, bytes: number[]) => "
      "boolean;\n"
      "export declare const utf8: (text: string) => number[];\n"
      "export declare const output: (id: number) => number[] | null;\n"
      "export declare const key: (id: number, name: string, modifiers: number) "
      "=> boolean;\n"
      "export declare const paste: (id: number, bytes: number[]) => boolean;\n"
      "export declare const setEncoding: (id: number, name: string) => boolean;\n"
      "export declare const save: (id: number) => string | null;\n"
      "export declare const load: (state: string) => number;\n"
      "export declare const scroll: (id: number, rows: number) => boolean;\n"
      "export declare const history: (id: number, limit: number) => boolean;\n"
      "export declare const select: (id: number, row: number, column: number, "
      "mode: number) => boolean;\n"
      "export declare const selection: (id: number) => string;\n"
      "export declare const selectionHtml: (id: number) => string;\n"
      "export declare const search: (id: number, query: string, direction: number, "
      "options: { matchCase?: boolean; wholeWord?: boolean; regex?: boolean; wrap?: "
      "boolean; restart?: boolean }) => number;\n"
      "export declare const find: (id: number, query: string, direction: "
      "number) => boolean;\n"
      "export declare const mouse: (id: number, row: number, column: number, "
      "mode: number, button: number, modifiers: number) => boolean;\n"
      "export declare const colors: (id: number, foreground: number, "
      "background: number, ambiguous: boolean) => boolean;\n"
      "export declare const linkAt: (id: number, row: number, column: number) "
      "=> string | null;\n"
      "export declare const info: (id: number) => { title: string; rows: "
      "number; columns: number; offset: number; failed: boolean; pending: "
      "number; clipboardRequested: boolean; dirty: boolean; } | null;\n"
      "export declare const redraw: (id: number) => void;\n");
  zxv_load("./vendor/libvterm/src/vterm.c");
  zxv_load("./vendor/libvterm/src/parser.c");
  zxv_load("./vendor/libvterm/src/unicode.c");
  zxv_load("./vendor/libvterm/src/encoding.c");
  zxv_load("./vendor/libvterm/src/pen.c");
  zxv_load("./vendor/libvterm/src/keyboard.c");
  zxv_load("./vendor/libvterm/src/mouse.c");
  zxv_load("./vt_state.c");
  zxv_load("./vt_screen.c");
  zxv_export("wrapWords", zxv_callback(wrap_words));
  zxv_export("wrapEnds", zxv_callback(wrap_ends));
  zxv_export("columns16", zxv_callback(columns16));
  zxv_export("visibleText", zxv_callback(visible_text));
  zxv_export("colorLevel", zxv_callback(color_level));
  zxv_export("create", zxv_import("./vt.c", "terminal_engine_create"));
  zxv_export("close", zxv_import("./vt.c", "terminal_engine_close"));
  zxv_export("feed", zxv_import("./vt.c", "terminal_engine_feed"));
  zxv_export("resize", zxv_import("./vt.c", "terminal_engine_resize"));
  zxv_export("snapshot", zxv_import("./vt.c", "terminal_engine_snapshot"));
  zxv_export("changes", zxv_import("./vt.c", "terminal_engine_changes"));
  zxv_export("paint", zxv_import("./vt.c", "terminal_engine_paint"));
  zxv_export("takeClipboard", zxv_import("./vt.c", "terminal_engine_take_clipboard"));
  zxv_export("replyClipboard", zxv_import("./vt.c", "terminal_engine_reply_clipboard"));
  zxv_export("utf8", zxv_import("./vt.c", "terminal_utf8"));
  zxv_export("output", zxv_import("./vt.c", "terminal_engine_output"));
  zxv_export("key", zxv_import("./vt.c", "terminal_engine_key"));
  zxv_export("paste", zxv_import("./vt.c", "terminal_engine_paste"));
  zxv_export("setEncoding", zxv_import("./vt.c", "terminal_engine_encoding"));
  zxv_export("textRules", zxv_import("./vt.c", "terminal_engine_text_rules"));
  zxv_export("save", zxv_import("./vt.c", "terminal_engine_save"));
  zxv_export("load", zxv_import("./vt.c", "terminal_engine_load"));
  zxv_export("scroll", zxv_import("./vt.c", "terminal_engine_scroll"));
  zxv_export("history", zxv_import("./vt.c", "terminal_engine_history"));
  zxv_export("select", zxv_import("./vt.c", "terminal_engine_select"));
  zxv_export("selection", zxv_import("./vt.c", "terminal_engine_selection"));
  zxv_export("selectionHtml", zxv_import("./vt.c", "terminal_engine_selection_html"));
  zxv_export("search", zxv_import("./vt.c", "terminal_engine_search"));
  zxv_export("find", zxv_import("./vt.c", "terminal_engine_find"));
  zxv_export("mouse", zxv_import("./vt.c", "terminal_engine_mouse"));
  zxv_export("colors", zxv_import("./vt.c", "terminal_engine_colors"));
  zxv_export("linkAt", zxv_import("./vt.c", "terminal_engine_link"));
  zxv_export("info", zxv_import("./vt.c", "terminal_engine_info"));
  zxv_export("redraw", zxv_import("./vt.c", "terminal_engine_redraw"));
}
