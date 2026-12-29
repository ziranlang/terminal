// The same ZX image must decode and encode on the native runner and in a browser.
import { print } from "ziran";
import {
  close,
  create,
  feed,
  info,
  key,
  mouse,
  output,
  paste,
  select,
  selection,
  setEncoding,
  utf8
} from "../engine";

function check(value: boolean, message: string): void {
  if (!value) {
    throw new Error(message);
  }
}

function text(id: number): string {
  select(id, 0, 0, 3);
  let result = selection(id);
  select(id, 0, 0, 4);
  while (result.slice(-1) === "\n") {
    result = result.slice(0, -1);
  }
  return result;
}

function sent(id: number): string {
  return (output(id) ?? []).join(" ");
}

function screen(encoding: string, bytes: number[], expected: string): void {
  const id = create(4, 40, 10);
  check(setEncoding(id, encoding), encoding);
  // Split the input at every byte. A character may span any number of reads.
  for (let i = 0; i < bytes.length; i++) {
    check(feed(id, [bytes[i]]), "feed");
  }
  const shown = text(id);
  check(shown === expected, `${encoding}: ${JSON.stringify(shown)}`);
  close(id);
}

screen("KOI8-R", [0xf0, 0xd2, 0xc9, 0xd7, 0xc5, 0xd4], "Привет");
screen("koi8-r", [0xc1], "а");
screen("SHIFT_JIS", [0x95, 0x5c, 0x5c, 0xb1], "表\\ｱ");
screen("BIG5", [0xa4, 0x40, 0xb7, 0x7c], "一會");
screen("GB18030", [0xc4, 0xe3, 0x94, 0x39, 0xda, 0x33], "你💩");
screen("EUC-KR", [0xc7, 0xd1, 0xb1, 0xdb], "한글");
// 8-bit CSI, NEL and OSC controls work in a legacy stream. A truncated
// character never swallows the escape sequence after it.
screen("ISO-8859-1", [0x41, 0x9b, 0x31, 0x6d, 0xe9, 0x85, 0x42], "Aé\nB");
screen("SHIFT_JIS", [0x82, 27, 0x5b, 0x33, 0x31, 0x6d, 0x41], "�A");

const id = create(4, 40, 10);
check(!setEncoding(id, "ISO-2022-JP") && !setEncoding(id, "missing"), "unknown set");
setEncoding(id, "KOI8-R");
feed(id, [27, 0x5d, 0x32, 0x3b, 0xf0, 0xd2, 7]);
check(info(id)?.title === "Пр", "title");
check(key(id, "ж", 0) && sent(id) === "214", "typed letter");
check(key(id, "ж", 2) && sent(id) === "27 214", "Alt letter");
check(
  key(id, "Привет", 0) && sent(id) === "240 210 201 215 197 212",
  "input method text"
);
check(!key(id, "界", 0) && !key(id, "Aж界", 0) && sent(id) === "", "unsupported text");
check(key(id, "ArrowUp", 0) && sent(id) === "27 91 65", "named key");
feed(id, utf8("\x1b[?2004h"));
check(
  paste(id, utf8("да\n")) &&
    sent(id) === "27 91 50 48 48 126 196 193 13 27 91 50 48 49 126",
  "bracketed paste"
);
check(!paste(id, utf8("да界")) && sent(id) === "", "unsupported paste");
// Coordinates of X10 mouse reports are raw bytes, not text.
feed(id, utf8("\x1b[?1000h"));
check(mouse(id, 1, 39, 0, 1, 0) && sent(id) === "27 91 77 32 72 34", "mouse report");
check(
  setEncoding(id, "UTF-8") && key(id, "ж", 2) && sent(id) === "27 208 182",
  "UTF-8"
);
close(id);
print("Character encodings passed");
