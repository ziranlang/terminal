#include "../visible.h"
#include <assert.h>
#include <string.h>

#define CHECK(input, expected)                                                         \
  do {                                                                                 \
    unsigned char data[] = input;                                                      \
    size_t count = zx_terminal_visible(data, sizeof data - 1);                         \
    assert(count == sizeof(expected) - 1);                                             \
    assert(!memcmp(data, expected, count));                                            \
  } while (0)

int main(void) {
  CHECK("", "");
  CHECK("a\0b\t\n\r\177中👩🏽‍🚀", "ab\t\n中👩🏽‍🚀");
  CHECK("\033[31mred\033[0m\033[", "red");
  CHECK("\033]8;;uri\alabel\033]8;;\033\\", "label");
  CHECK("\033Pq\tstuff\033\\\033_ignored\033\\x", "x");
  CHECK("a\033[\t0m\n\033]title\n\ab", "a\t\nb");
  CHECK("\302\23331mabc\302\235title\302\234!", "abc!");
  CHECK("x\033]cancel\030ok\033^discard\032!", "xok!");
  CHECK("a\033[12", "a");
  CHECK("\033(0a\033(B", "a");
  return 0;
}
