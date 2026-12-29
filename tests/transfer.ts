// A saved engine must continue exactly like the original from any byte of its input.
import { print } from "ziran";
import {
  close,
  create,
  feed,
  info,
  key,
  load,
  output,
  resize,
  save,
  scroll,
  select,
  selection,
  selectionHtml,
  setEncoding,
  snapshot,
  utf8
} from "../engine";

function check(value: boolean, message: string): void {
  if (!value) {
    throw new Error(message);
  }
}

function text(id: number): string {
  select(id, 0, 0, 3);
  const all = selection(id) + selectionHtml(id);
  select(id, 0, 0, 4);
  return all;
}

// The visible cells, all text with its style, the modes seen by keys and the replies.
function describe(id: number): string {
  key(id, "ArrowUp", 0);
  key(id, "Home", 1);
  const replies = (output(id) ?? []).join(" ");
  return JSON.stringify(snapshot(id)) + text(id) + replies + JSON.stringify(info(id));
}

const input = utf8(
  "plain line\r\n" +
    "\x1b[1;31mbold red\x1b[0m \x1b[38;5;200mindexed\x1b[48;2;1;2;3mrgb\x1b[0m\r\n" +
    "wide \u4e2d\u6587 e\u0301 \ud83d\udc68\u200d\ud83d\udc69\u200d\ud83d\udc67 end\r\n" +
    "a long line that wraps over the right margin of this narrow screen twice\r\n" +
    "\x1b]8;;https://example.com/a\x1b\\link\x1b]8;;\x1b\\ \x1b]2;New \u0442itle\x07" +
    "\x1b[?1h\x1b[?2004h\x1b[?1002h\x1b[?1006h\x1b[2;5r\x1b[?6h\x1b[3g\x1b[1;4H\x1bH" +
    "\x1b[1;1H\ttab\x1b(0qqq\x1b(B\x1b[4h\x1b[sins\x1b[4l\x1b7\x1b[33m\x1b[3 q" +
    "\x1b[?1049halternate \x1b[7mreverse\x1b[0m\x1b[2;2Hx\x1b[?1049lback\x1b[6n\x1b8!\r\n" +
    "\x1b]52;c;aGVsbG8=\x07\x1b[r\x1b[?6l\x1b[4;1Hlast\x1bP$qm\x1b\\\x1b[5b done\r\n\r\n\r\n"
);

const whole = create(5, 24, 40);
check(feed(whole, input), "feed");
const expected = describe(whole);
for (let split = 0; split <= input.length; split++) {
  const first = create(5, 24, 40);
  check(feed(first, input.slice(0, split)), "feed");
  const state = save(first);
  check(state !== null, "save");
  const second = load(state ?? "");
  check(second > 0 && second !== first, `load at ${split}`);
  // Saving must not disturb the original, and both must agree halfway.
  check(save(first) === state && save(second) === state, `save at ${split}`);
  check(feed(second, input.slice(split)), "feed");
  const result = describe(second);
  check(result === expected, `split at ${split}\n${result}\n${expected}`);
  close(first);
  close(second);
}

// Fast output keeps compact history rows. They stay equal, in memory and in text.
const bulk = create(24, 80, 5000);
let lines = "";
for (let i = 0; i < 900; i++) {
  lines += `line ${i} of the bulk output\r\n`;
}
for (let i = 0; i < 10; i++) {
  check(feed(bulk, utf8(lines)), "bulk");
}
scroll(bulk, 100);
const packed = save(bulk) ?? "";
const copy = load(packed);
check(copy > 0 && text(copy) === text(bulk), "bulk history");
check(info(copy)?.offset === 100, "scroll offset");
check(resize(copy, 30, 61) && resize(bulk, 30, 61), "resize");
check(text(copy) === text(bulk), "reflow after a move");
check(
  feed(copy, utf8(lines)) && feed(bulk, utf8(lines)) && text(copy) === text(bulk),
  "more"
);

// The decoder keeps half of a character.
const legacy = create(4, 20, 10);
check(setEncoding(legacy, "Shift_JIS") && feed(legacy, [0x93]), "legacy");
const half = load(save(legacy) ?? "");
check(
  feed(half, [0xfa]) && feed(legacy, [0xfa]) && text(half) === text(legacy),
  "half"
);
check(text(half).indexOf("\u65e5") >= 0, "decoded");

// Damaged or foreign data gives no engine.
for (
  let length = 0;
  length < packed.length;
  length += 1 + Math.floor(packed.length / 97)
) {
  check(load(packed.slice(0, length)) === 0, `truncated at ${length}`);
}
check(load(packed + "x") === 0 && load("nonsense") === 0, "foreign");
print(
  "Saved terminal state continues identically at",
  input.length + 1,
  "splits;",
  packed.length,
  "bytes for 5000 rows"
);
