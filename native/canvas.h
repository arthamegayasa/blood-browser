#pragma once
#include "browser.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cmath>
#include <map>

namespace blood {
using Microsoft::WRL::ComPtr;
using Color = unsigned;
struct Canvas {
  ComPtr<ID2D1Factory> factory;
  ComPtr<IDWriteFactory> writing;
  ComPtr<ID2D1DCRenderTarget> target;
  ComPtr<ID2D1BitmapBrush> wallpaper;
  int wallpaperKey = -1;
  void Waves(int x, int y, int w, int h, bool dark);
  void Hills(int x, int y, int w, int h, bool dark, int accent);
  void Mark(float x, float y, float size);
  void Site(const Link& site, int cx, int cy, bool dark, bool inTab = false);
  ComPtr<ID2D1SolidColorBrush> ink;
  std::map<int, ComPtr<IDWriteTextFormat>> styles;
  D2D1_RECT_F damage{};
  HWND hwnd;
  explicit Canvas(HWND window) : hwnd(window) {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf());
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                        reinterpret_cast<IUnknown**>(writing.GetAddressOf()));
  }
  bool Begin(int dpi, HDC dc, const RECT& rc) {
    if (!factory || !writing || IsRectEmpty(&rc)) return false;
    if (!target) {
      // Keep native UI setup independent of Chromium GPU initialization.
      auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE);
      props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
      if (FAILED(factory->CreateDCRenderTarget(&props, &target))) return false;
      target->SetDpi(float(dpi), float(dpi));
      target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
      if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0), &ink))) {
        target.Reset();
        return false;
      }
    }
    if (FAILED(target->BindDC(dc, &rc))) return false;
    target->BeginDraw();
    const float scale = 96.f / dpi;
    damage = {rc.left * scale, rc.top * scale, rc.right * scale, rc.bottom * scale};
    target->SetTransform(D2D1::Matrix3x2F::Translation(-damage.left, -damage.top));
    return true;
  }
  bool Damaged(int x, int y, int width, int height) const {
    return x < damage.right && x + width > damage.left && y < damage.bottom && y + height > damage.top;
  }
  ID2D1Brush* Brush(Color c, float alpha = 1) {
    ink->SetColor(D2D1::ColorF(c, alpha));
    return ink.Get();
  }
  void Box(float x, float y, float w, float h, float r, Color color, float opacity = 1) {
    if (w <= 0 || h <= 0) return;
    target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), r, r),
                                 Brush(color, opacity));
  }
  void Border(float x, float y, float w, float h, float r, Color color, float line = 1, float opacity = 1) {
    target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), r, r),
                                 Brush(color, opacity), line);
  }
  void Line(float x, float y, float x2, float y2, Color c, float width = 1, float a = 1) {
    target->DrawLine({x, y}, {x2, y2}, Brush(c, a), width);
  }
  void TextAt(const Text& value, float x, float y, float w, float h, int size, Color c, int weight = 400,
              int align = 0, bool icon = false, bool wrap = false) {
    if (value.empty() || w <= 0) return;
    int key = size * 100000 + weight * 10 + align + (icon ? 4 : 0) + (wrap ? 10000 : 0);
    auto& format = styles[key];
    if (!format) {
      if (FAILED(writing->CreateTextFormat(icon ? L"Segoe Fluent Icons" : L"Segoe UI", nullptr,
                                           static_cast<DWRITE_FONT_WEIGHT>(weight), DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, float(size), L"en-us", &format)))
        return;
      format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
      format->SetTextAlignment(align == 1   ? DWRITE_TEXT_ALIGNMENT_CENTER
                               : align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                            : DWRITE_TEXT_ALIGNMENT_LEADING);
      format->SetParagraphAlignment(wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR
                                         : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
      ComPtr<IDWriteInlineObject> ellipsis;
      writing->CreateEllipsisTrimmingSign(format.Get(), &ellipsis);
      format->SetTrimming(&trim, ellipsis.Get());
    }
    target->DrawTextW(value.data(), static_cast<UINT32>(value.size()), format.Get(),
                      D2D1::RectF(x, y, x + w, y + h), Brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
  }
  void Icon(wchar_t glyph, int x, int y, int w, int h, int size, Color color) {
    TextAt(Text(1, glyph), float(x), float(y), float(w), float(h), size, color, 400, 1, true);
  }
};
}  // namespace blood
