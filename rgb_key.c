/*
 * Acer Aspire 7 Pro (A715-59G / Kelilu_RTH) - Lightweight RGB Keyboard Controller v1.7.2
 *
 * Pure C + native Win32 API (-mwindows, single exe, zero external frameworks).
 *
 * Safety invariants:
 *   - Read-only on OEM Control Center files, services, and registry.
 *   - ZERO persistent/EEPROM/Flash writes to EC/AppSettings (only live 0x67).
 *   - Volatile gate ON:   {0x07,0x10,0x01,0xE0}, {0xBF,0x00,0x00,0xF4}
 *   - Volatile RGB frame: {g/2, r/2, b/2, 0xF0} (KBType==0x06, delta-checked, ~28.6 Hz)
 *   - Volatile LED OFF:   {0,0,0,0xF4}, {oem_g2,oem_r2,oem_b2,0xF0}, {0x07,0x10,0x01,0xE0}
 *   - LED Thermal Care:   proportional RGB power budget + ambient white guard + soft-dim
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

#define APP_VERSION         L"1.7.2"
#define APP_VER_MAJOR       1
#define APP_VER_MINOR       7
#define APP_VER_PATCH       2

#define IDI_APPICON         101
#define IDR_FONT_REGULAR    203
#define IDR_FONT_SEMIBOLD   204

#define APP_CLASS           L"AcerAspire7Pro_RGBKey_Wnd"
#define OSD_CLASS           L"AcerAspire7Pro_RGBKey_OSD"
#define APP_TITLE           L"Aspire 7 RGB"
#define MUTEX_NAME          L"Local\\AcerAspire7Pro_RGBKey_Mutex"
#define RUN_KEY_PATH        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VAL_NAME        L"Aspire7ProRGB"
#define DCHU_DLL_PATH       L"C:\\Program Files (x86)\\ControlCenter\\InsydeDCHU.dll"

#define UPD_HOST            L"github.com"
#define UPD_LATEST_PATH     L"/lghtnglly/aspire7-pro-rgb/releases/latest"
#define UPD_RAW_HOST        L"raw.githubusercontent.com"
#define UPD_CHANGELOG_PATH  L"/lghtnglly/aspire7-pro-rgb/main/CHANGELOG.md"
#define UPD_API_HOST        L"api.github.com"
#define UPD_API_PATH        L"/repos/lghtnglly/aspire7-pro-rgb/releases/latest"
#define UPD_UA              L"Aspire7ProRGB/1.7.2"
#define UPD_ALLOWED_PREFIX  "https://github.com/lghtnglly/aspire7-pro-rgb/releases/download/"

#define CMD_GET_KB_INFO     13
#define CMD_RGB_LIVE        0x67
#define TIMER_FRAME_ID      1
#define TIMER_AUTOUPD_ID    2
#define TIMER_OSD_HOLD_ID   3
#define TIMER_OSD_FADE_ID   4
#define FRAME_MS            35
#define OSD_HOLD_MS         1500
#define OSD_FADE_MS         25
#define OSD_W               248
#define OSD_H               58
#define FN_SYNC_MS          500
#define SOFT_DIM_AFTER_MS   600000ULL /* 10 min continuous high-power output */
#define FADE_OUT_OFF_S      1.5f
#define FADE_OUT_DIM_S      1.0f
#define FADE_IN_S           0.35f
#define HK_BASE_ID          10

enum {
    HK_BRIGHT_UP = 0,
    HK_BRIGHT_DOWN,
    HK_COLOR_NEXT,
    HK_COLOR_PREV,
    HK_MODE_NEXT,
    HK_MODE_PREV,
    HK_TOGGLE_OFF,
    HK_COUNT
};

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

/* Quiet graphite neutral ramp (/unslop). */
#define COL_BG              RGB(20, 20, 22)    /* #141416 */
#define COL_CARD            RGB(28, 28, 32)    /* #1C1C20 */
#define COL_HOVER           RGB(38, 38, 44)    /* #26262C */
#define COL_BORDER          RGB(46, 46, 54)    /* #2E2E36 */
#define COL_TEXT            RGB(242, 242, 245) /* #F2F2F5 */
#define COL_SECONDARY       RGB(158, 158, 168) /* #9E9EA8 */
#define COL_MUTED           RGB(110, 110, 120) /* #6E6E78 */
#define COL_TRACK           RGB(44, 44, 52)
#define COL_EXIT_HOVER      RGB(54, 34, 38)
#define COL_EXIT_BORDER     RGB(112, 58, 66)

/* Base client dimensions at 96 DPI. */
#define WIN_W               360
#define WIN_H_BASE          636
#define WIN_H_CONTROL       410
#define WIN_H_UPDATE        468
#define RAINBOW_EXTRA_H     42
#define PICKER_EXTRA_H      72
#define SLOT_COUNT          6

/* Ambient sampling grid (16x9). */
#define AMB_W               16
#define AMB_H               9

enum {
    TAB_CONTROL  = 0,
    TAB_SETTINGS = 1
};

enum {
    MODE_OFF     = 0,
    MODE_BREATHE = 1,
    MODE_MUSIC   = 2,
    MODE_RAINBOW = 3,
    MODE_AMBIENT = 4,
    MODE_STATIC  = 5
};

enum {
    IDLE_DISABLED = 0,
    IDLE_DIM      = 1,
    IDLE_OFF      = 2
};

enum {
    IDLE_STATE_ACTIVE = 0,
    IDLE_STATE_DIMMED = 1,
    IDLE_STATE_OFF    = 2
};

enum {
    THERMAL_ECO      = 0,
    THERMAL_BALANCED = 1,
    THERMAL_FULL     = 2
};

enum {
    UPD_IDLE      = 0,
    UPD_CHECKING  = 1,
    UPD_UPTODATE  = 2,
    UPD_AVAILABLE = 3,
    UPD_ERROR     = 4,
    UPD_DOWNLOAD  = 5
};

enum {
    LANG_EN = 0,
    LANG_ID = 1
};

enum {
    STR_TAB_CONTROL = 0,
    STR_TAB_SETTINGS,
    STR_MODE,
    STR_MODE_STATIC,
    STR_MODE_BREATHE,
    STR_MODE_RAINBOW,
    STR_MODE_MUSIC,
    STR_MODE_AMBIENT,
    STR_MODE_OFF,
    STR_HINT_STATIC,
    STR_HINT_BREATHE,
    STR_HINT_RAINBOW,
    STR_HINT_MUSIC,
    STR_HINT_AMBIENT,
    STR_HINT_OFF,
    STR_ST_STATIC,
    STR_ST_BREATHE,
    STR_ST_RAINBOW,
    STR_ST_MUSIC,
    STR_ST_AUDIO_WAIT,
    STR_ST_AMBIENT,
    STR_ST_OFF,
    STR_ST_FN_SYNC,
    STR_ST_FADING,
    STR_ST_DIMMED,
    STR_ST_ASLEEP,
    STR_ST_KB_UNAVAIL,
    STR_COLOR,
    STR_AUTO,
    STR_EDIT,
    STR_RESET,
    STR_HUE,
    STR_SATURATION,
    STR_OFF_RESUME,
    STR_SLIDER_BRIGHT,
    STR_SLIDER_BREATHE,
    STR_SLIDER_SPEED,
    STR_SLIDER_MUSIC,
    STR_SLIDER_SMOOTH,
    STR_IDLE_TITLE,
    STR_IDLE_DESC,
    STR_IDLE_DIS,
    STR_IDLE_DIM,
    STR_IDLE_OFF,
    STR_WAIT_TIME,
    STR_THERMAL_TITLE,
    STR_THERMAL_ECO,
    STR_THERMAL_BAL,
    STR_THERMAL_FULL,
    STR_THERMAL_DESC_ECO,
    STR_THERMAL_DESC_BAL,
    STR_THERMAL_DESC_FULL,
    STR_LANG_TITLE,
    STR_STARTUP,
    STR_OSD,
    STR_HOTKEYS_TITLE,
    STR_HOTKEYS_BRIGHT,
    STR_HOTKEYS_COLOR,
    STR_HOTKEYS_MODE,
    STR_HOTKEYS_OFF,
    STR_HOTKEYS_PRESS,
    STR_HOTKEYS_BUSY,
    STR_UPDATES,
    STR_CHECK_NOW,
    STR_CHECKING,
    STR_UP_TO_DATE,
    STR_OFFLINE,
    STR_RATE_LIMITED,
    STR_DL_START,
    STR_DL_FAIL,
    STR_UPD_AVAIL_FMT,
    STR_UPD_CUR_FMT,
    STR_UPD_WHATS_NEW,
    STR_UPD_NOTES_FALLBACK,
    STR_UPD_LATER,
    STR_UPD_NOW,
    STR_UPD_DOWNLOADING,
    STR_UPD_BALLOON_TITLE,
    STR_UPD_BALLOON_FMT,
    STR_FOOTER_HIDE,
    STR_CREDIT,
    STR_OPEN,
    STR_EXIT,
    STR_COUNT
};

static const WCHAR *kStr[STR_COUNT][2] = {
    { L"Control",                                     L"Kontrol" },
    { L"Settings",                                    L"Pengaturan" },
    { L"Mode",                                        L"Mode" },
    { L"Static",                                      L"Statis" },
    { L"Slow Breathe",                                L"Napas Lambat" },
    { L"Slow Rainbow",                                L"Pelangi Lambat" },
    { L"Music Sync",                                  L"Sinkronisasi Musik" },
    { L"Screen Ambient",                              L"Ambien Layar" },
    { L"Off",                                         L"Mati" },
    { L"Steady single color",                         L"Satu warna tetap" },
    { L"Calm fade in and out",                        L"Memudar masuk dan keluar secara halus" },
    { L"Gradual full-color transition",               L"Peralihan warna penuh secara bertahap" },
    { L"Pulses smoothly with system audio",           L"Berdenyut halus mengikuti audio sistem" },
    { L"Matches the color on your screen",            L"Menyesuaikan warna pada layar Anda" },
    { L"Backlight off with near-zero resource use",   L"Lampu mati dengan penggunaan daya minimal" },
    { L"Static",                                      L"Statis" },
    { L"Breathing",                                   L"Bernapas" },
    { L"Color cycle",                                 L"Siklus warna" },
    { L"Listening",                                   L"Mendengarkan" },
    { L"Waiting for audio",                           L"Menunggu audio" },
    { L"Matching screen",                             L"Menyesuaikan layar" },
    { L"Backlight off",                               L"Lampu mati" },
    { L"Using Fn + *",                                L"Menggunakan Fn + *" },
    { L"Fading off",                                  L"Memudar mati" },
    { L"Dimmed",                                      L"Redup" },
    { L"Asleep",                                      L"Siaga" },
    { L"Keyboard unavailable",                        L"Papan ketik tidak tersedia" },
    { L"Color",                                       L"Warna" },
    { L"Auto",                                        L"Otomatis" },
    { L"Edit",                                        L"Ubah" },
    { L"Reset",                                       L"Atur Ulang" },
    { L"Hue",                                         L"Rona" },
    { L"Saturation",                                  L"Saturasi" },
    { L"Press Fn + * or select a mode to resume",     L"Tekan Fn + * atau pilih mode untuk melanjutkan" },
    { L"Brightness",                                  L"Kecerahan" },
    { L"Breathe cycle",                               L"Siklus napas" },
    { L"Cycle speed",                                 L"Kecepatan siklus" },
    { L"Music sensitivity",                           L"Sensitivitas musik" },
    { L"Smoothing",                                   L"Kehalusan" },
    { L"Idle backlight",                              L"Lampu saat tidak aktif" },
    { L"Fades after keyboard inactivity (Music and Ambient stay on)",
                                                      L"Memudar saat papan ketik diam (Musik dan Ambien tetap aktif)" },
    { L"Disabled",                                    L"Nonaktif" },
    { L"Auto-Dim",                                    L"Redup Otomatis" },
    { L"Auto-Off",                                    L"Mati Otomatis" },
    { L"Wait time",                                   L"Waktu tunggu" },
    { L"LED thermal care",                            L"Perlindungan suhu LED" },
    { L"Eco",                                         L"Hemat" },
    { L"Balanced",                                    L"Seimbang" },
    { L"Full",                                        L"Penuh" },
    { L"Softer brightness to keep keys coolest",      L"Kecerahan lebih lembut agar tombol tetap sejuk" },
    { L"Limits bright heat while keeping pure red vivid",
                                                      L"Membatasi panas warna terang sambil menjaga merah tetap tegas" },
    { L"Higher brightness with gentle dim after 10 min",
                                                      L"Kecerahan lebih tinggi dengan peredupan lembut setelah 10 menit" },
    { L"Language",                                    L"Bahasa" },
    { L"Start with Windows",                          L"Mulai bersama Windows" },
    { L"On-screen display",                           L"Tampilan layar (OSD)" },
    { L"Keyboard shortcuts",                          L"Pintasan papan ketik" },
    { L"Brightness",                                  L"Kecerahan" },
    { L"Color",                                       L"Warna" },
    { L"Mode",                                        L"Mode" },
    { L"Toggle Off",                                  L"Mati / Nyala" },
    { L"Press keys...",                               L"Tekan tombol..." },
    { L"Shortcut conflict",                           L"Konflik pintasan" },
    { L"Updates",                                     L"Pembaruan" },
    { L"Check now",                                   L"Periksa sekarang" },
    { L"Checking...",                                 L"Memeriksa..." },
    { L"Up to date",                                  L"Versi terbaru" },
    { L"Offline",                                     L"Luring" },
    { L"Rate limited",                                L"Batas permintaan" },
    { L"Downloading update...",                       L"Mengunduh pembaruan..." },
    { L"Download failed",                             L"Unduhan gagal" },
    { L"Update available (%ls)",                      L"Pembaruan tersedia (%ls)" },
    { L"Current version: v" APP_VERSION,              L"Versi saat ini: v" APP_VERSION },
    { L"What is new",                                 L"Pembaruan terbaru" },
    { L"Performance and stability improvements.",     L"Peningkatan kinerja dan stabilitas." },
    { L"Later",                                       L"Nanti" },
    { L"Update now",                                  L"Perbarui sekarang" },
    { L"Downloading...",                              L"Mengunduh..." },
    { L"Update available",                            L"Pembaruan tersedia" },
    { L"Version %ls is ready to install",             L"Versi %ls siap dipasang" },
    { L"Close hides to tray",                         L"Tutup akan menyembunyikan ke baki sistem" },
    { L"Aspire 7 Pro RGB v" APP_VERSION L" \u00B7 Created by lghtnglly",
                                                      L"Aspire 7 Pro RGB v" APP_VERSION L" \u00B7 Dibuat oleh lghtnglly" },
    { L"Open",                                        L"Buka" },
    { L"Exit",                                        L"Keluar" }
};

enum {
    HIT_NONE = 0,
    HIT_TAB_CONTROL,
    HIT_TAB_SETTINGS,
    HIT_MODE_STATIC,
    HIT_MODE_MUSIC,
    HIT_MODE_BREATHE,
    HIT_MODE_RAINBOW,
    HIT_MODE_AMBIENT,
    HIT_MODE_OFF,
    HIT_SWATCH_0,
    HIT_SWATCH_1,
    HIT_SWATCH_2,
    HIT_SWATCH_3,
    HIT_SWATCH_4,
    HIT_SWATCH_5,
    HIT_CUSTOM,
    HIT_RESET_SLOTS,
    HIT_PICKER_HUE,
    HIT_PICKER_SAT,
    HIT_SLIDER_CTX,
    HIT_SLIDER_RAINBOW_BRIGHT,
    HIT_IDLE_DIS,
    HIT_IDLE_DIM,
    HIT_IDLE_OFF,
    HIT_IDLE_MINUS,
    HIT_IDLE_PLUS,
    HIT_SLIDER_IDLE,
    HIT_THERMAL_ECO,
    HIT_THERMAL_BAL,
    HIT_THERMAL_FULL,
    HIT_LANG_EN,
    HIT_LANG_ID,
    HIT_TOGGLE_STARTUP,
    HIT_TOGGLE_OSD,
    HIT_TOGGLE_HOTKEY,
    HIT_HK_RESET,
    HIT_HK_0,
    HIT_HK_1,
    HIT_HK_2,
    HIT_HK_3,
    HIT_HK_4,
    HIT_HK_5,
    HIT_HK_6,
    HIT_TOGGLE_AUTOUPD,
    HIT_CHECK_UPDATE,
    HIT_UPD_NOW,
    HIT_UPD_LATER,
    HIT_EXIT,
    HIT_MAX
};

typedef int (*PFN_GetDCHU_Data_Buffer)(int command, unsigned char *buffer);
typedef int (*PFN_SetDCHU_Data)(int command, unsigned char *buffer, int length);
typedef int (*PFN_ReadAppSettings)(int page, int offset, int length, unsigned char *buffer);

/* 6 maximally contrasting LED colors, ordered so Ctrl+Alt+C always jumps dramatically. */
static const COLORREF kDefaultSlots[SLOT_COUNT] = {
    RGB(255,   0,   0), /* 0 #FF0000 Red    */
    RGB(  0,  43, 255), /* 1 #002BFF Blue   */
    RGB(255, 230,   0), /* 2 #FFE600 Yellow */
    RGB(157,   0, 255), /* 3 #9D00FF Purple */
    RGB(  0, 255,   0), /* 4 #00FF00 Green  */
    RGB(  0, 229, 255)  /* 5 #00E5FF Cyan   */
};

/* Discrete stops for idle timeout: 1..10 (1s), 15..60 (5s), 75..300 (15s). */
static const int kIdleStops[] = {
     1,  2,  3,  4,  5,  6,  7,  8,  9, 10,
    15, 20, 25, 30, 35, 40, 45, 50, 55, 60,
    75, 90, 105, 120, 135, 150, 165, 180,
    195, 210, 225, 240, 255, 270, 285, 300
};
#define IDLE_STOP_COUNT ((int)(sizeof(kIdleStops) / sizeof(kIdleStops[0])))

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
    UINT mod;
    UINT vk;
} HotkeyBind;

static const HotkeyBind kDefaultHotkeys[HK_COUNT] = {
    { MOD_ALT | MOD_SHIFT,     VK_UP    }, /* Brightness +   */
    { MOD_ALT | MOD_SHIFT,     VK_DOWN  }, /* Brightness -   */
    { MOD_ALT | MOD_SHIFT,     VK_RIGHT }, /* Next color     */
    { MOD_ALT | MOD_SHIFT,     VK_LEFT  }, /* Previous color */
    { MOD_CONTROL | MOD_ALT,   VK_RIGHT }, /* Next mode      */
    { MOD_CONTROL | MOD_ALT,   VK_LEFT  }, /* Previous mode  */
    { MOD_CONTROL | MOD_ALT,   VK_DOWN  }  /* Toggle Off     */
};

typedef struct {
    HMODULE dll;
    PFN_GetDCHU_Data_Buffer fn_get_buf;
    PFN_SetDCHU_Data fn_set;
    PFN_ReadAppSettings fn_read_cfg;
    int kb_type;
    int halve_7bit;
    int has_prev;
    unsigned char prev[3];
    unsigned char cur_r, cur_g, cur_b;
    unsigned char oem_r, oem_g, oem_b;
    /* Thermal soft-dim tracker */
    ULONGLONG high_power_since;
    float soft_dim_mult;
    /* Fn + * sync baseline */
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
    UINT16 channels;
    UINT16 block_align;
    int is_float;
    int active;
    float lp_state;
    float lp_alpha;
    float peak;
    float env;
    ULONGLONG retry_after_ms;
} WasapiState;

typedef struct {
    HDC mem_dc;
    HBITMAP dib;
    HGDIOBJ old_bmp;
    DWORD *bits;
    int ready;
    float r, g, b;
    int tick_div;
} AmbientState;

typedef struct {
    volatile LONG busy;
    int status;         /* UPD_* */
    int manual_check;
    int show_modal;
    int maj, min, pat;
    WCHAR version[32];
    WCHAR notes[512];
    char dl_url[512];
    WCHAR status_msg[64];
    int dl_ok;
} UpdateState;

typedef struct {
    HWND hwnd;
    HWND osd_hwnd;
    int osd_alpha;
    HINSTANCE hinst;
    HANDLE mutex;
    HPOWERNOTIFY power_notify;
    HICON tray_icon;
    HICON win_icon_big;
    int uses_res_icon;
    HANDLE font_res[2];
    int has_poppins;
    HFONT font_title;
    HFONT font_label;
    HFONT font_text;
    HFONT font_small;
    HFONT font_osd_title;
    HFONT font_osd_small;
    UINT dpi;
    int tray_added;
    int exiting;
    int timer_interval;
    int power_display_off;
    int tab;
    int picker_open;
    float picker_hue;   /* 0..360 */
    float picker_sat;   /* 0.30..1.00 */

    /* Persisted settings */
    int mode;
    int last_active_mode;
    int active_slot;
    COLORREF slots[SLOT_COUNT];
    unsigned char base_r, base_g, base_b;
    int breathe_ds;     /* 40..150 -> 4.0..15.0 s */
    int rainbow_s;      /* 15..60  -> 15..60 s    */
    int rainbow_bright; /* 5..100  -> 5..100%     */
    int music_sens;     /* 10..100 -> 10..100%    */
    int ambient_smooth; /* 10..100 -> 10..100%    */
    int ambient_bright; /* 5..100  -> 5..100%     */
    int static_bright;  /* 5..100  -> 5..100%     */
    int master_bright;  /* 5..100  -> global shortcut scale */
    int lang;           /* 0=English, 1=Bahasa Indonesia */
    int idle_mode;      /* 0=disabled, 1=dim, 2=off */
    int idle_sec;       /* 1..300 s */
    int thermal_mode;   /* 0=eco, 1=balanced, 2=full */
    int hotkey_enabled; /* 0/1 */
    int hotkey_active;
    HotkeyBind hk[HK_COUNT];
    int hk_ok[HK_COUNT];
    int recording_hk;   /* -1 when idle, else 0..HK_COUNT-1 */
    int auto_update;    /* 0/1 */
    int show_osd;       /* 0/1 */
    int startup_enabled;
    int settings_dirty;
    WCHAR ini_path[MAX_PATH];
    WCHAR exe_path[MAX_PATH];

    /* Timing & keyboard-only idle */
    LARGE_INTEGER qpc_freq;
    LARGE_INTEGER anim_start;
    LARGE_INTEGER last_tick_qpc;
    ULONGLONG last_kb_tick;
    int raw_input_on;
    int idle_state;
    float idle_fade;
    unsigned char last_preview_r, last_preview_g, last_preview_b;
    int preview_tick;

    /* Interaction */
    int hover_id;
    int drag_id;
    int tracking_mouse;
    RECT rc_ctrl[HIT_MAX];

    /* Subsystems */
    EcState ec;
    WasapiState audio;
    AmbientState ambient;
    UpdateState upd;
    const WCHAR *status_text;
} AppState;

static AppState g_app;

static const WCHAR *tr(int id) {
    int l = (g_app.lang == LANG_ID) ? LANG_ID : LANG_EN;
    if (id < 0 || id >= STR_COUNT) return L"";
    return kStr[id][l];
}

static int S(int px) {
    return MulDiv(px, (int)g_app.dpi, 96);
}

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float clamp_f(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void trim_memory(void) {
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
}

static int cur_win_h(void) {
    if (g_app.upd.show_modal) return WIN_H_UPDATE;
    if (g_app.tab == TAB_CONTROL) {
        int h = WIN_H_CONTROL;
        if (g_app.picker_open) h += PICKER_EXTRA_H;
        if (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT) h += RAINBOW_EXTRA_H;
        return h;
    }
    return WIN_H_BASE;
}

/* Perceptual gamma 2.2 brightness curve with 1/127 hardware floor when active. */
static double brightness_gain(int pct) {
    return pow((double)clamp_int(pct, 5, 100) / 100.0, 2.2);
}

static void scale_rgb_perceptual(unsigned char sr, unsigned char sg, unsigned char sb,
                                 int pct, double extra_fade,
                                 unsigned char *or_, unsigned char *og_, unsigned char *ob_) {
    double g = brightness_gain(pct) * extra_fade;
    int r = (int)lround((double)sr * g);
    int gg = (int)lround((double)sg * g);
    int b = (int)lround((double)sb * g);
    if (extra_fade > 0.05 && (sr > 0 || sg > 0 || sb > 0)) {
        int mx = r > gg ? (r > b ? r : b) : (gg > b ? gg : b);
        if (mx < 2) {
            if (sr >= sg && sr >= sb) r = 2;
            else if (sg >= sr && sg >= sb) gg = 2;
            else b = 2;
        }
    }
    *or_ = (unsigned char)clamp_int(r, 0, 255);
    *og_ = (unsigned char)clamp_int(gg, 0, 255);
    *ob_ = (unsigned char)clamp_int(b, 0, 255);
}

static int step_brightness_pct(int cur, int dir) {
    static const int kSteps[] = { 5, 10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100 };
    int count = (int)(sizeof(kSteps) / sizeof(kSteps[0]));
    int i, best = 0, best_diff = abs(kSteps[0] - cur);
    for (i = 1; i < count; i++) {
        int d = abs(kSteps[i] - cur);
        if (d < best_diff) { best_diff = d; best = i; }
    }
    return kSteps[clamp_int(best + dir, 0, count - 1)];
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

/* ---------- Color math ---------- */

static void hsv_to_rgb_f(float h, float s, float v, float *out_r, float *out_g, float *out_b) {
    float c, x, m, r = 0, g = 0, b = 0, h6;
    int sector;

    h = fmodf(h, 360.0f);
    if (h < 0.0f) h += 360.0f;
    c = v * s;
    h6 = h / 60.0f;
    sector = (int)floorf(h6);
    x = c * (1.0f - fabsf(fmodf(h6, 2.0f) - 1.0f));
    m = v - c;

    switch (sector) {
    case 0: r = c; g = x; b = 0; break;
    case 1: r = x; g = c; b = 0; break;
    case 2: r = 0; g = c; b = x; break;
    case 3: r = 0; g = x; b = c; break;
    case 4: r = x; g = 0; b = c; break;
    default: r = c; g = 0; b = x; break;
    }

    *out_r = r + m;
    *out_g = g + m;
    *out_b = b + m;
}

static void rgb_to_hsv_f(float r, float g, float b, float *h, float *s, float *v) {
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn;

    *v = mx;
    *s = (mx > 1e-5f) ? (d / mx) : 0.0f;
    if (d < 1e-5f) {
        *h = 0.0f;
    } else if (mx == r) {
        *h = 60.0f * fmodf((g - b) / d, 6.0f);
    } else if (mx == g) {
        *h = 60.0f * ((b - r) / d + 2.0f);
    } else {
        *h = 60.0f * ((r - g) / d + 4.0f);
    }
    if (*h < 0.0f) *h += 360.0f;
}

static void sync_picker_from_base(void) {
    float h, s, v;
    rgb_to_hsv_f((float)g_app.base_r / 255.0f,
                 (float)g_app.base_g / 255.0f,
                 (float)g_app.base_b / 255.0f, &h, &s, &v);
    g_app.picker_hue = h;
    g_app.picker_sat = clamp_f(s, 0.30f, 1.00f);
}

/* ---------- EC volatile controller + Thermal Care ---------- */

static void ec_read_oem_color(void) {
    unsigned char oem[3] = { 0, 0, 0 };
    if (g_app.ec.fn_read_cfg &&
        g_app.ec.fn_read_cfg(2, 0x51, 3, oem) != 0 &&
        (oem[0] != 0 || oem[1] != 0 || oem[2] != 0)) {
        g_app.ec.oem_r = oem[0];
        g_app.ec.oem_g = oem[1];
        g_app.ec.oem_b = oem[2];
    } else if (g_app.ec.oem_r == 0 && g_app.ec.oem_g == 0 && g_app.ec.oem_b == 0) {
        g_app.ec.oem_r = 0;
        g_app.ec.oem_g = 0;
        g_app.ec.oem_b = 200;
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
    if (r == 0 && ((g == 0xFE && b == 0x81) || (g == 0xFF && b == 0x7F))) {
        b = 0x46;
    }
    if (g_app.ec.halve_7bit) {
        r = (unsigned char)(r / 2);
        g = (unsigned char)(g / 2);
        b = (unsigned char)(b / 2);
    }
    out[0] = g;
    out[1] = r;
    out[2] = b;
    out[3] = 0xF0;
}

static void ec_apply_thermal(unsigned char *r, unsigned char *g, unsigned char *b) {
    float rf = (float)(*r);
    float gf = (float)(*g);
    float bf = (float)(*b);
    float max_sum, peak_scale, sum;
    ULONGLONG now;

    if (g_app.thermal_mode == THERMAL_ECO) {
        max_sum = 300.0f;
        peak_scale = 0.70f;
    } else if (g_app.thermal_mode == THERMAL_FULL) {
        max_sum = 580.0f;
        peak_scale = 1.00f;
    } else {
        max_sum = 400.0f;
        peak_scale = 1.00f;
    }

    rf *= peak_scale;
    gf *= peak_scale;
    bf *= peak_scale;

    sum = rf + gf + bf;
    if (sum > max_sum && sum > 1.0f) {
        float sc = max_sum / sum;
        rf *= sc;
        gf *= sc;
        bf *= sc;
        sum = max_sum;
    }

    /* Thermal soft-dim after 10 min continuous high-power output (> 320 RGB sum). */
    now = GetTickCount64();
    if (sum > 320.0f) {
        if (g_app.ec.high_power_since == 0) {
            g_app.ec.high_power_since = now;
        } else if ((now - g_app.ec.high_power_since) >= SOFT_DIM_AFTER_MS) {
            g_app.ec.soft_dim_mult += (0.85f - g_app.ec.soft_dim_mult) * 0.02f;
        }
    } else {
        g_app.ec.high_power_since = 0;
        if (g_app.ec.soft_dim_mult < 0.999f) {
            g_app.ec.soft_dim_mult += (1.0f - g_app.ec.soft_dim_mult) * 0.05f;
            if (g_app.ec.soft_dim_mult > 0.995f) g_app.ec.soft_dim_mult = 1.0f;
        }
    }

    rf *= g_app.ec.soft_dim_mult;
    gf *= g_app.ec.soft_dim_mult;
    bf *= g_app.ec.soft_dim_mult;

    *r = (unsigned char)clamp_int((int)lroundf(rf), 0, 255);
    *g = (unsigned char)clamp_int((int)lroundf(gf), 0, 255);
    *b = (unsigned char)clamp_int((int)lroundf(bf), 0, 255);
}

static void ec_init(void) {
    unsigned char info[256] = {0};

    g_app.ec.oem_r = 0;
    g_app.ec.oem_g = 0;
    g_app.ec.oem_b = 200;
    g_app.ec.soft_dim_mult = 1.0f;

    g_app.ec.dll = LoadLibraryW(DCHU_DLL_PATH);
    if (!g_app.ec.dll) return;

    g_app.ec.fn_get_buf = (PFN_GetDCHU_Data_Buffer)(void *)GetProcAddress(
        g_app.ec.dll, "GetDCHU_Data_Buffer");
    g_app.ec.fn_set = (PFN_SetDCHU_Data)(void *)GetProcAddress(
        g_app.ec.dll, "SetDCHU_Data");
    g_app.ec.fn_read_cfg = (PFN_ReadAppSettings)(void *)GetProcAddress(
        g_app.ec.dll, "ReadAppSettings");

    if (!g_app.ec.fn_set) {
        FreeLibrary(g_app.ec.dll);
        g_app.ec.dll = NULL;
        g_app.ec.fn_get_buf = NULL;
        g_app.ec.fn_read_cfg = NULL;
        return;
    }

    g_app.ec.kb_type = 0x06;
    if (g_app.ec.fn_get_buf && g_app.ec.fn_get_buf(CMD_GET_KB_INFO, info) != 0) {
        g_app.ec.kb_type = info[0x0F];
    }
    g_app.ec.halve_7bit = (g_app.ec.kb_type == 0x06 || g_app.ec.kb_type == 0x16);
    ec_read_oem_color();
}

static void ec_gate_on(void) {
    unsigned char gate_on[4] = { 0x07, 0x10, 0x01, 0xE0 };
    unsigned char br_on[4]   = { 0xBF, 0x00, 0x00, 0xF4 };
    if (!g_app.ec.fn_set) return;
    g_app.ec.fn_set(CMD_RGB_LIVE, gate_on, 4);
    g_app.ec.fn_set(CMD_RGB_LIVE, br_on, 4);
    g_app.ec.has_prev = 0;
    ec_record_fn_bright();
}

static void ec_send_rgb(unsigned char r, unsigned char g, unsigned char b, int force) {
    unsigned char buf[4];

    ec_apply_thermal(&r, &g, &b);

    g_app.ec.cur_r = r;
    g_app.ec.cur_g = g;
    g_app.ec.cur_b = b;
    if (!g_app.ec.fn_set) return;

    ec_pack_rgb(r, g, b, buf);

    if (!force && g_app.ec.has_prev &&
        g_app.ec.prev[0] == buf[0] &&
        g_app.ec.prev[1] == buf[1] &&
        g_app.ec.prev[2] == buf[2]) {
        return;
    }

    g_app.ec.fn_set(CMD_RGB_LIVE, buf, 4);
    g_app.ec.prev[0] = buf[0];
    g_app.ec.prev[1] = buf[1];
    g_app.ec.prev[2] = buf[2];
    g_app.ec.has_prev = 1;
}

static void ec_led_off(void) {
    unsigned char br_off[4]  = { 0x00, 0x00, 0x00, 0xF4 };
    unsigned char rgb_oem[4];
    unsigned char gate_on[4] = { 0x07, 0x10, 0x01, 0xE0 };

    g_app.ec.cur_r = 0;
    g_app.ec.cur_g = 0;
    g_app.ec.cur_b = 0;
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
        FreeLibrary(g_app.ec.dll);
        g_app.ec.dll = NULL;
        g_app.ec.fn_get_buf = NULL;
        g_app.ec.fn_set = NULL;
        g_app.ec.fn_read_cfg = NULL;
    }
}

/* ---------- WASAPI loopback ---------- */

static void audio_stop(void) {
    if (g_app.audio.client && g_app.audio.active) {
        IAudioClient_Stop(g_app.audio.client);
    }
    if (g_app.audio.capture) {
        IAudioCaptureClient_Release(g_app.audio.capture);
        g_app.audio.capture = NULL;
    }
    if (g_app.audio.client) {
        IAudioClient_Release(g_app.audio.client);
        g_app.audio.client = NULL;
    }
    if (g_app.audio.device) {
        IMMDevice_Release(g_app.audio.device);
        g_app.audio.device = NULL;
    }
    if (g_app.audio.enumerator) {
        IMMDeviceEnumerator_Release(g_app.audio.enumerator);
        g_app.audio.enumerator = NULL;
    }
    g_app.audio.active = 0;
    g_app.audio.lp_state = 0.0f;
    g_app.audio.peak = 0.03f;
    g_app.audio.env = 0.0f;
}

static int audio_start(void) {
    HRESULT hr;
    WAVEFORMATEX *pwfx = NULL;
    REFERENCE_TIME buf_dur = 2000000;
    int ok = 0, format_ok = 0;
    double w;

    audio_stop();

    hr = CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                          &kIID_IMMDeviceEnumerator, (void **)&g_app.audio.enumerator);
    if (FAILED(hr)) goto fail;

    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(
        g_app.audio.enumerator, eRender, eConsole, &g_app.audio.device);
    if (FAILED(hr)) goto fail;

    hr = IMMDevice_Activate(g_app.audio.device, &kIID_IAudioClient, CLSCTX_ALL,
                            NULL, (void **)&g_app.audio.client);
    if (FAILED(hr)) goto fail;

    hr = IAudioClient_GetMixFormat(g_app.audio.client, &pwfx);
    if (FAILED(hr) || !pwfx) goto fail;

    if (pwfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && pwfx->wBitsPerSample == 32) {
        g_app.audio.is_float = 1;
        format_ok = 1;
    } else if (pwfx->wFormatTag == WAVE_FORMAT_PCM && pwfx->wBitsPerSample == 16) {
        g_app.audio.is_float = 0;
        format_ok = 1;
    } else if (pwfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && pwfx->cbSize >= 22) {
        WAVEFORMATEXTENSIBLE *ext = (WAVEFORMATEXTENSIBLE *)pwfx;
        if (IsEqualGUID(&ext->SubFormat, &kSubType_IEEE_FLOAT) && pwfx->wBitsPerSample == 32) {
            g_app.audio.is_float = 1;
            format_ok = 1;
        } else if (IsEqualGUID(&ext->SubFormat, &kSubType_PCM) && pwfx->wBitsPerSample == 16) {
            g_app.audio.is_float = 0;
            format_ok = 1;
        }
    }

    if (!format_ok || pwfx->nChannels == 0 || pwfx->nSamplesPerSec == 0) goto fail;

    g_app.audio.sample_rate = pwfx->nSamplesPerSec;
    g_app.audio.channels = pwfx->nChannels;
    g_app.audio.block_align = pwfx->nBlockAlign;

    w = (2.0 * M_PI * 160.0) / (double)g_app.audio.sample_rate;
    g_app.audio.lp_alpha = (float)(w / (1.0 + w));
    g_app.audio.lp_state = 0.0f;
    g_app.audio.peak = 0.03f;
    g_app.audio.env = 0.0f;

    hr = IAudioClient_Initialize(g_app.audio.client, AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_LOOPBACK, buf_dur, 0, pwfx, NULL);
    if (FAILED(hr)) goto fail;

    hr = IAudioClient_GetService(g_app.audio.client, &kIID_IAudioCaptureClient,
                                 (void **)&g_app.audio.capture);
    if (FAILED(hr)) goto fail;

    hr = IAudioClient_Start(g_app.audio.client);
    if (FAILED(hr)) goto fail;

    g_app.audio.active = 1;
    g_app.audio.retry_after_ms = 0;
    ok = 1;

fail:
    if (pwfx) CoTaskMemFree(pwfx);
    if (!ok) {
        audio_stop();
        g_app.audio.retry_after_ms = GetTickCount64() + 1500;
    }
    return ok;
}

static float audio_poll_level(void) {
    UINT32 packet_len = 0;
    double sum_sq = 0.0;
    UINT64 total_frames = 0;
    float rms = 0.0f, gain, target, atk_rel;
    HRESULT hr;

    if (!g_app.audio.active) {
        if (GetTickCount64() >= g_app.audio.retry_after_ms) audio_start();
        if (!g_app.audio.active) {
            g_app.status_text = tr(STR_ST_AUDIO_WAIT);
            g_app.audio.env *= 0.80f;
            return powf(g_app.audio.env, 1.8f);
        }
    }

    g_app.status_text = tr(STR_ST_MUSIC);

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
            float lp = g_app.audio.lp_state;
            float alpha = g_app.audio.lp_alpha;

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

    if (rms > g_app.audio.peak) {
        g_app.audio.peak = rms;
    } else {
        g_app.audio.peak *= 0.992f;
        if (g_app.audio.peak < 0.025f) g_app.audio.peak = 0.025f;
    }

    if (rms < 0.002f) {
        target = 0.0f;
    } else {
        gain = 0.45f + ((float)g_app.music_sens / 100.0f) * 2.15f;
        target = (rms / g_app.audio.peak) * gain;
        if (target > 1.0f) target = 1.0f;
    }

    atk_rel = (target > g_app.audio.env) ? 0.65f : 0.18f;
    g_app.audio.env += (target - g_app.audio.env) * atk_rel;
    if (g_app.audio.env < 0.004f) g_app.audio.env = 0.0f;

    return powf(g_app.audio.env, 1.8f);

dev_lost:
    audio_stop();
    g_app.audio.retry_after_ms = GetTickCount64() + 1500;
    g_app.status_text = tr(STR_ST_AUDIO_WAIT);
    return 0.0f;
}

/* ---------- Screen ambient sampler (16x9 DIB + white-screen guard) ---------- */

static void ambient_stop(void) {
    if (g_app.ambient.mem_dc) {
        if (g_app.ambient.old_bmp) {
            SelectObject(g_app.ambient.mem_dc, g_app.ambient.old_bmp);
            g_app.ambient.old_bmp = NULL;
        }
        DeleteDC(g_app.ambient.mem_dc);
        g_app.ambient.mem_dc = NULL;
    }
    if (g_app.ambient.dib) {
        DeleteObject(g_app.ambient.dib);
        g_app.ambient.dib = NULL;
    }
    g_app.ambient.bits = NULL;
    g_app.ambient.ready = 0;
    g_app.ambient.tick_div = 0;
}

static int ambient_start(void) {
    BITMAPINFO bi;
    HDC sdc;

    ambient_stop();
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = AMB_W;
    bi.bmiHeader.biHeight = -AMB_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    sdc = GetDC(NULL);
    if (!sdc) return 0;

    g_app.ambient.mem_dc = CreateCompatibleDC(sdc);
    if (g_app.ambient.mem_dc) {
        g_app.ambient.dib = CreateDIBSection(
            g_app.ambient.mem_dc, &bi, DIB_RGB_COLORS,
            (void **)&g_app.ambient.bits, NULL, 0);
        if (g_app.ambient.dib && g_app.ambient.bits) {
            g_app.ambient.old_bmp = SelectObject(g_app.ambient.mem_dc, g_app.ambient.dib);
            SetStretchBltMode(g_app.ambient.mem_dc, HALFTONE);
            SetBrushOrgEx(g_app.ambient.mem_dc, 0, 0, NULL);
            g_app.ambient.ready = 1;
        }
    }
    ReleaseDC(NULL, sdc);
    if (!g_app.ambient.ready) {
        ambient_stop();
        return 0;
    }
    g_app.ambient.tick_div = 0;
    return 1;
}

static void ambient_sample(unsigned char *out_r, unsigned char *out_g, unsigned char *out_b) {
    float alpha;

    if (!g_app.ambient.ready && !ambient_start()) {
        *out_r = 0; *out_g = 0; *out_b = 0;
        return;
    }

    if ((g_app.ambient.tick_div++ & 1) == 0) {
        HDC sdc = GetDC(NULL);
        if (sdc) {
            int sw = GetSystemMetrics(SM_CXSCREEN);
            int sh = GetSystemMetrics(SM_CYSCREEN);
            double wr = 0.0, wg = 0.0, wb = 0.0, wsum = 0.0;
            int i;

            if (sw > 0 && sh > 0 &&
                StretchBlt(g_app.ambient.mem_dc, 0, 0, AMB_W, AMB_H,
                           sdc, 0, 0, sw, sh, SRCCOPY)) {
                for (i = 0; i < AMB_W * AMB_H; i++) {
                    DWORD p = g_app.ambient.bits[i];
                    float pr = (float)((p >> 16) & 0xFF) / 255.0f;
                    float pg = (float)((p >>  8) & 0xFF) / 255.0f;
                    float pb = (float)( p        & 0xFF) / 255.0f;
                    float mx = pr > pg ? (pr > pb ? pr : pb) : (pg > pb ? pg : pb);
                    float mn = pr < pg ? (pr < pb ? pr : pb) : (pg < pb ? pg : pb);
                    float sat = (mx > 1e-4f) ? ((mx - mn) / mx) : 0.0f;
                    float w = 0.15f + (sat * 1.8f) + (mx * 0.45f);
                    wr += (double)(pr * w);
                    wg += (double)(pg * w);
                    wb += (double)(pb * w);
                    wsum += (double)w;
                }
            }
            ReleaseDC(NULL, sdc);

            if (wsum > 1e-5) {
                float tr = (float)(wr / wsum);
                float tg = (float)(wg / wsum);
                float tb = (float)(wb / wsum);
                float h, s, v;

                rgb_to_hsv_f(tr, tg, tb, &h, &s, &v);
                /* White-screen guard: scale down low-saturation bright screens to ~40%. */
                if (s < 0.35f) {
                    float wg_guard = 0.40f + (s / 0.35f) * 0.60f;
                    v *= wg_guard;
                }
                s = clamp_f(s * 1.35f, 0.0f, 1.0f);
                v = clamp_f(v * 1.15f, 0.0f, 1.0f);
                hsv_to_rgb_f(h, s, v, &tr, &tg, &tb);

                alpha = 0.45f - ((float)g_app.ambient_smooth / 100.0f) * 0.37f;
                g_app.ambient.r += (tr * 255.0f - g_app.ambient.r) * alpha;
                g_app.ambient.g += (tg * 255.0f - g_app.ambient.g) * alpha;
                g_app.ambient.b += (tb * 255.0f - g_app.ambient.b) * alpha;
            }
        }
    }

    *out_r = (unsigned char)clamp_int((int)lroundf(g_app.ambient.r), 0, 255);
    *out_g = (unsigned char)clamp_int((int)lroundf(g_app.ambient.g), 0, 255);
    *out_b = (unsigned char)clamp_int((int)lroundf(g_app.ambient.b), 0, 255);
}

/* ---------- Auto-Update checker & installer (native WinHTTP) ---------- */

static int parse_semver(const char *s, int *maj, int *min, int *pat) {
    int a = 0, b = 0, c = 0;
    if (!s) return 0;
    if (*s == 'v' || *s == 'V') s++;
    if (sscanf(s, "%d.%d.%d", &a, &b, &c) >= 2) {
        *maj = a; *min = b; *pat = c;
        return 1;
    }
    return 0;
}

static int json_extract_str(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p;
    size_t j = 0;

    if (!json || !key || !out || cap == 0) return 0;
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    p = strstr(json, pat);
    if (!p) return 0;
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
            else if (*p == 'r') { /* skip CR */ }
            else if (*p == 't') out[j++] = ' ';
            else if (*p == '"' || *p == '\\' || *p == '/') out[j++] = *p;
            else if (*p == 'u' && p[1] && p[2] && p[3] && p[4]) {
                p += 4;
                out[j++] = ' ';
            } else out[j++] = *p;
            p++;
        } else {
            out[j++] = *p++;
        }
    }
    out[j] = '\0';
    return 1;
}

static int is_redundant_heading(const char *line) {
    char low[64];
    size_t i = 0;
    while (*line == '#' || *line == ' ' || *line == '\t') line++;
    while (*line && i < 63) {
        char c = *line++;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        low[i++] = c;
    }
    low[i] = '\0';
    return (strncmp(low, "what's new", 10) == 0 ||
            strncmp(low, "what is new", 11) == 0 ||
            strncmp(low, "pembaruan terbaru", 17) == 0 ||
            strncmp(low, "changes", 7) == 0 ||
            strncmp(low, "release", 7) == 0 ||
            strncmp(low, "aspire 7", 8) == 0);
}

static void sanitize_release_notes(const char *src, char *dst, size_t cap) {
    const char *p = src;
    size_t j = 0;
    int prev_blank = 1;

    if (!src || !dst || cap == 0) return;
    while (*p && j + 4 < cap) {
        char line[512];
        size_t len = 0;
        const char *ls;
        int is_bullet = 0, is_heading = 0;

        while (*p && *p != '\n' && len + 1 < sizeof(line)) {
            if (*p != '\r') line[len++] = *p;
            p++;
        }
        line[len] = '\0';
        if (*p == '\n') p++;

        ls = line;
        while (*ls == ' ' || *ls == '\t') ls++;
        if (*ls == '\0') {
            if (!prev_blank && j + 2 < cap) {
                dst[j++] = '\n';
                prev_blank = 1;
            }
            continue;
        }
        /* Skip horizontal rules */
        if (strncmp(ls, "---", 3) == 0 && (ls[3] == '\0' || ls[3] == '-')) continue;

        if (*ls == '#') {
            is_heading = 1;
            if (j < 2 && is_redundant_heading(ls)) continue;
            while (*ls == '#' || *ls == ' ' || *ls == '\t') ls++;
        } else if ((ls[0] == '-' || ls[0] == '*') && ls[1] == ' ') {
            is_bullet = 1;
            ls += 2;
        }

        if (is_bullet && j + 5 < cap) {
            dst[j++] = '\xE2';
            dst[j++] = '\x80';
            dst[j++] = '\xA2';
            dst[j++] = ' ';
        }
        (void)is_heading;

        while (*ls && j + 2 < cap) {
            if (*ls == '*' || *ls == '`') {
                ls++;
                continue;
            }
            dst[j++] = *ls++;
        }
        /* Trim trailing spaces on line */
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
    if (!ses) {
        ses = WinHttpOpen(UPD_UA, WINHTTP_ACCESS_TYPE_NO_PROXY,
                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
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
                              const WCHAR *hdr, size_t max_bytes, DWORD *out_status) {
    HINTERNET con = NULL, req = NULL;
    char *body = NULL;
    size_t len = 0;
    DWORD sc = 0, sc_sz = sizeof(sc);

    if (out_status) *out_status = 0;
    con = WinHttpConnect(ses, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!con) goto done;
    req = WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) goto done;
    if (!WinHttpSendRequest(req, hdr ? hdr : WINHTTP_NO_ADDITIONAL_HEADERS,
                            hdr ? (DWORD)-1 : 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) goto done;
    if (!WinHttpReceiveResponse(req, NULL)) goto done;
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             NULL, &sc, &sc_sz, NULL)) goto done;
    if (out_status) *out_status = sc;
    if (sc != 200) goto done;

    body = (char *)malloc(max_bytes);
    if (!body) goto done;
    for (;;) {
        DWORD av = 0, gt = 0;
        if (!WinHttpQueryDataAvailable(req, &av) || av == 0) break;
        if (len + av + 1 > max_bytes) {
            av = (DWORD)(max_bytes - len - 1);
            if (av == 0) break;
        }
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
    char needle[80];
    const char *p, *end;
    size_t n;
    if (!md || !tag || !out || cap == 0) return 0;
    snprintf(needle, sizeof(needle), "## %s", tag);
    p = strstr(md, needle);
    if (!p && (*tag == 'v' || *tag == 'V')) {
        snprintf(needle, sizeof(needle), "## %s", tag + 1);
        p = strstr(md, needle);
    }
    if (!p) return 0;
    p = strchr(p, '\n');
    if (!p) return 0;
    p++;
    end = strstr(p, "\n## ");
    n = end ? (size_t)(end - p) : strlen(p);
    if (n >= cap) n = cap - 1;
    memcpy(out, p, n);
    out[n] = '\0';
    return (n > 0);
}

static DWORD WINAPI update_check_thread(LPVOID param) {
    HINTERNET ses = NULL, con = NULL, req = NULL;
    DWORD sc = 0, sc_sz = sizeof(sc), opt;
    WCHAR loc[512] = {0};
    DWORD loc_sz = sizeof(loc);
    char tag[64] = {0};
    int manual = (int)(INT_PTR)param;
    int ok = 0, rate_limited = 0;

    g_app.upd.manual_check = manual;
    ses = open_winhttp_session(8000);
    if (!ses) goto done;

    /* Primary check: github.com/releases/latest 302 Location (zero API rate limit). */
    con = WinHttpConnect(ses, UPD_HOST, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (con) {
        req = WinHttpOpenRequest(con, L"HEAD", UPD_LATEST_PATH, NULL,
                                 WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 WINHTTP_FLAG_SECURE);
        if (req) {
            opt = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &opt, sizeof(opt));
            if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(req, NULL) &&
                WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    NULL, &sc, &sc_sz, NULL)) {
                if ((sc == 301 || sc == 302 || sc == 303 || sc == 307 || sc == 308) &&
                    WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION,
                                        WINHTTP_HEADER_NAME_BY_INDEX, loc, &loc_sz,
                                        WINHTTP_NO_HEADER_INDEX)) {
                    const WCHAR *tp = wcsstr(loc, L"/tag/");
                    if (tp) {
                        tp += 5;
                        WideCharToMultiByte(CP_UTF8, 0, tp, -1, tag, (int)sizeof(tag) - 1, NULL, NULL);
                        tag[strcspn(tag, "/?# \r\n")] = '\0';
                        ok = (tag[0] != '\0');
                    }
                } else if (sc == 403 || sc == 429) {
                    rate_limited = 1;
                }
            }
            WinHttpCloseHandle(req);
            req = NULL;
        }
        WinHttpCloseHandle(con);
        con = NULL;
    }

    /* Fallback: GitHub REST API (in case web redirect format ever changes). */
    if (!ok) {
        DWORD api_sc = 0;
        char *body = winhttp_get_body(ses, UPD_API_HOST, UPD_API_PATH,
                                      L"Accept: application/vnd.github+json\r\n",
                                      131072, &api_sc);
        if (api_sc == 403 || api_sc == 429) rate_limited = 1;
        if (body) {
            ok = json_extract_str(body, "tag_name", tag, sizeof(tag));
            free(body);
        }
    }

    if (ok) {
        int mj = 0, mn = 0, pt = 0;
        if (parse_semver(tag, &mj, &mn, &pt)) {
            int newer = (mj > APP_VER_MAJOR) ||
                        (mj == APP_VER_MAJOR && mn > APP_VER_MINOR) ||
                        (mj == APP_VER_MAJOR && mn == APP_VER_MINOR && pt > APP_VER_PATCH);
            if (newer) {
                char url[512] = {0}, raw_notes[1024] = {0}, clean_notes[1024] = {0};
                char *md = NULL, *api = NULL;
                DWORD dummy_sc = 0;

                snprintf(url, sizeof(url), "%s%s/rgb_key.exe", UPD_ALLOWED_PREFIX, tag);
                /* Fetch clean release notes from raw CHANGELOG.md (no API rate limit). */
                md = winhttp_get_body(ses, UPD_RAW_HOST, UPD_CHANGELOG_PATH, NULL, 65536, &dummy_sc);
                if (md) {
                    extract_changelog_for_tag(md, tag, raw_notes, sizeof(raw_notes));
                    free(md);
                }
                if (raw_notes[0] == '\0') {
                    api = winhttp_get_body(ses, UPD_API_HOST, UPD_API_PATH,
                                           L"Accept: application/vnd.github+json\r\n",
                                           131072, &dummy_sc);
                    if (api) {
                        json_extract_str(api, "body", raw_notes, sizeof(raw_notes));
                        free(api);
                    }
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
        } else {
            ok = 0;
        }
    }

done:
    if (!ok) {
        g_app.upd.status = UPD_ERROR;
        wcsncpy(g_app.upd.status_msg, tr(rate_limited ? STR_RATE_LIMITED : STR_OFFLINE), 63);
    }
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
    if (g_app.hwnd) InvalidateRect(g_app.hwnd, NULL, FALSE);
    HANDLE th = CreateThread(NULL, 0, update_check_thread, (LPVOID)(INT_PTR)manual, 0, NULL);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_app.upd.busy, 0);
}

static DWORD WINAPI update_download_thread(LPVOID param) {
    WCHAR url_w[512], host[128], path[384], tmp_path[MAX_PATH + 8];
    URL_COMPONENTS uc;
    HINTERNET ses = NULL, con = NULL, req = NULL;
    HANDLE hf = INVALID_HANDLE_VALUE;
    DWORD status_code = 0, sc_sz = sizeof(status_code);
    DWORD total = 0, timeout = 15000;
    unsigned char buf[8192];
    int ok = 0;
    (void)param;

    g_app.upd.dl_ok = 0;
    if (strncmp(g_app.upd.dl_url, UPD_ALLOWED_PREFIX, strlen(UPD_ALLOWED_PREFIX)) != 0) {
        goto done;
    }

    MultiByteToWideChar(CP_UTF8, 0, g_app.upd.dl_url, -1, url_w, 511);
    url_w[511] = L'\0';

    ZeroMemory(&uc, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host; uc.dwHostNameLength = 128;
    uc.lpszUrlPath  = path; uc.dwUrlPathLength  = 384;
    if (!WinHttpCrackUrl(url_w, 0, 0, &uc)) goto done;

    ses = open_winhttp_session(timeout);
    if (!ses) goto done;

    con = WinHttpConnect(ses, host, uc.nPort, 0);
    if (!con) goto done;

    req = WinHttpOpenRequest(con, L"GET", path, NULL,
                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!req) goto done;

    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) goto done;
    if (!WinHttpReceiveResponse(req, NULL)) goto done;
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             NULL, &status_code, &sc_sz, NULL) || status_code != 200) goto done;

    swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path);
    hf = CreateFileW(tmp_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                     FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) goto done;

    for (;;) {
        DWORD got = 0, wr = 0;
        if (!WinHttpReadData(req, buf, sizeof(buf), &got)) goto done;
        if (got == 0) break;
        if (total == 0 && (got < 2 || buf[0] != 'M' || buf[1] != 'Z')) goto done;
        if (!WriteFile(hf, buf, got, &wr, NULL) || wr != got) goto done;
        total += got;
        if (total > 8 * 1024 * 1024) goto done;
    }

    if (total > 20480) ok = 1;

done:
    if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
    if (!ok) {
        swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path);
        DeleteFileW(tmp_path);
    }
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
    if (g_app.hwnd) InvalidateRect(g_app.hwnd, NULL, FALSE);
    HANDLE th = CreateThread(NULL, 0, update_download_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_app.upd.busy, 0);
}

/* ---------- Keyboard-only Raw Input idle helpers ---------- */

static int mode_uses_idle(int mode) {
    return (mode == MODE_STATIC || mode == MODE_BREATHE || mode == MODE_RAINBOW);
}

static void sync_raw_input_registration(void) {
    int want = (g_app.hwnd != NULL &&
                g_app.idle_mode != IDLE_DISABLED &&
                mode_uses_idle(g_app.mode));
    RAWINPUTDEVICE rid;

    if (want == g_app.raw_input_on) return;

    rid.usUsagePage = 0x01; /* Generic Desktop Controls */
    rid.usUsage     = 0x06; /* Keyboard only (no mouse / touchpad) */
    if (want) {
        rid.dwFlags    = RIDEV_INPUTSINK;
        rid.hwndTarget = g_app.hwnd;
    } else {
        rid.dwFlags    = RIDEV_REMOVE;
        rid.hwndTarget = NULL;
    }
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
    HKEY hk = NULL;
    DWORD type = 0, sz = 0;
    LONG rc = RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY_PATH, 0, KEY_QUERY_VALUE, &hk);
    if (rc != ERROR_SUCCESS) return 0;
    rc = RegQueryValueExW(hk, RUN_VAL_NAME, NULL, &type, NULL, &sz);
    RegCloseKey(hk);
    return (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && sz > sizeof(WCHAR));
}

static int startup_set_reg(int enable) {
    HKEY hk = NULL;
    LONG rc = RegCreateKeyExW(HKEY_CURRENT_USER, RUN_KEY_PATH, 0, NULL, 0,
                              KEY_SET_VALUE, NULL, &hk, NULL);
    if (rc != ERROR_SUCCESS) return 0;
    if (enable) {
        WCHAR cmd[MAX_PATH + 16];
        swprintf(cmd, MAX_PATH + 16, L"\"%ls\" --tray", g_app.exe_path);
        rc = RegSetValueExW(hk, RUN_VAL_NAME, 0, REG_SZ,
                            (const BYTE *)cmd, (DWORD)((wcslen(cmd) + 1) * sizeof(WCHAR)));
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
                g_app.hk_ok[i] = 1;
                any_ok = 1;
            }
        }
        g_app.hotkey_active = any_ok;
    }
}

static void format_hotkey(const HotkeyBind *b, WCHAR *out, size_t cap) {
    WCHAR kname[48];
    UINT sc;
    out[0] = L'\0';
    if (!b || b->vk == 0) { wcsncpy(out, L"-", cap - 1); out[cap - 1] = L'\0'; return; }
    if (b->mod & MOD_CONTROL) wcsncat(out, L"Ctrl+", cap - wcslen(out) - 1);
    if (b->mod & MOD_ALT)     wcsncat(out, L"Alt+", cap - wcslen(out) - 1);
    if (b->mod & MOD_SHIFT)   wcsncat(out, L"Shift+", cap - wcslen(out) - 1);

    switch (b->vk) {
    case VK_UP:     wcsncpy(kname, L"Up", 47); break;
    case VK_DOWN:   wcsncpy(kname, L"Down", 47); break;
    case VK_LEFT:   wcsncpy(kname, L"Left", 47); break;
    case VK_RIGHT:  wcsncpy(kname, L"Right", 47); break;
    case VK_SPACE:  wcsncpy(kname, L"Space", 47); break;
    case VK_RETURN: wcsncpy(kname, L"Enter", 47); break;
    default:
        sc = MapVirtualKeyW(b->vk, MAPVK_VK_TO_VSC) << 16;
        if (b->vk >= VK_PRIOR && b->vk <= VK_DELETE) sc |= (1u << 24);
        if (GetKeyNameTextW((LONG)sc, kname, 48) <= 0) swprintf(kname, 48, L"0x%02X", b->vk);
        break;
    }
    wcsncat(out, kname, cap - wcslen(out) - 1);
}

static void save_settings(void);

static void reset_default_hotkeys(void) {
    int i;
    for (i = 0; i < HK_COUNT; i++) g_app.hk[i] = kDefaultHotkeys[i];
    g_app.recording_hk = -1;
    g_app.settings_dirty = 1;
    apply_hotkeys(g_app.hotkey_enabled);
    save_settings();
}

/* ---------- INI persistence (SSD-safe: zero logs, dirty-checked writes only) ---------- */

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
    if (wcslen(s) != 6) return 0;
    if (swscanf(s, L"%6x", &val) != 1) return 0;
    *out = RGB((val >> 16) & 0xFF, (val >> 8) & 0xFF, val & 0xFF);
    return 1;
}

static void load_settings(void) {
    int i;
    WCHAR key[16], buf[16];

    for (i = 0; i < SLOT_COUNT; i++) {
        g_app.slots[i] = kDefaultSlots[i];
        swprintf(key, 16, L"slot%d", i);
        if (GetPrivateProfileStringW(L"rgb_key", key, L"", buf, 16, g_app.ini_path) == 6) {
            COLORREF c;
            if (parse_hex_color(buf, &c)) g_app.slots[i] = c;
        }
    }

    g_app.mode           = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"mode", MODE_BREATHE, g_app.ini_path), 0, 5);
    g_app.active_slot    = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"active_slot", 5, g_app.ini_path), 0, SLOT_COUNT - 1);
    g_app.base_r         = (unsigned char)clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"r", GetRValue(g_app.slots[g_app.active_slot]), g_app.ini_path), 0, 255);
    g_app.base_g         = (unsigned char)clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"g", GetGValue(g_app.slots[g_app.active_slot]), g_app.ini_path), 0, 255);
    g_app.base_b         = (unsigned char)clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"b", GetBValue(g_app.slots[g_app.active_slot]), g_app.ini_path), 0, 255);
    g_app.breathe_ds     = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"breathe_ds", 70, g_app.ini_path), 40, 150);
    g_app.rainbow_s      = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"rainbow_s", 30, g_app.ini_path), 15, 60);
    g_app.rainbow_bright = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"rainbow_bright", 100, g_app.ini_path), 5, 100);
    g_app.music_sens     = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"music_sens", 60, g_app.ini_path), 10, 100);
    g_app.ambient_smooth = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"ambient_smooth", 60, g_app.ini_path), 10, 100);
    g_app.ambient_bright = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"ambient_bright", 100, g_app.ini_path), 5, 100);
    g_app.static_bright  = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"static_bright", 100, g_app.ini_path), 5, 100);
    g_app.master_bright  = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"master_bright", 100, g_app.ini_path), 5, 100);
    g_app.lang           = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"lang", LANG_EN, g_app.ini_path), 0, 1);
    g_app.last_active_mode = (g_app.mode != MODE_OFF) ? g_app.mode : MODE_BREATHE;
    g_app.recording_hk   = -1;
    for (i = 0; i < HK_COUNT; i++) {
        WCHAR km[24], kv[24];
        swprintf(km, 24, L"hk%d_mod", i);
        swprintf(kv, 24, L"hk%d_vk", i);
        g_app.hk[i].mod = (UINT)GetPrivateProfileIntW(L"rgb_key", km, (int)kDefaultHotkeys[i].mod, g_app.ini_path);
        g_app.hk[i].vk  = (UINT)GetPrivateProfileIntW(L"rgb_key", kv, (int)kDefaultHotkeys[i].vk, g_app.ini_path);
    }
    g_app.idle_mode      = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"idle_mode", IDLE_OFF, g_app.ini_path), 0, 2);
    g_app.idle_sec       = kIdleStops[idle_stop_index(clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"idle_sec", 30, g_app.ini_path), 1, 300))];
    g_app.thermal_mode   = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"thermal_mode", THERMAL_BALANCED, g_app.ini_path), 0, 2);
    g_app.hotkey_enabled = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"hotkey_enabled", 1, g_app.ini_path), 0, 1);
    g_app.auto_update    = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"auto_update", 1, g_app.ini_path), 0, 1);
    g_app.show_osd       = clamp_int((int)GetPrivateProfileIntW(L"rgb_key", L"show_osd", 1, g_app.ini_path), 0, 1);
    g_app.startup_enabled = startup_read_reg();
    g_app.settings_dirty  = 0;
    sync_picker_from_base();
}

static void write_ini_int(const WCHAR *key, int val) {
    WCHAR buf[32];
    swprintf(buf, 32, L"%d", val);
    WritePrivateProfileStringW(L"rgb_key", key, buf, g_app.ini_path);
}

static void save_settings(void) {
    int i;
    WCHAR key[16], buf[16];
    if (!g_app.settings_dirty) return;

    write_ini_int(L"mode", g_app.mode);
    write_ini_int(L"active_slot", g_app.active_slot);
    write_ini_int(L"r", g_app.base_r);
    write_ini_int(L"g", g_app.base_g);
    write_ini_int(L"b", g_app.base_b);
    write_ini_int(L"breathe_ds", g_app.breathe_ds);
    write_ini_int(L"rainbow_s", g_app.rainbow_s);
    write_ini_int(L"rainbow_bright", g_app.rainbow_bright);
    write_ini_int(L"music_sens", g_app.music_sens);
    write_ini_int(L"ambient_smooth", g_app.ambient_smooth);
    write_ini_int(L"ambient_bright", g_app.ambient_bright);
    write_ini_int(L"static_bright", g_app.static_bright);
    write_ini_int(L"master_bright", g_app.master_bright);
    write_ini_int(L"lang", g_app.lang);
    for (i = 0; i < HK_COUNT; i++) {
        WCHAR km[24], kv[24];
        swprintf(km, 24, L"hk%d_mod", i);
        swprintf(kv, 24, L"hk%d_vk", i);
        write_ini_int(km, (int)g_app.hk[i].mod);
        write_ini_int(kv, (int)g_app.hk[i].vk);
    }
    write_ini_int(L"idle_mode", g_app.idle_mode);
    write_ini_int(L"idle_sec", g_app.idle_sec);
    write_ini_int(L"thermal_mode", g_app.thermal_mode);
    write_ini_int(L"hotkey_enabled", g_app.hotkey_enabled);
    write_ini_int(L"auto_update", g_app.auto_update);
    write_ini_int(L"show_osd", g_app.show_osd);
    for (i = 0; i < SLOT_COUNT; i++) {
        swprintf(key, 16, L"slot%d", i);
        swprintf(buf, 16, L"%02X%02X%02X",
                 GetRValue(g_app.slots[i]), GetGValue(g_app.slots[i]), GetBValue(g_app.slots[i]));
        WritePrivateProfileStringW(L"rgb_key", key, buf, g_app.ini_path);
    }
    g_app.settings_dirty = 0;
}

/* ---------- Icons & tray ---------- */

static HICON create_fallback_icon(unsigned char r, unsigned char g, unsigned char b, int is_on) {
    int sz = GetSystemMetrics(SM_CXSMICON);
    BITMAPV5HEADER bi;
    void *bits = NULL;
    HDC hdc;
    HBITMAP color_bmp, mask_bmp;
    ICONINFO ii;
    HICON icon = NULL;
    DWORD *px, fill = 0xFF1C1C20, border = 0xFF3E3E48, key_col;
    int x, y;

    if (sz < 16) sz = 16;
    ZeroMemory(&bi, sizeof(bi));
    bi.bV5Size = sizeof(bi); bi.bV5Width = sz; bi.bV5Height = -sz;
    bi.bV5Planes = 1; bi.bV5BitCount = 32; bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000; bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF; bi.bV5AlphaMask = 0xFF000000;

    hdc = GetDC(NULL);
    color_bmp = CreateDIBSection(hdc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, hdc);
    if (!color_bmp || !bits) {
        if (color_bmp) DeleteObject(color_bmp);
        return NULL;
    }

    mask_bmp = CreateBitmap(sz, sz, 1, 1, NULL);
    px = (DWORD *)bits;
    key_col = is_on ? (0xFF000000u | ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b) : 0xFF52525C;
    for (y = 0; y < sz; y++) {
        for (x = 0; x < sz; x++) {
            int corner = ((x == 0 || x == sz - 1) && (y == 0 || y == sz - 1));
            int is_b = (x == 0 || x == sz - 1 || y == 0 || y == sz - 1);
            int pad = sz / 4, bt = (sz * 6) / 10, bb = (sz * 8) / 10;
            DWORD c = fill;
            if (corner) c = 0;
            else if (is_b) c = border;
            else if (x >= pad && x < sz - pad && y >= bt && y < bb) c = key_col;
            px[y * sz + x] = c;
        }
    }
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE; ii.hbmMask = mask_bmp; ii.hbmColor = color_bmp;
    icon = CreateIconIndirect(&ii);
    DeleteObject(color_bmp); DeleteObject(mask_bmp);
    return icon;
}

static const WCHAR *mode_name(int mode) {
    switch (mode) {
    case MODE_STATIC:  return tr(STR_MODE_STATIC);
    case MODE_MUSIC:   return tr(STR_MODE_MUSIC);
    case MODE_BREATHE: return tr(STR_MODE_BREATHE);
    case MODE_RAINBOW: return tr(STR_MODE_RAINBOW);
    case MODE_AMBIENT: return tr(STR_MODE_AMBIENT);
    default:           return tr(STR_MODE_OFF);
    }
}

static void init_window_icons(void) {
    HICON sm = (HICON)LoadImageW(g_app.hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    HICON lg = (HICON)LoadImageW(g_app.hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    if (sm) {
        g_app.uses_res_icon = 1;
        g_app.tray_icon = sm;
        SendMessageW(g_app.hwnd, WM_SETICON, ICON_SMALL, (LPARAM)sm);
    }
    if (lg) {
        g_app.win_icon_big = lg;
        SendMessageW(g_app.hwnd, WM_SETICON, ICON_BIG, (LPARAM)lg);
    }
}

static void update_tray_icon(void) {
    NOTIFYICONDATAW nid;
    HICON use_icon = g_app.tray_icon;

    if (!g_app.uses_res_icon) {
        HICON new_icon = create_fallback_icon(g_app.base_r, g_app.base_g, g_app.base_b,
                                              g_app.mode != MODE_OFF);
        if (new_icon) {
            if (g_app.tray_icon) DestroyIcon(g_app.tray_icon);
            g_app.tray_icon = new_icon;
            use_icon = new_icon;
            SendMessageW(g_app.hwnd, WM_SETICON, ICON_SMALL, (LPARAM)new_icon);
        }
    }
    if (!use_icon) return;

    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_app.hwnd;
    nid.uID = TRAY_UID;
    nid.uFlags = NIF_ICON | NIF_TIP;
    nid.hIcon = use_icon;
    swprintf(nid.szTip, 128, L"Aspire 7 RGB - %ls", mode_name(g_app.mode));

    if (g_app.tray_added) {
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    } else {
        nid.uFlags |= NIF_MESSAGE;
        nid.uCallbackMessage = WM_TRAYICON;
        if (Shell_NotifyIconW(NIM_ADD, &nid)) g_app.tray_added = 1;
    }
}

static void show_tray_balloon(const WCHAR *title, const WCHAR *msg) {
    NOTIFYICONDATAW nid;
    if (!g_app.tray_added) return;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_app.hwnd;
    nid.uID = TRAY_UID;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO;
    wcsncpy(nid.szInfoTitle, title, 63);
    wcsncpy(nid.szInfo, msg, 255);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void remove_tray_icon(void) {
    if (g_app.tray_added) {
        NOTIFYICONDATAW nid;
        ZeroMemory(&nid, sizeof(nid));
        nid.cbSize = sizeof(nid);
        nid.hWnd = g_app.hwnd;
        nid.uID = TRAY_UID;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        g_app.tray_added = 0;
    }
    if (g_app.tray_icon) { DestroyIcon(g_app.tray_icon); g_app.tray_icon = NULL; }
    if (g_app.win_icon_big) { DestroyIcon(g_app.win_icon_big); g_app.win_icon_big = NULL; }
}

/* ---------- Timer & mode engine ---------- */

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

static void compute_layout(void);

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
        if (touch_ec_off) ec_led_off();
        else { g_app.ec.cur_r = g_app.ec.cur_g = g_app.ec.cur_b = 0; g_app.ec.has_prev = 0; }
        g_app.status_text = touch_ec_off
            ? (g_app.ec.fn_set ? tr(STR_ST_OFF) : tr(STR_ST_KB_UNAVAIL))
            : tr(STR_ST_FN_SYNC);
        sync_raw_input_registration();
        trim_memory();
    } else {
        ec_gate_on();
        QueryPerformanceCounter(&g_app.anim_start);
        if (g_app.mode == MODE_STATIC) {
            unsigned char sr, sg, sb;
            scale_rgb_perceptual(g_app.base_r, g_app.base_g, g_app.base_b,
                                 g_app.static_bright, 1.0, &sr, &sg, &sb);
            ec_send_rgb(sr, sg, sb, 1);
            g_app.status_text = g_app.ec.fn_set ? tr(STR_ST_STATIC) : tr(STR_ST_KB_UNAVAIL);
        } else if (g_app.mode == MODE_BREATHE) {
            ec_send_rgb(0, 0, 0, 1);
            g_app.status_text = g_app.ec.fn_set ? tr(STR_ST_BREATHE) : tr(STR_ST_KB_UNAVAIL);
        } else if (g_app.mode == MODE_RAINBOW) {
            g_app.status_text = g_app.ec.fn_set ? tr(STR_ST_RAINBOW) : tr(STR_ST_KB_UNAVAIL);
        } else if (g_app.mode == MODE_AMBIENT) {
            ambient_start();
            g_app.ambient.r = (float)g_app.base_r;
            g_app.ambient.g = (float)g_app.base_g;
            g_app.ambient.b = (float)g_app.base_b;
            g_app.status_text = g_app.ec.fn_set ? tr(STR_ST_AMBIENT) : tr(STR_ST_KB_UNAVAIL);
        } else if (g_app.mode == MODE_MUSIC) {
            ec_send_rgb(0, 0, 0, 1);
            audio_start();
            g_app.status_text = g_app.ec.fn_set
                ? (g_app.audio.active ? tr(STR_ST_MUSIC) : tr(STR_ST_AUDIO_WAIT))
                : tr(STR_ST_KB_UNAVAIL);
        }
        sync_raw_input_registration();
        set_frame_timer(FRAME_MS);
    }

    update_tray_icon();
    if (g_app.mode != MODE_OFF) g_app.last_active_mode = g_app.mode;
    if (persist && g_app.mode != prev_mode) {
        g_app.settings_dirty = 1;
        save_settings();
    }
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) {
        resize_window_to_state();
        compute_layout();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

static void apply_mode(int new_mode, int persist) {
    apply_mode_internal(new_mode, persist, 1);
}

static void cycle_mode_dir(int dir) {
    static const int kOrder[6] = {
        MODE_STATIC, MODE_BREATHE, MODE_RAINBOW, MODE_MUSIC, MODE_AMBIENT, MODE_OFF
    };
    int i, cur = 0, next;
    for (i = 0; i < 6; i++) {
        if (kOrder[i] == g_app.mode) { cur = i; break; }
    }
    next = (cur + dir + 6) % 6;
    apply_mode(kOrder[next], 1);
}

static void toggle_off_mode(void) {
    if (g_app.mode == MODE_OFF) {
        apply_mode(g_app.last_active_mode != MODE_OFF ? g_app.last_active_mode : MODE_BREATHE, 1);
    } else {
        g_app.last_active_mode = g_app.mode;
        apply_mode(MODE_OFF, 1);
    }
}

static void on_frame_tick(void);

static void adjust_brightness(int dir) {
    int changed = 0;
    if (g_app.mode == MODE_STATIC) {
        int v = step_brightness_pct(g_app.static_bright, dir);
        if (v != g_app.static_bright) { g_app.static_bright = v; changed = 1; }
    } else if (g_app.mode == MODE_RAINBOW) {
        int v = step_brightness_pct(g_app.rainbow_bright, dir);
        if (v != g_app.rainbow_bright) { g_app.rainbow_bright = v; changed = 1; }
    } else if (g_app.mode == MODE_AMBIENT) {
        int v = step_brightness_pct(g_app.ambient_bright, dir);
        if (v != g_app.ambient_bright) { g_app.ambient_bright = v; changed = 1; }
    } else {
        int v = step_brightness_pct(g_app.master_bright, dir);
        if (v != g_app.master_bright) { g_app.master_bright = v; changed = 1; }
    }
    if (changed) {
        g_app.settings_dirty = 1;
        save_settings();
        if (g_app.mode != MODE_OFF && g_app.idle_state != IDLE_STATE_OFF) {
            on_frame_tick();
        }
        if (IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

static void on_frame_tick(void) {
    unsigned char r = 0, g = 0, b = 0;
    const WCHAR *prev_status = g_app.status_text;
    LARGE_INTEGER now_qpc;
    float dt_s;
    ULONGLONG now_ms;

    if (g_app.mode == MODE_OFF) return;

    QueryPerformanceCounter(&now_qpc);
    dt_s = (float)((double)(now_qpc.QuadPart - g_app.last_tick_qpc.QuadPart)
                   / (double)g_app.qpc_freq.QuadPart);
    g_app.last_tick_qpc = now_qpc;
    if (dt_s < 0.0f || dt_s > 0.25f) dt_s = (float)FRAME_MS / 1000.0f;

    /* Fn + * sync: poll read-only Page2[0x23] every 500 ms only while active. */
    now_ms = GetTickCount64();
    if (g_app.ec.fn_read_cfg && g_app.ec.has_fn_bright &&
        (now_ms - g_app.ec.last_fn_check) >= FN_SYNC_MS) {
        unsigned char br = 0;
        g_app.ec.last_fn_check = now_ms;
        if (g_app.ec.fn_read_cfg(2, 0x23, 1, &br) != 0 && br != g_app.ec.fn_bright_base) {
            apply_mode_internal(MODE_OFF, 1, 0);
            return;
        }
    }

    /* Keyboard-only idle Auto-Off / Auto-Dim (ONLY Slow Breathe & Slow Rainbow). */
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
                    set_frame_timer(0); /* Stop timer completely — WM_INPUT wakes directly! */
                    g_app.status_text = tr(STR_ST_ASLEEP);
                    trim_memory();
                    if (IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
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
                g_app.idle_fade += dt_s / FADE_IN_S;
                if (g_app.idle_fade > 1.0f) g_app.idle_fade = 1.0f;
            }
        }
    } else {
        g_app.idle_state = IDLE_STATE_ACTIVE;
        g_app.idle_fade = 1.0f;
    }

    if (g_app.mode == MODE_STATIC) {
        scale_rgb_perceptual(g_app.base_r, g_app.base_g, g_app.base_b,
                             g_app.static_bright, (double)g_app.idle_fade, &r, &g, &b);
        if (g_app.idle_state == IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && g_app.ec.fn_set)
            g_app.status_text = tr(STR_ST_STATIC);
    } else if (g_app.mode == MODE_BREATHE) {
        double elapsed_ms, dur_ms, phase, wave, level;
        elapsed_ms = (double)(now_qpc.QuadPart - g_app.anim_start.QuadPart) * 1000.0
                     / (double)g_app.qpc_freq.QuadPart;
        dur_ms = (double)g_app.breathe_ds * 100.0;
        phase = fmod(elapsed_ms, dur_ms) / dur_ms;
        wave = 0.5 * (1.0 - cos(phase * 2.0 * M_PI));
        level = pow(wave, 2.2) * (double)g_app.idle_fade;
        scale_rgb_perceptual(g_app.base_r, g_app.base_g, g_app.base_b,
                             g_app.master_bright, level, &r, &g, &b);
        if (g_app.idle_state == IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && g_app.ec.fn_set)
            g_app.status_text = tr(STR_ST_BREATHE);
    } else if (g_app.mode == MODE_RAINBOW) {
        double elapsed_ms, dur_ms;
        float hue, rf, gf, bf;
        unsigned char raw_r, raw_g, raw_b;
        elapsed_ms = (double)(now_qpc.QuadPart - g_app.anim_start.QuadPart) * 1000.0
                     / (double)g_app.qpc_freq.QuadPart;
        dur_ms = (double)g_app.rainbow_s * 1000.0;
        hue = (float)(fmod(elapsed_ms, dur_ms) / dur_ms * 360.0);
        hsv_to_rgb_f(hue, 1.0f, 1.0f, &rf, &gf, &bf);
        raw_r = (unsigned char)lround(pow((double)rf, 2.2) * 255.0);
        raw_g = (unsigned char)lround(pow((double)gf, 2.2) * 255.0);
        raw_b = (unsigned char)lround(pow((double)bf, 2.2) * 255.0);
        scale_rgb_perceptual(raw_r, raw_g, raw_b,
                             g_app.rainbow_bright, (double)g_app.idle_fade, &r, &g, &b);
        if (g_app.idle_state == IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && g_app.ec.fn_set)
            g_app.status_text = tr(STR_ST_RAINBOW);
    } else if (g_app.mode == MODE_AMBIENT) {
        unsigned char ar, ag, ab;
        ambient_sample(&ar, &ag, &ab);
        scale_rgb_perceptual(ar, ag, ab, g_app.ambient_bright, 1.0, &r, &g, &b);
        if (g_app.ec.fn_set) g_app.status_text = tr(STR_ST_AMBIENT);
    } else if (g_app.mode == MODE_MUSIC) {
        double level = (double)audio_poll_level();
        scale_rgb_perceptual(g_app.base_r, g_app.base_g, g_app.base_b,
                             g_app.master_bright, level, &r, &g, &b);
    }

    ec_send_rgb(r, g, b, 0);

    if (IsWindowVisible(g_app.hwnd) && !g_app.upd.show_modal && g_app.tab == TAB_CONTROL) {
        int dr = abs((int)g_app.ec.cur_r - (int)g_app.last_preview_r);
        int dg = abs((int)g_app.ec.cur_g - (int)g_app.last_preview_g);
        int db = abs((int)g_app.ec.cur_b - (int)g_app.last_preview_b);
        if (prev_status != g_app.status_text ||
            ((g_app.preview_tick++ & 1) == 0 && (dr + dg + db) >= 4)) {
            RECT prev_rc = { S(16), S(52), S(WIN_W - 16), S(86) };
            g_app.last_preview_r = g_app.ec.cur_r;
            g_app.last_preview_g = g_app.ec.cur_g;
            g_app.last_preview_b = g_app.ec.cur_b;
            InvalidateRect(g_app.hwnd, &prev_rc, FALSE);
        }
    } else if (prev_status != g_app.status_text && IsWindowVisible(g_app.hwnd)) {
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

/* ---------- Layout ---------- */

static void compute_layout(void) {
    int pad = S(16);
    int inner_w = S(WIN_W) - pad * 2;
    int gap = S(6);
    int cpad = S(12);
    int cx = pad + cpad;
    int cw = inner_w - cpad * 2;
    int wh = S(cur_win_h());
    int i;

    ZeroMemory(g_app.rc_ctrl, sizeof(g_app.rc_ctrl));

    if (g_app.upd.show_modal) {
        int my = S(402), bw = (cw - S(16)) / 2;
        SetRect(&g_app.rc_ctrl[HIT_UPD_LATER], cx + S(4), my, cx + S(4) + bw, my + S(32));
        SetRect(&g_app.rc_ctrl[HIT_UPD_NOW],   cx + S(12) + bw, my, cx + cw - S(4), my + S(32));
        return;
    }

    /* Header tabs */
    {
        int tab_w = S(136), tab_h = S(28);
        int tab_x = S(WIN_W) - pad - tab_w, tab_y = S(14);
        SetRect(&g_app.rc_ctrl[HIT_TAB_CONTROL],  tab_x, tab_y, tab_x + tab_w / 2, tab_y + tab_h);
        SetRect(&g_app.rc_ctrl[HIT_TAB_SETTINGS], tab_x + tab_w / 2, tab_y, tab_x + tab_w, tab_y + tab_h);
    }

    if (g_app.tab == TAB_CONTROL) {
        int m_y1 = S(120), m_h = S(30);
        int w3 = (cw - gap * 2) / 3;
        int m_y2 = m_y1 + m_h + gap;
        int sw_y1 = S(243), sw_h = S(26), sw_gap = S(4);
        int sw_w = (cw - sw_gap * (SLOT_COUNT - 1)) / SLOT_COUNT;
        int extra = g_app.picker_open ? S(PICKER_EXTRA_H) : 0;

        /* Balanced 2x3 mode grid:
         * Row 1: Static | Slow Breathe | Slow Rainbow
         * Row 2: Music Sync | Screen Ambient | Off */
        SetRect(&g_app.rc_ctrl[HIT_MODE_STATIC],  cx, m_y1, cx + w3, m_y1 + m_h);
        SetRect(&g_app.rc_ctrl[HIT_MODE_BREATHE], cx + w3 + gap, m_y1, cx + w3 * 2 + gap, m_y1 + m_h);
        SetRect(&g_app.rc_ctrl[HIT_MODE_RAINBOW], cx + (w3 + gap) * 2, m_y1, cx + cw, m_y1 + m_h);
        SetRect(&g_app.rc_ctrl[HIT_MODE_MUSIC],   cx, m_y2, cx + w3, m_y2 + m_h);
        SetRect(&g_app.rc_ctrl[HIT_MODE_AMBIENT], cx + w3 + gap, m_y2, cx + w3 * 2 + gap, m_y2 + m_h);
        SetRect(&g_app.rc_ctrl[HIT_MODE_OFF],     cx + (w3 + gap) * 2, m_y2, cx + cw, m_y2 + m_h);

        /* Edit pill in Base color card header */
        SetRect(&g_app.rc_ctrl[HIT_CUSTOM], cx + cw - S(48), S(220), cx + cw, S(238));

        /* 6 high-contrast swatches (single evenly spaced row) */
        for (i = 0; i < SLOT_COUNT; i++) {
            int x = cx + i * (sw_w + sw_gap);
            int right = (i == SLOT_COUNT - 1) ? (cx + cw) : (x + sw_w);
            SetRect(&g_app.rc_ctrl[HIT_SWATCH_0 + i], x, sw_y1, right, sw_y1 + sw_h);
        }

        if (g_app.picker_open) {
            SetRect(&g_app.rc_ctrl[HIT_RESET_SLOTS], cx + cw - S(48), S(274), cx + cw, S(290));
            SetRect(&g_app.rc_ctrl[HIT_PICKER_HUE],  cx, S(293), cx + cw, S(309));
            SetRect(&g_app.rc_ctrl[HIT_PICKER_SAT],  cx, S(327), cx + cw, S(343));
        }

        if (g_app.mode != MODE_OFF) {
            SetRect(&g_app.rc_ctrl[HIT_SLIDER_CTX], cx, S(317) + extra, cx + cw, S(341) + extra);
            if (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT) {
                SetRect(&g_app.rc_ctrl[HIT_SLIDER_RAINBOW_BRIGHT],
                        cx, S(359) + extra, cx + cw, S(383) + extra);
            }
        }
    } else {
        /* Idle power saving */
        int iy = S(98), ih = S(26), iw3 = (cw - gap * 2) / 3;
        SetRect(&g_app.rc_ctrl[HIT_IDLE_DIS], cx, iy, cx + iw3, iy + ih);
        SetRect(&g_app.rc_ctrl[HIT_IDLE_DIM], cx + iw3 + gap, iy, cx + iw3 * 2 + gap, iy + ih);
        SetRect(&g_app.rc_ctrl[HIT_IDLE_OFF], cx + (iw3 + gap) * 2, iy, cx + cw, iy + ih);

        SetRect(&g_app.rc_ctrl[HIT_IDLE_PLUS],  cx + cw - S(26), S(132), cx + cw, S(152));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_MINUS], cx + cw - S(102), S(132), cx + cw - S(76), S(152));
        SetRect(&g_app.rc_ctrl[HIT_SLIDER_IDLE], cx, S(156), cx + cw, S(176));

        /* LED Thermal Care */
        {
            int ty = S(226), th = S(26);
            SetRect(&g_app.rc_ctrl[HIT_THERMAL_ECO],  cx, ty, cx + iw3, ty + th);
            SetRect(&g_app.rc_ctrl[HIT_THERMAL_BAL],  cx + iw3 + gap, ty, cx + iw3 * 2 + gap, ty + th);
            SetRect(&g_app.rc_ctrl[HIT_THERMAL_FULL], cx + (iw3 + gap) * 2, ty, cx + cw, ty + th);
        }

        /* Keyboard shortcuts card (toggle + Reset + 4 compact rows) */
        {
            int px1 = cx + S(82);
            int pw2 = (cw - S(82) - S(4)) / 2;
            int px2 = px1 + pw2 + S(4);
            SetRect(&g_app.rc_ctrl[HIT_TOGGLE_HOTKEY], cx + cw - S(40), S(290), cx + cw, S(310));
            SetRect(&g_app.rc_ctrl[HIT_HK_RESET],      cx + cw - S(104), S(291), cx + cw - S(46), S(309));
            SetRect(&g_app.rc_ctrl[HIT_HK_0], px1, S(318), px1 + pw2, S(340)); /* Bright + */
            SetRect(&g_app.rc_ctrl[HIT_HK_1], px2, S(318), cx + cw,   S(340)); /* Bright - */
            SetRect(&g_app.rc_ctrl[HIT_HK_2], px1, S(344), px1 + pw2, S(366)); /* Color +  */
            SetRect(&g_app.rc_ctrl[HIT_HK_3], px2, S(344), cx + cw,   S(366)); /* Color -  */
            SetRect(&g_app.rc_ctrl[HIT_HK_4], px1, S(370), px1 + pw2, S(392)); /* Mode +   */
            SetRect(&g_app.rc_ctrl[HIT_HK_5], px2, S(370), cx + cw,   S(392)); /* Mode -   */
            SetRect(&g_app.rc_ctrl[HIT_HK_6], px1, S(396), cx + cw,   S(418)); /* Toggle   */
        }

        /* Language + Startup + OSD + Updates card */
        SetRect(&g_app.rc_ctrl[HIT_LANG_EN], cx + S(82), S(442), cx + S(82) + (cw - S(86)) / 2, S(466));
        SetRect(&g_app.rc_ctrl[HIT_LANG_ID], cx + S(86) + (cw - S(86)) / 2, S(442), cx + cw, S(466));

        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_STARTUP], cx + cw - S(40), S(473), cx + cw, S(493));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_OSD],     cx + cw - S(40), S(503), cx + cw, S(523));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_AUTOUPD], cx + cw - S(40), S(533), cx + cw, S(553));
        SetRect(&g_app.rc_ctrl[HIT_CHECK_UPDATE],   cx + cw - S(142), S(533), cx + cw - S(48), S(553));
    }

    SetRect(&g_app.rc_ctrl[HIT_EXIT], pad + inner_w - S(68), wh - S(40), pad + inner_w, wh - S(12));
}

static int hit_test(POINT pt) {
    int i;
    for (i = HIT_TAB_CONTROL; i < HIT_MAX; i++) {
        if (!IsRectEmpty(&g_app.rc_ctrl[i]) && PtInRect(&g_app.rc_ctrl[i], pt)) {
            return i;
        }
    }
    return HIT_NONE;
}

/* ---------- Drawing helpers ---------- */

static void draw_round_box(HDC hdc, const RECT *rc, int rad, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ old_br = SelectObject(hdc, br);
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, rad, rad);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);
}

static void draw_slider(HDC hdc, const RECT *rc, int val, int vmin, int vmax,
                        COLORREF accent, int hovered, int dragging, int enabled) {
    int pad = S(6);
    int left = rc->left + pad;
    int right = rc->right - pad;
    int cy = (rc->top + rc->bottom) / 2;
    int th = S(4);
    int knob_r = (hovered || dragging) ? S(7) : S(6);
    int knob_x = left + MulDiv(clamp_int(val, vmin, vmax) - vmin, right - left, vmax - vmin);
    RECT tr, tr_fill;
    HBRUSH br;
    HPEN pen;
    HGDIOBJ old_br, old_pen;

    SetRect(&tr, left, cy - th / 2, right, cy + (th - th / 2));
    draw_round_box(hdc, &tr, th, COL_TRACK, COL_TRACK);

    SetRect(&tr_fill, left, tr.top, knob_x, tr.bottom);
    if (tr_fill.right > tr_fill.left) {
        COLORREF fill_col = enabled ? accent : RGB(76, 76, 84);
        draw_round_box(hdc, &tr_fill, th, fill_col, fill_col);
    }

    br = CreateSolidBrush(enabled ? COL_TEXT : RGB(130, 130, 138));
    pen = CreatePen(PS_SOLID, 1, (hovered || dragging) ? accent : COL_CARD);
    old_br = SelectObject(hdc, br);
    old_pen = SelectObject(hdc, pen);
    Ellipse(hdc, knob_x - knob_r, cy - knob_r, knob_x + knob_r, cy + knob_r);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);
}

static void draw_toggle(HDC hdc, const RECT *rc, int on, COLORREF accent, int hovered) {
    int h = rc->bottom - rc->top;
    int r = h - S(6);
    int kx = on ? (rc->right - S(3) - r) : (rc->left + S(3));
    int ky = rc->top + S(3);
    COLORREF fill = on ? accent : (hovered ? COL_HOVER : RGB(44, 44, 52));
    COLORREF border = on ? accent : COL_BORDER;
    HBRUSH br;
    HPEN pen;
    HGDIOBJ old_br, old_pen;

    draw_round_box(hdc, rc, h, fill, border);
    br = CreateSolidBrush(COL_TEXT);
    pen = CreatePen(PS_SOLID, 1, fill);
    old_br = SelectObject(hdc, br);
    old_pen = SelectObject(hdc, pen);
    Ellipse(hdc, kx, ky, kx + r, ky + r);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);
}

static void draw_spectrum_bar(HDC hdc, const RECT *rc, int is_sat) {
    int w = rc->right - rc->left;
    int x;
    if (w <= 0) return;

    for (x = 0; x < w; x++) {
        float t = (float)x / (float)(w > 1 ? w - 1 : 1);
        float rf, gf, bf;
        RECT seg = { rc->left + x, rc->top, rc->left + x + 1, rc->bottom };
        HBRUSH br;
        if (is_sat) {
            float sat = 0.30f + t * 0.70f;
            hsv_to_rgb_f(g_app.picker_hue, sat, 1.0f, &rf, &gf, &bf);
        } else {
            hsv_to_rgb_f(t * 360.0f, 1.0f, 1.0f, &rf, &gf, &bf);
        }
        br = CreateSolidBrush(RGB((int)lroundf(rf * 255.0f),
                                  (int)lroundf(gf * 255.0f),
                                  (int)lroundf(bf * 255.0f)));
        FillRect(hdc, &seg, br);
        DeleteObject(br);
    }

    {
        HPEN pen = CreatePen(PS_SOLID, 1, COL_BORDER);
        HGDIOBJ old_br = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        HGDIOBJ old_pen = SelectObject(hdc, pen);
        Rectangle(hdc, rc->left, rc->top, rc->right, rc->bottom);
        SelectObject(hdc, old_br);
        SelectObject(hdc, old_pen);
        DeleteObject(pen);
    }

    /* Indicator */
    {
        float pos = is_sat ? ((g_app.picker_sat - 0.30f) / 0.70f) : (g_app.picker_hue / 360.0f);
        int ix = rc->left + clamp_int((int)lroundf(pos * (float)(w - 1)), 0, w - 1);
        RECT ind = { ix - S(2), rc->top - S(2), ix + S(2), rc->bottom + S(2) };
        draw_round_box(hdc, &ind, S(2), COL_TEXT, COL_BG);
    }
}

static COLORREF active_accent(void) {
    float r, g, b, lum;
    if (g_app.mode == MODE_RAINBOW) return RGB(132, 168, 255);
    if (g_app.mode == MODE_AMBIENT) return RGB(118, 198, 180);
    if (g_app.mode == MODE_OFF)     return RGB(120, 120, 132);
    /* Luminance-clamp so dark hues (e.g. deep blue) stay crisp on #141416. */
    r = (float)g_app.base_r / 255.0f;
    g = (float)g_app.base_g / 255.0f;
    b = (float)g_app.base_b / 255.0f;
    lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    if (lum < 0.35f) {
        float lift = 0.35f - lum;
        r = clamp_f(r + lift * 0.85f, 0.0f, 1.0f);
        g = clamp_f(g + lift * 0.85f, 0.0f, 1.0f);
        b = clamp_f(b + lift * 0.95f, 0.0f, 1.0f);
    }
    return RGB((int)lroundf(r * 255.0f), (int)lroundf(g * 255.0f), (int)lroundf(b * 255.0f));
}

static void paint_control_tab(HDC hdc, int pad, int inner_w, COLORREF accent) {
    RECT card, rc, bar;
    WCHAR buf[64];
    int cpad = S(12), cx = pad + cpad, cw = inner_w - cpad * 2;
    int i, rad = S(8), brad = S(6);
    COLORREF cur_rgb = RGB(g_app.base_r, g_app.base_g, g_app.base_b);
    int uses_base = (g_app.mode != MODE_RAINBOW && g_app.mode != MODE_AMBIENT);
    int extra = g_app.picker_open ? S(PICKER_EXTRA_H) : 0;

    const WCHAR *kModeLabels[6] = {
        tr(STR_MODE_STATIC), tr(STR_MODE_BREATHE), tr(STR_MODE_RAINBOW),
        tr(STR_MODE_MUSIC), tr(STR_MODE_AMBIENT), tr(STR_MODE_OFF)
    };
    static const int kModeIds[6] = {
        HIT_MODE_STATIC, HIT_MODE_BREATHE, HIT_MODE_RAINBOW,
        HIT_MODE_MUSIC, HIT_MODE_AMBIENT, HIT_MODE_OFF
    };
    static const int kModeVals[6] = {
        MODE_STATIC, MODE_BREATHE, MODE_RAINBOW,
        MODE_MUSIC, MODE_AMBIENT, MODE_OFF
    };
    const WCHAR *hint = L"";

    switch (g_app.mode) {
    case MODE_STATIC:  hint = tr(STR_HINT_STATIC); break;
    case MODE_MUSIC:   hint = tr(STR_HINT_MUSIC); break;
    case MODE_BREATHE: hint = tr(STR_HINT_BREATHE); break;
    case MODE_RAINBOW: hint = tr(STR_HINT_RAINBOW); break;
    case MODE_AMBIENT: hint = tr(STR_HINT_AMBIENT); break;
    default:           hint = tr(STR_HINT_OFF); break;
    }

    /* Live preview capsule with subtle color-matched accent border stroke */
    SetRect(&card, pad, S(54), pad + inner_w, S(84));
    draw_round_box(hdc, &card, rad, COL_CARD,
                   (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF) ? COL_BORDER : accent);
    {
        COLORREF live_col = (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF)
            ? RGB(38, 38, 44)
            : RGB(g_app.ec.cur_r, g_app.ec.cur_g, g_app.ec.cur_b);
        COLORREF bar_border = (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF)
            ? COL_BORDER : live_col;
        SetRect(&bar, cx, S(64), cx + S(116), S(74));
        draw_round_box(hdc, &bar, S(8), live_col, bar_border);
    }
    SelectObject(hdc, g_app.font_small);
    SetTextColor(hdc, COL_SECONDARY);
    SetRect(&rc, cx + S(124), S(54), cx + cw, S(84));
    DrawTextW(hdc, g_app.status_text ? g_app.status_text : tr(STR_ST_OFF), -1, &rc,
              DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    /* Card 1: Modes */
    SetRect(&card, pad, S(94), pad + inner_w, S(208));
    draw_round_box(hdc, &card, rad, COL_CARD, COL_BORDER);

    SelectObject(hdc, g_app.font_label);
    SetTextColor(hdc, COL_SECONDARY);
    SetRect(&rc, cx, S(100), cx + cw, S(118));
    DrawTextW(hdc, tr(STR_MODE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SelectObject(hdc, g_app.font_small);
    for (i = 0; i < 6; i++) {
        int id = kModeIds[i];
        int active = (g_app.mode == kModeVals[i]);
        int hov = (g_app.hover_id == id);
        COLORREF fill = active ? RGB(38, 38, 46) : (hov ? RGB(44, 44, 52) : RGB(24, 24, 28));
        COLORREF border = active ? accent : (hov ? RGB(74, 74, 86) : COL_BORDER);
        draw_round_box(hdc, &g_app.rc_ctrl[id], brad, fill, border);
        SetTextColor(hdc, active ? COL_TEXT : COL_SECONDARY);
        DrawTextW(hdc, kModeLabels[i], -1, &g_app.rc_ctrl[id],
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }

    SelectObject(hdc, g_app.font_small);
    SetTextColor(hdc, COL_MUTED);
    SetRect(&rc, cx, S(188), cx + cw, S(204));
    DrawTextW(hdc, hint, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    /* Card 2: 6 high-contrast editable LED color slots + inline Hue/Sat picker */
    SetRect(&card, pad, S(216), pad + inner_w, S(278) + extra);
    draw_round_box(hdc, &card, rad, COL_CARD, COL_BORDER);

    SelectObject(hdc, g_app.font_label);
    SetTextColor(hdc, uses_base ? COL_SECONDARY : COL_MUTED);
    SetRect(&rc, cx, S(220), cx + S(110), S(238));
    DrawTextW(hdc, tr(STR_COLOR), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SelectObject(hdc, g_app.font_small);
    SetRect(&rc, cx + S(110), S(220), cx + cw - S(68), S(238));
    if (uses_base) {
        swprintf(buf, 64, L"#%02X%02X%02X", g_app.base_r, g_app.base_g, g_app.base_b);
        DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    } else {
        DrawTextW(hdc, tr(STR_AUTO), -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    }

    {
        int hov = (g_app.hover_id == HIT_CUSTOM);
        COLORREF fill = g_app.picker_open ? RGB(42, 42, 50) : (hov ? COL_HOVER : RGB(24, 24, 28));
        COLORREF border = g_app.picker_open ? accent : COL_BORDER;
        draw_round_box(hdc, &g_app.rc_ctrl[HIT_CUSTOM], S(4), fill, border);
        SetTextColor(hdc, g_app.picker_open ? COL_TEXT : COL_SECONDARY);
        DrawTextW(hdc, tr(STR_EDIT), -1, &g_app.rc_ctrl[HIT_CUSTOM],
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }

    (void)cur_rgb;
    for (i = 0; i < SLOT_COUNT; i++) {
        int id = HIT_SWATCH_0 + i;
        int sel = (uses_base && i == g_app.active_slot);
        int hov = (g_app.hover_id == id);
        RECT inner = g_app.rc_ctrl[id];
        if (sel) {
            draw_round_box(hdc, &inner, S(5), COL_CARD, COL_TEXT);
            InflateRect(&inner, -S(2), -S(2));
            draw_round_box(hdc, &inner, S(3), g_app.slots[i], g_app.slots[i]);
        } else {
            draw_round_box(hdc, &inner, S(5), g_app.slots[i], hov ? COL_TEXT : COL_BORDER);
        }
    }

    if (g_app.picker_open) {
        SelectObject(hdc, g_app.font_small);
        SetTextColor(hdc, COL_MUTED);
        SetRect(&rc, cx, S(274), cx + S(120), S(290));
        swprintf(buf, 64, L"%ls  %d\u00B0", tr(STR_HUE), (int)lroundf(g_app.picker_hue));
        DrawTextW(hdc, buf, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        draw_round_box(hdc, &g_app.rc_ctrl[HIT_RESET_SLOTS], S(4),
                       g_app.hover_id == HIT_RESET_SLOTS ? COL_HOVER : RGB(24, 24, 28), COL_BORDER);
        SetTextColor(hdc, COL_SECONDARY);
        DrawTextW(hdc, tr(STR_RESET), -1, &g_app.rc_ctrl[HIT_RESET_SLOTS],
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        draw_spectrum_bar(hdc, &g_app.rc_ctrl[HIT_PICKER_HUE], 0);

        SetTextColor(hdc, COL_MUTED);
        SetRect(&rc, cx, S(312), cx + cw, S(325));
        DrawTextW(hdc, tr(STR_SATURATION), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        swprintf(buf, 64, L"%d%%", (int)lroundf(g_app.picker_sat * 100.0f));
        DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        draw_spectrum_bar(hdc, &g_app.rc_ctrl[HIT_PICKER_SAT], 1);
    }

    /* Card 3: Contextual slider(s) */
    {
        int rb_extra = (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT) ? S(RAINBOW_EXTRA_H) : 0;
        SetRect(&card, pad, S(288) + extra, pad + inner_w, S(352) + extra + rb_extra);
        draw_round_box(hdc, &card, rad, COL_CARD, COL_BORDER);
    }

    if (g_app.mode == MODE_OFF) {
        SelectObject(hdc, g_app.font_small);
        SetTextColor(hdc, COL_MUTED);
        DrawTextW(hdc, tr(STR_OFF_RESUME), -1, &card,
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    } else {
        const WCHAR *slabel = L"";
        int sval = 0, smin = 0, smax = 100;
        if (g_app.mode == MODE_STATIC) {
            slabel = tr(STR_SLIDER_BRIGHT);
            sval = g_app.static_bright; smin = 5; smax = 100;
            swprintf(buf, 64, L"%d%%", sval);
        } else if (g_app.mode == MODE_BREATHE) {
            slabel = tr(STR_SLIDER_BREATHE);
            sval = g_app.breathe_ds; smin = 40; smax = 150;
            swprintf(buf, 64, L"%d.%d s", sval / 10, sval % 10);
        } else if (g_app.mode == MODE_RAINBOW) {
            slabel = tr(STR_SLIDER_SPEED);
            sval = g_app.rainbow_s; smin = 15; smax = 60;
            swprintf(buf, 64, L"%d s", sval);
        } else if (g_app.mode == MODE_MUSIC) {
            slabel = tr(STR_SLIDER_MUSIC);
            sval = g_app.music_sens; smin = 10; smax = 100;
            swprintf(buf, 64, L"%d%%", sval);
        } else {
            slabel = tr(STR_SLIDER_SMOOTH);
            sval = g_app.ambient_smooth; smin = 10; smax = 100;
            swprintf(buf, 64, L"%d%%", sval);
        }
        SelectObject(hdc, g_app.font_label);
        SetTextColor(hdc, COL_SECONDARY);
        SetRect(&rc, cx, S(295) + extra, cx + cw, S(313) + extra);
        DrawTextW(hdc, slabel, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(hdc, g_app.font_small);
        SetTextColor(hdc, COL_TEXT);
        DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        draw_slider(hdc, &g_app.rc_ctrl[HIT_SLIDER_CTX], sval, smin, smax, accent,
                    g_app.hover_id == HIT_SLIDER_CTX, g_app.drag_id == HIT_SLIDER_CTX, 1);

        if (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT) {
            int bpct = (g_app.mode == MODE_RAINBOW) ? g_app.rainbow_bright : g_app.ambient_bright;
            SelectObject(hdc, g_app.font_label);
            SetTextColor(hdc, COL_SECONDARY);
            SetRect(&rc, cx, S(338) + extra, cx + cw, S(356) + extra);
            DrawTextW(hdc, tr(STR_SLIDER_BRIGHT), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            SelectObject(hdc, g_app.font_small);
            SetTextColor(hdc, COL_TEXT);
            swprintf(buf, 64, L"%d%%", bpct);
            DrawTextW(hdc, buf, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
            draw_slider(hdc, &g_app.rc_ctrl[HIT_SLIDER_RAINBOW_BRIGHT],
                        bpct, 5, 100, accent,
                        g_app.hover_id == HIT_SLIDER_RAINBOW_BRIGHT,
                        g_app.drag_id == HIT_SLIDER_RAINBOW_BRIGHT, 1);
        }
    }
}

static void paint_settings_tab(HDC hdc, int pad, int inner_w, COLORREF accent) {
    RECT card, rc;
    WCHAR buf[64];
    int cpad = S(12), cx = pad + cpad, cw = inner_w - cpad * 2;
    int i, rad = S(8), brad = S(6);
    int idle_on = (g_app.idle_mode != IDLE_DISABLED);
    const WCHAR *kIdleLabels[3] = { tr(STR_IDLE_DIS), tr(STR_IDLE_DIM), tr(STR_IDLE_OFF) };
    static const int kIdleIds[3] = { HIT_IDLE_DIS, HIT_IDLE_DIM, HIT_IDLE_OFF };
    const WCHAR *kThermalLabels[3] = { tr(STR_THERMAL_ECO), tr(STR_THERMAL_BAL), tr(STR_THERMAL_FULL) };
    static const int kThermalIds[3] = { HIT_THERMAL_ECO, HIT_THERMAL_BAL, HIT_THERMAL_FULL };
    const WCHAR *th_desc = L"";

    /* Card 1: Idle backlight */
    SetRect(&card, pad, S(54), pad + inner_w, S(186));
    draw_round_box(hdc, &card, rad, COL_CARD, COL_BORDER);

    SelectObject(hdc, g_app.font_label);
    SetTextColor(hdc, COL_TEXT);
    SetRect(&rc, cx, S(61), cx + cw, S(78));
    DrawTextW(hdc, tr(STR_IDLE_TITLE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(hdc, g_app.font_small);
    SetTextColor(hdc, COL_MUTED);
    SetRect(&rc, cx, S(78), cx + cw, S(94));
    DrawTextW(hdc, tr(STR_IDLE_DESC), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    for (i = 0; i < 3; i++) {
        int id = kIdleIds[i];
        int active = (g_app.idle_mode == i);
        int hov = (g_app.hover_id == id);
        draw_round_box(hdc, &g_app.rc_ctrl[id], brad,
                       active ? RGB(38, 38, 46) : (hov ? COL_HOVER : RGB(24, 24, 28)),
                       active ? accent : COL_BORDER);
        SetTextColor(hdc, active ? COL_TEXT : COL_SECONDARY);
        DrawTextW(hdc, kIdleLabels[i], -1, &g_app.rc_ctrl[id],
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }

    SetTextColor(hdc, idle_on ? COL_SECONDARY : COL_MUTED);
    SetRect(&rc, cx, S(132), cx + cw - S(110), S(152));
    DrawTextW(hdc, tr(STR_WAIT_TIME), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    draw_round_box(hdc, &g_app.rc_ctrl[HIT_IDLE_MINUS], S(4),
                   g_app.hover_id == HIT_IDLE_MINUS ? COL_HOVER : RGB(24, 24, 28), COL_BORDER);
    SetTextColor(hdc, idle_on ? COL_TEXT : COL_MUTED);
    DrawTextW(hdc, L"-", -1, &g_app.rc_ctrl[HIT_IDLE_MINUS], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    format_idle_sec(g_app.idle_sec, buf, 64);
    SetRect(&rc, g_app.rc_ctrl[HIT_IDLE_MINUS].right, S(132),
            g_app.rc_ctrl[HIT_IDLE_PLUS].left, S(152));
    DrawTextW(hdc, buf, -1, &rc, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    draw_round_box(hdc, &g_app.rc_ctrl[HIT_IDLE_PLUS], S(4),
                   g_app.hover_id == HIT_IDLE_PLUS ? COL_HOVER : RGB(24, 24, 28), COL_BORDER);
    DrawTextW(hdc, L"+", -1, &g_app.rc_ctrl[HIT_IDLE_PLUS], DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    draw_slider(hdc, &g_app.rc_ctrl[HIT_SLIDER_IDLE],
                idle_stop_index(g_app.idle_sec), 0, IDLE_STOP_COUNT - 1, accent,
                g_app.hover_id == HIT_SLIDER_IDLE, g_app.drag_id == HIT_SLIDER_IDLE, idle_on);

    /* Card 2: LED Thermal Care */
    SetRect(&card, pad, S(196), pad + inner_w, S(274));
    draw_round_box(hdc, &card, rad, COL_CARD, COL_BORDER);

    SelectObject(hdc, g_app.font_label);
    SetTextColor(hdc, COL_TEXT);
    SetRect(&rc, cx, S(203), cx + cw, S(221));
    DrawTextW(hdc, tr(STR_THERMAL_TITLE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SelectObject(hdc, g_app.font_small);
    for (i = 0; i < 3; i++) {
        int id = kThermalIds[i];
        int active = (g_app.thermal_mode == i);
        int hov = (g_app.hover_id == id);
        draw_round_box(hdc, &g_app.rc_ctrl[id], brad,
                       active ? RGB(38, 38, 46) : (hov ? COL_HOVER : RGB(24, 24, 28)),
                       active ? accent : COL_BORDER);
        SetTextColor(hdc, active ? COL_TEXT : COL_SECONDARY);
        DrawTextW(hdc, kThermalLabels[i], -1, &g_app.rc_ctrl[id],
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }

    if (g_app.thermal_mode == THERMAL_ECO)       th_desc = tr(STR_THERMAL_DESC_ECO);
    else if (g_app.thermal_mode == THERMAL_FULL) th_desc = tr(STR_THERMAL_DESC_FULL);
    else                                         th_desc = tr(STR_THERMAL_DESC_BAL);
    SetTextColor(hdc, COL_MUTED);
    SetRect(&rc, cx, S(254), cx + cw, S(270));
    DrawTextW(hdc, th_desc, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    /* Card 3: Keyboard shortcuts (toggle + Reset + 4 compact click-to-rebind rows) */
    SetRect(&card, pad, S(284), pad + inner_w, S(426));
    draw_round_box(hdc, &card, rad, COL_CARD, COL_BORDER);

    SelectObject(hdc, g_app.font_label);
    SetTextColor(hdc, COL_TEXT);
    SetRect(&rc, cx, S(289), cx + cw - S(108), S(311));
    DrawTextW(hdc, tr(STR_HOTKEYS_TITLE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SelectObject(hdc, g_app.font_small);
    draw_round_box(hdc, &g_app.rc_ctrl[HIT_HK_RESET], S(4),
                   g_app.hover_id == HIT_HK_RESET ? RGB(44, 44, 52) : RGB(24, 24, 28),
                   g_app.hover_id == HIT_HK_RESET ? RGB(74, 74, 86) : COL_BORDER);
    SetTextColor(hdc, COL_SECONDARY);
    DrawTextW(hdc, tr(STR_RESET), -1, &g_app.rc_ctrl[HIT_HK_RESET], DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    draw_toggle(hdc, &g_app.rc_ctrl[HIT_TOGGLE_HOTKEY], g_app.hotkey_enabled,
                accent, g_app.hover_id == HIT_TOGGLE_HOTKEY);

    {
        const WCHAR *rlabels[4] = {
            tr(STR_HOTKEYS_BRIGHT), tr(STR_HOTKEYS_COLOR),
            tr(STR_HOTKEYS_MODE), tr(STR_HOTKEYS_OFF)
        };
        int ry[4] = { 318, 344, 370, 396 };
        int ri;
        for (ri = 0; ri < 4; ri++) {
            SetTextColor(hdc, g_app.hotkey_enabled ? COL_SECONDARY : COL_MUTED);
            SetRect(&rc, cx, S(ry[ri]), cx + S(78), S(ry[ri] + 22));
            DrawTextW(hdc, rlabels[ri], -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        }
        for (i = 0; i < HK_COUNT; i++) {
            int hid = HIT_HK_0 + i;
            int rec = (g_app.recording_hk == i);
            int hov = (g_app.hover_id == hid);
            int conflict = (g_app.hotkey_enabled && g_app.recording_hk < 0 && !g_app.hk_ok[i]);
            COLORREF fill = rec ? RGB(44, 44, 56) : (hov ? RGB(42, 42, 50) : RGB(24, 24, 28));
            COLORREF border = rec ? accent : (conflict ? RGB(220, 148, 86) : (hov ? RGB(74, 74, 86) : COL_BORDER));
            WCHAR ktxt[64];
            if (rec) wcsncpy(ktxt, tr(STR_HOTKEYS_PRESS), 63);
            else format_hotkey(&g_app.hk[i], ktxt, 64);
            draw_round_box(hdc, &g_app.rc_ctrl[hid], S(4), fill, border);
            SetTextColor(hdc, rec ? COL_TEXT : (conflict ? RGB(236, 174, 118) : (g_app.hotkey_enabled ? COL_TEXT : COL_MUTED)));
            DrawTextW(hdc, ktxt, -1, &g_app.rc_ctrl[hid], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        }
    }

    /* Card 4: Language + Startup + OSD + Updates */
    SetRect(&card, pad, S(434), pad + inner_w, S(564));
    draw_round_box(hdc, &card, rad, COL_CARD, COL_BORDER);

    SelectObject(hdc, g_app.font_small);
    SetTextColor(hdc, COL_SECONDARY);
    SetRect(&rc, cx, S(442), cx + S(78), S(466));
    DrawTextW(hdc, tr(STR_LANG_TITLE), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    draw_round_box(hdc, &g_app.rc_ctrl[HIT_LANG_EN], brad,
                   g_app.lang == LANG_EN ? RGB(38, 38, 46) : (g_app.hover_id == HIT_LANG_EN ? RGB(44, 44, 52) : RGB(24, 24, 28)),
                   g_app.lang == LANG_EN ? accent : (g_app.hover_id == HIT_LANG_EN ? RGB(74, 74, 86) : COL_BORDER));
    SetTextColor(hdc, g_app.lang == LANG_EN ? COL_TEXT : COL_SECONDARY);
    DrawTextW(hdc, L"English", -1, &g_app.rc_ctrl[HIT_LANG_EN], DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    draw_round_box(hdc, &g_app.rc_ctrl[HIT_LANG_ID], brad,
                   g_app.lang == LANG_ID ? RGB(38, 38, 46) : (g_app.hover_id == HIT_LANG_ID ? RGB(44, 44, 52) : RGB(24, 24, 28)),
                   g_app.lang == LANG_ID ? accent : (g_app.hover_id == HIT_LANG_ID ? RGB(74, 74, 86) : COL_BORDER));
    SetTextColor(hdc, g_app.lang == LANG_ID ? COL_TEXT : COL_SECONDARY);
    DrawTextW(hdc, L"Bahasa Indonesia", -1, &g_app.rc_ctrl[HIT_LANG_ID], DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    SetTextColor(hdc, COL_TEXT);
    SetRect(&rc, cx, S(471), cx + cw - S(50), S(495));
    DrawTextW(hdc, tr(STR_STARTUP), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_toggle(hdc, &g_app.rc_ctrl[HIT_TOGGLE_STARTUP], g_app.startup_enabled,
                accent, g_app.hover_id == HIT_TOGGLE_STARTUP);

    SetTextColor(hdc, COL_TEXT);
    SetRect(&rc, cx, S(501), cx + cw - S(50), S(525));
    DrawTextW(hdc, tr(STR_OSD), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    draw_toggle(hdc, &g_app.rc_ctrl[HIT_TOGGLE_OSD], g_app.show_osd,
                accent, g_app.hover_id == HIT_TOGGLE_OSD);

    SetTextColor(hdc, COL_TEXT);
    SetRect(&rc, cx, S(531), cx + S(150), S(555));
    DrawTextW(hdc, g_app.upd.status_msg[0] ? g_app.upd.status_msg : tr(STR_UPDATES),
              -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    draw_round_box(hdc, &g_app.rc_ctrl[HIT_CHECK_UPDATE], S(4),
                   g_app.hover_id == HIT_CHECK_UPDATE ? RGB(44, 44, 52) : RGB(24, 24, 28),
                   g_app.hover_id == HIT_CHECK_UPDATE ? RGB(74, 74, 86) : COL_BORDER);
    SetTextColor(hdc, COL_SECONDARY);
    DrawTextW(hdc, tr(STR_CHECK_NOW), -1, &g_app.rc_ctrl[HIT_CHECK_UPDATE],
              DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    draw_toggle(hdc, &g_app.rc_ctrl[HIT_TOGGLE_AUTOUPD], g_app.auto_update,
                accent, g_app.hover_id == HIT_TOGGLE_AUTOUPD);

    /* Subtle formal creator credit */
    SetTextColor(hdc, COL_MUTED);
    SetRect(&rc, pad, S(569), pad + inner_w, S(584));
    DrawTextW(hdc, tr(STR_CREDIT), -1, &rc, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

static void paint_update_modal(HDC hdc, COLORREF accent) {
    RECT card, rc;
    WCHAR title[64];
    int pad = S(16), inner_w = S(WIN_W) - pad * 2, cpad = S(14);
    int cx = pad + cpad, cw = inner_w - cpad * 2;

    SetRect(&card, pad, S(24), pad + inner_w, S(448));
    draw_round_box(hdc, &card, S(10), COL_CARD, accent);

    SelectObject(hdc, g_app.font_title);
    SetTextColor(hdc, COL_TEXT);
    swprintf(title, 64, tr(STR_UPD_AVAIL_FMT), g_app.upd.version);
    SetRect(&rc, cx, S(42), cx + cw, S(68));
    DrawTextW(hdc, title, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SelectObject(hdc, g_app.font_small);
    SetTextColor(hdc, COL_MUTED);
    SetRect(&rc, cx, S(68), cx + cw, S(86));
    DrawTextW(hdc, tr(STR_UPD_CUR_FMT), -1, &rc,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SelectObject(hdc, g_app.font_label);
    SetTextColor(hdc, COL_SECONDARY);
    SetRect(&rc, cx, S(98), cx + cw, S(118));
    DrawTextW(hdc, tr(STR_UPD_WHATS_NEW), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    {
        RECT box = { cx, S(122), cx + cw, S(388) };
        RECT txt = { cx + S(12), S(132), cx + cw - S(12), S(378) };
        draw_round_box(hdc, &box, S(6), COL_BG, COL_BORDER);
        SelectObject(hdc, g_app.font_small);
        SetTextColor(hdc, COL_SECONDARY);
        DrawTextW(hdc, g_app.upd.notes[0] ? g_app.upd.notes : tr(STR_UPD_NOTES_FALLBACK),
                  -1, &txt, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL);
    }

    draw_round_box(hdc, &g_app.rc_ctrl[HIT_UPD_LATER], S(6),
                   g_app.hover_id == HIT_UPD_LATER ? COL_HOVER : RGB(24, 24, 28), COL_BORDER);
    SelectObject(hdc, g_app.font_text);
    SetTextColor(hdc, COL_SECONDARY);
    DrawTextW(hdc, tr(STR_UPD_LATER), -1, &g_app.rc_ctrl[HIT_UPD_LATER],
              DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    draw_round_box(hdc, &g_app.rc_ctrl[HIT_UPD_NOW], S(6),
                   g_app.hover_id == HIT_UPD_NOW ? accent : RGB(38, 48, 60), accent);
    SetTextColor(hdc, COL_TEXT);
    DrawTextW(hdc, g_app.upd.status == UPD_DOWNLOAD ? tr(STR_UPD_DOWNLOADING) : tr(STR_UPD_NOW),
              -1, &g_app.rc_ctrl[HIT_UPD_NOW], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

static void paint_ui(HDC hdc) {
    RECT client, rc, tab_bg;
    HBRUSH bg_br;
    HPEN div_pen;
    HGDIOBJ old_pen;
    COLORREF accent = active_accent();
    int pad = S(16), inner_w = S(WIN_W) - pad * 2;
    int wh = S(cur_win_h());

    GetClientRect(g_app.hwnd, &client);
    bg_br = CreateSolidBrush(COL_BG);
    FillRect(hdc, &client, bg_br);
    DeleteObject(bg_br);
    SetBkMode(hdc, TRANSPARENT);

    if (g_app.upd.show_modal) {
        paint_update_modal(hdc, accent);
        return;
    }

    SelectObject(hdc, g_app.font_title);
    SetTextColor(hdc, COL_TEXT);
    SetRect(&rc, pad, S(14), pad + S(180), S(42));
    DrawTextW(hdc, APP_TITLE, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    SetRect(&tab_bg, g_app.rc_ctrl[HIT_TAB_CONTROL].left, g_app.rc_ctrl[HIT_TAB_CONTROL].top,
            g_app.rc_ctrl[HIT_TAB_SETTINGS].right, g_app.rc_ctrl[HIT_TAB_SETTINGS].bottom);
    draw_round_box(hdc, &tab_bg, S(6), COL_CARD, COL_BORDER);
    SelectObject(hdc, g_app.font_small);
    draw_round_box(hdc, &g_app.rc_ctrl[g_app.tab == TAB_CONTROL ? HIT_TAB_CONTROL : HIT_TAB_SETTINGS],
                   S(6), COL_HOVER, COL_BORDER);
    SetTextColor(hdc, g_app.tab == TAB_CONTROL ? COL_TEXT : COL_SECONDARY);
    DrawTextW(hdc, tr(STR_TAB_CONTROL), -1, &g_app.rc_ctrl[HIT_TAB_CONTROL], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    SetTextColor(hdc, g_app.tab == TAB_SETTINGS ? COL_TEXT : COL_SECONDARY);
    DrawTextW(hdc, tr(STR_TAB_SETTINGS), -1, &g_app.rc_ctrl[HIT_TAB_SETTINGS], DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    if (g_app.tab == TAB_CONTROL) paint_control_tab(hdc, pad, inner_w, accent);
    else paint_settings_tab(hdc, pad, inner_w, accent);

    div_pen = CreatePen(PS_SOLID, 1, COL_BORDER);
    old_pen = SelectObject(hdc, div_pen);
    MoveToEx(hdc, pad, wh - S(48), NULL);
    LineTo(hdc, S(WIN_W) - pad, wh - S(48));
    SelectObject(hdc, old_pen);
    DeleteObject(div_pen);

    SelectObject(hdc, g_app.font_small);
    SetTextColor(hdc, COL_MUTED);
    SetRect(&rc, pad, wh - S(40), pad + inner_w - S(78), wh - S(12));
    DrawTextW(hdc, tr(STR_FOOTER_HIDE), -1, &rc,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    {
        int hov = (g_app.hover_id == HIT_EXIT);
        draw_round_box(hdc, &g_app.rc_ctrl[HIT_EXIT], S(6),
                       hov ? COL_EXIT_HOVER : COL_CARD,
                       hov ? COL_EXIT_BORDER : COL_BORDER);
        SetTextColor(hdc, hov ? COL_TEXT : COL_SECONDARY);
        DrawTextW(hdc, tr(STR_EXIT), -1, &g_app.rc_ctrl[HIT_EXIT], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }
}

/* ---------- Actions ---------- */

static void set_base_color(COLORREF col, int sync_picker, int update_slot) {
    g_app.base_r = GetRValue(col);
    g_app.base_g = GetGValue(col);
    g_app.base_b = GetBValue(col);
    if (update_slot && g_app.active_slot >= 0 && g_app.active_slot < SLOT_COUNT) {
        g_app.slots[g_app.active_slot] = col;
    }
    if (sync_picker) sync_picker_from_base();
    update_tray_icon();
    if (g_app.mode != MODE_OFF && g_app.idle_state != IDLE_STATE_OFF) {
        on_frame_tick();
    }
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
}

static void cycle_color_slot_dir(int dir) {
    g_app.active_slot = (g_app.active_slot + dir + SLOT_COUNT) % SLOT_COUNT;
    set_base_color(g_app.slots[g_app.active_slot], 1, 0);
    g_app.settings_dirty = 1;
    save_settings();
}

static void reset_default_slots(void) {
    int i;
    for (i = 0; i < SLOT_COUNT; i++) g_app.slots[i] = kDefaultSlots[i];
    set_base_color(g_app.slots[g_app.active_slot], 1, 0);
    g_app.settings_dirty = 1;
    save_settings();
}

static void update_picker_from_x(int id, int x) {
    const RECT *rc = &g_app.rc_ctrl[id];
    int w = rc->right - rc->left;
    float t = (w > 1) ? clamp_f((float)(x - rc->left) / (float)(w - 1), 0.0f, 1.0f) : 0.0f;
    float rf, gf, bf;

    if (id == HIT_PICKER_HUE) g_app.picker_hue = t * 360.0f;
    else g_app.picker_sat = 0.30f + t * 0.70f;

    hsv_to_rgb_f(g_app.picker_hue, g_app.picker_sat, 1.0f, &rf, &gf, &bf);
    g_app.settings_dirty = 1;
    set_base_color(RGB((int)lroundf(rf * 255.0f),
                       (int)lroundf(gf * 255.0f),
                       (int)lroundf(bf * 255.0f)), 0, 1);
}

static void update_slider_from_x(int id, int x) {
    const RECT *rc = &g_app.rc_ctrl[id];
    int pad = S(6), left = rc->left + pad, right = rc->right - pad;
    int clamped = clamp_int(x, left, right);

    if (id == HIT_SLIDER_CTX) {
        if (g_app.mode == MODE_STATIC) {
            int v = clamp_int(5 + MulDiv(clamped - left, 100 - 5, right - left), 5, 100);
            if (v != g_app.static_bright) { g_app.static_bright = v; g_app.settings_dirty = 1; }
        } else if (g_app.mode == MODE_BREATHE) {
            int v = clamp_int(40 + MulDiv(clamped - left, 150 - 40, right - left), 40, 150);
            if (v != g_app.breathe_ds) { g_app.breathe_ds = v; g_app.settings_dirty = 1; }
        } else if (g_app.mode == MODE_RAINBOW) {
            int v = clamp_int(15 + MulDiv(clamped - left, 60 - 15, right - left), 15, 60);
            if (v != g_app.rainbow_s) { g_app.rainbow_s = v; g_app.settings_dirty = 1; }
        } else if (g_app.mode == MODE_MUSIC) {
            int v = clamp_int(10 + MulDiv(clamped - left, 100 - 10, right - left), 10, 100);
            if (v != g_app.music_sens) { g_app.music_sens = v; g_app.settings_dirty = 1; }
        } else if (g_app.mode == MODE_AMBIENT) {
            int v = clamp_int(10 + MulDiv(clamped - left, 100 - 10, right - left), 10, 100);
            if (v != g_app.ambient_smooth) { g_app.ambient_smooth = v; g_app.settings_dirty = 1; }
        }
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    } else if (id == HIT_SLIDER_RAINBOW_BRIGHT) {
        int v = clamp_int(5 + MulDiv(clamped - left, 100 - 5, right - left), 5, 100);
        if (g_app.mode == MODE_AMBIENT) {
            if (v != g_app.ambient_bright) { g_app.ambient_bright = v; g_app.settings_dirty = 1; }
        } else {
            if (v != g_app.rainbow_bright) { g_app.rainbow_bright = v; g_app.settings_dirty = 1; }
        }
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    } else if (id == HIT_SLIDER_IDLE) {
        int idx = clamp_int(MulDiv(clamped - left, IDLE_STOP_COUNT - 1, right - left),
                            0, IDLE_STOP_COUNT - 1);
        if (g_app.idle_sec != kIdleStops[idx]) {
            g_app.idle_sec = kIdleStops[idx];
            g_app.settings_dirty = 1;
        }
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

static void show_tray_menu(void) {
    HMENU menu = CreatePopupMenu();
    POINT pt;
    int cmd;
    if (!menu) return;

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

    GetCursorPos(&pt);
    SetForegroundWindow(g_app.hwnd);
    cmd = (int)TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
                              pt.x, pt.y, 0, g_app.hwnd, NULL);
    PostMessageW(g_app.hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    switch (cmd) {
    case IDM_OPEN:
        ShowWindow(g_app.hwnd, SW_SHOW);
        ShowWindow(g_app.hwnd, SW_RESTORE);
        SetForegroundWindow(g_app.hwnd);
        break;
    case IDM_MODE_STATIC:  apply_mode(MODE_STATIC, 1); break;
    case IDM_MODE_MUSIC:   apply_mode(MODE_MUSIC, 1); break;
    case IDM_MODE_BREATHE: apply_mode(MODE_BREATHE, 1); break;
    case IDM_MODE_RAINBOW: apply_mode(MODE_RAINBOW, 1); break;
    case IDM_MODE_AMBIENT: apply_mode(MODE_AMBIENT, 1); break;
    case IDM_MODE_OFF:     apply_mode(MODE_OFF, 1); break;
    case IDM_EXIT:
        g_app.exiting = 1;
        DestroyWindow(g_app.hwnd);
        break;
    }
}

static void hide_to_tray(void) {
    if (g_app.recording_hk >= 0) {
        g_app.recording_hk = -1;
        apply_hotkeys(g_app.hotkey_enabled);
    }
    save_settings();
    ShowWindow(g_app.hwnd, SW_HIDE);
    trim_memory();
}

static void toggle_window_visibility(void) {
    if (IsWindowVisible(g_app.hwnd) && !IsIconic(g_app.hwnd) && GetForegroundWindow() == g_app.hwnd) {
        hide_to_tray();
    } else {
        ShowWindow(g_app.hwnd, SW_SHOW);
        ShowWindow(g_app.hwnd, SW_RESTORE);
        SetForegroundWindow(g_app.hwnd);
    }
}

static void rearm_after_wake(void) {
    if (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF) return;
    ec_gate_on();
    ec_send_rgb(g_app.ec.cur_r, g_app.ec.cur_g, g_app.ec.cur_b, 1);
    if (g_app.mode == MODE_MUSIC) audio_start();
    set_frame_timer(FRAME_MS);
    on_frame_tick();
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
                HANDLE hfont = AddFontMemResourceEx(ptr, sz, NULL, &count);
                if (hfont) {
                    g_app.font_res[i] = hfont;
                    loaded++;
                }
            }
        }
    }
    g_app.has_poppins = (loaded > 0);
}

static void unload_embedded_fonts(void) {
    int i;
    for (i = 0; i < 2; i++) {
        if (g_app.font_res[i]) {
            RemoveFontMemResourceEx(g_app.font_res[i]);
            g_app.font_res[i] = NULL;
        }
    }
    g_app.has_poppins = 0;
}

static void create_fonts(void) {
    const WCHAR *face = g_app.has_poppins ? L"Poppins" : L"Segoe UI";
    g_app.font_title     = CreateFontW(-S(15), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_label     = CreateFontW(-S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_text      = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_small     = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_osd_title = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_SWISS, face);
    g_app.font_osd_small = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_SWISS, face);
}

static void free_fonts(void) {
    if (g_app.font_title)     { DeleteObject(g_app.font_title);     g_app.font_title = NULL; }
    if (g_app.font_label)     { DeleteObject(g_app.font_label);     g_app.font_label = NULL; }
    if (g_app.font_text)      { DeleteObject(g_app.font_text);      g_app.font_text  = NULL; }
    if (g_app.font_small)     { DeleteObject(g_app.font_small);     g_app.font_small = NULL; }
    if (g_app.font_osd_title) { DeleteObject(g_app.font_osd_title); g_app.font_osd_title = NULL; }
    if (g_app.font_osd_small) { DeleteObject(g_app.font_osd_small); g_app.font_osd_small = NULL; }
}

/* ---------- Lightweight On-Screen Display (OSD) pill ---------- */

static int osd_active_brightness(void) {
    if (g_app.mode == MODE_OFF || g_app.idle_state == IDLE_STATE_OFF) return 0;
    if (g_app.mode == MODE_STATIC)  return g_app.static_bright;
    if (g_app.mode == MODE_RAINBOW) return g_app.rainbow_bright;
    if (g_app.mode == MODE_AMBIENT) return g_app.ambient_bright;
    return g_app.master_bright;
}

static void paint_osd(HDC hdc, int w, int h) {
    RECT rc = { 0, 0, w, h }, tr, bar_bg, bar_fg;
    COLORREF accent = active_accent();
    COLORREF dot_col = (g_app.mode == MODE_OFF) ? RGB(82, 82, 92)
                     : RGB(g_app.base_r, g_app.base_g, g_app.base_b);
    int pct = osd_active_brightness();
    WCHAR pbuf[16];
    HBRUSH br;
    HPEN pen;
    HGDIOBJ obr, open;

    if (g_app.mode == MODE_RAINBOW || g_app.mode == MODE_AMBIENT) dot_col = accent;

    draw_round_box(hdc, &rc, S(12), RGB(22, 22, 25), accent);

    br = CreateSolidBrush(dot_col);
    pen = CreatePen(PS_SOLID, 1, dot_col);
    obr = SelectObject(hdc, br);
    open = SelectObject(hdc, pen);
    Ellipse(hdc, S(14), (h - S(12)) / 2, S(26), (h + S(12)) / 2);
    SelectObject(hdc, obr);
    SelectObject(hdc, open);
    DeleteObject(br);
    DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_app.font_osd_title);
    SetTextColor(hdc, COL_TEXT);
    SetRect(&tr, S(36), S(10), w - S(52), S(32));
    DrawTextW(hdc, mode_name(g_app.mode), -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    swprintf(pbuf, 16, L"%d%%", pct);
    SelectObject(hdc, g_app.font_osd_small);
    SetTextColor(hdc, COL_SECONDARY);
    SetRect(&tr, w - S(52), S(10), w - S(14), S(32));
    DrawTextW(hdc, pbuf, -1, &tr, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    SetRect(&bar_bg, S(36), S(38), w - S(14), S(43));
    draw_round_box(hdc, &bar_bg, S(4), RGB(44, 44, 52), RGB(44, 44, 52));
    if (pct > 0) {
        int fw = MulDiv(pct, bar_bg.right - bar_bg.left, 100);
        if (fw > 0) {
            SetRect(&bar_fg, bar_bg.left, bar_bg.top, bar_bg.left + fw, bar_bg.bottom);
            draw_round_box(hdc, &bar_fg, S(4), accent, accent);
        }
    }
}

static LRESULT CALLBACK osd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT rc;
        HDC hdc = BeginPaint(hwnd, &ps);
        GetClientRect(hwnd, &rc);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HGDIOBJ old_bmp = SelectObject(mem, bmp);
        paint_osd(mem, rc.right, rc.bottom);
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old_bmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wp == TIMER_OSD_HOLD_ID) {
            KillTimer(hwnd, TIMER_OSD_HOLD_ID);
            SetTimer(hwnd, TIMER_OSD_FADE_ID, OSD_FADE_MS, NULL);
        } else if (wp == TIMER_OSD_FADE_ID) {
            g_app.osd_alpha -= 32;
            if (g_app.osd_alpha <= 0) {
                KillTimer(hwnd, TIMER_OSD_FADE_ID);
                ShowWindow(hwnd, SW_HIDE);
                if (!IsWindowVisible(g_app.hwnd)) trim_memory();
            } else {
                SetLayeredWindowAttributes(hwnd, 0, (BYTE)g_app.osd_alpha, LWA_ALPHA);
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void osd_show(void) {
    RECT wa;
    int ow = S(OSD_W), oh = S(OSD_H), ox, oy;
    if (!g_app.show_osd) return;

    if (!g_app.osd_hwnd) {
        DWORD corner = DWMWCP_ROUND;
        WNDCLASSEXW owc;
        ZeroMemory(&owc, sizeof(owc));
        owc.cbSize = sizeof(owc);
        owc.lpfnWndProc = osd_proc;
        owc.hInstance = g_app.hinst;
        owc.lpszClassName = OSD_CLASS;
        RegisterClassExW(&owc);
        g_app.osd_hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
            OSD_CLASS, L"", WS_POPUP,
            0, 0, ow, oh, g_app.hwnd, NULL, g_app.hinst, NULL);
        if (!g_app.osd_hwnd) return;
        DwmSetWindowAttribute(g_app.osd_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    }

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    ox = wa.left + ((wa.right - wa.left) - ow) / 2;
    oy = wa.bottom - oh - S(28);
    KillTimer(g_app.osd_hwnd, TIMER_OSD_HOLD_ID);
    KillTimer(g_app.osd_hwnd, TIMER_OSD_FADE_ID);
    g_app.osd_alpha = 242;
    SetLayeredWindowAttributes(g_app.osd_hwnd, 0, (BYTE)g_app.osd_alpha, LWA_ALPHA);
    SetWindowPos(g_app.osd_hwnd, HWND_TOPMOST, ox, oy, ow, oh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_app.osd_hwnd, NULL, FALSE);
    UpdateWindow(g_app.osd_hwnd);
    SetTimer(g_app.osd_hwnd, TIMER_OSD_HOLD_ID, OSD_HOLD_MS, NULL);
}

/* ---------- Window procedure ---------- */

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        BOOL dark = TRUE;
        DWORD corner = DWMWCP_ROUND;
        g_app.hwnd = hwnd;
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        g_app.power_notify = RegisterPowerSettingNotification(
            hwnd, &kGUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
        load_embedded_fonts();
        create_fonts();
        init_window_icons();
        compute_layout();
        update_tray_icon();
        apply_hotkeys(g_app.hotkey_enabled);
        if (g_app.auto_update) {
            SetTimer(hwnd, TIMER_AUTOUPD_ID, 3000, NULL);
        }
        return 0;
    }

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            SetCursor(LoadCursorW(NULL, hit_test(pt) != HIT_NONE ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT client;
        HDC hdc = BeginPaint(hwnd, &ps);
        GetClientRect(hwnd, &client);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, client.right, client.bottom);
        HGDIOBJ old_bmp = SelectObject(mem, bmp);

        paint_ui(mem);
        BitBlt(hdc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);

        SelectObject(mem, old_bmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int hit;

        if (!g_app.tracking_mouse) {
            TRACKMOUSEEVENT tme;
            ZeroMemory(&tme, sizeof(tme));
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            g_app.tracking_mouse = 1;
        }

        if (g_app.drag_id == HIT_SLIDER_CTX || g_app.drag_id == HIT_SLIDER_RAINBOW_BRIGHT || g_app.drag_id == HIT_SLIDER_IDLE) {
            update_slider_from_x(g_app.drag_id, pt.x);
            return 0;
        }
        if (g_app.drag_id == HIT_PICKER_HUE || g_app.drag_id == HIT_PICKER_SAT) {
            update_picker_from_x(g_app.drag_id, pt.x);
            return 0;
        }

        hit = hit_test(pt);
        if (hit != g_app.hover_id) {
            g_app.hover_id = hit;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        g_app.tracking_mouse = 0;
        if (g_app.hover_id != HIT_NONE) {
            g_app.hover_id = HIT_NONE;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int hit = hit_test(pt);

        switch (hit) {
        case HIT_TAB_CONTROL:
            g_app.tab = TAB_CONTROL;
            resize_window_to_state();
            compute_layout();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_TAB_SETTINGS:
            g_app.tab = TAB_SETTINGS;
            g_app.startup_enabled = startup_read_reg();
            resize_window_to_state();
            compute_layout();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_MODE_STATIC:  apply_mode(MODE_STATIC, 1); compute_layout(); break;
        case HIT_MODE_MUSIC:   apply_mode(MODE_MUSIC, 1); compute_layout(); break;
        case HIT_MODE_BREATHE: apply_mode(MODE_BREATHE, 1); compute_layout(); break;
        case HIT_MODE_RAINBOW: apply_mode(MODE_RAINBOW, 1); compute_layout(); break;
        case HIT_MODE_AMBIENT: apply_mode(MODE_AMBIENT, 1); compute_layout(); break;
        case HIT_MODE_OFF:     apply_mode(MODE_OFF, 1); compute_layout(); break;
        case HIT_SWATCH_0: case HIT_SWATCH_1: case HIT_SWATCH_2:
        case HIT_SWATCH_3: case HIT_SWATCH_4: case HIT_SWATCH_5: {
            int slot = hit - HIT_SWATCH_0;
            COLORREF c = g_app.slots[slot];
            if (g_app.active_slot != slot ||
                g_app.base_r != GetRValue(c) ||
                g_app.base_g != GetGValue(c) ||
                g_app.base_b != GetBValue(c)) {
                g_app.active_slot = slot;
                g_app.settings_dirty = 1;
                set_base_color(c, 1, 0);
                save_settings();
            }
            break;
        }
        case HIT_CUSTOM:
            g_app.picker_open = !g_app.picker_open;
            if (g_app.picker_open) sync_picker_from_base();
            resize_window_to_state();
            compute_layout();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_RESET_SLOTS:
            reset_default_slots();
            break;
        case HIT_PICKER_HUE:
        case HIT_PICKER_SAT:
            g_app.drag_id = hit;
            SetCapture(hwnd);
            update_picker_from_x(hit, pt.x);
            break;
        case HIT_SLIDER_CTX:
        case HIT_SLIDER_RAINBOW_BRIGHT:
        case HIT_SLIDER_IDLE:
            g_app.drag_id = hit;
            SetCapture(hwnd);
            update_slider_from_x(hit, pt.x);
            break;
        case HIT_IDLE_DIS:
        case HIT_IDLE_DIM:
        case HIT_IDLE_OFF:
            if (g_app.idle_mode != (hit - HIT_IDLE_DIS)) {
                g_app.idle_mode = hit - HIT_IDLE_DIS;
                g_app.settings_dirty = 1;
                save_settings();
            }
            g_app.last_kb_tick = GetTickCount64();
            if (g_app.idle_mode == IDLE_DISABLED && g_app.mode != MODE_OFF) {
                if (g_app.idle_state == IDLE_STATE_OFF) {
                    ec_gate_on();
                    set_frame_timer(FRAME_MS);
                }
                g_app.idle_state = IDLE_STATE_ACTIVE;
                g_app.idle_fade = 1.0f;
            } else if (g_app.idle_state == IDLE_STATE_OFF && g_app.idle_mode == IDLE_DIM && mode_uses_idle(g_app.mode)) {
                ec_gate_on();
                g_app.idle_state = IDLE_STATE_DIMMED;
                g_app.idle_fade = 0.15f;
                set_frame_timer(FRAME_MS);
            }
            sync_raw_input_registration();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_IDLE_MINUS: {
            int idx = idle_stop_index(g_app.idle_sec);
            if (idx > 0) {
                g_app.idle_sec = kIdleStops[idx - 1];
                g_app.settings_dirty = 1;
                save_settings();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        case HIT_IDLE_PLUS: {
            int idx = idle_stop_index(g_app.idle_sec);
            if (idx < IDLE_STOP_COUNT - 1) {
                g_app.idle_sec = kIdleStops[idx + 1];
                g_app.settings_dirty = 1;
                save_settings();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        case HIT_THERMAL_ECO:
        case HIT_THERMAL_BAL:
        case HIT_THERMAL_FULL:
            if (g_app.thermal_mode != (hit - HIT_THERMAL_ECO)) {
                g_app.thermal_mode = hit - HIT_THERMAL_ECO;
                g_app.ec.has_prev = 0;
                g_app.settings_dirty = 1;
                save_settings();
            }
            if (g_app.mode != MODE_OFF && g_app.idle_state != IDLE_STATE_OFF) on_frame_tick();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_LANG_EN:
        case HIT_LANG_ID:
            if (g_app.lang != (hit - HIT_LANG_EN)) {
                g_app.lang = hit - HIT_LANG_EN;
                g_app.settings_dirty = 1;
                save_settings();
                update_tray_icon();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case HIT_TOGGLE_STARTUP:
            if (startup_set_reg(!g_app.startup_enabled)) g_app.startup_enabled = startup_read_reg();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_TOGGLE_OSD:
            g_app.show_osd = !g_app.show_osd;
            g_app.settings_dirty = 1;
            save_settings();
            if (g_app.show_osd) osd_show();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_TOGGLE_HOTKEY:
            g_app.recording_hk = -1;
            apply_hotkeys(!g_app.hotkey_enabled);
            g_app.settings_dirty = 1;
            save_settings();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_HK_RESET:
            reset_default_hotkeys();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_HK_0: case HIT_HK_1: case HIT_HK_2: case HIT_HK_3:
        case HIT_HK_4: case HIT_HK_5: case HIT_HK_6: {
            int idx = hit - HIT_HK_0;
            g_app.recording_hk = (g_app.recording_hk == idx) ? -1 : idx;
            apply_hotkeys(g_app.hotkey_enabled); /* unregisters while recording */
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        }
        case HIT_TOGGLE_AUTOUPD:
            g_app.auto_update = !g_app.auto_update;
            g_app.settings_dirty = 1;
            save_settings();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_CHECK_UPDATE:
            start_update_check(1);
            break;
        case HIT_UPD_LATER:
            g_app.upd.show_modal = 0;
            resize_window_to_state();
            compute_layout();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_UPD_NOW:
            start_update_download();
            break;
        case HIT_EXIT:
            g_app.exiting = 1;
            DestroyWindow(hwnd);
            break;
        }
        return 0;
    }

    case WM_LBUTTONUP:
        if (g_app.drag_id != HIT_NONE) {
            g_app.drag_id = HIT_NONE;
            ReleaseCapture();
            save_settings();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int hit, d;
        ScreenToClient(hwnd, &pt);
        hit = hit_test(pt);
        d = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
        if (hit == HIT_SLIDER_CTX) {
            int changed = 0;
            if (g_app.mode == MODE_STATIC) {
                int v = step_brightness_pct(g_app.static_bright, d);
                if (v != g_app.static_bright) { g_app.static_bright = v; changed = 1; }
            } else if (g_app.mode == MODE_BREATHE) {
                int v = clamp_int(g_app.breathe_ds + d * 5, 40, 150);
                if (v != g_app.breathe_ds) { g_app.breathe_ds = v; changed = 1; }
            } else if (g_app.mode == MODE_RAINBOW) {
                int v = clamp_int(g_app.rainbow_s + d * 5, 15, 60);
                if (v != g_app.rainbow_s) { g_app.rainbow_s = v; changed = 1; }
            } else if (g_app.mode == MODE_MUSIC) {
                int v = clamp_int(g_app.music_sens + d * 5, 10, 100);
                if (v != g_app.music_sens) { g_app.music_sens = v; changed = 1; }
            } else if (g_app.mode == MODE_AMBIENT) {
                int v = clamp_int(g_app.ambient_smooth + d * 5, 10, 100);
                if (v != g_app.ambient_smooth) { g_app.ambient_smooth = v; changed = 1; }
            }
            if (changed) { g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); }
        } else if (hit == HIT_SLIDER_RAINBOW_BRIGHT) {
            if (g_app.mode == MODE_AMBIENT) {
                int v = step_brightness_pct(g_app.ambient_bright, d);
                if (v != g_app.ambient_bright) {
                    g_app.ambient_bright = v;
                    g_app.settings_dirty = 1;
                    save_settings();
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else {
                int v = step_brightness_pct(g_app.rainbow_bright, d);
                if (v != g_app.rainbow_bright) {
                    g_app.rainbow_bright = v;
                    g_app.settings_dirty = 1;
                    save_settings();
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
        } else if (hit == HIT_SLIDER_IDLE) {
            int idx = clamp_int(idle_stop_index(g_app.idle_sec) + d, 0, IDLE_STOP_COUNT - 1);
            if (g_app.idle_sec != kIdleStops[idx]) {
                g_app.idle_sec = kIdleStops[idx];
                g_app.settings_dirty = 1;
                save_settings();
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (g_app.recording_hk >= 0) {
            UINT vk = (UINT)wp;
            if (vk == VK_ESCAPE) {
                g_app.recording_hk = -1;
                apply_hotkeys(g_app.hotkey_enabled);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU &&
                vk != VK_LSHIFT && vk != VK_RSHIFT && vk != VK_LCONTROL &&
                vk != VK_RCONTROL && vk != VK_LMENU && vk != VK_RMENU &&
                vk != VK_LWIN && vk != VK_RWIN) {
                UINT mod = 0;
                if (GetKeyState(VK_CONTROL) & 0x8000) mod |= MOD_CONTROL;
                if (GetKeyState(VK_MENU)    & 0x8000) mod |= MOD_ALT;
                if (GetKeyState(VK_SHIFT)   & 0x8000) mod |= MOD_SHIFT;
                g_app.hk[g_app.recording_hk].mod = mod;
                g_app.hk[g_app.recording_hk].vk  = vk;
                g_app.recording_hk = -1;
                g_app.settings_dirty = 1;
                apply_hotkeys(g_app.hotkey_enabled);
                save_settings();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
            if (g_app.upd.show_modal) {
                g_app.upd.show_modal = 0;
                resize_window_to_state();
                compute_layout();
                InvalidateRect(hwnd, NULL, FALSE);
            } else {
                hide_to_tray();
            }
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
        /* Keyboard-only idle reset & wake (do NOT inspect or log key codes). */
        if (mode_uses_idle(g_app.mode) && g_app.idle_mode != IDLE_DISABLED) {
            g_app.last_kb_tick = GetTickCount64();
            if (g_app.idle_state == IDLE_STATE_OFF) {
                g_app.idle_state = IDLE_STATE_ACTIVE;
                QueryPerformanceCounter(&g_app.last_tick_qpc);
                ec_gate_on();
                set_frame_timer(FRAME_MS);
                on_frame_tick();
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);

    case WM_TIMER:
        if (wp == TIMER_FRAME_ID) {
            on_frame_tick();
        } else if (wp == TIMER_AUTOUPD_ID) {
            KillTimer(hwnd, TIMER_AUTOUPD_ID);
            if (g_app.auto_update) start_update_check(0);
        }
        return 0;

    case WM_UPDATE_RESULT:
        if (g_app.upd.status == UPD_AVAILABLE) {
            g_app.upd.show_modal = 1;
            resize_window_to_state();
            compute_layout();
            if (!IsWindowVisible(hwnd)) {
                WCHAR msg_b[128];
                swprintf(msg_b, 128, tr(STR_UPD_BALLOON_FMT), g_app.upd.version);
                show_tray_balloon(tr(STR_UPD_BALLOON_TITLE), msg_b);
            }
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_UPDATE_READY:
        if (wp != 0) {
            WCHAR cmd[MAX_PATH * 3 + 256];
            WCHAR tmp_path[MAX_PATH + 8];
            STARTUPINFOW si;
            PROCESS_INFORMATION pi;
            ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
            ZeroMemory(&pi, sizeof(pi));
            swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path);
            /* Retry loop (up to 20 attempts) waits for process exit, replaces exe, and relaunches visibly. */
            swprintf(cmd, MAX_PATH * 3 + 256,
                     L"cmd.exe /d /c for /L %%i in (1,1,20) do (ping -n 2 127.0.0.1 >nul & move /y \"%ls\" \"%ls\" >nul 2>&1 && (start \"\" \"%ls\" & exit /b 0))",
                     tmp_path, g_app.exe_path, g_app.exe_path);
            save_settings();
            ec_led_off();
            if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
                g_app.exiting = 1;
                DestroyWindow(hwnd);
                return 0;
            }
        }
        g_app.upd.status = UPD_ERROR;
        wcsncpy(g_app.upd.status_msg, tr(STR_DL_FAIL), 63);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_TRAYICON:
        if (lp == WM_LBUTTONUP) toggle_window_visibility();
        else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) show_tray_menu();
        else if (lp == NIN_BALLOONUSERCLICK && g_app.upd.status == UPD_AVAILABLE) {
            g_app.upd.show_modal = 1;
            resize_window_to_state();
            compute_layout();
            ShowWindow(hwnd, SW_SHOW);
            ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
            g_app.power_display_off = 0;
            rearm_after_wake();
        } else if (wp == PBT_POWERSETTINGCHANGE && lp != 0) {
            POWERBROADCAST_SETTING *pbs = (POWERBROADCAST_SETTING *)lp;
            if (IsEqualGUID(&pbs->PowerSetting, &kGUID_CONSOLE_DISPLAY_STATE) &&
                pbs->DataLength >= sizeof(DWORD)) {
                DWORD state = *(const DWORD *)pbs->Data;
                if (state == 0) g_app.power_display_off = 1;
                else if (g_app.power_display_off) {
                    g_app.power_display_off = 0;
                    rearm_after_wake();
                }
            }
        }
        return TRUE;

    case WM_COMMAND:
        if (LOWORD(wp) == IDM_EXIT) {
            g_app.exiting = 1;
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_CLOSE:
        if (!g_app.exiting) { hide_to_tray(); return 0; }
        DestroyWindow(hwnd);
        return 0;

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
        if (g_app.power_notify) {
            UnregisterPowerSettingNotification(g_app.power_notify);
            g_app.power_notify = NULL;
        }
        if (g_app.osd_hwnd) {
            DestroyWindow(g_app.osd_hwnd);
            g_app.osd_hwnd = NULL;
        }
        remove_tray_icon();
        free_fonts();
        unload_embedded_fonts();
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ---------- Entry point ---------- */

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE hprev, LPWSTR cmdline, int show) {
    WNDCLASSEXW wc;
    RECT wr;
    int win_w, win_h, sx, sy, start_tray = 0;
    MSG msg;
    HRESULT co_hr;

    (void)hprev; (void)show;
    if (cmdline && wcsstr(cmdline, L"--tray") != NULL) start_tray = 1;

    SetProcessDPIAware();

    g_app.mutex = CreateMutexW(NULL, TRUE, MUTEX_NAME);
    if (g_app.mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(APP_CLASS, NULL);
        if (existing) {
            ShowWindow(existing, SW_SHOW);
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        CloseHandle(g_app.mutex);
        return 0;
    }

    co_hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    QueryPerformanceFrequency(&g_app.qpc_freq);

    {
        HDC hdc = GetDC(NULL);
        g_app.dpi = hdc ? (UINT)GetDeviceCaps(hdc, LOGPIXELSX) : 96;
        if (hdc) ReleaseDC(NULL, hdc);
        if (g_app.dpi < 96) g_app.dpi = 96;
    }

    g_app.hinst = hinst;
    init_paths();
    load_settings();
    ec_init();

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = APP_CLASS;
    wc.style = CS_HREDRAW | CS_VREDRAW;

    if (!RegisterClassExW(&wc)) {
        if (SUCCEEDED(co_hr)) CoUninitialize();
        if (g_app.mutex) CloseHandle(g_app.mutex);
        return 1;
    }

    SetRect(&wr, 0, 0, S(WIN_W), S(cur_win_h()));
    AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
    win_w = wr.right - wr.left;
    win_h = wr.bottom - wr.top;
    sx = (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2;
    sy = (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2;

    g_app.hwnd = CreateWindowExW(
        0, APP_CLASS, APP_TITLE,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        sx, sy, win_w, win_h,
        NULL, NULL, hinst, NULL);

    if (!g_app.hwnd) {
        ec_close();
        if (SUCCEEDED(co_hr)) CoUninitialize();
        if (g_app.mutex) CloseHandle(g_app.mutex);
        return 1;
    }

    apply_mode(g_app.mode, 0);
    if (start_tray) {
        ShowWindow(g_app.hwnd, SW_HIDE);
        trim_memory();
    } else {
        ShowWindow(g_app.hwnd, SW_SHOW);
        UpdateWindow(g_app.hwnd);
    }

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (SUCCEEDED(co_hr)) CoUninitialize();
    if (g_app.mutex) {
        ReleaseMutex(g_app.mutex);
        CloseHandle(g_app.mutex);
    }
    return (int)msg.wParam;
}
