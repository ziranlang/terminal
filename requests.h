/* What a program asks of its terminal besides text: colors, the size of the window
 * and titles. Included by vt.c after its output callback. */
#include "../color/names.h"

#include <stdio.h>

// The value of 1 to 4 hexadecimal digits as a byte, or -1.
static int color_channel(const char *text, int digits) {
  int value = 0;
  if (digits < 1 || digits > 4) {
    return -1;
  }
  for (int i = 0; i < digits; i++) {
    int ch = text[i] >= 'A' && text[i] <= 'F' ? text[i] + 32 : text[i];
    if (ch >= '0' && ch <= '9') {
      value = value * 16 + ch - '0';
    } else if (ch >= 'a' && ch <= 'f') {
      value = value * 16 + ch - 'a' + 10;
    } else {
      return -1;
    }
  }
  int maximum = (1 << (4 * digits)) - 1;
  return (value * 255 + maximum / 2) / maximum;
}

// A desktop color name, # with 1 to 4 digits per component or rgb:R/G/B.
int terminal_engine_color(const char *text, size_t length) {
  const char *end = text + length;
  bool slashes = length > 4 && !memcmp(text, "rgb:", 4);
  if (!slashes && (!length || *text != '#')) {
    char name[129];
    if (!length || length >= sizeof name) {
      return -1;
    }
    memcpy(name, text, length);
    name[length] = 0;
    return zx_color_named(name, 1);
  }
  int digits = (int)(length - 1) / 3, result = 0;
  text += slashes ? 4 : 1;
  if (!slashes && digits * 3 != end - text) {
    return -1;
  }
  for (int i = 0; i < 3; i++) {
    if (slashes) {
      digits = 0;
      while (text + digits < end && text[digits] != '/') {
        digits++;
      }
      if ((text + digits < end) != (i < 2)) {
        return -1;
      }
    }
    int value = color_channel(text, digits);
    if (value < 0) {
      return -1;
    }
    result = result * 256 + value;
    text += digits + slashes;
  }
  return result;
}

static uint32_t shown_color(const Engine *engine, int index) {
  uint32_t color = engine->program_colors[index] ? engine->program_colors[index]
                                                 : engine->profile_colors[index];
  if (color) {
    return color - 1;
  }
  VTermColor fg, bg;
  if (index < 256) {
    vterm_state_get_palette_color(engine->state, index, &fg);
  } else {
    vterm_state_get_default_colors(engine->state, &fg, &bg);
    if (index == COLOR_BACKGROUND || index == COLOR_SELECTED_TEXT) {
      fg = bg;
    }
  }
  return (uint32_t)fg.rgb.red << 16 | (uint32_t)fg.rgb.green << 8 | fg.rgb.blue;
}

static void unpack_color(uint32_t rgb, VTermColor *color) {
  vterm_color_rgb(color, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
}

// Hand the colors of the profile and the program to the screen.
static void show_colors(Engine *engine) {
  VTermColor fg, bg;
  for (int i = 0; i < 16; i++) {
    unpack_color(shown_color(engine, i), &fg);
    vterm_state_set_palette_color(engine->state, i, &fg);
  }
  unpack_color(shown_color(engine, COLOR_FOREGROUND), &fg);
  unpack_color(shown_color(engine, COLOR_BACKGROUND), &bg);
  vterm_screen_set_default_colors(engine->screen, &fg, &bg);
  memset(engine->versions, 0, sizeof engine->versions);
  all_dirty(engine);
}

static int forget_requests(int hard, void *user) {
  Engine *engine = user;
  memset(engine->program_colors, 0, sizeof engine->program_colors);
  show_colors(engine);
  while (engine->title_count) {
    free(engine->titles[--engine->title_count]);
  }
  engine->title[engine->title_length = 0] = 0;
  engine->mouse_mode = 0;
  VTermValue shape = {.number = 0};
  vterm_state_set_termprop(engine->state, VTERM_PROP_CURSORSHAPE, &shape);
  if (hard) {
    engine->selected = engine->selecting = false;
  }
  return 1;
}

// Set a color, or answer when TEXT is a question mark.
static void request_color(Engine *engine, const char *name, int index, const char *text,
                          size_t length, bool bell) {
  if (length == 1 && *text == '?') {
    char reply[64];
    uint32_t rgb = shown_color(engine, index);
    unsigned red = rgb >> 16, green = rgb >> 8 & 255, blue = rgb & 255;
    int size =
        snprintf(reply, sizeof reply, "\033]%s;rgb:%02x%02x/%02x%02x/%02x%02x%s", name,
                 red, red, green, green, blue, blue, bell ? "\007" : "\033\\");
    output(reply, (size_t)size, engine);
    return;
  }
  int color = terminal_engine_color(text, length);
  if (color >= 0) {
    engine->program_colors[index] = (uint32_t)color + 1;
  }
}

static int dynamic_color(int command) {
  return command == 10   ? COLOR_FOREGROUND
         : command == 11 ? COLOR_BACKGROUND
         : command == 12 ? COLOR_CURSOR
         : command == 17 ? COLOR_SELECTION
         : command == 19 ? COLOR_SELECTED_TEXT
                         : -1;
}

// The text up to the next semicolon. AT moves behind it.
static size_t request_field(const char **at, const char *end) {
  const char *start = *at, *stop = memchr(start, ';', (size_t)(end - start));
  *at = stop ? stop + 1 : end;
  return (size_t)((stop ? stop : end) - start);
}

static int palette_index(const char *text, size_t length) {
  int index = length ? 0 : -1;
  for (size_t i = 0; i < length && index >= 0; i++) {
    index =
        text[i] < '0' || text[i] > '9' || index > 255 ? -1 : index * 10 + text[i] - '0';
  }
  return index < 256 ? index : -1;
}

static int color_request(int command, VTermStringFragment part, void *user) {
  Engine *engine = user;
  int color = dynamic_color(command >= 100 ? command - 100 : command);
  if (command != 4 && command != 104 && color < 0) {
    return 0;
  }
  if (part.initial) {
    engine->request_length = 0;
  }
  // An oversized request keeps its impossible length until it ends.
  if (part.len > REQUEST_LIMIT || engine->request_length > REQUEST_LIMIT - part.len) {
    engine->request_length = REQUEST_LIMIT + 1;
    return 1;
  }
  if (part.len) {
    memcpy(engine->request + engine->request_length, part.str, part.len);
    engine->request_length += part.len;
  }
  if (!part.final) {
    return 1;
  }
  // The terminator follows the fragment. An answer ends like its question.
  bool bell = part.str && part.str[part.len] == 7;
  const char *at = engine->request, *end = at + engine->request_length;
  if (command == 104) {
    if (at == end) {
      memset(engine->program_colors, 0, 256 * sizeof *engine->program_colors);
    }
    while (at < end) {
      const char *text = at;
      int index = palette_index(text, request_field(&at, end));
      if (index >= 0) {
        engine->program_colors[index] = 0;
      }
    }
  } else if (command == 4) {
    while (at < end) {
      const char *text = at;
      int index = palette_index(text, request_field(&at, end));
      text = at;
      size_t length = request_field(&at, end);
      if (index >= 0 && length) {
        char name[8];
        snprintf(name, sizeof name, "4;%d", index);
        request_color(engine, name, index, text, length, bell);
      }
    }
  } else if (command > 100) {
    engine->program_colors[color] = 0;
  } else {
    char name[4];
    snprintf(name, sizeof name, "%d", command);
    request_color(engine, name, color, at, request_field(&at, end), bell);
  }
  show_colors(engine);
  return 1;
}

static void window_reply(Engine *engine, int kind, int rows, int columns) {
  char reply[48];
  int size = snprintf(reply, sizeof reply, "\033[%d;%d;%dt", kind, rows, columns);
  output(reply, (size_t)size, engine);
}

static void window_title(Engine *engine, bool restore) {
  if (!restore && engine->title_count < TITLE_LIMIT) {
    char *copy = malloc(engine->title_length + 1);
    if (copy) {
      memcpy(copy, engine->title, engine->title_length + 1);
      engine->titles[engine->title_count++] = copy;
    }
  } else if (restore && engine->title_count) {
    char *title = engine->titles[--engine->title_count];
    engine->title_length = strlen(title);
    memcpy(engine->title, title, engine->title_length + 1);
    free(title);
  }
}

static void want_size(Engine *engine, long rows, long columns) {
  if (rows > 0 && rows <= TERMINAL_ROW_LIMIT && columns > 0 &&
      columns <= COLUMN_LIMIT) {
    engine->wanted_rows = (int)rows;
    engine->wanted_columns = (int)columns;
  }
}

static int csi_request(const char *leader, const long args[], int count,
                       const char *intermediate, char command, void *user) {
  Engine *engine = user;
  if ((leader && *leader) || !count) {
    return 0;
  }
  long kind = CSI_ARG_OR(args[0], 0);
  long first = count > 1 ? CSI_ARG_OR(args[1], 0) : 0;
  long second = count > 2 ? CSI_ARG_OR(args[2], 0) : 0;
  if (intermediate && *intermediate) {
    // DECRQPSR: this terminal has no presentation report.
    if (command != 'w' || intermediate[0] != '$' || intermediate[1]) {
      return 0;
    }
    output("\033P0$u\033\\", 7, engine);
    return 1;
  }
  if (command == 'x' && kind <= 1) {
    output(kind ? "\033[3;1;1;120;120;1;0x" : "\033[2;1;1;120;120;1;0x", 20, engine);
    return 1;
  }
  if (command != 't') {
    return 0;
  }
  switch (kind) {
  case 8:
    // Both sides are necessary, as in Xfce Terminal.
    want_size(engine, first, second);
    break;
  case 11:
    output("\033[1t", 4, engine);
    break;
  case 13:
    window_reply(engine, 3, 0, 0);
    break;
  case 14:
    if (engine->cell_height) {
      window_reply(engine, 4, engine->rows * engine->cell_height,
                   engine->columns * engine->cell_width);
    }
    break;
  case 18:
    window_reply(engine, 8, engine->rows, engine->columns);
    break;
  // Titles can hold commands that another program put there. Never type them.
  case 20:
    output("\033]L\033\\", 5, engine);
    break;
  case 21:
    output("\033]l\033\\", 5, engine);
    break;
  case 22:
  case 23:
    if (first != 1) {
      window_title(engine, kind == 23);
    }
    break;
  default:
    if (kind >= 24) {
      want_size(engine, kind, engine->columns);
    }
  }
  return 1;
}

static const VTermStateFallbacks requests = {.csi = csi_request, .osc = color_request};
