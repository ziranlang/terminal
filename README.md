# Terminal

This Linux native Ziran module provides pseudoterminal sessions, VT input
and screen updates, bounded scrollback, selection, search, and RGBA frames.
`terminal.ts` exports the typed host interface. An app can own multiple
sessions in a pool and poll each session while displaying the active one.
The module closes child processes and frees their screen history when a
session or pool closes.

The native provider builds the pinned Ziran libvterm fork with the module.
The fork provides independent ambiguous-width policies and OSC 8 cell
metadata. The pinned revision and upstream license are in `vendor/libvterm`.
Kryon Terminal is the desktop consumer at `apps/kryon/terminal`.

## Linux build prerequisites

On Debian trixie, install `libpango1.0-dev`, `libfontconfig1-dev` and
`pkg-config`. On other distributions use the corresponding development
packages. Verify the build dependencies with this command.

```sh
pkg-config --cflags --libs pangocairo fontconfig
```

When updating libvterm, import `LICENSE`, `include/`, `src/`, and
`tbl2inc_c.pl` from the new fork revision, then regenerate each
`src/encoding/*.inc` with the fork's `perl -CSD tbl2inc_c.pl` build rule.
Update `vendor/libvterm/REVISION` to record the new commit.
