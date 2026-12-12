#ifndef ZIRAN_TERMINAL_COMMANDS_H
#define ZIRAN_TERMINAL_COMMANDS_H

typedef enum {
  TERMINAL_CREATE,
  TERMINAL_LOAD_BACKDROP,
  TERMINAL_SET_BACKDROP,
  TERMINAL_CONFIG_READ,
  TERMINAL_CONFIG_WRITE,
  TERMINAL_SESSION_READ,
  TERMINAL_SESSION_WRITE,
  TERMINAL_OPEN,
  TERMINAL_SESSION,
  TERMINAL_TRANSPORT,
  TERMINAL_CAPABILITIES
} TerminalCommand;

typedef enum {
  TERMINAL_CLOSE,
  TERMINAL_POLL,
  TERMINAL_DIRECTORY,
  TERMINAL_PROFILE,
  TERMINAL_FRAME,
  TERMINAL_KEY,
  TERMINAL_PASTE,
  TERMINAL_POINTER,
  TERMINAL_SCROLL,
  TERMINAL_SELECTION,
  TERMINAL_FIND,
  TERMINAL_SCROLL_OFFSET,
  TERMINAL_LINK_AT
} TerminalSessionOperation;

typedef enum {
  TERMINAL_IO_READ,
  TERMINAL_IO_WRITE,
  TERMINAL_IO_RESIZE,
  TERMINAL_IO_MEASURE,
  TERMINAL_IO_DRAW,
  TERMINAL_IO_CLIPBOARD
} TerminalTransportOperation;

#define TERMINAL_TRANSPORT_VERSION 2
#define TERMINAL_TRANSFER_LIMIT 65536

/* A bounded frame crosses the provider once. Each command starts with its
 * operation and pixel clip x/y/width/height. Fills add RGB; text adds RGB,
 * numeric font weight, italic and a Unicode string. Background restores the
 * configured image/color in that clip. No terminal state crosses this ABI. */
typedef enum {
  TERMINAL_PAINT_BACKGROUND,
  TERMINAL_PAINT_RECT,
  TERMINAL_PAINT_TEXT
} TerminalPaintOperation;

#endif
