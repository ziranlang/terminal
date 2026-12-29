import { print } from "ziran";
import { close, create, feed, search, selection, utf8 } from "../engine";

export function main() {
  const id = create(3, 48, 20);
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
  print("terminal search passed");
}
