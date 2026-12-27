#pragma once
#include "canvas.h"

namespace blood {

struct Theme {
  Color bg, bar, rail, edit, field, selected, hover, rule, text, sub, muted, accent, button;
};

constexpr std::array<Color, 6> kLightAccents{0xAD2543, 0x92420E, 0x15654E, 0x1D5D9F, 0x6544A2, 0x435368};
constexpr std::array<Color, 6> kDarkAccents{0xFF879C, 0xFFB878, 0x72D9B4, 0x88C2FF, 0xBFACFF, 0xB2C6DE};

Color Blend(Color a, Color b, int percent);
Theme MakeTheme(bool dark, int accent);

struct Controls {
  Canvas& c;
  const Theme& t;
  std::vector<Hit>& hits;
  POINT pointer;
  bool Hot(int x, int y, int w, int h) const {
    return pointer.x >= x && pointer.x < x + w && pointer.y >= y && pointer.y < y + h;
  }
  bool HitArea(int x, int y, int w, int h, Action action, int param = 0, Text tip = {}) {
    hits.push_back({{x, y, x + w, y + h}, action, param, std::move(tip)});
    return Hot(x, y, w, h);
  }
  void Tool(int x, int y, wchar_t glyph, Action action, Text tip, int param = 0, bool on = false,
            int size = 16, int w = 32, int h = 32) {
    bool hot = HitArea(x, y, w, h, action, param, std::move(tip));
    if (hot) c.Box(x, y, w, h, 7, action == Action::Exit ? 0xC52742 : t.hover);
    c.Icon(glyph, x, y, w, h, size, on ? t.accent : (hot ? t.text : t.sub));
  }
};
}  // namespace blood
