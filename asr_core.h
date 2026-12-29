// asr_core.h — lõi nhận dạng giọng nói OFFLINE (tinyasr) dùng chung cho:
//   * dictation.h  (đọc chính tả trong UniKeyCN)
//   * test/asr_harness.cpp  (test tự động trên GitHub Actions)
// Chỉ chứa phần thuần: chuyển mã UTF-8 <-> wide, parse JSON words, transcribe int16 PCM -> text.
// Không phụ thuộc UI/hook. Model do bên gọi nạp (tinyasr_load_file) rồi truyền vào.
#pragma once
#include <windows.h>
#include <vector>
#include <string>
#include <cstring>
#include "tinyasr.h"

// wstring -> UTF-8 bytes
static std::string AsrW2U8(const std::wstring &w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), 0, 0, 0, 0);
    std::string s(n, 0);
    if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, 0, 0);
    return s;
}

// UTF-8 bytes -> wstring
static std::wstring AsrU8ToW(const char *u, size_t n) {
    if (!u || !n) return L"";
    int c = MultiByteToWideChar(CP_UTF8, 0, u, (int)n, 0, 0);
    std::wstring w(c, 0);
    if (c) MultiByteToWideChar(CP_UTF8, 0, u, (int)n, &w[0], c);
    return w;
}

// Parse JSON words của tinyasr (file API): [{"text":"...","start":..,"end":..,"join":true?}, ...]
// -> đoạn văn bản wide. Chịu được khoảng trắng sau dấu ':', escape \", \\, \n, \t, \r, \uXXXX,
// và tôn trọng cờ "join":true (không chèn khoảng trắng trước từ đó — cần cho Hán/Khmer).
static std::wstring AsrWordsToW(const char *js) {
    std::wstring out;
    if (!js) return out;
    const char *p = js;
    auto hex = [](char c) -> int {
        return c >= '0' && c <= '9' ? c - '0'
             : c >= 'a' && c <= 'f' ? c - 'a' + 10
             : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0;
    };
    while ((p = strstr(p, "\"text\"")) != 0) {
        const char *q = p + 6;                    // đứng sau "text"
        while (*q == ' ' || *q == '\t') q++;
        if (*q != ':') { p += 6; continue; }
        q++;
        while (*q == ' ' || *q == '\t') q++;
        if (*q != '"') { p += 6; continue; }
        q++;                                      // vào trong giá trị chuỗi
        std::string utf;
        while (*q && *q != '"') {
            if (*q == '\\' && q[1]) {
                q++;
                char e = *q;
                if (e == 'n') utf += '\n';
                else if (e == 't') utf += '\t';
                else if (e == 'r') utf += '\r';
                else if (e == 'u' && q[1] && q[2] && q[3] && q[4]) {
                    unsigned cp = 0;
                    for (int i = 1; i <= 4; i++) cp = (cp << 4) | hex(q[i]);
                    if (cp < 0x80) utf += (char)cp;
                    else if (cp < 0x800) { utf += (char)(0xC0 | (cp >> 6)); utf += (char)(0x80 | (cp & 0x3F)); }
                    else { utf += (char)(0xE0 | (cp >> 12)); utf += (char)(0x80 | ((cp >> 6) & 0x3F)); utf += (char)(0x80 | (cp & 0x3F)); }
                    q += 4;
                } else utf += e;                  // escaped char: " or \ (note: do not end comment with backslash)
                q++;
            } else utf += *q++;
        }
        if (*q != '"') break;                     // JSON hỏng: dừng
        bool join = false;
        const char *cend = strchr(q, '}');
        if (cend) join = strstr(q, "\"join\":true") != 0 && strstr(q, "\"join\":true") < cend;
        std::wstring w = AsrU8ToW(utf.data(), utf.size());
        if (!w.empty()) {
            if (!out.empty() && !join && out.back() != L' ' && out.back() != L'\n') out += L' ';
            out += w;
        }
        p = q + 1;
    }
    return out;
}

// Transcribe PCM int16 (bất kỳ tốc độ/kênh đã được quy về 16 kHz mono ở tầng thu âm) -> text.
// m: model đã nạp. lang: mã ngôn ngữ (vd "vi"). Trả L"" nếu không ra chữ/lỗi.
static std::wstring AsrTranscribe(tinyasr_models *m, const std::vector<short> &pcm, const char *lang) {
    if (!m || pcm.empty()) return L"";
    std::vector<float> f(pcm.size());
    for (size_t i = 0; i < pcm.size(); i++) f[i] = pcm[i] / 32768.0f;
    char ebuf[256] = {0};
    tinyasr_file *tf = tinyasr_file_new(m, lang, 4, ebuf, sizeof(ebuf));
    if (!tf) return L"";
    const size_t CH = 3200;
    for (size_t i = 0; i < f.size(); i += CH) {
        size_t c = f.size() - i < CH ? f.size() - i : CH;
        tinyasr_file_push(tf, f.data() + i, c);
    }
    tinyasr_file_finish(tf);
    std::wstring out;
    const char *js;
    while ((js = tinyasr_file_next(tf)) != 0) out += AsrWordsToW(js);
    tinyasr_file_free(tf);
    return out;
}
