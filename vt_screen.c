#include "vterm.h"
#include "vt_state_io.h"
#include "vendor/libvterm/src/screen.c"

void terminal_screen_io(VTermScreen *screen, StateStream *stream) {
  state_expect(stream, sizeof(ScreenCell));
  bool alternate = screen->buffer == screen->buffers[BUFIDX_ALTSCREEN];
  alternate = state_byte(stream, alternate) != 0;
  int second = state_byte(stream, screen->buffers[BUFIDX_ALTSCREEN] != NULL);
  screen->global_reverse = state_byte(stream, screen->global_reverse) & 1;
  STATE_IO(stream, screen->pen);
  if (stream->load && second && !screen->buffers[BUFIDX_ALTSCREEN]) {
    screen->buffers[BUFIDX_ALTSCREEN] =
        alloc_buffer(screen, screen->rows, screen->cols, true);
  }
  if (stream->load) {
    screen->buffer = screen->buffers[alternate ? BUFIDX_ALTSCREEN : BUFIDX_PRIMARY];
  }
  if (!screen->buffer) {
    stream->failed = true;
    return;
  }
  for (int i = 0; i <= (second != 0); i++) {
    for (int row = 0; row < screen->rows; row++) {
      ScreenRow *line = &screen->buffers[i][row];
      line->has_wide = state_byte(stream, line->has_wide) != 0;
      state_cells(stream, line->cells, screen->cols);
    }
  }
}
