#include "hub.h"
#include <gdiplus/gdiplus.h>
#include <winhttp.h>

/* Explicit Power Setting GUIDs (avoid INITGUID collisions) */
static const GUID kGUID_CONSOLE_DISPLAY_STATE =
    {0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};
static const GUID kGUID_ACDC_POWER_SOURCE =
    {0x5d3e9a59, 0xe9d5, 0x4b00, {0xa6, 0xbd, 0xff, 0x34, 0xff, 0x51, 0x65, 0x48}};

/* ---------- Constants & Layout Metrics (96 DPI logical pixels) ---------- */

#define WIN_W               416
#define HEADER_H            54
#define FOOTER_H            46
#define WIN_H_CTRL_1S       466
#define WIN_H_CTRL_2S       510
#define PICKER_EXTRA_H      74
#define WIN_H_DISPLAY       530
#define WIN_H_SETTINGS      560
#define SETTINGS_CONTENT_H  854

#define WIN_H_UPDATE        476

#define OSD_W               260
#define OSD_H               62
#define OSD_HOLD_MS         1500
#define OSD_FADE_MS         25

#define TIMER_FRAME_ID      1
#define TIMER_AUTOUPD_ID    2
#define TIMER_OSD_HOLD_ID   3
#define TIMER_OSD_FADE_ID   4
#define TIMER_HK_RETRY_ID   5
#define TIMER_BOOT_SETTLE_ID 6

#define TRAY_UID            1
#define IDM_OPEN            100
#define IDM_MODE_MUSIC      101
#define IDM_MODE_BREATHE    102
#define IDM_MODE_RAINBOW    103
#define IDM_MODE_AMBIENT    104
#define IDM_MODE_OFF        105
#define IDM_EXIT            106
#define IDM_MODE_STATIC     107
#define IDM_DIMMER_TOG      108
#define IDM_HZ_TOG          109

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef NIN_BALLOONUSERCLICK
#define NIN_BALLOONUSERCLICK (WM_USER + 5)
#endif
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#ifndef WM_WTSSESSION_CHANGE
#define WM_WTSSESSION_CHANGE 0x02B1
#endif
#ifndef WTS_SESSION_LOCK
#define WTS_SESSION_LOCK 0x7
#endif
#ifndef WTS_SESSION_UNLOCK
#define WTS_SESSION_UNLOCK 0x8
#endif
#ifndef NOTIFY_FOR_THIS_SESSION
#define NOTIFY_FOR_THIS_SESSION 0
#endif

static const COLORREF kDefaultSlots[HUB_SLOT_COUNT] = {
    RGB(255, 0, 0),    /* Red */
    RGB(0, 43, 255),   /* Blue */
    RGB(255, 230, 0),  /* Yellow */
    RGB(157, 0, 255),  /* Purple */
    RGB(0, 255, 0),    /* Green */
    RGB(0, 229, 255)   /* Cyan (default active) */
};

static const int kIdleStops[] = { 1, 2, 3, 5, 10, 15, 30, 60, 120, 180, 300 };
#define IDLE_STOP_COUNT ((int)(sizeof(kIdleStops) / sizeof(kIdleStops[0])))

static const HubHotkey kDefaultHotkeys[HUB_HK_COUNT] = {
    { MOD_ALT | MOD_SHIFT,   VK_UP    }, /* Bright + */
    { MOD_ALT | MOD_SHIFT,   VK_DOWN  }, /* Bright - */
    { MOD_ALT | MOD_SHIFT,   VK_RIGHT }, /* Color next */
    { MOD_ALT | MOD_SHIFT,   VK_LEFT  }, /* Color prev */
    { MOD_CONTROL | MOD_ALT, VK_RIGHT }, /* Mode next */
    { MOD_CONTROL | MOD_ALT, VK_LEFT  }, /* Mode prev */
    { MOD_CONTROL | MOD_ALT, VK_DOWN  }, /* Toggle off */
    { MOD_CONTROL | MOD_ALT, VK_OEM_4 }, /* Dimmer darker [ */
    { MOD_CONTROL | MOD_ALT, VK_OEM_6 }, /* Dimmer brighter ] */
    { MOD_CONTROL | MOD_ALT, VK_OEM_5 }, /* Toggle dimmer \ */
    { MOD_CONTROL | MOD_ALT, 'R'      }  /* Toggle refresh rate */
};

/* ---------- Bilingual Formal Strings (EN / ID — zero jargon, zero !) ---------- */

enum {
    STR_TAB_RGB = 0, STR_TAB_DISPLAY, STR_TAB_SETTINGS,
    STR_MODE, STR_MODE_STATIC, STR_MODE_BREATHE, STR_MODE_RAINBOW,
    STR_MODE_MUSIC, STR_MODE_AMBIENT, STR_MODE_OFF,
    STR_HINT_STATIC, STR_HINT_BREATHE, STR_HINT_RAINBOW,
    STR_HINT_MUSIC, STR_HINT_AMBIENT, STR_HINT_OFF,
    STR_COLOR, STR_AUTO, STR_EDIT, STR_HUE, STR_SATURATION, STR_RESET,
    STR_COLOR_MODE, STR_STATIC_COL, STR_DYNAMIC_COL,
    STR_SLIDER_BRIGHT, STR_SLIDER_BREATHE, STR_SLIDER_SPEED,
    STR_SLIDER_MUSIC, STR_SLIDER_SMOOTH, STR_OFF_RESUME,
    STR_ST_ACTIVE, STR_ST_OFF, STR_ST_IDLE, STR_ST_FADING, STR_ST_DIMMED,
    STR_ST_LISTENING, STR_ST_AUDIO_WAIT, STR_ST_KB_UNAVAIL, STR_ST_FN_SYNC,
    STR_ST_LOW_BATT, STR_ST_ALERT,

    STR_DIMMER_TITLE, STR_DIMMER_LEVEL, STR_DIMMER_HINT,
    STR_DIMMER_ON, STR_DIMMER_OFF,
    STR_RR_TITLE, STR_TARGET_MON, STR_DEFAULT_60, STR_AC_ONLY_144,
    STR_ADD_APP, STR_WHITELIST_EMPTY, STR_RR_HINT, STR_RR_MANUAL,

    STR_APPEARANCE, STR_THEME, STR_THEME_SYS, STR_THEME_DARK, STR_THEME_LIGHT,
    STR_LANGUAGE, STR_BEHAVIOR, STR_STARTUP, STR_RESTORE_SLEEP, STR_CLOSE_TRAY,
    STR_OSD, STR_IDLE_TITLE, STR_IDLE_DIS, STR_IDLE_DIM, STR_IDLE_OFF, STR_WAIT_TIME,
    STR_THERMAL_TITLE, STR_THERMAL_ECO, STR_THERMAL_BAL, STR_THERMAL_FULL,
    STR_THERMAL_DESC_ECO, STR_THERMAL_DESC_BAL, STR_THERMAL_DESC_FULL,
    STR_BATT_TITLE, STR_LOW_BATT_OFF, STR_LOW_BATT_THRESH,
    STR_FULL_BLINK,
    STR_HOTKEYS_TITLE, STR_HK_BRIGHT, STR_HK_COLOR, STR_HK_MODE, STR_HK_OFF,
    STR_HK_DIMMER, STR_HK_DIM_TOG, STR_HK_HZ, STR_HK_PRESS,
    STR_UPDATES, STR_CHECK_NOW, STR_CHECKING, STR_UPTODATE,
    STR_NET_OFFLINE, STR_RATE_LIMITED, STR_UPD_FAIL, STR_DL_FAIL,
    STR_UPD_AVAIL_FMT, STR_UPD_CUR_FMT, STR_UPD_WHATS_NEW, STR_UPD_NOTES_FALLBACK,
    STR_UPD_LATER, STR_UPD_NOW, STR_UPD_DOWNLOADING,
    STR_UPD_BALLOON_TITLE, STR_UPD_BALLOON_FMT,
    STR_FOOTER_TRAY, STR_EXIT, STR_TRAY_OPEN, STR_TRAY_DIMMER, STR_TRAY_HZ,
    STR_OSD_OFF, STR_OSD_ON, STR_OSD_DIMMER, STR_OSD_REFRESH,
    STR_SECONDS, STR_MINUTES,
    STR_COUNT
};

static const WCHAR *kStr[STR_COUNT][2] = {
    { L"RGB",                              L"RGB" },
    { L"Display",                          L"Layar" },
    { L"Settings",                         L"Pengaturan" },
    { L"Mode",                             L"Mode" },
    { L"Static",                           L"Statis" },
    { L"Slow Breathe",                     L"Napas Pelan" },
    { L"Slow Rainbow",                     L"Pelangi Pelan" },
    { L"Music Sync",                       L"Sinkron Musik" },
    { L"Screen Ambient",                   L"Ambien Layar" },
    { L"Off",                              L"Mati" },
    { L"Solid color with adjustable brightness.", L"Warna tetap dengan kecerahan yang dapat diatur." },
    { L"Gentle fade using the selected color.",   L"Peredupan halus menggunakan warna pilihan." },
    { L"Smooth drift across the color spectrum.", L"Transisi halus melintasi spektrum warna." },
    { L"Pulses smoothly with system audio.",      L"Berdenyut halus mengikuti audio sistem." },
    { L"Matches average screen colors smoothly.", L"Menyesuaikan warna rata-rata layar secara halus." },
    { L"Keyboard backlight is turned off.",       L"Lampu latar papan ketik dimatikan." },
    { L"Color",                            L"Warna" },
    { L"Auto",                             L"Otomatis" },
    { L"Edit",                             L"Ubah" },
    { L"Hue",                              L"Rona" },
    { L"Saturation",                       L"Saturasi" },
    { L"Reset",                            L"Reset" },
    { L"Color mode",                       L"Mode warna" },
    { L"Static",                           L"Statis" },
    { L"Dynamic",                          L"Dinamis" },
    { L"Brightness",                       L"Kecerahan" },
    { L"Cycle speed",                      L"Durasi siklus" },
    { L"Cycle speed",                      L"Durasi siklus" },
    { L"Sensitivity",                      L"Sensitivitas" },
    { L"Smoothing",                        L"Penghalusan" },
    { L"Select any mode above to resume.", L"Pilih salah satu mode di atas untuk menyalakan." },
    { L"Active",                           L"Aktif" },
    { L"Off",                              L"Mati" },
    { L"Idle off",                         L"Siaga mati" },
    { L"Fading",                           L"Meredup" },
    { L"Dimmed",                           L"Redup" },
    { L"Listening",                        L"Mendengarkan" },
    { L"Waiting",                          L"Menunggu" },
    { L"Unavailable",                      L"Tidak tersedia" },
    { L"Paused",                           L"Dijeda" },
    { L"Low battery",                      L"Baterai rendah" },
    { L"Battery alert",                    L"Notifikasi daya" },

    { L"Extra Dimmer",                     L"Peredup Ekstra" },
    { L"Dimmer level",                     L"Tingkat peredup" },
    { L"%ls / %ls / %ls",                  L"%ls / %ls / %ls" },
    { L"On",                               L"Aktif" },
    { L"Off",                              L"Mati" },
    { L"Smart Refresh Rate",               L"Refresh Rate Pintar" },
    { L"Target monitor",                   L"Monitor target" },
    { L"Default 60 Hz",                    L"Standar 60 Hz" },
    { L"144 Hz only while charging",       L"144 Hz hanya saat mengisi daya" },
    { L"Add App",                          L"Tambah Aplikasi" },
    { L"No applications added yet.",       L"Belum ada aplikasi ditambahkan." },
    { L"%ls toggles refresh rate.",        L"%ls menukar refresh rate." },
    { L"Manual",                           L"Manual" },

    { L"Appearance",                       L"Tampilan" },
    { L"Theme",                            L"Tema" },
    { L"System",                           L"Sistem" },
    { L"Dark",                             L"Gelap" },
    { L"Light",                            L"Terang" },
    { L"Language",                         L"Bahasa" },
    { L"Behavior",                         L"Perilaku" },
    { L"Start with Windows",               L"Mulai bersama Windows" },
    { L"Restore after sleep",              L"Pulihkan setelah tidur" },
    { L"Minimize to tray on close",        L"Sembunyikan ke baki saat ditutup" },
    { L"On-screen indicator",              L"Indikator di layar" },
    { L"Idle backlight",                   L"Lampu saat diam" },
    { L"Disabled",                         L"Nonaktif" },
    { L"Auto-Dim",                         L"Redup" },
    { L"Auto-Off",                         L"Mati" },
    { L"Wait time",                        L"Waktu tunggu" },
    { L"LED thermal care",                 L"Perawatan suhu LED" },
    { L"Eco",                              L"Hemat" },
    { L"Balanced",                         L"Seimbang" },
    { L"Full",                             L"Penuh" },
    { L"Lowest heat for long sessions.",   L"Suhu terendah untuk pemakaian lama." },
    { L"Gentle power cap for daily use.",  L"Batas daya seimbang untuk pemakaian harian." },
    { L"Full brightness output allowed.",  L"Kecerahan penuh diizinkan." },
    { L"Smart Battery Alerts",             L"Notifikasi Baterai Pintar" },
    { L"Low battery auto-off",             L"Mati otomatis saat baterai lemah" },
    { L"Low battery level",                L"Batas baterai lemah" },
    { L"Full charge alert",                L"Peringatan baterai penuh" },
    { L"Keyboard Shortcuts",               L"Pintasan Keyboard" },
    { L"Brightness",                       L"Kecerahan" },
    { L"Color slot",                       L"Slot warna" },
    { L"Lighting mode",                    L"Mode lampu" },
    { L"Toggle off",                       L"Mati / nyala" },
    { L"Extra Dimmer",                     L"Peredup Ekstra" },
    { L"Dim on/off",                       L"Sakelar redup" },
    { L"Refresh rate",                     L"Refresh rate" },
    { L"Press key",                        L"Tekan tombol" },
    { L"Updates",                          L"Pembaruan" },
    { L"Check now",                        L"Periksa" },
    { L"Checking...",                      L"Memeriksa..." },
    { L"Up to date",                       L"Versi terbaru" },
    { L"Offline",                          L"Tidak terhubung" },
    { L"Rate limited",                     L"Batas permintaan" },
    { L"Check failed",                     L"Gagal memeriksa" },
    { L"Download failed",                  L"Unduhan gagal" },
    { L"Update %ls available",             L"Pembaruan %ls tersedia" },
    { L"Current version: v" HUB_VERSION,   L"Versi saat ini: v" HUB_VERSION },
    { L"What is new",                      L"Perubahan terbaru" },
    { L"Bug fixes and performance improvements.", L"Perbaikan dan peningkatan kinerja." },
    { L"Later",                            L"Nanti" },
    { L"Update now",                       L"Perbarui" },
    { L"Downloading...",                   L"Mengunduh..." },
    { L"Aspire 7 Pro Hub",                 L"Aspire 7 Pro Hub" },
    { L"Version %ls is available.",        L"Versi %ls telah tersedia." },
    { L"Minimize to tray on close",        L"Sembunyikan ke baki saat ditutup" },
    { L"Exit",                             L"Keluar" },
    { L"Open",                             L"Buka" },
    { L"Toggle Extra Dimmer",              L"Aktif/Matikan Peredup" },
    { L"Toggle Refresh Rate",              L"Tukar Refresh Rate" },
    { L"Off",                              L"Mati" },
    { L"On",                               L"Aktif" },
    { L"Extra Dimmer",                     L"Peredup Ekstra" },
    { L"Refresh Rate",                     L"Refresh Rate" },
    { L"%d s",                             L"%d dtk" },
    { L"%d min",                           L"%d mnt" }
};

/* ---------- Hit Test IDs ---------- */

enum {
    HIT_NONE = 0,
    HIT_TAB_RGB, HIT_TAB_DISPLAY, HIT_TAB_SETTINGS,
    /* RGB tab */
    HIT_MODE_STATIC, HIT_MODE_BREATHE, HIT_MODE_RAINBOW,
    HIT_MODE_MUSIC, HIT_MODE_AMBIENT, HIT_MODE_OFF,
    HIT_CUSTOM, HIT_RESET_SLOTS, HIT_PICKER_HUE, HIT_PICKER_SAT,
    HIT_SWATCH_0, HIT_SWATCH_1, HIT_SWATCH_2, HIT_SWATCH_3, HIT_SWATCH_4, HIT_SWATCH_5,
    HIT_MUSIC_COL_STATIC, HIT_MUSIC_COL_DYNAMIC,
    HIT_SLIDER_1, HIT_SLIDER_2,
    /* Display tab */
    HIT_DIMMER_TOG, HIT_SLIDER_DIMMER,
    HIT_MON_SELECT, HIT_TOGGLE_DEF60, HIT_TOGGLE_AC144, HIT_ADD_APP,
    HIT_WL_DEL_BASE, /* + 0..HUB_MAX_WHITELIST-1 */
    /* Settings tab */
    HIT_THEME_SYS = HIT_WL_DEL_BASE + HUB_MAX_WHITELIST,
    HIT_THEME_DARK, HIT_THEME_LIGHT,
    HIT_LANG_EN, HIT_LANG_ID,
    HIT_TOGGLE_STARTUP, HIT_TOGGLE_RESTORE, HIT_TOGGLE_CLOSETRAY, HIT_TOGGLE_OSD,
    HIT_IDLE_DIS, HIT_IDLE_DIM, HIT_IDLE_OFF,
    HIT_IDLE_MINUS, HIT_IDLE_PLUS, HIT_SLIDER_IDLE,
    HIT_THERMAL_ECO, HIT_THERMAL_BAL, HIT_THERMAL_FULL,
    HIT_TOGGLE_LOWBATT, HIT_LOWBATT_MINUS, HIT_LOWBATT_PLUS,
    HIT_TOGGLE_FULL_BLINK,
    HIT_TOGGLE_HOTKEY, HIT_HK_RESET,
    HIT_HK_0, HIT_HK_1, HIT_HK_2, HIT_HK_3, HIT_HK_4, HIT_HK_5, HIT_HK_6,
    HIT_HK_7, HIT_HK_8, HIT_HK_9, HIT_HK_10,
    HIT_TOGGLE_AUTOUPD, HIT_CHECK_UPDATE,
    /* Update modal & footer */
    HIT_UPD_LATER, HIT_UPD_NOW,
    HIT_EXIT,
    HIT_COUNT
};

/* ---------- Updater & Global App State ---------- */

enum {
    UPD_IDLE = 0, UPD_CHECKING = 1, UPD_UPTODATE = 2,
    UPD_AVAILABLE = 3, UPD_ERROR = 4, UPD_DOWNLOAD = 5
};

typedef struct UpdateState {
    volatile LONG busy;
    int status;
    int show_modal;
    int manual;
    WCHAR version[32];
    char dl_url[512];
    WCHAR notes[1536];
    WCHAR status_msg[64];
} UpdateState;

typedef struct AppState {
    HINSTANCE hinst;
    HWND hwnd;
    HWND osd_hwnd;
    HANDLE mutex;
    HPOWERNOTIFY pn_disp;
    HPOWERNOTIFY pn_acdc;
    UINT dpi;

    WCHAR exe_path[MAX_PATH];
    WCHAR ini_path[MAX_PATH];

    HubConfig cfg;
    int startup_enabled;
    int settings_dirty;
    int exiting;
    int tab;
    int is_light;
    int hover_id;
    int drag_id;
    int picker_open;
    float picker_hue, picker_sat;
    int scroll_y;
    int disp_scroll_y;
    int upd_scroll_y;
    int upd_content_h;
    int recording_hk;
    int hk_ok[HUB_HK_COUNT];
    int hk_retried;
    int boot_settle_stage;
    int disp_was_off;
    UINT wm_taskbar_created;

    /* Runtime animation / idle / alert state */
    LARGE_INTEGER qpc_freq;
    LARGE_INTEGER anim_start;
    LARGE_INTEGER last_tick_qpc;
    int timer_interval;
    ULONGLONG last_kb_tick;
    ULONGLONG idle_sleep_tick;
    int raw_input_on;
    int idle_state;
    float idle_fade;
    float wake_fade;
    float audio_level;
    int low_batt_off;
    int low_batt_saved_mode;
    int alert_kind;
    LARGE_INTEGER alert_start;
    int alert_restore_mode;
    int alert_restore_idle;
    unsigned char last_prev_r, last_prev_g, last_prev_b;
    int preview_tick;
    const WCHAR *status_text;

    /* Monitor list cache for Display tab */
    HubMonitorInfo monitors[HUB_MAX_MONITORS];
    int monitor_count;
    HICON wl_icons[HUB_MAX_WHITELIST];
    int wl_icon_count;

    /* Tray */
    NOTIFYICONDATAW nid;
    HICON tray_icon;
    HICON header_icon;
    int tray_added;

    /* GDI+ (shapes only) + crisp ClearType GDI Poppins HFONTs + double buffer */
    ULONG_PTR gdip_token;
    HANDLE gdi_font_handles[3];
    HFONT f_title;
    HFONT f_label;
    HFONT f_text;
    HFONT f_small;
    HFONT f_micro;
    HFONT f_osd_title;
    HFONT f_osd_sub;
    GpBitmap *gp_logo;

    HDC bb_dc;
    HBITMAP bb_bmp;
    HGDIOBJ bb_old;
    int bb_w, bb_h;

    /* OSD */
    int osd_alpha;
    WCHAR osd_title[64];
    WCHAR osd_sub[64];
    COLORREF osd_accent;

    /* Hit test rects */
    RECT rc_ctrl[HIT_COUNT];

    UpdateState upd;
} AppState;

static AppState g_app = {0};

static const WCHAR *tr(int id) {
    int l = g_app.cfg.lang == HUB_LANG_ID ? 1 : 0;
    return kStr[id][l];
}

static int S(int v) {
    return MulDiv(v, (int)(g_app.dpi ? g_app.dpi : 96), 96);
}

static ARGB argb_of(COLORREF c, BYTE a) {
    return ((ARGB)a << 24) | ((ARGB)GetRValue(c) << 16) | ((ARGB)GetGValue(c) << 8) | (ARGB)GetBValue(c);
}

static COLORREF blend_col(COLORREF a, COLORREF b, float t) {
    t = hub_clamp_f(t, 0.0f, 1.0f);
    return RGB((int)lroundf(GetRValue(a) * (1.0f - t) + GetRValue(b) * t),
               (int)lroundf(GetGValue(a) * (1.0f - t) + GetGValue(b) * t),
               (int)lroundf(GetBValue(a) * (1.0f - t) + GetBValue(b) * t));
}

/* ---------- Exact Stitch Dark / Light Palettes ---------- */

void hub_get_palette(HubPalette *out) {
    if (!out) return;
    if (g_app.is_light) {
        out->canvas = RGB(245, 246, 250); /* #F5F6FA */
        out->card   = RGB(255, 255, 255); /* #FFFFFF */
        out->border = RGB(228, 231, 238); /* #E4E7EE */
        out->ctrl   = RGB(238, 240, 245); /* #EEF0F5 */
        out->hover  = RGB(229, 232, 240); /* #E5E8F0 */
        out->track  = RGB(224, 228, 236);
        out->text   = RGB(17, 24, 39);    /* #111827 */
        out->muted  = RGB(107, 114, 128); /* #6B7280 */
        out->subtle = RGB(156, 163, 175);
    } else {
        out->canvas = RGB(14, 16, 21);    /* #0E1015 */
        out->card   = RGB(22, 25, 34);    /* #161922 */
        out->border = RGB(35, 39, 52);    /* #232734 */
        out->ctrl   = RGB(29, 33, 45);    /* #1D212D */
        out->hover  = RGB(37, 42, 56);    /* #252A38 */
        out->track  = RGB(30, 34, 46);
        out->text   = RGB(243, 244, 246); /* #F3F4F6 */
        out->muted  = RGB(156, 163, 175); /* #9CA3AF */
        out->subtle = RGB(100, 108, 124);
    }
}

BOOL hub_is_light_theme(void) { return g_app.is_light != 0; }
int  hub_get_lang(void)       { return g_app.cfg.lang; }
UINT hub_get_dpi(void)        { return g_app.dpi ? g_app.dpi : 96; }

COLORREF hub_get_accent(void) {
    unsigned char r = 0, g = 0, b = 0;
    if (g_app.alert_kind == HUB_ALERT_FULL_GREEN || g_app.alert_kind == HUB_ALERT_CHARGING_GREEN) return RGB(0, 230, 118);
    if (g_app.alert_kind == HUB_ALERT_LOW_BATT_RED) return RGB(255, 45, 45);
    if (g_app.cfg.mode == HUB_MODE_OFF || g_app.idle_state == HUB_IDLE_STATE_OFF || g_app.low_batt_off)
        return RGB(131, 184, 26); /* Brand lime #83B81A when RGB is off */
    if (g_app.cfg.mode == HUB_MODE_RAINBOW || g_app.cfg.mode == HUB_MODE_AMBIENT ||
        (g_app.cfg.mode == HUB_MODE_MUSIC && g_app.cfg.music_color_mode == HUB_MUSIC_COL_DYNAMIC)) {
        int max_c;
        ec_get_current_rgb(&r, &g, &b);
        max_c = (int)r;
        if ((int)g > max_c) max_c = (int)g;
        if ((int)b > max_c) max_c = (int)b;
        if (max_c >= 8) {
            double sc = 255.0 / (double)max_c;
            return RGB(hub_clamp_int((int)lround((double)r * sc), 0, 255),
                       hub_clamp_int((int)lround((double)g * sc), 0, 255),
                       hub_clamp_int((int)lround((double)b * sc), 0, 255));
        }
    }
    return RGB(g_app.cfg.base_r, g_app.cfg.base_g, g_app.cfg.base_b);
}

/* ---------- Forward Declarations ---------- */

static void compute_layout(void);
static void save_settings(void);
static void on_frame_tick(void);
static void apply_mode_internal(int new_mode, int persist, int touch_ec_off);
static void update_tray_icon(void);
static void osd_show_custom(const WCHAR *title, const WCHAR *sub, COLORREF accent);
static void osd_show_mode(void);
static void start_update_check(int manual);

/* ---------- Helpers ---------- */

static void trim_memory(void) {
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
}

static void destroy_backbuffer(void) {
    if (g_app.bb_dc) {
        if (g_app.bb_old) { SelectObject(g_app.bb_dc, g_app.bb_old); g_app.bb_old = NULL; }
        DeleteDC(g_app.bb_dc);
        g_app.bb_dc = NULL;
    }
    if (g_app.bb_bmp) { DeleteObject(g_app.bb_bmp); g_app.bb_bmp = NULL; }
    g_app.bb_w = g_app.bb_h = 0;
}

static void free_wl_icons(void) {
    int i;
    for (i = 0; i < g_app.wl_icon_count; i++) {
        if (g_app.wl_icons[i]) { DestroyIcon(g_app.wl_icons[i]); g_app.wl_icons[i] = NULL; }
    }
    g_app.wl_icon_count = 0;
}

static void reload_wl_icons(void) {
    int i;
    free_wl_icons();
    g_app.wl_icon_count = g_app.cfg.whitelist_count;
    for (i = 0; i < g_app.cfg.whitelist_count; i++) {
        if (g_app.cfg.whitelist[i].icon_path[0]) {
            SHFILEINFOW sfi;
            ZeroMemory(&sfi, sizeof(sfi));
            if (SHGetFileInfoW(g_app.cfg.whitelist[i].icon_path, 0, &sfi, sizeof(sfi),
                               SHGFI_ICON | SHGFI_SMALLICON)) {
                g_app.wl_icons[i] = sfi.hIcon;
            }
        }
    }
}

static void init_paths(void) {
    WCHAR *slash;
    GetModuleFileNameW(NULL, g_app.exe_path, MAX_PATH);
    wcsncpy(g_app.ini_path, g_app.exe_path, MAX_PATH - 1);
    slash = wcsrchr(g_app.ini_path, L'\\');
    if (slash) *(slash + 1) = L'\0';
    wcscat(g_app.ini_path, L"rgb_key.ini");
}

static int has_two_sliders(void) {
    return (g_app.cfg.mode == HUB_MODE_RAINBOW ||
            g_app.cfg.mode == HUB_MODE_AMBIENT ||
            g_app.cfg.mode == HUB_MODE_MUSIC);
}

static int cur_win_h(void) {
    if (g_app.upd.show_modal) return WIN_H_UPDATE;
    if (g_app.tab == HUB_TAB_DISPLAY) return WIN_H_DISPLAY;
    if (g_app.tab == HUB_TAB_SETTINGS) return WIN_H_SETTINGS;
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

static int display_max_scroll(void) {
    int rows = g_app.cfg.whitelist_count > 0 ? g_app.cfg.whitelist_count : 1;
    int list_h = rows * 32 + 16;
    int tot = 12 + 104 + 12 + 148 + list_h + 44 + 16;
    int vp = S(WIN_H_DISPLAY - HEADER_H - FOOTER_H);
    int stot = S(tot);
    return (stot > vp) ? (stot - vp) : 0;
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

/* ---------- Embedded Poppins + Razor-Sharp ClearType GDI Fonts ---------- */

static void load_embedded_fonts(void) {
    static const WORD kIds[3] = { IDR_FONT_REGULAR, IDR_FONT_SEMIBOLD, IDR_FONT_MEDIUM };
    int i;
    for (i = 0; i < 3; i++) {
        HRSRC hr = FindResourceW(g_app.hinst, MAKEINTRESOURCEW(kIds[i]), RT_RCDATA);
        if (hr) {
            HGLOBAL hg = LoadResource(g_app.hinst, hr);
            DWORD sz = SizeofResource(g_app.hinst, hr);
            void *p = hg ? LockResource(hg) : NULL;
            if (p && sz > 0) {
                DWORD cnt = 0;
                g_app.gdi_font_handles[i] = AddFontMemResourceEx(p, sz, NULL, &cnt);
            }
        }
    }
}

static void unload_embedded_fonts(void) {
    int i;
    for (i = 0; i < 3; i++) {
        if (g_app.gdi_font_handles[i]) {
            RemoveFontMemResourceEx(g_app.gdi_font_handles[i]);
            g_app.gdi_font_handles[i] = NULL;
        }
    }
}

static HFONT make_ct_font(int px, int weight) {
    HFONT hf = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Poppins");
    if (!hf) {
        hf = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }
    return hf;
}

static void free_gp_fonts(void) {
    if (g_app.f_title)     { DeleteObject(g_app.f_title); g_app.f_title = NULL; }
    if (g_app.f_label)     { DeleteObject(g_app.f_label); g_app.f_label = NULL; }
    if (g_app.f_text)      { DeleteObject(g_app.f_text); g_app.f_text = NULL; }
    if (g_app.f_small)     { DeleteObject(g_app.f_small); g_app.f_small = NULL; }
    if (g_app.f_micro)     { DeleteObject(g_app.f_micro); g_app.f_micro = NULL; }
    if (g_app.f_osd_title) { DeleteObject(g_app.f_osd_title); g_app.f_osd_title = NULL; }
    if (g_app.f_osd_sub)   { DeleteObject(g_app.f_osd_sub); g_app.f_osd_sub = NULL; }
}

static void rebuild_gp_fonts(void) {
    free_gp_fonts();
    g_app.f_title     = make_ct_font(S(16), FW_SEMIBOLD);
    g_app.f_label     = make_ct_font(S(13), FW_SEMIBOLD);
    g_app.f_text      = make_ct_font(S(13), FW_MEDIUM);
    g_app.f_small     = make_ct_font(S(12), FW_NORMAL);
    g_app.f_micro     = make_ct_font(S(11), FW_NORMAL);
    g_app.f_osd_title = make_ct_font(S(14), FW_SEMIBOLD);
    g_app.f_osd_sub   = make_ct_font(S(12), FW_NORMAL);
}

/* Guarantee readable contrast for dynamic RGB accent on dark or light cards. */
static double rgb_luminance(COLORREF c) {
    double r = (double)GetRValue(c) / 255.0;
    double g = (double)GetGValue(c) / 255.0;
    double b = (double)GetBValue(c) / 255.0;
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

static COLORREF readable_accent(COLORREF c) {
    double lum = rgb_luminance(c);
    if (!g_app.is_light && lum < 0.45) {
        float t = hub_clamp_f((float)((0.48 - lum) / (1.0 - lum)), 0.0f, 0.72f);
        return blend_col(c, RGB(255, 255, 255), t);
    }
    if (g_app.is_light && lum > 0.42) {
        float t = hub_clamp_f((float)((lum - 0.36) / lum), 0.0f, 0.65f);
        return blend_col(c, RGB(17, 24, 39), t);
    }
    return c;
}

/* ---------- Theme Engine (System / Dark / Light) ---------- */

static int read_system_light_theme(void) {
    HKEY hk = NULL;
    DWORD val = 0, sz = sizeof(val), type = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, HUB_THEME_KEY_PATH, 0, KEY_QUERY_VALUE, &hk) == ERROR_SUCCESS) {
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
    if (g_app.cfg.theme_mode == HUB_THEME_LIGHT) g_app.is_light = 1;
    else if (g_app.cfg.theme_mode == HUB_THEME_DARK) g_app.is_light = 0;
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

/* ---------- Startup Registry Helper ---------- */

static int startup_read_reg(void) {
    HKEY hk = NULL;
    DWORD sz = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, HUB_RUN_KEY_PATH, 0, KEY_QUERY_VALUE, &hk) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExW(hk, HUB_RUN_VAL_NAME, NULL, NULL, NULL, &sz) == ERROR_SUCCESS && sz > 0) {
        RegCloseKey(hk);
        return 1;
    }
    RegCloseKey(hk);
    return 0;
}

static int startup_set_reg(int enable) {
    HKEY hk = NULL;
    LONG rc = RegCreateKeyExW(HKEY_CURRENT_USER, HUB_RUN_KEY_PATH, 0, NULL, 0, KEY_SET_VALUE, NULL, &hk, NULL);
    if (rc != ERROR_SUCCESS) return 0;
    if (enable) {
        WCHAR val[MAX_PATH + 16];
        swprintf(val, MAX_PATH + 16, L"\"%ls\" --tray", g_app.exe_path);
        rc = RegSetValueExW(hk, HUB_RUN_VAL_NAME, 0, REG_SZ,
                            (const BYTE *)val, (DWORD)((wcslen(val) + 1) * sizeof(WCHAR)));
    } else {
        rc = RegDeleteValueW(hk, HUB_RUN_VAL_NAME);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hk);
    return rc == ERROR_SUCCESS;
}

static void startup_ensure_current_path(void) {
    HKEY hk = NULL;
    WCHAR cur[MAX_PATH + 32] = {0};
    WCHAR expected[MAX_PATH + 16];
    DWORD sz = sizeof(cur) - sizeof(WCHAR), type = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, HUB_RUN_KEY_PATH, 0, KEY_QUERY_VALUE, &hk) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExW(hk, HUB_RUN_VAL_NAME, NULL, &type, (LPBYTE)cur, &sz) == ERROR_SUCCESS &&
        type == REG_SZ) {
        swprintf(expected, MAX_PATH + 16, L"\"%ls\" --tray", g_app.exe_path);
        RegCloseKey(hk);
        if (_wcsicmp(cur, expected) != 0) startup_set_reg(1);
        return;
    }
    RegCloseKey(hk);
}

/* ---------- Backward-Compatible SSD-Safe INI ---------- */

static int read_ini_int(const WCHAR *sec, const WCHAR *key, int def) {
    return (int)GetPrivateProfileIntW(sec, key, def, g_app.ini_path);
}

static void write_ini_int(const WCHAR *sec, const WCHAR *key, int v) {
    WCHAR b[32];
    swprintf(b, 32, L"%d", v);
    WritePrivateProfileStringW(sec, key, b, g_app.ini_path);
}

static void write_ini_hex(const WCHAR *sec, const WCHAR *key, COLORREF c) {
    WCHAR b[16];
    swprintf(b, 16, L"%02X%02X%02X", GetRValue(c), GetGValue(c), GetBValue(c));
    WritePrivateProfileStringW(sec, key, b, g_app.ini_path);
}

static COLORREF read_ini_hex(const WCHAR *sec, const WCHAR *key, COLORREF def) {
    WCHAR b[32] = {0};
    unsigned int r, g, bl;
    GetPrivateProfileStringW(sec, key, L"", b, 32, g_app.ini_path);
    if (swscanf(b, L"%02X%02X%02X", &r, &g, &bl) == 3) return RGB(r, g, bl);
    return def;
}

static void set_default_config(void) {
    int i;
    ZeroMemory(&g_app.cfg, sizeof(g_app.cfg));
    g_app.cfg.theme_mode = HUB_THEME_SYSTEM;
    g_app.cfg.lang = HUB_LANG_EN;
    g_app.cfg.close_to_tray = 1;
    g_app.cfg.restore_after_sleep = 1;
    g_app.cfg.show_osd = 1;
    g_app.cfg.auto_update = 1;

    g_app.cfg.mode = HUB_MODE_BREATHE;
    g_app.cfg.last_active_mode = HUB_MODE_BREATHE;
    g_app.cfg.active_slot = 5;
    for (i = 0; i < HUB_SLOT_COUNT; i++) g_app.cfg.slots[i] = kDefaultSlots[i];
    g_app.cfg.base_r = GetRValue(kDefaultSlots[5]);
    g_app.cfg.base_g = GetGValue(kDefaultSlots[5]);
    g_app.cfg.base_b = GetBValue(kDefaultSlots[5]);
    g_app.cfg.static_bright = 80;
    g_app.cfg.rainbow_bright = 80;
    g_app.cfg.ambient_bright = 80;
    g_app.cfg.master_bright = 90;
    g_app.cfg.breathe_ds = 70;
    g_app.cfg.rainbow_s = 30;
    g_app.cfg.music_sens = 70;
    g_app.cfg.music_color_mode = HUB_MUSIC_COL_STATIC;
    g_app.cfg.ambient_smooth = 60;
    g_app.cfg.idle_mode = HUB_IDLE_OFF;
    g_app.cfg.idle_sec = 30;
    g_app.cfg.thermal_mode = HUB_THERMAL_BALANCED;
    g_app.cfg.hotkey_enabled = 1;
    g_app.recording_hk = -1;
    for (i = 0; i < HUB_HK_COUNT; i++) g_app.cfg.hk[i] = kDefaultHotkeys[i];

    g_app.cfg.dimmer_enabled = 0;
    g_app.cfg.dimmer_pct = 30;
    g_app.cfg.target_monitor[0] = L'\0';
    g_app.cfg.default_60hz = 1;
    g_app.cfg.auto_144_ac_only = 1;
    g_app.cfg.whitelist_count = 0;

    g_app.cfg.low_batt_auto_off = 1;
    g_app.cfg.low_batt_fallback = 10;
    g_app.cfg.full_green_blink = 1;
}

static void sync_picker_from_base(void) {
    float h, s, v;
    hub_rgb_to_hsv((float)g_app.cfg.base_r / 255.0f, (float)g_app.cfg.base_g / 255.0f,
                   (float)g_app.cfg.base_b / 255.0f, &h, &s, &v);
    g_app.picker_hue = h;
    g_app.picker_sat = hub_clamp_f(s, 0.30f, 1.00f);
}

static void load_settings(void) {
    int i, n;
    WCHAR k[32], buf[512];
    set_default_config();

    /* Existing v1.x [Settings] keys (100% backward compatible!) */
    g_app.cfg.theme_mode       = hub_clamp_int(read_ini_int(L"rgb_key", L"theme_mode", HUB_THEME_SYSTEM), 0, 2);
    g_app.cfg.lang             = hub_clamp_int(read_ini_int(L"rgb_key", L"lang", HUB_LANG_EN), 0, 1);
    g_app.cfg.close_to_tray    = read_ini_int(L"rgb_key", L"close_to_tray", 1) ? 1 : 0;
    g_app.cfg.restore_after_sleep = read_ini_int(L"rgb_key", L"restore_after_sleep", 1) ? 1 : 0;
    g_app.cfg.show_osd         = read_ini_int(L"rgb_key", L"show_osd", 1) ? 1 : 0;
    g_app.cfg.auto_update      = read_ini_int(L"rgb_key", L"auto_update", 1) ? 1 : 0;

    g_app.cfg.mode             = hub_clamp_int(read_ini_int(L"rgb_key", L"mode", HUB_MODE_BREATHE), 0, 5);
    g_app.cfg.last_active_mode = hub_clamp_int(read_ini_int(L"rgb_key", L"last_active_mode", HUB_MODE_BREATHE), 1, 5);
    g_app.cfg.active_slot      = hub_clamp_int(read_ini_int(L"rgb_key", L"active_slot", 5), 0, HUB_SLOT_COUNT - 1);
    for (i = 0; i < HUB_SLOT_COUNT; i++) {
        swprintf(k, 32, L"slot%d", i);
        g_app.cfg.slots[i] = read_ini_hex(L"rgb_key", k, kDefaultSlots[i]);
    }
    g_app.cfg.base_r = (unsigned char)hub_clamp_int(read_ini_int(L"rgb_key", L"r", GetRValue(g_app.cfg.slots[g_app.cfg.active_slot])), 0, 255);
    g_app.cfg.base_g = (unsigned char)hub_clamp_int(read_ini_int(L"rgb_key", L"g", GetGValue(g_app.cfg.slots[g_app.cfg.active_slot])), 0, 255);
    g_app.cfg.base_b = (unsigned char)hub_clamp_int(read_ini_int(L"rgb_key", L"b", GetBValue(g_app.cfg.slots[g_app.cfg.active_slot])), 0, 255);
    g_app.cfg.static_bright    = hub_clamp_int(read_ini_int(L"rgb_key", L"static_bright", 80), 10, 100);
    g_app.cfg.rainbow_bright   = hub_clamp_int(read_ini_int(L"rgb_key", L"rainbow_bright", 80), 10, 100);
    g_app.cfg.ambient_bright   = hub_clamp_int(read_ini_int(L"rgb_key", L"ambient_bright", 80), 10, 100);
    g_app.cfg.master_bright    = hub_clamp_int(read_ini_int(L"rgb_key", L"bright", 90), 10, 100);
    g_app.cfg.breathe_ds       = hub_clamp_int(read_ini_int(L"rgb_key", L"breathe_ds", 70), 40, 150);
    g_app.cfg.rainbow_s        = hub_clamp_int(read_ini_int(L"rgb_key", L"rainbow_s", 30), 15, 60);
    g_app.cfg.music_sens       = hub_clamp_int(read_ini_int(L"rgb_key", L"music_sens", 70), 10, 100);
    g_app.cfg.music_color_mode = hub_clamp_int(read_ini_int(L"rgb_key", L"music_color_mode", HUB_MUSIC_COL_STATIC), 0, 1);
    g_app.cfg.ambient_smooth   = hub_clamp_int(read_ini_int(L"rgb_key", L"ambient_smooth", 60), 10, 100);
    g_app.cfg.idle_mode        = hub_clamp_int(read_ini_int(L"rgb_key", L"idle_mode", HUB_IDLE_OFF), 0, 2);
    g_app.cfg.idle_sec         = hub_clamp_int(read_ini_int(L"rgb_key", L"idle_sec", 30), 1, 300);
    g_app.cfg.thermal_mode     = hub_clamp_int(read_ini_int(L"rgb_key", L"thermal_mode", HUB_THERMAL_BALANCED), 0, 2);
    g_app.cfg.hotkey_enabled   = read_ini_int(L"rgb_key", L"hotkey_enabled", 1) ? 1 : 0;
    for (i = 0; i < HUB_HK_COUNT; i++) {
        swprintf(k, 32, L"hk%d_mod", i);
        g_app.cfg.hk[i].mod = (UINT)read_ini_int(L"rgb_key", k, (int)kDefaultHotkeys[i].mod);
        swprintf(k, 32, L"hk%d_vk", i);
        g_app.cfg.hk[i].vk = (UINT)read_ini_int(L"rgb_key", k, (int)kDefaultHotkeys[i].vk);
    }

    /* New v2.0.0 [Display] & [Power] sections */
    g_app.cfg.dimmer_enabled   = read_ini_int(L"Display", L"dimmer_enabled", 0) ? 1 : 0;
    g_app.cfg.dimmer_pct       = hub_clamp_int(read_ini_int(L"Display", L"dimmer_pct", 30), 0, 100);
    GetPrivateProfileStringW(L"Display", L"target_monitor", L"", g_app.cfg.target_monitor, 32, g_app.ini_path);
    g_app.cfg.default_60hz     = read_ini_int(L"Display", L"default_60hz", 1) ? 1 : 0;
    g_app.cfg.auto_144_ac_only = read_ini_int(L"Display", L"auto_144_ac_only", 1) ? 1 : 0;

    n = hub_clamp_int(read_ini_int(L"Whitelist", L"count", 0), 0, HUB_MAX_WHITELIST);
    g_app.cfg.whitelist_count = 0;
    for (i = 0; i < n; i++) {
        WCHAR *p1, *p2;
        swprintf(k, 32, L"item%d", i);
        buf[0] = L'\0';
        GetPrivateProfileStringW(L"Whitelist", k, L"", buf, 512, g_app.ini_path);
        if (!buf[0]) continue;
        p1 = wcschr(buf, L'|');
        if (p1) {
            *p1++ = L'\0';
            p2 = wcschr(p1, L'|');
            if (p2) *p2++ = L'\0';
        } else {
            p1 = buf;
            p2 = NULL;
        }
        wcsncpy(g_app.cfg.whitelist[g_app.cfg.whitelist_count].exe_name, buf, HUB_MAX_APPNAME - 1);
        wcsncpy(g_app.cfg.whitelist[g_app.cfg.whitelist_count].display_name, p1, HUB_MAX_APPNAME - 1);
        if (p2) wcsncpy(g_app.cfg.whitelist[g_app.cfg.whitelist_count].icon_path, p2, HUB_MAX_EXEPATH - 1);
        g_app.cfg.whitelist_count++;
    }

    g_app.cfg.low_batt_auto_off  = read_ini_int(L"Power", L"low_batt_auto_off", 1) ? 1 : 0;
    g_app.cfg.low_batt_fallback  = hub_clamp_int(read_ini_int(L"Power", L"low_batt_fallback", 10), 5, 40);
    g_app.cfg.full_green_blink   = read_ini_int(L"Power", L"full_green_blink", 1) ? 1 : 0;

    g_app.startup_enabled = startup_read_reg();
    if (g_app.startup_enabled) startup_ensure_current_path();
    sync_picker_from_base();
    g_app.settings_dirty = 0;
    {
        int d_healed = 0, di, dj;
        for (di = 0; di < HUB_HK_COUNT; di++) {
            if (g_app.cfg.hk[di].vk == 0) continue;
            for (dj = di + 1; dj < HUB_HK_COUNT; dj++) {
                if (g_app.cfg.hk[dj].vk == 0) continue;
                if (g_app.cfg.hk[di].mod == g_app.cfg.hk[dj].mod &&
                    g_app.cfg.hk[di].vk  == g_app.cfg.hk[dj].vk) {
                    int i_def = (g_app.cfg.hk[di].mod == kDefaultHotkeys[di].mod && g_app.cfg.hk[di].vk == kDefaultHotkeys[di].vk);
                    int j_def = (g_app.cfg.hk[dj].mod == kDefaultHotkeys[dj].mod && g_app.cfg.hk[dj].vk == kDefaultHotkeys[dj].vk);
                    int fix_idx = (j_def && !i_def) ? di : dj;
                    int dk, used = 0;
                    for (dk = 0; dk < HUB_HK_COUNT; dk++) {
                        if (dk != fix_idx && g_app.cfg.hk[dk].mod == kDefaultHotkeys[fix_idx].mod &&
                            g_app.cfg.hk[dk].vk == kDefaultHotkeys[fix_idx].vk) {
                            used = 1;
                            break;
                        }
                    }
                    if (!used) g_app.cfg.hk[fix_idx] = kDefaultHotkeys[fix_idx];
                    else { g_app.cfg.hk[fix_idx].mod = 0; g_app.cfg.hk[fix_idx].vk = 0; }
                    d_healed = 1;
                }
            }
        }
        if (d_healed) {
            g_app.settings_dirty = 1;
            save_settings();
        }
    }
}

static void save_settings(void) {
    int i;
    WCHAR k[32], buf[512];
    if (!g_app.settings_dirty) return;

    write_ini_int(L"rgb_key", L"theme_mode", g_app.cfg.theme_mode);
    write_ini_int(L"rgb_key", L"lang", g_app.cfg.lang);
    write_ini_int(L"rgb_key", L"close_to_tray", g_app.cfg.close_to_tray);
    write_ini_int(L"rgb_key", L"restore_after_sleep", g_app.cfg.restore_after_sleep);
    write_ini_int(L"rgb_key", L"show_osd", g_app.cfg.show_osd);
    write_ini_int(L"rgb_key", L"auto_update", g_app.cfg.auto_update);
    write_ini_int(L"rgb_key", L"mode", g_app.cfg.mode);
    write_ini_int(L"rgb_key", L"last_active_mode", g_app.cfg.last_active_mode);
    write_ini_int(L"rgb_key", L"active_slot", g_app.cfg.active_slot);
    for (i = 0; i < HUB_SLOT_COUNT; i++) {
        swprintf(k, 32, L"slot%d", i);
        write_ini_hex(L"rgb_key", k, g_app.cfg.slots[i]);
    }
    write_ini_int(L"rgb_key", L"r", g_app.cfg.base_r);
    write_ini_int(L"rgb_key", L"g", g_app.cfg.base_g);
    write_ini_int(L"rgb_key", L"b", g_app.cfg.base_b);
    write_ini_int(L"rgb_key", L"static_bright", g_app.cfg.static_bright);
    write_ini_int(L"rgb_key", L"rainbow_bright", g_app.cfg.rainbow_bright);
    write_ini_int(L"rgb_key", L"ambient_bright", g_app.cfg.ambient_bright);
    write_ini_int(L"rgb_key", L"bright", g_app.cfg.master_bright);
    write_ini_int(L"rgb_key", L"breathe_ds", g_app.cfg.breathe_ds);
    write_ini_int(L"rgb_key", L"rainbow_s", g_app.cfg.rainbow_s);
    write_ini_int(L"rgb_key", L"music_sens", g_app.cfg.music_sens);
    write_ini_int(L"rgb_key", L"music_color_mode", g_app.cfg.music_color_mode);
    write_ini_int(L"rgb_key", L"ambient_smooth", g_app.cfg.ambient_smooth);
    write_ini_int(L"rgb_key", L"idle_mode", g_app.cfg.idle_mode);
    write_ini_int(L"rgb_key", L"idle_sec", g_app.cfg.idle_sec);
    write_ini_int(L"rgb_key", L"thermal_mode", g_app.cfg.thermal_mode);
    write_ini_int(L"rgb_key", L"hotkey_enabled", g_app.cfg.hotkey_enabled);
    for (i = 0; i < HUB_HK_COUNT; i++) {
        swprintf(k, 32, L"hk%d_mod", i);
        write_ini_int(L"rgb_key", k, (int)g_app.cfg.hk[i].mod);
        swprintf(k, 32, L"hk%d_vk", i);
        write_ini_int(L"rgb_key", k, (int)g_app.cfg.hk[i].vk);
    }

    write_ini_int(L"Display", L"dimmer_enabled", g_app.cfg.dimmer_enabled);
    write_ini_int(L"Display", L"dimmer_pct", g_app.cfg.dimmer_pct);
    WritePrivateProfileStringW(L"Display", L"target_monitor", g_app.cfg.target_monitor, g_app.ini_path);
    write_ini_int(L"Display", L"default_60hz", g_app.cfg.default_60hz);
    write_ini_int(L"Display", L"auto_144_ac_only", g_app.cfg.auto_144_ac_only);

    WritePrivateProfileSectionW(L"Whitelist", L"", g_app.ini_path);
    write_ini_int(L"Whitelist", L"count", g_app.cfg.whitelist_count);
    for (i = 0; i < g_app.cfg.whitelist_count; i++) {
        swprintf(k, 32, L"item%d", i);
        swprintf(buf, 512, L"%ls|%ls|%ls",
                 g_app.cfg.whitelist[i].exe_name,
                 g_app.cfg.whitelist[i].display_name,
                 g_app.cfg.whitelist[i].icon_path);
        WritePrivateProfileStringW(L"Whitelist", k, buf, g_app.ini_path);
    }

    write_ini_int(L"Power", L"low_batt_auto_off", g_app.cfg.low_batt_auto_off);
    write_ini_int(L"Power", L"low_batt_fallback", g_app.cfg.low_batt_fallback);
    write_ini_int(L"Power", L"full_green_blink", g_app.cfg.full_green_blink);

    g_app.settings_dirty = 0;
}

/* ---------- Hotkeys (RGB customizable + Display fixed non-conflicting) ---------- */

static void format_hotkey(const HubHotkey *hk, WCHAR *out, size_t cap) {
    WCHAR key_name[32] = {0};
    out[0] = L'\0';
    if (hk->mod & MOD_CONTROL) wcscat(out, L"Ctrl+");
    if (hk->mod & MOD_ALT)     wcscat(out, L"Alt+");
    if (hk->mod & MOD_SHIFT)   wcscat(out, L"Shift+");
    if (hk->vk == VK_UP)         wcscpy(key_name, L"Up");
    else if (hk->vk == VK_DOWN)  wcscpy(key_name, L"Down");
    else if (hk->vk == VK_LEFT)  wcscpy(key_name, L"Left");
    else if (hk->vk == VK_RIGHT) wcscpy(key_name, L"Right");
    else if (hk->vk == VK_OEM_4) wcscpy(key_name, L"[");
    else if (hk->vk == VK_OEM_6) wcscpy(key_name, L"]");
    else if (hk->vk == VK_OEM_5) wcscpy(key_name, L"\\");
    else {
        UINT scan = MapVirtualKeyW(hk->vk, MAPVK_VK_TO_VSC);
        if (GetKeyNameTextW((LONG)(scan << 16), key_name, 31) <= 0)
            swprintf(key_name, 32, L"0x%X", hk->vk);
    }
    if (wcslen(out) + wcslen(key_name) + 1 < cap) wcscat(out, key_name);
}

static void apply_hotkeys(int enable) {
    int i;
    for (i = 0; i < HUB_HK_COUNT; i++) {
        UnregisterHotKey(g_app.hwnd, HUB_HK_BASE_ID + i);
        g_app.hk_ok[i] = 1;
    }

    if (!g_app.hwnd) return;
    KillTimer(g_app.hwnd, TIMER_HK_RETRY_ID);

    g_app.cfg.hotkey_enabled = enable ? 1 : 0;
    if (enable && g_app.recording_hk < 0) {
        int any_failed = 0;
        for (i = 0; i < HUB_HK_COUNT; i++) {
            if (g_app.cfg.hk[i].vk == 0) {
                g_app.hk_ok[i] = 0;
                continue;
            }
            g_app.hk_ok[i] = RegisterHotKey(g_app.hwnd, HUB_HK_BASE_ID + i,
                                            g_app.cfg.hk[i].mod | MOD_NOREPEAT, g_app.cfg.hk[i].vk) ? 1 : 0;
            if (!g_app.hk_ok[i]) any_failed = 1;
        }
        if (any_failed && !g_app.hk_retried) {
            SetTimer(g_app.hwnd, TIMER_HK_RETRY_ID, 5000, NULL);
        }
    }
}

static void reset_default_hotkeys(void) {
    int i;
    for (i = 0; i < HUB_HK_COUNT; i++) g_app.cfg.hk[i] = kDefaultHotkeys[i];
    g_app.recording_hk = -1;
    g_app.hk_retried = 0;
    g_app.settings_dirty = 1;
    apply_hotkeys(g_app.cfg.hotkey_enabled);
    save_settings();
}

/* ---------- Raw Input (Keyboard-only Idle Backlight) ---------- */

static int mode_uses_idle(int m) {
    return (m == HUB_MODE_STATIC || m == HUB_MODE_BREATHE || m == HUB_MODE_RAINBOW);
}

static void sync_raw_input_registration(void) {
    int want = (!g_app.exiting && !g_app.low_batt_off && mode_uses_idle(g_app.cfg.mode) &&
                g_app.cfg.idle_mode != HUB_IDLE_DISABLED);
    RAWINPUTDEVICE rid;
    if (want == g_app.raw_input_on || !g_app.hwnd) return;
    ZeroMemory(&rid, sizeof(rid));
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x06;
    rid.dwFlags = want ? RIDEV_INPUTSINK : RIDEV_REMOVE;
    rid.hwndTarget = want ? g_app.hwnd : NULL;
    if (RegisterRawInputDevices(&rid, 1, sizeof(rid))) g_app.raw_input_on = want;
}

/* ---------- Rate-Limit-Free Updater (lghtnglly/aspire7-pro-rgb) ---------- */

static int parse_semver(const char *s, int *maj, int *min, int *pat) {
    while (*s == 'v' || *s == 'V' || *s == ' ') s++;
    return sscanf(s, "%d.%d.%d", maj, min, pat) == 3;
}

static int ver_is_newer(int maj, int min, int pat) {
    if (maj != HUB_VER_MAJOR) return maj > HUB_VER_MAJOR;
    if (min != HUB_VER_MINOR) return min > HUB_VER_MINOR;
    return pat > HUB_VER_PATCH;
}

static void utf8_to_wide(const char *src, WCHAR *dst, size_t cap) {
    if (!src || !dst || cap == 0) return;
    dst[0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, (int)cap);
    dst[cap - 1] = L'\0';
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
        int is_bullet = 0;
        while (*p && *p != '\n' && len + 1 < sizeof(line)) { if (*p != '\r') line[len++] = *p; p++; }
        line[len] = '\0';
        if (*p == '\n') p++;
        ls = line;
        while (*ls == ' ' || *ls == '\t') ls++;
        if (*ls == '\0') { if (!prev_blank && j + 2 < cap) { dst[j++] = '\n'; prev_blank = 1; } continue; }
        if (strncmp(ls, "---", 3) == 0 && (ls[3] == '\0' || ls[3] == '-')) continue;
        if (*ls == '#') {
            if (j > 0 && !prev_blank && j + 2 < cap) { dst[j++] = '\n'; }
            while (*ls == '#' || *ls == ' ' || *ls == '\t') ls++;
        } else if ((ls[0] == '-' || ls[0] == '*') && ls[1] == ' ') {
            if (j > 0 && !prev_blank && j + 2 < cap) { dst[j++] = '\n'; }
            is_bullet = 1;
            ls += 2;
        }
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
    HINTERNET ses = WinHttpOpen(HUB_UPD_UA, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) ses = WinHttpOpen(HUB_UPD_UA, WINHTTP_ACCESS_TYPE_NO_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return NULL;
    {
        DWORD protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
        protos |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
        WinHttpSetOption(ses, WINHTTP_OPTION_SECURE_PROTOCOLS, &protos, sizeof(protos));
    }
    WinHttpSetTimeouts(ses, (int)timeout_ms, (int)timeout_ms, (int)timeout_ms, (int)timeout_ms);
    return ses;
}

static char *winhttp_get_body(HINTERNET ses, const WCHAR *host, const WCHAR *path,
                              size_t max_bytes, DWORD *out_sc) {
    HINTERNET con = NULL, req = NULL;
    char *body = NULL;
    size_t len = 0;
    DWORD sc = 0, sc_sz = sizeof(sc);
    if (out_sc) *out_sc = 0;
    con = WinHttpConnect(ses, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!con) goto done;
    req = WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) goto done;
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) goto done;
    if (!WinHttpReceiveResponse(req, NULL)) goto done;
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &sc, &sc_sz, NULL)) goto done;
    if (out_sc) *out_sc = sc;
    if (sc != 200) goto done;
    body = (char *)malloc(max_bytes);
    if (!body) goto done;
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

static int fetch_latest_tag_redirect(HINTERNET ses, char *out_tag, size_t cap, DWORD *out_sc) {
    HINTERNET con = NULL, req = NULL;
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD sc = 0, sc_sz = sizeof(sc), loc_sz = 0;
    WCHAR loc[512] = {0};
    int ok = 0;
    if (out_sc) *out_sc = 0;
    con = WinHttpConnect(ses, HUB_UPD_HOST, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!con) goto done;
    req = WinHttpOpenRequest(con, L"HEAD", HUB_UPD_LATEST_PATH, NULL, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) goto done;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) goto done;
    if (!WinHttpReceiveResponse(req, NULL)) goto done;
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &sc, &sc_sz, NULL)) goto done;
    if (out_sc) *out_sc = sc;
    if (sc >= 300 && sc < 400) {
        loc_sz = sizeof(loc);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION, NULL, loc, &loc_sz, NULL)) {
            const WCHAR *p = wcsstr(loc, L"/tag/");
            if (p) {
                char tag_a[64] = {0};
                p += 5;
                WideCharToMultiByte(CP_UTF8, 0, p, -1, tag_a, sizeof(tag_a) - 1, NULL, NULL);
                snprintf(out_tag, cap, "%s", tag_a);
                ok = 1;
            }
        }
    }
done:
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    return ok;
}

static void fetch_changelog_notes(HINTERNET ses, const char *tag, char *out_notes, size_t cap) {
    DWORD sc = 0;
    char *md = winhttp_get_body(ses, HUB_UPD_RAW_HOST, HUB_UPD_CL_PATH, 32768, &sc);
    char needle[80], *s;
    if (!md) return;
    snprintf(needle, sizeof(needle), "## [%s]", tag);
    s = strstr(md, needle);
    if (!s && tag[0] == 'v') { snprintf(needle, sizeof(needle), "## [%s]", tag + 1); s = strstr(md, needle); }
    if (s) {
        s = strchr(s, '\n');
        if (s) {
            char *e;
            s++;
            e = strstr(s, "\n## ");
            if (e) *e = '\0';
            sanitize_release_notes(s, out_notes, cap);
        }
    }
    free(md);
}

static DWORD WINAPI update_check_thread(LPVOID param) {
    HINTERNET ses = NULL;
    char tag[64] = {0}, notes[2048] = {0};
    DWORD sc = 0;
    int maj = 0, min = 0, pat = 0;
    (void)param;

    ses = open_winhttp_session(7000);
    if (!ses) {
        g_app.upd.status = UPD_ERROR;
        wcsncpy(g_app.upd.status_msg, tr(STR_NET_OFFLINE), 63);
        goto done;
    }

    if (fetch_latest_tag_redirect(ses, tag, sizeof(tag), &sc) && parse_semver(tag, &maj, &min, &pat)) {
        if (ver_is_newer(maj, min, pat)) {
            fetch_changelog_notes(ses, tag, notes, sizeof(notes));
            utf8_to_wide(tag, g_app.upd.version, 32);
            snprintf(g_app.upd.dl_url, sizeof(g_app.upd.dl_url),
                     HUB_UPD_PREFIX "%s/rgb_key.exe", tag);
            utf8_to_wide(notes, g_app.upd.notes, 1536);
            g_app.upd.status = UPD_AVAILABLE;
            swprintf(g_app.upd.status_msg, 64, tr(STR_UPD_AVAIL_FMT), g_app.upd.version);
        } else {
            g_app.upd.status = UPD_UPTODATE;
            wcsncpy(g_app.upd.status_msg, tr(STR_UPTODATE), 63);
        }
    } else if (sc == 403 || sc == 429) {
        g_app.upd.status = UPD_ERROR;
        wcsncpy(g_app.upd.status_msg, tr(STR_RATE_LIMITED), 63);
    } else {
        g_app.upd.status = UPD_ERROR;
        wcsncpy(g_app.upd.status_msg, sc == 0 ? tr(STR_NET_OFFLINE) : tr(STR_UPD_FAIL), 63);
    }

done:
    if (ses) WinHttpCloseHandle(ses);
    InterlockedExchange(&g_app.upd.busy, 0);
    if (g_app.hwnd) PostMessageW(g_app.hwnd, WM_HUB_UPD_RESULT, 0, 0);
    return 0;
}

static void start_update_check(int manual) {
    HANDLE th;
    if (InterlockedCompareExchange(&g_app.upd.busy, 1, 0) != 0) return;
    g_app.upd.manual = manual;
    g_app.upd.status = UPD_CHECKING;
    wcsncpy(g_app.upd.status_msg, tr(STR_CHECKING), 63);
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
    th = CreateThread(NULL, 0, update_check_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_app.upd.busy, 0);
}

static DWORD WINAPI update_dl_thread(LPVOID param) {
    HINTERNET ses = NULL, con = NULL, req = NULL;
    HANDLE hf = INVALID_HANDLE_VALUE;
    WCHAR url_w[512], host[128], path[384], tmp_path[MAX_PATH + 8];
    URL_COMPONENTSW uc;
    DWORD sc = 0, sc_sz = sizeof(sc);
    BOOL ok = FALSE;
    (void)param;

    if (strncmp(g_app.upd.dl_url, HUB_UPD_PREFIX, strlen(HUB_UPD_PREFIX)) != 0) goto done;
    utf8_to_wide(g_app.upd.dl_url, url_w, 512);
    ZeroMemory(&uc, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host; uc.dwHostNameLength = 128;
    uc.lpszUrlPath = path;  uc.dwUrlPathLength = 384;
    if (!WinHttpCrackUrl(url_w, 0, 0, &uc)) goto done;

    ses = open_winhttp_session(15000); if (!ses) goto done;
    con = WinHttpConnect(ses, host, uc.nPort, 0); if (!con) goto done;
    req = WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) goto done;
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) goto done;
    if (!WinHttpReceiveResponse(req, NULL)) goto done;
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &sc, &sc_sz, NULL)) goto done;
    if (sc != 200) goto done;

    swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path);
    hf = CreateFileW(tmp_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) goto done;
    {
        BYTE buf[8192];
        DWORD av = 0, gt = 0, wr = 0;
        for (;;) {
            if (!WinHttpQueryDataAvailable(req, &av) || av == 0) { ok = TRUE; break; }
            if (av > sizeof(buf)) av = sizeof(buf);
            if (!WinHttpReadData(req, buf, av, &gt) || gt == 0) { ok = TRUE; break; }
            if (!WriteFile(hf, buf, gt, &wr, NULL) || wr != gt) { ok = FALSE; break; }
        }
    }
done:
    if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
    if (!ok) {
        swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path);
        DeleteFileW(tmp_path);
    }
    InterlockedExchange(&g_app.upd.busy, 0);
    if (g_app.hwnd) PostMessageW(g_app.hwnd, WM_HUB_UPD_READY, ok ? 1 : 0, 0);
    return 0;
}

static void start_update_download(void) {
    HANDLE th;
    if (InterlockedCompareExchange(&g_app.upd.busy, 1, 0) != 0) return;
    g_app.upd.status = UPD_DOWNLOAD;
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
    th = CreateThread(NULL, 0, update_dl_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_app.upd.busy, 0);
}

/* ---------- Mode & Frame Engine ---------- */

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
    int prev_mode = g_app.cfg.mode;
    g_app.cfg.mode = hub_clamp_int(new_mode, HUB_MODE_OFF, HUB_MODE_STATIC);
    g_app.idle_state = HUB_IDLE_STATE_ACTIVE;
    g_app.idle_fade = 1.0f;
    g_app.alert_kind = HUB_ALERT_NONE;
    QueryPerformanceCounter(&g_app.last_tick_qpc);
    g_app.last_kb_tick = GetTickCount64();

    if (g_app.cfg.mode != HUB_MODE_MUSIC)   audio_stop();
    if (g_app.cfg.mode != HUB_MODE_AMBIENT) ambient_stop();

    if (g_app.cfg.mode == HUB_MODE_OFF || g_app.low_batt_off) {
        set_frame_timer(0);
        ec_reset_fn_bright();
        g_app.wake_fade = 0.0f;
        if (touch_ec_off) ec_led_off();
        g_app.status_text = g_app.low_batt_off ? tr(STR_ST_LOW_BATT)
                          : touch_ec_off ? (ec_available() ? tr(STR_ST_OFF) : tr(STR_ST_KB_UNAVAIL))
                          : tr(STR_ST_FN_SYNC);
        sync_raw_input_registration();
        trim_memory();
    } else {
        if (!ec_is_gate_armed() || prev_mode == HUB_MODE_OFF) {
            ec_gate_on_dark();
            g_app.wake_fade = 0.0f;
        } else {
            ec_rearm_gate_seamless();
        }
        QueryPerformanceCounter(&g_app.anim_start);
        if (g_app.cfg.mode == HUB_MODE_AMBIENT) {
            ambient_start(g_app.cfg.target_monitor);
            g_app.status_text = ec_available() ? tr(STR_ST_ACTIVE) : tr(STR_ST_KB_UNAVAIL);
        } else if (g_app.cfg.mode == HUB_MODE_MUSIC) {
            audio_start();
            g_app.status_text = ec_available() ? (audio_is_active() ? tr(STR_ST_LISTENING) : tr(STR_ST_AUDIO_WAIT)) : tr(STR_ST_KB_UNAVAIL);
        } else {
            g_app.status_text = ec_available() ? tr(STR_ST_ACTIVE) : tr(STR_ST_KB_UNAVAIL);
        }
        sync_raw_input_registration();
        set_frame_timer(HUB_FRAME_MS);
        on_frame_tick();
    }

    update_tray_icon();
    if (g_app.cfg.mode != HUB_MODE_OFF) g_app.cfg.last_active_mode = g_app.cfg.mode;
    if (persist && g_app.cfg.mode != prev_mode) { g_app.settings_dirty = 1; save_settings(); }
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) {
        resize_window_to_state();
        compute_layout();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

static void apply_mode(int new_mode, int persist) {
    if (g_app.low_batt_off && new_mode != HUB_MODE_OFF) {
        g_app.low_batt_saved_mode = new_mode;
        return;
    }
    apply_mode_internal(new_mode, persist, 1);
}

static void cycle_mode_dir(int dir) {
    static const int kOrder[6] = {
        HUB_MODE_STATIC, HUB_MODE_BREATHE, HUB_MODE_RAINBOW,
        HUB_MODE_MUSIC, HUB_MODE_AMBIENT, HUB_MODE_OFF
    };
    int i, cur = 0;
    for (i = 0; i < 6; i++) if (kOrder[i] == g_app.cfg.mode) { cur = i; break; }
    apply_mode(kOrder[(cur + dir + 6) % 6], 1);
}

static void toggle_off_mode(void) {
    if (g_app.cfg.mode == HUB_MODE_OFF)
        apply_mode(g_app.cfg.last_active_mode != HUB_MODE_OFF ? g_app.cfg.last_active_mode : HUB_MODE_BREATHE, 1);
    else {
        g_app.cfg.last_active_mode = g_app.cfg.mode;
        apply_mode(HUB_MODE_OFF, 1);
    }
}

static void set_base_color(COLORREF c, int update_slot, int immediate) {
    g_app.cfg.base_r = GetRValue(c);
    g_app.cfg.base_g = GetGValue(c);
    g_app.cfg.base_b = GetBValue(c);
    if (update_slot) g_app.cfg.slots[g_app.cfg.active_slot] = c;
    sync_picker_from_base();
    if (immediate && g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off && g_app.idle_state != HUB_IDLE_STATE_OFF)
        on_frame_tick();
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
}

static void cycle_color_slot_dir(int dir) {
    g_app.cfg.active_slot = (g_app.cfg.active_slot + dir + HUB_SLOT_COUNT) % HUB_SLOT_COUNT;
    g_app.settings_dirty = 1;
    set_base_color(g_app.cfg.slots[g_app.cfg.active_slot], 0, 1);
    save_settings();
}

static int step_bright(int cur, int dir) {
    return hub_clamp_int(((cur + 5) / 10) * 10 + dir * 10, 10, 100);
}

static void adjust_brightness(int dir) {
    int ch = 0;
    if (g_app.cfg.mode == HUB_MODE_STATIC)       { int v = step_bright(g_app.cfg.static_bright, dir);  if (v != g_app.cfg.static_bright)  { g_app.cfg.static_bright = v;  ch = 1; } }
    else if (g_app.cfg.mode == HUB_MODE_RAINBOW) { int v = step_bright(g_app.cfg.rainbow_bright, dir); if (v != g_app.cfg.rainbow_bright) { g_app.cfg.rainbow_bright = v; ch = 1; } }
    else if (g_app.cfg.mode == HUB_MODE_AMBIENT) { int v = step_bright(g_app.cfg.ambient_bright, dir); if (v != g_app.cfg.ambient_bright) { g_app.cfg.ambient_bright = v; ch = 1; } }
    else                                         { int v = step_bright(g_app.cfg.master_bright, dir);  if (v != g_app.cfg.master_bright)  { g_app.cfg.master_bright = v;  ch = 1; } }
    if (ch) {
        g_app.settings_dirty = 1;
        save_settings();
        if (g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off && g_app.idle_state != HUB_IDLE_STATE_OFF)
            on_frame_tick();
        if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

static void rearm_after_wake(void) {
    if (!g_app.cfg.restore_after_sleep) return;
    if (g_app.low_batt_off || g_app.cfg.mode == HUB_MODE_OFF) return;
    g_app.idle_state = HUB_IDLE_STATE_ACTIVE;
    g_app.wake_fade = 0.0f;
    g_app.idle_fade = 1.0f;
    g_app.last_kb_tick = GetTickCount64();
    QueryPerformanceCounter(&g_app.last_tick_qpc);
    QueryPerformanceCounter(&g_app.anim_start);
    ec_gate_on_dark();
    if (g_app.cfg.mode == HUB_MODE_AMBIENT) ambient_start(g_app.cfg.target_monitor);
    if (g_app.cfg.mode == HUB_MODE_MUSIC)   audio_start();
    set_frame_timer(HUB_FRAME_MS);
}

/* ---------- Smart Power Alert Callbacks (called by display_power.c) ---------- */

void hub_enter_low_batt_off(void) {
    if (g_app.low_batt_off) return;
    g_app.low_batt_off = 1;
    g_app.low_batt_saved_mode = g_app.cfg.mode;
    g_app.alert_kind = HUB_ALERT_LOW_BATT_RED;
    g_app.idle_state = HUB_IDLE_STATE_ACTIVE;
    audio_stop();
    ambient_stop();
    QueryPerformanceCounter(&g_app.alert_start);
    QueryPerformanceCounter(&g_app.last_tick_qpc);
    ec_gate_on_dark();
    set_frame_timer(HUB_FRAME_MS);
    g_app.status_text = tr(STR_ST_LOW_BATT);
    sync_raw_input_registration();
    update_tray_icon();
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
}

void hub_exit_low_batt_off(void) {
    int restore;
    if (!g_app.low_batt_off) return;
    g_app.low_batt_off = 0;
    restore = g_app.low_batt_saved_mode;
    if (restore != HUB_MODE_OFF) {
        g_app.cfg.mode = restore;
        g_app.wake_fade = 0.0f;
        g_app.idle_fade = 1.0f;
        g_app.idle_state = HUB_IDLE_STATE_ACTIVE;
        QueryPerformanceCounter(&g_app.last_tick_qpc);
        QueryPerformanceCounter(&g_app.anim_start);
        ec_gate_on_dark();
        if (restore == HUB_MODE_MUSIC)   audio_start();
        if (restore == HUB_MODE_AMBIENT) ambient_start(g_app.cfg.target_monitor);
        set_frame_timer(HUB_FRAME_MS);
        g_app.status_text = tr(STR_ST_ACTIVE);
    } else {
        g_app.status_text = tr(STR_ST_OFF);
    }
    sync_raw_input_registration();
    update_tray_icon();
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
}

void hub_trigger_rgb_alert(int alert_kind) {
    /* Priority 1 always wins: NEVER interrupt Low Battery Auto-OFF! */
    if (g_app.low_batt_off || display_power_is_low_batt_off()) return;
    if (alert_kind != HUB_ALERT_FULL_GREEN &&
        alert_kind != HUB_ALERT_CHARGING_GREEN) return;
    if (g_app.alert_kind == HUB_ALERT_NONE) {
        g_app.alert_restore_mode = g_app.cfg.mode;
        g_app.alert_restore_idle = g_app.idle_state;
    }
    g_app.alert_kind = alert_kind;
    QueryPerformanceCounter(&g_app.alert_start);
    QueryPerformanceCounter(&g_app.last_tick_qpc);
    ec_gate_on_dark();
    set_frame_timer(HUB_FRAME_MS);
    g_app.status_text = tr(STR_ST_ALERT);
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
}

void hub_notify_config_changed(void) {
    g_app.settings_dirty = 1;
    save_settings();
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) {
        compute_layout();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

static void on_frame_tick(void) {
    LARGE_INTEGER now_qpc;
    float dt_s;
    double fade_mult;
    unsigned char r = 0, g = 0, b = 0;
    const WCHAR *prev_st = g_app.status_text;
    ULONGLONG now_ms;

    QueryPerformanceCounter(&now_qpc);
    dt_s = (float)((double)(now_qpc.QuadPart - g_app.last_tick_qpc.QuadPart) / (double)g_app.qpc_freq.QuadPart);
    g_app.last_tick_qpc = now_qpc;
    if (dt_s < 0.0f || dt_s > 0.25f) dt_s = (float)HUB_FRAME_MS / 1000.0f;

    /* Priority 1: Low Battery Red pulse (3x) -> slow fade-out (1.5s) -> OFF */
    if (g_app.alert_kind == HUB_ALERT_LOW_BATT_RED) {
        double elapsed_s = (double)(now_qpc.QuadPart - g_app.alert_start.QuadPart) / (double)g_app.qpc_freq.QuadPart;
        const double pulse_end = 3.6;
        const double total_s   = 5.1;
        if (elapsed_s >= total_s) {
            g_app.alert_kind = HUB_ALERT_NONE;
            ec_led_idle_sleep();
            g_app.idle_sleep_tick = GetTickCount64();
            set_frame_timer(0);
            sync_raw_input_registration();
            trim_memory();
            if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
            return;
        }
        if (elapsed_s < pulse_end) {
            double phase = fmod(elapsed_s, 1.2) / 1.2;
            double wave = pow(0.5 * (1.0 - cos(phase * 2.0 * M_PI)), 1.4);
            /* End on a dim red peak so the slow fade-out flows seamlessly */
            if (elapsed_s > 3.0) wave = 0.5 + 0.5 * wave;
            rgb_scale_calibrated(255, 0, 0, 90, wave, &r, &g, &b);
        } else {
            double ft = 1.0 - (elapsed_s - pulse_end) / (total_s - pulse_end);
            if (ft < 0.0) ft = 0.0;
            rgb_scale_calibrated(255, 0, 0, 90, 0.5 * ft * ft, &r, &g, &b);
        }
        ec_send_rgb(r, g, b, 0);
        return;
    }

    /* Priority 2: Smart Battery RGB Alert (smooth sine pulses) */
    if (g_app.alert_kind != HUB_ALERT_NONE) {
        double elapsed_s = (double)(now_qpc.QuadPart - g_app.alert_start.QuadPart) / (double)g_app.qpc_freq.QuadPart;
        double total_s = (g_app.alert_kind == HUB_ALERT_CHARGING_GREEN) ? 2.6 : 3.9;
        if (g_app.low_batt_off || display_power_is_low_batt_off()) {
            g_app.alert_kind = HUB_ALERT_NONE;
            return;
        }
        if (elapsed_s >= total_s) {
            int rm = g_app.alert_restore_mode;
            int ri = g_app.alert_restore_idle;
            g_app.alert_kind = HUB_ALERT_NONE;
            if (rm == HUB_MODE_OFF) {
                apply_mode_internal(HUB_MODE_OFF, 0, 1);
            } else if (ri == HUB_IDLE_STATE_OFF) {
                g_app.idle_state = HUB_IDLE_STATE_OFF;
                g_app.idle_fade = 0.0f;
                g_app.idle_sleep_tick = GetTickCount64();
                ec_led_idle_sleep();
                set_frame_timer(0);
                g_app.status_text = tr(STR_ST_IDLE);
                trim_memory();
            } else {
                g_app.wake_fade = 0.0f;
                QueryPerformanceCounter(&g_app.anim_start);
                g_app.status_text = tr(STR_ST_ACTIVE);
            }
            if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
            return;
        }
        {
            double phase = fmod(elapsed_s, 1.3) / 1.3;
            double wave = pow(0.5 * (1.0 - cos(phase * 2.0 * M_PI)), 1.6);
            rgb_scale_calibrated(0, 240, 90, 90, wave, &r, &g, &b);
            ec_send_rgb(r, g, b, 0);
        }
        return;
    }

    if (g_app.low_batt_off || g_app.cfg.mode == HUB_MODE_OFF) return;

    if (ec_poll_fn_changed()) {
        apply_mode_internal(HUB_MODE_OFF, 1, 0);
        return;
    }

    now_ms = GetTickCount64();
    if (g_app.wake_fade < 1.0f) {
        g_app.wake_fade += dt_s / HUB_WAKE_FADE_S;
        if (g_app.wake_fade > 1.0f) g_app.wake_fade = 1.0f;
    }

    /* Keyboard-only idle fade */
    if (mode_uses_idle(g_app.cfg.mode) && g_app.cfg.idle_mode != HUB_IDLE_DISABLED) {
        ULONGLONG idle_ms = now_ms - g_app.last_kb_tick;
        ULONGLONG limit_ms = (ULONGLONG)g_app.cfg.idle_sec * 1000ULL;
        if (idle_ms >= limit_ms) {
            if (g_app.cfg.idle_mode == HUB_IDLE_OFF) {
                g_app.idle_fade -= dt_s / HUB_FADE_OUT_OFF_S;
                if (g_app.idle_fade <= 0.001f) {
                    g_app.idle_fade = 0.0f;
                    g_app.idle_state = HUB_IDLE_STATE_OFF;
                    g_app.idle_sleep_tick = GetTickCount64();
                    ec_led_idle_sleep();
                    set_frame_timer(0);
                    g_app.status_text = tr(STR_ST_IDLE);
                    trim_memory();
                    if (g_app.hwnd && IsWindowVisible(g_app.hwnd)) InvalidateRect(g_app.hwnd, NULL, FALSE);
                    return;
                }
                g_app.status_text = tr(STR_ST_FADING);
            } else {
                g_app.idle_state = HUB_IDLE_STATE_DIMMED;
                g_app.idle_fade -= (1.0f - 0.15f) * (dt_s / HUB_FADE_OUT_DIM_S);
                if (g_app.idle_fade < 0.15f) g_app.idle_fade = 0.15f;
                g_app.status_text = tr(STR_ST_DIMMED);
            }
        } else {
            g_app.idle_state = HUB_IDLE_STATE_ACTIVE;
            if (g_app.idle_fade < 1.0f) {
                g_app.idle_fade += dt_s / HUB_WAKE_FADE_S;
                if (g_app.idle_fade > 1.0f) g_app.idle_fade = 1.0f;
            }
        }
    } else {
        g_app.idle_state = HUB_IDLE_STATE_ACTIVE;
        g_app.idle_fade = 1.0f;
    }

    fade_mult = (double)hub_smoothstep01(g_app.wake_fade) * (double)g_app.idle_fade;

    if (g_app.cfg.mode == HUB_MODE_STATIC) {
        rgb_scale_calibrated(g_app.cfg.base_r, g_app.cfg.base_g, g_app.cfg.base_b,
                             g_app.cfg.static_bright, fade_mult, &r, &g, &b);
        if (g_app.idle_state == HUB_IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && ec_available())
            g_app.status_text = tr(STR_ST_ACTIVE);
    } else if (g_app.cfg.mode == HUB_MODE_BREATHE) {
        double elapsed_ms = (double)(now_qpc.QuadPart - g_app.anim_start.QuadPart) * 1000.0 / (double)g_app.qpc_freq.QuadPart;
        double dur_ms = (double)g_app.cfg.breathe_ds * 100.0;
        double phase = fmod(elapsed_ms, dur_ms) / dur_ms;
        double wave = 0.5 * (1.0 - cos(phase * 2.0 * M_PI));
        rgb_scale_calibrated(g_app.cfg.base_r, g_app.cfg.base_g, g_app.cfg.base_b,
                             g_app.cfg.master_bright, pow(wave, 2.2) * fade_mult, &r, &g, &b);
        if (g_app.idle_state == HUB_IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && ec_available())
            g_app.status_text = tr(STR_ST_ACTIVE);
    } else if (g_app.cfg.mode == HUB_MODE_RAINBOW) {
        double elapsed_ms = (double)(now_qpc.QuadPart - g_app.anim_start.QuadPart) * 1000.0 / (double)g_app.qpc_freq.QuadPart;
        double dur_ms = (double)g_app.cfg.rainbow_s * 1000.0;
        float rf, gf, bf;
        hub_hsv_to_rgb((float)(fmod(elapsed_ms, dur_ms) / dur_ms * 360.0), 1.0f, 1.0f, &rf, &gf, &bf);
        rgb_scale_calibrated((unsigned char)lround(pow((double)rf, 2.2) * 255.0),
                             (unsigned char)lround(pow((double)gf, 2.2) * 255.0),
                             (unsigned char)lround(pow((double)bf, 2.2) * 255.0),
                             g_app.cfg.rainbow_bright, fade_mult, &r, &g, &b);
        if (g_app.idle_state == HUB_IDLE_STATE_ACTIVE && g_app.idle_fade >= 0.999f && ec_available())
            g_app.status_text = tr(STR_ST_ACTIVE);
    } else if (g_app.cfg.mode == HUB_MODE_AMBIENT) {
        unsigned char ar, ag, ab;
        ambient_sample(g_app.cfg.ambient_smooth, g_app.cfg.base_r, g_app.cfg.base_g, g_app.cfg.base_b, &ar, &ag, &ab);
        rgb_scale_calibrated(ar, ag, ab, g_app.cfg.ambient_bright, fade_mult, &r, &g, &b);
        if (ec_available()) g_app.status_text = tr(STR_ST_ACTIVE);
    } else if (g_app.cfg.mode == HUB_MODE_MUSIC) {
        float dyn_hue = 0.0f;
        float raw_lv = audio_poll_level(dt_s, g_app.cfg.music_sens, &dyn_hue);
        double level = (double)raw_lv * fade_mult;
        g_app.audio_level = raw_lv;
        g_app.status_text = audio_is_active() ? tr(STR_ST_LISTENING) : tr(STR_ST_AUDIO_WAIT);
        if (g_app.cfg.music_color_mode == HUB_MUSIC_COL_DYNAMIC) {
            float rf, gf, bf;
            hub_hsv_to_rgb(dyn_hue, 1.0f, 1.0f, &rf, &gf, &bf);
            rgb_scale_calibrated((unsigned char)lroundf(rf * 255.0f),
                                 (unsigned char)lroundf(gf * 255.0f),
                                 (unsigned char)lroundf(bf * 255.0f),
                                 g_app.cfg.master_bright, level, &r, &g, &b);
        } else {
            rgb_scale_calibrated(g_app.cfg.base_r, g_app.cfg.base_g, g_app.cfg.base_b,
                                 g_app.cfg.master_bright, level, &r, &g, &b);
        }
    }

    ec_send_rgb(r, g, b, 0);

    /* On-demand preview bar invalidation ONLY when visible and changed */
    if (g_app.hwnd && IsWindowVisible(g_app.hwnd) && !g_app.upd.show_modal && g_app.tab == HUB_TAB_RGB) {
        unsigned char cr, cg, cb;
        int diff;
        ec_get_current_rgb(&cr, &cg, &cb);
        diff = abs((int)cr - (int)g_app.last_prev_r) + abs((int)cg - (int)g_app.last_prev_g) + abs((int)cb - (int)g_app.last_prev_b);
        if (prev_st != g_app.status_text || ((g_app.preview_tick++ & 1) == 0 && diff >= 4)) {
            RECT pr = { S(16), S(56), S(WIN_W - 16), S(106) };
            g_app.last_prev_r = cr; g_app.last_prev_g = cg; g_app.last_prev_b = cb;
            InvalidateRect(g_app.hwnd, &pr, FALSE);
        }
    }
}

/* ---------- GDI+ Drawing Primitives ---------- */

static GpPath *make_round_path(REAL x, REAL y, REAL w, REAL h, REAL r) {
    GpPath *p = NULL;
    REAL d;
    if (r < 0.0f) r = 0.0f;
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    d = r * 2.0f;
    GdipCreatePath(FillModeAlternate, &p);
    if (!p) return NULL;
    if (d < 1.0f) {
        GdipAddPathRectangle(p, x, y, w, h);
    } else {
        GdipAddPathArc(p, x, y, d, d, 180.0f, 90.0f);
        GdipAddPathArc(p, x + w - d, y, d, d, 270.0f, 90.0f);
        GdipAddPathArc(p, x + w - d, y + h - d, d, d, 0.0f, 90.0f);
        GdipAddPathArc(p, x, y + h - d, d, d, 90.0f, 90.0f);
        GdipClosePathFigure(p);
    }
    return p;
}

static void gp_round_rect(GpGraphics *gr, const RECT *rc, REAL r, COLORREF fill, COLORREF border, REAL bw) {
    GpPath *p = make_round_path((REAL)rc->left + 0.5f, (REAL)rc->top + 0.5f,
                              (REAL)(rc->right - rc->left) - 1.0f,
                              (REAL)(rc->bottom - rc->top) - 1.0f, r);
    GpSolidFill *br = NULL;
    GpPen *pen = NULL;
    if (!p) return;
    GdipCreateSolidFill(argb_of(fill, 255), &br);
    if (br) { GdipFillPath(gr, (GpBrush *)br, p); GdipDeleteBrush((GpBrush *)br); }
    if (bw > 0.0f) {
        GdipCreatePen1(argb_of(border, 255), bw, UnitPixel, &pen);
        if (pen) { GdipDrawPath(gr, pen, p); GdipDeletePen(pen); }
    }
    GdipDeletePath(p);
}

/* Hybrid renderer: GDI+ antialiased shapes + Win32 ClearType Poppins text (zero jagged pixels!). */
static void gp_text(GpGraphics *gr, HDC dc, const WCHAR *s, const RECT *rc, HFONT font,
                    COLORREF col, UINT hfmt, UINT vfmt, BOOL wrap) {
    RECT box;
    HGDIOBJ old_f;
    UINT flags = hfmt | vfmt;
    if (!s || !font || !rc || !dc) return;
    if (gr) GdipFlush(gr, FlushIntentionSync);
    box = *rc;
    flags |= wrap ? (DT_WORDBREAK | DT_EDITCONTROL) : (DT_SINGLELINE | DT_END_ELLIPSIS);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, col);
    old_f = SelectObject(dc, font);
    DrawTextW(dc, s, -1, &box, flags);
    SelectObject(dc, old_f);
}

static void gp_circle(GpGraphics *gr, REAL cx, REAL cy, REAL r, COLORREF fill, COLORREF border, REAL bw) {
    GpSolidFill *br = NULL;
    GpPen *pen = NULL;
    GdipCreateSolidFill(argb_of(fill, 255), &br);
    if (br) { GdipFillEllipse(gr, (GpBrush *)br, cx - r, cy - r, r * 2.0f, r * 2.0f); GdipDeleteBrush((GpBrush *)br); }
    if (bw > 0.0f) {
        GdipCreatePen1(argb_of(border, 255), bw, UnitPixel, &pen);
        if (pen) { GdipDrawEllipse(gr, pen, cx - r, cy - r, r * 2.0f, r * 2.0f); GdipDeletePen(pen); }
    }
}

static void gp_pill_btn(GpGraphics *gr, HDC dc, const RECT *rc, const WCHAR *lbl, int active, int hov,
                        COLORREF accent, REAL r, HFONT font, const HubPalette *th) {
    COLORREF ra = readable_accent(accent);
    COLORREF fill = active ? blend_col(th->card, ra, g_app.is_light ? 0.14f : 0.18f)
                           : (hov ? th->hover : th->ctrl);
    COLORREF bdr  = active ? ra : (hov ? blend_col(th->border, th->muted, 0.35f) : th->border);
    COLORREF tc   = active ? th->text : (hov ? th->text : th->muted);
    gp_round_rect(gr, rc, r, fill, bdr, active ? 1.5f : 1.0f);
    gp_text(gr, dc, lbl, rc, font, tc, DT_CENTER, DT_VCENTER, FALSE);
}

static void gp_toggle(GpGraphics *gr, const RECT *rc, int on, COLORREF accent, int hov, const HubPalette *th) {
    REAL h = (REAL)(rc->bottom - rc->top);
    COLORREF ra = readable_accent(accent);
    COLORREF bg = on ? ra : (hov ? th->hover : th->ctrl);
    COLORREF bdr = on ? ra : th->border;
    COLORREF knob = on ? (rgb_luminance(ra) > 0.62 ? RGB(17, 24, 39) : RGB(255, 255, 255)) : th->muted;
    REAL thumb_r = (h - (REAL)S(6)) * 0.5f;
    REAL cy = (REAL)rc->top + h * 0.5f;
    REAL cx = on ? ((REAL)rc->right - (REAL)S(3) - thumb_r) : ((REAL)rc->left + (REAL)S(3) + thumb_r);
    gp_round_rect(gr, rc, h * 0.5f, bg, bdr, 1.0f);
    gp_circle(gr, cx, cy, thumb_r, knob, knob, 0.0f);
}

static void gp_slider(GpGraphics *gr, const RECT *rc, int val, int mn, int mx,
                      COLORREF accent, int hov, int drag, int enabled, const HubPalette *th) {
    REAL t = (mx > mn) ? hub_clamp_f((float)(val - mn) / (float)(mx - mn), 0.0f, 1.0f) : 0.0f;
    int cy = (rc->top + rc->bottom) / 2;
    int tr_h = S(5);
    RECT trk = { rc->left, cy - tr_h / 2, rc->right, cy + (tr_h + 1) / 2 };
    int tx = rc->left + (int)lroundf((float)(rc->right - rc->left) * t);
    RECT fi = { trk.left, trk.top, tx, trk.bottom };
    gp_round_rect(gr, &trk, (REAL)tr_h * 0.5f, th->track, th->track, 0.0f);
    if (enabled && tx > trk.left + 2) {
        gp_round_rect(gr, &fi, (REAL)tr_h * 0.5f, accent, accent, 0.0f);
    }
    gp_circle(gr, (REAL)tx, (REAL)cy, (REAL)S((hov || drag) && enabled ? 7 : 6),
              enabled ? (g_app.is_light ? RGB(255, 255, 255) : th->text) : th->subtle,
              enabled ? accent : th->border, enabled ? 2.0f : 1.0f);
}

static void gp_spectrum_bar(GpGraphics *gr, const RECT *rc, int is_sat, const HubPalette *th) {
    int w = rc->right - rc->left;
    REAL pos = is_sat ? hub_clamp_f((g_app.picker_sat - 0.30f) / 0.70f, 0.0f, 1.0f)
                      : hub_clamp_f(g_app.picker_hue / 360.0f, 0.0f, 1.0f);
    int tx = rc->left + (int)lroundf((float)w * pos);
    int cy = (rc->top + rc->bottom) / 2;
    GpPath *clip_p = make_round_path((REAL)rc->left, (REAL)rc->top, (REAL)w, (REAL)(rc->bottom - rc->top), (REAL)(rc->bottom - rc->top) * 0.5f);
    if (clip_p) {
        int x;
        GdipSetClipPath(gr, clip_p, CombineModeReplace);
        for (x = 0; x < w; x += 2) {
            float rf, gf, bf, t = (float)x / (float)(w > 1 ? w - 1 : 1);
            GpSolidFill *br = NULL;
            if (is_sat) hub_hsv_to_rgb(g_app.picker_hue, 0.30f + t * 0.70f, 1.0f, &rf, &gf, &bf);
            else hub_hsv_to_rgb(t * 360.0f, 1.0f, 1.0f, &rf, &gf, &bf);
            GdipCreateSolidFill(argb_of(RGB((int)(rf * 255), (int)(gf * 255), (int)(bf * 255)), 255), &br);
            if (br) {
                GdipFillRectangle(gr, (GpBrush *)br, (REAL)(rc->left + x), (REAL)rc->top, 2.5f, (REAL)(rc->bottom - rc->top));
                GdipDeleteBrush((GpBrush *)br);
            }
        }
        GdipResetClip(gr);
        GdipDeletePath(clip_p);
    }
    gp_circle(gr, (REAL)tx, (REAL)cy, (REAL)S(7), RGB(255, 255, 255), th->border, 1.5f);
}

/* ---------- Layout ---------- */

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

    /* Header 3-tab segmented pill: RGB | Display | Settings */
    {
        int tw = S(198), th = S(30), tx = S(WIN_W) - pad - tw, ty = S(12), tw3 = (tw - S(4)) / 3;
        SetRect(&g_app.rc_ctrl[HIT_TAB_RGB],      tx + S(2), ty + S(2), tx + S(2) + tw3, ty + th - S(2));
        SetRect(&g_app.rc_ctrl[HIT_TAB_DISPLAY],  tx + S(2) + tw3, ty + S(2), tx + S(2) + tw3 * 2, ty + th - S(2));
        SetRect(&g_app.rc_ctrl[HIT_TAB_SETTINGS], tx + S(2) + tw3 * 2, ty + S(2), tx + tw - S(2), ty + th - S(2));
    }

    /* Footer Exit */
    SetRect(&g_app.rc_ctrl[HIT_EXIT], S(WIN_W) - pad - S(58), wh - S(FOOTER_H) + S(9), S(WIN_W) - pad, wh - S(9));

    if (g_app.tab == HUB_TAB_RGB) {
        int w3 = (cw - gap * 2) / 3, my1 = S(142), mh = S(32), my2 = my1 + mh + gap;
        int ex = g_app.picker_open ? S(PICKER_EXTRA_H) : 0;
        int sg = S(6), sw = (cw - sg * (HUB_SLOT_COUNT - 1)) / HUB_SLOT_COUNT, sy = S(278);

        SetRect(&g_app.rc_ctrl[HIT_MODE_STATIC],  cx, my1, cx + w3, my1 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_BREATHE], cx + w3 + gap, my1, cx + w3 * 2 + gap, my1 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_RAINBOW], cx + (w3 + gap) * 2, my1, cx + cw, my1 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_MUSIC],   cx, my2, cx + w3, my2 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_AMBIENT], cx + w3 + gap, my2, cx + w3 * 2 + gap, my2 + mh);
        SetRect(&g_app.rc_ctrl[HIT_MODE_OFF],     cx + (w3 + gap) * 2, my2, cx + cw, my2 + mh);

        SetRect(&g_app.rc_ctrl[HIT_CUSTOM], cx + cw - S(52), S(254), cx + cw, S(272));
        for (i = 0; i < HUB_SLOT_COUNT; i++) {
            int x = cx + i * (sw + sg);
            int r = (i == HUB_SLOT_COUNT - 1) ? (cx + cw) : (x + sw);
            SetRect(&g_app.rc_ctrl[HIT_SWATCH_0 + i], x, sy, r, sy + S(30));
        }
        if (g_app.picker_open) {
            SetRect(&g_app.rc_ctrl[HIT_RESET_SLOTS], cx + cw - S(56), S(315), cx + cw, S(332));
            SetRect(&g_app.rc_ctrl[HIT_PICKER_HUE],  cx, S(335), cx + cw, S(350));
            SetRect(&g_app.rc_ctrl[HIT_PICKER_SAT],  cx, S(370), cx + cw, S(385));
        }

        if (g_app.cfg.mode == HUB_MODE_MUSIC) {
            int pw = (S(148) - S(4)) / 2, px = cx + cw - S(148);
            SetRect(&g_app.rc_ctrl[HIT_MUSIC_COL_STATIC],  px, S(346) + ex, px + pw, S(370) + ex);
            SetRect(&g_app.rc_ctrl[HIT_MUSIC_COL_DYNAMIC], px + pw + S(4), S(346) + ex, cx + cw, S(370) + ex);
            SetRect(&g_app.rc_ctrl[HIT_SLIDER_1], cx, S(410) + ex, cx + cw, S(434) + ex);
        } else if (g_app.cfg.mode != HUB_MODE_OFF) {
            SetRect(&g_app.rc_ctrl[HIT_SLIDER_1], cx, S(364) + ex, cx + cw, S(388) + ex);
            if (g_app.cfg.mode == HUB_MODE_RAINBOW || g_app.cfg.mode == HUB_MODE_AMBIENT) {
                SetRect(&g_app.rc_ctrl[HIT_SLIDER_2], cx, S(410) + ex, cx + cw, S(434) + ex);
            }
        }
    } else if (g_app.tab == HUB_TAB_DISPLAY) {
        int oy = S(HEADER_H) - g_app.disp_scroll_y;
        int vp_top = S(HEADER_H), vp_bot = wh - S(FOOTER_H);
        int list_y = oy + S(272);
        SetRect(&g_app.rc_ctrl[HIT_DIMMER_TOG],    cx + cw - S(42), oy + S(20), cx + cw, oy + S(42));
        SetRect(&g_app.rc_ctrl[HIT_SLIDER_DIMMER], cx, oy + S(66), cx + cw, oy + S(90));

        SetRect(&g_app.rc_ctrl[HIT_MON_SELECT],    cx + S(124), oy + S(156), cx + cw, oy + S(182));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_DEF60],  cx + cw - S(42), oy + S(192), cx + cw, oy + S(214));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_AC144],  cx + cw - S(42), oy + S(224), cx + cw, oy + S(246));
        SetRect(&g_app.rc_ctrl[HIT_ADD_APP],       cx + cw - S(104), oy + S(254), cx + cw, oy + S(278));

        for (i = 0; i < g_app.cfg.whitelist_count; i++) {
            int ry = list_y + S(12) + i * S(32);
            SetRect(&g_app.rc_ctrl[HIT_WL_DEL_BASE + i], cx + cw - S(28), ry + S(4), cx + cw - S(4), ry + S(26));
        }

        for (i = HIT_DIMMER_TOG; i < HIT_WL_DEL_BASE + g_app.cfg.whitelist_count; i++) {
            if (g_app.rc_ctrl[i].bottom <= vp_top || g_app.rc_ctrl[i].top >= vp_bot)
                SetRectEmpty(&g_app.rc_ctrl[i]);
        }
    } else {
        int oy = S(HEADER_H) - g_app.scroll_y;
        int vp_top = S(HEADER_H), vp_bot = wh - S(FOOTER_H);
        int w3 = (cw - gap * 2) / 3;
        int tw = S(214), tx = cx + cw - tw, tw3 = (tw - S(6)) / 3, tw2 = (tw - S(4)) / 2;

        /* Card 1: Appearance */
        SetRect(&g_app.rc_ctrl[HIT_THEME_SYS],   tx, oy + S(38), tx + tw3, oy + S(64));
        SetRect(&g_app.rc_ctrl[HIT_THEME_DARK],  tx + tw3 + S(3), oy + S(38), tx + tw3 * 2 + S(3), oy + S(64));
        SetRect(&g_app.rc_ctrl[HIT_THEME_LIGHT], tx + (tw3 + S(3)) * 2, oy + S(38), cx + cw, oy + S(64));
        SetRect(&g_app.rc_ctrl[HIT_LANG_EN],     tx, oy + S(72), tx + tw2, oy + S(98));
        SetRect(&g_app.rc_ctrl[HIT_LANG_ID],     tx + tw2 + S(4), oy + S(72), cx + cw, oy + S(98));

        /* Card 2: Behavior */
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_STARTUP],   cx + cw - S(42), oy + S(148), cx + cw, oy + S(170));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_RESTORE],   cx + cw - S(42), oy + S(178), cx + cw, oy + S(200));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_CLOSETRAY], cx + cw - S(42), oy + S(208), cx + cw, oy + S(230));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_OSD],       cx + cw - S(42), oy + S(238), cx + cw, oy + S(260));

        SetRect(&g_app.rc_ctrl[HIT_IDLE_DIS],   cx, oy + S(290), cx + w3, oy + S(316));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_DIM],   cx + w3 + gap, oy + S(290), cx + w3 * 2 + gap, oy + S(316));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_OFF],   cx + (w3 + gap) * 2, oy + S(290), cx + cw, oy + S(316));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_MINUS], cx + cw - S(104), oy + S(322), cx + cw - S(82), oy + S(344));
        SetRect(&g_app.rc_ctrl[HIT_IDLE_PLUS],  cx + cw - S(22), oy + S(322), cx + cw, oy + S(344));
        SetRect(&g_app.rc_ctrl[HIT_SLIDER_IDLE],cx, oy + S(348), cx + cw, oy + S(370));

        SetRect(&g_app.rc_ctrl[HIT_THERMAL_ECO],  cx, oy + S(400), cx + w3, oy + S(426));
        SetRect(&g_app.rc_ctrl[HIT_THERMAL_BAL],  cx + w3 + gap, oy + S(400), cx + w3 * 2 + gap, oy + S(426));
        SetRect(&g_app.rc_ctrl[HIT_THERMAL_FULL], cx + (w3 + gap) * 2, oy + S(400), cx + cw, oy + S(426));

        /* Card 3: Smart Battery Alerts */
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_LOWBATT],     cx + cw - S(42), oy + S(490), cx + cw, oy + S(512));
        SetRect(&g_app.rc_ctrl[HIT_LOWBATT_MINUS],      cx + cw - S(104), oy + S(518), cx + cw - S(82), oy + S(540));
        SetRect(&g_app.rc_ctrl[HIT_LOWBATT_PLUS],       cx + cw - S(22), oy + S(518), cx + cw, oy + S(540));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_FULL_BLINK],  cx + cw - S(42), oy + S(546), cx + cw, oy + S(568));

        /* Card 4: Keyboard Shortcuts */
        SetRect(&g_app.rc_ctrl[HIT_HK_RESET],      cx + cw - S(106), oy + S(590), cx + cw - S(50), oy + S(612));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_HOTKEY], cx + cw - S(42), oy + S(590), cx + cw, oy + S(612));
        {
            int bx = cx + S(82), bw = cx + cw - bx, bw2 = (bw - S(6)) / 2;
            SetRect(&g_app.rc_ctrl[HIT_HK_0], bx, oy + S(618), bx + bw2, oy + S(638));
            SetRect(&g_app.rc_ctrl[HIT_HK_1], bx + bw2 + S(6), oy + S(618), cx + cw, oy + S(638));
            SetRect(&g_app.rc_ctrl[HIT_HK_2], bx, oy + S(642), bx + bw2, oy + S(662));
            SetRect(&g_app.rc_ctrl[HIT_HK_3], bx + bw2 + S(6), oy + S(642), cx + cw, oy + S(662));
            SetRect(&g_app.rc_ctrl[HIT_HK_4], bx, oy + S(666), bx + bw2, oy + S(686));
            SetRect(&g_app.rc_ctrl[HIT_HK_5], bx + bw2 + S(6), oy + S(666), cx + cw, oy + S(686));
            SetRect(&g_app.rc_ctrl[HIT_HK_6], bx, oy + S(690), cx + cw, oy + S(710));
            SetRect(&g_app.rc_ctrl[HIT_HK_7], bx, oy + S(714), bx + bw2, oy + S(734));
            SetRect(&g_app.rc_ctrl[HIT_HK_8], bx + bw2 + S(6), oy + S(714), cx + cw, oy + S(734));
            SetRect(&g_app.rc_ctrl[HIT_HK_9], bx, oy + S(738), cx + cw, oy + S(758));
            SetRect(&g_app.rc_ctrl[HIT_HK_10], bx, oy + S(762), cx + cw, oy + S(782));
        }

        /* Card 5: Updates */
        SetRect(&g_app.rc_ctrl[HIT_CHECK_UPDATE],   cx + cw - S(124), oy + S(811), cx + cw - S(50), oy + S(833));
        SetRect(&g_app.rc_ctrl[HIT_TOGGLE_AUTOUPD], cx + cw - S(42), oy + S(811), cx + cw, oy + S(833));

        for (i = HIT_THEME_SYS; i <= HIT_CHECK_UPDATE; i++) {
            if (g_app.rc_ctrl[i].bottom <= vp_top || g_app.rc_ctrl[i].top >= vp_bot)
                SetRectEmpty(&g_app.rc_ctrl[i]);
        }
    }
}

/* ---------- Painting (GDI+ Flat API) ---------- */

static void paint_rgb_tab(GpGraphics *gr, HDC hdc, int pad, int inner_w, COLORREF accent, const HubPalette *th) {
    int cpad = S(14), cx = pad + cpad, cw = inner_w - cpad * 2, ex = g_app.picker_open ? S(PICKER_EXTRA_H) : 0;
    int card_r = S(12), btn_r = S(8), i;
    int uses_base = (g_app.cfg.mode == HUB_MODE_STATIC || g_app.cfg.mode == HUB_MODE_BREATHE ||
                     (g_app.cfg.mode == HUB_MODE_MUSIC && g_app.cfg.music_color_mode == HUB_MUSIC_COL_STATIC));
    static const int kModeIds[6]  = { HIT_MODE_STATIC, HIT_MODE_BREATHE, HIT_MODE_RAINBOW, HIT_MODE_MUSIC, HIT_MODE_AMBIENT, HIT_MODE_OFF };
    static const int kModeVals[6] = { HUB_MODE_STATIC, HUB_MODE_BREATHE, HUB_MODE_RAINBOW, HUB_MODE_MUSIC, HUB_MODE_AMBIENT, HUB_MODE_OFF };
    static const int kModeStr[6]  = { STR_MODE_STATIC, STR_MODE_BREATHE, STR_MODE_RAINBOW, STR_MODE_MUSIC, STR_MODE_AMBIENT, STR_MODE_OFF };
    const WCHAR *hint = (g_app.cfg.mode == HUB_MODE_STATIC) ? tr(STR_HINT_STATIC)
                      : (g_app.cfg.mode == HUB_MODE_BREATHE) ? tr(STR_HINT_BREATHE)
                      : (g_app.cfg.mode == HUB_MODE_RAINBOW) ? tr(STR_HINT_RAINBOW)
                      : (g_app.cfg.mode == HUB_MODE_MUSIC) ? tr(STR_HINT_MUSIC)
                      : (g_app.cfg.mode == HUB_MODE_AMBIENT) ? tr(STR_HINT_AMBIENT) : tr(STR_HINT_OFF);
    RECT card, rc, bar;
    WCHAR buf[64];

    /* Card 1: Live Preview + Audio Meter + Status */
    SetRect(&card, pad, S(58), pad + inner_w, S(102));
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    {
        unsigned char cr, cg, cb;
        int is_off = (g_app.cfg.mode == HUB_MODE_OFF || g_app.idle_state == HUB_IDLE_STATE_OFF || g_app.low_batt_off);
        ec_get_current_rgb(&cr, &cg, &cb);
        SetRect(&bar, cx, S(74), cx + cw - S(102), S(86));
        gp_round_rect(gr, &bar, (REAL)S(6), th->track, th->track, 0.0f);
        if (!is_off) {
            if (g_app.cfg.mode == HUB_MODE_MUSIC) {
                int fw = (int)lroundf((float)(bar.right - bar.left) * hub_clamp_f(g_app.audio_level, 0.08f, 1.0f));
                RECT mfi = { bar.left, bar.top, bar.left + fw, bar.bottom };
                gp_round_rect(gr, &mfi, (REAL)S(6), accent, accent, 0.0f);
            } else {
                COLORREF live_c = (cr + cg + cb < 90) ? readable_accent(accent) : readable_accent(RGB(cr, cg, cb));
                gp_round_rect(gr, &bar, (REAL)S(6), live_c, live_c, 0.0f);
            }
        }
        gp_circle(gr, (REAL)(cx + cw - S(86)), (REAL)S(80), (REAL)S(4), is_off ? th->subtle : readable_accent(accent), is_off ? th->subtle : readable_accent(accent), 0.0f);
        SetRect(&rc, cx + cw - S(78), S(58), cx + cw, S(102));
        gp_text(gr, hdc, g_app.status_text ? g_app.status_text : tr(STR_ST_OFF), &rc, g_app.f_small, th->muted, DT_RIGHT, DT_VCENTER, FALSE);
    }

    /* Card 2: Mode 3x2 grid */
    SetRect(&card, pad, S(114), pad + inner_w, S(236));
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    SetRect(&rc, cx, S(121), cx + cw, S(138));
    gp_text(gr, hdc, tr(STR_MODE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    for (i = 0; i < 6; i++) {
        gp_pill_btn(gr, hdc, &g_app.rc_ctrl[kModeIds[i]], tr(kModeStr[i]),
                    g_app.cfg.mode == kModeVals[i], g_app.hover_id == kModeIds[i],
                    accent, (REAL)btn_r, g_app.f_small, th);
    }
    SetRect(&rc, cx, S(215), cx + cw, S(232));
    gp_text(gr, hdc, hint, &rc, g_app.f_micro, th->muted, DT_LEFT, DT_VCENTER, FALSE);

    /* Card 3: Color */
    SetRect(&card, pad, S(248), pad + inner_w, S(320) + ex);
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    SetRect(&rc, cx, S(254), cx + S(120), S(272));
    gp_text(gr, hdc, tr(STR_COLOR), &rc, g_app.f_label, uses_base ? th->text : th->muted, DT_LEFT, DT_VCENTER, FALSE);
    SetRect(&rc, cx + S(120), S(254), cx + cw - S(60), S(272));
    if (uses_base) {
        swprintf(buf, 64, L"#%02X%02X%02X", g_app.cfg.base_r, g_app.cfg.base_g, g_app.cfg.base_b);
        gp_text(gr, hdc, buf, &rc, g_app.f_small, th->muted, DT_RIGHT, DT_VCENTER, FALSE);
    } else {
        gp_text(gr, hdc, tr(STR_AUTO), &rc, g_app.f_small, th->muted, DT_RIGHT, DT_VCENTER, FALSE);
    }
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_CUSTOM], tr(STR_EDIT), g_app.picker_open, g_app.hover_id == HIT_CUSTOM, accent, (REAL)S(6), g_app.f_micro, th);

    for (i = 0; i < HUB_SLOT_COUNT; i++) {
        int id = HIT_SWATCH_0 + i, sel = (uses_base && i == g_app.cfg.active_slot), hov = (g_app.hover_id == id);
        RECT sr = g_app.rc_ctrl[id];
        if (sel) {
            gp_round_rect(gr, &sr, (REAL)btn_r, th->card, readable_accent(accent), 2.0f);
            InflateRect(&sr, -S(3), -S(3));
            gp_round_rect(gr, &sr, (REAL)S(5), g_app.cfg.slots[i], g_app.cfg.slots[i], 0.0f);
        } else {
            gp_round_rect(gr, &sr, (REAL)btn_r, g_app.cfg.slots[i], hov ? th->text : th->border, 1.0f);
        }
    }
    if (g_app.picker_open) {
        SetRect(&rc, cx, S(315), cx + S(140), S(332));
        swprintf(buf, 64, L"%ls  %d\u00B0", tr(STR_HUE), (int)lroundf(g_app.picker_hue));
        gp_text(gr, hdc, buf, &rc, g_app.f_micro, th->muted, DT_LEFT, DT_VCENTER, FALSE);
        gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_RESET_SLOTS], tr(STR_RESET), 0, g_app.hover_id == HIT_RESET_SLOTS, accent, (REAL)S(6), g_app.f_micro, th);
        gp_spectrum_bar(gr, &g_app.rc_ctrl[HIT_PICKER_HUE], 0, th);
        SetRect(&rc, cx, S(354), cx + cw, S(368));
        gp_text(gr, hdc, tr(STR_SATURATION), &rc, g_app.f_micro, th->muted, DT_LEFT, DT_VCENTER, FALSE);
        swprintf(buf, 64, L"%d%%", (int)lroundf(g_app.picker_sat * 100.0f));
        gp_text(gr, hdc, buf, &rc, g_app.f_micro, th->muted, DT_RIGHT, DT_VCENTER, FALSE);
        gp_spectrum_bar(gr, &g_app.rc_ctrl[HIT_PICKER_SAT], 1, th);
    }

    /* Card 4: Contextual controls */
    {
        int ch = has_two_sliders() ? S(114) : S(70);
        SetRect(&card, pad, S(332) + ex, pad + inner_w, S(332) + ex + ch);
        gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    }
    if (g_app.cfg.mode == HUB_MODE_OFF) {
        gp_text(gr, hdc, tr(STR_OFF_RESUME), &card, g_app.f_small, th->muted, DT_CENTER, DT_VCENTER, FALSE);
    } else if (g_app.cfg.mode == HUB_MODE_MUSIC) {
        SetRect(&rc, cx, S(346) + ex, cx + cw - S(156), S(370) + ex);
        gp_text(gr, hdc, tr(STR_COLOR_MODE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
        gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_MUSIC_COL_STATIC], tr(STR_STATIC_COL),
                    g_app.cfg.music_color_mode == HUB_MUSIC_COL_STATIC, g_app.hover_id == HIT_MUSIC_COL_STATIC, accent, (REAL)S(6), g_app.f_micro, th);
        gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_MUSIC_COL_DYNAMIC], tr(STR_DYNAMIC_COL),
                    g_app.cfg.music_color_mode == HUB_MUSIC_COL_DYNAMIC, g_app.hover_id == HIT_MUSIC_COL_DYNAMIC, accent, (REAL)S(6), g_app.f_micro, th);
        SetRect(&rc, cx, S(388) + ex, cx + cw, S(406) + ex);
        gp_text(gr, hdc, tr(STR_SLIDER_MUSIC), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
        swprintf(buf, 64, L"%d%%", g_app.cfg.music_sens);
        gp_text(gr, hdc, buf, &rc, g_app.f_small, th->muted, DT_RIGHT, DT_VCENTER, FALSE);
        gp_slider(gr, &g_app.rc_ctrl[HIT_SLIDER_1], g_app.cfg.music_sens, 10, 100, readable_accent(accent),
                  g_app.hover_id == HIT_SLIDER_1, g_app.drag_id == HIT_SLIDER_1, 1, th);
    } else {
        const WCHAR *l1 = (g_app.cfg.mode == HUB_MODE_STATIC) ? tr(STR_SLIDER_BRIGHT)
                        : (g_app.cfg.mode == HUB_MODE_BREATHE) ? tr(STR_SLIDER_BREATHE)
                        : (g_app.cfg.mode == HUB_MODE_RAINBOW) ? tr(STR_SLIDER_SPEED) : tr(STR_SLIDER_SMOOTH);
        int v1 = (g_app.cfg.mode == HUB_MODE_STATIC) ? g_app.cfg.static_bright
               : (g_app.cfg.mode == HUB_MODE_BREATHE) ? g_app.cfg.breathe_ds
               : (g_app.cfg.mode == HUB_MODE_RAINBOW) ? g_app.cfg.rainbow_s : g_app.cfg.ambient_smooth;
        int mn1 = (g_app.cfg.mode == HUB_MODE_STATIC) ? 10 : (g_app.cfg.mode == HUB_MODE_BREATHE) ? 40 : (g_app.cfg.mode == HUB_MODE_RAINBOW) ? 15 : 10;
        int mx1 = (g_app.cfg.mode == HUB_MODE_BREATHE) ? 150 : (g_app.cfg.mode == HUB_MODE_RAINBOW) ? 60 : 100;
        if (g_app.cfg.mode == HUB_MODE_BREATHE) swprintf(buf, 64, L"%d.%d s", v1 / 10, v1 % 10);
        else if (g_app.cfg.mode == HUB_MODE_RAINBOW) swprintf(buf, 64, L"%d s", v1);
        else swprintf(buf, 64, L"%d%%", v1);

        SetRect(&rc, cx, S(343) + ex, cx + cw, S(361) + ex);
        gp_text(gr, hdc, l1, &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
        gp_text(gr, hdc, buf, &rc, g_app.f_small, th->muted, DT_RIGHT, DT_VCENTER, FALSE);
        gp_slider(gr, &g_app.rc_ctrl[HIT_SLIDER_1], v1, mn1, mx1, readable_accent(accent),
                  g_app.hover_id == HIT_SLIDER_1, g_app.drag_id == HIT_SLIDER_1, 1, th);

        if (g_app.cfg.mode == HUB_MODE_RAINBOW || g_app.cfg.mode == HUB_MODE_AMBIENT) {
            int bp = (g_app.cfg.mode == HUB_MODE_RAINBOW) ? g_app.cfg.rainbow_bright : g_app.cfg.ambient_bright;
            SetRect(&rc, cx, S(388) + ex, cx + cw, S(406) + ex);
            gp_text(gr, hdc, tr(STR_SLIDER_BRIGHT), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
            swprintf(buf, 64, L"%d%%", bp);
            gp_text(gr, hdc, buf, &rc, g_app.f_small, th->muted, DT_RIGHT, DT_VCENTER, FALSE);
            gp_slider(gr, &g_app.rc_ctrl[HIT_SLIDER_2], bp, 10, 100, readable_accent(accent),
                      g_app.hover_id == HIT_SLIDER_2, g_app.drag_id == HIT_SLIDER_2, 1, th);
        }
    }
}

static void paint_display_tab(GpGraphics *gr, HDC hdc, int pad, int inner_w, COLORREF accent, const HubPalette *th) {
    int cpad = S(14), cx = pad + cpad, cw = inner_w - cpad * 2;
    int oy = S(HEADER_H) - g_app.disp_scroll_y;
    int vp_top = S(HEADER_H), vp_bot = S(WIN_H_DISPLAY - FOOTER_H);
    int card_r = S(12), rows, list_h, card2_bot, saved_dc;
    COLORREF ra = readable_accent(accent);
    RECT card, rc;
    WCHAR buf[128];
    HubMonitorInfo tm;
    BOOL has_tm = display_get_target_monitor(&tm);

    GdipSetClipRectI(gr, 0, vp_top, S(WIN_W), vp_bot - vp_top, CombineModeReplace);
    saved_dc = SaveDC(hdc);
    IntersectClipRect(hdc, 0, vp_top, S(WIN_W), vp_bot);

    /* Card 1: Extra Dimmer */
    SetRect(&card, pad, oy + S(8), pad + inner_w, oy + S(116));
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    SetRect(&rc, cx, oy + S(18), cx + cw - S(50), oy + S(42));
    gp_text(gr, hdc, tr(STR_DIMMER_TITLE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_DIMMER_TOG], g_app.cfg.dimmer_enabled, accent, g_app.hover_id == HIT_DIMMER_TOG, th);

    SetRect(&rc, cx, oy + S(46), cx + cw, oy + S(64));
    gp_text(gr, hdc, tr(STR_DIMMER_LEVEL), &rc, g_app.f_small, th->muted, DT_LEFT, DT_VCENTER, FALSE);
    swprintf(buf, 128, L"%d%%", g_app.cfg.dimmer_pct);
    gp_text(gr, hdc, buf, &rc, g_app.f_small, th->muted, DT_RIGHT, DT_VCENTER, FALSE);
    gp_slider(gr, &g_app.rc_ctrl[HIT_SLIDER_DIMMER], g_app.cfg.dimmer_pct, 0, 100, ra,
              g_app.hover_id == HIT_SLIDER_DIMMER, g_app.drag_id == HIT_SLIDER_DIMMER, g_app.cfg.dimmer_enabled, th);
    SetRect(&rc, cx, oy + S(92), cx + cw, oy + S(110));
    {
        WCHAR k0[48], k1[48], k2[48], hbuf[192];
        format_hotkey(&g_app.cfg.hk[HUB_HK_DIM_DOWN], k0, 48);
        format_hotkey(&g_app.cfg.hk[HUB_HK_DIM_UP],   k1, 48);
        format_hotkey(&g_app.cfg.hk[HUB_HK_DIM_TOG],  k2, 48);
        swprintf(hbuf, 192, tr(STR_DIMMER_HINT), k0, k1, k2);
        gp_text(gr, hdc, hbuf, &rc, g_app.f_micro, th->subtle, DT_LEFT, DT_VCENTER, FALSE);
    }

    /* Card 2: Smart Refresh Rate + Whitelist */
    rows = g_app.cfg.whitelist_count > 0 ? g_app.cfg.whitelist_count : 1;
    list_h = rows * S(32) + S(16);
    card2_bot = oy + S(284) + list_h + S(26);
    SetRect(&card, pad, oy + S(128), pad + inner_w, card2_bot);
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);

    SetRect(&rc, cx, oy + S(136), cx + cw - S(90), oy + S(154));
    gp_text(gr, hdc, tr(STR_RR_TITLE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    if (has_tm) {
        swprintf(buf, 128, L"%lu Hz%ls", (unsigned long)tm.cur_hz,
                 display_is_manual_override() ? L" · M" : L"");
        SetRect(&rc, cx + cw - S(92), oy + S(136), cx + cw, oy + S(154));
        gp_text(gr, hdc, buf, &rc, g_app.f_label, ra, DT_RIGHT, DT_VCENTER, FALSE);
    }

    SetRect(&rc, cx, oy + S(156), cx + S(118), oy + S(182));
    gp_text(gr, hdc, tr(STR_TARGET_MON), &rc, g_app.f_small, th->muted, DT_LEFT, DT_VCENTER, FALSE);
    if (has_tm) swprintf(buf, 128, L"%ls (%lu Hz)", tm.friendly, (unsigned long)tm.cur_hz);
    else wcscpy(buf, L"Default");
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_MON_SELECT], buf, 0, g_app.hover_id == HIT_MON_SELECT, accent, (REAL)S(6), g_app.f_micro, th);

    SetRect(&rc, cx, oy + S(192), cx + cw - S(50), oy + S(214));
    gp_text(gr, hdc, tr(STR_DEFAULT_60), &rc, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_DEF60], g_app.cfg.default_60hz, accent, g_app.hover_id == HIT_TOGGLE_DEF60, th);

    SetRect(&rc, cx, oy + S(224), cx + cw - S(50), oy + S(246));
    gp_text(gr, hdc, tr(STR_AC_ONLY_144), &rc, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_AC144], g_app.cfg.auto_144_ac_only, accent, g_app.hover_id == HIT_TOGGLE_AC144, th);

    SetRect(&rc, cx, oy + S(254), cx + cw - S(112), oy + S(278));
    swprintf(buf, 128, L"144 Hz Apps (%d)", g_app.cfg.whitelist_count);
    gp_text(gr, hdc, buf, &rc, g_app.f_micro, th->muted, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_ADD_APP], tr(STR_ADD_APP), 1, g_app.hover_id == HIT_ADD_APP, accent, (REAL)S(6), g_app.f_micro, th);

    {
        RECT box = { cx, oy + S(284), cx + cw, oy + S(284) + list_h };
        gp_round_rect(gr, &box, (REAL)S(8), th->canvas, th->border, 1.0f);
        if (g_app.cfg.whitelist_count == 0) {
            gp_text(gr, hdc, tr(STR_WHITELIST_EMPTY), &box, g_app.f_micro, th->subtle, DT_CENTER, DT_VCENTER, FALSE);
        } else {
            for (int i = 0; i < g_app.cfg.whitelist_count; i++) {
                int ry = box.top + S(8) + i * S(32);
                RECT rr = { cx + S(10), ry, cx + cw - S(34), ry + S(28) };
                RECT xr = g_app.rc_ctrl[HIT_WL_DEL_BASE + i];
                if (ry + S(28) > vp_top && ry < vp_bot) {
                    if (i < g_app.wl_icon_count && g_app.wl_icons[i]) {
                        GdipFlush(gr, FlushIntentionSync);
                        DrawIconEx(hdc, rr.left, ry + S(6), g_app.wl_icons[i], S(16), S(16), 0, NULL, DI_NORMAL);
                    }
                    rr.left += S(24);
                    gp_text(gr, hdc, g_app.cfg.whitelist[i].display_name, &rr, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
                    if (xr.right > xr.left)
                        gp_pill_btn(gr, hdc, &xr, L"\u00D7", 0, g_app.hover_id == (HIT_WL_DEL_BASE + i), RGB(220, 90, 90), (REAL)S(6), g_app.f_small, th);
                }
            }
        }
    }

    SetRect(&rc, cx, card2_bot - S(22), cx + cw, card2_bot - S(4));
    {
        WCHAR khz[48];
        format_hotkey(&g_app.cfg.hk[HUB_HK_HZ_TOG], khz, 48);
        swprintf(buf, 128, tr(STR_RR_HINT), khz);
        gp_text(gr, hdc, buf, &rc, g_app.f_micro, th->subtle, DT_LEFT, DT_VCENTER, FALSE);
    }
    RestoreDC(hdc, saved_dc);
    GdipResetClip(gr);
}

static void format_idle_sec(int sec, WCHAR *out, size_t cap) {
    if (sec < 60) swprintf(out, cap, tr(STR_SECONDS), sec);
    else swprintf(out, cap, tr(STR_MINUTES), sec / 60);
}

static int idle_stop_index(int sec) {
    int i, best = 0;
    for (i = 0; i < IDLE_STOP_COUNT; i++) if (kIdleStops[i] <= sec) best = i;
    return best;
}

static void paint_settings_tab(GpGraphics *gr, HDC hdc, int pad, int inner_w, COLORREF accent, const HubPalette *th) {
    int cpad = S(14), cx = pad + cpad, cw = inner_w - cpad * 2;
    int oy = S(HEADER_H) - g_app.scroll_y;
    int vp_top = S(HEADER_H), vp_bot = S(WIN_H_SETTINGS - FOOTER_H);
    int card_r = S(12), btn_r = S(7), idle_on = (g_app.cfg.idle_mode != HUB_IDLE_DISABLED), saved_dc;
    RECT card, rc;
    WCHAR buf[96];

    GdipSetClipRectI(gr, 0, vp_top, S(WIN_W), vp_bot - vp_top, CombineModeReplace);
    saved_dc = SaveDC(hdc);
    IntersectClipRect(hdc, 0, vp_top, S(WIN_W), vp_bot);

    /* Card 1: Appearance */
    SetRect(&card, pad, oy + S(8), pad + inner_w, oy + S(108));
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    SetRect(&rc, cx, oy + S(14), cx + cw, oy + S(32));
    gp_text(gr, hdc, tr(STR_APPEARANCE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    SetRect(&rc, cx, oy + S(38), cx + S(100), oy + S(64));
    gp_text(gr, hdc, tr(STR_THEME), &rc, g_app.f_small, th->muted, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_THEME_SYS],   tr(STR_THEME_SYS),   g_app.cfg.theme_mode == 0, g_app.hover_id == HIT_THEME_SYS,   accent, (REAL)btn_r, g_app.f_micro, th);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_THEME_DARK],  tr(STR_THEME_DARK),  g_app.cfg.theme_mode == 1, g_app.hover_id == HIT_THEME_DARK,  accent, (REAL)btn_r, g_app.f_micro, th);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_THEME_LIGHT], tr(STR_THEME_LIGHT), g_app.cfg.theme_mode == 2, g_app.hover_id == HIT_THEME_LIGHT, accent, (REAL)btn_r, g_app.f_micro, th);
    SetRect(&rc, cx, oy + S(72), cx + S(100), oy + S(98));
    gp_text(gr, hdc, tr(STR_LANGUAGE), &rc, g_app.f_small, th->muted, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_LANG_EN], L"English",   g_app.cfg.lang == 0, g_app.hover_id == HIT_LANG_EN, accent, (REAL)btn_r, g_app.f_micro, th);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_LANG_ID], L"Indonesia", g_app.cfg.lang == 1, g_app.hover_id == HIT_LANG_ID, accent, (REAL)btn_r, g_app.f_micro, th);

    /* Card 2: Behavior + Idle + Thermal */
    SetRect(&card, pad, oy + S(120), pad + inner_w, oy + S(452));
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    SetRect(&rc, cx, oy + S(126), cx + cw, oy + S(144));
    gp_text(gr, hdc, tr(STR_BEHAVIOR), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);

    SetRect(&rc, cx, oy + S(148), cx + cw - S(50), oy + S(170));
    gp_text(gr, hdc, tr(STR_STARTUP), &rc, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_STARTUP], g_app.startup_enabled, accent, g_app.hover_id == HIT_TOGGLE_STARTUP, th);
    SetRect(&rc, cx, oy + S(178), cx + cw - S(50), oy + S(200));
    gp_text(gr, hdc, tr(STR_RESTORE_SLEEP), &rc, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_RESTORE], g_app.cfg.restore_after_sleep, accent, g_app.hover_id == HIT_TOGGLE_RESTORE, th);
    SetRect(&rc, cx, oy + S(208), cx + cw - S(50), oy + S(230));
    gp_text(gr, hdc, tr(STR_CLOSE_TRAY), &rc, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_CLOSETRAY], g_app.cfg.close_to_tray, accent, g_app.hover_id == HIT_TOGGLE_CLOSETRAY, th);
    SetRect(&rc, cx, oy + S(238), cx + cw - S(50), oy + S(260));
    gp_text(gr, hdc, tr(STR_OSD), &rc, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_OSD], g_app.cfg.show_osd, accent, g_app.hover_id == HIT_TOGGLE_OSD, th);

    SetRect(&rc, cx, oy + S(268), cx + cw, oy + S(286));
    gp_text(gr, hdc, tr(STR_IDLE_TITLE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_IDLE_DIS], tr(STR_IDLE_DIS), g_app.cfg.idle_mode == 0, g_app.hover_id == HIT_IDLE_DIS, accent, (REAL)btn_r, g_app.f_micro, th);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_IDLE_DIM], tr(STR_IDLE_DIM), g_app.cfg.idle_mode == 1, g_app.hover_id == HIT_IDLE_DIM, accent, (REAL)btn_r, g_app.f_micro, th);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_IDLE_OFF], tr(STR_IDLE_OFF), g_app.cfg.idle_mode == 2, g_app.hover_id == HIT_IDLE_OFF, accent, (REAL)btn_r, g_app.f_micro, th);

    SetRect(&rc, cx, oy + S(322), cx + cw - S(112), oy + S(344));
    gp_text(gr, hdc, tr(STR_WAIT_TIME), &rc, g_app.f_small, idle_on ? th->muted : th->subtle, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_IDLE_MINUS], L"-", 0, g_app.hover_id == HIT_IDLE_MINUS, accent, (REAL)S(6), g_app.f_small, th);
    format_idle_sec(g_app.cfg.idle_sec, buf, 96);
    SetRect(&rc, cx + cw - S(80), oy + S(322), cx + cw - S(24), oy + S(344));
    gp_text(gr, hdc, buf, &rc, g_app.f_small, idle_on ? th->text : th->subtle, DT_CENTER, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_IDLE_PLUS], L"+", 0, g_app.hover_id == HIT_IDLE_PLUS, accent, (REAL)S(6), g_app.f_small, th);
    gp_slider(gr, &g_app.rc_ctrl[HIT_SLIDER_IDLE], idle_stop_index(g_app.cfg.idle_sec), 0, IDLE_STOP_COUNT - 1, readable_accent(accent),
              g_app.hover_id == HIT_SLIDER_IDLE, g_app.drag_id == HIT_SLIDER_IDLE, idle_on, th);

    SetRect(&rc, cx, oy + S(378), cx + cw, oy + S(396));
    gp_text(gr, hdc, tr(STR_THERMAL_TITLE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_THERMAL_ECO],  tr(STR_THERMAL_ECO),  g_app.cfg.thermal_mode == 0, g_app.hover_id == HIT_THERMAL_ECO,  accent, (REAL)btn_r, g_app.f_micro, th);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_THERMAL_BAL],  tr(STR_THERMAL_BAL),  g_app.cfg.thermal_mode == 1, g_app.hover_id == HIT_THERMAL_BAL,  accent, (REAL)btn_r, g_app.f_micro, th);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_THERMAL_FULL], tr(STR_THERMAL_FULL), g_app.cfg.thermal_mode == 2, g_app.hover_id == HIT_THERMAL_FULL, accent, (REAL)btn_r, g_app.f_micro, th);
    SetRect(&rc, cx, oy + S(430), cx + cw, oy + S(448));
    gp_text(gr, hdc, g_app.cfg.thermal_mode == 0 ? tr(STR_THERMAL_DESC_ECO)
              : g_app.cfg.thermal_mode == 2 ? tr(STR_THERMAL_DESC_FULL) : tr(STR_THERMAL_DESC_BAL),
            &rc, g_app.f_micro, th->muted, DT_LEFT, DT_VCENTER, FALSE);

    /* Card 3: Smart Battery Alerts */
    SetRect(&card, pad, oy + S(464), pad + inner_w, oy + S(576));
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    SetRect(&rc, cx, oy + S(469), cx + cw, oy + S(487));
    gp_text(gr, hdc, tr(STR_BATT_TITLE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    SetRect(&rc, cx, oy + S(490), cx + cw - S(50), oy + S(512));
    gp_text(gr, hdc, tr(STR_LOW_BATT_OFF), &rc, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_LOWBATT], g_app.cfg.low_batt_auto_off, accent, g_app.hover_id == HIT_TOGGLE_LOWBATT, th);

    SetRect(&rc, cx, oy + S(518), cx + cw - S(112), oy + S(540));
    gp_text(gr, hdc, tr(STR_LOW_BATT_THRESH), &rc, g_app.f_micro, th->muted, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_LOWBATT_MINUS], L"-", 0, g_app.hover_id == HIT_LOWBATT_MINUS, accent, (REAL)S(6), g_app.f_small, th);
    swprintf(buf, 96, L"%d%%", display_power_get_battery_threshold());
    SetRect(&rc, cx + cw - S(80), oy + S(518), cx + cw - S(24), oy + S(540));
    gp_text(gr, hdc, buf, &rc, g_app.f_small, th->text, DT_CENTER, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_LOWBATT_PLUS], L"+", 0, g_app.hover_id == HIT_LOWBATT_PLUS, accent, (REAL)S(6), g_app.f_small, th);

    SetRect(&rc, cx, oy + S(546), cx + cw - S(50), oy + S(568));
    gp_text(gr, hdc, tr(STR_FULL_BLINK), &rc, g_app.f_small, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_FULL_BLINK], g_app.cfg.full_green_blink, accent, g_app.hover_id == HIT_TOGGLE_FULL_BLINK, th);

    /* Card 4: Keyboard Shortcuts (all 11 RGB + Display shortcuts) */
    SetRect(&card, pad, oy + S(586), pad + inner_w, oy + S(790));
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    SetRect(&rc, cx, oy + S(590), cx + cw - S(112), oy + S(612));
    gp_text(gr, hdc, tr(STR_HOTKEYS_TITLE), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_HK_RESET], tr(STR_RESET), 0, g_app.hover_id == HIT_HK_RESET, accent, (REAL)S(6), g_app.f_micro, th);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_HOTKEY], g_app.cfg.hotkey_enabled, accent, g_app.hover_id == HIT_TOGGLE_HOTKEY, th);
    {
        const WCHAR *rl[7] = {
            tr(STR_HK_BRIGHT), tr(STR_HK_COLOR), tr(STR_HK_MODE), tr(STR_HK_OFF),
            tr(STR_HK_DIMMER), tr(STR_HK_DIM_TOG), tr(STR_HK_HZ)
        };
        const int ry[7] = { 618, 642, 666, 690, 714, 738, 762 };
        int ri;
        for (ri = 0; ri < 7; ri++) {
            SetRect(&rc, cx, oy + S(ry[ri]), cx + S(80), oy + S(ry[ri] + 20));
            gp_text(gr, hdc, rl[ri], &rc, g_app.f_micro, g_app.cfg.hotkey_enabled ? th->muted : th->subtle, DT_LEFT, DT_VCENTER, FALSE);
        }
        for (int i = 0; i < HUB_HK_COUNT; i++) {
            int hid = HIT_HK_0 + i, rec = (g_app.recording_hk == i), hov = (g_app.hover_id == hid);
            int conf = (g_app.cfg.hotkey_enabled && g_app.recording_hk < 0 && !g_app.hk_ok[i]);
            COLORREF f = rec ? blend_col(th->card, readable_accent(accent), 0.16f) : (hov ? th->hover : th->ctrl);
            COLORREF b = rec ? readable_accent(accent) : (conf ? RGB(220, 148, 86) : th->border);
            WCHAR kt[64];
            if (rec) wcsncpy(kt, tr(STR_HK_PRESS), 63); else format_hotkey(&g_app.cfg.hk[i], kt, 64);
            gp_round_rect(gr, &g_app.rc_ctrl[hid], (REAL)S(6), f, b, 1.0f);
            gp_text(gr, hdc, kt, &g_app.rc_ctrl[hid], g_app.f_micro,
                    rec ? th->text : (conf ? RGB(220, 148, 86) : (g_app.cfg.hotkey_enabled ? th->text : th->subtle)),
                    DT_CENTER, DT_VCENTER, FALSE);
        }
    }

    /* Card 5: Updates */
    SetRect(&card, pad, oy + S(802), pad + inner_w, oy + S(842));
    gp_round_rect(gr, &card, (REAL)card_r, th->card, th->border, 1.0f);
    SetRect(&rc, cx, oy + S(811), cx + cw - S(130), oy + S(833));
    gp_text(gr, hdc, g_app.upd.status_msg[0] ? g_app.upd.status_msg : tr(STR_UPDATES), &rc, g_app.f_micro, th->muted, DT_LEFT, DT_VCENTER, FALSE);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_CHECK_UPDATE], tr(STR_CHECK_NOW), 0, g_app.hover_id == HIT_CHECK_UPDATE, accent, (REAL)S(6), g_app.f_micro, th);
    gp_toggle(gr, &g_app.rc_ctrl[HIT_TOGGLE_AUTOUPD], g_app.cfg.auto_update, accent, g_app.hover_id == HIT_TOGGLE_AUTOUPD, th);

    RestoreDC(hdc, saved_dc);
    GdipResetClip(gr);

    /* Subtle scroll thumb */
    {
        int ms = settings_max_scroll();
        if (ms > 0) {
            int vp_h = vp_bot - vp_top;
            int th_h = MulDiv(vp_h, vp_h, S(SETTINGS_CONTENT_H));
            int ty = vp_top + MulDiv(g_app.scroll_y, vp_h - th_h, ms);
            COLORREF sb_col = blend_col(th->border, th->muted, 0.5f);
            RECT sb = { S(WIN_W - 7), ty + S(4), S(WIN_W - 3), ty + th_h - S(4) };
            gp_round_rect(gr, &sb, (REAL)S(2), sb_col, sb_col, 0.0f);
        }
    }
}

static void paint_update_modal(GpGraphics *gr, HDC hdc, COLORREF accent, const HubPalette *th) {
    int pad = S(16), inner_w = S(WIN_W) - pad * 2, cpad = S(16);
    int cx = pad + cpad, cw = inner_w - cpad * 2;
    RECT card = { pad, S(24), pad + inner_w, S(456) }, rc, box, txt, calc;
    const WCHAR *notes = g_app.upd.notes[0] ? g_app.upd.notes : tr(STR_UPD_NOTES_FALLBACK);
    int box_h, max_s, saved_dc;
    HGDIOBJ old_f;
    WCHAR title[64];

    gp_round_rect(gr, &card, (REAL)S(12), th->card, readable_accent(accent), 2.0f);
    swprintf(title, 64, tr(STR_UPD_AVAIL_FMT), g_app.upd.version);
    SetRect(&rc, cx, S(40), cx + cw, S(68));
    gp_text(gr, hdc, title, &rc, g_app.f_title, th->text, DT_LEFT, DT_VCENTER, FALSE);
    SetRect(&rc, cx, S(68), cx + cw, S(86));
    gp_text(gr, hdc, tr(STR_UPD_CUR_FMT), &rc, g_app.f_micro, th->muted, DT_LEFT, DT_VCENTER, FALSE);
    SetRect(&rc, cx, S(98), cx + cw, S(118));
    gp_text(gr, hdc, tr(STR_UPD_WHATS_NEW), &rc, g_app.f_label, th->text, DT_LEFT, DT_VCENTER, FALSE);
    SetRect(&box, cx, S(124), cx + cw, S(396));
    gp_round_rect(gr, &box, (REAL)S(8), th->canvas, th->border, 1.0f);

    /* Measure total wrapped height for smooth scrolling */
    box_h = (box.bottom - S(10)) - (box.top + S(10));
    SetRect(&calc, box.left + S(12), 0, box.right - S(16), 0);
    old_f = SelectObject(hdc, g_app.f_small);
    DrawTextW(hdc, notes, -1, &calc, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_CALCRECT);
    SelectObject(hdc, old_f);
    g_app.upd_content_h = calc.bottom - calc.top;
    max_s = (g_app.upd_content_h > box_h) ? (g_app.upd_content_h - box_h) : 0;
    g_app.upd_scroll_y = hub_clamp_int(g_app.upd_scroll_y, 0, max_s);

    GdipFlush(gr, FlushIntentionSync);
    saved_dc = SaveDC(hdc);
    IntersectClipRect(hdc, box.left + 1, box.top + S(8), box.right - S(10), box.bottom - S(8));
    SetRect(&txt, box.left + S(12), box.top + S(10) - g_app.upd_scroll_y, box.right - S(16), box.bottom - S(10) + g_app.upd_content_h);
    gp_text(gr, hdc, notes, &txt, g_app.f_small, th->muted, DT_LEFT, DT_TOP, TRUE);
    RestoreDC(hdc, saved_dc);

    if (max_s > 0) {
        int vp_h = (box.bottom - S(8)) - (box.top + S(8));
        int th_h = MulDiv(vp_h, vp_h, g_app.upd_content_h);
        int ty;
        COLORREF sb_col = blend_col(th->border, th->muted, 0.55f);
        RECT sb;
        if (th_h < S(24)) th_h = S(24);
        ty = box.top + S(8) + MulDiv(g_app.upd_scroll_y, vp_h - th_h, max_s);
        SetRect(&sb, box.right - S(7), ty, box.right - S(3), ty + th_h);
        gp_round_rect(gr, &sb, (REAL)S(2), sb_col, sb_col, 0.0f);
    }

    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_UPD_LATER], tr(STR_UPD_LATER), 0, g_app.hover_id == HIT_UPD_LATER, accent, (REAL)S(8), g_app.f_text, th);
    gp_pill_btn(gr, hdc, &g_app.rc_ctrl[HIT_UPD_NOW], g_app.upd.status == UPD_DOWNLOAD ? tr(STR_UPD_DOWNLOADING) : tr(STR_UPD_NOW),
                1, g_app.hover_id == HIT_UPD_NOW, accent, (REAL)S(8), g_app.f_text, th);
}

static void paint_window(HDC hdc) {
    RECT client, rc, tab_bg;
    int pad = S(16), inner_w = S(WIN_W) - pad * 2, wh = S(cur_win_h());
    HubPalette th;
    COLORREF accent = hub_get_accent();
    GpGraphics *gr = NULL;
    GpSolidFill *bg_br = NULL;
    GpPen *pen = NULL;

    GetClientRect(g_app.hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!g_app.bb_dc || g_app.bb_w != client.right || g_app.bb_h != client.bottom) {
        destroy_backbuffer();
        g_app.bb_dc = CreateCompatibleDC(hdc);
        g_app.bb_bmp = CreateCompatibleBitmap(hdc, client.right, client.bottom);
        g_app.bb_old = SelectObject(g_app.bb_dc, g_app.bb_bmp);
        g_app.bb_w = client.right;
        g_app.bb_h = client.bottom;
    }

    hub_get_palette(&th);
    if (GdipCreateFromHDC(g_app.bb_dc, &gr) != Ok || !gr) return;
    GdipSetSmoothingMode(gr, SmoothingModeAntiAlias);

    GdipCreateSolidFill(argb_of(th.canvas, 255), &bg_br);
    if (bg_br) {
        GdipFillRectangle(gr, (GpBrush *)bg_br, 0.0f, 0.0f, (REAL)client.right, (REAL)client.bottom);
        GdipDeleteBrush((GpBrush *)bg_br);
    }

    if (g_app.upd.show_modal) {
        paint_update_modal(gr, g_app.bb_dc, accent, &th);
    } else {
        /* Header: a7 icon + Aspire 7 Pro Hub + 3-tab segmented pill */
        if (g_app.gp_logo) {
            GdipDrawImageRectI(gr, (GpImage *)g_app.gp_logo, pad, S(15), S(24), S(24));
        } else if (g_app.header_icon) {
            GdipFlush(gr, FlushIntentionSync);
            DrawIconEx(g_app.bb_dc, pad, S(15), g_app.header_icon, S(24), S(24), 0, NULL, DI_NORMAL);
        }
        SetRect(&rc, pad + S(32), S(12), S(WIN_W) - pad - S(204), S(42));
        gp_text(gr, g_app.bb_dc, HUB_APP_NAME, &rc, g_app.f_title, th.text, DT_LEFT, DT_VCENTER, FALSE);

        SetRect(&tab_bg, S(WIN_W) - pad - S(198), S(12), S(WIN_W) - pad, S(42));
        gp_round_rect(gr, &tab_bg, (REAL)S(15), th.ctrl, th.border, 1.0f);
        {
            int act_hit = (g_app.tab == HUB_TAB_RGB) ? HIT_TAB_RGB : (g_app.tab == HUB_TAB_DISPLAY) ? HIT_TAB_DISPLAY : HIT_TAB_SETTINGS;
            gp_round_rect(gr, &g_app.rc_ctrl[act_hit], (REAL)S(13), th.card, readable_accent(accent), 1.4f);
        }
        gp_text(gr, g_app.bb_dc, tr(STR_TAB_RGB),      &g_app.rc_ctrl[HIT_TAB_RGB],      g_app.f_micro, g_app.tab == HUB_TAB_RGB ? th.text : th.muted, DT_CENTER, DT_VCENTER, FALSE);
        gp_text(gr, g_app.bb_dc, tr(STR_TAB_DISPLAY),  &g_app.rc_ctrl[HIT_TAB_DISPLAY],  g_app.f_micro, g_app.tab == HUB_TAB_DISPLAY ? th.text : th.muted, DT_CENTER, DT_VCENTER, FALSE);
        gp_text(gr, g_app.bb_dc, tr(STR_TAB_SETTINGS), &g_app.rc_ctrl[HIT_TAB_SETTINGS], g_app.f_micro, g_app.tab == HUB_TAB_SETTINGS ? th.text : th.muted, DT_CENTER, DT_VCENTER, FALSE);

        if (g_app.tab == HUB_TAB_RGB) paint_rgb_tab(gr, g_app.bb_dc, pad, inner_w, accent, &th);
        else if (g_app.tab == HUB_TAB_DISPLAY) paint_display_tab(gr, g_app.bb_dc, pad, inner_w, accent, &th);
        else paint_settings_tab(gr, g_app.bb_dc, pad, inner_w, accent, &th);

        /* Footer */
        GdipCreatePen1(argb_of(th.border, 255), 1.0f, UnitPixel, &pen);
        if (pen) {
            GdipDrawLine(gr, pen, 0.0f, (REAL)(wh - S(FOOTER_H)) + 0.5f, (REAL)S(WIN_W), (REAL)(wh - S(FOOTER_H)) + 0.5f);
            GdipDeletePen(pen);
        }
        SetRect(&rc, pad, wh - S(FOOTER_H), S(WIN_W) - pad - S(66), wh);
        if (g_app.tab == HUB_TAB_SETTINGS)
            gp_text(gr, g_app.bb_dc, HUB_APP_NAME L" v" HUB_VERSION L"  ·  " HUB_AUTHOR, &rc, g_app.f_micro, th.muted, DT_LEFT, DT_VCENTER, FALSE);
        else
            gp_text(gr, g_app.bb_dc, tr(STR_FOOTER_TRAY), &rc, g_app.f_micro, th.muted, DT_LEFT, DT_VCENTER, FALSE);

        gp_pill_btn(gr, g_app.bb_dc, &g_app.rc_ctrl[HIT_EXIT], tr(STR_EXIT), 0, g_app.hover_id == HIT_EXIT, RGB(220, 90, 90), (REAL)S(7), g_app.f_micro, &th);
    }

    GdipDeleteGraphics(gr);
    BitBlt(hdc, 0, 0, client.right, client.bottom, g_app.bb_dc, 0, 0, SRCCOPY);
}

/* ---------- OSD Pill (theme-aware GDI+) ---------- */

static LRESULT CALLBACK osd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:
        if (wp == TIMER_OSD_HOLD_ID) {
            KillTimer(hwnd, TIMER_OSD_HOLD_ID);
            SetTimer(hwnd, TIMER_OSD_FADE_ID, OSD_FADE_MS, NULL);
        } else if (wp == TIMER_OSD_FADE_ID) {
            g_app.osd_alpha -= 24;
            if (g_app.osd_alpha <= 0) {
                KillTimer(hwnd, TIMER_OSD_FADE_ID);
                ShowWindow(hwnd, SW_HIDE);
            } else {
                SetLayeredWindowAttributes(hwnd, 0, (BYTE)g_app.osd_alpha, LWA_ALPHA);
            }
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc, trc;
        HubPalette th;
        GpGraphics *gr = NULL;
        GetClientRect(hwnd, &rc);
        hub_get_palette(&th);
        if (GdipCreateFromHDC(hdc, &gr) == Ok && gr) {
            GdipSetSmoothingMode(gr, SmoothingModeAntiAlias);
            gp_round_rect(gr, &rc, (REAL)S(12), th.card, th.border, 1.0f);
            gp_circle(gr, (REAL)S(24), (REAL)(rc.bottom / 2), (REAL)S(7), readable_accent(g_app.osd_accent), readable_accent(g_app.osd_accent), 0.0f);
            SetRect(&trc, S(42), S(10), rc.right - S(16), S(32));
            gp_text(gr, hdc, g_app.osd_title, &trc, g_app.f_osd_title, th.text, DT_LEFT, DT_VCENTER, FALSE);
            SetRect(&trc, S(42), S(32), rc.right - S(16), rc.bottom - S(10));
            gp_text(gr, hdc, g_app.osd_sub, &trc, g_app.f_osd_sub, th.muted, DT_LEFT, DT_VCENTER, FALSE);
            GdipDeleteGraphics(gr);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void osd_ensure_created(void) {
    WNDCLASSEXW wc;
    if (g_app.osd_hwnd) return;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = osd_proc;
    wc.hInstance = g_app.hinst;
    wc.lpszClassName = HUB_OSD_CLASS;
    RegisterClassExW(&wc);
    g_app.osd_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        HUB_OSD_CLASS, L"", WS_POPUP, 0, 0, S(OSD_W), S(OSD_H), NULL, NULL, g_app.hinst, NULL);
}

static void osd_show_custom(const WCHAR *title, const WCHAR *sub, COLORREF accent) {
    RECT wa;
    int ow = S(OSD_W), oh = S(OSD_H);
    if (!g_app.cfg.show_osd || display_power_is_shutting_down()) return;
    osd_ensure_created();
    if (!g_app.osd_hwnd) return;
    wcsncpy(g_app.osd_title, title, 63); g_app.osd_title[63] = L'\0';
    wcsncpy(g_app.osd_sub, sub, 63);     g_app.osd_sub[63] = L'\0';
    g_app.osd_accent = accent;
    g_app.osd_alpha = 242;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    SetWindowPos(g_app.osd_hwnd, HWND_TOPMOST, (wa.left + wa.right - ow) / 2, wa.bottom - oh - S(42), ow, oh,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetLayeredWindowAttributes(g_app.osd_hwnd, 0, (BYTE)g_app.osd_alpha, LWA_ALPHA);
    InvalidateRect(g_app.osd_hwnd, NULL, TRUE);
    KillTimer(g_app.osd_hwnd, TIMER_OSD_FADE_ID);
    SetTimer(g_app.osd_hwnd, TIMER_OSD_HOLD_ID, OSD_HOLD_MS, NULL);
}

static void osd_show_mode(void) {
    WCHAR sub[64];
    int bp = (g_app.cfg.mode == HUB_MODE_STATIC) ? g_app.cfg.static_bright
           : (g_app.cfg.mode == HUB_MODE_RAINBOW) ? g_app.cfg.rainbow_bright
           : (g_app.cfg.mode == HUB_MODE_AMBIENT) ? g_app.cfg.ambient_bright : g_app.cfg.master_bright;
    const WCHAR *mn = (g_app.cfg.mode == HUB_MODE_STATIC) ? tr(STR_MODE_STATIC)
                    : (g_app.cfg.mode == HUB_MODE_BREATHE) ? tr(STR_MODE_BREATHE)
                    : (g_app.cfg.mode == HUB_MODE_RAINBOW) ? tr(STR_MODE_RAINBOW)
                    : (g_app.cfg.mode == HUB_MODE_MUSIC) ? tr(STR_MODE_MUSIC)
                    : (g_app.cfg.mode == HUB_MODE_AMBIENT) ? tr(STR_MODE_AMBIENT) : tr(STR_OSD_OFF);
    if (g_app.cfg.mode == HUB_MODE_OFF) wcscpy(sub, tr(STR_OSD_OFF));
    else swprintf(sub, 64, L"%ls  ·  %d%%", tr(STR_SLIDER_BRIGHT), bp);
    osd_show_custom(mn, sub, hub_get_accent());
}

void hub_show_hz_osd(DWORD hz) {
    WCHAR t[64];
    swprintf(t, 64, L"%lu Hz", (unsigned long)hz);
    osd_show_custom(t, tr(STR_OSD_REFRESH), RGB(131, 184, 26));
}

void hub_show_dimmer_osd(BOOL enabled, int pct) {
    WCHAR sub[64];
    if (enabled) swprintf(sub, 64, L"%d%%", pct);
    else wcscpy(sub, tr(STR_OSD_OFF));
    osd_show_custom(tr(STR_OSD_DIMMER), sub, enabled ? RGB(131, 184, 26) : RGB(156, 163, 175));
}

void hub_show_text_osd(const WCHAR *label, const WCHAR *detail, COLORREF accent) {
    osd_show_custom(label, detail, accent);
}

/* ---------- Tray Icon & Hide/Restore ---------- */

static void update_tray_icon(void) {
    WCHAR tip[128];
    const WCHAR *mn = (g_app.cfg.mode == HUB_MODE_STATIC) ? tr(STR_MODE_STATIC)
                    : (g_app.cfg.mode == HUB_MODE_BREATHE) ? tr(STR_MODE_BREATHE)
                    : (g_app.cfg.mode == HUB_MODE_RAINBOW) ? tr(STR_MODE_RAINBOW)
                    : (g_app.cfg.mode == HUB_MODE_MUSIC) ? tr(STR_MODE_MUSIC)
                    : (g_app.cfg.mode == HUB_MODE_AMBIENT) ? tr(STR_MODE_AMBIENT) : tr(STR_MODE_OFF);
    if (!g_app.tray_added) return;
    swprintf(tip, 128, HUB_APP_NAME L" · %ls", mn);
    wcsncpy(g_app.nid.szTip, tip, 127);
    g_app.nid.szTip[127] = L'\0';
    g_app.nid.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &g_app.nid);
}

static void add_tray_icon(void) {
    ZeroMemory(&g_app.nid, sizeof(g_app.nid));
    g_app.nid.cbSize = sizeof(g_app.nid);
    g_app.nid.hWnd = g_app.hwnd;
    g_app.nid.uID = TRAY_UID;
    g_app.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_HUB_TRAYICON;
    g_app.nid.hIcon = g_app.tray_icon;
    wcscpy(g_app.nid.szTip, HUB_APP_NAME);
    g_app.tray_added = Shell_NotifyIconW(NIM_ADD, &g_app.nid) ? 1 : 0;
    update_tray_icon();
}

static void remove_tray_icon(void) {
    if (g_app.tray_added) {
        Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
        g_app.tray_added = 0;
    }
}

static void show_tray_balloon(const WCHAR *title, const WCHAR *body) {
    if (!g_app.tray_added) return;
    g_app.nid.uFlags = NIF_INFO;
    wcsncpy(g_app.nid.szInfoTitle, title, 63); g_app.nid.szInfoTitle[63] = L'\0';
    wcsncpy(g_app.nid.szInfo, body, 255);      g_app.nid.szInfo[255] = L'\0';
    g_app.nid.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    Shell_NotifyIconW(NIM_MODIFY, &g_app.nid);
}

static void hide_to_tray(void) {
    ShowWindow(g_app.hwnd, SW_HIDE);
    destroy_backbuffer();
    free_wl_icons();
    trim_memory();
}

static void show_main_window(void) {
    g_app.monitor_count = display_get_monitors(g_app.monitors, HUB_MAX_MONITORS);
    if (g_app.tab == HUB_TAB_DISPLAY) reload_wl_icons();
    resize_window_to_state();
    compute_layout();
    ShowWindow(g_app.hwnd, SW_SHOW);
    ShowWindow(g_app.hwnd, SW_RESTORE);
    SetForegroundWindow(g_app.hwnd);
    InvalidateRect(g_app.hwnd, NULL, FALSE);
}

static void show_tray_menu(void) {
    HMENU m = CreatePopupMenu();
    POINT pt;
    int cmd;
    AppendMenuW(m, MF_STRING, IDM_OPEN, tr(STR_TRAY_OPEN));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (g_app.cfg.mode == HUB_MODE_STATIC ? MF_CHECKED : 0),  IDM_MODE_STATIC,  tr(STR_MODE_STATIC));
    AppendMenuW(m, MF_STRING | (g_app.cfg.mode == HUB_MODE_BREATHE ? MF_CHECKED : 0), IDM_MODE_BREATHE, tr(STR_MODE_BREATHE));
    AppendMenuW(m, MF_STRING | (g_app.cfg.mode == HUB_MODE_RAINBOW ? MF_CHECKED : 0), IDM_MODE_RAINBOW, tr(STR_MODE_RAINBOW));
    AppendMenuW(m, MF_STRING | (g_app.cfg.mode == HUB_MODE_MUSIC ? MF_CHECKED : 0),   IDM_MODE_MUSIC,   tr(STR_MODE_MUSIC));
    AppendMenuW(m, MF_STRING | (g_app.cfg.mode == HUB_MODE_AMBIENT ? MF_CHECKED : 0), IDM_MODE_AMBIENT, tr(STR_MODE_AMBIENT));
    AppendMenuW(m, MF_STRING | (g_app.cfg.mode == HUB_MODE_OFF ? MF_CHECKED : 0),     IDM_MODE_OFF,     tr(STR_MODE_OFF));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (g_app.cfg.dimmer_enabled ? MF_CHECKED : 0), IDM_DIMMER_TOG, tr(STR_TRAY_DIMMER));
    AppendMenuW(m, MF_STRING, IDM_HZ_TOG, tr(STR_TRAY_HZ));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, IDM_EXIT, tr(STR_EXIT));
    GetCursorPos(&pt);
    SetForegroundWindow(g_app.hwnd);
    cmd = TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, g_app.hwnd, NULL);
    DestroyMenu(m);
    switch (cmd) {
    case IDM_OPEN:         show_main_window(); break;
    case IDM_MODE_STATIC:  apply_mode(HUB_MODE_STATIC, 1); break;
    case IDM_MODE_BREATHE: apply_mode(HUB_MODE_BREATHE, 1); break;
    case IDM_MODE_RAINBOW: apply_mode(HUB_MODE_RAINBOW, 1); break;
    case IDM_MODE_MUSIC:   apply_mode(HUB_MODE_MUSIC, 1); break;
    case IDM_MODE_AMBIENT: apply_mode(HUB_MODE_AMBIENT, 1); break;
    case IDM_MODE_OFF:     apply_mode(HUB_MODE_OFF, 1); break;
    case IDM_DIMMER_TOG:   display_set_dimmer_enabled(!g_app.cfg.dimmer_enabled); break;
    case IDM_HZ_TOG:       display_toggle_refresh_rate(); break;
    case IDM_EXIT:         g_app.exiting = 1; DestroyWindow(g_app.hwnd); break;
    }
}

/* ---------- Input Helpers ---------- */

static int hit_test(POINT pt) {
    int i;
    for (i = 1; i < HIT_COUNT; i++) {
        if (!IsRectEmpty(&g_app.rc_ctrl[i]) && PtInRect(&g_app.rc_ctrl[i], pt)) return i;
    }
    return HIT_NONE;
}

static void update_picker_from_x(int id, int x) {
    const RECT *rc = &g_app.rc_ctrl[id];
    float t = hub_clamp_f((float)(x - rc->left) / (float)((rc->right - rc->left) > 1 ? (rc->right - rc->left) : 1), 0.0f, 1.0f);
    float rf, gf, bf;
    if (id == HIT_PICKER_HUE) g_app.picker_hue = t * 360.0f;
    else g_app.picker_sat = 0.30f + t * 0.70f;
    hub_hsv_to_rgb(g_app.picker_hue, g_app.picker_sat, 1.0f, &rf, &gf, &bf);
    g_app.cfg.base_r = (unsigned char)lroundf(rf * 255.0f);
    g_app.cfg.base_g = (unsigned char)lroundf(gf * 255.0f);
    g_app.cfg.base_b = (unsigned char)lroundf(bf * 255.0f);
    g_app.cfg.slots[g_app.cfg.active_slot] = RGB(g_app.cfg.base_r, g_app.cfg.base_g, g_app.cfg.base_b);
    g_app.settings_dirty = 1;
    if (g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off && g_app.idle_state != HUB_IDLE_STATE_OFF)
        on_frame_tick();
    InvalidateRect(g_app.hwnd, NULL, FALSE);
}

static void update_slider_from_x(int id, int x) {
    const RECT *rc = &g_app.rc_ctrl[id];
    float t = hub_clamp_f((float)(x - rc->left) / (float)((rc->right - rc->left) > 1 ? (rc->right - rc->left) : 1), 0.0f, 1.0f);
    if (id == HIT_SLIDER_DIMMER) {
        int pct = (int)lroundf(t * 100.0f);
        if (pct != g_app.cfg.dimmer_pct) {
            g_app.cfg.dimmer_pct = pct;
            g_app.settings_dirty = 1;
            if (g_app.cfg.dimmer_enabled) display_apply_dimmer();
            InvalidateRect(g_app.hwnd, NULL, FALSE);
        }
    } else if (id == HIT_SLIDER_IDLE) {
        int idx = (int)lroundf(t * (float)(IDLE_STOP_COUNT - 1));
        if (kIdleStops[idx] != g_app.cfg.idle_sec) {
            g_app.cfg.idle_sec = kIdleStops[idx];
            g_app.settings_dirty = 1;
            InvalidateRect(g_app.hwnd, NULL, FALSE);
        }
    } else if (id == HIT_SLIDER_1) {
        if (g_app.cfg.mode == HUB_MODE_STATIC)       g_app.cfg.static_bright = hub_clamp_int((int)lroundf(10.0f + t * 90.0f), 10, 100);
        else if (g_app.cfg.mode == HUB_MODE_BREATHE) g_app.cfg.breathe_ds = hub_clamp_int((int)lroundf(40.0f + t * 110.0f), 40, 150);
        else if (g_app.cfg.mode == HUB_MODE_RAINBOW) g_app.cfg.rainbow_s = hub_clamp_int((int)lroundf(15.0f + t * 45.0f), 15, 60);
        else if (g_app.cfg.mode == HUB_MODE_MUSIC)   g_app.cfg.music_sens = hub_clamp_int((int)lroundf(10.0f + t * 90.0f), 10, 100);
        else if (g_app.cfg.mode == HUB_MODE_AMBIENT) g_app.cfg.ambient_smooth = hub_clamp_int((int)lroundf(10.0f + t * 90.0f), 10, 100);
        g_app.settings_dirty = 1;
        if (g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off && g_app.idle_state != HUB_IDLE_STATE_OFF)
            on_frame_tick();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    } else if (id == HIT_SLIDER_2) {
        if (g_app.cfg.mode == HUB_MODE_AMBIENT) g_app.cfg.ambient_bright = hub_clamp_int((int)lroundf(10.0f + t * 90.0f), 10, 100);
        else g_app.cfg.rainbow_bright = hub_clamp_int((int)lroundf(10.0f + t * 90.0f), 10, 100);
        g_app.settings_dirty = 1;
        if (g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off && g_app.idle_state != HUB_IDLE_STATE_OFF)
            on_frame_tick();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
}

/* ---------- Main Window Procedure ---------- */

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        paint_window(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_DPICHANGED: {
        RECT *nr = (RECT *)lp;
        g_app.dpi = HIWORD(wp);
        if (g_app.dpi < 96) g_app.dpi = 96;
        rebuild_gp_fonts();
        destroy_backbuffer();
        compute_layout();
        if (nr) SetWindowPos(hwnd, NULL, nr->left, nr->top, nr->right - nr->left, nr->bottom - nr->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (g_app.cfg.theme_mode == HUB_THEME_SYSTEM) apply_theme();
        return 0;
    case WM_DISPLAYCHANGE:
        display_power_on_display_change();
        g_app.monitor_count = display_get_monitors(g_app.monitors, HUB_MAX_MONITORS);
        if (IsWindowVisible(hwnd)) InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_WTSSESSION_CHANGE:
        display_power_on_session_change(wp);
        if (wp == WTS_SESSION_UNLOCK) {
            int i, need_hk = 0;
            for (i = 0; i < HUB_HK_COUNT; i++) if (g_app.cfg.hk[i].vk && !g_app.hk_ok[i]) { need_hk = 1; break; }
            if (need_hk && g_app.cfg.hotkey_enabled) { g_app.hk_retried = 0; apply_hotkeys(1); }
            rearm_after_wake();
        }
        return 0;
    case WM_QUERYENDSESSION:
        display_power_on_query_endsession();
        return TRUE;
    case WM_ENDSESSION:
        if (wp) {
            g_app.exiting = 1;
            set_frame_timer(0);
            audio_stop();
            ambient_stop();
            display_power_shutdown();
            save_settings();
        }
        return 0;
    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (g_app.drag_id == HIT_PICKER_HUE || g_app.drag_id == HIT_PICKER_SAT) { update_picker_from_x(g_app.drag_id, pt.x); return 0; }
        if (g_app.drag_id == HIT_SLIDER_1 || g_app.drag_id == HIT_SLIDER_2 ||
            g_app.drag_id == HIT_SLIDER_IDLE || g_app.drag_id == HIT_SLIDER_DIMMER) {
            update_slider_from_x(g_app.drag_id, pt.x);
            return 0;
        }
        {
            int hov = hit_test(pt);
            if (hov != g_app.hover_id) {
                g_app.hover_id = hov;
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int hit = hit_test(pt);
        SetFocus(hwnd);

        if (hit >= HIT_WL_DEL_BASE && hit < HIT_WL_DEL_BASE + g_app.cfg.whitelist_count) {
            int idx = hit - HIT_WL_DEL_BASE, j;
            for (j = idx; j < g_app.cfg.whitelist_count - 1; j++)
                g_app.cfg.whitelist[j] = g_app.cfg.whitelist[j + 1];
            g_app.cfg.whitelist_count--;
            g_app.settings_dirty = 1;
            save_settings();
            reload_wl_icons();
            display_request_refresh_eval();
            compute_layout();
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        switch (hit) {
        case HIT_TAB_RGB:
        case HIT_TAB_DISPLAY:
        case HIT_TAB_SETTINGS: {
            int nt = hit - HIT_TAB_RGB;
            if (g_app.tab != nt) {
                g_app.tab = nt;
                g_app.recording_hk = -1;
                if (nt == HUB_TAB_DISPLAY) {
                    g_app.monitor_count = display_get_monitors(g_app.monitors, HUB_MAX_MONITORS);
                    reload_wl_icons();
                } else {
                    free_wl_icons();
                }
                apply_hotkeys(g_app.cfg.hotkey_enabled);
                resize_window_to_state();
                compute_layout();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        case HIT_MODE_STATIC:  apply_mode(HUB_MODE_STATIC, 1); break;
        case HIT_MODE_BREATHE: apply_mode(HUB_MODE_BREATHE, 1); break;
        case HIT_MODE_RAINBOW: apply_mode(HUB_MODE_RAINBOW, 1); break;
        case HIT_MODE_MUSIC:   apply_mode(HUB_MODE_MUSIC, 1); break;
        case HIT_MODE_AMBIENT: apply_mode(HUB_MODE_AMBIENT, 1); break;
        case HIT_MODE_OFF:     apply_mode(HUB_MODE_OFF, 1); break;
        case HIT_SWATCH_0: case HIT_SWATCH_1: case HIT_SWATCH_2:
        case HIT_SWATCH_3: case HIT_SWATCH_4: case HIT_SWATCH_5: {
            int slot = hit - HIT_SWATCH_0;
            g_app.cfg.active_slot = slot;
            g_app.settings_dirty = 1;
            set_base_color(g_app.cfg.slots[slot], 0, 1);
            save_settings();
            break;
        }
        case HIT_CUSTOM:
            g_app.picker_open = !g_app.picker_open;
            if (g_app.picker_open) sync_picker_from_base();
            resize_window_to_state();
            compute_layout();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_RESET_SLOTS: {
            int i;
            for (i = 0; i < HUB_SLOT_COUNT; i++) g_app.cfg.slots[i] = kDefaultSlots[i];
            g_app.settings_dirty = 1;
            set_base_color(g_app.cfg.slots[g_app.cfg.active_slot], 0, 1);
            save_settings();
            break;
        }
        case HIT_PICKER_HUE: case HIT_PICKER_SAT:
            g_app.drag_id = hit; SetCapture(hwnd); update_picker_from_x(hit, pt.x); break;
        case HIT_MUSIC_COL_STATIC:
        case HIT_MUSIC_COL_DYNAMIC:
            g_app.cfg.music_color_mode = hit - HIT_MUSIC_COL_STATIC;
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_SLIDER_1: case HIT_SLIDER_2: case HIT_SLIDER_IDLE: case HIT_SLIDER_DIMMER:
            g_app.drag_id = hit; SetCapture(hwnd); update_slider_from_x(hit, pt.x); break;

        /* Display tab */
        case HIT_DIMMER_TOG:
            display_set_dimmer_enabled(!g_app.cfg.dimmer_enabled);
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_MON_SELECT: {
            g_app.monitor_count = display_get_monitors(g_app.monitors, HUB_MAX_MONITORS);
            if (g_app.monitor_count > 1) {
                int i, cur = 0;
                for (i = 0; i < g_app.monitor_count; i++) {
                    if (_wcsicmp(g_app.monitors[i].gdi_name, g_app.cfg.target_monitor) == 0) { cur = i; break; }
                }
                cur = (cur + 1) % g_app.monitor_count;
                display_set_target_monitor(g_app.monitors[cur].gdi_name);
                if (g_app.cfg.mode == HUB_MODE_AMBIENT) ambient_start(g_app.cfg.target_monitor);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        case HIT_TOGGLE_DEF60:
            g_app.cfg.default_60hz = !g_app.cfg.default_60hz;
            g_app.settings_dirty = 1; save_settings();
            display_request_refresh_eval();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_TOGGLE_AC144:
            g_app.cfg.auto_144_ac_only = !g_app.cfg.auto_144_ac_only;
            g_app.settings_dirty = 1; save_settings();
            display_request_refresh_eval();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_ADD_APP: {
            HubWhitelistEntry ent;
            ZeroMemory(&ent, sizeof(ent));
            if (display_open_app_picker(hwnd, &ent) && g_app.cfg.whitelist_count < HUB_MAX_WHITELIST) {
                int dup = 0, i;
                for (i = 0; i < g_app.cfg.whitelist_count; i++) {
                    if (_wcsicmp(g_app.cfg.whitelist[i].exe_name, ent.exe_name) == 0) { dup = 1; break; }
                }
                if (!dup && ent.exe_name[0]) {
                    g_app.cfg.whitelist[g_app.cfg.whitelist_count++] = ent;
                    g_app.settings_dirty = 1; save_settings();
                    reload_wl_icons();
                    display_request_refresh_eval();
                    compute_layout();
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            break;
        }

        /* Settings tab */
        case HIT_THEME_SYS: case HIT_THEME_DARK: case HIT_THEME_LIGHT:
            g_app.cfg.theme_mode = hit - HIT_THEME_SYS;
            g_app.settings_dirty = 1; save_settings(); apply_theme(); break;
        case HIT_LANG_EN: case HIT_LANG_ID:
            g_app.cfg.lang = hit - HIT_LANG_EN;
            g_app.settings_dirty = 1; save_settings(); update_tray_icon(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_STARTUP:
            if (startup_set_reg(!g_app.startup_enabled)) g_app.startup_enabled = startup_read_reg();
            InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_RESTORE:
            g_app.cfg.restore_after_sleep = !g_app.cfg.restore_after_sleep;
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_CLOSETRAY:
            g_app.cfg.close_to_tray = !g_app.cfg.close_to_tray;
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_OSD:
            g_app.cfg.show_osd = !g_app.cfg.show_osd;
            g_app.settings_dirty = 1; save_settings();
            if (g_app.cfg.show_osd) osd_show_mode();
            InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_IDLE_DIS: case HIT_IDLE_DIM: case HIT_IDLE_OFF:
            g_app.cfg.idle_mode = hit - HIT_IDLE_DIS;
            g_app.settings_dirty = 1; save_settings();
            g_app.last_kb_tick = GetTickCount64();
            if (g_app.cfg.idle_mode == HUB_IDLE_DISABLED && g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off) {
                if (g_app.idle_state == HUB_IDLE_STATE_OFF) { ec_gate_on_dark(); g_app.wake_fade = 0.0f; set_frame_timer(HUB_FRAME_MS); }
                g_app.idle_state = HUB_IDLE_STATE_ACTIVE; g_app.idle_fade = 1.0f;
            }
            sync_raw_input_registration();
            InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_IDLE_MINUS: { int idx = idle_stop_index(g_app.cfg.idle_sec); if (idx > 0) { g_app.cfg.idle_sec = kIdleStops[idx - 1]; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } break; }
        case HIT_IDLE_PLUS:  { int idx = idle_stop_index(g_app.cfg.idle_sec); if (idx < IDLE_STOP_COUNT - 1) { g_app.cfg.idle_sec = kIdleStops[idx + 1]; g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); } break; }
        case HIT_THERMAL_ECO: case HIT_THERMAL_BAL: case HIT_THERMAL_FULL:
            g_app.cfg.thermal_mode = hit - HIT_THERMAL_ECO;
            ec_set_thermal_mode(g_app.cfg.thermal_mode);
            g_app.settings_dirty = 1; save_settings();
            if (g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off && g_app.idle_state != HUB_IDLE_STATE_OFF) on_frame_tick();
            InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_LOWBATT:
            g_app.cfg.low_batt_auto_off = !g_app.cfg.low_batt_auto_off;
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_LOWBATT_MINUS:
            g_app.cfg.low_batt_fallback = hub_clamp_int(g_app.cfg.low_batt_fallback - 5, 5, 40);
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_LOWBATT_PLUS:
            g_app.cfg.low_batt_fallback = hub_clamp_int(g_app.cfg.low_batt_fallback + 5, 5, 40);
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_FULL_BLINK:
            g_app.cfg.full_green_blink = !g_app.cfg.full_green_blink;
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_TOGGLE_HOTKEY:
            g_app.recording_hk = -1;
            apply_hotkeys(!g_app.cfg.hotkey_enabled);
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_HK_RESET: reset_default_hotkeys(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_HK_0: case HIT_HK_1: case HIT_HK_2: case HIT_HK_3:
        case HIT_HK_4: case HIT_HK_5: case HIT_HK_6:
        case HIT_HK_7: case HIT_HK_8: case HIT_HK_9: case HIT_HK_10: {
            int idx = hit - HIT_HK_0;
            g_app.recording_hk = (g_app.recording_hk == idx) ? -1 : idx;
            g_app.hk_retried = 0;
            apply_hotkeys(g_app.cfg.hotkey_enabled);
            InvalidateRect(hwnd, NULL, FALSE); break;
        }
        case HIT_TOGGLE_AUTOUPD:
            g_app.cfg.auto_update = !g_app.cfg.auto_update;
            g_app.settings_dirty = 1; save_settings(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_CHECK_UPDATE: start_update_check(1); break;
        case HIT_UPD_LATER:
            g_app.upd.show_modal = 0; resize_window_to_state(); compute_layout(); InvalidateRect(hwnd, NULL, FALSE); break;
        case HIT_UPD_NOW: start_update_download(); break;
        case HIT_EXIT: g_app.exiting = 1; DestroyWindow(hwnd); break;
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
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (g_app.upd.show_modal) {
            int box_h = S(396 - 124 - 20);
            int max_s = (g_app.upd_content_h > box_h) ? (g_app.upd_content_h - box_h) : 0;
            int ns = hub_clamp_int(g_app.upd_scroll_y - (delta / 2), 0, max_s);
            if (ns != g_app.upd_scroll_y) { g_app.upd_scroll_y = ns; InvalidateRect(hwnd, NULL, FALSE); }
            return 0;
        }
        if (g_app.tab == HUB_TAB_SETTINGS) {
            int ns = hub_clamp_int(g_app.scroll_y - (delta / 2), 0, settings_max_scroll());
            if (ns != g_app.scroll_y) { g_app.scroll_y = ns; compute_layout(); InvalidateRect(hwnd, NULL, FALSE); }
            return 0;
        }
        if (g_app.tab == HUB_TAB_DISPLAY && !g_app.upd.show_modal) {
            int ns = hub_clamp_int(g_app.disp_scroll_y - (delta / 2), 0, display_max_scroll());
            if (ns != g_app.disp_scroll_y) { g_app.disp_scroll_y = ns; compute_layout(); InvalidateRect(hwnd, NULL, FALSE); }
            return 0;
        }
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (g_app.recording_hk >= 0) {
            UINT vk = (UINT)wp;
            if (vk == VK_ESCAPE) { g_app.recording_hk = -1; apply_hotkeys(g_app.cfg.hotkey_enabled); InvalidateRect(hwnd, NULL, FALSE); return 0; }
            if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && vk != VK_LSHIFT && vk != VK_RSHIFT &&
                vk != VK_LCONTROL && vk != VK_RCONTROL && vk != VK_LMENU && vk != VK_RMENU && vk != VK_LWIN && vk != VK_RWIN) {
                UINT mod = 0;
                int j;
                HubHotkey prev_hk;
                if (GetKeyState(VK_CONTROL) & 0x8000) mod |= MOD_CONTROL;
                if (GetKeyState(VK_MENU)    & 0x8000) mod |= MOD_ALT;
                if (GetKeyState(VK_SHIFT)   & 0x8000) mod |= MOD_SHIFT;
                prev_hk = g_app.cfg.hk[g_app.recording_hk];
                /* Swap if another slot already uses this combination (prevents duplicate hotkeys). */
                for (j = 0; j < HUB_HK_COUNT; j++) {
                    if (j != g_app.recording_hk &&
                        g_app.cfg.hk[j].mod == mod && g_app.cfg.hk[j].vk == vk) {
                        g_app.cfg.hk[j] = prev_hk;
                        break;
                    }
                }
                g_app.cfg.hk[g_app.recording_hk].mod = mod;
                g_app.cfg.hk[g_app.recording_hk].vk = vk;
                g_app.recording_hk = -1;
                g_app.hk_retried = 0;
                g_app.settings_dirty = 1;
                apply_hotkeys(g_app.cfg.hotkey_enabled);
                save_settings();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
            if (g_app.upd.show_modal) { g_app.upd.show_modal = 0; resize_window_to_state(); compute_layout(); InvalidateRect(hwnd, NULL, FALSE); }
            else hide_to_tray();
        }
        return 0;
    case WM_HOTKEY: {
        int hk = (int)wp - HUB_HK_BASE_ID;
        if ((hk == HUB_HK_BRIGHT_UP || hk == HUB_HK_BRIGHT_DOWN ||
             hk == HUB_HK_COLOR_NEXT || hk == HUB_HK_COLOR_PREV) &&
            g_app.idle_state == HUB_IDLE_STATE_OFF &&
            g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off) {
            g_app.idle_state = HUB_IDLE_STATE_ACTIVE;
            g_app.idle_fade = 1.0f;
            g_app.wake_fade = 0.0f;
            g_app.last_kb_tick = GetTickCount64();
            QueryPerformanceCounter(&g_app.last_tick_qpc);
            if (g_app.cfg.mode == HUB_MODE_BREATHE) QueryPerformanceCounter(&g_app.anim_start);
            ec_gate_on_dark();
            set_frame_timer(HUB_FRAME_MS);
        }
        switch (hk) {
        case HUB_HK_BRIGHT_UP:   adjust_brightness( 1); osd_show_mode(); break;
        case HUB_HK_BRIGHT_DOWN: adjust_brightness(-1); osd_show_mode(); break;
        case HUB_HK_COLOR_NEXT:  cycle_color_slot_dir( 1); osd_show_mode(); break;
        case HUB_HK_COLOR_PREV:  cycle_color_slot_dir(-1); osd_show_mode(); break;
        case HUB_HK_MODE_NEXT:   cycle_mode_dir( 1); osd_show_mode(); break;
        case HUB_HK_MODE_PREV:   cycle_mode_dir(-1); osd_show_mode(); break;
        case HUB_HK_TOGGLE_OFF:  toggle_off_mode(); osd_show_mode(); break;
        case HUB_HK_DIM_DOWN:    display_adjust_dimmer(10);  break; /* darker */
        case HUB_HK_DIM_UP:      display_adjust_dimmer(-10); break; /* brighter */
        case HUB_HK_DIM_TOG:     display_set_dimmer_enabled(!g_app.cfg.dimmer_enabled); break;
        case HUB_HK_HZ_TOG:      display_toggle_refresh_rate(); break;
        }
        return 0;
    }
    case WM_INPUT:
        if (!g_app.low_batt_off && mode_uses_idle(g_app.cfg.mode) && g_app.cfg.idle_mode != HUB_IDLE_DISABLED) {
            /* Wake ONLY on key-DOWN press (never key-UP release), zero keylogging! */
            UINT dwSize = sizeof(RAWINPUT);
            RAWINPUT raw;
            if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &raw, &dwSize, sizeof(RAWINPUTHEADER)) != (UINT)-1 &&
                raw.header.dwType == RIM_TYPEKEYBOARD &&
                (raw.data.keyboard.Flags & RI_KEY_BREAK) == 0) {
                ULONGLONG now_in = GetTickCount64();
                if (g_app.idle_state == HUB_IDLE_STATE_OFF) {
                    if ((now_in - g_app.idle_sleep_tick) >= 350ULL) {
                        g_app.last_kb_tick = now_in;
                        g_app.idle_state = HUB_IDLE_STATE_ACTIVE;
                        g_app.wake_fade = 0.0f;
                        g_app.idle_fade = 1.0f;
                        QueryPerformanceCounter(&g_app.last_tick_qpc);
                        if (g_app.cfg.mode == HUB_MODE_BREATHE) QueryPerformanceCounter(&g_app.anim_start);
                        ec_gate_on_dark();
                        set_frame_timer(HUB_FRAME_MS);
                        on_frame_tick();
                    }
                } else {
                    g_app.last_kb_tick = now_in;
                }
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_TIMER:
        if (wp == TIMER_FRAME_ID) on_frame_tick();
        else if (wp == TIMER_AUTOUPD_ID) { KillTimer(hwnd, TIMER_AUTOUPD_ID); if (g_app.cfg.auto_update) start_update_check(0); }
        else if (wp == TIMER_HK_RETRY_ID) {
            KillTimer(hwnd, TIMER_HK_RETRY_ID);
            g_app.hk_retried = 1;
            if (g_app.cfg.hotkey_enabled && g_app.recording_hk < 0) apply_hotkeys(1);
        }
        else if (wp == TIMER_BOOT_SETTLE_ID) {
            int i, need_hk = (g_app.boot_settle_stage == 0);
            KillTimer(hwnd, TIMER_BOOT_SETTLE_ID);
            ec_reprobe();
            ec_set_thermal_mode(g_app.cfg.thermal_mode);
            for (i = 0; i < HUB_HK_COUNT; i++) {
                if (g_app.cfg.hk[i].vk && !g_app.hk_ok[i]) { need_hk = 1; break; }
            }
            if (need_hk && g_app.cfg.hotkey_enabled && g_app.recording_hk < 0) {
                g_app.hk_retried = 0;
                apply_hotkeys(1);
            }
            if (g_app.cfg.mode != HUB_MODE_OFF && !g_app.low_batt_off && g_app.idle_state != HUB_IDLE_STATE_OFF) {
                if (g_app.boot_settle_stage == 0) {
                    g_app.last_kb_tick = GetTickCount64();
                    ec_rearm_gate_seamless();
                    set_frame_timer(HUB_FRAME_MS);
                    on_frame_tick();
                } else {
                    ec_rearm_gate_seamless();
                }
            }
            g_app.boot_settle_stage++;
            if (g_app.boot_settle_stage == 1)      SetTimer(hwnd, TIMER_BOOT_SETTLE_ID, 5000, NULL); /* T+8s */
            else if (g_app.boot_settle_stage == 2) SetTimer(hwnd, TIMER_BOOT_SETTLE_ID, 7000, NULL); /* T+15s */
        }
        else display_power_on_timer(wp);
        return 0;
    case WM_HUB_UPD_RESULT:
        if (g_app.upd.status == UPD_AVAILABLE) {
            g_app.upd.show_modal = 1;
            g_app.upd_scroll_y = 0;
            resize_window_to_state();
            compute_layout();
            if (!IsWindowVisible(hwnd)) {
                WCHAR mb[128];
                swprintf(mb, 128, tr(STR_UPD_BALLOON_FMT), g_app.upd.version);
                show_tray_balloon(tr(STR_UPD_BALLOON_TITLE), mb);
            }
        }
        if (IsWindowVisible(hwnd)) InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_HUB_UPD_READY:
        if (wp != 0) {
            WCHAR cmd[MAX_PATH * 3 + 256], tmp_path[MAX_PATH + 8];
            STARTUPINFOW si; PROCESS_INFORMATION pi;
            ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si); ZeroMemory(&pi, sizeof(pi));
            swprintf(tmp_path, MAX_PATH + 8, L"%ls.new", g_app.exe_path);
            swprintf(cmd, MAX_PATH * 3 + 256,
                     L"cmd.exe /d /c for /L %%i in (1,1,20) do (ping -n 2 127.0.0.1 >nul & move /y \"%ls\" \"%ls\" >nul 2>&1 && (start \"\" \"%ls\" & exit /b 0))",
                     tmp_path, g_app.exe_path, g_app.exe_path);
            save_settings(); ec_led_off(); display_power_shutdown();
            if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
                g_app.exiting = 1; DestroyWindow(hwnd); return 0;
            }
        }
        g_app.upd.status = UPD_ERROR;
        wcsncpy(g_app.upd.status_msg, tr(STR_DL_FAIL), 63);
        if (IsWindowVisible(hwnd)) InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_HUB_TRAYICON:
        if (lp == WM_LBUTTONUP) {
            if (IsWindowVisible(hwnd)) hide_to_tray();
            else show_main_window();
        } else if (lp == WM_MBUTTONUP) {
            display_set_dimmer_enabled(!g_app.cfg.dimmer_enabled);
        } else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
            show_tray_menu();
        } else if (lp == NIN_BALLOONUSERCLICK && g_app.upd.status == UPD_AVAILABLE) {
            g_app.upd.show_modal = 1;
            show_main_window();
        }
        return 0;
    case WM_POWERBROADCAST:
        display_power_on_power_broadcast(wp, lp);
        if (wp == PBT_POWERSETTINGCHANGE && lp != 0) {
            const POWERBROADCAST_SETTING *ps = (const POWERBROADCAST_SETTING *)lp;
            if (IsEqualGUID(&ps->PowerSetting, &kGUID_CONSOLE_DISPLAY_STATE) && ps->DataLength >= sizeof(DWORD)) {
                DWORD st = *(const DWORD *)ps->Data;
                if (st == 0) {
                    g_app.disp_was_off = 1;
                } else if (g_app.disp_was_off) {
                    int i, need_hk = 0;
                    g_app.disp_was_off = 0;
                    display_power_on_resume();
                    rearm_after_wake();
                    for (i = 0; i < HUB_HK_COUNT; i++) if (g_app.cfg.hk[i].vk && !g_app.hk_ok[i]) { need_hk = 1; break; }
                    if (need_hk && g_app.cfg.hotkey_enabled) { g_app.hk_retried = 0; apply_hotkeys(1); }
                }
            }
        } else if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
            display_power_on_resume();
            rearm_after_wake();
        }
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDM_EXIT) { g_app.exiting = 1; DestroyWindow(hwnd); return 0; }
        break;
    case WM_CLOSE:
        if (!g_app.exiting && g_app.cfg.close_to_tray) { hide_to_tray(); return 0; }
        g_app.exiting = 1;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        save_settings();
        KillTimer(hwnd, TIMER_AUTOUPD_ID);
        KillTimer(hwnd, TIMER_HK_RETRY_ID);
        KillTimer(hwnd, TIMER_BOOT_SETTLE_ID);
        apply_hotkeys(0);
        g_app.cfg.mode = HUB_MODE_OFF;
        sync_raw_input_registration();
        set_frame_timer(0);
        audio_stop();
        ambient_stop();
        display_power_shutdown();
        ec_close();
        WTSUnRegisterSessionNotification(hwnd);
        if (g_app.pn_disp)  { UnregisterPowerSettingNotification(g_app.pn_disp); g_app.pn_disp = NULL; }
        if (g_app.pn_acdc)  { UnregisterPowerSettingNotification(g_app.pn_acdc); g_app.pn_acdc = NULL; }
        if (g_app.osd_hwnd) { DestroyWindow(g_app.osd_hwnd); g_app.osd_hwnd = NULL; }
        remove_tray_icon();
        free_wl_icons();
        destroy_backbuffer();
        if (g_app.gp_logo) { GdipDisposeImage((GpImage *)g_app.gp_logo); g_app.gp_logo = NULL; }
        if (g_app.tray_icon) { DestroyIcon(g_app.tray_icon); g_app.tray_icon = NULL; }
        if (g_app.header_icon) { DestroyIcon(g_app.header_icon); g_app.header_icon = NULL; }
        free_gp_fonts();
        unload_embedded_fonts();
        PostQuitMessage(0);
        return 0;
    }
    if (g_app.wm_taskbar_created && msg == g_app.wm_taskbar_created) {
        add_tray_icon();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void enable_per_monitor_v2_dpi(void) {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        typedef BOOL (WINAPI *PFN_SetCtx)(HANDLE);
        FARPROC fp = GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        PFN_SetCtx fn = NULL;
        if (fp) memcpy(&fn, &fp, sizeof(fn));
        if (fn && fn((HANDLE)(intptr_t)-4)) return; /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
    }
    SetProcessDPIAware();
}

static UINT query_initial_dpi(void) {
    HDC hdc = GetDC(NULL);
    UINT d = hdc ? (UINT)GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(NULL, hdc);
    return d < 96 ? 96 : d;
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE hprev, LPWSTR cmdline, int show) {
    WNDCLASSEXW wc;
    RECT wr;
    MSG msg;
    ZeroMemory(&msg, sizeof(msg));
    HRESULT co_hr;
    GdiplusStartupInput gsi;
    DWORD corner = DWMWCP_ROUND;
    int start_tray = 0;
    (void)hprev; (void)show;

    if (cmdline && wcsstr(cmdline, L"--tray") != NULL) start_tray = 1;
    enable_per_monitor_v2_dpi();

    g_app.mutex = CreateMutexW(NULL, TRUE, HUB_MUTEX_NAME);
    if (g_app.mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND ex = FindWindowW(HUB_WND_CLASS, NULL);
        if (ex) { ShowWindow(ex, SW_SHOW); ShowWindow(ex, SW_RESTORE); SetForegroundWindow(ex); }
        CloseHandle(g_app.mutex);
        return 0;
    }

    co_hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    QueryPerformanceFrequency(&g_app.qpc_freq);
    g_app.dpi = query_initial_dpi();
    g_app.hinst = hinst;
    g_app.wm_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

    ZeroMemory(&gsi, sizeof(gsi));
    gsi.GdiplusVersion = 1;
    GdiplusStartup(&g_app.gdip_token, &gsi, NULL);

    g_app.recording_hk = -1;
    init_paths();
    load_settings();
    load_embedded_fonts();
    rebuild_gp_fonts();

    g_app.tray_icon   = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    g_app.header_icon = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, S(24), S(24), LR_DEFAULTCOLOR);
    if (g_app.header_icon) GdipCreateBitmapFromHICON(g_app.header_icon, &g_app.gp_logo);

    ec_init();
    ec_set_thermal_mode(g_app.cfg.thermal_mode);

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.hIcon = g_app.header_icon;
    wc.hIconSm = g_app.tray_icon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = HUB_WND_CLASS;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    if (!RegisterClassExW(&wc)) {
        if (g_app.gdip_token) GdiplusShutdown(g_app.gdip_token);
        if (SUCCEEDED(co_hr)) CoUninitialize();
        if (g_app.mutex) CloseHandle(g_app.mutex);
        return 1;
    }

    SetRect(&wr, 0, 0, S(WIN_W), S(cur_win_h()));
    AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
    g_app.hwnd = CreateWindowExW(0, HUB_WND_CLASS, HUB_APP_NAME,
                                 WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                 CW_USEDEFAULT, CW_USEDEFAULT,
                                 wr.right - wr.left, wr.bottom - wr.top,
                                 NULL, NULL, hinst, NULL);
    if (!g_app.hwnd) {
        if (g_app.gdip_token) GdiplusShutdown(g_app.gdip_token);
        if (SUCCEEDED(co_hr)) CoUninitialize();
        if (g_app.mutex) CloseHandle(g_app.mutex);
        return 1;
    }

    DwmSetWindowAttribute(g_app.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    apply_theme();

    /* Power & session notifications */
    g_app.pn_disp  = RegisterPowerSettingNotification(g_app.hwnd, &kGUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
    g_app.pn_acdc  = RegisterPowerSettingNotification(g_app.hwnd, &kGUID_ACDC_POWER_SOURCE, DEVICE_NOTIFY_WINDOW_HANDLE);
    WTSRegisterSessionNotification(g_app.hwnd, NOTIFY_FOR_THIS_SESSION);

    display_power_init(g_app.hwnd, &g_app.cfg);
    g_app.monitor_count = display_get_monitors(g_app.monitors, HUB_MAX_MONITORS);
    add_tray_icon();
    apply_hotkeys(g_app.cfg.hotkey_enabled);
    apply_mode_internal(g_app.cfg.mode, 0, g_app.cfg.mode == HUB_MODE_OFF);
    compute_layout();

    if (start_tray) {
        g_app.boot_settle_stage = 0;
        SetTimer(g_app.hwnd, TIMER_BOOT_SETTLE_ID, 3000, NULL);
        trim_memory();
    } else {
        show_main_window();
    }

    if (g_app.cfg.auto_update) SetTimer(g_app.hwnd, TIMER_AUTOUPD_ID, 4000, NULL);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_app.gdip_token) { GdiplusShutdown(g_app.gdip_token); g_app.gdip_token = 0; }
    if (SUCCEEDED(co_hr)) CoUninitialize();
    if (g_app.mutex) { CloseHandle(g_app.mutex); g_app.mutex = NULL; }
    return (int)msg.wParam;
}
