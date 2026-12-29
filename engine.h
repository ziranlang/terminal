#ifndef ZIRAN_TERMINAL_ENGINE_H
#define ZIRAN_TERMINAL_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <ziran_value.h>

int terminal_engine_create(int rows, int columns, int history);
void terminal_engine_close(int id);
zx_value terminal_engine_reset(int id, zx_value clear);
bool terminal_engine_take_bell(int id);
bool terminal_engine_palette(int id, zx_value palette);
zx_value terminal_engine_feed(int id, zx_value bytes);
// Private transport. Each string code unit holds one raw PTY byte.
int terminal_engine_feed_octets(int id, zx_value bytes, int budget);
zx_value terminal_engine_resize(int id, int rows, int columns);
zx_value terminal_engine_snapshot(int id);
zx_value terminal_engine_changes(int id);
zx_value terminal_engine_paint(int id, zx_value options);
zx_value terminal_engine_output(int id);
zx_value terminal_engine_key(int id, zx_value name, int modifiers);
// Character set of the child's byte stream. Screen text stays Unicode.
zx_value terminal_engine_encoding(int id, zx_value name);
// Marks that a double-click takes as part of a word, and whether a new width wraps
// the lines on the screen again.
zx_value terminal_engine_text_rules(int id, zx_value marks, zx_value rewrap,
                                    zx_value hyperlinks, zx_value detect_urls);
bool terminal_engine_encodable(int id, zx_value text);
zx_value terminal_engine_paste(int id, zx_value bytes);
// The whole state as a byte string, and a new engine with that state. Only an
// engine from the same image can read it. Failure gives null and 0.
zx_value terminal_engine_save(int id);
int terminal_engine_load(zx_value state);
zx_value terminal_engine_scroll(int id, int rows);
#define TERMINAL_TRACK_WIDTH 12
bool terminal_engine_track(int id, int x, int y, int mode, int button);

zx_value terminal_engine_history(int id, int limit);
zx_value terminal_engine_select(int id, int row, int column, int mode);
zx_value terminal_engine_selection(int id);
zx_value terminal_engine_selection_html(int id);
int terminal_engine_search(int id, zx_value query, int direction, zx_value options);
zx_value terminal_engine_find(int id, zx_value query, int direction);
zx_value terminal_engine_mouse(int id, int row, int column, int mode, int button,
                               int modifiers);
zx_value terminal_engine_colors(int id, unsigned foreground, unsigned background,
                                zx_value ambiguous);
void terminal_engine_look(int id, unsigned cursor, unsigned selection,
                          unsigned selected_text, int cell_width, int cell_height);
// The RGB value of a color name, #RGB or rgb:R/G/B, or -1.
int terminal_engine_color(const char *text, size_t length);
void terminal_engine_focus(int id, bool focused);
zx_value terminal_engine_take_size(int id);

zx_value terminal_engine_link(int id, int row, int column);
bool terminal_engine_dirty(int id);
bool terminal_engine_has_output(int id);
zx_value terminal_engine_info(int id);
void terminal_engine_redraw(int id);

zx_value terminal_engine_raw(int id, zx_value bytes);
zx_value terminal_utf8(zx_value text);
zx_value terminal_engine_take_clipboard(int id);
zx_value terminal_engine_reply_clipboard(int id, zx_value bytes);

#endif
