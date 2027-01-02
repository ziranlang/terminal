#include "../styled-line.h"
#include <assert.h>

/* Two columns of key hints over an existing buffer. No cell is emitted for
 * padding, control bytes, clipped text or the tail of a wide glyph. */
int main(void) {
  ZxLineStyle text = {.fg = 1, .add = 1};
  ZxLineStyle line = {.bg = 2, .remove = 1};
  ZxLineSpan spans[] = {
      {(const unsigned char *)"^X\t", 3, {.fg = 3, .add = 1}},
      {(const unsigned char *)" 界é", sizeof(" 界é") - 1, {.underline = 3}},
  };
  ZxLineCell cells[9];
  assert(zx_styled_line(spans, 2, text, line, 9, ZX_LINE_CENTER, cells) == 5);
  assert(cells[0].column == 1 && cells[0].span == 0);
  assert(cells[3].column == 4 && cells[3].span == 1);
  assert(cells[4].column == 6 && cells[4].end - cells[4].start == 3);
  assert(spans[0].style.fg == 3 && spans[0].style.bg == 2);
  assert(spans[0].style.add == 1 && spans[0].style.remove == 0);
  assert(spans[1].style.fg == 1 && spans[1].style.underline == 3);
  assert(spans[1].style.add == 0 && spans[1].style.remove == 1);
  const unsigned char sample[] = "界xｶﾞ";
  ZxLineSpan s = {sample, sizeof(sample) - 1, {0}};
  assert(zx_styled_line(&s, 1, text, line, 0, ZX_LINE_LEFT, NULL) == 0);
  assert(zx_styled_line(&s, 1, text, line, 1, ZX_LINE_LEFT, cells) == 1);
  assert(cells[0].start == 3 && cells[0].end == 4);
  assert(zx_styled_line(&s, 1, text, line, 4, ZX_LINE_RIGHT, cells) == 2);
  assert(cells[0].column == 1 && cells[1].column == 3);
  return 0;
}
