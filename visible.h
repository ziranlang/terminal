#ifndef ZIRAN_TERMINAL_VISIBLE_H
#define ZIRAN_TERMINAL_VISIBLE_H
#include <stddef.h>

/* DEC ANSI parser, specialized for visible output. CSI and DCS parameter
 * syntax does not affect where printable output resumes. No command payloads
 * are buffered. Compare vtparse 0.6.2 (Wez Furlong, MIT) for C1 transitions. */
enum ZxVisibleState {
  ZX_VT_TEXT,
  ZX_VT_ESCAPE,
  ZX_VT_INTERMEDIATE,
  ZX_VT_CSI,
  ZX_VT_OSC,
  ZX_VT_STRING
};

static inline enum ZxVisibleState zx_visible_control(unsigned c) {
  switch (c) {
  case 0x1b:
    return ZX_VT_ESCAPE;
  case 0x9b:
    return ZX_VT_CSI;
  case 0x9d:
    return ZX_VT_OSC;
  case 0x90:
  case 0x98:
  case 0x9e:
  case 0x9f:
    return ZX_VT_STRING;
  default:
    return ZX_VT_TEXT;
  }
}

/* Compact a complete valid UTF-8 buffer in place. Return its new byte length.
 * Ground and OSC decode UTF-8. In other states the DEC parser processes each
 * byte, so continuation bytes in the C1 range can terminate a command. */
static inline size_t zx_terminal_visible(unsigned char *s, size_t n) {
  enum ZxVisibleState state = ZX_VT_TEXT;
  size_t out = 0;
  for (size_t i = 0; i < n;) {
    unsigned c = s[i++];
    if (c >= 0xc2 && (state == ZX_VT_TEXT || state == ZX_VT_OSC)) {
      size_t extra = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
      if (extra > n - i) {
        break;
      }
      if (c == 0xc2 && s[i] <= 0x9f) {
        unsigned control = s[i];
        state = zx_visible_control(control);
      } else if (state == ZX_VT_TEXT) {
        s[out++] = (unsigned char)c;
        for (size_t j = 0; j < extra; j++) {
          s[out++] = s[i + j];
        }
      }
      i += extra;
    } else if (c == 0x18 || c == 0x1a || c == 0x1b || (c >= 0x80 && c <= 0x9f)) {
      state = zx_visible_control(c);
    } else if (c == 7 && state == ZX_VT_OSC) {
      state = ZX_VT_TEXT;
    } else if (c < 0x20) {
      if ((c == '\t' || c == '\n') && state <= ZX_VT_CSI) {
        s[out++] = (unsigned char)c;
      }
    } else if (c < 0x7f) {
      switch (state) {
      case ZX_VT_TEXT:
        s[out++] = (unsigned char)c;
        break;
      case ZX_VT_ESCAPE:
        if (c < 0x30) {
          state = ZX_VT_INTERMEDIATE;
        } else if (c == '[') {
          state = ZX_VT_CSI;
        } else if (c == ']') {
          state = ZX_VT_OSC;
        } else if (c == 'P' || c == 'X' || c == '^' || c == '_') {
          state = ZX_VT_STRING;
        } else {
          state = ZX_VT_TEXT;
        }
        break;
      case ZX_VT_INTERMEDIATE:
        if (c >= 0x30) {
          state = ZX_VT_TEXT;
        }
        break;
      case ZX_VT_CSI:
        if (c >= 0x40) {
          state = ZX_VT_TEXT;
        }
        break;
      default:
        break;
      }
    }
  }
  return out;
}
#endif
