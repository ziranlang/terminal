#define _GNU_SOURCE
#include "terminal.h"
#include "windows.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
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

// The line discipline erases one byte or one UTF-8 character at a time.
static bool encode_line_input(int fd, const char *encoding) {
  struct termios mode;
  if (tcgetattr(fd, &mode) < 0) {
    return false;
  }
  mode.c_iflag = strcmp(encoding, "UTF-8") ? mode.c_iflag & ~(tcflag_t)IUTF8
                                           : mode.c_iflag | IUTF8;
  return tcsetattr(fd, TCSANOW, &mode) == 0;
}

// A guest shell converts its own console text, so it needs the name.
static bool report_encoding(Terminal *term) {
  size_t length = strlen(term->encoding);
  return term->directory_fd < 0 || send(term->directory_fd, term->encoding, length,
                                        MSG_DONTWAIT | MSG_NOSIGNAL) == (ssize_t)length;
}

bool terminal_encoding(Terminal *term, const char *name) {
  g_free(term->encoding);
  term->encoding = g_ascii_strup(name, -1);
  return term->fd < 0 ||
         (encode_line_input(term->fd, term->encoding) && report_encoding(term));
}

// The host process directory is unrelated to the guest namespace. Only the
// shell attached to this PTY can supply its current absolute guest path.
static bool guest_path(const char *path, ssize_t length) {
  if (length <= 0 || length >= 4096 || *path != '/' ||
      !g_utf8_validate(path, length, NULL)) {
    return false;
  }
  for (ssize_t start = 1; start < length;) {
    ssize_t end = start;
    while (end < length && path[end] != '/') {
      end++;
    }
    if (end == start ||
        (path[start] == '.' &&
         (end == start + 1 || (end == start + 2 && path[start + 1] == '.')))) {
      return false;
    }
    start = end + 1;
  }
  return true;
}

static void read_directory(Terminal *term) {
  char path[4096];
  for (int i = 0; term->directory_fd >= 0 && i < 64; i++) {
    ssize_t length =
        recv(term->directory_fd, path, sizeof path, MSG_DONTWAIT | MSG_TRUNC);
    if (length < 0) {
      break;
    }
    if (guest_path(path, length)) {
      g_free(term->cwd);
      term->cwd = g_strndup(path, length);
    }
  }
}

static void close_directory(Terminal *term) {
  if (term->directory_fd >= 0) {
    close(term->directory_fd);
    term->directory_fd = -1;
  }
}

static void close_process(Terminal *term) {
  close(term->process_fd);
  term->process_fd = -1;
  term->child = 0;
}

bool terminal_spawn(Terminal *term) {
  if (term->child > 0 || term->fd >= 0) {
    return false;
  }
  const char *cwd = term->cwd;
  int channel[2] = {-1, -1};
  if (term->guest) {
    if (!guest_path(cwd, strlen(cwd)) ||
        socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, channel) <
            0) {
      return false;
    }
    if (channel[1] <= STDERR_FILENO) {
      close(channel[0]);
      close(channel[1]);
      return false;
    }
    // The name waits in the channel before the shell prints its first prompt.
    term->directory_fd = channel[0];
    if (!report_encoding(term)) {
      close_directory(term);
      close(channel[1]);
      return false;
    }
  }
  struct winsize size = {.ws_row = term->rows, .ws_col = term->columns};
  term->child = forkpty(&term->fd, NULL, NULL, &size);
  if (term->guest && term->child != 0) {
    close(channel[1]);
  }
  if (term->child < 0) {
    close_directory(term);
    term->fd = -1;
    return false;
  }
  if (term->child == 0) {
    signal(SIGPIPE, SIG_DFL);
    (void)encode_line_input(STDIN_FILENO, term->encoding);
    const char *home = getenv("HOME");
    if (term->guest) {
      char descriptor[32];
      snprintf(descriptor, sizeof descriptor, "%d", channel[1]);
      if (fcntl(channel[1], F_SETFD, 0) < 0 ||
          setenv("TAIJI_DIRECTORY_FD", descriptor, 1) ||
          setenv("TAIJI_DIRECTORY", cwd, 1)) {
        dprintf(STDERR_FILENO, "Terminal: guest directory: %s\r\n", g_strerror(errno));
        _exit(126);
      }
    } else if (*cwd && chdir(cwd) < 0) {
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

/* Starts a program of its own, such as another window. Under a guest root the words
 * are a guest command. Only the shell of that root runs it, so no host program can
 * be named. Returns the problem, to be freed, or NULL. */
char *terminal_start(char **argv, const char *directory) {
  bool guest = getenv("TAIJI_ROOT") != NULL;
  const char *shell = getenv("SHELL");
  char **environment = g_get_environ();
  char *guest_argv[] = {(char *)shell, "-c", NULL, NULL};
  GString *line = g_string_new(NULL);
  if (guest) {
    if (!shell || !g_path_is_absolute(shell) ||
        !guest_path(directory, strlen(directory))) {
      g_strfreev(environment);
      g_string_free(line, true);
      return g_strdup("The guest shell or folder is unavailable");
    }
    for (int i = 0; argv[i]; i++) {
      char *word = g_shell_quote(argv[i]);
      g_string_append_printf(line, "%s%s", i ? " " : "", word);
      g_free(word);
    }
    guest_argv[2] = line->str;
    environment = g_environ_setenv(environment, "TAIJI_DIRECTORY", directory, true);
  }
  GError *error = NULL;
  char *problem = NULL;
  if (!g_spawn_async(guest || !*directory ? NULL : directory, guest ? guest_argv : argv,
                     environment, guest ? G_SPAWN_DEFAULT : G_SPAWN_SEARCH_PATH, NULL,
                     NULL, NULL, &error)) {
    problem = g_strdup(error->message);
    g_error_free(error);
  }
  g_string_free(line, true);
  g_strfreev(environment);
  return problem;
}

char *terminal_cwd(Terminal *term) {
  if (term->guest) {
    read_directory(term);
    return g_strdup(term->cwd);
  }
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
  if (term->process_fd >= 0 && term->fd < 0) {
    int status = window_process_status(term->process_fd);
    if (status >= 0) {
      term->status = status;
      close_process(term);
    }
  } else if (term->child > 0 && term->fd < 0) {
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
  if (term->guest && term->child == 0 && term->directory_fd >= 0) {
    read_directory(term);
    close_directory(term);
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
  close_directory(term);
  if (term->fd >= 0) {
    close(term->fd);
    term->fd = -1;
  }
  if (term->process_fd >= 0) {
    (void)syscall(SYS_pidfd_send_signal, term->process_fd, SIGKILL, NULL, 0);
    close_process(term);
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
