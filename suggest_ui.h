#pragma once
// Khung gợi ý, lưu dữ liệu mã hóa (DPAPI), chặn ô mật khẩu (UI Automation)
#include <windows.h>
#include <dpapi.h>
#include <uiautomation.h>
#include "suggest.h"
#include "sync.h"
static bool mine = true, syncBad = false;

static Suggester sug;
static std::vector<Hit> hits;
static int sel = 0;
static HWND hSug;
static POINT lastClick;
static volatile LONG secret = 0;  // 1 = đang ở ô mật khẩu / app bị loại trừ

static std::wstring FromUtf8(const char *p, int n) {
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, p, n, 0, 0), 0);
    if (!w.empty()) MultiByteToWideChar(CP_UTF8, 0, p, n, &w[0], (int)w.size());
    return w;
}
static std::string ReadAll(const std::wstring &path) {
    std::string s; char buf[4096]; DWORD got = 0;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return s;
    while (ReadFile(f, buf, sizeof(buf), &got, 0) && got) s.append(buf, got);
    CloseHandle(f); return s;
}
// mỗi dòng: cụm từ[TAB số lần]. lang: 1 = Việt, 0 = Anh, -1 = tự đoán theo dấu
static void ParseDict(const std::wstring &t, int lang, bool user) {
    for (size_t a = 0, b; a < t.size(); a = b + 1) {
        b = t.find(L'\n', a); if (b == std::wstring::npos) b = t.size();
        std::wstring l = t.substr(a, b - a);
        if (!l.empty() && l.back() == L'\r') l.pop_back();
        if (!l.empty() && l[0] == 0xFEFF) l.erase(0, 1);
        size_t tab = l.find(L'\t');
        int n = tab == std::wstring::npos ? 3 : _wtoi(l.c_str() + tab + 1);
        if (tab != std::wstring::npos) l.resize(tab);
        if (l.empty() || n <= 0) continue;
        bool vi = lang == 1;
        if (lang < 0) for (wchar_t c : l) if (c > 127) vi = true;
        sug.SetMode(vi);
        sug.Add(l, n, user, mine);
    }
}
static std::wstring ReadDat(const std::wstring &path) {
    std::string enc = ReadAll(path);
    DATA_BLOB in = {(DWORD)enc.size(), (BYTE *)enc.data()}, out = {};
    std::wstring t;
    if (!enc.empty() && CryptUnprotectData(&in, 0, 0, 0, 0, 0, &out)) {
        t = FromUtf8((char *)out.pbData, out.cbData); LocalFree(out.pbData);
    }
    return t;
}
static std::wstring SyncFile(bool vi, const std::wstring &pc) {
    return syncDir + L"ukcn_" + (vi ? L"vi_" : L"en_") + pc + L".bin";
}
// Cộng số liệu của các PC khác; restore = lấy lại file của chính máy này
static void SyncLoad(bool restore) {
    syncBad = false;
    if (syncDir.empty()) return;
    for (int vi = 0; vi < 2; vi++) {
        WIN32_FIND_DATAW fd;
        HANDLE f = FindFirstFileW(SyncFile(vi != 0, L"*").c_str(), &fd);
        if (f == INVALID_HANDLE_VALUE) continue;
        do {
            bool self = !lstrcmpiW((syncDir + fd.cFileName).c_str(), SyncFile(vi != 0, PcName()).c_str());
            if (self && !restore) continue;
            std::string plain;
            if (!Crypt(false, ReadAll(syncDir + fd.cFileName), plain)) { syncBad = true; continue; }
            mine = self;
            ParseDict(FromUtf8(plain.data(), (int)plain.size()), vi, true);
            mine = true;
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
}
static void LoadDict(const std::wstring &dir) {
    sug.dict.clear(); sug.other.clear();
    std::string seed = ReadAll(dir + L"seed.txt");  // thuật ngữ nạp sẵn
    ParseDict(FromUtf8(seed.data(), (int)seed.size()), -1, false);
    ParseDict(ReadDat(dir + L"learned.dat"), -1, true);  // dữ liệu từ bản cũ
    ParseDict(ReadDat(dir + L"learned_vi.dat"), 1, true);
    ParseDict(ReadDat(dir + L"learned_en.dat"), 0, true);
    bool fresh = GetFileAttributesW((dir + L"learned_vi.dat").c_str()) == INVALID_FILE_ATTRIBUTES
              && GetFileAttributesW((dir + L"learned_en.dat").c_str()) == INVALID_FILE_ATTRIBUTES;
    SyncLoad(fresh);
}
static void SaveOne(const std::wstring &path) {
    std::wstring t;
    for (auto &p : sug.dict) if (p.second.own) t += p.first + L"\t" + std::to_wstring(p.second.own) + L"\n";
    if (t.empty()) return;
    std::string u(WideCharToMultiByte(CP_UTF8, 0, t.data(), (int)t.size(), 0, 0, 0, 0), 0);
    WideCharToMultiByte(CP_UTF8, 0, t.data(), (int)t.size(), &u[0], (int)u.size(), 0, 0);
    std::string sealed;
    // không ghi đè file cloud khi mật khẩu đang sai
    if (!syncDir.empty() && !syncBad && Crypt(true, u, sealed)) {
        HANDLE c = CreateFileW(SyncFile(sug.viet, PcName()).c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
        if (c != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(c, sealed.data(), (DWORD)sealed.size(), &w, 0); CloseHandle(c); }
    }
    DATA_BLOB in = {(DWORD)u.size(), (BYTE *)u.data()}, out = {};
    if (!CryptProtectData(&in, 0, 0, 0, 0, 0, &out)) return;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(f, out.pbData, out.cbData, &w, 0); CloseHandle(f); }
    LocalFree(out.pbData);
}
static void SaveDict(const std::wstring &dir) {
    bool mode = sug.viet;
    sug.SetMode(true);  SaveOne(dir + L"learned_vi.dat");
    sug.SetMode(false); SaveOne(dir + L"learned_en.dat");
    sug.SetMode(mode);
    DeleteFileW((dir + L"learned.dat").c_str());  // đã chuyển sang 2 file mới
}

static void LoadWords(const std::wstring &path, std::vector<std::wstring> &v) {
    std::string s = ReadAll(path), w; v.clear();
    for (char c : s + "\n")
        if (c > ' ') w += c;
        else if (!w.empty()) { v.emplace_back(w.begin(), w.end()); w.clear(); }
}

// Luồng phụ: kiểm tra ô đang focus. exclude.txt: mỗi dòng một tên exe
static DWORD WINAPI GuardThread(LPVOID dirp) {
    std::wstring dir = *(std::wstring *)dirp;
    CoInitializeEx(0, COINIT_MULTITHREADED);
    IUIAutomation *ui = 0;
    CoCreateInstance(__uuidof(CUIAutomation), 0, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), (void **)&ui);
    for (;; Sleep(200)) {
        LONG bad = 0; BOOL pw = FALSE; IUIAutomationElement *el = 0;
        if (ui && SUCCEEDED(ui->GetFocusedElement(&el)) && el) { el->get_CurrentIsPassword(&pw); el->Release(); }
        bad = pw != FALSE;
        DWORD pid = 0, len = MAX_PATH; wchar_t exe[MAX_PATH];
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (p && QueryFullProcessImageNameW(p, 0, exe, &len)) {
            const wchar_t *name = wcsrchr(exe, L'\\'); name = name ? name + 1 : exe;
            std::string x = ReadAll(dir + L"exclude.txt");
            std::wstring list = L"\n" + FromUtf8(x.data(), (int)x.size()) + L"\n", key = name;
            for (auto &c : list) c = Lower(c);
            for (auto &c : key) c = Lower(c);
            if (list.find(L"\n" + key + L"\r") != std::wstring::npos || list.find(L"\n" + key + L"\n") != std::wstring::npos) bad = 1;
        }
        if (p) CloseHandle(p);
        InterlockedExchange(&secret, bad);
    }
}

static void HideSug() { hits.clear(); if (hSug) ShowWindow(hSug, SW_HIDE); }

static LRESULT CALLBACK SugProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT c; GetClientRect(h, &c);
        SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        int rh = hits.empty() ? 0 : c.bottom / (int)hits.size();
        for (int i = 0; i < (int)hits.size(); i++) {
            RECT r = {0, i * rh, c.right, (i + 1) * rh};
            FillRect(dc, &r, GetSysColorBrush(i == sel ? COLOR_HIGHLIGHT : COLOR_WINDOW));
            SetTextColor(dc, GetSysColor(i == sel ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
            r.left = 8;
            std::wstring item = std::to_wstring(i + 1) + L".  " + hits[i].text;
            DrawTextW(dc, item.c_str(), -1, &r, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        EndPaint(h, &ps); return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

// Vị trí: con trỏ chữ nếu Windows cung cấp, không thì chỗ vừa click
static void ShowSug(const std::wstring &line) {
    hits = sug.Query(line); sel = 0;
    if (hits.empty()) { HideSug(); return; }
    POINT p = lastClick;
    GUITHREADINFO g = {sizeof(g)};
    if (GetGUIThreadInfo(GetWindowThreadProcessId(GetForegroundWindow(), 0), &g) && g.hwndCaret) {
        p.x = g.rcCaret.left; p.y = g.rcCaret.bottom; ClientToScreen(g.hwndCaret, &p);
    }
    HDC dc = GetDC(0); int dpi = GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(0, dc);
    int w = MulDiv(280, dpi, 96), h = MulDiv(22, dpi, 96) * (int)hits.size();
    int y = p.y - h - MulDiv(30, dpi, 96);  // hiện phía trên dòng đang gõ
    if (y < 0) y = p.y + MulDiv(24, dpi, 96);
    SetWindowPos(hSug, HWND_TOPMOST, p.x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hSug, 0, TRUE);
}
