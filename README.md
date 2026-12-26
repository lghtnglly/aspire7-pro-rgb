<p align="center">
  <img src="assets/logo.png" alt="Aspire 7 Pro Hub" width="140" />
</p>

<h1 align="center">Aspire 7 Pro Hub</h1>

<p align="center">
  Ultra-lightweight native Win32 C11 companion hub for the Acer Aspire 7 Pro (A715-59G).<br />
  1-zone RGB lighting, Extra Dimmer, Smart 60/144 Hz Refresh Rate, and Smart Battery Alerts — zero bloat, no admin rights, and zero EEPROM/Flash wear.
</p>

---

## Supported Hardware

- **Laptop**: Acer Aspire 7 Pro (`Aspire A715-59G`, baseboard `Kelilu_RTH`, Insyde BIOS)
- **Keyboard**: Clevo/Insyde **1-zone RGB** (`KBType = 0x06`, command `0x67`, subcommand `0xF0`)
- **Interface**: Dynamically loads the OEM `InsydeDCHU.dll` installed with Control Center 3.0 (`C:\Program Files (x86)\ControlCenter\InsydeDCHU.dll`)
- **Privileges**: Runs as a normal user (non-admin)

> **Note:** This app leaves OEM Control Center files, services (`CCDCHUService`, `HKClipSvc`), and `FnKey.exe` completely untouched.

---

## Features

- **Static**: Steady single color with calibrated brightness (`10–100%`), thermal care, and zero EC traffic once settled.
- **Music Sync**: Native Windows **WASAPI Loopback** bass/beat reactive lighting with **`Static` | `Dynamic`** color modes (pulse your base color or flow organically with the beat). Supports IEEE float 32-bit and 16-bit PCM fallback, ~160 Hz low-pass filter, adaptive peak tracking, and automatic reconnect on audio device changes. Captured only while Music Sync is active.
- **Slow Smooth Breathe**: Cosine wave with gamma 2.2 correction (`4.0–15.0 s` cycle), dimming R/G/B channels directly for smooth fades.
- **Slow Rainbow**: Smooth HSV hue cycle (`15–60 s`) with gamma 2.2 correction.
- **Screen Ambient Sync (DXGI Desktop Duplication)**: GPU-side downsampled capture with `DXGI_ERROR_ACCESS_LOST` auto-recovery, automatic GDI fallback, smoothing (`10–100%`), brightness (`10–100%`), and a white-screen brightness guard.
- **Extra Dimmer (`Display` tab)**: Scales brightness smoothly below `0%` (`0–100%`) via hardware `SetDeviceGammaRamp` ONLY (`[1.00 .. 0.52]`, no screen overlay window — never interferes with clicks, taskbar, or fullscreen apps; `Ctrl+Alt+[`, `Ctrl+Alt+]`, `Ctrl+Alt+\`, or middle-click tray icon).
- **Smart Refresh Rate (`Display` tab, `60 Hz ↔ 144 Hz`)**: Per-monitor target selection (default internal panel), `Default 60 Hz` persistence, optional `Auto-144Hz only on charger`, `Ctrl+Alt+R` manual override, Shutdown/Lockscreen/AC-debounce guards, and anti-cheat safe read-only app whitelist polling with an on-demand 4-source App Picker (Running Apps, Steam Library, Installed Shortcuts, Manual Browse).
- **Smart Battery RGB Alerts**: Strict priority hierarchy — Priority 1 **Low Battery Auto-OFF** (reads Windows DC threshold, releases audio/DXGI, restores on AC), Priority 2 **Battery Saver Yellow Blink** and **Smart Charging Full Green Blink**.
- **Off**: Cleanly darkens the backlight, stops timers, releases audio/capture resources, and trims memory for 0% CPU and minimal RAM usage.
- **6 Customizable High-Contrast LED Colors + Inline Editor**: 6 contrasting, LED-calibrated colors in a single clean row ordered for dramatic cycle jumps (Red, Blue, Yellow, Purple, Green, Cyan); edit any slot inline with the built-in dark Hue/Saturation picker (`Edit`) and live `#RRGGBB` readout, with one-click `Reset` to defaults.
- **LED Thermal Care**: Configurable `Eco` / `Balanced` / `Full` RGB power-budget limiter, Screen Ambient white-screen guard, and thermal soft-dim after sustained high-power output.
- **`Fn + *` Sync & 11 Customizable Shortcuts**: Yields cleanly to `Off` mode when OEM brightness changes via `Fn + *`. Includes 11 conflict-aware, click-to-rebind global shortcuts in `Settings`: `Alt+Shift+Up/Down` (brightness), `Alt+Shift+Left/Right` (color), `Ctrl+Alt+Left/Right` (mode), `Ctrl+Alt+Down` (toggle Off), `Ctrl+Alt+[ / ] / \` (Extra Dimmer), and `Ctrl+Alt+R` (refresh rate). *(Note: Windows apps cannot bind the hardware `Fn` key directly because it is handled in firmware, so keyboard combinations are used by default and can be rebound to any preferred keys.)*
- **Keyboard-Only Idle Auto-Off / Auto-Dim**: Defaults to **Auto-Off** after 30 s (`1–300 s`) with smooth fade-out (~1.5 s) and fade-in on keypress. Uses Win32 Raw Input (keyboard only — mouse/touchpad movement does not wake or reset idle; no key codes are read or logged). Applies to `Static`, `Slow Breathe`, and `Slow Rainbow` while `Music Sync` and `Screen Ambient` stay **always on**.
- **Start with Windows**: Enabled by default in the Setup Installer (toggleable anytime in `Settings`) so global shortcuts work right after boot (`HKCU\Software\Microsoft\Windows\CurrentVersion\Run` with `--tray`). Automatically refreshes stale paths and recovers the tray icon on `TaskbarCreated`.
- **Calibrated Hardware Brightness (`10–100%`, gamma 1.8)**: Mapped onto the usable EC diode range (`[0.085 .. 1.000]`) across `Static`, `Slow Rainbow`, `Screen Ambient`, and global shortcuts to prevent low-PWM color shift (e.g. Yellow turning Red) and premature dark cutoff.
- **Formal Bilingual Interface (`English` | `Bahasa Indonesia`)**: Switch language anytime in `Settings`; applies cleanly across the window, tray menu, and update notifications.
- **On-Screen Display (OSD) Pill & `Poppins` Typography**: Embedded `Poppins` fonts (SIL OFL 1.1) with `Segoe UI` fallback, plus an optional lightweight bottom-center OSD pill triggered by global shortcuts showing mode, live color, and brightness before fading out after `1.5 s`.
- **Interactive Hover States & Live Accent**: Subtle hover highlights and hand cursor across controls, with active borders and slider tracks matching the live keyboard color; paint buffers are released when minimized to tray for minimal RAM and CPU use.
- **Built-in Auto-Updater**: Uses native Windows `WinHTTP` to check GitHub Releases, display "What's new" notes in-app, and install updates seamlessly with automatic restart (`Update now` or `Later`).
- **System Tray & GDI+ Dark / Light / System Theme UI**: `416px` card interface (`RGB` | `Display` | `Settings` tabs) with Per-Monitor V2 DPI awareness (`app.manifest`), Windows 11 native rounded corners, live Windows theme detection (`System` / `Dark` / `Light`), ClearType `Poppins` (Regular/Medium/SemiBold) typography, dynamic live accent strokes, and automatic `rgb_key.ini` persistence next to the executable.

See [CHANGELOG.md](CHANGELOG.md) for release history.

---

## Safety Architecture

- **SSD-safe zero-logging persistence**: Zero log files are ever created; `rgb_key.ini` is written only when a setting actually changes (never during animation, mouse drag, or idle).
- **Volatile EC updates only**: Uses `SetDCHU_Data(0x67, ...)` (`IOCTL 0x00322400`). `WriteAppSettings` is **never** resolved or called, preventing persistent NVRAM/EEPROM/Flash wear.
- **Read-only OEM color restore**: Reads `Page2[0x51..0x53]` once via `ReadAppSettings` so `Off` and `Exit` darken the keyboard (`0xF4 = 0x00`) while pre-loading the saved OEM color into `0xF0` and keeping the `0xE0` gate armed. Pressing `Fn + *` afterwards brings the OEM backlight back immediately without opening Control Center.
- **Rate-limited & delta-checked**: Updates are capped at `35 ms` (~28.6 Hz) and skipped whenever the packed 7-bit RGB payload has not changed.
- **Sleep/resume aware**: Handles `WM_POWERBROADCAST` (`PBT_APMRESUMEAUTOMATIC`, `PBT_APMRESUMESUSPEND`, and display off→on transitions) to re-arm the live volatile gate and active color after wake.
- **Single-instance**: Uses a local named mutex so launching a second time focuses the existing window.

---

## Quick Start

Choose either download from the [GitHub Releases](https://github.com/lghtnglly/aspire7-pro-rgb/releases/latest) page:

- **Setup Installer (`Aspire7ProHub_Setup_v2.0.3.exe`)** — Recommended. Bilingual English / Bahasa Indonesia wizard, installs per-user to `%LocalAppData%\Programs\Aspire 7 Pro RGB` (seamless upgrade from `v1.x`, no administrator prompt required), creates optional Desktop/Start Menu shortcuts, enables **Start with Windows** by default, registers in Windows Apps & Features, and includes a built-in uninstaller.
- **Portable Executable (`rgb_key.exe`)** — Standalone executable with no installer; place it in any folder (`rgb_key.ini` is stored next to it).

Run normally without administrator rights:
- Use **`X`** to minimize to the system tray.
- Use **`Exit`** (button or tray menu) to turn the backlight off cleanly and quit completely.

---

## Build from Source

Requires **x64 MinGW-w64 GCC** (e.g. bundled with Code::Blocks at `C:\Program Files\CodeBlocks\MinGW\bin\`):

```powershell
$env:PATH = 'C:\Program Files\CodeBlocks\MinGW\bin;' + $env:PATH

# 1. Compile the embedded icon and version info
windres.exe --preprocessor=gcc --preprocessor-arg=-E --preprocessor-arg=-xc-header --preprocessor-arg=-DRC_INVOKED `
  rgb_key.rc -O coff -o rgb_key.res

# 2. Compile and link rgb_key.exe (Aspire 7 Pro Hub)
gcc.exe -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -mwindows -municode -s `
  rgb_key.c rgb_engine.c display_power.c rgb_key.res -o rgb_key.exe `
  -lgdiplus -ldxgi -ld3d11 -lwtsapi32 -lpowrprof -lshlwapi -lole32 -lcomctl32 -lcomdlg32 `
  -lwinmm -ldwmapi -lshell32 -lgdi32 -luser32 -ladvapi32 -lwinhttp -lm

# 3. (Optional) Build the Setup Installer embedding rgb_key.exe, LICENSE, and Poppins fonts
windres.exe --preprocessor=gcc --preprocessor-arg=-E --preprocessor-arg=-xc-header --preprocessor-arg=-DRC_INVOKED `
  installer.rc -O coff -o installer.res
gcc.exe -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -mwindows -municode -s `
  installer.c installer.res -o Aspire7ProHub_Setup_v2.0.3.exe `
  -lole32 -luuid -lshell32 -lgdi32 -luser32 -ladvapi32 -ldwmapi -lcomctl32
```

*(Note: Do not use a legacy 32-bit `mingw32` GCC, as `InsydeDCHU.dll` is x64.)*

---

## Files

| File | Description |
| --- | --- |
| `CHANGELOG.md` | Release history |
| `hub.h` | Shared C11 structs, constants, enums, and module interfaces |
| `rgb_key.c` | GDI+ Flat API UI (`RGB` / `Display` / `Settings`), tray, OSD, updater, power wiring |
| `rgb_engine.c` | Volatile EC `0x67` driver, WASAPI loopback, DXGI Desktop Duplication + GDI fallback |
| `display_power.c` | Extra Dimmer, Smart 60/144 Hz Refresh Rate, 4-source App Picker, Smart Battery Alerts |
| `rgb_key.rc` | Resource script for embedded `assets/app.ico`, `app.manifest`, and version info |
| `app.manifest` | Windows 11 Per-Monitor V2 DPI awareness manifest |
| `installer.c` | Native Win32 bilingual Setup Installer & built-in uninstaller (`--uninstall`) |
| `installer.rc` | Resource script embedding `app.manifest`, `app.ico`, `rgb_key.exe`, `LICENSE`, and fonts |
| `assets/logo.png` | 512×512 RGBA project logo |
| `assets/app.ico` | Multi-size RGBA PNG-compressed icon (16, 32, 48, 256 px) |
| `assets/Poppins-*.ttf` | Embedded `Poppins` Regular, Medium & SemiBold fonts (SIL OFL 1.1) |
| `test_rgb.c` | Minimal Stage 1 console verification script (breathe + EC latency test) |

---

## License

Created by **lghtnglly** · [MIT](LICENSE) © 2026 lghtnglly
