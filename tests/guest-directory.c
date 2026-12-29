// Run from the SDK checkout with the Linux provider source and GLib.
#include "../terminal.h"
#include <assert.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void report(int fd, const char *path, size_t size) {
  assert(send(fd, path, size, MSG_DONTWAIT | MSG_NOSIGNAL) == (ssize_t)size);
}

int main(int argc, char **argv) {
  if (argc > 1) {
    assert(!strcmp(getenv("TAIJI_DIRECTORY"), argv[1]));
    int fd = atoi(getenv("TAIJI_DIRECTORY_FD"));
    assert(fd > 2 && (fcntl(fd, F_GETFL) & O_NONBLOCK));
    report(fd, "/first", 6);
    report(fd, argv[2], strlen(argv[2]));
    report(fd, "relative", 8);
    report(fd, "/../outside", 11);
    report(fd, "/x\0y", 4);
    report(fd, "/\xff", 2);
    char oversized[4097] = {'/'};
    memset(oversized + 1, 'a', sizeof oversized - 1);
    report(fd, oversized, sizeof oversized);
    return 0;
  }
  char *args[][4] = {{argv[0], "/home", "/home/文 件", NULL},
                     {argv[0], "/bin", "/", NULL}};
  Terminal tabs[2] = {0};
  for (int i = 0; i < 2; i++) {
    Terminal *term = &tabs[i];
    term->fd = term->directory_fd = term->process_fd = -1;
    term->encoding = "UTF-8";
    term->guest = true;
    term->program = argv[0];
    term->argv = args[i];
    term->cwd = g_strdup(args[i][1]);
    term->output = g_byte_array_new();
    assert(terminal_spawn(term));
    assert(fcntl(term->directory_fd, F_GETFD) & FD_CLOEXEC);
  }
  for (int i = 0; i < 2; i++) {
    Terminal *term = &tabs[i];
    for (int n = 0; n < 500 && term->child; n++) {
      g_byte_array_unref(terminal_read(term, 4096));
      g_usleep(10000);
    }
    assert(term->status == 0 && term->directory_fd == -1);
    char *path = terminal_cwd(term);
    assert(!strcmp(path, args[i][2]));
    g_free(path);
    terminal_stop(term);
    g_byte_array_unref(term->output);
    g_free(term->cwd);
  }
  g_print("guest PTY directories, descriptor lifetime and invalid datagrams passed\n");
}
