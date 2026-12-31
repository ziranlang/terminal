#include "../width16.h"
#include <assert.h>
#include <stddef.h>

static int columns(const unsigned *s, size_t n) {
  unsigned state = 0;
  int width = 0;
  while (n) {
    width += zx_terminal_prepend16(s[--n], &state);
    assert(state < ZX_W16_STATES);
  }
  return width;
}

int main(void) {
  assert(zx_terminal_scalar16(0) == -1);
  assert(zx_terminal_scalar16(0x9f) == -1);
  assert(zx_terminal_scalar16(0x301) == 0);
  assert(zx_terminal_scalar16(0x17d8) == 3);
  assert(zx_terminal_scalar16(0x1f1f5) == 1);
  assert(zx_terminal_scalar16(0x110000) == 1);
  assert(columns(NULL, 0) == 0);
  assert(columns((unsigned[]){0, 13, 10}, 3) == 2);
  assert(columns((unsigned[]){0x644, 0x64e, 0x627}, 3) == 1);
  assert(columns((unsigned[]){0x17d2, 0x1780}, 2) == 0);
  assert(columns((unsigned[]){0x1f469, 0x1f3fd, 0x200d, 0x1f680}, 4) == 2);
  assert(columns((unsigned[]){'#', 0xfe0f, 0x20e3}, 3) == 2);
  return 0;
}
