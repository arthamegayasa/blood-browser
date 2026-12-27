#include "browser.h"

#include <map>

namespace blood {
using A = Action;

void Browser::LayoutStrip() {
  auto& s = strip_;
  s.rows.clear();
  s.pins.clear();
  barY_ = horizontal_ && !fullscreen_ ? 40 : 0;
  left_ = 0;
  s.compact = false;
  const bool vertical = !horizontal_ && !fullscreen_;
  if (vertical) {
    const int width = drag_.kind == A::ResizeRail ? drag_.value : prefs_.Get(Pref::SidebarWidth);
    s.narrow = width_ < 810;
    if (!s.narrow) s.expandNarrow = false;
    const int reserve = s.narrow ? 490 : panel_ != Panel::None ? 615 : 570;
    s.maxWidth = std::clamp(width_ - reserve, kSidebarMin, kSidebarMax);
    s.compact = s.narrow ? !s.expandNarrow : prefs_.Get(Pref::Collapsed) != 0;
    left_ = s.compact ? 54 : std::min(width, s.maxWidth);
  }
  s.rowHeight = s.compact ? 40 : std::array<int, 3>{38, 32, 46}[prefs_.Get(Pref::Density)];
  s.tileColumns = std::clamp((left_ - 16) / 51, 3, 6);
  const bool expanded = vertical && !s.compact;
  const int maxPins = expanded && prefs_.Get(Pref::Tiles) ? s.tileColumns * (height_ < 565 ? 1 : 2) : 0;
  const int space = Workspace();
  std::map<Text, std::vector<int>> groups;
  for (const auto& t : tabs_) {
    if (t->page.workspace != space) continue;
    if (t->page.pinned && static_cast<int>(s.pins.size()) < maxPins) {
      s.pins.push_back(t->id);
      continue;
    }
    if (expanded && !t->page.group.empty() && !t->page.pinned) {
      auto& group = groups[t->page.group];
      if (group.empty()) s.rows.push_back(-t->id);
      group.push_back(t->id);
    } else
      s.rows.push_back(t->id);
  }
  if (!groups.empty()) {
    std::vector<int> rows;
    for (auto id : s.rows) {
      rows.push_back(id);
      if (id >= 0) continue;
      auto first = Get(-id);
      if (!first || s.folded.contains({space, first->page.group})) continue;
      const auto& members = groups.at(first->page.group);
      rows.insert(rows.end(), members.begin(), members.end());
    }
    s.rows.swap(rows);
  }

  const int tileRows = (static_cast<int>(s.pins.size()) + s.tileColumns - 1) / s.tileColumns;
  s.label = 55 + tileRows * 48 + (tileRows ? 6 : 0);
  s.start = s.compact ? 133 : s.label + 83;
  visibleTabs_ = barY_ ? std::max(1, (width_ - 275) / 136)
                       : std::max(1, (height_ - s.start - (s.compact ? 91 : 59)) / s.rowHeight);
  tabOffset_ = std::clamp(tabOffset_, 0, std::max(0, static_cast<int>(s.rows.size()) - visibleTabs_));
}

void Browser::PositionTabs() {
  if (panel_ == Panel::Settings) return;
  if (auto tab = Active(); tab && !tab->page.group.empty())
    strip_.folded.erase({tab->page.workspace, tab->page.group});
  LayoutStrip();
  const auto it = std::find(strip_.rows.begin(), strip_.rows.end(), active_);
  if (it != strip_.rows.end()) {
    int pos = static_cast<int>(it - strip_.rows.begin());
    tabOffset_ = std::clamp(tabOffset_, std::max(0, pos - visibleTabs_ + 1), pos);
  }
  Redraw();
}

void Browser::LayoutToolbar() {
  auto& bar = toolbar_;
  const int start = left_ + (barY_ ? 148 : 114);
  const int end = width_ - (barY_ ? 0 : 132) - 45;
  int room = std::max(0, end - start - 166);
  bar.home = prefs_.Get(Pref::HomeButton) && room >= 34;
  bar.start = start + (bar.home ? 34 : 0);
  if (bar.home) room -= 34;
  bar.tools.clear();
  auto add = [&](Pref pref, A action) {
    if (room >= 34 && prefs_.Get(pref)) {
      bar.tools.push_back(action);
      room -= 34;
    }
  };
  add(Pref::ShieldButton, A::ToggleBlock);
  add(Pref::DownloadButton, A::Downloads);
  add(Pref::HistoryButton, A::History);
  add(Pref::PerformanceButton, A::Performance);
  add(Pref::SplitButton, A::Split);
  bar.end = end - static_cast<int>(bar.tools.size()) * 34;
  const int favorites = prefs_.Get(Pref::FavoritesBar);
  const auto t = Active();
  bar.favorites = !fullscreen_ && (favorites == 1 || (favorites == 2 && t && t->page.url.empty()));
  bar.favoriteY = barY_ + 53;
  top_ = fullscreen_ ? 0 : barY_ + 55 + (bar.favorites ? 32 : 0) + (finding_ ? 44 : 0);
}

int Browser::Divider() const {
  int ratio = drag_.kind == A::ResizeSplit ? drag_.value : prefs_.Get(Pref::SplitRatio);
  return prefs_.Get(Pref::SplitDirection) ? top_ + (height_ - top_) * ratio / 100
                                          : left_ + (width_ - pane_ - left_) * ratio / 100;
}

RECT Browser::PageRect(int id) const {
  int x = left_, y = top_, right = width_ - pane_, bottom = height_;
  if (split_) {
    int mid = Divider();
    bool first = (id == active_) == (Index(active_) < Index(split_));
    if (prefs_.Get(Pref::SplitDirection)) {
      if (first)
        bottom = mid - 3;
      else
        y = mid + 3;
    } else if (first)
      right = mid - 3;
    else
      x = mid + 3;
  }
  return {Px(x), Px(y), Px(std::max(x + 1, right)), Px(std::max(y + 1, bottom))};
}

void Browser::Scroll(int delta) {
  if (panel_ == Panel::Settings) {
    settings_.offset = std::clamp(settings_.offset + delta * 45, 0,
                                  std::max(0, settings_.contentHeight - height_ + settings_.top));
    settings_.keyboard = false;
  } else if (panel_ != Panel::None && mouse_.x >= width_ - pane_) {
    panelOffset_ =
        std::clamp(panelOffset_ + delta, 0, std::max(0, static_cast<int>(rows_.size()) - visibleRows_));
  } else {
    tabOffset_ =
        std::clamp(tabOffset_ + delta, 0, std::max(0, static_cast<int>(strip_.rows.size()) - visibleTabs_));
  }
  Redraw();
}
}  // namespace blood
