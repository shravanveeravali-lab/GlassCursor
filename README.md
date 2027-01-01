# GlassCursor

A lightweight native **C++ / Win32 / Direct3D 11 / DirectComposition** desktop cursor utility for Windows 10/11 featuring real-time screen refraction, frosted Liquid Glass blur, smooth shape morphing, custom tints, click ripples, motion trails, spotlight mode, and contextual toast badges.

![GlassCursor Icon](src/app_preview.png)

## Features (v7)
- **Four Materials:** `Glass` (real-time DXGI screen refraction + optional frosted blur), `Metal`, `Ink`, and `Clay`
- **Custom Tint Presets:** *Ice*, *Smoke*, *Rose*, *Emerald*, and *Gold*
- **10 Auto-Switching Shapes with Smooth Morphing:** Arrow, Hand, I-Beam, Search/Busy (with loading ring), Resize (`↔`, `↕`, `⤢`, `⤡`), Crosshair (`+`), and Move (`✥`)
- **Click Squish, Glass Ripple & Comet Trail:** Crisp press feedback, expanding ripple ring, and GPU-rendered motion trail
- **Spotlight / Presentation Mode (`Ctrl + Alt + L`):** Dims the screen with a circular spotlight hole around the cursor
- **Auto-Hide While Typing:** Fades gently while typing and snaps back on mouse movement
- **Brief Toast Badges:** Pops up briefly for `Muted` (mic), `CAPS`, `NUM`, `Copied`, `Pasted`, and `Undone`
- **Dark-Mode Settings Window with Live Preview:** Size (`40%–200%`), Refraction & Frosted Blur sliders, feature toggles, and persistent config at `%APPDATA%\GlassCursor\settings.ini`
- **Multi-Monitor Refraction:** Automatically follows the cursor across displays
- **Start with Windows:** Per-user startup toggle (`HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, no admin needed)
- **Static `.cur` Export:** Exports 64×64 `.cur` files for `glass_static`, `metal`, `ink`, and `clay`
- **Safe System Cursor Restore:** Always restores the default Windows cursor on exit, crash, logout, or shutdown

See [CHANGELOG.md](CHANGELOG.md) for the full version history from **`v1` → `v7`**.

## Hotkeys
| Hotkey | Action |
|---|---|
| `Ctrl + Alt + ,` | Open Settings window |
| `Ctrl + Alt + 1..4` | Switch material (`Glass` / `Metal` / `Ink` / `Clay`) |
| `Ctrl + Alt + L` | Toggle Spotlight / Presentation mode |
| `Ctrl + Alt + S` | Toggle Search/loading ring (when busy) |
| `Ctrl + Alt + M` | Toggle Microphone Mute |
| `Ctrl + Alt + H` | Show / hide native Windows cursor |
| `Ctrl + Alt + Q` | Quit & restore system cursor |

## Build
Requires Visual Studio 2022 Build Tools (MSVC x64) and Windows 10/11 SDK.

```bat
build.bat
```

Outputs `build\GlassCursor.exe`.
