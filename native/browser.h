#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "include/cef_app.h"
#include "include/cef_client.h"
#include "include/cef_parser.h"
#include "storage.h"

namespace blood {
using Text = std::wstring;
using Web = CefRefPtr<CefBrowser>;

constexpr UINT kCommand = WM_APP + 1;
constexpr UINT kClosed = WM_APP + 2;
constexpr UINT kNewPage = WM_APP + 3;
constexpr UINT kFinalize = WM_APP + 4;
constexpr UINT kPulse = 101, kSave = 102, kNotice = 103, kDrain = 104, kPrepare = 105;
constexpr int kMaxTabs = 500;
constexpr int kSpare = -1;
constexpr std::array kWorkspaces{L"Personal", L"Focus", L"Research"};
constexpr int kLastWorkspace = static_cast<int>(kWorkspaces.size()) - 1;
enum class TabChoice : uint32_t { Next, Previous, AfterClose, FirstInWorkspace };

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
  ClearData,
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
  ToggleSleep,
  ToggleRestore,
  ToggleBlock,
  CycleEngine,
  ToggleTheme,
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
  ScrollUp,
  ScrollDown,
  ToggleArtwork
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
  CefRefPtr<CefRegistration> observer;
  std::shared_ptr<SiteIcon> icon;
  double progress = 0;
  // CEF's loading state includes child frames. The toolbar follows main-frame navigation.
  bool creating = false, loading = false, navigating = false, committed = false;
  bool back = false, forward = false;
  bool capturing = false, frozen = false, muted = false;
  MediaProbe probe;
  int transition = 0;
  bool wantFrozen = false, requestedFrozen = false;
  bool closing = false, attachment = false;
  ULONGLONG idleSince = 0;
  Text error;
  explicit Tab(int key, SessionTab record) : id(key), page(std::move(record)) {}
  HWND Handle() const { return web ? web->GetHost()->GetWindowHandle() : nullptr; }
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
  Text url;
};

struct Hit {
  RECT rect;
  Action action;
  int param = 0;
  Text tip;
};

struct Canvas;
struct CanvasDeleter {
  void operator()(Canvas*) const;
};
Text Resolve(const Text& input, int engine);
bool WebUrl(const Text& url);
Text Host(const Text& url);
Text Origin(const Text& url);
bool Secure(const Web& web);
Text ReadEdit(HWND edit);
Text DisplayName(const SessionTab& page);
int Rank(const Text& query, const Link& link);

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
  void LayoutPage(Tab& tab);
  void Notify(const Text& msg);
  void ShowStatus(const Text& message);
  bool Foreground(int id) const { return active_ == id && !shuttingDown_ && !IsIconic(window_); }
  void SaveSoon();
  void Schedule(Action action, int param = 0);
  void QueueURL(const Text& url, bool background);
  Tab* Get(int id);
  Tab* Active() { return Get(active_); }
  bool Visible(int id) const { return active_ == id || split_ == id; }
  bool Keys(int key, bool ctrl, bool shift, bool alt);
  void Loaded(int id);
  void AddressChanged(int id, const Text& url);
  void TitleChanged(int id, const Text& title);
  void Focused(int id);
  void FullscreenChanged(int id, bool on);
  void UpdateDownload(int id, CefRefPtr<CefDownloadItem> item, CefRefPtr<CefDownloadItemCallback> callback);
  void Closed(int id);
  void CancelExit(int id);
  HWND window() const { return window_; }
  std::shared_ptr<Shield> shield = std::make_shared<Shield>();
  void MediaResult(int id, bool safe);
  bool Typing() const { return editing_ || finding_ || panel_ != Panel::None; }
  void FindResult(int id, int active, int count);

 private:
  static LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
  LRESULT Message(UINT msg, WPARAM wp, LPARAM lp);
  void Paint(HDC print = nullptr);
  void Menu(Action action, int id = 0);
  void SetPanel(Panel mode);
  void BuildRows();
  void OpenRow(int index);
  void SelectAction(Action action, int param = 0);
  void SettingsChanged();
  void EditAddress(bool focus = false);
  void SetFind(bool show);
  void Find(bool forward);
  void Scroll(int delta);
  void FocusPage();
  void ResizeFonts();
  void Tooltip(bool show);
  void ToggleFullscreen();
  void Bookmark();
  void StartTabs(const Launch& launch);
  void ScheduleStartup();
  void DrainStartup();
  void PrepareRenderer();
  bool Save();
  void Tick();
  int Add(SessionTab record, bool select, bool load = true);
  void Load(Tab& tab);
  void Navigate(const Text& destination);
  void Go(HWND input);
  void Activate(int id, bool focus = true);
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
  Text EngineName() const;

  Storage store_;
  HWND window_ = nullptr, address_ = nullptr, search_ = nullptr, filter_ = nullptr, find_ = nullptr;
  HWND tooltip_ = nullptr, status_ = nullptr;
  Text tooltipText_;
  HFONT font_ = nullptr, searchFont_ = nullptr;
  HBRUSH editBrush_ = nullptr, searchBrush_ = nullptr;
  int width_ = 1280, height_ = 800, dpi_ = 96;
  bool horizontal_ = false, dark_ = true, artwork_ = true;
  bool restoring_ = true, sessionReadable_ = true, fullscreen_ = false, finding_ = false;
  bool shuttingDown_ = false, dirty_ = false, changingEdit_ = false, editing_ = false;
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
  std::vector<std::unique_ptr<Tab>> tabs_;
  std::unique_ptr<Tab> spare_;
  std::shared_ptr<int> spareKey_;
  std::vector<Download> downloads_;
  std::vector<Link> favorites_, history_, quick_;
  ULONGLONG launchTime_ = 0;
  std::deque<int> startup_;
  std::deque<SessionTab> undo_;
  std::deque<std::pair<Text, bool>> queued_;
  std::vector<Row> rows_;
  std::vector<Hit> hits_;
  std::unique_ptr<Canvas, CanvasDeleter> canvas_;
};

CefRefPtr<CefClient> MakeClient(Browser& owner, std::shared_ptr<int> key);
void SetLifecycle(Tab& tab, bool frozen);
void ProbeMedia(Browser& owner, Tab& tab);
}  // namespace blood
