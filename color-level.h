#ifndef ZIRAN_TERMINAL_COLOR_LEVEL_H
#define ZIRAN_TERMINAL_COLOR_LEVEL_H

#include <stdint.h>
#include <string.h>

/* Environment policy adapted from supports-color 3.0.2 and is_ci 1.2.0 by
 * Kat Marchán and contributors. See COLOR-LICENSE.txt. No platform I/O here.
 * Return a UTF-8 string valid until the next query, or NULL for an absent
 * or non-Unicode value. An empty string is a present value. */
typedef const char *(*ZxTerminalEnv)(void *context, const char *name);

enum { ZX_COLOR_NONE, ZX_COLOR_BASIC, ZX_COLOR_256, ZX_COLOR_RGB };

static inline int zx_color_ends(const char *value, const char *suffix) {
  if (!value) {
    return 0;
  }
  size_t n = strlen(value), k = strlen(suffix);
  return n >= k && !memcmp(value + n - k, suffix, k);
}

static inline int zx_color_enabled(const char *value) {
  return value && strcmp(value, "0") != 0;
}

static inline int zx_color_force(const char *value) {
  if (!strcmp(value, "false")) {
    return 0;
  }
  if (*value == '+') {
    ++value;
  }
  if (!*value) {
    return 1;
  }
  size_t level = 0;
  for (; *value; ++value) {
    unsigned digit = (unsigned)(*value - '0');
    if (digit > 9 || level > (SIZE_MAX - digit) / 10) {
      return 1;
    }
    level = level * 10 + digit;
  }
  return level > 3 ? 3 : (int)level;
}

static inline int zx_color_ci(ZxTerminalEnv get, void *ctx) {
  const char *ci = get(ctx, "CI");
  if (ci && (!strcmp(ci, "true") || !strcmp(ci, "1") || !strcmp(ci, "woodpecker"))) {
    return 1;
  }
  if (zx_color_ends(get(ctx, "NODE"), "//heroku/node/bin/node")) {
    return 1;
  }
  static const char *const markers[] = {"CI_NAME",
                                        "GITHUB_ACTION",
                                        "GITLAB_CI",
                                        "NETLIFY",
                                        "TRAVIS",
                                        "CODEBUILD_SRC_DIR",
                                        "BUILDER_OUTPUT",
                                        "GITLAB_DEPLOYMENT",
                                        "NOW_GITHUB_DEPLOYMENT",
                                        "NOW_BUILDER",
                                        "BITBUCKET_DEPLOYMENT",
                                        "GERRIT_PROJECT",
                                        "SYSTEM_TEAMFOUNDATIONCOLLECTIONURI",
                                        "BITRISE_IO",
                                        "BUDDY_WORKSPACE_ID",
                                        "BUILDKITE",
                                        "CIRRUS_CI",
                                        "APPVEYOR",
                                        "CIRCLECI",
                                        "SEMAPHORE",
                                        "DRONE",
                                        "DSARI",
                                        "TDDIUM",
                                        "STRIDER",
                                        "TASKCLUSTER_ROOT_URL",
                                        "JENKINS_URL",
                                        "bamboo.buildKey",
                                        "GO_PIPELINE_NAME",
                                        "HUDSON_URL",
                                        "WERCKER",
                                        "MAGNUM",
                                        "NEVERCODE",
                                        "RENDER",
                                        "SAIL_CI",
                                        "SHIPPABLE"};
  for (size_t i = 0; i < sizeof markers / sizeof *markers; i++) {
    if (get(ctx, markers[i])) {
      return 1;
    }
  }
  return 0;
}

/* The caller supplies the stream's terminal status and host convention. */
static inline int zx_terminal_color_level(int tty, int windows, ZxTerminalEnv get,
                                          void *ctx) {
  const char *force = get(ctx, "FORCE_COLOR");
  int level =
      force ? zx_color_force(force) : zx_color_enabled(get(ctx, "CLICOLOR_FORCE"));
  if (level) {
    return level;
  }
  if (zx_color_enabled(get(ctx, "NO_COLOR"))) {
    return ZX_COLOR_NONE;
  }
  if (!tty && !zx_color_enabled(get(ctx, "IGNORE_IS_TERMINAL"))) {
    return ZX_COLOR_NONE;
  }
  const char *term = get(ctx, "TERM");
  if (term && !strcmp(term, "dumb")) {
    return ZX_COLOR_NONE;
  }
  if (zx_color_ends(term, "direct") || zx_color_ends(term, "truecolor")) {
    return ZX_COLOR_RGB;
  }
  int indexed = zx_color_ends(term, "256") || zx_color_ends(term, "256color");
  int ansi = windows ? (!term || strcmp(term, "cygwin") != 0) : term != NULL;
  const char *color = get(ctx, "COLORTERM");
  if (color && (!strcmp(color, "truecolor") || !strcmp(color, "24bit"))) {
    return ZX_COLOR_RGB;
  }
  ansi |= color != NULL;
  const char *program = get(ctx, "TERM_PROGRAM");
  if (program && !strcmp(program, "iTerm.app")) {
    return ZX_COLOR_RGB;
  }
  if (indexed || (program && !strcmp(program, "Apple_Terminal"))) {
    return ZX_COLOR_256;
  }
  return ansi || zx_color_enabled(get(ctx, "CLICOLOR")) || zx_color_ci(get, ctx)
             ? ZX_COLOR_BASIC
             : ZX_COLOR_NONE;
}
#endif
