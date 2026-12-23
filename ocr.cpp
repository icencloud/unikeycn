// OCR chữ Trung bằng Windows.Media.Ocr (có sẵn trong Windows 10/11, chạy offline)
#include <windows.h>
#include <string>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

using namespace winrt;
using namespace Windows::Graphics::Imaging;
using namespace Windows::Media::Ocr;

// pixel: BGRA, từ trên xuống. Gọi trên luồng phụ.
bool OcrChinese(const unsigned char *pixel, int w, int h, std::wstring &out) {
    try {
        init_apartment();
        OcrEngine ocr = OcrEngine::TryCreateFromLanguage(Windows::Globalization::Language(L"zh-Hans"));
        if (!ocr) { out = L"Máy chưa có OCR tiếng Trung. Vào Settings > Language, thêm Chinese (Simplified, China)."; return false; }
        Windows::Storage::Streams::DataWriter writer;
        writer.WriteBytes(array_view<const uint8_t>(pixel, pixel + (size_t)w * h * 4));
        SoftwareBitmap bmp = SoftwareBitmap::CreateCopyFromBuffer(writer.DetachBuffer(), BitmapPixelFormat::Bgra8, w, h);
        for (auto const &line : ocr.RecognizeAsync(bmp).get().Lines()) {
            std::wstring t(line.Text().c_str());
            // bỏ dấu cách OCR chèn giữa các chữ Hán
            for (size_t i = 0; i < t.size(); i++)
                if (!(t[i] == L' ' && i && i + 1 < t.size() && t[i - 1] > 0x2E7F && t[i + 1] > 0x2E7F)) out += t[i];
            out += L'\n';
        }
        if (out.empty()) { out = L"Không đọc được chữ nào. Hãy khoanh rộng hơn hoặc phóng to ảnh."; return false; }
        return true;
    } catch (hresult_error const &e) {
        out = e.message().c_str();
        return false;
    }
}
