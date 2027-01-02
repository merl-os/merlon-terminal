# Merlon Terminal

[![CI](https://github.com/merl-os/merlon-terminal/actions/workflows/ci.yml/badge.svg)](https://github.com/merl-os/merlon-terminal/actions/workflows/ci.yml)

A terminal for Plasma 6 with its tabs in the title bar, as in the Windows 11 Terminal. It is part of
[MerlOS](https://github.com/merl-os/merlon-os). The terminal itself is the component of Konsole, the one that Dolphin and
Kate use too: what is written here is the window around it, in C++20 on Qt 6 and KDE Frameworks 6.

![Three tabs, light and dark](docs/screenshot.png)

## Features

- **Tabs in the title bar.** Drag them to sort them, rename them inline (double-click or menu), give them a colour,
  close them with the middle button, and duplicate or move them to a new window. A new tab opens in the folder of the
  current one.
- **Panes.** Split a tab in any direction as many times as you want. Drag a tab onto another tab to split the screen, or
  drag or detach any split pane into its own tab or a new window without interrupting what is running in it.
- **Themes, profiles, colours and settings of Konsole.** Switch the colour scheme of any tab or pane directly from its
  menu, or follow light and dark mode with the [Merlon theme](https://github.com/merl-os/merlon-theme).
- **It asks before closing** a tab or the window if a program is still running, and says which one.

The interface is in English and Spanish.

| Keys | |
| --- | --- |
| `Ctrl+Shift+T`, `Ctrl+Shift+N` | New tab, new window |
| `Ctrl+Shift+W` | Close the pane, or the tab if it is the only one |
| `Ctrl+Tab`, `Ctrl+Shift+Tab` | Next and previous tab |
| `Ctrl+Alt+1` … `Ctrl+Alt+9` | Go to a tab; `9` is the last one |
| `Alt+Shift++`, `Alt+Shift+-` | Split right, split down |
| `Alt` and an arrow | Go to the pane on that side |
| `Ctrl+Shift+C`, `Ctrl+Shift+V` | Copy, paste |
| `Ctrl+Shift+F` | Find |
| `Ctrl+,` | Profiles of Konsole |
| `F11` | Full screen |

## Install

Download the `.flatpak` file of the [latest version](https://github.com/merl-os/merlon-terminal/releases/latest) and open it with
your software store, or:

```sh
flatpak install --user ./merlon-terminal-*.flatpak
flatpak run io.github.merl_os.Terminal
```

It works on any distribution with Flatpak, for x86_64, and brings Konsole and the colours of Merlon inside. Its shell is that of
your computer, so it is not isolated from it. It has its own profiles, not those of the Konsole of your computer, and it does not
update by itself.

### From the source

You need Podman, and Konsole on the system. It is built in a container without network access, and nothing is installed on
the system.

```sh
scripts/dev.sh image        # once: prepares the container (this does need the network)
scripts/dev.sh install      # for this user only, in ~/.local
scripts/dev.sh uninstall
```

```sh
merlonterminal --workdir ~/Documents    # opens in a folder
merlonterminal --profile Dark           # with a profile of Konsole
merlonterminal -e htop                  # runs a program instead of the shell
```

For a distribution, `scripts/dev.sh rpm` builds the package and `scripts/rpmtest.sh <folder>` checks it without installing
anything on the system. `scripts/flatpak.sh` builds the Flatpak, which needs the network, and `scripts/flatpaktest.sh` checks it.

## Differences from Windows

- Tabs and split panes can be moved freely between windows opened from the same session (`Ctrl+Shift+N` or detached),
  but not across separate processes started independently.
- There is no command palette, and the keys cannot be changed yet.
- The settings are the profiles of Konsole, in its own dialog.

## Licence

GPL-3.0-or-later.
