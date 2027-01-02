# Merlon Terminal

A terminal for Plasma 6 with its tabs in the title bar, a sibling of `../merlon-taskmanager`: same conventions, and the same
title bar. The terminal itself is the component of Konsole (`konsolepart`). Read `README.md` for what it does and what is missing.

## Commands

    scripts/dev.sh build            # builds in Podman, without network; the host has no compilers
    scripts/dev.sh test [-R name]   # builds and runs the tests
    scripts/dev.sh run              # builds and opens it on the host
    scripts/dev.sh rpm && scripts/rpmtest.sh <folder>    # the package and its checks
    scripts/kinoite.sh                                   # installs it on the Kinoite image; this is what CI runs
    scripts/flatpak.sh && scripts/flatpaktest.sh         # the Flatpak and its checks; needs the network

A new version is published by a tag, `v` and the version of `CMakeLists.txt` (`.github/workflows/flatpak.yml`): add it before to
`flatpak/*.metainfo.xml`.

`merlonterminal --screenshot <file>` draws the window and quits. A single function of the tests: `windowtest panes`.

## Structure

- `src/pane`: one terminal, its colour-scheme switching, and the slim header bar shown when a tab is split. The only file that
  knows Konsole.
- `src/page`: what is in a tab, a tree of `QSplitter` with panes in its leaves, tab name/colour, and the split drop overlay.
- `src/dockdrag`: coordinates in-process drag-and-drop of tabs and split panes across all open windows.
- `src/window`: the tabs, multi-window transfers, menus, actions with their keys, and what is asked before closing.
- `src/titlebar`: the bar. `TabStyle` draws the tabs (with custom colours and theme surface), `Tabs` handles sizing, inline
  rename, and drag-and-drop.
- `src/frame`: what KWin does for other windows, as this one draws its own title bar: shadow, corners and resizing.
- `src/command`: what the command line asks to open.
- `flatpak`: the package for other distributions, with Konsole inside and the look of `../merlon-theme`, at a fixed commit.

## Good to know

- Colours, font and profiles are not set here: they come from Konsole, and `../merlon-theme` (`tools/konsole.py`) gives it those of
  Merlon.
- The component picks its profile when it starts and does not notice that the theme changes: `Pane::followTheme()` does it.
- A key goes to the terminal unless it is one of ours: Konsole asks with `overrideShortcut`. `Pane::leaveOurKeys()` takes ours off
  the actions of the component, because Qt runs neither of two actions with the same key.
- “Split View” of the menu of the component makes panes of ours (`Pane::useOurPanes()`), not its own.
- `Alt` and an arrow are only ours with several panes; with one they belong to the program in the terminal.
- The component deletes itself when its shell ends. That is how a pane knows that it has to close.
- A pane that changes place loses the keyboard, and with it stops being the current one of its page.
- The terminals paint their corners: `Window::updateShape()` cuts them.
- In Flatpak the shell is one of the host (`KSandbox`): its folders and the numbers of its processes are not those that the
  program sees. `flatpak/patches` is what Konsole lacked for it; it is applied to the version of `flatpak/*.yml`.
- KWin 6.8 needs a graphics card, also with `--virtual`. Without one, the window has only been seen under X11.

## Conventions

- Everything in the repository is in English: code, comments, documentation, scripts and commit messages.
- All visible text goes through `i18nc()` and is translated by hand in `po/es/merlonterminal.po`, with the words of the Spanish
  Windows. The `translations` test tells if any is missing or left over.
- No Microsoft logos or artwork that are not free.
- `.clang-format` is that of KDE.
