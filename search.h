#ifndef ZIRAN_TERMINAL_SEARCH_H
#define ZIRAN_TERMINAL_SEARCH_H
#include <stddef.h>
#include <stdint.h>

/* Incremental scrollback navigation. Positions are UTF-8 byte offsets. The
 * host resolves stable entry identities before each step. SIZE_MAX means
 * end of entry, including for entries that have not been laid out yet. */
typedef struct {
  size_t index, offset, end;
  size_t bytes, entries;
} ZxSearchFrame;

enum {
  ZX_SEARCH_HIT,
  ZX_SEARCH_MORE,
  ZX_SEARCH_YIELD,
  ZX_SEARCH_HISTORY,
  ZX_SEARCH_DONE
};

/* Start at a visible entry or the appropriate end of the buffer. */
static inline ZxSearchFrame zx_search_start(size_t count, size_t visible,
                                           int backwards) {
  size_t index = visible != SIZE_MAX ? visible : backwards && count ? count - 1 : 0;
  return (ZxSearchFrame){index, backwards ? SIZE_MAX : 0, 0, 0, 0};
}

/* Consume a window, including its overlap. On a hit select the source
 * interval relative to the entry. On a miss advance by the stride only.
 * Stop at a page boundary even when retained headers precede the page. */
static inline int zx_search_step(ZxSearchFrame *f, size_t count, size_t length,
                                 size_t start, size_t end, size_t hit,
                                 size_t hit_end, size_t stride, size_t limit,
                                 int backwards, int page_start, int has_history) {
  if (hit != SIZE_MAX) {
    f->offset = start + hit;
    f->end = start + hit_end;
    return ZX_SEARCH_HIT;
  }
  if (backwards ? start > 0 : end < length) {
    f->offset = backwards ? end - stride : start + stride;
  } else {
    if (backwards) {
      if (!f->index || page_start)
        return has_history ? ZX_SEARCH_HISTORY : ZX_SEARCH_DONE;
      --f->index;
    } else {
      if (!count || f->index >= count - 1) return ZX_SEARCH_DONE;
      ++f->index;
    }
    f->offset = backwards ? SIZE_MAX : 0;
  }
  f->bytes += end - start;
  ++f->entries;
  return f->bytes >= stride || f->entries >= limit ? ZX_SEARCH_YIELD : ZX_SEARCH_MORE;
}
#endif
