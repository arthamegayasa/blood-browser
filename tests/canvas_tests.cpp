// Draw into a private bitmap. No window is shown and no desktop pixels are read.
#include "../native/canvas.h"

#include <cstdio>
#include <cstdlib>

#define VERIFY_CANVAS(condition)                                          \
  do {                                                                    \
    if (!(condition)) {                                                   \
      std::fprintf(stderr, "Canvas check failed at line %d\n", __LINE__); \
      std::exit(1);                                                       \
    }                                                                     \
  } while (false)

namespace {
void CheckDamage(HWND window, HDC dc, int dpi, bool buffered) {
  blood::Canvas canvas(window);
  const auto px = [=](int dip) { return MulDiv(dip, dpi, 96); };
  for (const int width : {210, 248, 208}) {
    VERIFY_CANVAS(SetWindowPos(window, nullptr, 0, 0, width, 162, SWP_NOACTIVATE | SWP_NOZORDER));
    RECT full{};
    VERIFY_CANVAS(GetClientRect(window, &full));
    VERIFY_CANVAS(canvas.Begin(dpi, dc, full));
    VERIFY_CANVAS((canvas.buffer.Get() != nullptr) == buffered);
    canvas.target->Clear(D2D1::ColorF(0x123456));
    VERIFY_CANVAS(canvas.End(dc, full));
    VERIFY_CANVAS(GetPixel(dc, width - 1, 142) == RGB(0x12, 0x34, 0x56));

    // A displaced, asymmetric patch catches vertical flips, full-window
    // copies, and accidental application of DPI or translation twice.
    RECT patch{px(10), px(12), px(71), px(42)};
    VERIFY_CANVAS(SetPixelV(dc, 3, 5, RGB(1, 2, 3)));
    VERIFY_CANVAS(canvas.Begin(dpi, dc, patch));
    canvas.target->Clear(D2D1::ColorF(0x304050));
    canvas.Box(17, 18, 15, 9, 0, 0x9b3177);
    VERIFY_CANVAS(canvas.End(dc, patch));
    VERIFY_CANVAS(GetPixel(dc, 3, 5) == RGB(1, 2, 3));
    VERIFY_CANVAS(GetPixel(dc, px(20), px(22)) == RGB(0x9b, 0x31, 0x77));
    VERIFY_CANVAS(GetPixel(dc, px(50), px(32)) == RGB(0x30, 0x40, 0x50));
    VERIFY_CANVAS(GetPixel(dc, patch.right, px(32)) == RGB(0x12, 0x34, 0x56));
    VERIFY_CANVAS(GetPixel(dc, px(20), patch.bottom) == RGB(0x12, 0x34, 0x56));
  }
}
}  // namespace

int main() {
  auto window = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 248, 162, nullptr, nullptr, nullptr, nullptr);
  HDC dc = CreateCompatibleDC(nullptr);
  BITMAPINFO info{};
  info.bmiHeader = {sizeof(BITMAPINFOHEADER), 256, -192, 1, 32, BI_RGB};
  void* pixels = nullptr;
  auto image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
  VERIFY_CANVAS(window && dc && image && pixels);
  auto old = SelectObject(dc, image);
  VERIFY_CANVAS(old);
  CheckDamage(window, dc, 132, false);  // Direct DC fallback without COM.
  VERIFY_CANVAS(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  for (int dpi : {96, 132, 192}) CheckDamage(window, dc, dpi, true);
  CoUninitialize();
  SelectObject(dc, old);
  DeleteObject(image);
  DeleteDC(dc);
  DestroyWindow(window);
  std::puts("Canvas tests passed");
}
