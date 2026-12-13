#include <ziran_value.h>
#include "../text/cells.h"

static zx_value unicode_width(zx_value codepoint) {
  return zxv_number(zx_text_cell_width((unsigned)zxv_as_number(codepoint), 0));
}

static zx_value unicode_properties(zx_value codepoint, zx_value preceding) {
  unsigned prior = zxv_is_number(preceding) ? (unsigned)zxv_as_number(preceding) : 0;
  return zxv_number(zx_text_properties((unsigned)zxv_as_number(codepoint), prior, 0));
}

/* Terminal is callable by Lua and C and constructible by TypeScript. Its
 * shared localizations belong to the constructor, not individual screens. */
static void zx_module_init(void) {
  zxv_types("./xterm.types.d.ts");
  zxv_load("./engine");
  zx_value constructor = zxv_import("./xterm/entry.c", "xterm_create");
  zx_value labels = zxv_call0(zxv_import("./xterm/entry.c", "xterm_strings"));
  zxv_set(constructor, zxv_string("strings"), labels);
  zxv_export(
      "Terminal", constructor,
      "{ new (options?: TerminalOptions): Terminal; strings: ILocalizableStrings }");
  zx_value provider =
      zxv_record("version", zxv_string("15.1"), "wcwidth", zxv_callback(unicode_width),
                 "charProperties", zxv_callback(unicode_properties));
  zxv_export("unicode15", provider, "IUnicodeVersionProvider");
  zxv_export("strings", labels, "ILocalizableStrings");
  zxv_export("create", constructor, "(options?: TerminalOptions) => Terminal");
}
