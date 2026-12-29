// Đọc chính tả OFFLINE (tinyasr): Ctrl+Shift+F9 bắt đầu/dừng, Esc hủy.
// Model tiếng Việt local nằm ở models/ cạnh exe (vi.tzf + silero_vad.onnx + tinypar.tpar tuỳ chọn).
// Không cần speech.txt / Azure. Thu âm 16 kHz mono PCM qua waveIn, nạp vào tinyasr (file API),
// chữ ra chèn vào cửa sổ đang gõ như hành vi cũ.
#include <mmsystem.h>
#include <vector>
#include <cstring>
#include "tinyasr.h"

static volatile LONG recording = 0, stopRec = 0;  // stopRec: 1 = gửi, 2 = hủy
static HWND hRec;
static tinyasr_models *gAsr = 0;
static bool gAsrTried = false;

static void DictFail(const wchar_t *msg) { MessageBoxW(0, msg, L"UniKey-CN dictation", MB_TOPMOST | MB_ICONWARNING); }

static std::string W2U8(const std::wstring &w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), 0, 0, 0, 0);
    std::string s(n, 0);
    if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, 0, 0);
    return s;
}

static std::wstring U8ToW(const char *u, size_t n) {
    if (!n) return L"";
    int c = MultiByteToWideChar(CP_UTF8, 0, u, (int)n, 0, 0);
    std::wstring w(c, 0);
    if (c) MultiByteToWideChar(CP_UTF8, 0, u, (int)n, &w[0], c);
    return w;
}

// Nạp model một lần (lazy). Trả true nếu sẵn sàng; err mô tả lỗi.
static bool AsrReady(std::wstring &err) {
    if (gAsr) return true;
    if (gAsrTried) { err = L"Model ASR không nạp được (xem lỗi trước)."; return false; }
    gAsrTried = true;
    std::wstring dir = ExeDir();
    std::wstring asrPath = dir + L"models\\vi.tzf";
    std::wstring vadPath = dir + L"models\\silero_vad.onnx";
    std::wstring paraPath = dir + L"models\\tinypar.tpar";
    if (GetFileAttributesW(asrPath.c_str()) == INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(vadPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        err = L"Thiếu model ASR. Tạo thư mục models cạnh UniKeyCN.exe chứa vi.tzf và silero_vad.onnx (tải từ github.com/dkaraush/tinyasr, thư mục models).";
        return false;
    }
    char ebuf[256] = {0};
    std::string a = W2U8(asrPath), v = W2U8(vadPath);
    gAsr = tinyasr_load_file(a.c_str(), v.c_str(), ebuf, sizeof(ebuf));
    if (!gAsr) { err = L"Lỗi nạp model: " + U8ToW(ebuf, strlen(ebuf)); return false; }
    if (GetFileAttributesW(paraPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::string p = W2U8(paraPath);
        tinyasr_set_para_file(gAsr, p.c_str(), ebuf, sizeof(ebuf));
    }
    return true;
}

// Giải mã chuỗi JSON words [{"text":"...","start":..,"end":..},...] thành đoạn văn bản.
static std::wstring AsrWordsToW(const char *js) {
    std::wstring out;
    const char *p = js;
    auto hex = [](char c) -> int { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
    while ((p = strstr(p, "\"text\":")) != 0) {
        p += 8; while (*p == ' ') p++;
        if (*p != '"') break;
        p++;
        std::string utf;
        while (*p && *p != '"') {
            if (*p == '\\' && p[1]) {
                p++;
                if (*p == 'n') utf += '\n'; else if (*p == 't') utf += '\t'; else if (*p == 'r') utf += '\r';
                else if (*p == 'u' && p[1] && p[2] && p[3] && p[4]) {
                    unsigned cp = 0;
                    for (int i = 0; i < 4; i++) { p++; cp = (cp << 4) | hex(*p); }
                    if (cp < 0x80) utf += (char)cp;
                    else if (cp < 0x800) { utf += (char)(0xC0 | (cp >> 6)); utf += (char)(0x80 | (cp & 0x3F)); }
                    else { utf += (char)(0xE0 | (cp >> 12)); utf += (char)(0x80 | ((cp >> 6) & 0x3F)); utf += (char)(0x80 | (cp & 0x3F)); }
                } else utf += *p;
                p++;
            } else utf += *p++;
        }
        std::wstring w = U8ToW(utf.data(), utf.size());
        if (!out.empty() && !w.empty() && w.back() != L' ' && out.back() != L' ') out += L' ';
        out += w;
    }
    return out;
}

static std::wstring AsrTranscribe(const std::vector<short> &pcm, const char *lang) {
    std::vector<float> f(pcm.size());
    for (size_t i = 0; i < pcm.size(); i++) f[i] = pcm[i] / 32768.0f;
    char ebuf[256] = {0};
    tinyasr_file *tf = tinyasr_file_new(gAsr, lang, 4, ebuf, sizeof(ebuf));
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

static void Dictate(HWND target) {
    const DWORD RATE = 16000;
    const DWORD MAXB = RATE * 2 * 60;  // tối đa 60 giây
    std::vector<short> pcm(MAXB / 2);
    WAVEFORMATEX f = {WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0};
    HWAVEIN in = 0;
    if (waveInOpen(&in, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL)) { DictFail(L"Không mở được micro."); return; }
    WAVEHDR h = {0};
    h.lpData = (LPSTR)pcm.data();
    h.dwBufferLength = MAXB;
    waveInPrepareHeader(in, &h, sizeof(h)); waveInAddBuffer(in, &h, sizeof(h)); waveInStart(in);
    while (!stopRec && !(h.dwFlags & WHDR_DONE)) Sleep(30);
    waveInReset(in);
    DWORD len = h.dwBytesRecorded;
    waveInUnprepareHeader(in, &h, sizeof(h)); waveInClose(in);
    if (stopRec == 2 || len < RATE) return;  // hủy hoặc ngắn hơn 0,5 giây
    pcm.resize(len / 2);

    SetWindowTextW(hRec, L"  Đang nhận dạng...");
    std::wstring text = AsrTranscribe(pcm, "vi");
    if (text.empty()) { DictFail(L"Không nhận được chữ (hãy thử lại, nói to và rõ hơn)."); return; }
    if (GetForegroundWindow() != target) { SetClip(text); DictFail(L"Cửa sổ đã đổi. Chữ nằm trong clipboard, bấm Ctrl+V để dán."); return; }
    for (wchar_t c : text + L" ") {
        INPUT k[2] = {}; int n = 0;
        AddKey(k, n, 0, c, KEYEVENTF_UNICODE); AddKey(k, n, 0, c, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
        SendInput(n, k, sizeof(INPUT));
    }
    PostMessageW(hMain, WM_DICTDONE, 0, 0);
}

static DWORD WINAPI DictThread(LPVOID p) {
    HWND target = (HWND)p;
    Dictate(target);
    ShowWindowAsync(hRec, SW_HIDE);
    InterlockedExchange(&recording, 0);
    return 0;
}

static void ToggleDictation() {
    if (recording) { InterlockedCompareExchange(&stopRec, 1, 0); return; }
    std::wstring err;
    if (!AsrReady(err)) { DictFail(err.c_str()); return; }
    if (!hRec) hRec = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"",
                                      WS_POPUP | WS_BORDER | SS_CENTERIMAGE, 0, 0, Px(320), Px(34), 0, 0, 0, 0);
    SetWindowTextW(hRec, L"  ● Đang nghe (VN, offline). Ctrl+Shift+F9 để xong");
    POINT pt; GetCursorPos(&pt);
    SetWindowPos(hRec, HWND_TOPMOST, pt.x + 12, pt.y + 16, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    stopRec = 0; recording = 1;
    CloseHandle(CreateThread(0, 0, DictThread, (LPVOID)GetForegroundWindow(), 0, 0));
}
