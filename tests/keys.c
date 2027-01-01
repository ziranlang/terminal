/* What terminals send for keys, and random input cut into random pieces. */
#include "../keys.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static ZxKey one(const char *text, int final) {
  ZxKey key;
  size_t size = strlen(text);
  assert(zx_key_next((const unsigned char *)text, size, final, &key) == size);
  return key;
}

static void named(const char *text, const char *name, unsigned modifiers) {
  ZxKey key = one(text, 0);
  assert(key.kind == ZX_KEY_NAMED && !strcmp(key.name, name) &&
         key.modifiers == modifiers);
}

static void typed(const char *text, unsigned code, unsigned modifiers) {
  ZxKey key = one(text, 0);
  assert(key.kind == ZX_KEY_TEXT && key.code == code && key.modifiers == modifiers);
}

static void mouse(const char *text, const char *name, int x, int y, int button,
                  unsigned modifiers) {
  ZxKey key = one(text, 0);
  assert(key.kind == ZX_KEY_MOUSE && !strcmp(key.name, name) && key.x == x &&
         key.y == y);
  assert(key.button == button && key.modifiers == modifiers);
}

static void waits(const char *text) {
  ZxKey key;
  assert(!zx_key_next((const unsigned char *)text, strlen(text), 0, &key));
}

static unsigned seed = 7;

static unsigned pick(unsigned n) {
  seed = seed * 1103515245u + 12345u;
  return (seed >> 16) % n;
}

/* The events of S, given in pieces, as text. */
static size_t record(const unsigned char *s, size_t size, int whole, char *out) {
  unsigned char held[512];
  size_t used = 0, at = 0, length = 0;
  while (at < size) {
    size_t piece = whole ? size : 1 + pick(5);
    piece = piece > size - at ? size - at : piece;
    unsigned char *bytes =
        malloc(used + piece); /* Exact, so that a sanitizer sees more. */
    memcpy(bytes, held, used);
    memcpy(bytes + used, s + at, piece);
    used += piece;
    at += piece;
    size_t start = 0, taken;
    ZxKey key;
    while ((taken = zx_key_next(bytes + start, used - start, 0, &key))) {
      assert(taken <= used - start);
      if (key.kind) {
        length += (size_t)sprintf(out + length, "%d %u %u %s %d %d %d %zu|", key.kind,
                                  key.code, key.modifiers, key.name ? key.name : "-",
                                  key.x, key.y, key.button, key.end - key.start);
      }
      start += taken;
    }
    used -= start;
    memcpy(held, bytes + start, used);
    free(bytes);
  }
  ZxKey key;
  for (size_t start = 0, taken; start < used; start += taken) {
    taken = zx_key_next(held + start, used - start, 1, &key);
    if (!taken) { /* Only pasted text waits longer. */
      assert(!memcmp(held + start, "\033[200~", 6));
      break;
    }
  }
  return length;
}

int main(int argc, char **argv) {
  typed("a", 'a', 0);
  typed("é", 0xe9, 0);
  typed("😀", 0x1f600, 0);
  typed("\x01", 'a', ZX_KEY_CTRL);
  typed("\x1f", '_', ZX_KEY_CTRL);
  typed("\033x", 'x', ZX_KEY_ALT);
  typed("\033\x03", 'c', ZX_KEY_ALT | ZX_KEY_CTRL);
  typed("\033[97;5u", 'a', ZX_KEY_CTRL);
  named("\r", "enter", 0);
  named("\t", "tab", 0);
  named("\x7f", "backspace", 0);
  named("\033\x7f", "backspace", ZX_KEY_ALT);
  named("\x08", "backspace", ZX_KEY_CTRL);
  named("\033[13;2u", "enter", ZX_KEY_SHIFT);
  named("\033[A", "up", 0);
  named("\033OB", "down", 0);
  named("\033[1;5C", "right", ZX_KEY_CTRL);
  named("\033[1;4D", "left", ZX_KEY_SHIFT | ZX_KEY_ALT);
  named("\033[Z", "tab", ZX_KEY_SHIFT);
  named("\033OP", "f1", 0);
  named("\033[1;2R", "f3", ZX_KEY_SHIFT);
  named("\033[15~", "f5", 0);
  named("\033[[B", "f2", 0);
  named("\033[24;5~", "f12", ZX_KEY_CTRL);
  named("\033[3~", "delete", 0);
  named("\033[5;3~", "pageup", ZX_KEY_ALT);
  mouse("\033[<0;5;7M", "press", 4, 6, 1, 0);
  mouse("\033[<2;1;1m", "release", 0, 0, 3, 0);
  mouse("\033[<32;5;7M", "drag", 4, 6, 1, 0);
  mouse("\033[<35;5;7M", "move", 4, 6, 0, 0);
  mouse("\033[<81;5;7M", "down", 4, 6, 0, ZX_KEY_CTRL);
  ZxKey key = one("\033[200~a\033[31mb\n\033[201~", 0);
  assert(key.kind == ZX_KEY_PASTE && key.start == 6 && key.end == 14);
  assert(one("\033[I", 0).kind == ZX_KEY_FOCUS && one("\033[O", 0).kind == ZX_KEY_BLUR);
  /* Answers and released keys are no input. */
  const char *none[] = {"\033[?62;4c",
                        "\033[12;40R",
                        "\033]11;rgb:0/0/0\033\\",
                        "\033]11;rgb:0/0/0\x07",
                        "\033P1$r0m\033\\",
                        "\033[97;1:3u",
                        "\033[?1u",
                        "\033[99~"};
  for (size_t i = 0; i < sizeof none / sizeof *none; i++) {
    assert(one(none[i], 0).kind == ZX_KEY_NONE);
  }
  const char *parts[] = {"\033",     "\033[",   "\033[1;",
                         "\033O",    "\033]11", "\033[200~abc\033[201",
                         "\xe4\xb8", "\xf0",    "\033\xc3"};
  for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
    waits(parts[i]);
  }
  assert(!strcmp(one("\033", 1).name, "escape"));
  key = one("\033[", 1);
  assert(key.kind == ZX_KEY_TEXT && key.code == '[' && key.modifiers == ZX_KEY_ALT);
  assert(one("\xff", 0).code == 0xfffd);

  static const char *const pieces[] = {
      "\033", "[", "O", "200~", "201~", "1;5",  "A",    "<0;3;4",
      "M",    "u", "a", "é",    "中",   "\x07", "]",    "\\",
      "~",    ";", "P", ":3",   "\xff", "\xc3", "\x01", "99999999999"};
  int rounds = argc > 1 ? atoi(argv[1]) : 50000;
  static char whole[65536], cut[65536];
  for (int i = 0; i < rounds; i++) {
    unsigned char text[256];
    size_t size = 0;
    for (unsigned n = 1 + pick(14); n; n--) {
      const char *piece = pieces[pick(24)];
      memcpy(text + size, piece, strlen(piece));
      size += strlen(piece);
    }
    size_t a = record(text, size, 1, whole), b = record(text, size, 0, cut);
    assert(a == b && !memcmp(whole, cut, a));
  }
  printf("keys: %d random inputs read the same in pieces\n", rounds);
}
