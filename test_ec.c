/* Uji laju kirim dengan EC tiruan. Program ini tidak memuat DLL Acer. */
#include "hub.h"
#include <assert.h>

static ULONGLONG tick = 1000;
#define GetTickCount64() tick
#include "rgb_engine.c"

int display_get_monitors(HubMonitorInfo *out, int max_count) {
    (void)out;
    (void)max_count;
    return 0;
}

static int commands, type, reject;
static ULONGLONG previous;
static unsigned char packet[4];

static int fake_keyboard(int cmd, unsigned char *info) {
    assert(cmd == CMD_GET_KB_INFO);
    info[15] = (unsigned char)type;
    return type >= 0;
}

static int fake_send(int cmd, unsigned char *buf, int len) {
    assert(cmd == CMD_RGB_LIVE && len == 4);
    assert(buf[3] == 0xF0 || buf[3] == 0xE0 || buf[3] == 0xF4);
    memcpy(packet, buf, 4);
    commands++;
    return reject ? 0 : CMD_RGB_LIVE;
}

int main(void) {
    unsigned char info[256] = {0};
    assert(!ec_probe_keyboard(info));
    g_ec.fn_get_buf = fake_keyboard;
    for (type = -1; type < 256; type++)
        assert(!!ec_probe_keyboard(info) == (type == 6 || type == 22));

    g_ec.fn_set = fake_send;
    ec_gate_on_dark();
    ec_gate_on_dark();
    assert(commands == 3 && packet[3] == 0xF4);
    previous = tick;
    for (int i = 1; i <= 1000; i++) {
        tick++;
        int before = commands;
        ec_send_rgb((unsigned char)i, 0, 0);
        if (before != commands) {
            assert(tick - previous >= HUB_RGB_MIN_MS && packet[3] == 0xF0);
            previous = tick;
        }
    }
    assert(commands == 23);
    for (int i = 0; i < 3; i++) {
        const int red[] = {64, 95, 127}, white[] = {36, 56, 85};
        ec_set_thermal_mode(i);
        tick += 60;
        assert(ec_send_rgb(255, 0, 0) && packet[1] == red[i]);
        tick += 60;
        assert(ec_send_rgb(255, 255, 255) && packet[0] == white[i]);
        int before = commands;
        for (int k = 0; k < 100; k++) {
            tick += 60;
            ec_send_rgb(255, 255, 255);
        }
        assert(commands == before);
    }
    tick += HUB_SOFT_DIM_MS;
    for (int i = 0; i < 100; i++) {
        tick += 60;
        ec_send_rgb(255, 255, 255);
    }
    assert(packet[0] < 85);
    ec_led_off();
    int off = commands;
    for (int i = 0; i < 240; i++) {
        tick++;
        ec_gate_on_dark();
        assert(!ec_send_rgb(255, 0, 0));
        ec_led_off();
    }
    assert(commands == off);
    tick += 10;
    ec_gate_on_dark();
    assert(commands == off + 3 && !ec_send_rgb(255, 0, 0));
    tick += 60;
    assert(ec_send_rgb(255, 0, 0) && packet[1] == 127);
    reject = 1;
    int before = commands;
    for (int i = 0; i < 100; i++) { tick += 60; ec_send_rgb(0, 255, 0); }
    assert(commands == before + 3 && g_ec.cur_g == 0);
    reject = 0;
    tick += 30000;
    ec_send_rgb(0, 255, 0);
    assert(commands == before + 4 && g_ec.cur_g == 255);
    puts("OK: retries, probe, 1000 samples -> 20 writes, RGB limits, soft dim, coalescing, gate cooldown");
    return 0;
}
