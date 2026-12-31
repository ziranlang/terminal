#ifndef ZIRAN_TERMINAL_WRAP_H
#define ZIRAN_TERMINAL_WRAP_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* Adapted from textwrap 0.16.2 and smawk 0.3.2 (MIT, WRAP-LICENSE.txt).
 * A fragment's gap is omitted at a break and its suffix appears only there. */
typedef struct {
  size_t cells, gap, suffix;
} ZxWrapFragment;

typedef struct {
  double prefix, cost;
  size_t previous, candidate;
} ZxWrapPoint;

typedef struct {
  const ZxWrapFragment *words;
  ZxWrapPoint *points;
  size_t count;
  double first, rest;
} ZxWrapPlan;

static inline double zx_wrap_cost(const ZxWrapPlan *p, size_t i, size_t j) {
  const ZxWrapFragment *last = p->words + j - 1;
  double target = i ? p->rest : p->first;
  double width = p->points[j].prefix - p->points[i].prefix - last->gap + last->suffix;
  double cost = p->points[i].cost + 1000;
  if (width > target) {
    cost += (width - target) * 2500;
  } else if (j < p->count) {
    double gap = target - width;
    cost += gap * gap;
  } else if (i + 1 == j && width < target / 4) {
    cost += 25;
  }
  return last->suffix ? cost + 25 : cost;
}

/* SMAWK reduction. Columns are an arithmetic progression. The reduced row
 * stacks of all recursive levels together fit in twice the column count. */
static void zx_wrap_minima(ZxWrapPlan *p, const size_t *rows, size_t nr, size_t first,
                           size_t step, size_t nc, size_t *stack) {
  size_t used = 0;
  for (size_t i = 0; i < nr; i++) {
    while (used) {
      size_t col = first + (used - 1) * step;
      if (zx_wrap_cost(p, stack[used - 1], col) <= zx_wrap_cost(p, rows[i], col)) {
        break;
      }
      used--;
    }
    if (used < nc) {
      stack[used++] = rows[i];
    }
  }
  if (nc > 1) {
    zx_wrap_minima(p, stack, used, first + step, step * 2, nc / 2, stack + used);
  }
  size_t at = 0;
  for (size_t k = 0; k < nc; k += 2) {
    size_t col = first + k * step;
    size_t stop = k + 1 < nc ? p->points[col + step].candidate : stack[used - 1];
    size_t best = stack[at];
    double cost = zx_wrap_cost(p, best, col);
    while (stack[at] != stop) {
      size_t row = stack[++at];
      double next = zx_wrap_cost(p, row, col);
      if (next < cost) {
        cost = next;
        best = row;
      }
    }
    p->points[col].candidate = best;
  }
}

/* Online column minima only query rows whose prefix costs are final. Keep
 * earlier ties, including when a tentative block is revisited. */
static inline void zx_wrap_solve(ZxWrapPlan *p, size_t *scratch) {
  size_t base = 0, through = 0, seen = 0;
  for (size_t j = 1; j <= p->count; j++) {
    if (j > through) {
      size_t rows = j - base;
      through = j + rows - 1;
      if (through > p->count) {
        through = p->count;
      }
      for (size_t k = 0; k < rows; k++) {
        scratch[k] = base + k;
      }
      zx_wrap_minima(p, scratch, rows, j, 1, through - j + 1, scratch + rows);
      for (size_t k = j; k <= through; k++) {
        ZxWrapPoint *point = p->points + k;
        double cost = zx_wrap_cost(p, point->candidate, k);
        if (k > seen || cost < point->cost) {
          point->cost = cost;
          point->previous = point->candidate;
        }
      }
      if (through > seen) {
        seen = through;
      }
    } else {
      double diagonal = zx_wrap_cost(p, j - 1, j);
      if (diagonal < p->points[j].cost) {
        p->points[j].cost = diagonal;
        p->points[j].previous = j - 1;
      } else if (zx_wrap_cost(p, j - 1, through) >= p->points[through].cost) {
        continue;
      }
      base = j - 1;
      through = j;
    }
  }
}

/* Write exclusive fragment ends to max(1, count) slots. Empty input yields
 * one empty row. Zero return means the workspace could not be allocated. */
static inline size_t zx_terminal_wrap(const ZxWrapFragment *words, size_t count,
                                      size_t first, size_t rest, int optimal,
                                      size_t *ends) {
  if (!count || !optimal) {
    size_t lines = 0, start = 0;
    double width = 0;
    for (size_t i = 0; i < count; i++) {
      if (i > start &&
          width + words[i].cells + words[i].suffix > (lines ? rest : first)) {
        ends[lines++] = i;
        start = i;
        width = 0;
      }
      width += (double)words[i].cells + words[i].gap;
    }
    ends[lines++] = count;
    return lines;
  }
  if (count >= SIZE_MAX / sizeof(ZxWrapPoint) ||
      count > SIZE_MAX / (3 * sizeof(size_t))) {
    return 0;
  }
  ZxWrapPoint *points = malloc((count + 1) * sizeof(ZxWrapPoint));
  size_t *scratch = malloc(3 * count * sizeof(size_t));
  if (!points || !scratch) {
    free(points);
    free(scratch);
    return 0;
  }
  ZxWrapPlan plan = {words, points, count, first ? first : 1, rest ? rest : 1};
  points[0].prefix = points[0].cost = 0;
  for (size_t i = 0; i < count; i++) {
    points[i + 1].prefix = points[i].prefix + ((double)words[i].cells + words[i].gap);
  }
  zx_wrap_solve(&plan, scratch);
  free(scratch);
  size_t lines = 0;
  for (size_t pos = count; pos; pos = points[pos].previous) {
    ends[lines++] = pos;
  }
  free(points);
  for (size_t i = 0; i < lines / 2; i++) {
    size_t swap = ends[i];
    ends[i] = ends[lines - i - 1];
    ends[lines - i - 1] = swap;
  }
  return lines;
}
#endif
