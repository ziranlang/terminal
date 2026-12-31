#include "../wrap.h"
#include <assert.h>

int main(void) {
  const ZxWrapFragment words[] = {
      {0, 3, 0}, {9, 0, 0}, {3, 0, 0}, {7, 1, 0}, {1, 2, 0}};
  size_t ends[5];
  assert(zx_terminal_wrap(NULL, 0, 0, 0, 1, ends) == 1 && ends[0] == 0);
  assert(zx_terminal_wrap(words, 5, 11, 6, 0, ends) == 5 && ends[0] == 1);
  assert(zx_terminal_wrap(words, 5, 11, 6, 1, ends) == 4 && ends[0] == 2);
  assert(zx_terminal_wrap(words, SIZE_MAX, 0, 0, 1, ends) == 0);
  ZxWrapFragment many[512];
  size_t breaks[512];
  for (size_t i = 0; i < 512; i++) {
    many[i].cells = i % 8;
    many[i].gap = i % 3;
    many[i].suffix = i % 2;
    size_t count = zx_terminal_wrap(many, i + 1, i % 17, i % 41, 1, breaks);
    assert(count && breaks[count - 1] == i + 1);
    for (size_t j = 1; j < count; j++) {
      assert(breaks[j - 1] < breaks[j]);
    }
  }
  return 0;
}
