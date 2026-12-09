# Terminal

This Linux native Ziran module provides pseudoterminal sessions, VT input
and screen updates, bounded scrollback, selection, search, and RGBA frames.
`terminal.ts` exports the typed host interface. An app can own multiple
sessions in a pool and poll each session while displaying the active one.
The module closes child processes and frees their screen history when a
session or pool closes.

The native provider uses libvterm 0.3.3 or newer, PangoCairo and Fontconfig.
Kryon Terminal is the desktop consumer at `apps/kryon/terminal`.
