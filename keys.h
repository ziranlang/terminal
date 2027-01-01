#ifndef ZIRAN_TERMINAL_KEYS_H
#define ZIRAN_TERMINAL_KEYS_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifndef ZIRAN_TEXT_H
#include "../text/ziran_text.h"
#endif

/* Reads what a terminal sends to a program: keys, pasted text, the mouse and focus. */

enum {
  ZX_KEY_NONE, /* Something that is no input, such as an answer to a question. */
  ZX_KEY_TEXT, /* A character, in `code`. */
  ZX_KEY_NAMED,
  ZX_KEY_PASTE, /* The bytes from `start` to `end`. */
  ZX_KEY_MOUSE,
  ZX_KEY_FOCUS,
  ZX_KEY_BLUR
};

enum { ZX_KEY_SHIFT = 1, ZX_KEY_ALT = 2, ZX_KEY_CTRL = 4, ZX_KEY_META = 8 };

typedef struct {
  int kind;
  unsigned code, modifiers;
  const char *name; /* The key, or what the mouse did. */
  size_t start, end;
  int x, y, button;
} ZxKey;

static inline size_t zx_key_named(ZxKey *key, const char *name, unsigned modifiers,
                                  size_t used) {
  key->kind = name ? ZX_KEY_NAMED : ZX_KEY_NONE;
  key->name = name;
  key->modifiers = modifiers;
  return used;
}

static inline const char *zx_key_final(unsigned char final) {
  switch (final) {
  case 'A':
    return "up";
  case 'B':
    return "down";
  case 'C':
    return "right";
  case 'D':
    return "left";
  case 'E':
    return "begin";
  case 'F':
    return "end";
  case 'H':
    return "home";
  case 'M':
    return "enter";
  case 'P':
    return "f1";
  case 'Q':
    return "f2";
  case 'R':
    return "f3";
  case 'S':
    return "f4";
  default:
    return NULL;
  }
}

static inline const char *zx_key_numbered(unsigned number) {
  static const char *const names[] = {
      NULL, "home", "insert", "delete", "end", "pageup", "pagedown", "home", "end",
      NULL, NULL,   "f1",     "f2",     "f3",  "f4",     "f5",       NULL,   "f6",
      "f7", "f8",   "f9",     "f10",    NULL,  "f11",    "f12"};
  return number < sizeof names / sizeof *names ? names[number] : NULL;
}

/* A character of its own, or one of the keys that have a control code. */
static inline void zx_key_code(ZxKey *key, unsigned code, unsigned modifiers) {
  const char *name = code == 9     ? "tab"
                     : code == 13  ? "enter"
                     : code == 27  ? "escape"
                     : code == 127 ? "backspace"
                                   : NULL;
  key->kind = name ? ZX_KEY_NAMED : ZX_KEY_TEXT;
  key->name = name;
  key->modifiers = modifiers;
  key->code = code;
  if (code == 8) {
    zx_key_named(key, "backspace", modifiers | ZX_KEY_CTRL, 0);
  } else if (!name && code < 32) {
    key->code = code ? code < 27 ? code + 96 : code + 64 : ' ';
    key->modifiers |= ZX_KEY_CTRL;
  }
}

/* The end of pasted text, or SIZE. */
static inline size_t zx_key_paste_end(const unsigned char *s, size_t size, size_t at) {
  static const char end[] = "\033[201~";
  while (at < size) {
    const unsigned char *found = memchr(s + at, 27, size - at);
    if (!found) {
      return size;
    }
    at = (size_t)(found - s);
    if (size - at >= 6 && !memcmp(found, end, 6)) {
      return at;
    }
    at++;
  }
  return size;
}

static inline void zx_key_mouse(ZxKey *key, const unsigned *numbers, int release) {
  static const char *const wheel[] = {"up", "down", "left", "right"};
  unsigned code = numbers[0];
  key->kind = ZX_KEY_MOUSE;
  key->modifiers = (code >> 2 & 1) * ZX_KEY_SHIFT | (code >> 3 & 1) * ZX_KEY_ALT |
                   (code >> 4 & 1) * ZX_KEY_CTRL;
  key->x = numbers[1] ? (int)numbers[1] - 1 : 0;
  key->y = numbers[2] ? (int)numbers[2] - 1 : 0;
  key->button = (code & 3) == 3 ? 0 : (int)(code & 3) + 1;
  if (code & 64) {
    key->name = wheel[code & 3];
    key->button = 0;
  } else {
    key->name = release     ? "release"
                : code & 32 ? key->button ? "drag" : "move"
                            : "press";
  }
}

/* After ESC [. Zero: more bytes are needed. */
static inline size_t zx_key_sequence(const unsigned char *s, size_t size, ZxKey *key) {
  unsigned numbers[4] = {0}, count = 0, event = 0;
  int part = 0, prefix = 0;
  size_t at = 2;
  if (at < size && s[at] == '[') { /* F1 to F5 of the Linux console. */
    return at + 1 == size ? 0
                          : zx_key_named(key,
                                         s[at + 1] >= 'A' && s[at + 1] <= 'E'
                                             ? zx_key_numbered(s[at + 1] - 'A' + 11u)
                                             : NULL,
                                         0, at + 2);
  }
  for (;; at++) {
    if (at == size) {
      return 0;
    }
    unsigned char c = s[at];
    if (c >= '0' && c <= '9') {
      unsigned *number = part == 0                 ? count < 4 ? numbers + count : NULL
                         : part == 1 && count == 1 ? &event
                                                   : NULL;
      if (number && *number < 100000000) {
        *number = *number * 10 + (c - '0');
      }
    } else if (c == ';') {
      count++;
      part = 0;
    } else if (c == ':') {
      part++;
    } else if (c >= '<' && c <= '?') {
      prefix = c;
    } else if (c >= 0x40 && c <= 0x7e) {
      break;
    } else if (c < 0x20 || c > 0x2f) {
      /* Not a sequence after all: leave this byte for the next key. */
      return zx_key_named(key, NULL, 0, at);
    }
  }
  unsigned char final = s[at++];
  unsigned modifiers = count && numbers[1] ? (numbers[1] - 1) & 15 : 0;
  if (prefix == '<' && (final == 'M' || final == 'm')) {
    zx_key_mouse(key, numbers, final == 'm');
    return at;
  }
  if (prefix || event == 3) {
    return zx_key_named(key, NULL, 0, at);
  }
  if (final == '~') {
    if (numbers[0] == 200) {
      size_t end = zx_key_paste_end(s, size, at);
      if (end == size) {
        return 0;
      }
      key->kind = ZX_KEY_PASTE;
      key->start = at;
      key->end = end;
      return end + 6;
    }
    return zx_key_named(key, zx_key_numbered(numbers[0]), modifiers, at);
  }
  if (final == 'u') {
    /* The private characters there are keys without a name here. */
    if (numbers[0] >= 0xe000 && numbers[0] <= 0xf8ff) {
      return zx_key_named(key, NULL, 0, at);
    }
    zx_key_code(key, numbers[0], modifiers);
    return at;
  }
  if (final == 'I' || final == 'O') {
    key->kind = final == 'I' ? ZX_KEY_FOCUS : ZX_KEY_BLUR;
    return at;
  }
  if (final == 'Z') {
    return zx_key_named(key, "tab", modifiers | ZX_KEY_SHIFT, at);
  }
  /* ESC [ 5 ; 9 R is a cursor position, but ESC [ 1 ; 2 R is F3. */
  int answer = final == 'M' || (final == 'R' && numbers[0] != 1);
  return zx_key_named(key, answer ? NULL : zx_key_final(final), modifiers, at);
}

/* Takes the next piece of the input and returns how many bytes it has. Zero: wait for
 * more bytes. When none came for a while, call again with FINAL, which tells the escape
 * key from the start of a sequence. */
static inline size_t zx_key_next(const unsigned char *s, size_t size, int final,
                                 ZxKey *key) {
  memset(key, 0, sizeof *key);
  if (!size) {
    return 0;
  }
  if (s[0] != 27) {
    size_t at = 0;
    unsigned code;
    ZxTextStatus status = zx_text_utf8_next(s, size, &at, &code);
    if (status != ZX_TEXT_OK) {
      static const unsigned char need[] = {2, 2, 3, 4};
      size_t whole = s[0] >= 0xc2 && s[0] < 0xf5 ? need[(s[0] >> 4) - 12] : 1;
      int cut = size < whole;
      for (size_t i = 1; i < size && cut; i++) {
        cut = (s[i] & 0xc0) == 0x80;
      }
      if (cut && !final) {
        return 0;
      }
      key->kind = ZX_KEY_TEXT;
      key->code = 0xfffd;
      return 1;
    }
    if (code >= 128 && code < 160) {
      return at;
    }
    zx_key_code(key, code, 0);
    return at;
  }
  if (size == 1) {
    return final ? zx_key_named(key, "escape", 0, 1) : 0;
  }
  size_t used = 0;
  if (s[1] == 27) {
    return zx_key_named(key, "escape", 0, 1);
  }
  if (s[1] == '[') {
    used = zx_key_sequence(s, size, key);
  } else if (s[1] == 'O' && size > 2) {
    return zx_key_named(key, zx_key_final(s[2]), 0, 3);
  } else if (s[1] == ']' || s[1] == 'P' || s[1] == '_' || s[1] == '^') {
    for (size_t at = 2; at < size && !used; at++) {
      if (s[at] == 7) {
        used = at + 1;
      } else if (s[at] == 27 && at + 1 < size) {
        used = s[at + 1] == '\\' ? at + 2 : at;
      }
    }
  } else if (s[1] != 'O') {
    used = zx_key_next(s + 1, size - 1, final, key);
    key->modifiers |= ZX_KEY_ALT;
    return used ? used + 1 : 0;
  }
  /* The end of pasted text can take its time. */
  if (used || !final || (size >= 6 && !memcmp(s, "\033[200~", 6))) {
    return used;
  }
  /* No sequence followed, so the two were typed. */
  memset(key, 0, sizeof *key);
  key->kind = ZX_KEY_TEXT;
  key->code = s[1];
  key->modifiers = ZX_KEY_ALT;
  return 2;
}
#endif
