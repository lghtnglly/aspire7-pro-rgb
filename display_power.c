#include "hub.h"
#include <shobjidl.h>
#include <commctrl.h>

/* Explicit GUID literals (avoids INITGUID / MinGW lib version mismatches) */
static const GUID DP_GUID_SUBGROUP_BATTERY = {
    0xE73A048D, 0xBF27, 0x4F12, { 0x97, 0x31, 0x8B, 0x20, 0x76, 0xE8, 0x89, 0x1F }
};
static const GUID DP_GUID_BATTERY_LOW_LEVEL = {
    0x8183BA9A, 0xE910, 0x48DA, { 0x87, 0x69, 0x14, 0xAE, 0x6D, 0xC1, 0x17, 0x0A }
};
static const GUID DP_GUID_POWER_SAVING_STATUS = {
    0xE00958C0, 0xC213, 0x4ACE, { 0xAC, 0x77, 0xFE, 0xCC, 0xED, 0x2E, 0xEE, 0xA5 }
};
static const GUID DP_GUID_ACDC_POWER_SOURCE = {
    0x5D3E9A59, 0xE9D5, 0x4B00, { 0xA6, 0xBD, 0xFF, 0x34, 0xFF, 0x51, 0x65, 0x48 }
};
static const GUID DP_CLSID_ShellLink = {
    0x00021401, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};
static const GUID DP_IID_IShellLinkW = {
    0x000214F9, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};
static const GUID DP_IID_IPersistFile = {
    0x0000010B, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

/* Timer IDs owned by display_power.c */
#define TIMER_DP_APP_POLL   5001
#define TIMER_DP_POWER_POLL 5002
#define TIMER_DP_DEBOUNCE   5003

#define DP_OVERLAY_CLASS    L"Aspire7ProHub_DimmerOverlay"
#define DP_PICKER_CLASS     L"Aspire7ProHub_AppPicker"

#define DP_MAX_PICKER_ITEMS 256

/* ---------- Module State ---------- */

typedef struct DpState {
    HWND        hwnd;
    HubConfig  *cfg;
    BOOL        initialized;

    /* Guards */
    BOOL        shutting_down;
    BOOL        session_locked;
    ULONGLONG   unlock_settle_until;
    ULONGLONG   ac_debounce_until;
    BOOL        manual_override;

    /* Gamma dimmer */
    BOOL        orig_gamma_valid;
    WCHAR       orig_gamma_dev[32];
    WORD        orig_gamma[3][256];
    BOOL        using_overlay;
    HWND        overlay_hwnd;
    BOOL        overlay_class_reg;

    /* Power / battery state */
    BOOL        low_batt_off;
    int         last_ac_status;     /* -1 unknown, 0 DC, 1 AC */
    BOOL        last_saver_on;
    BOOL        last_charging;
    BOOL        full_alert_fired;
    int         cached_low_thresh;
} DpState;

static DpState g_dp;

/* ---------- Helper Functions ---------- */

static const WCHAR *dp_tr(const WCHAR *en, const WCHAR *id) {
    return hub_get_lang() == HUB_LANG_ID ? id : en;
}

static int dp_scale(int px) {
    UINT dpi = hub_get_dpi();
    if (dpi < 96) dpi = 96;
    return MulDiv(px, (int)dpi, 96);
}

static void dp_to_lower(WCHAR *s) {
    if (!s) return;
    for (; *s; s++) {
        if (*s >= L'A' && *s <= L'Z') {
            *s = (WCHAR)(*s + (L'a' - L'A'));
        }
    }
}

static BOOL dp_contains_ci(const WCHAR *hay, const WCHAR *needle) {
    size_t nlen;
    if (!hay || !needle || !needle[0]) return FALSE;
    nlen = wcslen(needle);
    for (; *hay; hay++) {
        if (_wcsnicmp(hay, needle, nlen) == 0) return TRUE;
    }
    return FALSE;
}

static void dp_clean_display_name(const WCHAR *exe_path_or_name, WCHAR out[HUB_MAX_APPNAME]) {
    WCHAR tmp[MAX_PATH];
    const WCHAR *fn;
    wcsncpy(tmp, exe_path_or_name ? exe_path_or_name : L"", MAX_PATH - 1);
    tmp[MAX_PATH - 1] = L'\0';
    fn = PathFindFileNameW(tmp);
    wcsncpy(out, fn ? fn : tmp, HUB_MAX_APPNAME - 1);
    out[HUB_MAX_APPNAME - 1] = L'\0';
    PathRemoveExtensionW(out);
    if (out[0] == L'\0') {
        wcsncpy(out, L"Application", HUB_MAX_APPNAME - 1);
        out[HUB_MAX_APPNAME - 1] = L'\0';
    }
}

static void dp_extract_exe_lower(const WCHAR *path, WCHAR out[HUB_MAX_APPNAME]) {
    const WCHAR *fn = PathFindFileNameW(path ? path : L"");
    wcsncpy(out, fn ? fn : L"", HUB_MAX_APPNAME - 1);
    out[HUB_MAX_APPNAME - 1] = L'\0';
    dp_to_lower(out);
}

static BOOL dp_is_valid_exe_file(const WCHAR *path) {
    DWORD attr;
    if (!path || !path[0]) return FALSE;
    if (_wcsicmp(PathFindExtensionW(path), L".exe") != 0) return FALSE;
    attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

static BOOL dp_is_helper_exe(const WCHAR *exe_lower) {
    static const WCHAR *const kSkip[] = {
        L"unins000.exe", L"uninstall.exe", L"setup.exe", L"vc_redist.x64.exe",
        L"vc_redist.x86.exe", L"dxsetup.exe", L"crashhandler.exe",
        L"crashhandler64.exe", L"crashreportclient.exe", L"unitycrashhandler64.exe",
        L"ue4prereqsetup_x64.exe", L"easyanticheat_eos_setup.exe",
        L"steamerrorreporter.exe", L"steamerrorreporter64.exe",
        L"redist.exe", L"dotnetfx35.exe", NULL
    };
    int i;
    for (i = 0; kSkip[i]; i++) {
        if (wcscmp(exe_lower, kSkip[i]) == 0) return TRUE;
    }
    return (wcsstr(exe_lower, L"uninst") != NULL ||
            wcsstr(exe_lower, L"crash") != NULL ||
            wcsstr(exe_lower, L"prereq") != NULL);
}

static BOOL dp_query_process_exe(DWORD pid, WCHAR out[MAX_PATH]) {
    HANDLE hProc;
    DWORD sz = MAX_PATH;
    BOOL ok = FALSE;
    if (pid == 0 || pid == GetCurrentProcessId()) return FALSE;
    hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return FALSE;
    ok = QueryFullProcessImageNameW(hProc, 0, out, &sz);
    CloseHandle(hProc);
    return ok && out[0] != L'\0';
}

/* ---------- Monitor Enumeration ---------- */

static void dp_probe_refresh_rates(const WCHAR *gdi_name, HubMonitorInfo *mi) {
    DEVMODEW cur;
    DWORD i;
    DWORD min_hz = 0, max_hz = 0;
    BOOL has_60 = FALSE;

    ZeroMemory(&cur, sizeof(cur));
    cur.dmSize = sizeof(cur);
    if (!EnumDisplaySettingsW(gdi_name, ENUM_CURRENT_SETTINGS, &cur)) {
        mi->cur_hz = 60;
        mi->low_hz = 60;
        mi->high_hz = 60;
        return;
    }

    mi->rect.left   = cur.dmPosition.x;
    mi->rect.top    = cur.dmPosition.y;
    mi->rect.right  = cur.dmPosition.x + (LONG)cur.dmPelsWidth;
    mi->rect.bottom = cur.dmPosition.y + (LONG)cur.dmPelsHeight;
    mi->cur_hz = cur.dmDisplayFrequency;
    mi->is_primary = (cur.dmPosition.x == 0 && cur.dmPosition.y == 0);

    for (i = 0; ; i++) {
        DEVMODEW dm;
        ZeroMemory(&dm, sizeof(dm));
        dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsW(gdi_name, i, &dm)) break;
        if (dm.dmPelsWidth != cur.dmPelsWidth || dm.dmPelsHeight != cur.dmPelsHeight) continue;
        if (dm.dmBitsPerPel != cur.dmBitsPerPel) continue;
        if (dm.dmDisplayFrequency == 0 || dm.dmDisplayFrequency == 1) continue;
        if (dm.dmDisplayFrequency == 60) has_60 = TRUE;
        if (min_hz == 0 || dm.dmDisplayFrequency < min_hz) min_hz = dm.dmDisplayFrequency;
        if (dm.dmDisplayFrequency > max_hz) max_hz = dm.dmDisplayFrequency;
    }

    if (has_60) mi->low_hz = 60;
    else if (min_hz > 0) mi->low_hz = min_hz;
    else mi->low_hz = cur.dmDisplayFrequency ? cur.dmDisplayFrequency : 60;

    if (max_hz >= mi->low_hz) mi->high_hz = max_hz;
    else mi->high_hz = mi->low_hz;
}

int display_get_monitors(HubMonitorInfo *out, int max_count) {
    UINT32 path_cnt = 0, mode_cnt = 0;
    DISPLAYCONFIG_PATH_INFO *paths = NULL;
    DISPLAYCONFIG_MODE_INFO *modes = NULL;
    LONG st = ERROR_INSUFFICIENT_BUFFER;
    int found = 0;
    int attempt;

    if (!out || max_count <= 0) return 0;

    for (attempt = 0; attempt < 4; attempt++) {
        free(paths);
        free(modes);
        paths = NULL;
        modes = NULL;
        st = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_cnt, &mode_cnt);
        if (st != ERROR_SUCCESS || path_cnt == 0) return 0;
        paths = (DISPLAYCONFIG_PATH_INFO *)calloc(path_cnt, sizeof(DISPLAYCONFIG_PATH_INFO));
        modes = (DISPLAYCONFIG_MODE_INFO *)calloc(mode_cnt ? mode_cnt : 1, sizeof(DISPLAYCONFIG_MODE_INFO));
        if (!paths || !modes) {
            free(paths);
            free(modes);
            return 0;
        }
        st = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_cnt, paths, &mode_cnt, modes, NULL);
        if (st == ERROR_SUCCESS) break;
        if (st != ERROR_INSUFFICIENT_BUFFER) {
            free(paths);
            free(modes);
            return 0;
        }
    }

    if (st == ERROR_SUCCESS) {
        for (UINT32 i = 0; i < path_cnt && found < max_count; i++) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME src_name;
            DISPLAYCONFIG_TARGET_DEVICE_NAME tgt_name;
            BOOL dup = FALSE;
            int j;

            ZeroMemory(&src_name, sizeof(src_name));
            src_name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            src_name.header.size = sizeof(src_name);
            src_name.header.adapterId = paths[i].sourceInfo.adapterId;
            src_name.header.id = paths[i].sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&src_name.header) != ERROR_SUCCESS) continue;
            if (!src_name.viewGdiDeviceName[0]) continue;

            for (j = 0; j < found; j++) {
                if (_wcsicmp(out[j].gdi_name, src_name.viewGdiDeviceName) == 0) {
                    dup = TRUE;
                    break;
                }
            }
            if (dup) continue;

            HubMonitorInfo *mi = &out[found];
            ZeroMemory(mi, sizeof(*mi));
            wcsncpy(mi->gdi_name, src_name.viewGdiDeviceName, 31);
            mi->is_internal = (paths[i].targetInfo.outputTechnology == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL ||
                               paths[i].targetInfo.outputTechnology == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED);

            ZeroMemory(&tgt_name, sizeof(tgt_name));
            tgt_name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            tgt_name.header.size = sizeof(tgt_name);
            tgt_name.header.adapterId = paths[i].targetInfo.adapterId;
            tgt_name.header.id = paths[i].targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&tgt_name.header) == ERROR_SUCCESS &&
                tgt_name.monitorFriendlyDeviceName[0]) {
                wcsncpy(mi->friendly, tgt_name.monitorFriendlyDeviceName, 63);
            } else if (mi->is_internal) {
                wcsncpy(mi->friendly, dp_tr(L"Internal Display", L"Layar Internal"), 63);
            } else {
                swprintf(mi->friendly, 64, L"%s %d",
                         dp_tr(L"External Display", L"Layar Eksternal"), found + 1);
            }

            dp_probe_refresh_rates(mi->gdi_name, mi);
            found++;
        }
    }

    free(paths);
    free(modes);
    return found;
}

BOOL display_get_target_monitor(HubMonitorInfo *out) {
    HubMonitorInfo mons[HUB_MAX_MONITORS];
    int n, i;
    if (!out) return FALSE;
    ZeroMemory(out, sizeof(*out));
    n = display_get_monitors(mons, HUB_MAX_MONITORS);
    if (n <= 0) return FALSE;

    if (g_dp.cfg && g_dp.cfg->target_monitor[0]) {
        for (i = 0; i < n; i++) {
            if (_wcsicmp(mons[i].gdi_name, g_dp.cfg->target_monitor) == 0) {
                *out = mons[i];
                return TRUE;
            }
        }
        /* Configured target monitor is currently inactive (e.g. Second Screen Only): safely skip */
        return FALSE;
    }

    /* Default: internal panel ONLY */
    for (i = 0; i < n; i++) {
        if (mons[i].is_internal) {
            *out = mons[i];
            return TRUE;
        }
    }
    /* No internal panel active (e.g. lid closed / external-only): safely skip */
    return FALSE;
}

void display_set_target_monitor(const WCHAR *gdi_name) {
    if (!g_dp.cfg) return;
    /* Restore dimmer on old target before switching */
    display_restore_dimmer();
    if (gdi_name && gdi_name[0]) {
        wcsncpy(g_dp.cfg->target_monitor, gdi_name, 31);
        g_dp.cfg->target_monitor[31] = L'\0';
    } else {
        g_dp.cfg->target_monitor[0] = L'\0';
    }
    g_dp.manual_override = FALSE;
    if (g_dp.cfg->dimmer_enabled && g_dp.cfg->dimmer_pct > 0) {
        display_apply_dimmer();
    }
    hub_notify_config_changed();
    display_request_refresh_eval();
}

/* ---------- Extra Dimmer (Gamma primary + Overlay fallback) ---------- */

static LRESULT CALLBACK dp_overlay_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wp, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
        return 1;
    }
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATEANDEAT;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void dp_destroy_overlay(void) {
    if (g_dp.overlay_hwnd) {
        DestroyWindow(g_dp.overlay_hwnd);
        g_dp.overlay_hwnd = NULL;
    }
    g_dp.using_overlay = FALSE;
}

static void dp_show_overlay(const RECT *rc, BYTE alpha) {
    int w, h;
    if (!rc || alpha == 0) {
        dp_destroy_overlay();
        return;
    }
    if (!g_dp.overlay_class_reg) {
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = dp_overlay_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        wc.lpszClassName = DP_OVERLAY_CLASS;
        if (RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            g_dp.overlay_class_reg = TRUE;
        }
    }
    w = rc->right - rc->left;
    h = rc->bottom - rc->top;
    if (w <= 0 || h <= 0) return;

    if (!g_dp.overlay_hwnd) {
        g_dp.overlay_hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            DP_OVERLAY_CLASS, L"", WS_POPUP | WS_DISABLED,
            rc->left, rc->top, w, h, NULL, NULL, GetModuleHandleW(NULL), NULL);
    }
    if (!g_dp.overlay_hwnd) return;

    SetLayeredWindowAttributes(g_dp.overlay_hwnd, 0, alpha, LWA_ALPHA);
    SetWindowPos(g_dp.overlay_hwnd, HWND_TOPMOST, rc->left, rc->top, w, h,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    g_dp.using_overlay = TRUE;
}

static void dp_build_identity_ramp(WORD ramp[3][256]) {
    int i;
    for (i = 0; i < 256; i++) {
        WORD v = (WORD)(i * 257);
        ramp[0][i] = v;
        ramp[1][i] = v;
        ramp[2][i] = v;
    }
}

static BOOL dp_try_apply_gamma(HDC hdc, double scale) {
    WORD ramp[3][256];
    int i, c;
    for (c = 0; c < 3; c++) {
        for (i = 0; i < 256; i++) {
            double val = (double)g_dp.orig_gamma[c][i] * scale;
            if (val < 0.0) val = 0.0;
            if (val > 65535.0) val = 65535.0;
            ramp[c][i] = (WORD)(val + 0.5);
        }
    }

    if (SetDeviceGammaRamp(hdc, ramp)) {
        WORD check[3][256];
        ZeroMemory(check, sizeof(check));
        if (GetDeviceGammaRamp(hdc, check)) {
            int diff = abs((int)check[0][255] - (int)ramp[0][255]);
            return (diff <= 1024);
        }
        return TRUE;
    }
    return FALSE;
}

void display_restore_dimmer(void) {
    dp_destroy_overlay();
    if (g_dp.orig_gamma_valid && g_dp.orig_gamma_dev[0]) {
        HDC hdc = CreateDCW(L"DISPLAY", g_dp.orig_gamma_dev, NULL, NULL);
        if (hdc) {
            SetDeviceGammaRamp(hdc, g_dp.orig_gamma);
            DeleteDC(hdc);
        }
        g_dp.orig_gamma_valid = FALSE;
        g_dp.orig_gamma_dev[0] = L'\0';
    }
}

void display_apply_dimmer(void) {
    HubMonitorInfo mi;
    int pct;
    double target_scale;
    HDC hdc;
    BOOL gamma_full_ok = FALSE;
    BOOL gamma_hybrid_ok = FALSE;
    BYTE overlay_alpha = 0;

    if (!g_dp.cfg || g_dp.shutting_down) return;
    pct = hub_clamp_int(g_dp.cfg->dimmer_pct, 0, 80);

    if (!g_dp.cfg->dimmer_enabled || pct <= 0) {
        display_restore_dimmer();
        return;
    }

    if (!display_get_target_monitor(&mi)) {
        dp_destroy_overlay();
        return;
    }

    target_scale = 1.0 - ((double)pct / 100.0);
    if (target_scale < 0.20) target_scale = 0.20;

    /* Hybrid dimming: pure hardware gamma first, then max safe gamma (0.52) + minimal overlay */
    hdc = CreateDCW(L"DISPLAY", mi.gdi_name, NULL, NULL);
    if (hdc) {
        if (!g_dp.orig_gamma_valid || _wcsicmp(g_dp.orig_gamma_dev, mi.gdi_name) != 0) {
            if (g_dp.orig_gamma_valid) {
                HDC old_dc = CreateDCW(L"DISPLAY", g_dp.orig_gamma_dev, NULL, NULL);
                if (old_dc) {
                    SetDeviceGammaRamp(old_dc, g_dp.orig_gamma);
                    DeleteDC(old_dc);
                }
            }
            if (!GetDeviceGammaRamp(hdc, g_dp.orig_gamma)) {
                dp_build_identity_ramp(g_dp.orig_gamma);
            }
            wcsncpy(g_dp.orig_gamma_dev, mi.gdi_name, 31);
            g_dp.orig_gamma_dev[31] = L'\0';
            g_dp.orig_gamma_valid = TRUE;
        }

        if (dp_try_apply_gamma(hdc, target_scale)) {
            gamma_full_ok = TRUE;
        } else if (target_scale < 0.52 && dp_try_apply_gamma(hdc, 0.52)) {
            int a = (int)((1.0 - (target_scale / 0.52)) * 255.0 + 0.5);
            overlay_alpha = (BYTE)hub_clamp_int(a, 0, 190);
            gamma_hybrid_ok = TRUE;
        } else {
            /* Even max safe hardware gamma failed: restore original ramp before full overlay fallback */
            SetDeviceGammaRamp(hdc, g_dp.orig_gamma);
        }
        DeleteDC(hdc);
    }

    if (gamma_full_ok) {
        dp_destroy_overlay();
    } else if (gamma_hybrid_ok) {
        dp_show_overlay(&mi.rect, overlay_alpha);
    } else {
        overlay_alpha = (BYTE)hub_clamp_int((pct * 255 + 50) / 100, 0, 215);
        dp_show_overlay(&mi.rect, overlay_alpha);
    }
}

void display_set_dimmer_enabled(BOOL enabled) {
    if (!g_dp.cfg) return;
    g_dp.cfg->dimmer_enabled = enabled ? 1 : 0;
    if (enabled && g_dp.cfg->dimmer_pct == 0) {
        g_dp.cfg->dimmer_pct = 25;
    }
    display_apply_dimmer();
    hub_notify_config_changed();
    hub_show_dimmer_osd(g_dp.cfg->dimmer_enabled != 0, g_dp.cfg->dimmer_pct);
}

void display_adjust_dimmer(int delta_pct) {
    int np;
    if (!g_dp.cfg) return;
    np = hub_clamp_int(g_dp.cfg->dimmer_pct + delta_pct, 0, 80);
    g_dp.cfg->dimmer_pct = np;
    if (np > 0 && !g_dp.cfg->dimmer_enabled) {
        g_dp.cfg->dimmer_enabled = 1;
    } else if (np == 0) {
        g_dp.cfg->dimmer_enabled = 0;
    }
    display_apply_dimmer();
    hub_notify_config_changed();
    hub_show_dimmer_osd(g_dp.cfg->dimmer_enabled != 0, g_dp.cfg->dimmer_pct);
}

BOOL display_dimmer_using_overlay(void) {
    return g_dp.using_overlay;
}

const WCHAR *display_dimmer_backend_name(void) {
    return g_dp.using_overlay ? L"Overlay" : L"Gamma";
}

/* ---------- Smart Refresh Rate (60 Hz <-> 144 Hz) ---------- */

static BOOL dp_set_monitor_hz(const HubMonitorInfo *mi, DWORD target_hz, BOOL persist) {
    DEVMODEW dm;
    DWORD flags;
    LONG rc;

    if (!mi || !mi->gdi_name[0] || target_hz == 0) return FALSE;
    if (g_dp.shutting_down) return FALSE;

    ZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsW(mi->gdi_name, ENUM_CURRENT_SETTINGS, &dm)) return FALSE;
    if (dm.dmDisplayFrequency == target_hz) return TRUE; /* Skip redundant mode switch */

    dm.dmDisplayFrequency = target_hz;
    dm.dmFields = DM_DISPLAYFREQUENCY;
    flags = persist ? CDS_UPDATEREGISTRY : 0;

    rc = ChangeDisplaySettingsExW(mi->gdi_name, &dm, NULL, flags, NULL);
    if (rc == DISP_CHANGE_SUCCESSFUL) {
        hub_show_hz_osd(target_hz);
        return TRUE;
    }
    return FALSE;
}

DWORD display_get_current_hz(void) {
    HubMonitorInfo mi;
    if (!display_get_target_monitor(&mi)) return 0;
    return mi.cur_hz;
}

void display_toggle_refresh_rate(void) {
    HubMonitorInfo mi;
    DWORD next_hz;
    BOOL persist;
    if (g_dp.shutting_down || g_dp.session_locked) return;
    if (!display_get_target_monitor(&mi)) return;
    if (mi.high_hz <= mi.low_hz) return;

    if (mi.cur_hz > mi.low_hz + 5) {
        next_hz = mi.low_hz;
        persist = (g_dp.cfg && g_dp.cfg->default_60hz) ? TRUE : FALSE;
    } else {
        next_hz = mi.high_hz;
        persist = FALSE; /* Temporary high-Hz session */
    }
    g_dp.manual_override = TRUE;
    dp_set_monitor_hz(&mi, next_hz, persist);
}

void display_clear_manual_override(void) {
    g_dp.manual_override = FALSE;
}

BOOL display_is_manual_override(void) {
    return g_dp.manual_override;
}

/* ---------- Anti-Cheat Safe Whitelist Polling ---------- */

typedef struct DpWinMatchCtx {
    BOOL  matched;
    WCHAR matched_name[HUB_MAX_APPNAME];
} DpWinMatchCtx;

static BOOL dp_matches_whitelist_window(const WCHAR *exe_lower, const WCHAR *title, WCHAR out_name[HUB_MAX_APPNAME]) {
    int i;
    if (!g_dp.cfg || !exe_lower || !exe_lower[0]) return FALSE;
    for (i = 0; i < g_dp.cfg->whitelist_count; i++) {
        const HubWhitelistEntry *e = &g_dp.cfg->whitelist[i];
        if (!e->exe_name[0]) continue;
        if (wcscmp(exe_lower, e->exe_name) == 0) {
            /* Special Minecraft rule: javaw.exe matches ONLY when title contains "Minecraft" */
            if (wcscmp(exe_lower, L"javaw.exe") == 0) {
                if (!dp_contains_ci(title, L"Minecraft")) continue;
            }
            if (out_name) {
                wcsncpy(out_name, e->display_name, HUB_MAX_APPNAME - 1);
                out_name[HUB_MAX_APPNAME - 1] = L'\0';
            }
            return TRUE;
        }
    }
    /* Minecraft Bedrock fallback if user whitelisted minecraft.windows */
    if (wcsstr(exe_lower, L"minecraft.windows") != NULL) {
        for (i = 0; i < g_dp.cfg->whitelist_count; i++) {
            if (wcsstr(g_dp.cfg->whitelist[i].exe_name, L"minecraft.windows") != NULL) {
                if (out_name) {
                    wcsncpy(out_name, g_dp.cfg->whitelist[i].display_name, HUB_MAX_APPNAME - 1);
                    out_name[HUB_MAX_APPNAME - 1] = L'\0';
                }
                return TRUE;
            }
        }
    }
    return FALSE;
}

static BOOL CALLBACK dp_enum_match_cb(HWND hwnd, LPARAM lp) {
    DpWinMatchCtx *ctx = (DpWinMatchCtx *)lp;
    DWORD pid = 0;
    WCHAR path[MAX_PATH];
    WCHAR exe_low[HUB_MAX_APPNAME];
    WCHAR title[256];

    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
    if (GetWindowTextW(hwnd, title, 256) <= 0) return TRUE;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!dp_query_process_exe(pid, path)) return TRUE;
    dp_extract_exe_lower(path, exe_low);

    if (dp_matches_whitelist_window(exe_low, title, ctx->matched_name)) {
        ctx->matched = TRUE;
        return FALSE;
    }
    return TRUE;
}

BOOL display_power_is_whitelisted_app_active(WCHAR *out_name, size_t cap) {
    DpWinMatchCtx ctx;
    ZeroMemory(&ctx, sizeof(ctx));
    if (!g_dp.cfg || g_dp.cfg->whitelist_count <= 0) return FALSE;
    EnumWindows(dp_enum_match_cb, (LPARAM)&ctx);
    if (ctx.matched && out_name && cap > 0) {
        wcsncpy(out_name, ctx.matched_name, cap - 1);
        out_name[cap - 1] = L'\0';
    }
    return ctx.matched;
}

void display_request_refresh_eval(void) {
    HubMonitorInfo mi;
    ULONGLONG now = GetTickCount64();
    BOOL on_ac, wl_active, want_high;
    DWORD target_hz;
    BOOL persist;

    if (!g_dp.cfg || g_dp.shutting_down || g_dp.session_locked) return;
    if (g_dp.manual_override) return;
    if (now < g_dp.unlock_settle_until || now < g_dp.ac_debounce_until) return;
    if (!g_dp.cfg->default_60hz && g_dp.cfg->whitelist_count <= 0) return;

    if (!display_get_target_monitor(&mi)) return;
    if (mi.high_hz <= mi.low_hz) return;

    on_ac = display_power_is_on_ac();
    wl_active = display_power_is_whitelisted_app_active(NULL, 0);
    want_high = wl_active && (!g_dp.cfg->auto_144_ac_only || on_ac);

    if (want_high) {
        target_hz = mi.high_hz;
        persist = FALSE; /* Temporary 144Hz session */
    } else if (g_dp.cfg->default_60hz) {
        target_hz = mi.low_hz;
        persist = TRUE;  /* Default 60Hz persisted */
    } else {
        return;
    }

    if (mi.cur_hz != target_hz) {
        dp_set_monitor_hz(&mi, target_hz, persist);
    }
}

/* ---------- Smart Power & Battery Alerts ---------- */

static int dp_read_windows_low_batt_threshold(void) {
    GUID *scheme = NULL;
    ULONG type = 0;
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (PowerGetActiveScheme(NULL, &scheme) == ERROR_SUCCESS && scheme) {
        LONG rc = PowerReadDCValue(NULL, scheme, &DP_GUID_SUBGROUP_BATTERY, &DP_GUID_BATTERY_LOW_LEVEL,
                                   &type, (PUCHAR)&val, &sz);
        LocalFree(scheme);
        /* cppcheck-suppress knownConditionTrueFalse */
        if (rc == ERROR_SUCCESS && type == REG_DWORD && val >= 1 && val <= 99) {
            return (int)val;
        }
    }
    return (g_dp.cfg && g_dp.cfg->low_batt_fallback >= 1 && g_dp.cfg->low_batt_fallback <= 50)
               ? g_dp.cfg->low_batt_fallback : 10;
}

int display_power_get_battery_threshold(void) {
    if (g_dp.cached_low_thresh <= 0) {
        g_dp.cached_low_thresh = dp_read_windows_low_batt_threshold();
    }
    return g_dp.cached_low_thresh;
}

BOOL display_power_is_low_batt_off(void) {
    return g_dp.low_batt_off;
}

BOOL display_power_is_on_ac(void) {
    SYSTEM_POWER_STATUS sps;
    if (!GetSystemPowerStatus(&sps)) return TRUE;
    return (sps.ACLineStatus == 1);
}

int display_power_get_battery_pct(void) {
    SYSTEM_POWER_STATUS sps;
    if (!GetSystemPowerStatus(&sps)) return -1;
    if (sps.BatteryLifePercent == 255) return -1;
    return (int)sps.BatteryLifePercent;
}

BOOL display_power_is_shutting_down(void) {
    return g_dp.shutting_down;
}

static void dp_poll_power(void) {
    SYSTEM_POWER_STATUS sps;
    int pct, thresh;
    BOOL on_ac, charging;

    if (!g_dp.cfg || g_dp.shutting_down) return;
    if (!GetSystemPowerStatus(&sps)) return;

    g_dp.cached_low_thresh = dp_read_windows_low_batt_threshold();
    thresh = g_dp.cached_low_thresh;
    on_ac = (sps.ACLineStatus == 1);
    pct = (sps.BatteryLifePercent <= 100) ? (int)sps.BatteryLifePercent : -1;
    charging = ((sps.BatteryFlag & BATTERY_FLAG_CHARGING) != 0);

    if (g_dp.last_ac_status != -1 && g_dp.last_ac_status != (int)sps.ACLineStatus) {
        g_dp.ac_debounce_until = GetTickCount64() + HUB_AC_DEBOUNCE_MS;
        if (g_dp.hwnd) SetTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE, (UINT)HUB_AC_DEBOUNCE_MS + 100, NULL);
        if (!on_ac) g_dp.full_alert_fired = FALSE;
    }
    g_dp.last_ac_status = (int)sps.ACLineStatus;

    /* Priority 1 (ALWAYS WINS): Low Battery Auto-OFF */
    if (g_dp.cfg->low_batt_auto_off && !on_ac && pct >= 0 && pct <= thresh) {
        if (!g_dp.low_batt_off) {
            g_dp.low_batt_off = TRUE;
            hub_enter_low_batt_off();
        }
        g_dp.last_charging = charging;
        return;
    }
    if (g_dp.low_batt_off && (on_ac || (pct >= 0 && pct > thresh + 2))) {
        g_dp.low_batt_off = FALSE;
        hub_exit_low_batt_off();
    }

    /* Priority 2: Smart Charging Full Green Blink (charging active -> inactive on AC at limit) */
    if (g_dp.cfg->full_green_blink && on_ac && g_dp.last_charging && !charging && !g_dp.full_alert_fired) {
        if ((pct >= 78 && pct <= 82) || pct >= 98) {
            g_dp.full_alert_fired = TRUE;
            hub_trigger_rgb_alert(HUB_ALERT_FULL_GREEN);
        }
    }
    g_dp.last_charging = charging;
}

/* ---------- On-Demand 4-Source App Picker Dialog ---------- */

typedef struct DpPickerItem {
    WCHAR display_name[HUB_MAX_APPNAME];
    WCHAR exe_name[HUB_MAX_APPNAME];
    WCHAR exe_path[MAX_PATH];
    WCHAR source[24];
    HICON icon;
} DpPickerItem;

typedef struct DpPickerCtx {
    DpPickerItem *items;
    int           count;
    int           cap;
    HWND          hwnd;
    HWND          hList;
    HWND          hBtnBrowse;
    HWND          hBtnAdd;
    HWND          hBtnCancel;
    HIMAGELIST    hImgList;
    HFONT         hFont;
    HFONT         hFontBold;
    HANDLE        hMemFontReg;
    HANDLE        hMemFontSemi;
    HBRUSH        hBgBrush;
    HBRUSH        hCardBrush;
    HubPalette    pal;
    BOOL          accepted;
    HubWhitelistEntry *out_entry;
} DpPickerCtx;

static void dp_picker_add_item(DpPickerCtx *ctx, const WCHAR *exe_path, const WCHAR *display_override, const WCHAR *src) {
    WCHAR exe_low[HUB_MAX_APPNAME];
    WCHAR disp[HUB_MAX_APPNAME];
    int i;
    SHFILEINFOW sfi;

    if (!ctx || !dp_is_valid_exe_file(exe_path)) return;
    dp_extract_exe_lower(exe_path, exe_low);
    if (dp_is_helper_exe(exe_low)) return;

    /* Deduplicate by lowercase exe name */
    for (i = 0; i < ctx->count; i++) {
        if (wcscmp(ctx->items[i].exe_name, exe_low) == 0) return;
    }

    if (ctx->count >= ctx->cap || ctx->count >= DP_MAX_PICKER_ITEMS) return;

    if (display_override && display_override[0]) {
        wcsncpy(disp, display_override, HUB_MAX_APPNAME - 1);
        disp[HUB_MAX_APPNAME - 1] = L'\0';
    } else {
        dp_clean_display_name(exe_path, disp);
    }

    DpPickerItem *it = &ctx->items[ctx->count++];
    ZeroMemory(it, sizeof(*it));
    wcsncpy(it->exe_path, exe_path, MAX_PATH - 1);
    wcsncpy(it->exe_name, exe_low, HUB_MAX_APPNAME - 1);
    wcsncpy(it->display_name, disp, HUB_MAX_APPNAME - 1);
    wcsncpy(it->source, src ? src : L"", 23);

    ZeroMemory(&sfi, sizeof(sfi));
    if (SHGetFileInfoW(exe_path, 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_SMALLICON)) {
        it->icon = sfi.hIcon;
    }
}

static BOOL CALLBACK dp_picker_enum_running(HWND hwnd, LPARAM lp) {
    DpPickerCtx *ctx = (DpPickerCtx *)lp;
    DWORD pid = 0;
    WCHAR title[256];
    WCHAR path[MAX_PATH];
    WCHAR exe_low[HUB_MAX_APPNAME];
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindowTextW(hwnd, title, 256) <= 0) return TRUE;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!dp_query_process_exe(pid, path)) return TRUE;
    dp_extract_exe_lower(path, exe_low);
    if (wcscmp(exe_low, L"javaw.exe") == 0 && dp_contains_ci(title, L"Minecraft")) {
        dp_picker_add_item(ctx, path, L"Minecraft (Java)", dp_tr(L"Running", L"Berjalan"));
    } else {
        dp_picker_add_item(ctx, path, NULL, dp_tr(L"Running", L"Berjalan"));
    }
    return TRUE;
}

static void dp_resolve_lnk_and_add(DpPickerCtx *ctx, const WCHAR *lnk_path, const WCHAR *src) {
    IShellLinkW *psl = NULL;
    IPersistFile *ppf = NULL;
    WCHAR disp[HUB_MAX_APPNAME];
    if (FAILED(CoCreateInstance(&DP_CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                &DP_IID_IShellLinkW, (void **)&psl)) || !psl) {
        return;
    }
    if (SUCCEEDED(IShellLinkW_QueryInterface(psl, &DP_IID_IPersistFile, (void **)&ppf)) && ppf) {
        if (SUCCEEDED(IPersistFile_Load(ppf, lnk_path, STGM_READ))) {
            WCHAR target[MAX_PATH];
            target[0] = L'\0';
            if (SUCCEEDED(IShellLinkW_GetPath(psl, target, MAX_PATH, NULL, 0)) && dp_is_valid_exe_file(target)) {
                dp_clean_display_name(lnk_path, disp);
                dp_picker_add_item(ctx, target, disp, src);
            }
        }
        IPersistFile_Release(ppf);
    }
    IShellLinkW_Release(psl);
}

static void dp_scan_shortcuts_dir(DpPickerCtx *ctx, const WCHAR *dir, int depth, const WCHAR *src) {
    WCHAR pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE hf;
    if (depth > 3 || ctx->count >= DP_MAX_PICKER_ITEMS) return;
    swprintf(pat, MAX_PATH, L"%s\\*", dir);
    hf = FindFirstFileW(pat, &fd);
    if (hf == INVALID_HANDLE_VALUE) return;
    do {
        WCHAR full[MAX_PATH];
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        swprintf(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            dp_scan_shortcuts_dir(ctx, full, depth + 1, src);
        } else if (_wcsicmp(PathFindExtensionW(fd.cFileName), L".lnk") == 0) {
            dp_resolve_lnk_and_add(ctx, full, src);
        }
    } while (FindNextFileW(hf, &fd) && ctx->count < DP_MAX_PICKER_ITEMS);
    FindClose(hf);
}

static void dp_find_largest_exe(const WCHAR *dir, int depth, WCHAR best_path[MAX_PATH], ULONGLONG *best_sz) {
    WCHAR pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE hf;
    if (depth > 3) return;
    swprintf(pat, MAX_PATH, L"%s\\*", dir);
    hf = FindFirstFileW(pat, &fd);
    if (hf == INVALID_HANDLE_VALUE) return;
    do {
        WCHAR full[MAX_PATH];
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        swprintf(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            dp_find_largest_exe(full, depth + 1, best_path, best_sz);
        } else if (_wcsicmp(PathFindExtensionW(fd.cFileName), L".exe") == 0) {
            WCHAR low[HUB_MAX_APPNAME];
            dp_extract_exe_lower(full, low);
            if (!dp_is_helper_exe(low)) {
                ULONGLONG sz = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                if (sz > *best_sz) {
                    *best_sz = sz;
                    wcsncpy(best_path, full, MAX_PATH - 1);
                    best_path[MAX_PATH - 1] = L'\0';
                }
            }
        }
    } while (FindNextFileW(hf, &fd));
    FindClose(hf);
}

static char *dp_read_file_utf8(const WCHAR *path, DWORD max_bytes) {
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD sz, rd = 0;
    char *buf;
    if (hf == INVALID_HANDLE_VALUE) return NULL;
    sz = GetFileSize(hf, NULL);
    if (sz == INVALID_FILE_SIZE || sz == 0 || sz > max_bytes) {
        CloseHandle(hf);
        return NULL;
    }
    buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        CloseHandle(hf);
        return NULL;
    }
    if (!ReadFile(hf, buf, sz, &rd, NULL)) {
        free(buf);
        CloseHandle(hf);
        return NULL;
    }
    buf[rd] = '\0';
    CloseHandle(hf);
    return buf;
}

static BOOL dp_vdf_extract_value(const char *line, const char *key, WCHAR out[MAX_PATH]) {
    const char *p = strstr(line, key);
    const char *q1, *q2;
    char val[MAX_PATH];
    size_t i = 0;
    if (!p) return FALSE;
    p += strlen(key);
    q1 = strchr(p, '"');
    if (!q1) return FALSE;
    q1++;
    q2 = strchr(q1, '"');
    if (!q2) return FALSE;
    while (q1 < q2 && i + 1 < MAX_PATH) {
        if (*q1 == '\\' && q1 + 1 < q2 && *(q1 + 1) == '\\') {
            val[i++] = '\\';
            q1 += 2;
        } else {
            val[i++] = *q1++;
        }
    }
    val[i] = '\0';
    MultiByteToWideChar(CP_UTF8, 0, val, -1, out, MAX_PATH);
    return out[0] != L'\0';
}

static void dp_scan_steam_common(DpPickerCtx *ctx, const WCHAR *steam_lib) {
    WCHAR steamapps[MAX_PATH], pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE hf;
    swprintf(steamapps, MAX_PATH, L"%s\\steamapps", steam_lib);
    swprintf(pat, MAX_PATH, L"%s\\appmanifest_*.acf", steamapps);
    hf = FindFirstFileW(pat, &fd);
    if (hf == INVALID_HANDLE_VALUE) return;
    do {
        WCHAR acf[MAX_PATH], game_name[MAX_PATH], installdir[MAX_PATH];
        char *txt;
        swprintf(acf, MAX_PATH, L"%s\\%s", steamapps, fd.cFileName);
        txt = dp_read_file_utf8(acf, 65536);
        if (!txt) continue;
        game_name[0] = L'\0';
        installdir[0] = L'\0';
        dp_vdf_extract_value(txt, "\"name\"", game_name);
        dp_vdf_extract_value(txt, "\"installdir\"", installdir);
        free(txt);
        if (installdir[0]) {
            WCHAR gdir[MAX_PATH], best_exe[MAX_PATH];
            ULONGLONG best_sz = 0;
            swprintf(gdir, MAX_PATH, L"%s\\common\\%s", steamapps, installdir);
            best_exe[0] = L'\0';
            dp_find_largest_exe(gdir, 0, best_exe, &best_sz);
            if (best_exe[0]) {
                dp_picker_add_item(ctx, best_exe, game_name[0] ? game_name : installdir, L"Steam");
            }
        }
    } while (FindNextFileW(hf, &fd) && ctx->count < DP_MAX_PICKER_ITEMS);
    FindClose(hf);
}

static void dp_scan_steam(DpPickerCtx *ctx) {
    HKEY hk = NULL;
    WCHAR steam_path[MAX_PATH];
    DWORD sz = sizeof(steam_path), type = 0;
    WCHAR vdf[MAX_PATH];
    char *txt;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_READ, &hk) != ERROR_SUCCESS) return;
    steam_path[0] = L'\0';
    if (RegQueryValueExW(hk, L"SteamPath", NULL, &type, (LPBYTE)steam_path, &sz) == ERROR_SUCCESS && steam_path[0]) {
        for (WCHAR *p = steam_path; *p; p++) if (*p == L'/') *p = L'\\';
        dp_scan_steam_common(ctx, steam_path);
        swprintf(vdf, MAX_PATH, L"%s\\steamapps\\libraryfolders.vdf", steam_path);
        txt = dp_read_file_utf8(vdf, 131072);
        if (txt) {
            const char *cur = txt;
            while ((cur = strstr(cur, "\"path\"")) != NULL) {
                WCHAR lib[MAX_PATH];
                if (dp_vdf_extract_value(cur, "\"path\"", lib) && _wcsicmp(lib, steam_path) != 0) {
                    dp_scan_steam_common(ctx, lib);
                }
                cur += 6;
            }
            free(txt);
        }
    }
    RegCloseKey(hk);
}

static void dp_picker_populate(DpPickerCtx *ctx) {
    WCHAR dir[MAX_PATH];
    int i;
    /* Source 1: Running apps */
    EnumWindows(dp_picker_enum_running, (LPARAM)ctx);
    /* Source 2: Steam Library */
    dp_scan_steam(ctx);
    /* Source 3: Installed shortcuts (Start Menu + Desktop) */
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_PROGRAMS, NULL, SHGFP_TYPE_CURRENT, dir))) {
        dp_scan_shortcuts_dir(ctx, dir, 0, dp_tr(L"Installed", L"Terpasang"));
    }
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, SHGFP_TYPE_CURRENT, dir))) {
        dp_scan_shortcuts_dir(ctx, dir, 0, dp_tr(L"Installed", L"Terpasang"));
    }
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, dir))) {
        dp_scan_shortcuts_dir(ctx, dir, 0, L"Desktop");
    }

    ctx->hImgList = ImageList_Create(dp_scale(16), dp_scale(16), ILC_COLOR32 | ILC_MASK, ctx->count + 1, 8);
    ListView_SetImageList(ctx->hList, ctx->hImgList, LVSIL_SMALL);

    for (i = 0; i < ctx->count; i++) {
        LVITEMW lvi;
        int img_idx = -1;
        if (ctx->items[i].icon && ctx->hImgList) {
            img_idx = ImageList_AddIcon(ctx->hImgList, ctx->items[i].icon);
        }
        ZeroMemory(&lvi, sizeof(lvi));
        lvi.mask = LVIF_TEXT | LVIF_PARAM | (img_idx >= 0 ? LVIF_IMAGE : 0);
        lvi.iItem = i;
        lvi.pszText = ctx->items[i].display_name;
        lvi.iImage = img_idx;
        lvi.lParam = i;
        ListView_InsertItem(ctx->hList, &lvi);
        ListView_SetItemText(ctx->hList, i, 1, ctx->items[i].source);
    }
    if (ctx->count > 0) {
        ListView_SetItemState(ctx->hList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
}

static LRESULT CALLBACK dp_picker_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DpPickerCtx *ctx = (DpPickerCtx *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        LVCOLUMNW col;
        ctx = (DpPickerCtx *)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)ctx);
        ctx->hwnd = hwnd;

        ctx->hList = CreateWindowExW(
            0, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOCOLUMNHEADER,
            dp_scale(16), dp_scale(48), dp_scale(368), dp_scale(286),
            hwnd, (HMENU)1001, GetModuleHandleW(NULL), NULL);
        ListView_SetExtendedListViewStyle(ctx->hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        ListView_SetBkColor(ctx->hList, ctx->pal.card);
        ListView_SetTextBkColor(ctx->hList, ctx->pal.card);
        ListView_SetTextColor(ctx->hList, ctx->pal.text);
        SendMessageW(ctx->hList, WM_SETFONT, (WPARAM)ctx->hFont, TRUE);

        ZeroMemory(&col, sizeof(col));
        col.mask = LVCF_WIDTH;
        col.cx = dp_scale(260);
        ListView_InsertColumn(ctx->hList, 0, &col);
        col.cx = dp_scale(88);
        ListView_InsertColumn(ctx->hList, 1, &col);

        ctx->hBtnBrowse = CreateWindowExW(0, L"BUTTON", dp_tr(L"Browse...", L"Pilih..."),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            dp_scale(16), dp_scale(346), dp_scale(92), dp_scale(30),
            hwnd, (HMENU)1002, GetModuleHandleW(NULL), NULL);
        ctx->hBtnCancel = CreateWindowExW(0, L"BUTTON", dp_tr(L"Cancel", L"Batal"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            dp_scale(204), dp_scale(346), dp_scale(86), dp_scale(30),
            hwnd, (HMENU)1003, GetModuleHandleW(NULL), NULL);
        ctx->hBtnAdd = CreateWindowExW(0, L"BUTTON", dp_tr(L"Add", L"Tambah"),
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            dp_scale(298), dp_scale(346), dp_scale(86), dp_scale(30),
            hwnd, (HMENU)1004, GetModuleHandleW(NULL), NULL);
        SendMessageW(ctx->hBtnBrowse, WM_SETFONT, (WPARAM)ctx->hFont, TRUE);
        SendMessageW(ctx->hBtnCancel, WM_SETFONT, (WPARAM)ctx->hFont, TRUE);
        SendMessageW(ctx->hBtnAdd, WM_SETFONT, (WPARAM)ctx->hFontBold, TRUE);

        dp_picker_populate(ctx);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT cr, tr;
        GetClientRect(hwnd, &cr);
        FillRect(hdc, &cr, ctx->hBgBrush);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, ctx->pal.muted);
        SelectObject(hdc, ctx->hFont);
        tr = (RECT){ dp_scale(16), dp_scale(14), cr.right - dp_scale(16), dp_scale(40) };
        DrawTextW(hdc, dp_tr(L"Select a game or app to run at high refresh rate",
                             L"Pilih gim atau aplikasi untuk laju penyegaran tinggi"),
                  -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_NOTIFY:
        if (((NMHDR *)lp)->idFrom == 1001 && ((NMHDR *)lp)->code == NM_DBLCLK) {
            PostMessageW(hwnd, WM_COMMAND, 1004, 0);
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wp) == 1002) {
            /* Source 4: Manual Browse .exe */
            WCHAR file_buf[MAX_PATH];
            OPENFILENAMEW ofn;
            ZeroMemory(file_buf, sizeof(file_buf));
            ZeroMemory(&ofn, sizeof(ofn));
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"Applications (*.exe)\0*.exe\0";
            ofn.lpstrFile = file_buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn) && dp_is_valid_exe_file(file_buf)) {
                dp_extract_exe_lower(file_buf, ctx->out_entry->exe_name);
                dp_clean_display_name(file_buf, ctx->out_entry->display_name);
                wcsncpy(ctx->out_entry->icon_path, file_buf, MAX_PATH - 1);
                ctx->accepted = TRUE;
                DestroyWindow(hwnd);
            }
        } else if (LOWORD(wp) == 1003) {
            DestroyWindow(hwnd);
        } else if (LOWORD(wp) == 1004) {
            int sel = ListView_GetNextItem(ctx->hList, -1, LVNI_SELECTED);
            if (sel >= 0 && sel < ctx->count) {
                const DpPickerItem *it = &ctx->items[sel];
                wcsncpy(ctx->out_entry->exe_name, it->exe_name, HUB_MAX_APPNAME - 1);
                wcsncpy(ctx->out_entry->display_name, it->display_name, HUB_MAX_APPNAME - 1);
                wcsncpy(ctx->out_entry->icon_path, it->exe_path, MAX_PATH - 1);
                ctx->accepted = TRUE;
                DestroyWindow(hwnd);
            }
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

BOOL display_open_app_picker(HWND parent, HubWhitelistEntry *out_entry) {
    DpPickerCtx ctx;
    WNDCLASSEXW wc;
    RECT pr, wr;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    BOOL light = hub_is_light_theme();
    BOOL dark = !light;
    DWORD corner = DWMWCP_ROUND;
    HWND hwnd;
    MSG msg;
    int i;

    if (!out_entry) return FALSE;
    ZeroMemory(out_entry, sizeof(*out_entry));
    ZeroMemory(&ctx, sizeof(ctx));
    ctx.cap = DP_MAX_PICKER_ITEMS;
    ctx.items = (DpPickerItem *)calloc((size_t)ctx.cap, sizeof(DpPickerItem));
    if (!ctx.items) return FALSE;
    ctx.out_entry = out_entry;
    hub_get_palette(&ctx.pal);
    ctx.hBgBrush = CreateSolidBrush(ctx.pal.canvas);
    ctx.hCardBrush = CreateSolidBrush(ctx.pal.card);
    ctx.hFont = CreateFontW(-MulDiv(9, (int)hub_get_dpi(), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    ctx.hFontBold = CreateFontW(-MulDiv(9, (int)hub_get_dpi(), 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = dp_picker_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = DP_PICKER_CLASS;
    RegisterClassExW(&wc);

    wr = (RECT){ 0, 0, dp_scale(400), dp_scale(392) };
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    GetWindowRect(parent, &pr);

    hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, DP_PICKER_CLASS,
                           dp_tr(L"Add 144Hz App", L"Tambah Aplikasi 144Hz"),
                           style,
                           pr.left + ((pr.right - pr.left) - (wr.right - wr.left)) / 2,
                           pr.top + ((pr.bottom - pr.top) - (wr.bottom - wr.top)) / 2,
                           wr.right - wr.left, wr.bottom - wr.top,
                           parent, NULL, GetModuleHandleW(NULL), &ctx);
    if (hwnd) {
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        EnableWindow(parent, FALSE);
        ShowWindow(hwnd, SW_SHOWNORMAL);
        UpdateWindow(hwnd);
        while (GetMessageW(&msg, NULL, 0, 0) > 0) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                DestroyWindow(hwnd);
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        EnableWindow(parent, TRUE);
        SetForegroundWindow(parent);
    }

    /* Immediately free ALL picker icons, image lists, GDI brushes/fonts, and heap items */
    if (ctx.hImgList) ImageList_Destroy(ctx.hImgList);
    for (i = 0; i < ctx.count; i++) {
        if (ctx.items[i].icon) DestroyIcon(ctx.items[i].icon);
    }
    free(ctx.items);
    if (ctx.hBgBrush) DeleteObject(ctx.hBgBrush);
    if (ctx.hCardBrush) DeleteObject(ctx.hCardBrush);
    if (ctx.hFont) DeleteObject(ctx.hFont);
    if (ctx.hFontBold) DeleteObject(ctx.hFontBold);

    return ctx.accepted;
}

/* ---------- Lifecycle & Event Wiring ---------- */

void display_power_init(HWND hwnd, HubConfig *cfg) {
    SYSTEM_POWER_STATUS sps;
    ZeroMemory(&g_dp, sizeof(g_dp));
    g_dp.hwnd = hwnd;
    g_dp.cfg = cfg;
    g_dp.initialized = TRUE;
    g_dp.cached_low_thresh = dp_read_windows_low_batt_threshold();
    g_dp.last_ac_status = -1;

    if (GetSystemPowerStatus(&sps)) {
        g_dp.last_ac_status = (int)sps.ACLineStatus;
        g_dp.last_charging = ((sps.BatteryFlag & BATTERY_FLAG_CHARGING) != 0);
    }

    if (g_dp.cfg && g_dp.cfg->dimmer_enabled && g_dp.cfg->dimmer_pct > 0) {
        display_apply_dimmer();
    }

    if (hwnd) {
        SetTimer(hwnd, TIMER_DP_APP_POLL, HUB_POLL_APP_MS, NULL);
        SetTimer(hwnd, TIMER_DP_POWER_POLL, HUB_POWER_POLL_MS, NULL);
    }
    display_request_refresh_eval();
    dp_poll_power();
}

void display_power_shutdown(void) {
    g_dp.shutting_down = TRUE;
    if (g_dp.hwnd) {
        KillTimer(g_dp.hwnd, TIMER_DP_APP_POLL);
        KillTimer(g_dp.hwnd, TIMER_DP_POWER_POLL);
        KillTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE);
    }
    display_restore_dimmer();
    /* NEVER call ChangeDisplaySettingsExW during shutdown/exit */
    g_dp.initialized = FALSE;
}

void display_power_on_timer(UINT_PTR timer_id) {
    if (!g_dp.initialized || g_dp.shutting_down) return;
    if (timer_id == TIMER_DP_APP_POLL) {
        display_request_refresh_eval();
    } else if (timer_id == TIMER_DP_POWER_POLL) {
        dp_poll_power();
    } else if (timer_id == TIMER_DP_DEBOUNCE) {
        if (g_dp.hwnd) KillTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE);
        display_request_refresh_eval();
    }
}

void display_power_on_session_change(WPARAM wparam) {
    if (wparam == WTS_SESSION_LOCK) {
        g_dp.session_locked = TRUE;
    } else if (wparam == WTS_SESSION_UNLOCK) {
        g_dp.session_locked = FALSE;
        g_dp.unlock_settle_until = GetTickCount64() + HUB_UNLOCK_SETTLE_MS;
        if (g_dp.hwnd) {
            SetTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE, (UINT)HUB_UNLOCK_SETTLE_MS + 100, NULL);
        }
    }
}

void display_power_on_power_broadcast(WPARAM wparam, LPARAM lparam) {
    if (wparam == PBT_POWERSETTINGCHANGE && lparam != 0) {
        const POWERBROADCAST_SETTING *ps = (const POWERBROADCAST_SETTING *)lparam;
        if (IsEqualGUID(&ps->PowerSetting, &DP_GUID_POWER_SAVING_STATUS) && ps->DataLength >= sizeof(DWORD)) {
            DWORD saver_on = *(const DWORD *)ps->Data;
            if (saver_on && !g_dp.last_saver_on) {
                /* Strict Priority 1 guard: abort Yellow Blink if Low Battery Auto-OFF active or at threshold */
                int pct = display_power_get_battery_pct();
                BOOL on_ac = display_power_is_on_ac();
                int thresh = display_power_get_battery_threshold();
                if (!g_dp.low_batt_off && !(!on_ac && pct >= 0 && pct <= thresh) &&
                    g_dp.cfg && g_dp.cfg->saver_yellow_blink) {
                    hub_trigger_rgb_alert(HUB_ALERT_SAVER_YELLOW);
                }
            }
            g_dp.last_saver_on = (saver_on != 0);
        } else if (IsEqualGUID(&ps->PowerSetting, &DP_GUID_ACDC_POWER_SOURCE)) {
            g_dp.ac_debounce_until = GetTickCount64() + HUB_AC_DEBOUNCE_MS;
            if (g_dp.hwnd) SetTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE, (UINT)HUB_AC_DEBOUNCE_MS + 100, NULL);
            dp_poll_power();
        }
    }
}

void display_power_on_resume(void) {
    if (g_dp.shutting_down) return;
    if (g_dp.cfg && g_dp.cfg->dimmer_enabled && g_dp.cfg->dimmer_pct > 0) {
        display_apply_dimmer();
    }
    g_dp.unlock_settle_until = GetTickCount64() + HUB_UNLOCK_SETTLE_MS;
    if (g_dp.hwnd) SetTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE, (UINT)HUB_UNLOCK_SETTLE_MS + 100, NULL);
}

void display_power_on_query_endsession(void) {
    g_dp.shutting_down = TRUE;
    display_restore_dimmer();
}

void display_power_on_display_change(void) {
    if (g_dp.shutting_down) return;
    if (g_dp.cfg && g_dp.cfg->dimmer_enabled && g_dp.cfg->dimmer_pct > 0) {
        display_apply_dimmer();
    }
}
