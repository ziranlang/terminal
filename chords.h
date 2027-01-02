#ifndef ZIRAN_TERMINAL_CHORDS_H
#define ZIRAN_TERMINAL_CHORDS_H

#include <stddef.h>
#include <stdint.h>

/* Two-stroke shortcuts over caller-defined key IDs. Keep the exact prefix ID
 * separate from the key it matches: aliases can open different menus. */
typedef struct {
  uint32_t prefix, first, second;
  uint32_t any, all, exclude;
  uint32_t priority[4]; /* Most significant context preference first. */
  uint32_t leader, leader_all, leader_exclude;
} ZxChord;

typedef struct {
  uint32_t prefix, first, context, pending, persistent;
} ZxChordState;

enum {
  ZX_CHORD_PASS,
  ZX_CHORD_PENDING,
  ZX_CHORD_COMPLETE,
  ZX_CHORD_CANCEL,
  ZX_CHORD_IGNORE
};

enum { ZX_CHORD_PRESS, ZX_CHORD_OTHER, ZX_CHORD_INTERNAL, ZX_CHORD_ESCAPE };

static inline int zx_chord_active(const ZxChord *b, uint32_t context) {
  return (context & b->any) && (context & b->all) == b->all && !(context & b->exclude);
}

/* The same winner drives both dispatch and the list of available completions.
 * Equal priorities preserve declaration order. Return n for no match. */
static inline size_t zx_chord_completion(const ZxChord *rows, size_t n,
                                         uint32_t context, uint32_t prefix,
                                         uint32_t key) {
  size_t best = n;
  unsigned score = 0;
  for (size_t i = 0; i < n; ++i) {
    const ZxChord *b = rows + i;
    if (b->prefix != prefix || b->second != key || !zx_chord_active(b, context)) {
      continue;
    }
    unsigned value = 0;
    for (unsigned j = 0; j < 4; ++j) {
      value = 2 * value + !!(context & b->priority[j]);
    }
    if (best == n || value > score) {
      best = i;
      score = value;
    }
  }
  return best;
}

static inline int zx_chord_expire(ZxChordState *s, uint32_t context, int timed_out) {
  if (!s->pending || (s->context == context && (!timed_out || s->persistent))) {
    return 0;
  }
  s->pending = 0;
  return 1;
}

/* A missed completion can itself begin a new sequence. Internal events never
 * disturb pending input. The host supplies the clock and interprets row IDs. */
static inline int zx_chord_advance(ZxChordState *s, const ZxChord *rows, size_t n,
                                   uint32_t context, uint32_t key, int kind,
                                   int timed_out, size_t *index) {
  if (kind == ZX_CHORD_INTERNAL) {
    return ZX_CHORD_IGNORE;
  }
  zx_chord_expire(s, context, timed_out);
  if (kind == ZX_CHORD_OTHER) {
    return s->pending ? ZX_CHORD_IGNORE : ZX_CHORD_PASS;
  }
  if (s->pending) {
    s->pending = 0;
    if (kind == ZX_CHORD_ESCAPE || (s->persistent && s->first == key)) {
      return ZX_CHORD_CANCEL;
    }
    *index = zx_chord_completion(rows, n, context, s->prefix, key);
    if (*index < n) {
      return ZX_CHORD_COMPLETE;
    }
  }
  for (size_t i = 0; i < n; ++i) {
    const ZxChord *b = rows + i;
    if (b->first != key || !zx_chord_active(b, context)) {
      continue;
    }
    if (!s->pending) {
      *index = i;
      s->prefix = b->prefix;
      s->first = key;
      s->context = context;
      s->pending = 1;
      s->persistent = 0;
    }
    if (b->prefix == s->prefix && b->leader &&
        (context & b->leader_all) == b->leader_all && !(context & b->leader_exclude)) {
      s->persistent = 1;
      break;
    }
  }
  return s->pending ? ZX_CHORD_PENDING : ZX_CHORD_PASS;
}
#endif
