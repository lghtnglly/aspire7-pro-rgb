/*
 * Stage 1 volatile RGB prototype for Acer Aspire 7 Pro (A715-59G / Kelilu_RTH).
 *
 * Safety invariants:
 *   - Read-only on OEM Control Center files/services/registry.
 *   - ZERO persistent/EEPROM/Flash writes: WriteAppSettings is NEVER loaded or called.
 *   - Uses ONLY live/volatile SetDCHU_Data(0x67, {G, R, B, 0xF0}, 4) via InsydeDCHU.dll.
 *   - Rate-limited to ~16.7 Hz (60 ms interval) with EC-byte delta check.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define DCHU_DLL_PATH       L"C:\\Program Files (x86)\\ControlCenter\\InsydeDCHU.dll"
#define CMD_GET_KB_INFO     13
#define CMD_RGB_LIVE        0x67
#define SUBCMD_ZONE_ALL     0xF0

#define FRAME_INTERVAL_MS   60.0
#define CYCLE_DURATION_MS   7000.0
#define GAMMA_EXP           2.2

/* Peak cyan/blue RGB (0..255). */
#define PEAK_R              0
#define PEAK_G              180
#define PEAK_B              255

typedef int (*PFN_GetDCHU_Data_Buffer)(int command, unsigned char *buffer);
typedef int (*PFN_SetDCHU_Data)(int command, unsigned char *buffer, int length);
typedef int (*PFN_ReadAppSettings)(int page, int offset, int length, unsigned char *buffer);

static volatile LONG g_stop = 0;

static BOOL WINAPI ctrl_handler(DWORD ctrl_type) {
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_BREAK_EVENT ||
        ctrl_type == CTRL_CLOSE_EVENT) {
        InterlockedExchange(&g_stop, 1);
        return TRUE;
    }
    return FALSE;
}

static void pack_rgb_volatile(unsigned char r, unsigned char g, unsigned char b,
                              int halve_7bit, unsigned char out[4]) {
    /* Match OEM KBLED.dll KBType==6 quirk. */
    if (r == 0 && ((g == 0xFE && b == 0x81) || (g == 0xFF && b == 0x7F))) {
        b = 0x46;
    }
    if (halve_7bit) {
        r = (unsigned char)(r / 2);
        g = (unsigned char)(g / 2);
        b = (unsigned char)(b / 2);
    }
    /* Clevo GRB byte order: { G, R, B, 0xF0 (Left/All zone) }. */
    out[0] = g;
    out[1] = r;
    out[2] = b;
    out[3] = SUBCMD_ZONE_ALL;
}

static int send_rgb_timed(PFN_SetDCHU_Data fn_set, unsigned char buf[4],
                          LARGE_INTEGER freq, double *elapsed_ms) {
    LARGE_INTEGER t0, t1;
    int rc;

    static ULONGLONG last_send;
    ULONGLONG now = GetTickCount64();
    while (last_send && now - last_send < 50) {
        Sleep((DWORD)(50 - (now - last_send)));
        now = GetTickCount64();
    }
    last_send = now;
    QueryPerformanceCounter(&t0);
    rc = fn_set(CMD_RGB_LIVE, buf, 4);
    QueryPerformanceCounter(&t1);

    if (elapsed_ms) {
        *elapsed_ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
    }
    return rc;
}

static void dump_hex(const char *label, const unsigned char *buf, int len) {
    int i;
    printf("%s:", label);
    for (i = 0; i < len; i++) {
        printf(" %02X", buf[i]);
    }
    printf("\n");
}

int main(void) {
    HMODULE dll = NULL;
    PFN_GetDCHU_Data_Buffer fn_get_buf = NULL;
    PFN_SetDCHU_Data fn_set = NULL;
    PFN_ReadAppSettings fn_read_cfg = NULL;

    unsigned char kb_info[256] = {0};
    unsigned char kb_info_peak[256] = {0};
    unsigned char page2_before[128] = {0};
    unsigned char page2_after[128] = {0};
    unsigned char saved_r = 0, saved_g = 0, saved_b = 0;
    unsigned char saved_bright = 0, saved_status = 0, saved_timer = 0;
    int kb_type = 0;
    int halve_7bit = 0;
    int have_saved = 0;
    int have_page2_before = 0;

    LARGE_INTEGER freq, t_start, t_now;
    double next_ms = 0.0;
    double min_ms = 1e9, max_ms = 0.0, sum_ms = 0.0;
    int sent = 0, skipped = 0, failed = 0, unique_steps = 0;
    int seen_steps[256] = {0};
    int seen_count = 0;
    int peak_sampled = 0;
    unsigned char prev_buf[4] = {0};
    int has_prev = 0;
    int last_rc = 0;
    unsigned char restore_buf[4];
    double restore_ms = 0.0;
    int restore_rc = 0;
    int rc_exit = 1;
    int rc;

    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\AcerAspire7Pro_RGBKey_Mutex");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        puts("Tutup Aspire 7 Pro Hub sebelum menguji lampu.");
        if (mutex) CloseHandle(mutex);
        return 1;
    }
    SetConsoleCtrlHandler(ctrl_handler, TRUE);
    QueryPerformanceFrequency(&freq);

    printf("Acer Aspire 7 Pro - Stage 1 Volatile RGB Test\n");
    printf("DLL: %ls\n", DCHU_DLL_PATH);

    dll = LoadLibraryW(DCHU_DLL_PATH);
    if (!dll) {
        printf("ERROR: LoadLibraryW failed (GetLastError=%lu)\n", GetLastError());
        goto cleanup;
    }

    FARPROC proc = GetProcAddress(dll, "GetDCHU_Data_Buffer");
    memcpy(&fn_get_buf, &proc, sizeof(proc));
    proc = GetProcAddress(dll, "SetDCHU_Data");
    memcpy(&fn_set, &proc, sizeof(proc));
    proc = GetProcAddress(dll, "ReadAppSettings");
    memcpy(&fn_read_cfg, &proc, sizeof(proc));
    /* WriteAppSettings is intentionally NOT resolved or called. */

    if (!fn_get_buf || !fn_set || !fn_read_cfg) {
        printf("ERROR: Missing required InsydeDCHU.dll export.\n");
        goto cleanup;
    }

    rc = fn_get_buf(CMD_GET_KB_INFO, kb_info);
    if (rc != 0) {
        dump_hex("KBInfo(13) before", kb_info, 16);
        kb_type = kb_info[0x0F];
    } else {
        printf("WARN: GetDCHU_Data_Buffer(13) returned 0\n");
        goto cleanup;
    }
    halve_7bit = (kb_type == 0x06 || kb_type == 0x16);
    if (!halve_7bit) { puts("Jenis keyboard belum dikenali."); goto cleanup; }
    printf("KBType = 0x%02X (7-bit halve=%s)\n", kb_type, halve_7bit ? "YES" : "NO");

    rc = fn_read_cfg(2, 0, sizeof(page2_before), page2_before);
    if (rc != 0) {
        have_page2_before = 1;
        have_saved = 1;
        saved_bright = page2_before[0x23];
        saved_status = page2_before[0x24];
        saved_timer  = page2_before[0x27];
        saved_r = page2_before[0x51];
        saved_g = page2_before[0x52];
        saved_b = page2_before[0x53];
        printf("Saved Page2: bright=%u status=%u idle_s=%u rgb=(%u,%u,%u)\n",
               saved_bright, saved_status, saved_timer, saved_r, saved_g, saved_b);
        if (saved_bright == 0) {
            printf("NOTE: Saved brightness is 0 (LED OFF in Control Center).\n");
            printf("      Volatile 0xF0 updates may remain dark while OEM brightness=0.\n");
        }
    } else {
        printf("WARN: ReadAppSettings(2,0,128) returned 0; will turn off (0,0,0) on exit.\n");
    }

    printf("Running 1 breathe cycle: %.1fs, cyan/blue peak=(%d,%d,%d), gamma=%.1f, %.0f ms (%.1f Hz)...\n",
           CYCLE_DURATION_MS / 1000.0, PEAK_R, PEAK_G, PEAK_B, GAMMA_EXP,
           FRAME_INTERVAL_MS, 1000.0 / FRAME_INTERVAL_MS);

    QueryPerformanceCounter(&t_start);

    while (!g_stop) {
        double elapsed_ms;
        double phase, wave, level;
        unsigned char r, g, b;
        unsigned char buf[4];
        double call_ms = 0.0;

        QueryPerformanceCounter(&t_now);
        elapsed_ms = (double)(t_now.QuadPart - t_start.QuadPart) * 1000.0 / (double)freq.QuadPart;
        if (elapsed_ms >= CYCLE_DURATION_MS) {
            break;
        }

        phase = elapsed_ms / CYCLE_DURATION_MS;
        wave = 0.5 - 0.5 * cos(phase * 2.0 * M_PI);
        level = pow(wave, GAMMA_EXP);

        r = (unsigned char)lround(level * PEAK_R);
        g = (unsigned char)lround(level * PEAK_G);
        b = (unsigned char)lround(level * PEAK_B);

        pack_rgb_volatile(r, g, b, halve_7bit, buf);

        if (has_prev && buf[0] == prev_buf[0] && buf[1] == prev_buf[1] && buf[2] == prev_buf[2]) {
            skipped++;
        } else {
            last_rc = send_rgb_timed(fn_set, buf, freq, &call_ms);
            if (last_rc != CMD_RGB_LIVE) {
                failed++;
            }
            if (call_ms < min_ms) min_ms = call_ms;
            if (call_ms > max_ms) max_ms = call_ms;
            sum_ms += call_ms;
            sent++;

            {
                int packed = ((int)buf[0] << 16) | ((int)buf[1] << 8) | (int)buf[2];
                int i, found = 0;
                for (i = 0; i < seen_count; i++) {
                    if (seen_steps[i] == packed) {
                        found = 1;
                        break;
                    }
                }
                if (!found && seen_count < 256) {
                    seen_steps[seen_count++] = packed;
                }
                unique_steps = seen_count;
            }
            memcpy(prev_buf, buf, 4);
            has_prev = 1;

            /* Sample EC info once near peak brightness (~50% cycle). */
            if (!peak_sampled && phase >= 0.48) {
                peak_sampled = 1;
                if (fn_get_buf(CMD_GET_KB_INFO, kb_info_peak) != 0) {
                    dump_hex("KBInfo(13) @peak ", kb_info_peak, 16);
                }
            }
        }

        next_ms += FRAME_INTERVAL_MS;
        QueryPerformanceCounter(&t_now);
        elapsed_ms = (double)(t_now.QuadPart - t_start.QuadPart) * 1000.0 / (double)freq.QuadPart;
        if (next_ms > elapsed_ms) {
            DWORD sleep_ms = (DWORD)(next_ms - elapsed_ms);
            if (sleep_ms > 0) {
                Sleep(sleep_ms);
            }
        } else {
            next_ms = elapsed_ms;
        }
    }


    /* Restore original color (or off) via volatile command only. */
    if (have_saved) {
        pack_rgb_volatile(saved_r, saved_g, saved_b, halve_7bit, restore_buf);
    } else {
        pack_rgb_volatile(0, 0, 0, halve_7bit, restore_buf);
    }
    restore_rc = send_rgb_timed(fn_set, restore_buf, freq, &restore_ms);

    printf("\n--- Results ---\n");
    printf("Status:      %s\n", g_stop ? "INTERRUPTED (restored)" : "COMPLETED");
    printf("Frames:      sent=%d, skipped(delta)=%d, total=%d, failed(rc!=0x67)=%d\n",
           sent, skipped, sent + skipped, failed);
    printf("Distinct EC steps: %d (unique 7-bit RGB shades sent)\n", unique_steps);
    if (sent > 0) {
        printf("EC latency:  min=%.2f ms, avg=%.2f ms, max=%.2f ms (last_rc=%d)\n",
               min_ms, sum_ms / (double)sent, max_ms, last_rc);
    }
    printf("Restore:     rgb=(%u,%u,%u) -> buf={%02X %02X %02X %02X} rc=%d (%.2f ms)\n",
           (unsigned int)(have_saved ? saved_r : 0),
           (unsigned int)(have_saved ? saved_g : 0),
           (unsigned int)(have_saved ? saved_b : 0),
           restore_buf[0], restore_buf[1], restore_buf[2], restore_buf[3],
           restore_rc, restore_ms);

    if (have_page2_before && fn_read_cfg(2, 0, sizeof(page2_after), page2_after) != 0) {
        int unchanged = (memcmp(page2_before, page2_after, sizeof(page2_before)) == 0);
        printf("Page2 check: %s\n",
               unchanged ? "UNCHANGED" : "CHANGED!");
    }

    rc_exit = (failed == 0 && restore_rc == CMD_RGB_LIVE) ? 0 : 2;

cleanup:
    if (dll) {
        FreeLibrary(dll);
    }
    CloseHandle(mutex);
    return rc_exit;
}
