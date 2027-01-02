/* Example: a framed, scrolling list with a title and a separate hint row. */
#include "../screen.h"
#include "../widgets.h"
#include <assert.h>

static void line(ZxScreen *s, ZxWidgetRect r, size_t row, const char *text) {
  assert(row < r.height);
  zx_screen_put(s, r.x, r.y + (int)row, r.x, r.x + r.width,
                (const unsigned char *)text, strlen(text), zx_screen_plain);
}

int main(void) {
  ZxScreen s = {0};
  assert(zx_screen_resize(&s, 12, 7));
  ZxWidgetPanel p = zx_widget_panel((ZxWidgetRect){0, 0, 12, 7}, 2, 1, 1, 2);
  zx_screen_box(&s, 0, 0, p.frame.width, p.frame.height, 1, zx_screen_plain);
  line(&s, p.title, 0, "Files");
  const char *rows[] = {"one", "two", "three"};
  ZxWidgetWindow w = zx_widget_window(p.body, 3, SIZE_MAX);
  assert(w.first == 1 && w.maximum == 1 && w.count == 2);
  for (size_t i = 0; i < w.count; ++i) line(&s, p.body, i, rows[w.first + i]);
  line(&s, p.footer, 0, "q quit");
  assert(s.cells[14].text[0] == 'F' && s.cells[38].text[0] == 't');
  assert(s.cells[39].text[0] == 'w' && s.cells[51].text[0] == 'h');
  assert(s.cells[74].text[0] == 'q');
  zx_screen_free(&s);
  size_t labels[] = {2, SIZE_MAX, 0, 3};
  assert(zx_widget_pack(8, 3, labels, 4) == 9);
  assert(zx_widget_pack(7, 3, labels, 4) == 1);
  assert(zx_widget_pack(SIZE_MAX, SIZE_MAX, labels, 4) == 1);
  for (unsigned h = 0; h <= UINT16_MAX; ++h) {
    p = zx_widget_panel((ZxWidgetRect){0, 0, 30, h}, 2, 1, 1, 2);
    assert(p.frame.height + p.footer.height == h);
    w = zx_widget_window(p.body, SIZE_MAX, SIZE_MAX);
    assert(w.first == w.maximum && w.count == p.body.height);
    assert(!w.count || w.first + w.count == SIZE_MAX);
  }
}
