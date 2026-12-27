#include "ui.h"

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

// A single fixed-size texture bounds the allocation even on high-DPI monitors.
// Hover, caret, tab and resize paints only reposition the cached brush.
template <typename Draw>
void Backdrop(Canvas& canvas, int x, int y, int width, int height, int key, Draw draw) {
  if (width <= 0 || height <= 0) return;
  constexpr D2D1_SIZE_F size{1280, 900};
  constexpr D2D1_SIZE_U pixels{1280, 900};
  if (!canvas.wallpaper || canvas.wallpaperKey != key) {
    canvas.wallpaper.Reset();
    ComPtr<ID2D1BitmapRenderTarget> surface;
    if (FAILED(canvas.target->CreateCompatibleRenderTarget(
            &size, &pixels, nullptr, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &surface)))
      return;
    surface->BeginDraw();
    draw(surface.Get());
    ComPtr<ID2D1Bitmap> image;
    if (FAILED(surface->EndDraw()) || FAILED(surface->GetBitmap(&image)) ||
        FAILED(canvas.target->CreateBitmapBrush(image.Get(), &canvas.wallpaper)))
      return;
    canvas.wallpaperKey = key;
  }
  canvas.wallpaper->SetTransform(D2D1::Matrix3x2F::Scale(width / size.width, height / size.height) *
                                 D2D1::Matrix3x2F::Translation(float(x), float(y)));
  canvas.target->FillRoundedRectangle(
      D2D1::RoundedRect(D2D1::RectF(float(x), float(y), float(x + width), float(y + height)), 12.f, 12.f),
      canvas.wallpaper.Get());
}

struct Landscape {
  Color sky, horizon, distant, ridge, valley, slope, foothill, foreground;
};

// Rose, amber, jade, ocean, iris and slate in the same order as Appearance.
constexpr Landscape kDayHills[] = {
    {0xF7F5F2, 0xF8EAE0, 0xE6A49D, 0xCD8C8C, 0xB7757D, 0x9E556B, 0x70384E, 0x4D3042},
    {0xFCF8F0, 0xFAEAD0, 0xF1C792, 0xE1A16B, 0xC67E54, 0xAD5635, 0x803F30, 0x522E2C},
    {0xEFF6F2, 0xE2F1DD, 0xADD1B4, 0x87B6A2, 0x63A18E, 0x428076, 0x265A58, 0x173E46},
    {0xF0F6FD, 0xE6EDF4, 0xADC8E1, 0x8BACCF, 0x6695C0, 0x4871A6, 0x35517B, 0x23354F},
    {0xF7F5FA, 0xF0E8F9, 0xCEB6E9, 0xB29AD4, 0x9A80C1, 0x765AA6, 0x553E80, 0x3C325E},
    {0xF4F6F8, 0xE8EDF0, 0xBECAD1, 0x97AAB8, 0x758B9E, 0x546B84, 0x3C4D60, 0x243545},
};
constexpr Landscape kNightHills[] = {
    {0x19161F, 0x432937, 0x8F4657, 0x733B50, 0x5E314A, 0x46253D, 0x291D31, 0x171626},
    {0x1F1A20, 0x4A302D, 0x93553D, 0x744230, 0x5B3733, 0x472A2D, 0x331F27, 0x1D1721},
    {0x101C25, 0x1E3D3D, 0x3C756B, 0x355F59, 0x2C504F, 0x214347, 0x19313B, 0x13222F},
    {0x101A2B, 0x233953, 0x416D91, 0x32597C, 0x2B4B6C, 0x1E3858, 0x172945, 0x0F1A2E},
    {0x1B1928, 0x393155, 0x6B579B, 0x53457B, 0x463464, 0x382856, 0x281F42, 0x191731},
    {0x171B21, 0x313D50, 0x536D88, 0x495E74, 0x38485B, 0x263B52, 0x1F2D3B, 0x111B29},
};

ComPtr<ID2D1LinearGradientBrush> Gradient(ID2D1RenderTarget* dst, Color a, Color b, Point from, Point to) {
  D2D1_GRADIENT_STOP stops[] = {{0, D2D1::ColorF(a)}, {1, D2D1::ColorF(b)}};
  ComPtr<ID2D1GradientStopCollection> colors;
  ComPtr<ID2D1LinearGradientBrush> brush;
  if (SUCCEEDED(dst->CreateGradientStopCollection(stops, 2, &colors)))
    dst->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), colors.Get(), &brush);
  return brush;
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

void Canvas::Hills(int x, int y, int width, int height, bool dark, int accent) {
  static_assert(std::size(kDayHills) == std::size(kNightHills));
  accent = std::clamp(accent, 0, int(std::size(kDayHills)) - 1);
  const auto& palette = dark ? kNightHills[accent] : kDayHills[accent];
  Backdrop(*this, x, y, width, height, 2 + 2 * accent + dark, [&](ID2D1RenderTarget* dst) {
    dst->Clear(D2D1::ColorF(palette.sky));
    // Keep sky, horizon and rolling layers proportional when the sidebar resizes.
    const auto scale = D2D1::Matrix3x2F::Scale(1280.f / 520, 900.f / 345);
    dst->SetTransform(scale);
    auto sky = Gradient(dst, palette.sky, palette.horizon, {240, 0}, {258, 210});
    if (sky) dst->FillRectangle(D2D1::RectF(0, 0, 520, 345), sky.Get());
    dst->SetTransform(D2D1::Matrix3x2F::Translation(0, 152) * scale);
    auto layer = [&](float start, Color a, Color b, auto ridge) {
      auto shape = Path(
          factory.Get(), {0, start},
          [&](auto sink) {
            ridge(sink);
            sink->AddLine({520, 193});
            sink->AddLine({0, 193});
          },
          true);
      auto brush = Gradient(dst, a, b, {240, start - 20}, {300, start + 145});
      if (shape && brush) dst->FillGeometry(shape.Get(), brush.Get());
    };
    layer(20, palette.distant, palette.horizon, [](auto s) {
      s->AddQuadraticBezier({{40, 49}, {83, 61}});
      s->AddQuadraticBezier({{126, 73}, {150, 89}});
      s->AddQuadraticBezier({{221, 129}, {286, 88}});
      s->AddQuadraticBezier({{316, 69}, {349, 60}});
      s->AddQuadraticBezier({{388, 49}, {406, 41}});
      s->AddQuadraticBezier({{424, 34}, {468, 26}});
      s->AddQuadraticBezier({{497, 20}, {520, 4}});
    });
    layer(59, palette.ridge, palette.distant, [](auto s) {
      s->AddBezier({{79, 69}, {116, 119}, {194, 110}});
      s->AddBezier({{272, 101}, {286, 77}, {370, 83}});
      s->AddBezier({{454, 89}, {446, 37}, {520, 35}});
    });
    layer(81, palette.valley, palette.ridge, [](auto s) {
      s->AddBezier({{68, 108}, {92, 89}, {165, 122}});
      s->AddBezier({{238, 155}, {280, 120}, {332, 105}});
      s->AddBezier({{384, 90}, {406, 122}, {520, 56}});
    });
    layer(127, palette.slope, palette.foothill, [](auto s) {
      s->AddBezier({{67, 72}, {182, 126}, {230, 145}});
      s->AddBezier({{278, 164}, {338, 140}, {373, 120}});
      s->AddBezier({{408, 100}, {446, 105}, {520, 75}});
    });
    layer(124, palette.foothill, palette.slope, [](auto s) {
      s->AddQuadraticBezier({{80, 110}, {128, 148}});
      s->AddQuadraticBezier({{176, 186}, {293, 162}});
      s->AddQuadraticBezier({{346, 162}, {383, 149}});
      s->AddQuadraticBezier({{420, 136}, {476, 115}});
      s->AddLine({520, 106});
    });
    layer(185, palette.foreground, palette.foreground, [](auto s) {
      s->AddBezier({{100, 136}, {246, 202}, {320, 180}});
      s->AddBezier({{394, 158}, {410, 147}, {455, 151}});
      s->AddQuadraticBezier({{494, 148}, {520, 124}});
    });
  });
}

void Canvas::Waves(int x, int y, int width, int height, bool dark) {
  Backdrop(*this, x, y, width, height, int(dark), [&](ID2D1RenderTarget* dst) {
    dst->Clear(D2D1::ColorF(dark ? 0x101015 : 0xF8F6F6));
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
  });
}

void Canvas::Site(const Link& site, int cx, int cy, bool dark, bool inTab) {
  auto host = Host(site.url);
  D2D1::Matrix3x2F previous;
  if (inTab) {
    target->GetTransform(&previous);
    target->SetTransform(D2D1::Matrix3x2F::Scale(.62f, .62f, {float(cx), float(cy)}) * previous);
  }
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
    Icon(0xE7BE, cx - 18, cy - 18, 36, 36, 26, dark ? 0x88C2FF : 0x366AB8);
  } else if (host == L"pubmed.ncbi.nlm.nih.gov") {
    Icon(0xE82D, cx - 18, cy - 18, 36, 36, 23, dark ? 0x69D9DD : 0x03777C);
  } else if (host == L"calendar.google.com") {
    Icon(0xE787, cx - 18, cy - 18, 36, 36, 24, dark ? 0xFF9C9F : 0xC83C47);
  } else if (inTab) {
    auto initial = host.ends_with(L".wikipedia.org") ? Text(L"W") : host.substr(0, 1);
    if (!initial.empty()) CharUpperBuffW(initial.data(), 1);
    const auto& palette = dark ? kDarkAccents : kLightAccents;
    auto color = palette[std::hash<Text>{}(host) % palette.size()];
    Box(x - 14, y - 14, 28, 28, 7, color, .13f);
    TextAt(initial, x - 14, y - 15, 28, 29, 19, color, 600, 1);
  } else {
    auto initial = site.title.substr(0, 1);
    if (!initial.empty()) CharUpperBuffW(initial.data(), 1);
    TextAt(initial, x - 17, y - 18, 34, 36, 24, dark ? 0xE3E5ED : 0x34343A, 600, 1);
  }
  if (inTab) target->SetTransform(previous);
}
}  // namespace blood
