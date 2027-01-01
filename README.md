# GlassCursor

A lightweight native **C++ / Win32 / Direct3D 11 / DirectComposition** desktop cursor utility for Windows 10/11 featuring real-time screen refraction, frosted Liquid Glass blur, click ripples, auto-switching shapes, and contextual toast badges.

![GlassCursor Icon](src/app_preview.png)

## Features
- **Four Materials:** `Glass` (real-time DXGI screen refraction + optional frosted blur), `Metal`, `Ink`, and `Clay`
- **10 Auto-Switching Shapes:** Arrow, Hand, I-Beam, Search/Busy (with loading ring), Resize (`↔`, `↕`, `⤢`, `⤡`), Crosshair (`+`), and Move (`✥`)
- **Click Squish & Ripple:** Smooth press feedback and expanding glass ripple from the exact click tip
- **Spring-Damped 2D Tilt & Breathing:** Subtle velocity tilt and gentle idle breathing
- **Multi-Monitor Refraction:** Automatically follows the cursor across displays
- **Brief Toast Badges:** Pops up briefly on toggle for `Muted` (microphone), `CAPS`, and `NUM`
- **Dark-Mode Settings Window:** Size slider (`40%–200%`), Refraction & Frosted Blur sliders, feature toggles, and persistent config at `%APPDATA%\GlassCursor\settings.ini`
- **Start with Windows:** Per-user startup toggle (`HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, no admin needed)
- **Static `.cur` Export:** Exports 64×64 `.cur` files for `glass_static`, `metal`, `ink`, and `clay`
- **Safe System Cursor Restore:** Always restores the default Windows cursor on exit, crash, logout, or shutdown

## Hotkeys
| Hotkey | Action |
|---|---|
| `Ctrl + Alt + ,` | Open Settings window |
| `Ctrl + Alt + 1..4` | Switch material (`Glass` / `Metal` / `Ink` / `Clay`) |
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

> **Note:** To use real-time Glass refraction across Windows, run `GlassCursor.exe` in the background (and optionally enable **Start with Windows**). Standard Windows Mouse Settings only accept static `.cur`/`.ani` files.
