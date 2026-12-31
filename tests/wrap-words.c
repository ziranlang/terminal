#include "../wrap-words.h"
#include <assert.h>
#include <string.h>

static void check(const char *line, int ascii, size_t first, size_t gap, size_t cells) {
  ZxWrapCursor it = {0};
  ZxWrapWord w;
  const unsigned char *s = (const unsigned char *)line;
  size_t n = strlen(line);
  assert(zx_terminal_wrap_word(s, n, ascii, &it, &w));
  assert(!w.start && w.end == first && it.end == first + gap && w.cells == cells);
  if (it.end < n) {
    assert(zx_terminal_wrap_word(s, n, ascii, &it, &w));
    assert(w.start == first + gap && it.end == n);
  }
  assert(!zx_terminal_wrap_word(s, n, ascii, &it, &w));
}

int main(void) {
  check("漢字", 0, 3, 0, 2);
  check("漢字  A", 1, 6, 2, 4);
  check("   a", 1, 0, 3, 0);
  check("a b-", 0, 4, 0, 4);
  check("a \033[31m猫", 0, 1, 1, 1);
  check("a \033[", 0, 4, 0, 2);
  check("\033]8;;url\033\\A", 0, 11, 0, 1);
  size_t cells;
  const unsigned char s[] = "猫\033[0ma";
  assert(zx_terminal_wrap_prefix(s, sizeof(s) - 1, 0, &cells) == 7 && cells == 2);
  return 0;
}
