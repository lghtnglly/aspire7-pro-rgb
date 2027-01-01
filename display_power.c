#include "hub.h"
#include <shobjidl.h>

/* Explicit GUID literals (avoids INITGUID / MinGW lib version mismatches) */
static const GUID DP_GUID_SUBGROUP_BATTERY = {
    0xE73A048D, 0xBF27, 0x4F12, { 0x97, 0x31, 0x8B, 0x20, 0x76, 0xE8, 0x89, 0x1F }
};
static const GUID DP_GUID_BATTERY_LOW_LEVEL = {
    0x8183BA9A, 0xE910, 0x48DA, { 0x87, 0x69, 0x14, 0xAE, 0x6D, 0xC1, 0x17, 0x0A }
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
    BOOL        high_hz_latched;

    /* Gamma dimmer (hardware ramp only) */
    BOOL        orig_gamma_valid;
    WCHAR       orig_gamma_dev[32];
    WORD        orig_gamma[3][256];

    /* Power / battery state */
    BOOL        low_batt_off;
    int         last_ac_status;     /* -1 unknown, 0 DC, 1 AC */
    BOOL        last_charging;
    BOOL        full_alert_fired;
    int         last_pct;
    int         cached_low_thresh;
    ULONGLONG   threshold_checked;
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

static BOOL dp_is_windows_system_app(const WCHAR *exe_path, const WCHAR *exe_lower) {
    static const WCHAR *const kSysNames[] = {
        L"systemsettings.exe", L"applicationframehost.exe", L"textinputhost.exe",
        L"explorer.exe", L"searchhost.exe", L"searchapp.exe",
        L"startmenuexperiencehost.exe", L"shellexperiencehost.exe",
        L"lockapp.exe", L"runtimebroker.exe", L"taskmgr.exe",
        L"cmd.exe", L"powershell.exe", L"pwsh.exe", L"conhost.exe",
        L"windowsterminal.exe", L"openconsole.exe", L"dwm.exe",
        L"sihost.exe", L"ctfmon.exe", L"settingsynchost.exe",
        L"widgets.exe", L"widgetboard.exe", L"phoneexperiencehost.exe",
        L"sechealthui.exe", L"screenclippinghost.exe", L"snippingtool.exe",
        L"mspaint.exe", L"notepad.exe", L"calc.exe", L"calculatorapp.exe",
        L"control.exe", L"mmc.exe", L"regedit.exe", L"msedgewebview2.exe",
        L"pickerhost.exe", L"credentialuibroker.exe", L"smartscreen.exe",
        L"securityhealthsystray.exe", L"dllhost.exe", L"rundll32.exe",
        L"msiexec.exe", L"rgb_key.exe", L"controlcenter.exe", L"fnkey.exe",
        NULL
    };
    static const WCHAR *const kSysDirs[] = {
        L"\\windows\\system32\\", L"\\windows\\syswow64\\",
        L"\\windows\\systemapps\\", L"\\windows\\immersivecontrolpanel\\",
        L"\\windows\\winsxs\\", L"\\windows\\explorer.exe",
        NULL
    };
    static const WCHAR *const kInboxApps[] = {
        L"microsoft.windows.", L"microsoft.screensketch", L"microsoft.paint",
        L"microsoft.yourphone", L"microsoft.sechealthui",
        L"microsoft.widgetsplatformruntime", L"microsoft.storepurchaseapp",
        L"microsoft.gethelp", L"microsoft.getstarted", L"microsoft.bing",
        L"microsoft.zune", L"microsoft.photos", L"microsoft.people",
        L"microsoft.outlookforwindows", L"microsoft.microsoftstickynotes",
        L"microsoft.powerautomatedesktop", L"microsoft.copilot",
        L"microsoftwindows.client.",
        NULL
    };
    int i;
    if (exe_lower && exe_lower[0]) {
        for (i = 0; kSysNames[i]; i++) {
            if (wcscmp(exe_lower, kSysNames[i]) == 0) return TRUE;
        }
    }
    if (exe_path && exe_path[0]) {
        for (i = 0; kSysDirs[i]; i++) {
            if (dp_contains_ci(exe_path, kSysDirs[i])) return TRUE;
        }
        if (dp_contains_ci(exe_path, L"\\windowsapps\\")) {
            for (i = 0; kInboxApps[i]; i++) {
                if (dp_contains_ci(exe_path, kInboxApps[i])) return TRUE;
            }
        }
    }
    return FALSE;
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
                swprintf(mi->friendly, 64, L"%ls %d",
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

int display_target_index(const HubMonitorInfo *mons, int count) {
    const WCHAR *target = g_dp.cfg ? g_dp.cfg->target_monitor : L"";
    for (int i = 0; i < count; i++) {
        if (target[0] ? !_wcsicmp(mons[i].gdi_name, target) : mons[i].is_internal)
            return i;
    }
    return -1; /* Never redirect changes to an unrelated monitor. */
}

BOOL display_get_target_monitor(HubMonitorInfo *out) {
    HubMonitorInfo mons[HUB_MAX_MONITORS];
    if (!out) return FALSE;
    int count = display_get_monitors(mons, HUB_MAX_MONITORS);
    int index = display_target_index(mons, count);
    if (index < 0) return FALSE;
    *out = mons[index];
    return TRUE;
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
    display_clear_manual_override();
    if (g_dp.cfg->dimmer_enabled && g_dp.cfg->dimmer_pct > 0) {
        display_apply_dimmer();
    }
    hub_notify_config_changed();
    display_request_refresh_eval();
}

/* ---------- Extra Dimmer (Hardware Gamma Ramp ONLY) ---------- */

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
    double scale;
    HDC hdc;

    if (!g_dp.cfg || g_dp.shutting_down) return;
    pct = hub_clamp_int(g_dp.cfg->dimmer_pct, 0, 100);

    if (!g_dp.cfg->dimmer_enabled || pct <= 0) {
        display_restore_dimmer();
        return;
    }

    if (!display_get_target_monitor(&mi)) {
        return;
    }

    /* Map 0..100% cleanly onto the hardware-accepted gamma ramp range [1.00 .. 0.52] */
    scale = 1.0 - ((double)pct / 100.0) * 0.48;
    if (scale < 0.52) scale = 0.52;

    hdc = CreateDCW(L"DISPLAY", mi.gdi_name, NULL, NULL);
    if (hdc) {
        BOOL ok;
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

        ok = dp_try_apply_gamma(hdc, scale);
        if (!ok) {
            /* Gentle driver-tolerance step-up (+0.03 up to 0.60); never spawns an overlay */
            double s;
            for (s = scale + 0.03; s <= 0.6001; s += 0.03) {
                if (dp_try_apply_gamma(hdc, s)) {
                    break;
                }
            }
        }
        DeleteDC(hdc);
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
    np = hub_clamp_int(g_dp.cfg->dimmer_pct + delta_pct, 0, 100);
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
    return FALSE;
}

const WCHAR *display_dimmer_backend_name(void) {
    return L"Gamma";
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
        g_dp.high_hz_latched = FALSE;
    } else {
        next_hz = mi.high_hz;
        persist = FALSE; /* Temporary high-Hz session */
        g_dp.high_hz_latched = TRUE;
    }
    BOOL was_manual = g_dp.manual_override;
    g_dp.manual_override = TRUE;
    if (!dp_set_monitor_hz(&mi, next_hz, persist)) {
        g_dp.manual_override = was_manual;
        g_dp.high_hz_latched = mi.cur_hz > mi.low_hz + 5;
    }
}

void display_clear_manual_override(void) {
    g_dp.manual_override = FALSE;
    g_dp.high_hz_latched = FALSE;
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
    BOOL on_ac;
    DWORD target_hz;
    BOOL persist;

    if (!g_dp.cfg || g_dp.shutting_down || g_dp.session_locked) return;
    if (g_dp.manual_override) return;
    if (now < g_dp.unlock_settle_until || now < g_dp.ac_debounce_until) return;
    if (!g_dp.cfg->default_60hz && g_dp.cfg->whitelist_count <= 0) return;

    if (!display_get_target_monitor(&mi)) return;
    if (mi.high_hz <= mi.low_hz) return;

    on_ac = display_power_is_on_ac();
    if (!on_ac && g_dp.cfg->auto_144_ac_only) {
        /* Battery mode: prioritize 60 Hz unless user manually overrode */
        g_dp.high_hz_latched = FALSE;
        if (!g_dp.cfg->default_60hz) return;
        target_hz = mi.low_hz;
        persist = TRUE;
    } else {
        /* Charger mode (or auto_144_ac_only disabled): latch 144 Hz once a whitelisted
         * app launches and NEVER auto-revert to 60 Hz when it closes or minimizes. */
        if (!g_dp.high_hz_latched && display_power_is_whitelisted_app_active(NULL, 0)) {
            g_dp.high_hz_latched = TRUE;
        }
        if (g_dp.high_hz_latched) {
            target_hz = mi.high_hz;
            persist = FALSE; /* Volatile 144Hz session; next boot returns to 60Hz */
        } else if (g_dp.cfg->default_60hz) {
            target_hz = mi.low_hz;
            persist = TRUE;  /* Default 60Hz persisted */
        } else {
            return;
        }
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
    if (g_dp.cfg && g_dp.cfg->low_batt_custom) return g_dp.cfg->low_batt_fallback;
    ULONGLONG now = GetTickCount64();
    if (g_dp.cached_low_thresh <= 0 || now - g_dp.threshold_checked >= 60000) {
        g_dp.cached_low_thresh = dp_read_windows_low_batt_threshold();
        g_dp.threshold_checked = now;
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

BOOL display_on_battery(void) {
    return g_dp.initialized && g_dp.last_ac_status == 0;
}

int display_power_get_battery_pct(void) {
    return g_dp.initialized ? g_dp.last_pct : -1;
}

BOOL display_power_is_shutting_down(void) {
    return g_dp.shutting_down;
}

void display_refresh_power(void) {
    SYSTEM_POWER_STATUS sps;
    int pct, thresh;
    BOOL on_ac, charging;

    if (!g_dp.cfg || g_dp.shutting_down) return;
    if (!GetSystemPowerStatus(&sps)) return;

    if (sps.ACLineStatus > 1) return;
    int old_threshold = g_dp.cached_low_thresh;
    thresh = display_power_get_battery_threshold();
    on_ac = (sps.ACLineStatus == 1);
    pct = (sps.BatteryLifePercent <= 100) ? (int)sps.BatteryLifePercent : -1;
    BOOL valid_flag = sps.BatteryFlag != 255 && !(sps.BatteryFlag & 128);
    charging = valid_flag ? !!(sps.BatteryFlag & BATTERY_FLAG_CHARGING) : g_dp.last_charging;
    if (g_dp.last_pct != pct || g_dp.last_ac_status != sps.ACLineStatus || old_threshold != g_dp.cached_low_thresh) {
        g_dp.last_pct = pct;
        if (g_dp.hwnd && IsWindowVisible(g_dp.hwnd)) InvalidateRect(g_dp.hwnd, NULL, FALSE);
    }

    int prev_ac = g_dp.last_ac_status;

    if (prev_ac != -1 && prev_ac != (int)sps.ACLineStatus) {
        g_dp.ac_debounce_until = GetTickCount64() + HUB_AC_DEBOUNCE_MS;
        if (g_dp.hwnd) SetTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE, (UINT)HUB_AC_DEBOUNCE_MS + 100, NULL);
        if (!on_ac) {
            g_dp.full_alert_fired = FALSE;
            g_dp.high_hz_latched = FALSE;
        }
    }
    g_dp.last_ac_status = (int)sps.ACLineStatus;

    /* Priority 1 (ALWAYS WINS): Low Battery Auto-OFF (Red pulse -> slow fade -> off) */
    if (!on_ac) charging = FALSE;
    if (g_dp.cfg->low_batt_auto_off && !on_ac && pct >= 0 && pct <= thresh) {
        if (!g_dp.low_batt_off) {
            g_dp.low_batt_off = TRUE;
            hub_enter_low_batt_off();
        }
        g_dp.last_charging = charging;
        return;
    }
    if (g_dp.low_batt_off && (!g_dp.cfg->low_batt_auto_off || on_ac || pct > thresh + 2)) {
        g_dp.low_batt_off = FALSE;
        hub_exit_low_batt_off();
        g_dp.last_charging = charging;
        return;
    }

    /* Priority 2: Charger connected gentle green pulse */
    if (g_dp.cfg->plug_green_blink && prev_ac == 0 && on_ac && !g_dp.low_batt_off) {
        hub_trigger_rgb_alert(HUB_ALERT_CHARGING_GREEN);
    }

    /* Priority 2: FlexiCharger / Full Charge Green Pulse (any BIOS stop limit >= 40%) */
    if (on_ac && valid_flag && charging && !g_dp.last_charging) g_dp.full_alert_fired = FALSE;
    if (g_dp.cfg->full_green_blink && prev_ac == 1 && on_ac && valid_flag &&
        g_dp.last_charging && !charging && !g_dp.full_alert_fired) {
        if (pct < 0) return; /* Wait for a valid reading before consuming this edge. */
        if (pct >= 40) {
            g_dp.full_alert_fired = TRUE;
            hub_trigger_rgb_alert(HUB_ALERT_FULL_GREEN);
        }
    }
    g_dp.last_charging = on_ac && charging;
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
    int          *filtered;
    int           filtered_count;
    WCHAR         query[64];
    int           query_len;
    int           sel;
    int           hover_row;
    int           hover_btn;   /* 0=none, 1=browse, 2=cancel, 3=add, 4=clear */
    int           scroll_y;
    HWND          hwnd;
    HDC           bb_dc;
    HBITMAP       bb_bmp;
    HGDIOBJ       bb_old;
    int           bb_w;
    int           bb_h;
    HFONT         hFont;
    HFONT         hFontMed;
    HFONT         hFontSmall;
    HubPalette    pal;
    COLORREF      accent;
    BOOL          is_light;
    BOOL          accepted;
    RECT          rc_search;
    RECT          rc_clear;
    RECT          rc_list;
    RECT          rc_browse;
    RECT          rc_cancel;
    RECT          rc_add;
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
    if (dp_is_windows_system_app(exe_path, exe_low)) return;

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
        if (installdir[0] && !dp_contains_ci(game_name, L"Steamworks Common Redistributables")) {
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

static void dp_picker_apply_filter(DpPickerCtx *ctx) {
    int i;
    if (!ctx || !ctx->filtered) return;
    ctx->filtered_count = 0;
    for (i = 0; i < ctx->count; i++) {
        if (ctx->query_len == 0 ||
            dp_contains_ci(ctx->items[i].display_name, ctx->query) ||
            dp_contains_ci(ctx->items[i].exe_name, ctx->query)) {
            ctx->filtered[ctx->filtered_count++] = i;
        }
    }
    ctx->sel = (ctx->filtered_count > 0) ? 0 : -1;
    ctx->hover_row = -1;
    ctx->scroll_y = 0;
}

static void dp_picker_populate(DpPickerCtx *ctx) {
    WCHAR dir[MAX_PATH];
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
    dp_picker_apply_filter(ctx);
}

static COLORREF dp_blend(COLORREF a, COLORREF b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return RGB((int)(GetRValue(a) * (1.0f - t) + GetRValue(b) * t + 0.5f),
               (int)(GetGValue(a) * (1.0f - t) + GetGValue(b) * t + 0.5f),
               (int)(GetBValue(a) * (1.0f - t) + GetBValue(b) * t + 0.5f));
}

static COLORREF dp_readable_accent(COLORREF c, BOOL is_light) {
    double r = (double)GetRValue(c) / 255.0;
    double g = (double)GetGValue(c) / 255.0;
    double b = (double)GetBValue(c) / 255.0;
    double lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    if (!is_light && lum < 0.45) {
        double t = (0.48 - lum) / (1.0 - lum);
        if (t > 0.72) t = 0.72;
        return dp_blend(c, RGB(255, 255, 255), (float)t);
    }
    if (is_light && lum > 0.42) {
        double t = (lum - 0.36) / lum;
        if (t > 0.65) t = 0.65;
        return dp_blend(c, RGB(17, 24, 39), (float)t);
    }
    return c;
}

static void dp_draw_round_rect(HDC dc, const RECT *rc, int r, COLORREF fill, COLORREF border, int bw) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = (bw > 0) ? CreatePen(PS_SOLID, bw, border) : (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pen);
    RoundRect(dc, rc->left, rc->top, rc->right, rc->bottom, r * 2, r * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    if (bw > 0) DeleteObject(pen);
}

static int dp_picker_row_h(void) {
    return dp_scale(34);
}

static int dp_picker_max_scroll(const DpPickerCtx *ctx) {
    int vp_h = (ctx->rc_list.bottom - ctx->rc_list.top) - dp_scale(8);
    int tot = ctx->filtered_count * dp_picker_row_h();
    return (tot > vp_h) ? (tot - vp_h) : 0;
}

static void dp_picker_ensure_visible(DpPickerCtx *ctx) {
    int rh = dp_picker_row_h();
    int vp_h = (ctx->rc_list.bottom - ctx->rc_list.top) - dp_scale(8);
    int top_y, bot_y, ms;
    if (ctx->sel < 0 || ctx->sel >= ctx->filtered_count) return;
    top_y = ctx->sel * rh;
    bot_y = top_y + rh;
    if (top_y < ctx->scroll_y) ctx->scroll_y = top_y;
    else if (bot_y > ctx->scroll_y + vp_h) ctx->scroll_y = bot_y - vp_h;
    ms = dp_picker_max_scroll(ctx);
    if (ctx->scroll_y < 0) ctx->scroll_y = 0;
    if (ctx->scroll_y > ms) ctx->scroll_y = ms;
}

static void dp_picker_layout(DpPickerCtx *ctx, int cw, int ch) {
    int pad = dp_scale(16);
    int btn_h = dp_scale(32);
    int btn_y = ch - pad - btn_h;
    SetRect(&ctx->rc_search, pad, dp_scale(38), cw - pad, dp_scale(70));
    SetRect(&ctx->rc_clear, ctx->rc_search.right - dp_scale(28), ctx->rc_search.top,
            ctx->rc_search.right, ctx->rc_search.bottom);
    SetRect(&ctx->rc_list, pad, dp_scale(80), cw - pad, btn_y - dp_scale(12));
    SetRect(&ctx->rc_browse, pad, btn_y, pad + dp_scale(100), btn_y + btn_h);
    SetRect(&ctx->rc_add, cw - pad - dp_scale(88), btn_y, cw - pad, btn_y + btn_h);
    SetRect(&ctx->rc_cancel, ctx->rc_add.left - dp_scale(8) - dp_scale(86), btn_y, ctx->rc_add.left - dp_scale(8), btn_y + btn_h);
}

static void dp_picker_accept_sel(DpPickerCtx *ctx) {
    if (ctx->sel >= 0 && ctx->sel < ctx->filtered_count) {
        const DpPickerItem *it = &ctx->items[ctx->filtered[ctx->sel]];
        wcsncpy(ctx->out_entry->exe_name, it->exe_name, HUB_MAX_APPNAME - 1);
        wcsncpy(ctx->out_entry->display_name, it->display_name, HUB_MAX_APPNAME - 1);
        wcsncpy(ctx->out_entry->icon_path, it->exe_path, MAX_PATH - 1);
        ctx->accepted = TRUE;
        DestroyWindow(ctx->hwnd);
    }
}

static void dp_picker_browse(DpPickerCtx *ctx) {
    WCHAR file_buf[MAX_PATH];
    OPENFILENAMEW ofn;
    ZeroMemory(file_buf, sizeof(file_buf));
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = ctx->hwnd;
    ofn.lpstrFilter = L"Applications (*.exe)\0*.exe\0";
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn) && dp_is_valid_exe_file(file_buf)) {
        dp_extract_exe_lower(file_buf, ctx->out_entry->exe_name);
        dp_clean_display_name(file_buf, ctx->out_entry->display_name);
        wcsncpy(ctx->out_entry->icon_path, file_buf, MAX_PATH - 1);
        ctx->accepted = TRUE;
        DestroyWindow(ctx->hwnd);
    }
}

static void dp_picker_paint(DpPickerCtx *ctx, HDC out_dc) {
    RECT cr, tr, br;
    HDC dc;
    HBRUSH bg_br;
    HGDIOBJ old_f;
    COLORREF ra;
    int rh = dp_picker_row_h();

    GetClientRect(ctx->hwnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0) return;
    if (!ctx->bb_dc || ctx->bb_w != cr.right || ctx->bb_h != cr.bottom) {
        if (ctx->bb_dc) {
            if (ctx->bb_old) SelectObject(ctx->bb_dc, ctx->bb_old);
            DeleteDC(ctx->bb_dc);
        }
        if (ctx->bb_bmp) DeleteObject(ctx->bb_bmp);
        ctx->bb_dc = CreateCompatibleDC(out_dc);
        ctx->bb_bmp = CreateCompatibleBitmap(out_dc, cr.right, cr.bottom);
        ctx->bb_old = SelectObject(ctx->bb_dc, ctx->bb_bmp);
        ctx->bb_w = cr.right;
        ctx->bb_h = cr.bottom;
    }

    dc = ctx->bb_dc;
    dp_picker_layout(ctx, cr.right, cr.bottom);
    ra = dp_readable_accent(ctx->accent, ctx->is_light);

    bg_br = CreateSolidBrush(ctx->pal.canvas);
    FillRect(dc, &cr, bg_br);
    DeleteObject(bg_br);

    SetBkMode(dc, TRANSPARENT);
    old_f = SelectObject(dc, ctx->hFontSmall);
    SetTextColor(dc, ctx->pal.muted);
    SetRect(&tr, dp_scale(16), dp_scale(12), cr.right - dp_scale(16), dp_scale(32));
    DrawTextW(dc, dp_tr(L"Select an app or game for high refresh rate",
                        L"Pilih aplikasi atau gim untuk refresh rate tinggi"),
              -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    /* Custom themed Search box */
    dp_draw_round_rect(dc, &ctx->rc_search, dp_scale(8), ctx->pal.ctrl,
                       ctx->query_len > 0 ? ra : ctx->pal.border, 1);
    {
        int sx = ctx->rc_search.left + dp_scale(11);
        int sy = (ctx->rc_search.top + ctx->rc_search.bottom) / 2 - dp_scale(1);
        int sr = dp_scale(4);
        HPEN spen = CreatePen(PS_SOLID, dp_scale(1) > 0 ? dp_scale(1) : 1,
                              ctx->query_len > 0 ? ra : ctx->pal.muted);
        HGDIOBJ op = SelectObject(dc, spen);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Ellipse(dc, sx - sr, sy - sr, sx + sr + 1, sy + sr + 1);
        MoveToEx(dc, sx + sr - 1, sy + sr - 1, NULL);
        LineTo(dc, sx + sr + dp_scale(4), sy + sr + dp_scale(4));
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(spen);
    }
    SelectObject(dc, ctx->hFont);
    SetRect(&tr, ctx->rc_search.left + dp_scale(28), ctx->rc_search.top,
            ctx->rc_clear.left - dp_scale(4), ctx->rc_search.bottom);
    if (ctx->query_len > 0) {
        SetTextColor(dc, ctx->pal.text);
        DrawTextW(dc, ctx->query, -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        /* Clear (x) button */
        {
            int cx = (ctx->rc_clear.left + ctx->rc_clear.right) / 2;
            int cy = (ctx->rc_clear.top + ctx->rc_clear.bottom) / 2;
            int d = dp_scale(4);
            HPEN xpen = CreatePen(PS_SOLID, 1, ctx->hover_btn == 4 ? ctx->pal.text : ctx->pal.muted);
            HGDIOBJ op = SelectObject(dc, xpen);
            MoveToEx(dc, cx - d, cy - d, NULL);
            LineTo(dc, cx + d + 1, cy + d + 1);
            MoveToEx(dc, cx + d, cy - d, NULL);
            LineTo(dc, cx - d - 1, cy + d + 1);
            SelectObject(dc, op);
            DeleteObject(xpen);
        }
    } else {
        SetTextColor(dc, ctx->pal.muted);
        DrawTextW(dc, dp_tr(L"Search apps...", L"Cari aplikasi..."),
                  -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }

    /* Rounded card list container */
    dp_draw_round_rect(dc, &ctx->rc_list, dp_scale(10), ctx->pal.card, ctx->pal.border, 1);

    if (ctx->filtered_count == 0) {
        SelectObject(dc, ctx->hFont);
        SetTextColor(dc, ctx->pal.muted);
        DrawTextW(dc, ctx->query_len > 0
                      ? dp_tr(L"No matching apps found.", L"Tidak ada aplikasi yang cocok.")
                      : dp_tr(L"No apps found. Use Browse to select manually.",
                              L"Tidak ada aplikasi ditemukan. Gunakan Pilih untuk mencari manual."),
                  -1, &ctx->rc_list, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    } else {
        int list_inner_top = ctx->rc_list.top + dp_scale(4);
        int list_inner_bot = ctx->rc_list.bottom - dp_scale(4);
        int list_inner_l = ctx->rc_list.left + dp_scale(4);
        int list_inner_r = ctx->rc_list.right - dp_scale(10);
        int saved = SaveDC(dc);
        int i, ms;
        IntersectClipRect(dc, ctx->rc_list.left + 1, list_inner_top, ctx->rc_list.right - 1, list_inner_bot);
        for (i = 0; i < ctx->filtered_count; i++) {
            const DpPickerItem *it = &ctx->items[ctx->filtered[i]];
            int ry = list_inner_top + i * rh - ctx->scroll_y;
            RECT row;
            if (ry + rh <= list_inner_top || ry >= list_inner_bot) continue;
            SetRect(&row, list_inner_l, ry + dp_scale(1), list_inner_r, ry + rh - dp_scale(1));
            if (i == ctx->sel) {
                COLORREF sel_fill = dp_blend(ctx->pal.card, ra, ctx->is_light ? 0.14f : 0.18f);
                dp_draw_round_rect(dc, &row, dp_scale(7), sel_fill, ra, 1);
            } else if (i == ctx->hover_row) {
                dp_draw_round_rect(dc, &row, dp_scale(7), ctx->pal.hover, ctx->pal.hover, 0);
            }
            if (it->icon) {
                DrawIconEx(dc, row.left + dp_scale(8), ry + (rh - dp_scale(16)) / 2,
                           it->icon, dp_scale(16), dp_scale(16), 0, NULL, DI_NORMAL);
            }
            SelectObject(dc, i == ctx->sel ? ctx->hFontMed : ctx->hFont);
            SetTextColor(dc, ctx->pal.text);
            SetRect(&tr, row.left + dp_scale(32), ry, row.right - dp_scale(86), ry + rh);
            DrawTextW(dc, it->display_name, -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            SelectObject(dc, ctx->hFontSmall);
            SetTextColor(dc, ctx->pal.muted);
            SetRect(&tr, row.right - dp_scale(82), ry, row.right - dp_scale(8), ry + rh);
            DrawTextW(dc, it->source, -1, &tr, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        }
        RestoreDC(dc, saved);

        ms = dp_picker_max_scroll(ctx);
        if (ms > 0) {
            int vp_h = list_inner_bot - list_inner_top;
            int tot_h = ctx->filtered_count * rh;
            int th_h = MulDiv(vp_h, vp_h, tot_h);
            int ty;
            RECT sb;
            if (th_h < dp_scale(22)) th_h = dp_scale(22);
            ty = list_inner_top + MulDiv(ctx->scroll_y, vp_h - th_h, ms);
            SetRect(&sb, ctx->rc_list.right - dp_scale(7), ty + dp_scale(2), ctx->rc_list.right - dp_scale(3), ty + th_h - dp_scale(2));
            dp_draw_round_rect(dc, &sb, dp_scale(2), dp_blend(ctx->pal.border, ctx->pal.muted, 0.5f), ctx->pal.border, 0);
        }
    }

    /* Footer custom buttons */
    br = ctx->rc_browse;
    dp_draw_round_rect(dc, &br, dp_scale(7),
                       ctx->hover_btn == 1 ? ctx->pal.hover : ctx->pal.ctrl,
                       ctx->hover_btn == 1 ? dp_blend(ctx->pal.border, ctx->pal.muted, 0.35f) : ctx->pal.border, 1);
    SelectObject(dc, ctx->hFont);
    SetTextColor(dc, ctx->pal.text);
    DrawTextW(dc, dp_tr(L"Browse...", L"Pilih..."), -1, &br, DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    br = ctx->rc_cancel;
    dp_draw_round_rect(dc, &br, dp_scale(7),
                       ctx->hover_btn == 2 ? ctx->pal.hover : ctx->pal.ctrl,
                       ctx->hover_btn == 2 ? dp_blend(ctx->pal.border, ctx->pal.muted, 0.35f) : ctx->pal.border, 1);
    SetTextColor(dc, ctx->pal.muted);
    DrawTextW(dc, dp_tr(L"Cancel", L"Batal"), -1, &br, DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    br = ctx->rc_add;
    dp_draw_round_rect(dc, &br, dp_scale(7),
                       dp_blend(ctx->pal.card, ra, ctx->hover_btn == 3 ? 0.28f : 0.18f),
                       ra, 1);
    SelectObject(dc, ctx->hFontMed);
    SetTextColor(dc, ctx->pal.text);
    DrawTextW(dc, dp_tr(L"Add", L"Tambah"), -1, &br, DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    SelectObject(dc, old_f);
    BitBlt(out_dc, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
}

static LRESULT CALLBACK dp_picker_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DpPickerCtx *ctx = (DpPickerCtx *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        RECT cr;
        ctx = (DpPickerCtx *)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)ctx);
        ctx->hwnd = hwnd;
        GetClientRect(hwnd, &cr);
        dp_picker_layout(ctx, cr.right, cr.bottom);
        dp_picker_populate(ctx);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (ctx) dp_picker_paint(ctx, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SETCURSOR:
        if (ctx && LOWORD(lp) == HTCLIENT) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (ctx->hover_btn > 0 || ctx->hover_row >= 0) {
                SetCursor(LoadCursorW(NULL, IDC_HAND));
                return TRUE;
            }
            if (PtInRect(&ctx->rc_search, pt)) {
                SetCursor(LoadCursorW(NULL, IDC_IBEAM));
                return TRUE;
            }
        }
        break;
    case WM_MOUSEMOVE:
        if (ctx) {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            int nr = -1, nb = 0;
            TRACKMOUSEEVENT tme;
            ZeroMemory(&tme, sizeof(tme));
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            if (PtInRect(&ctx->rc_browse, pt)) nb = 1;
            else if (PtInRect(&ctx->rc_cancel, pt)) nb = 2;
            else if (PtInRect(&ctx->rc_add, pt)) nb = 3;
            else if (ctx->query_len > 0 && PtInRect(&ctx->rc_clear, pt)) nb = 4;
            else if (PtInRect(&ctx->rc_list, pt)) {
                int rel = pt.y - (ctx->rc_list.top + dp_scale(4)) + ctx->scroll_y;
                if (rel >= 0) {
                    int idx = rel / dp_picker_row_h();
                    if (idx >= 0 && idx < ctx->filtered_count) nr = idx;
                }
            }
            if (nr != ctx->hover_row || nb != ctx->hover_btn) {
                ctx->hover_row = nr;
                ctx->hover_btn = nb;
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (ctx && (ctx->hover_row != -1 || ctx->hover_btn != 0)) {
            ctx->hover_row = -1;
            ctx->hover_btn = 0;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (ctx) {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            int ms = dp_picker_max_scroll(ctx);
            int ns = ctx->scroll_y - (delta / 2);
            if (ns < 0) ns = 0;
            if (ns > ms) ns = ms;
            if (ns != ctx->scroll_y) {
                ctx->scroll_y = ns;
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (ctx) {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            if (PtInRect(&ctx->rc_browse, pt)) { dp_picker_browse(ctx); return 0; }
            if (PtInRect(&ctx->rc_cancel, pt)) { DestroyWindow(hwnd); return 0; }
            if (PtInRect(&ctx->rc_add, pt)) { dp_picker_accept_sel(ctx); return 0; }
            if (ctx->query_len > 0 && PtInRect(&ctx->rc_clear, pt)) {
                ctx->query[0] = L'\0';
                ctx->query_len = 0;
                dp_picker_apply_filter(ctx);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ctx->rc_list, pt)) {
                int rel = pt.y - (ctx->rc_list.top + dp_scale(4)) + ctx->scroll_y;
                if (rel >= 0) {
                    int idx = rel / dp_picker_row_h();
                    if (idx >= 0 && idx < ctx->filtered_count) {
                        ctx->sel = idx;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
            }
        }
        return 0;
    case WM_LBUTTONDBLCLK:
        if (ctx) {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            if (PtInRect(&ctx->rc_list, pt)) {
                int rel = pt.y - (ctx->rc_list.top + dp_scale(4)) + ctx->scroll_y;
                if (rel >= 0) {
                    int idx = rel / dp_picker_row_h();
                    if (idx >= 0 && idx < ctx->filtered_count) {
                        ctx->sel = idx;
                        dp_picker_accept_sel(ctx);
                    }
                }
            }
        }
        return 0;
    case WM_CHAR:
        if (ctx) {
            WCHAR ch = (WCHAR)wp;
            if (ch == 0x08) {
                if (ctx->query_len > 0) {
                    ctx->query[--ctx->query_len] = L'\0';
                    dp_picker_apply_filter(ctx);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }
            if (ch >= 32 && ch != 127 && ctx->query_len + 1 < (int)(sizeof(ctx->query) / sizeof(ctx->query[0]))) {
                ctx->query[ctx->query_len++] = ch;
                ctx->query[ctx->query_len] = L'\0';
                dp_picker_apply_filter(ctx);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
        }
        return 0;
    case WM_KEYDOWN:
        if (ctx) {
            if (wp == VK_ESCAPE) {
                if (ctx->query_len > 0) {
                    ctx->query[0] = L'\0';
                    ctx->query_len = 0;
                    dp_picker_apply_filter(ctx);
                    InvalidateRect(hwnd, NULL, FALSE);
                } else {
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            if (wp == VK_RETURN) { dp_picker_accept_sel(ctx); return 0; }
            if (wp == VK_DOWN && ctx->filtered_count > 0) {
                ctx->sel = (ctx->sel + 1 < ctx->filtered_count) ? ctx->sel + 1 : ctx->filtered_count - 1;
                dp_picker_ensure_visible(ctx);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (wp == VK_UP && ctx->filtered_count > 0) {
                ctx->sel = (ctx->sel > 0) ? ctx->sel - 1 : 0;
                dp_picker_ensure_visible(ctx);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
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
    ZeroMemory(&msg, sizeof(msg));
    ctx.cap = DP_MAX_PICKER_ITEMS;
    ctx.items = (DpPickerItem *)calloc((size_t)ctx.cap, sizeof(DpPickerItem));
    ctx.filtered = (int *)calloc((size_t)ctx.cap, sizeof(int));
    if (!ctx.items || !ctx.filtered) {
        free(ctx.items);
        free(ctx.filtered);
        return FALSE;
    }
    ctx.out_entry = out_entry;
    ctx.sel = -1;
    ctx.hover_row = -1;
    ctx.is_light = light;
    ctx.accent = hub_get_accent();
    hub_get_palette(&ctx.pal);
    ctx.hFont = CreateFontW(-dp_scale(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    ctx.hFontMed = CreateFontW(-dp_scale(12), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    ctx.hFontSmall = CreateFontW(-dp_scale(11), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    HINSTANCE hinst = GetModuleHandleW(NULL);
    HICON hico_big = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                       GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    HICON hico_sm = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = dp_picker_proc;
    wc.hInstance = hinst;
    wc.hIcon = hico_big;
    wc.hIconSm = hico_sm;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = DP_PICKER_CLASS;
    wc.style = CS_DBLCLKS;
    RegisterClassExW(&wc);

    wr = (RECT){ 0, 0, dp_scale(404), dp_scale(436) };
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    GetWindowRect(parent, &pr);

    hwnd = CreateWindowExW(0, DP_PICKER_CLASS,
                           dp_tr(L"Add an app", L"Tambah aplikasi"),
                           style,
                           pr.left + ((pr.right - pr.left) - (wr.right - wr.left)) / 2,
                           pr.top + ((pr.bottom - pr.top) - (wr.bottom - wr.top)) / 2,
                           wr.right - wr.left, wr.bottom - wr.top,
                           parent, NULL, hinst, &ctx);
    if (hwnd) {
        if (hico_big) SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hico_big);
        if (hico_sm)  SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hico_sm);
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        EnableWindow(parent, FALSE);
        ShowWindow(hwnd, SW_SHOWNORMAL);
        UpdateWindow(hwnd);
        while (GetMessageW(&msg, NULL, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        EnableWindow(parent, TRUE);
        SetForegroundWindow(parent);
    }

    UnregisterClassW(DP_PICKER_CLASS, hinst);
    if (hico_big) DestroyIcon(hico_big);
    if (hico_sm)  DestroyIcon(hico_sm);

    /* Immediately free ALL picker icons, backbuffer, GDI fonts, and heap items */
    if (ctx.bb_dc) {
        if (ctx.bb_old) SelectObject(ctx.bb_dc, ctx.bb_old);
        DeleteDC(ctx.bb_dc);
    }
    if (ctx.bb_bmp) DeleteObject(ctx.bb_bmp);
    for (i = 0; i < ctx.count; i++) {
        if (ctx.items[i].icon) DestroyIcon(ctx.items[i].icon);
    }
    free(ctx.items);
    free(ctx.filtered);
    if (ctx.hFont) DeleteObject(ctx.hFont);
    if (ctx.hFontMed) DeleteObject(ctx.hFontMed);
    if (ctx.hFontSmall) DeleteObject(ctx.hFontSmall);

    return ctx.accepted;
}

/* ---------- Lifecycle & Event Wiring ---------- */

void display_power_init(HWND hwnd, HubConfig *cfg) {
    ZeroMemory(&g_dp, sizeof(g_dp));
    g_dp.hwnd = hwnd;
    g_dp.cfg = cfg;
    g_dp.initialized = TRUE;
    g_dp.last_ac_status = -1;
    g_dp.last_pct = -1;

    if (g_dp.cfg && g_dp.cfg->dimmer_enabled && g_dp.cfg->dimmer_pct > 0) {
        display_apply_dimmer();
    }

    if (hwnd) {
        SetTimer(hwnd, TIMER_DP_APP_POLL, HUB_POLL_APP_MS, NULL);
        SetTimer(hwnd, TIMER_DP_POWER_POLL, HUB_POWER_POLL_MS, NULL);
    }
    display_request_refresh_eval();
    display_refresh_power();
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
        /* Monitor changes and power transitions have their own notifications.
         * Only a pending app launch needs periodic evaluation. */
        if (g_dp.cfg && g_dp.cfg->whitelist_count && !g_dp.high_hz_latched &&
            (!g_dp.cfg->auto_144_ac_only || !display_on_battery()))
            display_request_refresh_eval();
    } else if (timer_id == TIMER_DP_POWER_POLL) {
        display_refresh_power();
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
    if (wparam == PBT_APMPOWERSTATUSCHANGE) {
        display_refresh_power();
    } else if (wparam == PBT_POWERSETTINGCHANGE && lparam != 0) {
        const POWERBROADCAST_SETTING *ps = (const POWERBROADCAST_SETTING *)lparam;
        if (IsEqualGUID(&ps->PowerSetting, &DP_GUID_ACDC_POWER_SOURCE)) {
            g_dp.ac_debounce_until = GetTickCount64() + HUB_AC_DEBOUNCE_MS;
            if (g_dp.hwnd) SetTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE, (UINT)HUB_AC_DEBOUNCE_MS + 100, NULL);
            display_refresh_power();
        }
    }
}

void display_power_on_resume(void) {
    if (g_dp.shutting_down) return;
    g_dp.cached_low_thresh = 0;
    display_refresh_power();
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
    if (g_dp.hwnd) SetTimer(g_dp.hwnd, TIMER_DP_DEBOUNCE, (UINT)HUB_UNLOCK_SETTLE_MS + 100, NULL);
    if (g_dp.cfg && g_dp.cfg->dimmer_enabled && g_dp.cfg->dimmer_pct > 0) {
        display_apply_dimmer();
    }
}
