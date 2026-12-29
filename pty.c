#define _GNU_SOURCE
#include "terminal.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

static void flush_output(Terminal *term) {
  while (term->fd >= 0 && term->output->len) {
    ssize_t sent = write(term->fd, term->output->data, term->output->len);
    if (sent > 0) {
      g_byte_array_remove_range(term->output, 0, (guint)sent);
    } else if (sent >= 0 || errno != EINTR) {
      break;
    }
  }
}

void terminal_queue(Terminal *term, const char *bytes, size_t length) {
  if (term->fd >= 0 && length <= 8 * 1024 * 1024 - term->output->len) {
    g_byte_array_append(term->output, (const guint8 *)bytes, length);
    flush_output(term);
  }
}

bool terminal_foreground(Terminal *term) {
  if (term->fd < 0 || term->child <= 0) {
    return false;
  }
  pid_t group = tcgetpgrp(term->fd);
  return group > 0 && (term->direct || group != term->child);
}

bool terminal_signal(Terminal *term, int number) {
  if (term->fd < 0 || term->child <= 0) {
    return false;
  }
  // Resolve the target from this master on every request. A client never
  // supplies a PID, and zero must never target the host process group.
  pid_t group = tcgetpgrp(term->fd);
  return group > 1 && group != getpgrp() && kill(-group, number) == 0;
}

bool terminal_spawn(Terminal *term) {
  if (term->child > 0 || term->fd >= 0) {
    return false;
  }
  const char *cwd = term->cwd;
  struct winsize size = {.ws_row = term->rows, .ws_col = term->columns};
  term->child = forkpty(&term->fd, NULL, NULL, &size);
  if (term->child < 0) {
    term->fd = -1;
    return false;
  }
  if (term->child == 0) {
    signal(SIGPIPE, SIG_DFL);
    const char *home = getenv("HOME");
    if (*cwd && chdir(cwd) < 0) {
      dprintf(STDERR_FILENO, "Terminal: %s: %s\r\n", cwd, g_strerror(errno));
      _exit(126);
    } else if (!*cwd && home) {
      (void)chdir(home);
    }
    setenv("TERM", "xterm-256color", 1);
    setenv("COLORTERM", "truecolor", 1);
    execvp(term->program, term->argv);
    dprintf(STDERR_FILENO, "Terminal: %s: %s\r\n", term->program, g_strerror(errno));
    _exit(127);
  }
  int flags = fcntl(term->fd, F_GETFL);
  if (flags < 0 || fcntl(term->fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
      fcntl(term->fd, F_SETFD, FD_CLOEXEC) < 0) {
    terminal_stop(term);
    return false;
  }
  term->status = -1;
  g_byte_array_set_size(term->output, 0);
  return true;
}

char *terminal_cwd(Terminal *term) {
  char path[64], target[4096];
  if (term->child > 0 && term->fd >= 0) {
    pid_t children[] = {tcgetpgrp(term->fd), term->child};
    for (size_t i = 0; i < G_N_ELEMENTS(children); i++) {
      if (children[i] > 0) {
        snprintf(path, sizeof path, "/proc/%ld/cwd", (long)children[i]);
        ssize_t length = readlink(path, target, sizeof target);
        if (length > 0 && length < (ssize_t)sizeof target) {
          return g_strndup(target, length);
        }
      }
    }
  }
  return g_strdup(term->cwd);
}

GByteArray *terminal_read(Terminal *term, size_t limit) {
  GByteArray *incoming = g_byte_array_new();
  flush_output(term);
  // A writer may be rescheduled between PTY pages. Only a bulk transfer
  // gets a short coalescing window. Idle polls and key echoes never wait.
  gint64 deadline = 0;
  for (int batch = 0; term->fd >= 0 && incoming->len < limit && batch < 32; batch++) {
    char bytes[8192];
    size_t remaining = limit - incoming->len;
    ssize_t length = read(term->fd, bytes, MIN(sizeof bytes, remaining));
    if (length > 0) {
      g_byte_array_append(incoming, (const guint8 *)bytes, length);
    } else if (length < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      if (incoming->len < 4096) {
        break;
      }
      gint64 now = g_get_monotonic_time();
      if (!deadline) {
        deadline = now + 500;
      }
      if (now >= deadline) {
        break;
      }
      struct pollfd page = {.fd = term->fd, .events = POLLIN};
      struct timespec wait = {.tv_nsec = (deadline - now) * 1000};
      if (ppoll(&page, 1, &wait, NULL) <= 0) {
        break;
      }
    } else if (!length || errno != EINTR) {
      close(term->fd);
      term->fd = -1;
      break;
    }
  }
  if (term->child > 0 && term->fd < 0) {
    int status;
    pid_t child = waitpid(term->child, &status, WNOHANG);
    if (child == term->child) {
      term->status = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
      term->child = 0;
    } else if (child < 0 && errno == ECHILD) {
      term->status = 255;
      term->child = 0;
    }
  }
  return incoming;
}

void terminal_resize(Terminal *term, int rows, int columns) {
  if (rows == term->rows && columns == term->columns) {
    return;
  }
  term->rows = rows;
  term->columns = columns;
  if (term->fd >= 0) {
    struct winsize size = {.ws_row = rows,
                           .ws_col = columns,
                           .ws_xpixel = term->width,
                           .ws_ypixel = term->height};
    (void)ioctl(term->fd, TIOCSWINSZ, &size);
  }
}

void terminal_stop(Terminal *term) {
  if (term->fd >= 0) {
    close(term->fd);
    term->fd = -1;
  }
  if (term->child > 0) {
    pid_t child;
    do {
      child = waitpid(term->child, NULL, WNOHANG);
    } while (child < 0 && errno == EINTR);
    if (child == 0) {
      // The foreground group receives hangup on master close. Ensure the
      // shell is reaped even if it catches that signal.
      kill(term->child, SIGKILL);
      while (waitpid(term->child, NULL, 0) < 0 && errno == EINTR) {
      }
    }
    term->child = 0;
  }
}
