#ifndef ZIRAN_TERMINAL_WIDGETS_H
#define ZIRAN_TERMINAL_WIDGETS_H
#include <stddef.h>
#include <stdint.h>

/* Cell geometry for screen.h and hosts with their own styled cell buffers.
 * A panel reserves the last row for controls outside the frame. Padding
 * includes any border. A one-row title gets a gap only if a body row fits. */
typedef struct { uint16_t x, y, width, height; } ZxWidgetRect;
typedef struct { ZxWidgetRect frame, title, body, footer; } ZxWidgetPanel;

static inline uint16_t zx_widget_add(uint16_t a, unsigned b) {
  return b > (unsigned)(UINT16_MAX - a) ? UINT16_MAX : (uint16_t)(a + b);
}

static inline ZxWidgetPanel zx_widget_panel(ZxWidgetRect area, uint16_t horizontal,
                                            uint16_t vertical, int title,
                                            uint16_t footer_right) {
  ZxWidgetPanel p = {0};
  p.frame = area;
  if (p.frame.height) --p.frame.height;
  unsigned margin = (unsigned)horizontal + footer_right;
  if (area.width >= margin) {
    p.footer = (ZxWidgetRect){zx_widget_add(area.x, horizontal),
                              zx_widget_add(area.y, p.frame.height),
                              area.width - margin, area.height != 0};
  }
  ZxWidgetRect r = p.frame;
  if (r.width && r.height) {
    r.x = zx_widget_add(r.x, horizontal);
    r.y = zx_widget_add(r.y, vertical);
    r.width = r.width > horizontal * 2 ? r.width - horizontal * 2 : 0;
    r.height = r.height > vertical * 2 ? r.height - vertical * 2 : 0;
  }
  if (title && r.height) {
    p.title = r;
    p.title.height = 1;
    unsigned used = 1 + (r.height > 2);
    r.y = zx_widget_add(r.y, used);
    r.height -= used;
  }
  p.body = r;
  return p;
}

/* Pack up to 64 measured labels in priority order. Skipping a long label
 * leaves room for shorter ones. Zero denotes an absent label. */
static inline uint64_t zx_widget_pack(size_t columns, size_t gap,
                                       const size_t *widths, size_t count) {
  uint64_t mask = 0;
  for (size_t i = 0; i < count && i < 64; ++i) {
    size_t space = mask ? gap : 0;
    if (widths[i] && space <= columns && widths[i] <= columns - space) {
      columns -= space + widths[i];
      mask |= UINT64_C(1) << i;
    }
  }
  return mask;
}

/* Visible slice of a prewrapped paragraph or list, including the last legal
 * scroll position. Collapsed views have no scroll range. */
typedef struct { size_t first, count, maximum; } ZxWidgetWindow;
static inline ZxWidgetWindow zx_widget_window(ZxWidgetRect body, size_t rows,
                                               size_t offset) {
  if (!body.width || !body.height) return (ZxWidgetWindow){0};
  size_t count = rows < body.height ? rows : body.height;
  size_t maximum = rows - count;
  return (ZxWidgetWindow){offset < maximum ? offset : maximum, count, maximum};
}
#endif
