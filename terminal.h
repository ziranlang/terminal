#ifndef ZIRAN_TERMINAL_H
#define ZIRAN_TERMINAL_H
#include <cairo.h>
#include <glib.h>
#include <sys/types.h>
#include <stdbool.h>
#include <stdint.h>
#include "zx/runtime.h"

#define TERMINAL_MAX_ROWS 512

/* Linux resources for a session. The ZX engine owns the screen and history. */
typedef struct {
  int id, fd, directory_fd, status;
  int process_fd; /* Watches a child that another window started, or -1. */
  pid_t child;
  GByteArray *output;
  int rows, columns;
  char *cwd, *program, **argv;
  bool direct, guest;
  char *encoding; /* Character set that the child reads and writes. */
  cairo_surface_t *surface;
  bool monospace;
  uint32_t background;
  int image, width, height, cell_width, cell_height;
  double font_size;
  int font_width, font_height; /* The cell size without its scale. */
  int font_ascent;
  int width_scale, height_scale; /* Cell size in percent of the font's own. */
  int pad_x, pad_y;              /* Keeps the text centered in larger cells. */
  char *font;
  unsigned char *pixels;
  size_t pixels_length;
} Terminal;

bool terminal_spawn(Terminal *);
char *terminal_start(char **argv, const char *directory);
bool terminal_foreground(Terminal *);
bool terminal_signal(Terminal *, int);
bool terminal_encoding(Terminal *, const char *name);
void terminal_stop(Terminal *);
GByteArray *terminal_read(Terminal *, size_t limit);
void terminal_resize(Terminal *, int rows, int columns);
void terminal_queue(Terminal *, const char *, size_t);
char *terminal_cwd(Terminal *);
cairo_surface_t *terminal_load_backdrop(const char *path);

/* How an image covers the terminal. TRANSPARENT shows what is behind the terminal. */
typedef enum { FILLED, TILED, CENTERED, SCALED, STRETCHED, TRANSPARENT } BackdropStyle;

typedef struct {
  cairo_surface_t *image;
  int opacity;
  BackdropStyle style;
} Backdrop;

bool terminal_draw(Terminal *, const Backdrop *, ZxRuntime *, ZxValue commands);
void terminal_measure(Terminal *);
char *terminal_font(const char *name);

#endif
