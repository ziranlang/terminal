#ifndef ZIRAN_TERMINAL_WINDOWS_H
#define ZIRAN_TERMINAL_WINDOWS_H
#include "terminal.h"

typedef struct WindowPort WindowPort;

/* The caller owns every part. SESSION and STATE are present for a moved session. */
typedef struct {
  char *text;
  Terminal *session;
  GVariant *state;
} WindowMessage;

WindowPort *window_port_open(const char *group);
void window_port_close(WindowPort *);
int window_port_descriptor(const WindowPort *);
/* Make this the window that a message to its group reaches first. */
void window_port_touch(WindowPort *);
bool window_port_receive(WindowPort *, WindowMessage *);
/* False when the sender gave up. Then nothing in the message may take effect. */
bool window_port_confirm(WindowPort *, bool accepted);
/* Reach the most recently used other window of GROUP. False when none accepted. */
bool window_find(const char *group);
bool window_send(const char *group, const char *text);
/* On success the caller drops TERM, whose process keeps running. */
bool window_send_session(const char *group, const char *text, Terminal *,
                         const void *state, size_t length);
/* Give up a session that stays with its sender. */
void window_forget(Terminal *);
/* The exit status of a moved session's process, or -1 while it runs. */
int window_process_status(int fd);

#endif
