// UniKey-CN: bộ gõ tiếng Việt cho Windows 10/11 + dịch sang tiếng Trung
// Dùng engine gõ của UniKey 3.6 (C) Pham Kim Long, giấy phép GPL v2+
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include "hotkeys.h"
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#include <winhttp.h>
#include <string>
#include <map>
#include "vnconv.h"
#include "keyhook.h"
#include "vietkey.h"
#include "encode.h"
#include <ctype.h>
#include "parse.h"
#include "suggest_ui.h"

static SharedMem sh;
SharedMem *pShMem = &sh;           // engine cần 2 biến toàn cục này
unsigned char KeyState[256];

static VietKey engine;
static const ULONG_PTR MINE = 0x554B434E;  // đánh dấu phím do app tự gửi
static HWND hMain, lastFg;
static volatile LONG busy = 0;
static bool comboClean = false;
enum { WM_POPUP = WM_APP + 2, WM_RESULT, ID_VI = 100, ID_EN, ID_COPY };
static HWND hPop, hOut;
static std::wstring source;   // chữ đang bôi đen
static LONG request = 0;      // bỏ qua kết quả cũ
enum { WM_PREVIEW = WM_APP + 4, ID_PREVIEW = 200, ID_PASTE };
struct Preview { std::wstring zh, back; HWND target; };
static Preview pre;
static HWND hPrev;
bool OcrChinese(const unsigned char *pixel, int w, int h, std::wstring &out);  // ocr.cpp
static int Px(int v) {  // phóng theo DPI màn hình
    HDC dc = GetDC(0); int d = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(0, dc);
    return MulDiv(v, d, 96);
}
enum { WM_TRAY = WM_APP + 1, ID_VIET = 1, ID_TELEX, ID_VNI, ID_AUTORUN, ID_EXIT,
       ID_MACRO_EDIT, ID_MACRO_LOAD, ID_CONV };  // ID_CONV..ID_CONV+3

static std::wstring word;  // từ đang gõ (đúng như trên màn hình), dùng cho gõ tắt
static std::map<std::wstring, std::wstring> macros;
static bool LoadedSuggest = true;
static bool autoCap = true;
static int capState = 2;  // 1 = vừa gõ . ! ?   2 = chữ kế tiếp viết hoa
static std::wstring line;  // đoạn đang gõ, dùng cho gợi ý
static void Reset() { capState = 0; engine.clearBuf(); word.clear(); line.clear(); HideSug(); }

static std::wstring ExeDir() {
    wchar_t p[MAX_PATH]; DWORD n = GetModuleFileNameW(0, p, MAX_PATH);
    while (n && p[n - 1] != L'\\') n--;
    return std::wstring(p, n);
}

static std::wstring DataDir() { return syncDir.empty() ? ExeDir() : syncDir; }

// macro.txt (UTF-8), mỗi dòng:  viết_tắt:nội dung
static void LoadMacros() {
    macros.clear();
    HANDLE f = CreateFileW((DataDir() + L"macro.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    static char buf[65536]; DWORD got = 0;
    ReadFile(f, buf, sizeof(buf), &got, 0); CloseHandle(f);
    std::wstring all(got, 0);
    all.resize(MultiByteToWideChar(CP_UTF8, 0, buf, got, &all[0], got));
    if (!all.empty() && all[0] == 0xFEFF) all.erase(0, 1);
    for (size_t a = 0, b; a < all.size(); a = b + 1) {
        b = all.find(L'\n', a); if (b == std::wstring::npos) b = all.size();
        std::wstring line = all.substr(a, b - a);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        size_t c = line.find(L':');
        if (c != std::wstring::npos && c) macros[line.substr(0, c)] = line.substr(c + 1);
    }
}

static const wchar_t *CFG = L"Software\\UniKeyCN";
static DWORD LoadSetting(const wchar_t *name, DWORD def) {
    DWORD v = def, size = sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER, CFG, name, RRF_RT_REG_DWORD, 0, &v, &size);
    return v;
}
static void SaveSettings() {
    DWORD v = sh.vietKey, m = sh.inMethod;
    RegSetKeyValueW(HKEY_CURRENT_USER, CFG, L"viet", REG_DWORD, &v, sizeof(v));
    RegSetKeyValueW(HKEY_CURRENT_USER, CFG, L"method", REG_DWORD, &m, sizeof(m));
}

static void LoadMethod(int method) {
    BuildCodeTable(UNICODE_CHARSET, method, &sh.codeTable);
    sh.codeTable.encoding = UNICODE_UCS2;
    sh.codeTable.singleBackspace = 1;
    sh.inMethod = method;
    engine.setCodeTable(&sh.codeTable);
    engine.clearBuf();
}

static void PanelRefresh();
static void UpdateTray(DWORD action) {
    PanelRefresh();
    static int lastViet = -1;  // mọi cách đổi V/E đều đi qua đây
    if (lastViet >= 0 && lastViet != (sh.vietKey != 0) && LoadSetting(L"sound", 1)) ToggleSound(sh.vietKey != 0);
    lastViet = sh.vietKey != 0;
    HDC screen = GetDC(0), dc = CreateCompatibleDC(screen);
    HBITMAP color = CreateCompatibleBitmap(screen, 16, 16), mask = CreateBitmap(16, 16, 1, 1, 0);
    HGDIOBJ old = SelectObject(dc, color);
    RECT r = {0, 0, 16, 16};
    HBRUSH bg = CreateSolidBrush(sh.vietKey ? RGB(200, 30, 30) : RGB(40, 90, 200));
    FillRect(dc, &r, bg);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
    DrawTextW(dc, sh.vietKey ? L"V" : L"E", 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, mask); PatBlt(dc, 0, 0, 16, 16, BLACKNESS);
    SelectObject(dc, old);
    ICONINFO ii = {TRUE, 0, 0, mask, color};
    NOTIFYICONDATAW n = {sizeof(n)};
    n.hWnd = hMain; n.uID = 1; n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_TRAY; n.hIcon = CreateIconIndirect(&ii);
    lstrcpyW(n.szTip, L"UniKey-CN | click: đổi V/E");
    Shell_NotifyIconW(action, &n);
    DestroyIcon(n.hIcon); DeleteObject(bg); DeleteObject(color); DeleteObject(mask);
    DeleteDC(dc); ReleaseDC(0, screen);
}

static void AddKey(INPUT *in, int &n, WORD vk, WORD scan, DWORD flags) {
    in[n].type = INPUT_KEYBOARD;
    in[n].ki.wVk = vk; in[n].ki.wScan = scan; in[n].ki.dwFlags = flags;
    in[n].ki.dwExtraInfo = MINE; n++;
}

static void SendCtrl(WORD key) {
    INPUT in[4] = {}; int n = 0;
    AddKey(in, n, VK_CONTROL, 0, 0); AddKey(in, n, key, 0, 0);
    AddKey(in, n, key, 0, KEYEVENTF_KEYUP); AddKey(in, n, VK_CONTROL, 0, KEYEVENTF_KEYUP);
    SendInput(n, in, sizeof(INPUT));
}

static bool OpenClip() {
    for (int i = 0; i < 40; i++) {
        if (OpenClipboard(hMain)) return true;
        Sleep(25);
    }
    return false;
}

static DWORD netError, httpStatus;  // để báo lỗi

static std::wstring GetClip() {
    std::wstring s;
    if (!OpenClip()) return s;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) { const wchar_t *p = (const wchar_t *)GlobalLock(h); if (p) s = p; GlobalUnlock(h); }
    CloseClipboard();
    return s;
}

static void SetClip(const std::wstring &s) {
    if (!OpenClip()) return;
    EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t));
    if (h) {
        memcpy(GlobalLock(h), s.c_str(), (s.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(h);
        if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
    }
    CloseClipboard();
}

static std::string Utf8(const std::wstring &w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), 0, 0, 0, 0);
    std::string s(n, 0);
    if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, 0, 0);
    return s;
}

// Gửi POST qua HTTPS, trả về nội dung nếu HTTP 200
static std::wstring HttpPost(const wchar_t *host, const std::wstring &path,
                             const std::wstring &headers, const std::string &body) {
    std::string resp;
    HINTERNET s = WinHttpOpen(L"Mozilla/5.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 0, 0, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0) : 0;
    HINTERNET q = c ? WinHttpOpenRequest(c, L"POST", path.c_str(), 0, 0, 0, WINHTTP_FLAG_SECURE) : 0;
    if (q) WinHttpSetTimeouts(q, 5000, 5000, 5000, 10000);
    DWORD status = 0, size = sizeof(status), err = 0;
    if (q && WinHttpSendRequest(q, headers.c_str(), (DWORD)-1, (void *)body.data(),
                                (DWORD)body.size(), (DWORD)body.size(), 0)
          && WinHttpReceiveResponse(q, 0)
          && WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, 0, &status, &size, 0)) {
        char buf[4096]; DWORD got = 0;
        while (status == 200 && WinHttpReadData(q, buf, sizeof(buf), &got) && got) resp.append(buf, got);
    } else err = GetLastError();
    netError = err; httpStatus = status;
    if (q) WinHttpCloseHandle(q);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    int n = MultiByteToWideChar(CP_UTF8, 0, resp.data(), (int)resp.size(), 0, 0);
    std::wstring w(n, 0);
    if (n) MultiByteToWideChar(CP_UTF8, 0, resp.data(), (int)resp.size(), &w[0], n);
    return w;
}

// azure.txt: dòng 1 = key, dòng 2 = region
static bool AzureConfig(std::wstring &key, std::wstring &region, const wchar_t *file = L"azure.txt") {
    HANDLE f = CreateFileW((ExeDir() + file).c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return false;
    char buf[512]; DWORD got = 0;
    ReadFile(f, buf, sizeof(buf), &got, 0); CloseHandle(f);
    std::string t(buf, got), part[2]; int line = 0;
    if (t.compare(0, 3, "\xEF\xBB\xBF") == 0) t.erase(0, 3);
    for (char c : t) {
        if (c == '\n') { if (++line > 1) break; }
        else if (c > ' ') part[line] += c;
    }
    key.assign(part[0].begin(), part[0].end());
    region.assign(part[1].begin(), part[1].end());
    return !key.empty();
}

static std::wstring Translate(const std::wstring &text, const std::wstring &tl) {
    std::string utf = Utf8(text);
    std::wstring key, region;
    if (AzureConfig(key, region)) {
        std::string body = "[{\"Text\":\"";
        for (unsigned char c : utf) {
            if (c == '"' || c == '\\') { body += '\\'; body += c; }
            else if (c < 32) { char b[8]; wsprintfA(b, "\\u%04x", c); body += b; }
            else body += c;
        }
        body += "\"}]";
        std::wstring head = L"Content-Type: application/json\r\nOcp-Apim-Subscription-Key: " + key;
        if (!region.empty()) head += L"\r\nOcp-Apim-Subscription-Region: " + region;
        std::wstring r = HttpPost(L"api.cognitive.microsofttranslator.com",
            std::wstring(L"/translate?api-version=3.0&to=") + (tl == L"zh-CN" ? std::wstring(L"zh-Hans") : tl), head, body);
        size_t p = r.find(L"\"text\":");
        return p == std::wstring::npos ? L"" : JsonString(r, r.find(L'"', p + 7));
    }
    std::string body = "q=";
    for (unsigned char c : utf) { char b[4]; wsprintfA(b, "%%%02X", c); body += b; }
    const std::wstring head = L"Content-Type: application/x-www-form-urlencoded";
    std::wstring out = ParseTranslation(HttpPost(L"translate.googleapis.com",
        L"/translate_a/single?client=gtx&sl=auto&dt=t&tl=" + tl, head, body));
    if (!out.empty()) return out;
    std::wstring r = HttpPost(L"clients5.google.com",  // đường dự phòng
        L"/translate_a/t?client=dict-chrome-ex&sl=auto&tl=" + tl, head, body);
    size_t p = r.find(L'"');
    return p == std::wstring::npos ? L"" : JsonString(r, p);
}

// mode 0: dịch cả ô đang gõ sang Trung; mode 1: dịch chữ đang bôi đen sang Việt
static DWORD WINAPI TranslateThread(LPVOID mode) {
    for (int i = 0; i < 100; i++) {  // chờ nhả Ctrl, Shift, Alt
        if (!((GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_MENU)) & 0x8000)) break;
        Sleep(20);
    }
    HWND target = GetForegroundWindow();
    std::wstring old = GetClip();
    if (!mode) { SendCtrl('A'); Sleep(50); }
    DWORD seq = GetClipboardSequenceNumber();
    SendCtrl('C');
    std::wstring text;
    for (int i = 0; i < 40 && text.empty(); i++) {  // tối đa khoảng 2 giây
        Sleep(50);
        if (seq != GetClipboardSequenceNumber()) text = GetClip();
    }
    netError = httpStatus = 0;
    std::wstring result = text.empty() || mode ? L"" : Translate(text, L"zh-CN");
    wchar_t err[200] = L"";
    if (text.empty()) lstrcpyW(err, L"Lỗi bước 1: không copy được chữ từ ô chat.");
    else if (!mode && result.empty()) wsprintfW(err, L"Lỗi bước 2: không dịch được. HTTP %lu, mã lỗi Windows %lu.", httpStatus, netError);
    else if (!mode && GetForegroundWindow() != target) lstrcpyW(err, L"Lỗi bước 3: cửa sổ chat bị mất focus.");

    if (err[0]) MessageBoxW(0, err, L"UniKey-CN", MB_TOPMOST | MB_SETFOREGROUND | MB_ICONWARNING);
    else if (mode) PostMessageW(hMain, WM_POPUP, 0, (LPARAM)new std::wstring(text));
    else if (LoadSetting(L"preview", 1)) {
        std::wstring back = Translate(result, L"vi");
        if (back.empty()) back = L"(không dịch ngược được)";
        PostMessageW(hMain, WM_PREVIEW, 0, (LPARAM)new Preview{result, back, target});
    }
    else { SetClip(result); Sleep(50); SendCtrl('V'); Sleep(600); }
    SetClip(old);
    InterlockedExchange(&busy, 0);
    return 0;
}

// Chuyển mã chữ trong clipboard. TCVN3/VNI cũ nằm trong clipboard dạng ký tự CP1252
static void ConvertClipboard(int from, int to) {
    std::wstring in = GetClip();
    if (in.empty()) { MessageBeep(MB_ICONWARNING); return; }
    UINT cpIn = from == CONV_CHARSET_UNIUTF8 ? CP_UTF8 : 1252;
    UINT cpOut = to == CONV_CHARSET_UNIUTF8 ? CP_UTF8 : 1252;
    std::string a(in.size() * 4 + 4, 0), b(in.size() * 12 + 16, 0);
    int inLen = WideCharToMultiByte(cpIn, 0, in.c_str(), (int)in.size(), &a[0], (int)a.size(), 0, 0);
    int outLen = (int)b.size();
    if (VnConvert(from, to, (BYTE *)&a[0], (BYTE *)&b[0], inLen, outLen)) { MessageBeep(MB_ICONERROR); return; }
    std::wstring out(outLen, 0);
    out.resize(MultiByteToWideChar(cpOut, 0, b.data(), outLen, &out[0], outLen));
    SetClip(out);
    MessageBoxW(0, L"Đã chuyển mã. Bấm Ctrl+V để dán.", L"UniKey-CN", MB_TOPMOST | MB_SETFOREGROUND);
}

struct Job { std::wstring text, lang; LONG id; };

static DWORD WINAPI PopupTranslate(LPVOID p) {
    Job *j = (Job *)p;
    netError = httpStatus = 0;
    std::wstring *r = new std::wstring(Translate(j->text, j->lang));
    if (r->empty()) {
        wchar_t err[120];
        wsprintfW(err, L"Không dịch được. HTTP %lu, mã lỗi %lu.", httpStatus, netError);
        *r = err;
    }
    PostMessageW(hMain, WM_RESULT, j->id, (LPARAM)r);
    delete j;
    return 0;
}

static void StartPopupTranslate(bool english) {
    DWORD v = english;
    RegSetKeyValueW(HKEY_CURRENT_USER, CFG, L"english", REG_DWORD, &v, sizeof(v));
    SetWindowTextW(hOut, L"Đang dịch...");
    Job *j = new Job{source, english ? L"en" : L"vi", ++request};
    CloseHandle(CreateThread(0, 0, PopupTranslate, j, 0, 0));
}

static LRESULT CALLBACK PopProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_COMMAND) {
        if (LOWORD(wp) == ID_VI || LOWORD(wp) == ID_EN) StartPopupTranslate(LOWORD(wp) == ID_EN);
        else if (LOWORD(wp) == ID_COPY) {
            std::wstring t(GetWindowTextLengthW(hOut) + 1, 0);
            t.resize(GetWindowTextW(hOut, &t[0], (int)t.size()));
            SetClip(t);
        } else if (LOWORD(wp) == IDCANCEL) DestroyWindow(h);
        return 0;
    }
    if (m == WM_DESTROY) { hPop = hOut = 0; request++; return 0; }
    return DefWindowProcW(h, m, wp, lp);
}

static void ShowPopup() {
    if (hPop) DestroyWindow(hPop);
    const int W = Px(420), H = Px(240);
    POINT p; GetCursorPos(&p);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
    int x = p.x + 12, y = p.y + 16;
    if (x + W > mi.rcWork.right) x = p.x - W - 12;
    if (y + H > mi.rcWork.bottom) y = p.y - H - 16;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    hPop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"UniKeyCNPop", L"Dịch",
                           WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, W, H, 0, 0, 0, 0);
    RECT r; GetClientRect(hPop, &r);
    HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    static HFONT big = CreateFontW(-Px(16), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    const wchar_t *label[] = {L"Tiếng Việt", L"English", L"Copy"};
    for (int i = 0; i < 3; i++) {
        HWND b = CreateWindowW(L"BUTTON", label[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                               Px(8 + i * 108), Px(8), Px(100), Px(28), hPop, (HMENU)(INT_PTR)(ID_VI + i), 0, 0);
        SendMessageW(b, WM_SETFONT, (WPARAM)font, TRUE);
    }
    hOut = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY,
                           Px(8), Px(44), r.right - Px(16), r.bottom - Px(52), hPop, 0, 0, 0);
    SendMessageW(hOut, WM_SETFONT, (WPARAM)big, TRUE);
    ShowWindow(hPop, SW_SHOW);
    SetForegroundWindow(hPop);
    SetFocus(hOut);
    DWORD english = LoadSetting(L"english", 0);
    StartPopupTranslate(english != 0);
}

// ---- Xem lại trước khi dán ----
static DWORD WINAPI PasteThread(LPVOID) {
    for (int i = 0; i < 100 && (GetAsyncKeyState(VK_RETURN) & 0x8000); i++) Sleep(20);
    Sleep(150);
    if (GetForegroundWindow() != pre.target) MessageBeep(MB_ICONWARNING);
    else {
        std::wstring old = GetClip();
        SetClip(pre.zh); SendCtrl('A'); Sleep(50); SendCtrl('V'); Sleep(600);
        SetClip(old);
    }
    InterlockedExchange(&busy, 0);
    return 0;
}

static LRESULT CALLBACK PrevProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_COMMAND && LOWORD(wp) == ID_PASTE) {
        if (!InterlockedExchange(&busy, 1)) {
            HWND target = pre.target;
            SetForegroundWindow(target);
            DestroyWindow(h);
            CloseHandle(CreateThread(0, 0, PasteThread, 0, 0, 0));
        }
        return 0;
    }
    if (m == WM_COMMAND && LOWORD(wp) == IDCANCEL) { DestroyWindow(h); return 0; }
    if (m == WM_DESTROY) { hPrev = 0; return 0; }
    return DefWindowProcW(h, m, wp, lp);
}

static HWND Child(HWND parent, const wchar_t *cls, const std::wstring &text, DWORD style,
                  int x, int y, int w, int h, int id) {
    HWND c = CreateWindowW(cls, text.c_str(), WS_CHILD | WS_VISIBLE | style,
                           Px(x), Px(y), Px(w), Px(h), parent, (HMENU)(INT_PTR)id, 0, 0);
    static HFONT font = CreateFontW(-Px(15), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    return c;
}

static void ShowPreview() {
    if (hPrev) DestroyWindow(hPrev);
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int W = Px(460), H = Px(320);
    hPrev = CreateWindowExW(WS_EX_TOPMOST, L"UniKeyCNPrev", L"Xem lại trước khi dán", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                            (wa.left + wa.right - W) / 2, (wa.top + wa.bottom - H) / 2, W, H, 0, 0, 0, 0);
    const DWORD box = WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY;
    Child(hPrev, L"STATIC", L"Tiếng Trung sẽ dán:", 0, 10, 8, 420, 20, 0);
    Child(hPrev, L"EDIT", pre.zh, box, 10, 30, 424, 90, 0);
    Child(hPrev, L"STATIC", L"Dịch ngược lại tiếng Việt:", 0, 10, 128, 420, 20, 0);
    Child(hPrev, L"EDIT", pre.back, box, 10, 150, 424, 80, 0);
    Child(hPrev, L"BUTTON", L"Dán (Enter)", 0, 210, 240, 110, 30, ID_PASTE);
    Child(hPrev, L"BUTTON", L"Hủy (Esc)", 0, 324, 240, 110, 30, IDCANCEL);
    ShowWindow(hPrev, SW_SHOW);
    SetForegroundWindow(hPrev);
}

// ---- Khoanh vùng màn hình để OCR ----
static HWND hSnip;
static HBITMAP shot;
static int vx, vy, vw, vh;
static POINT from, to;
static bool dragging;
struct Image { std::string px; int w, h; };

static DWORD WINAPI OcrThread(LPVOID p) {
    Image *im = (Image *)p;
    std::wstring *out = new std::wstring;
    if (OcrChinese((const unsigned char *)im->px.data(), im->w, im->h, *out))
        PostMessageW(hMain, WM_POPUP, 0, (LPARAM)out);
    else { MessageBoxW(0, out->c_str(), L"UniKey-CN OCR", MB_TOPMOST | MB_ICONWARNING); delete out; }
    delete im;
    return 0;
}

static void Crop(RECT r) {
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w < 8 || h < 8) return;
    double k = 2.0;  // phóng to giúp đọc chữ nhỏ, giới hạn 2400 px
    if (w * k > 2400) k = 2400.0 / w;
    if (h * k > 2400) k = 2400.0 / h;
    Image *im = new Image{std::string(), (int)(w * k), (int)(h * k)};
    im->px.resize((size_t)im->w * im->h * 4);
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), im->w, -im->h, 1, 32, BI_RGB}};
    void *bits = 0;
    HDC screen = GetDC(0), src = CreateCompatibleDC(screen), dst = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, 0, 0);
    HGDIOBJ a = SelectObject(src, shot), b = SelectObject(dst, dib);
    SetStretchBltMode(dst, HALFTONE);
    StretchBlt(dst, 0, 0, im->w, im->h, src, r.left, r.top, w, h, SRCCOPY);
    GdiFlush();
    if (bits) memcpy(&im->px[0], bits, im->px.size());
    SelectObject(src, a); SelectObject(dst, b);
    DeleteObject(dib); DeleteDC(src); DeleteDC(dst); ReleaseDC(0, screen);
    CloseHandle(CreateThread(0, 0, OcrThread, im, 0, 0));
}

static LRESULT CALLBACK SnipProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
    switch (m) {
    case WM_LBUTTONDOWN: from = to = p; dragging = true; SetCapture(h); return 0;
    case WM_MOUSEMOVE: if (dragging) { to = p; InvalidateRect(h, 0, FALSE); } return 0;
    case WM_LBUTTONUP: {
        if (!dragging) return 0;
        dragging = false; ReleaseCapture();
        RECT r = {min(from.x, p.x), min(from.y, p.y), max(from.x, p.x), max(from.y, p.y)};
        Crop(r); DestroyWindow(h); return 0;
    }
    case WM_RBUTTONDOWN: DestroyWindow(h); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        HDC mem = CreateCompatibleDC(dc), buf = CreateCompatibleDC(dc);
        HBITMAP back = CreateCompatibleBitmap(dc, vw, vh);
        HGDIOBJ a = SelectObject(mem, shot), b = SelectObject(buf, back);
        BitBlt(buf, 0, 0, vw, vh, mem, 0, 0, SRCCOPY);
        if (dragging) {
            HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 0, 0));
            HGDIOBJ op = SelectObject(buf, pen), ob = SelectObject(buf, GetStockObject(NULL_BRUSH));
            Rectangle(buf, from.x, from.y, to.x, to.y);
            SelectObject(buf, op); SelectObject(buf, ob); DeleteObject(pen);
        }
        BitBlt(dc, 0, 0, vw, vh, buf, 0, 0, SRCCOPY);
        SelectObject(mem, a); SelectObject(buf, b); DeleteObject(back); DeleteDC(mem); DeleteDC(buf);
        EndPaint(h, &ps); return 0;
    }
    case WM_DESTROY: hSnip = 0; dragging = false; return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void StartSnip() {
    if (hSnip) return;
    vx = GetSystemMetrics(SM_XVIRTUALSCREEN); vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    vw = GetSystemMetrics(SM_CXVIRTUALSCREEN); vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    HDC screen = GetDC(0), mem = CreateCompatibleDC(screen);
    if (shot) DeleteObject(shot);
    shot = CreateCompatibleBitmap(screen, vw, vh);
    HGDIOBJ old = SelectObject(mem, shot);
    BitBlt(mem, 0, 0, vw, vh, screen, vx, vy, SRCCOPY);
    SelectObject(mem, old); DeleteDC(mem); ReleaseDC(0, screen);
    hSnip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"UniKeyCNSnip", L"", WS_POPUP, vx, vy, vw, vh, 0, 0, 0, 0);
    ShowWindow(hSnip, SW_SHOW);
    SetForegroundWindow(hSnip);
}

static wchar_t Upper(wchar_t c) { return (wchar_t)(uintptr_t)CharUpperW((LPWSTR)(uintptr_t)c); }

// Tìm gõ tắt: khớp đúng trước, sau đó bg -> Bg (Báo giá), BG (BÁO GIÁ)
static bool FindMacro(const std::wstring &w, std::wstring &out) {
    auto it = macros.find(w);
    if (it != macros.end()) { out = it->second; return true; }
    if (w.empty() || w[0] == Lower(w[0])) return false;
    std::wstring low = w;
    bool allUpper = w.size() > 1;
    for (size_t i = 0; i < w.size(); i++) { low[i] = Lower(w[i]); if (i && w[i] == low[i]) allUpper = false; }
    it = macros.find(low);
    if (it == macros.end() || it->second.empty()) return false;
    out = it->second;
    if (allUpper) for (auto &c : out) c = Upper(c);
    else out[0] = Upper(out[0]);
    return true;
}

static void Accept() {
    static INPUT in[600]; int n = 0; ZeroMemory(in, sizeof(in));
    Hit h = hits[sel];
    if (h.replace > line.size()) return;
    std::wstring text = h.text.substr(0, 90), typed = line.substr(line.size() - h.replace);
    if (typed[0] != Lower(typed[0]) && text[0] >= L'a' && text[0] <= L'z') text[0] -= 32;
    else if (typed[0] != Lower(typed[0])) text[0] = typed[0] == 0x110 ? 0x110 : text[0];
    for (size_t i = 0; i < h.replace; i++) { AddKey(in, n, VK_BACK, 0, 0); AddKey(in, n, VK_BACK, 0, KEYEVENTF_KEYUP); }
    for (wchar_t t : text) {
        AddKey(in, n, 0, t, KEYEVENTF_UNICODE); AddKey(in, n, 0, t, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
    }
    AddKey(in, n, VK_SPACE, 0, 0); AddKey(in, n, VK_SPACE, 0, KEYEVENTF_KEYUP);
    SendInput(n, in, sizeof(INPUT));
    sug.Add(h.text, 1);  // chọn gợi ý cũng tính là đã dùng
    line = line.substr(0, line.size() - h.replace) + text + L" ";
    engine.clearBuf(); word.clear(); HideSug();
}

enum { WM_DICTDONE = WM_APP + 20 };
#include "dictation.h"

static LRESULT CALLBACK KeyProc(int code, WPARAM wp, LPARAM lp) {
    KBDLLHOOKSTRUCT *k = (KBDLLHOOKSTRUCT *)lp;
    if (code != HC_ACTION || k->dwExtraInfo == MINE) return CallNextHookEx(0, code, wp, lp);
    bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
    DWORD vk = k->vkCode;
    bool ctrl = GetAsyncKeyState(VK_CONTROL) < 0, shift = GetAsyncKeyState(VK_SHIFT) < 0;
    bool isCtrl = vk == VK_LCONTROL || vk == VK_RCONTROL, isShift = vk == VK_LSHIFT || vk == VK_RSHIFT;

    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (pid == GetCurrentProcessId() && !hPrev) return CallNextHookEx(0, code, wp, lp);

    // Ctrl+Shift (không kèm phím khác) = bật/tắt tiếng Việt
    if (isCtrl || isShift) {
        if (down) { if ((isCtrl && shift) || (isShift && ctrl)) comboClean = true; }
        else if (comboClean) { comboClean = false; sh.vietKey = !sh.vietKey; Reset(); UpdateTray(NIM_MODIFY); SaveSettings(); }
        return CallNextHookEx(0, code, wp, lp);
    }
    if (!down) return CallNextHookEx(0, code, wp, lp);
    comboClean = false;

    if (hSnip && vk == VK_ESCAPE) { PostMessageW(hSnip, WM_CLOSE, 0, 0); return 1; }
    if (hPrev && (vk == VK_RETURN || vk == VK_ESCAPE)) {
        HWND f = GetForegroundWindow();
        if (f == hPrev || f == pre.target) {  // không để Enter gửi nhầm tin tiếng Việt
            PostMessageW(hPrev, WM_COMMAND, vk == VK_RETURN ? ID_PASTE : IDCANCEL, 0);
            return 1;
        }
    }
    if (recording && vk == VK_ESCAPE) { InterlockedExchange(&stopRec, 2); return 1; }
    int action = FindHotkey(vk, ctrl, shift, GetAsyncKeyState(VK_MENU) < 0);
    if (action == HK_VE) { SendNotifyMessageW(hMain, WM_COMMAND, ID_VIET, 0); return 1; }
    if (action == HK_DICT) { Reset(); ToggleDictation(); return 1; }
    if (action == HK_OCR) { Reset(); PostMessageW(hMain, WM_COMMAND, ID_PREVIEW + 10, 0); return 1; }
    if (action == HK_ZH || action == HK_SEL) {
        Reset();
        if (!InterlockedExchange(&busy, 1))
            CloseHandle(CreateThread(0, 0, TranslateThread, (LPVOID)(INT_PTR)(action == HK_SEL), 0, 0));
        return 1;
    }
    if (!hits.empty() && !shift && GetForegroundWindow() == lastFg) {
        int num = vk >= '1' && vk <= '5' ? (int)vk - '1' : vk >= VK_NUMPAD1 && vk <= VK_NUMPAD5 ? (int)vk - VK_NUMPAD1 : -1;
        // VNI dùng số để bỏ dấu nên cần giữ Ctrl. Số đang được chọn sẵn thì gõ bình thường.
        bool needCtrl = sh.vietKey && sh.inMethod == VNI_INPUT;
        if (num >= 0 && num < (int)hits.size() && num != sel && ctrl == needCtrl && GetAsyncKeyState(VK_MENU) >= 0) {
            sel = num; InvalidateRect(hSug, 0, TRUE); return 1;
        }
    }
    if (!hits.empty() && !ctrl && !shift && GetForegroundWindow() == lastFg) {
        if (vk == VK_TAB) { Accept(); return 1; }
        if (vk == VK_ESCAPE) { HideSug(); return 1; }
        if (vk == VK_UP || vk == VK_DOWN) {
            sel = (sel + (vk == VK_UP ? (int)hits.size() - 1 : 1)) % (int)hits.size();
            InvalidateRect(hSug, 0, TRUE); return 1;
        }
    }
    HWND fg = GetForegroundWindow();
    if (fg != lastFg) { lastFg = fg; Reset(); }
    bool alt = GetAsyncKeyState(VK_MENU) < 0;
    bool win = GetAsyncKeyState(VK_LWIN) < 0 || GetAsyncKeyState(VK_RWIN) < 0;
    if (ctrl || alt || win) { Reset(); return CallNextHookEx(0, code, wp, lp); }
    if (vk == VK_CAPITAL || vk == VK_PACKET) return CallNextHookEx(0, code, wp, lp);

    BYTE st[256] = {0};
    if (shift) st[VK_SHIFT] = 0x80;
    st[VK_CAPITAL] = (BYTE)(GetKeyState(VK_CAPITAL) & 1);
    wchar_t ch[4];
    int got = ToUnicodeEx(vk, k->scanCode, st, ch, 4, 4,  // cờ 4: không đụng dead key
                          GetKeyboardLayout(GetWindowThreadProcessId(fg, 0)));
    if (got != 1 || ch[0] > 127 || (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9)) {
        Reset(); return CallNextHookEx(0, code, wp, lp);
    }
    static INPUT in[9000];
    wchar_t c = ch[0];
    // Gõ tắt: khi gặp dấu cách, Enter hoặc dấu câu
    if (c == L' ' || c == L'\r' || (!shift && (c == L'.' || c == L',' || c == L';')) ) {
        std::wstring expanded;
        if (sh.vietKey && FindMacro(word, expanded)) {
            int n = 0; ZeroMemory(in, sizeof(in));
            for (size_t i = 0; i < word.size(); i++) {
                AddKey(in, n, VK_BACK, 0, 0); AddKey(in, n, VK_BACK, 0, KEYEVENTF_KEYUP);
            }
            std::wstring text = expanded.substr(0, 4000);
            if (c != L'\r' && c != L' ') text += c;
            for (wchar_t t : text) {
                AddKey(in, n, 0, t, KEYEVENTF_UNICODE);
                AddKey(in, n, 0, t, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
            }
            if (c != L'\r') { AddKey(in, n, VK_SPACE, 0, 0); AddKey(in, n, VK_SPACE, 0, KEYEVENTF_KEYUP); }
            if (c == L'\r') { AddKey(in, n, VK_RETURN, 0, 0); AddKey(in, n, VK_RETURN, 0, KEYEVENTF_KEYUP); }
            SendInput(n, in, sizeof(INPUT));
            Reset();
            if (c == L'\r') capState = 2; else if (c == L'.') capState = 2;
            return 1;
        }
    }
    // Tự viết hoa đầu câu
    bool capped = false;
    if (autoCap && capState == 2 && c >= L'a' && c <= L'z') { c -= 32; capped = true; }
    if (c == L'\r') capState = 2;
    else if (c == L'.' || c == L'!' || c == L'?') capState = 1;
    else if (c == L' ') { if (capState) capState = 2; }
    else capState = 0;

    if (sh.vietKey) { engine.process((unsigned char)c); if (c != 8) engine.fixUO(); }
    else { engine.backs = 0; engine.keysPushed = 0; }

    if (capped && !engine.backs && !engine.keysPushed) {  // phím gốc là chữ thường: tự gửi chữ hoa
        engine.keysPushed = 1; engine.uniPush[0] = c;
    }

    // Cập nhật từ đang gõ
    bool passThrough = !engine.backs && !engine.keysPushed;
    if (c == 8) { if (passThrough && !word.empty()) word.pop_back(); }
    if (!passThrough) {
        word.resize(word.size() > (size_t)engine.backs ? word.size() - engine.backs : 0);
        word.append((const wchar_t *)engine.uniPush, engine.keysPushed);
    } else if (c == L' ' || c == L'\r' || c == L'\t' || c == L'.' || c == L',' || c == L';') word.clear();
    else if (c != 8) word += c;
    if (word.size() > 40) word.clear();

    // Đoạn đang gõ: học khi xong một từ, gợi ý khi đang gõ
    sug.SetMode(sh.vietKey != 0);
    bool suggest = LoadedSuggest && !secret;
    bool end = c == L' ' || c == L'\r' || c == L'\t' || (c < 128 && ispunct(c) && passThrough);
    if (c == 8) { if (passThrough && !line.empty()) line.pop_back(); }
    if (!passThrough) {
        line.resize(line.size() > (size_t)engine.backs ? line.size() - engine.backs : 0);
        line.append((const wchar_t *)engine.uniPush, engine.keysPushed);
    } else if (end) {
        if (suggest && !line.empty() && line.back() != L' ') sug.Learn(line);
        if (c == L' ') line += c; else line.clear();
    } else if (c != 8) line += c;
    if (line.size() > 80) line.erase(0, line.size() - 60);
    sug.SetMode(sh.vietKey != 0);
    if (suggest) ShowSug(line); else HideSug();
    if (passThrough) return CallNextHookEx(0, code, wp, lp);

    int n = 0;
    ZeroMemory(in, sizeof(in));
    for (int i = 0; i < engine.backs && n < 100; i++) {
        AddKey(in, n, VK_BACK, 0, 0); AddKey(in, n, VK_BACK, 0, KEYEVENTF_KEYUP);
    }
    for (int i = 0; i < engine.keysPushed && i < 500; i++) {
        AddKey(in, n, 0, engine.uniPush[i], KEYEVENTF_UNICODE);
        AddKey(in, n, 0, engine.uniPush[i], KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
    }
    SendInput(n, in, sizeof(INPUT));
    return 1;
}

static LRESULT CALLBACK MouseProc(int code, WPARAM wp, LPARAM lp) {
    if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN) { lastClick = ((MSLLHOOKSTRUCT *)lp)->pt; Reset(); }
    return CallNextHookEx(0, code, wp, lp);
}

static const wchar_t *RUNKEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static bool AutoRun() {
    return RegGetValueW(HKEY_CURRENT_USER, RUNKEY, L"UniKeyCN", RRF_RT_REG_SZ, 0, 0, 0) == ERROR_SUCCESS;
}

static void ToggleAutoRun() {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUNKEY, 0, KEY_SET_VALUE, &key)) return;
    if (AutoRun()) RegDeleteValueW(key, L"UniKeyCN");
    else {
        wchar_t p[MAX_PATH + 2] = L"\"";
        GetModuleFileNameW(0, p + 1, MAX_PATH); lstrcatW(p, L"\"");
        RegSetValueExW(key, L"UniKeyCN", 0, REG_SZ, (BYTE *)p, (lstrlenW(p) + 1) * 2);
    }
    RegCloseKey(key);
}

#include "panel.h"

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_PREVIEW) {
        Preview *p = (Preview *)lp; pre = *p; delete p;
        ShowPreview(); return 0;
    }
    if (m == WM_COMMAND && LOWORD(wp) == ID_PREVIEW + 10) { StartSnip(); return 0; }
    if (m == WM_COMMAND && LOWORD(wp) == ID_PREVIEW) {
        DWORD v = !LoadSetting(L"preview", 1);
        RegSetKeyValueW(HKEY_CURRENT_USER, CFG, L"preview", REG_DWORD, &v, sizeof(v));
        return 0;
    }
    if (m == WM_COMMAND && LOWORD(wp) == 302) {
        autoCap = !autoCap;
        DWORD v = autoCap;
        RegSetKeyValueW(HKEY_CURRENT_USER, CFG, L"autocap", REG_DWORD, &v, sizeof(v));
        return 0;
    }
    if (m == WM_DICTDONE) { Reset(); return 0; }
    if (m == WM_TIMER) {
        SaveDict(ExeDir());
        if (!syncDir.empty()) { LoadDict(ExeDir()); LoadMacros(); }  // nhận dữ liệu PC khác
        return 0;
    }
    if (m == WM_COMMAND && LOWORD(wp) == 400) { ShowPanel(); return 0; }
    if (m == WM_COMMAND && LOWORD(wp) == 300) {
        LoadedSuggest = !LoadedSuggest; Reset();
        DWORD v = LoadedSuggest;
        RegSetKeyValueW(HKEY_CURRENT_USER, CFG, L"suggest", REG_DWORD, &v, sizeof(v));
        return 0;
    }
    if (m == WM_COMMAND && LOWORD(wp) == 301) {
        if (MessageBoxW(h, L"Xóa toàn bộ từ đã học?", L"UniKey-CN", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            for (const wchar_t *f : {L"learned.dat", L"learned_vi.dat", L"learned_en.dat"})
                DeleteFileW((ExeDir() + f).c_str());
            if (!syncDir.empty()) for (int vi = 0; vi < 2; vi++) DeleteFileW(SyncFile(vi != 0, PcName()).c_str());
            Reset(); LoadDict(ExeDir());
        }
        return 0;
    }
    if (m == WM_POPUP) {
        std::wstring *t = (std::wstring *)lp; source = *t; delete t;
        ShowPopup(); return 0;
    }
    if (m == WM_RESULT) {
        std::wstring *t = (std::wstring *)lp;
        if (hOut && (LONG)wp == request) {
            std::wstring out;
            for (wchar_t c : *t) { if (c == L'\n') out += L'\r'; out += c; }  // EDIT cần \r\n
            SetWindowTextW(hOut, out.c_str());
        }
        delete t; return 0;
    }
    if (m == WM_TRAY && lp == WM_LBUTTONUP) {  // click trái: đổi V/E
        SendMessageW(h, WM_COMMAND, ID_VIET, 0);
    } else if (m == WM_TRAY && lp == WM_RBUTTONUP) {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, 0, 400, L"Bảng điều khiển...");
        SetMenuDefaultItem(menu, 400, FALSE);
        AppendMenuW(menu, sh.vietKey ? MF_CHECKED : 0, ID_VIET, L"Tiếng Việt (Ctrl+Shift)");
        AppendMenuW(menu, sh.inMethod == TELEX_INPUT ? MF_CHECKED : 0, ID_TELEX, L"Telex");
        AppendMenuW(menu, sh.inMethod == VNI_INPUT ? MF_CHECKED : 0, ID_VNI, L"VNI");
        AppendMenuW(menu, AutoRun() ? MF_CHECKED : 0, ID_AUTORUN, L"Khởi động cùng Windows");
        AppendMenuW(menu, LoadSetting(L"preview", 1) ? MF_CHECKED : 0, ID_PREVIEW, L"Xem lại trước khi dán (F8)");
        AppendMenuW(menu, 0, ID_PREVIEW + 10, (L"Dịch chữ trong ảnh\t" + HotkeyName(HK_OCR)).c_str());
        AppendMenuW(menu, autoCap ? MF_CHECKED : 0, 302, L"Tự viết hoa đầu câu");
        AppendMenuW(menu, LoadedSuggest ? MF_CHECKED : 0, 300, L"Gợi ý và học từ (Tab để nhận)");
        AppendMenuW(menu, 0, 301, L"Xóa dữ liệu đã học");
        AppendMenuW(menu, MF_SEPARATOR, 0, 0);
        AppendMenuW(menu, 0, ID_MACRO_EDIT, L"Sửa bảng gõ tắt");
        AppendMenuW(menu, 0, ID_MACRO_LOAD, L"Nạp lại gõ tắt");
        HMENU conv = CreatePopupMenu();
        AppendMenuW(conv, 0, ID_CONV, L"TCVN3 → Unicode");
        AppendMenuW(conv, 0, ID_CONV + 1, L"VNI → Unicode");
        AppendMenuW(conv, 0, ID_CONV + 2, L"Unicode → TCVN3");
        AppendMenuW(conv, 0, ID_CONV + 3, L"Unicode → VNI");
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)conv, L"Chuyển mã clipboard");
        AppendMenuW(menu, MF_SEPARATOR, 0, 0);
        AppendMenuW(menu, 0, ID_EXIT, L"Thoát");
        POINT p; GetCursorPos(&p); SetForegroundWindow(h);
        TrackPopupMenu(menu, TPM_RIGHTBUTTON, p.x, p.y, 0, h, 0);
        DestroyMenu(menu);
    } else if (m == WM_COMMAND) {
        switch (LOWORD(wp)) {
        case ID_VIET: sh.vietKey = !sh.vietKey; Reset(); break;
        case ID_TELEX: LoadMethod(TELEX_INPUT); break;
        case ID_VNI: LoadMethod(VNI_INPUT); break;
        case ID_AUTORUN: ToggleAutoRun(); break;
        case ID_EXIT: UpdateTray(NIM_DELETE); PostQuitMessage(0); return 0;
        case ID_MACRO_EDIT:
            ShellExecuteW(0, L"open", L"notepad.exe", (L"\"" + DataDir() + L"macro.txt\"").c_str(), 0, SW_SHOW); break;
        case ID_MACRO_LOAD: LoadMacros(); Reset(); break;
        case ID_CONV: ConvertClipboard(CONV_CHARSET_TCVN3, CONV_CHARSET_UNIUTF8); break;
        case ID_CONV + 1: ConvertClipboard(CONV_CHARSET_VNIWIN, CONV_CHARSET_UNIUTF8); break;
        case ID_CONV + 2: ConvertClipboard(CONV_CHARSET_UNIUTF8, CONV_CHARSET_TCVN3); break;
        case ID_CONV + 3: ConvertClipboard(CONV_CHARSET_UNIUTF8, CONV_CHARSET_VNIWIN); break;
        }
        SaveSettings();
        UpdateTray(NIM_MODIFY);
    }
    return DefWindowProcW(h, m, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    SetProcessDPIAware();
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_HOTKEY_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    LoadHotkeys();
    OleInitialize(0);
    CreateMutexW(0, FALSE, L"UniKeyCN_single");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    sh.vietKey = LoadSetting(L"viet", 1); sh.options.freeMarking = 1; sh.keyMode = UNICODE_CHARSET;
    LoadMethod(LoadSetting(L"method", TELEX_INPUT) == VNI_INPUT ? VNI_INPUT : TELEX_INPUT);
    LoadSyncConfig();
    LoadMacros();
    WNDCLASSW wc = {}; wc.lpfnWndProc = WndProc; wc.hInstance = inst; wc.lpszClassName = L"UniKeyCN";
    RegisterClassW(&wc);
    WNDCLASSW pc = {}; pc.lpfnWndProc = PopProc; pc.hInstance = inst; pc.lpszClassName = L"UniKeyCNPop";
    pc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); pc.hCursor = LoadCursor(0, IDC_ARROW);
    RegisterClassW(&pc);
    pc.lpfnWndProc = PrevProc; pc.lpszClassName = L"UniKeyCNPrev"; RegisterClassW(&pc);
    WNDCLASSW sc = {}; sc.lpfnWndProc = SnipProc; sc.hInstance = inst; sc.lpszClassName = L"UniKeyCNSnip";
    sc.hCursor = LoadCursor(0, IDC_CROSS); RegisterClassW(&sc);
    WNDCLASSW uc = {}; uc.lpfnWndProc = PanelProc; uc.hInstance = inst; uc.lpszClassName = L"UniKeyCNPanel";
    uc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH); uc.hCursor = LoadCursor(0, IDC_ARROW); RegisterClassW(&uc);
    hMain = CreateWindowW(wc.lpszClassName, L"", 0, 0, 0, 0, 0, 0, 0, inst, 0);
    UpdateTray(NIM_ADD);
    static std::wstring dir = ExeDir();
    LoadDict(dir);
    LoadWords(dir + L"english.txt", sug.english);
    LoadWords(dir + L"english_common.txt", sug.common);
    LoadedSuggest = LoadSetting(L"suggest", 1) != 0;
    autoCap = LoadSetting(L"autocap", 1) != 0;
    WNDCLASSW gc = {}; gc.lpfnWndProc = SugProc; gc.hInstance = inst; gc.lpszClassName = L"UniKeyCNSug";
    RegisterClassW(&gc);
    hSug = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, gc.lpszClassName, L"",
                           WS_POPUP | WS_BORDER, 0, 0, 0, 0, 0, 0, inst, 0);
    CloseHandle(CreateThread(0, 0, GuardThread, &dir, 0, 0));
    SetTimer(hMain, 1, 120000, 0);
    HHOOK kh = SetWindowsHookExW(WH_KEYBOARD_LL, KeyProc, inst, 0);
    HHOOK mh = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, inst, 0);
    if (!kh) MessageBoxW(0, L"Không bắt được bàn phím", L"UniKey-CN", MB_ICONERROR);
    MSG msg;
    while (GetMessageW(&msg, 0, 0, 0) > 0) {
        if (hPop && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && GetAncestor(msg.hwnd, GA_ROOT) == hPop) {
            DestroyWindow(hPop); continue;
        }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    SaveDict(ExeDir());
    UnhookWindowsHookEx(kh); UnhookWindowsHookEx(mh);
    return 0;
}
