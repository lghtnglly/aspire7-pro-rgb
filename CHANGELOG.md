# Riwayat perubahan Aspire 7 Pro Hub

## [v2.3.1] - 2027-01-01

- Jika cek pembaruan otomatis gagal karena offline, Hub menunggu jadwal harian berikutnya. Percobaan ulang setelah 15 menit dihapus.
- Tombol **Periksa** tetap tersedia di Pengaturan untuk memeriksa pembaruan secara manual.

## [v2.3.0] - 2027-01-01

### Lampu keyboard
- Mode Statis menggantikan nama Tetap. Dalam mode Denyut, pilih Dinamis untuk mengganti warna setiap siklus.
- Hemat, Seimbang, dan Penuh kini berbeda juga pada warna tunggal. Warna campuran tetap dibatasi.
- Hub melewati warna yang sama, membatasi laju kirim ke pengendali keyboard dan menunda percobaan ulang saat perintah warna gagal.
- Klik kanan ikon baru di baki Windows untuk menyimpan atau memakai profil Kerja dan Gim.

### Baterai dan layar
- Tombol − dan + langsung mengaktifkan batas Manual 5–40%. Jika Anda menurunkan batas di bawah persentase baterai saat ini, lampu kembali ke mode sebelumnya.
- Atur jam tanpa kedip hijau. Peringatan merah tetap mengikuti pilihan baterai lemah.
- Pilih Hz saat memakai baterai dan charger secara terpisah. Mode Aplikasi bisa menurunkan Hz kembali setelah gim ditutup atau diminimalkan.

### Pembaruan
- Jika diaktifkan, Hub memeriksa rilis saat dibuka dan setiap 24 jam. Pemberitahuan otomatis muncul sekali per versi.
- Jika koneksi gagal, Hub mencoba satu kali lagi setelah 15 menit. Jika akses dibatasi atau unduhan gagal, pilih Buka GitHub untuk mengunduh secara manual.
- Pengunduh memeriksa ukuran berkas dan jenis aplikasi Windows 64-bit sebelum memulai pembaruan.
- Saat menavigasi dengan keyboard, Hub mengirim nama dan nilai kontrol ke Windows UI Automation.

## [v2.2.0] - 2027-01-01

### Perbaikan
- Kedipan hijau terakhir kini meredup sampai gelap sebelum lampu kembali ke kondisi sebelumnya. Penundaan timer tidak lagi memotong bagian akhir efek.
- Jika Anda mulai mengetik di tengah kedipan, lampu mengikuti aktivitas terbaru. Peringatan baterai lemah tetap mendapat prioritas.
- Tombol batas baterai kini mengubah nilai yang benar-benar dipakai saat pengaturan Windows dinonaktifkan.

### Pengaturan baru
- Buka tab Baterai untuk mengatur batas kecerahan, memilih 1–5 kedipan saat pengisian selesai, dan mencoba efek tanpa menunggu baterai penuh.
- Indikator saat charger dipasang dan saat pengisian selesai bisa diaktifkan secara terpisah.
- Denyut dan Musik memiliki pengaturan kecerahan masing-masing. Saturasi bisa diturunkan sampai putih.
- Gunakan Kembali otomatis di tab Layar setelah mengganti kecepatan secara manual.

### Tampilan dan kinerja
- Bahasa Indonesia menjadi pilihan awal. Bahasa yang tersimpan tetap dipakai.
- Pratinjau keyboard mengikuti warna lampu. Gunakan Tab untuk berpindah dan panah untuk menggeser nilai.
- Mode Tetap mengurangi frekuensi timer setelah stabil. Aplikasi memakai font Windows dan hanya menggambar ulang area pratinjau saat warna berubah.

## [v2.1.3] - 2026-12-28

### Fixed
- **ROOT CAUSE of shortcuts not working after boot until opening the app**: `g_app.recording_hk` was zero-initialized to `0` instead of `-1`, so `apply_hotkeys()` (and the boot-settle retry timer) skipped `RegisterHotKey()` on every fresh `--tray` startup until the user opened and clicked the window. Now initialized to `-1` in both `wWinMain()` and `set_default_config()` so all 11 global shortcuts register immediately on startup.
- **Duplicate hotkey collision blocking `Alt+Shift+Up` / stuck mode cycling**: added automatic duplicate-hotkey healing on startup (`load_settings()` restores colliding slots to their defaults so `Ctrl+Alt+Right` is exclusively bound to `Mode +`) and swap-on-conflict in the shortcut recorder so duplicate bindings cannot be created again.
- **Boot-time backlight & shortcut reliability (OEM race & Modern Standby)**: added a `20 s` boot grace window for `Fn + *` brightness polling so OEM `CCDCHUService` / `FnKey.exe` initialization never flips the app to `Off`; added seamless volatile gate re-arm (`ec_rearm_gate_seamless()`, writes current RGB before `0xE0`/`0xF4` with zero flash) on active mode switches and across a 3-stage boot settle (`3 s`, `8 s`, `15 s`); wired Modern Standby display Off→On (`GUID_CONSOLE_DISPLAY_STATE`) and `WTS_SESSION_UNLOCK` re-arming.

## [v2.1.2] - 2026-12-27

### Added
- **Search bar in `Add 144 Hz App`**: live case-insensitive filtering by app name or executable name, with a clear button (`×`) and `Escape` support.

### Changed
- **Filtered Windows system apps from App Picker**: built-in OS processes and utilities (`SystemSettings`, `ApplicationFrameHost`, `TextInputHost`, `explorer`, `Taskmgr`, `Steamworks Common Redistributables`, inbox `WindowsApps` utilities, and system directories) no longer clutter the `Add 144 Hz App` list while keeping user apps and games such as `Minecraft.Windows.exe`.

### Removed
- **Energy Saver yellow alert**: removed cleanly after live testing on Windows 11 (`10.0.26300.0`) confirmed that `GUID_POWER_SAVING_STATUS`, `EffectivePowerMode`, and `SystemStatusFlag` do not fire reliably when Energy Saver toggles. Priority 1 Low Battery Auto-OFF (red pulse → slow fade-out) and Priority 2 FlexiCharger / Full Charge / Charger Connected green alerts remain active.

## [v2.1.1] - 2026-12-27

### Fixed
- **Energy Saver yellow alert**: added Windows 11 `EffectivePowerMode` notifications (`powrprof.dll`) alongside `GUID_POWER_SAVING_STATUS` and `SystemStatusFlag` polling so toggling Energy Saver manually or automatically (on battery or AC) triggers the 3 smooth yellow pulses, while still yielding to Priority 1 Low Battery Auto-OFF and cleanly returning to idle-off or Off mode afterward.
- **Sticky 144 Hz refresh rate**: on battery the display prioritizes `60 Hz` unless manually toggled; on charger it stays `60 Hz` until manually toggled or a whitelisted 144 Hz app launches, after which it stays latched at `144 Hz` even when that app minimizes or exits (until toggled back, unplugged to battery, or rebooted).
- **App Picker titlebar icon**: the `Add 144 Hz App` dialog now displays the `a7` application icon in its titlebar instead of the default generic Windows icon.

## [v2.1.0] - 2026-12-27

### Added
- **Standard Windows Setup Installer (Inno Setup 6)**: replaced the custom wizard with a native Windows modern installer (`setup.iss` -> **`Aspire7ProHub_Setup_v2.1.0.exe`**) supporting English and formal Bahasa Indonesia, per-user seamless upgrades, Desktop shortcut, and default **Start with Windows** enabled cleanly in both `Run` and `StartupApproved`.
- **FlexiCharger & Smart Battery Alerts**:
  - **Low Battery**: 3 smooth red warning pulses followed by a slow `1.5 s` fade-out before turning off completely (reduces power to zero until charger is connected).
  - **Battery Saver**: detects both manual and automatic Battery Saver activation for 3 smooth yellow pulses (aborted when at/below low battery threshold).
  - **FlexiCharger / Full Charge**: triggers 3 smooth green pulses at any BIOS FlexiCharger stop limit (`>= 40%`, e.g., 60/70/80/90/100%), plus a gentle 2-pulse green acknowledgement when plugging in the charger.
- **Scrollable update notification card**: clean blank-line spacing between bullets and sections, dynamic text measurement, mouse-wheel scrolling, and a `4 px` scrollbar thumb.

### Changed
- **Custom-themed App Picker dialog**: replaced the standard white Windows list view and gray buttons with a double-buffered Dark/Light themed dialog using embedded `Poppins` fonts, hover highlights, rounded controls, icons, keyboard navigation, and immediate memory/icon cleanup on close.
- **Plain-language UI cleanup**: removed internal labels such as `Hardware ramp`, `(OSD)`, and `Middle-click tray` across English and Bahasa Indonesia copy.

### Fixed
- **Boot-time shortcut reliability**: added a `4.5 s` boot-settle retry on `--tray` startup (re-initializes hardware access if needed, re-registers shortcuts, and re-arms the backlight), plus waking cleanly when brightness or color shortcuts are pressed during idle-off.

## [v2.0.3] - 2026-12-26

### Fixed
- **Startup & boot hotkeys reliability**: Setup Installer now enables **Start with Windows** (`--tray`) by default so global shortcuts work immediately after sign-in without opening the app manually. Added stale startup registry path refresh, `TaskbarCreated` tray recovery, and a one-shot `5 s` retry timer (`TIMER_HK_RETRY_ID`) when a hotkey fails registration during early Windows login.
- **UI contrast with dark & dim colors**: normalized live dynamic accents (`Rainbow`, `Screen Ambient`, `Music Sync` dynamic) so low keyboard brightness never dims the UI accent; upgraded `readable_accent()` luminance blending for crisp readability of `#002BFF` Blue and dark custom colors in Dark Mode (and Yellow/Cyan in Light Mode); switched bright ON toggle knobs to `#111827`; lifted the live preview bar at low brightness (`10%`).

### Changed
- **All 11 shortcuts now customizable in `Settings`**: expanded the `Keyboard Shortcuts` card from 7 to 11 click-to-rebind pills covering both RGB (`Brightness +/-`, `Color +/-`, `Mode +/-`, `Toggle off`) and Display (`Extra Dimmer +/-`, `Toggle dimmer`, `Refresh rate`), persisted as `hk0..hk10` in `rgb_key.ini`, with dynamic hint labels on the `Display` tab and a clearer `4 px` Settings scrollbar.
- Rebuilt Setup Installer as **`Aspire7ProHub_Setup_v2.0.3.exe`**.

## [v2.0.2] - 2026-12-26

### Fixed
- **Startup / mode-click dead backlight bug**: added `gate_armed` state tracking (`ec_is_gate_armed()` — `0` on init, `ec_led_off()`, and `ec_led_idle_sleep()`; `1` on `ec_gate_on_dark()`). `apply_mode_internal()` now always arms the EC gate and resets `wake_fade` whenever `!ec_is_gate_armed() || prev_mode == HUB_MODE_OFF`, so launching with a non-Off mode in INI or clicking any active mode lights up immediately without needing to toggle `Off` first.

### Changed
- **Extra Dimmer (`0–100%`) hardware gamma ramp only**: removed the overlay window completely so clicks, taskbar, and fullscreen apps are never intercepted. Maps `0–100%` cleanly onto the hardware-accepted `SetDeviceGammaRamp` range (`1.00` down to `0.52`, gentle `+0.03` tolerance up to `0.60` if needed) and always displays `XX% · Hardware ramp` (`XX% · Ramp perangkat keras`).
- Rebuilt Setup Installer as **`Aspire7ProHub_Setup_v2.0.2.exe`**.

## [v2.0.1] - 2026-12-26

### Fixed
- **Idle Auto-Off 1-second LED flash**: added `ec_led_idle_sleep()` (`{0,0,0,0xF0}` + `{0,0,0,0xF4}` only, never reloading OEM color or `0xE0`) for `IDLE_STATE_OFF` and `Low Battery Auto-OFF`. `WM_INPUT` now ignores key-up releases (`RI_KEY_BREAK`) and enforces a `350 ms` post-sleep guard to prevent stray packets from waking the backlight immediately after sleep.
- **Extra Dimmer > 50% blocking taskbar and clicks**: switched to hybrid hardware + overlay dimming (applies max safe hardware gamma `0.52` / ~48% dim first, then only the residual overlay alpha needed) with a `WS_POPUP | WS_DISABLED`, `WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE` overlay handling `WM_NCHITTEST` (`HTTRANSPARENT`) and `WM_MOUSEACTIVATE` (`MA_NOACTIVATEANDEAT`) — verified via `WindowFromPoint` against `Shell_TrayWnd`.
- **Jagged / pixelated UI text & Display contrast**: migrated text rendering from GDI+ `GdipDrawString` to native Win32 ClearType `DrawTextW` (`Poppins`, `CLEARTYPE_QUALITY`, lower memory footprint with GDI+ font collection removed), added an embedded Per-Monitor V2 `app.manifest`, luminance-clamped `60 Hz` / `144 Hz` accent readouts, and crisp `#FFFFFF` thumbs on active toggles.

### Changed
- Rebuilt Setup Installer as **`Aspire7ProHub_Setup_v2.0.1.exe`**.

## [v2.0.0] - 2026-12-26

### Added
- **Rebranded to Aspire 7 Pro Hub (`v2.0.0`)** with an all-new original geometric `a7` lime-green monogram icon (`assets/logo.png`, `assets/app.ico`) and embedded `Poppins-Medium.ttf` typography.
- **Modular C11 architecture**: split into `hub.h`, `rgb_engine.c`, `display_power.c`, and `rgb_key.c`, compiled into the single lightweight executable `rgb_key.exe` for seamless `v1.x → v2.0.0` auto-updates.
- **GDI+ Flat API UI (`RGB` | `Display` | `Settings`)** with Per-Monitor V2 DPI awareness (`WM_DPICHANGED`), Windows 11 native rounded corners, live `System` / `Dark` / `Light` theme sync, on-demand repaints, and dynamic live color-matched accents.
- **DXGI Desktop Duplication for `Screen Ambient`**: GPU-side downsampled capture on the target monitor's adapter with `DXGI_ERROR_ACCESS_LOST` auto-recovery, full D3D11/DXGI release when inactive, and automatic GDI fallback if needed.
- **Display Tab — Extra Dimmer (`0–80%`)**: neutral RGB `SetDeviceGammaRamp` scaling on the target monitor with readback check and automatic click-through layered overlay fallback (`Ctrl+Alt+[`, `Ctrl+Alt+]`, `Ctrl+Alt+\`, middle-click tray icon).
- **Display Tab — Smart Refresh Rate (`60 Hz ↔ 144 Hz`)**: `QueryDisplayConfig` monitor selection (default internal panel), `CDS_UPDATEREGISTRY` for default `60 Hz`, volatile session switch for temporary `144 Hz`, `Auto-144Hz only on charger`, Shutdown/Lockscreen/AC-debounce guards, `Ctrl+Alt+R` manual override, and anti-cheat safe read-only whitelist polling (with special Minecraft `javaw.exe` title check + Bedrock).
- **On-Demand 4-Source App Picker**: scans Running Apps, Steam Library (VDF/ACF), Start Menu/Desktop shortcuts, and manual `.exe` browse, freeing all icons and memory immediately on close.
- **Smart Battery RGB Alerts** with strict priority hierarchy: Priority 1 **Low Battery Auto-OFF** (reads Windows DC threshold via `PowerGetActiveScheme` + `PowerReadDCValue`, releases WASAPI + DXGI), Priority 2 **Battery Saver Yellow Blink** and **Smart Charging Full Green Blink**.

### Changed
- Added `-Wpedantic` + `cppcheck 2.23.0` (`--enable=warning,style,performance,portability --platform=win64`) clean audit and `gitleaks` secret check.
- Preserved `[rgb_key]` INI section and `Aspire7ProRGB` install/registry keys for seamless upgrades from `v1.x`.
- Rebuilt Setup Installer as **`Aspire7ProHub_Setup_v2.0.0.exe`**.

## [v1.8.0] - 2026-12-25

### Added
- **`Music Sync` color mode (`Static` | `Dynamic`)**: choose between pulsing your selected base color (`Static`) or smooth beat-reactive color cycling (`Dynamic`) that drifts organically and nudges hue forward on bass peaks.
- **Redesigned card UI with Dark / Light / System auto-theme**: clean `400px` wide card layout with embedded `app.ico`, `Poppins` typography, pill segmented controls, crisp toggle switches, dynamic live color-matched accents, scrollable `Settings` tab, and live Windows theme sync (`WM_SETTINGCHANGE`). OSD pill also follows the active theme.

### Fixed
- **Seamless zero-flash wake & mode-start transition**: waking from idle-off or leaving `Off` now zeroes `0xF0` before raising brightness (`0xF4=0xBF`) and smoothly eases in over `0.85 s` using a `smoothstep` curve across all active modes — eliminating the brief bright flash of the previous OEM color.

### Changed
- Aligned Setup Installer dark palette with `v1.8.0` theme tokens and updated `Aspire7ProRGB_Setup_v1.8.0.exe` to bundle `v1.8.0`.

## [v1.7.3] - 2026-12-23

### Fixed
- **Calibrated hardware brightness curve (`10–100%`, gamma 1.8)**: on the Aspire 7 Pro EC (`KBType=0x06`, 7-bit), green and blue diodes cut out below ~8–9/127, causing Yellow to turn Red and dim settings to go dark. Brightness now maps `10–100%` (clean `10%` steps) onto the calibrated usable range `[0.085 .. 1.000]` so even `10%` preserves color accuracy (`Yellow #FFE600` → `R=11, G=10`) and remains visibly lit without turning off.
- Idle Auto-Off still fades smoothly all the way to `0`.
- Updated `Aspire7ProRGB_Setup_v1.7.3.exe` to bundle `v1.7.3`.

## [v1.7.2] - 2026-12-23

### Added
- **`Brightness` slider (`5–100%`) for `Screen Ambient`**, paired cleanly with `Smoothing` (`10–100%`) and integrated with global Brightness `+/-` shortcuts and OSD percentage readout.

### Changed
- **True perceptual brightness (`5–100%`, gamma 2.2)**: lowered minimum brightness from `20%` to `5%` across all sliders and shortcuts with a gamma `2.2` curve and minimum visible hardware floor (`1/127`), so `50%` feels truly half-bright, `20%` is genuinely dim, and `5%` reaches the dimmest hardware step without turning off.
- Updated `Aspire7ProRGB_Setup_v1.7.2.exe` to bundle `v1.7.2`.

## [v1.7.1] - 2026-12-23

### Fixed
- **Update checker falsely showing "Offline"**: `api.github.com` returned HTTP 403 rate-limit errors on shared IP addresses, which the previous build reported as "Offline".
- Switched primary update checks to a **rate-limit-free flow** (`HEAD github.com/.../releases/latest` 302 redirect tag detection + `raw.githubusercontent.com/.../CHANGELOG.md` release notes), with `api.github.com` as fallback, proxy/TLS 1.2+ hardening, and distinct `Rate limited` / `Batas permintaan` status messages.
- Updated `Aspire7ProRGB_Setup_v1.7.1.exe` to bundle `v1.7.1`.

## [v1.7.0] - 2026-12-23

### Added
- **Embedded `Poppins` typography** (`Poppins-Regular.ttf` and `Poppins-SemiBold.ttf`, SIL OFL 1.1) loaded from memory via `AddFontMemResourceEx` in both the app and Setup Installer, with automatic fallback to `Segoe UI`.
- **Ultra-lightweight On-Screen Display (OSD) pill** (`show_osd` toggle in `Settings`, default ON): brief bottom-center rounded pill triggered only by global shortcuts, showing live color dot, mode name, thin brightness bar, and percentage, then fading out cleanly after `1.5 s` with zero idle RAM/CPU overhead.
- **Clean Update notification formatter**: strips redundant Markdown headings, `**`, `*`, and backticks from GitHub Release notes, converts bullets into clean `• ` lines, and gives the Update card comfortable wrapped spacing.

### Changed
- Updated `Aspire7ProRGB_Setup_v1.7.0.exe` to bundle `v1.7.0` and embedded `Poppins` typography.

## [v1.6.0] - 2026-12-23

### Added
- **Ergonomic customizable arrow-key global shortcuts** in `Settings` with click-to-rebind recorder, conflict detection indicator, and one-click `Reset`:
  - `Alt + Shift + Up / Down`: brightness `+10% / -10%` (across active modes)
  - `Alt + Shift + Right / Left`: next / previous color slot
  - `Ctrl + Alt + Right / Left`: next / previous mode
  - `Ctrl + Alt + Down`: toggle Off and last active mode
- **Interactive hover states and live color-matched accent stroke**: subtle surface lift, hairline highlight, and hand cursor across interactive controls, with active borders, slider tracks, and preview accents following the live keyboard color.

### Changed
- **Zero-paint tray discipline**: skips repaints, releases cached offscreen paint surfaces, and trims memory while hidden in the system tray.
- Updated `Aspire7ProRGB_Setup_v1.6.0.exe` to bundle `v1.6.0`.

## [v1.5.0] - 2026-12-23

### Added
- **Brightness slider for `Slow Rainbow`** (`20–100%`, default `100%`, persisted as `rainbow_bright` in `rgb_key.ini`), paired with `Cycle speed` (`15–60 s`).
- **Formal bilingual UI (`English` default | `Bahasa Indonesia`)** switchable in `Settings` (persisted as `lang`), covering tabs, modes, sliders, color editor, tray menu, update card, and formal creator credit (`Created by lghtnglly`).
- **Native Win32 Setup Installer (`Aspire7ProRGB_Setup_v1.5.0.exe`)**: self-contained formal bilingual wizard with MIT license & permissions consent, per-user install to `%LocalAppData%\Programs\Aspire 7 Pro RGB` (no admin required), Desktop/Start Menu shortcuts, optional Start with Windows, Apps & Features registration, and built-in `--uninstall` support.

### Changed
- **Hardened in-app auto-updater**: improved hidden relaunch helper with a retry loop so replaced binaries restart cleanly and visibly after updating.

## [v1.4.0] - 2026-12-23

### Added
- **`Static` mode**: steady single color with adjustable brightness (`20–100%`), keyboard-only Idle Auto-Off / Auto-Dim with smooth fade-out/in, LED Thermal Care, delta-checked zero-traffic steady state, and `Ctrl + Alt + C` color cycling.

### Changed
- Balanced the Control tab mode selector into a clean **2×3 grid** (`Static`, `Slow Breathe`, `Slow Rainbow`, `Music Sync`, `Screen Ambient`, `Off`) and added `Static` to the tray menu and `Ctrl + Alt + K` cycle.

## [v1.3.2] - 2026-12-23

### Changed
- **Refined base palette to 6 high-contrast LED colors** ordered so every `Ctrl + Alt + C` press jumps to a distinctly different hue (`#FF0000` Red, `#002BFF` Blue, `#FFE600` Yellow, `#9D00FF` Purple, `#00FF00` Green, `#00E5FF` Cyan — removing similar Orange and Magenta hues), all customizable via inline `Edit` + `Reset`.

## [v1.3.1] - 2026-12-23

### Changed
- **Streamlined base palette to 8 distinct LED-calibrated colors** in a single compact row (`#FF0000` Red, `#FF5500` Orange, `#FFE600` Yellow, `#00FF00` Green, `#00E5FF` Cyan, `#002BFF` Blue, `#9D00FF` Purple, `#FF0099` Magenta) — all customizable via inline `Edit` + `Reset` and cycled with `Ctrl + Alt + C`.
- Tightened Control tab vertical layout after removing the second swatch row.

## [v1.3.0] - 2026-12-23

### Added
- **16 distinct, LED-calibrated base colors** in a 2×8 grid (`#FF0000` through `#FF0088`), removing near-duplicate reds and pastels.
- **Customizable color slots**: edit any of the 16 slots inline with the Hue/Saturation picker (`Edit`), saved in `rgb_key.ini` (`slot0`–`slot15`), with a one-click `Reset` button to restore defaults.
- **Global color-cycle hotkey (`Ctrl + Alt + C`)** to cycle through all 16 base color slots from any app.

### Changed
- **SSD-friendly zero-logging persistence**: zero log files are ever written, and `rgb_key.ini` uses dirty-checked saves only when a setting actually changes (never during animation, mouse drag, or idle).

## [v1.2.0] - 2026-12-23

### Changed
- **Idle Auto-Off default with smooth fade**: defaults to Auto-Off after 30 s (configurable `1–300 s`), fading out smoothly over ~1.5 s instead of snapping off, and fading back in smoothly on wake.
- **Keyboard-only idle detection (Win32 Raw Input)**: mouse and touchpad movement no longer reset idle or wake the backlight; pressing any key wakes it immediately. No key codes are read or logged, and the Raw Input sink is active only in `Slow Breathe` and `Slow Rainbow`.
- **Exempted `Music Sync` and `Screen Ambient` from idle**: both modes now stay continuously lit regardless of keyboard inactivity.
- **UI copy cleanup**: removed technical jargon (such as `--tray`) from visible labels and hints for a calmer, beginner-friendly interface.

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
