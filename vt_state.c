#include "vterm.h"
#include "vt_state_io.h"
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

bool terminal_state_wheel_keys(const VTermState *state) {
  return state->mode.alt_screen && !state->mode.no_alt_scroll;
}

static void encoding_io(StateStream *stream, VTermEncodingInstance *encoding) {
  static const char names[] = "0ABu";
  int index = 0;
  for (int i = 0; i < 4; i++) {
    if (encoding->enc ==
        vterm_lookup_encoding(names[i] == 'u' ? ENC_UTF8 : ENC_SINGLE_94, names[i])) {
      index = i;
    }
  }
  index = state_byte(stream, index) & 3;
  encoding->enc = vterm_lookup_encoding(names[index] == 'u' ? ENC_UTF8 : ENC_SINGLE_94,
                                        names[index]);
  STATE_IO(stream, encoding->data);
}

void terminal_state_io(VTermState *state, StateStream *stream) {
  state_expect(stream, sizeof(VTermState));
  state_expect(stream, (uint32_t)state->rows);
  state_expect(stream, (uint32_t)state->cols);
  if (stream->failed) {
    return;
  }
  STATE_IO(stream, state->ambiguous_width_wide);
  STATE_IO(stream, state->pos);
  STATE_IO(stream, state->at_phantom);
  STATE_IO(stream, state->scrollregion_top);
  STATE_IO(stream, state->scrollregion_bottom);
  STATE_IO(stream, state->scrollregion_left);
  STATE_IO(stream, state->scrollregion_right);
  state_io(stream, state->tabstops, (size_t)(state->cols + 7) / 8);
  for (int i = 0; i < 2; i++) {
    state_io(stream, state->lineinfos[i],
             (size_t)state->rows * sizeof *state->lineinfos[i]);
  }
  STATE_IO(stream, state->mouse_col);
  STATE_IO(stream, state->mouse_row);
  STATE_IO(stream, state->mouse_buttons);
  STATE_IO(stream, state->mouse_flags);
  STATE_IO(stream, state->mouse_protocol);
  size_t combining = state->combine_chars_size;
  STATE_IO(stream, combining);
  if (stream->load && !stream->failed && combining != state->combine_chars_size) {
    uint32_t *codes = combining <= 65536 && combining
                          ? vterm_allocator_malloc(state->vt, combining * sizeof *codes)
                          : NULL;
    if (!codes) {
      stream->failed = true;
      return;
    }
    vterm_allocator_free(state->vt, state->combine_chars);
    state->combine_chars = codes;
    state->combine_chars_size = combining;
  }
  state_io(stream, state->combine_chars, combining * sizeof *state->combine_chars);
  STATE_IO(stream, state->combine_width);
  STATE_IO(stream, state->combine_pos);
  STATE_IO(stream, state->combine_hyperlink);
  STATE_IO(stream, state->hyperlink.current);
  STATE_IO(stream, state->hyperlink.in_uri);
  STATE_IO(stream, state->hyperlink.too_long);
  STATE_IO(stream, state->hyperlink.len);
  STATE_IO(stream, state->hyperlink.uri);
  STATE_IO(stream, state->mode);
  for (int i = 0; i < 4; i++) {
    encoding_io(stream, &state->encoding[i]);
  }
  encoding_io(stream, &state->encoding_utf8);
  STATE_IO(stream, state->gl_set);
  STATE_IO(stream, state->gr_set);
  STATE_IO(stream, state->gsingle_set);
  STATE_IO(stream, state->pen);
  STATE_IO(stream, state->default_fg);
  STATE_IO(stream, state->default_bg);
  STATE_IO(stream, state->colors);
  STATE_IO(stream, state->bold_is_highbright);
  state->protected_cell = state_byte(stream, state->protected_cell) & 1;
  for (int i = 0; i < 2; i++) {
    VTermSavedCursor *saved = &state->saved[i];
    STATE_IO(stream, saved->pos);
    STATE_IO(stream, saved->at_phantom);
    STATE_IO(stream, saved->pen);
    STATE_IO(stream, saved->hyperlink);
    for (int set = 0; set < 4; set++) {
      encoding_io(stream, &saved->encoding[set]);
    }
    STATE_IO(stream, saved->gl_set);
    STATE_IO(stream, saved->gr_set);
    STATE_IO(stream, saved->gsingle_set);
    saved->origin = state_byte(stream, saved->origin) & 1;
    saved->screen = state_byte(stream, saved->screen) & 1;
    // A restore repairs positions beyond the last cell, but not before the first.
    stream->failed |= saved->pos.row < 0 || saved->pos.col < 0 ||
                      (unsigned)saved->gl_set > 3 || (unsigned)saved->gr_set > 3 ||
                      (unsigned)saved->gsingle_set > 3;
  }
  STATE_IO(stream, state->tmp);

  VTerm *vt = state->vt;
  int escape = state_byte(stream, vt->parser.in_esc);
  vt->parser.in_esc = escape != 0;
  STATE_IO(stream, vt->mode);
  STATE_IO(stream, vt->parser.state);
  STATE_IO(stream, vt->parser.intermedlen);
  STATE_IO(stream, vt->parser.intermed);
  STATE_IO(stream, vt->parser.v);
  STATE_IO(stream, vt->parser.string_initial);
  STATE_IO(stream, vt->parser.emit_nul);
  if (stream->load) {
    state->lineinfo =
        state->lineinfos[state->mode.alt_screen ? BUFIDX_ALTSCREEN : BUFIDX_PRIMARY];
    // Every later index comes from these positions.
    stream->failed |= state->pos.row < 0 || state->pos.row >= state->rows ||
                      state->pos.col < 0 || state->pos.col >= state->cols ||
                      (unsigned)state->gl_set > 3 || (unsigned)state->gr_set > 3 ||
                      (unsigned)state->gsingle_set > 3 ||
                      state->hyperlink.len > sizeof state->hyperlink.uri;
  }
}
