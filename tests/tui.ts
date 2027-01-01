import * as tui from "ziran/terminal/tui";

function check(name: string, value: unknown, wanted: unknown): void {
  const a = JSON.stringify(value),
    b = JSON.stringify(wanted);
  if (a !== b) {
    throw new Error(`${name}: ${a} is not ${b}`);
  }
}

function refused(name: string, run: () => void): void {
  let message = "";
  try {
    run();
  } catch (error) {
    message = String(error);
  }
  check(name, message.length > 0, true);
}

const screen = tui.createScreen(12, 4);
check("end of text", tui.put(screen, 1, 1, "héllo 中"), 9);
tui.box(screen, 0, 0, 12, 3, "round", { color: 4 });
tui.put(screen, 2, 3, "abcdef", { bold: true, color: "#ff8800" }, 3);
check("contents", tui.contents(screen), [
  "╭──────────╮",
  "│héllo 中  │",
  "╰──────────╯",
  "  abc"
]);
const first = tui.frame(screen);
check("style", first.includes("\x1b[0;1;38;2;255;136;0mabc"), true);
check("nothing changed", tui.frame(screen), "");
tui.cursor(screen, 3, 1);
check("cursor", tui.frame(screen), "\x1b[?2026h\x1b[?25l\x1b[2;4H\x1b[?25h\x1b[?2026l");
tui.redraw(screen);
check("everything again", tui.frame(screen).length > 60, true);
tui.resize(screen, 3, 1);
tui.fill(screen, 0, 0, 3, 1, "·");
check("after a new size", tui.contents(screen), ["···"]);
tui.clear(screen);
check("cleared", tui.contents(screen), [""]);
refused("size", () => tui.createScreen(0, 1));
refused("color", () => tui.put(screen, 0, 0, "x", { color: "red" }));
refused("line", () => tui.box(screen, 0, 0, 2, 2, "dotted"));
tui.closeScreen(screen);
refused("closed", () => tui.frame(screen));
check("place used again", tui.createScreen(1, 1), screen);

check(
  "columns",
  [tui.columnsOf("中文"), tui.columnsOf("né"), tui.columnsOf("")],
  [4, 2, 0]
);
check(
  "cut",
  [tui.cut("中文字", 5), tui.cut("abc", 3), tui.cut("abcd", 3), tui.cut("中", 1)],
  ["中文…", "abc", "ab…", "…"]
);
check("wrap", tui.wrap("The quick  brown fox\n\njumps", 9), [
  "The quick",
  "brown fox",
  "",
  "jumps"
]);
check("long words", tui.wrap("a abcdefghij b", 4), ["a", "abcd", "efgh", "ij b"]);
check("wide words", tui.wrap("中文字中", 5), ["中文", "字中"]);
check("no text", tui.wrap("", 5), [""]);

const input = tui.createInput();
const names = (events: tui.InputEvent[]): string[] =>
  events.map(
    (e) =>
      `${e.kind}:${e.ctrl ? "ctrl+" : ""}${e.alt ? "alt+" : ""}${e.shift ? "shift+" : ""}${e.key}:${e.text}`
  );
check("keys", names(tui.read(input, "aé\x03\r\x1b[1;2A\x1bx")), [
  "key:a:a",
  "key:é:é",
  "key:ctrl+c:",
  "key:enter:",
  "key:shift+up:",
  "key:alt+x:"
]);
check("half a key", names(tui.read(input, "\x1b[")), []);
check("its end", names(tui.read(input, "3~")), ["key:delete:"]);
check("escape waits", names(tui.read(input, "\x1b")), []);
check("escape", names(tui.flush(input)), ["key:escape:"]);
check("paste", names(tui.read(input, "\x1b[200~two\nlines\x1b[201~")), [
  "paste::two\nlines"
]);
const click = tui.read(input, "\x1b[<0;5;7M")[0];
check("mouse", [click.key, click.x, click.y, click.button], ["press", 4, 6, 1]);
tui.closeInput(input);
refused("closed input", () => tui.read(input, "a"));
console.log("tui: all cases passed");
