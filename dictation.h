// Đọc chính tả: Ctrl+Shift+F9 bắt đầu/dừng, Esc hủy. Ngôn ngữ theo chế độ V/E.
#include <mmsystem.h>
static volatile LONG recording = 0, stopRec = 0;  // stopRec: 1 = gửi, 2 = hủy
static HWND hRec;
struct Dict { std::wstring key, region, lang; HWND target; };

static void Fail(const wchar_t *msg) { MessageBoxW(0, msg, L"UniKey-CN dictation", MB_TOPMOST | MB_ICONWARNING); }

static void Dictate(const Dict &d) {
    const DWORD RATE = 16000, MAXB = RATE * 2 * 55;  // tối đa 55 giây (API nhận 60 giây)
    std::string wav(44 + MAXB, 0);
    WAVEFORMATEX f = {WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0};
    HWAVEIN in = 0;
    if (waveInOpen(&in, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL)) { Fail(L"Không mở được micro."); return; }
    WAVEHDR h = {&wav[44], MAXB};
    waveInPrepareHeader(in, &h, sizeof(h)); waveInAddBuffer(in, &h, sizeof(h)); waveInStart(in);
    while (!stopRec && !(h.dwFlags & WHDR_DONE)) Sleep(30);
    waveInReset(in);
    DWORD len = h.dwBytesRecorded;
    waveInUnprepareHeader(in, &h, sizeof(h)); waveInClose(in);
    if (stopRec == 2 || len < RATE) return;  // hủy hoặc ngắn hơn 0,5 giây

    auto put = [&](int at, DWORD v, int n) { memcpy(&wav[at], &v, n); };
    memcpy(&wav[0], "RIFF", 4); put(4, len + 36, 4); memcpy(&wav[8], "WAVEfmt ", 8);
    put(16, 16, 4); put(20, 1, 2); put(22, 1, 2); put(24, RATE, 4); put(28, RATE * 2, 4);
    put(32, 2, 2); put(34, 16, 2); memcpy(&wav[36], "data", 4); put(40, len, 4);
    wav.resize(44 + len);

    SetWindowTextW(hRec, L"  Đang nhận dạng...");
    std::wstring r = HttpPost((d.region + L".stt.speech.microsoft.com").c_str(),
        L"/speech/recognition/conversation/cognitiveservices/v1?language=" + d.lang,
        L"Content-Type: audio/wav; codecs=audio/pcm; samplerate=16000\r\nOcp-Apim-Subscription-Key: " + d.key, wav);
    size_t p = r.find(L"\"DisplayText\":");
    std::wstring text = p == std::wstring::npos ? L"" : JsonString(r, r.find(L'"', p + 14));
    if (text.empty()) {
        wchar_t e[120];
        wsprintfW(e, L"Không nhận được chữ. HTTP %lu, mã lỗi %lu.", httpStatus, netError);
        Fail(e); return;
    }
    if (GetForegroundWindow() != d.target) { SetClip(text); Fail(L"Cửa sổ đã đổi. Chữ nằm trong clipboard, bấm Ctrl+V để dán."); return; }
    for (wchar_t c : text + L" ") {
        INPUT k[2] = {}; int n = 0;
        AddKey(k, n, 0, c, KEYEVENTF_UNICODE); AddKey(k, n, 0, c, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
        SendInput(n, k, sizeof(INPUT));
    }
    PostMessageW(hMain, WM_DICTDONE, 0, 0);
}

static DWORD WINAPI DictThread(LPVOID p) {
    Dict *d = (Dict *)p;
    Dictate(*d);
    delete d;
    ShowWindowAsync(hRec, SW_HIDE);
    InterlockedExchange(&recording, 0);
    return 0;
}

static void ToggleDictation() {
    if (recording) { InterlockedCompareExchange(&stopRec, 1, 0); return; }
    Dict *d = new Dict;
    if (!AzureConfig(d->key, d->region, L"speech.txt") || d->region.empty()) {
        delete d;
        PostMessageW(hMain, WM_DICTDONE, 1, 0);  // báo lỗi ngoài hook
        return;
    }
    d->lang = sh.vietKey ? L"vi-VN" : L"en-US";
    d->target = GetForegroundWindow();
    if (!hRec) hRec = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"",
                                      WS_POPUP | WS_BORDER | SS_CENTERIMAGE, 0, 0, Px(320), Px(34), 0, 0, 0, 0);
    SetWindowTextW(hRec, sh.vietKey ? L"  ● Đang nghe (VN). Ctrl+Shift+F9 để xong" : L"  ● Listening (EN). Ctrl+Shift+F9 to finish");
    POINT pt; GetCursorPos(&pt);
    SetWindowPos(hRec, HWND_TOPMOST, pt.x + 12, pt.y + 16, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    stopRec = 0; recording = 1;
    CloseHandle(CreateThread(0, 0, DictThread, d, 0, 0));
}
