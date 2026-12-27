#pragma once

#include <array>
#include <map>
#include <string>
#include <vector>

#include "storage.h"

namespace blood {

inline constexpr int kSidebarMin = 184;
inline constexpr int kSidebarMax = 400;
inline constexpr int kSplitMin = 25;
inline constexpr int kSplitMax = 75;

enum class Group {
  Appearance,
  Tabs,
  Home,
  Search,
  Privacy,
  Performance,
  Downloads,
  Accessibility,
  Shortcuts,
  Reset,
  Count
};

enum class Pref {
  Theme,
  Accent,
  Horizontal,
  Collapsed,
  SidebarWidth,
  Density,
  FavoritesBar,
  HomeButton,
  BookmarkButton,
  ShieldButton,
  SplitButton,
  DownloadButton,
  HistoryButton,
  PerformanceButton,
  Tiles,
  NewTabPosition,
  AfterClose,
  ConfirmClose,
  SplitDirection,
  SplitRatio,
  Workspace0,
  Workspace1,
  Workspace2,
  Startup,
  HomeUrl,
  Wallpaper,
  Clock,
  Date,
  QuickLinks,
  QuickLabels,
  Quick0,
  Quick1,
  Quick2,
  Quick3,
  Quick4,
  Quick5,
  Engine,
  Suggestions,
  SuggestHistory,
  SuggestBookmarks,
  SuggestTabs,
  SearchShortcuts,
  History,
  Shield,
  Camera,
  Microphone,
  Images,
  Javascript,
  ClearHistory,
  ClearCookies,
  ClearCache,
  Sleep,
  KeepAwake,
  Prepare,
  SleepIndicator,
  Activity,
  DownloadFolder,
  AskDownload,
  ShowDownloads,
  PageZoom,
  FontSize,
  MinFont,
  Language,
  Scale,
  ReduceMotion,
  EdgeKeys,
  ShortcutGuide,
  ResetAppearance,
  ResetAll,
  Count
};

enum class Control { Toggle, Choice, Theme, Accent, Text, Address, Hosts, Folder, Command };

struct Choice {
  int number;
  std::wstring label;
};

struct Setting {
  Pref id;
  Group group;
  Control type;
  const wchar_t* key;
  const wchar_t* label;
  const wchar_t* description;
  int initial = 0;
  std::vector<Choice> choices;
  std::wstring placeholder;
};

bool IsPlainText(const std::wstring& value);
const std::vector<Setting>& Catalog();
const Setting& Describe(Pref id);
const wchar_t* SectionName(Group group);
Pref WorkspacePref(int index);
Pref QuickPref(int index);
using PreferenceBatch = std::vector<std::pair<Pref, std::wstring>>;

class Preferences {
 public:
  bool Load(Storage& store);
  int Get(Pref id) const { return numbers_[static_cast<size_t>(id)]; }
  const std::wstring& TextFor(Pref id) const { return values_[static_cast<size_t>(id)]; }
  std::wstring Display(Pref id) const;
  std::wstring Save(Storage& store, const PreferenceBatch& changes);
  std::wstring Reset(Storage& store, bool appearanceOnly);

 private:
  std::wstring Assign(const Setting& item, std::wstring value);
  std::array<int, static_cast<size_t>(Pref::Count)> numbers_{};
  std::array<std::wstring, static_cast<size_t>(Pref::Count)> values_{};
};

}  // namespace blood
