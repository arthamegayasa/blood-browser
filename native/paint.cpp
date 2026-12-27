#include "ui.h"

namespace blood {
using A = Action;
using P = Panel;
void CanvasDeleter::operator()(Canvas* canvas) const { delete canvas; }

void Browser::Paint(HDC print) {
  PAINTSTRUCT ps{};
  auto dc = print ? print : BeginPaint(window_, &ps);
  if (!canvas_) canvas_.reset(new Canvas(window_));
  RECT damage = ps.rcPaint;
  if (print) GetClientRect(window_, &damage);
  if (canvas_->Begin(dpi_, dc, damage)) {
    hits_.clear();
    auto& c = *canvas_;
    const auto t = MakeTheme(dark_, prefs_.Get(Pref::Accent));
    Controls u{c, t, hits_, mouse_};
    c.target->Clear(D2D1::ColorF(t.bg));
    if (panel_ == P::Settings) {
      PaintSettings(u);
    } else {
      auto tab = Active();
      if (!fullscreen_) {
        c.Box(0, 0, width_, height_, 0, t.bar);
        PaintTabs(u);
        PaintToolbar(u);
      }
      const int area = width_ - left_ - pane_, center = left_ + area / 2;
      if (tab && tab->page.url.empty() && !split_) {
        PaintHome(u);
      } else if (tab) {
        for (auto id : {active_, split_}) {
          auto entry = Get(id);
          if (!entry || entry->error.empty()) continue;
          auto rect = PageRect(id);
          int x = Dip(rect.left), w = Dip(rect.right) - x, y = Dip((rect.bottom + rect.top) / 2);
          c.Icon(0xE7BA, x, y - 95, w, 42, 32, t.accent);
          c.TextAt(L"Page unavailable", x, y - 47, w, 36, 22, t.text, 600, 1);
          c.TextAt(entry->error, x + 12, y, w - 24, 28, 13, t.sub, 400, 1);
          if (id == active_) {
            c.Box(x + w / 2 - 60, y + 48, 120, 38, 10, t.selected);
            c.TextAt(L"Try again", x + w / 2 - 60, y + 48, 120, 38, 14, t.text, 600, 1);
            u.HitArea(x + w / 2 - 60, y + 48, 120, 38, A::Retry);
          }
        }
        if (split_) {
          const auto mid = Divider();
          if (prefs_.Get(Pref::SplitDirection)) {
            bool hot = u.HitArea(left_, mid - 3, area, 6, A::ResizeSplit, 0, L"Drag to resize panes");
            c.Box(left_, mid - 3, area, 6, 0, t.rail);
            c.Box(center - 24, mid - 1, 48, 2, 1, hot ? t.accent : t.muted);
          } else {
            bool hot =
                u.HitArea(mid - 3, top_, 6, height_ - top_, A::ResizeSplit, 0, L"Drag to resize panes");
            c.Box(mid - 3, top_, 6, height_ - top_, 0, t.rail);
            c.Box(mid - 1, (height_ + top_) / 2 - 24, 2, 48, 1, hot ? t.accent : t.muted);
          }
        }
      }

      if (panel_ != P::None) {
        const int x = width_ - pane_;
        c.Box(x, top_, pane_, height_ - top_, 0, t.rail);
        c.Line(x + .5f, top_, x + .5f, height_, t.rule);
        const wchar_t* names[] = {L"",          L"Open tabs", L"Bookmarks",   L"History",
                                  L"Downloads", L"Settings",  L"Performance", L"Commands"};
        c.TextAt(names[static_cast<int>(panel_)], x + 17, top_, pane_ - 75, 54, 18, t.text, 600);
        u.Tool(width_ - 46, top_ + 11, 0xE711, A::ClosePanel, L"Close panel", 0, false, 13);
        const bool filter = panel_ != P::Performance;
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
          if (hot || (panel_ != P::Performance && i == selected_))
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
        PaintTrack(u, A::ScrollPanel);
      }
      if (!notice_.empty() && tab && (tab->page.url.empty() || !tab->error.empty())) {
        int w = std::min(390, area - 24);
        c.Box(center - w / 2, top_ + 10, w, 35, 10, t.selected);
        c.TextAt(notice_, center - w / 2 + 6, top_ + 10, w - 12, 35, 13, t.text, 500, 1);
      }
    }
    if (FAILED(c.target->EndDraw())) canvas_.reset();
  }
  if (!print) EndPaint(window_, &ps);
}
}  // namespace blood
