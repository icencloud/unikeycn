// ASR test harness (console) — chạy trên GitHub Actions (windows-latest).
// 1) Test parse AsrWordsToW: bắt đúng lỗi off-by-one (JSON tinyasr KHÔNG có khoảng trắng sau ':')
//    và lỗi line-continuation (comment kết thúc bằng backslash nuốt mất lệnh q++).
// 2) Transcribe 1 file wav tiếng Việt QUA wrapper thật AsrTranscribe (tinyasr file API),
//    không gọi trực tiếp tinyasr_file_* ngoài wrapper.
// Dùng: asr_harness.exe <model.tzf> <silero_vad.onnx> <vi_sample.wav>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "../asr_core.h"

static int g_fail = 0;

static void check(const char *name, const std::wstring &got, const std::wstring &want) {
    bool ok = (got == want);
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) {
        g_fail++;
        std::string g = AsrW2U8(got), w = AsrW2U8(want);
        printf("   got =[%s]\n   want=[%s]\n", g.c_str(), w.c_str());
    }
}

static void run_parser_tests() {
    printf("== AsrWordsToW parser tests ==\n");
    // JSON đúng dạng tinyasr phát ra: {"text":"...","start":..,"end":..} — KHÔNG khoảng trắng sau ':'
    check("no-space", AsrWordsToW(R"([{"text":"Xin","start":0.0,"end":0.3},{"text":"chào","start":0.4,"end":0.7}])"), L"Xin chào");
    check("with-space", AsrWordsToW(R"([{"text": "bạn", "start":0.0,"end":0.3}])"), L"bạn");
    // escape: \" \\ \n \u00e9 phải giải mã đúng, và không bị comment trailing-backslash nuốt q++
    check("escapes", AsrWordsToW(R"([{"text":"a\"b\\c\nd\u00e9","start":0,"end":1}])"), L"a\"b\\c\ndé");
    check("join", AsrWordsToW(R"([{"text":"你","start":0,"end":1,"join":true},{"text":"好","start":1,"end":2,"join":true}])"), L"你好");
    check("vi", AsrWordsToW(R"([{"text":"Đường","start":0,"end":0.4},{"text":"thép","start":0.5,"end":0.9},{"text":"Việt","start":1.0,"end":1.3},{"text":"Nam.","start":1.4,"end":1.7}])"), L"Đường thép Việt Nam.");
    check("no-join-space", AsrWordsToW(R"([{"text":"xin","start":0,"end":1},{"text":"chào","start":1,"end":2}])"), L"xin chào");
    printf("== parser tests done (fail=%d) ==\n", g_fail);
}

// Tìm data chunk trong RIFF/WAVE.
static bool wav_data(const unsigned char *buf, size_t n, size_t *off, size_t *len) {
    if (n < 12 || memcmp(buf, "RIFF", 4) || memcmp(buf + 8, "WAVE", 4)) return false;
    size_t p = 12;
    while (p + 8 <= n) {
        uint32_t sz = (uint32_t)buf[p + 4] | ((uint32_t)buf[p + 5] << 8) | ((uint32_t)buf[p + 6] << 16) | ((uint32_t)buf[p + 7] << 24);
        if (!memcmp(buf + p, "data", 4)) { *off = p + 8; *len = sz; return true; }
        p += 8 + sz + (sz & 1);  // chunk luôn word-aligned
    }
    return false;
}

static int run_transcription(const char *model, const char *vad, const char *wav) {
    printf("== transcription via AsrTranscribe ==\n");
    char ebuf[512] = {0};
    tinyasr_models *m = tinyasr_load_file(model, vad, ebuf, sizeof(ebuf));
    if (!m) { printf("LOAD FAIL: %s\n", ebuf); return 1; }
    printf("model loaded, version=%u langs=%u\n", tinyasr_version(), tinyasr_lang_count(m));

    FILE *f = fopen(wav, "rb");
    if (!f) { printf("no wav %s\n", wav); tinyasr_free(m); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<unsigned char> buf(n > 0 ? (size_t)n : 0);
    if (n > 0) fread(buf.data(), 1, (size_t)n, f);
    fclose(f);

    size_t off = 0, len = 0;
    if (!wav_data(buf.data(), buf.size(), &off, &len)) { printf("bad wav\n"); tinyasr_free(m); return 1; }
    short *s16 = (short *)(buf.data() + off);
    size_t nsamp = len / 2;
    std::vector<short> pcm(nsamp);
    for (size_t i = 0; i < nsamp; i++) pcm[i] = s16[i];
    printf("audio: %zu samples (%.2fs)\n", nsamp, nsamp / 16000.0);

    std::wstring text = AsrTranscribe(m, pcm, "vi");
    tinyasr_free(m);

    std::string u8 = AsrW2U8(text);
    printf("TRANSCRIBE=[%s]\n", u8.c_str());

    bool ok = !text.empty() && text.find(L"chào") != std::wstring::npos && text.find(L"máy tính") != std::wstring::npos;
    printf("[%s] transcription contains expected Vietnamese text\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    run_parser_tests();
    if (g_fail) { printf("PARSER FAILURES: %d\n", g_fail); return 1; }

    const char *model = argc > 1 ? argv[1] : "models/vi.tzf";
    const char *vad = argc > 2 ? argv[2] : "models/silero_vad.onnx";
    const char *wav = argc > 3 ? argv[3] : "test/vi_sample.wav";

    // Nếu không có model thì vẫn coi là đạt (parser tests đã đủ chặn regression).
    FILE *t = fopen(model, "rb");
    if (!t) { printf("SKIP transcription: model not found at %s\n", model); return 0; }
    fclose(t);

    return run_transcription(model, vad, wav);
}
