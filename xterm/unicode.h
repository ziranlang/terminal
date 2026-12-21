#include "../../text/ziran_text.h"

// Width policy is per terminal. The engine still performs text decoding,
// scrolling, wrapping, insertion, REP and cell storage. A provider can change
// the advance of a glyph (for example emoji were narrow in Unicode 6).
static int glyph_width(XTerm *t, unsigned code, int width) {
  zx_value version = u_get(t->unicode, "activeVersion");
  if (u_is(version, "6")) {
    t->preceding = 0;
    if (code >= 0x10000 && width) {
      return (code >= 0x20000 && code <= 0x2fffd) ||
                     (code >= 0x30000 && code <= 0x3fffd)
                 ? 2
                 : 1;
    }
    return width;
  }
  zx_value provider = zxv_get(t->unicode, version);
  if (!u_is_object(provider)) {
    zxv_throw(zxv_string("Unknown unicode version"));
  }
  zx_value props = zxv_call2(u_get(provider, "charProperties"), zxv_number(code),
                             zxv_number(t->preceding));
  t->preceding = (int)u_value_number(props);
  return (t->preceding >> 1) & 3;
}

static int parse_text(const char *bytes, size_t length, void *user) {
  XTerm *t = user;
  VTermState *s = t->state;
  const unsigned char *data = (const unsigned char *)bytes;
  if (u_is(u_get(t->unicode, "activeVersion"), "6") && data[0] < 128) {
    size_t run = 1;
    while (run < length && data[run] >= 32 && data[run] < 127) {
      run++;
    }
    int written = terminal_state_ascii(s, bytes, run);
    return written ? written : t->next->text(bytes, run, s);
  }
  unsigned code = data[0];
  int n = 1 + (int)zx_text_continuation_count(code);
  if (code >= 128 && n == 1) {
    return t->next->text(bytes, 1, s);
  }
  if (n > (int)length) {
    return t->next->text(bytes, length, s);
  }
  if (n > 1) {
    code &= 127 >> n;
  }
  for (int i = 1; i < n; i++) {
    if ((data[i] & 192) != 128) {
      return t->next->text(bytes, i, s);
    }
    code = (code << 6) | (data[i] & 63);
  }
  if (!zx_text_valid_scalar(code, n - 1)) {
    return t->next->text(bytes, n, s);
  }
  int end_col = s->combine_pos.col + s->combine_width;
  if (s->combine_width <= 0 || s->pos.row != s->combine_pos.row ||
      (s->pos.col != end_col && !(end_col == s->cols && s->at_phantom))) {
    t->preceding = 0;
  }
  int original = code >= 32 && code < 127 ? 1 : vterm_unicode_width(code, false),
      width = glyph_width(t, code, original);
  // A joining provider may widen the previous glyph (e.g. VS16) or add
  // another scalar without advancing the cursor (e.g. an emoji ZWJ pair).
  if ((t->preceding & 1) && width >= 1 && width <= 2 && s->combine_width > 0 &&
      s->combine_pos.col + width <= s->cols) {
    size_t at = 0;
    while (at < s->combine_chars_size && s->combine_chars[at]) {
      at++;
    }
    if (at && at + 1 < s->combine_chars_size) {
      s->combine_chars[at] = code;
      s->combine_chars[at + 1] = 0;
    }
  } else if (width == original || width < 1 || width > 2) {
    if (code >= 32 && code < 127 && terminal_state_ascii(s, bytes, 1)) {
      return 1;
    }
    return t->next->text(bytes, n, s);
  } else {
    if (s->pos.col + width > s->cols && s->mode.autowrap) {
      s->at_phantom = 1;
    }
    // A change from wide to narrow at the margin must be made before the VT
    // decides to wrap. Advance using the state machine's single-cell path,
    // then publish the actual glyph through the same screen callback.
    if (original == 2 && width == 1) {
      t->next->text(" ", 1, s);
    } else {
      t->next->text(bytes, n, s);
    }
    s->combine_chars[0] = code;
    s->combine_chars[1] = 0;
  }
  s->combine_width = width;
  VTermGlyphInfo glyph = {.chars = s->combine_chars,
                          .width = width,
                          .protected_cell = s->protected_cell,
                          .hyperlink = s->hyperlink.current};
  s->callbacks->putglyph(&glyph, s->combine_pos, s->cbdata);
  int end = s->combine_pos.col + width;
  s->pos.col = clamp(end, 0, s->cols - 1);
  s->at_phantom = end >= s->cols && s->mode.autowrap;
  return n;
}

// C1 is represented by Unicode code points in xterm input. libvterm's
// UTF-8 mode accepts their equivalent ESC forms. Buffer just the incomplete
// suffix so split encodings are treated exactly like a contiguous write.
static void prepare_bytes(XTerm *t, zx_value bytes) {
  // The caller has already taken a private snapshot. Only a split scalar
  // needs another array for the preceding bytes.
  if (t->carry_length) {
    zx_value joined = zxv_array();
    for (int i = 0; i < t->carry_length; i++) {
      u_push(joined, zxv_number(t->carry[i]));
    }
    t->carry_length = 0;
    zxv_splice(joined, zxv_length(joined), 0, bytes);
    bytes = joined;
  }
  int n = (int)zxv_length(bytes);
  for (int i = 0; i < n; i++) {
    unsigned code = u_int(bytes, i);
    if (code < 128) {
      continue;
    }
    int length = 1 + (int)zx_text_continuation_count(code);
    if (length == 1) {
      continue;
    }
    int end = i + 1;
    while (end < n && end < i + length && (u_int(bytes, end) & 192) == 128) {
      end++;
    }
    if (end == n && end < i + length) {
      while (i < n) {
        t->carry[t->carry_length++] = u_int(bytes, i);
        i++;
      }
      n -= t->carry_length;
      break;
    }
    if (code == 194 && end == i + 2 && u_int(bytes, i + 1) < 160) {
      zxv_set(bytes, zxv_number(i), zxv_number(27));
      zxv_set(bytes, zxv_number(i + 1), zxv_number(u_int(bytes, i + 1) - 64));
    }
    i = end - 1;
  }
  if (n < (int)u_length(bytes)) {
    bytes = part(bytes, 0, n);
  }
  t->suspended.rest = bytes;
}

// When handlers are present, yield at VT dispatch boundaries. Text runs still
// go through the bulk path. Only the shared VT inspects sequence syntax.
static void feed_ready(XTerm *t) {
  zx_value bytes = t->suspended.rest;
  int n = (int)u_length(bytes), start = 0;
  while (start < n) {
    int end = start + 65536 < n ? start + 65536 : n;
    while (end < n && end > start && (u_int(bytes, end) & 192) == 128) {
      end--;
    }
    if (end == start) {
      end = start + 65536;
    }
    if (u_length(t->handlers)) {
      if (t->vt->parser.state != NORMAL || t->vt->parser.in_esc ||
          u_int(bytes, start) == 27) {
        end = start + 1;
      } else {
        for (int i = start + 1; i < end; i++) {
          if (u_int(bytes, i) == 27) {
            end = i;
            break;
          }
        }
      }
    }
    zx_value chunk =
        !start && end == (int)u_length(bytes) ? bytes : part(bytes, start, end);
    if (!zxv_truth(terminal_engine_feed(t->id, chunk))) {
      zxv_throw(zxv_string("Cannot write terminal bytes"));
    }
    start = end;
    if (t->suspended.waiting) {
      t->suspended.rest = part(bytes, start, n);
      return;
    }
  }
  t->suspended.rest = zxv_undefined();
}
