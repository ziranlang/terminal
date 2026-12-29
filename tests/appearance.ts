import { print } from "ziran";
import * as engine from "../engine";

const id = engine.create(4, 24, 100);
const options: engine.PaintOptions = {
  width: 400,
  height: 100,
  cellWidth: 10,
  cellHeight: 20,
  cursor: 0xffffff,
  selectionForeground: 0,
  selectionBackground: 0xaaaaaa,
  cursorShape: 1,
  allowBold: true,
  monospace: true,
  blink: true
};

function feed(text: string): void {
  engine.feed(id, engine.utf8(text));
}

function expect(what: string, actual: unknown, expected: unknown): void {
  const a = JSON.stringify(actual);
  const b = JSON.stringify(expected);
  if (a !== b) {
    throw new Error(`${what}: ${a} instead of ${b}`);
  }
}

/** Every drawn text with its color. */
function texts(changes: Partial<engine.PaintOptions>): unknown[] {
  const commands = engine.paint(id, { ...options, ...changes }) ?? [];
  return commands.filter((item) => item.length === 9).map((item) => [item[8], item[5]]);
}

export function main() {
  engine.colors(id, 0xcccccc, 0x000000, false);
  feed("\x1b[?25l\x1b[1mab\x1b[31mcd\x1b[0;31mef\x1b[0;5mgh\x1b[0mij\r\n");
  const red = texts({ full: true })[1] as [string, number];
  const bright = texts({ full: true, boldIsBright: true })[1] as [string, number];
  expect("bold keeps red", red[0], "cd");
  expect("bold brightens red", bright[0] === "cd" && bright[1] !== red[1], true);
  const colored = texts({ full: true, boldColor: 0x123456 });
  expect("bold default text", colored[0], ["ab", 0x123456]);
  expect("bold red", colored[1], red);
  expect("normal red", colored[2], ["ef", red[1]]);
  expect("blinking text", colored.slice(3), [
    ["g", 0xcccccc],
    ["h", 0xcccccc],
    ["ij", 0xcccccc]
  ]);

  // Only the rows with blinking text change with it.
  feed("still");
  texts({});
  expect("nothing to draw", engine.paint(id, options), null);
  const hidden = texts({ textVisible: false });
  expect("hidden text", [hidden.length, hidden[3]], [4, ["ij", 0xcccccc]]);
  expect("still hidden", engine.paint(id, { ...options, textVisible: false }), null);
  expect("shown again", texts({}).length, 6);

  // The cursor can have a text color of its own.
  feed("\x1b[?25h\x1b[H");
  expect("cursor text", texts({ cursorForeground: 0x00ff00 })[0], ["a", 0x00ff00]);
  expect("inverse cursor", texts({ full: true })[0], ["a", 0]);

  // Chosen marks belong to a word for a double-click, but not for whole word search.
  feed("\x1b[2J\x1b[Hsee ~/a-b/c.txt:12 \u{1d11e}x");
  function word(column: number): string {
    engine.select(id, 0, column, 6);
    return engine.selection(id);
  }
  expect("plain word", word(6), "a");
  engine.textRules(id, "-./~\u{1d11e}", true);
  expect("path", word(6), "~/a-b/c.txt");
  expect("number", word(16), "12");
  expect("wide mark", word(20), "\u{1d11e}x");
  expect(
    "whole word",
    engine.search(id, "a", -1, { wholeWord: true, restart: true }),
    1
  );

  // Lines on the screen wrap again at a new width, unless that is off.
  function widths(rewrap: boolean): string[] {
    feed("\x1b[2J\x1b[Habcdefghij");
    engine.textRules(id, "", rewrap);
    engine.resize(id, 4, 6);
    engine.resize(id, 4, 24);
    const lines = engine.snapshot(id)?.lines ?? [];
    return lines
      .slice(0, 2)
      .map((line) =>
        line
          .map((cell) => cell.chars.map((c) => String.fromCodePoint(c)).join(""))
          .join("")
      );
  }
  expect("rewrapped", widths(true), ["abcdefghij", ""]);
  expect("cut", widths(false), ["abcdef", ""]);

  // Links that a program marks and addresses in plain text have separate switches.
  function links(hyperlinks: boolean, detectUrls: boolean): (string | null)[] {
    engine.textRules(id, "", true, hyperlinks, detectUrls);
    feed("\x1b[2J\x1b[H\x1b]8;;https://a.example/\x07ab\x1b]8;;\x07 https://b.example");
    return [engine.linkAt(id, 0, 1), engine.linkAt(id, 0, 9)];
  }
  expect("all links", links(true, true), ["https://a.example/", "https://b.example"]);
  expect("marked links", links(true, false), ["https://a.example/", null]);
  expect("plain links", links(false, true), [null, "https://b.example"]);

  // Box and block characters are rectangles that reach the edges of their cell.
  function shapes(text: string, changes: Partial<engine.PaintOptions> = {}): unknown[] {
    feed(`\x1b[2J\x1b[H\x1b[?25l${text}`);
    const commands = engine.paint(id, { ...options, ...changes, full: true }) ?? [];
    return commands
      .filter((item) => item.length === 7)
      .map(([, x, y, width, height, , opacity]) => [
        Number(x) - 6,
        Number(y) - 4,
        width,
        height,
        opacity
      ]);
  }
  expect("light line", shapes("─"), [
    [0, 9, 5, 2, 255],
    [5, 9, 5, 2, 255]
  ]);
  expect(
    "wide cells keep the line of the font",
    shapes("│", { cellWidth: 20, fontWidth: 10 }),
    [
      [9, 0, 2, 10, 255],
      [9, 10, 2, 10, 255]
    ]
  );
  expect("double corner", shapes("╗"), [
    [0, 7, 8, 2, 255],
    [0, 11, 4, 2, 255],
    [2, 11, 2, 9, 255],
    [6, 7, 2, 13, 255]
  ]);
  expect("blocks", shapes("▄▌░▚"), [
    [0, 10, 10, 10, 255],
    [10, 0, 5, 20, 255],
    [20, 0, 10, 20, 64],
    [30, 0, 5, 10, 255],
    [35, 10, 5, 10, 255]
  ]);
  expect("box text", texts({ full: true }), []);
  engine.close(id);
  print("terminal appearance passed");
}
