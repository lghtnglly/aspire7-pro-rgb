/* Simulasi tanpa DLL Acer, perubahan layar, atau berkas pengaturan pengguna. */
#include "hub.h"
#include <assert.h>

static SYSTEM_POWER_STATUS battery;
static BOOL WINAPI fake_power(LPSYSTEM_POWER_STATUS out) {
    *out = battery;
    return TRUE;
}

static LONGLONG now_ms;
static BOOL WINAPI fake_clock(LARGE_INTEGER *out) {
    out->QuadPart = now_ms;
    return TRUE;
}

/* Jalankan penangan daya dan animasi asli dengan waktu dan baterai terkontrol. */
#define GetSystemPowerStatus fake_power
#define QueryPerformanceCounter fake_clock
#include "rgb_key.c"
#include "display_power.c"

static void check_green(int count, int delay_ms) {
    int peaks = 0, lit_ms = 0, prev = 0, peak = 0;
    for (int i = 0; g_app.alert_kind && i < 400; i++) {
        unsigned char r, g, b;
        now_ms += (i == 3800/HUB_FRAME_MS ? delay_ms : HUB_FRAME_MS);
        on_frame_tick();
        ec_get_current_rgb(&r, &g, &b);
        assert(r == 0 && abs(g - prev) < 40);
        if (g) {
            lit_ms += HUB_FRAME_MS;
            if (g > peak) peak = g;
        } else if (prev) {
            assert(lit_ms >= 1000 && peak >= 140);
            peaks++;
            lit_ms = peak = 0;
        }
        if (!g_app.alert_kind) assert(!prev && !g);
        prev = g;
    }
    assert(!g_app.alert_kind && peaks == count);
}

int main(void) {
    g_app.hwnd = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    assert(g_app.hwnd);
    WCHAR tmp[MAX_PATH];
    assert(GetTempPathW(MAX_PATH, tmp) && GetTempFileNameW(tmp, L"rgb", 0, g_app.ini_path));
    g_app.qpc_freq.QuadPart = 1000;
    set_default_config();
    assert(g_app.cfg.lang == HUB_LANG_ID && g_app.cfg.full_pulses == 3);
    for (int i = 0; i < STR_COUNT; i++) assert(kStr[i][0] && kStr[i][1]);
    g_app.cfg.low_batt_custom = 1;
    g_app.cfg.battery_cap = 40;
    g_app.cfg.mode = HUB_MODE_STATIC;
    g_app.idle_state = HUB_IDLE_STATE_OFF;
    ec_led_idle_sleep();
    battery.ACLineStatus = 1;
    battery.BatteryFlag = BATTERY_FLAG_CHARGING;
    battery.BatteryLifePercent = 80;
    display_power_init(NULL, &g_app.cfg);
    assert(!g_app.alert_kind && effective_brightness() == 80);
    battery.BatteryFlag = 255;
    display_refresh_power();
    assert(!g_app.alert_kind);
    battery.BatteryFlag = 0;
    display_refresh_power();
    assert(g_app.alert_kind == HUB_ALERT_FULL_GREEN);
    check_green(3, 900); /* A late WM_TIMER during the last pulse. */
    display_refresh_power();
    assert(!g_app.alert_kind && g_app.idle_state == HUB_IDLE_STATE_OFF && !g_app.timer_interval);

    for (int count = 1; count <= 5; count++) {
        g_app.cfg.full_pulses = count;
        hub_trigger_rgb_alert(HUB_ALERT_FULL_GREEN);
        check_green(count, HUB_FRAME_MS);
        assert(!g_app.timer_interval);
    }
    battery.BatteryFlag = BATTERY_FLAG_CHARGING;
    display_refresh_power();
    battery.BatteryLifePercent = 100;
    battery.BatteryFlag = 0;
    display_refresh_power();
    g_app.idle_state = HUB_IDLE_STATE_ACTIVE; /* A key woke the keyboard. */
    g_app.last_kb_tick = GetTickCount64();
    check_green(5, 160);
    assert(g_app.idle_state == HUB_IDLE_STATE_ACTIVE && g_app.timer_interval == HUB_FRAME_MS);
    for (int i = 0; i < 40; i++) { now_ms += HUB_FRAME_MS; on_frame_tick(); }
    assert(g_app.timer_interval == HUB_FN_SYNC_MS);

    battery.ACLineStatus = 0;
    battery.BatteryLifePercent = 30;
    display_refresh_power();
    assert(effective_brightness() == 40 && g_app.cfg.static_bright == 80);
    battery.ACLineStatus = 1;
    display_refresh_power();
    assert(g_app.alert_kind == HUB_ALERT_CHARGING_GREEN);
    battery.ACLineStatus = 0;
    battery.BatteryLifePercent = 9;
    display_refresh_power();
    hub_trigger_rgb_alert(HUB_ALERT_FULL_GREEN);
    assert(g_app.alert_kind == HUB_ALERT_LOW_BATT_RED && g_app.low_batt_off);
    g_app.cfg.low_batt_auto_off = 0;
    display_refresh_power();
    assert(!g_app.alert_kind && !g_app.low_batt_off);

    g_app.cfg.mode = HUB_MODE_OFF;
    g_app.cfg.plug_green_blink = 0;
    battery.ACLineStatus = 1;
    display_refresh_power();
    assert(!g_app.alert_kind);
    hub_trigger_rgb_alert(HUB_ALERT_FULL_GREEN);
    check_green(5, HUB_FRAME_MS);
    assert(g_app.cfg.mode == HUB_MODE_OFF && !g_app.timer_interval);
    g_app.cfg.full_green_blink = 0;
    battery.BatteryFlag = BATTERY_FLAG_CHARGING;
    display_refresh_power();
    battery.BatteryFlag = 0;
    display_refresh_power();
    assert(!g_app.alert_kind);
    /* Test the same actions used by the on-screen buttons. */
    g_app.dpi = 96;
    g_app.tab = HUB_TAB_POWER;
    compute_layout();
    g_app.cfg.low_batt_auto_off = 1;
    g_app.cfg.low_batt_custom = 0;
    g_dp.cached_low_thresh = 14;
    g_dp.threshold_checked = GetTickCount64();
    battery.ACLineStatus = 0;
    battery.BatteryLifePercent = 15;
    display_refresh_power();
    assert(!g_app.low_batt_off && control_enabled(HIT_LOWBATT_PLUS));
    wnd_proc(g_app.hwnd, WM_HUB_ACTIVATE, HIT_LOWBATT_PLUS, 0);
    assert(g_app.cfg.low_batt_custom && display_power_get_battery_threshold() == 15 && g_app.low_batt_off);
    wnd_proc(g_app.hwnd, WM_HUB_ACTIVATE, HIT_LOWBATT_MINUS, 0);
    assert(!g_app.low_batt_off && display_power_get_battery_threshold() == 14);
    wnd_proc(g_app.hwnd, WM_HUB_ACTIVATE, HIT_WINDOWS_LEVEL, 0);
    assert(!g_app.cfg.low_batt_custom);
    assert(is_quiet_hour(22) && is_quiet_hour(6) && !is_quiet_hour(7) && !is_quiet_hour(12));
    HubMonitorInfo mi = { .low_hz = 60, .high_hz = 144 };
    for (int ac = 0; ac <= 1; ac++) for (int active = 0; active <= 1; active++) {
        DWORD expected[] = {0, 60, 144, active ? 144 : 60};
        for (int rule = 0; rule < 4; rule++) {
            g_app.cfg.hz_rule[ac] = rule;
            assert(dp_target_hz(&mi, g_app.cfg.hz_rule[ac], active) == expected[rule]);
        }
    }
    mi.high_hz = 60;
    assert(!dp_target_hz(&mi, HUB_HZ_HIGH, 1));
    g_app.cfg.mode = HUB_MODE_BREATHE;
    g_app.cfg.breathe_color_mode = 1;
    g_app.cfg.idle_mode = HUB_IDLE_DISABLED;
    g_app.cfg.active_slot = 5;
    g_app.cfg.breathe_ds = 40;
    g_app.wake_fade = 1;
    g_app.anim_start.QuadPart = now_ms;
    for (int i = 0; i < 7; i++) {
        unsigned char r,g,b;
        now_ms += i ? 4000 : 2000;
        on_frame_tick();
        ec_get_current_rgb(&r,&g,&b);
        COLORREF c = g_app.cfg.slots[(5+i)%6];
        assert(!!r == !!GetRValue(c) && !!g == !!GetGValue(c) && !!b == !!GetBValue(c));
    }
    assert(g_app.cfg.active_slot == 5);
    /* GitHub failures are recoverable without switching an LED or opening a browser. */
    int major, minor, patch;
    assert(parse_semver("v2.3.1", &major, &minor, &patch) && major == 2 && minor == 3 && patch == 1);
    assert(ver_is_newer(HUB_VER_MAJOR,HUB_VER_MINOR,HUB_VER_PATCH + 1));
    assert(!ver_is_newer(HUB_VER_MAJOR,HUB_VER_MINOR,HUB_VER_PATCH));
    assert(!parse_semver("v2.3.1/other", &major, &minor, &patch));
    assert(!parse_semver("v2.3.1-beta", &major, &minor, &patch));
    assert(check_error(403) == STR_RATE_LIMITED && check_error(429) == STR_RATE_LIMITED);
    assert(check_error(0) == STR_NET_OFFLINE && check_error(500) == STR_UPD_FAIL);
    g_app.tab = HUB_TAB_SETTINGS;
    g_app.scroll_y = settings_max_scroll();
    compute_layout();
    g_app.upd.status = UPD_CHECKING;
    wnd_proc(g_app.hwnd, WM_HUB_UPD_RESULT, UPD_ERROR, 0);
    assert(g_app.upd.retried && control_enabled(HIT_OPEN_GITHUB));
    g_app.upd.status = UPD_CHECKING;
    wnd_proc(g_app.hwnd, WM_HUB_UPD_RESULT, UPD_ERROR, 0);
    assert(!g_app.upd.retried);
    KillTimer(g_app.hwnd, TIMER_AUTOUPD_ID);
    wcscpy(g_app.upd.version, L"v2.3.1");
    g_app.upd.status = UPD_CHECKING;
    wnd_proc(g_app.hwnd, WM_HUB_UPD_RESULT, UPD_AVAILABLE, 302);
    assert(g_app.upd.show_modal && control_enabled(HIT_OPEN_GITHUB));
    g_app.upd.status = UPD_DOWNLOAD;
    wnd_proc(g_app.hwnd, WM_HUB_UPD_READY, 0, 500);
    assert(g_app.upd.message == STR_DL_FAIL && control_enabled(HIT_OPEN_GITHUB));
    wnd_proc(g_app.hwnd, WM_HUB_ACTIVATE, HIT_UPD_LATER, 0);
    g_app.upd.status = UPD_CHECKING;
    wnd_proc(g_app.hwnd, WM_HUB_UPD_RESULT, UPD_AVAILABLE, 302);
    assert(!g_app.upd.show_modal);
    g_app.upd.manual = 1;
    g_app.upd.status = UPD_CHECKING;
    wnd_proc(g_app.hwnd, WM_HUB_UPD_RESULT, UPD_AVAILABLE, 302);
    assert(g_app.upd.show_modal);
    display_power_shutdown();
    assert(DeleteFileW(g_app.ini_path));
    DestroyWindow(g_app.hwnd);
    puts("OK: FlexiCharger, 100%, 1-5 pulses, late timer, idle, wake, cap, low battery 14/15%, quiet hours, Hz, 6 colors, update alerts, offline retry, rate limits, GitHub fallback");
    return 0;
}
