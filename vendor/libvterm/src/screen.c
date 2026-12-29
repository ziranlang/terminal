#include "vterm_internal.h"

#include <stdio.h>
#include <string.h>

#include "rect.h"
#include "utf8.h"

#define UNICODE_SPACE 0x20
#define UNICODE_LINEFEED 0x0a

#undef DEBUG_REFLOW

/* The pen is a blank, single-column cell. Using the public representation
 * also lets scrollback and row readers copy ordinary rows in one operation. */
typedef VTermScreenCell ScreenCell;

typedef struct {
  ScreenCell *cells;
  /* Partial moves may separate a wide tail from its head. Only rows that
   * may contain a tail need their widths resolved on export. */
  bool has_wide;
} ScreenRow;

struct VTermScreen
{
  VTerm *vt;
  VTermState *state;

  const VTermScreenCallbacks *callbacks;
  void *cbdata;

  VTermDamageSize damage_merge;
  /* start_row == -1 => no damage */
  VTermRect damaged;
  VTermRect pending_scrollrect;
  int pending_scroll_downward, pending_scroll_rightward;

  int rows;
  int cols;

  unsigned int global_reverse : 1;
  unsigned int reflow : 1;
  unsigned int scroll_batch : 1;
  unsigned int keep_cleared : 1;

  /* Primary and Altscreen. buffers[1] is lazily allocated as needed */
  ScreenRow *buffers[2];

  /* buffer will == buffers[0] or buffers[1], depending on altscreen */
  ScreenRow *buffer;

  /* buffer for a single screen row used in scrollback storage callbacks */
  VTermScreenCell *sb_buffer;

  ScreenCell pen;
};

static inline void clearcell(const VTermScreen *screen, ScreenCell *cell)
{
  *cell = screen->pen;
}

static inline ScreenCell *getcell(const VTermScreen *screen, int row, int col)
{
  if(row < 0 || row >= screen->rows)
    return NULL;
  if(col < 0 || col >= screen->cols)
    return NULL;
  return screen->buffer[row].cells + col;
}

/* Extend a prepared cell across a contiguous span. Each move reads only
 * cells initialised by the preceding step. */
static void repeat_cell(ScreenCell *first, size_t count)
{
  for(size_t filled = 1; filled < count; ) {
    size_t batch = count - filled < filled ? count - filled : filled;
    memmove(first + filled, first, batch * sizeof(*first));
    filled += batch;
  }
}

static void free_buffer(VTermScreen *screen, ScreenRow *buffer, int rows)
{
  for(int row = 0; row < rows; row++)
    vterm_allocator_free(screen->vt, buffer[row].cells);
  vterm_allocator_free(screen->vt, buffer);
}

static ScreenRow *alloc_buffer(VTermScreen *screen, int rows, int cols, bool clear)
{
  ScreenRow *buffer = vterm_allocator_malloc(screen->vt, sizeof(*buffer) * rows);
  if(!buffer)
    return NULL;

  for(int row = 0; row < rows; row++) {
    buffer[row].cells = vterm_allocator_malloc(screen->vt, sizeof(ScreenCell) * cols);
    if(!buffer[row].cells) {
      free_buffer(screen, buffer, row);
      return NULL;
    }
    if(clear && cols) {
      clearcell(screen, buffer[row].cells);
      repeat_cell(buffer[row].cells, cols);
    }
  }
  return buffer;
}

/* The caller erases or refills the vacated rows. Keep their storage in the
 * buffer so each row always has a single owner, even on overlapping moves. */
static void move_rows(ScreenRow *buffer, int dest, int src, int count)
{
  if(dest == src || count <= 0)
    return;

  if(src == dest + 1 || dest == src + 1) {
    int outgoing = dest < src ? dest : dest + count - 1;
    int incoming = dest < src ? src + count - 1 : src;
    ScreenRow spare = buffer[outgoing];
    memmove(buffer + dest, buffer + src, (size_t)count * sizeof(*buffer));
    buffer[incoming] = spare;
    return;
  }

  for(int i = 0; i < count; i++) {
    int at = dest < src ? i : count - 1 - i;
    ScreenRow spare = buffer[dest + at];
    buffer[dest + at] = buffer[src + at];
    buffer[src + at] = spare;
  }
}

static void damagerect(VTermScreen *screen, VTermRect rect)
{
  VTermRect emit;

  switch(screen->damage_merge) {
  case VTERM_DAMAGE_CELL:
    /* Always emit damage event */
    emit = rect;
    break;

  case VTERM_DAMAGE_ROW:
    /* Emit damage longer than one row. Try to merge with existing damage in
     * the same row */
    if(rect.end_row > rect.start_row + 1) {
      // Bigger than 1 line - flush existing, emit this
      vterm_screen_flush_damage(screen);
      emit = rect;
    }
    else if(screen->damaged.start_row == -1) {
      // None stored yet
      screen->damaged = rect;
      return;
    }
    else if(rect.start_row == screen->damaged.start_row) {
      // Merge with the stored line
      if(screen->damaged.start_col > rect.start_col)
        screen->damaged.start_col = rect.start_col;
      if(screen->damaged.end_col < rect.end_col)
        screen->damaged.end_col = rect.end_col;
      return;
    }
    else {
      // Emit the currently stored line, store a new one
      emit = screen->damaged;
      screen->damaged = rect;
    }
    break;

  case VTERM_DAMAGE_SCREEN:
  case VTERM_DAMAGE_SCROLL:
    /* Never emit damage event */
    if(screen->damaged.start_row == -1)
      screen->damaged = rect;
    else {
      rect_expand(&screen->damaged, &rect);
    }
    return;

  default:
    DEBUG_LOG("TODO: Maybe merge damage for level %d\n", screen->damage_merge);
    return;
  }

  if(screen->callbacks && screen->callbacks->damage)
    (*screen->callbacks->damage)(emit, screen->cbdata);
}

static void damagescreen(VTermScreen *screen)
{
  VTermRect rect = {
    .start_row = 0,
    .end_row   = screen->rows,
    .start_col = 0,
    .end_col   = screen->cols,
  };

  damagerect(screen, rect);
}

static int putglyph(VTermGlyphInfo *info, VTermPos pos, void *user)
{
  VTermScreen *screen = user;
  ScreenCell *cell = getcell(screen, pos.row, pos.col);

  if(!cell)
    return 0;

  *cell = screen->pen;
  int i;
  for(i = 0; i < VTERM_MAX_CHARS_PER_CELL && info->chars[i]; i++)
    cell->chars[i] = info->chars[i];
  if(i < VTERM_MAX_CHARS_PER_CELL)
    cell->chars[i] = 0;
  cell->hyperlink = info->hyperlink;

  for(int col = 1; col < info->width; col++) {
    ScreenCell *tail = getcell(screen, pos.row, pos.col + col);
    if(!tail)
      break;
    screen->buffer[pos.row].has_wide = true;
    tail->chars[0] = (uint32_t)-1;
    tail->chars[1] = 0;
    tail->hyperlink = info->hyperlink;
  }

  VTermRect rect = {
    .start_row = pos.row,
    .end_row   = pos.row+1,
    .start_col = pos.col,
    .end_col   = pos.col+info->width,
  };

  // A write can replace the head of a wide glyph without writing its tail.
  ScreenCell *next = getcell(screen, pos.row, rect.end_col);
  if(info->width > 0 && next && next->chars[0] == (uint32_t)-1) {
    clearcell(screen, next);
    rect.end_col++;
  }

  cell->attrs.protected_cell = info->protected_cell;
  cell->attrs.dwl      = info->dwl;
  cell->attrs.dhl      = info->dhl;

  damagerect(screen, rect);

  return 1;
}

/* Apply presentation state without changing the live screen. A wide tail
 * may be orphaned by a partial erase or move, even within one row. */
static void resolve_cell(const VTermScreen *screen, const ScreenCell *source,
                         int col, VTermScreenCell *cell)
{
  if(screen->global_reverse)
    cell->attrs.reverse ^= 1;

  if(source->chars[0] == (uint32_t)-1) {
    const ScreenCell *head = col ? source - 1 : NULL;
    if(!head || !head->chars[0] || head->chars[0] == (uint32_t)-1 || head->hyperlink != cell->hyperlink)
      cell->hyperlink = 0;
  }

  if(col + 1 < screen->cols && source[1].chars[0] == (uint32_t)-1)
    cell->width = 2;
}

static void export_row(const VTermScreen *screen, const ScreenRow *line, VTermScreenCell *cells)
{
  memcpy(cells, line->cells, (size_t)screen->cols * sizeof(*cells));
  if(line->has_wide || screen->global_reverse)
    for(int col = 0; col < screen->cols; col++)
      resolve_cell(screen, line->cells + col, col, cells + col);
}

int vterm_screen_get_row(const VTermScreen *screen, int row, VTermScreenCell *cells, int capacity)
{
  if(row < 0 || row >= screen->rows || !cells || capacity < screen->cols)
    return 0;

  export_row(screen, &screen->buffer[row], cells);
  return screen->cols;
}

static void sb_pushline_from_row(VTermScreen *screen, int row)
{
  /* A resize can push primary rows while the alternate screen is active. */
  const ScreenRow *line = &screen->buffers[BUFIDX_PRIMARY][row];
  /* The callback borrows a read-only row. Only presentation transforms
   * need a scratch copy before the consumer takes its own snapshot. */
  const ScreenCell *cells = line->cells;
  if(line->has_wide || screen->global_reverse) {
    export_row(screen, line, screen->sb_buffer);
    cells = screen->sb_buffer;
  }
  (screen->callbacks->sb_pushline)(screen->cols, cells, screen->cbdata);
}

static int moverect_internal(VTermRect dest, VTermRect src, void *user)
{
  VTermScreen *screen = user;

  if(screen->callbacks && screen->callbacks->sb_pushline &&
     dest.start_row == 0 && dest.start_col == 0 &&        // starts top-left corner
     dest.end_col == screen->cols &&                      // full width
     screen->buffer == screen->buffers[BUFIDX_PRIMARY]) { // not altscreen
    for(int row = 0; row < src.start_row; row++)
      sb_pushline_from_row(screen, row);
  }

  int cols = src.end_col - src.start_col;
  int downward = src.start_row - dest.start_row;

  if(cols == screen->cols) {
    move_rows(screen->buffer, dest.start_row, src.start_row, dest.end_row - dest.start_row);
    return 1;
  }

  int init_row, test_row, inc_row;
  if(downward < 0) {
    init_row = dest.end_row - 1;
    test_row = dest.start_row - 1;
    inc_row  = -1;
  }
  else {
    init_row = dest.start_row;
    test_row = dest.end_row;
    inc_row  = +1;
  }

  for(int row = init_row; row != test_row; row += inc_row) {
    if(screen->buffer[row + downward].has_wide)
      screen->buffer[row].has_wide = true;
    memmove(getcell(screen, row, dest.start_col),
            getcell(screen, row + downward, src.start_col),
            cols * sizeof(ScreenCell));
  }

  return 1;
}

static int moverect_user(VTermRect dest, VTermRect src, void *user)
{
  VTermScreen *screen = user;

  if(screen->callbacks && screen->callbacks->moverect) {
    if(screen->damage_merge != VTERM_DAMAGE_SCROLL)
      // Avoid an infinite loop
      vterm_screen_flush_damage(screen);

    if((*screen->callbacks->moverect)(dest, src, screen->cbdata))
      return 1;
  }

  damagerect(screen, dest);

  return 1;
}

static ScreenCell erased_cell(const VTermScreen *screen)
{
  return (ScreenCell){ .width = 1, .fg = screen->pen.fg, .bg = screen->pen.bg };
}

static int erase_internal(VTermRect rect, int selective, void *user)
{
  VTermScreen *screen = user;

  for(int row = rect.start_row; row < screen->state->rows && row < rect.end_row; row++) {
    const VTermLineInfo *info = vterm_state_get_lineinfo(screen->state, row);

    if(!selective && rect.start_col == 0 && rect.end_col == screen->cols)
      screen->buffer[row].has_wide = false;

    ScreenCell blank = erased_cell(screen);
    blank.attrs.dwl = info->doublewidth;
    blank.attrs.dhl = info->doubleheight;

    for(int col = rect.start_col; col < rect.end_col; col++) {
      ScreenCell *cell = getcell(screen, row, col);
      if(selective && cell->attrs.protected_cell)
        continue;

      *cell = blank;
      if(!selective) {
        repeat_cell(cell, rect.end_col - col);
        break;
      }
    }
  }

  return 1;
}

static int erase_user(VTermRect rect, int selective, void *user)
{
  VTermScreen *screen = user;

  damagerect(screen, rect);

  return 1;
}

static int erase(VTermRect rect, int selective, void *user)
{
  erase_internal(rect, selective, user);
  return erase_user(rect, 0, user);
}

static int scrollrect(VTermRect rect, int downward, int rightward, void *user)
{
  VTermScreen *screen = user;

  /* A move keeps the rows above it. Here nothing is left to move. */
  if(downward >= rect.end_row - rect.start_row &&
     screen->callbacks && screen->callbacks->sb_pushline &&
     rect.start_row == 0 && rect.start_col == 0 && rect.end_col == screen->cols &&
     screen->buffer == screen->buffers[BUFIDX_PRIMARY])
    for(int row = 0; row < rect.end_row; row++)
      sb_pushline_from_row(screen, row);

  if(screen->damage_merge != VTERM_DAMAGE_SCROLL) {
    vterm_scroll_rect(rect, downward, rightward,
        moverect_internal, erase_internal, screen);

    vterm_screen_flush_damage(screen);

    vterm_scroll_rect(rect, downward, rightward,
        moverect_user, erase_user, screen);

    return 1;
  }

  if(screen->damaged.start_row != -1 &&
     !rect_intersects(&rect, &screen->damaged)) {
    vterm_screen_flush_damage(screen);
  }

  if(screen->pending_scrollrect.start_row == -1) {
    screen->pending_scrollrect = rect;
    screen->pending_scroll_downward  = downward;
    screen->pending_scroll_rightward = rightward;
  }
  else if(rect_equal(&screen->pending_scrollrect, &rect) &&
     ((screen->pending_scroll_downward  == 0 && downward  == 0) ||
      (screen->pending_scroll_rightward == 0 && rightward == 0))) {
    screen->pending_scroll_downward  += downward;
    screen->pending_scroll_rightward += rightward;
  }
  else {
    vterm_screen_flush_damage(screen);

    screen->pending_scrollrect = rect;
    screen->pending_scroll_downward  = downward;
    screen->pending_scroll_rightward = rightward;
  }

  vterm_scroll_rect(rect, downward, rightward,
      moverect_internal, erase_internal, screen);

  if(screen->damaged.start_row == -1)
    return 1;

  if(rect_contains(&rect, &screen->damaged)) {
    /* Scroll region entirely contains the damage; just move it */
    vterm_rect_move(&screen->damaged, -downward, -rightward);
    rect_clip(&screen->damaged, &rect);
  }
  /* There are a number of possible cases here, but lets restrict this to only
   * the common case where we might actually gain some performance by
   * optimising it. Namely, a vertical scroll that neatly cuts the damage
   * region in half.
   */
  else if(rect.start_col <= screen->damaged.start_col &&
          rect.end_col   >= screen->damaged.end_col &&
          rightward == 0) {
    if(screen->damaged.start_row >= rect.start_row &&
       screen->damaged.start_row  < rect.end_row) {
      screen->damaged.start_row -= downward;
      if(screen->damaged.start_row < rect.start_row)
        screen->damaged.start_row = rect.start_row;
      if(screen->damaged.start_row > rect.end_row)
        screen->damaged.start_row = rect.end_row;
    }
    if(screen->damaged.end_row >= rect.start_row &&
       screen->damaged.end_row  < rect.end_row) {
      screen->damaged.end_row -= downward;
      if(screen->damaged.end_row < rect.start_row)
        screen->damaged.end_row = rect.start_row;
      if(screen->damaged.end_row > rect.end_row)
        screen->damaged.end_row = rect.end_row;
    }
  }
  else {
    DEBUG_LOG("TODO: Just flush and redo damaged=" STRFrect " rect=" STRFrect "\n",
        ARGSrect(screen->damaged), ARGSrect(rect));
  }

  return 1;
}

static int movecursor(VTermPos pos, VTermPos oldpos, int visible, void *user)
{
  VTermScreen *screen = user;

  if(screen->callbacks && screen->callbacks->movecursor)
    return (*screen->callbacks->movecursor)(pos, oldpos, visible, screen->cbdata);

  return 0;
}

static int setpenattr(VTermAttr attr, VTermValue *val, void *user)
{
  VTermScreen *screen = user;

  switch(attr) {
  case VTERM_ATTR_BOLD:
    screen->pen.attrs.bold = val->boolean;
    return 1;
  case VTERM_ATTR_UNDERLINE:
    screen->pen.attrs.underline = val->number;
    return 1;
  case VTERM_ATTR_ITALIC:
    screen->pen.attrs.italic = val->boolean;
    return 1;
  case VTERM_ATTR_BLINK:
    screen->pen.attrs.blink = val->boolean;
    return 1;
  case VTERM_ATTR_REVERSE:
    screen->pen.attrs.reverse = val->boolean;
    return 1;
  case VTERM_ATTR_CONCEAL:
    screen->pen.attrs.conceal = val->boolean;
    return 1;
  case VTERM_ATTR_STRIKE:
    screen->pen.attrs.strike = val->boolean;
    return 1;
  case VTERM_ATTR_FONT:
    screen->pen.attrs.font = val->number;
    return 1;
  case VTERM_ATTR_FOREGROUND:
    screen->pen.fg = val->color;
    return 1;
  case VTERM_ATTR_BACKGROUND:
    screen->pen.bg = val->color;
    return 1;
  case VTERM_ATTR_SMALL:
    screen->pen.attrs.small = val->boolean;
    return 1;
  case VTERM_ATTR_BASELINE:
    screen->pen.attrs.baseline = val->number;
    return 1;
  case VTERM_ATTR_FAINT:
    screen->pen.attrs.faint = val->boolean;
    return 1;
  case VTERM_ATTR_OVERLINE:
    screen->pen.attrs.overline = val->boolean;
    return 1;
  case VTERM_ATTR_UNDERLINE_COLOR:
    screen->pen.attrs.underline_color = val->number;
    return 1;

  case VTERM_N_ATTRS:
    return 0;
  }

  return 0;
}

static int settermprop(VTermProp prop, VTermValue *val, void *user)
{
  VTermScreen *screen = user;

  switch(prop) {
  case VTERM_PROP_ALTSCREEN:
    if(val->boolean && !screen->buffers[BUFIDX_ALTSCREEN])
      return 0;

    screen->buffer = val->boolean ? screen->buffers[BUFIDX_ALTSCREEN] : screen->buffers[BUFIDX_PRIMARY];
    /* only send a damage event on disable; because during enable there's an
     * erase that sends a damage anyway
     */
    if(!val->boolean)
      damagescreen(screen);
    break;
  case VTERM_PROP_REVERSE:
    screen->global_reverse = val->boolean;
    damagescreen(screen);
    break;
  default:
    ; /* ignore */
  }

  if(screen->callbacks && screen->callbacks->settermprop)
    return (*screen->callbacks->settermprop)(prop, val, screen->cbdata);

  return 1;
}

static int bell(void *user)
{
  VTermScreen *screen = user;

  if(screen->callbacks && screen->callbacks->bell)
    return (*screen->callbacks->bell)(screen->cbdata);

  return 0;
}

/* How many cells are non-blank
 * Returns the position of the first blank cell in the trailing blank end */
static int line_popcount(const ScreenCell *line, int cols)
{
  int col = cols - 1;
  while(col >= 0 && line[col].chars[0] == 0)
    col--;
  return col + 1;
}

#define REFLOW (screen->reflow)

static void resize_buffer(VTermScreen *screen, int bufidx, int new_rows, int new_cols, bool active, VTermStateFields *statefields)
{
  int old_rows = screen->rows;
  int old_cols = screen->cols;

  ScreenRow *old_buffer = screen->buffers[bufidx];
  VTermLineInfo *old_lineinfo = statefields->lineinfos[bufidx];

  ScreenRow *new_buffer = alloc_buffer(screen, new_rows, new_cols, false);
  VTermLineInfo *new_lineinfo = vterm_allocator_malloc(screen->vt, sizeof(new_lineinfo[0]) * new_rows);

  int old_row = old_rows - 1;
  int new_row = new_rows - 1;

  VTermPos old_cursor = statefields->pos;
  VTermPos new_cursor = { -1, -1 };

#ifdef DEBUG_REFLOW
  fprintf(stderr, "Resizing from %dx%d to %dx%d; cursor was at (%d,%d)\n",
      old_cols, old_rows, new_cols, new_rows, old_cursor.col, old_cursor.row);
#endif

  /* Keep track of the final row that is knonw to be blank, so we know what
   * spare space we have for scrolling into
   */
  int final_blank_row = new_rows;

  while(old_row >= 0) {
    int old_row_end = old_row;
    /* TODO: Stop if dwl or dhl */
    /* The first visible row can continue a line already in scrollback.
     * Its predecessor is outside this buffer. */
    while(REFLOW && old_lineinfo && old_row > 0 && old_lineinfo[old_row].continuation)
      old_row--;
    int old_row_start = old_row;

    int width = 0;
    for(int row = old_row_start; row <= old_row_end; row++) {
      if(REFLOW && row < (old_rows - 1) && old_lineinfo[row + 1].continuation)
        width += old_cols;
      else
        width += line_popcount(old_buffer[row].cells, old_cols);
    }

    if(final_blank_row == (new_row + 1) && width == 0)
      final_blank_row = new_row;

    int new_height = REFLOW
      ? width ? (width + new_cols - 1) / new_cols : 1
      : 1;

    int new_row_end = new_row;
    int new_row_start = new_row - new_height + 1;

    old_row = old_row_start;
    int old_col = 0;

    int spare_rows = new_rows - final_blank_row;

    if(new_row_start < 0 && /* we'd fall off the top */
        spare_rows >= 0 && /* we actually have spare rows */
        (!active || new_cursor.row == -1 || (new_cursor.row - new_row_start) < new_rows))
    {
      /* Attempt to scroll content down into the blank rows at the bottom to
       * make it fit
       */
      int downwards = -new_row_start;
      if(downwards > spare_rows)
        downwards = spare_rows;
      int rowcount = new_rows - downwards;

#ifdef DEBUG_REFLOW
      fprintf(stderr, "  scroll %d rows +%d downwards\n", rowcount, downwards);
#endif

      move_rows(new_buffer, downwards, 0, rowcount);
      memmove(&new_lineinfo[downwards],          &new_lineinfo[0], rowcount            * sizeof(new_lineinfo[0]));

      new_row += downwards;
      new_row_start += downwards;
      new_row_end += downwards;

      if(new_cursor.row >= 0)
        new_cursor.row += downwards;

      final_blank_row += downwards;
    }

#ifdef DEBUG_REFLOW
    fprintf(stderr, "  rows [%d..%d] <- [%d..%d] width=%d\n",
        new_row_start, new_row_end, old_row_start, old_row_end, width);
#endif

    if(new_row_start < 0) {
      /* This entire logical line, including its last physical row, is
       * leaving the screen. Include it in cursor clamping and scrollback. */
      old_row = old_row_end;
      break;
    }

    for(new_row = new_row_start, old_row = old_row_start; new_row <= new_row_end; new_row++) {
      int count = width >= new_cols ? new_cols : width;
      width -= count;

      int new_col = 0;

      while(count) {
        const ScreenCell *src = &old_buffer[old_row].cells[old_col];
        new_buffer[new_row].cells[new_col] = *src;
        if(src->chars[0] == (uint32_t)-1)
          new_buffer[new_row].has_wide = true;

        if(old_cursor.row == old_row && old_cursor.col == old_col)
          new_cursor.row = new_row, new_cursor.col = new_col;

        old_col++;
        if(old_col == old_cols) {
          old_row++;

          if(!REFLOW) {
            new_col++;
            break;
          }
          old_col = 0;
        }

        new_col++;
        count--;
      }

      if(old_cursor.row == old_row && old_cursor.col >= old_col) {
        new_cursor.row = new_row, new_cursor.col = (old_cursor.col - old_col + new_col);
        if(new_cursor.col >= new_cols)
          new_cursor.col = new_cols-1;
      }

      while(new_col < new_cols) {
        clearcell(screen, &new_buffer[new_row].cells[new_col]);
        new_col++;
      }

      new_lineinfo[new_row].continuation = (new_row > new_row_start);
    }

    old_row = old_row_start - 1;
    new_row = new_row_start - 1;
  }

  if(old_cursor.row <= old_row) {
    /* cursor would have moved entirely off the top of the screen; lets just
     * bring it within range */
    new_cursor.row = 0, new_cursor.col = old_cursor.col;
    if(new_cursor.col >= new_cols)
      new_cursor.col = new_cols-1;
  }

  /* We really expect the cursor position to be set by now */
  if(active && (new_cursor.row == -1 || new_cursor.col == -1)) {
    fprintf(stderr, "screen_resize failed to update cursor position\n");
    abort();
  }

  if(old_row >= 0 && bufidx == BUFIDX_PRIMARY) {
    /* Push spare lines to scrollback buffer */
    if(screen->callbacks && screen->callbacks->sb_pushline)
      for(int row = 0; row <= old_row; row++)
        sb_pushline_from_row(screen, row);
    if(active)
      statefields->pos.row -= (old_row + 1);
  }
  if(new_row >= 0 && bufidx == BUFIDX_PRIMARY &&
      screen->callbacks && screen->callbacks->sb_popline) {
    /* Try to backfill rows by popping scrollback buffer */
    while(new_row >= 0) {
      if(!(screen->callbacks->sb_popline(old_cols, screen->sb_buffer, screen->cbdata)))
        break;

      VTermPos pos = { .row = new_row };
      for(pos.col = 0; pos.col < old_cols && pos.col < new_cols; pos.col += screen->sb_buffer[pos.col].width) {
        VTermScreenCell *src = &screen->sb_buffer[pos.col];
        ScreenCell *dst = &new_buffer[pos.row].cells[pos.col];

        for(int i = 0; i < VTERM_MAX_CHARS_PER_CELL; i++) {
          dst->chars[i] = src->chars[i];
          if(i && !src->chars[i])
            break;
        }

        dst->width = 1;
        dst->attrs.bold      = src->attrs.bold;
        dst->attrs.underline = src->attrs.underline;
        dst->attrs.italic    = src->attrs.italic;
        dst->attrs.blink     = src->attrs.blink;
        dst->attrs.reverse   = src->attrs.reverse ^ screen->global_reverse;
        dst->attrs.conceal   = src->attrs.conceal;
        dst->attrs.strike    = src->attrs.strike;
        dst->attrs.font      = src->attrs.font;
        dst->attrs.small     = src->attrs.small;
        dst->attrs.baseline  = src->attrs.baseline;
        dst->attrs.faint     = src->attrs.faint;
        dst->attrs.overline  = src->attrs.overline;
        dst->attrs.underline_color = src->attrs.underline_color;

        dst->fg = src->fg;
        dst->bg = src->bg;
        dst->hyperlink = src->hyperlink;
        if(src->chars[0] == (uint32_t)-1)
          new_buffer[pos.row].has_wide = true;

        if(src->width == 2 && pos.col < (new_cols-1)) {
          new_buffer[pos.row].has_wide = true;
          (dst + 1)->width = 1;
          (dst + 1)->chars[0] = (uint32_t) -1;
          (dst + 1)->chars[1] = 0;
          (dst + 1)->hyperlink = src->hyperlink;
        }
      }
      for( ; pos.col < new_cols; pos.col++)
        clearcell(screen, &new_buffer[pos.row].cells[pos.col]);
      new_row--;

      if(active)
        statefields->pos.row++;
    }
  }
  if(new_row >= 0) {
    /* Scroll new rows back up to the top and fill in blanks at the bottom */
    int moverows = new_rows - new_row - 1;
    move_rows(new_buffer, 0, new_row + 1, moverows);
    memmove(&new_lineinfo[0], &new_lineinfo[new_row + 1], moverows * sizeof(new_lineinfo[0]));

    new_cursor.row -= (new_row + 1);

    for(new_row = moverows; new_row < new_rows; new_row++) {
      for(int col = 0; col < new_cols; col++)
        clearcell(screen, &new_buffer[new_row].cells[col]);
      new_buffer[new_row].has_wide = false;
      new_lineinfo[new_row] = (VTermLineInfo){ 0 };
    }
  }

  free_buffer(screen, old_buffer, old_rows);
  screen->buffers[bufidx] = new_buffer;

  vterm_allocator_free(screen->vt, old_lineinfo);
  statefields->lineinfos[bufidx] = new_lineinfo;

  if(active)
    statefields->pos = new_cursor;

  return;
}

static int resize(int new_rows, int new_cols, VTermStateFields *fields, void *user)
{
  VTermScreen *screen = user;

  int altscreen_active = (screen->buffers[BUFIDX_ALTSCREEN] && screen->buffer == screen->buffers[BUFIDX_ALTSCREEN]);

  int old_rows = screen->rows;
  int old_cols = screen->cols;

  if(new_cols > old_cols) {
    /* Ensure that ->sb_buffer is large enough for a new or and old row */
    if(screen->sb_buffer)
      vterm_allocator_free(screen->vt, screen->sb_buffer);

    screen->sb_buffer = vterm_allocator_malloc(screen->vt, sizeof(VTermScreenCell) * new_cols);
  }

  resize_buffer(screen, 0, new_rows, new_cols, !altscreen_active, fields);
  if(screen->buffers[BUFIDX_ALTSCREEN])
    resize_buffer(screen, 1, new_rows, new_cols, altscreen_active, fields);
  else if(new_rows != old_rows) {
    /* We don't need a full resize of the altscreen because it isn't enabled
     * but we should at least keep the lineinfo the right size */
    vterm_allocator_free(screen->vt, fields->lineinfos[BUFIDX_ALTSCREEN]);

    VTermLineInfo *new_lineinfo = vterm_allocator_malloc(screen->vt, sizeof(new_lineinfo[0]) * new_rows);
    for(int row = 0; row < new_rows; row++)
      new_lineinfo[row] = (VTermLineInfo){ 0 };

    fields->lineinfos[BUFIDX_ALTSCREEN] = new_lineinfo;
  }

  screen->buffer = altscreen_active ? screen->buffers[BUFIDX_ALTSCREEN] : screen->buffers[BUFIDX_PRIMARY];

  screen->rows = new_rows;
  screen->cols = new_cols;

  if(new_cols <= old_cols) {
    if(screen->sb_buffer)
      vterm_allocator_free(screen->vt, screen->sb_buffer);

    screen->sb_buffer = vterm_allocator_malloc(screen->vt, sizeof(VTermScreenCell) * new_cols);
  }

  /* TODO: Maaaaybe we can optimise this if there's no reflow happening */
  damagescreen(screen);

  if(screen->callbacks && screen->callbacks->resize)
    return (*screen->callbacks->resize)(new_rows, new_cols, screen->cbdata);

  return 1;
}

static int setlineinfo(int row, const VTermLineInfo *newinfo, const VTermLineInfo *oldinfo, void *user)
{
  VTermScreen *screen = user;

  if(newinfo->doublewidth != oldinfo->doublewidth ||
     newinfo->doubleheight != oldinfo->doubleheight) {
    for(int col = 0; col < screen->cols; col++) {
      ScreenCell *cell = getcell(screen, row, col);
      cell->attrs.dwl = newinfo->doublewidth;
      cell->attrs.dhl = newinfo->doubleheight;
    }

    VTermRect rect = {
      .start_row = row,
      .end_row   = row + 1,
      .start_col = 0,
      .end_col   = newinfo->doublewidth ? screen->cols / 2 : screen->cols,
    };
    damagerect(screen, rect);

    if(newinfo->doublewidth) {
      rect.start_col = screen->cols / 2;
      rect.end_col   = screen->cols;

      erase_internal(rect, 0, user);
    }
  }

  return 1;
}

static int sb_clear(void *user) {
  VTermScreen *screen = user;

  if(screen->callbacks && screen->callbacks->sb_clear)
    if((*screen->callbacks->sb_clear)(screen->cbdata))
      return 1;

  return 0;
}

static int reset(int hard, void *user)
{
  VTermScreen *screen = user;

  if(screen->callbacks && screen->callbacks->reset)
    return (*screen->callbacks->reset)(hard, screen->cbdata);

  return 0;
}

/* Blank cells keep the tab that passed over them, unless text follows. */
static int tab(VTermPos pos, int columns, void *user)
{
  VTermScreen *screen = user;

  if(columns < 1 || columns > 15)
    return 0;

  for(int col = pos.col; col < screen->cols; col++) {
    const ScreenCell *cell = getcell(screen, pos.row, col);
    if(cell->chars[0] || cell->chars[1])
      return 0;
  }

  getcell(screen, pos.row, pos.col)->chars[1] = columns;
  return 1;
}

static int clear(void *user)
{
  VTermScreen *screen = user;

  if(!screen->keep_cleared || screen->buffer != screen->buffers[BUFIDX_PRIMARY])
    return 0;

  for(int row = screen->rows; row > 0; row--)
    for(int col = 0; col < screen->cols; col++) {
      const ScreenCell *cell = getcell(screen, row - 1, col);
      if(cell->chars[0] || cell->chars[1])
        return row;
    }

  return 0;
}

static int copyrect(VTermPos dest, VTermRect src, void *user)
{
  VTermScreen *screen = user;
  int rows = src.end_row - src.start_row, cols = src.end_col - src.start_col;

  for(int i = 0; i < rows; i++) {
    int at = dest.row > src.start_row ? rows - 1 - i : i;
    ScreenCell *to = getcell(screen, dest.row + at, dest.col);

    memmove(to, getcell(screen, src.start_row + at, src.start_col), cols * sizeof(ScreenCell));
    if(screen->buffer[src.start_row + at].has_wide)
      screen->buffer[dest.row + at].has_wide = true;
    // No half of a wide glyph may join a cell outside
    if(to->chars[0] == (uint32_t)-1)
      to->chars[0] = 0;
    if(dest.col + cols < screen->cols && to[cols].chars[0] == (uint32_t)-1)
      to[cols].chars[0] = 0;
  }

  damagerect(screen, (VTermRect){
    .start_row = dest.row, .end_row = dest.row + rows,
    .start_col = dest.col, .end_col = dest.col + cols,
  });
  return 1;
}

static VTermStateCallbacks state_cbs = {
  .putglyph    = &putglyph,
  .movecursor  = &movecursor,
  .scrollrect  = &scrollrect,
  .erase       = &erase,
  .setpenattr  = &setpenattr,
  .settermprop = &settermprop,
  .bell        = &bell,
  .resize      = &resize,
  .setlineinfo = &setlineinfo,
  .sb_clear    = &sb_clear,
  .reset       = &reset,
  .tab         = &tab,
  .copyrect    = &copyrect,
  .clear       = &clear,
};

static bool can_batch_lines(const VTermScreen *screen, const VTermState *state)
{
  return screen->scroll_batch && screen->damage_merge == VTERM_DAMAGE_ROW &&
         screen->buffer == screen->buffers[BUFIDX_PRIMARY] &&
         !state->mode.insert && !state->at_phantom && state->cols >= 2 &&
         !state->scrollregion_top && SCROLLREGION_BOTTOM(state) == state->rows &&
         !SCROLLREGION_LEFT(state) && SCROLLREGION_RIGHT(state) == state->cols &&
         !state->lineinfo[state->pos.row].doublewidth && !state->lineinfo[state->pos.row].doubleheight;
}

static ScreenCell line_pen(const VTermScreen *screen, const VTermState *state)
{
  ScreenCell pen = screen->pen;
  pen.attrs.protected_cell = state->protected_cell;
  pen.attrs.dwl = pen.attrs.dhl = 0;
  pen.hyperlink = state->hyperlink.current;
  return pen;
}

bool vterm_screen_get_scroll_cells(const VTermScreen *screen, VTermScreenCell *printed, VTermScreenCell *blank)
{
  const VTermState *state = screen->state;
  const VTerm *vt = screen->vt;
  if(!printed || !blank || state->callbacks != &state_cbs || screen->global_reverse ||
     screen->rows < 2 || state->pos.row != screen->rows - 1 || state->pos.col != 0 ||
     vt->parser.state != NORMAL || vt->parser.in_esc || !vt->mode.utf8 || state->gsingle_set ||
     state->encoding[state->gl_set].enc != state->encoding_utf8.enc ||
     vterm_utf8_pending(&state->encoding_utf8) || !can_batch_lines(screen, state))
    return false;

  *printed = line_pen(screen, state);
  *blank = erased_cell(screen);
  return true;
}

/* A run of complete, unwrapped lines at the bottom margin has a single
 * net scroll. Keep at least one original row: the first line overwrites
 * the current row and must preserve its suffix, including any wide tail.
 * The normal scroll code owns history, line info and the newly erased rows. */
INTERNAL size_t vterm_screen_put_lines(VTermState *state, const char *bytes, size_t len)
{
  if(state->callbacks != &state_cbs)
    return 0;
  VTermScreen *screen = state->cbdata;
  if(!can_batch_lines(screen, state))
    return 0;

  int widths[64];
  int lines = 0;
  size_t used = 0;
  while(lines < 64 && lines < screen->rows - 1 && len - used >= 3) {
    int n = 0;
    while(n < screen->cols && (size_t)n < len - used) {
      unsigned char c = bytes[used + n];
      if(c < 0x20 || c > 0x7e)
        break;
      n++;
    }
    if(!n || len - used - n < 2 || bytes[used + n] != '\r' || bytes[used + n + 1] != '\n')
      break;
    widths[lines++] = n;
    used += (size_t)n + 2;
  }
  if(lines < 2)
    return 0;

  vterm_state_scroll_lines(state, lines);
  int top = screen->rows - lines - 1;
  ScreenCell pen = line_pen(screen, state);
  const char *text = bytes;
  for(int i = 0; i < lines; i++) {
    int width = widths[i];
    ScreenCell *cells = screen->buffer[top + i].cells;
    cells[0] = pen;
    repeat_cell(cells, width);
    for(int col = 0; col < width; col++)
      cells[col].chars[0] = text[col];
    if(!i && width < screen->cols && cells[width].chars[0] == (uint32_t)-1)
      clearcell(screen, cells + width);
    text += width + 2;
  }
  /* REP and combining characters can arrive in the next input packet. */
  state->combine_chars[0] = bytes[used - 3];
  state->combine_chars[1] = 0;
  state->combine_width = 1;
  state->combine_pos = (VTermPos){ state->pos.row, widths[lines - 1] - 1 };
  state->combine_hyperlink = state->hyperlink.current;
  damagerect(screen, (VTermRect){ top, screen->rows, 0, screen->cols });
  return used;
}

/* A row damage consumer sees one rectangle for a consecutive run. The
 * state machine still records the last glyph and advances the cursor. */
INTERNAL int vterm_screen_put_ascii(VTermState *state, const uint32_t *text, int count)
{
  if(state->callbacks != &state_cbs)
    return 0;

  VTermScreen *screen = state->cbdata;
  int row = state->pos.row;
  int col = state->pos.col;
  if(screen->damage_merge != VTERM_DAMAGE_ROW ||
     (screen->damaged.start_row != -1 && screen->damaged.start_row != row))
    return 0;

  for(int i = 0; i < count; i++) {
    if(text[i] < 0x20 || text[i] > 0x7e) {
      /* Let the glyph path combine the last base character with its marks. */
      if(i < 5)
        return 0;
      count = i - 1;
      break;
    }
  }

  ScreenCell *first = getcell(screen, row, col);
  if(!first || count > screen->cols - col)
    return 0;

  *first = screen->pen;
  first->attrs.protected_cell = state->protected_cell;
  first->attrs.dwl = state->lineinfo[row].doublewidth;
  first->attrs.dhl = state->lineinfo[row].doubleheight;
  first->hyperlink = state->hyperlink.current;
  repeat_cell(first, count);
  for(int i = 0; i < count; i++)
    first[i].chars[0] = text[i];

  int end = col + count;
  if(end < screen->cols && first[count].chars[0] == (uint32_t)-1) {
    clearcell(screen, first + count);
    end++;
  }
  damagerect(screen, (VTermRect){ row, row + 1, col, end });
  return count;
}

static VTermScreen *screen_new(VTerm *vt)
{
  VTermState *state = vterm_obtain_state(vt);
  if(!state)
    return NULL;

  VTermScreen *screen = vterm_allocator_malloc(vt, sizeof(VTermScreen));
  int rows, cols;

  vterm_get_size(vt, &rows, &cols);

  screen->vt = vt;
  screen->state = state;

  screen->damage_merge = VTERM_DAMAGE_CELL;
  screen->damaged.start_row = -1;
  screen->pending_scrollrect.start_row = -1;

  screen->rows = rows;
  screen->cols = cols;

  screen->pen.width = 1;
  screen->global_reverse = false;
  screen->reflow = false;
  screen->scroll_batch = false;

  screen->callbacks = NULL;
  screen->cbdata    = NULL;

  screen->buffers[BUFIDX_PRIMARY] = alloc_buffer(screen, rows, cols, true);

  if(!screen->buffers[BUFIDX_PRIMARY]) {
    vterm_allocator_free(vt, screen);
    return NULL;
  }
  screen->buffer = screen->buffers[BUFIDX_PRIMARY];

  screen->sb_buffer = vterm_allocator_malloc(screen->vt, sizeof(VTermScreenCell) * cols);

  vterm_state_set_callbacks(screen->state, &state_cbs, screen);

  return screen;
}

INTERNAL void vterm_screen_free(VTermScreen *screen)
{
  free_buffer(screen, screen->buffers[BUFIDX_PRIMARY], screen->rows);
  if(screen->buffers[BUFIDX_ALTSCREEN])
    free_buffer(screen, screen->buffers[BUFIDX_ALTSCREEN], screen->rows);

  vterm_allocator_free(screen->vt, screen->sb_buffer);

  vterm_allocator_free(screen->vt, screen);
}

void vterm_screen_reset(VTermScreen *screen, int hard)
{
  screen->damaged.start_row = -1;
  screen->pending_scrollrect.start_row = -1;
  vterm_state_reset(screen->state, hard);
  vterm_screen_flush_damage(screen);
}

static size_t _get_chars(const VTermScreen *screen, const int utf8, void *buffer, size_t len, const VTermRect rect)
{
  size_t outpos = 0;
  int padding = 0;

#define PUT(c)                                             \
  if(utf8) {                                               \
    size_t thislen = utf8_seqlen(c);                       \
    if(buffer && outpos + thislen <= len)                  \
      outpos += fill_utf8((c), (char *)buffer + outpos);   \
    else                                                   \
      outpos += thislen;                                   \
  }                                                        \
  else {                                                   \
    if(buffer && outpos + 1 <= len)                        \
      ((uint32_t*)buffer)[outpos++] = (c);                 \
    else                                                   \
      outpos++;                                            \
  }

  for(int row = rect.start_row; row < rect.end_row; row++) {
    for(int col = rect.start_col; col < rect.end_col; col++) {
      ScreenCell *cell = getcell(screen, row, col);

      if(cell->chars[0] == 0)
        // Erased cell, might need a space
        padding++;
      else if(cell->chars[0] == (uint32_t)-1)
        // Gap behind a double-width char, do nothing
        ;
      else {
        while(padding) {
          PUT(UNICODE_SPACE);
          padding--;
        }
        for(int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell->chars[i]; i++) {
          PUT(cell->chars[i]);
        }
      }
    }

    if(row < rect.end_row - 1) {
      PUT(UNICODE_LINEFEED);
      padding = 0;
    }
  }

  return outpos;
}

size_t vterm_screen_get_chars(const VTermScreen *screen, uint32_t *chars, size_t len, const VTermRect rect)
{
  return _get_chars(screen, 0, chars, len, rect);
}

size_t vterm_screen_get_text(const VTermScreen *screen, char *str, size_t len, const VTermRect rect)
{
  return _get_chars(screen, 1, str, len, rect);
}

/* Copy internal to external representation of a screen cell */
int vterm_screen_get_cell(const VTermScreen *screen, VTermPos pos, VTermScreenCell *cell)
{
  ScreenCell *intcell = getcell(screen, pos.row, pos.col);
  if(!intcell)
    return 0;

  *cell = *intcell;
  resolve_cell(screen, intcell, pos.col, cell);
  return 1;
}

int vterm_screen_is_eol(const VTermScreen *screen, VTermPos pos)
{
  /* This cell is EOL if this and every cell to the right is black */
  for(; pos.col < screen->cols; pos.col++) {
    ScreenCell *cell = getcell(screen, pos.row, pos.col);
    if(cell->chars[0] != 0)
      return 0;
  }

  return 1;
}

VTermScreen *vterm_obtain_screen(VTerm *vt)
{
  if(vt->screen)
    return vt->screen;

  VTermScreen *screen = screen_new(vt);
  vt->screen = screen;

  return screen;
}

void vterm_screen_enable_scroll_batch(VTermScreen *screen, bool enable)
{
  screen->scroll_batch = enable;
}

void vterm_screen_keep_cleared(VTermScreen *screen, bool keep)
{
  screen->keep_cleared = keep;
}

void vterm_screen_enable_reflow(VTermScreen *screen, bool reflow)
{
  screen->reflow = reflow;
}

#undef vterm_screen_set_reflow
void vterm_screen_set_reflow(VTermScreen *screen, bool reflow)
{
  vterm_screen_enable_reflow(screen, reflow);
}

void vterm_screen_enable_altscreen(VTermScreen *screen, int altscreen)
{
  if(!screen->buffers[BUFIDX_ALTSCREEN] && altscreen) {
    int rows, cols;
    vterm_get_size(screen->vt, &rows, &cols);

    screen->buffers[BUFIDX_ALTSCREEN] = alloc_buffer(screen, rows, cols, true);
  }
}

void vterm_screen_set_callbacks(VTermScreen *screen, const VTermScreenCallbacks *callbacks, void *user)
{
  screen->callbacks = callbacks;
  screen->cbdata = user;
}

void *vterm_screen_get_cbdata(VTermScreen *screen)
{
  return screen->cbdata;
}

void vterm_screen_set_unrecognised_fallbacks(VTermScreen *screen, const VTermStateFallbacks *fallbacks, void *user)
{
  vterm_state_set_unrecognised_fallbacks(screen->state, fallbacks, user);
}

void *vterm_screen_get_unrecognised_fbdata(VTermScreen *screen)
{
  return vterm_state_get_unrecognised_fbdata(screen->state);
}

void vterm_screen_flush_damage(VTermScreen *screen)
{
  if(screen->pending_scrollrect.start_row != -1) {
    vterm_scroll_rect(screen->pending_scrollrect, screen->pending_scroll_downward, screen->pending_scroll_rightward,
        moverect_user, erase_user, screen);

    screen->pending_scrollrect.start_row = -1;
  }

  if(screen->damaged.start_row != -1) {
    if(screen->callbacks && screen->callbacks->damage)
      (*screen->callbacks->damage)(screen->damaged, screen->cbdata);

    screen->damaged.start_row = -1;
  }
}

void vterm_screen_set_damage_merge(VTermScreen *screen, VTermDamageSize size)
{
  vterm_screen_flush_damage(screen);
  screen->damage_merge = size;
}

static int attrs_differ(VTermAttrMask attrs, ScreenCell *a, ScreenCell *b)
{
  if((attrs & VTERM_ATTR_BOLD_MASK)       && (a->attrs.bold != b->attrs.bold))
    return 1;
  if((attrs & VTERM_ATTR_UNDERLINE_MASK)  && (a->attrs.underline != b->attrs.underline))
    return 1;
  if((attrs & VTERM_ATTR_ITALIC_MASK)     && (a->attrs.italic != b->attrs.italic))
    return 1;
  if((attrs & VTERM_ATTR_BLINK_MASK)      && (a->attrs.blink != b->attrs.blink))
    return 1;
  if((attrs & VTERM_ATTR_REVERSE_MASK)    && (a->attrs.reverse != b->attrs.reverse))
    return 1;
  if((attrs & VTERM_ATTR_CONCEAL_MASK)    && (a->attrs.conceal != b->attrs.conceal))
    return 1;
  if((attrs & VTERM_ATTR_STRIKE_MASK)     && (a->attrs.strike != b->attrs.strike))
    return 1;
  if((attrs & VTERM_ATTR_FONT_MASK)       && (a->attrs.font != b->attrs.font))
    return 1;
  if((attrs & VTERM_ATTR_FOREGROUND_MASK) && !vterm_color_is_equal(&a->fg, &b->fg))
    return 1;
  if((attrs & VTERM_ATTR_BACKGROUND_MASK) && !vterm_color_is_equal(&a->bg, &b->bg))
    return 1;
  if((attrs & VTERM_ATTR_SMALL_MASK)    && (a->attrs.small != b->attrs.small))
    return 1;
  if((attrs & VTERM_ATTR_BASELINE_MASK)    && (a->attrs.baseline != b->attrs.baseline))
    return 1;
  if((attrs & VTERM_ATTR_FAINT_MASK)       && (a->attrs.faint != b->attrs.faint))
    return 1;
  if((attrs & VTERM_ATTR_OVERLINE_MASK)    && (a->attrs.overline != b->attrs.overline))
    return 1;
  if((attrs & VTERM_ATTR_UNDERLINE_COLOR_MASK) && (a->attrs.underline_color != b->attrs.underline_color))
    return 1;

  return 0;
}

int vterm_screen_get_attrs_extent(const VTermScreen *screen, VTermRect *extent, VTermPos pos, VTermAttrMask attrs)
{
  ScreenCell *target = getcell(screen, pos.row, pos.col);

  // TODO: bounds check
  extent->start_row = pos.row;
  extent->end_row   = pos.row + 1;

  if(extent->start_col < 0)
    extent->start_col = 0;
  if(extent->end_col < 0)
    extent->end_col = screen->cols;

  int col;

  for(col = pos.col - 1; col >= extent->start_col; col--)
    if(attrs_differ(attrs, target, getcell(screen, pos.row, col)))
      break;
  extent->start_col = col + 1;

  for(col = pos.col + 1; col < extent->end_col; col++)
    if(attrs_differ(attrs, target, getcell(screen, pos.row, col)))
      break;
  extent->end_col = col - 1;

  return 1;
}

void vterm_screen_convert_color_to_rgb(const VTermScreen *screen, VTermColor *col)
{
  vterm_state_convert_color_to_rgb(screen->state, col);
}

static void reset_default_colours(VTermScreen *screen, ScreenRow *buffer)
{
  for(int row = 0; row <= screen->rows - 1; row++)
    for(int col = 0; col <= screen->cols - 1; col++) {
      ScreenCell *cell = &buffer[row].cells[col];
      if(VTERM_COLOR_IS_DEFAULT_FG(&cell->fg))
        cell->fg = screen->pen.fg;
      if(VTERM_COLOR_IS_DEFAULT_BG(&cell->bg))
        cell->bg = screen->pen.bg;
    }
}

void vterm_screen_set_default_colors(VTermScreen *screen, const VTermColor *default_fg, const VTermColor *default_bg)
{
  vterm_state_set_default_colors(screen->state, default_fg, default_bg);

  if(default_fg && VTERM_COLOR_IS_DEFAULT_FG(&screen->pen.fg)) {
    screen->pen.fg = *default_fg;
    screen->pen.fg.type = (screen->pen.fg.type & ~VTERM_COLOR_DEFAULT_MASK)
                        | VTERM_COLOR_DEFAULT_FG;
  }

  if(default_bg && VTERM_COLOR_IS_DEFAULT_BG(&screen->pen.bg)) {
    screen->pen.bg = *default_bg;
    screen->pen.bg.type = (screen->pen.bg.type & ~VTERM_COLOR_DEFAULT_MASK)
                        | VTERM_COLOR_DEFAULT_BG;
  }

  reset_default_colours(screen, screen->buffers[0]);
  if(screen->buffers[1])
    reset_default_colours(screen, screen->buffers[1]);
}
