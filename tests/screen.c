/* Draws random pictures, sends each frame to libvterm and compares the two screens. */
#include "../screen.h"
#include <assert.h>
#include <vterm.h>

static unsigned seed = 1;

static int pick(int n) {
  seed = seed * 1103515245u + 12345u;
  return (int)((seed >> 16) % (unsigned)n);
}

static int put(ZxScreen *s, int x, int y, const char *text, ZxScreenStyle style) {
  return zx_screen_put(s, x, y, 0, s->columns, (const unsigned char *)text,
                       strlen(text), style);
}

static int width(const char *text) {
  return zx_screen_width((const unsigned char *)text, strlen(text));
}

static const char *sent(ZxScreen *s) {
  assert(zx_screen_frame(s));
  zx_screen_send(s, "", 1);
  s->size--;
  return s->out;
}

static int same_color(VTermScreen *screen, VTermColor shown, int32_t color) {
  if (color == ZX_SCREEN_PLAIN) {
    return VTERM_COLOR_IS_DEFAULT_FG(&shown) || VTERM_COLOR_IS_DEFAULT_BG(&shown);
  }
  if (!(color & ZX_SCREEN_RGB)) {
    return VTERM_COLOR_IS_INDEXED(&shown) && shown.indexed.idx == color;
  }
  vterm_screen_convert_color_to_rgb(screen, &shown);
  return shown.rgb.red == (color >> 16 & 255) &&
         shown.rgb.green == (color >> 8 & 255) && shown.rgb.blue == (color & 255);
}

static void compare(const ZxScreen *s, VTerm *vt, VTermScreen *screen) {
  for (int y = 0; y < s->rows; y++) {
    for (int x = 0; x < s->columns; x++) {
      const ZxScreenCell *cell = s->cells + y * s->columns + x;
      VTermScreenCell shown;
      assert(vterm_screen_get_cell(screen, (VTermPos){y, x}, &shown));
      if (!cell->width) {
        assert(shown.chars[0] == (uint32_t)-1);
        continue;
      }
      size_t at = 0;
      for (int i = 0; at < cell->size; i++) {
        unsigned code;
        assert(zx_text_utf8_next(cell->text, cell->size, &at, &code) == ZX_TEXT_OK);
        assert(shown.chars[i] == code || (!shown.chars[i] && code == ' '));
      }
      assert(shown.width == cell->width);
      assert(same_color(screen, shown.fg, cell->style.color));
      assert(same_color(screen, shown.bg, cell->style.background));
      assert(shown.attrs.bold == (cell->style.marks & ZX_SCREEN_BOLD) / ZX_SCREEN_BOLD);
      assert(shown.attrs.reverse ==
             (cell->style.marks & ZX_SCREEN_REVERSE) / ZX_SCREEN_REVERSE);
    }
  }
  if (s->cursor_x >= 0 && s->cursor_x < s->columns && s->cursor_y >= 0 &&
      s->cursor_y < s->rows) {
    VTermPos at;
    vterm_state_get_cursorpos(vterm_obtain_state(vt), &at);
    assert(at.row == s->cursor_y && at.col == s->cursor_x);
  }
}

static void draw(ZxScreen *s) {
  static const char *const words[] = {"hello",    "中文字", "é",        "e\xcc\x81x",
                                      "a",        " ",      "ab\tcd\n", "日",
                                      "\033[2Jx", "──",     "żółć"};
  ZxScreenStyle style = {pick(3)   ? ZX_SCREEN_PLAIN
                         : pick(2) ? pick(256)
                                   : ZX_SCREEN_RGB | pick(32768) << 8 | pick(256),
                         pick(3) ? ZX_SCREEN_PLAIN : pick(16),
                         pick(3) ? 0u : (unsigned)pick(64)};
  const char *word = words[pick(11)];
  int x = pick(s->columns + 8) - 4, y = pick(s->rows + 2) - 1;
  switch (pick(9)) {
  case 0:
    zx_screen_clear(s);
    break;
  case 1:
    zx_screen_fill(s, x, y, pick(20), pick(6), (const unsigned char *)word,
                   strlen(word), style);
    break;
  case 2:
    zx_screen_box(s, x, y, pick(20), pick(8), pick(4), style);
    break;
  default:
    put(s, x, y, word, style);
  }
  s->cursor_x = pick(s->columns + 2) - 1;
  s->cursor_y = pick(s->rows + 2) - 1;
}

int main(int argc, char **argv) {
  int rounds = argc > 1 ? atoi(argv[1]) : 300;
  ZxScreen s = {.colors = 3, .cursor_x = -1, .cursor_y = -1};
  assert(!zx_screen_resize(&s, 0, 5) && !zx_screen_resize(&s, 5, 5000));
  assert(zx_screen_resize(&s, 10, 2));

  /* The first frame clears, the next sends the changed cells alone, then nothing. */
  assert(put(&s, 0, 0, "abc", zx_screen_plain) == 3);
  assert(
      !strcmp(sent(&s), "\033[?2026h\033[?25l\033[0m\033[2J\033[1;1Habc\033[?2026l"));
  put(&s, 1, 0, "X", (ZxScreenStyle){1, ZX_SCREEN_PLAIN, ZX_SCREEN_BOLD});
  assert(!strcmp(sent(&s),
                 "\033[?2026h\033[?25l\033[1;2H\033[0;1;31mX\033[0m\033[?2026l"));
  assert(!*sent(&s));
  s.cursor_x = s.cursor_y = 1;
  assert(!strcmp(sent(&s), "\033[?2026h\033[?25l\033[2;2H\033[?25h\033[?2026l"));
  /* A whole row that became empty is cleared at once. */
  put(&s, 0, 0, "0123456789", zx_screen_plain);
  sent(&s);
  zx_screen_clear(&s);
  s.cursor_x = -1;
  assert(!strcmp(sent(&s), "\033[?2026h\033[?25l\033[1;1H\033[K\033[?2026l"));

  assert(width("中文") == 4 && width("e\xcc\x81") == 1 && !width("") &&
         !width("\033\x07"));
  /* Half a wide character is a blank, on both edges and when it is overwritten. */
  assert(put(&s, 9, 0, "中", zx_screen_plain) == 10 && s.cells[9].text[0] == ' ');
  put(&s, 0, 0, "中", zx_screen_plain);
  put(&s, 1, 0, "b", zx_screen_plain);
  assert(s.cells[0].text[0] == ' ' && s.cells[0].width == 1 &&
         s.cells[1].text[0] == 'b');
  /* Escape characters never arrive. */
  put(&s, 0, 1, "\033[31mq\x7f\xc2\x9b", zx_screen_plain);
  assert(!strchr(strstr(sent(&s), "[31mq") - 1, '\x7f') && s.cells[10].text[0] == '[');
  /* More marks than a cell holds. */
  char many[101] = "e";
  for (int i = 0; i < 49; i++) {
    memcpy(many + 1 + 2 * i, "\xcc\x81", 3);
  }
  assert(put(&s, 0, 0, many, zx_screen_plain) == 1 && s.cells[0].size == 19);

  /* Fewer colors. */
  s.colors = 2;
  assert(zx_screen_nearest(0xff0000, 2) == 196 &&
         zx_screen_nearest(0x808080, 2) == 244);
  assert(zx_screen_nearest(0xff0000, 1) == 9 && !zx_screen_nearest(0, 1));
  put(&s, 0, 0, "r", (ZxScreenStyle){ZX_SCREEN_RGB | 0xff0000, 12, 0});
  assert(strstr(sent(&s), "\033[0;38;5;196;104mr"));
  s.colors = 0;
  put(&s, 0, 0, "s", (ZxScreenStyle){ZX_SCREEN_RGB | 0xff0000, 12, ZX_SCREEN_DIM});
  assert(strstr(sent(&s), "\033[0;2ms"));
  s.colors = 3;

  size_t bytes = 0;
  for (int round = 0; round < rounds; round++) {
    int columns = 1 + pick(40), rows = 1 + pick(12);
    assert(zx_screen_resize(&s, columns, rows));
    VTerm *vt = vterm_new(rows, columns);
    vterm_set_utf8(vt, 1);
    VTermScreen *screen = vterm_obtain_screen(vt);
    vterm_screen_reset(screen, 1);
    vterm_input_write(vt, "\033[?7l", 5);
    for (int frame = 0; frame < 40; frame++) {
      for (int i = pick(6); i >= 0; i--) {
        draw(&s);
      }
      assert(zx_screen_frame(&s));
      vterm_input_write(vt, s.out ? s.out : "", s.size);
      bytes += s.size;
      compare(&s, vt, screen);
    }
    vterm_free(vt);
  }
  zx_screen_free(&s);
  printf("screen: %d frames shown correctly, %zu bytes\n", rounds * 40, bytes);
}
