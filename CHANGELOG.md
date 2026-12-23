# Changelog

All notable changes to **Aspire 7 Pro RGB** are documented in this file.

## [v1.1.0] - 2026-12-23

### Added
- **12 pure LED-calibrated base colors** (`#FF0000` Red, `#FF0040` Crimson, `#FF4800` Orange, `#FFB000` Amber, `#80FF00` Lime, `#00FF20` Green, `#00FFA0` Mint, `#00D8FF` Cyan, `#003CFF` Blue, `#4B00FF` Indigo, `#9D00FF` Violet, `#FF00B8` Magenta) with no muddy white/grey floor.
- **Custom in-app dark color picker** with horizontal Hue (`0–360°`) and LED-safe Saturation (`30–100%`) bars plus live `#RRGGBB` hex readout, replacing the legacy Windows `ChooseColor` dialog.
- **LED Thermal Care** (`Eco` / `Balanced` / `Full` RGB power-budget limiter in Settings, Screen Ambient white-screen guard, and continuous high-power thermal soft-dim) to reduce heat on white/high-power output and extend LED lifespan.
- **Automatic `Fn + *` sync**: monitors read-only OEM brightness state (`Page2[0x23]`) during active modes and yields cleanly to `Off` mode when `Fn + *` changes brightness.
- **Instant Off global hotkey (`Ctrl + Alt + O`)** alongside `Ctrl + Alt + K` mode cycling.
- **Built-in Auto-Update Checker & In-App Updater** via native Windows `WinHTTP` (checks GitHub Releases, displays "What's new" changelog, and supports one-click `Update now` or `Later`).

### Changed
- **Ultra-low-resource `Off` mode**: releases timers, audio, ambient capture, and unused paint surfaces, trimming working set for 0% CPU and minimal RAM usage.
- Removed `-lcomdlg32` dependency and switched to `-lwinhttp`.

### Fixed
- **Red turning pink at high brightness**: replaced pastel `#E53935` preset (which mixed strong green and blue at peak) with pure `#FF0000` (`{0x00, 0x7F, 0x00, 0xF0}`).

## [v1.0.0] - 2026-12-23

### Added
- Initial public release for the **Acer Aspire 7 Pro (`A715-59G`)**.
- **Music Sync** (native Windows WASAPI Loopback, IEEE float + 16-bit PCM fallback, ~160 Hz bass filter, adaptive peak tracking, automatic reconnect).
- **Slow Breathe** (cosine wave with gamma 2.2, `4.0–15.0 s`), **Slow Rainbow** (HSV cycle, `15–60 s`), **Screen Ambient** (~15 Hz dominant screen color sampling), and **Off** mode.
- **Settings tab**: Idle Auto-Dim / Auto-Off (`1–300 s`), Start with Windows (`--tray`), and Global Hotkey (`Ctrl + Alt + K`).
- Minimal dark Win32 UI (`Control` | `Settings` tabs), system tray menu, embedded app icon, and `rgb_key.ini` persistence.
- Strictly volatile `SetDCHU_Data(0x67, ...)` EC control (zero `WriteAppSettings` / zero EEPROM/Flash wear), 28.6 Hz rate-limit + 7-bit delta-check, `WM_POWERBROADCAST` wake recovery, and `Fn + *`-safe flash-free `Off`/`Exit`.
