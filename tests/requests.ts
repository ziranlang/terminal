import { print } from "ziran";
import * as engine from "../engine";

const id = engine.create(12, 40, 100);
const paint: engine.PaintOptions = {
  width: 400,
  height: 300,
  cellWidth: 10,
  cellHeight: 20,
  cursor: 0xffffff,
  selectionForeground: 0,
  selectionBackground: 0xaaaaaa,
  cursorShape: 1,
  allowBold: true,
  monospace: true,
  blink: true,
  full: true
};

function feed(text: string): void {
  engine.feed(id, engine.utf8(text));
}

/** What the program reads after sending TEXT. */
function answer(text: string): string {
  feed(text);
  const bytes = engine.output(id) ?? [];
  let result = "";
  for (let i = 0; i < bytes.length; i++) {
    result += String.fromCharCode(bytes[i]);
  }
  return result;
}

function expect(what: string, actual: unknown, expected: unknown): void {
  const a = JSON.stringify(actual);
  const b = JSON.stringify(expected);
  if (a !== b) {
    throw new Error(`${what}: ${a} instead of ${b}`);
  }
}

function commands(kind: number): engine.PaintCommand[] {
  return (engine.paint(id, paint) ?? []).filter((command) => command[0] === kind);
}

/** The filled rectangles in one color as x, y, width, height. */
function rectangles(color: number): unknown[] {
  return commands(1)
    .filter((command) => command[5] === color)
    .map((command) => command.slice(1, 5));
}

function copied(): string {
  engine.select(id, 0, 0, 3);
  const text = (engine.selection(id) ?? "").trimEnd();
  engine.select(id, 0, 0, 4);
  return text;
}

export function main() {
  engine.colors(id, 0xcccccc, 0x101010, false);

  // Colors of a program cover the profile until a reset.
  expect("foreground", answer("\x1b]10;?\x1b\\"), "\x1b]10;rgb:cccc/cccc/cccc\x1b\\");
  expect(
    "bell ends the answer",
    answer("\x1b]11;?\x07"),
    "\x1b]11;rgb:1010/1010/1010\x07"
  );
  expect(
    "palette",
    answer("\x1b]4;1;#123456;1;?\x07"),
    "\x1b]4;1;rgb:1212/3434/5656\x07"
  );
  expect(
    "split request",
    answer("\x1b]4;20") + answer("0;red;200;?\x07"),
    "\x1b]4;200;rgb:ffff/0000/0000\x07"
  );
  feed("\x1b]10;rgb:0/f/0\x07\x1b]11;#000080\x07\x1b[31mA\x1b[38;5;200mB\x1b[mC");
  expect("program background", commands(0)[0][5], 0x000080 + 1);
  expect(
    "program colors",
    commands(2).map((command) => [command[8], command[5]]),
    [
      ["A", 0x123456],
      ["B", 0xff0000],
      ["C", 0x00ff00]
    ]
  );
  engine.colors(id, 0xdddddd, 0x202020, false);
  expect(
    "a profile change waits",
    answer("\x1b]10;?\x07"),
    "\x1b]10;rgb:0000/ffff/0000\x07"
  );
  expect(
    "wrong colors",
    answer("\x1b]10;none\x07\x1b]10;rgb:1/2\x07\x1b]4;256;red\x07\x1b]10;?\x07"),
    "\x1b]10;rgb:0000/ffff/0000\x07"
  );
  feed(`\x1b]10;${"x".repeat(9000)}\x07`);
  expect(
    "one entry back",
    answer("\x1b]104;1\x07\x1b]4;200;?\x07"),
    "\x1b]4;200;rgb:ffff/0000/0000\x07"
  );
  feed("\x1b]110\x07");
  expect("foreground back", answer("\x1b]10;?\x07"), "\x1b]10;rgb:dddd/dddd/dddd\x07");
  feed("\x1bc");
  expect("all back", answer("\x1b]11;?\x07"), "\x1b]11;rgb:2020/2020/2020\x07");
  expect("own background gone", commands(0)[0][5], 0);

  // The size of the window. Titles are never typed back.
  expect("cells", answer("\x1b[18t"), "\x1b[8;12;40t");
  expect("title", answer("\x1b]2;rm\x07\x1b[21t"), "\x1b]l\x1b\\");
  feed("\x1b[22;0t\x1b]2;other\x07\x1b[23;0t");
  expect("title stack", engine.info(id)?.title, "rm");

  // A copy keeps a tab until something is written over it.
  feed("\x1bca\tb\r\nc\td\x1b[2;4Hx");
  expect("tabs", copied(), "a\tb\nc  x    d");

  // Clearing the screen keeps it in the history. Erased cells do not split a line.
  feed("\x1bcold\x1b[2J\x1b[Hnew");
  expect("cleared screen", copied(), "old\nnew");
  feed(`\x1bc${"w".repeat(40)}\x1b[SY`);
  expect("erased wrap", copied(), `${"w".repeat(40)}\nY`);

  // Styles use the text color, their own color or two thirds of it.
  feed("\x1bc\x1b[?25l\x1b[2mf\x1b[m\x1b[4;58;2;255;0;255ms\x1b[21md\x1b[53;59mo");
  expect("faint", commands(2)[0][5], 0x939393);
  expect("underlines", rectangles(0xff00ff), [
    [16, 21, 10, 1],
    [26, 21, 10, 1],
    [26, 23, 10, 1]
  ]);
  expect("overline", rectangles(0xdddddd).slice(-1), [[36, 4, 10, 1]]);

  // A moved session keeps what its program asked for.
  feed("\x1b]12;#00ff00\x07\x1b[22t\x1b]2;kept\x07");
  const state = engine.save(id) ?? "";
  engine.close(id);
  const moved = engine.load(state);
  engine.feed(moved, engine.utf8("\x1b]12;?\x07\x1b[23t"));
  expect("moved color", engine.output(moved)?.length, 24);
  expect("moved title", engine.info(moved)?.title, "");
  engine.close(moved);
  print("terminal requests passed");
}
