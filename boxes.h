/* Box-drawing, block and sextant characters. They are computed from the cell,
 * so neighbors join at every cell size. Included by paint.h. */
#include <math.h>

/* The weights of the left, right, upper and lower arm of U+2500 to U+257F, two
 * bits each. Arcs and diagonals have none. */
enum { BOX_LIGHT = 1, BOX_HEAVY, BOX_DOUBLE };

static const uint8_t box_arms[128] = {
    0x05, 0x0a, 0x50, 0xa0, 0x05, 0x0a, 0x50, 0xa0, 0x05, 0x0a, 0x50, 0xa0, 0x44,
    0x48, 0x84, 0x88, 0x41, 0x42, 0x81, 0x82, 0x14, 0x18, 0x24, 0x28, 0x11, 0x12,
    0x21, 0x22, 0x54, 0x58, 0x64, 0x94, 0xa4, 0x68, 0x98, 0xa8, 0x51, 0x52, 0x61,
    0x91, 0xa1, 0x62, 0x92, 0xa2, 0x45, 0x46, 0x49, 0x4a, 0x85, 0x86, 0x89, 0x8a,
    0x15, 0x16, 0x19, 0x1a, 0x25, 0x26, 0x29, 0x2a, 0x55, 0x56, 0x59, 0x5a, 0x65,
    0x95, 0xa5, 0x66, 0x69, 0x96, 0x99, 0x6a, 0x9a, 0xa6, 0xa9, 0xaa, 0x05, 0x0a,
    0x50, 0xa0, 0x0f, 0xf0, 0x4c, 0xc4, 0xcc, 0x43, 0xc1, 0xc3, 0x1c, 0x34, 0x3c,
    0x13, 0x31, 0x33, 0x5c, 0xf4, 0xfc, 0x53, 0xf1, 0xf3, 0x4f, 0xc5, 0xcf, 0x1f,
    0x35, 0x3f, 0x5f, 0xf5, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x10, 0x04, 0x40, 0x02, 0x20, 0x08, 0x80, 0x09, 0x90, 0x06, 0x60,
};

typedef struct {
  zx_value commands;
  unsigned color;
  int x, y, width, height;
} BoxCell;

static void box_fill(const BoxCell *cell, int left, int top, int right, int bottom,
                     int opacity) {
  left = left < 0 ? 0 : left;
  top = top < 0 ? 0 : top;
  right = right > cell->width ? cell->width : right;
  bottom = bottom > cell->height ? cell->height : bottom;
  if (left < right && top < bottom) {
    paint_command(cell->commands, TERMINAL_PAINT_RECT, cell->x + left, cell->y + top,
                  right - left, bottom - top, cell->color, opacity, false, zxv_null());
  }
}

/* Draw one of the two arms along an axis. Coordinates run along the arm and
 * then across it. A double line stops at the crossing line on its own side. */
static void box_arm(const BoxCell *cell, const int *weights, bool vertical, int end,
                    int light, int dashes) {
  const int *along = weights + (vertical ? 2 : 0),
            *cross = weights + (vertical ? 0 : 2);
  const int sizes[] = {0, light, light + 2, 3 * light};
  int length = vertical ? cell->height : cell->width;
  int breadth = vertical ? cell->width : cell->height;
  int band = sizes[cross[0]] > sizes[cross[1]] ? sizes[cross[0]] : sizes[cross[1]];
  bool twin = cross[0] == BOX_DOUBLE || cross[1] == BOX_DOUBLE;
  bool pair = along[end] == BOX_DOUBLE;
  int size = sizes[along[end]], first = (breadth - size) / 2;
  int origin = (length - band) / 2;
  for (int line = 0; line < (pair ? 2 : 1); line++) {
    int reach = band; /* How far the arm runs into the crossing lines. */
    if (twin && (pair ? cross[line] == BOX_DOUBLE : cross[0] && cross[1])) {
      reach = light;
    }
    int stop = end ? origin + band - reach : origin + reach;
    if (!band || (twin && !pair && along[!end])) {
      stop = length / 2;
    }
    int from = end ? stop : 0, to = end ? length : stop;
    int low = first + line * 2 * light, high = low + (pair ? light : size);
    int units = 5 * dashes - 2; /* Three for a dash and two for a gap. */
    for (int dash = 0; dash < (dashes ? dashes : 1); dash++) {
      int a = from, b = to;
      if (dashes) {
        a = (length * 5 * dash + units / 2) / units;
        b = (length * (5 * dash + 3) + units / 2) / units;
      }
      if (vertical) {
        box_fill(cell, low, a, high, b, 255);
      } else {
        box_fill(cell, a, low, b, high, 255);
      }
    }
  }
}

/* The distance of a pixel from an arc or a diagonal. */
static double box_distance(const BoxCell *cell, uint32_t code, double x, double y,
                           int light) {
  double width = cell->width, height = cell->height;
  if (code >= 0x2571) {
    double size = sqrt(width * width + height * height);
    double rising = fabs(height * x + width * y - width * height) / size;
    double falling = fabs(height * x - width * y) / size;
    return code == 0x2571                       ? rising
           : code == 0x2572 || falling < rising ? falling
                                                : rising;
  }
  /* Mirror each arc so that it runs from the lower edge to the right one. */
  double middle_x = (cell->width - light) / 2 + light / 2.0;
  double middle_y = (cell->height - light) / 2 + light / 2.0;
  x = code == 0x256e || code == 0x256f ? middle_x - x : x - middle_x;
  y = code >= 0x256f ? middle_y - y : y - middle_y;
  double radius = (width < height ? width : height) / 2;
  if (x >= radius || y >= radius) {
    return x >= radius && y >= radius ? width : fabs(x >= radius ? y : x);
  }
  x -= radius;
  y -= radius;
  return fabs(sqrt(x * x + y * y) - radius);
}

static void box_curve(const BoxCell *cell, uint32_t code, int light) {
  for (int y = 0; y < cell->height; y++) {
    int start = 0, shade = 0;
    for (int x = 0; x <= cell->width; x++) {
      int next = 0;
      if (x < cell->width) {
        double cover =
            light / 2.0 + .5 - box_distance(cell, code, x + .5, y + .5, light);
        next = cover >= 1 ? 255 : cover <= 0 ? 0 : (int)(cover * 255);
      }
      if (next != shade) {
        if (shade) {
          box_fill(cell, start, y, x, y + 1, shade);
        }
        start = x;
        shade = next;
      }
    }
  }
}

/* Fill the parts of a grid of two columns whose bits are set, row by row. */
static void box_parts(const BoxCell *cell, int bits, int rows) {
  for (int part = 0; part < rows * 2; part++) {
    if (bits >> part & 1) {
      int row = part / 2, middle = cell->width / 2;
      int around = (rows - 1) / 2; /* Thirds round to the nearest pixel. */
      box_fill(cell, part & 1 ? middle : 0, (cell->height * row + around) / rows,
               part & 1 ? cell->width : middle,
               (cell->height * (row + 1) + around) / rows, 255);
    }
  }
}

static void box_block(const BoxCell *cell, uint32_t code) {
  static const uint8_t quadrants[] = {4, 8, 1, 13, 9, 7, 11, 2, 6, 14};
  int width = cell->width, height = cell->height;
  int size = (int)(code & 15);
  if (code == 0x2580) {
    box_fill(cell, 0, 0, width, height / 2, 255);
  } else if (code <= 0x2588) {
    box_fill(cell, 0, height * (8 - size) / 8, width, height, 255);
  } else if (code <= 0x258f) {
    int filled = width * (16 - size) / 8;
    box_fill(cell, 0, 0, filled ? filled : 1, height, 255);
  } else if (code == 0x2590) {
    box_fill(cell, width / 2, 0, width, height, 255);
  } else if (code <= 0x2593) {
    box_fill(cell, 0, 0, width, height, size * 64);
  } else if (code == 0x2594) {
    box_fill(cell, 0, 0, width, height < 8 ? 1 : height / 8, 255);
  } else if (code == 0x2595) {
    box_fill(cell, width * 7 / 8, 0, width, height, 255);
  } else {
    box_parts(cell, quadrants[code - 0x2596], 2);
  }
}

/* Whether CODE is such a character, which is then painted. */
static bool paint_box(zx_value commands, uint32_t code, unsigned color, int x, int y,
                      int width, int height, int light) {
  BoxCell cell = {commands, color, x, y, width, height};
  if (code >= 0x1fb00 && code <= 0x1fb3b) {
    /* The sextants leave out the two half blocks. */
    int bits = (int)(code - 0x1fb00) + 1;
    bits += bits >= 21;
    box_parts(&cell, bits + (bits >= 42), 3);
  } else if (code >= 0x2580 && code <= 0x259f) {
    box_block(&cell, code);
  } else if (code >= 0x256d && code <= 0x2573) {
    box_curve(&cell, code, light);
  } else if (code >= 0x2500 && code <= 0x257f) {
    int arms = box_arms[code - 0x2500], weights[4];
    int dashes = code >= 0x2504 && code <= 0x2507   ? 3
                 : code >= 0x2508 && code <= 0x250b ? 4
                 : code >= 0x254c && code <= 0x254f ? 2
                                                    : 0;
    for (int arm = 0; arm < 4; arm++) {
      weights[arm] = arms >> (arm * 2) & 3;
    }
    for (int arm = 0; arm < 4; arm++) {
      if (weights[arm] && (!dashes || !(arm & 1))) {
        box_arm(&cell, weights, arm > 1, arm & 1, light, dashes);
      }
    }
  } else {
    return false;
  }
  return true;
}
