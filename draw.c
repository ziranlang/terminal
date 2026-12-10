#include "terminal.h"

#include <fontconfig/fontconfig.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <pango/pangocairo.h>

static void rgb(cairo_t *cr, uint32_t color) {
  cairo_set_source_rgb(cr, ((color >> 16) & 255) / 255.0, ((color >> 8) & 255) / 255.0,
                       (color & 255) / 255.0);
}

static VTermColor vt_color(uint32_t color) {
  VTermColor result;
  vterm_color_rgb(&result, color >> 16, color >> 8, color);
  return result;
}

void terminal_colors(Terminal *term) {
  VTermColor fg = vt_color(term->foreground), bg = vt_color(term->background);
  vterm_screen_set_default_colors(term->screen, &fg, &bg);
  term->dirty = true;
}

static uint32_t color(Terminal *term, VTermColor value) {
  vterm_screen_convert_color_to_rgb(term->screen, &value);
  return (uint32_t)value.rgb.red << 16 | (uint32_t)value.rgb.green << 8 |
         value.rgb.blue;
}

void terminal_measure(Terminal *term) {
  PangoContext *context =
      pango_font_map_create_context(pango_cairo_font_map_get_default());
  PangoFontDescription *font = pango_font_description_new();
  pango_font_description_set_family(font, term->font);
  pango_font_description_set_absolute_size(font, term->font_size * PANGO_SCALE);
  PangoFontMetrics *metrics = pango_context_get_metrics(context, font, NULL);
  term->cell_width =
      MAX(1, PANGO_PIXELS(pango_font_metrics_get_approximate_digit_width(metrics)));
  term->cell_height =
      MAX(1, PANGO_PIXELS_CEIL(pango_font_metrics_get_ascent(metrics) +
                               pango_font_metrics_get_descent(metrics)));
  pango_font_metrics_unref(metrics);
  pango_font_description_free(font);
  g_object_unref(context);
}

char *terminal_font(const char *name) {
  if (!g_path_is_absolute(name)) {
    return g_strdup(*name ? name : "monospace");
  }
  FcConfig *config = FcConfigGetCurrent();
  if (!FcConfigAppFontAddFile(config, (const FcChar8 *)name)) {
    return NULL;
  }
  FcPattern *pattern = FcFreeTypeQuery((const FcChar8 *)name, 0, NULL, NULL);
  FcChar8 *family;
  char *result = NULL;
  if (pattern) {
    if (FcPatternGetString(pattern, FC_FAMILY, 0, &family) == FcResultMatch) {
      result = g_strdup((const char *)family);
    }
    FcPatternDestroy(pattern);
  }
  if (result) {
    pango_font_map_changed(pango_cairo_font_map_get_default());
  }
  return result;
}

static void rect(cairo_t *cr, uint32_t fill, int x, int y, int w, int h) {
  rgb(cr, fill);
  cairo_rectangle(cr, x, y, w, h);
  cairo_fill(cr);
}

cairo_surface_t *terminal_load_backdrop(const char *path) {
  int width, height;
  if (!g_file_test(path, G_FILE_TEST_IS_REGULAR) ||
      !gdk_pixbuf_get_file_info(path, &width, &height) || width < 1 || height < 1) {
    return NULL;
  }
  GdkPixbuf *image = gdk_pixbuf_new_from_file_at_scale(path, MIN(width, 4096),
                                                       MIN(height, 4096), TRUE, NULL);
  if (!image) {
    return NULL;
  }
  width = gdk_pixbuf_get_width(image);
  height = gdk_pixbuf_get_height(image);
  cairo_surface_t *surface =
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
  if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
    cairo_surface_destroy(surface);
    g_object_unref(image);
    return NULL;
  }
  const unsigned char *pixels = gdk_pixbuf_read_pixels(image);
  int pixel_stride = gdk_pixbuf_get_rowstride(image);
  int channels = gdk_pixbuf_get_n_channels(image);
  int surface_stride = cairo_image_surface_get_stride(surface);
  unsigned char *data = cairo_image_surface_get_data(surface);
  for (int row = 0; row < height; row++) {
    const unsigned char *source = pixels + (size_t)row * pixel_stride;
    uint32_t *target = (uint32_t *)(data + (size_t)row * surface_stride);
    for (int column = 0; column < width; column++, source += channels) {
      uint32_t alpha = channels == 4 ? source[3] : 255;
      uint32_t red = (source[0] * alpha + 127) / 255;
      uint32_t green = (source[1] * alpha + 127) / 255;
      uint32_t blue = (source[2] * alpha + 127) / 255;
      target[column] = alpha << 24 | red << 16 | green << 8 | blue;
    }
  }
  cairo_surface_mark_dirty(surface);
  g_object_unref(image);
  return surface;
}

static void paint_backdrop(cairo_t *cr, Terminal *term, cairo_surface_t *backdrop,
                           int opacity) {
  if (opacity == 100) {
    rect(cr, term->background, 0, 0, term->width, term->height);
    return;
  }
  rect(cr, 0x101010, 0, 0, term->width, term->height);
  if (backdrop) {
    int width = cairo_image_surface_get_width(backdrop);
    int height = cairo_image_surface_get_height(backdrop);
    double scale = MAX((double)term->width / width, (double)term->height / height);
    cairo_save(cr);
    cairo_translate(cr, (term->width - width * scale) / 2,
                    (term->height - height * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_set_source_surface(cr, backdrop, 0, 0);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_paint(cr);
    cairo_restore(cr);
  }
  rgb(cr, term->background);
  cairo_paint_with_alpha(cr, opacity / 100.0);
}

static void glyph(cairo_t *cr, PangoLayout *layout, PangoFontDescription *font,
                  Terminal *term, const VTermScreenCell *cell, uint32_t fg, int x,
                  int y, int width) {
  char text[VTERM_MAX_CHARS_PER_CELL * 6];
  int length = 0;
  for (size_t i = 0; i < G_N_ELEMENTS(cell->chars) && cell->chars[i]; i++) {
    length += g_unichar_to_utf8(cell->chars[i], text + length);
  }
  pango_font_description_set_weight(font, cell->attrs.bold && term->allow_bold
                                              ? PANGO_WEIGHT_BOLD
                                              : PANGO_WEIGHT_NORMAL);
  pango_font_description_set_style(font, cell->attrs.italic ? PANGO_STYLE_ITALIC
                                                            : PANGO_STYLE_NORMAL);
  pango_layout_set_font_description(layout, font);
  pango_layout_set_text(layout, text, length);
  cairo_save(cr);
  cairo_rectangle(cr, x, y, width, term->cell_height);
  cairo_clip(cr);
  rgb(cr, fg);
  cairo_move_to(cr, x, y);
  pango_cairo_show_layout(cr, layout);
  cairo_restore(cr);
}

static void draw_cell(cairo_t *cr, PangoLayout *layout, PangoFontDescription *font,
                      Terminal *term, TerminalPoint point) {
  VTermScreenCell cell;
  terminal_cell(term, point, &cell);
  if (cell.chars[0] == UINT32_MAX) {
    return;
  }
  int x = 6 + point.column * term->cell_width;
  int y = 4 + (point.row + term->offset) * term->cell_height;
  int width = term->cell_width * MAX(1, cell.width), height = term->cell_height;
  uint32_t fg = color(term, cell.fg), bg = color(term, cell.bg);
  bool opaque = !VTERM_COLOR_IS_DEFAULT_BG(&cell.bg);
  if (cell.hyperlink) {
    fg = 0x5a8fd8;
  }
  if (cell.attrs.reverse) {
    opaque = true;
    uint32_t swap = fg;
    fg = bg;
    bg = swap;
  }
  if (terminal_is_selected(term, point) ||
      (cell.width == 2 &&
       terminal_is_selected(term, (TerminalPoint){point.row, point.column + 1}))) {
    opaque = true;
    fg = term->selection_foreground;
    bg = term->selection_background;
  }
  bool cursor = !term->offset && term->cursor_visible &&
                (!term->cursor_blink || term->blink_on) &&
                term->cursor.row == point.row && term->cursor.col == point.column;
  int shape = term->cursor_shape ? term->cursor_shape : term->default_shape;
  if (cursor && shape == VTERM_PROP_CURSORSHAPE_BLOCK) {
    opaque = true;
    fg = bg;
    bg = term->cursor_color;
  }
  if (opaque) {
    rect(cr, bg, x, y, width, height);
  }
  if (cell.chars[0] && cell.chars[0] != ' ' && !cell.attrs.conceal) {
    glyph(cr, layout, font, term, &cell, fg, x, y, width);
  }
  if ((cell.attrs.underline || cell.hyperlink) && !cell.attrs.conceal) {
    rect(cr, fg, x, y + height - 2, width, 1);
    if (cell.attrs.underline == VTERM_UNDERLINE_DOUBLE) {
      rect(cr, fg, x, y + height - 4, width, 1);
    }
  }
  if (cell.attrs.strike && !cell.attrs.conceal) {
    rect(cr, fg, x, y + height / 2, width, 1);
  }
  if (cursor && shape == VTERM_PROP_CURSORSHAPE_UNDERLINE) {
    rect(cr, term->cursor_color, x, y + height - 2, width, 2);
  } else if (cursor && shape == VTERM_PROP_CURSORSHAPE_BAR_LEFT) {
    rect(cr, term->cursor_color, x, y, 2, height);
  }
}

bool terminal_draw(Terminal *term, cairo_surface_t *backdrop, int opacity) {
  int width = term->width, height = term->height;
  if (width < 1 || height < 1) {
    return false;
  }
  cairo_surface_t *surface =
      cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
  if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
    cairo_surface_destroy(surface);
    return false;
  }
  cairo_t *cr = cairo_create(surface);
  PangoLayout *layout = pango_cairo_create_layout(cr);
  PangoFontDescription *font = pango_font_description_new();
  pango_font_description_set_family(font, term->font);
  pango_font_description_set_absolute_size(font, term->font_size * PANGO_SCALE);
  pango_layout_set_single_paragraph_mode(layout, TRUE);
  paint_backdrop(cr, term, backdrop, opacity);
  for (int row = 0; row < term->rows; row++) {
    for (int col = 0; col < term->columns; col++) {
      draw_cell(cr, layout, font, term, (TerminalPoint){row - term->offset, col});
    }
  }
  if (term->history_count && term->offset) {
    int total = term->history_count + term->rows;
    int thumb = MAX(7, height * term->rows / total);
    int start = (gint64)(height - thumb) * (term->history_count - term->offset) /
                term->history_count;
    rect(cr, term->selection_background, width - 3, start, 3, thumb);
  }
  cairo_surface_flush(surface);
  size_t length = 8 + (size_t)width * height * 4;
  if (term->pixels_length != length) {
    term->pixels = g_realloc(term->pixels, length);
    term->pixels_length = length;
  }
  for (int i = 0; i < 4; i++) {
    term->pixels[i] = width >> (i * 8);
    term->pixels[4 + i] = height >> (i * 8);
  }
  const unsigned char *data = cairo_image_surface_get_data(surface);
  int stride = cairo_image_surface_get_stride(surface);
  for (int row = 0; row < height; row++) {
    const uint32_t *src = (const uint32_t *)(data + (size_t)row * stride);
    unsigned char *dst = term->pixels + 8 + (size_t)row * width * 4;
    for (int col = 0; col < width; col++, dst += 4) {
      dst[0] = src[col] >> 16;
      dst[1] = src[col] >> 8;
      dst[2] = src[col];
      dst[3] = 255;
    }
  }
  pango_font_description_free(font);
  g_object_unref(layout);
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
  term->dirty = false;
  return true;
}
