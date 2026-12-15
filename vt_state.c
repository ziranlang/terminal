#include "vterm.h"
#include "vendor/libvterm/src/state.c"

// The xterm text callback already delimits printable ASCII. Use the VT's
// existing row writer even for short echoes, where a full decoder and width
// lookup for each glyph would dominate. No state changes on a declined run.
int terminal_state_ascii(VTermState *state, const char *bytes, size_t length) {
  if (!length || state->at_phantom || state->mode.insert || state->gsingle_set ||
      state->encoding[state->gl_set].enc != state->encoding_utf8.enc ||
      vterm_utf8_pending(&state->encoding_utf8) ||
      length > state->vt->tmpbuffer_len / sizeof(uint32_t)) {
    return 0;
  }
  int room = THISROWWIDTH(state) - state->pos.col;
  if (room < (int)length) {
    return 0;
  }
  uint32_t *points = (uint32_t *)state->vt->tmpbuffer;
  for (size_t i = 0; i < length; i++) {
    points[i] = bytes[i];
  }
  int count = vterm_screen_put_ascii(state, points, (int)length);
  if (!count) {
    return 0;
  }
  // Retain the last glyph for REP, a later combining mark and OSC 8 links.
  VTermPos previous = state->pos;
  state->pos.col += count - 1;
  state->combine_pos = state->pos;
  state->combine_chars[0] = points[count - 1];
  state->combine_chars[1] = 0;
  state->combine_width = 1;
  state->combine_hyperlink = state->hyperlink.current;
  if (count < room) {
    state->pos.col++;
  } else {
    state->at_phantom = state->mode.autowrap;
  }
  updatecursor(state, &previous, 0);
  return count;
}
