# v15
- Model ASR nạp trong luồng phụ, không còn nạp trong hook bàn phím.
- Đọc chính tả theo chế độ: V = models/vi.tzf, E = models/en-es-it-pt.tzf.
- dictation.log không còn ghi nội dung đã đọc.
- Artifact là thư mục đầy đủ (exe, dữ liệu, models, giấy phép).
- tinyasr hiện là GPL-3.0-or-later (không phải Apache-2.0 như ghi ở dưới).

# UniKeyCN v14 — build notes

## Sửa lỗi v14 (2 bug)
### Bug 1 — Đọc chính tả không ra tiếng Việt (JSON parser off-by-one)
- `tinyasr` trả JSON **KHÔNG có khoảng trắng sau dấu `:`**: `{"text":"Xin","start":0.0,"end":0.16}`.
- Parser cũ (`dictation.h`) tìm `"text":` rồi `p += 8` (đáng lẽ `7`), nên nhảy qua mất dấu mở `"` của giá trị → `strstr` trả về chuỗi rỗng → “Không nhận được chữ”.
- Đã sửa bằng parser mới `AsrWordsToW` trong `asr_core.h` (dùng chung cho app + test): tìm `"text"`, bỏ qua khoảng trắng tuỳ ý sau `:`, giải mã escape `\"`, `\\`, `\n`, `\t`, `\r`, `\uXXXX`, tôn trọng `"join":true` (không chèn khoảng trắng trước từ — cần cho Hán/Khmer).
- **Chú ý bẫy phụ đã gặp**: dòng comment `// \" -> " ; \\ -> \` kết thúc bằng backslash → C/C++ coi là line-continuation, nuốt luôn lệnh `q++;` ở dòng kế tiếp. Đã bỏ backslash cuối comment.

### Bug 2 — Popup thông báo vỡ font tiếng Việt (thiếu /utf-8 + thiếu BOM)
- `dictation.h` là UTF-8 **không có BOM** (các file khác có BOM `EF BB BF`). `build.bat` **không có `/utf-8`** nên MSVC đọc nhầm `L"..."` tiếng Việt trong `dictation.h` theo code page ANSI (Windows-1252) → chữ bị mojibake.
- Đã thêm `/utf-8` vào cả 2 lệnh `cl` trong `build.bat` (dòng `cl /c` cho ocr.cpp và dòng link main.cpp).

### Cải tiến đi kèm (dictation.h viết lại)
- Kiểm tra `waveInGetNumDevs()==0` → báo “Không tìm thấy micro”.
- Thử mở 16 kHz mono PCM trước; nếu lỗi → thử danh sách định dạng gốc (48k/44.1k/22.05k/11.025k/8k × stereo/mono) rồi **resample tuyến tính + downmix về 16 kHz mono**.
- Ghi lỗi `waveInOpen` qua `waveInGetErrorTextW` vào log.
- Ghi `dictation.log` cạnh exe (xoay vòng 1 file, ~16 KB): version, đường dẫn + kích thước model, số thiết bị mic, định dạng thu, bytes/frames/thời lượng, độ dài + mẫu chữ ASR.

## Thay đổi chính so với v12
- **Bỏ đọc chính tả Azure Speech** (không cần `speech.txt`, không cần key/region, không gọi mạng).
- Thay bằng **ASR OFFLINE local = `tinyasr`** (github.com/dkaraush/tinyasr, Apache-2.0) với model **tiếng Việt** (`vi.tzf`, Zipformer INT4, WER FLEURS 6.8 / CV17 6.2).
- Ctrl+Shift+F9 vẫn bật/tắt đọc chính tả, Esc hủy. Chữ ra chèn vào cửa sổ đang gõ (SendInput UNICODE) như hành vi cũ.
- Dịch sang tiếng Trung (Ctrl+Shift+F7/F8) vẫn dùng Azure/Google như cũ (không đổi).

## Cơ chế thu âm & nhúng
- Thu âm: `waveIn*` (WAVE_MAPPER) 16 kHz mono PCM 16-bit, buffer tối đa 60 giây (như v12, không cần WASAPI riêng).
- Sau khi thu: PCM int16 → float32 → nạp vào `tinyasr` theo **file API**:
  `tinyasr_load_file` (nạp model 1 lần, lazy) → `tinyasr_file_new("vi", beam=4)` →
  `tinyasr_file_push` (chunk 3200 mẫu) → `tinyasr_file_finish` → lặp `tinyasr_file_next`
  (trả JSON words `[{"text","start","end"}]`) → parse text → chèn.
- `dictation.h` được include trong `main.cpp` (header-only). Khai báo C API lấy từ `tinyasr.h` (vendor ở thư mục gốc).
- Model tải ở runtime từ `models/` cạnh exe. Thiếu model → báo lỗi MessageBox rõ, không crash.

## Model (đặt cạnh exe)
- `dist/models/vi.tzf` — recognizer tiếng Việt (đã giải nén từ `vi.tzf.gz`, 41.2 MB; tinyasr cần bản **uncompressed .tzf**).
- `dist/models/silero_vad.onnx` — VAD (bắt buộc).
- `dist/models/tinypar.tpar` — tách đoạn văn dài (tuỳ chọn, có thì tốt hơn).
- Nguồn: repo tinyasr thư mục `models/` (file `.gz`, tự gunzip). Model tiếng Trung `zh.tzf` (~49.8 MB uncompressed) có thể thêm vào `models/` nếu muốn đọc chính tả tiếng Trung — code hiện hardcode `"vi"`, cần sửa nhỏ nếu muốn zh.

## Toolchain build (GitHub Actions, windows-latest)
- Vẫn dùng **MSVC x64** (`ilammy/msvc-dev-cmd@v1`, arch x64) vì `ocr.cpp` dùng C++/WinRT.
- Thêm **Rust** (`dtolnay/rust-toolchain@stable`), build `tinyasr` c-api **staticlib** cho x86_64-pc-windows-msvc:
  - `git clone --filter=blob:none --no-checkout --depth 1` + sparse-checkout (`src`, `include`, `Cargo.toml`) → không tải ~1.8 GB thư mục models.
  - `cargo build --release --features c-api` → `target\release\tinyasr.lib`.
- `build.bat` link `tinyasr.lib` + các lib hệ thống Rust std cần thêm:
  `ws2_32.lib userenv.lib ntdll.lib synchronization.lib dbghelp.lib`.

## Lệnh build (build.bat, trong "x64 Native Tools Command Prompt for VS")
```
cl /nologo /c /O2 /EHsc /MT /utf-8 /std:c++17 /D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS ocr.cpp
cl /nologo /O2 /EHsc /MT /utf-8 /Iengine /Ivn main.cpp ocr.obj engine\vietkey.cpp engine\encode.cpp vn\convert.cpp vn\charset.cpp vn\data.cpp vn\error.cpp vn\pattern.cpp vn\byteio.cpp /Fe:UniKeyCN.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib advapi32.lib winhttp.lib windowsapp.lib crypt32.lib ole32.lib uuid.lib bcrypt.lib winmm.lib tinyasr.lib ws2_32.lib userenv.lib ntdll.lib synchronization.lib dbghelp.lib
```
(phải có `tinyasr.lib` cạnh build.bat trước khi chạy)

## Kết quả build v13
- Repo: `https://github.com/icencloud/unikeycn` (private), commit `dc0d5fc` (branch main).
- Run GH Actions: `52607517835` — success (1m36s).
- `UniKeyCN.exe` — **1.384.448 bytes** · `PE32+ executable (GUI) x86-64` · sha256 `8a1dd9651102579bbaf0921360ca367f210aa20d7025eb3ce6be19d8950a5cb1`.
- Exe tăng từ 342 KB (v12) lên ~1.38 MB do link tĩnh toàn bộ tinyasr (model nằm ngoài exe, load runtime).

## Kiểm chứng ASR (local, Linux)
- Build `libtinyasr.a` (Linux) + chương trình C nhỏ `asrtest.c`: nạp `vi.tzf` + `silero_vad.onnx`,
  `tinyasr_lang_count()=1`, `tinyasr_lang(0)="vi"` → xác nhận mã ngôn ngữ đúng.
- Tạo mẫu tiếng Việt bằng TTS LGTM (polyskill/LGTM, ONNX, local) rồi đưa vào:
  input "Xin chào các bạn, đây là bộ gõ tiếng Việt chạy hoàn toàn trên máy tính" →
  ASR trả đúng từng từ có dấu + chấm câu. Pipeline tinyasr + cách parse JSON words hoạt động.
- Lưu ý: espeak-ng (giọng robot) không nhận được; giọng TTS tự nhiên thì nhận chính xác.

## Test harness ASR (GitHub Actions, chạy tự động)
- `test/asr_harness.cpp` (console, link `tinyasr.lib`) chạy 2 phần:
  1. **Parse test** `AsrWordsToW`: 6 ca (no-space, with-space, escapes, join, vi, no-join-space) — bắt đúng 2 bug ở trên, chạy nhanh, không cần model.
  2. **Transcribe wav thật qua wrapper**: nạp `models/vi.tzf` + `silero_vad.onnx`, đọc `test/vi_sample.wav` (16 kHz mono), gọi `AsrTranscribe` (tinyasr file API) và kiểm tra kết quả chứa “chào” + “máy tính”.
- Workflow `build.yml` tự tải 2 file model từ repo tinyasr (sparse-checkout) + giải nén bằng Python, rồi build & chạy harness; fail là build đỏ.
- `test/vi_sample.wav` = mẫu TTS tiếng Việt 16 kHz, đã xác minh bằng libtinyasr Linux cho ra: **“Xin chào các bạn, đây là bộ gõ tiếng Việt chạy hoàn toàn trên máy tính.”**

## Chạy trên Windows 10/11 x64
1. Giải nén `dist/` (exe + macro.txt + english.txt + english_common.txt + models/) vào cùng 1 thư mục.
2. Chạy `UniKeyCN_v13.exe`.
3. Ctrl+Shift+F9 = đọc chính tả tiếng Việt **offline** (model nạp lần đầu ~ vài giây).
4. OCR chữ Hán cần Windows có gói ngôn ngữ "Chinese (Simplified, China)" (như cũ).

## Kết quả build v14 (đã sửa 2 bug)
- Repo `icencloud/unikeycn`, commit `3ebecd4` (main). Run GH Actions `52614094808` — **success** (~1m39s).
- `UniKeyCN.exe` — **1.437.696 bytes** · `PE32+ executable (GUI) x86-64`.
- Test harness trên Windows chạy đạt:
  ```
  [PASS] no-space  [PASS] with-space  [PASS] escapes
  [PASS] join      [PASS] vi         [PASS] no-join-space
  == parser tests done (fail=0) ==
  model loaded, version=10 langs=1
  audio: 63652 samples (3.98s)
  TRANSCRIBE=[Xin chào các bạn, đây là bộ gõ tiếng Việt chạy hoàn toàn trên máy tính.]
  [PASS] transcription contains expected Vietnamese text
  ```
- Kiểm chuỗi tiếng Việt trong exe (UTF-16LE, không mojibake): `Không tìm thấy micro`, `Đang nghe (VN, offline)`, `Không nhận được chữ`, `tiếng Việt` → đều FOUND đúng dấu.

## Gửi Zalo
- Zip gồm `UniKeyCN_v13_build.zip` (exe + data + model ~44 MB). Nếu bridge giới hạn dung lượng, tách riêng `UniKeyCN_v13_models.zip` (models/) và `UniKeyCN_v13_app.zip` (exe + data).
