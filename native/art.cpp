#include "canvas.h"

namespace blood {
namespace {
using Point = D2D1_POINT_2F;
template <typename F>
ComPtr<ID2D1PathGeometry> Path(ID2D1Factory* factory, Point start, F draw, bool closed = false) {
  ComPtr<ID2D1PathGeometry> path;
  ComPtr<ID2D1GeometrySink> sink;
  if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return {};
  sink->BeginFigure(start, closed ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
  draw(sink.Get());
  sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
  if (FAILED(sink->Close())) return {};
  return path;
}

void Glow(ID2D1RenderTarget* dst, Point center, float rx, float ry, Color color, float alpha) {
  D2D1_GRADIENT_STOP stops[] = {{0, D2D1::ColorF(color, alpha)},
                                {.52f, D2D1::ColorF(color, alpha * .35f)},
                                {1, D2D1::ColorF(color, 0.f)}};
  ComPtr<ID2D1GradientStopCollection> colors;
  ComPtr<ID2D1RadialGradientBrush> brush;
  if (SUCCEEDED(dst->CreateGradientStopCollection(stops, 3, &colors)) &&
      SUCCEEDED(dst->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(center, {0, 0}, rx, ry),
                                               colors.Get(), &brush)))
    dst->FillEllipse(D2D1::Ellipse(center, rx, ry), brush.Get());
}
}  // namespace

void Canvas::Mark(float x, float y, float size) {
  auto p = [=](float u, float v) { return Point{x + u * size, y + v * size}; };
  auto drop = Path(
      factory.Get(), p(.54f, 0),
      [&](auto sink) {
        sink->AddBezier({p(.49f, .18f), p(.95f, .39f), p(.92f, .64f)});
        sink->AddBezier({p(.89f, 1.08f), p(.24f, 1.13f), p(.1f, .78f)});
        sink->AddBezier({p(-.04f, .44f), p(.36f, .22f), p(.54f, 0)});
      },
      true);
  if (drop) target->FillGeometry(drop.Get(), Brush(0xFA3E57));
  auto curve = Path(
      factory.Get(), p(.17f, .75f),
      [&](auto sink) {
        sink->AddBezier({p(.36f, .76f), p(.51f, .55f), p(.57f, .34f)});
        sink->AddBezier({p(.75f, .68f), p(.51f, .96f), p(.17f, .75f)});
      },
      true);
  if (curve) target->FillGeometry(curve.Get(), Brush(0x8C102F));
}

// The wallpaper is a static field of cubic curves. Cache the raster so hover,
// caret and tab changes never regenerate the geometry.
void Canvas::Waves(int x, int y, int width, int height, bool dark) {
  const float w = float(width), h = float(height);
  if (w <= 0 || h <= 0) return;
  if (!wallpaper) {
    ComPtr<ID2D1BitmapRenderTarget> surface;
    if (FAILED(target->CreateCompatibleRenderTarget(D2D1::SizeF(1280, 900), &surface))) return;
    surface->BeginDraw();
    surface->Clear(D2D1::ColorF(dark ? 0x101015 : 0xF8F6F6));
    auto dst = surface.Get();
    Glow(dst, {1250, 780}, 990, 760, dark ? 0xA51133 : 0xFF938B, .48f);
    Glow(dst, {25, 740}, 800, 480, dark ? 0x850927 : 0xFFB3A9, .43f);
    Glow(dst, {840, 1020}, 800, 470, dark ? 0xDD1738 : 0xFC7C79, .5f);
    Glow(dst, {40, 80}, 740, 460, dark ? 0x401B3C : 0xE9D5F0, .23f);
    ComPtr<ID2D1SolidColorBrush> line;
    dst->CreateSolidColorBrush(D2D1::ColorF(0xffffff), &line);
    if (line) {
      for (int k = 0; k < 3; ++k) {
        for (int i = 0; i <= 96; ++i) {
          float s = i / 96.f;
          const auto path =
              Path(factory.Get(),
                   {-10, k == 0   ? 640 + s * 240
                         : k == 1 ? 830 + s * 110
                                  : 540 + s * 340},
                   [=](auto sink) {
                     if (k == 0) {
                       sink->AddBezier({{320, 400 + s * 490}, {600, 1150 - s * 320}, {950, 720 + s * 40}});
                       sink->AddBezier({{1110, 530 + s * 100}, {1200, 515 + s * 295}, {1300, 365 + s * 575}});
                     } else if (k == 1) {
                       sink->AddBezier({{285, 930 - s * 270}, {590, 630 + s * 400}, {850, 770 + s * 140}});
                       sink->AddBezier({{1070, 880 - s * 210}, {1150, 430 + s * 50}, {1300, 470 + s * 330}});
                     } else {
                       sink->AddBezier({{190, 460 + s * 80}, {385, 850 + s * 105}, {680, 850 - s * 60}});
                       sink->AddBezier({{910, 850 - s * 80}, {1110, 590 + s * 550}, {1290, 725 + s * 285}});
                     }
                   });
          if (!path) continue;
          float shine = .065f + .41f * std::pow(std::abs(std::cos(3.14159f * (s + .1f))), 8.f);
          line->SetColor(D2D1::ColorF(dark ? (k == 0   ? 0xF32849
                                              : k == 1 ? 0xFF6577
                                                       : 0xF84B46)
                                           : (k == 0   ? 0xC62643
                                              : k == 1 ? 0xED5361
                                                       : 0xDD5B45),
                                      shine * (dark ? .83f : .58f)));
          dst->DrawGeometry(path.Get(), line.Get(), 1.05f);
        }
      }
    }
    if (FAILED(surface->EndDraw()) || FAILED(surface->GetBitmap(&wallpaper))) return;
  }
  target->DrawBitmap(wallpaper.Get(), D2D1::RectF(float(x), float(y), x + w, y + h));
}

void Canvas::Site(const Link& site, int cx, int cy, bool dark) {
  auto host = Host(site.url);
  const float x = float(cx), y = float(cy);
  if (host == L"youtube.com") {
    Box(x - 15, y - 10, 30, 20, 6, 0xFF253D);
    auto p = Path(
        factory.Get(), {x - 3, y - 5},
        [=](auto s) {
          s->AddLine({x + 5, y});
          s->AddLine({x - 3, y + 5});
        },
        true);
    if (p) target->FillGeometry(p.Get(), Brush(0xFFFFFF));
  } else if (host == L"google.com") {
    for (int i = 0; i < 60; ++i) {
      const float a = (i + 1.f) * .09f;
      const Color color = i < 9 ? 0x4285F4 : i < 28 ? 0x34A853 : i < 41 ? 0xFBBC05 : 0xEA4335;
      Line(x + 10 * std::cos(a), y + 10 * std::sin(a), x + 10 * std::cos(a + .115f),
           y + 10 * std::sin(a + .115f), color, 4.9f);
    }
    Line(x, y, x + 12, y, 0x4285F4, 4.7f);
  } else if (host == L"github.com") {
    Icon(0xE943, cx - 18, cy - 18, 36, 36, 24, dark ? 0xF8F8FF : 0x232536);
  } else if (host == L"scholar.google.com") {
    Icon(0xE7BE, cx - 18, cy - 18, 36, 36, 26, 0x6FA6FF);
  } else if (host == L"pubmed.ncbi.nlm.nih.gov") {
    Icon(0xE82D, cx - 18, cy - 18, 36, 36, 23, dark ? 0x69D9DD : 0x03777C);
  } else {
    TextAt(site.title.substr(0, 1), x - 17, y - 18, 34, 36, 24, dark ? 0xE3E5ED : 0x34343A, 600, 1);
  }
}
}  // namespace blood
