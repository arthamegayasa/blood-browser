#include "ui.h"

namespace blood {
using A = Action;

void Browser::PaintToolbar(Controls& u) {
  auto& c = u.c;
  auto& t = u.t;
  const auto& bar = toolbar_;
  const int y = barY_ + 11;
  const int start = bar.start, end = bar.end;
  auto tab = Active();
  bool busy = tab && tab->navigating;
  int x = left_ + 6;
  if (barY_) {
    u.Tool(x, y, 0xE700, A::ToggleSidebar, L"Use vertical tabs");
    x += 34;
  }
  u.Tool(x, y, 0xE72B, A::Back, L"Back · Alt+Left");
  u.Tool(x + 34, y, 0xE72A, A::Forward, L"Forward · Alt+Right");
  u.Tool(x + 68, y, busy ? 0xE711 : 0xE72C, busy ? A::Stop : A::Reload, busy ? L"Stop" : L"Reload · Ctrl+R");
  if (bar.home) u.Tool(x + 102, y, 0xE80F, A::Home, L"Home · Alt+Home");
  c.Box(start, y - 2, end - start, 36, 11, t.edit);
  if (editing_) c.Border(start, y - 2, end - start, 36, 11, t.accent, 1.4f, .72f);
  u.HitArea(start, y - 2, end - start, 36, A::Address);
  bool onPage = tab && !tab->page.url.empty();
  bool warn = onPage && (!tab->error.empty() || tab->page.url.starts_with(L"http://"));
  c.Icon(onPage ? (warn ? 0xE7BA : 0xE71D) : 0xE721, start + 4, y, 30, 32, 14,
         warn ? (dark_ ? 0xEFAD50 : 0x92520C) : t.muted);
  if (onPage) u.HitArea(start + 3, y, 30, 32, A::SiteInfo, 0, L"Site information");
  if (prefs_.Get(Pref::BookmarkButton))
    u.Tool(end - 34, y + 1, tabBookmarked_ ? 0xE735 : 0xE734, A::Bookmark, L"Bookmark · Ctrl+D", 0,
           tabBookmarked_, 15, 28, 30);
  int toolX = end + 5;
  for (auto action : bar.tools) {
    switch (action) {
      case A::ToggleBlock:
        u.Tool(toolX, y, 0xEA18, action, shield->enabled ? L"Tracker filter on" : L"Tracker filter off", 0,
               shield->enabled);
        break;
      case A::Downloads:
        u.Tool(toolX, y, 0xE896, action, L"Downloads · Ctrl+J", 0,
               Downloading() || panel_ == Panel::Downloads);
        break;
      case A::History:
        u.Tool(toolX, y, 0xE81C, action, L"History · Ctrl+H", 0, panel_ == Panel::History);
        break;
      case A::Performance:
        u.Tool(toolX, y, 0xEC49, action, L"Tab activity", 0, panel_ == Panel::Performance);
        break;
      case A::Split: {
        auto hot = u.HitArea(toolX, y, 32, 32, action, 0, L"Split view · Ctrl+\\");
        if (hot) c.Box(toolX, y, 32, 32, 7, t.hover);
        auto color = split_ ? t.accent : hot ? t.text : t.sub;
        c.Border(toolX + 8, y + 9, 16, 14, 2, color, 1.4f);
        if (prefs_.Get(Pref::SplitDirection))
          c.Line(toolX + 8, y + 16, toolX + 24, y + 16, color, 1.4f);
        else
          c.Line(toolX + 16, y + 9, toolX + 16, y + 23, color, 1.4f);
        break;
      }
      default:
        break;
    }
    toolX += 34;
  }
  u.Tool(toolX, y, 0xE712, A::Menu, L"Menu · Alt+F");
  int cy = barY_ ? 0 : 7;
  u.Tool(width_ - 132, cy, 0xE921, A::Minimize, L"Minimize", 0, false, 11, 44, 38);
  u.Tool(width_ - 88, cy, IsZoomed(window_) ? 0xE923 : 0xE922, A::Maximize, L"Maximize or restore", 0, false,
         11, 44, 38);
  u.Tool(width_ - 44, cy, 0xE8BB, A::Exit, L"Close", 0, false, 11, 44, 38);
  if (bar.favorites) {
    int at = left_ + 6;
    int n = 0;
    for (auto& link : favorites_) {
      const int w = std::clamp(static_cast<int>(link.title.size()) * 7 + 37, 65, 154);
      if (at + w > width_ - 49) break;
      if (u.HitArea(at, bar.favoriteY, w, 28, A::FavoriteLink, n, link.url))
        c.Box(at, bar.favoriteY, w, 28, 7, t.hover);
      c.Icon(0xE734, at + 4, bar.favoriteY, 21, 28, 12, t.muted);
      c.TextAt(link.title.empty() ? Host(link.url) : link.title, at + 29, bar.favoriteY, w - 33, 28, 12,
               t.sub);
      at += w + 3;
      ++n;
    }
    if (favorites_.empty())
      c.TextAt(L"Save a page with Ctrl+D to add it to favorites", at + 10, bar.favoriteY, width_ - at - 65,
               28, 12, t.sub);
    u.Tool(width_ - 41, bar.favoriteY, 0xE76C, A::Bookmarks, L"All bookmarks · " + Binding(A::Bookmarks), 0,
           false, 12, 30, 28);
  }
  if (finding_) {
    int size = std::min(300, width_ - left_ - 216);
    c.Box(left_ + 12, top_ - 38, size + 20, 32, 7, t.edit);
    c.TextAt(findCount_, left_ + size + 42, top_ - 38, 74, 32, 12, t.sub);
    u.Tool(left_ + size + 115, top_ - 38, 0xE70E, A::FindPrev, L"Find previous");
    u.Tool(left_ + size + 147, top_ - 38, 0xE70D, A::FindNext, L"Find next");
    u.Tool(left_ + size + 179, top_ - 38, 0xE711, A::Escape, L"Close find");
  }
  if (busy) {
    float amount = reducedMotion_ ? 1.f : std::max(.04f, float(tab->progress));
    c.Box(left_, top_ - 2, (width_ - left_) * amount, 2, 1, t.accent);
  }
}
}  // namespace blood
