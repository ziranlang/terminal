#include "terminal.h"
#include "commands.h"
#include "platform/x11/surface.h"
#include "../namespace/path-codec.h"

#include <fontconfig/fontconfig.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <pango/pangocairo.h>

void terminal_measure(Terminal *term) {
  PangoContext *context =
      pango_font_map_create_context(pango_cairo_font_map_get_default());
  PangoFontDescription *font = pango_font_description_new();
  pango_font_description_set_family(font, term->font);
  pango_font_description_set_absolute_size(font, term->font_size * PANGO_SCALE);
  PangoFontMetrics *metrics = pango_context_get_metrics(context, font, NULL);
  int width =
      MAX(1, PANGO_PIXELS(pango_font_metrics_get_approximate_digit_width(metrics)));
  // Each part is a whole number of pixels, so every baseline is sharp.
  int ascent = PANGO_PIXELS_CEIL(pango_font_metrics_get_ascent(metrics));
  int height =
      MAX(1, ascent + PANGO_PIXELS_CEIL(pango_font_metrics_get_descent(metrics)));
  term->font_ascent = ascent;
  term->font_height = height;
  term->font_width = width;
  term->cell_width = width * term->width_scale / 100;
  term->cell_height = height * term->height_scale / 100;
  term->pad_x = (term->cell_width - width) / 2;
  term->pad_y = (term->cell_height - height + 1) / 2;
  FcPattern *request = FcPatternCreate();
  FcPatternAddString(request, FC_FAMILY, (const FcChar8 *)term->font);
  FcConfigSubstitute(NULL, request, FcMatchPattern);
  FcDefaultSubstitute(request);
  FcResult result;
  FcPattern *match = FcFontMatch(NULL, request, &result);
  int spacing = 0;
  // A run of text keeps the font's own spacing, so wider cells are drawn singly.
  term->monospace =
      term->cell_width == width && match &&
      FcPatternGetInteger(match, FC_SPACING, 0, &spacing) == FcResultMatch &&
      (spacing == FC_MONO || spacing == FC_CHARCELL);
  if (match) {
    FcPatternDestroy(match);
  }
  FcPatternDestroy(request);
  pango_font_metrics_unref(metrics);
  pango_font_description_free(font);
  g_object_unref(context);
}

/* Open a file that the user named and store a path that reaches it. In Taiji the
 * name belongs to the guest root, where links are refused. */
static int open_named(const char *name, char path[32]) {
  const char *guest = getenv("TAIJI_ROOT");
  int fd = -1;
  if (guest && *guest) {
    int root = open(guest, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    fd = root < 0 ? -1 : fs_open_rooted(root, name);
    if (root >= 0) {
      close(root);
    }
  } else {
    fd = open(name, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  }
  struct stat st;
  if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode))) {
    close(fd);
    fd = -1;
  }
  snprintf(path, 32, "/proc/self/fd/%d", fd);
  return fd;
}

static char *load_font(const char *path) {
  FcPattern *pattern = FcFreeTypeQuery((const FcChar8 *)path, 0, NULL, NULL);
  FcChar8 *family;
  char *result = NULL;
  if (pattern && FcPatternGetString(pattern, FC_FAMILY, 0, &family) == FcResultMatch &&
      FcConfigAppFontAddFile(FcConfigGetCurrent(), (const FcChar8 *)path)) {
    result = g_strdup((const char *)family);
    pango_font_map_changed(pango_cairo_font_map_get_default());
  }
  if (pattern) {
    FcPatternDestroy(pattern);
  }
  return result;
}

char *terminal_font(const char *name) {
  if (!g_path_is_absolute(name)) {
    return g_strdup(*name ? name : "monospace");
  }
  /* The font library reopens a file by its path. Keep one descriptor open for
   * each font so that the path stays valid. */
  static GHashTable *loaded;
  if (!loaded) {
    loaded = g_hash_table_new(g_str_hash, g_str_equal);
  }
  char *family = g_hash_table_lookup(loaded, name);
  if (!family) {
    char path[32];
    int fd = open_named(name, path);
    if (fd < 0) {
      return NULL;
    }
    family = load_font(path);
    if (!family) {
      close(fd);
      return NULL;
    }
    g_hash_table_insert(loaded, g_strdup(name), family);
  }
  return g_strdup(family);
}

cairo_surface_t *terminal_load_backdrop(const char *name) {
  int width, height;
  char path[32];
  int fd = open_named(name, path);
  if (fd < 0) {
    return NULL;
  }
  GdkPixbuf *image = NULL;
  if (gdk_pixbuf_get_file_info(path, &width, &height) && width > 0 && height > 0) {
    image = gdk_pixbuf_new_from_file_at_scale(path, MIN(width, 4096), MIN(height, 4096),
                                              TRUE, NULL);
  }
  close(fd);
  if (!image) {
    return NULL;
  }
  width = gdk_pixbuf_get_width(image);
  height = gdk_pixbuf_get_height(image);
  cairo_surface_t *surface = zr_surface_create(width, height, 0);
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

static void paint_backdrop(cairo_t *cr, Terminal *term, const Backdrop *backdrop,
                           unsigned color) {
  if (backdrop->style == TRANSPARENT) {
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    zr_surface_color(cr, color, backdrop->opacity / 100.0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    return;
  }
  if (backdrop->opacity == 100) {
    zr_surface_rect(cr, color, 1, 0, 0, term->width, term->height);
    return;
  }
  // An image that leaves a border shows the terminal's own color there.
  zr_surface_rect(cr, backdrop->image ? color : 0x101010, 1, 0, 0, term->width,
                  term->height);
  if (backdrop->image) {
    int width = cairo_image_surface_get_width(backdrop->image);
    int height = cairo_image_surface_get_height(backdrop->image);
    double across = (double)term->width / width, down = (double)term->height / height;
    BackdropStyle style = backdrop->style;
    if (style == FILLED) {
      across = down = MAX(across, down);
    } else if (style == SCALED) {
      across = down = MIN(across, down);
    } else if (style != STRETCHED) {
      across = down = 1;
    }
    cairo_save(cr);
    if (style != TILED) {
      cairo_translate(cr, (term->width - width * across) / 2,
                      (term->height - height * down) / 2);
      cairo_scale(cr, across, down);
      cairo_rectangle(cr, 0, 0, width, height);
      cairo_clip(cr);
    }
    cairo_set_source_surface(cr, backdrop->image, 0, 0);
    cairo_pattern_set_extend(cairo_get_source(cr),
                             style == TILED ? CAIRO_EXTEND_REPEAT : CAIRO_EXTEND_PAD);
    cairo_paint(cr);
    cairo_restore(cr);
  }
  zr_surface_color(cr, color, 1);
  cairo_paint_with_alpha(cr, backdrop->opacity / 100.0);
}

/* Executes generic pixel clips, fills and Unicode text. Cell widths, damage,
 * selection, cursor, links and scrollbars are already resolved by ZX. */
static int command_integer(const ZxValue *args, size_t count, size_t index, int low,
                           int high) {
  double value = zx_check_number(args, count, index, "terminal drawing command");
  if (!(value >= low && value <= high) || floor(value) != value) {
    zx_error("invalid terminal drawing command integer");
  }
  return (int)value;
}

bool terminal_draw(Terminal *term, const Backdrop *backdrop, ZxRuntime *runtime,
                   ZxValue commands) {
  int width = term->width, height = term->height;
  if (width < 1 || height < 1 || commands.type != ZX_ARRAY ||
      commands.heap->length > 6 * TERMINAL_MAX_ROWS * 1024 + TERMINAL_MAX_ROWS + 2) {
    return false;
  }
  bool opaque = backdrop->style != TRANSPARENT;
  if (!term->surface || cairo_image_surface_get_width(term->surface) != width ||
      cairo_image_surface_get_height(term->surface) != height ||
      (cairo_image_surface_get_format(term->surface) == CAIRO_FORMAT_RGB24) != opaque) {
    if (term->surface) {
      cairo_surface_destroy(term->surface);
    }
    term->surface = zr_surface_create(width, height, opaque);
  }
  if (cairo_surface_status(term->surface) != CAIRO_STATUS_SUCCESS) {
    return false;
  }
  cairo_t *draw = cairo_create(term->surface);
  ZrSurfaceText text = zr_surface_text_create(draw);
  pango_layout_set_single_paragraph_mode(text.layout, TRUE);
  zr_surface_text_features(&text, "liga=0,clig=0,kern=0");
  for (size_t i = 0; i < commands.heap->length; i++) {
    ZxValue command = commands.heap->items[i];
    if (command.type != ZX_ARRAY || command.heap->length < 5) {
      zx_error("invalid terminal drawing command");
    }
    const ZxValue *args = command.heap->items;
    size_t count = command.heap->length;
    int operation =
        command_integer(args, count, 0, TERMINAL_PAINT_BACKGROUND, TERMINAL_PAINT_TEXT);
    size_t expected = operation == TERMINAL_PAINT_TEXT   ? 9
                      : operation == TERMINAL_PAINT_RECT ? 7
                                                         : 6;
    if (count != expected) {
      zx_error("invalid terminal drawing command length");
    }
    int x = command_integer(args, count, 1, INT_MIN, INT_MAX);
    int y = command_integer(args, count, 2, INT_MIN, INT_MAX);
    int w = command_integer(args, count, 3, 0, INT_MAX);
    int h = command_integer(args, count, 4, 0, INT_MAX);
    cairo_save(draw);
    cairo_rectangle(draw, x, y, w, h);
    cairo_clip(draw);
    if (operation == TERMINAL_PAINT_BACKGROUND) {
      unsigned own = command_integer(args, count, 5, 0, 0x1000000);
      paint_backdrop(draw, term, backdrop, own ? own - 1 : term->background);
    } else {
      unsigned color = command_integer(args, count, 5, 0, 0xffffff);
      if (operation == TERMINAL_PAINT_RECT) {
        int opacity = command_integer(args, count, 6, 0, 255);
        zr_surface_rect(draw, color, opacity / 255.0, x, y, w, h);
      } else {
        int weight = command_integer(args, count, 6, 100, 900);
        if (args[7].type != ZX_BOOLEAN) {
          zx_error("terminal text italic requires a boolean");
        }
        size_t length;
        char *value =
            zx_check_string(runtime, args, count, 8, &length, "terminal shaped text");
        if (length > 32768) {
          zx_error("terminal shaped text exceeds its run limit");
        }
        zr_surface_text_font(&text, term->font, term->font_size, weight,
                             zx_truth(args[7]));
        pango_layout_set_text(text.layout, value, (int)length);
        int cells = w > term->cell_width ? w / term->cell_width : 1;
        zr_surface_text_show(draw, &text, x + cells * term->pad_x, y + term->pad_y,
                             color, 1);
        free(value);
      }
    }
    cairo_restore(draw);
  }
  size_t length = 8 + (size_t)width * height * 4;
  if (term->pixels_length != length) {
    term->pixels = g_realloc(term->pixels, length);
    term->pixels_length = length;
  }
  zr_surface_image(term->surface, term->pixels, opaque);
  zr_surface_text_close(&text);
  cairo_destroy(draw);
  return true;
}
