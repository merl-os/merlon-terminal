A terminal for KDE Plasma with its tabs in the title bar. The terminal itself is that of Konsole.

## Install

Download the `.flatpak` file and open it with your software store, or:

```sh
flatpak install --user ./merlon-terminal-*.flatpak
flatpak run io.github.merl_os.Terminal
```

The first time, Flatpak also downloads the KDE runtime from Flathub, if you do not have it yet.

## Good to know

- Its shell is that of your computer and not one inside the sandbox, as in any terminal. That is why it asks for permission to run
  programs outside of it: it can do whatever you can.
- It does not update by itself: to have a newer version, install its file.
- It has its own profiles, and not those of the Konsole of your computer.
- For x86_64 only.
