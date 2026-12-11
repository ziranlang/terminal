# Terminal

This Linux native Ziran module provides pseudoterminal sessions, VT input
and screen updates, scrollback, selection, search, links, and RGBA frames.
`terminal.ts` exports the portable C client for the Linux terminal service. An app can own multiple
sessions in a pool and poll each session while displaying the active one.
The module closes child processes and frees their screen history when a
session or pool closes.

The Linux service builds the pinned Ziran libvterm fork with the module.
The fork provides independent ambiguous-width policies and OSC 8 cell
metadata. The pinned revision and upstream license are in `vendor/libvterm`.
Link lookup also recognizes printed HTTP URLs and email addresses across
soft-wrapped screen and history rows. The app can set an image and terminal
background opacity on the session pool.
Kryon Terminal is the desktop consumer at `apps/kryon/terminal`.

## Linux build prerequisites

On Debian trixie, install `libpango1.0-dev`, `libfontconfig1-dev`, `libgdk-pixbuf-2.0-dev` and
`pkg-config`. On other distributions use the corresponding development
packages. Verify the build dependencies with this command.

```sh
pkg-config --cflags --libs pangocairo fontconfig gdk-pixbuf-2.0
```

When updating libvterm, import `LICENSE`, `include/`, `src/`, and
`tbl2inc_c.pl` from the new fork revision, then regenerate each
`src/encoding/*.inc` with the fork's `perl -CSD tbl2inc_c.pl` build rule.
Update `vendor/libvterm/REVISION` to record the new commit.
