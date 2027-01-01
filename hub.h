#ifndef ASPIRE7_PRO_HUB_H
#define ASPIRE7_PRO_HUB_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000008
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef CINTERFACE
#define CINTERFACE
#endif
#ifndef INITGUID
/* Note: define INITGUID in exactly one .c if needed; we use explicit GUID literals. */
#endif
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <wtsapi32.h>
#include <powrprof.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------- Branding & Version ---------- */

#define HUB_APP_NAME        L"Aspire 7 Pro Hub"
#define HUB_VERSION         L"2.3.0"
#define HUB_VER_MAJOR       2
#define HUB_VER_MINOR       3
#define HUB_VER_PATCH       0
#define HUB_AUTHOR          L"lghtnglly"

#define HUB_WND_CLASS       L"AcerAspire7Pro_RGBKey_Wnd"
#define HUB_OSD_CLASS       L"AcerAspire7Pro_RGBKey_OSD"
#define HUB_MUTEX_NAME      L"Local\\AcerAspire7Pro_RGBKey_Mutex"
#define HUB_RUN_KEY_PATH    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define HUB_RUN_VAL_NAME    L"Aspire7ProRGB"
#define HUB_THEME_KEY_PATH  L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define HUB_DCHU_DLL_PATH   L"C:\\Program Files (x86)\\ControlCenter\\InsydeDCHU.dll"

/* Keep existing repository & executable name for seamless v1.x -> v2.0.0 auto-update */
#define HUB_UPD_HOST        L"github.com"
#define HUB_UPD_LATEST_PATH L"/lghtnglly/aspire7-pro-rgb/releases/latest"
#define HUB_UPD_RAW_HOST    L"raw.githubusercontent.com"
#define HUB_UPD_CL_PATH     L"/lghtnglly/aspire7-pro-rgb/main/CHANGELOG.md"
#define HUB_RELEASE_URL     L"https://" HUB_UPD_HOST HUB_UPD_LATEST_PATH
#define HUB_UPD_UA          L"Aspire7ProRGB/2.3.0"
#define HUB_UPD_PREFIX      "https://github.com/lghtnglly/aspire7-pro-rgb/releases/download/"

/* ---------- Resource IDs ---------- */

#define IDI_APPICON         101

/* ---------- Constants ---------- */

#define HUB_SLOT_COUNT      6
#define HUB_MAX_MONITORS    8
#define HUB_MAX_WHITELIST   64
#define HUB_MAX_APPNAME     96
#define HUB_MAX_EXEPATH     MAX_PATH

#define HUB_FRAME_MS        60      /* Ordinary Windows timer, no 1 ms resolution request. */
#define HUB_RGB_MIN_MS      50
#define HUB_FN_SYNC_MS      500     /* Active-only read-only Fn+* brightness sync */
#define HUB_SOFT_DIM_MS     600000ULL
#define HUB_WAKE_FADE_S     0.85f
#define HUB_FADE_OUT_OFF_S  1.50f
#define HUB_FADE_OUT_DIM_S  1.00f
#define HUB_POWER_POLL_MS   3000
#define HUB_UNLOCK_SETTLE_MS 2500ULL
#define HUB_AC_DEBOUNCE_MS  2000ULL

/* Custom messages */
#define WM_HUB_TRAYICON       (WM_APP + 1)
#define WM_HUB_UPD_RESULT     (WM_APP + 2)
#define WM_HUB_UPD_READY      (WM_APP + 3)

/* Enums */
enum {
    HUB_TAB_RGB      = 0,
    HUB_TAB_DISPLAY  = 1,
    HUB_TAB_POWER    = 2,
    HUB_TAB_SETTINGS = 3
};

enum {
    HUB_THEME_SYSTEM = 0,
    HUB_THEME_DARK   = 1,
    HUB_THEME_LIGHT  = 2
};

enum {
    HUB_LANG_EN = 0,
    HUB_LANG_ID = 1
};

enum {
    HUB_MODE_OFF     = 0,
    HUB_MODE_BREATHE = 1,
    HUB_MODE_MUSIC   = 2,
    HUB_MODE_RAINBOW = 3,
    HUB_MODE_AMBIENT = 4,
    HUB_MODE_STATIC  = 5
};

enum {
    HUB_IDLE_DISABLED = 0,
    HUB_IDLE_DIM      = 1,
    HUB_IDLE_OFF      = 2
};

enum {
    HUB_IDLE_STATE_ACTIVE = 0,
    HUB_IDLE_STATE_DIMMED = 1,
    HUB_IDLE_STATE_OFF    = 2
};

enum {
    HUB_THERMAL_ECO      = 0,
    HUB_THERMAL_BALANCED = 1,
    HUB_THERMAL_FULL     = 2
};

enum {
    HUB_MUSIC_COL_STATIC  = 0,
    HUB_MUSIC_COL_DYNAMIC = 1
};

enum {
    HUB_ALERT_NONE           = 0,
    HUB_ALERT_FULL_GREEN     = 2,
    HUB_ALERT_LOW_BATT_RED   = 3,
    HUB_ALERT_CHARGING_GREEN = 4
};

enum {
    HUB_HK_BRIGHT_UP = 0,
    HUB_HK_BRIGHT_DOWN,
    HUB_HK_COLOR_NEXT,
    HUB_HK_COLOR_PREV,
    HUB_HK_MODE_NEXT,
    HUB_HK_MODE_PREV,
    HUB_HK_TOGGLE_OFF,
    HUB_HK_DIM_DOWN,     /* Ctrl+Alt+[ */
    HUB_HK_DIM_UP,       /* Ctrl+Alt+] */
    HUB_HK_DIM_TOG,      /* Ctrl+Alt+\ */
    HUB_HK_HZ_TOG,       /* Ctrl+Alt+R */
    HUB_HK_COUNT
};

enum {
    HUB_HK_BASE_ID = 10
};

enum { HUB_HZ_WINDOWS, HUB_HZ_LOW, HUB_HZ_HIGH, HUB_HZ_APPS };

/* ---------- Shared Structs ---------- */

typedef struct HubHotkey {
    UINT mod;
    UINT vk;
} HubHotkey;

typedef struct HubMonitorInfo {
    WCHAR gdi_name[32];     /* e.g. "\\\\.\\DISPLAY1" */
    WCHAR friendly[64];     /* e.g. "Internal Display" or monitor EDID name */
    RECT  rect;             /* virtual desktop bounds */
    BOOL  is_internal;
    BOOL  is_primary;
    DWORD cur_hz;
    DWORD low_hz;           /* typically 60 */
    DWORD high_hz;          /* max supported >= low_hz, e.g. 144 */
} HubMonitorInfo;

typedef struct HubWhitelistEntry {
    WCHAR exe_name[HUB_MAX_APPNAME];    /* lowercase filename, e.g. "valorant-win64-shipping.exe" */
    WCHAR display_name[HUB_MAX_APPNAME];/* clean display name, no path/ext */
    WCHAR icon_path[HUB_MAX_EXEPATH];   /* optional full path for icon lookup */
} HubWhitelistEntry;

typedef struct HubConfig {
    /* Appearance & behavior */
    int theme_mode;             /* HUB_THEME_* */
    int lang;                   /* HUB_LANG_* */
    int close_to_tray;          /* default 1 */
    int restore_after_sleep;    /* default 1 */
    int show_osd;               /* default 1 */
    int auto_update;            /* default 1 */

    /* RGB */
    int mode;                   /* HUB_MODE_* */
    int last_active_mode;       /* HUB_MODE_* != OFF */
    int active_slot;            /* 0..HUB_SLOT_COUNT-1 */
    COLORREF slots[HUB_SLOT_COUNT];
    unsigned char base_r, base_g, base_b;
    int static_bright;          /* 10..100 */
    int rainbow_bright;         /* 10..100 */
    int ambient_bright;         /* 10..100 */
    int master_bright;          /* 10..100 (breathe, legacy bright key) */
    int music_bright;           /* 10..100 */
    int battery_cap;            /* 10..100, 100 = no limit */
    int breathe_ds;             /* 40..150 (4.0..15.0 s) */
    int rainbow_s;              /* 15..60 s */
    int music_sens;             /* 10..100 */
    int breathe_color_mode;
    int music_color_mode;       /* HUB_MUSIC_COL_* */
    int ambient_smooth;         /* 10..100 */
    int idle_mode;              /* HUB_IDLE_* */
    int idle_sec;               /* 1..300 */
    int thermal_mode;           /* HUB_THERMAL_* */
    int hotkey_enabled;         /* 0/1 */
    HubHotkey hk[HUB_HK_COUNT];

    /* Display & Extra Dimmer */
    int dimmer_enabled;         /* 0/1 */
    int dimmer_pct;             /* 0..100 (hardware gamma ramp 1.00..0.52) */
    WCHAR target_monitor[32];   /* empty = default internal panel */
    int hz_rule[2];            /* index is Windows ACLineStatus: 0 battery, 1 AC */
    int keep_high;
    int whitelist_count;
    HubWhitelistEntry whitelist[HUB_MAX_WHITELIST];

    /* Smart Battery Alerts */
    int low_batt_auto_off;      /* default 1 */
    int low_batt_fallback;      /* fallback % when Windows DC value unavailable (default 10) */
    int low_batt_custom;        /* 0 = Windows, 1 = low_batt_fallback */
    int full_green_blink;
    int plug_green_blink;
    int quiet, quiet_from, quiet_to;
    int full_pulses;            /* 1..5, default 3 */
} HubConfig;

typedef struct HubPalette {
    COLORREF canvas;
    COLORREF card;
    COLORREF border;
    COLORREF ctrl;
    COLORREF hover;
    COLORREF track;
    COLORREF text;
    COLORREF muted;
    COLORREF subtle;
} HubPalette;

/* ---------- Common Inline Helpers ---------- */

static inline int hub_clamp_int(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float hub_clamp_f(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float hub_smoothstep01(float t) {
    t = hub_clamp_f(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/* A delayed WM_TIMER must not skip the tail of a pulse. Leave a dark
 * interval longer than one step before restoring the previous state. */
static inline float hub_green_frame(float *elapsed, float dt, int pulses) {
    *elapsed += hub_clamp_f(dt, 0.0f, 0.070f);
    if (*elapsed >= pulses * 1.6f) return -1.0f;
    float phase = fmodf(*elapsed, 1.6f);
    return hub_smoothstep01(1.0f - fabsf(phase - 0.72f) / 0.72f);
}

static inline void hub_hsv_to_rgb(float h, float s, float v, float *r, float *g, float *b) {
    float c, x, m, rr = 0.0f, gg = 0.0f, bb = 0.0f, h6;
    int sec;
    h = fmodf(h, 360.0f);
    if (h < 0.0f) h += 360.0f;
    c = v * s;
    h6 = h / 60.0f;
    sec = (int)floorf(h6);
    x = c * (1.0f - fabsf(fmodf(h6, 2.0f) - 1.0f));
    m = v - c;
    switch (sec) {
    case 0: rr = c; gg = x; break;
    case 1: rr = x; gg = c; break;
    case 2: gg = c; bb = x; break;
    case 3: gg = x; bb = c; break;
    case 4: rr = x; bb = c; break;
    default: rr = c; bb = x; break;
    }
    *r = rr + m;
    *g = gg + m;
    *b = bb + m;
}

static inline void hub_rgb_to_hsv(float r, float g, float b, float *h, float *s, float *v) {
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn;
    *v = mx;
    *s = (mx > 1e-5f) ? (d / mx) : 0.0f;
    if (d < 1e-5f) *h = 0.0f;
    else if (mx == r) *h = 60.0f * fmodf((g - b) / d, 6.0f);
    else if (mx == g) *h = 60.0f * ((b - r) / d + 2.0f);
    else *h = 60.0f * ((r - g) / d + 4.0f);
    if (*h < 0.0f) *h += 360.0f;
}

/* ---------- Module 1: rgb_engine.c ---------- */

void ec_init(void);
void ec_reprobe(void);
void ec_close(void);
BOOL ec_available(void);
void ec_set_thermal_mode(int thermal_mode);
void ec_gate_on_dark(void);
void ec_rearm_gate_seamless(void);
BOOL ec_is_gate_armed(void);
BOOL ec_send_rgb(unsigned char r, unsigned char g, unsigned char b);
void ec_led_idle_sleep(void); /* Pure-black + brightness-0 ONLY (zero OEM/0xE0 flash) */
void ec_led_off(void);
void ec_get_current_rgb(unsigned char *r, unsigned char *g, unsigned char *b);
void ec_record_fn_bright(void);
void ec_reset_fn_bright(void);
BOOL ec_poll_fn_changed(void); /* Active-only read-only Fn+* change check */

double rgb_brightness_gain(int pct);
void   rgb_scale_calibrated(unsigned char sr, unsigned char sg, unsigned char sb,
                            int pct, double fade_mult,
                            unsigned char *or_, unsigned char *og_, unsigned char *ob_);

/* WASAPI loopback audio (Music Sync only) */
BOOL  audio_start(void);
void  audio_stop(void);
BOOL  audio_is_active(void);
float audio_poll_level(float dt_s, int sens_pct, float *out_dyn_hue);

/* DXGI Desktop Duplication + automatic GDI fallback (Screen Ambient only) */
BOOL           ambient_start(const WCHAR *target_gdi_name);
void           ambient_stop(void);
BOOL           ambient_sample(int smooth_pct, unsigned char fallback_r,
                              unsigned char fallback_g, unsigned char fallback_b,
                              unsigned char *out_r, unsigned char *out_g, unsigned char *out_b);
const wchar_t *ambient_backend_name(void); /* L"DXGI" or L"GDI" */

/* ---------- Module 2: display_power.c ---------- */

void display_power_init(HWND hwnd, HubConfig *cfg);
void display_power_shutdown(void); /* Safe exit/shutdown: restores gamma, NEVER calls ChangeDisplaySettingsExW */

/* Monitors */
int  display_get_monitors(HubMonitorInfo *out, int max_count);
int  display_target_index(const HubMonitorInfo *mons, int count);
BOOL display_get_target_monitor(HubMonitorInfo *out);
void display_set_target_monitor(const WCHAR *gdi_name);

/* Extra Dimmer (hardware gamma ramp only) */
void        display_apply_dimmer(void);
void        display_restore_dimmer(void);
void        display_set_dimmer_enabled(BOOL enabled);
void        display_adjust_dimmer(int delta_pct);
BOOL        display_dimmer_using_overlay(void);
const WCHAR *display_dimmer_backend_name(void); /* L"Gamma" */

/* Smart Refresh Rate (60 Hz <-> 144 Hz) */
DWORD display_get_current_hz(void);
void  display_toggle_refresh_rate(void); /* Ctrl+Alt+R (sets manual_override) */
void  display_clear_manual_override(void);
BOOL  display_is_manual_override(void);
BOOL display_rate_failed(void);
void  display_request_refresh_eval(void); /* Re-evaluate whitelist/charger/default 60Hz */

/* On-demand 4-source App Picker Dialog (frees all RAM/icons on close) */
BOOL display_open_app_picker(HWND parent, HubWhitelistEntry *out_entry);

/* Power & Session events (wired from WndProc) */
void display_power_on_timer(UINT_PTR timer_id);
void display_power_on_session_change(WPARAM wparam); /* WTS_SESSION_LOCK / UNLOCK */
void display_power_on_power_broadcast(WPARAM wparam, LPARAM lparam);
void display_power_on_resume(void);
void display_power_on_query_endsession(void);
void display_power_on_display_change(void);

/* Status & Smart Alert queries */
void display_refresh_power(void);
int  display_power_get_battery_threshold(void); /* live Windows DC threshold or fallback */
BOOL display_power_is_low_batt_off(void);
BOOL display_power_is_on_ac(void);
BOOL display_on_battery(void);
int  display_power_get_battery_pct(void);       /* 0..100 or -1 if unknown */
BOOL display_power_is_shutting_down(void);
BOOL display_power_is_whitelisted_app_active(WCHAR *out_name, size_t cap);

/* ---------- Module 3: rgb_key.c (Callbacks exposed to display_power.c) ---------- */

void hub_notify_config_changed(void);            /* Mark dirty + save_settings() + refresh UI */
void hub_show_hz_osd(DWORD hz);                  /* Called AFTER ChangeDisplaySettingsExW succeeds */
void hub_show_dimmer_osd(BOOL enabled, int pct); /* Called after dimmer change */
void hub_show_text_osd(const WCHAR *label, const WCHAR *detail, COLORREF accent);
void hub_enter_low_batt_off(void);               /* Priority 1: release WASAPI+DXGI, turn EC off */
void hub_exit_low_batt_off(void);                /* Restore last mode after AC plugged back in */
void hub_trigger_rgb_alert(int alert_kind);      /* Priority 2: HUB_ALERT_FULL_GREEN / CHARGING_GREEN */
BOOL hub_is_light_theme(void);
void hub_get_palette(HubPalette *out);
int  hub_get_lang(void);
UINT hub_get_dpi(void);
COLORREF hub_get_accent(void);

#ifdef __cplusplus
}
#endif

#endif /* ASPIRE7_PRO_HUB_H */
