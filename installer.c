#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS

#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <objbase.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* ---- Resource IDs (installer.rc) ---- */
#define IDI_APPICON        101
#define IDR_APP_EXE        201
#define IDR_LICENSE        202
#define IDR_FONT_REG       203
#define IDR_FONT_SEMI      204
#define IDR_FONT_MED       205

/* ---- Target app constants (matches rgb_key.c; preserves v1.x install/reg keys for seamless upgrade) ---- */
#define APP_NAME           L"Aspire 7 Pro Hub"
#define APP_VERSION        L"2.0.1"
#define APP_PUBLISHER      L"lghtnglly"
#define APP_WND_CLASS      L"AcerAspire7Pro_RGBKey_Wnd"
#define APP_IDM_EXIT       106
#define APP_EXE_NAME       L"rgb_key.exe"
#define UNINST_EXE_NAME    L"uninstall.exe"
#define RUN_VALUE_NAME     L"Aspire7ProRGB"
#define UNINST_REG_KEY     L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Aspire7ProRGB"
#define RUN_REG_KEY        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"

/* ---- DWM attributes ---- */
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

/* ---- Stitch Dark Mode palette (matches rgb_key.c v1.8.0) ---- */
#define COL_BG             RGB(0x0E, 0x10, 0x15)
#define COL_SURFACE        RGB(0x16, 0x19, 0x22)
#define COL_HOVER          RGB(0x25, 0x2A, 0x38)
#define COL_BORDER         RGB(0x23, 0x27, 0x34)
#define COL_TEXT           RGB(0xF3, 0xF4, 0xF6)
#define COL_TEXT_SEC       RGB(0x9C, 0xA3, 0xAF)
#define COL_TEXT_MUTED     RGB(0x6B, 0x72, 0x80)
#define COL_ACCENT         RGB(0x00, 0xC8, 0xFF)
#define COL_ACCENT_DARK    RGB(0x00, 0x24, 0x2E)
#define COL_ERR            RGB(0xFF, 0x55, 0x55)

/* ---- Layout (96 DPI logical px) ---- */
#define WIN_W              468
#define WIN_H              368
#define PAD_X              20
#define HEADER_H           56
#define FOOTER_H           54

/* ---- Child control IDs ---- */
#define IDC_LICENSE_EDIT   301

/* ---- Hit regions ---- */
enum {
    HIT_NONE = 0,
    HIT_LANG_EN,
    HIT_LANG_ID,
    HIT_ACCEPT,
    HIT_CHK_DESKTOP,
    HIT_CHK_STARTMENU,
    HIT_CHK_STARTUP,
    HIT_CHK_LAUNCH,
    HIT_BTN_BACK,
    HIT_BTN_NEXT,
    HIT_BTN_CANCEL
};

/* ---- Pages ---- */
enum {
    PAGE_WELCOME = 0,
    PAGE_LICENSE = 1,
    PAGE_OPTIONS = 2,
    PAGE_FINISH  = 3
};

/* ---- Application state ---- */
typedef struct {
    HINSTANCE hInst;
    HWND      hwnd;
    HWND      hEditLicense;
    HICON     hIconBig;
    HICON     hIconSmall;
    HFONT     fTitle;
    HFONT     fHead;
    HFONT     fBody;
    HFONT     fSmall;
    HFONT     fMono;
    HBRUSH    brSurface;
    HANDLE    hFontReg;
    HANDLE    hFontSemi;
    HANDLE    hFontMed;
    int       hasPoppins;

    int       dpi;
    int       lang;          /* 0 = English, 1 = Bahasa Indonesia */
    int       page;
    int       hoverId;

    int       accepted;
    int       optDesktop;
    int       optStartMenu;
    int       optStartup;
    int       optLaunch;

    int       installOk;
    wchar_t   installDir[MAX_PATH];
    wchar_t   statusMsg[256];
    wchar_t  *licenseText;
} InstallerState;

static InstallerState g_st;

/* ---- DPI helper ---- */
static int S(int px) {
    return MulDiv(px, g_st.dpi, 96);
}

/* ---- Formal bilingual helper ---- */
static const wchar_t *T(const wchar_t *en, const wchar_t *id) {
    return g_st.lang == 1 ? id : en;
}

/* ---- Font helper ---- */
static HFONT make_font(const wchar_t *face, int pt, int weight) {
    int h = -MulDiv(pt, g_st.dpi, 72);
    return CreateFontW(h, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

/* ---- Rounded rect drawing helpers ---- */
static void draw_round_box(HDC hdc, const RECT *rc, int rad, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN   pn = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pn);
    RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, rad * 2, rad * 2);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pn);
}

static void draw_text_rect(HDC hdc, const wchar_t *s, const RECT *rc, HFONT f, COLORREF c, UINT fmt) {
    RECT r = *rc;
    HGDIOBJ of = SelectObject(hdc, f);
    SetTextColor(hdc, c);
    SetBkMode(hdc, TRANSPARENT);
    DrawTextW(hdc, s, -1, &r, fmt);
    SelectObject(hdc, of);
}

static void draw_check_row(HDC hdc, const RECT *rc, int checked, int hover, const wchar_t *label, const wchar_t *sub) {
    int box = S(16);
    int bx = rc->left;
    int by = rc->top + (sub ? S(2) : (rc->bottom - rc->top - box) / 2);
    RECT brc = { bx, by, bx + box, by + box };

    draw_round_box(hdc, &brc, S(4),
                   checked ? COL_ACCENT : (hover ? COL_HOVER : COL_SURFACE),
                   checked ? COL_ACCENT : (hover ? COL_TEXT_SEC : COL_BORDER));

    if (checked) {
        HPEN pen = CreatePen(PS_SOLID, (S(2) > 1 ? S(2) : 2), RGB(0x0A, 0x10, 0x14));
        HGDIOBJ op = SelectObject(hdc, pen);
        MoveToEx(hdc, bx + S(4), by + S(8), NULL);
        LineTo(hdc, bx + S(7), by + S(11));
        LineTo(hdc, bx + S(12), by + S(5));
        SelectObject(hdc, op);
        DeleteObject(pen);
    }

    RECT tr = { bx + box + S(10), rc->top, rc->right, rc->bottom };
    if (sub) {
        RECT t1 = { tr.left, tr.top, tr.right, tr.top + S(18) };
        RECT t2 = { tr.left, tr.top + S(18), tr.right, tr.bottom };
        draw_text_rect(hdc, label, &t1, g_st.fBody, COL_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        draw_text_rect(hdc, sub, &t2, g_st.fSmall, COL_TEXT_MUTED, DT_LEFT | DT_WORDBREAK);
    } else {
        draw_text_rect(hdc, label, &tr, g_st.fBody, COL_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }
}

/* ---- Paths & directories ---- */
static void get_default_install_dir(wchar_t out[MAX_PATH]) {
    wchar_t local[MAX_PATH] = {0};
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, local)) && local[0]) {
        swprintf(out, MAX_PATH, L"%s\\Programs\\Aspire 7 Pro RGB", local);
    } else {
        wcscpy(out, L"C:\\Program Files\\Aspire 7 Pro RGB");
    }
}

static int ensure_dir_recursive(const wchar_t *path) {
    wchar_t tmp[MAX_PATH];
    size_t len;
    if (!path || !path[0]) return 0;
    wcsncpy(tmp, path, MAX_PATH - 1);
    tmp[MAX_PATH - 1] = L'\0';
    len = wcslen(tmp);
    while (len > 3 && (tmp[len - 1] == L'\\' || tmp[len - 1] == L'/')) {
        tmp[--len] = L'\0';
    }
    for (wchar_t *p = tmp + 3; *p; p++) {
        if (*p == L'\\' || *p == L'/') {
            wchar_t ch = *p;
            *p = L'\0';
            CreateDirectoryW(tmp, NULL);
            *p = ch;
        }
    }
    if (!CreateDirectoryW(tmp, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        return 0;
    }
    return 1;
}

static int get_shortcut_path(int csidl, wchar_t out[MAX_PATH]) {
    wchar_t base[MAX_PATH] = {0};
    if (FAILED(SHGetFolderPathW(NULL, csidl, NULL, SHGFP_TYPE_CURRENT, base)) || !base[0]) return 0;
    if (csidl == CSIDL_PROGRAMS) {
        swprintf(out, MAX_PATH, L"%s\\%s.lnk", base, APP_NAME);
    } else {
        swprintf(out, MAX_PATH, L"%s\\%s.lnk", base, APP_NAME);
    }
    return 1;
}

/* ---- Resource loader ---- */
static const void *load_rcdata(int id, DWORD *outSize) {
    HRSRC hr = FindResourceW(g_st.hInst, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!hr) return NULL;
    DWORD sz = SizeofResource(g_st.hInst, hr);
    HGLOBAL hg = LoadResource(g_st.hInst, hr);
    if (!hg || sz == 0) return NULL;
    const void *p = LockResource(hg);
    if (!p) return NULL;
    if (outSize) *outSize = sz;
    return p;
}

static int write_file_all(const wchar_t *path, const void *data, DWORD size) {
    HANDLE hf = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) return 0;
    DWORD written = 0;
    BOOL ok = WriteFile(hf, data, size, &written, NULL);
    CloseHandle(hf);
    return (ok && written == size) ? 1 : 0;
}

/* ---- Build license + permissions text ---- */
static void build_license_text(void) {
    DWORD licSz = 0;
    const char *licUtf8 = (const char *)load_rcdata(IDR_LICENSE, &licSz);
    wchar_t *mitW = NULL;

    if (licUtf8 && licSz > 0) {
        int need = MultiByteToWideChar(CP_UTF8, 0, licUtf8, (int)licSz, NULL, 0);
        if (need > 0) {
            mitW = (wchar_t *)calloc((size_t)need + 1, sizeof(wchar_t));
            if (mitW) {
                MultiByteToWideChar(CP_UTF8, 0, licUtf8, (int)licSz, mitW, need);
            }
        }
    }

    /* Convert LF to CRLF for EDIT control */
    size_t mitCrlfCap = mitW ? (wcslen(mitW) * 2 + 1) : 16;
    wchar_t *mitCrlf = (wchar_t *)calloc(mitCrlfCap, sizeof(wchar_t));
    if (mitW && mitCrlf) {
        size_t j = 0;
        for (size_t i = 0; mitW[i]; i++) {
            if (mitW[i] == L'\n' && (i == 0 || mitW[i - 1] != L'\r')) {
                mitCrlf[j++] = L'\r';
            }
            mitCrlf[j++] = mitW[i];
        }
        mitCrlf[j] = L'\0';
    }
    free(mitW);

    const wchar_t *headerEn =
        L"INSTALLATION PERMISSIONS SUMMARY\r\n"
        L"---------------------------------\r\n"
        L"1. Per-user installation: Files are placed in %LocalAppData%\\Programs\\Aspire 7 Pro RGB "
        L"(seamless upgrade from v1.x). Administrator privileges are not required.\r\n"
        L"2. Optional shortcuts and startup: Shortcuts and the Windows startup entry are created only "
        L"if selected in the next step.\r\n"
        L"3. Hardware access: Communicates only with the installed OEM InsydeDCHU.dll using volatile "
        L"runtime commands. No Flash/EEPROM writes are performed and no OEM files or services are modified.\r\n"
        L"4. Display and power: Uses standard Windows display APIs (QueryDisplayConfig, SetDeviceGammaRamp, "
        L"ChangeDisplaySettingsExW) and read-only window/battery queries. No hooks or injection.\r\n"
        L"5. Privacy: No telemetry, analytics, or keystroke logging is performed.\r\n"
        L"6. Updates: Optional check against GitHub Releases (lghtnglly/aspire7-pro-rgb) over HTTPS.\r\n\r\n"
        L"MIT LICENSE\r\n"
        L"---------------------------------\r\n";

    const wchar_t *headerId =
        L"RINGKASAN IZIN INSTALASI\r\n"
        L"---------------------------------\r\n"
        L"1. Instalasi per pengguna: Berkas disimpan di %LocalAppData%\\Programs\\Aspire 7 Pro RGB "
        L"(pembaruan langsung dari v1.x). Hak akses Administrator tidak diperlukan.\r\n"
        L"2. Pintasan dan startup opsional: Pintasan serta entri mulai bersama Windows hanya dibuat "
        L"apabila Anda memilihnya pada langkah berikutnya.\r\n"
        L"3. Akses perangkat keras: Hanya berkomunikasi dengan OEM InsydeDCHU.dll melalui perintah "
        L"sementara (volatil). Tidak menulis ke Flash/EEPROM dan tidak mengubah berkas atau layanan OEM.\r\n"
        L"4. Layar dan daya: Menggunakan API layar standar Windows dan pembacaan jendela/baterai "
        L"hanya-baca. Tanpa hook maupun injeksi.\r\n"
        L"5. Privasi: Tidak ada telemetri, analitik, atau perekaman tombol.\r\n"
        L"6. Pembaruan: Pemeriksaan opsional ke GitHub Releases (lghtnglly/aspire7-pro-rgb) melalui HTTPS.\r\n\r\n"
        L"LISENSI MIT\r\n"
        L"---------------------------------\r\n";

    const wchar_t *hdr = T(headerEn, headerId);
    size_t total = wcslen(hdr) + (mitCrlf ? wcslen(mitCrlf) : 0) + 1;
    free(g_st.licenseText);
    g_st.licenseText = (wchar_t *)calloc(total, sizeof(wchar_t));
    if (g_st.licenseText) {
        wcscpy(g_st.licenseText, hdr);
        if (mitCrlf) wcscat(g_st.licenseText, mitCrlf);
    }
    free(mitCrlf);

    if (g_st.hEditLicense) {
        SetWindowTextW(g_st.hEditLicense, g_st.licenseText ? g_st.licenseText : L"");
    }
}

/* ---- Gracefully stop running rgb_key.exe ---- */
static int is_process_running(const wchar_t *exeName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    int found = 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exeName) == 0) {
                found = 1;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

static void stop_running_app(void) {
    HWND hApp = FindWindowW(APP_WND_CLASS, NULL);
    if (hApp) {
        PostMessageW(hApp, WM_COMMAND, MAKEWPARAM(APP_IDM_EXIT, 0), 0);
    }
    for (int i = 0; i < 40; i++) {
        if (!is_process_running(APP_EXE_NAME)) return;
        Sleep(100);
    }
}

/* ---- COM shortcut creation ---- */
static int create_shortcut(const wchar_t *lnkPath, const wchar_t *targetExe,
                           const wchar_t *workDir, const wchar_t *desc) {
    IShellLinkW *psl = NULL;
    IPersistFile *ppf = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IShellLinkW, (void **)&psl);
    if (FAILED(hr) || !psl) return 0;

    IShellLinkW_SetPath(psl, targetExe);
    IShellLinkW_SetWorkingDirectory(psl, workDir);
    IShellLinkW_SetIconLocation(psl, targetExe, 0);
    if (desc) IShellLinkW_SetDescription(psl, desc);

    hr = IShellLinkW_QueryInterface(psl, &IID_IPersistFile, (void **)&ppf);
    if (SUCCEEDED(hr) && ppf) {
        hr = IPersistFile_Save(ppf, lnkPath, TRUE);
        IPersistFile_Release(ppf);
    }
    IShellLinkW_Release(psl);
    return SUCCEEDED(hr) ? 1 : 0;
}

/* ---- Registry helpers ---- */
static void set_startup_reg(int enable, const wchar_t *exePath) {
    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_REG_KEY, 0, KEY_SET_VALUE, &hk) != ERROR_SUCCESS) return;
    if (enable && exePath && exePath[0]) {
        wchar_t val[MAX_PATH + 16];
        swprintf(val, MAX_PATH + 16, L"\"%s\" --tray", exePath);
        RegSetValueExW(hk, RUN_VALUE_NAME, 0, REG_SZ, (const BYTE *)val,
                       (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(hk, RUN_VALUE_NAME);
    }
    RegCloseKey(hk);
}

static void write_uninstall_reg(const wchar_t *dir, const wchar_t *exePath, const wchar_t *uninstPath, DWORD sizeKb) {
    HKEY hk = NULL;
    DWORD disp = 0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINST_REG_KEY, 0, NULL, 0,
                        KEY_SET_VALUE, NULL, &hk, &disp) != ERROR_SUCCESS) return;

    wchar_t icon[MAX_PATH + 8];
    wchar_t ucmd[MAX_PATH + 24];
    DWORD one = 1;
    swprintf(icon, MAX_PATH + 8, L"%s,0", exePath);
    swprintf(ucmd, MAX_PATH + 24, L"\"%s\" --uninstall", uninstPath);

    RegSetValueExW(hk, L"DisplayName", 0, REG_SZ, (const BYTE *)APP_NAME,
                   (DWORD)((wcslen(APP_NAME) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"DisplayVersion", 0, REG_SZ, (const BYTE *)APP_VERSION,
                   (DWORD)((wcslen(APP_VERSION) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"Publisher", 0, REG_SZ, (const BYTE *)APP_PUBLISHER,
                   (DWORD)((wcslen(APP_PUBLISHER) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"DisplayIcon", 0, REG_SZ, (const BYTE *)icon,
                   (DWORD)((wcslen(icon) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"UninstallString", 0, REG_SZ, (const BYTE *)ucmd,
                   (DWORD)((wcslen(ucmd) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"InstallLocation", 0, REG_SZ, (const BYTE *)dir,
                   (DWORD)((wcslen(dir) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"NoModify", 0, REG_DWORD, (const BYTE *)&one, sizeof(one));
    RegSetValueExW(hk, L"NoRepair", 0, REG_DWORD, (const BYTE *)&one, sizeof(one));
    RegSetValueExW(hk, L"EstimatedSize", 0, REG_DWORD, (const BYTE *)&sizeKb, sizeof(sizeKb));
    RegCloseKey(hk);
}

/* ---- Execute install ---- */
static int perform_install(void) {
    DWORD exeSz = 0, licSz = 0;
    const void *exeData = load_rcdata(IDR_APP_EXE, &exeSz);
    const void *licData = load_rcdata(IDR_LICENSE, &licSz);
    if (!exeData || exeSz < 20480) {
        wcscpy(g_st.statusMsg, T(L"Embedded application package is missing or invalid.",
                                 L"Paket aplikasi tertanam tidak ditemukan atau tidak valid."));
        return 0;
    }

    stop_running_app();

    if (!ensure_dir_recursive(g_st.installDir)) {
        wcscpy(g_st.statusMsg, T(L"Unable to create installation directory.",
                                 L"Tidak dapat membuat direktori instalasi."));
        return 0;
    }

    wchar_t exePath[MAX_PATH], licPath[MAX_PATH], uninstPath[MAX_PATH], selfPath[MAX_PATH];
    swprintf(exePath, MAX_PATH, L"%s\\%s", g_st.installDir, APP_EXE_NAME);
    swprintf(licPath, MAX_PATH, L"%s\\LICENSE", g_st.installDir);
    swprintf(uninstPath, MAX_PATH, L"%s\\%s", g_st.installDir, UNINST_EXE_NAME);
    GetModuleFileNameW(NULL, selfPath, MAX_PATH);

    if (!write_file_all(exePath, exeData, exeSz)) {
        wcscpy(g_st.statusMsg, T(L"Unable to write rgb_key.exe. Please close the running app and retry.",
                                 L"Tidak dapat menulis rgb_key.exe. Harap tutup aplikasi yang berjalan dan coba lagi."));
        return 0;
    }
    if (licData && licSz > 0) {
        write_file_all(licPath, licData, licSz);
    }
    if (_wcsicmp(selfPath, uninstPath) != 0) {
        CopyFileW(selfPath, uninstPath, FALSE);
    }

    wchar_t lnk[MAX_PATH];
    if (g_st.optDesktop && get_shortcut_path(CSIDL_DESKTOPDIRECTORY, lnk)) {
        create_shortcut(lnk, exePath, g_st.installDir, APP_NAME);
    }
    if (g_st.optStartMenu && get_shortcut_path(CSIDL_PROGRAMS, lnk)) {
        create_shortcut(lnk, exePath, g_st.installDir, APP_NAME);
    }

    set_startup_reg(g_st.optStartup, exePath);
    write_uninstall_reg(g_st.installDir, exePath, uninstPath, (exeSz + 1023) / 1024 + 128);

    wcscpy(g_st.statusMsg, T(L"Aspire 7 Pro Hub v2.0.1 has been installed successfully.",
                             L"Aspire 7 Pro Hub v2.0.1 telah berhasil dipasang."));
    return 1;
}

/* ---- Built-in Uninstaller (--uninstall) ---- */
static int detect_installed_lang(const wchar_t *dir) {
    wchar_t ini[MAX_PATH];
    swprintf(ini, MAX_PATH, L"%s\\rgb_key.ini", dir);
    int l = GetPrivateProfileIntW(L"settings", L"lang", 0, ini);
    return (l == 1) ? 1 : 0;
}

static int run_uninstaller(void) {
    wchar_t selfPath[MAX_PATH], dir[MAX_PATH];
    GetModuleFileNameW(NULL, selfPath, MAX_PATH);
    wcscpy(dir, selfPath);
    wchar_t *sl = wcsrchr(dir, L'\\');
    if (sl) *sl = L'\0';

    int lang = detect_installed_lang(dir);
    const wchar_t *msg = lang
        ? L"Apakah Anda yakin ingin menghapus Aspire 7 Pro Hub dari perangkat ini?"
        : L"Are you sure you want to uninstall Aspire 7 Pro Hub from this computer?";
    const wchar_t *cap = lang
        ? L"Penghapusan Aspire 7 Pro Hub"
        : L"Uninstall Aspire 7 Pro Hub";

    if (MessageBoxW(NULL, msg, cap, MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES) {
        return 0;
    }

    stop_running_app();

    wchar_t p[MAX_PATH];
    if (get_shortcut_path(CSIDL_DESKTOPDIRECTORY, p)) DeleteFileW(p);
    if (get_shortcut_path(CSIDL_PROGRAMS, p)) DeleteFileW(p);

    set_startup_reg(0, NULL);
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINST_REG_KEY);

    /* Remove files except self, then schedule self-delete + empty dir removal */
    swprintf(p, MAX_PATH, L"%s\\%s", dir, APP_EXE_NAME);
    DeleteFileW(p);
    swprintf(p, MAX_PATH, L"%s\\LICENSE", dir);
    DeleteFileW(p);
    swprintf(p, MAX_PATH, L"%s\\rgb_key.ini", dir);
    DeleteFileW(p);

    wchar_t cmd[MAX_PATH * 3];
    swprintf(cmd, MAX_PATH * 3,
             L"cmd.exe /c for /l %%i in (1,1,15) do (del /f /q \"%s\" >nul 2>&1 & if not exist \"%s\" (rmdir \"%s\" >nul 2>&1 & exit) & ping -n 2 127.0.0.1 >nul)",
             selfPath, selfPath, dir);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

    const wchar_t *doneMsg = lang
        ? L"Aspire 7 Pro Hub telah berhasil dihapus."
        : L"Aspire 7 Pro Hub has been uninstalled.";
    MessageBoxW(NULL, doneMsg, cap, MB_ICONINFORMATION | MB_OK);
    return 0;
}

/* ---- Hit geometry ---- */
typedef struct {
    int id;
    RECT rc;
} HitItem;

static int get_hit_items(HitItem items[12]) {
    int n = 0;
    int W = S(WIN_W), H = S(WIN_H);
    int pad = S(PAD_X);
    int footTop = H - S(FOOTER_H);
    int btnW = S(96), btnH = S(30), btnY = footTop + (S(FOOTER_H) - btnH) / 2;

    if (g_st.page == PAGE_WELCOME) {
        items[n++] = (HitItem){ HIT_LANG_EN, { pad, S(246), pad + S(112), S(276) } };
        items[n++] = (HitItem){ HIT_LANG_ID, { pad + S(120), S(246), pad + S(268), S(276) } };
        items[n++] = (HitItem){ HIT_BTN_CANCEL, { W - pad - btnW * 2 - S(8), btnY, W - pad - btnW - S(8), btnY + btnH } };
        items[n++] = (HitItem){ HIT_BTN_NEXT,   { W - pad - btnW, btnY, W - pad, btnY + btnH } };
    } else if (g_st.page == PAGE_LICENSE) {
        items[n++] = (HitItem){ HIT_ACCEPT,     { pad, S(272), W - pad, S(296) } };
        items[n++] = (HitItem){ HIT_BTN_CANCEL, { pad, btnY, pad + btnW, btnY + btnH } };
        items[n++] = (HitItem){ HIT_BTN_BACK,   { W - pad - btnW * 2 - S(8), btnY, W - pad - btnW - S(8), btnY + btnH } };
        items[n++] = (HitItem){ HIT_BTN_NEXT,   { W - pad - btnW, btnY, W - pad, btnY + btnH } };
    } else if (g_st.page == PAGE_OPTIONS) {
        items[n++] = (HitItem){ HIT_CHK_DESKTOP,   { pad, S(162), W - pad, S(186) } };
        items[n++] = (HitItem){ HIT_CHK_STARTMENU, { pad, S(194), W - pad, S(218) } };
        items[n++] = (HitItem){ HIT_CHK_STARTUP,   { pad, S(226), W - pad, S(250) } };
        items[n++] = (HitItem){ HIT_BTN_CANCEL, { pad, btnY, pad + btnW, btnY + btnH } };
        items[n++] = (HitItem){ HIT_BTN_BACK,   { W - pad - btnW * 2 - S(8), btnY, W - pad - btnW - S(8), btnY + btnH } };
        items[n++] = (HitItem){ HIT_BTN_NEXT,   { W - pad - btnW, btnY, W - pad, btnY + btnH } };
    } else {
        if (g_st.installOk) {
            items[n++] = (HitItem){ HIT_CHK_LAUNCH, { pad, S(194), W - pad, S(220) } };
        }
        items[n++] = (HitItem){ HIT_BTN_NEXT, { W - pad - btnW, btnY, W - pad, btnY + btnH } };
    }
    return n;
}

static int hit_test(int x, int y) {
    HitItem items[12];
    int n = get_hit_items(items);
    POINT pt = { x, y };
    for (int i = 0; i < n; i++) {
        if (PtInRect(&items[i].rc, pt)) return items[i].id;
    }
    return HIT_NONE;
}

static void sync_controls(void) {
    if (g_st.hEditLicense) {
        ShowWindow(g_st.hEditLicense, g_st.page == PAGE_LICENSE ? SW_SHOW : SW_HIDE);
    }
    InvalidateRect(g_st.hwnd, NULL, FALSE);
}

/* ---- Painting ---- */
static void paint_wizard(HWND hwnd, HDC hdcWin) {
    RECT cr;
    GetClientRect(hwnd, &cr);
    int W = cr.right, H = cr.bottom;
    int pad = S(PAD_X);

    HDC hdc = CreateCompatibleDC(hdcWin);
    HBITMAP hbm = CreateCompatibleBitmap(hdcWin, W, H);
    HGDIOBJ obm = SelectObject(hdc, hbm);

    /* Background */
    HBRUSH bgBr = CreateSolidBrush(COL_BG);
    FillRect(hdc, &cr, bgBr);
    DeleteObject(bgBr);

    /* Header bar */
    RECT hrc = { 0, 0, W, S(HEADER_H) };
    HBRUSH hdrBr = CreateSolidBrush(COL_SURFACE);
    FillRect(hdc, &hrc, hdrBr);
    DeleteObject(hdrBr);

    HPEN linePen = CreatePen(PS_SOLID, 1, COL_BORDER);
    HGDIOBJ op = SelectObject(hdc, linePen);
    MoveToEx(hdc, 0, S(HEADER_H), NULL);
    LineTo(hdc, W, S(HEADER_H));
    MoveToEx(hdc, 0, H - S(FOOTER_H), NULL);
    LineTo(hdc, W, H - S(FOOTER_H));
    SelectObject(hdc, op);
    DeleteObject(linePen);

    /* Header icon & title */
    if (g_st.hIconBig) {
        DrawIconEx(hdc, pad, S(12), g_st.hIconBig, S(32), S(32), 0, NULL, DI_NORMAL);
    }
    RECT tTitle = { pad + S(42), S(10), W - pad - S(64), S(30) };
    RECT tSub   = { pad + S(42), S(30), W - pad - S(64), S(46) };
    draw_text_rect(hdc, APP_NAME, &tTitle, g_st.fTitle, COL_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    const wchar_t *subTxt = T(L"Setup Wizard · v2.0.1", L"Panduan Instalasi · v2.0.1");
    draw_text_rect(hdc, subTxt, &tSub, g_st.fSmall, COL_TEXT_SEC, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    /* Step indicator */
    wchar_t stepTxt[32];
    swprintf(stepTxt, 32, T(L"Step %d of 4", L"Langkah %d/4"), g_st.page + 1);
    RECT tStep = { W - pad - S(90), S(10), W - pad, S(46) };
    draw_text_rect(hdc, stepTxt, &tStep, g_st.fSmall, COL_TEXT_MUTED, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    /* Content area */
    if (g_st.page == PAGE_WELCOME) {
        RECT rH = { pad, S(74), W - pad, S(98) };
        draw_text_rect(hdc,
                       T(L"Welcome to Aspire 7 Pro Hub Setup",
                         L"Selamat datang di Instalasi Aspire 7 Pro Hub"),
                       &rH, g_st.fHead, COL_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        RECT card = { pad, S(106), W - pad, S(204) };
        draw_round_box(hdc, &card, S(8), COL_SURFACE, COL_BORDER);
        RECT rD = { card.left + S(14), card.top + S(12), card.right - S(14), card.bottom - S(12) };
        draw_text_rect(hdc,
                       T(L"An all-in-one lightweight companion for Acer Aspire 7 Pro (A715-59G). Combines 1-zone RGB lighting (DXGI Screen Ambient, WASAPI Music Sync, Breathe, Rainbow, Static), Extra Dimmer, Smart 60/144 Hz Refresh Rate, and Smart Battery RGB Alerts.\r\n\r\nNo administrator rights are required.",
                         L"Aplikasi pendamping ringan serba ada untuk Acer Aspire 7 Pro (A715-59G). Menggabungkan kontrol RGB 1-zona (Ambien Layar DXGI, Sinkronisasi Musik, Napas, Pelangi, Statis), Peredup Ekstra, Laju Penyegaran Pintar 60/144 Hz, dan Notifikasi Baterai RGB.\r\n\r\nHak akses Administrator tidak diperlukan."),
                       &rD, g_st.fBody, COL_TEXT_SEC, DT_LEFT | DT_WORDBREAK);

        RECT rLang = { pad, S(222), W - pad, S(240) };
        draw_text_rect(hdc, T(L"Language", L"Bahasa"), &rLang, g_st.fSmall, COL_TEXT_MUTED, DT_LEFT | DT_SINGLELINE);

        RECT rEn = { pad, S(246), pad + S(112), S(276) };
        RECT rId = { pad + S(120), S(246), pad + S(268), S(276) };
        draw_round_box(hdc, &rEn, S(6),
                       g_st.lang == 0 ? COL_ACCENT_DARK : (g_st.hoverId == HIT_LANG_EN ? COL_HOVER : COL_SURFACE),
                       g_st.lang == 0 ? COL_ACCENT : COL_BORDER);
        draw_text_rect(hdc, L"English", &rEn, g_st.fBody,
                       g_st.lang == 0 ? COL_ACCENT : COL_TEXT, DT_CENTER | DT_SINGLELINE | DT_VCENTER);

        draw_round_box(hdc, &rId, S(6),
                       g_st.lang == 1 ? COL_ACCENT_DARK : (g_st.hoverId == HIT_LANG_ID ? COL_HOVER : COL_SURFACE),
                       g_st.lang == 1 ? COL_ACCENT : COL_BORDER);
        draw_text_rect(hdc, L"Bahasa Indonesia", &rId, g_st.fBody,
                       g_st.lang == 1 ? COL_ACCENT : COL_TEXT, DT_CENTER | DT_SINGLELINE | DT_VCENTER);

        RECT rCr = { pad, S(288), W - pad, S(306) };
        draw_text_rect(hdc,
                       T(L"Created by lghtnglly · github.com/lghtnglly",
                         L"Dibuat oleh lghtnglly · github.com/lghtnglly"),
                       &rCr, g_st.fSmall, COL_TEXT_MUTED, DT_LEFT | DT_SINGLELINE);
    } else if (g_st.page == PAGE_LICENSE) {
        RECT rH = { pad, S(74), W - pad, S(96) };
        draw_text_rect(hdc,
                       T(L"License Agreement and Permissions",
                         L"Perjanjian Lisensi dan Izin"),
                       &rH, g_st.fHead, COL_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        RECT boxFrame = { pad - 1, S(103), W - pad + 1, S(261) };
        draw_round_box(hdc, &boxFrame, S(4), COL_SURFACE, COL_BORDER);

        RECT rChk = { pad, S(272), W - pad, S(296) };
        draw_check_row(hdc, &rChk, g_st.accepted, g_st.hoverId == HIT_ACCEPT,
                       T(L"I accept the license agreement and installation terms",
                         L"Saya menyetujui perjanjian lisensi dan ketentuan instalasi"),
                       NULL);
    } else if (g_st.page == PAGE_OPTIONS) {
        RECT rH = { pad, S(74), W - pad, S(96) };
        draw_text_rect(hdc,
                       T(L"Installation Options",
                         L"Opsi Instalasi"),
                       &rH, g_st.fHead, COL_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        RECT rLbl = { pad, S(100), W - pad, S(116) };
        draw_text_rect(hdc,
                       T(L"Destination folder (per-user, no administrator required)",
                         L"Direktori tujuan (per pengguna, tanpa hak administrator)"),
                       &rLbl, g_st.fSmall, COL_TEXT_MUTED, DT_LEFT | DT_SINGLELINE);

        RECT pathBox = { pad, S(120), W - pad, S(148) };
        draw_round_box(hdc, &pathBox, S(5), COL_SURFACE, COL_BORDER);
        RECT pathTxt = { pathBox.left + S(10), pathBox.top, pathBox.right - S(10), pathBox.bottom };
        draw_text_rect(hdc, g_st.installDir, &pathTxt, g_st.fMono, COL_TEXT_SEC,
                       DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_PATH_ELLIPSIS);

        RECT r1 = { pad, S(162), W - pad, S(186) };
        RECT r2 = { pad, S(194), W - pad, S(218) };
        RECT r3 = { pad, S(226), W - pad, S(250) };
        draw_check_row(hdc, &r1, g_st.optDesktop, g_st.hoverId == HIT_CHK_DESKTOP,
                       T(L"Create Desktop shortcut", L"Buat pintasan di Desktop"), NULL);
        draw_check_row(hdc, &r2, g_st.optStartMenu, g_st.hoverId == HIT_CHK_STARTMENU,
                       T(L"Create Start Menu shortcut", L"Buat pintasan di Menu Mulai"), NULL);
        draw_check_row(hdc, &r3, g_st.optStartup, g_st.hoverId == HIT_CHK_STARTUP,
                       T(L"Start with Windows", L"Mulai bersama Windows"), NULL);
    } else {
        RECT rH = { pad, S(74), W - pad, S(98) };
        draw_text_rect(hdc,
                       g_st.installOk
                           ? T(L"Installation Complete", L"Instalasi Selesai")
                           : T(L"Installation Failed", L"Instalasi Gagal"),
                       &rH, g_st.fHead, g_st.installOk ? COL_TEXT : COL_ERR,
                       DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        RECT card = { pad, S(106), W - pad, S(180) };
        draw_round_box(hdc, &card, S(8), COL_SURFACE, COL_BORDER);
        RECT rM = { card.left + S(14), card.top + S(14), card.right - S(14), card.bottom - S(14) };
        draw_text_rect(hdc, g_st.statusMsg, &rM, g_st.fBody, COL_TEXT_SEC, DT_LEFT | DT_WORDBREAK);

        if (g_st.installOk) {
            RECT rL = { pad, S(194), W - pad, S(220) };
            draw_check_row(hdc, &rL, g_st.optLaunch, g_st.hoverId == HIT_CHK_LAUNCH,
                           T(L"Launch Aspire 7 Pro Hub", L"Jalankan Aspire 7 Pro Hub"), NULL);

            RECT rU = { pad, S(236), W - pad, S(268) };
            draw_text_rect(hdc,
                           T(L"You can remove this application anytime from Windows Apps & Features.",
                             L"Anda dapat menghapus aplikasi ini kapan saja melalui menu Aplikasi di Pengaturan Windows."),
                           &rU, g_st.fSmall, COL_TEXT_MUTED, DT_LEFT | DT_WORDBREAK);
        }
    }

    /* Footer buttons */
    HitItem items[12];
    int n = get_hit_items(items);
    for (int i = 0; i < n; i++) {
        int id = items[i].id;
        const wchar_t *txt = NULL;
        int primary = 0;
        int disabled = 0;

        if (id == HIT_BTN_CANCEL) {
            txt = T(L"Cancel", L"Batal");
        } else if (id == HIT_BTN_BACK) {
            txt = T(L"Back", L"Kembali");
        } else if (id == HIT_BTN_NEXT) {
            primary = 1;
            if (g_st.page == PAGE_WELCOME) txt = T(L"Next", L"Lanjut");
            else if (g_st.page == PAGE_LICENSE) {
                txt = T(L"Next", L"Lanjut");
                disabled = !g_st.accepted;
            } else if (g_st.page == PAGE_OPTIONS) {
                txt = T(L"Install", L"Pasang");
            } else {
                txt = T(L"Finish", L"Selesai");
            }
        }
        if (!txt) continue;

        COLORREF fill, brd, fg;
        if (disabled) {
            fill = COL_SURFACE; brd = COL_BORDER; fg = COL_TEXT_MUTED;
        } else if (primary) {
            fill = (g_st.hoverId == id) ? RGB(0x28, 0xD4, 0xFF) : COL_ACCENT;
            brd = fill;
            fg = RGB(0x0A, 0x10, 0x14);
        } else {
            fill = (g_st.hoverId == id) ? COL_HOVER : COL_SURFACE;
            brd = COL_BORDER;
            fg = COL_TEXT;
        }
        draw_round_box(hdc, &items[i].rc, S(6), fill, brd);
        draw_text_rect(hdc, txt, &items[i].rc, g_st.fBody, fg, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }

    BitBlt(hdcWin, 0, 0, W, H, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, obm);
    DeleteObject(hbm);
    DeleteDC(hdc);
}

/* ---- Window procedure ---- */
static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        int pad = S(PAD_X);
        g_st.hEditLicense = CreateWindowExW(
            0, L"EDIT", L"",
            WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
            pad, S(104), S(WIN_W) - pad * 2, S(156),
            hwnd, (HMENU)(UINT_PTR)IDC_LICENSE_EDIT, g_st.hInst, NULL);
        SendMessageW(g_st.hEditLicense, WM_SETFONT, (WPARAM)g_st.fMono, TRUE);
        build_license_text();
        sync_controls();
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wp;
        SetTextColor(hdc, COL_TEXT_SEC);
        SetBkColor(hdc, COL_SURFACE);
        return (LRESULT)g_st.brSurface;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        paint_wizard(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        int h = hit_test(x, y);
        if (h != g_st.hoverId) {
            g_st.hoverId = h;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }

    case WM_MOUSELEAVE:
        if (g_st.hoverId != HIT_NONE) {
            g_st.hoverId = HIT_NONE;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && g_st.hoverId != HIT_NONE) {
            int dis = (g_st.page == PAGE_LICENSE && g_st.hoverId == HIT_BTN_NEXT && !g_st.accepted);
            SetCursor(LoadCursorW(NULL, dis ? IDC_ARROW : IDC_HAND));
            return TRUE;
        }
        break;

    case WM_LBUTTONDOWN: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        int id = hit_test(x, y);
        switch (id) {
        case HIT_LANG_EN:
            if (g_st.lang != 0) {
                g_st.lang = 0;
                build_license_text();
                SetWindowTextW(hwnd, L"Aspire 7 Pro Hub Setup");
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case HIT_LANG_ID:
            if (g_st.lang != 1) {
                g_st.lang = 1;
                build_license_text();
                SetWindowTextW(hwnd, L"Instalasi Aspire 7 Pro Hub");
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case HIT_ACCEPT:
            g_st.accepted = !g_st.accepted;
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_CHK_DESKTOP:
            g_st.optDesktop = !g_st.optDesktop;
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_CHK_STARTMENU:
            g_st.optStartMenu = !g_st.optStartMenu;
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_CHK_STARTUP:
            g_st.optStartup = !g_st.optStartup;
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_CHK_LAUNCH:
            g_st.optLaunch = !g_st.optLaunch;
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_BTN_CANCEL:
            DestroyWindow(hwnd);
            break;
        case HIT_BTN_BACK:
            if (g_st.page > PAGE_WELCOME && g_st.page < PAGE_FINISH) {
                g_st.page--;
                sync_controls();
            }
            break;
        case HIT_BTN_NEXT:
            if (g_st.page == PAGE_WELCOME) {
                g_st.page = PAGE_LICENSE;
                sync_controls();
            } else if (g_st.page == PAGE_LICENSE) {
                if (g_st.accepted) {
                    g_st.page = PAGE_OPTIONS;
                    sync_controls();
                }
            } else if (g_st.page == PAGE_OPTIONS) {
                SetCursor(LoadCursorW(NULL, IDC_WAIT));
                g_st.installOk = perform_install();
                g_st.page = PAGE_FINISH;
                sync_controls();
            } else if (g_st.page == PAGE_FINISH) {
                if (g_st.installOk && g_st.optLaunch) {
                    wchar_t exePath[MAX_PATH];
                    swprintf(exePath, MAX_PATH, L"%s\\%s", g_st.installDir, APP_EXE_NAME);
                    ShellExecuteW(NULL, L"open", exePath, NULL, g_st.installDir, SW_SHOWNORMAL);
                }
                DestroyWindow(hwnd);
            }
            break;
        }
        return 0;
    }

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ---- Entry point ---- */
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nCmdShow) {
    (void)hPrev;
    (void)nCmdShow;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    if (lpCmdLine && wcsstr(lpCmdLine, L"--uninstall")) {
        int rc = run_uninstaller();
        CoUninitialize();
        return rc;
    }

    ZeroMemory(&g_st, sizeof(g_st));
    g_st.hInst = hInst;
    g_st.optDesktop = 1;
    g_st.optStartMenu = 1;
    g_st.optStartup = 0;
    g_st.optLaunch = 1;
    get_default_install_dir(g_st.installDir);

    HDC screen = GetDC(NULL);
    g_st.dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(NULL, screen);
    if (g_st.dpi < 96) g_st.dpi = 96;

    /* Load embedded Poppins fonts (fallback to Segoe UI) */
    {
        DWORD fsz = 0, nfonts = 0;
        const void *fd = load_rcdata(IDR_FONT_REG, &fsz);
        if (fd && fsz > 0) g_st.hFontReg = AddFontMemResourceEx((void *)fd, fsz, NULL, &nfonts);
        fd = load_rcdata(IDR_FONT_SEMI, &fsz);
        if (fd && fsz > 0) g_st.hFontSemi = AddFontMemResourceEx((void *)fd, fsz, NULL, &nfonts);
        fd = load_rcdata(IDR_FONT_MED, &fsz);
        if (fd && fsz > 0) g_st.hFontMed = AddFontMemResourceEx((void *)fd, fsz, NULL, &nfonts);
        g_st.hasPoppins = (g_st.hFontReg != NULL && g_st.hFontSemi != NULL);
    }
    const wchar_t *uiFace = g_st.hasPoppins ? L"Poppins" : L"Segoe UI";

    g_st.fTitle = make_font(uiFace, 12, FW_SEMIBOLD);
    g_st.fHead  = make_font(uiFace, 11, FW_SEMIBOLD);
    g_st.fBody  = make_font(uiFace, 9, FW_NORMAL);
    g_st.fSmall = make_font(uiFace, 8, FW_NORMAL);
    g_st.fMono  = make_font(L"Consolas", 8, FW_NORMAL);
    g_st.brSurface = CreateSolidBrush(COL_SURFACE);

    g_st.hIconBig = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                      S(32), S(32), LR_DEFAULTCOLOR);
    g_st.hIconSmall = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                        S(16), S(16), LR_DEFAULTCOLOR);

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hIcon = g_st.hIconBig;
    wc.hIconSm = g_st.hIconSmall;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"Aspire7ProRGB_Setup_Wnd";
    RegisterClassExW(&wc);

    RECT wr = { 0, 0, S(WIN_W), S(WIN_H) };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    int ww = wr.right - wr.left;
    int wh = wr.bottom - wr.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - wh) / 2;

    g_st.hwnd = CreateWindowExW(0, wc.lpszClassName, L"Aspire 7 Pro Hub Setup",
                                style, sx, sy, ww, wh, NULL, NULL, hInst, NULL);
    if (!g_st.hwnd) {
        CoUninitialize();
        return 1;
    }

    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_st.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWORD corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(g_st.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    ShowWindow(g_st.hwnd, SW_SHOWNORMAL);
    UpdateWindow(g_st.hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    free(g_st.licenseText);
    if (g_st.fTitle) DeleteObject(g_st.fTitle);
    if (g_st.fHead) DeleteObject(g_st.fHead);
    if (g_st.fBody) DeleteObject(g_st.fBody);
    if (g_st.fSmall) DeleteObject(g_st.fSmall);
    if (g_st.fMono) DeleteObject(g_st.fMono);
    if (g_st.brSurface) DeleteObject(g_st.brSurface);
    if (g_st.hIconBig) DestroyIcon(g_st.hIconBig);
    if (g_st.hIconSmall) DestroyIcon(g_st.hIconSmall);
    if (g_st.hFontReg) RemoveFontMemResourceEx(g_st.hFontReg);
    if (g_st.hFontSemi) RemoveFontMemResourceEx(g_st.hFontSemi);
    if (g_st.hFontMed) RemoveFontMemResourceEx(g_st.hFontMed);

    CoUninitialize();
    return 0;
}
