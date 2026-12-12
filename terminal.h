#ifndef ZIRAN_TERMINAL_H
#define ZIRAN_TERMINAL_H
#include <cairo.h>
#include <glib.h>
#include <sys/types.h>
#include "vterm.h"
#include "zx/runtime.h"

#define TERMINAL_MAX_ROWS 512

typedef struct {
  VTermScreenCell *cells;
  int columns;
  bool wrapped;
} TerminalLine;

typedef struct {
  int row, column;
} TerminalPoint;

typedef struct {
  int id, fd, status;
  pid_t child;
  GByteArray *output;
  VTermScreenCell *display;
  bool *display_selection;
  size_t display_length;
  cairo_surface_t *surface;
  bool dirty_rows[TERMINAL_MAX_ROWS];
  bool full_dirty, monospace;
  int display_rows, display_columns;
  int rows, columns, history_limit, history_capacity, history_count, history_start,
      offset;
  TerminalLine *history;
  int pushed_rows;
  bool line_continuation[TERMINAL_MAX_ROWS];
  bool resizing;
  bool dirty, alternate, cursor_visible, cursor_blink, blink_on, selecting, selected;
  int cursor_shape, mouse_mode;
  TerminalPoint anchor, caret;
  VTermPos cursor;
  char title[512];
  size_t title_length;
  char *cwd;
  uint32_t foreground, background, cursor_color, selection_foreground,
      selection_background;
  int default_shape;
  bool allow_bold;
  int image, width, height, cell_width, cell_height, font_size;
  char *font;
  unsigned char *pixels;
  size_t pixels_length;
  char *clipboard_write;
  GString *clipboard_input;
  GPtrArray *hyperlinks;
} Terminal;

bool terminal_open(Terminal *, const char *shell, const char *cwd, const char *command,
                   int history);
bool terminal_spawn(Terminal *, const char *, const char *, const char *);
void terminal_stop(Terminal *);
void terminal_close(Terminal *);
void terminal_pump(Terminal *);
GByteArray *terminal_read(Terminal *, size_t limit);
void terminal_resize(Terminal *, int rows, int columns);
void terminal_screen_resize(Terminal *, int rows, int columns);
void terminal_queue(Terminal *, const char *, size_t);
char *terminal_cwd(Terminal *);
void terminal_history_limit(Terminal *, int);
void terminal_scroll(Terminal *, int rows);
void terminal_cell(Terminal *, TerminalPoint, VTermScreenCell *);
char *terminal_link_at(Terminal *, int x, int y);
bool terminal_is_selected(Terminal *, TerminalPoint);
void terminal_select(Terminal *, int x, int y, int mode);
char *terminal_selection(Terminal *);
bool terminal_find(Terminal *, const char *query, int direction);
void terminal_colors(Terminal *);
cairo_surface_t *terminal_load_backdrop(const char *path);
bool terminal_draw(Terminal *, cairo_surface_t *backdrop, int opacity, ZxRuntime *,
                   ZxValue commands);
void terminal_measure(Terminal *);
char *terminal_font(const char *name);

#endif
