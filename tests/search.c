#include "../search.h"
#include <assert.h>

int main(void) {
  ZxSearchFrame f = zx_search_start(3, SIZE_MAX, 1);
  assert(f.index == 2 && f.offset == SIZE_MAX);
  assert(zx_search_step(&f, 3, 20, 8, 20, SIZE_MAX, 0, 8, 2, 1, 0, 1) == ZX_SEARCH_YIELD);
  assert(f.offset == 12 && f.index == 2);
  f.bytes = f.entries = 0;
  assert(zx_search_step(&f, 3, 20, 0, 12, SIZE_MAX, 0, 8, 2, 1, 1, 1) == ZX_SEARCH_HISTORY);
  f = zx_search_start(3, 1, 0);
  assert(zx_search_step(&f, 3, 2, 0, 2, SIZE_MAX, 0, 8, 2, 0, 0, 0) == ZX_SEARCH_MORE);
  assert(f.index == 2 && !f.offset);
  assert(zx_search_step(&f, 3, 16, 4, 16, 2, 5, 8, 2, 0, 0, 0) == ZX_SEARCH_HIT);
  assert(f.offset == 6 && f.end == 9);
  assert(zx_search_step(&f, 3, 16, 4, 16, SIZE_MAX, 0, 8, 2, 0, 0, 0) == ZX_SEARCH_DONE);
}
