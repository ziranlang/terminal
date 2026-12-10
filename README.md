# Terminal

This Linux native Ziran module provides pseudoterminal sessions, VT input
and screen updates, bounded scrollback, selection, search, and RGBA frames.
`terminal.ts` exports the typed host interface. An app can own multiple
sessions in a pool and poll each session while displaying the active one.
The module closes child processes and frees their screen history when a
session or pool closes.

The native provider uses libvterm 0.3.3 or newer, PangoCairo and Fontconfig.
Kryon Terminal is the desktop consumer at `apps/kryon/terminal`.

## Linux build prerequisites

On Debian trixie, install `libvterm-dev`, `libpango1.0-dev`,
`libfontconfig1-dev` and `pkg-config`. On other distributions use the
corresponding development packages. Before building, verify that the C
compiler can discover all three libraries:

```sh
pkg-config --atleast-version=0.3.3 vterm
pkg-config --cflags --libs vterm pangocairo fontconfig
```

For a private libvterm installation, set `PKG_CONFIG_PATH` to the directory
containing its `vterm.pc` before running `ziran build --target native`. Set
`LD_LIBRARY_PATH` to the directory containing its `libvterm.so.0` before
launching if that directory is outside the dynamic linker's search path.
For an extracted distribution package, update paths in `vterm.pc` (`prefix`,
or `libdir` and `includedir`) to point into the extracted `usr` directory. Use the same pkg-config checks
for CI images and private builds.
