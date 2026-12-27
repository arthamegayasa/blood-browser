#include "browser.h"

namespace blood {
using A = Action;

namespace {
using TabPosition = std::vector<std::unique_ptr<Tab>>::iterator;
void MoveBefore(TabPosition source, TabPosition slot) {
  if (source < slot)
    std::rotate(source, source + 1, slot);
  else if (source > slot)
    std::rotate(slot, source, source + 1);
}
}  // namespace

Browser::TabList::iterator Browser::GroupEnd(int workspace, const Text& group, TabList::iterator fallback) {
  auto last = std::find_if(tabs_.rbegin(), tabs_.rend(), [&](const auto& tab) {
    return tab->page.workspace == workspace && tab->page.group == group;
  });
  return last == tabs_.rend() ? fallback : last.base();
}

void Browser::OrderPins() {
  std::stable_partition(tabs_.begin(), tabs_.end(), [](const auto& tab) { return tab->page.pinned; });
}

void Browser::MoveToWorkspace(Tab& tab, int workspace) {
  if (tab.page.workspace == workspace) return;
  tab.page.group.clear();
  tab.page.workspace = workspace;
  // Moving a tab back to a workspace must not split its former group.
  MoveBefore(tabs_.begin() + Index(tab.id), tabs_.end());
  if (tab.page.pinned) OrderPins();
}

void Browser::GroupTab(int id, const Text& name) {
  auto tab = Get(id);
  if (!tab || tab->closing || shuttingDown_) return;
  if (tab->page.pinned && !name.empty()) tab->page.pinned = false;
  const auto& group = name.empty() ? tab->page.group : name;
  if (!group.empty()) {
    // On removal, place the ungrouped tab directly after the group.
    const auto source = tabs_.begin() + Index(id);
    MoveBefore(source, GroupEnd(tab->page.workspace, group, source));
  }
  tab->page.group = name;
  strip_.folded.erase({tab->page.workspace, name});
  OrderPins();
  Layout();
  PositionTabs();
  SaveSoon();
}

void Browser::NameGroup(int id) {
  auto tab = Get(id);
  if (!tab) return;
  const auto previous = tab->page.group;
  EditText(
      previous.empty() ? L"New tab group" : L"Rename group", L"Group name", previous, 40,
      [this, id, previous](const Text& label) -> Text {
        auto tab = Get(id);
        if (!tab || shuttingDown_) return L"The selected tab is no longer open.";
        auto first = label.find_first_not_of(L" ");
        if (first == Text::npos || label.size() > 40 || !IsPlainText(label))
          return L"Enter a name for the group.";
        auto name = label.substr(first, label.find_last_not_of(L" ") - first + 1);
        if (previous.empty())
          GroupTab(id, name);
        else {
          for (const auto& other : tabs_)
            if (other->page.workspace == tab->page.workspace && other->page.group == name && name != previous)
              return L"Another group already has this name.";
          for (auto& other : tabs_)
            if (other->page.workspace == tab->page.workspace && other->page.group == previous)
              other->page.group = name;
          strip_.folded.erase({tab->page.workspace, previous});
          Layout();
          SaveSoon();
        }
        return {};
      });
}

void Browser::MoveTab(int id, int target, bool after) {
  if (id == target) return;
  const int src = Index(id), dest = Index(target);
  if (src < 0 || dest < 0 || tabs_[src]->closing || tabs_[dest]->closing) return;
  auto& page = tabs_[src]->page;
  auto& other = tabs_[dest]->page;
  if (page.workspace != other.workspace || page.pinned != other.pinned) return;
  page.group = other.group;
  MoveBefore(tabs_.begin() + src, tabs_.begin() + dest + (after ? 1 : 0));
  SaveSoon();
  Layout();
  PositionTabs();
}

bool Browser::DragMove(POINT pt, bool finish) {
  if (drag_.kind == A::None) return false;
  if (IsTrack(drag_.kind)) {
    DragTrack(pt.y);
    if (finish) {
      drag_ = {};
      ReleaseCapture();
    }
    return true;
  }
  if (!drag_.moved) drag_.moved = std::abs(pt.x - drag_.origin.x) > 4 || std::abs(pt.y - drag_.origin.y) > 4;
  const bool moved = drag_.moved;
  if (moved) {
    if (drag_.kind == A::ResizeRail) drag_.value = std::clamp<int>(pt.x, kSidebarMin, strip_.maxWidth);
    if (drag_.kind == A::ResizeSplit) {
      const bool stacked = prefs_.Get(Pref::SplitDirection) != 0;
      const int position = stacked ? pt.y - top_ : pt.x - left_;
      const int length = stacked ? height_ - top_ : width_ - pane_ - left_;
      drag_.value = std::clamp(MulDiv(position, 100, std::max(1, length)), kSplitMin, kSplitMax);
    }
    if (!finish) {
      if (drag_.kind == A::Activate)
        Redraw();
      else
        Layout();
      return true;
    }
  }
  if (!finish) return false;
  const auto drag = drag_;
  drag_ = {};
  ReleaseCapture();
  if (!moved) return false;
  if (drag.kind == A::Activate) {
    if (auto hit = HitTest(pt)) {
      auto box = hit->rect;
      if (hit->action == A::Activate || hit->action == A::CloseTab) {
        bool tile = std::find(strip_.pins.begin(), strip_.pins.end(), hit->param) != strip_.pins.end();
        bool after = (barY_ || tile) ? pt.x > (box.left + box.right) / 2 : pt.y > (box.top + box.bottom) / 2;
        MoveTab(drag.id, hit->param, after);
      } else if (hit->action == A::ToggleGroup) {
        if (auto target = Get(hit->param)) GroupTab(drag.id, target->page.group);
      }
    }
    Redraw();
  } else {
    if (!Change(drag.kind == A::ResizeRail ? Pref::SidebarWidth : Pref::SplitRatio, drag.value)) Layout();
  }
  return true;
}
}  // namespace blood
