#include "ui.h"

namespace blood {
namespace {
using A = Action;

void TabIcon(Controls& u, const Tab& tab, int x, int cy, bool current, bool sleeping, bool dark) {
  auto& c = u.c;
  if (!c.Damaged(x - 12, cy - 12, 24, 24)) return;
  auto color = current ? u.t.accent : u.t.muted;
  auto glyph = tab.capturing          ? 0xE714
               : tab.muted            ? 0xE74F
               : sleeping             ? 0xE708
               : tab.navigating       ? 0xE895
               : !tab.error.empty()   ? 0xE7BA
               : tab.page.url.empty() ? 0xE80F
               : !tab.web             ? 0xE823
                                      : 0xE774;
  if (tab.capturing) color = u.t.accent;
  if (glyph == 0xE774 && tab.icon && !tab.icon->pixels.empty()) {
    const auto& icon = *tab.icon;
    ComPtr<ID2D1Bitmap> bitmap;
    auto props =
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (SUCCEEDED(c.target->CreateBitmap(D2D1::SizeU(icon.width, icon.height), icon.pixels.data(),
                                         icon.width * 4, props, &bitmap))) {
      c.target->DrawBitmap(bitmap.Get(), D2D1::RectF(x - 8.f, cy - 8.f, x + 8.f, cy + 8.f));
      return;
    }
  }
  if ((glyph == 0xE774 || glyph == 0xE823) && !tab.page.url.empty()) {
    c.Site({tab.page.url, {}}, x, cy, dark, true);
    return;
  }
  c.Icon(static_cast<wchar_t>(glyph), x - 12, cy - 12, 24, 24, 15, color);
}
}  // namespace

void Browser::PaintTabs(Controls& u) {
  auto& c = u.c;
  const auto& t = u.t;
  const auto& s = strip_;
  const bool compact = s.compact;
  auto draw = [&](int id, int x, int y, int w, int h, bool tile = false) {
    auto ptr = Get(std::abs(id));
    if (!ptr) return;
    const auto& tab = *ptr;
    if (id < 0) {
      const auto& label = tab.page.group;
      const bool folded = s.folded.contains({tab.page.workspace, label});
      const bool hasActive = Active() && Active()->page.group == label;
      const bool hot = u.HitArea(x, y, w, h, A::ToggleGroup, tab.id, label);
      if (hot || (folded && hasActive)) c.Box(x, y, w, h, 8, hot ? t.hover : t.selected);
      c.Icon(0xE8B7, x + 6, y, 24, h, 15, t.accent);
      c.TextAt(label, x + 36, y, w - 66, h, 13, t.text, 600);
      c.Icon(folded ? 0xE76C : 0xE70D, x + w - 31, y, 25, h, 11, t.sub);
      return;
    }
    const bool selected = id == active_;
    const bool hovered = u.HitArea(x, y, w, h, A::Activate, id, DisplayName(tab.page));
    const bool iconOnly = compact || tile;
    const bool sleep = tab.frozen && prefs_.Get(Pref::SleepIndicator);
    if (tile || selected || hovered || id == split_) {
      if (selected) c.Box(x, y + 1, w, h + 1, 9, 0x170A11, .08f);
      c.Box(x, y, w, h, 9,
            selected                  ? t.selected
            : hovered || id == split_ ? t.hover
                                      : t.field,
            tile && !selected && !hovered ? .75f : 1.f);
      if (selected && tile) c.Border(x, y, w, h, 9, t.accent, 1.25f);
      if (selected && !tile && !barY_) c.Box(x + 2, y + h / 2 - 7, 3, 14, 1.5f, t.accent);
    }
    if (drag_.kind == A::Activate && drag_.moved && hovered && drag_.id != id) {
      if (barY_ || tile)
        c.Box(x + (mouse_.x > x + w / 2 ? w - 1 : -2), y + 3, 3, h - 6, 1, t.accent);
      else
        c.Box(x + 4, y + (mouse_.y > y + h / 2 ? h - 1 : -2), w - 8, 3, 1, t.accent);
    }
    const int indent = !barY_ && !iconOnly && !tab.page.group.empty() ? 16 : 0;
    TabIcon(u, tab, x + (iconOnly ? w / 2 : 19 + indent), y + h / 2, selected, sleep, dark_);
    if (iconOnly) {
      if (tab.page.pinned && !tile) c.Box(x + w - 10, y + 5, 5, 5, 2.5f, t.accent);
      return;
    }
    const bool close = selected || hovered;
    c.TextAt(DisplayName(tab.page), x + 36 + indent, y, w - 36 - indent - (close || tab.page.pinned ? 32 : 7),
             h, 13,
             selected ? t.text
             : sleep  ? t.muted
                      : t.sub,
             selected ? 600 : 400);
    if (close)
      u.Tool(x + w - 29, y + (h - 24) / 2, 0xE711, A::CloseTab, L"Close tab", id, false, 10, 24, 24);
    else if (tab.page.pinned)
      c.Icon(0xE718, x + w - 29, y, 24, h, 12, t.muted);
  };
  const int total = static_cast<int>(s.rows.size());
  const int end = std::min(total, tabOffset_ + visibleTabs_);
  if (barY_) {
    c.Mark(14, 8, 21);
    u.HitArea(5, 5, 39, 30, A::WorkMenu, 0, L"Workspaces");
    int x = 49;
    const int w = std::clamp((width_ - 275) / std::max(1, end - tabOffset_), 84, 215);
    for (int i = tabOffset_; i < end; ++i) {
      draw(s.rows[i], x, 5, w - 3, 32);
      x += w;
    }
    u.Tool(x, 4, 0xE710, A::NewTab, L"New tab · Ctrl+T");
    u.Tool(width_ - 169, 4, 0xE70D, A::Tabs, Binding(A::Tabs));
    return;
  }

  const int side = left_;
  c.Box(0, 0, side, height_, 0, t.rail);
  if (compact) {
    u.Tool(8, 10, 0xE700, A::ToggleSidebar, L"Expand sidebar · Ctrl+Alt+B", 0, false, 17, 38, 34);
    u.Tool(8, 53, 0xE8B7, A::WorkMenu, WorkspaceName(Workspace()), 0, false, 16, 38, 34);
    u.Tool(8, 91, 0xE710, A::NewTab, L"New tab · Ctrl+T", 0, false, 17, 38, 34);
  } else {
    c.Mark(19, 16, 21);
    c.TextAt(L"Blood", 47, 0, side - 106, 53, 17, t.text, 650);
    u.Tool(side - 45, 10, 0xE700, A::ToggleSidebar, L"Collapse sidebar · Ctrl+Alt+B", 0, false, 15);
    const int gap = 6, cell = (side - 22 + gap) / s.tileColumns;
    for (int n = 0; n < static_cast<int>(s.pins.size()); ++n)
      draw(s.pins[n], 11 + cell * (n % s.tileColumns), 55 + 48 * (n / s.tileColumns), cell - gap, 41, true);
    if (!s.pins.empty()) c.Line(16, s.label - 3, side - 16, s.label - 3, t.rule);
    int y = s.label;
    if (u.HitArea(11, y, side - 58, 36, A::WorkMenu, 0, L"Switch or manage workspaces"))
      c.Box(11, y, side - 58, 36, 8, t.hover);
    c.Icon(0xE8B7, 19, y, 22, 36, 16, t.accent);
    c.TextAt(WorkspaceName(Workspace()), 48, y, side - 124, 36, 14, t.text, 600);
    c.Icon(0xE70D, side - 75, y, 21, 36, 11, t.sub);
    u.Tool(side - 45, y + 2, 0xE721, A::Tabs, L"Find a tab · " + Binding(A::Tabs), 0, panel_ == Panel::Tabs,
           15);
    y += 42;
    if (u.HitArea(11, y, side - 22, 35, A::NewTab)) c.Box(11, y, side - 22, 35, 9, t.hover);
    c.Icon(0xE710, 19, y, 22, 35, 15, t.sub);
    c.TextAt(L"New tab", 48, y, side - 118, 35, 13, t.sub, 500);
    c.TextAt(L"Ctrl+T", side - 84, y, 61, 35, 11, t.muted, 400, 2);
    u.HitArea(side - 4, 53, 6, height_ - 107, A::ResizeRail, 0, L"Drag to resize the sidebar");
  }

  for (int i = tabOffset_; i < end; ++i) {
    const int inset = compact ? 7 : 11;
    draw(s.rows[i], inset, s.start + (i - tabOffset_) * s.rowHeight, side - 2 * inset, s.rowHeight - 3);
  }
  PaintTrack(u, A::ScrollTabs);
  const int y = height_ - 43;
  if (compact) {
    u.Tool(8, y - 39, 0xE721, A::Tabs, L"Find a tab · " + Binding(A::Tabs), 0, false, 16, 38);
    u.Tool(8, y, 0xE713, A::Settings, L"Settings · Ctrl+,", 0, false, 16, 38);
  } else {
    c.Line(15, y - 10, side - 15, y - 10, t.rule);
    const int step = (side - 24) / 5;
    auto tool = [&](int index, wchar_t glyph, A action, const Text& label, bool on) {
      u.Tool(12 + step * index + (step - 32) / 2, y, glyph, action, label, 0, on);
    };
    tool(0, 0xE734, A::Bookmarks, L"Bookmarks · " + Binding(A::Bookmarks), panel_ == Panel::Bookmarks);
    tool(1, 0xE81C, A::History, L"History · Ctrl+H", panel_ == Panel::History);
    tool(2, 0xE896, A::Downloads, L"Downloads · Ctrl+J", Downloading() || panel_ == Panel::Downloads);
    tool(3, 0xEC49, A::Performance, L"Tab activity", panel_ == Panel::Performance);
    tool(4, 0xE713, A::Settings, L"Settings · Ctrl+,", false);
  }
}
}  // namespace blood
