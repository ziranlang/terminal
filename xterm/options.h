static zx_value defaults(void) {
  zx_value opts = zxv_object();
  const char *off[] = {"allowProposedApi",
                       "allowTransparency",
                       "convertEol",
                       "cursorBlink",
                       "disableStdin",
                       "ignoreBracketedPasteMode",
                       "macOptionIsMeta",
                       "macOptionClickForcesSelection",
                       "reflowCursorLine",
                       "rescaleOverlappingGlyphs",
                       "rightClickSelectsWord",
                       "screenReaderMode",
                       "scrollOnEraseInDisplay",
                       "windowsMode"};
  const char *on[] = {"customGlyphs", "altClickMovesCursor",
                      "drawBoldTextInBrightColors", "scrollOnUserInput"};
  for (size_t i = 0; i < u_count(off); i++) {
    u_set(opts, off[i], zxv_boolean(0));
  }
  for (size_t i = 0; i < u_count(on); i++) {
    u_set(opts, on[i], zxv_boolean(1));
  }
  u_number(opts, "rows", 24);
  u_number(opts, "cols", 80);
  u_number(opts, "scrollback", 1000);
  u_number(opts, "cursorWidth", 1);
  u_number(opts, "fontSize", 15);
  u_number(opts, "letterSpacing", 0);
  u_number(opts, "lineHeight", 1);
  u_number(opts, "tabStopWidth", 8);
  u_number(opts, "smoothScrollDuration", 0);
  u_number(opts, "minimumContrastRatio", 1);
  u_number(opts, "scrollSensitivity", 1);
  u_number(opts, "fastScrollSensitivity", 5);
  u_set(opts, "fontFamily", zxv_string("monospace"));
  u_set(opts, "fontWeight", zxv_string("normal"));
  u_set(opts, "fontWeightBold", zxv_string("bold"));
  u_set(opts, "cursorStyle", zxv_string("block"));
  u_set(opts, "cursorInactiveStyle", zxv_string("outline"));
  u_set(opts, "fastScrollModifier", zxv_string("alt"));
  u_set(opts, "wordSeparator", zxv_string(" ()[]{}',\"`"));
  u_set(opts, "logLevel", zxv_string("info"));
  u_set(opts, "logger", zxv_null());
  u_set(opts, "linkHandler", zxv_null());
  u_set(opts, "documentOverride", zxv_null());
  u_set(opts, "theme", zxv_object());
  u_set(opts, "windowsPty", zxv_object());
  u_set(opts, "windowOptions", zxv_object());
  u_set(opts, "overviewRuler", zxv_object());
  return opts;
}

static void refresh_options(XTerm *t) {
  zx_value options = u_get(t->term, "options");
  if (!zxv_equal(options, t->options)) {
    merge(t->options, options);
    u_set(t->term, "options", t->options);
  }
  int limit = (int)u_num(t->options, "scrollback");
  if (t->scrollback != limit) {
    if (!zxv_truth(terminal_engine_history(t->id, limit))) {
      zxv_throw(zxv_string("Invalid scrollback"));
    }
    t->scrollback = limit;
    // Trimming can move markers and selection even without another write.
    sync_buffer(t);
  }
  t->state->mode.newline = zxv_truth(u_get(t->options, "convertEol"));
  int width = (int)u_num(t->options, "tabStopWidth");
  if (width < 1) {
    zxv_throw(zxv_string("Invalid tabStopWidth"));
    return;
  }
  if (width != t->tab_width) {
    t->tab_width = width;
    memset(t->state->tabstops, 0, (t->state->cols + 7) / 8);
    for (int i = 0; i < t->state->cols; i += width) {
      t->state->tabstops[i / 8] |= 1 << (i % 8);
    }
  }
}

static zx_value hex_color(int rgb) {
  const char *digits = "0123456789abcdef";
  char color[8] = "#000000";
  for (int i = 6; i > 0; i--) {
    color[i] = digits[rgb & 15];
    rgb >>= 4;
  }
  return zxv_string(color);
}

static zx_value palette(XTerm *t, int i) {
  static const char *names[] = {
      "black",       "red",          "green",      "yellow",        "blue",
      "magenta",     "cyan",         "white",      "brightBlack",   "brightRed",
      "brightGreen", "brightYellow", "brightBlue", "brightMagenta", "brightCyan",
      "brightWhite", "foreground",   "background", "cursor"};
  static const int rgb[] = {0x2e3436, 0xcc0000, 0x4e9a06, 0xc4a000, 0x3465a4,
                            0x75507b, 0x06989a, 0xd3d7cf, 0x555753, 0xef2929,
                            0x8ae234, 0xfce94f, 0x729fcf, 0xad7fa8, 0x34e2e2,
                            0xeeeeec, 0xffffff, 0,        0xffffff};
  // Only the built-in palette is immutable. Still read the theme and OSC
  // overrides every frame so edits to an existing object take effect.
  static zx_value keys[19], colors[259];
  zx_value override = u_at(t->overrides, i);
  if (zxv_is_string(override)) {
    return override;
  }
  zx_value theme = u_get(t->options, "theme");
  if (i < 16 || i >= 256) {
    int index = i < 16 ? i : i - 240;
    if (!zxv_is_string(keys[index])) {
      keys[index] = zxv_string(names[index]);
      colors[i] = hex_color(rgb[index]);
    }
    zx_value color = zxv_get(theme, keys[index]);
    return zxv_is_string(color) ? color : colors[i];
  }
  zx_value extended = u_get(theme, "extendedAnsi");
  if (i - 16 < (int)u_length(extended)) {
    return u_at(extended, i - 16);
  }
  if (!zxv_is_string(colors[i])) {
    static const int v[] = {0, 95, 135, 175, 215, 255};
    int n = i - 16;
    colors[i] = hex_color(i >= 232 ? (8 + (i - 232) * 10) * 0x010101
                                   : v[n / 36] * 65536 + v[n / 6 % 6] * 256 + v[n % 6]);
  }
  return colors[i];
}

// XParseColor scales rgb: components to 8 bits and takes the high bits of
// hash components. In particular #fff and rgb:f/f/f are distinct colors.
static int parse_color(zx_value text) {
  text = zxv_method0(text, "toLowerCase");
  bool rgb = u_is(part(text, 0, 4), "rgb:");
  if (!rgb && (!u_length(text) || u_code(text, 0) != '#')) {
    return -1;
  }
  int digits = (int)u_length(text) - (rgb ? 6 : 1);
  if (digits < 3 || digits > 12 || digits % 3) {
    return -1;
  }
  int width = digits / 3, limit = (1 << (4 * width)) - 1, pos = rgb ? 4 : 1, result = 0;
  for (int channel = 0; channel < 3; channel++) {
    if (rgb && channel && u_code(text, pos++) != '/') {
      return -1;
    }
    int value = 0;
    for (int i = 0; i < width; i++) {
      int ch = u_code(text, pos++);
      int digit = ch >= '0' && ch <= '9'   ? ch - '0'
                  : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
                                           : -1;
      if (digit < 0) {
        return -1;
      }
      value = value * 16 + digit;
    }
    value = rgb          ? (value * 255 + limit / 2) / limit
            : width == 1 ? value << 4
                         : value >> (4 * width - 8);
    result = (result << 8) | value;
  }
  return result;
}

static int color_sequence(XTerm *t, int command, zx_value text) {
  zx_value fields = zxv_method1(text, "split", zxv_string(";"));
  bool indexed = command == 4 || command == 104;
  if (indexed) {
    t->check_extended = true;
  }
  if (command == 104 && !u_length(text)) {
    for (int i = 0; i < 256; i++) {
      zxv_set(t->overrides, zxv_number(i), zxv_undefined());
    }
    return 1;
  }
  for (int i = 0; i < (int)u_length(fields); i++) {
    zx_value prefix = u_pixels("\033]", command, ";");
    int index = 256 + command % 100 - 10 + i;
    if (indexed) {
      zx_value key = u_at(fields, i);
      index = 0;
      for (size_t k = 0; k < u_length(key); k++) {
        int digit = u_code(key, k) - '0';
        if (digit < 0 || digit > 9 || index > 25) {
          return 0;
        }
        index = index * 10 + digit;
      }
      if (index > 255) {
        return 0;
      }
      prefix = u_number_suffix(prefix, index, ";");
      if (command == 4) {
        i++;
      }
    }
    if (index > 258) {
      break;
    }
    zx_value color = u_at(fields, i);
    if (command >= 100) {
      zxv_set(t->overrides, zxv_number(index), zxv_undefined());
    } else if (u_is(color, "?")) {
      zx_value hex = palette(t, index);
      zx_value out = u_suffix(prefix, "rgb:");
      for (int j = 1; j <= 5; j += 2) {
        zx_value pair = part(hex, j, j + 2);
        out = zxv_concat(out, zxv_concat(pair, pair));
        if (j < 5) {
          out = u_suffix(out, "/");
        }
      }
      send(t, u_suffix(out, "\033\\"), false);
    } else if (zxv_is_string(color)) {
      int rgb = parse_color(color);
      if (rgb >= 0) {
        zxv_set(t->overrides, zxv_number(index), hex_color(rgb));
      }
    }
  }
  return 1;
}
