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
        now_ms += (i == 108 ? delay_ms : 35);
        on_frame_tick();
        ec_get_current_rgb(&r, &g, &b);
        assert(r == 0 && abs(g - prev) < 40);
        if (g) {
            lit_ms += 35;
            if (g > peak) peak = g;
        } else if (prev) {
            assert(lit_ms >= 1000 && peak >= 185);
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
    g_app.qpc_freq.QuadPart = 1000;
    set_default_config();
    assert(g_app.cfg.lang == HUB_LANG_ID && g_app.cfg.full_pulses == 3);
    for (int i = 0; i < STR_COUNT; i++) assert(kStr[i][0] && kStr[i][1]);
    g_app.cfg.default_60hz = 0;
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
        check_green(count, 35);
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
    for (int i = 0; i < 40; i++) { now_ms += 35; on_frame_tick(); }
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
    check_green(5, 35);
    assert(g_app.cfg.mode == HUB_MODE_OFF && !g_app.timer_interval);
    g_app.cfg.full_green_blink = 0;
    battery.BatteryFlag = BATTERY_FLAG_CHARGING;
    display_refresh_power();
    battery.BatteryFlag = 0;
    display_refresh_power();
    assert(!g_app.alert_kind);
    display_power_shutdown();
    DestroyWindow(g_app.hwnd);
    puts("OK: FlexiCharger, 100%, 1-5 pulses, late timer, idle, wake, cap, low battery, off");
    return 0;
}
