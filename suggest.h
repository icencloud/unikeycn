#pragma once
// Engine gợi ý theo tần suất (từ, cụm 2-3 từ)
#include <string>
#include <map>
#include <vector>
#include <algorithm>

inline wchar_t Lower(wchar_t c) {
    if ((c >= L'A' && c <= L'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 32;
    if (((c >= 0x100 && c < 0x1B0) || (c >= 0x1EA0 && c <= 0x1EF9)) && !(c & 1)) return c + 1;
    if (c == 0x1AF) return 0x1B0;
    return c;
}
// bỏ dấu + chữ thường
inline std::wstring Fold(const std::wstring &s) {
    static const wchar_t *G[] = {L"aàáảãạăằắẳẵặâầấẩẫậ", L"eèéẻẽẹêềếểễệ", L"iìíỉĩị",
        L"oòóỏõọôồốổỗộơờớởỡợ", L"uùúủũụưừứửữự", L"yỳýỷỹỵ", L"dđ"};
    std::wstring r;
    for (wchar_t c : s) {
        c = Lower(c);
        for (auto g : G) if (std::wstring(g).find(c) != std::wstring::npos) { c = g[0]; break; }
        r += c;
    }
    return r;
}
inline bool IsWord(const std::wstring &w) {
    if (w.empty() || w.size() > 20) return false;
    for (wchar_t c : w) { wchar_t f = Fold(std::wstring(1, c))[0]; if (f < L'a' || f > L'z') return false; }
    return true;  // không học chuỗi có số, ký hiệu
}
inline std::vector<std::wstring> Split(const std::wstring &s) {
    std::vector<std::wstring> v; std::wstring w;
    for (wchar_t c : s + L" ") if (c != L' ') w += c; else if (!w.empty()) { v.push_back(w); w.clear(); }
    return v;
}

struct Entry { std::wstring fold; int count, used, own; };  // used = số lần người dùng gõ
struct Hit { std::wstring text; size_t replace; long score; };

struct Suggester {
    std::map<std::wstring, Entry> dict, other;  // kho đang dùng / kho của chế độ kia
    std::vector<std::wstring> common, english;  // english phải được sắp xếp
    bool viet = true;

    // điền thêm từ tiếng Anh sau các gợi ý cá nhân
    void English(const std::wstring &line, std::vector<Hit> &hits) const {
        std::wstring w = line.substr(line.find_last_of(L' ') + 1);
        if (viet || w.size() < 3) return;  // từ điển Anh chỉ dùng ở chế độ E
        for (auto &c : w) { c = Lower(c); if (c < L'a' || c > L'z') return; }
        auto add = [&](const std::wstring &t) {
            if (hits.size() >= 5 || t.size() <= w.size() || t.compare(0, w.size(), w)) return;
            for (auto &h : hits) if (h.text == t) return;
            hits.push_back({t, w.size(), 0});
        };
        for (auto &t : common) add(t);
        std::vector<std::wstring> more;
        for (auto i = std::lower_bound(english.begin(), english.end(), w);
             i != english.end() && !i->compare(0, w.size(), w); ++i) more.push_back(*i);
        std::stable_sort(more.begin(), more.end(),  // từ ngắn trước
            [](const std::wstring &a, const std::wstring &b) { return a.size() < b.size(); });
        for (auto &t : more) add(t);
    }
    // đổi kho theo bộ gõ V/E
    void SetMode(bool v) { if (v != viet) { dict.swap(other); viet = v; } }
    void Add(const std::wstring &t, int n, bool user = true, bool mine = true) {
        auto &e = dict[t];
        if (user) e.used = (std::min)(e.used + n, 100000);
        if (user && mine) e.own = (std::min)(e.own + n, 100000);
        if (e.fold.empty()) e.fold = Fold(t);
        e.count = (std::min)(e.count + n, 100000);
    }
    // gọi khi vừa gõ xong một từ; line = đoạn đang gõ
    void Learn(const std::wstring &line) {
        auto v = Split(line); std::wstring gram;
        for (size_t n = 1; n <= 3 && n <= v.size(); n++) {
            std::wstring w = v[v.size() - n];
            for (auto &c : w) c = Lower(c);
            if (!IsWord(w)) break;
            gram = n == 1 ? w : w + L" " + gram;
            Add(gram, 1);
        }
        if (dict.size() > 30000)
            for (auto i = dict.begin(); i != dict.end();) i = i->second.count < 2 ? dict.erase(i) : std::next(i);
    }
    std::vector<Hit> Query(const std::wstring &line) const {
        std::vector<Hit> hits;
        if (line.empty() || line.back() == L' ') return hits;
        auto v = Split(line);
        for (size_t n = (std::min<size_t>)(3, v.size()); n >= 1; n--) {
            std::wstring tail = v[v.size() - n];
            for (size_t i = v.size() - n + 1; i < v.size(); i++) tail += L" " + v[i];
            if ((n == 1 && tail.size() < 2) || line.size() < tail.size()
                || line.compare(line.size() - tail.size(), tail.size(), tail)) continue;
            std::wstring f = Fold(tail);
            for (auto &p : dict) {
                if (p.second.count < 2 || p.second.fold.compare(0, f.size(), f) || p.first.size() < tail.size()) continue;
                std::wstring low = tail; for (auto &c : low) c = Lower(c);
                if (p.first == low) continue;
                bool seen = false; for (auto &h : hits) seen |= h.text == p.first;
                if (!seen) hits.push_back({p.first, tail.size(), p.second.used * (n == 3 ? 1000L : n == 2 ? 200L : 10L) + p.second.count});
            }
        }
        std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
        if (hits.size() > 5) hits.resize(5);
        English(line, hits);
        return hits;
    }
};
