/*
 * Acer Aspire 7 Pro (A715-59G / Kelilu_RTH) - Lightweight RGB Keyboard Controller v1.8.0
 *
 * Pure C + native Win32 API (-mwindows, single exe, zero external frameworks).
 *
 * Safety invariants:
 *   - Read-only on OEM Control Center files, services, and registry.
 *   - ZERO persistent/EEPROM/Flash writes to EC/AppSettings (only live 0x67).
 *   - Zero-flash gate ON:  {0,0,0,0xF0}, {0x07,0x10,0x01,0xE0}, {0xBF,0,0,0xF4}
 *   - Volatile RGB frame:  {g/2, r/2, b/2, 0xF0} (KBType==0x06, delta-checked, ~28.6 Hz)
 *   - Volatile LED OFF:    {0,0,0,0xF4}, {oem_g2,oem_r2,oem_b2,0xF0}, {0x07,0x10,0x01,0xE0}
 *   - LED Thermal Care:    proportional power budget + ambient white guard + soft-dim
 *   - SSD-safe:            zero log files, dirty-checked INI writes only
 */

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define CINTERFACE
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <winhttp.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef AUDCLNT_STREAMFLAGS_LOOPBACK
#define AUDCLNT_STREAMFLAGS_LOOPBACK 0x00020000
#endif
#ifndef AUDCLNT_BUFFERFLAGS_SILENT
#define AUDCLNT_BUFFERFLAGS_SILENT 0x2
#endif
#ifndef NIN_BALLOONUSERCLICK
#define NIN_BALLOONUSERCLICK (WM_USER + 5)
#endif

#define APP_VERSION         L"1.8.0"
#define APP_VER_MAJOR       1
#define APP_VER_MINOR       8
#define APP_VER_PATCH       0

#define IDI_APPICON         101
#define IDR_FONT_REGULAR    203
#define IDR_FONT_SEMIBOLD   204

#define APP_CLASS           L"AcerAspire7Pro_RGBKey_Wnd"
#define OSD_CLASS           L"AcerAspire7Pro_RGBKey_OSD"
#define APP_TITLE           L"Aspire 7 RGB"
#define MUTEX_NAME          L"Local\\AcerAspire7Pro_RGBKey_Mutex"
#define RUN_KEY_PATH        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VAL_NAME        L"Aspire7ProRGB"
#define THEME_KEY_PATH      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define DCHU_DLL_PATH       L"C:\\Program Files (x86)\\ControlCenter\\InsydeDCHU.dll"

#define UPD_HOST            L"github.com"
#define UPD_LATEST_PATH     L"/lghtnglly/aspire7-pro-rgb/releases/latest"
#define UPD_RAW_HOST        L"raw.githubusercontent.com"
#define UPD_CHANGELOG_PATH  L"/lghtnglly/aspire7-pro-rgb/main/CHANGELOG.md"
#define UPD_API_HOST        L"api.github.com"
#define UPD_API_PATH        L"/repos/lghtnglly/aspire7-pro-rgb/releases/latest"
#define UPD_UA              L"Aspire7ProRGB/1.8.0"
#define UPD_ALLOWED_PREFIX  "https://github.com/lghtnglly/aspire7-pro-rgb/releases/download/"

#define CMD_GET_KB_INFO     13
#define CMD_RGB_LIVE        0x67
#define TIMER_FRAME_ID      1
#define TIMER_AUTOUPD_ID    2
#define TIMER_OSD_HOLD_ID   3
#define TIMER_OSD_FADE_ID   4
#define FRAME_MS            35
#define FN_SYNC_MS          500
#define SOFT_DIM_AFTER_MS   600000ULL
#define WAKE_FADE_S         0.85f
#define FADE_OUT_OFF_S      1.50f
#define FADE_OUT_DIM_S      1.00f
#define OSD_HOLD_MS         1500
#define OSD_FADE_MS         25
#define OSD_W               252
#define OSD_H               60

#define WM_TRAYICON         (WM_APP + 1)
#define WM_UPDATE_RESULT    (WM_APP + 2)
#define WM_UPDATE_READY     (WM_APP + 3)
#define TRAY_UID            1

#define IDM_OPEN            100
#define IDM_MODE_MUSIC      101
#define IDM_MODE_BREATHE    102
#define IDM_MODE_RAINBOW    103
#define IDM_MODE_AMBIENT    104
#define IDM_MODE_OFF        105
#define IDM_EXIT            106
#define IDM_MODE_STATIC     107

#define HK_BASE_ID          10
#define SLOT_COUNT          6
#define AMB_W               16
#define AMB_H               9

/* Layout dimensions at 96 DPI (Stitch 400px card system). */
#define WIN_W               400
#define HEADER_H            54
#define FOOTER_H            48
#define WIN_H_CTRL_1S       458
#define WIN_H_CTRL_2S       502
#define PICKER_EXTRA_H      74
#define WIN_H_SETTINGS      540
#define SETTINGS_CONTENT_H  636
#define WIN_H_UPDATE        476

enum { TAB_CONTROL = 0, TAB_SETTINGS = 1 };
enum { THEME_SYSTEM = 0, THEME_DARK = 1, THEME_LIGHT = 2 };
enum { LANG_EN = 0, LANG_ID = 1 };
enum {
    MODE_OFF = 0, MODE_BREATHE = 1, MODE_MUSIC = 2,
    MODE_RAINBOW = 3, MODE_AMBIENT = 4, MODE_STATIC = 5
};
enum { IDLE_DISABLED = 0, IDLE_DIM = 1, IDLE_OFF = 2 };
enum { IDLE_STATE_ACTIVE = 0, IDLE_STATE_DIMMED = 1, IDLE_STATE_OFF = 2 };
enum { THERMAL_ECO = 0, THERMAL_BALANCED = 1, THERMAL_FULL = 2 };
enum { MUSIC_COL_STATIC = 0, MUSIC_COL_DYNAMIC = 1 };
enum {
    UPD_IDLE = 0, UPD_CHECKING = 1, UPD_UPTODATE = 2,
    UPD_AVAILABLE = 3, UPD_ERROR = 4, UPD_DOWNLOAD = 5
};
enum {
    HK_BRIGHT_UP = 0, HK_BRIGHT_DOWN, HK_COLOR_NEXT, HK_COLOR_PREV,
    HK_MODE_NEXT, HK_MODE_PREV, HK_TOGGLE_OFF, HK_COUNT
};

enum {
    STR_TAB_CONTROL = 0, STR_TAB_SETTINGS,
    STR_MODE, STR_MODE_STATIC, STR_MODE_BREATHE, STR_MODE_RAINBOW,
    STR_MODE_MUSIC, STR_MODE_AMBIENT, STR_MODE_OFF,
    STR_HINT_STATIC, STR_HINT_BREATHE, STR_HINT_RAINBOW,
    STR_HINT_MUSIC, STR_HINT_AMBIENT, STR_HINT_OFF,
    STR_ST_ACTIVE, STR_ST_LISTENING, STR_ST_IDLE, STR_ST_OFF,
    STR_ST_FADING, STR_ST_DIMMED, STR_ST_AUDIO_WAIT, STR_ST_FN_SYNC, STR_ST_KB_UNAVAIL,
    STR_COLOR, STR_AUTO, STR_EDIT, STR_RESET, STR_HUE, STR_SATURATION,
    STR_OFF_RESUME,
    STR_SLIDER_BRIGHT, STR_SLIDER_BREATHE, STR_SLIDER_SPEED, STR_SLIDER_MUSIC, STR_SLIDER_SMOOTH,
    STR_COLOR_MODE, STR_STATIC_COL, STR_DYNAMIC_COL,
    STR_THEME_LANG, STR_THEME, STR_THEME_SYS, STR_THEME_DARK, STR_THEME_LIGHT, STR_LANG,
    STR_IDLE_TITLE, STR_IDLE_DESC, STR_IDLE_DIS, STR_IDLE_DIM, STR_IDLE_OFF, STR_WAIT_TIME,
    STR_THERMAL_TITLE, STR_THERMAL_ECO, STR_THERMAL_BAL, STR_THERMAL_FULL,
    STR_THERMAL_DESC_ECO, STR_THERMAL_DESC_BAL, STR_THERMAL_DESC_FULL,
    STR_BEHAVIOR, STR_STARTUP, STR_OSD, STR_UPDATES, STR_CHECK_NOW,
    STR_CHECKING, STR_UP_TO_DATE, STR_OFFLINE, STR_RATE_LIMITED,
    STR_DL_START, STR_DL_FAIL,
    STR_HOTKEYS_TITLE, STR_HK_BRIGHT, STR_HK_COLOR, STR_HK_MODE, STR_HK_OFF, STR_HK_PRESS,
    STR_UPD_AVAIL_FMT, STR_UPD_CUR_FMT, STR_UPD_WHATS_NEW, STR_UPD_NOTES_FALLBACK,
    STR_UPD_LATER, STR_UPD_NOW, STR_UPD_DOWNLOADING, STR_UPD_BALLOON_TITLE, STR_UPD_BALLOON_FMT,
    STR_FOOTER_HIDE, STR_CREDIT, STR_OPEN, STR_EXIT,
    STR_COUNT
};

static const WCHAR *kStr[STR_COUNT][2] = {
    { L"Control",                                     L"Kontrol" },
    { L"Settings",                                    L"Pengaturan" },
    { L"Mode",                                        L"Mode" },
    { L"Static",                                      L"Statis" },
    { L"Slow Breathe",                                L"Napas Lambat" },
    { L"Slow Rainbow",                                L"Pelangi Lambat" },
    { L"Music Sync",                                  L"Sinkron Musik" },
    { L"Screen Ambient",                              L"Ambien Layar" },
    { L"Off",                                         L"Mati" },
    { L"Steady single color",                         L"Satu warna tetap" },
    { L"Calm fade in and out",                        L"Memudar masuk dan keluar secara halus" },
    { L"Gradual full-color transition",               L"Peralihan warna penuh secara bertahap" },
    { L"Pulses smoothly with system audio",           L"Berdenyut halus mengikuti audio sistem" },
    { L"Matches the color on your screen",            L"Menyesuaikan warna pada layar Anda" },
    { L"Backlight off with near-zero power use",      L"Lampu mati dengan penggunaan daya minimal" },
    { L"Active",                                      L"Aktif" },
    { L"Listening",                                   L"Mendengar" },
    { L"Idle",                                        L"Siaga" },
    { L"Off",                                         L"Mati" },
    { L"Fading",                                      L"Memudar" },
    { L"Dimmed",                                      L"Redup" },
    { L"Waiting",                                     L"Menunggu" },
    { L"Fn + *",                                      L"Fn + *" },
    { L"Unavailable",                                 L"Tidak tersedia" },
    { L"Color",                                       L"Warna" },
    { L"Auto",                                        L"Otomatis" },
    { L"Edit",                                        L"Ubah" },
    { L"Reset",                                       L"Atur Ulang" },
    { L"Hue",                                         L"Rona" },
    { L"Saturation",                                  L"Saturasi" },
    { L"Press Fn + * or select a mode to resume",     L"Tekan Fn + * atau pilih mode untuk lanjut" },
    { L"Brightness",                                  L"Kecerahan" },
    { L"Breathe cycle",                               L"Siklus napas" },
    { L"Cycle speed",                                 L"Kecepatan siklus" },
    { L"Music sensitivity",                           L"Sensitivitas musik" },
    { L"Smoothing",                                   L"Kehalusan" },
    { L"Color mode",                                  L"Mode warna" },
    { L"Static",                                      L"Statis" },
    { L"Dynamic",                                     L"Berubah" },
    { L"Appearance",                                  L"Tampilan" },
    { L"Theme",                                       L"Tema" },
    { L"System",                                      L"Sistem" },
    { L"Dark",                                        L"Gelap" },
    { L"Light",                                       L"Terang" },
    { L"Language",                                    L"Bahasa" },
    { L"Idle backlight",                              L"Lampu saat diam" },
    { L"Music and Ambient stay active",               L"Musik dan Ambien tetap aktif" },
    { L"Disabled",                                    L"Nonaktif" },
    { L"Auto-Dim",                                    L"Redup" },
    { L"Auto-Off",                                    L"Mati" },
    { L"Wait time",                                   L"Waktu tunggu" },
    { L"LED thermal care",                            L"Perlindungan suhu LED" },
    { L"Eco",                                         L"Hemat" },
    { L"Balanced",                                    L"Seimbang" },
    { L"Full",                                        L"Penuh" },
    { L"Softer brightness to keep keys coolest",      L"Kecerahan lembut agar tombol tetap sejuk" },
    { L"Caps bright heat while keeping red vivid",    L"Membatasi panas warna terang, merah tetap tegas" },
    { L"Higher output with gentle dim after 10 min",  L"Kecerahan tinggi, redup lembut setelah 10 menit" },
    { L"Behavior",                                    L"Perilaku" },
    { L"Start with Windows",                          L"Mulai bersama Windows" },
    { L"On-screen display (OSD)",                     L"Tampilan layar (OSD)" },
    { L"Auto-check updates",                          L"Periksa pembaruan otomatis" },
    { L"Check now",                                   L"Periksa" },
    { L"Checking...",                                 L"Memeriksa..." },
    { L"Up to date",                                  L"Versi terbaru" },
    { L"Offline",                                     L"Luring" },
    { L"Rate limited",                                L"Batas permintaan" },
    { L"Downloading update...",                       L"Mengunduh pembaruan..." },
    { L"Download failed",                             L"Unduhan gagal" },
    { L"Keyboard shortcuts",                          L"Pintasan papan ketik" },
    { L"Brightness",                                  L"Kecerahan" },
    { L"Color",                                       L"Warna" },
    { L"Mode",                                        L"Mode" },
    { L"Toggle Off",                                  L"Mati / Nyala" },
    { L"Press keys...",                               L"Tekan tombol..." },
    { L"Update available (%ls)",                      L"Pembaruan tersedia (%ls)" },
    { L"Current version: v" APP_VERSION,              L"Versi saat ini: v" APP_VERSION },
    { L"What is new",                                 L"Pembaruan terbaru" },
    { L"Performance and stability improvements.",     L"Peningkatan kinerja dan stabilitas." },
    { L"Later",                                       L"Nanti" },
    { L"Update now",                                  L"Perbarui sekarang" },
    { L"Downloading...",                              L"Mengunduh..." },
    { L"Update available",                            L"Pembaruan tersedia" },
    { L"Version %ls is ready to install",             L"Versi %ls siap dipasang" },
    { L"Close hides to tray",                         L"Tutup menyembunyikan ke baki sistem" },
    { L"Aspire 7 RGB v" APP_VERSION L" \u00B7 lghtnglly",
                                                      L"Aspire 7 RGB v" APP_VERSION L" \u00B7 lghtnglly" },
    { L"Open",                                        L"Buka" },
    { L"Exit",                                        L"Keluar" }
};

enum {
    HIT_NONE = 0,
    HIT_TAB_CONTROL, HIT_TAB_SETTINGS,
    HIT_MODE_STATIC, HIT_MODE_BREATHE, HIT_MODE_RAINBOW,
    HIT_MODE_MUSIC, HIT_MODE_AMBIENT, HIT_MODE_OFF,
    HIT_SWATCH_0, HIT_SWATCH_1, HIT_SWATCH_2,
    HIT_SWATCH_3, HIT_SWATCH_4, HIT_SWATCH_5,
    HIT_CUSTOM, HIT_RESET_SLOTS, HIT_PICKER_HUE, HIT_PICKER_SAT,
    HIT_MUSIC_COL_STATIC, HIT_MUSIC_COL_DYNAMIC,
    HIT_SLIDER_1, HIT_SLIDER_2,
    HIT_THEME_SYS, HIT_THEME_DARK, HIT_THEME_LIGHT,
    HIT_LANG_EN, HIT_LANG_ID,
    HIT_IDLE_DIS, HIT_IDLE_DIM, HIT_IDLE_OFF,
    HIT_IDLE_MINUS, HIT_IDLE_PLUS, HIT_SLIDER_IDLE,
    HIT_THERMAL_ECO, HIT_THERMAL_BAL, HIT_THERMAL_FULL,
    HIT_TOGGLE_STARTUP, HIT_TOGGLE_OSD, HIT_TOGGLE_AUTOUPD, HIT_CHECK_UPDATE,
    HIT_TOGGLE_HOTKEY, HIT_HK_RESET,
    HIT_HK_0, HIT_HK_1, HIT_HK_2, HIT_HK_3, HIT_HK_4, HIT_HK_5, HIT_HK_6,
    HIT_UPD_NOW, HIT_UPD_LATER,
    HIT_EXIT,
    HIT_MAX
};

typedef struct {
    COLORREF canvas, card, border, ctrl, hover, text, muted, subtle, track;
    COLORREF exit_hov, exit_bdr;
} ThemeColors;

static const ThemeColors kDarkTheme = {
    RGB( 14,  16,  21), /* #0E1015 */
    RGB( 22,  25,  34), /* #161922 */
    RGB( 35,  39,  52), /* #232734 */
    RGB( 29,  33,  45), /* #1D212D */
    RGB( 37,  42,  56), /* #252A38 */
    RGB(243, 244, 246), /* #F3F4F6 */
    RGB(156, 163, 175), /* #9CA3AF */
    RGB(107, 114, 128), /* #6B7280 */
    RGB( 37,  42,  56), /* #252A38 */
    RGB( 58,  30,  36),
    RGB(130,  58,  70)
};

static const ThemeColors kLightTheme = {
    RGB(245, 246, 250), /* #F5F6FA */
    RGB(255, 255, 255), /* #FFFFFF */
    RGB(228, 231, 238), /* #E4E7EE */
    RGB(238, 240, 245), /* #EEF0F5 */
    RGB(229, 232, 240), /* #E5E8F0 */
    RGB( 17,  24,  39), /* #111827 */
    RGB(107, 114, 128), /* #6B7280 */
    RGB(156, 163, 175), /* #9CA3AF */
    RGB(220, 225, 236), /* #DCE1EC */
    RGB(254, 235, 238),
    RGB(229, 115, 115)
};

static const COLORREF kDefaultSlots[SLOT_COUNT] = {
    RGB(255,   0,   0), /* 0 Red    */
    RGB(  0,  43, 255), /* 1 Blue   */
    RGB(255, 230,   0), /* 2 Yellow */
    RGB(157,   0, 255), /* 3 Purple */
    RGB(  0, 255,   0), /* 4 Green  */
    RGB(  0, 229, 255)  /* 5 Cyan   */
};

static const int kIdleStops[] = {
     1,  2,  3,  4,  5,  6,  7,  8,  9, 10,
    15, 20, 25, 30, 35, 40, 45, 50, 55, 60,
    75, 90, 105, 120, 135, 150, 165, 180,
    195, 210, 225, 240, 255, 270, 285, 300
};
#define IDLE_STOP_COUNT ((int)(sizeof(kIdleStops) / sizeof(kIdleStops[0])))

typedef struct { UINT mod; UINT vk; } HotkeyBind;

static const HotkeyBind kDefaultHotkeys[HK_COUNT] = {
    { MOD_ALT | MOD_SHIFT,   VK_UP    },
    { MOD_ALT | MOD_SHIFT,   VK_DOWN  },
    { MOD_ALT | MOD_SHIFT,   VK_RIGHT },
    { MOD_ALT | MOD_SHIFT,   VK_LEFT  },
    { MOD_CONTROL | MOD_ALT, VK_RIGHT },
    { MOD_CONTROL | MOD_ALT, VK_LEFT  },
    { MOD_CONTROL | MOD_ALT, VK_DOWN  }
};

typedef int (*PFN_GetDCHU_Data_Buffer)(int command, unsigned char *buffer);
typedef int (*PFN_SetDCHU_Data)(int command, unsigned char *buffer, int length);
typedef int (*PFN_ReadAppSettings)(int page, int offset, int length, unsigned char *buffer);

static const GUID kCLSID_MMDeviceEnumerator = {
    0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e }
};
static const GUID kIID_IMMDeviceEnumerator = {
    0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 }
};
static const GUID kIID_IAudioClient = {
    0x1cb9ad4c, 0xdbfa, 0x4c32, { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 }
};
static const GUID kIID_IAudioCaptureClient = {
    0xc8adbd64, 0xe71e, 0x48a0, { 0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17 }
};
static const GUID kSubType_IEEE_FLOAT = {
    0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
};
static const GUID kSubType_PCM = {
    0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
};
static const GUID kGUID_CONSOLE_DISPLAY_STATE = {
    0x6fe69556, 0x704a, 0x47a0, { 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47 }
};

typedef struct {
    HMODULE dll;
    PFN_GetDCHU_Data_Buffer fn_get_buf;
    PFN_SetDCHU_Data fn_set;
    PFN_ReadAppSettings fn_read_cfg;
    int kb_type, halve_7bit, has_prev;
    unsigned char prev[3];
    unsigned char cur_r, cur_g, cur_b;
    unsigned char oem_r, oem_g, oem_b;
    ULONGLONG high_power_since;
    float soft_dim_mult;
    int has_fn_bright;
    unsigned char fn_bright_base;
    ULONGLONG last_fn_check;
} EcState;

typedef struct {
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device;
    IAudioClient *client;
    IAudioCaptureClient *capture;
    UINT32 sample_rate;
    UINT16 channels, block_align;
    int is_float, active;
    float lp_state, lp_alpha, peak, env, prev_env, dyn_hue;
    ULONGLONG retry_after_ms;
} WasapiState;

typedef struct {
    HDC mem_dc;
    HBITMAP dib;
    HGDIOBJ old_bmp;
    DWORD *bits;
    int ready, tick_div;
    float r, g, b;
} AmbientState;

typedef struct {
    volatile LONG busy;
    int status, manual_check, show_modal;
    int maj, min, pat, dl_ok;
    WCHAR version[32], notes[512], status_msg[64];
    char dl_url[512];
} UpdateState;

typedef struct {
    HWND hwnd, osd_hwnd;
    int osd_alpha;
    HINSTANCE hinst;
    HANDLE mutex;
    HPOWERNOTIFY power_notify;
    HICON tray_icon, win_icon_big, header_icon, footer_icon;
    int uses_res_icon;
    HANDLE font_res[2];
    int has_poppins;
    HFONT font_title, font_label, font_text, font_small, font_osd_title, font_osd_small;
    UINT dpi;
    int tray_added, exiting, timer_interval, power_display_off;
    int tab, scroll_y, picker_open, is_light;
    float picker_hue, picker_sat;

    /* Persisted settings */
    int mode, last_active_mode, active_slot;
    COLORREF slots[SLOT_COUNT];
    unsigned char base_r, base_g, base_b;
    int breathe_ds, rainbow_s, rainbow_bright;
    int music_sens, music_color_mode;
    int ambient_smooth, ambient_bright;
    int static_bright, master_bright;
    int lang, theme_mode;
    int idle_mode, idle_sec, thermal_mode;
    int hotkey_enabled, hotkey_active, recording_hk;
    HotkeyBind hk[HK_COUNT];
    int hk_ok[HK_COUNT];
    int auto_update, show_osd, startup_enabled, settings_dirty;
    WCHAR ini_path[MAX_PATH], exe_path[MAX_PATH];

    /* Timing & smooth transitions */
    LARGE_INTEGER qpc_freq, anim_start, last_tick_qpc;
    ULONGLONG last_kb_tick;
    int raw_input_on, idle_state;
    float idle_fade, wake_fade;
    unsigned char last_preview_r, last_preview_g, last_preview_b;
    int preview_tick;

    /* UI interaction */
    int hover_id, drag_id, tracking_mouse;
    RECT rc_ctrl[HIT_MAX];

    EcState ec;
    WasapiState audio;
    AmbientState ambient;
    UpdateState upd;
    const WCHAR *status_text;
} AppState;

static AppState g_app;

static const WCHAR *tr(int id) {
    int l = (g_app.lang == LANG_ID) ? LANG_ID : LANG_EN;
    return (id >= 0 && id < STR_COUNT) ? kStr[id][l] : L"";
}
static const ThemeColors *theme(void) { return g_app.is_light ? &kLightTheme : &kDarkTheme; }
static int S(int px) { return MulDiv(px, (int)g_app.dpi, 96); }
static int clamp_int(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float clamp_f(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float smoothstep01(float t) { t = clamp_f(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
static void trim_memory(void) { SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }

static COLORREF blend_col(COLORREF a, COLORREF b, float t) {
    t = clamp_f(t, 0.0f, 1.0f);
    return RGB((int)lroundf(GetRValue(a) * (1.0f - t) + GetRValue(b) * t),
               (int)lroundf(GetGValue(a) * (1.0f - t) + GetGValue(b) * t),
               (int)lroundf(GetBValue(a) * (1.0f - t) + GetBValue(b) * t));
}

static int has_two_sliders(void) {
    return (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT || g_app.mode == MODE_MUSIC);
}

static int cur_win_h(void) {
    if (g_app.upd.show_modal) return WIN_H_UPDATE;
    if (g_app.tab == TAB_SETTINGS) return WIN_H_SETTINGS;
    {
        int h = has_two_sliders() ? WIN_H_CTRL_2S : WIN_H_CTRL_1S;
        if (g_app.picker_open) h += PICKER_EXTRA_H;
        return h;
    }
}

static int settings_max_scroll(void) {
    int vp = S(WIN_H_SETTINGS - HEADER_H - FOOTER_H);
    int tot = S(SETTINGS_CONTENT_H);
    return (tot > vp) ? (tot - vp) : 0;
}

static void resize_window_to_state(void) {
    RECT wr;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    if (!g_app.hwnd) return;
    SetRect(&wr, 0, 0, S(WIN_W), S(cur_win_h()));
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    SetWindowPos(g_app.hwnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/* ---------- Theme ---------- */

static int read_system_light_theme(void) {
    HKEY hk = NULL;
    DWORD val = 0, sz = sizeof(val), type = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, THEME_KEY_PATH, 0, KEY_QUERY_VALUE, &hk) == ERROR_SUCCESS) {
        if (RegQueryValueExW(hk, L"AppsUseLightTheme", NULL, &type, (LPBYTE)&val, &sz) == ERROR_SUCCESS &&
            type == REG_DWORD) {
            RegCloseKey(hk);
            return val ? 1 : 0;
        }
        RegCloseKey(hk);
    }
    return 0;
}

static void apply_theme(void) {
    BOOL dark;
    if (g_app.theme_mode == THEME_LIGHT) g_app.is_light = 1;
    else if (g_app.theme_mode == THEME_DARK) g_app.is_light = 0;
    else g_app.is_light = read_system_light_theme();
    dark = g_app.is_light ? FALSE : TRUE;
    if (g_app.hwnd) {
        DwmSetWindowAttribute(g_app.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        if (IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
    if (g_app.osd_hwnd && IsWindowVisible(g_app.osd_hwnd)) {
        InvalidateRect(g_app.osd_hwnd, NULL, FALSE);
    }
}

/* ---------- Color & calibrated brightness ---------- */

static void hsv_to_rgb_f(float h, float s, float v, float *out_r, float *out_g, float *out_b) {
    float c, x, m, r = 0, g = 0, b = 0, h6;
    int sec;
    h = fmodf(h, 360.0f); if (h < 0.0f) h += 360.0f;
    c = v * s; h6 = h / 60.0f; sec = (int)floorf(h6);
    x = c * (1.0f - fabsf(fmodf(h6, 2.0f) - 1.0f)); m = v - c;
    switch (sec) {
    case 0: r = c; g = x; break;
    case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;
    case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;
    default: r = c; b = x; break;
    }
    *out_r = r + m; *out_g = g + m; *out_b = b + m;
}

static void rgb_to_hsv_f(float r, float g, float b, float *h, float *s, float *v) {
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn;
    *v = mx; *s = (mx > 1e-5f) ? (d / mx) : 0.0f;
    if (d < 1e-5f) *h = 0.0f;
    else if (mx == r) *h = 60.0f * fmodf((g - b) / d, 6.0f);
    else if (mx == g) *h = 60.0f * ((b - r) / d + 2.0f);
    else *h = 60.0f * ((r - g) / d + 4.0f);
    if (*h < 0.0f) *h += 360.0f;
}

static void sync_picker_from_base(void) {
    float h, s, v;
    rgb_to_hsv_f((float)g_app.base_r / 255.0f, (float)g_app.base_g / 255.0f,
                 (float)g_app.base_b / 255.0f, &h, &s, &v);
    g_app.picker_hue = h;
    g_app.picker_sat = clamp_f(s, 0.30f, 1.00f);
}

/* Calibrated curve [0.085..1.000], gamma 1.8 so Green/Blue never cut out at 10%. */
static double brightness_gain(int pct) {
    double t = (double)(clamp_int(pct, 10, 100) - 10) / 90.0;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    return 0.085 + 0.915 * pow(t, 1.8);
}

static void scale_rgb_calibrated(unsigned char sr, unsigned char sg, unsigned char sb,
                                 int pct, double fade_mult,
                                 unsigned char *or_, unsigned char *og_, unsigned char *ob_) {
    double g = brightness_gain(pct) * fade_mult;
    *or_ = (unsigned char)clamp_int((int)lround((double)sr * g), 0, 255);
    *og_ = (unsigned char)clamp_int((int)lround((double)sg * g), 0, 255);
    *ob_ = (unsigned char)clamp_int((int)lround((double)sb * g), 0, 255);
}

static int step_brightness_pct(int cur, int dir) {
    int snapped = ((clamp_int(cur, 10, 100) + 5) / 10) * 10;
    return clamp_int(snapped + dir * 10, 10, 100);
}

static COLORREF active_accent(void) {
    float r, g, b, lum;
    if (g_app.mode == MODE_RAINBOW) return g_app.is_light ? RGB(79, 70, 229) : RGB(129, 140, 248);
    if (g_app.mode == MODE_AMBIENT) return g_app.is_light ? RGB(13, 148, 136) : RGB(94, 234, 212);
    if (g_app.mode == MODE_OFF)     return g_app.is_light ? RGB(107, 114, 128) : RGB(124, 132, 148);
    if (g_app.mode == MODE_MUSIC && g_app.music_color_mode == MUSIC_COL_DYNAMIC) {
        hsv_to_rgb_f(g_app.audio.dyn_hue, 0.92f, 1.0f, &r, &g, &b);
    } else {
        r = (float)g_app.base_r / 255.0f;
        g = (float)g_app.base_g / 255.0f;
        b = (float)g_app.base_b / 255.0f;
    }
    lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    if (!g_app.is_light && lum < 0.36f) {
        float lift = 0.36f - lum;
        r = clamp_f(r + lift * 0.85f, 0.0f, 1.0f);
        g = clamp_f(g + lift * 0.85f, 0.0f, 1.0f);
        b = clamp_f(b + lift * 0.95f, 0.0f, 1.0f);
    } else if (g_app.is_light && lum > 0.58f) {
        float sc = 0.58f / lum;
        r *= sc; g *= sc; b *= sc;
    }
    return RGB((int)lroundf(r * 255.0f), (int)lroundf(g * 255.0f), (int)lroundf(b * 255.0f));
}

/* ---------- EC volatile controller (zero-flash dark-first gate ON) ---------- */

static void ec_read_oem_color(void) {
    unsigned char oem[3] = { 0, 0, 0 };
    if (g_app.ec.fn_read_cfg &&
        g_app.ec.fn_read_cfg(2, 0x51, 3, oem) != 0 &&
        (oem[0] != 0 || oem[1] != 0 || oem[2] != 0)) {
        g_app.ec.oem_r = oem[0]; g_app.ec.oem_g = oem[1]; g_app.ec.oem_b = oem[2];
    } else if (g_app.ec.oem_r == 0 && g_app.ec.oem_g == 0 && g_app.ec.oem_b == 0) {
        g_app.ec.oem_r = 0; g_app.ec.oem_g = 0; g_app.ec.oem_b = 200;
    }
}

static void ec_record_fn_bright(void) {
    unsigned char b = 0;
    if (g_app.ec.fn_read_cfg && g_app.ec.fn_read_cfg(2, 0x23, 1, &b) != 0) {
        g_app.ec.fn_bright_base = b;
        g_app.ec.has_fn_bright = 1;
        g_app.ec.last_fn_check = GetTickCount64();
    }
}

static void ec_pack_rgb(unsigned char r, unsigned char g, unsigned char b, unsigned char out[4]) {
    if (r == 0 && ((g == 0xFE && b == 0x81) || (g == 0xFF && b == 0x7F))) b = 0x46;
    if (g_app.ec.halve_7bit) { r /= 2; g /= 2; b /= 2; }
    out[0] = g; out[1] = r; out[2] = b; out[3] = 0xF0;
}

static void ec_apply_thermal(unsigned char *r, unsigned char *g, unsigned char *b) {
    float rf = (float)(*r), gf = (float)(*g), bf = (float)(*b);
    float max_sum = (g_app.thermal_mode == THERMAL_ECO) ? 300.0f
                  : (g_app.thermal_mode == THERMAL_FULL) ? 580.0f : 400.0f;
    float peak = (g_app.thermal_mode == THERMAL_ECO) ? 0.70f : 1.00f;
    float sum;
    ULONGLONG now;

    rf *= peak; gf *= peak; bf *= peak;
    sum = rf + gf + bf;
    if (sum > max_sum && sum > 1.0f) {
        float sc = max_sum / sum;
        rf *= sc; gf *= sc; bf *= sc; sum = max_sum;
    }

    now = GetTickCount64();
    if (sum > 320.0f) {
        if (g_app.ec.high_power_since == 0) g_app.ec.high_power_since = now;
        else if ((now - g_app.ec.high_power_since) >= SOFT_DIM_AFTER_MS)
            g_app.ec.soft_dim_mult += (0.85f - g_app.ec.soft_dim_mult) * 0.02f;
    } else {
        g_app.ec.high_power_since = 0;
        if (g_app.ec.soft_dim_mult < 0.999f) {
            g_app.ec.soft_dim_mult += (1.0f - g_app.ec.soft_dim_mult) * 0.05f;
            if (g_app.ec.soft_dim_mult > 0.995f) g_app.ec.soft_dim_mult = 1.0f;
        }
    }
    *r = (unsigned char)clamp_int((int)lroundf(rf * g_app.ec.soft_dim_mult), 0, 255);
    *g = (unsigned char)clamp_int((int)lroundf(gf * g_app.ec.soft_dim_mult), 0, 255);
    *b = (unsigned char)clamp_int((int)lroundf(bf * g_app.ec.soft_dim_mult), 0, 255);
}

static void ec_init(void) {
    unsigned char info[256] = {0};
    g_app.ec.oem_r = 0; g_app.ec.oem_g = 0; g_app.ec.oem_b = 200;
    g_app.ec.soft_dim_mult = 1.0f;
    g_app.ec.dll = LoadLibraryW(DCHU_DLL_PATH);
    if (!g_app.ec.dll) return;
    g_app.ec.fn_get_buf = (PFN_GetDCHU_Data_Buffer)(void *)GetProcAddress(g_app.ec.dll, "GetDCHU_Data_Buffer");
    g_app.ec.fn_set     = (PFN_SetDCHU_Data)(void *)GetProcAddress(g_app.ec.dll, "SetDCHU_Data");
    g_app.ec.fn_read_cfg = (PFN_ReadAppSettings)(void *)GetProcAddress(g_app.ec.dll, "ReadAppSettings");
    if (!g_app.ec.fn_set) {
        FreeLibrary(g_app.ec.dll); g_app.ec.dll = NULL;
        g_app.ec.fn_get_buf = NULL; g_app.ec.fn_read_cfg = NULL;
        return;
    }
    g_app.ec.kb_type = 0x06;
    if (g_app.ec.fn_get_buf && g_app.ec.fn_get_buf(CMD_GET_KB_INFO, info) != 0)
        g_app.ec.kb_type = info[0x0F];
    g_app.ec.halve_7bit = (g_app.ec.kb_type == 0x06 || g_app.ec.kb_type == 0x16);
    ec_read_oem_color();
}

/* Zero-flash wake: ALWAYS zero 0xF0 BEFORE raising 0xF4 so OEM color never flashes. */
static void ec_gate_on_dark(void) {
    unsigned char rgb_zero[4] = { 0x00, 0x00, 0x00, 0xF0 };
    unsigned char gate_on[4]  = { 0x07, 0x10, 0x01, 0xE0 };
    unsigned char br_on[4]    = { 0xBF, 0x00, 0x00, 0xF4 };
    g_app.ec.cur_r = g_app.ec.cur_g = g_app.ec.cur_b = 0;
    if (!g_app.ec.fn_set) return;
    g_app.ec.fn_set(CMD_RGB_LIVE, rgb_zero, 4);
    g_app.ec.fn_set(CMD_RGB_LIVE, gate_on, 4);
    g_app.ec.fn_set(CMD_RGB_LIVE, br_on, 4);
    g_app.ec.prev[0] = 0; g_app.ec.prev[1] = 0; g_app.ec.prev[2] = 0;
    g_app.ec.has_prev = 1;
    ec_record_fn_bright();
}

static void ec_send_rgb(unsigned char r, unsigned char g, unsigned char b, int force) {
    unsigned char buf[4];
    ec_apply_thermal(&r, &g, &b);
    g_app.ec.cur_r = r; g_app.ec.cur_g = g; g_app.ec.cur_b = b;
    if (!g_app.ec.fn_set) return;
    ec_pack_rgb(r, g, b, buf);
    if (!force && g_app.ec.has_prev &&
        g_app.ec.prev[0] == buf[0] && g_app.ec.prev[1] == buf[1] && g_app.ec.prev[2] == buf[2]) {
        return;
    }
    g_app.ec.fn_set(CMD_RGB_LIVE, buf, 4);
    g_app.ec.prev[0] = buf[0]; g_app.ec.prev[1] = buf[1]; g_app.ec.prev[2] = buf[2];
    g_app.ec.has_prev = 1;
}

/* Flash-free Fn+*-safe Off: darken first, pre-load OEM color, keep master gate armed. */
static void ec_led_off(void) {
    unsigned char br_off[4]  = { 0x00, 0x00, 0x00, 0xF4 };
    unsigned char rgb_oem[4];
    unsigned char gate_on[4] = { 0x07, 0x10, 0x01, 0xE0 };
    g_app.ec.cur_r = g_app.ec.cur_g = g_app.ec.cur_b = 0;
    g_app.ec.has_prev = 0;
    g_app.ec.high_power_since = 0;
    g_app.ec.soft_dim_mult = 1.0f;
    if (!g_app.ec.fn_set) return;
    ec_read_oem_color();
    ec_pack_rgb(g_app.ec.oem_r, g_app.ec.oem_g, g_app.ec.oem_b, rgb_oem);
    g_app.ec.fn_set(CMD_RGB_LIVE, br_off, 4);
    g_app.ec.fn_set(CMD_RGB_LIVE, rgb_oem, 4);
    g_app.ec.fn_set(CMD_RGB_LIVE, gate_on, 4);
}

static void ec_close(void) {
    ec_led_off();
    if (g_app.ec.dll) {
        FreeLibrary(g_app.ec.dll); g_app.ec.dll = NULL;
        g_app.ec.fn_get_buf = NULL; g_app.ec.fn_set = NULL; g_app.ec.fn_read_cfg = NULL;
    }
}

/* ---------- WASAPI Loopback ---------- */

static void audio_stop(void) {
    if (g_app.audio.client && g_app.audio.active) IAudioClient_Stop(g_app.audio.client);
    if (g_app.audio.capture) { IAudioCaptureClient_Release(g_app.audio.capture); g_app.audio.capture = NULL; }
    if (g_app.audio.client)  { IAudioClient_Release(g_app.audio.client); g_app.audio.client = NULL; }
    if (g_app.audio.device)  { IMMDevice_Release(g_app.audio.device); g_app.audio.device = NULL; }
    if (g_app.audio.enumerator) { IMMDeviceEnumerator_Release(g_app.audio.enumerator); g_app.audio.enumerator = NULL; }
    g_app.audio.active = 0; g_app.audio.lp_state = 0.0f;
    g_app.audio.peak = 0.03f; g_app.audio.env = 0.0f; g_app.audio.prev_env = 0.0f;
}

static int audio_start(void) {
    HRESULT hr;
    WAVEFORMATEX *pwfx = NULL;
    REFERENCE_TIME buf_dur = 2000000;
    int ok = 0, fmt_ok = 0;
    double w;
    audio_stop();
    hr = CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                          &kIID_IMMDeviceEnumerator, (void **)&g_app.audio.enumerator);
    if (FAILED(hr)) goto fail;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(g_app.audio.enumerator, eRender, eConsole, &g_app.audio.device);
    if (FAILED(hr)) goto fail;
    hr = IMMDevice_Activate(g_app.audio.device, &kIID_IAudioClient, CLSCTX_ALL, NULL, (void **)&g_app.audio.client);
    if (FAILED(hr)) goto fail;
    hr = IAudioClient_GetMixFormat(g_app.audio.client, &pwfx);
    if (FAILED(hr) || !pwfx) goto fail;
    if (pwfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && pwfx->wBitsPerSample == 32) {
        g_app.audio.is_float = 1; fmt_ok = 1;
    } else if (pwfx->wFormatTag == WAVE_FORMAT_PCM && pwfx->wBitsPerSample == 16) {
        g_app.audio.is_float = 0; fmt_ok = 1;
    } else if (pwfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && pwfx->cbSize >= 22) {
        WAVEFORMATEXTENSIBLE *ext = (WAVEFORMATEXTENSIBLE *)pwfx;
        if (IsEqualGUID(&ext->SubFormat, &kSubType_IEEE_FLOAT) && pwfx->wBitsPerSample == 32) {
            g_app.audio.is_float = 1; fmt_ok = 1;
        } else if (IsEqualGUID(&ext->SubFormat, &kSubType_PCM) && pwfx->wBitsPerSample == 16) {
            g_app.audio.is_float = 0; fmt_ok = 1;
        }
    }
    if (!fmt_ok || pwfx->nChannels == 0 || pwfx->nSamplesPerSec == 0) goto fail;
    g_app.audio.sample_rate = pwfx->nSamplesPerSec;
    g_app.audio.channels = pwfx->nChannels;
    g_app.audio.block_align = pwfx->nBlockAlign;
    w = (2.0 * M_PI * 160.0) / (double)g_app.audio.sample_rate;
    g_app.audio.lp_alpha = (float)(w / (1.0 + w));
    g_app.audio.lp_state = 0.0f; g_app.audio.peak = 0.03f; g_app.audio.env = 0.0f; g_app.audio.prev_env = 0.0f;
    hr = IAudioClient_Initialize(g_app.audio.client, AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_LOOPBACK, buf_dur, 0, pwfx, NULL);
    if (FAILED(hr)) goto fail;
    hr = IAudioClient_GetService(g_app.audio.client, &kIID_IAudioCaptureClient, (void **)&g_app.audio.capture);
    if (FAILED(hr)) goto fail;
    hr = IAudioClient_Start(g_app.audio.client);
    if (FAILED(hr)) goto fail;
    g_app.audio.active = 1; g_app.audio.retry_after_ms = 0; ok = 1;
fail:
    if (pwfx) CoTaskMemFree(pwfx);
    if (!ok) { audio_stop(); g_app.audio.retry_after_ms = GetTickCount64() + 1500; }
    return ok;
}

static float audio_poll_level(float dt_s) {
    UINT32 packet_len = 0;
    double sum_sq = 0.0;
    UINT64 total_frames = 0;
    float rms = 0.0f, gain, target, atk_rel, delta;
    HRESULT hr;

    if (!g_app.audio.active) {
        if (GetTickCount64() >= g_app.audio.retry_after_ms) audio_start();
        if (!g_app.audio.active) {
            g_app.status_text = tr(STR_ST_AUDIO_WAIT);
            g_app.audio.env *= 0.80f;
            return powf(g_app.audio.env, 1.8f);
        }
    }
    g_app.status_text = tr(STR_ST_LISTENING);

    hr = IAudioCaptureClient_GetNextPacketSize(g_app.audio.capture, &packet_len);
    if (FAILED(hr)) goto dev_lost;
    while (packet_len > 0) {
        BYTE *data = NULL;
        UINT32 frames = 0, i;
        DWORD flags = 0;
        hr = IAudioCaptureClient_GetBuffer(g_app.audio.capture, &data, &frames, &flags, NULL, NULL);
        if (FAILED(hr)) goto dev_lost;
        if (frames > 0) {
            int silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            UINT16 ch = g_app.audio.channels;
            float lp = g_app.audio.lp_state, alpha = g_app.audio.lp_alpha;
            for (i = 0; i < frames; i++) {
                float mono = 0.0f;
                if (!silent && data) {
                    const BYTE *fp = data + (size_t)i * g_app.audio.block_align;
                    UINT16 c;
                    if (g_app.audio.is_float) {
                        const float *f = (const float *)fp;
                        for (c = 0; c < ch; c++) mono += f[c];
                    } else {
                        const short *s = (const short *)fp;
                        for (c = 0; c < ch; c++) mono += (float)s[c] / 32768.0f;
                    }
                    mono /= (float)ch;
                }
                lp += alpha * (mono - lp);
                sum_sq += (double)(lp * lp);
            }
            g_app.audio.lp_state = lp;
            total_frames += frames;
        }
        hr = IAudioCaptureClient_ReleaseBuffer(g_app.audio.capture, frames);
        if (FAILED(hr)) goto dev_lost;
        hr = IAudioCaptureClient_GetNextPacketSize(g_app.audio.capture, &packet_len);
        if (FAILED(hr)) goto dev_lost;
    }

    if (total_frames > 0) rms = (float)sqrt(sum_sq / (double)total_frames);
    if (rms > g_app.audio.peak) g_app.audio.peak = rms;
    else { g_app.audio.peak *= 0.992f; if (g_app.audio.peak < 0.025f) g_app.audio.peak = 0.025f; }

    if (rms < 0.002f) target = 0.0f;
    else {
        gain = 0.45f + ((float)g_app.music_sens / 100.0f) * 2.15f;
        target = (rms / g_app.audio.peak) * gain;
        if (target > 1.0f) target = 1.0f;
    }
    g_app.audio.prev_env = g_app.audio.env;
    atk_rel = (target > g_app.audio.env) ? 0.65f : 0.18f;
    g_app.audio.env += (target - g_app.audio.env) * atk_rel;
    if (g_app.audio.env < 0.004f) g_app.audio.env = 0.0f;

    /* Dynamic music color flow: slow drift + bass beat nudge. */
    if (g_app.music_color_mode == MUSIC_COL_DYNAMIC) {
        g_app.audio.dyn_hue = fmodf(g_app.audio.dyn_hue + dt_s * 18.0f, 360.0f);
        delta = g_app.audio.env - g_app.audio.prev_env;
        if (delta > 0.14f) {
            g_app.audio.dyn_hue = fmodf(g_app.audio.dyn_hue + delta * 65.0f, 360.0f);
        }
    }
    return powf(g_app.audio.env, 1.8f);

dev_lost:
    audio_stop();
    g_app.audio.retry_after_ms = GetTickCount64() + 1500;
    g_app.status_text = tr(STR_ST_AUDIO_WAIT);
    return 0.0f;
}

/* ---------- Screen Ambient (16x9 reusable DIB + white-screen guard) ---------- */

static void ambient_stop(void) {
    if (g_app.ambient.mem_dc) {
        if (g_app.ambient.old_bmp) { SelectObject(g_app.ambient.mem_dc, g_app.ambient.old_bmp); g_app.ambient.old_bmp = NULL; }
        DeleteDC(g_app.ambient.mem_dc); g_app.ambient.mem_dc = NULL;
    }
    if (g_app.ambient.dib) { DeleteObject(g_app.ambient.dib); g_app.ambient.dib = NULL; }
    g_app.ambient.bits = NULL; g_app.ambient.ready = 0; g_app.ambient.tick_div = 0;
}

static int ambient_start(void) {
    BITMAPINFO bi;
    HDC sdc;
    ambient_stop();
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = AMB_W; bi.bmiHeader.biHeight = -AMB_H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    sdc = GetDC(NULL);
    if (!sdc) return 0;
    g_app.ambient.mem_dc = CreateCompatibleDC(sdc);
    if (g_app.ambient.mem_dc) {
        g_app.ambient.dib = CreateDIBSection(g_app.ambient.mem_dc, &bi, DIB_RGB_COLORS,
                                             (void **)&g_app.ambient.bits, NULL, 0);
        if (g_app.ambient.dib && g_app.ambient.bits) {
            g_app.ambient.old_bmp = SelectObject(g_app.ambient.mem_dc, g_app.ambient.dib);
            SetStretchBltMode(g_app.ambient.mem_dc, HALFTONE);
            SetBrushOrgEx(g_app.ambient.mem_dc, 0, 0, NULL);
            g_app.ambient.ready = 1;
        }
    }
    ReleaseDC(NULL, sdc);
    if (!g_app.ambient.ready) { ambient_stop(); return 0; }
    return 1;
}

static void ambient_sample(unsigned char *or_, unsigned char *og_, unsigned char *ob_) {
    if (!g_app.ambient.ready && !ambient_start()) { *or_ = *og_ = *ob_ = 0; return; }
    if ((g_app.ambient.tick_div++ & 1) == 0) {
        HDC sdc = GetDC(NULL);
        if (sdc) {
            int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN), i;
            double wr = 0, wg = 0, wb = 0, wsum = 0;
            if (sw > 0 && sh > 0 && StretchBlt(g_app.ambient.mem_dc, 0, 0, AMB_W, AMB_H, sdc, 0, 0, sw, sh, SRCCOPY)) {
                for (i = 0; i < AMB_W * AMB_H; i++) {
                    DWORD p = g_app.ambient.bits[i];
                    float pr = (float)((p >> 16) & 0xFF) / 255.0f;
                    float pg = (float)((p >>  8) & 0xFF) / 255.0f;
                    float pb = (float)( p        & 0xFF) / 255.0f;
                    float mx = pr > pg ? (pr > pb ? pr : pb) : (pg > pb ? pg : pb);
                    float mn = pr < pg ? (pr < pb ? pr : pb) : (pg < pb ? pg : pb);
                    float sat = (mx > 1e-4f) ? ((mx - mn) / mx) : 0.0f;
                    float w = 0.15f + (sat * 1.8f) + (mx * 0.45f);
                    wr += (double)(pr * w); wg += (double)(pg * w); wb += (double)(pb * w); wsum += (double)w;
                }
            }
            ReleaseDC(NULL, sdc);
            if (wsum > 1e-5) {
                float tr_ = (float)(wr / wsum), tg_ = (float)(wg / wsum), tb_ = (float)(wb / wsum);
                float h, s, v, alpha;
                rgb_to_hsv_f(tr_, tg_, tb_, &h, &s, &v);
                if (s < 0.35f) v *= (0.40f + (s / 0.35f) * 0.60f);
                s = clamp_f(s * 1.35f, 0.0f, 1.0f); v = clamp_f(v * 1.15f, 0.0f, 1.0f);
                hsv_to_rgb_f(h, s, v, &tr_, &tg_, &tb_);
                alpha = 0.45f - ((float)g_app.ambient_smooth / 100.0f) * 0.37f;
                g_app.ambient.r += (tr_ * 255.0f - g_app.ambient.r) * alpha;
                g_app.ambient.g += (tg_ * 255.0f - g_app.ambient.g) * alpha;
                g_app.ambient.b += (tb_ * 255.0f - g_app.ambient.b) * alpha;
            }
        }
    }
    *or_ = (unsigned char)clamp_int((int)lroundf(g_app.ambient.r), 0, 255);
    *og_ = (unsigned char)clamp_int((int)lroundf(g_app.ambient.g), 0, 255);
    *ob_ = (unsigned char)clamp_int((int)lroundf(g_app.ambient.b), 0, 255);
}

/* ---------- Rate-Limit-Free Auto-Updater (WinHTTP) ---------- */

static int parse_semver(const char *s, int *mj, int *mn, int *pt) {
    int a = 0, b = 0, c = 0;
    if (!s) return 0;
    if (*s == 'v' || *s == 'V') s++;
    if (sscanf(s, "%d.%d.%d", &a, &b, &c) >= 2) { *mj = a; *mn = b; *pt = c; return 1; }
    return 0;
}

static int json_extract_str(const char *json, const char *key, char *out, size_t cap) {
    char pat[64]; const char *p; size_t j = 0;
    if (!json || !key || !out || cap == 0) return 0;
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    p = strstr(json, pat); if (!p) return 0;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return 0;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '"') return 0;
    p++;
    while (*p && *p != '"' && j + 1 < cap) {
        if (*p == '\\' && p[1]) {
            p++;
            if (*p == 'n') out[j++] = '\n';
            else if (*p == 'r') { /* skip */ }
            else if (*p == 't') out[j++] = ' ';
            else if (*p == '"' || *p == '\\' || *p == '/') out[j++] = *p;
            else if (*p == 'u' && p[1] && p[2] && p[3] && p[4]) { p += 4; out[j++] = ' '; }
            else out[j++] = *p;
            p++;
        } else out[j++] = *p++;
    }
    out[j] = '\0';
    return 1;
}

static int is_redundant_heading(const char *line) {
    char low[64]; size_t i = 0;
    while (*line == '#' || *line == ' ' || *line == '\t') line++;
    while (*line && i < 63) { char c = *line++; if (c >= 'A' && c <= 'Z') c = (char)(c + 32); low[i++] = c; }
    low[i] = '\0';
    return (strncmp(low, "what's new", 10) == 0 || strncmp(low, "what is new", 11) == 0 ||
            strncmp(low, "pembaruan terbaru", 17) == 0 || strncmp(low, "changes", 7) == 0 ||
            strncmp(low, "release", 7) == 0 || strncmp(low, "aspire 7", 8) == 0);
}

static void sanitize_release_notes(const char *src, char *dst, size_t cap) {
    const char *p = src; size_t j = 0; int prev_blank = 1;
    if (!src || !dst || cap == 0) return;
    while (*p && j + 4 < cap) {
        char line[512]; size_t len = 0; const char *ls; int is_bullet = 0;
        while (*p && *p != '\n' && len + 1 < sizeof(line)) { if (*p != '\r') line[len++] = *p; p++; }
        line[len] = '\0'; if (*p == '\n') p++;
        ls = line; while (*ls == ' ' || *ls == '\t') ls++;
        if (*ls == '\0') { if (!prev_blank && j + 2 < cap) { dst[j++] = '\n'; prev_blank = 1; } continue; }
        if (strncmp(ls, "---", 3) == 0 && (ls[3] == '\0' || ls[3] == '-')) continue;
        if (*ls == '#') {
            if (j < 2 && is_redundant_heading(ls)) continue;
            while (*ls == '#' || *ls == ' ' || *ls == '\t') ls++;
        } else if ((ls[0] == '-' || ls[0] == '*') && ls[1] == ' ') { is_bullet = 1; ls += 2; }
        if (is_bullet && j + 5 < cap) { dst[j++] = '\xE2'; dst[j++] = '\x80'; dst[j++] = '\xA2'; dst[j++] = ' '; }
        while (*ls && j + 2 < cap) { if (*ls == '*' || *ls == '`') { ls++; continue; } dst[j++] = *ls++; }
        while (j > 0 && (dst[j - 1] == ' ' || dst[j - 1] == '\t')) j--;
        if (j + 1 < cap) dst[j++] = '\n';
        prev_blank = 0;
    }
    while (j > 0 && (dst[j - 1] == '\n' || dst[j - 1] == ' ' || dst[j - 1] == '\t')) j--;
    dst[j] = '\0';
}

static HINTERNET open_winhttp_session(DWORD timeout_ms) {
    HINTERNET ses = WinHttpOpen(UPD_UA, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) ses = WinHttpOpen(UPD_UA, WINHTTP_ACCESS_TYPE_NO_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return NULL;
    {
        DWORD protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
        protos |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
        WinHttpSetOption(ses, WINHTTP_OPTION_SECURE_PROTOCOLS, &protos, sizeof(protos));
    }
    WinHttpSetTimeouts(ses, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    return ses;
}

static char *winhttp_get_body(HINTERNET ses, const WCHAR *host, const WCHAR *path,
                              const WCHAR *hdr, size_t max_bytes, DWORD *out_sc) {
    HINTERNET con = NULL, req = NULL;
    char *body = NULL; size_t len = 0; DWORD sc = 0, sc_sz = sizeof(sc);
    if (out_sc) *out_sc = 0;
    con = WinHttpConnect(ses, host, INTERNET_DEFAULT_HTTPS_PORT, 0); if (!con) goto done;
    req = WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) goto done;
    if (!WinHttpSendRequest(req, hdr ? hdr : WINHTTP_NO_ADDITIONAL_HEADERS,
                            hdr ? (DWORD)-1 : 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) goto done;
    if (!WinHttpReceiveResponse(req, NULL)) goto done;
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &sc, &sc_sz, NULL)) goto done;
    if (out_sc) *out_sc = sc;
    if (sc != 200) goto done;
    body = (char *)malloc(max_bytes); if (!body) goto done;
    for (;;) {
        DWORD av = 0, gt = 0;
        if (!WinHttpQueryDataAvailable(req, &av) || av == 0) break;
        if (len + av + 1 > max_bytes) { av = (DWORD)(max_bytes - len - 1); if (av == 0) break; }
        if (!WinHttpReadData(req, body + len, av, &gt) || gt == 0) break;
        len += gt;
    }
    body[len] = '\0';
done:
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    return body;
}

static int extract_changelog_for_tag(const char *md, const char *tag, char *out, size_t cap) {
    char needle[80]; const char *p, *end; size_t n;
    if (!md || !tag || !out || cap == 0) return 0;
    snprintf(needle, sizeof(needle), "## %s", tag);
    p = strstr(md, needle);
    if (!p && (*tag == 'v' || *tag == 'V')) { snprintf(needle, sizeof(needle), "## %s", tag + 1); p = strstr(md, needle); }
    if (!p) return 0;
    p = strchr(p, '\n'); if (!p) return 0; p++;
    end = strstr(p, "\n## ");
    n = end ? (size_t)(end - p) : strlen(p);
    if (n >= cap) n = cap - 1;
    memcpy(out, p, n); out[n] = '\0';
    return (n > 0);
}

static DWORD WINAPI update_check_thread(LPVOID param) {
    HINTERNET ses = NULL, con = NULL, req = NULL;
    DWORD sc = 0, sc_sz = sizeof(sc), opt, loc_sz;
    WCHAR loc[512] = {0}; char tag[64] = {0};
    int ok = 0, rate_limited = 0;
    g_app.upd.manual_check = (int)(INT_PTR)param;
    ses = open_winhttp_session(8000); if (!ses) goto done;

    con = WinHttpConnect(ses, UPD_HOST, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (con) {
        req = WinHttpOpenRequest(con, L"HEAD", UPD_LATEST_PATH, NULL,
                                 WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (req) {
            opt = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &opt, sizeof(opt));
            loc_sz = sizeof(loc);
            if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(req, NULL) &&
                WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &sc, &sc_sz, NULL)) {
                if ((sc == 301 || sc == 302 || sc == 303 || sc == 307 || sc == 308) &&
                    WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc, &loc_sz, WINHTTP_NO_HEADER_INDEX)) {
                    const WCHAR *tp = wcsstr(loc, L"/tag/");
                    if (tp) {
                        tp += 5;
                        WideCharToMultiByte(CP_UTF8, 0, tp, -1, tag, (int)sizeof(tag) - 1, NULL, NULL);
                        tag[strcspn(tag, "/?# \r\n")] = '\0';
                        ok = (tag[0] != '\0');
                    }
                } else if (sc == 403 || sc == 429) rate_limited = 1;
            }
            WinHttpCloseHandle(req); req = NULL;
        }
        WinHttpCloseHandle(con); con = NULL;
    }

    if (!ok) {
        DWORD api_sc = 0;
        char *body = winhttp_get_body(ses, UPD_API_HOST, UPD_API_PATH, L"Accept: application/vnd.github+json\r\n", 131072, &api_sc);
        if (api_sc == 403 || api_sc == 429) rate_limited = 1;
        if (body) { ok = json_extract_str(body, "tag_name", tag, sizeof(tag)); free(body); }
    }

    if (ok) {
        int mj = 0, mn = 0, pt = 0;
        if (parse_semver(tag, &mj, &mn, &pt)) {
            int newer = (mj > APP_VER_MAJOR) || (mj == APP_VER_MAJOR && mn > APP_VER_MINOR) ||
                        (mj == APP_VER_MAJOR && mn == APP_VER_MINOR && pt > APP_VER_PATCH);
            if (newer) {
                char url[512] = {0}, raw_notes[1024] = {0}, clean_notes[1024] = {0};
                char *md = NULL, *api = NULL; DWORD dsc = 0;
                snprintf(url, sizeof(url), "%s%s/rgb_key.exe", UPD_ALLOWED_PREFIX, tag);
                md = winhttp_get_body(ses, UPD_RAW_HOST, UPD_CHANGELOG_PATH, NULL, 65536, &dsc);
                if (md) { extract_changelog_for_tag(md, tag, raw_notes, sizeof(raw_notes)); free(md); }
                if (raw_notes[0] == '\0') {
                    api = winhttp_get_body(ses, UPD_API_HOST, UPD_API_PATH, L"Accept: application/vnd.github+json\r\n", 131072, &dsc);
                    if (api) { json_extract_str(api, "body", raw_notes, sizeof(raw_notes)); free(api); }
                }
                sanitize_release_notes(raw_notes, clean_notes, sizeof(clean_notes));
                g_app.upd.maj = mj; g_app.upd.min = mn; g_app.upd.pat = pt;
                swprintf(g_app.upd.version, 32, L"v%d.%d.%d", mj, mn, pt);
                MultiByteToWideChar(CP_UTF8, 0, clean_notes, -1, g_app.upd.notes, 511);
                g_app.upd.notes[511] = L'\0';
                snprintf(g_app.upd.dl_url, sizeof(g_app.upd.dl_url), "%s", url);
                g_app.upd.status = UPD_AVAILABLE;
                swprintf(g_app.upd.status_msg, 64, L"%ls", g_app.upd.version);
            } else {
                g_app.upd.status = UPD_UPTODATE;
                wcsncpy(g_app.upd.status_msg, tr(STR_UP_TO_DATE), 63);
            }
        } else ok = 0;
    }
done:
    if (!ok) { g_app.upd.status = UPD_ERROR; wcsncpy(g_app.upd.status_msg, tr(rate_limited ? STR_RATE_LIMITED : STR_OFFLINE), 63); }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
    InterlockedExchange(&g_app.upd.busy, 0);
    if (g_app.hwnd) PostMessageW(g_app.hwnd, WM_UPDATE_RESULT, 0, 0);
    return 0;
}

static void start_update_check(int manual) {
    if (InterlockedCompareExchange(&g_app.upd.busy, 1, 0) != 0) return;
    g_app.upd.status = UPD_CHECKING;
    wcsncpy(g_app.upd.status_msg, tr(STR_CHECKING), 63);
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
    HANDLE th = CreateThread(NULL, 0, update_check_thread, (LPVOID)(INT_PTR)manual, 0, NULL);
    if (th) CloseHandle(th); else InterlockedExchange(&g_app.upd.busy, 0);
}

static DWORD WINAPI update_download_thread(LPVOID param) {
    WCHAR url_w[512], host[128], path[384], tmp_path[MAX_PATH + 8];
    URL_COMPONENTS uc; HINTERNET ses = NULL, con = NULL, req = NULL;
    HANDLE hf = INVALID_HANDLE_VALUE; DWORD sc = 0, sc_sz = sizeof(sc), total = 0;
    unsigned char buf[8192]; int ok = 0; (void)param;
    g_app.upd.dl_ok = 0;
    if (strncmp(g_app.upd.dl_url, UPD_ALLOWED_PREFIX, strlen(UPD_ALLOWED_PREFIX)) != 0) goto done;
    MultiByteToWideChar(CP_UTF8, 0, g_app.upd.dl_url, -1, url_w, 511); url_w[511] = L'\0';
    ZeroMemory(&uc, sizeof(uc)); uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host; uc.dwHostNameLength = 128;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 384;
    if (!WinHttpCrackUrl(url_w, 0, 0, &uc)) goto done;
    ses = open_winhttp_session(15000); if (!ses) goto done;
    con = WinHttpConnect(ses, host, uc.nPort, 0); if (!con) goto done;
    req = WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!req) goto done;
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) goto done;
    if (!WinHttpReceiveResponse(req, NULL)) goto done;
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &sc, &sc_sz, NULL) || sc != 200) goto done;
    swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path);
    hf = CreateFileW(tmp_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) goto done;
    for (;;) {
        DWORD got = 0, wr = 0;
        if (!WinHttpReadData(req, buf, sizeof(buf), &got)) goto done;
        if (got == 0) break;
        if (total == 0 && (got < 2 || buf[0] != 'M' || buf[1] != 'Z')) goto done;
        if (!WriteFile(hf, buf, got, &wr, NULL) || wr != got) goto done;
        total += got; if (total > 8 * 1024 * 1024) goto done;
    }
    if (total > 20480) ok = 1;
done:
    if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
    if (!ok) { swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path); DeleteFileW(tmp_path); }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
    g_app.upd.dl_ok = ok;
    InterlockedExchange(&g_app.upd.busy, 0);
    if (g_app.hwnd) PostMessageW(g_app.hwnd, WM_UPDATE_READY, (WPARAM)ok, 0);
    return 0;
}

static void start_update_download(void) {
    if (InterlockedCompareExchange(&g_app.upd.busy, 1, 0) != 0) return;
    g_app.upd.status = UPD_DOWNLOAD;
    wcsncpy(g_app.upd.status_msg, tr(STR_DL_START), 63);
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
    HANDLE th = CreateThread(NULL, 0, update_download_thread, NULL, 0, NULL);
    if (th) CloseHandle(th); else InterlockedExchange(&g_app.upd.busy, 0);
}

/* ---------- Raw Input / Hotkeys / Startup / INI ---------- */

static int mode_uses_idle(int mode) {
    return (mode == MODE_STATIC || mode == MODE_BREATHE || mode == MODE_RAINBOW);
}

static void sync_raw_input_registration(void) {
    int want = (g_app.hwnd != NULL && g_app.idle_mode != IDLE_DISABLED && mode_uses_idle(g_app.mode));
    RAWINPUTDEVICE rid;
    if (want == g_app.raw_input_on) return;
    rid.usUsagePage = 0x01; rid.usUsage = 0x06;
    rid.dwFlags = want ? RIDEV_INPUTSINK : RIDEV_REMOVE;
    rid.hwndTarget = want ? g_app.hwnd : NULL;
    if (RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
        g_app.raw_input_on = want;
        if (want) g_app.last_kb_tick = GetTickCount64();
    }
}

static int idle_stop_index(int sec) {
    int i, best = 0, best_diff = abs(kIdleStops[0] - sec);
    for (i = 1; i < IDLE_STOP_COUNT; i++) {
        int d = abs(kIdleStops[i] - sec);
        if (d < best_diff) { best_diff = d; best = i; }
    }
    return best;
}

static void format_idle_sec(int sec, WCHAR *buf, size_t n) {
    if (sec >= 60 && (sec % 60) == 0) swprintf(buf, n, L"%d min", sec / 60);
    else swprintf(buf, n, L"%d s", sec);
}

static int startup_read_reg(void) {
    HKEY hk = NULL; DWORD type = 0, sz = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY_PATH, 0, KEY_QUERY_VALUE, &hk) != ERROR_SUCCESS) return 0;
    LONG rc = RegQueryValueExW(hk, RUN_VAL_NAME, NULL, &type, NULL, &sz);
    RegCloseKey(hk);
    return (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && sz > sizeof(WCHAR));
}

static int startup_set_reg(int enable) {
    HKEY hk = NULL;
    LONG rc = RegCreateKeyExW(HKEY_CURRENT_USER, RUN_KEY_PATH, 0, NULL, 0, KEY_SET_VALUE, NULL, &hk, NULL);
    if (rc != ERROR_SUCCESS) return 0;
    if (enable) {
        WCHAR cmd[MAX_PATH + 16];
        swprintf(cmd, MAX_PATH + 16, L"\"%ls\" --tray", g_app.exe_path);
        rc = RegSetValueExW(hk, RUN_VAL_NAME, 0, REG_SZ, (const BYTE *)cmd, (DWORD)((wcslen(cmd) + 1) * sizeof(WCHAR)));
    } else {
        rc = RegDeleteValueW(hk, RUN_VAL_NAME);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hk);
    return (rc == ERROR_SUCCESS);
}

static void apply_hotkeys(int enable) {
    int i, any_ok = 0;
    g_app.hotkey_enabled = enable ? 1 : 0;
    for (i = 0; i < HK_COUNT; i++) {
        if (g_app.hwnd) UnregisterHotKey(g_app.hwnd, HK_BASE_ID + i);
        g_app.hk_ok[i] = 0;
    }
    g_app.hotkey_active = 0;
    if (g_app.hotkey_enabled && g_app.recording_hk < 0 && g_app.hwnd) {
        for (i = 0; i < HK_COUNT; i++) {
            if (g_app.hk[i].vk != 0 &&
                RegisterHotKey(g_app.hwnd, HK_BASE_ID + i, g_app.hk[i].mod, g_app.hk[i].vk)) {
                g_app.hk_ok[i] = 1; any_ok = 1;
            }
        }
        g_app.hotkey_active = any_ok;
    }
}

static void format_hotkey(const HotkeyBind *b, WCHAR *out, size_t cap) {
    WCHAR kname[48]; UINT sc;
    out[0] = L'\0';
    if (!b || b->vk == 0) { wcsncpy(out, L"-", cap - 1); out[cap - 1] = L'\0'; return; }
    if (b->mod & MOD_CONTROL) wcsncat(out, L"Ctrl+", cap - wcslen(out) - 1);
    if (b->mod & MOD_ALT)     wcsncat(out, L"Alt+", cap - wcslen(out) - 1);
    if (b->mod & MOD_SHIFT)   wcsncat(out, L"Shift+", cap - wcslen(out) - 1);
    switch (b->vk) {
    case VK_UP: wcsncpy(kname, L"Up", 47); break;
    case VK_DOWN: wcsncpy(kname, L"Down", 47); break;
    case VK_LEFT: wcsncpy(kname, L"Left", 47); break;
    case VK_RIGHT: wcsncpy(kname, L"Right", 47); break;
    case VK_SPACE: wcsncpy(kname, L"Space", 47); break;
    case VK_RETURN: wcsncpy(kname, L"Enter", 47); break;
    default:
        sc = MapVirtualKeyW(b->vk, MAPVK_VK_TO_VSC) << 16;
        if (b->vk >= VK_PRIOR && b->vk <= VK_DELETE) sc |= (1u << 24);
        if (GetKeyNameTextW((LONG)sc, kname, 48) <= 0) swprintf(kname, 48, L"0x%02X", b->vk);
        break;
    }
    wcsncat(out, kname, cap - wcslen(out) - 1);
}

static void init_paths(void) {
    WCHAR *slash;
    GetModuleFileNameW(NULL, g_app.exe_path, MAX_PATH);
    wcsncpy(g_app.ini_path, g_app.exe_path, MAX_PATH - 1);
    slash = wcsrchr(g_app.ini_path, L'\\');
    if (slash) slash[1] = L'\0';
    wcsncat(g_app.ini_path, L"rgb_key.ini", MAX_PATH - wcslen(g_app.ini_path) - 1);
}

static int parse_hex_color(const WCHAR *s, COLORREF *out) {
    unsigned int val = 0;
    if (!s || !out) return 0;
    if (*s == L'#') s++;
    if (wcslen(s) != 6 || swscanf(s, L"%6x", &val) != 1) return 0;
    *out = RGB((val >> 16) & 0xFF, (val >> 8) & 0xFF, val & 0xFF);
    return 1;
}

static void load_settings(void) {
    int i; WCHAR key[24], buf[24];
    for (i = 0; i < SLOT_COUNT; i++) {
        g_app.slots[i] = kDefaultSlots[i];
        swprintf(key, 24, L"slot%d", i);
        if (GetPrivateProfileStringW(L"rgb_key", key, L"", buf, 24, g_app.ini_path) == 6) {
            COLORREF c; if (parse_hex_color(buf, &c)) g_app.slots[i] = c;
        }
    }
    g_app.mode             = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"mode", MODE_BREATHE, g_app.ini_path), 0, 5);
    g_app.active_slot      = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"active_slot", 5, g_app.ini_path), 0, SLOT_COUNT - 1);
    g_app.base_r           = (unsigned char)clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"r", GetRValue(g_app.slots[g_app.active_slot]), g_app.ini_path), 0, 255);
    g_app.base_g           = (unsigned char)clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"g", GetGValue(g_app.slots[g_app.active_slot]), g_app.ini_path), 0, 255);
    g_app.base_b           = (unsigned char)clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"b", GetBValue(g_app.slots[g_app.active_slot]), g_app.ini_path), 0, 255);
    g_app.breathe_ds       = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"breathe_ds", 70, g_app.ini_path), 40, 150);
    g_app.rainbow_s        = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"rainbow_s", 30, g_app.ini_path), 15, 60);
    g_app.rainbow_bright   = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"rainbow_bright", 100, g_app.ini_path), 10, 100);
    g_app.music_sens       = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"music_sens", 60, g_app.ini_path), 10, 100);
    g_app.music_color_mode = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"music_color_mode", MUSIC_COL_STATIC, g_app.ini_path), 0, 1);
    g_app.ambient_smooth   = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"ambient_smooth", 60, g_app.ini_path), 10, 100);
    g_app.ambient_bright   = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"ambient_bright", 100, g_app.ini_path), 10, 100);
    g_app.static_bright    = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"static_bright", 100, g_app.ini_path), 10, 100);
    g_app.master_bright    = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"master_bright", 100, g_app.ini_path), 10, 100);
    g_app.lang             = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"lang", LANG_EN, g_app.ini_path), 0, 1);
    g_app.theme_mode       = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"theme_mode", THEME_SYSTEM, g_app.ini_path), 0, 2);
    g_app.idle_mode        = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"idle_mode", IDLE_OFF, g_app.ini_path), 0, 2);
    g_app.idle_sec         = kIdleStops[idle_stop_index(clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"idle_sec", 30, g_app.ini_path), 1, 300))];
    g_app.thermal_mode     = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"thermal_mode", THERMAL_BALANCED, g_app.ini_path), 0, 2);
    g_app.hotkey_enabled   = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"hotkey_enabled", 1, g_app.ini_path), 0, 1);
    g_app.auto_update      = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"auto_update", 1, g_app.ini_path), 0, 1);
    g_app.show_osd         = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"show_osd", 1, g_app.ini_path), 0, 1);
    g_app.startup_enabled  = startup_read_reg();
    g_app.last_active_mode = (g_app.mode != MODE_OFF) ? g_app.mode : MODE_BREATHE;
    g_app.recording_hk     = -1;
    for (i = 0; i < HK_COUNT; i++) {
        WCHAR km[24], kv[24];
        swprintf(km, 24, L"hk%d_mod", i); swprintf(kv, 24, L"hk%d_vk", i);
        g_app.hk[i].mod = (UINT)GetPrivateProfileIntW(L"rgb_key", km, (int)kDefaultHotkeys[i].mod, g_app.ini_path);
        g_app.hk[i].vk  = (UINT)GetPrivateProfileIntW(L"rgb_key", kv, (int)kDefaultHotkeys[i].vk, g_app.ini_path);
    }
    g_app.settings_dirty = 0;
    sync_picker_from_base();
}

static void write_ini_int(const WCHAR *key, int val) {
    WCHAR buf[32]; swprintf(buf, 32, L"%d", val);
    WritePrivateProfileStringW(L"rgb_key", key, buf, g_app.ini_path);
}

static void save_settings(void) {
    int i; WCHAR key[24], buf[24];
    if (!g_app.settings_dirty) return;
    write_ini_int(L"mode", g_app.mode);
    write_ini_int(L"active_slot", g_app.active_slot);
    write_ini_int(L"r", g_app.base_r); write_ini_int(L"g", g_app.base_g); write_ini_int(L"b", g_app.base_b);
    write_ini_int(L"breathe_ds", g_app.breathe_ds);
    write_ini_int(L"rainbow_s", g_app.rainbow_s);
    write_ini_int(L"rainbow_bright", g_app.rainbow_bright);
    write_ini_int(L"music_sens", g_app.music_sens);
    write_ini_int(L"music_color_mode", g_app.music_color_mode);
    write_ini_int(L"ambient_smooth", g_app.ambient_smooth);
    write_ini_int(L"ambient_bright", g_app.ambient_bright);
    write_ini_int(L"static_bright", g_app.static_bright);
    write_ini_int(L"master_bright", g_app.master_bright);
    write_ini_int(L"lang", g_app.lang);
    write_ini_int(L"theme_mode", g_app.theme_mode);
    write_ini_int(L"idle_mode", g_app.idle_mode);
    write_ini_int(L"idle_sec", g_app.idle_sec);
    write_ini_int(L"thermal_mode", g_app.thermal_mode);
    write_ini_int(L"hotkey_enabled", g_app.hotkey_enabled);
    write_ini_int(L"auto_update", g_app.auto_update);
    write_ini_int(L"show_osd", g_app.show_osd);
    for (i = 0; i < SLOT_COUNT; i++) {
        swprintf(key, 24, L"slot%d", i);
        swprintf(buf, 24, L"%02X%02X%02X", GetRValue(g_app.slots[i]), GetGValue(g_app.slots[i]), GetBValue(g_app.slots[i]));
        WritePrivateProfileStringW(L"rgb_key", key, buf, g_app.ini_path);
    }
    for (i = 0; i < HK_COUNT; i++) {
        WCHAR km[24], kv[24];
        swprintf(km, 24, L"hk%d_mod", i); swprintf(kv, 24, L"hk%d_vk", i);
        write_ini_int(km, (int)g_app.hk[i].mod);
        write_ini_int(kv, (int)g_app.hk[i].vk);
    }
    g_app.settings_dirty = 0;
}

static void reset_default_hotkeys(void) {
    int i;
    for (i = 0; i < HK_COUNT; i++) g_app.hk[i] = kDefaultHotkeys[i];
    g_app.recording_hk = -1;
    g_app.settings_dirty = 1;
    apply_hotkeys(g_app.hotkey_enabled);
    save_settings();
}

/* ---------- Icons, Fonts & Tray ---------- */

static const WCHAR *mode_name(int mode) {
    switch (mode) {
    case MODE_STATIC:  return tr(STR_MODE_STATIC);
    case MODE_BREATHE: return tr(STR_MODE_BREATHE);
    case MODE_RAINBOW: return tr(STR_MODE_RAINBOW);
    case MODE_MUSIC:   return tr(STR_MODE_MUSIC);
    case MODE_AMBIENT: return tr(STR_MODE_AMBIENT);
    default:           return tr(STR_MODE_OFF);
    }
}

static void load_embedded_fonts(void) {
    static const int kIds[2] = { IDR_FONT_REGULAR, IDR_FONT_SEMIBOLD };
    int i, loaded = 0;
    for (i = 0; i < 2; i++) {
        HRSRC hr = FindResourceW(g_app.hinst, MAKEINTRESOURCEW(kIds[i]), RT_RCDATA);
        if (hr) {
            HGLOBAL hg = LoadResource(g_app.hinst, hr);
            DWORD sz = SizeofResource(g_app.hinst, hr);
            void *ptr = hg ? LockResource(hg) : NULL;
            if (ptr && sz > 0) {
                DWORD count = 0;
                HANDLE hf = AddFontMemResourceEx(ptr, sz, NULL, &count);
                if (hf) { g_app.font_res[i] = hf; loaded++; }
            }
        }
    }
    g_app.has_poppins = (loaded > 0);
}

static void unload_embedded_fonts(void) {
    int i;
    for (i = 0; i < 2; i++) {
        if (g_app.font_res[i]) { RemoveFontMemResourceEx(g_app.font_res[i]); g_app.font_res[i] = NULL; }
    }
    g_app.has_poppins = 0;
}

static void create_fonts(void) {
    const WCHAR *face = g_app.has_poppins ? L"Poppins" : L"Segoe UI";
    g_app.font_title     = CreateFontW(-S(16), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_label     = CreateFontW(-S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_text      = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL,   0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_small     = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL,   0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_osd_title = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_osd_small = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL,   0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}

static void free_fonts(void) {
    if (g_app.font_title)     { DeleteObject(g_app.font_title);     g_app.font_title = NULL; }
    if (g_app.font_label)     { DeleteObject(g_app.font_label);     g_app.font_label = NULL; }
    if (g_app.font_text)      { DeleteObject(g_app.font_text);      g_app.font_text = NULL; }
    if (g_app.font_small)     { DeleteObject(g_app.font_small);     g_app.font_small = NULL; }
    if (g_app.font_osd_title) { DeleteObject(g_app.font_osd_title); g_app.font_osd_title = NULL; }
    if (g_app.font_osd_small) { DeleteObject(g_app.font_osd_small); g_app.font_osd_small = NULL; }
}

static void init_window_icons(void) {
    g_app.tray_icon    = (HICON)LoadImageW(g_app.hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    g_app.win_icon_big = (HICON)LoadImageW(g_app.hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    g_app.header_icon  = (HICON)LoadImageW(g_app.hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, S(24), S(24), 0);
    g_app.footer_icon  = (HICON)LoadImageW(g_app.hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, S(16), S(16), 0);
    if (g_app.tray_icon)    { g_app.uses_res_icon = 1; SendMessageW(g_app.hwnd, WM_SETICON, ICON_SMALL, (LPARAM)g_app.tray_icon); }
    if (g_app.win_icon_big) { SendMessageW(g_app.hwnd, WM_SETICON, ICON_BIG, (LPARAM)g_app.win_icon_big); }
}

static void update_tray_icon(void) {
    NOTIFYICONDATAW nid;
    if (!g_app.tray_icon) return;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid); nid.hWnd = g_app.hwnd; nid.uID = TRAY_UID;
    nid.uFlags = NIF_ICON | NIF_TIP; nid.hIcon = g_app.tray_icon;
    swprintf(nid.szTip, 128, L"Aspire 7 RGB - %ls", mode_name(g_app.mode));
    if (g_app.tray_added) Shell_NotifyIconW(NIM_MODIFY, &nid);
    else { nid.uFlags |= NIF_MESSAGE; nid.uCallbackMessage = WM_TRAYICON; if (Shell_NotifyIconW(NIM_ADD, &nid)) g_app.tray_added = 1; }
}

static void show_tray_balloon(const WCHAR *title, const WCHAR *msg) {
    NOTIFYICONDATAW nid;
    if (!g_app.tray_added) return;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid); nid.hWnd = g_app.hwnd; nid.uID = TRAY_UID;
    nid.uFlags = NIF_INFO; nid.dwInfoFlags = NIIF_INFO;
    wcsncpy(nid.szInfoTitle, title, 63); wcsncpy(nid.szInfo, msg, 255);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void remove_tray_icon(void) {
    if (g_app.tray_added) {
        NOTIFYICONDATAW nid; ZeroMemory(&nid, sizeof(nid));
        nid.cbSize = sizeof(nid); nid.hWnd = g_app.hwnd; nid.uID = TRAY_UID;
        Shell_NotifyIconW(NIM_DELETE, &nid); g_app.tray_added = 0;
    }
    if (g_app.tray_icon)    { DestroyIcon(g_app.tray_icon); g_app.tray_icon = NULL; }
    if (g_app.win_icon_big) { DestroyIcon(g_app.win_icon_big); g_app.win_icon_big = NULL; }
    if (g_app.header_icon)  { DestroyIcon(g_app.header_icon); g_app.header_icon = NULL; }
    if (g_app.footer_icon)  { DestroyIcon(g_app.footer_icon); g_app.footer_icon = NULL; }
}

/* ---------- Timer & Mode Engine (zero-flash wake + smoothstep) ---------- */

static void compute_layout(void);
static void on_frame_tick(void);

static void set_frame_timer(int interval_ms) {
    if (interval_ms <= 0) {
        if (g_app.timer_interval > 0) {
            KillTimer(g_app.hwnd, TIMER_FRAME_ID);
            if (g_app.timer_interval < 100) timeEndPeriod(1);
            g_app.timer_interval = 0;
        }
        return;
    }
    if (g_app.timer_interval == interval_ms) return;
    if (g_app.timer_interval > 0) {
        KillTimer(g_app.hwnd, TIMER_FRAME_ID);
        if (g_app.timer_interval < 100) timeEndPeriod(1);
    }
    if (interval_ms < 100) timeBeginPeriod(1);
    SetTimer(g_app.hwnd, TIMER_FRAME_ID, (UINT)interval_ms, NULL);
    g_app.timer_interval = interval_ms;
}

static void apply_mode_internal(int new_mode, int persist, int touch_ec_off) {
    int prev_mode = g_app.mode;
    g_app.mode = clamp_int(new_mode, MODE_OFF, MODE_STATIC);
    g_app.idle_state = IDLE_STATE_ACTIVE;
    g_app.idle_fade = 1.0f;
    QueryPerformanceCounter(&g_app.last_tick_qpc);
    g_app.last_kb_tick = GetTickCount64();

    if (g_app.mode != MODE_MUSIC)   audio_stop();
    if (g_app.mode != MODE_AMBIENT) ambient_stop();

    if (g_app.mode == MODE_OFF) {
        set_frame_timer(0);
        g_app.ec.has_fn_bright = 0;
        g_app.ec.high_power_since = 0;
        g_app.ec.soft_dim_mult = 1.0f;
        g_app.wake_fade = 0.0f;
        if (touch_ec_off) ec_led_off();
        else { g_app.ec.cur_r = g_app.ec.cur_g = g_app.ec.cur_b = 0; g_app.ec.has_prev = 0; }
        g_app.status_text = touch_ec_off
            ? (g_app.ec.fn_set ? tr(STR_ST_OFF) : tr(STR_ST_KB_UNAVAIL))
            : tr(STR_ST_FN_SYNC);
        sync_raw_input_registration();
        trim_memory();
    } else {
        /* Always dark-first gate-on and smoothstep fade-in from 0 when starting from Off. */
        if (prev_mode == MODE_OFF || !g_app.ec.has_prev) {
            ec_gate_on_dark();
            g_app.wake_fade = 0.0f;
        }
        QueryPerformanceCounter(&g_app.anim_start);
        if (g_app.mode == MODE_STATIC)      g_app.status_text = g_app.ec.fn_set ? tr(STR_ST_ACTIVE) : tr(STR_ST_KB_UNAVAIL);
        else if (g_app.mode == MODE_BREATHE) g_app.status_text = g_app.ec.fn_set ? tr(STR_ST_ACTIVE) : tr(STR_ST_KB_UNAVAIL);
        else if (g_app.mode == MODE_RAINBOW) g_app.status_text = g_app.ec.fn_set ? tr(STR_ST_ACTIVE) : tr(STR_ST_KB_UNAVAIL);
        else if (g_app.mode == MODE_AMBIENT) {
            ambient_start();
            g_app.ambient.r = (float)g_app.base_r; g_app.ambient.g = (float)g_app.base_g; g_app.ambient.b = (float)g_app.base_b;
            g_app.status_text = g_app.ec.fn_set ? tr(STR_ST_ACTIVE) : tr(STR_ST_KB_UNAVAIL);
        } else if (g_app.mode == MODE_MUSIC) {
            audio_start();
            g_app.status_text = g_app.ec.fn_set ? (g_app.audio.active ? tr(STR_ST_LISTENING) : tr(STR_ST_AUDIO_WAIT)) : tr(STR_ST_KB_UNAVAIL);
        }
        sync_raw_input_registration();
        set_frame_timer(FRAME_MS);
    }

    update_tray_icon();
    if (g_app.mode != MODE_OFF) g_app.last_active_mode = g_app.mode;
    if (persist && g_app.mode != prev_mode) { g_app.settings_dirty = 1; save_settings(); }
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) {
        resize_window_to_state();
        compute_layout();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

static void apply_mode(int new_mode, int persist) { apply_mode_internal(new_mode, persist, 1); }

static void cycle_mode_dir(int dir) {
    static const int kOrder[6] = { MODE_STATIC, MODE_BREATHE, MODE_RAINBOW, MODE_MUSIC, MODE_AMBIENT, MODE_OFF };
    int i, cur = 0;
    for (i = 0; i < 6; i++) if (kOrder[i] == g_app.mode) { cur = i; break; }
    apply_mode(kOrder[(cur + dir + 6) % 6], 1);
}

static void toggle_off_mode(void) {
    if (g_app.mode == MODE_OFF) apply_mode(g_app.last_active_mode != MODE_OFF ? g_app.last_active_mode : MODE_BREATHE, 1);
    else { g_app.last_active_mode = g_app.mode; apply_mode(MODE_OFF, 1); }
}

static void adjust_brightness(int dir) {
    int changed = 0;
    if (g_app.mode == MODE_STATIC)      { int v = step_brightness_pct(g_app.static_bright, dir);  if (v != g_app.static_bright)  { g_app.static_bright = v;  changed = 1; } }
    else if (g_app.mode == MODE_RAINBOW){ int v = step_brightness_pct(g_app.rainbow_bright, dir); if (v != g_app.rainbow_bright) { g_app.rainbow_bright = v; changed = 1; } }
    else if (g_app.mode == MODE_AMBIENT){ int v = step_brightness_pct(g_app.ambient_bright, dir); if (v != g_app.ambient_bright) { g_app.ambient_bright = v; changed = 1; } }
    else                                { int v = step_brightness_pct(g_app.master_bright, dir);  if (v != g_app.master_bright)  { g_app.master_bright = v;  changed = 1; } }
    if (changed) {
        g_app.settings_dirty = 1; save_settings();
        if (g_app.mode != MODE_OFF && g_app.idle_state != IDLE_STATE_OFF) on_frame_tick();
        if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

static void on_frame_tick(void) {
    unsigned char r = 0, g = 0, b = 0;
    const WCHAR *prev_status = g_app.status_text;
    LARGE_INTEGER now_qpc;
    float dt_s;
    double fade_mult;
    ULONGLONG now_ms;

    if (g_app.mode == MODE_OFF) return;

    QueryPerformanceCounter(&now_qpc);
    dt_s = (float)((double)(now_qpc.QuadPart - g_app.last_tick_qpc.QuadPart) / (double)g_app.qpc_freq.QuadPart);
    g_app.last_tick_qpc = now_qpc;
    if (dt_s < 0.0f || dt_s > 0.25f) dt_s = (float)FRAME_MS / 1000.0f;

    now_ms = GetTickCount64();
    if (g_app.ec.fn_read_cfg && g_app.ec.has_fn_bright && (now_ms - g_app.ec.last_fn_check) >= FN_SYNC_MS) {
        unsigned char br = 0; g_app.ec.last_fn_check = now_ms;
        if (g_app.ec.fn_read_cfg(2, 0x23, 1, &br) != 0 && br != g_app.ec.fn_bright_base) {
            apply_mode_internal(MODE_OFF, 1, 0); return;
        }
    }

    /* Smoothstep wake fade-in (0 -> 1 over 0.85s). */
    if (g_app.wake_fade < 1.0f) {
        g_app.wake_fade += dt_s / WAKE_FADE_S;
        if (g_app.wake_fade > 1.0f) g_app.wake_fade = 1.0f;
    }

    /* Keyboard-only idle fade (Static, Slow Breathe, Slow Rainbow only). */
    if (mode_uses_idle(g_app.mode) && g_app.idle_mode != IDLE_DISABLED) {
        ULONGLONG idle_ms = now_ms - g_app.last_kb_tick;
        ULONGLONG limit_ms = (ULONGLONG)g_app.idle_sec * 1000ULL;
        if (idle_ms >= limit_ms) {
            if (g_app.idle_mode == IDLE_OFF) {
                g_app.idle_fade -= dt_s / FADE_OUT_OFF_S;
                if (g_app.idle_fade <= 0.001f) {
                    g_app.idle_fade = 0.0f;
                    g_app.idle_state = IDLE_STATE_OFF;
                    ec_led_off();
                    set_frame_timer(0);
                    g_app.status_text = tr(STR_ST_IDLE);
                    trim_memory();
                    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
                    return;
                }
                g_app.status_text = tr(STR_ST_FADING);
            } else {
                g_app.idle_state = IDLE_STATE_DIMMED;
                g_app.idle_fade -= (1.0f - 0.15f) * (dt_s / FADE_OUT_DIM_S);
                if (g_app.idle_fade < 0.15f) g_app.idle_fade = 0.15f;
                g_app.status_text = tr(STR_ST_DIMMED);
            }
        } else {
            g_app.idle_state = IDLE_STATE_ACTIVE;
            if (g_app.idle_fade < 1.0f) {
                g_app.idle_fade += dt_s / WAKE_FADE_S;
                if (g_app.idle_fade > 1.0f) g_app.idle_fade = 1.0f;
            }
        }
    } else {
        g_app.idle_state = IDLE_STATE_ACTIVE;
        g_app.idle_fade = 1.0f;
    }

    fade_mult = (double)smoothstep01(g_app.wake_fade) * (double)g_app.idle_fade;

    if (g_app.mode == MODE_STATIC) {
        scale_rgb_calibrated(g_app.base_r, g_app.base_g, g_app.base_b, g_app.static_bright, fade_mult, &r, &g, &b);
        if (g_app.idle_state == IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && g_app.ec.fn_set) g_app.status_text = tr(STR_ST_ACTIVE);
    } else if (g_app.mode == MODE_BREATHE) {
        double elapsed_ms = (double)(now_qpc.QuadPart - g_app.anim_start.QuadPart) * 1000.0 / (double)g_app.qpc_freq.QuadPart;
        double dur_ms = (double)g_app.breathe_ds * 100.0;
        double phase = fmod(elapsed_ms, dur_ms) / dur_ms;
        double wave = 0.5 * (1.0 - cos(phase * 2.0 * M_PI));
        scale_rgb_calibrated(g_app.base_r, g_app.base_g, g_app.base_b, g_app.master_bright, pow(wave, 2.2) * fade_mult, &r, &g, &b);
        if (g_app.idle_state == IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && g_app.ec.fn_set) g_app.status_text = tr(STR_ST_ACTIVE);
    } else if (g_app.mode == MODE_RAINBOW) {
        double elapsed_ms = (double)(now_qpc.QuadPart - g_app.anim_start.QuadPart) * 1000.0 / (double)g_app.qpc_freq.QuadPart;
        double dur_ms = (double)g_app.rainbow_s * 1000.0;
        float rf, gf, bf;
        hsv_to_rgb_f((float)(fmod(elapsed_ms, dur_ms) / dur_ms * 360.0), 1.0f, 1.0f, &rf, &gf, &bf);
        scale_rgb_calibrated((unsigned char)lround(pow((double)rf, 2.2) * 255.0),
                             (unsigned char)lround(pow((double)gf, 2.2) * 255.0),
                             (unsigned char)lround(pow((double)bf, 2.2) * 255.0),
                             g_app.rainbow_bright, fade_mult, &r, &g, &b);
        if (g_app.idle_state == IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && g_app.ec.fn_set) g_app.status_text = tr(STR_ST_ACTIVE);
    } else if (g_app.mode == MODE_AMBIENT) {
        unsigned char ar, ag, ab;
        ambient_sample(&ar, &ag, &ab);
        scale_rgb_calibrated(ar, ag, ab, g_app.ambient_bright, fade_mult, &r, &g, &b);
        if (g_app.ec.fn_set) g_app.status_text = tr(STR_ST_ACTIVE);
    } else if (g_app.mode == MODE_MUSIC) {
        double level = (double)audio_poll_level(dt_s) * fade_mult;
        if (g_app.music_color_mode == MUSIC_COL_DYNAMIC) {
            float rf, gf, bf;
            hsv_to_rgb_f(g_app.audio.dyn_hue, 1.0f, 1.0f, &rf, &gf, &bf);
            scale_rgb_calibrated((unsigned char)lroundf(rf * 255.0f),
                                 (unsigned char)lroundf(gf * 255.0f),
                                 (unsigned char)lroundf(bf * 255.0f),
                                 g_app.master_bright, level, &r, &g, &b);
        } else {
            scale_rgb_calibrated(g_app.base_r, g_app.base_g, g_app.base_b, g_app.master_bright, level, &r, &g, &b);
        }
    }

    ec_send_rgb(r, g, b, 0);

    if (g_app.hwnd && IsWindowVisible(g_app.hwnd) && !g_app.upd.show_modal && g_app.tab == TAB_CONTROL) {
        int diff = abs((int)g_app.ec.cur_r - (int)g_app.last_preview_r)
                 + abs((int)g_app.ec.cur_g - (int)g_app.last_preview_g)
                 + abs((int)g_app.ec.cur_b - (int)g_app.last_preview_b);
        if (prev_status != g_app.status_text || ((g_app.preview_tick++ & 1) == 0 && diff >= 4)) {
            RECT pr = { S(16), S(56), S(WIN_W - 16), S(104) };
            g_app.last_preview_r = g_app.ec.cur_r;
            g_app.last_preview_g = g_app.ec.cur_g;
            g_app.last_preview_b = g_app.ec.cur_b;
            InvalidateRect(g_app.hwnd, &pr, FALSE);
        }
    }
}

/* ---------- Layout (Stitch 400px card system) ---------- */

static void compute_layout(void) {
    int pad = S(16), inner_w = S(WIN_W) - pad * 2, cpad = S(14);
    int cx = pad + cpad, cw = inner_w - cpad * 2, gap = S(8);
    int wh = S(cur_win_h()), i;

    ZeroMemory(g_app.rc_ctrl, sizeof(g_app.rc_ctrl));

    if (g_app.upd.show_modal) {
        int my = S(410), bw = (cw - S(16)) / 2;
        SetRect(&g_app.rc_ctrl[HIT_UPD_LATER], cx + S(4), my, cx + S(4) + bw, my + S(34));
        SetRect(&g_app.rc_ctrl[HIT_UPD_NOW],   cx + S(12) + bw, my, cx + cw - S(4), my + S(34));
        return;
    }

    /* Full-pill segmented tab switcher */
    {
        int tw = S(156), th = S(30), tx = S(WIN_W) - pad - tw, ty = S(12);
        SetRect(&g_app.rc_ctrl[HIT_TAB_CONTROL],  tx + S(2), ty + S(2), tx + tw / 2, ty + th - S(2));
        SetRect(&g_app.rc_ctrl[HIT_TAB_SETTINGS], tx + tw / 2, ty + S(2), tx + tw - S(2), ty + th - S(2));
    }

    if (g_app.tab == TAB_CONTROL) {
        int w3 = (cw - gap * 2) / 3, my1 = S(140), mh = S(32), my2 = my1 + mh + gap;
        int ex = g_app.picker_open ? S(PICKER_EXTRA_H) : 0;
        int sg = S(6), sw = (cw - sg * (SLOT_COUNT - 1)) / SLOT_COUNT, sy = S(276);

        SetRect(&g_app.rc_ctrl[HIT_MODE_STATIC],  cx, my1, cx + w3, my1 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_BREATHE], cx + w3 + gap, my1, cx + w3 * 2 + gap, my1 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_RAINBOW], cx + (w3 + gap) * 2, my1, cx + cw, my1 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_MUSIC],   cx, my2, cx + w3, my2 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_AMBIENT], cx + w3 + gap, my2, cx + w3 * 2 + gap, my2 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_OFF],     cx + (w3 + gap) * 2, my2, cx + cw, my2 + mh);

        SetRect(&g_app.rc_ctrl[HIT_CUSTOM], cx + cw - S(52), S(252), cx + cw, S(270));
        for (i = 0; i < SLOT_COUNT; i++) {
            int x = cx + i * (sw + sg);
            int r = (i == SLOT_COUNT - 1) ? (cx + cw) : (x + sw);
            SetRect(&g_app.rc_ctrl[HIT_SWATCH_0 + i], x, sy, r, sy + S(30));
        }
        if (g_app.picker_open) {
            SetRect(&g_app.rc_ctrl[HIT_RESET_SLOTS], cx + cw - S(56), S(313), cx + cw, S(330));
            SetRect(&g_app.rc_ctrl[HIT_PICKER_HUE],  cx, S(333), cx + cw, S(348));
            SetRect(&g_app.rc_ctrl[HIT_PICKER_SAT],  cx, S(368), cx + cw, S(383));
        }

        if (g_app.mode == MODE_MUSIC) {
            int pw = (S(144) - S(4)) / 2, px = cx + cw - S(144);
            SetRect(&g_app.rc_ctrl[HIT_MUSIC_COL_STATIC],  px, S(342) + ex, px + pw, S(366) + ex);
            SetRect(&g_app.rc_ctrl[HIT_MUSIC_COL_DYNAMIC], px + pw + S(4), S(342) + ex, cx + cw, S(366) + ex);
            SetRect(&g_app.rc_ctrl[HIT_SLIDER_1], cx, S(404) + ex, cx + cw, S(428) + ex);
        } else if (g_app.mode != MODE_OFF) {
            SetRect(&g_app.rc_ctrl[HIT_SLIDER_1], cx, S(360) + ex, cx + cw, S(384) + ex);
            if (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT) {
                SetRect(&g_app.rc_ctrl[HIT_SLIDER_2], cx, S(404) + ex, cx + cw, S(428) + ex);
            }
        }
    } else {
        /* Scrollable Settings coordinates mapped into client space */
        int oy = S(HEADER_H) - g_app.scroll_y;
        int w3 = (cw - gap * 2) / 3;
        int w2 = (cw - gap) / 2;
        int tw = S(210), tx = cx + cw - tw, tw3 = (tw - S(6)) / 3, tw2 = (tw - S(4)) / 2;
        int vp_top = S(HEADER_H), vp_bot = wh - S(FOOTER_H);

        /* Card 1: Theme & Language */
        SetRect(&g_app.rc_ctrl[HIT_THEME_SYS],   tx, oy + S(36), tx + tw3, oy + S(62));
        SetRect(&g_app.rc_ctrl[HIT_THEME_DARK],  tx + tw3 + S(3), oy + S(36), tx + tw3 * 2 + S(3), oy + S(62));
        SetRect(&g_app.rc_ctrl[HIT_THEME_LIGHT], tx + (tw3 + S(3)) * 2, oy + S(36), cx + cw, oy + S(62));
        SetRect(&g_app.rc_ctrl[HIT_LANG_EN],     tx, oy + S(70), tx + tw2, oy + S(96));
        SetRect(&g_app.rc_ctrl[HIT_LANG_ID],     tx + tw2 + S(4), oy + S(70), cx + cw, oy + S(96));

        /* Card 2: Idle & LED Thermal Care */
        SetRect(&g_app.rc_ctrl[HIT_IDLE_DIS],    cx, oy + S(156), cx + w3, oy + S(182));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_DIM],    cx + w3 + gap, oy + S(156), cx + w3 * 2 + gap, oy + S(182));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_OFF],    cx + (w3 + gap) * 2, oy + S(156), cx + cw, oy + S(182));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_MINUS],  cx + cw - S(104), oy + S(190), cx + cw - S(78), oy + S(212));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_PLUS],   cx + cw - S(26),  oy + S(190), cx + cw, oy + S(212));
        SetRect(&g_app.rc_ctrl[HIT_SLIDER_IDLE], cx, oy + S(216), cx + cw, oy + S(238));
        SetRect(&g_app.rc_ctrl[HIT_THERMAL_ECO],  cx, oy + S(278), cx + w3, oy + S(304));
        SetRect(&g_app.rc_ctrl[HIT_THERMAL_BAL],  cx + w3 + gap, oy + S(278), cx + w3 * 2 + gap, oy + S(304));
        SetRect(&g_app.rc_ctrl[HIT_THERMAL_FULL], cx + (w3 + gap) * 2, oy + S(278), cx + cw, oy + S(304));

        /* Card 3: Behavior toggles */
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_STARTUP], cx + cw - S(42), oy + S(374), cx + cw, oy + S(396));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_OSD],     cx + cw - S(42), oy + S(408), cx + cw, oy + S(430));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_AUTOUPD], cx + cw - S(42), oy + S(442), cx + cw, oy + S(464));
        SetRect(&g_app.rc_ctrl[HIT_CHECK_UPDATE],   cx + cw - S(132), oy + S(442), cx + cw - S(50), oy + S(464));

        /* Card 4: Keyboard shortcuts */
        {
            int px1 = cx + S(88), pw2 = (cw - S(88) - S(6)) / 2, px2 = px1 + pw2 + S(6);
            SetRect(&g_app.rc_ctrl[HIT_TOGGLE_HOTKEY], cx + cw - S(42), oy + S(498), cx + cw, oy + S(520));
            SetRect(&g_app.rc_ctrl[HIT_HK_RESET],      cx + cw - S(112), oy + S(499), cx + cw - S(50), oy + S(519));
            SetRect(&g_app.rc_ctrl[HIT_HK_0], px1, oy + S(526), px1 + pw2, oy + S(548));
            SetRect(&g_app.rc_ctrl[HIT_HK_1], px2, oy + S(526), cx + cw,   oy + S(548));
            SetRect(&g_app.rc_ctrl[HIT_HK_2], px1, oy + S(552), px1 + pw2, oy + S(574));
            SetRect(&g_app.rc_ctrl[HIT_HK_3], px2, oy + S(552), cx + cw,   oy + S(574));
            SetRect(&g_app.rc_ctrl[HIT_HK_4], px1, oy + S(578), px1 + pw2, oy + S(600));
            SetRect(&g_app.rc_ctrl[HIT_HK_5], px2, oy + S(578), cx + cw,   oy + S(600));
            SetRect(&g_app.rc_ctrl[HIT_HK_6], px1, oy + S(604), cx + cw,   oy + S(626));
        }

        /* Clip scrollable hit rects to viewport */
        for (i = HIT_THEME_SYS; i <= HIT_HK_6; i++) {
            if (g_app.rc_ctrl[i].bottom <= vp_top || g_app.rc_ctrl[i].top >= vp_bot) {
                SetRectEmpty(&g_app.rc_ctrl[i]);
            }
        }
        (void)w2;
    }

    SetRect(&g_app.rc_ctrl[HIT_EXIT], S(WIN_W) - pad - S(70), wh - S(38), S(WIN_W) - pad, wh - S(10));
}

static int hit_test(POINT pt) {
    int i;
    for (i = HIT_TAB_CONTROL; i < HIT_MAX; i++) {
        if (!IsRectEmpty(&g_app.rc_ctrl[i]) && PtInRect(&g_app.rc_ctrl[i], pt)) return i;
    }
    return HIT_NONE;
}

/* ---------- Drawing Primitives (/unslop Stitch craft) ---------- */

static void draw_round_box(HDC hdc, const RECT *rc, int rad, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ obr = SelectObject(hdc, br), open = SelectObject(hdc, pen);
    RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, rad, rad);
    SelectObject(hdc, obr); SelectObject(hdc, open);
    DeleteObject(br); DeleteObject(pen);
}

static void draw_round_box_w(HDC hdc, const RECT *rc, int rad, COLORREF fill, COLORREF border, int pw) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, pw, border);
    HGDIOBJ obr = SelectObject(hdc, br), open = SelectObject(hdc, pen);
    RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, rad, rad);
    SelectObject(hdc, obr); SelectObject(hdc, open);
    DeleteObject(br); DeleteObject(pen);
}

static void draw_circle(HDC hdc, int cx, int cy, int r, COLORREF fill, COLORREF border, int pw) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, pw, border);
    HGDIOBJ obr = SelectObject(hdc, br), open = SelectObject(hdc, pen);
    Ellipse(hdc, cx - r, cy - r, cx + r, cy + r);
    SelectObject(hdc, obr); SelectObject(hdc, open);
    DeleteObject(br); DeleteObject(pen);
}

static void draw_slider(HDC hdc, const RECT *rc, int val, int vmin, int vmax,
                        COLORREF accent, int hovered, int dragging, int enabled) {
    const ThemeColors *th = theme();
    int pad = S(7), left = rc->left + pad, right = rc->right - pad;
    int cy = (rc->top + rc->bottom) / 2, track_h = S(6);
    int kx = left + MulDiv(clamp_int(val, vmin, vmax) - vmin, right - left, vmax - vmin);
    int kr = (hovered || dragging) ? S(8) : S(7);
    RECT tr = { left, cy - track_h / 2, right, cy + (track_h - track_h / 2) };
    RECT tf = { left, tr.top, kx, tr.bottom };
    draw_round_box(hdc, &tr, track_h, th->track, th->track);
    if (tf.right > tf.left) {
        COLORREF fc = enabled ? accent : th->subtle;
        draw_round_box(hdc, &tf, track_h, fc, fc);
    }
    draw_circle(hdc, kx, cy, kr, RGB(255, 255, 255), enabled ? accent : th->border, S(2));
}

static void draw_toggle(HDC hdc, const RECT *rc, int on, COLORREF accent, int hovered) {
    const ThemeColors *th = theme();
    int h = rc->bottom - rc->top, r = (h - S(6)) / 2;
    int cy = (rc->top + rc->bottom) / 2;
    int kx = on ? (rc->right - S(3) - r) : (rc->left + S(3) + r);
    COLORREF fill = on ? accent : (hovered ? th->hover : th->track);
    COLORREF border = on ? accent : th->border;
    draw_round_box(hdc, rc, h, fill, border);
    draw_circle(hdc, kx, cy, r, RGB(255, 255, 255), fill, 1);
}

static void draw_spectrum_bar(HDC hdc, const RECT *rc, int is_sat) {
    const ThemeColors *th = theme();
    int w = rc->right - rc->left, x;
    if (w <= 0) return;
    for (x = 0; x < w; x++) {
        float t = (float)x / (float)(w > 1 ? w - 1 : 1), rf, gf, bf;
        RECT seg = { rc->left + x, rc->top, rc->left + x + 1, rc->bottom };
        HBRUSH br;
        if (is_sat) hsv_to_rgb_f(g_app.picker_hue, 0.30f + t * 0.70f, 1.0f, &rf, &gf, &bf);
        else        hsv_to_rgb_f(t * 360.0f, 1.0f, 1.0f, &rf, &gf, &bf);
        br = CreateSolidBrush(RGB((int)lroundf(rf * 255.0f), (int)lroundf(gf * 255.0f), (int)lroundf(bf * 255.0f)));
        FillRect(hdc, &seg, br); DeleteObject(br);
    }
    {
        HPEN pen = CreatePen(PS_SOLID, 1, th->border);
        HGDIOBJ obr = SelectObject(hdc, GetStockObject(NULL_BRUSH)), open = SelectObject(hdc, pen);
        Rectangle(hdc, rc->left, rc->top, rc->right, rc->bottom);
        SelectObject(hdc, obr); SelectObject(hdc, open); DeleteObject(pen);
    }
    {
        float pos = is_sat ? ((g_app.picker_sat - 0.30f) / 0.70f) : (g_app.picker_hue / 360.0f);
        int ix = rc->left + clamp_int((int)lroundf(pos * (float)(w - 1)), 0, w - 1);
        RECT ind = { ix - S(3), rc->top - S(2), ix + S(3), rc->bottom + S(2) };
        draw_round_box(hdc, &ind, S(3), RGB(255, 255, 255), th->text);
    }
}

static void draw_pill_btn(HDC hdc, const RECT *rc, const WCHAR *text, int active,
                          int hovered, COLORREF accent, int rad, HFONT font) {
    const ThemeColors *th = theme();
    COLORREF fill = active ? blend_col(th->card, accent, g_app.is_light ? 0.12f : 0.14f)
                           : (hovered ? th->hover : th->ctrl);
    COLORREF border = active ? accent : (hovered ? blend_col(th->border, th->text, 0.25f) : th->border);
    draw_round_box_w(hdc, rc, rad, fill, border, active ? 2 : 1);
    SelectObject(hdc, font);
    SetTextColor(hdc, active ? th->text : th->muted);
    DrawTextW(hdc, text, -1, (LPRECT)rc, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

static void paint_control_tab(HDC hdc, int pad, int inner_w, COLORREF accent) {
    const ThemeColors *th = theme();
    int cpad = S(14), cx = pad + cpad, cw = inner_w - cpad * 2;
    int card_r = S(12), btn_r = S(8), ex = g_app.picker_open ? S(PICKER_EXTRA_H) : 0, i;
    RECT card, rc, bar;
    WCHAR buf[64];
    int uses_base = (g_app.mode != MODE_RAINBOW && g_app.mode != MODE_AMBIENT &&
                     !(g_app.mode == MODE_MUSIC && g_app.music_color_mode == MUSIC_COL_DYNAMIC));

    static const int kModeIds[6] = {
        HIT_MODE_STATIC, HIT_MODE_BREATHE, HIT_MODE_RAINBOW,
        HIT_MODE_MUSIC, HIT_MODE_AMBIENT, HIT_MODE_OFF
    };
    static const int kModeVals[6] = {
        MODE_STATIC, MODE_BREATHE, MODE_RAINBOW,
        MODE_MUSIC, MODE_AMBIENT, MODE_OFF
    };
    const int kModeStr[6] = {
        STR_MODE_STATIC, STR_MODE_BREATHE, STR_MODE_RAINBOW,
        STR_MODE_MUSIC, STR_MODE_AMBIENT, STR_MODE_OFF
    };
    const WCHAR *hint = (g_app.mode == MODE_STATIC) ? tr(STR_HINT_STATIC)
                      : (g_app.mode == MODE_BREATHE) ? tr(STR_HINT_BREATHE)
                      : (g_app.mode == MODE_RAINBOW) ? tr(STR_HINT_RAINBOW)
                      : (g_app.mode == MODE_MUSIC) ? tr(STR_HINT_MUSIC)
                      : (g_app.mode == MODE_AMBIENT) ? tr(STR_HINT_AMBIENT) : tr(STR_HINT_OFF);

    /* Card 1: Live Status Bar */
    SetRect(&card, pad, S(58), pad + inner_w, S(100));
    draw_round_box(hdc, &card, card_r, th->card,
                   (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF) ? th->border : accent);
    {
        int is_dark_bar = (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF);
        COLORREF live_c = is_dark_bar ? th->track : RGB(g_app.ec.cur_r, g_app.ec.cur_g, g_app.ec.cur_b);
        SetRect(&bar, cx, S(73), cx + cw - S(94), S(85));
        draw_round_box(hdc, &bar, S(12), th->track, th->track);
        if (!is_dark_bar) {
            draw_round_box(hdc, &bar, S(12), live_c, live_c);
        }
        draw_circle(hdc, cx + cw - S(80), S(79), S(4), is_dark_bar ? th->subtle : accent,
                    is_dark_bar ? th->subtle : accent, 1);
    }
    SelectObject(hdc, g_app.font_small);
    SetTextColor(hdc, th->muted);
    SetRect(&rc, cx + cw - S(72), S(58), cx + cw, S(100));
    DrawTextW(hdc, g_app.status_text ? g_app.status_text : tr(STR_ST_OFF), -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    /* Card 2: Mode (2x3 grid) */
    SetRect(&card, pad, S(112), pad + inner_w, S(234));
    draw_round_box(hdc, &card, card_r, th->card, th->border);
    SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
    SetRect(&rc, cx, S(119), cx + cw, S(136));
    DrawTextW(hdc, tr(STR_MODE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    for (i = 0; i < 6; i++) {
        draw_pill_btn(hdc, &g_app.rc_ctrl[kModeIds[i]], tr(kModeStr[i]),
                      g_app.mode == kModeVals[i], g_app.hover_id == kModeIds[i],
                      accent, btn_r, g_app.font_small);
    }
    SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
    SetRect(&rc, cx, S(213), cx + cw, S(229));
    DrawTextW(hdc, hint, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    /* Card 3: Color */
    SetRect(&card, pad, S(246), pad + inner_w, S(318) + ex);
    draw_round_box(hdc, &card, card_r, th->card, th->border);
    SelectObject(hdc, g_app.font_label); SetTextColor(hdc, uses_base ? th->text : th->muted);
    SetRect(&rc, cx, S(252), cx + S(120), S(270));
    DrawTextW(hdc, tr(STR_COLOR), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
    SetRect(&rc, cx + S(120), S(252), cx + cw - S(60), S(270));
    if (uses_base) { swprintf(buf, 64, L"#%02X%02X%02X", g_app.base_r, g_app.base_g, g_app.base_b); DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER); }
    else DrawTextW(hdc, tr(STR_AUTO), -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_CUSTOM], tr(STR_EDIT), g_app.picker_open, g_app.hover_id == HIT_CUSTOM, accent, S(6), g_app.font_small);

    for (i = 0; i < SLOT_COUNT; i++) {
        int id = HIT_SWATCH_0 + i, sel = (uses_base && i == g_app.active_slot), hov = (g_app.hover_id == id);
        RECT sr = g_app.rc_ctrl[id];
        if (sel) {
            draw_round_box_w(hdc, &sr, btn_r, th->card, accent, 2);
            InflateRect(&sr, -S(3), -S(3));
            draw_round_box(hdc, &sr, S(5), g_app.slots[i], g_app.slots[i]);
        } else {
            draw_round_box(hdc, &sr, btn_r, g_app.slots[i], hov ? th->text : th->border);
        }
    }
    if (g_app.picker_open) {
        SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
        SetRect(&rc, cx, S(313), cx + S(120), S(330));
        swprintf(buf, 64, L"%ls  %d\u00B0", tr(STR_HUE), (int)lroundf(g_app.picker_hue));
        DrawTextW(hdc, buf, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_RESET_SLOTS], tr(STR_RESET), 0, g_app.hover_id == HIT_RESET_SLOTS, accent, S(6), g_app.font_small);
        draw_spectrum_bar(hdc, &g_app.rc_ctrl[HIT_PICKER_HUE], 0);
        SetTextColor(hdc, th->muted);
        SetRect(&rc, cx, S(352), cx + cw, S(366));
        DrawTextW(hdc, tr(STR_SATURATION), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        swprintf(buf, 64, L"%d%%", (int)lroundf(g_app.picker_sat * 100.0f));
        DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        draw_spectrum_bar(hdc, &g_app.rc_ctrl[HIT_PICKER_SAT], 1);
    }

    /* Card 4: Contextual controls */
    {
        int ch = has_two_sliders() ? S(112) : S(68);
        SetRect(&card, pad, S(330) + ex, pad + inner_w, S(330) + ex + ch);
        draw_round_box(hdc, &card, card_r, th->card, th->border);
    }
    if (g_app.mode == MODE_OFF) {
        SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
        DrawTextW(hdc, tr(STR_OFF_RESUME), -1, &card, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    } else if (g_app.mode == MODE_MUSIC) {
        SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
        SetRect(&rc, cx, S(342) + ex, cx + cw - S(150), S(366) + ex);
        DrawTextW(hdc, tr(STR_COLOR_MODE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_MUSIC_COL_STATIC], tr(STR_STATIC_COL),
                      g_app.music_color_mode == MUSIC_COL_STATIC, g_app.hover_id == HIT_MUSIC_COL_STATIC, accent, S(6), g_app.font_small);
        draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_MUSIC_COL_DYNAMIC], tr(STR_DYNAMIC_COL),
                      g_app.music_color_mode == MUSIC_COL_DYNAMIC, g_app.hover_id == HIT_MUSIC_COL_DYNAMIC, accent, S(6), g_app.font_small);

        SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
        SetRect(&rc, cx, S(382) + ex, cx + cw, S(400) + ex);
        DrawTextW(hdc, tr(STR_SLIDER_MUSIC), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
        swprintf(buf, 64, L"%d%%", g_app.music_sens);
        DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        draw_slider(hdc, &g_app.rc_ctrl[HIT_SLIDER_1], g_app.music_sens, 10, 100, accent,
                    g_app.hover_id == HIT_SLIDER_1, g_app.drag_id == HIT_SLIDER_1, 1);
    } else {
        const WCHAR *l1 = (g_app.mode == MODE_STATIC) ? tr(STR_SLIDER_BRIGHT)
                        : (g_app.mode == MODE_BREATHE) ? tr(STR_SLIDER_BREATHE)
                        : (g_app.mode == MODE_RAINBOW) ? tr(STR_SLIDER_SPEED) : tr(STR_SLIDER_SMOOTH);
        int v1 = (g_app.mode == MODE_STATIC) ? g_app.static_bright
               : (g_app.mode == MODE_BREATHE) ? g_app.breathe_ds
               : (g_app.mode == MODE_RAINBOW) ? g_app.rainbow_s : g_app.ambient_smooth;
        int mn1 = (g_app.mode == MODE_STATIC) ? 10 : (g_app.mode == MODE_BREATHE) ? 40 : (g_app.mode == MODE_RAINBOW) ? 15 : 10;
        int mx1 = (g_app.mode == MODE_BREATHE) ? 150 : (g_app.mode == MODE_RAINBOW) ? 60 : 100;
        if (g_app.mode == MODE_BREATHE) swprintf(buf, 64, L"%d.%d s", v1 / 10, v1 % 10);
        else if (g_app.mode == MODE_RAINBOW) swprintf(buf, 64, L"%d s", v1);
        else swprintf(buf, 64, L"%d%%", v1);

        SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
        SetRect(&rc, cx, S(339) + ex, cx + cw, S(357) + ex);
        DrawTextW(hdc, l1, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
        DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        draw_slider(hdc, &g_app.rc_ctrl[HIT_SLIDER_1], v1, mn1, mx1, accent,
                    g_app.hover_id == HIT_SLIDER_1, g_app.drag_id == HIT_SLIDER_1, 1);

        if (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT) {
            int bp = (g_app.mode == MODE_RAINBOW) ? g_app.rainbow_bright : g_app.ambient_bright;
            SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
            SetRect(&rc, cx, S(382) + ex, cx + cw, S(400) + ex);
            DrawTextW(hdc, tr(STR_SLIDER_BRIGHT), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
            swprintf(buf, 64, L"%d%%", bp);
            DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
            draw_slider(hdc, &g_app.rc_ctrl[HIT_SLIDER_2], bp, 10, 100, accent,
                        g_app.hover_id == HIT_SLIDER_2, g_app.drag_id == HIT_SLIDER_2, 1);
        }
    }
}

static void paint_settings_tab(HDC hdc, int pad, int inner_w, COLORREF accent) {
    const ThemeColors *th = theme();
    int cpad = S(14), cx = pad + cpad, cw = inner_w - cpad * 2;
    int oy = S(HEADER_H) - g_app.scroll_y, vp_top = S(HEADER_H), vp_bot = S(WIN_H_SETTINGS - FOOTER_H);
    int card_r = S(12), btn_r = S(8), i, idle_on = (g_app.idle_mode != IDLE_DISABLED);
    RECT card, rc; WCHAR buf[64];
    HRGN clip = CreateRectRgn(0, vp_top, S(WIN_W), vp_bot);
    HPEN div_pen; HGDIOBJ open;
    SelectClipRgn(hdc, clip);

    /* Card 1: Theme & Language */
    SetRect(&card, pad, oy + S(6), pad + inner_w, oy + S(106));
    draw_round_box(hdc, &card, card_r, th->card, th->border);
    SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
    SetRect(&rc, cx, oy + S(13), cx + cw, oy + S(31));
    DrawTextW(hdc, tr(STR_THEME_LANG), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
    SetRect(&rc, cx, oy + S(36), cx + S(80), oy + S(62));
    DrawTextW(hdc, tr(STR_THEME), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_THEME_SYS],   tr(STR_THEME_SYS),   g_app.theme_mode == THEME_SYSTEM, g_app.hover_id == HIT_THEME_SYS,   accent, btn_r, g_app.font_small);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_THEME_DARK],  tr(STR_THEME_DARK),  g_app.theme_mode == THEME_DARK,   g_app.hover_id == HIT_THEME_DARK,  accent, btn_r, g_app.font_small);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_THEME_LIGHT], tr(STR_THEME_LIGHT), g_app.theme_mode == THEME_LIGHT,  g_app.hover_id == HIT_THEME_LIGHT, accent, btn_r, g_app.font_small);

    SetTextColor(hdc, th->muted);
    SetRect(&rc, cx, oy + S(70), cx + S(80), oy + S(96));
    DrawTextW(hdc, tr(STR_LANG), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_LANG_EN], L"English",          g_app.lang == LANG_EN, g_app.hover_id == HIT_LANG_EN, accent, btn_r, g_app.font_small);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_LANG_ID], L"Indonesia",        g_app.lang == LANG_ID, g_app.hover_id == HIT_LANG_ID, accent, btn_r, g_app.font_small);

    /* Card 2: Idle & LED Thermal Care */
    SetRect(&card, pad, oy + S(118), pad + inner_w, oy + S(332));
    draw_round_box(hdc, &card, card_r, th->card, th->border);
    SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
    SetRect(&rc, cx, oy + S(124), cx + cw, oy + S(141));
    DrawTextW(hdc, tr(STR_IDLE_TITLE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
    SetRect(&rc, cx, oy + S(140), cx + cw, oy + S(154));
    DrawTextW(hdc, tr(STR_IDLE_DESC), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_IDLE_DIS], tr(STR_IDLE_DIS), g_app.idle_mode == 0, g_app.hover_id == HIT_IDLE_DIS, accent, btn_r, g_app.font_small);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_IDLE_DIM], tr(STR_IDLE_DIM), g_app.idle_mode == 1, g_app.hover_id == HIT_IDLE_DIM, accent, btn_r, g_app.font_small);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_IDLE_OFF], tr(STR_IDLE_OFF), g_app.idle_mode == 2, g_app.hover_id == HIT_IDLE_OFF, accent, btn_r, g_app.font_small);

    SetTextColor(hdc, idle_on ? th->muted : th->subtle);
    SetRect(&rc, cx, oy + S(190), cx + cw - S(112), oy + S(212));
    DrawTextW(hdc, tr(STR_WAIT_TIME), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_IDLE_MINUS], L"-", 0, g_app.hover_id == HIT_IDLE_MINUS, accent, S(6), g_app.font_small);
    format_idle_sec(g_app.idle_sec, buf, 64);
    SetTextColor(hdc, idle_on ? th->text : th->subtle);
    SetRect(&rc, cx + cw - S(78), oy + S(190), cx + cw - S(26), oy + S(212));
    DrawTextW(hdc, buf, -1, &rc, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_IDLE_PLUS], L"+", 0, g_app.hover_id == HIT_IDLE_PLUS, accent, S(6), g_app.font_small);
    draw_slider(hdc, &g_app.rc_ctrl[HIT_SLIDER_IDLE], idle_stop_index(g_app.idle_sec), 0, IDLE_STOP_COUNT - 1, accent,
                g_app.hover_id == HIT_SLIDER_IDLE, g_app.drag_id == HIT_SLIDER_IDLE, idle_on);

    div_pen = CreatePen(PS_SOLID, 1, th->border); open = SelectObject(hdc, div_pen);
    MoveToEx(hdc, cx, oy + S(246), NULL); LineTo(hdc, cx + cw, oy + S(246));
    SelectObject(hdc, open); DeleteObject(div_pen);

    SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
    SetRect(&rc, cx, oy + S(254), cx + cw, oy + S(273));
    DrawTextW(hdc, tr(STR_THERMAL_TITLE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_THERMAL_ECO],  tr(STR_THERMAL_ECO),  g_app.thermal_mode == 0, g_app.hover_id == HIT_THERMAL_ECO,  accent, btn_r, g_app.font_small);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_THERMAL_BAL],  tr(STR_THERMAL_BAL),  g_app.thermal_mode == 1, g_app.hover_id == HIT_THERMAL_BAL,  accent, btn_r, g_app.font_small);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_THERMAL_FULL], tr(STR_THERMAL_FULL), g_app.thermal_mode == 2, g_app.hover_id == HIT_THERMAL_FULL, accent, btn_r, g_app.font_small);
    SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
    SetRect(&rc, cx, oy + S(308), cx + cw, oy + S(326));
    DrawTextW(hdc, g_app.thermal_mode == 0 ? tr(STR_THERMAL_DESC_ECO)
                 : g_app.thermal_mode == 2 ? tr(STR_THERMAL_DESC_FULL) : tr(STR_THERMAL_DESC_BAL),
              -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    /* Card 3: Behavior */
    SetRect(&card, pad, oy + S(344), pad + inner_w, oy + S(476));
    draw_round_box(hdc, &card, card_r, th->card, th->border);
    SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
    SetRect(&rc, cx, oy + S(351), cx + cw, oy + S(369));
    DrawTextW(hdc, tr(STR_BEHAVIOR), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->text);
    SetRect(&rc, cx, oy + S(374), cx + cw - S(50), oy + S(396));
    DrawTextW(hdc, tr(STR_STARTUP), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_toggle(hdc, &g_app.rc_ctrl[HIT_TOGGLE_STARTUP], g_app.startup_enabled, accent, g_app.hover_id == HIT_TOGGLE_STARTUP);
    SetRect(&rc, cx, oy + S(408), cx + cw - S(50), oy + S(430));
    DrawTextW(hdc, tr(STR_OSD), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_toggle(hdc, &g_app.rc_ctrl[HIT_TOGGLE_OSD], g_app.show_osd, accent, g_app.hover_id == HIT_TOGGLE_OSD);
    SetRect(&rc, cx, oy + S(442), cx + cw - S(140), oy + S(464));
    DrawTextW(hdc, g_app.upd.status_msg[0] ? g_app.upd.status_msg : tr(STR_UPDATES), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_CHECK_UPDATE], tr(STR_CHECK_NOW), 0, g_app.hover_id == HIT_CHECK_UPDATE, accent, S(6), g_app.font_small);
    draw_toggle(hdc, &g_app.rc_ctrl[HIT_TOGGLE_AUTOUPD], g_app.auto_update, accent, g_app.hover_id == HIT_TOGGLE_AUTOUPD);

    /* Card 4: Keyboard Shortcuts */
    SetRect(&card, pad, oy + S(488), pad + inner_w, oy + S(632));
    draw_round_box(hdc, &card, card_r, th->card, th->border);
    SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
    SetRect(&rc, cx, oy + S(497), cx + cw - S(116), oy + S(520));
    DrawTextW(hdc, tr(STR_HOTKEYS_TITLE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_HK_RESET], tr(STR_RESET), 0, g_app.hover_id == HIT_HK_RESET, accent, S(6), g_app.font_small);
    draw_toggle(hdc, &g_app.rc_ctrl[HIT_TOGGLE_HOTKEY], g_app.hotkey_enabled, accent, g_app.hover_id == HIT_TOGGLE_HOTKEY);
    {
        const WCHAR *rl[4] = { tr(STR_HK_BRIGHT), tr(STR_HK_COLOR), tr(STR_HK_MODE), tr(STR_HK_OFF) };
        int ry[4] = { 526, 552, 578, 604 }, ri;
        SelectObject(hdc, g_app.font_small);
        for (ri = 0; ri < 4; ri++) {
            SetTextColor(hdc, g_app.hotkey_enabled ? th->muted : th->subtle);
            SetRect(&rc, cx, oy + S(ry[ri]), cx + S(82), oy + S(ry[ri] + 22));
            DrawTextW(hdc, rl[ri], -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        }
        for (i = 0; i < HK_COUNT; i++) {
            int hid = HIT_HK_0 + i, rec = (g_app.recording_hk == i), hov = (g_app.hover_id == hid);
            int conf = (g_app.hotkey_enabled && g_app.recording_hk < 0 && !g_app.hk_ok[i]);
            COLORREF f = rec ? blend_col(th->card, accent, 0.16f) : (hov ? th->hover : th->ctrl);
            COLORREF b = rec ? accent : (conf ? RGB(220, 148, 86) : th->border);
            WCHAR kt[64];
            if (rec) wcsncpy(kt, tr(STR_HK_PRESS), 63); else format_hotkey(&g_app.hk[i], kt, 64);
            draw_round_box(hdc, &g_app.rc_ctrl[hid], S(6), f, b);
            SetTextColor(hdc, rec ? th->text : (conf ? RGB(220, 148, 86) : (g_app.hotkey_enabled ? th->text : th->subtle)));
            DrawTextW(hdc, kt, -1, &g_app.rc_ctrl[hid], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        }
    }

    SelectClipRgn(hdc, NULL);
    DeleteObject(clip);

    /* Subtle scroll thumb indicator */
    {
        int ms = settings_max_scroll();
        if (ms > 0) {
            int vp_h = vp_bot - vp_top;
            int th_h = MulDiv(vp_h, vp_h, S(SETTINGS_CONTENT_H));
            int ty = vp_top + MulDiv(g_app.scroll_y, vp_h - th_h, ms);
            RECT sb = { S(WIN_W - 6), ty + S(4), S(WIN_W - 2), ty + th_h - S(4) };
            draw_round_box(hdc, &sb, S(4), th->border, th->border);
        }
    }
}

static void paint_update_modal(HDC hdc, COLORREF accent) {
    const ThemeColors *th = theme();
    int pad = S(16), inner_w = S(WIN_W) - pad * 2, cpad = S(16);
    int cx = pad + cpad, cw = inner_w - cpad * 2;
    RECT card = { pad, S(24), pad + inner_w, S(456) }, rc;
    WCHAR title[64];
    draw_round_box_w(hdc, &card, S(12), th->card, accent, 2);
    SelectObject(hdc, g_app.font_title); SetTextColor(hdc, th->text);
    swprintf(title, 64, tr(STR_UPD_AVAIL_FMT), g_app.upd.version);
    SetRect(&rc, cx, S(40), cx + cw, S(68)); DrawTextW(hdc, title, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
    SetRect(&rc, cx, S(68), cx + cw, S(86)); DrawTextW(hdc, tr(STR_UPD_CUR_FMT), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(hdc, g_app.font_label); SetTextColor(hdc, th->text);
    SetRect(&rc, cx, S(98), cx + cw, S(118)); DrawTextW(hdc, tr(STR_UPD_WHATS_NEW), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    {
        RECT box = { cx, S(124), cx + cw, S(396) }, txt = { cx + S(12), S(134), cx + cw - S(12), S(386) };
        draw_round_box(hdc, &box, S(8), th->canvas, th->border);
        SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
        DrawTextW(hdc, g_app.upd.notes[0] ? g_app.upd.notes : tr(STR_UPD_NOTES_FALLBACK), -1, &txt, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL);
    }
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_UPD_LATER], tr(STR_UPD_LATER), 0, g_app.hover_id == HIT_UPD_LATER, accent, S(8), g_app.font_text);
    draw_pill_btn(hdc, &g_app.rc_ctrl[HIT_UPD_NOW], g_app.upd.status == UPD_DOWNLOAD ? tr(STR_UPD_DOWNLOADING) : tr(STR_UPD_NOW),
                  1, g_app.hover_id == HIT_UPD_NOW, accent, S(8), g_app.font_text);
}

static void paint_ui(HDC hdc) {
    const ThemeColors *th = theme();
    COLORREF accent = active_accent();
    RECT client, rc, tab_bg;
    HBRUSH bg_br; HPEN pen; HGDIOBJ open;
    int pad = S(16), inner_w = S(WIN_W) - pad * 2, wh = S(cur_win_h());

    GetClientRect(g_app.hwnd, &client);
    bg_br = CreateSolidBrush(th->canvas); FillRect(hdc, &client, bg_br); DeleteObject(bg_br);
    SetBkMode(hdc, TRANSPARENT);

    if (g_app.upd.show_modal) { paint_update_modal(hdc, accent); return; }

    /* Header: real embedded app.ico + title + full-pill Control | Settings */
    if (g_app.header_icon) DrawIconEx(hdc, pad, S(15), g_app.header_icon, S(24), S(24), 0, NULL, DI_NORMAL);
    SelectObject(hdc, g_app.font_title); SetTextColor(hdc, th->text);
    SetRect(&rc, pad + S(32), S(12), pad + S(204), S(42));
    DrawTextW(hdc, APP_TITLE, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SetRect(&tab_bg, S(WIN_W) - pad - S(156), S(12), S(WIN_W) - pad, S(42));
    draw_round_box(hdc, &tab_bg, S(30), th->ctrl, th->border);
    {
        RECT *act_r = &g_app.rc_ctrl[g_app.tab == TAB_CONTROL ? HIT_TAB_CONTROL : HIT_TAB_SETTINGS];
        draw_round_box(hdc, act_r, S(26), th->card, accent);
    }
    SelectObject(hdc, g_app.font_small);
    SetTextColor(hdc, g_app.tab == TAB_CONTROL ? th->text : th->muted);
    DrawTextW(hdc, tr(STR_TAB_CONTROL), -1, &g_app.rc_ctrl[HIT_TAB_CONTROL], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    SetTextColor(hdc, g_app.tab == TAB_SETTINGS ? th->text : th->muted);
    DrawTextW(hdc, tr(STR_TAB_SETTINGS), -1, &g_app.rc_ctrl[HIT_TAB_SETTINGS], DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    if (g_app.tab == TAB_CONTROL) paint_control_tab(hdc, pad, inner_w, accent);
    else paint_settings_tab(hdc, pad, inner_w, accent);

    /* Separated bottom footer bar */
    pen = CreatePen(PS_SOLID, 1, th->border); open = SelectObject(hdc, pen);
    MoveToEx(hdc, 0, wh - S(FOOTER_H), NULL); LineTo(hdc, S(WIN_W), wh - S(FOOTER_H));
    SelectObject(hdc, open); DeleteObject(pen);

    SelectObject(hdc, g_app.font_small); SetTextColor(hdc, th->muted);
    if (g_app.tab == TAB_SETTINGS && g_app.footer_icon) {
        DrawIconEx(hdc, pad, wh - S(32), g_app.footer_icon, S(16), S(16), 0, NULL, DI_NORMAL);
        SetRect(&rc, pad + S(22), wh - S(42), S(WIN_W) - pad - S(78), wh - S(6));
        DrawTextW(hdc, tr(STR_CREDIT), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    } else {
        SetRect(&rc, pad, wh - S(42), S(WIN_W) - pad - S(78), wh - S(6));
        DrawTextW(hdc, tr(STR_FOOTER_HIDE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }
    {
        int hov = (g_app.hover_id == HIT_EXIT);
        draw_round_box(hdc, &g_app.rc_ctrl[HIT_EXIT], S(8), hov ? th->exit_hov : th->ctrl, hov ? th->exit_bdr : th->border);
        SetTextColor(hdc, hov ? th->text : th->muted);
        DrawTextW(hdc, tr(STR_EXIT), -1, &g_app.rc_ctrl[HIT_EXIT], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }
}

/* ---------- Lightweight Theme-Aware OSD Pill ---------- */

static int osd_active_brightness(void) {
    if (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF) return 0;
    if (g_app.mode == MODE_STATIC)  return g_app.static_bright;
    if (g_app.mode == MODE_RAINBOW) return g_app.rainbow_bright;
    if (g_app.mode == MODE_AMBIENT) return g_app.ambient_bright;
    return g_app.master_bright;
}

static void paint_osd(HDC hdc, int w, int h) {
    const ThemeColors *th = theme();
    COLORREF accent = active_accent();
    COLORREF dot_c = (g_app.mode == MODE_OFF) ? th->subtle
                   : (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT ||
                      (g_app.mode == MODE_MUSIC && g_app.music_color_mode == MUSIC_COL_DYNAMIC)) ? accent
                   : RGB(g_app.base_r, g_app.base_g, g_app.base_b);
    RECT rc = { 0, 0, w, h }, tr, bb, bf;
    int pct = osd_active_brightness();
    WCHAR pb[16];
    draw_round_box_w(hdc, &rc, S(12), th->card, accent, 1);
    draw_circle(hdc, S(20), h / 2, S(6), dot_c, dot_c, 1);
    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_app.font_osd_title); SetTextColor(hdc, th->text);
    SetRect(&tr, S(36), S(10), w - S(52), S(32));
    DrawTextW(hdc, mode_name(g_app.mode), -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    swprintf(pb, 16, L"%d%%", pct);
    SelectObject(hdc, g_app.font_osd_small); SetTextColor(hdc, th->muted);
    SetRect(&tr, w - S(52), S(10), w - S(14), S(32));
    DrawTextW(hdc, pb, -1, &tr, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    SetRect(&bb, S(36), S(38), w - S(14), S(44));
    draw_round_box(hdc, &bb, S(6), th->track, th->track);
    if (pct > 0) {
        int fw = MulDiv(pct, bb.right - bb.left, 100);
        if (fw > 0) { SetRect(&bf, bb.left, bb.top, bb.left + fw, bb.bottom); draw_round_box(hdc, &bf, S(6), accent, accent); }
    }
}

static LRESULT CALLBACK osd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps; RECT rc; HDC hdc = BeginPaint(hwnd, &ps); GetClientRect(hwnd, &rc);
        HDC mem = CreateCompatibleDC(hdc); HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);
        paint_osd(mem, rc.right, rc.bottom);
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(hwnd, &ps); return 0;
    }
    if (msg == WM_TIMER) {
        if (wp == TIMER_OSD_HOLD_ID) { KillTimer(hwnd, TIMER_OSD_HOLD_ID); SetTimer(hwnd, TIMER_OSD_FADE_ID, OSD_FADE_MS, NULL); }
        else if (wp == TIMER_OSD_FADE_ID) {
            g_app.osd_alpha -= 32;
            if (g_app.osd_alpha <= 0) {
                KillTimer(hwnd, TIMER_OSD_FADE_ID); ShowWindow(hwnd, SW_HIDE);
                if (!IsWindowVisible(g_app.hwnd)) trim_memory();
            } else SetLayeredWindowAttributes(hwnd, 0, (BYTE)g_app.osd_alpha, LWA_ALPHA);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void osd_show(void) {
    RECT wa; int ow = S(OSD_W), oh = S(OSD_H);
    if (!g_app.show_osd) return;
    if (!g_app.osd_hwnd) {
        DWORD corner = DWMWCP_ROUND; WNDCLASSEXW owc; ZeroMemory(&owc, sizeof(owc));
        owc.cbSize = sizeof(owc); owc.lpfnWndProc = osd_proc; owc.hInstance = g_app.hinst; owc.lpszClassName = OSD_CLASS;
        RegisterClassExW(&owc);
        g_app.osd_hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
                                         OSD_CLASS, L"", WS_POPUP, 0, 0, ow, oh, g_app.hwnd, NULL, g_app.hinst, NULL);
        if (!g_app.osd_hwnd) return;
        DwmSetWindowAttribute(g_app.osd_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    }
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    KillTimer(g_app.osd_hwnd, TIMER_OSD_HOLD_ID); KillTimer(g_app.osd_hwnd, TIMER_OSD_FADE_ID);
    g_app.osd_alpha = 244;
    SetLayeredWindowAttributes(g_app.osd_hwnd, 0, (BYTE)g_app.osd_alpha, LWA_ALPHA);
    SetWindowPos(g_app.osd_hwnd, HWND_TOPMOST, wa.left + ((wa.right - wa.left) - ow) / 2, wa.bottom - oh - S(28),
                 ow, oh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_app.osd_hwnd, NULL, FALSE); UpdateWindow(g_app.osd_hwnd);
    SetTimer(g_app.osd_hwnd, TIMER_OSD_HOLD_ID, OSD_HOLD_MS, NULL);
}

/* ---------- Actions & WndProc ---------- */

static void set_base_color(COLORREF col, int sync_picker, int update_slot) {
    g_app.base_r = GetRValue(col); g_app.base_g = GetGValue(col); g_app.base_b = GetBValue(col);
    if (update_slot && g_app.active_slot >= 0 && g_app.active_slot < SLOT_COUNT) g_app.slots[g_app.active_slot] = col;
    if (sync_picker) sync_picker_from_base();
    update_tray_icon();
    if (g_app.mode != MODE_OFF && g_app.idle_state != IDLE_STATE_OFF) on_frame_tick();
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
}

static void cycle_color_slot_dir(int dir) {
    g_app.active_slot = (g_app.active_slot + dir + SLOT_COUNT) % SLOT_COUNT;
    set_base_color(g_app.slots[g_app.active_slot], 1, 0);
    g_app.settings_dirty = 1; save_settings();
}

static void reset_default_slots(void) {
    int i; for (i = 0; i < SLOT_COUNT; i++) g_app.slots[i] = kDefaultSlots[i];
    set_base_color(g_app.slots[g_app.active_slot], 1, 0);
    g_app.settings_dirty = 1; save_settings();
}

static void update_picker_from_x(int id, int x) {
    const RECT *rc = &g_app.rc_ctrl[id]; int w = rc->right - rc->left;
    float t = (w > 1) ? clamp_f((float)(x - rc->left) / (float)(w - 1), 0.0f, 1.0f) : 0.0f, rf, gf, bf;
    if (id == HIT_PICKER_HUE) g_app.picker_hue = t * 360.0f; else g_app.picker_sat = 0.30f + t * 0.70f;
    hsv_to_rgb_f(g_app.picker_hue, g_app.picker_sat, 1.0f, &rf, &gf, &bf);
    g_app.settings_dirty = 1;
    set_base_color(RGB((int)lroundf(rf * 255.0f), (int)lroundf(gf * 255.0f), (int)lroundf(bf * 255.0f)), 0, 1);
}

static void update_slider_from_x(int id, int x) {
    const RECT *rc = &g_app.rc_ctrl[id]; int pad = S(7), left = rc->left + pad, right = rc->right - pad;
    int cl = clamp_int(x, left, right);
    if (id == HIT_SLIDER_1) {
        if (g_app.mode == MODE_STATIC)      { int v = clamp_int(10 + MulDiv(cl - left, 90, right - left), 10, 100);  if (v != g_app.static_bright)  { g_app.static_bright = v; g_app.settings_dirty = 1; } }
        else if (g_app.mode == MODE_BREATHE){ int v = clamp_int(40 + MulDiv(cl - left, 110, right - left), 40, 150); if (v != g_app.breathe_ds)     { g_app.breathe_ds = v; g_app.settings_dirty = 1; } }
        else if (g_app.mode == MODE_RAINBOW){ int v = clamp_int(15 + MulDiv(cl - left, 45, right - left), 15, 60);   if (v != g_app.rainbow_s)      { g_app.rainbow_s = v; g_app.settings_dirty = 1; } }
        else if (g_app.mode == MODE_MUSIC)  { int v = clamp_int(10 + MulDiv(cl - left, 90, right - left), 10, 100);  if (v != g_app.music_sens)     { g_app.music_sens = v; g_app.settings_dirty = 1; } }
        else if (g_app.mode == MODE_AMBIENT){ int v = clamp_int(10 + MulDiv(cl - left, 90, right - left), 10, 100);  if (v != g_app.ambient_smooth) { g_app.ambient_smooth = v; g_app.settings_dirty = 1; } }
    } else if (id == HIT_SLIDER_2) {
        int v = clamp_int(10 + MulDiv(cl - left, 90, right - left), 10, 100);
        if (g_app.mode == MODE_AMBIENT) { if (v != g_app.ambient_bright) { g_app.ambient_bright = v; g_app.settings_dirty = 1; } }
        else                            { if (v != g_app.rainbow_bright) { g_app.rainbow_bright = v; g_app.settings_dirty = 1; } }
    } else if (id == HIT_SLIDER_IDLE) {
        int idx = clamp_int(MulDiv(cl - left, IDLE_STOP_COUNT - 1, right - left), 0, IDLE_STOP_COUNT - 1);
        if (g_app.idle_sec != kIdleStops[idx]) { g_app.idle_sec = kIdleStops[idx]; g_app.settings_dirty = 1; }
    }
    InvalidateRect(g_app.hwnd, NULL, FALSE);
}

static void show_tray_menu(void) {
    HMENU menu = CreatePopupMenu(); POINT pt; int cmd; if (!menu) return;
    AppendMenuW(menu, MF_STRING, IDM_OPEN, tr(STR_OPEN));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING | (g_app.mode == MODE_STATIC ? MF_CHECKED : 0),  IDM_MODE_STATIC,  tr(STR_MODE_STATIC));
    AppendMenuW(menu, MF_STRING | (g_app.mode == MODE_BREATHE ? MF_CHECKED : 0), IDM_MODE_BREATHE, tr(STR_MODE_BREATHE));
    AppendMenuW(menu, MF_STRING | (g_app.mode == MODE_RAINBOW ? MF_CHECKED : 0), IDM_MODE_RAINBOW, tr(STR_MODE_RAINBOW));
    AppendMenuW(menu, MF_STRING | (g_app.mode == MODE_MUSIC ? MF_CHECKED : 0),   IDM_MODE_MUSIC,   tr(STR_MODE_MUSIC));
    AppendMenuW(menu, MF_STRING | (g_app.mode == MODE_AMBIENT ? MF_CHECKED : 0), IDM_MODE_AMBIENT, tr(STR_MODE_AMBIENT));
    AppendMenuW(menu, MF_STRING | (g_app.mode == MODE_OFF ? MF_CHECKED : 0),     IDM_MODE_OFF,     tr(STR_MODE_OFF));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, tr(STR_EXIT));
    GetCursorPos(&pt); SetForegroundWindow(g_app.hwnd);
    cmd = (int)TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, g_app.hwnd, NULL);
    PostMessageW(g_app.hwnd, WM_NULL, 0, 0); DestroyMenu(menu);
    switch (cmd) {
    case IDM_OPEN: ShowWindow(g_app.hwnd, SW_SHOW); ShowWindow(g_app.hwnd, SW_RESTORE); SetForegroundWindow(g_app.hwnd); break;
    case IDM_MODE_STATIC:  apply_mode(MODE_STATIC, 1); break;
    case IDM_MODE_BREATHE: apply_mode(MODE_BREATHE, 1); break;
    case IDM_MODE_RAINBOW: apply_mode(MODE_RAINBOW, 1); break;
    case IDM_MODE_MUSIC:   apply_mode(MODE_MUSIC, 1); break;
    case IDM_MODE_AMBIENT: apply_mode(MODE_AMBIENT, 1); break;
    case IDM_MODE_OFF:     apply_mode(MODE_OFF, 1); break;
    case IDM_EXIT: g_app.exiting = 1; DestroyWindow(g_app.hwnd); break;
    }
}

static void hide_to_tray(void) {
    if (g_app.recording_hk >= 0) { g_app.recording_hk = -1; apply_hotkeys(g_app.hotkey_enabled); }
    save_settings(); ShowWindow(g_app.hwnd, SW_HIDE); trim_memory();
}

static void toggle_window_visibility(void) {
    if (IsWindowVisible(g_app.hwnd) && !IsIconic(g_app.hwnd) && GetForegroundWindow() == g_app.hwnd) hide_to_tray();
    else { ShowWindow(g_app.hwnd, SW_SHOW); ShowWindow(g_app.hwnd, SW_RESTORE); SetForegroundWindow(g_app.hwnd); }
}

static void rearm_after_wake(void) {
    if (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF) return;
    ec_gate_on_dark();
    g_app.wake_fade = 0.0f;
    QueryPerformanceCounter(&g_app.last_tick_qpc);
    if (g_app.mode == MODE_MUSIC) audio_start();
    set_frame_timer(FRAME_MS);
    on_frame_tick();
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        DWORD corner = DWMWCP_ROUND;
        g_app.hwnd = hwnd;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        g_app.power_notify = RegisterPowerSettingNotification(hwnd, &kGUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
        load_embedded_fonts();
        create_fonts();
        init_window_icons();
        apply_theme();
        compute_layout();
        update_tray_icon();
        apply_hotkeys(g_app.hotkey_enabled);
        if (g_app.auto_update) SetTimer(hwnd, TIMER_AUTOUPD_ID, 3000, NULL);
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (g_app.theme_mode == THEME_SYSTEM) apply_theme();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt; GetCursorPos(&pt); ScreenToClient(hwnd, &pt);
            SetCursor(LoadCursorW(NULL, hit_test(pt) != HIT_NONE ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; RECT client; HDC hdc = BeginPaint(hwnd, &ps); GetClientRect(hwnd, &client);
        HDC mem = CreateCompatibleDC(hdc); HBITMAP bmp = CreateCompatibleBitmap(hdc, client.right, client.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);
        paint_ui(mem);
        BitBlt(hdc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(hwnd, &ps); return 0;
    }
    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; int hit;
        if (!g_app.tracking_mouse) {
            TRACKMOUSEEVENT tme; ZeroMemory(&tme, sizeof(tme));
            tme.cbSize = sizeof(tme); tme.dwFlags = TME_LEAVE; tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme); g_app.tracking_mouse = 1;
        }
        if (g_app.drag_id == HIT_SLIDER_1 || g_app.drag_id == HIT_SLIDER_2 || g_app.drag_id == HIT_SLIDER_IDLE) {
            update_slider_from_x(g_app.drag_id, pt.x); return 0;
        }
        if (g_app.drag_id == HIT_PICKER_HUE || g_app.drag_id == HIT_PICKER_SAT) {
            update_picker_from_x(g_app.drag_id, pt.x); return 0;
        }
        hit = hit_test(pt);
        if (hit != g_app.hover_id) { g_app.hover_id = hit; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_app.tracking_mouse = 0;
        if (g_app.hover_id != HIT_NONE) { g_app.hover_id = HIT_NONE; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; int hit = hit_test(pt);
        switch (hit) {
        case HIT_TAB_CONTROL:  g_app.tab = TAB_CONTROL; g_app.recording_hk = -1; apply_hotkeys(g_app.hotkey_enabled); resize_window_to_state(); compute_layout(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TAB_SETTINGS: g_app.tab = TAB_SETTINGS; g_app.startup_enabled = startup_read_reg(); g_app.scroll_y = clamp_int(g_app.scroll_y, 0, settings_max_scroll()); resize_window_to_state(); compute_layout(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_MODE_STATIC:  apply_mode(MODE_STATIC, 1); break;
        case HIT_MODE_BREATHE: apply_mode(MODE_BREATHE, 1); break;
        case HIT_MODE_RAINBOW: apply_mode(MODE_RAINBOW, 1); break;
        case HIT_MODE_MUSIC:   apply_mode(MODE_MUSIC, 1); break;
        case HIT_MODE_AMBIENT: apply_mode(MODE_AMBIENT, 1); break;
        case HIT_MODE_OFF:     apply_mode(MODE_OFF, 1); break;
        case HIT_SWATCH_0: case HIT_SWATCH_1: case HIT_SWATCH_2:
        case HIT_SWATCH_3: case HIT_SWATCH_4: case HIT_SWATCH_5: {
            int slot = hit - HIT_SWATCH_0; COLORREF c = g_app.slots[slot];
            if (g_app.active_slot != slot || g_app.base_r != GetRValue(c) || g_app.base_g != GetGValue(c) || g_app.base_b != GetBValue(c)) {
                g_app.active_slot = slot; g_app.settings_dirty = 1; set_base_color(c, 1, 0); save_settings();
            }
            break;
        }
        case HIT_CUSTOM: g_app.picker_open = !g_app.picker_open; if (g_app.picker_open) sync_picker_from_base(); resize_window_to_state(); compute_layout(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_RESET_SLOTS: reset_default_slots(); break;
        case HIT_PICKER_HUE: case HIT_PICKER_SAT: g_app.drag_id = hit; SetCapture(hwnd); update_picker_from_x(hit, pt.x); break;
        case HIT_MUSIC_COL_STATIC:
        case HIT_MUSIC_COL_DYNAMIC:
            if (g_app.music_color_mode != (hit - HIT_MUSIC_COL_STATIC)) {
                g_app.music_color_mode = hit - HIT_MUSIC_COL_STATIC;
                g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case HIT_SLIDER_1: case HIT_SLIDER_2: case HIT_SLIDER_IDLE:
            g_app.drag_id = hit; SetCapture(hwnd); update_slider_from_x(hit, pt.x); break;
        case HIT_THEME_SYS: case HIT_THEME_DARK: case HIT_THEME_LIGHT:
            if (g_app.theme_mode != (hit - HIT_THEME_SYS)) {
                g_app.theme_mode = hit - HIT_THEME_SYS;
                g_app.settings_dirty = 1; save_settings(); apply_theme();
            }
            break;
        case HIT_LANG_EN: case HIT_LANG_ID:
            if (g_app.lang != (hit - HIT_LANG_EN)) {
                g_app.lang = hit - HIT_LANG_EN;
                g_app.settings_dirty = 1; save_settings(); update_tray_icon(); InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case HIT_IDLE_DIS: case HIT_IDLE_DIM: case HIT_IDLE_OFF:
            if (g_app.idle_mode != (hit - HIT_IDLE_DIS)) { g_app.idle_mode = hit - HIT_IDLE_DIS; g_app.settings_dirty = 1; save_settings(); }
            g_app.last_kb_tick = GetTickCount64();
            if (g_app.idle_mode == IDLE_DISABLED && g_app.mode != MODE_OFF) {
                if (g_app.idle_state == IDLE_STATE_OFF) { ec_gate_on_dark(); g_app.wake_fade = 0.0f; set_frame_timer(FRAME_MS); }
                g_app.idle_state = IDLE_STATE_ACTIVE; g_app.idle_fade = 1.0f;
            }
            sync_raw_input_registration(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_IDLE_MINUS: { int idx = idle_stop_index(g_app.idle_sec); if (idx > 0) { g_app.idle_sec = kIdleStops[idx - 1]; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } break; }
        case HIT_IDLE_PLUS:  { int idx = idle_stop_index(g_app.idle_sec); if (idx < IDLE_STOP_COUNT - 1) { g_app.idle_sec = kIdleStops[idx + 1]; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } break; }
        case HIT_THERMAL_ECO: case HIT_THERMAL_BAL: case HIT_THERMAL_FULL:
            if (g_app.thermal_mode != (hit - HIT_THERMAL_ECO)) { g_app.thermal_mode = hit - HIT_THERMAL_ECO; g_app.ec.has_prev = 0; g_app.settings_dirty = 1; save_settings(); }
            if (g_app.mode != MODE_OFF && g_app.idle_state != IDLE_STATE_OFF) on_frame_tick();
            InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_STARTUP: if (startup_set_reg(!g_app.startup_enabled)) g_app.startup_enabled = startup_read_reg(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_OSD: g_app.show_osd = !g_app.show_osd; g_app.settings_dirty = 1; save_settings(); if (g_app.show_osd) osd_show(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_AUTOUPD: g_app.auto_update = !g_app.auto_update; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_CHECK_UPDATE: start_update_check(1); break;
        case HIT_TOGGLE_HOTKEY: g_app.recording_hk = -1; apply_hotkeys(!g_app.hotkey_enabled); g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_HK_RESET: reset_default_hotkeys(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_HK_0: case HIT_HK_1: case HIT_HK_2: case HIT_HK_3:
        case HIT_HK_4: case HIT_HK_5: case HIT_HK_6: {
            int idx = hit - HIT_HK_0;
            g_app.recording_hk = (g_app.recording_hk == idx) ? -1 : idx;
            apply_hotkeys(g_app.hotkey_enabled); InvalidateRect(hwnd, NULL, FALSE); break;
        }
        case HIT_UPD_LATER: g_app.upd.show_modal = 0; resize_window_to_state(); compute_layout(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_UPD_NOW:   start_update_download(); break;
        case HIT_EXIT:      g_app.exiting = 1; DestroyWindow(hwnd); break;
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_app.drag_id != HIT_NONE) { g_app.drag_id = HIT_NONE; ReleaseCapture(); save_settings(); InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (g_app.tab == TAB_SETTINGS && !g_app.upd.show_modal) {
            int ns = clamp_int(g_app.scroll_y - (delta / 3), 0, settings_max_scroll());
            if (ns != g_app.scroll_y) { g_app.scroll_y = ns; compute_layout(); InvalidateRect(hwnd, NULL, FALSE); }
            return 0;
        }
        {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; int hit, d = delta > 0 ? 1 : -1;
            ScreenToClient(hwnd, &pt); hit = hit_test(pt);
            if (hit == HIT_SLIDER_1) {
                if (g_app.mode == MODE_STATIC)      { int v = step_brightness_pct(g_app.static_bright, d); if (v != g_app.static_bright) { g_app.static_bright = v; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } }
                else if (g_app.mode == MODE_BREATHE){ int v = clamp_int(g_app.breathe_ds + d * 5, 40, 150); if (v != g_app.breathe_ds) { g_app.breathe_ds = v; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } }
                else if (g_app.mode == MODE_RAINBOW){ int v = clamp_int(g_app.rainbow_s + d * 5, 15, 60);   if (v != g_app.rainbow_s) { g_app.rainbow_s = v; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } }
                else if (g_app.mode == MODE_MUSIC)  { int v = clamp_int(g_app.music_sens + d * 5, 10, 100); if (v != g_app.music_sens) { g_app.music_sens = v; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } }
                else if (g_app.mode == MODE_AMBIENT){ int v = clamp_int(g_app.ambient_smooth + d * 5, 10, 100); if (v != g_app.ambient_smooth) { g_app.ambient_smooth = v; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } }
            } else if (hit == HIT_SLIDER_2) {
                if (g_app.mode == MODE_AMBIENT) { int v = step_brightness_pct(g_app.ambient_bright, d); if (v != g_app.ambient_bright) { g_app.ambient_bright = v; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } }
                else                            { int v = step_brightness_pct(g_app.rainbow_bright, d); if (v != g_app.rainbow_bright) { g_app.rainbow_bright = v; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } }
            }
        }
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (g_app.recording_hk >= 0) {
            UINT vk = (UINT)wp;
            if (vk == VK_ESCAPE) { g_app.recording_hk = -1; apply_hotkeys(g_app.hotkey_enabled); InvalidateRect(hwnd, NULL, FALSE); return 0; }
            if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && vk != VK_LSHIFT && vk != VK_RSHIFT &&
                vk != VK_LCONTROL && vk != VK_RCONTROL && vk != VK_LMENU && vk != VK_RMENU && vk != VK_LWIN && vk != VK_RWIN) {
                UINT mod = 0;
                if (GetKeyState(VK_CONTROL) & 0x8000) mod |= MOD_CONTROL;
                if (GetKeyState(VK_MENU)    & 0x8000) mod |= MOD_ALT;
                if (GetKeyState(VK_SHIFT)   & 0x8000) mod |= MOD_SHIFT;
                g_app.hk[g_app.recording_hk].mod = mod; g_app.hk[g_app.recording_hk].vk = vk;
                g_app.recording_hk = -1; g_app.settings_dirty = 1;
                apply_hotkeys(g_app.hotkey_enabled); save_settings(); InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
            if (g_app.upd.show_modal) { g_app.upd.show_modal = 0; resize_window_to_state(); compute_layout(); InvalidateRect(hwnd, NULL, FALSE); }
            else hide_to_tray();
        }
        return 0;
    case WM_HOTKEY:
        switch ((int)wp - HK_BASE_ID) {
        case HK_BRIGHT_UP:   adjust_brightness( 1); osd_show(); break;
        case HK_BRIGHT_DOWN: adjust_brightness(-1); osd_show(); break;
        case HK_COLOR_NEXT:  cycle_color_slot_dir( 1); osd_show(); break;
        case HK_COLOR_PREV:  cycle_color_slot_dir(-1); osd_show(); break;
        case HK_MODE_NEXT:   cycle_mode_dir( 1); osd_show(); break;
        case HK_MODE_PREV:   cycle_mode_dir(-1); osd_show(); break;
        case HK_TOGGLE_OFF:  toggle_off_mode(); osd_show(); break;
        }
        return 0;
    case WM_INPUT:
        if (mode_uses_idle(g_app.mode) && g_app.idle_mode != IDLE_DISABLED) {
            g_app.last_kb_tick = GetTickCount64();
            if (g_app.idle_state == IDLE_STATE_OFF) {
                g_app.idle_state = IDLE_STATE_ACTIVE;
                g_app.wake_fade = 0.0f;
                g_app.idle_fade = 1.0f;
                QueryPerformanceCounter(&g_app.last_tick_qpc);
                if (g_app.mode == MODE_BREATHE) QueryPerformanceCounter(&g_app.anim_start);
                ec_gate_on_dark();
                set_frame_timer(FRAME_MS);
                on_frame_tick();
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_TIMER:
        if (wp == TIMER_FRAME_ID) on_frame_tick();
        else if (wp == TIMER_AUTOUPD_ID) { KillTimer(hwnd, TIMER_AUTOUPD_ID); if (g_app.auto_update) start_update_check(0); }
        return 0;
    case WM_UPDATE_RESULT:
        if (g_app.upd.status == UPD_AVAILABLE) {
            g_app.upd.show_modal = 1; resize_window_to_state(); compute_layout();
            if (!IsWindowVisible(hwnd)) {
                WCHAR mb[128]; swprintf(mb, 128, tr(STR_UPD_BALLOON_FMT), g_app.upd.version);
                show_tray_balloon(tr(STR_UPD_BALLOON_TITLE), mb);
            }
        }
        if (IsWindowVisible(hwnd)) InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_UPDATE_READY:
        if (wp != 0) {
            WCHAR cmd[MAX_PATH * 3 + 256], tmp_path[MAX_PATH + 8];
            STARTUPINFOW si; PROCESS_INFORMATION pi;
            ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si); ZeroMemory(&pi, sizeof(pi));
            swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path);
            swprintf(cmd, MAX_PATH * 3 + 256,
                     L"cmd.exe /d /c for /L %%i in (1,1,20) do (ping -n 2 127.0.0.1 >nul & move /y \"%ls\" \"%ls\" >nul 2>&1 && (start \"\" \"%ls\" & exit /b 0))",
                     tmp_path, g_app.exe_path, g_app.exe_path);
            save_settings(); ec_led_off();
            if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
                g_app.exiting = 1; DestroyWindow(hwnd); return 0;
            }
        }
        g_app.upd.status = UPD_ERROR; wcsncpy(g_app.upd.status_msg, tr(STR_DL_FAIL), 63);
        if (IsWindowVisible(hwnd)) InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_TRAYICON:
        if (lp == WM_LBUTTONUP) toggle_window_visibility();
        else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) show_tray_menu();
        else if (lp == NIN_BALLOONUSERCLICK && g_app.upd.status == UPD_AVAILABLE) {
            g_app.upd.show_modal = 1; resize_window_to_state(); compute_layout();
            ShowWindow(hwnd, SW_SHOW); ShowWindow(hwnd, SW_RESTORE); SetForegroundWindow(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) { g_app.power_display_off = 0; rearm_after_wake(); }
        else if (wp == PBT_POWERSETTINGCHANGE && lp != 0) {
            POWERBROADCAST_SETTING *pbs = (POWERBROADCAST_SETTING *)lp;
            if (IsEqualGUID(&pbs->PowerSetting, &kGUID_CONSOLE_DISPLAY_STATE) && pbs->DataLength >= sizeof(DWORD)) {
                DWORD st = *(const DWORD *)pbs->Data;
                if (st == 0) g_app.power_display_off = 1;
                else if (g_app.power_display_off) { g_app.power_display_off = 0; rearm_after_wake(); }
            }
        }
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDM_EXIT) { g_app.exiting = 1; DestroyWindow(hwnd); return 0; }
        break;
    case WM_CLOSE:
        if (!g_app.exiting) { hide_to_tray(); return 0; }
        DestroyWindow(hwnd); return 0;
    case WM_DESTROY:
        save_settings();
        KillTimer(hwnd, TIMER_AUTOUPD_ID);
        apply_hotkeys(0);
        g_app.mode = MODE_OFF;
        sync_raw_input_registration();
        set_frame_timer(0);
        audio_stop();
        ambient_stop();
        ec_close();
        if (g_app.power_notify) { UnregisterPowerSettingNotification(g_app.power_notify); g_app.power_notify = NULL; }
        if (g_app.osd_hwnd) { DestroyWindow(g_app.osd_hwnd); g_app.osd_hwnd = NULL; }
        remove_tray_icon();
        free_fonts();
        unload_embedded_fonts();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE hprev, LPWSTR cmdline, int show) {
    WNDCLASSEXW wc; RECT wr; int win_w, win_h, start_tray = 0; MSG msg; HRESULT co_hr;
    (void)hprev; (void)show;
    if (cmdline && wcsstr(cmdline, L"--tray") != NULL) start_tray = 1;
    SetProcessDPIAware();
    g_app.mutex = CreateMutexW(NULL, TRUE, MUTEX_NAME);
    if (g_app.mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND ex = FindWindowW(APP_CLASS, NULL);
        if (ex) { ShowWindow(ex, SW_SHOW); ShowWindow(ex, SW_RESTORE); SetForegroundWindow(ex); }
        CloseHandle(g_app.mutex); return 0;
    }
    co_hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    QueryPerformanceFrequency(&g_app.qpc_freq);
    { HDC hdc = GetDC(NULL); g_app.dpi = hdc ? (UINT)GetDeviceCaps(hdc, LOGPIXELSX) : 96; if (hdc) ReleaseDC(NULL, hdc); if (g_app.dpi < 96) g_app.dpi = 96; }
    g_app.hinst = hinst;
    init_paths(); load_settings(); ec_init();

    ZeroMemory(&wc, sizeof(wc)); wc.cbSize = sizeof(wc); wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst; wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = APP_CLASS; wc.style = CS_HREDRAW | CS_VREDRAW;
    if (!RegisterClassExW(&wc)) { if (SUCCEEDED(co_hr)) CoUninitialize(); if (g_app.mutex) CloseHandle(g_app.mutex); return 1; }

    SetRect(&wr, 0, 0, S(WIN_W), S(cur_win_h()));
    AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
    win_w = wr.right - wr.left; win_h = wr.bottom - wr.top;
    g_app.hwnd = CreateWindowExW(0, APP_CLASS, APP_TITLE,
                                 WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                 (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2,
                                 (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2,
                                 win_w, win_h, NULL, NULL, hinst, NULL);
    if (!g_app.hwnd) { ec_close(); if (SUCCEEDED(co_hr)) CoUninitialize(); if (g_app.mutex) CloseHandle(g_app.mutex); return 1; }

    apply_mode(g_app.mode, 0);
    if (start_tray) { ShowWindow(g_app.hwnd, SW_HIDE); trim_memory(); }
    else { ShowWindow(g_app.hwnd, SW_SHOW); UpdateWindow(g_app.hwnd); }

    while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (SUCCEEDED(co_hr)) CoUninitialize();
    if (g_app.mutex) { ReleaseMutex(g_app.mutex); CloseHandle(g_app.mutex); }
    return (int)msg.wParam;
}
