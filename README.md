# Terminal

The `engine` entry compiles the pinned libvterm parser, screen, Unicode
width tables, history, input modes, selection, Find and links into portable
C99/ZX. It has no services, native bindings, fonts, window or display dependency.
The same image runs in the native ZX runner and the browser runner.

The `terminal` entry adds a portable session controller. Its Linux provider
owns only child processes, PTY I/O, font measurement/rasterization, image
storage, configuration files and clipboard access. VT emulation never runs
in that provider. `view` exports the typed `TerminalView` TSX component.
Kryon Terminal is the application consumer.

| Entry / operation | Native Linux | Browser |
| --- | --- | --- |
| `engine`: replay, screen, history, Find, input/reply encoding | Yes, display-free | Yes, identical ZX |
| `terminal`: local shell / PTY | Yes | Unsupported; `capabilities().pty` is false |
| `terminal`: font measurement and RGBA frames | Pango/Cairo | Unsupported |
| `view`: typed layout and event wiring | Yes, with a session provider | Loads; a local session needs a provider |
| Configuration/session files | XDG paths below | Unavailable (`null` reads, `false` writes) |

The browser does not open a replacement shell. A caller should show
`capabilities().reason` before offering an unavailable local-session action.
A provider failure throws; an exited/closed session returns `null` from
`poll`. This distinguishes absent capability from an existing session's exit.

## Display-free engine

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

`feed` accepts raw bytes, including partial UTF-8 sequences; it never treats
PTY data as a JavaScript string. `utf8` encodes a UTF-16 string, replacing
unpaired surrogates. `resize` performs libvterm reflow. `colors` changes the
resolved defaults and ambiguous-width policy. `key` and `paste` produce
reply/input bytes; `output` drains up to 65,536 bytes at a time.
`info().pending` reports the remaining queue length.

`snapshot` returns every visible cell. `changes` returns the same metadata
with `null` for unchanged rows. Both consume the accumulated `dirtyRows`;
use one consumer per engine, or distribute that consumer's snapshot. Cell
coordinates and dirty row indices refer to the visible viewport. History
rows are exposed through `scroll`, with `offset` measuring rows above the
live screen. A wide character has width 2 and its following cell contains
`0xffffffff`; combining code points share the leading cell's `chars`.
Colors are resolved 24-bit RGB. `defaultBackground` preserves background
transparency policy. `attributes` packs bold at bit 0, underline at 1–2,
italic at 3, blink at 4, reverse at 5, conceal at 6, strike at 7, font at
8–11, double width at 12, double height at 13–14, small at 15 and baseline
at 16–17. `hyperlink` contains the OSC 8 URI or `null`.

`select(id,row,column,mode)` uses mode 0 to start a drag, 1 to extend, 2 to
finish, 3 to select all, 4 to clear, 6 for a Unicode word and 7 for a logical
line. `selection` trims trailing spaces and joins soft-wrapped lines.
`find(id,query,direction)` searches history and screen, selecting a match
and revealing it; direction is 1 or -1. A query with uppercase characters
is case-sensitive; other queries use Unicode lowercase matching.
`linkAt` also recognizes printed HTTP(S) URLs and email addresses across
soft-wrapped rows, up to the existing 8,192-byte token limit.
`mouse` emits a terminal mouse report when the application enabled that mode;
Shift or a scrolled viewport leaves selection to the caller.

`takeClipboard` consumes a pending OSC 52 write. `info().clipboardRequested`
announces a query, and `replyClipboard` supplies its UTF-8 bytes. The engine
never reads or writes the embedding system's clipboard itself.

Engine handles are positive, never reused in one image, and require explicit
`close`. There are at most 64 live engines, 512 rows and 1,024 columns each.
History limits are 0–100,000 rows, or -1 for unlimited dynamically allocated
history. Each feed/raw output batch is at most 65,536 bytes, paste at most
4 MiB, outgoing queues 8 MiB and clipboard data 1 MiB. Titles retain 511
bytes; OSC 8 supports 128 distinct URIs of at most 4,096 bytes. Invalid handles
or bounded inputs return `false`, `0` or `null` according to the declaration.
An allocation/output failure sets `failed`; callers must close that engine.

## Sessions and the typed view

A pool can contain several sessions. Call `close(pool,id)` for one tab and
`dispose(pool)` for all sessions; dispose before dropping the owning UI.
The OS provider closes and reaps only its own children. A child exit remains
visible until that session closes, so its last screen can still be selected.
`poll` reads a bounded batch, feeds the engine, forwards replies and reports
`{title,status,clipboard}`. Status -1 means running; other values are the
exit code or 128 plus the terminating signal. Pending writes survive
backpressure and are retried by subsequent polls. Closing cancels queued I/O.

`profile` sets font, colors, history, bold and cursor appearance. `frame`
resizes the model and PTY to the measured cells and returns an image handle.
Changed rows cross the drawing boundary together; the Linux painter retains
its surface and batches plain fixed-pitch text runs. Terminal palette colors
are independent of system styling around the view.

`TerminalView` takes `session={{pool,id}}` (or a getter), an `id`, CSS
`className`/`style`, accessible name and optional event handlers. It polls,
resizes, paints and routes keyboard, pointer and wheel events by default.
`onTitleChange`, `onExit` and `onOpenLink` report events to the app. Supplying
an input handler replaces that event's default. Set `poll={false}` when the
app polls all tabs itself, and `interactive={false}` when the app owns input
routing. The caller owns session creation and disposal.

This component uses only public entries; the extra Find control needs no
terminal implementation details:

```tsx
import { createRoot, useEffect, useState } from "ziran/react";
import { TerminalView } from "ziran/terminal/view";
import type { TerminalSession } from "ziran/terminal/view";
import {
  capabilities, create, dispose, open, profile, find
} from "ziran/terminal/terminal";

function Shell() {
  const [session, setSession] = useState(null);
  const [query, setQuery] = useState("");
  const [status, setStatus] = useState("Opening terminal…");
  useEffect(() => {
    const support = capabilities();
    if (!support.pty || !support.drawing) {
      setStatus(support.reason);
      return;
    }
    const pool = create();
    const id = open(pool, "/bin/sh", "/tmp", "", 5000);
    if (!id || !profile(pool, id, {
      font: "monospace", size: 16, history: 5000,
      foreground: 0xf2f2f2, background: 0x101010,
      cursor: 0xffffff, selectionForeground: 0xffffff,
      selectionBackground: 0x335577, cursorShape: 1, allowBold: true
    })) {
      dispose(pool);
      setStatus("Cannot open terminal");
      return;
    }
    setSession({pool, id} as TerminalSession);
    setStatus("Ready");
    return () => dispose(pool);
  }, []);
  return <main style="height:100%;display:flex;flex-direction:column">
    <div>
      <input aria-label="Find terminal text" value={query}
        onInput={setQuery} />
      <button onClick={() => {
        if (session && !find(session.pool, session.id, query, 1)) {
          setStatus("Text not found");
        }
      }}>Find</button>
      <span role="status">{status}</span>
    </div>
    <TerminalView id="shell" session={session}
      style="flex:1;min-height:0" aria-label="Shell output"
      onTitleChange={setStatus}
      onExit={code => setStatus(`Exited (${code})`)} />
  </main>;
}
const render = createRoot(Shell);
export default <window title="Shell" w={800} h={500}>{render()}</window>;
```

The runnable [Find example](https://git.waozi.xyz/ziran/ziran/src/branch/master/examples/terminal/main.tsx) uses these public entries.

## Host protocol and build

The value service is `terminal`. Existing command IDs 0–8 and session
identifiers are preserved. Transport command 9 carries
`[9,pool,id,version,operation,args]`; version is 1. Operations are bounded
read (0), write (1), resize (2), font metrics (3), changed-cell drawing (4)
and clipboard read (5). Unknown versions or malformed payloads throw.
Read returns `{bytes,status,writable,pending}`. A write returns `false`
when closed or the 8 MiB native queue cannot accept the complete batch;
it never accepts a partial batch. PTY descriptors are nonblocking and
close-on-exec. The ZX controller retains rejected bytes. Native code retains
and reaps the child; ZX retains and frees its own engine/model.

Configuration remains `$XDG_CONFIG_HOME/terminal/config` and session state
`$XDG_STATE_HOME/terminal/session`, with the standard home-directory defaults.
Both are UTF-8 text limited to 1 MiB; writes are consistent and mode 0600.
Their formats remain owned by the application.

Linux drawing needs PangoCairo, Fontconfig, GdkPixbuf and their development
headers. Debian packages are `libpango1.0-dev`, `libfontconfig1-dev`,
`libgdk-pixbuf-2.0-dev` and `pkg-config`. The engine entry needs none of these.

The owning fork URL and exact revision are in `vendor/libvterm/REVISION`;
its attribution is in `vendor/libvterm/LICENSE`. Update the owning fork,
verify and push it, then import its `LICENSE`, `include/`, `src/` and
`tbl2inc_c.pl`, generating encoding `.inc` files with the upstream build rule.
Do not patch the snapshot. Unicode word classification is compiled from the
pinned SDK text module's `unicode.h`; no text runtime peer is required.
