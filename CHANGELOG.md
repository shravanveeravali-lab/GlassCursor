# Changelog

All notable changes to **GlassCursor** from `v1` through `v10`.

## v10 — Single-File Windows 11 Setup Wizard (`GlassCursorSetup.exe`)
- **Self-contained native Setup Wizard** (`src/installer.cpp` + `src/installer.rc`) with the GlassCursor app embedded directly inside one executable.
- **Fluent Dark UI** (`#202020` / `#2B2B2B` / `#60CDFF`) with Welcome → Progress → Finish steps.
- **One-click setup:** installs to `C:\Program Files\GlassCursor\GlassCursor.exe`, creates & trusts the local UIAccess Code Signing certificate, signs the executable, creates Start Menu & Desktop shortcuts, configures optional **Start with Windows**, and offers **Launch GlassCursor now**.
- **GitHub Actions updated** to compile and attach `GlassCursorSetup.exe` automatically on every `v*` release tag.

## v9.1.0 — UIAccess Manifest & Self-Signed Installer Script
- Added embedded `uiAccess="true"` manifest and `install_uiaccess.ps1` script for drawing on top of Start Menu, Search Menu, Taskbar, and Notifications.

## v9.0.1 — UTF-8 & Ampersand Fixes
- Added `/utf-8` compiler flag, `\uXXXX` Unicode escapes, and `DT_NOPREFIX` for crisp glyphs and `&` labels.

## v9 — Native-Look Custom-Drawn Windows 11 Settings UI & Start/Search Fix
- **Auto-Restore Cursor in Start & Search Menus:** Detects `StartMenuExperienceHost.exe`, `SearchHost.exe`, `SearchApp.exe`, and `ShellExperienceHost.exe` and temporarily restores the native Windows cursor while Start/Search is open, then seamlessly switches back to the glass cursor afterward.
- **Custom-Drawn Windows 11 Settings UI (`880 × 600`):** Double-buffered, zero-flicker Fluent dark interface (`#202020` canvas, `#2B2B2B` rounded setting cards, `#383838` borders, `#60CDFF` sky-blue accent) with zero legacy white Win32 buttons:
  - Left sidebar with app icon header, rounded active tab pill, and `#60CDFF` left indicator bar
  - Row-based setting cards with glyph, bold title, subtitle, and **authentic Windows 11 `On` / `Off` pill toggle switches**
  - Flat rounded dark **Material** & **Tint Preset** buttons with live color swatches
  - Smooth custom-drawn dark **sliders**

## v8 — MacBook-Style Shake to Spotlight & Windows 11 Settings UI
- **Shake / Spin to Spotlight:** Rapidly rubbing, shaking, or spinning the cursor automatically activates the **Spotlight** cutout and swells the cursor slightly (like macOS “Shake mouse pointer to locate”), then smoothly turns off when you scroll away calmly.
- **Windows 11 Settings–Style Window (`780 × 580`):** Complete Fluent dark redesign with a left sidebar (`Appearance`, `Motion & Effects`, `Badges & System`), active `#60CDFF` accent bar, grouped rounded cards, clean spacing, live preview card, and pinned sidebar action buttons.

## v7.0.1 — Settings Layout & Click Fix
- Rearranged checkboxes to eliminate overlapping controls and fixed Win32 button click capture.

## v7 — Morphing, Tints, Trail, Preview, Spotlight & Shortcuts
- **Smooth Shape Morphing:** Blends smoothly between SDF cursor shapes (`Arrow`, `Hand`, `I-Beam`, `Search`, `Resize`, `Crosshair`, `Move`) instead of snapping instantly.
- **Custom Tint Presets:** Added 5 live presets (*Ice*, *Smoke*, *Rose*, *Emerald*, *Gold*) applied across all materials, previews, and `.cur` exports.
- **Motion Trail / Comet Glow:** GPU-rendered fading glow trail along recent cursor positions when moving quickly.
- **Live Preview Box in Settings:** Owner-drawn dark grid preview inside the Settings window updating live with material, tint, size, and blur.
- **Spotlight / Presentation Mode (`Ctrl + Alt + L`):** Full-screen dimmed overlay with a circular spotlight cutout following the cursor.
- **Auto-Hide While Typing:** Passive `WH_KEYBOARD_LL` hook gently fades the cursor out while typing and snaps back immediately on mouse movement.
- **Shortcut Toasts:** Brief frosted pills for `Copied` (`Ctrl+C`), `Pasted` (`Ctrl+V`), and `Undone` (`Ctrl+Z`).
- **GitHub Actions Auto-Build:** Added `.github/workflows/build.yml` to compile `GlassCursor.exe` automatically on push and attach releases on `v*` tags.

## v6 — Modal Loop & Z-Order Fix
- Added a persistent **16 ms `WM_TIMER`** render tick so the glass cursor keeps moving smoothly while dragging sliders, moving windows, or opening tray menus.
- Re-asserts `HWND_TOPMOST` + `SWP_SHOWWINDOW` every tick and promotes above the Settings window.
- Added **`Ctrl + Alt + H`** safety hotkey to toggle hiding/showing the native Windows cursor anytime.

## v5 — Search/Loading Ring Fix
- Fixed the search/loading ring so it only appears when Windows is actually busy/loading (`IDC_WAIT` / `IDC_APPSTARTING`), rather than spinning continuously on the normal arrow cursor.
- Renamed toggle to **“Search/loading ring (when busy)”** and defaulted it ON.

## v4 — Brief Toast Badges
- Changed `Muted`, `CAPS`, and `NUM` badges to pop up briefly once when toggled (`2.2 s` for `Muted`, `1.8 s` for `CAPS`/`NUM`) and auto-hide cleanly.

## v3 — Icon, Settings Window, Persistence & Multi-Monitor
- **Custom 3D Glass App Icon** (`src/app.ico` + `src/resource.rc`) embedded in the executable, Settings window, and system tray.
- **Dark-Mode Settings Window (`Ctrl + Alt + ,`)** with Size (`40%–200%`), Refraction, and Frosted Blur sliders plus toggles.
- **Persistent Settings** saved to `%APPDATA%\GlassCursor\settings.ini`.
- **Frosted Liquid Glass Blur** (9-tap radial blur in HLSL).
- **Click Squish & Glass Ripple** on left/right clicks.
- **Spring-Damped 2D Tilt** while keeping the click tip pinned.
- **Multi-Monitor Refraction** switching DXGI Desktop Duplication automatically across displays.
- **10 Auto-Switching Cursor Shapes** including Resize arrows (`↔`, `↕`, `⤢`, `⤡`), Crosshair (`+`), and Move (`✥`).
- **Extra Badges (`CAPS`, `NUM`)** + **`Ctrl + Alt + M`** mic mute toggle.
- **Single-Instance Mutex** and **adaptive low-idle pacing**.

## v2 — Shapes, Size 50%, Mic Badge, Video Fade & `.cur` Export
- Added **Size `50%`** option.
- Added auto-switching **Hand**, **I-Beam**, and **Search/Busy** shapes.
- Added **Muted** badge via Windows Core Audio API.
- Added **Fade during fullscreen videos**.
- Added **Export static `.cur` files…** (`glass_static.cur`, `metal.cur`, `ink.cur`, `clay.cur`).

## v1 — Initial Prototype
- Standalone C++20 / Win32 / Direct3D 11 / DirectComposition overlay (`143 KB`).
- Real-time DXGI Desktop Duplication screen refraction (`WDA_EXCLUDEFROMCAPTURE` feedback-loop prevention).
- Four SDF materials: **Glass**, **Metal**, **Ink**, and **Clay**.
- Idle breathing pulse, horizontal velocity tilt, system tray menu, global hotkeys (`Ctrl+Alt+1..4`, `Ctrl+Alt+Q`), and safe system cursor restoration.
- **Start with Windows** toggle via `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`.
