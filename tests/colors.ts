import { print } from "ziran";
import { parseColor } from "../terminal";

export function main() {
  function check(text: string, expected: number) {
    const actual = parseColor(text);
    if (actual !== expected) {
      throw new Error(text + " resolved to " + String(actual));
    }
  }
  check("Light Blue", 0xadd8e6);
  check("ReD4", 0x8b0000);
  check("grey50", 0x7f7f7f);
  check("green", 0x008000);
  check("#ABc", 0xaabbcc);
  check("#0102fe", 0x0102fe);
  check("#fff000888", 0xff0088);
  check("#ffff00008000", 0xff0080);
  for (const name of ["", "#", "#ABCz", "#xxx", "grey101", "red\x00junk", "blúe"]) {
    check(name, -1);
  }
  print("terminal colors passed");
}
