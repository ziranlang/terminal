// National replacement characters from xterm.js 6.0.0, common/data/Charsets
// (MIT, see LICENSE). Install them as ISO 2022 decoders on the common VT.
// The shared engine already supplies US and British character sets.
static void decode_national(VTermEncoding *encoding, void *data, uint32_t cp[],
                            int *count, int capacity, const char bytes[], size_t *pos,
                            size_t length) {
  // Columns follow the order of replacement positions in the ASCII table.
  static const char positions[] = "#@[\\]^_`{|}~";
  static const char flags[] = "45RQKY6Z7=";
  static const uint16_t sets[][12] = {
      {0xa3, 0xbe, 'i', 0xbd, '|', 0, 0, 0, 0xa8, 'f', 0xbc, 0xb4},    // Dutch
      {0, 0, 0xc4, 0xd6, 0xc5, 0xdc, 0, 0xe9, 0xe4, 0xf6, 0xe5, 0xfc}, // Finnish
      {0xa3, 0xe0, 0xb0, 0xe7, 0xa7, 0, 0, 0, 0xe9, 0xf9, 0xe8, 0xa8}, // French
      {0, 0xe0, 0xe2, 0xe7, 0xea, 0xee, 0, 0xf4, 0xe9, 0xf9, 0xe8,
       0xfb},                                                       // French Canadian
      {0, 0xa7, 0xc4, 0xd6, 0xdc, 0, 0, 0, 0xe4, 0xf6, 0xfc, 0xdf}, // German
      {0xa3, 0xa7, 0xb0, 0xe7, 0xe9, 0, 0, 0xf9, 0xe0, 0xf2, 0xe8, 0xec}, // Italian
      {0, 0xc4, 0xc6, 0xd8, 0xc5, 0xdc, 0, 0xe4, 0xe6, 0xf8, 0xe5,
       0xfc},                                                       // Norwegian/Danish
      {0xa3, 0xa7, 0xa1, 0xd1, 0xbf, 0, 0, 0, 0xb0, 0xf1, 0xe7, 0}, // Spanish
      {0, 0xc9, 0xc4, 0xd6, 0xc5, 0xdc, 0, 0xe9, 0xe4, 0xf6, 0xe5, 0xfc}, // Swedish
      {0xf9, 0xe0, 0xe9, 0xe7, 0xea, 0xee, 0xe8, 0xf4, 0xe4, 0xf6, 0xfc, 0xfb} // Swiss
  };
  char flag = *(char *)data;
  // DEC's y/z in the pinned VT use the slanted variants of these symbols.
  if (flag == '0') {
    VTermEncoding *dec = vterm_lookup_encoding(ENC_SINGLE_94, flag);
    int first = *count;
    dec->decode(dec, data, cp, count, capacity, bytes, pos, length);
    for (int i = first; i < *count; i++) {
      if (cp[i] == 0x2a7d) {
        cp[i] = 0x2264;
      }
      if (cp[i] == 0x2a7e) {
        cp[i] = 0x2265;
      }
    }
    return;
  }
  const char *set = strchr(flags, flag);
  while (*count < capacity && *pos < length) {
    unsigned value = (unsigned char)bytes[*pos];
    if (value < 32 || value >= 127) {
      break;
    }
    const char *key = strchr(positions, value);
    int replacement = key && set ? sets[set - flags][key - positions] : 0;
    cp[(*count)++] = replacement ? replacement : value;
    (*pos)++;
  }
}

static int designate(XTerm *t, const char *bytes) {
  static VTermEncoding national = {.decode = decode_national};
  char selector = bytes[0], flag = bytes[1];
  if (selector == '/') {
    return 1;
  }
  if (selector == '-') {
    selector = ')';
  }
  if (selector == '.') {
    selector = '*';
  }
  if (flag == 'B' || flag == 'A') {
    char mapped[] = {selector, flag, 0};
    return t->next->escape(mapped, 2, t->state);
  }
  if (flag == 'C') {
    flag = '5';
  }
  if (flag == 'E') {
    flag = '6';
  }
  if (flag == 'H') {
    flag = '7';
  }
  if (!strchr("045RQKY6Z7=", flag)) {
    return 0;
  }
  VTermEncodingInstance *instance = &t->state->encoding[selector - '('];
  instance->enc = &national;
  instance->data[0] = flag;
  return 1;
}
