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
  TERMINAL_CAPABILITIES,
  TERMINAL_MEASURE,
  TERMINAL_PORT_OPEN,
  TERMINAL_PORT_TOUCH,
  TERMINAL_PORT_RECEIVE,
  TERMINAL_PORT_CONFIRM,
  TERMINAL_PORT_SEND,
  TERMINAL_PORT_CLOSE,
  TERMINAL_PORT_FIND,
  TERMINAL_START
} TerminalCommand;

typedef enum {
  TERMINAL_CLOSE = 0,
  TERMINAL_DIRECTORY = 2,
  TERMINAL_PROFILE = 3,
  TERMINAL_FOREGROUND,
  TERMINAL_SIGNAL,
  TERMINAL_RELAUNCH,
  TERMINAL_ENCODING,
  TERMINAL_MOVE
} TerminalSessionOperation;

typedef enum {
  TERMINAL_IO_READ,
  TERMINAL_IO_WRITE,
  TERMINAL_IO_RESIZE,
  TERMINAL_IO_MEASURE,
  TERMINAL_IO_DRAW,
  TERMINAL_IO_CLIPBOARD
} TerminalTransportOperation;

#define TERMINAL_TRANSPORT_VERSION 5
#define TERMINAL_TRANSFER_LIMIT 65536

/* A bounded frame crosses the provider once. Each command starts with its
 * operation and pixel clip x/y/width/height. Fills add RGB and an
 * opacity from 0 to 255; text adds RGB, numeric font weight, italic and a Unicode
 * string. Background restores the configured image/color in that clip. No terminal
 * state crosses this ABI. */
typedef enum {
  TERMINAL_PAINT_BACKGROUND,
  TERMINAL_PAINT_RECT,
  TERMINAL_PAINT_TEXT
} TerminalPaintOperation;

#endif
