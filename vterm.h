#ifndef ZIRAN_VTERM_H
#define ZIRAN_VTERM_H

/* A single family emoji may contain seven scalars before skin-tone modifiers.
 * Every unit that stores cells must agree on the private screen layout. */
#define VTERM_MAX_CHARS_PER_CELL 12
#include "vendor/libvterm/include/vterm.h"
#endif
