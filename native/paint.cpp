#include <ctime>

#include "canvas.h"

namespace blood {
using A = Action;
using P = Panel;
void CanvasDeleter::operator()(Canvas* canvas) const { delete canvas; }

namespace {
struct Theme {
  Color bg, bar, rail, edit, field, selected, hover, rule, text, sub, muted, accent;
};
constexpr Theme Night{0x101015, 0x1A1B20, 0x17181D, 0x27282E, 0x24242A, 0x35353E,
                      0x2B2B33, 0x33343C, 0xF5F5F7, 0xBBBBC6, 0x8E909F, 0xFF5A70};
constexpr Theme Day{0xF8F6F6, 0xFFFFFF, 0xF7F7FA, 0xEEEFF2, 0xFFFFFF, 0xE4E4EB,
                    0xEAEAF1, 0xDDDEE5, 0x20212A, 0x535569, 0x717388, 0xCB243F};

struct Controls {
  Canvas& c;
  const Theme& t;
  std::vector<Hit>& hits;
  POINT pointer;
  bool Hot(int x, int y, int w, int h) const {
    return pointer.x >= x && pointer.x < x + w && pointer.y >= y && pointer.y < y + h;
  }
  bool HitArea(int x, int y, int w, int h, A action, int param = 0, Text tip = {}) {
    hits.push_back({{x, y, x + w, y + h}, action, param, std::move(tip)});
    return Hot(x, y, w, h);
  }
  void Tool(int x, int y, wchar_t glyph, A action, Text tip, int param = 0, bool on = false, int size = 16,
            int w = 32, int h = 32) {
    bool hot = HitArea(x, y, w, h, action, param, std::move(tip));
    if (hot) c.Box(x, y, w, h, 7, action == A::Exit ? 0xC52742 : t.hover);
    c.Icon(glyph, x, y, w, h, size, on ? t.accent : (hot ? t.text : t.sub));
  }
};
}  // namespace

void Browser::Paint(HDC print) {
  PAINTSTRUCT ps{};
  auto dc = print ? print : BeginPaint(window_, &ps);
  if (!canvas_) canvas_.reset(new Canvas(window_));
  RECT damage = ps.rcPaint;
  if (print) GetClientRect(window_, &damage);
  if (canvas_->Begin(dpi_, dc, damage)) {
    hits_.clear();
    auto& c = *canvas_;
    const Theme& t = dark_ ? Night : Day;
    Controls u{c, t, hits_, mouse_};
    c.target->Clear(D2D1::ColorF(t.bg));
    auto tab = Active();
    std::vector<Tab*> current;
    int space = Workspace();
    for (auto& entry : tabs_)
      if (entry->page.workspace == space) current.push_back(entry.get());
    const int tabCount = static_cast<int>(current.size());
    auto drawTab = [&](int i, int x, int y, int w, int h) {
      const auto& item = *current[i];
      const bool selected = item.id == active_, inSplit = item.id == split_;
      bool hot = u.HitArea(x, y, w, h, A::Activate, item.id, DisplayName(item.page));
      if (selected || hot || inSplit) c.Box(x, y, w, h, 8, selected ? t.selected : t.hover);
      if (selected && !barY_) c.Box(x, y + 10, 3, h - 20, 1.5f, t.accent);
      if (selected && barY_) c.Box(x + 12, y + h - 2, w - 24, 2, 1, t.accent);
      const auto glyph = item.page.pinned        ? 0xE718
                         : item.muted            ? 0xE74F
                         : item.frozen           ? 0xE708
                         : item.loading          ? 0xE895
                         : item.page.url.empty() ? 0xE80F
                         : !item.web             ? 0xE823
                                                 : 0xE774;
      bool imageShown = false;
      if (item.capturing) {
        c.Icon(0xE714, x + 6, y, 27, h, 15, t.accent);
        imageShown = true;
      } else if (item.icon && !item.icon->pixels.empty() && !item.loading && !item.page.pinned &&
                 !item.muted && !item.frozen && item.error.empty()) {
        const auto& icon = *item.icon;
        ComPtr<ID2D1Bitmap> bitmap;
        auto props = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (SUCCEEDED(c.target->CreateBitmap(D2D1::SizeU(icon.width, icon.height), icon.pixels.data(),
                                             icon.width * 4, props, &bitmap))) {
          const float top = y + (h - 16.f) / 2;
          c.target->DrawBitmap(bitmap.Get(), D2D1::RectF(x + 12.f, top, x + 28.f, top + 16));
          imageShown = true;
        }
      }
      if (!imageShown) c.Icon(glyph, x + 6, y, 27, h, 14, selected ? t.accent : t.muted);
      const bool close = selected || hot;
      c.TextAt(DisplayName(item.page), x + 37, y, w - (close ? 68 : 45), h, 13,
               selected ? t.text : (item.frozen ? t.muted : t.sub), selected ? 600 : 400);
      if (close)
        u.Tool(x + w - 29, y + (h - 24) / 2, 0xE711, A::CloseTab, L"Close tab", item.id, false, 10, 24, 24);
    };

    if (!fullscreen_) {
      c.Box(0, 0, width_, top_, 0, t.bar);
      if (left_) {
        c.Box(0, 0, left_, height_, 0, t.rail);
        c.Line(left_ - .5f, 0, left_ - .5f, height_, t.rule);
        c.Mark(17, 15, 25);
        c.TextAt(L"Blood", 50, 0, 100, 55, 21, t.text, 650);
        u.Tool(left_ - 45, 12, 0xE700, A::ToggleSidebar, L"Hide sidebar · Ctrl+Shift+B");
        if (u.HitArea(12, 62, left_ - 24, 39, A::WorkMenu))
          c.Box(12, 62, left_ - 24, 39, 9, t.hover);
        else
          c.Box(12, 62, left_ - 24, 39, 9, t.edit);
        c.Icon(0xE8B7, 20, 62, 28, 39, 15, t.sub);
        c.TextAt(std::array<Text, 3>{L"Personal", L"Focus", L"Research"}[space], 54, 62, left_ - 96, 39, 14,
                 t.text, 600);
        c.Icon(0xE70D, left_ - 44, 62, 28, 39, 12, t.sub);

        const bool add = u.HitArea(12, 112, left_ - 24, 36, A::NewTab);
        c.Box(12, 112, left_ - 24, 36, 8,
              add ? (dark_ ? 0x57313C : 0xFFD9E0) : (dark_ ? 0x38212B : 0xFEE9EE));
        c.Icon(0xE710, 21, 112, 25, 36, 15, t.accent);
        c.TextAt(L"New tab", 53, 112, 95, 36, 14, t.accent, 600);
        c.TextAt(L"Ctrl+T", left_ - 81, 112, 53, 36, 12, t.accent, 400, 2);
        c.TextAt(L"TABS   " + std::to_wstring(tabCount), 20, 157, 83, 29, 11, t.muted, 650);
        u.Tool(left_ - 44, 157, 0xE721, A::Tabs, L"Search tabs · Ctrl+E", 0, panel_ == P::Tabs, 14, 28, 28);
        if (tabCount > visibleTabs_) {
          u.Tool(left_ - 100, 157, 0xE70E, A::ScrollUp, L"Previous tabs", 0, false, 12, 26, 28);
          u.Tool(left_ - 72, 157, 0xE70D, A::ScrollDown, L"More tabs", 0, false, 12, 26, 28);
        }
        const int last = std::min(tabCount, tabOffset_ + visibleTabs_);
        for (int i = tabOffset_; i < last; ++i) drawTab(i, 11, 190 + 38 * (i - tabOffset_), left_ - 22, 35);
        int y = height_ - 160;
        c.Line(17, y - 8, left_ - 17, y - 8, t.rule);
        auto section = [&](int glyph, Text label, A action, P panel, Text key) {
          const bool hot = u.HitArea(11, y, left_ - 22, 34, action);
          const bool on = panel_ == panel;
          if (hot || on) c.Box(11, y, left_ - 22, 34, 7, t.hover);
          c.Icon(glyph, 21, y, 22, 34, 15, on ? t.accent : t.sub);
          c.TextAt(label, 53, y, 100, 34, 13, on ? t.text : t.sub, on ? 600 : 400);
          c.TextAt(key, left_ - 80, y, 55, 34, 11, t.muted, 400, 2);
          y += 36;
        };
        section(0xE734, L"Bookmarks", A::Bookmarks, P::Bookmarks, L"Ctrl+B");
        section(0xE81C, L"History", A::History, P::History, L"Ctrl+H");
        section(0xE896, L"Downloads", A::Downloads, P::Downloads, Downloading() ? L"Active" : L"Ctrl+J");
        if (u.HitArea(11, y, 124, 36, A::Performance)) c.Box(11, y, 124, 36, 7, t.hover);
        c.Icon(0xEC49, 20, y, 26, 36, 16, dark_ ? 0x78D9B4 : 0x168660);
        c.TextAt(L"Performance", 53, y, 94, 36, 12, t.sub);
        u.Tool(left_ - 46, y + 2, 0xE713, A::Settings, L"Settings · Ctrl+,", 0, panel_ == P::Settings);
      }
      if (barY_) {
        c.Box(0, 0, width_, 38, 0, t.rail);
        c.Mark(14, 7, 23);
        u.HitArea(5, 4, 38, 30, A::WorkMenu, 0, L"Workspaces");
        int x = 50;
        int tw = std::clamp((width_ - 264) / std::max(1, std::min(tabCount, visibleTabs_)), 102, 206);
        for (int i = tabOffset_; i < std::min(tabCount, tabOffset_ + visibleTabs_); ++i) {
          drawTab(i, x, 3, tw - 3, 33);
          x += tw;
        }
        u.Tool(x, 3, 0xE710, A::NewTab, L"New tab · Ctrl+T");
        u.Tool(width_ - 172, 3, 0xE70D, A::Tabs, L"Search tabs · Ctrl+E");
      }

      const int y = barY_ + 12;
      int x = left_ + 10;
      if (!left_) {
        if (width_ >= 850)
          u.Tool(x, y, 0xE700, A::ToggleSidebar, L"Show sidebar · Ctrl+Shift+B");
        else
          u.Tool(x, y, 0xE756, A::Commands, L"Commands · Ctrl+K");
        x += 36;
      }
      u.Tool(x, y, 0xE72B, A::Back, L"Back · Alt+Left");
      u.Tool(x + 34, y, 0xE72A, A::Forward, L"Forward · Alt+Right");
      const bool busy = tab && tab->loading;
      u.Tool(x + 68, y, busy ? 0xE711 : 0xE72C, busy ? A::Stop : A::Reload,
             busy ? L"Stop" : L"Reload · Ctrl+R");
      const int end = width_ - (barY_ ? 0 : 132) - 116, start = x + 110;
      c.Box(start, y - 3, end - start, 38, 11, t.edit);
      if (editing_) c.Border(start, y - 3, end - start, 38, 11, t.accent, 1, .8f);
      u.HitArea(start, y - 3, end - start, 38, A::Address);
      const bool onPage = tab && !tab->page.url.empty();
      bool warn = onPage && (!tab->error.empty() || tab->page.url.starts_with(L"http://"));
      c.Icon(onPage ? (warn ? 0xE7BA : 0xE71D) : 0xE721, start + 3, y, 30, 32, 14, warn ? 0xEFAD50 : t.muted);
      if (onPage) u.HitArea(start + 3, y, 30, 32, A::SiteInfo, 0, L"Site information");
      u.Tool(end - 34, y + 1, tabBookmarked_ ? 0xE735 : 0xE734, A::Bookmark, L"Bookmark · Ctrl+D", 0,
             tabBookmarked_, 15, 28, 30);
      u.Tool(end + 6, y, 0xEA18, A::ToggleBlock, L"Toggle tracker filter", 0, shield->enabled, 16);
      const bool splitHot = u.HitArea(end + 40, y, 32, 32, A::Split, 0, L"Split view · Ctrl+\\");
      if (splitHot) c.Box(end + 40, y, 32, 32, 7, t.hover);
      Color splitColor = split_ ? t.accent : (splitHot ? t.text : t.sub);
      c.Border(end + 48, y + 9, 16, 14, 2, splitColor, 1.3f);
      c.Line(end + 56, y + 9, end + 56, y + 23, splitColor, 1.3f);
      u.Tool(end + 74, y, 0xE712, A::Menu, L"Menu");
      int cy = barY_ ? 0 : 7;
      u.Tool(width_ - 132, cy, 0xE921, A::Minimize, L"Minimize", 0, false, 11, 44, 38);
      u.Tool(width_ - 88, cy, IsZoomed(window_) ? 0xE923 : 0xE922, A::Maximize, L"Maximize or restore", 0,
             false, 11, 44, 38);
      u.Tool(width_ - 44, cy, 0xE8BB, A::Exit, L"Close", 0, false, 11, 44, 38);
      if (finding_) {
        int size = std::min(300, width_ - left_ - 216);
        c.Box(left_ + 12, top_ - 38, size + 20, 32, 7, t.edit);
        c.TextAt(findCount_, left_ + size + 42, top_ - 38, 74, 32, 12, t.sub);
        u.Tool(left_ + size + 115, top_ - 38, 0xE70E, A::FindPrev, L"Find previous");
        u.Tool(left_ + size + 147, top_ - 38, 0xE70D, A::FindNext, L"Find next");
        u.Tool(left_ + size + 179, top_ - 38, 0xE711, A::Escape, L"Close find");
      }
      c.Line(left_, top_ - .5f, width_, top_ - .5f, t.rule);
      if (busy)
        c.Box(left_, top_ - 2, (width_ - left_) * std::max(.04f, float(tab->progress)), 2, 1, t.accent);
    }

    const int area = width_ - left_ - pane_, center = left_ + area / 2;
    if (tab && tab->page.url.empty() && !split_) {
      const int available = height_ - top_;
      if (artwork_) c.Waves(left_, top_, area, available, dark_);
      const int sy = top_ + std::max(145, available * 43 / 100);
      const int box = std::min(590, area - 62);
      const int bx = center - box / 2;
      SYSTEMTIME clock;
      GetLocalTime(&clock);
      wchar_t clockText[16]{}, date[96]{};
      GetTimeFormatEx(L"en-US", 0, &clock, L"HH':'mm", clockText, 16);
      GetDateFormatEx(L"en-US", 0, &clock, L"dddd, MMMM d", date, 96, nullptr);
      c.TextAt(clockText, left_, sy - 151, area, 97, area > 415 ? 78 : 56, t.text, 300, 1);
      c.TextAt(date, left_, sy - 57, area, 30, 16, t.sub, 400, 1);
      c.Box(bx, sy + 6, box, 58, 18, 0x000000, dark_ ? .11f : .035f);
      c.Box(bx, sy, box, 58, 18, t.field);
      c.Border(bx, sy, box, 58, 18, GetFocus() == search_ ? t.accent : t.rule, 1,
               GetFocus() == search_ ? .66f : 1.f);
      u.HitArea(bx, sy, box, 58, A::FocusSearch);
      c.Icon(0xE721, bx + 10, sy, 36, 58, 20, t.sub);
      bool hot = u.HitArea(bx + box - 46, sy + 11, 36, 36, A::Search);
      c.Box(bx + box - 46, sy + 11, 36, 36, 12, hot ? 0xFF6177 : 0xE83955);
      c.Icon(0xE72A, bx + box - 46, sy + 11, 36, 36, 17, 0xFFFFFF);
      const int count = std::clamp(box / 70, 2, 6), gap = std::min(88, box / count);
      for (int i = 0; i < count; ++i) {
        int qx = center - (count * gap) / 2 + gap * i + gap / 2, qy = sy + 96;
        if (available < 360) qy = sy + 72;
        bool active = u.HitArea(qx - gap / 2 + 2, qy - 4, gap - 4, 79, A::QuickLink, i,
                                quick_[i].title + L" · Right-click to customize");
        c.Box(qx - 24, qy, 48, 48, 15, active ? t.selected : t.field, .93f);
        c.Border(qx - 24, qy, 48, 48, 15, active ? t.accent : t.rule, 1, .86f);
        c.Site(quick_[i], qx, qy + 24, dark_);
        c.TextAt(quick_[i].title, qx - gap / 2, qy + 50, gap, 25, 12, t.sub, 500, 1);
      }
      if (available >= 407 && area > 470) {
        auto y = height_ - 49;
        c.Box(left_ + 17, y, 148, 32, 10, t.bg, .72f);
        u.HitArea(left_ + 17, y, 148, 32, A::Commands);
        c.Icon(0xE756, left_ + 25, y, 23, 32, 14, t.sub);
        c.TextAt(L"Commands", left_ + 53, y, 76, 32, 12, t.sub);
        c.TextAt(L"Ctrl+K", left_ + 123, y, 42, 32, 11, t.sub);
        c.Box(left_ + area - 55, y, 34, 32, 10, t.bg, .72f);
        u.Tool(left_ + area - 54, y, 0xE790, A::Settings, L"Customize");
      }
    } else if (tab) {
      for (auto id : {active_, split_}) {
        auto entry = Get(id);
        if (!entry || entry->error.empty()) continue;
        auto rect = PageRect(id);
        int x = Dip(rect.left), w = Dip(rect.right) - x, y = (height_ + top_) / 2;
        c.Icon(0xE7BA, x, y - 95, w, 42, 32, t.accent);
        c.TextAt(L"Page unavailable", x, y - 47, w, 36, 22, t.text, 600, 1);
        c.TextAt(entry->error, x + 12, y, w - 24, 28, 13, t.sub, 400, 1);
        if (id == active_) {
          c.Box(x + w / 2 - 60, y + 48, 120, 38, 10, t.selected);
          c.TextAt(L"Try again", x + w / 2 - 60, y + 48, 120, 38, 14, t.text, 600, 1);
          u.HitArea(x + w / 2 - 60, y + 48, 120, 38, A::Retry);
        }
      }
      if (split_) c.Box(center - 1, top_, 2, height_ - top_, 1, t.accent, .55f);
    }

    if (panel_ != P::None) {
      const int x = width_ - pane_;
      c.Box(x, top_, pane_, height_ - top_, 0, t.rail);
      c.Line(x + .5f, top_, x + .5f, height_, t.rule);
      const wchar_t* names[] = {L"",          L"Open tabs", L"Bookmarks",   L"History",
                                L"Downloads", L"Settings",  L"Performance", L"Commands"};
      c.TextAt(names[static_cast<int>(panel_)], x + 17, top_, pane_ - 75, 54, 18, t.text, 600);
      u.Tool(width_ - 46, top_ + 11, 0xE711, A::ClosePanel, L"Close panel", 0, false, 13);
      const bool filter = panel_ != P::Settings && panel_ != P::Performance;
      if (filter) c.Box(x + 15, top_ + 57, pane_ - 30, 38, 8, t.edit);
      int rowY = top_ + (filter ? 106 : 58);
      if (rows_.empty()) {
        Text label = ReadEdit(filter_).empty() ? (panel_ == P::Downloads   ? L"No downloads this session"
                                                  : panel_ == P::Bookmarks ? L"Bookmark a page with Ctrl+D"
                                                                           : L"Nothing here yet")
                                               : L"No matching results";
        c.TextAt(label, x + 12, rowY + 34, pane_ - 24, 34, 14, t.sub, 400, 1);
      }
      int end = std::min(static_cast<int>(rows_.size()), panelOffset_ + visibleRows_);
      for (int i = panelOffset_; i < end; ++i) {
        auto& row = rows_[i];
        bool hot = u.HitArea(x + 9, rowY, pane_ - 18, 53, A::SelectRow, i);
        if (hot || (filter && i == selected_))
          c.Box(x + 9, rowY, pane_ - 18, 53, 8, hot ? t.hover : t.selected);
        bool del = panel_ == P::Bookmarks || panel_ == P::Tabs;
        int rw = pane_ - (del ? 69 : 46);
        c.TextAt(row.label, x + 20, rowY + 4, rw, 23, 14, t.text, 600);
        c.TextAt(row.sub, x + 20, rowY + 26, rw, 21, 12, t.sub);
        if (del)
          u.Tool(width_ - 44, rowY + 11, 0xE711, A::DeleteRow, L"Remove", i, false, 10, 26, 28);
        else if (row.action != A::None)
          c.Icon(0xE76C, width_ - 35, rowY, 19, 53, 10, t.muted);
        rowY += 56;
      }
      const int total = static_cast<int>(rows_.size());
      if (total > visibleRows_) {
        int y = top_ + (filter ? 106 : 58), room = visibleRows_ * 56;
        c.Box(width_ - 6, y + room * panelOffset_ / total, 3, std::max(5, room * visibleRows_ / total), 1,
              t.muted, .7f);
      }
    }
    if (!notice_.empty() && tab && (tab->page.url.empty() || !tab->error.empty())) {
      int w = std::min(390, area - 24);
      c.Box(center - w / 2, top_ + 10, w, 35, 10, t.selected);
      c.TextAt(notice_, center - w / 2 + 6, top_ + 10, w - 12, 35, 13, t.text, 500, 1);
    }
    if (FAILED(c.target->EndDraw())) canvas_.reset();
  }
  if (!print) EndPaint(window_, &ps);
}
}  // namespace blood
