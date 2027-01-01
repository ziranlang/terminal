#include "../screen.h"
#include <assert.h>

static void check(const ZxScreenPair *cells, size_t width, size_t height, const uint32_t *expected,
                  const char *mask) {
  uint32_t clear[2] = {99, 99};
  uint8_t put[16];
  assert(height <= 2 && width * height == strlen(mask) && strlen(mask) <= sizeof put);
  memset(put, 99, sizeof put);
  zx_screen_diff(cells, width, height, clear, put);
  for (size_t y = 0; y < height; ++y)
    assert(clear[y] == expected[y]);
  for (size_t i = 0; i < width * height; ++i)
    assert(put[i] == mask[i] - '0');
}

int main(void) {
  assert(sizeof(ZxScreenPair) == 6 && offsetof(ZxScreenPair, flags) == 4);
  enum { blank = ZX_CELL_BLANK | ZX_CELL_OLD_BLANK | ZX_CELL_SAME };
  const ZxScreenPair tails[] = {{1, 1, ZX_CELL_SAME},
                                {1, 1, ZX_CELL_BLANK | ZX_CELL_STYLED},
                                {1, 1, ZX_CELL_BLANK | ZX_CELL_OTHER_BACK},
                                {1, 1, ZX_CELL_BLANK},
                                {1, 1, ZX_CELL_BLANK},
                                {1, 1, blank | ZX_CELL_ALWAYS},
                                {1, 1, blank},
                                {1, 1, blank}};
  check(tails, 4, 2, (uint32_t[]){3, 4}, "01101100");
  const ZxScreenPair stale[] = {{1, 3, 0}, {1, 1, blank}, {1, 1, blank}};
  check(stale, 3, 1, (uint32_t[]){1}, "100");
  const ZxScreenPair emoji[] = {
      {3, 1, ZX_CELL_EMOJI}, {1, 1, ZX_CELL_SAME_TEXT}, {2, 1, 0}, {1, 1, 0}, {0, 1, 0}};
  check(emoji, 5, 1, (uint32_t[]){5}, "10101");
  const ZxScreenPair shrink[] = {{1, 3, ZX_CELL_OLD_VISIBLE},
                                 {1, 1, ZX_CELL_SKIP},
                                 {1, 1, ZX_CELL_SAME},
                                 {1, 1, ZX_CELL_ALWAYS | ZX_CELL_SAME}};
  check(shrink, 4, 1, (uint32_t[]){4}, "1011");
  const ZxScreenPair forced[] = {
      {2, 1, ZX_CELL_SAME},   {1, 4, ZX_CELL_FORCED | ZX_CELL_OLD_VISIBLE},
      {1, 1, ZX_CELL_SAME},   {1, 1, ZX_CELL_SKIP},
      {1, 1, ZX_CELL_SAME},   {1, 1, ZX_CELL_FORCED | ZX_CELL_SAME | ZX_CELL_ALWAYS},
      {2, 1, ZX_CELL_FORCED}, {1, 1, 0}};
  check(forced, 8, 1, (uint32_t[]){8}, "00101010");
  check(NULL, 0, 2, (uint32_t[]){0, 0}, "");
  zx_screen_diff(NULL, 3, 0, NULL, NULL);
  return 0;
}
