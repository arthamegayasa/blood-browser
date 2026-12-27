#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <memory>
#include <set>
#include <functional>
#include <string>
#include <vector>

#include "include/cef_app.h"
#include "include/cef_client.h"
#include "include/cef_parser.h"
#include "include/views/cef_browser_view.h"
#include "include/views/cef_window.h"
#include "storage.h"
#include "preferences.h"

namespace blood {
using Text = std::wstring;
using Web = CefRefPtr<CefBrowser>;

constexpr UINT kCommand = WM_APP + 1;
constexpr UINT kClosed = WM_APP + 2;
constexpr UINT kNewPage = WM_APP + 3;
constexpr UINT kFinalize = WM_APP + 4;
constexpr UINT kDataCleared = WM_APP + 5;
constexpr UINT kIconReady = WM_APP + 6;
constexpr UINT kContinueLaunch = WM_APP + 7;
constexpr UINT kAttachFirst = WM_APP + 8;
constexpr UINT kPulse = 101, kSave = 102, kNotice = 103, kDrain = 104, kPrepare = 105;
constexpr int kMaxTabs = 500;
constexpr int kSpare = -1;
constexpr int kLastWorkspace = static_cast<int>(Pref::Workspace2) - static_cast<int>(Pref::Workspace0);
enum class TabChoice : uint32_t { Next, Previous, AfterClose, FirstInWorkspace, PreviousAfterClose };

struct Launch {
  std::filesystem::path profile;
  std::vector<Text> urls;
  int width = 1320, height = 860;
};

enum class Panel { None, Tabs, Bookmarks, History, Downloads, Settings, Performance, Commands };
enum class Action {
  None,
  NewTab,
  CloseTab,
  Reopen,
  Next,
  Prev,
  Activate,
  Duplicate,
  Pin,
  Mute,
  Workspace,
  WorkMenu,
  ToggleSidebar,
  Tabs,
  Bookmarks,
  History,
  Downloads,
  Settings,
  Performance,
  Commands,
  ClosePanel,
  SelectRow,
  DeleteRow,
  ClearHistory,
  Back,
  Forward,
  Reload,
  ReloadHard,
  Stop,
  Home,
  Address,
  Search,
  FocusSearch,
  SiteInfo,
  Bookmark,
  Menu,
  Find,
  FindNext,
  FindPrev,
  ZoomIn,
  ZoomOut,
  ZoomReset,
  Print,
  Split,
  Fullscreen,
  Escape,
  Sleep,
  WakeAll,
  LoadWaiting,
  ToggleBlock,
  SwitchLayout,
  QuickLink,
  EditQuickLink,
  CopyURL,
  Minimize,
  Maximize,
  Exit,
  MoreTabs,
  SendToSpace,
  CancelDownload,
  OpenFolder,
  Retry,
  ScrollTabs,
  ScrollPanel,
  ScrollSettings,
  ShowFavorites,
  FavoriteLink,
  ToggleGroup,
  NameGroup,
  JoinGroup,
  Ungroup,
  MoveEarlier,
  MoveLater,
  SetSection,
  SetPreference,
  SelectTheme,
  SelectAccent,
  ResizeRail,
  ResizeSplit
};

struct Shield {
  std::atomic_bool enabled{false};
  std::atomic_int blocked{0};
};

struct SiteIcon {
  Text url;
  int width = 0, height = 0;
  std::vector<uint8_t> pixels;
};

struct MediaProbe {
  int player = 0, audio = 0, document = 0;
  bool safe = true;
  bool Pending() const { return player || audio || document; }
};

struct Tab {
  int id;
  SessionTab page;
  Web web;
  CefRefPtr<CefBrowserView> view;
  CefRefPtr<CefRegistration> observer;
  std::shared_ptr<SiteIcon> icon;
  double progress = 0, defaultZoom = 0;
  bool zoomApplied = false, keepAwake = false;
  // CEF's loading state includes child frames. The toolbar follows main-frame navigation.
  bool creating = false, loading = false, navigating = false, committed = false;
  // An explicit launch occupies a slot until its top-level document commits.
  bool awaitingCommit = false;
  bool back = false, forward = false;
  bool capturing = false, frozen = false, muted = false;
  MediaProbe probe;
  int transition = 0;
  bool wantFrozen = false, requestedFrozen = false;
  bool closing = false, attachment = false;
  ULONGLONG idleSince = 0;
  Text error;
  explicit Tab(int key, SessionTab record) : id(key), page(std::move(record)) {}
};

struct Download {
  uint32_t id = 0;
  int tab = 0;
  Text name, path;
  int percent = 0;
  bool running = false, complete = false;
  CefRefPtr<CefDownloadItemCallback> control;
};

struct Row {
  Text label, sub;
  Action action;
  int value = 0;
  int historyIndex = -1;

  // Link rows display the full, unmodified destination as their subtitle.
  const Text& DestinationUrl() const { return sub; }
};

using RankedRows = std::array<std::vector<Row>, 4>;

struct AddressMatches {
  HWND list = nullptr;
  std::vector<Row> results;
  std::vector<Link> bookmarks, history;
  int selected = -1, hovered = -1;
  bool cached = false;
};

struct Hit {
  RECT rect;
  Action action;
  int param = 0;
  Text tip;
};

// Negative row IDs represent a group heading. Zero never identifies a tab.
struct TabStrip {
  std::vector<int> pins, rows;
  std::set<std::pair<int, Text>> folded;
  int rowHeight = 38, start = 0, label = 0, tileColumns = 4;
  bool compact = false, narrow = false, expandNarrow = false;
  int maxWidth = kSidebarMax;
};

struct Toolbar {
  int start = 0, end = 0, favoriteY = 0;
  bool home = false, favorites = false;
  std::vector<Action> tools;
};

struct SettingsView {
  Group group = Group::Appearance;
  std::vector<Pref> items;
  int left = 0, x = 0, width = 0, offset = 0, selected = 0;
  int top = 0, navTop = 0, navStep = 0, contentHeight = 0;
  Text query;
  bool keyboard = false, nav = false;
};

int ItemHeight(Pref id, int width);

struct ScrollTrack {
  int x, top, height, total, visible;
  int& offset;
  int Thumb() const;
  int Position() const;
};

inline bool IsTrack(Action action) {
  return action == Action::ScrollTabs || action == Action::ScrollPanel || action == Action::ScrollSettings;
}

struct Drag {
  Action kind = Action::None;
  int id = 0, value = 0;
  POINT origin{};
  bool moved = false;
};

struct Canvas;
struct Controls;
struct CanvasDeleter {
  void operator()(Canvas*) const;
};
Text Resolve(const Text& input, int engine, bool shortcuts = true);
bool WebUrl(const Text& url);
Text Host(const Text& url);
Text Origin(const Text& url);
bool Secure(const Web& web);
Text ReadEdit(HWND edit);
Text DisplayName(const SessionTab& page);
std::vector<Row>* MatchBucket(RankedRows& buckets, const std::string& query, const std::string& title,
                              const std::string& url);

class Browser {
 public:
  Browser() = default;
  Browser(const Browser&) = delete;
  Browser& operator=(const Browser&) = delete;
  int Start(HINSTANCE instance, const Launch& launch);
  void Relaunch(const std::vector<Text>& urls);
  void Redraw();
  void RedrawPanel();
  void RedrawTab(int id);
  void RedrawProgress();
  void Layout();
  void Notify(const Text& msg);
  void ShowStatus(const Text& message);
  bool Foreground(int id) const {
    return active_ == id && panel_ != Panel::Settings && !shuttingDown_ && !IsIconic(window_);
  }
  void SaveSoon();
  void Schedule(Action action, int param = 0);
  void QueueURL(const Text& url, bool background);
  Tab* Get(int id);
  Tab* Active() { return Get(active_); }
  bool Visible(int id) const { return panel_ != Panel::Settings && (active_ == id || split_ == id); }
  bool Keys(int key, bool ctrl, bool shift, bool alt);
  void Loaded(int id);
  void ReleaseStartupSlot(Tab& tab);
  void AddressChanged(int id, const Text& url);
  void TitleChanged(int id, const Text& title);
  void Focused(int id);
  void FullscreenChanged(int id, bool on);
  void UpdateDownload(int id, CefRefPtr<CefDownloadItem> item, CefRefPtr<CefDownloadItemCallback> callback,
                      const Text& savedPath = {});
  void Closed(int id);
  void CancelExit(int id);
  HWND window() const { return window_; }
  const Preferences& prefs() const { return prefs_; }
  void ShowDownloads();
  std::shared_ptr<Shield> shield = std::make_shared<Shield>();
  void MediaResult(int id, bool safe);
  bool Typing() const { return editing_ || finding_ || panel_ != Panel::None; }
  void FindResult(int id, int active, int count);

 private:
  static LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
  LRESULT Message(UINT msg, WPARAM wp, LPARAM lp);
  void Paint(HDC print = nullptr);
  void PaintHome(Controls& u);
  void RefreshPagePreferences();
  void ResetPageZoom(Tab& tab);
  void ApplyPreferences(bool initial, bool pageChanges);
  void UpdateSystemTheme();
  bool Change(Pref id, int number);
  bool SavePreferences(const PreferenceBatch& changes);
  void PaintToolbar(Controls& u);
  void PaintTabs(Controls& u);
  void PaintSettings(Controls& u);
  void LayoutSettings();
  void SettingsRows();
  void SelectSetting(Pref id, int step = 0);
  void SettingsSection(Group section);
  bool SettingsKey(int key, bool ctrl, bool shift);
  void RevealSetting();
  void ClearWebData(Pref id);
  void EditPreference(Pref id);
  void ResetPreferences(bool appearance);
  void ShowShortcuts();
  void LayoutStrip();
  void LayoutToolbar();
  int Divider() const;
  using TabList = std::vector<std::unique_ptr<Tab>>;
  TabList::iterator GroupEnd(int workspace, const Text& group, TabList::iterator fallback);
  void OrderPins();
  void MoveToWorkspace(Tab& tab, int workspace);
  void MoveTab(int id, int target, bool after);
  void GroupTab(int id, const Text& group);
  void NameGroup(int id);
  void EditText(const Text& title, const Text& label, const Text& initial, int length,
                const std::function<Text(const Text&)>& submit);
  static LRESULT CALLBACK SuggestionProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
  void UpdateSuggestions();
  void PlaceSuggestions();
  void DismissSuggestions();
  void ChooseSuggestion(int index);
  bool SuggestionKey(int key);
  bool DragMove(POINT pt, bool finish);
  Text WorkspaceName(int index) const;
  Text Binding(Action cmd) const;
  void Menu(Action action, int id = 0);
  void SetPanel(Panel mode);
  void BuildRows();
  const Row& PanelRow(int index);
  void OpenRow(int index);
  void SelectAction(Action action, int param = 0);
  void EditAddress(bool focus = false);
  void SetFind(bool show);
  void Find(bool forward);
  void Scroll(int delta);
  ScrollTrack Track(Action action);
  void PaintTrack(Controls& u, Action action);
  void DragTrack(int y);
  void FocusPage();
  void ResizeFonts();
  void Tooltip(bool show);
  void ToggleFullscreen();
  void Bookmark();
  void StartTabs(const Launch& launch);
  std::vector<int> WaitingTabs() const;
  void ScheduleStartup();
  void QueueStartupBatch();
  void DrainStartup();
  void PrepareRenderer();
  bool Save();
  void Tick();
  int Add(SessionTab record, bool select, bool load = true);
  void Load(Tab& tab);
  size_t PageSlot(int id) const;
  bool CreatePage(Tab& tab, CefRefPtr<CefClient> client, const CefBrowserSettings& settings);
  void LayoutPages();
  void ReleasePage(Tab& tab);
  void CloseSurfaces();
  void Navigate(const Text& destination);
  void Go(HWND input);
  Tab* SelectTab(int id);
  void Activate(int id);
  void SwitchSpace(int space);
  int Choose(int from, int space, TabChoice action) const;
  void RequestClose(int id);
  void Remove(int id);
  void Exit();
  void ContinueExit();
  void Freeze(Tab& tab);
  uint32_t SleepProtection(const Tab& tab) const;
  void Resume(Tab& tab);
  void SetCaption();
  void PositionTabs();
  bool Downloading(int id = 0) const;
  int Index(int id) const;
  int Workspace() const;
  RECT PageRect(int id) const;
  RECT HomeSearchRect() const;
  int Px(int dip) const { return MulDiv(dip, dpi_, 96); }
  int Dip(int px) const { return MulDiv(px, 96, dpi_); }
  const Hit* HitTest(POINT p) const;

  Storage store_;
  Preferences prefs_;
  int appliedZoom_ = 100;
  int systemDpi_ = 96;
  bool reducedMotion_ = false;
  SettingsView settings_;
  TabStrip strip_;
  Toolbar toolbar_;
  Drag drag_;
  AddressMatches matches_;
  HWND window_ = nullptr, address_ = nullptr, search_ = nullptr, filter_ = nullptr, find_ = nullptr;
  HWND tooltip_ = nullptr, status_ = nullptr;
  Text tooltipText_;
  HFONT font_ = nullptr, searchFont_ = nullptr;
  HBRUSH editBrush_ = nullptr, searchBrush_ = nullptr;
  int width_ = 1280, height_ = 800, dpi_ = 96;
  bool horizontal_ = false, dark_ = true;
  bool restoring_ = true, sessionReadable_ = true, fullscreen_ = false, finding_ = false;
  bool shuttingDown_ = false, changingEdit_ = false, editing_ = false;
  bool tabBookmarked_ = false, firstPage_ = true;
  int engine_ = 0, sleepMode_ = 1, active_ = 0, split_ = 0, nextId_ = 0;
  int tabOffset_ = 0, panelOffset_ = 0, selected_ = 0, hover_ = -1;
  int left_ = 0, top_ = 0, barY_ = 0, pane_ = 0;
  int visibleRows_ = 0, visibleTabs_ = 0;
  int minute_ = -1;
  POINT mouse_{-1, -1};
  RECT hoverRect_{};
  WINDOWPLACEMENT previous_{};
  Panel panel_ = Panel::None;
  Text notice_, lastQuery_, findCount_;
  struct Surface {
    CefRefPtr<CefWindow> window;
    CefRefPtr<CefBrowserView> shown;
    bool Ensure(HWND parent, const RECT& area);
    void Show(bool preserveFocus);
  };
  std::array<Surface, 2> surfaces_;
  TabList tabs_;
  std::unique_ptr<Tab> spare_;
  std::shared_ptr<int> spareKey_;
  std::vector<Download> downloads_;
  std::vector<Link> favorites_, quick_;
  std::vector<SearchLink> history_;
  ULONGLONG launchTime_ = 0, saveDue_ = 0, lastLaunchPaint_ = 0;
  int firstToAttach_ = 0;
  bool batchQueued_ = false;
  std::deque<int> startup_;
  std::deque<SessionTab> undo_;
  std::deque<std::pair<Text, bool>> queued_;
  std::vector<Row> rows_;
  std::vector<Hit> hits_;
  std::unique_ptr<Canvas, CanvasDeleter> canvas_, matchCanvas_;
};

CefRefPtr<CefClient> MakeClient(Browser& owner, std::shared_ptr<int> key);
void SetLifecycle(Tab& tab, bool frozen);
void ProbeMedia(Browser& owner, Tab& tab);
}  // namespace blood
