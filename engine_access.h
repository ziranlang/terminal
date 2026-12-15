#ifndef ZIRAN_TERMINAL_ENGINE_ACCESS_H
#define ZIRAN_TERMINAL_ENGINE_ACCESS_H

#include "engine.h"
#include "vterm.h"
#include <stdint.h>

#define TERMINAL_ROW_LIMIT 512

// Low-level clients may chain parser callbacks on the engine-owned VT. Cell
// coordinates are absolute in the active buffer, independently of scrolling.
VTerm *terminal_engine_vt(int id);
// Already decoded packets use the same parser and damage flush as feed().
bool terminal_engine_write(int id, const char *bytes, size_t length);
int terminal_state_ascii(VTermState *state, const char *bytes, size_t length);
// Plain Unicode keys encode to themselves when no earlier output is queued.
bool terminal_engine_direct_key(int id);
int terminal_engine_base(int id);
int terminal_engine_offset(int id);
int terminal_engine_trimmed(int id);
// One nonzero version per visible row, stable across whole-row moves and
// scrollback. Reading these does not consume snapshot or paint damage.
void terminal_engine_row_versions(int id, uint64_t versions[TERMINAL_ROW_LIMIT]);
// Incremental read for the current live viewport. An empty rectangle means
// unchanged. On failure take a complete version snapshot instead.
bool terminal_engine_row_change(int id, uint64_t *latest, VTermRect *change);
bool terminal_engine_wrapped(int id, int row);
void terminal_engine_cell(int id, int row, int column, VTermScreenCell *cell);
// A row is borrowed until the next engine mutation. Supply one viewport-width
// buffer for live cells, compressed history and history predating a resize.
const VTermScreenCell *terminal_engine_row(int id, int row, VTermScreenCell *buffer,
                                           int columns);
zx_value terminal_engine_text(const VTermScreenCell *cell);
void terminal_engine_clear_history(int id);
bool terminal_engine_selected_range(int id, int *first, int *last);
void terminal_engine_range(int id, int first, int last);
void terminal_engine_suppress_history(int id, bool suppress);
#endif
