import { print } from "ziran";
import {
  close,
  create,
  feed,
  search,
  select,
  selection,
  selectionHtml,
  utf8
} from "../engine";

export function main() {
  let id = create(3, 48, 20);
  const check = (ok: boolean, label: string) => {
    if (!ok) {
      throw new Error(label + ": " + selection(id));
    }
  };
  feed(id, utf8("needle NeedLE needleX NEEDLE\r\nnext\r\n界 😀 foo42\r\nend"));
  check(search(id, "needle", -1, {}) === 1 && selection(id) === "NEEDLE", "newest");
  check(
    search(id, "needle", -1, { wholeWord: true }) === 1 && selection(id) === "NeedLE",
    "whole word"
  );
  check(
    search(id, "needle", -1, { matchCase: true }) === 1 && selection(id) === "needle",
    "case"
  );
  check(
    search(id, "needle", -1, { wrap: false }) === 0 && selection(id) === "needle",
    "no wrap"
  );
  check(
    search(id, "needle", -1, {}) === 1 && selection(id) === "NEEDLE",
    "reverse wrap"
  );
  check(
    search(id, "needle", 1, {}) === 1 && selection(id) === "needle",
    "forward wrap"
  );
  check(search(id, "needle", 1, {}) === 1 && selection(id) === "NeedLE", "next on row");
  check(
    search(id, "FOO[0-9]+$", 1, { regex: true, restart: true }) === 1 &&
      selection(id) === "foo42",
    "regex after wide cells"
  );
  check(
    search(id, "[", 1, { regex: true }) === -1 && selection(id) === "foo42",
    "invalid expression"
  );
  check(search(id, "^", 1, { regex: true }) === 0, "empty match");
  check(
    search(id, "界", -1, { wholeWord: true, restart: true }) === 1 &&
      selection(id) === "界",
    "wide word"
  );
  close(id);
  id = create(2, 8, 20);
  feed(id, utf8("12345 Needle neEDle\r\nabc\r\ndef\r\nxx😀界 Note45"));
  check(
    search(id, "needle", 1, { wholeWord: true }) === 1 && selection(id) === "Needle",
    "wrapped history"
  );
  check(
    search(id, "needle", 1, {}) === 1 && selection(id) === "neEDle",
    "second wrapped match"
  );
  check(search(id, "needle", 1, { wrap: false }) === 0, "stop at end");
  check(search(id, "needle", 1, {}) === 1 && selection(id) === "Needle", "wrap around");
  check(
    search(id, "needle", -1, {}) === 1 && selection(id) === "neEDle",
    "reverse from wrapped selection"
  );
  check(search(id, "abcdef", 1, {}) === 0, "hard break");
  check(
    search(id, "界 Note[0-9]+$", -1, { regex: true, restart: true }) === 1 &&
      selection(id) === "界 Note45",
    "wide wrapped regex"
  );
  check(
    search(id, "ote45", -1, { wholeWord: true, restart: true }) === 0,
    "whole word across wrap"
  );
  close(id);
  id = create(2, 8, 20);
  feed(
    id,
    utf8("\x1b[1;3;4;9;38;2;18;52;86;48;2;101;67;33m<&>界abcdef\x1b[7mX\r\n\x1b[0mnext")
  );
  select(id, 0, 0, 3);
  const html = selectionHtml(id);
  check(selection(id) === "<&>界abcdefX\nnext", "plain selection");
  for (const token of [
    "<pre>",
    "&lt;&amp;&gt;界",
    "color:#123456;background-color:#654321",
    "color:#654321;background-color:#123456",
    "font-weight:bold",
    "font-style:italic",
    "underline line-through",
    "</span>\n<span",
    "next</span></pre>"
  ]) {
    check(html.indexOf(token) >= 0, token + " in " + html);
  }
  close(id);
  id = create(2, 8, 20);
  feed(id, utf8("1234567界test\r\nend"));
  check(
    search(id, "67界test", 1, {}) === 1 && selection(id) === "67界test",
    "wide wrap at margin"
  );
  close(id);
  id = create(2, 8, 20);
  feed(id, utf8("word abcdef"));
  select(id, 1, 1, 6);
  check(selection(id) === "abcdef", "wrapped word selection");
  close(id);
  print("terminal search and rich selection passed");
}
