#include "hub.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <d3d11.h>
#include <dxgi1_2.h>

/* Explicit GUIDs (no INITGUID conflicts across translation units) */
static const CLSID kCLSID_MMDeviceEnumerator =
    {0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}};
static const IID kIID_IMMDeviceEnumerator =
    {0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}};
static const IID kIID_IAudioClient =
    {0x1cb9ad4c, 0xdbfa, 0x4c32, {0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2}};
static const IID kIID_IAudioCaptureClient =
    {0xc8adbd64, 0xe71e, 0x48a0, {0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17}};
static const IID kIID_IDXGIFactory1 =
    {0x770aae78, 0xf26f, 0x4dba, {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}};
static const IID kIID_IDXGIOutput1 =
    {0x00cddea8, 0x939b, 0x4b83, {0xa3, 0x40, 0xa6, 0x85, 0x22, 0x66, 0x66, 0xcc}};
static const IID kIID_ID3D11Texture2D =
    {0x6f15aaf2, 0xd208, 0x4e89, {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};
static const GUID kKSDATAFORMAT_SUBTYPE_IEEE_FLOAT =
    {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
static const GUID kKSDATAFORMAT_SUBTYPE_PCM =
    {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

/* ---------- 1. Volatile-Only InsydeDCHU EC Driver ---------- */

#define CMD_GET_KB_INFO 13
#define CMD_RGB_LIVE    0x67

typedef int (__cdecl *PFN_GetDCHU_Data_Buffer)(int cmd, unsigned char *buf);
typedef int (__cdecl *PFN_SetDCHU_Data)(int cmd, unsigned char *buf, int len);
typedef int (__cdecl *PFN_ReadAppSettings)(int page, int offset, int len, unsigned char *buf);

typedef struct EcState {
    HMODULE dll;
    PFN_GetDCHU_Data_Buffer fn_get_buf;
    PFN_SetDCHU_Data        fn_set;
    PFN_ReadAppSettings     fn_read_cfg;
    unsigned char kb_type;
    unsigned char prev[3];
    int has_prev;
    unsigned char cur_r, cur_g, cur_b;
    unsigned char oem_r, oem_g, oem_b;
    unsigned char fn_bright_base;
    int has_fn_bright;
    int gate_armed, gate_pending, oem_off;
    ULONGLONG last_off_tick;
    ULONGLONG last_rgb_tick, retry_after;
    int failed_writes;
    ULONGLONG last_fn_check;
    ULONGLONG init_tick;
    ULONGLONG high_power_since;
    ULONGLONG last_thermal_tick;
    float soft_dim_mult;
    int thermal_mode;
} EcState;

static EcState g_ec = { .soft_dim_mult = 1.0f, .thermal_mode = HUB_THERMAL_BALANCED };

static void ec_read_oem_color(void) {
    unsigned char buf[3] = {0};
    if (g_ec.fn_read_cfg && g_ec.fn_read_cfg(2, 0x51, 3, buf) != 0) {
        g_ec.oem_r = buf[0];
        g_ec.oem_g = buf[1];
        g_ec.oem_b = buf[2];
    } else {
        g_ec.oem_r = 0;
        g_ec.oem_g = 0;
        g_ec.oem_b = 200;
    }
}

void ec_record_fn_bright(void) {
    unsigned char br = 0;
    g_ec.has_fn_bright = 0;
    g_ec.last_fn_check = GetTickCount64();
    if (g_ec.fn_read_cfg && g_ec.fn_read_cfg(2, 0x23, 1, &br) != 0) {
        g_ec.fn_bright_base = br;
        g_ec.has_fn_bright = 1;
    }
}

void ec_reset_fn_bright(void) {
    g_ec.gate_armed = 0;
    g_ec.has_fn_bright = 0;
}

BOOL ec_poll_fn_changed(void) {
    ULONGLONG now;
    unsigned char br = 0;
    if (!g_ec.fn_read_cfg || !g_ec.has_fn_bright) return FALSE;
    now = GetTickCount64();
    if ((now - g_ec.last_fn_check) < HUB_FN_SYNC_MS) return FALSE;
    g_ec.last_fn_check = now;
    if (g_ec.fn_read_cfg(2, 0x23, 1, &br) != 0 && br != g_ec.fn_bright_base) {
        /* Boot grace window: OEM CCDCHUService/FnKey may update Page2[0x23] during login. */
        if (g_ec.init_tick && (now - g_ec.init_tick) < 20000ULL) {
            g_ec.fn_bright_base = br;
            return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

static void ec_pack_rgb(unsigned char r, unsigned char g, unsigned char b, unsigned char out[4]) {
    if (r == 0 && ((g == 0xFE && b == 0x81) || (g == 0xFF && b == 0x7F))) b = 0x46;
    out[0] = (unsigned char)(g / 2);
    out[1] = (unsigned char)(r / 2);
    out[2] = (unsigned char)(b / 2);
    out[3] = 0xF0;
}

static void ec_apply_thermal(unsigned char *r, unsigned char *g, unsigned char *b) {
    /* Relative channel gain, plus a separate ceiling for mixed colors.
     * These are RGB codes, not measurements of power or temperature. */
    static const float gain[] = { 0.50f, 0.75f, 1.00f };
    static const float ceiling[] = { 220, 340, 510 };
    float scale = gain[g_ec.thermal_mode], limit = ceiling[g_ec.thermal_mode];
    float sum = *r + *g + *b;
    if (sum * scale > limit) scale = limit / sum;
    float rf = *r * scale, gf = *g * scale, bf = *b * scale;
    sum *= scale;
    ULONGLONG now;
    now = GetTickCount64();
    /* Keep the same thermal fade time when steady mode polls every 500 ms. */
    float frames = hub_clamp_f((float)(now - g_ec.last_thermal_tick) / HUB_FRAME_MS, 0.0f, 15.0f);
    g_ec.last_thermal_tick = now;
    if (sum > 320.0f) {
        if (g_ec.high_power_since == 0) g_ec.high_power_since = now;
        else if ((now - g_ec.high_power_since) >= HUB_SOFT_DIM_MS && g_ec.soft_dim_mult > 0.85f) {
            g_ec.soft_dim_mult += (0.85f - g_ec.soft_dim_mult) * (1.0f - powf(0.98f, frames));
            if (g_ec.soft_dim_mult < 0.851f) g_ec.soft_dim_mult = 0.85f;
        }
    } else {
        g_ec.high_power_since = 0;
        if (g_ec.soft_dim_mult < 0.999f) {
            g_ec.soft_dim_mult += (1.0f - g_ec.soft_dim_mult) * (1.0f - powf(0.95f, frames));
            if (g_ec.soft_dim_mult > 0.995f) g_ec.soft_dim_mult = 1.0f;
        }
    }
    *r = (unsigned char)hub_clamp_int((int)lroundf(rf * g_ec.soft_dim_mult), 0, 255);
    *g = (unsigned char)hub_clamp_int((int)lroundf(gf * g_ec.soft_dim_mult), 0, 255);
    *b = (unsigned char)hub_clamp_int((int)lroundf(bf * g_ec.soft_dim_mult), 0, 255);
}

/* An unavailable or unfamiliar keyboard must not receive live commands. */
static BOOL ec_probe_keyboard(unsigned char *info) {
    if (!g_ec.fn_get_buf || !g_ec.fn_get_buf(CMD_GET_KB_INFO, info)) return FALSE;
    g_ec.kb_type = info[0x0F];
    return g_ec.kb_type == 0x06 || g_ec.kb_type == 0x16;
}

void ec_init(void) {
    unsigned char info[256] = {0};
    ZeroMemory(&g_ec, sizeof(g_ec));
    g_ec.oem_b = 200;
    g_ec.soft_dim_mult = 1.0f;
    g_ec.thermal_mode = HUB_THERMAL_BALANCED;
    g_ec.init_tick = GetTickCount64();
    g_ec.dll = LoadLibraryW(HUB_DCHU_DLL_PATH);
    if (!g_ec.dll) return;
    {
        FARPROC p_get = GetProcAddress(g_ec.dll, "GetDCHU_Data_Buffer");
        FARPROC p_set = GetProcAddress(g_ec.dll, "SetDCHU_Data");
        FARPROC p_rd  = GetProcAddress(g_ec.dll, "ReadAppSettings");
        if (p_get) memcpy(&g_ec.fn_get_buf, &p_get, sizeof(g_ec.fn_get_buf));
        if (p_set) memcpy(&g_ec.fn_set, &p_set, sizeof(g_ec.fn_set));
        if (p_rd)  memcpy(&g_ec.fn_read_cfg, &p_rd, sizeof(g_ec.fn_read_cfg));
    }
    if (!g_ec.fn_set || !ec_probe_keyboard(info)) {
        g_ec.fn_set = NULL;
        FreeLibrary(g_ec.dll);
        g_ec.dll = NULL;
        g_ec.fn_get_buf = NULL;
        g_ec.fn_read_cfg = NULL;
        return;
    }
    ec_read_oem_color();
}

void ec_reprobe(void) {
    unsigned char info[256] = {0};
    if (!g_ec.fn_set) {
        ec_init();
        return;
    }
    if (!ec_probe_keyboard(info)) {
        FreeLibrary(g_ec.dll);
        ZeroMemory(&g_ec, sizeof(g_ec));
        g_ec.soft_dim_mult = 1.0f;
        return;
    }
    ec_read_oem_color();
    ec_record_fn_bright();
}

BOOL ec_available(void) {
    return g_ec.fn_set != NULL;
}

void ec_set_thermal_mode(int thermal_mode) {
    g_ec.thermal_mode = hub_clamp_int(thermal_mode, HUB_THERMAL_ECO, HUB_THERMAL_FULL);
}

/* Zero-flash wake: ALWAYS zero 0xF0 BEFORE raising 0xF4 so OEM color never flashes. */
void ec_gate_on_dark(void) {
    if (g_ec.gate_armed) return;
    if (g_ec.last_off_tick && GetTickCount64() - g_ec.last_off_tick < 250) {
        g_ec.gate_pending = 1;
        return;
    }
    unsigned char rgb_zero[4] = { 0x00, 0x00, 0x00, 0xF0 };
    unsigned char gate_on[4]  = { 0x07, 0x10, 0x01, 0xE0 };
    unsigned char br_on[4]    = { 0xBF, 0x00, 0x00, 0xF4 };
    g_ec.cur_r = g_ec.cur_g = g_ec.cur_b = 0;
    if (!g_ec.fn_set) return;
    g_ec.fn_set(CMD_RGB_LIVE, rgb_zero, 4);
    g_ec.fn_set(CMD_RGB_LIVE, gate_on, 4);
    g_ec.fn_set(CMD_RGB_LIVE, br_on, 4);
    g_ec.prev[0] = g_ec.prev[1] = g_ec.prev[2] = 0;
    g_ec.has_prev = 1;
    g_ec.gate_pending = g_ec.oem_off = 0;
    g_ec.gate_armed = 1;
    g_ec.last_rgb_tick = GetTickCount64();
    ec_record_fn_bright();
}

/* Re-arm live volatile gate without flashing OEM color: write current RGB to 0xF0 first. */
void ec_rearm_gate_seamless(void) {
    unsigned char buf[4];
    unsigned char gate_on[4] = { 0x07, 0x10, 0x01, 0xE0 };
    unsigned char br_on[4]   = { 0xBF, 0x00, 0x00, 0xF4 };
    if (!g_ec.fn_set) return;
    ec_pack_rgb(g_ec.cur_r, g_ec.cur_g, g_ec.cur_b, buf);
    g_ec.fn_set(CMD_RGB_LIVE, buf, 4);
    g_ec.fn_set(CMD_RGB_LIVE, gate_on, 4);
    g_ec.fn_set(CMD_RGB_LIVE, br_on, 4);
    g_ec.prev[0] = buf[0];
    g_ec.prev[1] = buf[1];
    g_ec.prev[2] = buf[2];
    g_ec.has_prev = 1;
    g_ec.gate_pending = g_ec.oem_off = 0;
    g_ec.gate_armed = 1;
    g_ec.last_rgb_tick = GetTickCount64();
    ec_record_fn_bright();
}

BOOL ec_is_gate_armed(void) {
    return g_ec.gate_armed != 0;
}

/* Return FALSE for a coalesced frame. Static mode will retry the latest
 * color on the next frame before dropping back to slow Fn polling. */
BOOL ec_send_rgb(unsigned char r, unsigned char g, unsigned char b) {
    unsigned char buf[4];
    ec_apply_thermal(&r, &g, &b);
    ec_pack_rgb(r, g, b, buf);
    if (g_ec.fn_set) {
        if (g_ec.gate_pending) ec_gate_on_dark();
        if (!g_ec.gate_armed) return !g_ec.gate_pending;
        if (g_ec.has_prev && !memcmp(g_ec.prev, buf, 3)) return TRUE;
        ULONGLONG now = GetTickCount64();
        if (now < g_ec.retry_after) return TRUE;
        if (now - g_ec.last_rgb_tick < HUB_RGB_MIN_MS) return FALSE;
        g_ec.last_rgb_tick = now;
        if (g_ec.fn_set(CMD_RGB_LIVE, buf, 4) <= 0) {
            /* Never flood a busy controller. Do not cache a rejected color. */
            g_ec.retry_after = now + (++g_ec.failed_writes >= 3 ? 30000 : 1000);
            return TRUE;
        }
        g_ec.failed_writes = 0;
        g_ec.retry_after = 0;
        memcpy(g_ec.prev, buf, 3);
        g_ec.has_prev = 1;
    }
    g_ec.cur_r = r;
    g_ec.cur_g = g;
    g_ec.cur_b = b;
    return TRUE;
}

/* Idle Auto-Off / Low Battery Off: pure black + brightness 0 ONLY (ZERO OEM/0xE0 flash!). */
void ec_led_idle_sleep(void) {
    unsigned char rgb_zero[4] = { 0x00, 0x00, 0x00, 0xF0 };
    unsigned char br_off[4]   = { 0x00, 0x00, 0x00, 0xF4 };
    g_ec.cur_r = g_ec.cur_g = g_ec.cur_b = 0;
    g_ec.has_prev = 0;
    g_ec.gate_armed = g_ec.gate_pending = 0;
    g_ec.high_power_since = 0;
    g_ec.soft_dim_mult = 1.0f;
    if (!g_ec.fn_set) return;
    g_ec.last_off_tick = GetTickCount64();
    g_ec.fn_set(CMD_RGB_LIVE, rgb_zero, 4);
    g_ec.fn_set(CMD_RGB_LIVE, br_off, 4);
}

/* Explicit Mode=Off / Exit Fn+*-safe Off: darken first, pre-load OEM color, arm gate, ensure 0xF4=0. */
void ec_led_off(void) {
    unsigned char br_off[4]  = { 0x00, 0x00, 0x00, 0xF4 };
    unsigned char rgb_oem[4];
    unsigned char gate_on[4] = { 0x07, 0x10, 0x01, 0xE0 };
    g_ec.cur_r = g_ec.cur_g = g_ec.cur_b = 0;
    g_ec.has_prev = 0;
    g_ec.gate_armed = g_ec.gate_pending = 0;
    g_ec.high_power_since = 0;
    g_ec.soft_dim_mult = 1.0f;
    if (!g_ec.fn_set || g_ec.oem_off) return;
    g_ec.oem_off = 1;
    g_ec.last_off_tick = GetTickCount64();
    ec_read_oem_color();
    ec_pack_rgb(g_ec.oem_r, g_ec.oem_g, g_ec.oem_b, rgb_oem);
    g_ec.fn_set(CMD_RGB_LIVE, br_off, 4);
    g_ec.fn_set(CMD_RGB_LIVE, rgb_oem, 4);
    g_ec.fn_set(CMD_RGB_LIVE, gate_on, 4);
    g_ec.fn_set(CMD_RGB_LIVE, br_off, 4);
}

void ec_get_current_rgb(unsigned char *r, unsigned char *g, unsigned char *b) {
    if (r) *r = g_ec.cur_r;
    if (g) *g = g_ec.cur_g;
    if (b) *b = g_ec.cur_b;
}

void ec_close(void) {
    ec_led_off();
    if (g_ec.dll) {
        FreeLibrary(g_ec.dll);
        g_ec.dll = NULL;
        g_ec.fn_get_buf = NULL;
        g_ec.fn_set = NULL;
        g_ec.fn_read_cfg = NULL;
    }
}

/* Calibrated gamma 1.8 curve [0.085..1.000] so Green/Blue never cut out at 10%. */
double rgb_brightness_gain(int pct) {
    double t = (double)(hub_clamp_int(pct, 10, 100) - 10) / 90.0;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    return 0.085 + 0.915 * pow(t, 1.8);
}

void rgb_scale_calibrated(unsigned char sr, unsigned char sg, unsigned char sb,
                          int pct, double fade_mult,
                          unsigned char *or_, unsigned char *og_, unsigned char *ob_) {
    double g = rgb_brightness_gain(pct) * fade_mult;
    *or_ = (unsigned char)hub_clamp_int((int)lround((double)sr * g), 0, 255);
    *og_ = (unsigned char)hub_clamp_int((int)lround((double)sg * g), 0, 255);
    *ob_ = (unsigned char)hub_clamp_int((int)lround((double)sb * g), 0, 255);
}

/* ---------- 2. Native WASAPI Loopback (Music Sync only) ---------- */

typedef struct AudioState {
    IMMDeviceEnumerator *enumerator;
    IMMDevice           *device;
    IAudioClient        *client;
    IAudioCaptureClient *capture;
    int active;
    int is_float;
    int is_pcm16;
    int channels;
    int block_align;
    float env;
    float peak_ref;
    float slow_avg;
    float dyn_hue;
    ULONGLONG retry_after_ms;
} AudioState;

static AudioState g_audio = {0};

void audio_stop(void) {
    if (g_audio.client && g_audio.active) IAudioClient_Stop(g_audio.client);
    if (g_audio.capture)    { IAudioCaptureClient_Release(g_audio.capture); g_audio.capture = NULL; }
    if (g_audio.client)     { IAudioClient_Release(g_audio.client); g_audio.client = NULL; }
    if (g_audio.device)     { IMMDevice_Release(g_audio.device); g_audio.device = NULL; }
    if (g_audio.enumerator) { IMMDeviceEnumerator_Release(g_audio.enumerator); g_audio.enumerator = NULL; }
    g_audio.active = 0;
    g_audio.env = 0.0f;
}

BOOL audio_is_active(void) {
    return g_audio.active != 0;
}

BOOL audio_start(void) {
    HRESULT hr;
    WAVEFORMATEX *pwfx = NULL;
    BOOL ok = FALSE;

    audio_stop();
    hr = CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                          &kIID_IMMDeviceEnumerator, (void **)&g_audio.enumerator);
    if (FAILED(hr) || !g_audio.enumerator) goto fail;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(g_audio.enumerator, eRender, eConsole, &g_audio.device);
    if (FAILED(hr) || !g_audio.device) goto fail;
    hr = IMMDevice_Activate(g_audio.device, &kIID_IAudioClient, CLSCTX_ALL, NULL, (void **)&g_audio.client);
    if (FAILED(hr) || !g_audio.client) goto fail;
    hr = IAudioClient_GetMixFormat(g_audio.client, &pwfx);
    if (FAILED(hr) || !pwfx) goto fail;

    g_audio.channels = pwfx->nChannels;
    g_audio.block_align = pwfx->nBlockAlign;
    g_audio.is_float = 0;
    g_audio.is_pcm16 = 0;
    if (pwfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && pwfx->wBitsPerSample == 32) {
        g_audio.is_float = 1;
    } else if (pwfx->wFormatTag == WAVE_FORMAT_PCM && pwfx->wBitsPerSample == 16) {
        g_audio.is_pcm16 = 1;
    } else if (pwfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && pwfx->cbSize >= 22) {
        const WAVEFORMATEXTENSIBLE *ex = (const WAVEFORMATEXTENSIBLE *)pwfx;
        if (IsEqualGUID(&ex->SubFormat, &kKSDATAFORMAT_SUBTYPE_IEEE_FLOAT) && pwfx->wBitsPerSample == 32)
            g_audio.is_float = 1;
        else if (IsEqualGUID(&ex->SubFormat, &kKSDATAFORMAT_SUBTYPE_PCM) && pwfx->wBitsPerSample == 16)
            g_audio.is_pcm16 = 1;
    }
    if (!g_audio.is_float && !g_audio.is_pcm16) goto fail;

    hr = IAudioClient_Initialize(g_audio.client, AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_LOOPBACK, 1000000, 0, pwfx, NULL);
    if (FAILED(hr)) goto fail;
    hr = IAudioClient_GetService(g_audio.client, &kIID_IAudioCaptureClient, (void **)&g_audio.capture);
    if (FAILED(hr) || !g_audio.capture) goto fail;
    hr = IAudioClient_Start(g_audio.client);
    if (FAILED(hr)) goto fail;

    if (g_audio.peak_ref < 0.05f) g_audio.peak_ref = 0.08f;
    g_audio.active = 1;
    g_audio.retry_after_ms = 0;
    ok = TRUE;
fail:
    if (pwfx) CoTaskMemFree(pwfx);
    if (!ok) {
        audio_stop();
        g_audio.retry_after_ms = GetTickCount64() + 1500;
    }
    return ok;
}

float audio_poll_level(float dt_s, int sens_pct, float *out_dyn_hue) {
    UINT32 packet_len = 0;
    double sum_sq = 0.0;
    UINT64 total_frames = 0;
    float rms = 0.0f, gain, target, atk_rel, delta;
    HRESULT hr;

    if (!g_audio.active) {
        if (GetTickCount64() >= g_audio.retry_after_ms) audio_start();
        if (!g_audio.active) {
            g_audio.env *= 0.80f;
            if (out_dyn_hue) *out_dyn_hue = g_audio.dyn_hue;
            return powf(g_audio.env, 1.8f);
        }
    }

    hr = IAudioCaptureClient_GetNextPacketSize(g_audio.capture, &packet_len);
    if (FAILED(hr)) goto dev_lost;
    while (packet_len > 0) {
        BYTE *data = NULL;
        UINT32 frames = 0, i;
        DWORD flags = 0;
        hr = IAudioCaptureClient_GetBuffer(g_audio.capture, &data, &frames, &flags, NULL, NULL);
        if (FAILED(hr)) goto dev_lost;
        if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data && frames > 0) {
            int ch = g_audio.channels;
            for (i = 0; i < frames; i++) {
                float s = 0.0f;
                int c;
                if (g_audio.is_float) {
                    const float *pf = (const float *)(data + (size_t)i * (size_t)g_audio.block_align);
                    for (c = 0; c < ch; c++) s += pf[c];
                } else {
                    const short *ps = (const short *)(data + (size_t)i * (size_t)g_audio.block_align);
                    for (c = 0; c < ch; c++) s += (float)ps[c] / 32768.0f;
                }
                if (ch > 0) s /= (float)ch;
                sum_sq += (double)s * (double)s;
            }
            total_frames += frames;
        }
        IAudioCaptureClient_ReleaseBuffer(g_audio.capture, frames);
        hr = IAudioCaptureClient_GetNextPacketSize(g_audio.capture, &packet_len);
        if (FAILED(hr)) goto dev_lost;
    }

    if (total_frames > 0) rms = (float)sqrt(sum_sq / (double)total_frames);
    if (rms > g_audio.peak_ref) g_audio.peak_ref = rms;
    else {
        g_audio.peak_ref *= 0.992f;
        if (g_audio.peak_ref < 0.04f) g_audio.peak_ref = 0.04f;
    }

    /* Dynamic Music Sync hue: gentle drift + bass peak nudge */
    g_audio.dyn_hue = fmodf(g_audio.dyn_hue + dt_s * 18.0f, 360.0f);
    delta = rms - g_audio.slow_avg;
    if (delta > 0.04f) {
        float nudge = delta * 95.0f;
        if (nudge > 22.0f) nudge = 22.0f;
        g_audio.dyn_hue = fmodf(g_audio.dyn_hue + nudge, 360.0f);
    }
    g_audio.slow_avg += (rms - g_audio.slow_avg) * 0.08f;
    if (out_dyn_hue) *out_dyn_hue = g_audio.dyn_hue;

    gain = 0.45f + (float)sens_pct * 0.014f;
    target = (rms / g_audio.peak_ref) * gain;
    if (target < 0.03f) target = 0.0f;
    if (target > 1.0f) target = 1.0f;
    atk_rel = (target > g_audio.env) ? 0.55f : 0.22f;
    g_audio.env += (target - g_audio.env) * atk_rel;
    if (g_audio.env < 0.005f) g_audio.env = 0.0f;
    return powf(g_audio.env, 1.8f);

dev_lost:
    audio_stop();
    g_audio.retry_after_ms = GetTickCount64() + 1000;
    if (out_dyn_hue) *out_dyn_hue = g_audio.dyn_hue;
    return 0.0f;
}

/* ---------- 3. Screen Ambient: DXGI Desktop Duplication + GDI Fallback ---------- */

#define AMB_GRID_W  8
#define AMB_GRID_H  6
#define AMB_GDI_W   16
#define AMB_GDI_H   9

typedef struct AmbientState {
    int   active;
    int   use_gdi;
    WCHAR target_gdi[32];

    /* DXGI / D3D11 (GPU-side downsample; ZERO full-frame CPU readback) */
    ID3D11Device           *device;
    ID3D11DeviceContext    *ctx;
    IDXGIOutputDuplication *dupl;
    ID3D11Texture2D        *mip_tex;
    ID3D11ShaderResourceView *mip_srv;
    ID3D11Texture2D        *stage_tex;
    DXGI_FORMAT             tex_fmt;
    UINT                    desk_w;
    UINT                    desk_h;
    UINT                    mip_count;
    BOOL                    use_mips;
    ULONGLONG               retry_after_ms;
    DWORD                   backoff_ms;

    /* GDI fallback (16x9 DIB section, ~10 Hz) */
    HDC     scr_dc;
    HDC     mem_dc;
    HBITMAP dib;
    HGDIOBJ old_bmp;
    unsigned char *bits;
    RECT    cap_rect;
    ULONGLONG last_gdi_ms;

    /* Smoothed color */
    float r, g, b;
    BOOL  has_sample;
} AmbientState;

static AmbientState g_amb = {0};

static void amb_release_dxgi(void) {
    if (g_amb.stage_tex) { ID3D11Texture2D_Release(g_amb.stage_tex); g_amb.stage_tex = NULL; }
    if (g_amb.mip_srv)   { ID3D11ShaderResourceView_Release(g_amb.mip_srv); g_amb.mip_srv = NULL; }
    if (g_amb.mip_tex)   { ID3D11Texture2D_Release(g_amb.mip_tex); g_amb.mip_tex = NULL; }
    if (g_amb.dupl)      { IDXGIOutputDuplication_Release(g_amb.dupl); g_amb.dupl = NULL; }
    if (g_amb.ctx)       { ID3D11DeviceContext_Release(g_amb.ctx); g_amb.ctx = NULL; }
    if (g_amb.device)    { ID3D11Device_Release(g_amb.device); g_amb.device = NULL; }
    g_amb.desk_w = g_amb.desk_h = 0;
    g_amb.mip_count = 0;
    g_amb.use_mips = FALSE;
}

static void amb_release_gdi(void) {
    if (g_amb.mem_dc) {
        if (g_amb.old_bmp) { SelectObject(g_amb.mem_dc, g_amb.old_bmp); g_amb.old_bmp = NULL; }
        DeleteDC(g_amb.mem_dc);
        g_amb.mem_dc = NULL;
    }
    if (g_amb.dib)    { DeleteObject(g_amb.dib); g_amb.dib = NULL; }
    if (g_amb.scr_dc) { ReleaseDC(NULL, g_amb.scr_dc); g_amb.scr_dc = NULL; }
    g_amb.bits = NULL;
}

static void amb_update_cap_rect(void) {
    HubMonitorInfo mons[HUB_MAX_MONITORS];
    int n = display_get_monitors(mons, HUB_MAX_MONITORS);
    int i;
    SetRect(&g_amb.cap_rect, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    if (n <= 0) return;
    if (g_amb.target_gdi[0]) {
        for (i = 0; i < n; i++) {
            if (_wcsicmp(mons[i].gdi_name, g_amb.target_gdi) == 0) {
                g_amb.cap_rect = mons[i].rect;
                return;
            }
        }
    }
    for (i = 0; i < n; i++) {
        if (mons[i].is_internal) { g_amb.cap_rect = mons[i].rect; return; }
    }
    for (i = 0; i < n; i++) {
        if (mons[i].is_primary) { g_amb.cap_rect = mons[i].rect; return; }
    }
    g_amb.cap_rect = mons[0].rect;
}

static BOOL amb_init_gdi(void) {
    BITMAPINFO bmi;
    void *pv = NULL;
    amb_release_gdi();
    amb_update_cap_rect();
    g_amb.scr_dc = GetDC(NULL);
    if (!g_amb.scr_dc) return FALSE;
    g_amb.mem_dc = CreateCompatibleDC(g_amb.scr_dc);
    if (!g_amb.mem_dc) { amb_release_gdi(); return FALSE; }
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = AMB_GDI_W;
    bmi.bmiHeader.biHeight = -AMB_GDI_H;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    g_amb.dib = CreateDIBSection(g_amb.mem_dc, &bmi, DIB_RGB_COLORS, &pv, NULL, 0);
    if (!g_amb.dib || !pv) { amb_release_gdi(); return FALSE; }
    g_amb.bits = (unsigned char *)pv;
    g_amb.old_bmp = SelectObject(g_amb.mem_dc, g_amb.dib);
    SetStretchBltMode(g_amb.mem_dc, HALFTONE);
    g_amb.last_gdi_ms = 0;
    return TRUE;
}

static BOOL amb_ensure_textures(DXGI_FORMAT fmt, UINT w, UINT h) {
    D3D11_TEXTURE2D_DESC td;
    UINT support = 0;
    HRESULT hr;

    if (g_amb.stage_tex && g_amb.tex_fmt == fmt && g_amb.desk_w == w && g_amb.desk_h == h)
        return TRUE;

    if (g_amb.stage_tex) { ID3D11Texture2D_Release(g_amb.stage_tex); g_amb.stage_tex = NULL; }
    if (g_amb.mip_srv)   { ID3D11ShaderResourceView_Release(g_amb.mip_srv); g_amb.mip_srv = NULL; }
    if (g_amb.mip_tex)   { ID3D11Texture2D_Release(g_amb.mip_tex); g_amb.mip_tex = NULL; }

    g_amb.tex_fmt = fmt;
    g_amb.desk_w = w;
    g_amb.desk_h = h;
    g_amb.use_mips = FALSE;
    g_amb.mip_count = 0;

    if (fmt == DXGI_FORMAT_B8G8R8A8_UNORM || fmt == DXGI_FORMAT_R8G8B8A8_UNORM) {
        if (SUCCEEDED(ID3D11Device_CheckFormatSupport(g_amb.device, fmt, &support)) &&
            (support & D3D11_FORMAT_SUPPORT_MIP_AUTOGEN) &&
            (support & D3D11_FORMAT_SUPPORT_RENDER_TARGET)) {
            ZeroMemory(&td, sizeof(td));
            td.Width = w;
            td.Height = h;
            td.MipLevels = 0;
            td.ArraySize = 1;
            td.Format = fmt;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
            td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            hr = ID3D11Device_CreateTexture2D(g_amb.device, &td, NULL, &g_amb.mip_tex);
            if (SUCCEEDED(hr) && g_amb.mip_tex) {
                hr = ID3D11Device_CreateShaderResourceView(g_amb.device, (ID3D11Resource *)g_amb.mip_tex,
                                                           NULL, &g_amb.mip_srv);
                if (SUCCEEDED(hr) && g_amb.mip_srv) {
                    D3D11_TEXTURE2D_DESC out_td;
                    ID3D11Texture2D_GetDesc(g_amb.mip_tex, &out_td);
                    g_amb.mip_count = out_td.MipLevels;
                    g_amb.use_mips = (g_amb.mip_count > 1);
                }
            }
        }
    }

    ZeroMemory(&td, sizeof(td));
    if (g_amb.use_mips) {
        td.Width = 1;
        td.Height = 1;
    } else {
        td.Width = AMB_GRID_W;
        td.Height = AMB_GRID_H;
    }
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateTexture2D(g_amb.device, &td, NULL, &g_amb.stage_tex);
    return SUCCEEDED(hr) && g_amb.stage_tex != NULL;
}

static BOOL amb_init_dxgi(void) {
    IDXGIFactory1 *factory = NULL;
    IDXGIAdapter1 *best_adapter = NULL;
    IDXGIOutput   *best_output  = NULL;
    IDXGIOutput1  *output1      = NULL;
    D3D_FEATURE_LEVEL fl_out = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL fls[3] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1 };
    UINT ai;
    HRESULT hr;
    BOOL found = FALSE;

    amb_release_dxgi();

    hr = CreateDXGIFactory1(&kIID_IDXGIFactory1, (void **)&factory);
    if (FAILED(hr) || !factory) return FALSE;

    /* Find adapter + output matching target_gdi (or first attached output).
       Important on hybrid iGPU/dGPU laptops so DuplicateOutput succeeds! */
    for (ai = 0; !found; ai++) {
        IDXGIAdapter1 *ad = NULL;
        UINT oi;
        if (IDXGIFactory1_EnumAdapters1(factory, ai, &ad) == DXGI_ERROR_NOT_FOUND) break;
        for (oi = 0; ; oi++) {
            IDXGIOutput *out = NULL;
            DXGI_OUTPUT_DESC od;
            if (IDXGIAdapter1_EnumOutputs(ad, oi, &out) == DXGI_ERROR_NOT_FOUND) break;
            ZeroMemory(&od, sizeof(od));
            if (SUCCEEDED(IDXGIOutput_GetDesc(out, &od)) && od.AttachedToDesktop) {
                if (g_amb.target_gdi[0]) {
                    if (_wcsicmp(od.DeviceName, g_amb.target_gdi) == 0) {
                        if (best_output) IDXGIOutput_Release(best_output);
                        if (best_adapter) IDXGIAdapter1_Release(best_adapter);
                        best_adapter = ad; IDXGIAdapter1_AddRef(best_adapter);
                        best_output = out; IDXGIOutput_AddRef(best_output);
                        found = TRUE;
                        IDXGIOutput_Release(out);
                        break;
                    }
                }
                if (!best_output) {
                    best_adapter = ad; IDXGIAdapter1_AddRef(best_adapter);
                    best_output = out; IDXGIOutput_AddRef(best_output);
                }
            }
            IDXGIOutput_Release(out);
        }
        IDXGIAdapter1_Release(ad);
    }

    IDXGIFactory1_Release(factory);
    if (!best_adapter || !best_output) {
        if (best_output) IDXGIOutput_Release(best_output);
        if (best_adapter) IDXGIAdapter1_Release(best_adapter);
        return FALSE;
    }

    hr = D3D11CreateDevice((IDXGIAdapter *)best_adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL,
                           D3D11_CREATE_DEVICE_BGRA_SUPPORT, fls, 3, D3D11_SDK_VERSION,
                           &g_amb.device, &fl_out, &g_amb.ctx);
    if (FAILED(hr) || !g_amb.device || !g_amb.ctx) {
        IDXGIOutput_Release(best_output);
        IDXGIAdapter1_Release(best_adapter);
        amb_release_dxgi();
        return FALSE;
    }

    hr = IDXGIOutput_QueryInterface(best_output, &kIID_IDXGIOutput1, (void **)&output1);
    IDXGIOutput_Release(best_output);
    IDXGIAdapter1_Release(best_adapter);
    if (FAILED(hr) || !output1) {
        amb_release_dxgi();
        return FALSE;
    }

    hr = IDXGIOutput1_DuplicateOutput(output1, (IUnknown *)g_amb.device, &g_amb.dupl);
    IDXGIOutput1_Release(output1);
    if (FAILED(hr) || !g_amb.dupl) {
        amb_release_dxgi();
        return FALSE;
    }

    g_amb.backoff_ms = 500;
    g_amb.retry_after_ms = 0;
    return TRUE;
}

static void amb_decode_pixel(DXGI_FORMAT fmt, const unsigned char *p, float *r, float *g, float *b) {
    if (fmt == DXGI_FORMAT_B8G8R8A8_UNORM || fmt == DXGI_FORMAT_B8G8R8X8_UNORM) {
        *b = (float)p[0]; *g = (float)p[1]; *r = (float)p[2];
    } else if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM) {
        *r = (float)p[0]; *g = (float)p[1]; *b = (float)p[2];
    } else if (fmt == DXGI_FORMAT_R10G10B10A2_UNORM) {
        uint32_t v;
        memcpy(&v, p, sizeof(v));
        *r = (float)(v & 0x3FFu) * (255.0f / 1023.0f);
        *g = (float)((v >> 10) & 0x3FFu) * (255.0f / 1023.0f);
        *b = (float)((v >> 20) & 0x3FFu) * (255.0f / 1023.0f);
    } else {
        *r = *g = *b = 0.0f;
    }
}

static void amb_smooth_and_boost(float tr, float tg, float tb, int smooth_pct,
                                 unsigned char *out_r, unsigned char *out_g, unsigned char *out_b) {
    float h, s, v, alpha;
    hub_rgb_to_hsv(tr / 255.0f, tg / 255.0f, tb / 255.0f, &h, &s, &v);
    s = hub_clamp_f(s * 1.45f, 0.0f, 1.0f);
    if (s > 0.12f && v > 0.08f) v = 1.0f;
    else v = hub_clamp_f(v * 1.2f, 0.0f, 1.0f);
    hub_hsv_to_rgb(h, s, v, &tr, &tg, &tb);
    tr *= 255.0f; tg *= 255.0f; tb *= 255.0f;

    alpha = 0.35f - (float)smooth_pct * 0.0028f;
    alpha = hub_clamp_f(alpha, 0.06f, 0.35f);
    if (!g_amb.has_sample) {
        g_amb.r = tr; g_amb.g = tg; g_amb.b = tb;
        g_amb.has_sample = TRUE;
    } else {
        g_amb.r += (tr - g_amb.r) * alpha;
        g_amb.g += (tg - g_amb.g) * alpha;
        g_amb.b += (tb - g_amb.b) * alpha;
    }
    *out_r = (unsigned char)hub_clamp_int((int)lroundf(g_amb.r), 0, 255);
    *out_g = (unsigned char)hub_clamp_int((int)lroundf(g_amb.g), 0, 255);
    *out_b = (unsigned char)hub_clamp_int((int)lroundf(g_amb.b), 0, 255);
}

BOOL ambient_start(const WCHAR *target_gdi_name) {
    ambient_stop();
    if (target_gdi_name && target_gdi_name[0]) {
        wcsncpy(g_amb.target_gdi, target_gdi_name, 31);
        g_amb.target_gdi[31] = L'\0';
    } else {
        g_amb.target_gdi[0] = L'\0';
    }
    g_amb.active = 1;
    g_amb.has_sample = FALSE;
    g_amb.backoff_ms = 500;
    g_amb.retry_after_ms = 0;

    if (amb_init_dxgi()) {
        g_amb.use_gdi = 0;
        return TRUE;
    }
    /* Automatic GDI fallback only if DXGI initialization genuinely fails */
    if (amb_init_gdi()) {
        g_amb.use_gdi = 1;
        return TRUE;
    }
    g_amb.active = 0;
    return FALSE;
}

void ambient_stop(void) {
    amb_release_dxgi();
    amb_release_gdi();
    g_amb.active = 0;
    g_amb.use_gdi = 0;
    g_amb.has_sample = FALSE;
}

const wchar_t *ambient_backend_name(void) {
    return g_amb.use_gdi ? L"GDI" : L"DXGI";
}

static BOOL amb_sample_dxgi(float *out_r, float *out_g, float *out_b) {
    IDXGIResource *res = NULL;
    ID3D11Texture2D *frame = NULL;
    DXGI_OUTDUPL_FRAME_INFO fi;
    D3D11_TEXTURE2D_DESC td;
    D3D11_MAPPED_SUBRESOURCE mapped;
    HRESULT hr;
    BOOL got_color = FALSE;

    if (!g_amb.dupl) {
        ULONGLONG now = GetTickCount64();
        if (now < g_amb.retry_after_ms) return FALSE;
        if (!amb_init_dxgi()) {
            g_amb.retry_after_ms = now + g_amb.backoff_ms;
            if (g_amb.backoff_ms < 2000) g_amb.backoff_ms *= 2;
            return FALSE;
        }
    }

    ZeroMemory(&fi, sizeof(fi));
    hr = IDXGIOutputDuplication_AcquireNextFrame(g_amb.dupl, 20, &fi, &res);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        return FALSE; /* Skip update cleanly: saves CPU & EC */
    }
    if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_INVALID_CALL || FAILED(hr)) {
        amb_release_dxgi();
        g_amb.retry_after_ms = GetTickCount64() + g_amb.backoff_ms;
        if (g_amb.backoff_ms < 2000) g_amb.backoff_ms *= 2;
        return FALSE;
    }

    hr = IDXGIResource_QueryInterface(res, &kIID_ID3D11Texture2D, (void **)&frame);
    IDXGIResource_Release(res);
    if (FAILED(hr) || !frame) {
        IDXGIOutputDuplication_ReleaseFrame(g_amb.dupl);
        return FALSE;
    }

    ID3D11Texture2D_GetDesc(frame, &td);
    if (!amb_ensure_textures(td.Format, td.Width, td.Height)) {
        ID3D11Texture2D_Release(frame);
        IDXGIOutputDuplication_ReleaseFrame(g_amb.dupl);
        return FALSE;
    }

    if (g_amb.use_mips && g_amb.mip_tex && g_amb.mip_srv && g_amb.mip_count > 1) {
        /* Full GPU mipmap chain down to 1x1 — ZERO full-res CPU copy! */
        ID3D11DeviceContext_CopySubresourceRegion(g_amb.ctx, (ID3D11Resource *)g_amb.mip_tex,
                                                  0, 0, 0, 0, (ID3D11Resource *)frame, 0, NULL);
        ID3D11DeviceContext_GenerateMips(g_amb.ctx, g_amb.mip_srv);
        ID3D11DeviceContext_CopySubresourceRegion(g_amb.ctx, (ID3D11Resource *)g_amb.stage_tex,
                                                  0, 0, 0, 0, (ID3D11Resource *)g_amb.mip_tex,
                                                  g_amb.mip_count - 1, NULL);
        ID3D11Texture2D_Release(frame);
        IDXGIOutputDuplication_ReleaseFrame(g_amb.dupl);

        ZeroMemory(&mapped, sizeof(mapped));
        if (SUCCEEDED(ID3D11DeviceContext_Map(g_amb.ctx, (ID3D11Resource *)g_amb.stage_tex,
                                              0, D3D11_MAP_READ, 0, &mapped))) {
            amb_decode_pixel(td.Format, (const unsigned char *)mapped.pData, out_r, out_g, out_b);
            ID3D11DeviceContext_Unmap(g_amb.ctx, (ID3D11Resource *)g_amb.stage_tex, 0);
            got_color = TRUE;
        }
    } else {
        /* Format-universal fallback: 8x6 single-pixel GPU copies (48 pixels total) */
        UINT gx, gy;
        for (gy = 0; gy < AMB_GRID_H; gy++) {
            UINT sy = ((gy * 2 + 1) * td.Height) / (AMB_GRID_H * 2);
            for (gx = 0; gx < AMB_GRID_W; gx++) {
                UINT sx = ((gx * 2 + 1) * td.Width) / (AMB_GRID_W * 2);
                D3D11_BOX box = { sx, sy, 0, sx + 1, sy + 1, 1 };
                ID3D11DeviceContext_CopySubresourceRegion(g_amb.ctx, (ID3D11Resource *)g_amb.stage_tex,
                                                          0, gx, gy, 0, (ID3D11Resource *)frame, 0, &box);
            }
        }
        ID3D11Texture2D_Release(frame);
        IDXGIOutputDuplication_ReleaseFrame(g_amb.dupl);

        ZeroMemory(&mapped, sizeof(mapped));
        if (SUCCEEDED(ID3D11DeviceContext_Map(g_amb.ctx, (ID3D11Resource *)g_amb.stage_tex,
                                              0, D3D11_MAP_READ, 0, &mapped))) {
            double sr = 0.0, sg = 0.0, sb = 0.0, sw = 0.0;
            const unsigned char *base = (const unsigned char *)mapped.pData;
            for (gy = 0; gy < AMB_GRID_H; gy++) {
                const unsigned char *row = base + (size_t)gy * mapped.RowPitch;
                for (gx = 0; gx < AMB_GRID_W; gx++) {
                    float pr, pg, pb, mx, mn, wt;
                    amb_decode_pixel(td.Format, row + gx * 4, &pr, &pg, &pb);
                    mx = pr > pg ? (pr > pb ? pr : pb) : (pg > pb ? pg : pb);
                    mn = pr < pg ? (pr < pb ? pr : pb) : (pg < pb ? pg : pb);
                    wt = 0.2f + (mx - mn) / 255.0f;
                    sr += pr * wt; sg += pg * wt; sb += pb * wt; sw += wt;
                }
            }
            ID3D11DeviceContext_Unmap(g_amb.ctx, (ID3D11Resource *)g_amb.stage_tex, 0);
            if (sw > 0.0) {
                *out_r = (float)(sr / sw);
                *out_g = (float)(sg / sw);
                *out_b = (float)(sb / sw);
                got_color = TRUE;
            }
        }
    }
    return got_color;
}

static BOOL amb_sample_gdi(float *out_r, float *out_g, float *out_b) {
    ULONGLONG now = GetTickCount64();
    int w, h, i;
    double sr = 0.0, sg = 0.0, sb = 0.0, sw = 0.0;
    if (!g_amb.scr_dc || !g_amb.mem_dc || !g_amb.bits) return FALSE;
    if ((now - g_amb.last_gdi_ms) < 100ULL) return FALSE; /* ~10 Hz cap */
    g_amb.last_gdi_ms = now;
    w = g_amb.cap_rect.right - g_amb.cap_rect.left;
    h = g_amb.cap_rect.bottom - g_amb.cap_rect.top;
    if (w <= 0 || h <= 0) return FALSE;
    StretchBlt(g_amb.mem_dc, 0, 0, AMB_GDI_W, AMB_GDI_H,
               g_amb.scr_dc, g_amb.cap_rect.left, g_amb.cap_rect.top, w, h, SRCCOPY);
    for (i = 0; i < AMB_GDI_W * AMB_GDI_H; i++) {
        float pb = (float)g_amb.bits[i * 4 + 0];
        float pg = (float)g_amb.bits[i * 4 + 1];
        float pr = (float)g_amb.bits[i * 4 + 2];
        float mx = pr > pg ? (pr > pb ? pr : pb) : (pg > pb ? pg : pb);
        float mn = pr < pg ? (pr < pb ? pr : pb) : (pg < pb ? pg : pb);
        float wt = 0.2f + (mx - mn) / 255.0f;
        sr += pr * wt; sg += pg * wt; sb += pb * wt; sw += wt;
    }
    if (sw <= 0.0) return FALSE;
    *out_r = (float)(sr / sw);
    *out_g = (float)(sg / sw);
    *out_b = (float)(sb / sw);
    return TRUE;
}

BOOL ambient_sample(int smooth_pct, unsigned char fallback_r,
                    unsigned char fallback_g, unsigned char fallback_b,
                    unsigned char *out_r, unsigned char *out_g, unsigned char *out_b) {
    float tr = 0.0f, tg = 0.0f, tb = 0.0f;
    BOOL updated = FALSE;
    if (g_amb.active) {
        updated = g_amb.use_gdi ? amb_sample_gdi(&tr, &tg, &tb)
                                : amb_sample_dxgi(&tr, &tg, &tb);
    }
    if (updated) {
        amb_smooth_and_boost(tr, tg, tb, smooth_pct, out_r, out_g, out_b);
        return TRUE;
    }
    if (g_amb.has_sample) {
        *out_r = (unsigned char)hub_clamp_int((int)lroundf(g_amb.r), 0, 255);
        *out_g = (unsigned char)hub_clamp_int((int)lroundf(g_amb.g), 0, 255);
        *out_b = (unsigned char)hub_clamp_int((int)lroundf(g_amb.b), 0, 255);
    } else {
        *out_r = fallback_r;
        *out_g = fallback_g;
        *out_b = fallback_b;
    }
    return FALSE;
}
