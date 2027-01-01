#include "../screen.h"
#include <assert.h>

#define RESET "\033[39m\033[49m\033[0m"
#define CLOSE "\033]8;;\a"

static void expect(ZxScreen *s, const char *bytes) {
  assert(!s->failed && s->size == strlen(bytes));
  assert(!memcmp(s->out, bytes, s->size));
  s->size = 0;
}

int main(void) {
  ZxScreen s = {0};
  s.colors = 3;
  zx_screen_output(&s, NULL, 0);
  expect(&s, RESET);
  zx_screen_modifiers(&s, 0, 255);
  zx_screen_modifiers(&s, 255, 255);
  zx_screen_modifiers(&s, 255, 0);
  expect(&s, "\033[7m\033[1m\033[3m\033[4m\033[2m\033[9m\033[5m\033[6m"
             "\033[27m\033[22m\033[23m\033[24m\033[29m\033[25m");
  zx_screen_modifiers(&s, ZX_SCREEN_BOLD | ZX_SCREEN_DIM, ZX_SCREEN_DIM);
  zx_screen_modifiers(&s, ZX_SCREEN_BOLD | ZX_SCREEN_DIM, ZX_SCREEN_BOLD);
  zx_screen_modifiers(&s, 64, 128);
  zx_screen_modifiers(&s, 192, 64);
  expect(&s, "\033[22m\033[2m\033[22m\033[1m\033[25m\033[6m\033[25m");

  zx_screen_modifiers(&s, 0, ZX_SCREEN_UNDERLINE_DOUBLE);
  zx_screen_modifiers(&s, ZX_SCREEN_UNDERLINE_DOUBLE, ZX_SCREEN_UNDERLINE_CURLY);
  zx_screen_modifiers(&s, ZX_SCREEN_UNDERLINE_CURLY, ZX_SCREEN_UNDERLINE_DOTTED);
  zx_screen_modifiers(&s, ZX_SCREEN_UNDERLINE_DOTTED, ZX_SCREEN_UNDERLINE_DASHED);
  expect(&s, "\033[4:2m\033[24m\033[4:3m\033[24m\033[4:4m\033[24m\033[4:5m");
  const ZxScreenStyle ink = {9, ZX_SCREEN_RGB | 0x00ff10, ZX_SCREEN_BOLD};
  const ZxScreenStyle paper = {9, 230, ZX_SCREEN_BOLD};
  const ZxScreenCommand commands[] = {
      {"ab", "url1", 1, 3, ink, 0, 0},  {"b", "url2", 1, 3, ink, 1, 0},
      {"c", "url", 1, 3, paper, 0, 1},  {"d", "new", 1, 3, zx_screen_plain, 4, 1},
      {"e", NULL, 1, 0, ink, 5, 1},     {NULL, NULL, 0, 0, paper, 6, 1},
      {"界", "end", 3, 3, paper, 7, 1}, {"f", "end", 1, 3, paper, 9, 1},
  };
  size_t count = sizeof commands / sizeof commands[0];
  zx_screen_output(&s, commands, count);
  expect(&s, "\033[1;1H\033[1m\033[38;5;9;48;2;0;255;16m\033]8;;url\aab"
             "\033[2;1H\033[38;5;9;48;5;230mc" CLOSE
             "\033[2;5H\033[22m\033[39;49m\033]8;;new\ad" CLOSE
             "\033[1m\033[38;5;9;48;2;0;255;16me\033[0m\033[48;5;230m\033[K"
             "\033[1m\033[38;5;9;48;5;230m\033]8;;end\a界\033[2;10Hf" CLOSE RESET);
  s.colors = 0;
  zx_screen_output(&s, commands, count);
  expect(&s, "\033[1;1H\033[1m\033]8;;url\aab\033[2;1Hc" CLOSE
             "\033[2;5H\033[22m\033]8;;new\ad" CLOSE "\033[1me\033[0m\033[K"
             "\033[1m\033]8;;end\a界\033[2;10Hf" CLOSE "\033[0m");
  s.colors = 1;
  const ZxScreenCommand clear[] = {{"x", "a", 1, 1, {2, -1, 0}, 3, 2},
                                   {NULL, "a", 0, 1, zx_screen_plain, 0, 3}};
  zx_screen_output(&s, clear, 2);
  expect(&s, "\033[3;4H\033[38;5;2;49m\033]8;;a\ax" CLOSE
             "\033[4;1H\033[0m\033[49m\033[K" RESET);
  zx_screen_free(&s);
  return 0;
}
