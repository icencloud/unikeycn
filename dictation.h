// Đọc chính tả OFFLINE (tinyasr): Ctrl+Shift+F9 bắt đầu/dừng, Esc hủy.
// Model tiếng Việt local nằm ở models/ cạnh exe (vi.tzf + silero_vad.onnx + tinypar.tpar tuỳ chọn).
// Không cần speech.txt / Azure. Thu âm qua waveIn (16 kHz mono PCM nếu được, ngược lại mở định dạng
// gốc rồi resample về 16 kHz mono), nạp vào tinyasr (file API), chữ ra chèn vào cửa sổ đang gõ như cũ.
// Ghi nhật ký chẩn đoán vào dictation.log cạnh exe (xoay vòng 1 file, ~16 KB).
#include <windows.h>
#include <mmsystem.h>
#include <vector>
#include <cstring>
#include <cstdio>
#include <cstdarg>
#include "tinyasr.h"
#include "asr_core.h"   // AsrW2U8 / AsrU8ToW / AsrWordsToW / AsrTranscribe (parser đã sửa)

static const wchar_t *ASR_VER = L"v15";

static volatile LONG recording = 0, stopRec = 0;  // stopRec: 1 = gửi, 2 = hủy
static HWND hRec;
static tinyasr_models *gAsr[2] = {0, 0};  // chỉ dùng [1] = tiếng Việt
struct DictJob { HWND target; bool vi; };

static const wchar_t *ModelFile(bool vi) { (void)vi; return L"models\\vi.tzf"; }

static bool FileAttrOk(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static bool ModelFilesExist(bool vi) {
    std::wstring dir = ExeDir();
    return FileAttrOk(dir + ModelFile(vi)) && FileAttrOk(dir + L"models\\silero_vad.onnx");
}

static void DictFail(const wchar_t *msg) { MessageBoxW(0, msg, L"UniKey-CN dictation", MB_TOPMOST | MB_ICONWARNING); }

// Ghi 1 dòng UTF-8 vào <exedir>\dictation.log. Nếu file đã >16 KB thì ghi đè (xoay vòng 1 file).
static void DictLog(const wchar_t *fmt, ...) {
    wchar_t wbuf[2048];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(wbuf, sizeof(wbuf) / sizeof(wbuf[0]), _TRUNCATE, fmt, ap);
    va_end(ap);
    std::wstring line = wbuf;
    line += L"\r\n";
    std::string s = AsrW2U8(line);
    std::wstring path = ExeDir() + L"dictation.log";
    FILE *f = _wfopen(path.c_str(), L"ab");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fclose(f);
        if (sz > 16384) f = _wfopen(path.c_str(), L"wb");  // bắt đầu lại cho gọn
        else f = _wfopen(path.c_str(), L"ab");
    }
    if (f) { fwrite(s.data(), 1, s.size(), f); fclose(f); }
}

static DWORD FileSizeW(const std::wstring &p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD sz = GetFileSize(h, 0);
    CloseHandle(h);
    return sz;
}

// Nạp model một lần (lazy), CHỈ gọi từ DictThread (không bao giờ từ hook bàn phím). Trả true nếu sẵn sàng; err mô tả lỗi.
static bool AsrReady(bool vi, std::wstring &err) {
    if (gAsr[vi]) return true;
    std::wstring dir = ExeDir();
    std::wstring asrPath = dir + ModelFile(vi);
    std::wstring vadPath = dir + L"models\\silero_vad.onnx";
    std::wstring paraPath = dir + L"models\\tinypar.tpar";
    DictLog(L"=== AsrReady (%s) model %u bytes, vad %u bytes ===", ASR_VER, FileSizeW(asrPath), FileSizeW(vadPath));
    char ebuf[256] = {0};
    std::string a = AsrW2U8(asrPath), v = AsrW2U8(vadPath);
    gAsr[vi] = tinyasr_load_file(a.c_str(), v.c_str(), ebuf, sizeof(ebuf));
    if (!gAsr[vi]) {
        err = L"Lỗi nạp model: " + AsrU8ToW(ebuf, strlen(ebuf));
        DictLog(L"AsrReady: tinyasr_load_file failed: %hs", ebuf);
        return false;
    }
    if (GetFileAttributesW(paraPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::string p = AsrW2U8(paraPath);
        tinyasr_set_para_file(gAsr[vi], p.c_str(), ebuf, sizeof(ebuf));
        DictLog(L"AsrReady: loaded optional tinypar.tpar");
    }
    DictLog(L"AsrReady: model loaded OK");
    return true;
}

// Thử mở waveIn với (rate, ch, bits). Trả true nếu mở được; ngược lại ghi lỗi vào err (nếu có) + log.
static bool TryOpenWaveIn(HWAVEIN &in, WAVEFORMATEX &f, DWORD rate, WORD ch, WORD bits, wchar_t *err, size_t errlen) {
    f = {};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = ch;
    f.nSamplesPerSec = rate;
    f.wBitsPerSample = bits;
    f.nBlockAlign = ch * (bits / 8);
    f.nAvgBytesPerSec = rate * f.nBlockAlign;
    f.cbSize = 0;
    MMRESULT mr = waveInOpen(&in, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL);
    if (mr != MMSYSERR_NOERROR) {
        wchar_t et[256] = {0};
        if (err && errlen) { waveInGetErrorTextW(mr, err, (UINT)errlen); }
        waveInGetErrorTextW(mr, et, 256);
        DictLog(L"waveInOpen(%lu Hz, %u ch, %u bit) failed: %s", rate, ch, bits, et);
        return false;
    }
    return true;
}

// PCM int16 xen kẽ (nCh kênh, rate Hz) -> 16 kHz mono int16 (nội suy tuyến tính + gộp kênh).
static void ResampleTo16kMono(const short *src, size_t frames, WORD nCh, DWORD rate, std::vector<short> &dst) {
    dst.clear();
    if (!src || !frames || !nCh || !rate) return;
    double step = (double)rate / 16000.0;
    size_t outN = (size_t)(frames / step);
    if (outN < 1) outN = 1;
    dst.reserve(outN);
    for (size_t i = 0; i < outN; i++) {
        double pos = i * step;
        size_t idx = (size_t)pos;
        double frac = pos - idx;
        double acc = 0.0;
        for (WORD c = 0; c < nCh; c++) {
            size_t a = idx * nCh + c;
            size_t b = a + nCh;
            if (b >= frames * nCh) b = a;
            double s0 = (double)src[a], s1 = (double)src[b];
            acc += s0 + (s1 - s0) * frac;
        }
        acc /= (double)nCh;
        int v = (int)(acc + (acc >= 0 ? 0.5 : -0.5));
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        dst.push_back((short)v);
    }
}

static void Dictate(HWND target, bool vi) {
    const DWORD RATE = 16000;
    DictLog(L"=== dictation start (%s) ===", ASR_VER);

    UINT ndev = waveInGetNumDevs();
    DictLog(L"waveInGetNumDevs() = %u", ndev);
    if (ndev == 0) {
        DictLog(L"no audio input device");
        DictFail(L"Không tìm thấy micro (không có thiết bị ghi âm).");
        return;
    }

    WAVEINCAPSW cap = {};
    if (waveInGetDevCapsW(WAVE_MAPPER, &cap, sizeof(cap)) == MMSYSERR_NOERROR) {
        DictLog(L"mapper device: %s (channels=%u, formats=0x%X)", cap.szPname, cap.wChannels, (unsigned)cap.dwFormats);
    }

    HWAVEIN in = 0;
    WAVEFORMATEX f = {};
    wchar_t werr[256] = {0};
    DWORD rate = RATE; WORD ch = 1, bits = 16;

    bool opened = TryOpenWaveIn(in, f, rate, ch, bits, werr, 256);
    if (!opened) {
        DictLog(L"16 kHz mono failed; trying native formats (will resample to 16 kHz mono)");
        static const DWORD rates[] = {48000, 44100, 22050, 11025, 8000};
        bool done = false;
        for (int ci = 1; ci >= 0 && !done; ci--) {          // 2 kênh trước, rồi 1 kênh
            WORD c = (WORD)(ci == 1 ? 2 : 1);
            for (DWORD r : rates) {
                if (TryOpenWaveIn(in, f, r, c, 16, werr, 256)) { rate = r; ch = c; bits = 16; done = true; break; }
            }
        }
        if (!done) {
            DictLog(L"all waveInOpen attempts failed; last error: %s", werr);
            DictFail(L"Không mở được micro.");
            return;
        }
        DictLog(L"fallback format opened: %lu Hz, %u ch, %u bit", rate, ch, bits);
    }

    DWORD frameBytes = ch * (bits / 8);
    DWORD MAXB = rate * frameBytes * 60;   // tối đa 60 giây
    if (MAXB < 1) MAXB = 1;
    std::vector<char> raw(MAXB);
    WAVEHDR h = {0};
    h.lpData = raw.data();
    h.dwBufferLength = MAXB;

    MMRESULT mr = waveInPrepareHeader(in, &h, sizeof(h));
    if (mr != MMSYSERR_NOERROR) { DictLog(L"waveInPrepareHeader failed"); waveInClose(in); DictFail(L"Không mở được micro."); return; }
    mr = waveInAddBuffer(in, &h, sizeof(h));
    if (mr != MMSYSERR_NOERROR) { DictLog(L"waveInAddBuffer failed"); waveInUnprepareHeader(in, &h, sizeof(h)); waveInClose(in); DictFail(L"Không mở được micro."); return; }
    mr = waveInStart(in);
    if (mr != MMSYSERR_NOERROR) { DictLog(L"waveInStart failed"); waveInReset(in); waveInUnprepareHeader(in, &h, sizeof(h)); waveInClose(in); DictFail(L"Không mở được micro."); return; }

    while (!stopRec && !(h.dwFlags & WHDR_DONE)) Sleep(30);
    waveInReset(in);
    DWORD len = h.dwBytesRecorded;
    waveInUnprepareHeader(in, &h, sizeof(h));
    waveInClose(in);

    double durSec = (double)len / (double)(rate * frameBytes);
    DictLog(L"recorded %lu bytes @ %lu Hz %u ch %u bit (%.2f s)", len, rate, ch, bits, durSec);

    if (stopRec == 2) { DictLog(L"cancelled (Esc)"); return; }

    std::vector<short> pcm;
    if (rate == RATE && ch == 1 && bits == 16) {
        pcm.assign((short *)raw.data(), (short *)raw.data() + len / 2);
    } else {
        size_t frames = len / frameBytes;
        ResampleTo16kMono((short *)raw.data(), frames, ch, rate, pcm);
    }
    DictLog(L"pcm 16k mono frames=%lu (%.2f s)", (unsigned long)pcm.size(), (double)pcm.size() / RATE);

    if (pcm.size() < RATE / 2) { DictLog(L"too short (<0.5s), skip"); return; }  // ngắn hơn 0,5 giây

    SetWindowTextW(hRec, (L"  ● Đang nghe. " + HotkeyName(HK_DICT) + L" để xong, Esc hủy").c_str());
    std::wstring err;
    if (!AsrReady(vi, err)) { DictFail(err.c_str()); return; }
    std::wstring text = AsrTranscribe(gAsr[vi], pcm, vi ? "vi" : "en");
    DictLog(L"ASR %hs text length=%lu", vi ? "vi" : "en", (unsigned long)text.size());  // không ghi nội dung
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
    DictJob *j = (DictJob *)p;
    if (ModelFilesExist(j->vi)) Dictate(j->target, j->vi);
    else {
        std::wstring m = L"Thiếu model. Cần trong thư mục models cạnh UniKeyCN.exe: silero_vad.onnx và ";
        DictFail((m + (ModelFile(j->vi) + 7)).c_str());
    }
    delete j;
    ShowWindowAsync(hRec, SW_HIDE);
    InterlockedExchange(&recording, 0);
    return 0;
}

// Gọi từ hook bàn phím: không được làm việc gì chậm ở đây
static void ToggleDictation() {
    if (recording) { InterlockedCompareExchange(&stopRec, 1, 0); return; }
    if (!hRec) hRec = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"",
                                      WS_POPUP | WS_BORDER | SS_CENTERIMAGE, 0, 0, Px(320), Px(34), 0, 0, 0, 0);
    const bool vi = true;  // chỉ đọc chính tả tiếng Việt
    SetWindowTextW(hRec, vi ? L"  ● Đang nghe (VN, offline). Ctrl+Shift+F9 để xong" : L"  ● Listening (EN, offline). Ctrl+Shift+F9 to finish");
    POINT pt; GetCursorPos(&pt);
    SetWindowPos(hRec, HWND_TOPMOST, pt.x + 12, pt.y + 16, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    stopRec = 0; recording = 1;
    CloseHandle(CreateThread(0, 0, DictThread, new DictJob{GetForegroundWindow(), vi}, 0, 0));
}
