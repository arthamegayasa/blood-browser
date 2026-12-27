#include "canvas.h"

namespace blood {
namespace {
bool CreateBuffer(int width, int height, const D2D1_RENDER_TARGET_PROPERTIES& props, Canvas& canvas) {
  ComPtr<IWICImagingFactory> imaging;
  ComPtr<IWICBitmap> bitmap;
  if (FAILED(
          CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging))) ||
      FAILED(
          imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppBGR, WICBitmapCacheOnLoad, &bitmap)) ||
      FAILED(canvas.factory->CreateWicBitmapRenderTarget(bitmap.Get(), props, &canvas.target)))
    return false;
  canvas.buffer = bitmap;
  return true;
}
}  // namespace

bool Canvas::Begin(int dpi, HDC dc, const RECT& rc) {
  if (!factory || !writing || !dc || IsRectEmpty(&rc)) return false;
  RECT area{};
  if (!GetClientRect(hwnd, &area)) return false;
  if (buffer) {
    const auto size = target->GetPixelSize();
    if (size.width != static_cast<UINT>(area.right) || size.height != static_cast<UINT>(area.bottom)) {
      wallpaper.Reset();
      wallpaperKey = -1;
      ink.Reset();
      target.Reset();
      buffer.Reset();
    }
  }
  if (!target) {
    // A persistent software bitmap avoids reading the window DC back into
    // Direct2D for each hover, keystroke or tab change. Keep the old DC path
    // available if Windows Imaging Component cannot create the surface.
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE);
    props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
    if (!CreateBuffer(area.right, area.bottom, props, *this)) {
      if (FAILED(factory->CreateDCRenderTarget(&props, &direct))) return false;
      target = direct;
    }
    target->SetDpi(float(dpi), float(dpi));
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0), &ink))) {
      buffer.Reset();
      direct.Reset();
      target.Reset();
      return false;
    }
  }
  if (direct && FAILED(direct->BindDC(dc, &rc))) return false;
  target->BeginDraw();
  const float scale = 96.f / dpi;
  damage = {rc.left * scale, rc.top * scale, rc.right * scale, rc.bottom * scale};
  if (buffer)
    target->PushAxisAlignedClip(damage, D2D1_ANTIALIAS_MODE_ALIASED);
  else
    target->SetTransform(D2D1::Matrix3x2F::Translation(-damage.left, -damage.top));
  return true;
}

bool Canvas::End(HDC dc, const RECT& rc) {
  if (buffer) target->PopAxisAlignedClip();
  if (FAILED(target->EndDraw())) return false;
  if (!buffer) return true;
  const auto size = target->GetPixelSize();
  ComPtr<IWICBitmapLock> lock;
  UINT stride, bytes;
  BYTE* bits = nullptr;
  if (FAILED(buffer->Lock(nullptr, WICBitmapLockRead, &lock)) || FAILED(lock->GetStride(&stride)) ||
      FAILED(lock->GetDataPointer(&bytes, &bits)) || stride != size.width * 4 ||
      bytes < static_cast<size_t>(stride) * size.height)
    return false;
  if (rc.top < 0 || rc.left < 0 || rc.bottom > static_cast<LONG>(size.height) ||
      rc.right > static_cast<LONG>(size.width))
    return false;
  // Present just the damaged scan lines as a top-down DIB. Keeping the
  // source y at zero avoids GDI's bottom-origin offset on partial blits.
  const int w = rc.right - rc.left, h = rc.bottom - rc.top;
  BITMAPINFO info{};
  info.bmiHeader = {sizeof(BITMAPINFOHEADER), static_cast<LONG>(size.width), -h, 1, 32, BI_RGB};
  const auto* start = bits + static_cast<size_t>(stride) * rc.top;
  return StretchDIBits(dc, rc.left, rc.top, w, h, rc.left, 0, w, h, start, &info, DIB_RGB_COLORS, SRCCOPY) !=
         static_cast<int>(GDI_ERROR);
}
}  // namespace blood
