#include "../color-level.h"
#include <assert.h>

static const char *lookup(void *ctx, const char *name) {
  const char **pairs = ctx;
  while (*pairs) {
    if (!strcmp(name, pairs[0])) {
      return pairs[1];
    }
    pairs += 2;
  }
  return NULL;
}

#define LEVEL(tty, win, ...)                                                           \
  zx_terminal_color_level(tty, win, lookup, (const char *[]){__VA_ARGS__, NULL})

int main(void) {
  assert(LEVEL(1, 0, NULL) == ZX_COLOR_NONE);
  assert(LEVEL(1, 1, NULL) == ZX_COLOR_BASIC);
  assert(LEVEL(1, 1, "TERM", "cygwin") == ZX_COLOR_NONE);
  assert(LEVEL(1, 0, "TERM", "cygwin") == ZX_COLOR_BASIC);
  assert(LEVEL(1, 0, "CI", "woodpecker") == ZX_COLOR_BASIC);
  assert(LEVEL(1, 0, "GITHUB_ACTION", "") == ZX_COLOR_BASIC);
  assert(LEVEL(0, 0, "CI", "true") == ZX_COLOR_NONE);
  assert(LEVEL(0, 0, "IGNORE_IS_TERMINAL", "", "TERM", "xterm-256color") ==
         ZX_COLOR_256);
  assert(LEVEL(1, 0, "TERM", "dumb", "COLORTERM", "24bit") == ZX_COLOR_NONE);
  assert(LEVEL(1, 0, "TERM", "xterm-256", "COLORTERM", "truecolor") == ZX_COLOR_RGB);
  assert(LEVEL(1, 0, "TERM", "xterm-direct", "NO_COLOR", "") == ZX_COLOR_NONE);
  assert(LEVEL(0, 0, "FORCE_COLOR", "+2", "NO_COLOR", "1") == ZX_COLOR_256);
  assert(LEVEL(0, 0, "FORCE_COLOR", "false", "CLICOLOR_FORCE", "1") == ZX_COLOR_NONE);
  assert(LEVEL(1, 0, "FORCE_COLOR", "0", "TERM_PROGRAM", "iTerm.app") == ZX_COLOR_RGB);
  assert(LEVEL(0, 0, "FORCE_COLOR", "18446744073709551616") == ZX_COLOR_BASIC);
  assert(LEVEL(0, 0, "FORCE_COLOR", "9") == ZX_COLOR_RGB);
  return 0;
}
