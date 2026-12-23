#pragma once
#include <string>
#include <cstdlib>
// Lấy bản dịch từ JSON: [[["dịch","gốc",...],["dịch 2",...]],...]
inline std::wstring ParseTranslation(const std::wstring &j) {
    std::wstring out;
    int depth = 0; bool first = false;
    for (size_t i = 0; i < j.size(); i++) {
        wchar_t c = j[i];
        if (c == L'[') { depth++; first = true; continue; }
        if (c == L']') { if (--depth < 2) break; continue; }
        if (c == L'"') {
            std::wstring s;
            for (i++; i < j.size() && j[i] != L'"'; i++) {
                if (j[i] != L'\\') { s += j[i]; continue; }
                wchar_t e = j[++i];
                if (e == L'n') s += L'\n';
                else if (e == L't') s += L'\t';
                else if (e == L'r') continue;
                else if (e == L'u') { s += (wchar_t)wcstoul(j.substr(i + 1, 4).c_str(), 0, 16); i += 4; }
                else s += e;
            }
            if (depth == 3 && first) out += s;
        }
        first = false;
    }
    return out;
}

// Đọc chuỗi JSON bắt đầu tại dấu " ở vị trí i
inline std::wstring JsonString(const std::wstring &j, size_t i) {
    std::wstring s;
    if (i >= j.size() || j[i] != L'"') return s;
    for (i++; i < j.size() && j[i] != L'"'; i++) {
        if (j[i] != L'\\') { s += j[i]; continue; }
        if (++i >= j.size()) break;
        wchar_t e = j[i];
        if (e == L'n') s += L'\n';
        else if (e == L't') s += L'\t';
        else if (e == L'r') continue;
        else if (e == L'u') { s += (wchar_t)wcstoul(j.substr(i + 1, 4).c_str(), 0, 16); i += 4; }
        else s += e;
    }
    return s;
}
