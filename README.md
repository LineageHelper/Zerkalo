# 🪞 Zerkalo

**Mirror any part of your game window to a more convenient spot on the screen.**

Zerkalo (“mirror” in Russian) is a small Windows overlay written in C++. Select an area, such as a health bar or a team list, and see its live copy wherever you like.

### ⬇️ [Download Zerkalo.exe](https://github.com/LineageHelper/Zerkalo/raw/main/Zerkalo.exe)

## ✨ Features

- **Live copies** rendered by Windows itself (DWM thumbnails)
- **Up to 3 windows** per profile, with custom size and label
- **Profiles** for different games or setups
- **Hotkey per window** to show or hide it
- **Click-through overlay** that doesn’t get in your way
- **Tray icon**, desktop shortcut and optional start with Windows
- **Auto-update** from this repository

## 🚀 Quick start

1. Set your game to **borderless windowed** mode.
2. Run `Zerkalo.exe` from a folder you can write to (not `Program Files`).
3. Switch to the game, press `Ctrl+Alt+A` and drag over the area.
4. Move and resize the copy, then press `Ctrl+Alt+E` to lock it.

## ⌨️ Hotkeys

| Keys | Action |
|---|---|
| `Ctrl+Alt+A` | Select an area |
| `Ctrl+Alt+E` | Move / lock windows |
| `F8` | Hide / show all |
| `Ctrl+Alt+X` | Exit |

## 📝 Notes

- Requires Windows 10 or 11.
- The interface is currently in Russian.
- Settings are stored in `%APPDATA%\Zerkalo`.
- Zerkalo does not read game memory or modify game files. Still, check your game’s rules about overlays and use it at your own risk.
