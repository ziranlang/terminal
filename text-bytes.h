#ifndef ZIRAN_TERMINAL_TEXT_BYTES_H
#define ZIRAN_TERMINAL_TEXT_BYTES_H
#include <stdlib.h>
#include <ziran_value.h>
#include "../text/encoding.h"

/* Valid UTF-8, which the caller frees. Lone surrogates become U+FFFD. */
static unsigned char *terminal_bytes(zx_value text, size_t *size) {
  if (!zxv_is_string(text)) {
    zxv_throw(zxv_string("Expected terminal text"));
  }
  double length = zxv_length(text);
  if (length > (SIZE_MAX - 1) / 3) {
    zxv_throw(zxv_string("Terminal text too large"));
  }
  unsigned char *bytes = malloc((size_t)length * 3 + 1);
  if (!bytes) {
    zxv_throw(zxv_string("Terminal text allocation failed"));
  }
  size_t used = 0;
  for (double at = 0; at < length;) {
    unsigned code = zx_text_scalar(text, &at, length);
    if (code >= 0xd800 && code <= 0xdfff) {
      code = 0xfffd;
    }
    used += zx_text_utf8_sequence(code, bytes + used);
  }
  *size = used;
  return bytes;
}
#endif
