# Terminal

Portable VT engine, session controller and typed view in C99/ZX. The `engine`
entry compiles the pinned libvterm parser, screen, Unicode width tables,
history, input modes, selection and Find into a display-free image with no
services or native bindings. The same image replays identically on the native
runner and in the browser.

<img src="docs/pipeline.svg" width="720" alt="The shell writes to a PTY. The portable ZX engine reads the bytes and generates drawing commands for the desktop surface.">

| Entry | Role |
| --- | --- |
| `engine` | VT replay, screen, history, Find, input/reply encoding — display-free, identical native/browser |
| `terminal` | Portable session controller; its Linux provider owns only child processes, PTY I/O, font metrics/rasterization, image storage, config and clipboard |
| `xterm` | xterm.js 6 API, extension callbacks, buffer access and interactive Ziran elements on the shared engine |
| `tui` | Text interfaces for programs that run in a terminal: a screen of cells, the smallest update, keys, mouse and paste |
| `view` | `TerminalView` is a C component that polls, resizes, paints and routes input |

`ziran/terminal/xterm` exposes `new Terminal(options)` in TypeScript,
`xterm.Terminal(options)` in Lua and `zxv_call1(zxv_import("ziran/terminal/xterm",
"Terminal"), options)` in C. `write` feeds the existing VT parser. A write
callback runs after its input is consumed, including any asynchronous parser
handlers. Ordinary writes complete synchronously. Use `onData` to connect a
transport or implement local echo and `dispose()` when the host closes.

`open()` returns a focusable Ziran UI element with inline styles. `element` and
`textarea` refer to that keyboard surface. There is no browser DOM dependency.
Browser-specific options such as `documentOverride` are retained for callers.
The renderer uses text runs, so `clearTextureAtlas` invalidates the display
instead of managing a WebGL atlas. The examples in `examples/frameworks/xterm`
(with `.tsx`, `.lua` and `.c` extensions in the core checkout) show the same
local echo, ANSI color and scrollback interactions on each frontend.

The five public entries are C99 modules. Their `zx_module_init` functions
publish the same typed ZX values to all three frontends. The `*.types.d.ts`
files contain compile-time shapes only. Regenerate editor declarations from
the SDK root with `npm run bindings -- modules/terminal`.

`ziran/terminal/tui` is the other side of a terminal: programs draw with it.

```ts
import * as tui from "ziran/terminal/tui";

const screen = tui.createScreen(80, 24);
tui.box(screen, 0, 0, 80, 23, "round", { color: 8 });
tui.put(screen, 2, 1, "Hello", { bold: true, color: "#ff8800" });
const bytes = tui.frame(screen); // Send this to the terminal.
```

Draw the whole picture each time. `frame` returns only what changed since the
last one, and `""` when nothing did. Wide characters keep their two cells, and
control characters in drawn text never reach the terminal. Positions start at
zero and may lie outside the screen. `createInput` and `read` turn what the
terminal sends into keys, pasted text, mouse and focus events. Call `flush`
after a pause, which tells the Escape key from the start of a longer sequence.
`enter` and `leave` return the text that starts and ends full screen use. `wrap`,
`cut` and `columnsOf` measure text in cells. The third argument of `createScreen`
limits colors to 0 (none), 1 (16), 2 (256) or 3 (all), as `colorLevel` in
`engine` reports them.

This entry does no input or output. Connect it to the program's own terminal
with `ziran/process/console`, or to the `xterm` entry in an app. C programs can
include `screen.h` and `keys.h`. `python3 tests/tui.py` compares thousands of
random frames with what libvterm shows.

C clients that already own their buffers can call `zx_screen_diff` on pairs of
cell widths and comparison flags. Send row clears first, then marked cells in
row order. `zx_screen_output` appends those commands to a zero-initialized
`ZxScreen` without taking over the cursor or starting a synchronized update.
Use trusted text and OSC 8 destinations, which are passed through verbatim.
Set `colors` to 3 for indexed and RGB output or 0 to suppress colors. Check
`failed` before writing `size` bytes from `out` and call `zx_screen_free` when done.

The renderer tracks visible row versions independently of `changes()` and
`paint()`. It reuses unchanged nodes, including rows that move on scroll.
Cursor, selection, link, joiner, decoration and palette changes invalidate
the affected rows. `refresh(start, end)` explicitly rebuilds that range.

`engine.wrapWords(text, ascii)` returns flat measurement triples for `wrapEnds`
from a single line. Set `ascii` to split only on runs of spaces. Unicode mode
uses Ziran text's Unicode 15 line breaks, keeping hyphens for a later splitter.
Each triple counts visible scalar columns, trailing ASCII spaces and a zero
suffix. CSI and OSC sequences consume no columns. Native `wrap-words.h` also
returns the original UTF-8 byte ranges and can split oversized words by width.

`engine.wrapEnds(metrics, first, rest, optimal)` chooses line breaks for
measured fragments. Supply triples of content width, trailing space width and
break-only suffix width in columns. The result holds exclusive fragment ends.
Empty input gives `[0]`. Widths must be unsigned 32-bit integers. Invalid
metrics or workspace allocation failure return `null`. Set `optimal` to
`false` for greedy first fit, or `true` to balance lines using online SMAWK.
The latter charges for overflow, ragged edges, short final lines and inserted
hyphens. The VT screen wraps a stream as it arrives, so paragraph planning
lives separately in `wrap.h`. Both algorithms use the same C99 code in native
and ZX clients. See `WRAP-LICENSE.txt` for textwrap and smawk attribution.

Use `engine.columns16(text)` for Unicode 16 layout with narrow ambiguous
characters. It measures plain text including controls (one column per control,
with CRLF counted once). Use `visibleText` first for terminal escape sequences.
The existing libvterm and xterm screen policies have different rules for
flags, ligatures and presentation selectors and remain independent.

Native clients can use `width16.h` for individual scalar widths or measure
chunks from right to left with `zx_terminal_prepend16`. Keep the state across
chunk boundaries. `tools/width16.py` derives the checked-in transitions from
unicode-width 0.2.1 under the MIT license in `WIDTH-LICENSE.txt`. Only table
regeneration uses Rust. Both native and ZX consumers run the C99 implementation.

The xterm API starts in Unicode 6 mode. For Unicode 15.1 widths, register
`unicode15` on each terminal that needs them. The provider shares the text
module's tables for combining marks, East Asian widths and emoji sequences.

```ts
import { Terminal, unicode15 } from "ziran/terminal/xterm";

const terminal = new Terminal({ allowProposedApi: true });
terminal.unicode.register(unicode15);
terminal.unicode.activeVersion = unicode15.version;
```

During a burst of PTY output the ZX engine keeps complete, unwrapped ASCII
lines that scroll out of view as text with shared formatting. Find and Copy
can read that text directly. The VT parser handles the first partial line,
the final screenful, Unicode, control sequences and mode changes in order.
Resizing or scrolling back expands the stored lines with their original
colors and links. `paint` groups fixed-pitch text into runs and preserves
individual clips and Pango shaping for complex glyphs. An unchanged frame
keeps its image handle.

| Entry / operation | Native Linux | Browser |
| --- | --- | --- |
| `engine`: replay, screen, history, Find, input/reply encoding | Yes, display-free | Yes, identical ZX |
| `terminal`: local shell / PTY | Yes | Unsupported; `capabilities().pty` is false |
| `terminal`: font measurement and RGBA frames | Pango/Cairo | Unsupported |
| `view`: typed layout and event wiring | Yes, with a session provider | Loads; a local session needs a provider |
| Configuration/session files | XDG paths below | Unavailable (`null` reads, `false` writes) |

With `TAIJI_ROOT` set, `loadBackdrop` and an absolute font path name a file in that
guest root. Links and parent folders are refused. Elsewhere they name a host file.

The browser opens no replacement shell. Show `capabilities().reason` before
offering an unavailable local-session action. A provider failure throws; a
closed session returns `null` from `poll`; an exited session keeps its status
and screen until closed.

## Display-free engine

`visibleText(text)` strips terminal commands and control characters while
keeping printable text, tabs and newlines. Use it for complete strings such
as log messages. Incomplete commands at the end are discarded. The C99
`zx_terminal_visible` function in `visible.h` compacts valid UTF-8 in place
and returns the output byte count. This uses the DEC state transitions for
plain text, including UTF-8 C1 controls, without creating a libvterm screen
or buffering payloads. The screen engine remains responsible for rendering.

`colorLevel(env, tty, windows)` reports 0 for no color, 1 for basic ANSI,
2 for 256 colors and 3 for true color. Supply a string map, the output stream's
terminal status and whether Windows conventions apply. A positive forced level
wins over `NO_COLOR` and redirected output. Without a force, `TERM=dumb`
disables color. Windows assumes ANSI unless `TERM` is `cygwin` or `dumb`.

The engine shares `color-level.h` with native callers. PTY setup configures
a child shell, so output capability detection lives alongside palette handling.
The C99 policy adapts supports-color and is_ci (see `COLOR-LICENSE.txt`).
Only the host reads environment variables or probes file descriptors.

```ts
import {
  create, feed, utf8, snapshot, find, selection, output, close
} from "ziran/terminal/engine";

const engine = create(24, 80, 5000);
if (!engine) throw "Cannot create terminal engine";
try {
  feed(engine, utf8("Hello 界\r\n\x1b[6n"));
  if (find(engine, "Hello", 1)) print(selection(engine));
  print(JSON.stringify(snapshot(engine)));
  print(JSON.stringify(output(engine))); // reply bytes for the transport
} finally {
  close(engine);
}
```

- `feed` accepts raw bytes, including partial UTF-8; `utf8` encodes UTF-16,
  replacing unpaired surrogates. `resize` performs libvterm reflow; `colors`
  sets resolved defaults and the ambiguous-width policy. `key` and `paste`
  produce reply/input bytes; `output` drains up to 65,536 bytes at a time and
  `info().pending` reports the queue length.
- `setEncoding(id,name)` selects the character set of the child's byte stream.
  It accepts UTF-8 and the sets of the text module's `charset.h`, ignores case
  and returns `false` for any other name. `feed` decodes the bytes, including
  8-bit controls. `key` and `paste` encode text, and return `false` without
  queuing anything if the set lacks one of its characters. Control replies and
  mouse reports stay unencoded. The screen, selection and title are Unicode.
- `snapshot` returns every visible cell; `changes` returns metadata with
  `null` for unchanged rows. Both consume `dirtyRows` — one consumer per
  engine. Wide characters have width 2 and a `0xffffffff` follower; combining
  code points share the leading cell. Colors are resolved 24-bit RGB.
- `attributes` packs bold 0, underline 1–2, italic 3, blink 4, reverse 5,
  conceal 6, strike 7, font 8–11, double width 12, double height 13–14,
  small 15, baseline 16–17, faint 18, overline 19, and bit 20 on top of the
  underline bits (4 dotted, 5 dashed). `hyperlink` is the OSC 8 URI or `null`.
- A program can read and change the palette and the text, background, cursor and
  selection colors with OSC 4, 10–12, 17 and 19. They cover the profile's colors
  until OSC 104, 110–112, 117 or 119 or a reset. An underline color has 3 bits
  per channel. Window reports give the grid and its pixel size. A title is never
  sent back, so a program cannot type through it. `poll` returns the
  size that a program asked for in `resize`.
- `focus(pool, id, focused)` of the session entry tells the engine who has the
  keyboard. Until the first call a program gets no focus reports.
- In a full-screen program without mouse reports the wheel sends arrow keys, one
  for each ten rows. DEC mode 1007 turns this off.
- `paint(id, options)` is a display-free damage consumer returning `PaintCommand`
  batches: 0 restores background (its sixth value is 0, or 1 plus the RGB
  background of the program), 1 fills RGB, 2 draws shaped text with RGB,
  weight and italic. Canvas edges are 1–4,096 pixels; set `full` when metrics
  or palette change.
- `select(id,row,column,mode)` modes: 0 start, 1 extend, 2 finish, 3 all,
  4 clear, 6 Unicode word, 7 logical line. `selection` trims trailing spaces
  and joins soft-wrapped lines. A tab stays a tab unless something was written
  over it. `selectionHtml` returns the same text in a
  preformatted fragment with escaped characters, resolved foreground and background
  colors, bold, italic, underline and strikethrough. `find` searches history and screen; uppercase
  queries are case-sensitive, others use Unicode lowercase matching.
  `search(id,query,direction,options)` advances by match, including on the
  same row. Use +1 for forward and -1 for backward. Set `restart` to begin
  at the corresponding edge of history. Options include `matchCase`,
  `wholeWord`, `regex` (Ziran text expressions) and `wrap` (default true).
  Matches span soft wraps, including the boundary between history and the screen.
  Hard breaks separate matches. A logical line is limited to 1,048,576 UTF-16
  units during search. Empty matches are skipped. The result
  is 1 for a match, 0 for none, -1 for an invalid expression or -2 if the
  search exceeded resources. The session entry takes the pool before `id`.
  `linkAt` recognizes printed HTTP(S) URLs and email addresses across
  soft-wrapped rows up to 8,192 bytes.
- `save(id)` returns the complete state as a byte string: the unfinished input,
  modes, both screens, history, selection and queued output. `load(state)`
  makes a new engine that continues identically. Only the same image can read
  it, and any other data gives 0.
- `mouse` emits terminal mouse reports only when the application enabled the
  mode; Shift or a scrolled viewport leaves selection to the caller.
- OSC 52: `takeClipboard` consumes a pending write; `info().clipboardRequested`
  announces a query and `replyClipboard` supplies its UTF-8 bytes. The engine
  never touches the system clipboard.

Engine handles are positive, never reused, and require explicit `close`:
at most 64 live engines, 512 rows and 1,024 columns each. History is 0–100,000
rows or -1 unlimited. Feed/output batches cap at 65,536 bytes, paste at 4 MiB,
queues at 8 MiB, clipboard at 1 MiB, titles at 511 bytes, OSC 8 at 128 URIs of
4,096 bytes. Invalid handles or bounded inputs return `false`, `0` or `null`;
an allocation/output failure sets `failed` and the caller must close.

## Sessions and the typed view

`close(pool,id)` removes one tab, `dispose(pool)` all sessions — dispose
before dropping the owning UI. The OS provider reaps only its own children;
a child exit stays visible until its session closes. `poll` reads a bounded
batch, feeds the engine, forwards replies and reports
`{title,status,clipboard,activity,bell}`. Status is -1 while running, then
the exit code or 128+signal. Activity records received output. Bell records
one or more BEL events since the last poll, excluding OSC terminators.
Pending writes survive backpressure and are retried; closing cancels queued
I/O.

`launch(pool,shell,cwd,command,history,options)` accepts `login` for a shell
with a leading dash in argv[0] and `direct` for a quoted command line.
Direct commands use GLib argument parsing and `execvp` without a shell.
`encoding` names the character set of the session, UTF-8 by default. An
unknown name returns 0. `setEncoding(pool,id,name)` changes a running session
and tells the line discipline whether to erase UTF-8 characters or bytes.
A guest shell also receives the name, as described below.
`encodable(pool,id,text)` checks a text first, and `paste` returns `false` for
one that cannot be sent. `open` retains shell `-c` semantics. `hasForegroundJob` detects a direct
command or another foreground group. `sendSignal` accepts HUP, INT, QUIT,
KILL, TERM, STOP and CONT. Only the current PTY foreground group can be
addressed. `relaunch` requires a fully drained, exited session and retains
its screen and scrollback. `reset(pool,id,false)` resets VT modes while
preserving output. Pass true to clear the screen and history too.

Separate processes of one user exchange messages and running sessions.
`openPort(group)` makes this process reachable under a group name, and
`touchPort` marks it as the one used last. `sendMessage(group,text)` reaches the
most recently used other process of the group. It returns `false` when none
accepts it within two seconds. `moveSession(pool,id,group,text)` hands over a
session with its program, screen, history and folder, and removes it here only
after the receiver confirmed. `receiveMessage(port,pool)` returns `{text,session}`
or `null`. `session` is 0 for a plain message. An optional third argument
gets the text and returns whether to take the message. A refused one goes on to
the next process. The first call lets later messages wake the UI loop, and
`closePort` ends the group membership. The sockets are in `$XDG_RUNTIME_DIR/ziran-terminal`,
which only the user can open. Each `TAIJI_ROOT` has its own groups. A moved
session reports its exit status on Linux 6.15 or later, and 255 on older kernels.

`profile` also takes optional looks. `boldIsBright` draws bold text of the first
eight palette colors in their bright variants, and `boldColor` colors other bold
text. `cursorForeground` colors the text under a block cursor. `cellWidthScale` and
`cellHeightScale`, from 1 to 2, add space around the characters. Pass both to
`measure` as well. Box-drawing, block and sextant characters fill their cells at every
size, so frames and bars have no gaps. The font size can be a fraction of a pixel.
`wordCharacters` lists the marks that a double-click takes as part
of a word, and `rewrap: false` keeps lines as they are when the width changes.
`hyperlinks: false` ignores the links that programs mark, and `detectUrls: false`
finds no addresses in plain text. Blinking text follows `textVisible`, the last
argument of `frame` and a property of `TerminalView`. `setBackdrop` accepts the image style `filled`, `tiled`, `centered`,
`scaled` or `stretched`. With `transparent`, the opacity applies to the terminal's
background color alone and the element shows what is behind it.

`startProgram(argv,directory)` starts a program without a terminal, such as
another window. It returns an empty text, or the reason when it cannot start.
Under `TAIJI_ROOT` the words are a guest command and `directory` a guest folder.
Taiji's own shell runs it, so the call cannot name a host program.

Under `TAIJI_ROOT`, `cwd` is an absolute guest path. An empty `cwd` uses
`TAIJI_DIRECTORY`. The child receives its own `TAIJI_DIRECTORY` and a
nonblocking `TAIJI_DIRECTORY_FD` Unix datagram socket. The shell sets
close-on-exec and sends one absolute UTF-8 path per prompt change, without
a terminator. In the other direction the shell receives the name of the
character set, such as `KOI8-R`, at launch and after every change.
`directory(pool,id)` reads the latest valid folder report for this
PTY. Host directory lookup and `chdir` are disabled for guest sessions.

`measure(font,size)` returns pixel cell dimensions before a PTY opens.
`profile` sets font, colors, history, bold and cursor appearance. It also
accepts `scrollOnOutput`, a `scrollbar` position of left, right or hidden,
and a 16-entry RGB `palette` (empty restores defaults). These operations
reuse the pinned MIT libvterm state, palette and screen callbacks at
`a09642850ce14c89366fc951941549e69c91793e`. The existing Linux GLib and
Pango provider owns argument parsing and font measurement. No additional
host libraries are required.

`frame`
resizes the model and PTY and returns an image handle. During sustained output,
updates group for up to 80 ms after a draw while input and replies continue.
Idle reads, exit, resize and profile changes end the wait. Terminal palette colors are independent of system styling around
the view.

`TerminalView` takes `session={{pool,id}}` (or a getter), an `id`, CSS
`className`/`style`, an accessible name and optional handlers. It polls,
resizes, paints and routes keyboard, pointer and wheel by default;
`onTitleChange`, `onExit` and `onOpenLink` report events. `poll={false}` when
the app polls all tabs itself, `interactive={false}` when the app owns input.
Retain the view with `useMemo(..., [session])` and give it a positioned,
clipped container (`position:relative;overflow:hidden;flex:1;min-height:0`)
so measured bounds match the visible area. The runnable
[shell and Find example](https://git.waozi.xyz/ziran/ziran/src/branch/master/examples/terminal/main.tsx)
uses only the public entries.

## Host protocol and build

The value service is `terminal`; command IDs 0–8 and session identifiers are
preserved. Transport command 9 carries `[9,pool,id,version,operation,args]`
at version 4. Operations include bounded read (0), write (1), resize (2),
font metrics (3), changed-cell drawing (4) and clipboard read (5). Draw
takes width, height and a batch of drawing commands. Measure reports whether
the font has a fixed pitch. Unknown versions,
unknown operation codes and malformed payloads throw.

Read accepts `[]` for up to 65,536 bytes or `[limit]` for 1–65,536 and returns
`{bytes,status,writable,pending}`. Each code unit of the `bytes` string
holds one raw byte (0–255), including NUL. Only the ZX parser decodes UTF-8.
For bulk output the Linux provider can collect adjacent PTY reads for up to
half a millisecond. The controller processes complete plain lines in batches
and adapts the parser budget for other output between 64 and 4,096 bytes.
It retains the unread suffix and reports exit after draining it. Write still
accepts an array of bytes and returns `false` if it cannot queue the entire
batch. PTY descriptors are nonblocking and close-on-exec. Native code reaps
the child. ZX owns the engine and model.

Configuration is `$XDG_CONFIG_HOME/terminal/config`, session state
`$XDG_STATE_HOME/terminal/session`, standard home defaults. Both are UTF-8,
≤1 MiB, consistent, mode 0600; formats belong to the application.

Linux drawing needs PangoCairo, Fontconfig, GdkPixbuf and `pkg-config`
(`libpango1.0-dev`, `libfontconfig1-dev`, `libgdk-pixbuf-2.0-dev`). The
engine entry needs none of these.

## Pinned libvterm fork

The fork URL and exact revision are in `vendor/libvterm/REVISION`;
attribution in `vendor/libvterm/LICENSE`. Update the owning fork, verify and
push it, then import its `LICENSE`, `include/`, `src/` and `tbl2inc_c.pl`,
generating encoding `.inc` files with the upstream build rule. Do not patch
the snapshot. The state and screen units include `vterm.h` to agree on a private
12-codepoint cell capacity for emoji sequences. The public libvterm default
remains six. Unicode word classification compiles from the pinned SDK text
module's `unicode.h`.

The session entry also provides `parseColor(text)` for desktop color options.
It returns a packed RGB number for CSS and X11 names (including numbered shades)
or `#RGB`, `#RRGGBB`, `#RRRGGGBBB` and `#RRRRGGGGBBBB`. Invalid input returns
`-1`. Name resolution uses the shared `ziran/color` table.

### Two-stroke shortcuts

`chords.h` routes decoded keys in declaration order. `keys.h` decodes terminal
bytes and does not track shortcut contexts. This independent C99 implementation
uses caller-owned rows and state, with no allocation, host clock or library
dependency. Unlike a line editor such as GNU Readline, it can also select the
active completion for a shortcut menu without consuming input. No external code
was imported. Run the `g g` and persistent leader examples with
`cc -std=c99 tests/chords.c -o /tmp/terminal-chords && /tmp/terminal-chords`.

`search.h` advances a bounded search through paged terminal scrollback and
selects entry-relative byte ranges. Unlike contiguous text search, the host
can supply one lazy layout at a time and resume after a history splice.
It uses no allocation or callbacks. Run the example with
`cc -std=c99 tests/search.c -o build/search && build/search`.

### Panels and scrolling text

`widgets.h` lays out a padded panel with an optional title, a scrolling body
and a footer. `zx_widget_pack` fits measured labels in priority order. The
layout works with styled rows from `wrap-words.h` or an existing host buffer.
It uses cell coordinates and borrows no text after returning. `screen.h` already
provides Unicode clipping and border drawing, so the example reuses those
operations directly. The geometry is independent C99 with no external code.
Run `cc -std=c99 tests/widgets.c -o build/widgets && build/widgets` to draw and
check a rounded list, scroll it to the last page and test narrow footers.

### Styled lines

`styled-line.h` renders unwrapped UTF-8 spans into positioned cell writes for
hosts that keep their own buffers. Supply one `ZxLineCell` per available column
and fresh span styles for each call. The renderer borrows the text and resolves
colors and modifiers in the supplied span array. It reuses the Unicode 16
cluster and width routines in `screen.h`. Unlike `zx_screen_put`, it leaves
wide tails untouched and preserves arbitrary-length clusters as byte ranges.
The behavior follows Ratatui 0.30.2 (MIT) unwrapped paragraphs, including
halfwidth sound marks. No third-party source was imported.

Run the key hint example with `cc -std=c99 tests/styled-line.c -o /tmp/styled-line && /tmp/styled-line`.
