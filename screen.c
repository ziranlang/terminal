#include "terminal.h"

#include <stdlib.h>
#include <string.h>

__attribute__((weak)) const char *platform_clipboard_read_sync(void);

static TerminalLine *history_line(Terminal *term, int index) {
  return &term->history[((size_t)term->history_start + index) % term->history_capacity];
}

static int clear_history(void *user) {
  Terminal *term = user;
  for (int i = 0; i < term->history_count; i++) {
    g_free(history_line(term, i)->cells);
  }
  term->history_start = term->history_count = term->offset = 0;
  term->selected = term->selecting = false;
  term->dirty = true;
  return 1;
}

static void resize_history(Terminal *term, int capacity) {
  int dropped = MAX(0, term->history_count - capacity);
  TerminalLine *replacement = g_new(TerminalLine, capacity);
  for (int i = 0; i < dropped; i++) {
    g_free(history_line(term, i)->cells);
  }
  for (int i = dropped; i < term->history_count; i++) {
    replacement[i - dropped] = *history_line(term, i);
  }
  g_free(term->history);
  term->history = replacement;
  term->history_capacity = capacity;
  term->history_count -= dropped;
  term->history_start = 0;
  term->offset = MIN(term->offset, term->history_count);
}

void terminal_history_limit(Terminal *term, int limit) {
  // A negative profile limit keeps all rows that fit the screen's index type.
  if (limit < 0) {
    limit = G_MAXINT - TERMINAL_MAX_ROWS;
  }
  if (limit == term->history_limit) {
    return;
  }
  term->history_limit = limit;
  if (term->history_capacity > limit) {
    resize_history(term, limit);
  }
  term->dirty = true;
}

static int push_line(int columns, const VTermScreenCell *cells, void *user) {
  Terminal *term = user;
  if (term->alternate) {
    return 0;
  }
  if (term->selected || term->selecting) {
    term->anchor.row--;
    term->caret.row--;
  }
  if (!term->history_limit) {
    return 0;
  }
  if (term->history_count == term->history_limit) {
    g_free(history_line(term, 0)->cells);
    term->history_start = (term->history_start + 1) % term->history_capacity;
    term->history_count--;
  }
  if (term->history_count == term->history_capacity) {
    gint64 larger = MAX(64, (gint64)term->history_capacity * 2);
    resize_history(term, MIN(term->history_limit, larger));
  }
  bool wrapped =
      term->pushed_rows < term->rows && term->line_continuation[term->pushed_rows];
  term->pushed_rows++;
  *history_line(term, term->history_count++) =
      (TerminalLine){g_memdup2(cells, columns * sizeof *cells), columns, wrapped};
  if (term->offset) {
    term->offset = MIN(term->offset + 1, term->history_count);
  }
  return 1;
}

static int pop_line(int columns, VTermScreenCell *cells, void *user) {
  Terminal *term = user;
  if (term->alternate || !term->history_count) {
    return 0;
  }
  TerminalLine *line = history_line(term, --term->history_count);
  int width = MIN(line->columns, columns);
  memcpy(cells, line->cells, width * sizeof *cells);
  for (int i = width; i < columns; i++) {
    cells[i] = (VTermScreenCell){.width = 1};
    vterm_state_get_default_colors(term->state, &cells[i].fg, &cells[i].bg);
  }
  if (width > 0 && cells[width - 1].width == 2) {
    cells[width - 1].width = 1;
  }
  g_free(line->cells);
  term->offset = MIN(term->offset, term->history_count);
  return 1;
}

// libvterm 0.3.3 moves the line metadata before calling sb_pushline.
// Keep the continuation bits from before the move until it has pushed the rows.
static void remember_lines(Terminal *term, int start, int end) {
  for (int row = start; row < MIN(end, term->rows); row++) {
    term->line_continuation[row] =
        vterm_state_get_lineinfo(term->state, row)->continuation;
  }
}

static int damage(VTermRect rect, void *user) {
  Terminal *term = user;
  if (!term->alternate && !term->resizing) {
    remember_lines(term, rect.start_row,
                   rect.end_row + (rect.end_col == term->columns));
  }
  term->dirty = true;
  return 1;
}

static int move_rect(VTermRect dest, VTermRect src, void *user) {
  (void)src;
  Terminal *term = user;
  term->pushed_rows = 0;
  return damage(dest, user);
}

static int move_cursor(VTermPos pos, VTermPos previous, int visible, void *user) {
  (void)previous;
  Terminal *term = user;
  term->cursor = pos;
  term->cursor_visible = visible;
  term->dirty = true;
  return 1;
}

static int property(VTermProp prop, VTermValue *value, void *user) {
  Terminal *term = user;
  switch (prop) {
  case VTERM_PROP_CURSORVISIBLE:
    term->cursor_visible = value->boolean;
    break;
  case VTERM_PROP_CURSORBLINK:
    term->cursor_blink = value->boolean;
    break;
  case VTERM_PROP_CURSORSHAPE:
    term->cursor_shape = value->number;
    break;
  case VTERM_PROP_ALTSCREEN:
    term->alternate = value->boolean;
    term->offset = 0;
    term->selected = term->selecting = false;
    break;
  case VTERM_PROP_MOUSE:
    term->mouse_mode = value->number;
    break;
  case VTERM_PROP_TITLE: {
    VTermStringFragment part = value->string;
    if (part.initial) {
      term->title_length = 0;
    }
    size_t take = MIN(part.len, sizeof term->title - term->title_length - 1);
    if (take) {
      memcpy(term->title + term->title_length, part.str, take);
    }
    term->title_length += take;
    term->title[term->title_length] = 0;
    break;
  }
  default:
    break;
  }
  term->dirty = true;
  return 1;
}

static void reply(const char *bytes, size_t length, void *user) {
  terminal_queue(user, bytes, length);
}

static int osc_selection_set(VTermSelectionMask mask, VTermStringFragment part,
                             void *user) {
  Terminal *term = user;
  if (!(mask & (VTERM_SELECTION_CLIPBOARD | VTERM_SELECTION_SELECT))) {
    return 0;
  }
  if (part.initial) {
    g_string_truncate(term->clipboard_input, 0);
  }
  if (part.len && term->clipboard_input->len <= 1024 * 1024) {
    g_string_append_len(term->clipboard_input, part.str, part.len);
  }
  if (part.final && term->clipboard_input->len <= 1024 * 1024) {
    g_free(term->clipboard_write);
    term->clipboard_write =
        g_utf8_make_valid(term->clipboard_input->str, term->clipboard_input->len);
  }
  return 1;
}

static int osc_selection_query(VTermSelectionMask mask, void *user) {
  Terminal *term = user;
  const char *clipboard = term->clipboard_write;
  if (!clipboard && platform_clipboard_read_sync) {
    clipboard = platform_clipboard_read_sync();
  }
  if (!clipboard) {
    clipboard = "";
  }
  char target = 'c';
  if (!(mask & VTERM_SELECTION_CLIPBOARD)) {
    if (mask & VTERM_SELECTION_PRIMARY) {
      target = 'p';
    } else if (mask & VTERM_SELECTION_SECONDARY) {
      target = 'q';
    } else if (mask & VTERM_SELECTION_SELECT) {
      target = 's';
    }
  }
  size_t length = strlen(clipboard);
  gchar *encoded =
      g_base64_encode((const guchar *)clipboard, length <= 1024 * 1024 ? length : 0);
  gchar *response = g_strdup_printf("\033]52;%c;%s\033\\", target, encoded);
  terminal_queue(term, response, strlen(response));
  g_free(response);
  g_free(encoded);
  return 1;
}

static uint32_t register_hyperlink(const char *uri, size_t length, void *user) {
  Terminal *term = user;
  if (!g_utf8_validate(uri, length, NULL)) {
    return 0;
  }
  for (guint i = 0; i < term->hyperlinks->len; i++) {
    const char *existing = g_ptr_array_index(term->hyperlinks, i);
    if (strlen(existing) == length && !memcmp(existing, uri, length)) {
      return i + 1;
    }
  }
  if (term->hyperlinks->len >= 128) {
    return 0;
  }
  char *link = g_strndup(uri, length);
  if (!g_uri_peek_scheme(link)) {
    g_free(link);
    return 0;
  }
  g_ptr_array_add(term->hyperlinks, link);
  return term->hyperlinks->len;
}

static const VTermScreenCallbacks screen_callbacks = {
    .damage = damage,
    .moverect = move_rect,
    .movecursor = move_cursor,
    .settermprop = property,
    .sb_pushline = push_line,
    .sb_popline = pop_line,
    .sb_clear = clear_history,
};
static const VTermSelectionCallbacks selection_callbacks = {
    .set = osc_selection_set,
    .query = osc_selection_query,
};

bool terminal_open(Terminal *term, const char *shell, const char *cwd,
                   const char *command, int history) {
  term->fd = term->status = -1;
  term->rows = 24;
  term->columns = 80;
  term->output = g_byte_array_new();
  term->clipboard_input = g_string_new(NULL);
  term->hyperlinks = g_ptr_array_new_with_free_func(g_free);
  term->vt = vterm_new(term->rows, term->columns);
  if (!term->vt) {
    return false;
  }
  term->state = vterm_obtain_state(term->vt);
  term->screen = vterm_obtain_screen(term->vt);
  terminal_history_limit(term, history);
  vterm_set_utf8(term->vt, 1);
  vterm_output_set_callback(term->vt, reply, term);
  vterm_screen_set_callbacks(term->screen, &screen_callbacks, term);
  vterm_state_set_selection_callbacks(term->state, &selection_callbacks, term, NULL,
                                      4096);
  vterm_state_set_hyperlink_callback(term->state, register_hyperlink, term);
  vterm_screen_enable_altscreen(term->screen, 1);
  vterm_screen_enable_reflow(term->screen, true);
  vterm_screen_set_damage_merge(term->screen, VTERM_DAMAGE_CELL);
  vterm_screen_reset(term->screen, 1);
  term->cursor_shape = 0;
  return terminal_spawn(term, shell, cwd, command);
}

void terminal_screen_resize(Terminal *term, int rows, int columns) {
  term->resizing = true;
  vterm_set_size(term->vt, rows, columns);
  term->rows = rows;
  term->columns = columns;
  term->pushed_rows = 0;
  term->resizing = false;
  if (!term->alternate) {
    remember_lines(term, 0, rows);
  }
}

void terminal_close(Terminal *term) {
  terminal_stop(term);
  if (term->vt) {
    vterm_free(term->vt);
  }
  clear_history(term);
  g_free(term->history);
  g_free(term->font);
  g_free(term->cwd);
  g_free(term->pixels);
  g_free(term->clipboard_write);
  g_string_free(term->clipboard_input, TRUE);
  g_ptr_array_unref(term->hyperlinks);
  g_byte_array_unref(term->output);
  g_free(term);
}

void terminal_scroll(Terminal *term, int rows) {
  int next =
      CLAMP((gint64)term->offset + rows, 0, term->alternate ? 0 : term->history_count);
  if (next != term->offset) {
    term->offset = next;
    term->dirty = true;
  }
}

void terminal_cell(Terminal *term, TerminalPoint point, VTermScreenCell *cell) {
  if (point.row >= 0 && point.row < term->rows && point.column < term->columns) {
    *cell = (VTermScreenCell){0};
    vterm_screen_get_cell(term->screen, (VTermPos){point.row, point.column}, cell);
    return;
  }
  if (point.row < 0 && point.row >= -term->history_count) {
    TerminalLine *line = history_line(term, term->history_count + point.row);
    if (point.column < line->columns) {
      *cell = line->cells[point.column];
      return;
    }
  }
  *cell = (VTermScreenCell){.width = 1};
  vterm_state_get_default_colors(term->state, &cell->fg, &cell->bg);
  cell->fg.type |= VTERM_COLOR_DEFAULT_FG;
  cell->bg.type |= VTERM_COLOR_DEFAULT_BG;
}

static bool before(TerminalPoint a, TerminalPoint b) {
  return a.row < b.row || (a.row == b.row && a.column < b.column);
}

static void ordered(Terminal *term, TerminalPoint *first, TerminalPoint *last) {
  bool forward = before(term->anchor, term->caret);
  *first = forward ? term->anchor : term->caret;
  *last = forward ? term->caret : term->anchor;
}

bool terminal_is_selected(Terminal *term, TerminalPoint p) {
  if (!term->selected) {
    return false;
  }
  TerminalPoint first, last;
  ordered(term, &first, &last);
  return !before(p, first) && !before(last, p);
}

static int row_width(Terminal *term, int row);
static bool continued(Terminal *term, int row);

static int word_class(Terminal *term, int row, int column) {
  VTermScreenCell cell;
  terminal_cell(term, (TerminalPoint){row, column}, &cell);
  gunichar c = cell.chars[0];
  if (!c || g_unichar_isspace(c)) {
    return 0;
  }
  return g_unichar_isalnum(c) || c == '_' || c == UINT32_MAX ? 1 : 2;
}

void terminal_select(Terminal *term, int x, int y, int mode) {
  if (mode == 4) {
    term->dirty |= term->selected;
    term->selected = term->selecting = false;
    return;
  }
  if (!term->cell_width || !term->cell_height || (mode == 1 && !term->selecting)) {
    return;
  }
  TerminalPoint point = {CLAMP((y - 4) / term->cell_height, 0, term->rows - 1) -
                             term->offset,
                         CLAMP((x - 6) / term->cell_width, 0, term->columns - 1)};
  if (mode == 0) {
    term->selecting = true;
    term->selected = false;
    term->anchor = term->caret = point;
  } else if (mode == 3) {
    term->anchor = (TerminalPoint){term->alternate ? 0 : -term->history_count, 0};
    term->caret = (TerminalPoint){term->rows - 1, term->columns - 1};
    term->selected = true;
    term->selecting = false;
  } else if (mode == 6 || mode == 7) {
    int width = row_width(term, point.row);
    if (mode == 6) {
      int first = MIN(point.column, width - 1), last = first;
      int category = word_class(term, point.row, first);
      while (first > 0 && word_class(term, point.row, first - 1) == category) {
        first--;
      }
      while (last + 1 < width && word_class(term, point.row, last + 1) == category) {
        last++;
      }
      term->anchor = (TerminalPoint){point.row, first};
      term->caret = (TerminalPoint){point.row, last};
    } else {
      int start = point.row, end = point.row;
      int oldest = term->alternate ? 0 : -term->history_count;
      while (start > oldest && continued(term, start)) {
        start--;
      }
      while (end + 1 < term->rows && continued(term, end + 1)) {
        end++;
      }
      term->anchor = (TerminalPoint){start, 0};
      term->caret = (TerminalPoint){end, row_width(term, end) - 1};
    }
    term->selected = true;
    term->selecting = false;
  } else if (term->selecting) {
    term->caret = point;
    term->selected = before(term->anchor, point) || before(point, term->anchor);
    term->selecting = mode == 1;
  }
  term->dirty = true;
}

static int row_width(Terminal *term, int row) {
  return row < 0 ? history_line(term, term->history_count + row)->columns
                 : term->columns;
}

static bool continued(Terminal *term, int row) {
  if (row < 0) {
    return history_line(term, term->history_count + row)->wrapped;
  }
  const VTermLineInfo *info = vterm_state_get_lineinfo(term->state, row);
  return info && info->continuation;
}

static void append_cell(GString *text, const VTermScreenCell *cell) {
  if (cell->chars[0] == UINT32_MAX) {
    return;
  }
  if (!cell->chars[0]) {
    g_string_append_c(text, ' ');
  }
  for (size_t i = 0; i < G_N_ELEMENTS(cell->chars) && cell->chars[i]; i++) {
    g_string_append_unichar(text, cell->chars[i]);
  }
}

static bool previous_link_cell(Terminal *term, TerminalPoint *point) {
  if (point->column > 0) {
    point->column--;
    return true;
  }
  if (point->row <= (term->alternate ? 0 : -term->history_count) ||
      !continued(term, point->row)) {
    return false;
  }
  point->column = row_width(term, --point->row) - 1;
  return true;
}

static bool next_link_cell(Terminal *term, TerminalPoint *point) {
  if (point->column + 1 < row_width(term, point->row)) {
    point->column++;
    return true;
  }
  if (point->row + 1 == term->rows || !continued(term, point->row + 1)) {
    return false;
  }
  point->row++;
  point->column = 0;
  return true;
}

static bool link_token_cell(Terminal *term, TerminalPoint point,
                            VTermScreenCell *cell) {
  terminal_cell(term, point, cell);
  gunichar ch = cell->chars[0];
  return ch > ' ' && (ch == UINT32_MAX || !g_unichar_isspace(ch));
}

static bool email_byte(char ch) {
  return g_ascii_isalnum(ch) || (ch && strchr("._%+-", ch));
}

static char *email_target(const char *token, size_t pointer) {
  if (!email_byte(token[pointer]) && token[pointer] != '@') {
    return NULL;
  }
  const char *begin = token + pointer, *end = begin + 1;
  while (begin > token && email_byte(begin[-1])) {
    begin--;
  }
  while (email_byte(*end)) {
    end++;
  }
  const char *at = NULL;
  if (begin > token && begin[-1] == '@') {
    at = --begin;
    while (begin > token && email_byte(begin[-1])) {
      begin--;
    }
  } else if (*end == '@') {
    at = end++;
    while (email_byte(*end)) {
      end++;
    }
  } else if (token[pointer] == '@') {
    at = token + pointer;
  }
  if (!at || at <= begin || at + 1 >= end || end[-1] == '.' ||
      !memchr(at + 1, '.', end - at - 1)) {
    return NULL;
  }
  return g_strdup_printf("mailto:%.*s", (int)(end - begin), begin);
}

static char *text_link_target(const char *token, size_t pointer) {
  const char *start = NULL;
  size_t scheme_length = 0;
  for (size_t index = 0; index <= pointer; index++) {
    const char *candidate = token + index;
    if (g_str_has_prefix(candidate, "https://")) {
      scheme_length = 8;
    } else if (g_str_has_prefix(candidate, "http://")) {
      scheme_length = 7;
    }
    if (scheme_length) {
      start = candidate;
      break;
    }
  }
  if (!start) {
    return email_target(token, pointer);
  }
  const char *end = start + scheme_length;
  int parentheses = 0;
  while (*end && !strchr("<>\"'`\\", *end) && !g_str_has_prefix(end, "**") &&
         !g_str_has_prefix(end, "__")) {
    if (*end == '(') {
      parentheses++;
    } else if (*end == ')' && parentheses-- == 0) {
      break;
    }
    end++;
  }
  while (end > start + scheme_length && strchr(".,;", end[-1])) {
    end--;
  }
  return end > start + scheme_length && token + pointer < end
             ? g_strndup(start, end - start)
             : NULL;
}

char *terminal_link_at(Terminal *term, int x, int y) {
  enum { MAX_LINK_BYTES = 8192 };

  if (x < 6 || y < 4 || !term->cell_width || !term->cell_height) {
    return NULL;
  }
  int row = (y - 4) / term->cell_height;
  int column = (x - 6) / term->cell_width;
  if (row >= term->rows || column >= term->columns) {
    return NULL;
  }
  TerminalPoint point = {row - term->offset, column};
  VTermScreenCell cell;
  terminal_cell(term, point, &cell);
  if (cell.hyperlink && cell.hyperlink <= term->hyperlinks->len) {
    return g_strdup(g_ptr_array_index(term->hyperlinks, cell.hyperlink - 1));
  }
  while (cell.chars[0] == UINT32_MAX && point.column > 0) {
    terminal_cell(term, (TerminalPoint){point.row, --point.column}, &cell);
  }
  if (!link_token_cell(term, point, &cell)) {
    return NULL;
  }
  TerminalPoint start = point, previous = point;
  size_t cells = 0;
  while (previous_link_cell(term, &previous) &&
         link_token_cell(term, previous, &cell)) {
    if (++cells == MAX_LINK_BYTES) {
      return NULL;
    }
    start = previous;
  }
  GString *token = g_string_sized_new(128);
  size_t pointer = 0;
  terminal_cell(term, start, &cell);
  do {
    if (start.row == point.row && start.column == point.column) {
      pointer = token->len;
    }
    append_cell(token, &cell);
    if (token->len >= MAX_LINK_BYTES) {
      g_string_free(token, TRUE);
      return NULL;
    }
  } while (next_link_cell(term, &start) && link_token_cell(term, start, &cell));
  char *target = text_link_target(token->str, pointer);
  g_string_free(token, TRUE);
  return target;
}

char *terminal_selection(Terminal *term) {
  GString *text = g_string_new(NULL);
  if (!term->selected) {
    return g_string_free(text, FALSE);
  }
  TerminalPoint first, last;
  ordered(term, &first, &last);
  for (int row = MAX(first.row, -term->history_count); row <= last.row; row++) {
    size_t start = text->len;
    int width = row_width(term, row);
    int end = row == last.row ? MIN(last.column + 1, width) : width;
    for (int col = row == first.row ? first.column : 0; col < end; col++) {
      VTermScreenCell cell;
      terminal_cell(term, (TerminalPoint){row, col}, &cell);
      append_cell(text, &cell);
    }
    bool wrap = row < last.row && continued(term, row + 1);
    if (!wrap) {
      while (text->len > start && text->str[text->len - 1] == ' ') {
        g_string_truncate(text, text->len - 1);
      }
      if (row < last.row) {
        g_string_append_c(text, '\n');
      }
    }
  }
  return g_string_free(text, FALSE);
}

bool terminal_find(Terminal *term, const char *query, int direction) {
  if (!*query) {
    return false;
  }
  char *folded = g_utf8_strdown(query, -1);
  bool sensitive = strcmp(query, folded) != 0;
  const char *needle = sensitive ? query : folded;
  int oldest = term->alternate ? 0 : -term->history_count;
  int count = term->rows - oldest;
  int origin = term->selected ? term->caret.row + direction : -term->offset;
  GString *text = g_string_new(NULL);
  GArray *columns = g_array_new(FALSE, FALSE, sizeof(int));
  bool found = false;
  for (int step = 0; step < count; step++) {
    int row = oldest + ((origin - oldest + step * direction) % count + count) % count;
    g_string_truncate(text, 0);
    g_array_set_size(columns, 0);
    int width = row_width(term, row);
    for (int col = 0; col < width; col++) {
      VTermScreenCell cell;
      terminal_cell(term, (TerminalPoint){row, col}, &cell);
      if (!sensitive) {
        for (size_t i = 0; i < G_N_ELEMENTS(cell.chars) && cell.chars[i]; i++) {
          cell.chars[i] = g_unichar_tolower(cell.chars[i]);
        }
      }
      append_cell(text, &cell);
      while (columns->len < text->len) {
        g_array_append_val(columns, col);
      }
    }
    const char *match =
        direction < 0 ? g_strrstr(text->str, needle) : strstr(text->str, needle);
    if (match) {
      size_t begin = match - text->str;
      term->anchor = (TerminalPoint){row, g_array_index(columns, int, begin)};
      term->caret =
          (TerminalPoint){row, g_array_index(columns, int, begin + strlen(needle) - 1)};
      term->selected = term->dirty = found = true;
      term->offset = MAX(0, -row);
      break;
    }
  }
  g_array_unref(columns);
  g_string_free(text, TRUE);
  g_free(folded);
  return found;
}
