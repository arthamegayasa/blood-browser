#include "ui.h"

namespace blood {
namespace {
using A = Action;
constexpr wchar_t icons[]{0xE790, 0xE8FD, 0xE80F, 0xE721, 0xEA18, 0xEC49, 0xE896, 0xE776, 0xE765, 0xE777};
static_assert(std::size(icons) == static_cast<size_t>(Group::Count));

void DrawLooks(Controls& u, int x, int y, int width, int height, int active) {
  auto& c = u.c;
  const auto& t = u.t;
  const int card = std::min(154, (width - 48) / 3);
  const int h = height - 44;
  for (int i = 0; i < 3; ++i) {
    const int value = std::array<int, 3>{0, 2, 1}[i];
    Text label = Describe(Pref::Theme).choices[value].label;
    int at = x + 12 + (card + 12) * i;
    bool hot = u.HitArea(at - 4, y, card + 8, height, A::SelectTheme, value, label);
    int top = y + 10;
    c.Box(at, top, card, h, 9, 0xECE9F0);
    c.Box(at + 7, top + 6, card * .24f, h - 12, 4, 0xFAF8FC);
    c.Box(at + card * .24f + 12, top + 6, card * .76f - 18, h - 12, 4, 0xFFFFFF);
    if (value != 0) {
      if (value == 2)
        c.target->PushAxisAlignedClip(D2D1::RectF(at + card * .5f, top, at + card + 1.f, top + h + 1.f),
                                      D2D1_ANTIALIAS_MODE_ALIASED);
      c.Box(at, top, card, h, 9, 0x272733);
      c.Box(at + 7, top + 6, card * .24f, h - 12, 4, 0x484854);
      c.Box(at + card * .24f + 12, top + 6, card * .76f - 18, h - 12, 4, 0x383845);
      if (value == 2) c.target->PopAxisAlignedClip();
    }
    c.Box(at + 10, top + 10, card * .24f - 6, 5, 2, t.accent, .88f);
    c.Box(at + 10, top + 20, card * .24f - 6, 4, 2, 0x888692, .34f);
    if (value == active || hot)
      c.Border(at - 2, top - 2, card + 4, h + 4, 10, value == active ? t.accent : t.muted, 1.6f);
    c.TextAt(label, at, top + h + 4, card, 25, 13, value == active ? t.accent : t.sub,
             value == active ? 600 : 400, 1);
  }
}

void DrawColor(Controls& u, int x, int y, int width, int height, int active, bool dark) {
  auto& c = u.c;
  const auto& t = u.t;
  c.TextAt(L"Accent color", x + 12, y + (width < 500 ? 2 : 0), width - 24, width < 500 ? 33 : height, 14,
           t.text, 600);
  int center = y + height / 2 + (width < 500 ? 13 : 0);
  for (int i = 0; i < 6; ++i) {
    auto col = (dark ? kDarkAccents : kLightAccents)[i];
    const int at = (width < 500 ? x + 29 : x + width - 219) + 38 * i;
    bool hot =
        u.HitArea(at - 18, center - 18, 36, 36, A::SelectAccent, i, Describe(Pref::Accent).choices[i].label);
    if (active == i || hot) c.Border(at - 15, center - 15, 30, 30, 15, active == i ? col : t.muted, 1.5f);
    c.Box(at - 12, center - 12, 24, 24, 12, col);
    if (active == i) c.Icon(0xE73E, at - 10, center - 10, 20, 20, 12, dark ? 0x18191F : 0xFFFFFF);
  }
}

void DrawSwitch(Controls& u, int x, int y, bool checked) {
  const auto& t = u.t;
  const int left = x - 42;
  u.c.Box(left, y - 11, 42, 22, 11, checked ? t.button : t.muted);
  u.c.Box(left + (checked ? 23 : 3), y - 8, 16, 16, 8, 0xFFFFFF);
}

void DrawSetting(Controls& u, const Setting& entry, int x, int y, int width, int height, const Text& value,
                 bool on, bool hot) {
  const auto& t = u.t;
  auto& c = u.c;
  const bool toggle = entry.type == Control::Toggle;
  const bool stacked = width < 455 && !toggle;
  const int button = toggle ? 44 : stacked ? width - 24 : std::clamp(width / 3, 134, 212);
  const int label = width - 24 - (stacked ? 0 : button + 17);
  int mid = stacked ? y + height - 24 : y + height / 2;
  int at = x + width - button - 12;
  const bool wrap = height > 66;
  int titleY = stacked ? y + 6 : mid - (wrap ? 29 : 22);
  c.TextAt(entry.label, x + 12, titleY, label, 23, 14, t.text, 600);
  c.TextAt(entry.description, x + 12, titleY + 23, label, wrap ? 36 : 20, 12, t.muted, 400, 0, false, wrap);
  if (toggle) {
    DrawSwitch(u, x + width - 12, mid, on);
    return;
  }
  const bool command = entry.type == Control::Command;
  const wchar_t icon = entry.type == Control::Choice   ? 0xE70D
                       : command                       ? 0xE76C
                       : entry.type == Control::Folder ? 0xE8B7
                                                       : 0xE70F;
  c.Box(at, mid - 16, button, 32, 8, command ? t.accent : t.edit, command ? .075f : 1.f);
  c.Border(at, mid - 16, button, 32, 8, hot ? t.accent : t.rule);
  c.TextAt(value, at + 11, mid - 16, button - 41, 32, 13, command ? t.accent : t.text, command ? 600 : 400);
  c.Icon(icon, at + button - 29, mid - 15, 24, 30, 12, command ? t.accent : t.sub);
}
}  // namespace

void Browser::PaintSettings(Controls& u) {
  auto& c = u.c;
  const auto& t = u.t;
  auto& v = settings_;
  const int x = v.x, w = v.width, side = v.left;
  c.Box(0, 0, side, height_, 0, t.rail);
  c.Box(side, 0, width_ - side, height_, 0, t.bg);
  c.Line(side - .5f, 0, side - .5f, height_, t.rule);
  u.Tool(14, 13, 0xE72B, A::ClosePanel, L"Return to browsing · Esc");
  c.TextAt(L"Settings", 53, 0, side - 58, 59, 20, t.text, 600);
  u.Tool(width_ - 132, 0, 0xE921, A::Minimize, L"Minimize", 0, false, 11, 44, 38);
  u.Tool(width_ - 88, 0, IsZoomed(window_) ? 0xE923 : 0xE922, A::Maximize, L"Maximize or restore", 0, false,
         11, 44, 38);
  u.Tool(width_ - 44, 0, 0xE8BB, A::Exit, L"Close Blood", 0, false, 11, 44, 38);
  c.Box(13, 68, side - 26, 40, 10, t.edit);
  c.Border(13, 68, side - 26, 40, 10, GetFocus() == filter_ ? t.accent : t.rule, 1.f, .72f);
  c.Icon(0xE721, 20, 68, 23, 40, 14, t.muted);
  for (int i = 0; i < static_cast<int>(Group::Count); ++i) {
    int y = v.navTop + i * v.navStep;
    int h = v.navStep - 2;
    auto group = static_cast<Group>(i);
    auto label = SectionName(group);
    bool hot = u.HitArea(10, y, side - 20, h, A::SetSection, i, label);
    bool active = group == v.group && v.query.empty();
    if (active || hot) c.Box(10, y, side - 20, h, 8, active ? t.selected : t.hover);
    if (active && v.nav) c.Border(10, y, side - 20, h, 8, t.accent);
    c.Icon(icons[i], 17, y, 26, h, 15, active ? t.accent : t.sub);
    c.TextAt(label, 49, y, side - 61, h, 13, active ? t.accent : t.sub, active ? 600 : 400);
  }
  if (height_ > v.navTop + v.navStep * 10 + 58) {
    c.Mark(22, height_ - 40, 17);
    c.TextAt(L"Blood Browser   0.2.0", 47, height_ - 49, side - 60, 36, 12, t.muted, 500);
  }
  bool searching = !v.query.empty();
  c.TextAt(searching ? L"Search results" : SectionName(v.group), x + 12, v.top - 66, w - 24, 44, 26, t.text,
           600);
  if (!notice_.empty()) {
    c.TextAt(notice_, x + 12, v.top - 26, w - 24, 22, 13, t.accent, 600);
  } else if (searching) {
    c.TextAt(std::to_wstring(v.items.size()) + L" matches", x + 12, v.top - 26, w - 24, 22, 12, t.muted);
  }
  if (v.items.empty()) {
    c.TextAt(L"No matching settings", x + 12, v.top + 20, w - 24, 32, 18, t.text, 600);
    c.TextAt(L"Try a shorter word or select a category.", x + 12, v.top + 55, w - 24, 50, 14, t.sub);
    return;
  }
  c.target->PushAxisAlignedClip(D2D1::RectF(float(x - 3), float(v.top), float(x + w + 3), float(height_)),
                                D2D1_ANTIALIAS_MODE_ALIASED);
  int y = v.top - v.offset;
  for (int i = 0; i < static_cast<int>(v.items.size()); ++i) {
    auto id = v.items[i];
    const auto& spec = Describe(id);
    const int h = ItemHeight(id, w);
    if (y >= height_) break;
    if (y + h > v.top) {
      auto value = prefs_.Display(id);
      Text tip = Text(spec.label) + L" · " + value + L"\n" + spec.description;
      const int clip = std::max(y, v.top);
      const bool hot = u.HitArea(x, clip, w, y + h - clip, A::SetPreference, static_cast<int>(id), tip);
      const bool focused = i == v.selected && v.keyboard && !v.nav;
      if (hot || focused)
        c.Box(x, y + 1, w, h - 2, 9, t.hover);
      else if (i > 0)
        c.Line(x + 12, y + .5f, x + w - 12, y + .5f, t.rule);
      if (focused) c.Border(x, y + 1, w, h - 2, 9, t.accent, 1.3f);
      const size_t start = hits_.size();
      if (id == Pref::Theme)
        DrawLooks(u, x, y, w, h, prefs_.Get(id));
      else if (id == Pref::Accent)
        DrawColor(u, x, y, w, h, prefs_.Get(id), dark_);
      else
        DrawSetting(u, spec, x, y, w, h, value, prefs_.Get(id) != 0, hot);
      for (size_t k = start; k < hits_.size(); ++k)
        hits_[k].rect.top = std::max<LONG>(hits_[k].rect.top, v.top);
    }
    y += h;
  }
  c.target->PopAxisAlignedClip();
  PaintTrack(u, A::ScrollSettings);
}
}  // namespace blood
