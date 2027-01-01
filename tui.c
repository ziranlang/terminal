/* Text interfaces that run inside a terminal. This part only makes and reads text, so
 * it runs everywhere; ziran/process/console connects it to the terminal of a program.
 */
#include <ziran_value.h>
#include <math.h>
#include <stdlib.h>
#include "keys.h"
#include "screen.h"
#include "text-bytes.h"
#include "wrap-words.h"

typedef struct {
  unsigned char *bytes;
  size_t size, room;
} Input;

static ZxScreen **screens;
static Input **inputs;
static size_t screen_count, input_count;

static void fail(const char *message) {
  zxv_throw(zxv_error(zxv_string(message)));
}

static double whole(zx_value value, double usual, const char *message) {
  if (zxv_equal(value, zxv_undefined()) || zxv_equal(value, zxv_null())) {
    return usual;
  }
  double number = zxv_is_number(value) ? zxv_as_number(value) : NAN;
  if (!(number >= -1e9 && number <= 1e9 && number == floor(number))) {
    fail(message);
  }
  return number;
}

/* Far outside every screen is as good as further. */
static int place(zx_value value) {
  double number = whole(value, 0, "Positions on a screen are whole numbers");
  return (int)(number < -2 * ZX_SCREEN_MAX  ? -2 * ZX_SCREEN_MAX
               : number > 2 * ZX_SCREEN_MAX ? 2 * ZX_SCREEN_MAX
                                            : number);
}

static ZxScreen *screen_of(zx_value id) {
  double number = zxv_is_number(id) ? zxv_as_number(id) : 0;
  if (!(number >= 1 && number <= (double)screen_count && number == floor(number)) ||
      !screens[(size_t)number - 1]) {
    fail("This terminal screen is closed");
  }
  return screens[(size_t)number - 1];
}

static Input *input_of(zx_value id) {
  double number = zxv_is_number(id) ? zxv_as_number(id) : 0;
  if (!(number >= 1 && number <= (double)input_count && number == floor(number)) ||
      !inputs[(size_t)number - 1]) {
    fail("This terminal input is closed");
  }
  return inputs[(size_t)number - 1];
}

/* A free place in a table of pointers, which grows when there is none. */
static size_t free_place(void ***table, size_t *count) {
  for (size_t i = 0; i < *count; i++) {
    if (!(*table)[i]) {
      return i;
    }
  }
  void **grown = realloc(*table, (*count + 1) * sizeof *grown);
  if (!grown) {
    fail("Out of memory");
  }
  grown[*count] = NULL;
  *table = grown;
  return (*count)++;
}

static void set_size(ZxScreen *screen, zx_value columns, zx_value rows) {
  static const char message[] = "A terminal screen has 1 to 4096 columns and rows";
  double width = whole(columns, 0, message), height = whole(rows, 0, message);
  if (width < 1 || height < 1 || width > ZX_SCREEN_MAX || height > ZX_SCREEN_MAX ||
      !zx_screen_resize(screen, (int)width, (int)height)) {
    fail(message);
  }
}

static zx_value create_screen(zx_value columns, zx_value rows, zx_value colors) {
  double level = whole(colors, 3, "Colors are 0, 1, 2 or 3");
  if (level < 0 || level > 3) {
    fail("Colors are 0, 1, 2 or 3");
  }
  ZxScreen made = {.colors = (int)level, .cursor_x = -1, .cursor_y = -1};
  set_size(&made, columns, rows);
  size_t at = free_place((void ***)&screens, &screen_count);
  ZxScreen *screen = malloc(sizeof *screen);
  if (!screen) {
    zx_screen_free(&made);
    fail("Out of memory");
  }
  *screen = made;
  screens[at] = screen;
  return zxv_number((double)at + 1);
}

static zx_value close_screen(zx_value id) {
  ZxScreen *screen = screen_of(id);
  zx_screen_free(screen);
  free(screen);
  screens[(size_t)zxv_as_number(id) - 1] = NULL;
  return zxv_undefined();
}

static zx_value resize(zx_value id, zx_value columns, zx_value rows) {
  set_size(screen_of(id), columns, rows);
  return zxv_undefined();
}

static zx_value clear(zx_value id) {
  ZxScreen *screen = screen_of(id);
  zx_screen_clear(screen);
  screen->cursor_x = screen->cursor_y = -1;
  return zxv_undefined();
}

static int hex_digit(int c) {
  return c >= '0' && c <= '9'   ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                : -1;
}

static int32_t color_of(zx_value value) {
  static const char message[] = "A terminal color is 0 to 255 or \"#rrggbb\"";
  if (zxv_is_string(value)) {
    int32_t color = 0;
    if (zxv_length(value) != 7 || zxv_char_code(value, 0) != '#') {
      fail(message);
    }
    for (int i = 1; i < 7; i++) {
      int digit = hex_digit((int)zxv_char_code(value, i));
      if (digit < 0) {
        fail(message);
      }
      color = color * 16 + digit;
    }
    return ZX_SCREEN_RGB | color;
  }
  double number = whole(value, ZX_SCREEN_PLAIN, message);
  if (number < ZX_SCREEN_PLAIN || number > 255) {
    fail(message);
  }
  return (int32_t)number;
}

static ZxScreenStyle style_of(zx_value value) {
  static const char *const names[] = {"bold",      "dim",     "italic",
                                      "underline", "reverse", "strike"};
  ZxScreenStyle style = zx_screen_plain;
  if (!zxv_truth(value)) {
    return style;
  }
  style.color = color_of(zxv_get(value, zxv_string("color")));
  style.background = color_of(zxv_get(value, zxv_string("background")));
  for (unsigned i = 0; i < 6; i++) {
    style.marks |= (uint32_t)zxv_truth(zxv_get(value, zxv_string(names[i]))) << i;
  }
  return style;
}

static zx_value put(zx_value id, zx_value x, zx_value y, zx_value text, zx_value style,
                    zx_value columns) {
  ZxScreen *screen = screen_of(id);
  int left = place(x), row = place(y);
  double room = whole(columns, 4 * ZX_SCREEN_MAX, "Columns are a whole number");
  ZxScreenStyle with = style_of(style);
  size_t size;
  unsigned char *bytes = terminal_bytes(text, &size);
  double right = room < 0 ? left : left + room;
  int after = zx_screen_put(screen, left, row, left,
                            right > screen->columns ? screen->columns : (int)right,
                            bytes, size, with);
  free(bytes);
  return zxv_number(after);
}

static zx_value fill(zx_value id, zx_value x, zx_value y, zx_value columns,
                     zx_value rows, zx_value text, zx_value style) {
  ZxScreen *screen = screen_of(id);
  int left = place(x), top = place(y), width = place(columns), height = place(rows);
  ZxScreenStyle with = style_of(style);
  size_t size;
  unsigned char *bytes =
      terminal_bytes(zxv_is_string(text) ? text : zxv_string(" "), &size);
  zx_screen_fill(screen, left, top, width, height, bytes, size, with);
  free(bytes);
  return zxv_undefined();
}

static zx_value box(zx_value id, zx_value x, zx_value y, zx_value columns,
                    zx_value rows, zx_value line, zx_value style) {
  static const char *const names[] = {"single", "round", "heavy", "double"};
  ZxScreen *screen = screen_of(id);
  int kind = zxv_truth(line) ? -1 : ZX_SCREEN_SINGLE;
  for (int i = 0; i < 4 && kind < 0; i++) {
    kind = zxv_equal(line, zxv_string(names[i])) ? i : -1;
  }
  if (kind < 0) {
    fail("A box is single, round, heavy or double");
  }
  zx_screen_box(screen, place(x), place(y), place(columns), place(rows), kind,
                style_of(style));
  return zxv_undefined();
}

static zx_value cursor(zx_value id, zx_value x, zx_value y) {
  ZxScreen *screen = screen_of(id);
  screen->cursor_x = place(x);
  screen->cursor_y = place(y);
  return zxv_undefined();
}

static zx_value redraw(zx_value id) {
  screen_of(id)->known = 0;
  return zxv_undefined();
}

static zx_value frame(zx_value id) {
  ZxScreen *screen = screen_of(id);
  if (!zx_screen_frame(screen)) {
    fail("Out of memory");
  }
  return zxv_string_from_utf8(screen->out, (unsigned)screen->size);
}

/* The text on the screen, without the blanks at the end of each row. */
static zx_value contents(zx_value id) {
  ZxScreen *screen = screen_of(id);
  char *line = malloc((size_t)screen->columns * ZX_SCREEN_CLUSTER);
  if (!line) {
    fail("Out of memory");
  }
  zx_value rows = zxv_array();
  for (int y = 0; y < screen->rows; y++) {
    const ZxScreenCell *row = screen->cells + (size_t)y * (size_t)screen->columns;
    size_t size = 0, end = 0;
    for (int x = 0; x < screen->columns; x++) {
      if (row[x].width) {
        memcpy(line + size, row[x].text, row[x].size);
        size += row[x].size;
        end = row[x].size > 1 || row[x].text[0] != ' ' ? size : end;
      }
    }
    zxv_set(rows, zxv_number(y), zxv_string_from_utf8(line, (unsigned)end));
  }
  free(line);
  return rows;
}

static zx_value enter(zx_value mouse) {
  /* Another screen, no line wrap, marked pastes, focus, and then the mouse. */
  return zxv_string(
      zxv_truth(mouse)
          ? "\033[?1049h\033[?7l\033[?2004h\033[?1004h\033[?1002h\033[?1006h"
          : "\033[?1049h\033[?7l\033[?2004h\033[?1004h");
}

static zx_value leave(void) {
  return zxv_string("\033[0m\033[?1006l\033[?1002l\033[?1004l\033[?2004l\033[?7h"
                    "\033[?25h\033[?1049l");
}

static zx_value columns_of(zx_value text) {
  size_t size;
  unsigned char *bytes = terminal_bytes(text, &size);
  int width = zx_screen_width(bytes, size);
  free(bytes);
  return zxv_number(width);
}

/* The bytes that fit into LIMIT columns. */
static size_t fitting(const unsigned char *bytes, size_t size, int limit) {
  size_t at = 0;
  int width = 0;
  while (at < size) {
    size_t next = zx_screen_cluster(bytes, size, at);
    width += zx_screen_width(bytes + at, next - at);
    if (width > limit) {
      break;
    }
    at = next;
  }
  return at;
}

static int limit_of(zx_value columns) {
  double limit = whole(columns, 0, "Columns are a whole number from one");
  if (limit < 1) {
    fail("Columns are a whole number from one");
  }
  return (int)limit;
}

static zx_value cut(zx_value text, zx_value columns) {
  int limit = limit_of(columns);
  size_t size;
  unsigned char *bytes = terminal_bytes(text, &size);
  if (zx_screen_width(bytes, size) > limit) {
    size = fitting(bytes, size, limit - 1);
    memcpy(bytes + size, "…", 3); /* What was cut is at least as long. */
    size += 3;
  }
  zx_value result = zxv_string_from_utf8(bytes, (unsigned)size);
  free(bytes);
  return result;
}

static void wrap_line(zx_value rows, const unsigned char *line, size_t size,
                      int limit) {
  ZxWrapCursor words = {0};
  ZxWrapWord word;
  size_t start = 0, end = 0;
  int width = 0;
  while (zx_terminal_wrap_word(line, size, 0, &words, &word)) {
    int columns = zx_screen_width(line + word.start, word.end - word.start);
    int gap = zx_screen_width(line + end, word.start - end);
    if (end > start && width + gap + columns > limit) {
      zxv_append(rows, zxv_string_from_utf8(line + start, (unsigned)(end - start)));
      start = word.start;
      width = gap = 0;
    }
    /* A word that is longer than a row is broken. */
    while (width + gap + columns > limit && word.end > start) {
      size_t part = fitting(line + start, word.end - start, limit);
      part = part ? part : zx_screen_cluster(line, size, start) - start;
      if (start + part >= word.end) {
        break;
      }
      zxv_append(rows, zxv_string_from_utf8(line + start, (unsigned)part));
      start += part;
      width = gap = 0;
      columns = zx_screen_width(line + start, word.end - start);
    }
    width += gap + columns;
    end = word.end;
  }
  zxv_append(rows, zxv_string_from_utf8(line + start, (unsigned)(end - start)));
}

static zx_value wrap(zx_value text, zx_value columns) {
  int limit = limit_of(columns);
  size_t size;
  unsigned char *bytes = terminal_bytes(text, &size);
  zx_value rows = zxv_array();
  for (size_t at = 0; at <= size;) {
    unsigned char *found = size > at ? memchr(bytes + at, '\n', size - at) : NULL;
    size_t end = found ? (size_t)(found - bytes) : size;
    wrap_line(rows, bytes + at, end - at, limit);
    at = end + 1;
  }
  free(bytes);
  return rows;
}

static zx_value create_input(void) {
  size_t at = free_place((void ***)&inputs, &input_count);
  inputs[at] = calloc(1, sizeof **inputs);
  if (!inputs[at]) {
    fail("Out of memory");
  }
  return zxv_number((double)at + 1);
}

static zx_value close_input(zx_value id) {
  Input *input = input_of(id);
  free(input->bytes);
  free(input);
  inputs[(size_t)zxv_as_number(id) - 1] = NULL;
  return zxv_undefined();
}

static zx_value event_of(const ZxKey *key, const unsigned char *bytes) {
  static const char *const kinds[] = {"",      "key",   "key", "paste",
                                      "mouse", "focus", "blur"};
  char text[4];
  size_t size = 0;
  if (key->kind == ZX_KEY_TEXT) {
    size = zx_text_utf8_sequence(key->code, (unsigned char *)text);
  }
  zx_value written =
      key->kind == ZX_KEY_PASTE
          ? zxv_string_from_utf8(bytes + key->start, (unsigned)(key->end - key->start))
          : zxv_string_from_utf8(text, (unsigned)size);
  /* With Ctrl or Alt a character is a command and no text. */
  int command = key->modifiers & (ZX_KEY_CTRL | ZX_KEY_ALT | ZX_KEY_META);
  return zxv_record(
      "kind", zxv_string(kinds[key->kind]), "key",
      key->name                  ? zxv_string(key->name)
      : key->kind == ZX_KEY_TEXT ? written
                                 : zxv_string(""),
      "text", command && key->kind != ZX_KEY_PASTE ? zxv_string("") : written, "shift",
      zxv_boolean(key->modifiers & ZX_KEY_SHIFT), "alt",
      zxv_boolean((key->modifiers & (ZX_KEY_ALT | ZX_KEY_META)) != 0), "ctrl",
      zxv_boolean((key->modifiers & ZX_KEY_CTRL) != 0), "x", zxv_number(key->x), "y",
      zxv_number(key->y), "button", zxv_number(key->button));
}

static zx_value events(Input *input, int final) {
  zx_value out = zxv_array();
  size_t at = 0, used;
  ZxKey key;
  while ((used = zx_key_next(input->bytes + at, input->size - at, final, &key))) {
    if (key.kind != ZX_KEY_NONE) {
      zxv_append(out, event_of(&key, input->bytes + at));
    }
    at += used;
  }
  input->size -= at;
  if (at) {
    memmove(input->bytes, input->bytes + at, input->size);
  }
  return out;
}

static zx_value read(zx_value id, zx_value text) {
  Input *input = input_of(id);
  size_t size;
  unsigned char *bytes = terminal_bytes(text, &size);
  if (input->room - input->size < size) {
    size_t room = (input->size + size) * 2;
    unsigned char *grown = realloc(input->bytes, room);
    if (!grown) {
      free(bytes);
      fail("Out of memory");
    }
    input->bytes = grown;
    input->room = room;
  }
  if (size) {
    memcpy(input->bytes + input->size, bytes, size);
  }
  input->size += size;
  free(bytes);
  return events(input, 0);
}

static zx_value flush(zx_value id) {
  return events(input_of(id), 1);
}

static void zx_module_init(void) {
  zxv_type_source(
      "export interface Style { color?: number | string; background?: number | string; "
      "bold?: boolean; dim?: boolean; italic?: boolean; underline?: boolean; reverse?: "
      "boolean; strike?: boolean; }\n"
      "export interface InputEvent { kind: string; key: string; text: string; shift: "
      "boolean; alt: boolean; ctrl: boolean; x: number; y: number; button: number; }\n"
      "export declare const createScreen: (columns: number, rows: number, colors?: "
      "number) => number;\n"
      "export declare const closeScreen: (screen: number) => void;\n"
      "export declare const resize: (screen: number, columns: number, rows: number) => "
      "void;\n"
      "export declare const clear: (screen: number) => void;\n"
      "export declare const put: (screen: number, x: number, y: number, text: string, "
      "style?: Style | null, columns?: number) => number;\n"
      "export declare const fill: (screen: number, x: number, y: number, columns: "
      "number, rows: number, text?: string, style?: Style | null) => void;\n"
      "export declare const box: (screen: number, x: number, y: number, columns: "
      "number, rows: number, line?: string, style?: Style | null) => void;\n"
      "export declare const cursor: (screen: number, x: number, y: number) => void;\n"
      "export declare const redraw: (screen: number) => void;\n"
      "export declare const frame: (screen: number) => string;\n"
      "export declare const contents: (screen: number) => string[];\n"
      "export declare const enter: (mouse?: boolean) => string;\n"
      "export declare const leave: () => string;\n"
      "export declare const columnsOf: (text: string) => number;\n"
      "export declare const cut: (text: string, columns: number) => string;\n"
      "export declare const wrap: (text: string, columns: number) => string[];\n"
      "export declare const createInput: () => number;\n"
      "export declare const closeInput: (input: number) => void;\n"
      "export declare const read: (input: number, text: string) => InputEvent[];\n"
      "export declare const flush: (input: number) => InputEvent[];\n");
  zxv_export("createScreen", zxv_callback(create_screen));
  zxv_export("closeScreen", zxv_callback(close_screen));
  zxv_export("resize", zxv_callback(resize));
  zxv_export("clear", zxv_callback(clear));
  zxv_export("put", zxv_callback(put));
  zxv_export("fill", zxv_callback(fill));
  zxv_export("box", zxv_callback(box));
  zxv_export("cursor", zxv_callback(cursor));
  zxv_export("redraw", zxv_callback(redraw));
  zxv_export("frame", zxv_callback(frame));
  zxv_export("contents", zxv_callback(contents));
  zxv_export("enter", zxv_callback(enter));
  zxv_export("leave", zxv_callback(leave));
  zxv_export("columnsOf", zxv_callback(columns_of));
  zxv_export("cut", zxv_callback(cut));
  zxv_export("wrap", zxv_callback(wrap));
  zxv_export("createInput", zxv_callback(create_input));
  zxv_export("closeInput", zxv_callback(close_input));
  zxv_export("read", zxv_callback(read));
  zxv_export("flush", zxv_callback(flush));
}
