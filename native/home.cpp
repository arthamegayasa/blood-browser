#include "ui.h"

namespace blood {
namespace {
constexpr int kInset = 6;
constexpr int kSearchHeight = 58;

// Position the native edit and the painted controls from the same measurements.
// A narrow page wraps the shortcuts instead of dropping the last few links.
struct HomeLayout {
  int width, height, center, clockSize, clockHeight, dateTop, dateHeight;
  int columns, tileWidth, tileHeight, gap, tileTop, bottom;
  bool labels;
  RECT search;

  HomeLayout(int left, int top, int right, int end, int links, const Preferences& prefs) {
    width = std::max(0, right - left - kInset);
    height = std::max(0, end - top - kInset);
    center = left + width / 2;
    const bool compact = height < 390 || width < 440;
    const bool tight = height < 315;
    labels = prefs.Get(Pref::QuickLabels) && height >= 245;
    gap = tight ? 6 : compact ? 8 : 14;
    const int preferredWidth = labels ? 78 : compact ? 44 : 52;
    columns = width < 20 + links * (preferredWidth + gap) - gap ? 3 : 6;
    tileWidth = std::max(0, std::min(preferredWidth, (width - 16 + gap) / columns - gap));
    tileHeight = (tight ? 36 : compact ? 42 : 52) + (labels ? 20 : 0);
    const int rows = (links + columns - 1) / columns;
    const int linkGap = tight ? 10 : compact ? 14 : 24;
    const int below = rows ? linkGap + rows * (tileHeight + gap) - gap : 0;
    const int clock = prefs.Get(Pref::Clock);
    dateHeight = prefs.Get(Pref::Date) ? (compact ? 22 : 28) : 0;
    const int spacing = clock || dateHeight ? (tight ? 8 : compact ? 12 : 22) : 0;
    const int fixed = dateHeight + spacing + kSearchHeight + below;
    // A short page can put Customize next to the time. Reserve room for "12:59 PM".
    const int timeWidth = clock == 2 && width >= 275 && height < 390 ? (width - 112) / 4
                          : clock == 2                               ? width / 5
                                                                     : width / 3;
    const int maxTime = std::min({80, height / 7, timeWidth, (height - fixed - 12) * 4 / 5});
    clockSize = clock && maxTime >= 20 ? maxTime / 4 * 4 : 0;
    clockHeight = clockSize * 5 / 4;
    const int content = fixed + clockHeight;
    const int first = top + std::max(6, height * 44 / 100 - content / 2);
    dateTop = first + clockHeight;
    const int y = dateTop + dateHeight + spacing;
    const int box = std::min({596, std::max(0, width - 28), std::max(420, width * 72 / 100)});
    const int x = center - box / 2;
    search = {x, y, x + box, y + kSearchHeight};
    tileTop = search.bottom + linkGap;
    bottom = search.bottom + below;
  }
};

void DrawTime(Controls& u, const HomeLayout& layout, int format) {
  if (!layout.clockSize && !layout.dateHeight) return;
  const int left = layout.center - layout.width / 2;
  const int dateY = layout.dateTop;
  if (!u.c.Damaged(left, dateY - layout.clockHeight, layout.width, layout.clockHeight + layout.dateHeight))
    return;
  SYSTEMTIME now;
  GetLocalTime(&now);
  if (layout.clockSize) {
    wchar_t time[24]{};
    GetTimeFormatEx(L"en-US", 0, &now, format == 2 ? L"h':'mm tt" : L"HH':'mm", time, 24);
    u.c.TextAt(time, left, dateY - layout.clockHeight, layout.width, layout.clockHeight, layout.clockSize,
               u.t.text, 300, 1);
  }
  if (layout.dateHeight) {
    wchar_t date[96]{};
    GetDateFormatEx(L"en-US", 0, &now, layout.width < 235 ? L"ddd, MMM d" : L"dddd, MMMM d", date, 96,
                    nullptr);
    u.c.TextAt(date, left, dateY, layout.width, layout.dateHeight, layout.dateHeight == 22 ? 14 : 16, u.t.sub,
               400, 1);
  }
}

void DrawSearch(Controls& u, const RECT& field, bool focused) {
  const int x = field.left, y = field.top, w = field.right - field.left;
  auto& c = u.c;
  u.HitArea(x, y, w, kSearchHeight, Action::FocusSearch);
  const int arrow = field.right - 50;
  const bool hot = u.HitArea(arrow, y + 8, 42, 42, Action::Search, 0, L"Go");
  if (!c.Damaged(x - 2, y - 1, w + 4, kSearchHeight + 8)) return;
  c.Box(x - 1, y + 4, w + 2, kSearchHeight + 2, 19, 0x24192B, .028f);
  c.Box(x, y + 2, w, kSearchHeight, 18, 0x24192B, .05f);
  c.Box(x, y, w, kSearchHeight, 18, u.t.field);
  c.Border(x, y, w, kSearchHeight, 18, focused ? u.t.accent : u.t.rule, 1, focused ? .48f : .85f);
  c.Icon(0xE721, x + 11, y, 36, kSearchHeight, 19, u.t.sub);
  if (hot) c.Box(arrow, y + 8, 42, 42, 13, u.t.button);
  c.Icon(0xE72A, arrow, y + 8, 42, 42, 18, hot ? 0xFFFFFF : u.t.accent);
}

void DrawLinks(Controls& u, const HomeLayout& layout, const std::vector<Link>& links, bool dark) {
  const int width = layout.tileWidth, height = layout.tileHeight;
  if (width < 36) return;
  const int count = static_cast<int>(links.size());
  for (int i = 0; i < count; ++i) {
    const int row = i / layout.columns, col = i % layout.columns;
    const int columns = std::min(layout.columns, count - row * layout.columns);
    const int start = layout.center - (columns * (width + layout.gap) - layout.gap) / 2;
    const int x = start + col * (width + layout.gap), y = layout.tileTop + row * (height + layout.gap);
    const auto& site = links[i];
    const bool hot =
        u.HitArea(x, y, width, height, Action::QuickLink, i, site.title + L" · Right-click to customize");
    if (!u.c.Damaged(x - 1, y - 1, width + 2, height + 4)) continue;
    u.c.Box(x, y + 2, width, height, 14, 0x160E22, .06f);
    u.c.Box(x, y, width, height, 14, u.t.field, hot ? 1.f : .91f);
    u.c.Border(x, y, width, height, 14, hot ? u.t.accent : u.t.rule, 1, hot ? .87f : .52f);
    u.c.Site(site, x + width / 2, y + height / 2 - (layout.labels ? 9 : 0), dark);
    if (layout.labels) {
      u.c.TextAt(site.title, x + 4, y + height - 25, width - 8, 20, 12, u.t.text, 500, 1);
    }
  }
}
}  // namespace

RECT Browser::HomeSearchRect() const {
  const int links = prefs_.Get(Pref::QuickLinks) ? static_cast<int>(quick_.size()) : 0;
  return HomeLayout(left_, top_, width_ - pane_, height_, links, prefs_).search;
}

void Browser::PaintHome(Controls& u) {
  const int links = prefs_.Get(Pref::QuickLinks) ? static_cast<int>(quick_.size()) : 0;
  const HomeLayout layout(left_, top_, width_ - pane_, height_, links, prefs_);
  const int width = layout.width, height = layout.height;
  if (!width || !height) return;
  auto& c = u.c;
  const int wallpaper = prefs_.Get(Pref::Wallpaper);
  // A partial paint still rebuilds every hit area. Only rasterize affected controls.
  if (c.Damaged(left_, top_, width, height)) {
    if (wallpaper == 2)
      c.Hills(left_, top_, width, height, dark_, prefs_.Get(Pref::Accent));
    else if (wallpaper == 1)
      c.Waves(left_, top_, width, height, dark_);
    else {
      c.wallpaper.Reset();
      c.Box(left_, top_, width, height, 12, u.t.bg);
    }
    c.Border(left_ + .5f, top_ + .5f, width - 1, height - 1, 12, u.t.text, 1, .08f);
  }
  if (layout.search.right - layout.search.left < 146 || height < kSearchHeight) return;
  DrawTime(u, layout, prefs_.Get(Pref::Clock));
  DrawSearch(u, layout.search, GetFocus() == search_);
  if (links) DrawLinks(u, layout, quick_, dark_);
  const bool roomBelow = layout.bottom + 52 <= top_ + height;
  if (roomBelow || (width >= 275 && layout.search.top >= top_ + 52)) {
    const int x = left_ + width - 48, y = roomBelow ? top_ + height - 48 : top_ + 10;
    const bool hot =
        u.HitArea(x, y, 36, 36, Action::Settings, static_cast<int>(Group::Home), L"Customize new tab");
    if (!c.Damaged(x, y, 36, 36)) return;
    const bool onHills = wallpaper == 2 && roomBelow;
    c.Box(x, y, 36, 36, 11, onHills ? 0xFFFFFF : u.t.bg, onHills ? (hot ? .25f : .06f) : .87f);
    c.Icon(0xE9E9, x, y, 36, 36, 17, onHills ? 0xFFFFFF : (hot ? u.t.accent : u.t.text));
  }
}
}  // namespace blood
