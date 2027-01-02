#include "../chords.h"
#include <assert.h>

int main(void) {
  const ZxChord rows[] = {
      {.prefix = 1, .first = 'g', .second = 'g', .any = 1},
      {.prefix = 2, .first = 'x', .second = 'a', .any = 1},
      {.prefix = 2,
       .first = 'x',
       .second = 'a',
       .any = 1,
       .priority = {2},
       .leader = 1,
       .leader_all = 2,
       .leader_exclude = 4},
      {.prefix = 2, .first = 'x', .second = 'a', .any = 1, .priority = {2}},
  };
  ZxChordState s = {0};
  size_t index = 0;
#define STEP(c, k, t, late) zx_chord_advance(&s, rows, 4, c, k, t, late, &index)
  assert(STEP(3, 'g', ZX_CHORD_PRESS, 0) == ZX_CHORD_PENDING);
  assert(STEP(3, 'g', ZX_CHORD_PRESS, 1) == ZX_CHORD_PENDING);
  assert(STEP(3, 'g', ZX_CHORD_PRESS, 0) == ZX_CHORD_COMPLETE && index == 0);
  assert(STEP(3, 'g', ZX_CHORD_PRESS, 0) == ZX_CHORD_PENDING);
  assert(STEP(3, 'x', ZX_CHORD_PRESS, 0) == ZX_CHORD_PENDING && s.persistent);
  assert(STEP(1, 'a', ZX_CHORD_INTERNAL, 1) == ZX_CHORD_IGNORE && s.pending);
  assert(STEP(3, 'a', ZX_CHORD_OTHER, 1) == ZX_CHORD_IGNORE && s.pending);
  assert(STEP(3, 'a', ZX_CHORD_PRESS, 1) == ZX_CHORD_COMPLETE && index == 2);
  assert(STEP(3, 'x', ZX_CHORD_PRESS, 0) == ZX_CHORD_PENDING);
  assert(STEP(3, 'x', ZX_CHORD_PRESS, 0) == ZX_CHORD_CANCEL);
  assert(STEP(7, 'x', ZX_CHORD_PRESS, 0) == ZX_CHORD_PENDING && !s.persistent);
  assert(STEP(3, 'a', ZX_CHORD_PRESS, 0) == ZX_CHORD_PASS);
  assert(STEP(1, 'x', ZX_CHORD_PRESS, 0) == ZX_CHORD_PENDING);
  assert(STEP(1, 0, ZX_CHORD_ESCAPE, 0) == ZX_CHORD_CANCEL);
  assert(zx_chord_completion(NULL, 0, 0, 0, 0) == 0);
  return 0;
}
