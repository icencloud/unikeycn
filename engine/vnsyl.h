#pragma once
// Chuẩn hóa vần: uơ/ưo -> ươ và đặt lại dấu thanh. s toàn chữ thường, 1 âm tiết.
#include <string>
inline void NormalizeSyllable(std::wstring &s) {
    // mỗi nhóm: không dấu, sắc, huyền, hỏi, ngã, nặng
    static const wchar_t *V[12] = {L"a\u00e1\u00e0\u1ea3\u00e3\u1ea1", L"\u0103\u1eaf\u1eb1\u1eb3\u1eb5\u1eb7",
        L"\u00e2\u1ea5\u1ea7\u1ea9\u1eab\u1ead", L"e\u00e9\u00e8\u1ebb\u1ebd\u1eb9", L"\u00ea\u1ebf\u1ec1\u1ec3\u1ec5\u1ec7",
        L"i\u00ed\u00ec\u1ec9\u0129\u1ecb", L"o\u00f3\u00f2\u1ecf\u00f5\u1ecd", L"\u00f4\u1ed1\u1ed3\u1ed5\u1ed7\u1ed9",
        L"\u01a1\u1edb\u1edd\u1edf\u1ee1\u1ee3", L"u\u00fa\u00f9\u1ee7\u0169\u1ee5", L"\u01b0\u1ee9\u1eeb\u1eed\u1eef\u1ef1",
        L"y\u00fd\u1ef3\u1ef7\u1ef9\u1ef5"};
    int n = (int)s.size(), base[40], tone[40];
    if (n > 40) return;
    for (int i = 0; i < n; i++) {
        base[i] = -1; tone[i] = 0;
        for (int g = 0; g < 12; g++)
            for (int t = 0; t < 6; t++)
                if (s[i] == V[g][t]) { base[i] = g; tone[i] = t; }
    }
    int a = 0;
    while (a < n && base[a] < 0) a++;
    if (a > 0 && a + 1 < n && base[a + 1] >= 0 &&
        ((s[a - 1] == L'q' && base[a] == 9) || (s[a - 1] == L'g' && base[a] == 5))) a++;  // qu, gi
    int b = a;
    while (b < n && base[b] >= 0) b++;
    if (b - a < 2) return;
    for (int i = b; i < n; i++) if (base[i] >= 0) return;  // không phải một âm tiết Việt
    bool coda = b < n;
    // u + o (một trong hai có móc) theo sau bởi phụ âm cuối, i hoặc u
    if ((coda || b - a > 2) && (base[a] == 9 || base[a] == 10) && (base[a + 1] == 6 || base[a + 1] == 8)
        && (base[a] == 10 || base[a + 1] == 8)) { base[a] = 10; base[a + 1] = 8; }
    int t = 0, count = 0, at = -1;
    for (int i = a; i < b; i++) if (tone[i]) { t = tone[i]; count++; }
    if (count == 1) {
        for (int i = a; i < b; i++)  // nguyên âm có mũ/móc (ă â ê ô ơ), lấy cái cuối
            if (base[i] == 1 || base[i] == 2 || base[i] == 4 || base[i] == 7 || base[i] == 8) at = i;
        if (at < 0 && base[a] == 10) at = a;          // ưa, ưu
        if (at < 0 && coda) at = b - 1;               // toán, huýt
        if (at >= 0) for (int i = a; i < b; i++) tone[i] = i == at ? t : 0;
    }
    for (int i = a; i < b; i++) s[i] = V[base[i]][tone[i]];
}
