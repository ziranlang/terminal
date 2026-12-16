import { print } from "ziran";
import { Terminal } from "../xterm";

export function main() {
  const terminal = new Terminal({ cols: 20, rows: 4, allowProposedApi: true });
  const screen: any = terminal.open();
  const output = { text: "" };
  terminal.onData((data: string) => {
    output.text += data;
  });
  terminal.onBinary((data: string) => {
    output.text += data;
  });
  terminal.write("first\r\nsecond");
  const pointer = (kind: string, button: number, column: number, row: number) => {
    screen.props["onPointer" + kind]({ button, column, row });
  };
  const check = (condition: boolean, message: string) => {
    if (!condition) {
      throw new Error(message);
    }
  };
  pointer("Down", 0, 0, 0);
  pointer("Move", 0, 5, 1);
  pointer("Up", 0, 5, 1);
  check(terminal.getSelection() === "first\nsecond", "primary multiline drag");
  for (const button of [1, 2]) {
    pointer("Down", button, 3, 0);
    pointer("Move", button, 10, 1);
    pointer("Up", button, 10, 1);
    screen.props.onClick({ button, column: 10, row: 1 });
    check(
      terminal.getSelection() === "first\nsecond",
      "secondary gesture preserves selection"
    );
  }
  check(output.text === "", "selection gestures must not send terminal input");
  terminal.write(String.fromCharCode(27) + "[?1000h");
  pointer("Down", 2, 0, 0);
  check(
    output.text === String.fromCharCode(27) + '[M"!!',
    "VT right-button reporting remains enabled"
  );
  terminal.dispose();
  print(
    "terminal selection: multiline drag, secondary preservation, no input and VT reporting passed"
  );
}
