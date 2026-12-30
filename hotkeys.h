// Phím tắt tùy chỉnh + âm báo đổi V/E
#pragma once
#include <commctrl.h>
#include <mmsystem.h>
#include <string>
#include <math.h>
#include <string.h>
enum { HK_ZH, HK_SEL, HK_OCR, HK_DICT, HK_VE, HK_COUNT };
// byte thấp = phím, byte cao = HOTKEYF_SHIFT(1) | CONTROL(2) | ALT(4). 0 = không đặt
static const WORD HK_DEF[HK_COUNT] = {MAKEWORD(VK_F8, 3), MAKEWORD(VK_F7, 3), MAKEWORD(VK_F6, 3), MAKEWORD(VK_F9, 3), 0};
static const wchar_t *HK_LABEL[HK_COUNT] = {L"Dịch ô chat sang Trung", L"Dịch chữ bôi đen", L"Dịch chữ trong ảnh",
                                            L"Đọc chính tả", L"Đổi V/E (thêm)"};
static WORD hk[HK_COUNT];

static void LoadHotkeys() {
    for (int i = 0; i < HK_COUNT; i++) {
        wchar_t n[8]; wsprintfW(n, L"hk%d", i);
        DWORD v = HK_DEF[i], size = sizeof(v);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\UniKeyCN", n, RRF_RT_REG_DWORD, 0, &v, &size);
        hk[i] = (WORD)v;
    }
}
static void SaveHotkey(int i, WORD v) {
    wchar_t n[8]; wsprintfW(n, L"hk%d", i);
    DWORD d = hk[i] = v;
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\UniKeyCN", n, REG_DWORD, &d, sizeof(d));
}
static int FindHotkey(DWORD vk, bool ctrl, bool shift, bool alt) {
    int mods = (shift ? 1 : 0) | (ctrl ? 2 : 0) | (alt ? 4 : 0);
    for (int i = 0; i < HK_COUNT; i++)
        if (hk[i] && LOBYTE(hk[i]) == vk && (HIBYTE(hk[i]) & 7) == mods) return i;
    return -1;
}
static std::wstring HotkeyName(int i) {
    if (!hk[i]) return L"(chưa đặt)";
    std::wstring s;
    if (HIBYTE(hk[i]) & 2) s += L"Ctrl+";
    if (HIBYTE(hk[i]) & 1) s += L"Shift+";
    if (HIBYTE(hk[i]) & 4) s += L"Alt+";
    wchar_t key[32] = L"";
    GetKeyNameTextW(MapVirtualKeyW(LOBYTE(hk[i]), MAPVK_VK_TO_VSC) << 16, key, 32);
    return s + key;
}

// Hai nốt ngắn: đi lên = tiếng Việt, đi xuống = tiếng Anh. Phát không chặn hook.
static void ToggleSound(bool viet) {
    static unsigned char wav[2][44 + 2 * 1600];
    unsigned char *w = wav[viet];
    if (!w[0]) {
        const DWORD rate = 16000, data = 3200, riff = 36 + data, sixteen = 16, bytes = rate * 2;
        const WORD one = 1, two = 2, bits = 16;
        memcpy(w, "RIFF", 4); memcpy(w + 4, &riff, 4); memcpy(w + 8, "WAVEfmt ", 8);
        memcpy(w + 16, &sixteen, 4); memcpy(w + 20, &one, 2); memcpy(w + 22, &one, 2);
        memcpy(w + 24, &rate, 4); memcpy(w + 28, &bytes, 4); memcpy(w + 32, &two, 2);
        memcpy(w + 34, &bits, 2); memcpy(w + 36, "data", 4); memcpy(w + 40, &data, 4);
        for (int i = 0; i < 1600; i++) {
            double freq = (i < 800) == viet ? 660.0 : 990.0;
            double env = sin(3.14159265 * (i % 800) / 800.0);
            short v = (short)(6000 * env * sin(6.2831853 * freq * i / rate));
            memcpy(w + 44 + i * 2, &v, 2);
        }
    }
    PlaySoundW((LPCWSTR)w, 0, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}
