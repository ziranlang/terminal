#ifndef ZIRAN_TERMINAL_SCREEN_OUTPUT_H
#define ZIRAN_TERMINAL_SCREEN_OUTPUT_H

/* Borrowed, trusted bytes. NULL text clears to the end of the line. */
typedef struct ZxScreenCommand {
  const char *text, *link;
  size_t size, link_size;
  ZxScreenStyle style;
  uint16_t x, y;
} ZxScreenCommand;

static inline void zx_screen_modifiers(ZxScreen *s, uint32_t from, uint32_t to) {
  uint32_t removed = from & ~to, added = to & ~from;
  const uint32_t intensity = ZX_SCREEN_BOLD | ZX_SCREEN_DIM;
  if (removed & ZX_SCREEN_REVERSE) {
    zx_screen_send_text(s, "\033[27m");
  }
  if (removed & intensity) {
    /* Normal intensity cancels both, even when one should stay on. */
    zx_screen_send_text(s, "\033[22m");
    added |= to & intensity;
  }
  if (removed & ZX_SCREEN_ITALIC) {
    zx_screen_send_text(s, "\033[23m");
  }
  if (removed &
      (ZX_SCREEN_UNDERLINE | ZX_SCREEN_UNDERLINE_DOUBLE | ZX_SCREEN_UNDERLINE_CURLY |
       ZX_SCREEN_UNDERLINE_DOTTED | ZX_SCREEN_UNDERLINE_DASHED)) {
    zx_screen_send_text(s, "\033[24m");
  }
  if (removed & ZX_SCREEN_STRIKE) {
    zx_screen_send_text(s, "\033[29m");
  }
  if (removed & (ZX_SCREEN_SLOW_BLINK | ZX_SCREEN_RAPID_BLINK)) {
    zx_screen_send_text(s, "\033[25m");
  }
  if (added & ZX_SCREEN_REVERSE) {
    zx_screen_send_text(s, "\033[7m");
  }
  if (added & ZX_SCREEN_BOLD) {
    zx_screen_send_text(s, "\033[1m");
  }
  if (added & ZX_SCREEN_ITALIC) {
    zx_screen_send_text(s, "\033[3m");
  }
  if (added & ZX_SCREEN_UNDERLINE) {
    zx_screen_send_text(s, "\033[4m");
  }
  if (added & ZX_SCREEN_UNDERLINE_DOUBLE) {
    zx_screen_send_text(s, "\033[4:2m");
  } else if (added & ZX_SCREEN_UNDERLINE_CURLY) {
    zx_screen_send_text(s, "\033[4:3m");
  } else if (added & ZX_SCREEN_UNDERLINE_DOTTED) {
    zx_screen_send_text(s, "\033[4:4m");
  } else if (added & ZX_SCREEN_UNDERLINE_DASHED) {
    zx_screen_send_text(s, "\033[4:5m");
  }
  if (added & ZX_SCREEN_DIM) {
    zx_screen_send_text(s, "\033[2m");
  }
  if (added & ZX_SCREEN_STRIKE) {
    zx_screen_send_text(s, "\033[9m");
  }
  if (added & ZX_SCREEN_SLOW_BLINK) {
    zx_screen_send_text(s, "\033[5m");
  }
  if (added & ZX_SCREEN_RAPID_BLINK) {
    zx_screen_send_text(s, "\033[6m");
  }
}

/* Commands already carry the desired palette indices or RGB values. */
static inline void zx_screen_output_color(ZxScreen *s, int32_t color, int base) {
  char code[32];
  if (color == ZX_SCREEN_PLAIN) {
    snprintf(code, sizeof code, "%d", base + 1);
  } else if (color & ZX_SCREEN_RGB) {
    snprintf(code, sizeof code, "%d;2;%d;%d;%d", base, (int)(color >> 16 & 255),
             (int)(color >> 8 & 255), (int)(color & 255));
  } else {
    snprintf(code, sizeof code, "%d;5;%d", base, (int)color);
  }
  zx_screen_send_text(s, code);
}

/* Append a batch to s->out. Each batch starts with unknown position and plain style. */
static inline void zx_screen_output(ZxScreen *s, const ZxScreenCommand *commands,
                                    size_t count) {
  ZxScreenStyle style = zx_screen_plain;
  const char *link = NULL;
  size_t length = 0;
  for (size_t i = 0; i < count; ++i) {
    const ZxScreenCommand *c = commands + i;
    size_t next = c->text && c->link ? c->link_size : 0;
    int changed = next != length || (next && memcmp(link, c->link, next));
    if (changed && length) {
      zx_screen_send_text(s, "\033]8;;\a");
    }
    if (!i || c->y != c[-1].y || c->x != c[-1].x + 1) {
      zx_screen_send_move(s, -1, -1, c->x, c->y);
    }
    if (!c->text) {
      zx_screen_send_text(s, "\033[0m");
      style = zx_screen_plain;
      style.background = c->style.background;
      if (s->colors) {
        zx_screen_send_text(s, "\033[");
        zx_screen_output_color(s, style.background, 48);
        zx_screen_send_text(s, "m");
      }
      zx_screen_send_text(s, "\033[K");
    } else {
      if (style.marks != c->style.marks) {
        zx_screen_modifiers(s, style.marks, c->style.marks);
      }
      if (s->colors &&
          (style.color != c->style.color || style.background != c->style.background)) {
        zx_screen_send_text(s, "\033[");
        zx_screen_output_color(s, c->style.color, 38);
        zx_screen_send_text(s, ";");
        zx_screen_output_color(s, c->style.background, 48);
        zx_screen_send_text(s, "m");
      }
      style = c->style;
      if (changed && next) {
        zx_screen_send_text(s, "\033]8;;");
        zx_screen_send(s, c->link, next);
        zx_screen_send_text(s, "\a");
      }
      zx_screen_send(s, c->text, c->size);
    }
    link = c->link;
    length = next;
  }
  if (length) {
    zx_screen_send_text(s, "\033]8;;\a");
  }
  if (s->colors) {
    zx_screen_send_text(s, "\033[39m\033[49m");
  }
  zx_screen_send_text(s, "\033[0m");
}
#endif
