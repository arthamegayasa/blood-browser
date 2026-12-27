#include "ui.h"

#include <commctrl.h>
#include <windowsx.h>

namespace blood {
namespace {
constexpr int kInset = 6;
constexpr int kRow = 48;
constexpr int kMaxMatches = 7;
constexpr int kRecentLinks = 500;

int HitRow(int y, int count) { return y >= kInset && y < kInset + count * kRow ? (y - kInset) / kRow : -1; }
}  // namespace

void Browser::DismissSuggestions() {
  auto& m = matches_;
  m.results.clear();
  m.hovered = m.selected = -1;
  if (m.list && IsWindowVisible(m.list)) ShowWindow(m.list, SW_HIDE);
}

void Browser::UpdateSuggestions() {
  auto& m = matches_;
  if (!m.list || !editing_ || panel_ != Panel::None || !prefs_.Get(Pref::Suggestions)) return;
  auto query = ReadEdit(address_);
  if (query.empty() || query.size() > 512) {
    DismissSuggestions();
    return;
  }
  // Read the recent links once per edit, including when a prefix matches nothing.
  if (!m.cached) {
    if (prefs_.Get(Pref::SuggestBookmarks)) m.bookmarks = store_.Bookmarks(kRecentLinks);
    if (prefs_.Get(Pref::SuggestHistory)) {
      m.history = store_.History(kRecentLinks);
      if (!store_.Error().empty()) Notify(L"Recent history may be incomplete");
    }
    m.cached = true;
  }
  m.results.clear();
  m.hovered = m.selected = -1;
  const auto term = CefString(query).ToString();
  RankedRows buckets;
  std::set<Text> seen;
  auto add = [&](const Link& link, Action source, int id = 0) {
    auto bucket =
        MatchBucket(buckets, term, CefString(link.title).ToString(), CefString(link.url).ToString());
    if (!bucket || bucket->size() >= kMaxMatches || !seen.insert(link.url).second) return;
    bucket->push_back({link.title.empty() ? Host(link.url) : link.title, link.url, source, id});
  };
  if (prefs_.Get(Pref::SuggestTabs)) {
    for (const auto& t : tabs_)
      if (t->id != active_ && !t->closing && !t->page.url.empty())
        add({t->page.url, DisplayName(t->page)}, Action::Activate, t->id);
  }
  for (const auto& link : m.bookmarks) add(link, Action::Bookmarks);
  for (const auto& link : m.history) add(link, Action::History);
  for (auto& bucket : buckets)
    for (auto& row : bucket)
      if (m.results.size() < kMaxMatches) m.results.push_back(std::move(row));
  PlaceSuggestions();
}

void Browser::PlaceSuggestions() {
  auto& m = matches_;
  if (!m.list || m.results.empty() || !editing_ || fullscreen_ || panel_ != Panel::None) {
    DismissSuggestions();
    return;
  }
  const int y = barY_ + 49;
  const int width = std::min(width_ - left_ - 16, std::max(405, toolbar_.end - toolbar_.start));
  const int x = std::min(toolbar_.start, width_ - width - 8);
  const int limit = std::max(1, (height_ - y - 2 * kInset - 8) / kRow);
  if (static_cast<int>(m.results.size()) > limit) m.results.resize(limit);
  if (m.selected >= static_cast<int>(m.results.size())) m.selected = -1;
  int height = 2 * kInset + kRow * static_cast<int>(m.results.size());
  SetWindowPos(m.list, HWND_TOP, Px(x), Px(y), Px(width), Px(height), SWP_NOACTIVATE | SWP_SHOWWINDOW);
  InvalidateRect(m.list, nullptr, FALSE);
}

void Browser::ChooseSuggestion(int index) {
  if (index < 0 || index >= static_cast<int>(matches_.results.size())) return;
  const auto chosen = matches_.results[index];
  DismissSuggestions();
  const auto& url = chosen.DestinationUrl();
  if (chosen.action == Action::Activate) {
    if (auto tab = Get(chosen.value); tab && !tab->closing && tab->page.url == url)
      Activate(chosen.value);
    else
      Notify(L"That tab has changed");
  } else if (WebUrl(url))
    Navigate(url);
}

bool Browser::SuggestionKey(int key) {
  auto& m = matches_;
  const auto count = static_cast<int>(m.results.size());
  if (!count) return false;
  if (key == VK_DOWN || key == VK_UP) {
    m.hovered = -1;
    m.selected = key == VK_DOWN ? (m.selected + 1) % count : (m.selected <= 0 ? count - 1 : m.selected - 1);
    InvalidateRect(m.list, nullptr, FALSE);
    return true;
  }
  if (key == VK_RETURN && m.selected >= 0) {
    ChooseSuggestion(m.selected);
    return true;
  }
  if (key == VK_ESCAPE || key == VK_TAB) {
    DismissSuggestions();
    return true;
  }
  return false;
}

LRESULT CALLBACK Browser::SuggestionProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ptr) {
  auto& app = *reinterpret_cast<Browser*>(ptr);
  auto& m = app.matches_;
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  if (msg == WM_NCHITTEST) return HTCLIENT;
  if (msg == WM_ERASEBKGND) return TRUE;
  if (msg == WM_LBUTTONDOWN) return 0;
  if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE || msg == WM_LBUTTONUP) {
    const int index =
        msg == WM_MOUSELEAVE ? -1 : HitRow(app.Dip(GET_Y_LPARAM(lp)), static_cast<int>(m.results.size()));
    if (msg == WM_LBUTTONUP)
      app.ChooseSuggestion(index);
    else if (m.hovered != index) {
      m.hovered = index;
      TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
      if (msg == WM_MOUSEMOVE) TrackMouseEvent(&track);
      InvalidateRect(hwnd, nullptr, FALSE);
    }
    return 0;
  }
  if (msg == WM_PAINT || msg == WM_PRINTCLIENT) {
    const bool print = msg == WM_PRINTCLIENT;
    PAINTSTRUCT ps{};
    HDC dc = print ? reinterpret_cast<HDC>(wp) : BeginPaint(hwnd, &ps);
    RECT area{};
    GetClientRect(hwnd, &area);
    if (!app.matchCanvas_) app.matchCanvas_.reset(new Canvas(hwnd));
    auto& c = *app.matchCanvas_;
    if (dc && c.Begin(app.dpi_, dc, area)) {
      auto t = MakeTheme(app.dark_, app.prefs_.Get(Pref::Accent));
      const int width = app.Dip(area.right);
      c.target->Clear(D2D1::ColorF(t.field));
      c.Border(.5f, .5f, width - 1.f, app.Dip(area.bottom) - 1.f, 0, t.rule);
      int y = kInset;
      for (int i = 0; i < static_cast<int>(m.results.size()); ++i) {
        auto& row = m.results[i];
        const bool tab = row.action == Action::Activate;
        const bool hot = i == (m.hovered < 0 ? m.selected : m.hovered);
        if (hot) c.Box(kInset, y, width - 2 * kInset, kRow, 7, t.hover);
        if (i == m.selected) c.Box(kInset, y + 12, 3, 24, 1, t.accent);
        c.Icon(tab                               ? 0xE8FD
               : row.action == Action::Bookmarks ? 0xE734
                                                 : 0xE81C,
               10, y, 34, kRow, 15, t.muted);
        c.TextAt(row.label, 47, y + 3, width - (tab ? 148 : 64), 22, 14, t.text, 500);
        c.TextAt(row.sub, 47, y + 23, width - 64, 21, 12, t.sub);
        if (tab) c.TextAt(L"Switch to tab", width - 99, y + 4, 82, 21, 12, t.accent, 500, 2);
        y += kRow;
      }
      if (!c.End(dc, area)) app.matchCanvas_.reset();
    }
    if (!print) EndPaint(hwnd, &ps);
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wp, lp);
}
}  // namespace blood
