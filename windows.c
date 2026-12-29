#define _GNU_SOURCE
#include "windows.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

/* Windows of one user talk over sockets in a private runtime directory. A socket is
 * named by a digest of its group and by its process. Its modification time tells when
 * the window last had the focus. A message is an anonymous file, and a moved session
 * adds its descriptors. The receiver confirms a message before it acts on it, and a
 * sender that gave up closes the socket, so that no message is acted on twice. */
#define MESSAGE_LIMIT ((off_t)1 << 30)
#define MESSAGE_TYPE "(usba(ayaaybbaysiiiiuayay))"
#define MESSAGE_VERSION 1

enum { HAS_MASTER = 1, HAS_PROCESS = 2, HAS_DIRECTORY = 4, DESCRIPTORS = 4 };

struct WindowPort {
  int listener, folder, peer;
  char *name;
};

static int runtime_folder(void) {
  char *path = g_build_filename(g_get_user_runtime_dir(), "ziran-terminal", NULL);
  int fd = -1;
  if (g_mkdir_with_parents(path, 0700) == 0) {
    fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  }
  g_free(path);
  struct stat st;
  if (fd >= 0 && (fstat(fd, &st) || st.st_uid != getuid() || (st.st_mode & 077))) {
    close(fd);
    fd = -1;
  }
  return fd;
}

/* A Taiji root has its own windows. */
static char *group_prefix(const char *group) {
  const char *root = getenv("TAIJI_ROOT");
  char *text = g_strjoin("\n", root ? root : "", group, NULL);
  char *digest = g_compute_checksum_for_string(G_CHECKSUM_SHA256, text, -1);
  char *prefix = g_strdup_printf("%.32s.", digest);
  g_free(digest);
  g_free(text);
  return prefix;
}

/* The folder's descriptor keeps the address short for any runtime directory. */
static struct sockaddr_un address(int folder, const char *name) {
  struct sockaddr_un result = {.sun_family = AF_UNIX};
  g_snprintf(result.sun_path, sizeof result.sun_path, "/proc/self/fd/%d/%s", folder,
             name);
  return result;
}

WindowPort *window_port_open(const char *group) {
  int folder = runtime_folder();
  if (folder < 0) {
    return NULL;
  }
  char *prefix = group_prefix(group);
  char *name = g_strdup_printf("%s%ld", prefix, (long)getpid());
  g_free(prefix);
  int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  struct sockaddr_un place = address(folder, name);
  (void)unlinkat(folder, name, 0);
  if (fd < 0 || bind(fd, (struct sockaddr *)&place, sizeof place) || listen(fd, 16)) {
    if (fd >= 0) {
      close(fd);
    }
    close(folder);
    g_free(name);
    return NULL;
  }
  WindowPort *port = g_new0(WindowPort, 1);
  *port = (WindowPort){.listener = fd, .folder = folder, .peer = -1, .name = name};
  return port;
}

void window_port_close(WindowPort *port) {
  (void)unlinkat(port->folder, port->name, 0);
  if (port->peer >= 0) {
    close(port->peer);
  }
  close(port->listener);
  close(port->folder);
  g_free(port->name);
  g_free(port);
}

int window_port_descriptor(const WindowPort *port) {
  return port->listener;
}

void window_port_touch(WindowPort *port) {
  (void)utimensat(port->folder, port->name, NULL, 0);
}

typedef struct {
  char *name;
  struct timespec used;
} Candidate;

static int most_recent(const void *a, const void *b) {
  const struct timespec *left = &((const Candidate *)a)->used,
                        *right = &((const Candidate *)b)->used;
  return left->tv_sec != right->tv_sec     ? (left->tv_sec < right->tv_sec ? 1 : -1)
         : left->tv_nsec != right->tv_nsec ? (left->tv_nsec < right->tv_nsec ? 1 : -1)
                                           : 0;
}

static void clear_candidate(void *item) {
  g_free(((Candidate *)item)->name);
}

/* Other windows of GROUP, the most recently focused one first. */
static GArray *candidates(int folder, const char *group) {
  GArray *found = g_array_new(FALSE, FALSE, sizeof(Candidate));
  g_array_set_clear_func(found, clear_candidate);
  char *prefix = group_prefix(group);
  char *own = g_strdup_printf("%s%ld", prefix, (long)getpid());
  DIR *entries = fdopendir(openat(folder, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  for (struct dirent *entry; entries && (entry = readdir(entries));) {
    struct stat st;
    if (g_str_has_prefix(entry->d_name, prefix) && strcmp(entry->d_name, own) &&
        !fstatat(folder, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) &&
        S_ISSOCK(st.st_mode)) {
      Candidate item = {g_strdup(entry->d_name), st.st_mtim};
      g_array_append_val(found, item);
    }
  }
  if (entries) {
    closedir(entries);
  }
  g_free(own);
  g_free(prefix);
  g_array_sort(found, most_recent);
  return found;
}

static bool same_user(int fd) {
  struct ucred peer;
  socklen_t size = sizeof peer;
  return !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) && peer.uid == getuid();
}

static int message_file(GVariant *message) {
  gsize size = g_variant_get_size(message);
  if (size > (gsize)MESSAGE_LIMIT) {
    return -1;
  }
  int fd = memfd_create("terminal-message", MFD_CLOEXEC | MFD_ALLOW_SEALING);
  void *data = MAP_FAILED;
  if (fd >= 0 && !ftruncate(fd, (off_t)size)) {
    data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  }
  if (data != MAP_FAILED) {
    g_variant_store(message, data);
    munmap(data, size);
    if (!fcntl(fd, F_ADD_SEALS,
               F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL)) {
      return fd;
    }
  }
  if (fd >= 0) {
    close(fd);
  }
  return -1;
}

/* Wait until the receiver confirms. After a timeout no confirmation can arrive any
 * more: the receiver's own write fails once this side stops reading. */
static bool confirmed(int fd, int milliseconds) {
  struct pollfd reply = {.fd = fd, .events = POLLIN};
  gint64 end = g_get_monotonic_time() + milliseconds * (gint64)1000;
  gint64 left;
  while ((left = end - g_get_monotonic_time()) > 0 &&
         poll(&reply, 1, (int)(left / 1000) + 1) < 0 && errno == EINTR) {
  }
  (void)shutdown(fd, SHUT_RD);
  char byte = 0;
  return recv(fd, &byte, 1, MSG_DONTWAIT) == 1 && byte == 1;
}

static bool deliver(int folder, const char *name, const int *fds, int count,
                    int milliseconds) {
  int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    return false;
  }
  struct timeval wait = {.tv_sec = 1};
  (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
  struct sockaddr_un place = address(folder, name);
  if (connect(fd, (struct sockaddr *)&place, sizeof place)) {
    if (errno == ECONNREFUSED) {
      (void)unlinkat(folder, name, 0); /* Its process ended without cleaning up. */
    }
    close(fd);
    return false;
  }
  char byte = 1;

  union {
    struct cmsghdr header;
    char space[CMSG_SPACE(DESCRIPTORS * sizeof(int))];
  } control = {0};
  struct iovec body = {&byte, 1};
  struct msghdr message = {.msg_iov = &body,
                           .msg_iovlen = 1,
                           .msg_control = &control,
                           .msg_controllen = CMSG_SPACE((size_t)count * sizeof *fds)};
  struct cmsghdr *header = CMSG_FIRSTHDR(&message);
  header->cmsg_level = SOL_SOCKET;
  header->cmsg_type = SCM_RIGHTS;
  header->cmsg_len = CMSG_LEN((size_t)count * sizeof *fds);
  memcpy(CMSG_DATA(header), fds, (size_t)count * sizeof *fds);
  bool accepted = same_user(fd) && sendmsg(fd, &message, MSG_NOSIGNAL) == 1 &&
                  confirmed(fd, milliseconds);
  close(fd);
  return accepted;
}

static GVariant *octets(const void *data, size_t length) {
  return g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, data, length, 1);
}

static bool post(const char *group, GVariant *message, int *fds, int count,
                 int milliseconds) {
  g_variant_ref_sink(message);
  int folder = runtime_folder();
  fds[0] = folder < 0 ? -1 : message_file(message);
  g_variant_unref(message);
  bool accepted = false;
  if (fds[0] >= 0) {
    GArray *windows = candidates(folder, group);
    for (guint i = 0; i < windows->len && !accepted; i++) {
      accepted = deliver(folder, g_array_index(windows, Candidate, i).name, fds, count,
                         milliseconds);
    }
    g_array_unref(windows);
    close(fds[0]);
  }
  if (folder >= 0) {
    close(folder);
  }
  return accepted;
}

bool window_find(const char *group) {
  int folder = runtime_folder();
  if (folder < 0) {
    return false;
  }
  GArray *windows = candidates(folder, group);
  bool found = windows->len > 0;
  g_array_unref(windows);
  close(folder);
  return found;
}

bool window_send(const char *group, const char *text) {
  int fds[DESCRIPTORS];
  GVariant *message = g_variant_new(
      "(usb@a(ayaaybbaysiiiiuayay))", MESSAGE_VERSION, text, FALSE,
      g_variant_new_array(G_VARIANT_TYPE("(ayaaybbaysiiiiuayay)"), NULL, 0));
  return post(group, message, fds, 1, 2000);
}

typedef struct {
  pthread_t thread;
  pid_t child;
  int process, stop;
} Reaper;

/* The receiver watches a moved process, but only its parent can release it. */
static GPtrArray *reapers;
static int reaper_stop = -1; /* Closing it ends every reaper. */

static void *reap(void *data) {
  Reaper *reaper = data;
  struct pollfd wait[] = {{.fd = reaper->process, .events = POLLIN},
                          {.fd = reaper->stop, .events = POLLIN}};
  while (poll(wait, 2, -1) < 0 && errno == EINTR) {
  }
  if (wait[0].revents) {
    waitpid(reaper->child, NULL, WNOHANG);
  }
  close(reaper->process);
  close(reaper->stop);
  return NULL;
}

/* The runner can unload this library, so none of its threads may outlive it. */
__attribute__((destructor)) static void stop_reapers(void) {
  if (!reapers) {
    return;
  }
  close(reaper_stop);
  for (guint i = 0; i < reapers->len; i++) {
    Reaper *reaper = g_ptr_array_index(reapers, i);
    pthread_join(reaper->thread, NULL);
    g_free(reaper);
  }
  g_ptr_array_free(reapers, TRUE);
}

/* Takes the descriptor PROCESS of the child. */
static void leave_child(pid_t child, int process) {
  static int stopped = -1;
  if (!reapers) {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) < 0) {
      close(process);
      return;
    }
    stopped = ends[0];
    reaper_stop = ends[1];
    reapers = g_ptr_array_new();
  }
  Reaper *reaper = g_new(Reaper, 1);
  *reaper = (Reaper){
      .child = child, .process = process, .stop = fcntl(stopped, F_DUPFD_CLOEXEC, 3)};
  if (pthread_create(&reaper->thread, NULL, reap, reaper)) {
    close(reaper->process);
    close(reaper->stop);
    g_free(reaper);
    return;
  }
  g_ptr_array_add(reapers, reaper);
}

bool window_send_session(const char *group, const char *text, Terminal *term,
                         const void *state, size_t length) {
  int fds[DESCRIPTORS], count = 1;
  guint present = 0;
  int process = term->process_fd;
  if (term->child > 0 && process < 0) {
    process = (int)syscall(SYS_pidfd_open, term->child, 0);
    if (process < 0) {
      return false;
    }
  }
  if (term->fd >= 0) {
    present |= HAS_MASTER;
    fds[count++] = term->fd;
  }
  if (term->child > 0) {
    present |= HAS_PROCESS;
    fds[count++] = process;
  }
  if (term->directory_fd >= 0) {
    present |= HAS_DIRECTORY;
    fds[count++] = term->directory_fd;
  }
  const char *nothing[] = {NULL};
  GVariantBuilder sessions;
  g_variant_builder_init(&sessions, G_VARIANT_TYPE("a(ayaaybbaysiiiiuayay)"));
  g_variant_builder_add(
      &sessions, "(@ay@aaybb@aysiiiiu@ay@ay)",
      g_variant_new_bytestring(term->program ? term->program : ""),
      g_variant_new_bytestring_array(
          term->argv ? (const char *const *)term->argv : nothing, -1),
      term->direct, term->guest, g_variant_new_bytestring(term->cwd), term->encoding,
      term->rows, term->columns, term->status, (int)term->child, present,
      octets(term->output->data, term->output->len), octets(state, length));
  bool accepted = post(group,
                       g_variant_new("(usba(ayaaybbaysiiiiuayay))", MESSAGE_VERSION,
                                     text, TRUE, &sessions),
                       fds, count, 10000);
  bool own = process >= 0 && process != term->process_fd;
  if (own && accepted) {
    leave_child(term->child, process);
  } else if (own) {
    close(process);
  }
  if (accepted) {
    window_forget(term);
  }
  return accepted;
}

static Terminal *adopt(GVariant *session, int *fds, int count, GVariant **state) {
  const char *program, *cwd, *encoding;
  char **argv;
  gboolean direct, guest;
  int rows, columns, status, child;
  guint present;
  GVariant *output;
  g_variant_get(session, "(^&ay^aaybb^&ay&siiiiu@ay@ay)", &program, &argv, &direct,
                &guest, &cwd, &encoding, &rows, &columns, &status, &child, &present,
                &output, state);
  Terminal *term = g_new0(Terminal, 1);
  int next = 0;
  int *targets[] = {&term->fd, &term->process_fd, &term->directory_fd};
  for (int i = 0; i < 3; i++) {
    *targets[i] = present & (1u << i) && next < count ? fds[next] : -1;
    if (*targets[i] >= 0) {
      fds[next++] = -1;
    }
  }
  term->program = g_strdup(program);
  term->argv = argv;
  term->direct = direct;
  term->guest = guest;
  term->cwd = g_strdup(cwd);
  term->encoding = g_strdup(encoding);
  term->rows = rows;
  term->columns = columns;
  term->status = status;
  term->child = term->process_fd >= 0 ? child : 0;
  term->output = g_byte_array_new();
  gsize length;
  const guint8 *bytes = g_variant_get_fixed_array(output, &length, 1);
  g_byte_array_append(term->output, bytes, (guint)length);
  g_variant_unref(output);
  return term;
}

void window_forget(Terminal *term) {
  if (term->process_fd >= 0) {
    close(term->process_fd);
    term->process_fd = -1;
  }
  term->child = 0;
}

static GVariant *read_message(int fd) {
  struct stat st;
  int seals = fcntl(fd, F_GET_SEALS);
  if (seals < 0 || !(seals & F_SEAL_WRITE) || !(seals & F_SEAL_SHRINK) ||
      fstat(fd, &st) || st.st_size < 1 || st.st_size > MESSAGE_LIMIT) {
    return NULL;
  }
  GMappedFile *file = g_mapped_file_new_from_fd(fd, FALSE, NULL);
  if (!file) {
    return NULL;
  }
  GBytes *bytes = g_mapped_file_get_bytes(file);
  g_mapped_file_unref(file);
  GVariant *message = g_variant_ref_sink(
      g_variant_new_from_bytes(G_VARIANT_TYPE(MESSAGE_TYPE), bytes, FALSE));
  g_bytes_unref(bytes);
  guint version;
  g_variant_get_child(message, 0, "u", &version);
  if (version != MESSAGE_VERSION) {
    g_variant_unref(message);
    return NULL;
  }
  return message;
}

/* Take the next message. The sender waits for window_port_confirm(). */
bool window_port_receive(WindowPort *port, WindowMessage *result) {
  *result = (WindowMessage){0};
  if (port->peer >= 0) {
    close(port->peer);
    port->peer = -1;
  }
  int peer;
  while ((peer = accept4(port->listener, NULL, NULL, SOCK_CLOEXEC)) >= 0) {
    int fds[DESCRIPTORS] = {-1, -1, -1, -1}, count = 0;
    char byte = 0;

    union {
      struct cmsghdr header;
      char space[CMSG_SPACE(DESCRIPTORS * sizeof(int))];
    } control = {0};
    struct iovec body = {&byte, 1};
    struct msghdr message = {.msg_iov = &body,
                             .msg_iovlen = 1,
                             .msg_control = &control,
                             .msg_controllen = sizeof control};
    struct pollfd ready = {.fd = peer, .events = POLLIN};
    ssize_t length = -1;
    if (same_user(peer) && poll(&ready, 1, 500) == 1) {
      length = recvmsg(peer, &message, MSG_CMSG_CLOEXEC | MSG_DONTWAIT);
    }
    struct cmsghdr *header = length > 0 ? CMSG_FIRSTHDR(&message) : NULL;
    if (header && header->cmsg_level == SOL_SOCKET && header->cmsg_type == SCM_RIGHTS) {
      count = (int)((header->cmsg_len - CMSG_LEN(0)) / sizeof *fds);
      memcpy(fds, CMSG_DATA(header), (size_t)count * sizeof *fds);
    }
    GVariant *contents =
        count && !(message.msg_flags & MSG_CTRUNC) ? read_message(fds[0]) : NULL;
    if (contents) {
      GVariant *sessions;
      gboolean moved;
      g_variant_get(contents, "(usb@a(ayaaybbaysiiiiuayay))", NULL, &result->text,
                    &moved, &sessions);
      if (moved && g_variant_n_children(sessions) == 1) {
        GVariant *session = g_variant_get_child_value(sessions, 0);
        result->session = adopt(session, fds + 1, count - 1, &result->state);
        g_variant_unref(session);
      }
      g_variant_unref(sessions);
      g_variant_unref(contents);
    }
    for (int i = 0; i < count; i++) {
      if (fds[i] >= 0) {
        close(fds[i]);
      }
    }
    if (contents) {
      port->peer = peer;
      return true;
    }
    close(peer);
  }
  return false;
}

bool window_port_confirm(WindowPort *port, bool accepted) {
  char byte = accepted;
  bool told = port->peer >= 0 && send(port->peer, &byte, 1, MSG_NOSIGNAL) == 1;
  if (port->peer >= 0) {
    close(port->peer);
    port->peer = -1;
  }
  return told && accepted;
}

/* The exit status of a process with another parent, from Linux 6.15 on. */
int window_process_status(int fd) {
  struct {
    uint64_t mask, control_group;
    uint32_t ids[11];
    int32_t exit_code;
  } info = {0};

  G_STATIC_ASSERT(sizeof info == 64);
  struct pollfd ended = {.fd = fd, .events = POLLIN};
  if (poll(&ended, 1, 0) != 1) {
    return -1;
  }
  /* The process can be released between the two steps of the first query. Then the
   * second one finds the status. */
  bool known = false;
  for (int i = 0; i < 2 && !known; i++) {
    info.mask = 8; /* PIDFD_INFO_EXIT */
    known = !ioctl(fd, _IOWR(0xff, 11, info) /* PIDFD_GET_INFO */, &info);
    if (!known && errno != ESRCH) {
      break;
    }
  }
  if (!known) {
    return 255;
  }
  if (!(info.mask & 8)) {
    return -1; /* Its parent has not released it yet. */
  }
  int status = info.exit_code;
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
