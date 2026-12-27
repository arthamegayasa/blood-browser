#include "browser.h"

#include <shellapi.h>

#include <cmath>

#include "include/cef_cookie.h"

namespace blood {
using A = Action;
using P = Panel;

Text Browser::EngineName() const { return std::array<Text, 3>{L"DuckDuckGo", L"Google", L"Bing"}[engine_]; }

void Browser::Schedule(A action, int param) {
  PostMessageW(window_, kCommand, static_cast<WPARAM>(action), param);
}

bool Browser::Keys(int key, bool ctrl, bool shift, bool alt) {
  A cmd = A::None;
  if (alt && !ctrl) {
    if (key == VK_LEFT) cmd = A::Back;
    if (key == VK_RIGHT) cmd = A::Forward;
    if (key == VK_HOME) cmd = A::Home;
    if (key == 'D') cmd = A::Address;
  } else if (ctrl && !alt) {
    switch (key) {
      case 'L':
        cmd = A::Address;
        break;
      case 'T':
        cmd = shift ? A::Reopen : A::NewTab;
        break;
      case 'W':
        cmd = A::CloseTab;
        break;
      case 'K':
        cmd = A::Commands;
        break;
      case 'E':
        cmd = A::Tabs;
        break;
      case 'A':
        if (shift) cmd = A::Tabs;
        break;
      case 'R':
        cmd = shift ? A::ReloadHard : A::Reload;
        break;
      case 'F':
        cmd = A::Find;
        break;
      case 'D':
        cmd = A::Bookmark;
        break;
      case 'B':
        cmd = shift ? A::ToggleSidebar : A::Bookmarks;
        break;
      case 'H':
        cmd = A::History;
        break;
      case 'J':
        cmd = A::Downloads;
        break;
      case 'P':
        cmd = A::Print;
        break;
      case 'M':
        cmd = A::Mute;
        break;
      case VK_OEM_COMMA:
        cmd = A::Settings;
        break;
      case VK_OEM_PLUS:
      case VK_ADD:
        cmd = A::ZoomIn;
        break;
      case VK_OEM_MINUS:
      case VK_SUBTRACT:
        cmd = A::ZoomOut;
        break;
      case '0':
      case VK_NUMPAD0:
        cmd = A::ZoomReset;
        break;
      case VK_TAB:
        cmd = shift ? A::Prev : A::Next;
        break;
      case VK_NEXT:
        cmd = A::Next;
        break;
      case VK_PRIOR:
        cmd = A::Prev;
        break;
      case VK_OEM_5:
        cmd = A::Split;
        break;
      default:
        if (key >= '1' && key <= '9') {
          std::vector<int> current;
          for (auto& t : tabs_)
            if (t->page.workspace == Workspace()) current.push_back(t->id);
          int i = key == '9' ? static_cast<int>(current.size()) - 1 : key - '1';
          if (i >= 0 && i < static_cast<int>(current.size())) Schedule(A::Activate, current[i]);
          return true;
        }
    }
  } else if (!alt) {
    if (key == VK_F5) cmd = shift ? A::ReloadHard : A::Reload;
    if (key == VK_F11) cmd = A::Fullscreen;
    if (key == VK_F3) cmd = shift ? A::FindPrev : A::FindNext;
    if (key == VK_ESCAPE && (Typing() || fullscreen_ || (Active() && Active()->loading))) cmd = A::Escape;
  }
  if (cmd == A::None) return false;
  Schedule(cmd);
  return true;
}

void Browser::Bookmark() {
  auto t = Active();
  if (!t || t->page.url.empty()) {
    SetPanel(P::Bookmarks);
    return;
  }
  auto& page = t->page;
  bool add = !store_.IsBookmarked(page.url);
  if (!store_.SetBookmark({page.url, DisplayName(page)}, add)) {
    Notify(L"Bookmark could not be saved");
    return;
  }
  tabBookmarked_ = add;
  favorites_ = store_.Bookmarks();
  Notify(add ? L"Bookmark saved" : L"Bookmark removed");
  if (panel_ == P::Bookmarks) BuildRows();
}

void Browser::SetFind(bool show) {
  auto t = Active();
  if (show && (!t || !t->web)) return;
  if (show) panel_ = P::None;
  finding_ = show;
  if (!show && t && t->web) t->web->GetHost()->StopFinding(true);
  Layout();
  if (show) {
    SetFocus(find_);
    SendMessageW(find_, EM_SETSEL, 0, -1);
    Find(true);
  } else
    FocusPage();
}

void Browser::Find(bool forward) {
  auto t = Active();
  if (!t || !t->web) return;
  const auto query = ReadEdit(find_);
  findCount_.clear();
  if (query.empty())
    t->web->GetHost()->StopFinding(true);
  else
    t->web->GetHost()->Find(query, forward, false, query == lastQuery_);
  lastQuery_ = query;
  Redraw();
}

void Browser::FindResult(int id, int active, int count) {
  if (finding_ && active_ == id) {
    findCount_ = std::to_wstring(std::max(0, active)) + L" / " + std::to_wstring(std::max(0, count));
    Redraw();
  }
}

void Browser::UpdateDownload(int id, CefRefPtr<CefDownloadItem> item,
                             CefRefPtr<CefDownloadItemCallback> callback) {
  if (shuttingDown_ || !item->IsValid()) return;
  auto it =
      std::find_if(downloads_.begin(), downloads_.end(), [&](auto& d) { return d.id == item->GetId(); });
  if (it == downloads_.end()) {
    it = downloads_.insert(downloads_.begin(), Download{});
    it->id = item->GetId();
    it->tab = id;
  }
  it->path = item->GetFullPath().ToWString();
  it->name = it->path.empty() ? item->GetSuggestedFileName().ToWString()
                              : std::filesystem::path(it->path).filename().wstring();
  it->running = item->IsInProgress();
  it->percent = item->GetPercentComplete();
  it->complete = item->IsComplete();
  it->control = it->running ? callback : nullptr;
  if (it->complete) Notify(L"Download complete");
  if (panel_ == P::Downloads) BuildRows();
  Redraw();
}

bool Browser::Downloading(int id) const {
  for (auto& d : downloads_)
    if (d.running && (!id || d.tab == id)) return true;
  return false;
}

void Browser::SetPanel(P mode) {
  if (finding_) SetFind(false);
  if (panel_ == mode) mode = P::None;
  panel_ = mode;
  selected_ = panelOffset_ = 0;
  changingEdit_ = true;
  SetWindowTextW(filter_, L"");
  changingEdit_ = false;
  if (mode == P::Bookmarks || mode == P::Commands) favorites_ = store_.Bookmarks();
  if (mode == P::History || mode == P::Commands) history_ = store_.History(5000);
  BuildRows();
  Layout();
  if (mode == P::None)
    FocusPage();
  else
    SetFocus(IsWindowVisible(filter_) ? filter_ : window_);
}

void Browser::BuildRows() {
  rows_.clear();
  if (panel_ == P::None) return;
  const Text q = ReadEdit(filter_);
  using Match = std::pair<int, Row>;
  std::vector<Match> items;
  auto add = [&](Text label, Text sub, A action, int value = 0, Text url = {}) {
    const int score = Rank(q, {sub, label});
    if (score) items.push_back({score, {std::move(label), std::move(sub), action, value, std::move(url)}});
  };
  if (panel_ == P::Commands) {
    add(L"New tab", L"Ctrl+T", A::NewTab);
    add(L"Reopen closed tab", L"Ctrl+Shift+T", A::Reopen);
    add(L"Split view", L"Ctrl+\\", A::Split);
    add(L"Search open tabs", L"Ctrl+E", A::Tabs);
    add(L"Bookmarks", L"Ctrl+B", A::Bookmarks);
    add(L"History", L"Ctrl+H", A::History);
    add(L"Downloads", L"Ctrl+J", A::Downloads);
    add(L"Performance", L"Manage sleeping tabs", A::Performance);
    add(L"Settings", L"Ctrl+,", A::Settings);
    add(L"Switch tab layout", L"Vertical or horizontal", A::SwitchLayout);
    add(L"Print page", L"Ctrl+P", A::Print);
  }
  if (panel_ == P::Tabs || panel_ == P::Commands || panel_ == P::Performance) {
    int awake = 0, sleeping = 0, deferred = 0;
    const auto start = items.size();
    for (const auto& t : tabs_) {
      Text sub;
      if (t->closing)
        sub = L"Closing";
      else if (t->page.url.empty())
        sub = L"New tab";
      else if (!t->error.empty())
        sub = L"Unable to load";
      else if (t->creating || t->loading)
        sub = L"Loading";
      else if (!t->web && std::find(startup_.begin(), startup_.end(), t->id) != startup_.end())
        sub = L"Queued";
      else if (!t->web) {
        sub = L"Deferred";
        ++deferred;
      } else if (t->frozen) {
        sub = L"Sleeping";
        ++sleeping;
      } else {
        sub = Visible(t->id) ? L"In view" : L"Awake";
        ++awake;
      }
      if (!t->page.url.empty()) sub += L"  ·  " + t->page.url;
      add(DisplayName(t->page), sub, A::Activate, t->id);
    }
    if (panel_ == P::Performance) {
      const auto summary = items.size();
      add(std::to_wstring(awake) + L" awake    " + std::to_wstring(sleeping) + L" sleeping",
          std::to_wstring(deferred) + L" tabs waiting to load", A::None);
      add(L"Sleep inactive tabs", L"Skip pins, media, captures and downloads", A::Sleep);
      add(L"Wake sleeping tabs", L"Keep deferred tabs unloaded", A::WakeAll);
      std::rotate(items.begin() + start, items.begin() + summary, items.end());
    }
  }
  if (panel_ == P::Bookmarks || panel_ == P::Commands)
    for (auto& l : favorites_) add(l.title, l.url, A::SelectRow, 0, l.url);
  if (panel_ == P::History || panel_ == P::Commands)
    for (auto& l : history_) add(l.title, l.url, A::SelectRow, 0, l.url);
  if (panel_ == P::Downloads) {
    for (size_t i = 0; i < downloads_.size(); ++i) {
      auto& d = downloads_[i];
      Text sub = d.complete  ? L"Show in folder"
                 : d.running ? (d.percent < 0 ? L"Downloading" : std::to_wstring(d.percent) + L"%") +
                                   Text(L" · Cancel")
                             : L"Stopped";
      add(d.name, sub,
          d.complete  ? A::OpenFolder
          : d.running ? A::CancelDownload
                      : A::None,
          static_cast<int>(i));
    }
  }
  if (panel_ == P::Settings) {
    add(L"Search engine", EngineName(), A::CycleEngine);
    add(L"Restore last session", restoring_ ? L"On · Load tabs as needed" : L"Off · Open a new tab",
        A::ToggleRestore);
    add(L"Memory saver",
        std::array<Text, 3>{L"Off", L"Balanced · 5 minutes", L"Early · 1 minute"}[sleepMode_],
        A::ToggleSleep);
    add(L"Tracker blocking",
        (shield->enabled ? L"On  ·  " : L"Off  ·  ") + std::to_wstring(shield->blocked.load()) +
            L" blocked this session",
        A::ToggleBlock);
    add(L"Tab layout", horizontal_ ? L"Horizontal" : L"Vertical", A::SwitchLayout);
    add(L"Appearance", dark_ ? L"Dark" : L"Light", A::ToggleTheme);
    add(L"New tab artwork", artwork_ ? L"On" : L"Off", A::ToggleArtwork);
    add(L"Clear browsing history", L"Keep bookmarks and open tabs", A::ClearHistory);
    add(L"Clear cookies and cache", L"Signs you out of websites", A::ClearData);
  }
  std::stable_sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.first < b.first; });
  for (auto& item : items) rows_.push_back(std::move(item.second));
  selected_ = std::clamp(selected_, 0, std::max(0, static_cast<int>(rows_.size()) - 1));
  panelOffset_ = std::clamp(panelOffset_, 0, std::max(0, static_cast<int>(rows_.size()) - visibleRows_));
}

void Browser::OpenRow(int index) {
  if (index < 0 || index >= static_cast<int>(rows_.size())) return;
  const Row row = rows_[index];
  if (row.action == A::None) return;
  if (!row.url.empty()) {
    if (WebUrl(row.url)) Add({row.url, row.label, false, Workspace()}, true);
    return;
  }
  if (panel_ == P::Commands) SetPanel(P::None);
  SelectAction(row.action, row.value);
}
}  // namespace blood

namespace blood {
namespace {
void CopyLink(HWND owner, const Text& value) {
  if (!OpenClipboard(owner)) return;
  const auto bytes = (value.size() + 1) * sizeof(wchar_t);
  auto handle = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (handle) {
    if (auto p = GlobalLock(handle)) {
      memcpy(p, value.c_str(), bytes);
      GlobalUnlock(handle);
      EmptyClipboard();
      if (!SetClipboardData(CF_UNICODETEXT, handle)) GlobalFree(handle);
    } else
      GlobalFree(handle);
  }
  CloseClipboard();
}
}  // namespace

void Browser::SettingsChanged() {
  if (panel_ == P::Settings || panel_ == P::Performance) BuildRows();
  Layout();
}

void Browser::SelectAction(A action, int param) {
  if (shuttingDown_) return;
  auto t = Active();
  if (!t) return;
  auto target = param && Get(param) ? Get(param) : t;
  auto web = t->web;
  auto host = web ? web->GetHost() : nullptr;
  const auto space = Workspace();
  auto setting = [&](const Text& key, int val) {
    if (!store_.SetSetting(key, std::to_wstring(val))) Notify(L"Could not save preference");
    SettingsChanged();
  };
  switch (action) {
    case A::NewTab:
      Add({{}, {}, false, space}, true);
      break;
    case A::Activate:
      Activate(param);
      break;
    case A::CloseTab:
      RequestClose(target->id);
      break;
    case A::Reopen:
      if (undo_.empty())
        Notify(L"No recently closed tabs");
      else if (Add(undo_.front(), true))
        undo_.pop_front();
      break;
    case A::Duplicate:
      Add({target->page.url, target->page.title, false, space}, true);
      break;
    case A::Pin:
      target->page.pinned = !target->page.pinned;
      if (target->page.pinned) Resume(*target);
      std::stable_partition(tabs_.begin(), tabs_.end(), [](const auto& x) { return x->page.pinned; });
      PositionTabs();
      if (split_) Layout();
      SaveSoon();
      Redraw();
      break;
    case A::Mute:
      if (target->web) {
        target->muted = !target->web->GetHost()->IsAudioMuted();
        target->web->GetHost()->SetAudioMuted(target->muted);
        Redraw();
      }
      break;
    case A::Next:
    case A::Prev:
      Activate(Choose(active_, space, action == A::Next ? TabChoice::Next : TabChoice::Previous));
      break;
    case A::Workspace:
      SwitchSpace(param);
      break;
    case A::SendToSpace:
      if (param >= 0 && param <= kLastWorkspace) {
        t->page.workspace = param;
        split_ = 0;
        Activate(t->id);
      }
      break;
    case A::ToggleSidebar:
    case A::SwitchLayout:
      horizontal_ = !horizontal_;
      setting(L"horizontal", horizontal_);
      PositionTabs();
      break;
    case A::Home:
      Add({{}, {}, false, space}, true);
      break;
    case A::ToggleTheme:
      dark_ = !dark_;
      ResizeFonts();
      setting(L"dark", dark_);
      break;
    case A::ToggleArtwork:
      artwork_ = !artwork_;
      setting(L"artwork", artwork_);
      break;
    case A::ToggleRestore:
      restoring_ = !restoring_;
      setting(L"restore", restoring_);
      Save();
      break;
    case A::ToggleBlock:
      shield->enabled = !shield->enabled;
      setting(L"shield", shield->enabled);
      Notify(shield->enabled ? L"Tracker filter on" : L"Tracker filter off");
      break;
    case A::ToggleSleep:
      sleepMode_ = (sleepMode_ + 1) % 3;
      if (!sleepMode_)
        for (auto& x : tabs_) Resume(*x);
      setting(L"sleep", sleepMode_);
      break;
    case A::CycleEngine:
      engine_ = (engine_ + 1) % 3;
      setting(L"engine", engine_);
      break;
    case A::Sleep:
      for (auto& x : tabs_) Freeze(*x);
      Notify(L"Checking inactive tabs for media…");
      break;
    case A::WakeAll:
      for (auto& x : tabs_) Resume(*x);
      SettingsChanged();
      break;
    case A::Address:
      EditAddress(true);
      break;
    case A::SiteInfo: {
      const auto origin = Origin(t->page.url);
      if (origin.empty()) break;
      Text detail = !t->error.empty() ? L"This page could not be loaded."
                    : t->loading      ? L"Waiting for navigation to finish."
                    : Secure(web)     ? L"Chromium reports a verified HTTPS connection."
                                      : L"An HTTPS connection without warnings could not be confirmed.";
      if (t->capturing) detail += L"\nThis tab currently has media access. Close the tab to end access.";
      MessageBoxW(window_, (origin + L"\n\n" + detail).c_str(), L"Site information",
                  MB_OK | MB_ICONINFORMATION);
      break;
    }
    case A::Search:
      Go(search_);
      break;
    case A::FocusSearch:
      SetFocus(search_);
      break;
    case A::QuickLink:
      if (param >= 0 && param < static_cast<int>(quick_.size())) Navigate(quick_[param].url);
      break;
    case A::EditQuickLink:
      if (param >= 0 && param < static_cast<int>(quick_.size())) {
        auto list = CreatePopupMenu();
        AppendMenuW(list, MF_STRING, 1, L"Restore default shortcut");
        for (size_t i = 0; i < std::min<size_t>(favorites_.size(), 15); ++i)
          AppendMenuW(list, MF_STRING, i + 2, favorites_[i].title.substr(0, 52).c_str());
        POINT point;
        GetCursorPos(&point);
        int choice =
            TrackPopupMenu(list, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window_, nullptr);
        DestroyMenu(list);
        if (choice > 0) {
          auto key = L"quick" + std::to_wstring(param);
          const auto url = choice == 1 ? L"" : favorites_.at(choice - 2).url;
          if (store_.SetSetting(key, url)) {
            if (!url.empty())
              quick_[param] = {url, Host(url)};
            else
              Notify(L"Default shortcut will return at next launch");
            Redraw();
          }
        }
      }
      break;
    case A::Bookmark:
      Bookmark();
      break;
    case A::CopyURL:
      if (!target->page.url.empty()) CopyLink(window_, target->page.url);
      break;
    case A::Tabs:
      SetPanel(P::Tabs);
      break;
    case A::History:
      SetPanel(P::History);
      break;
    case A::Bookmarks:
      SetPanel(P::Bookmarks);
      break;
    case A::Downloads:
      SetPanel(P::Downloads);
      break;
    case A::Settings:
      SetPanel(P::Settings);
      break;
    case A::Commands:
      SetPanel(P::Commands);
      break;
    case A::Performance:
      SetPanel(P::Performance);
      break;
    case A::ClosePanel:
      SetPanel(P::None);
      break;
    case A::SelectRow:
      OpenRow(param);
      break;
    case A::DeleteRow:
      if (param >= 0 && param < static_cast<int>(rows_.size())) {
        const auto& row = rows_[param];
        if (panel_ == P::Bookmarks && store_.SetBookmark({row.url, row.label}, false)) {
          favorites_ = store_.Bookmarks();
          tabBookmarked_ = store_.IsBookmarked(t->page.url);
          BuildRows();
          Redraw();
        } else if (panel_ == P::Tabs)
          RequestClose(row.value);
      }
      break;
    case A::ClearHistory:
      if (MessageBoxW(window_, L"Remove all browsing history? Your bookmarks and tabs will remain.",
                      L"Clear history", MB_YESNO | MB_DEFBUTTON2) == IDYES) {
        if (store_.ClearHistory()) {
          history_.clear();
          undo_.clear();
          Notify(L"Browsing history cleared");
          BuildRows();
        } else
          Notify(L"Could not clear history");
      }
      break;
    case A::ClearData:
      if (MessageBoxW(window_,
                      L"Clear cookies and HTTP cache? This may sign you out. Site storage will remain.",
                      L"Clear cookies and cache", MB_YESNO | MB_DEFBUTTON2) == IDYES) {
        CefCookieManager::GetGlobalManager(nullptr)->DeleteCookies("", "", nullptr);
        CefRequestContext::GetGlobalContext()->ClearHttpCache(nullptr);
        Notify(L"Cookie and cache cleanup requested");
      }
      break;
    case A::CancelDownload:
      if (param >= 0 && param < static_cast<int>(downloads_.size()) && downloads_[param].control)
        downloads_[param].control->Cancel();
      break;
    case A::OpenFolder:
      if (param >= 0 && param < static_cast<int>(downloads_.size()) && downloads_[param].complete) {
        auto folder = std::filesystem::path(downloads_[param].path).parent_path();
        if (folder.is_absolute())
          ShellExecuteW(window_, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      }
      break;
    case A::Find:
      SetFind(true);
      break;
    case A::FindNext:
    case A::FindPrev:
      if (finding_)
        Find(action == A::FindNext);
      else
        SetFind(true);
      break;
    case A::Back:
      if (web && web->CanGoBack()) web->GoBack();
      break;
    case A::Forward:
      if (web && web->CanGoForward()) web->GoForward();
      break;
    case A::Reload:
    case A::ReloadHard:
    case A::Retry:
      t->error.clear();
      if (!web)
        Load(*t);
      else if (action == A::ReloadHard)
        web->ReloadIgnoreCache();
      else
        web->Reload();
      Layout();
      break;
    case A::Stop:
      if (web) web->StopLoad();
      break;
    case A::Print:
      if (host) host->Print();
      break;
    case A::ZoomIn:
    case A::ZoomOut:
    case A::ZoomReset:
      if (host) {
        auto level = action == A::ZoomReset ? 0.0 : host->GetZoomLevel() + (action == A::ZoomIn ? 0.5 : -0.5);
        level = std::clamp(level, -5.0, 7.0);
        host->SetZoomLevel(level);
        Notify(L"Zoom " + std::to_wstring(std::lround(100 * std::pow(1.2, level))) + L"%");
      }
      break;
    case A::Split:
      if (split_) {
        split_ = 0;
        Layout();
        break;
      }
      if (t->page.url.empty()) {
        Notify(L"Open a page first");
        break;
      }
      if (target == t) {
        for (auto& item : tabs_)
          if (item->id != active_ && item->page.workspace == space && !item->page.url.empty()) {
            target = item.get();
            break;
          }
      }
      if (target == t || target->page.url.empty()) {
        Notify(L"Open a second page to compare");
        break;
      }
      split_ = target->id;
      Resume(*target);
      Layout();
      Load(*target);
      break;
    case A::Fullscreen:
      ToggleFullscreen();
      break;
    case A::Escape:
      if (finding_)
        SetFind(false);
      else if (panel_ != P::None)
        SetPanel(P::None);
      else if (editing_) {
        editing_ = false;
        EditAddress();
        FocusPage();
      } else if (fullscreen_)
        ToggleFullscreen();
      else if (web && t->loading)
        web->StopLoad();
      break;
    case A::Menu:
    case A::WorkMenu:
    case A::MoreTabs:
      Menu(action, param);
      break;
    case A::ScrollDown:
      Scroll(1);
      break;
    case A::ScrollUp:
      Scroll(-1);
      break;
    case A::Minimize:
      ShowWindow(window_, SW_MINIMIZE);
      break;
    case A::Maximize:
      ShowWindow(window_, IsZoomed(window_) ? SW_RESTORE : SW_MAXIMIZE);
      break;
    case A::Exit:
      Exit();
      break;
    default:
      break;
  }
}
}  // namespace blood
