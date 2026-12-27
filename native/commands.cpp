#include "browser.h"

#include <shellapi.h>

#include <cmath>

namespace blood {
using A = Action;
using P = Panel;

Text Browser::Binding(Action action) const {
  const bool edge = prefs_.Get(Pref::EdgeKeys) != 0;
  if (action == A::Commands) return edge ? L"Ctrl+Shift+P" : L"Ctrl+K";
  if (action == A::Bookmarks) return edge ? L"Ctrl+Shift+O" : L"Ctrl+B";
  if (action == A::Tabs) return edge ? L"Ctrl+Shift+A" : L"Ctrl+E";
  if (action == A::ShowFavorites) return edge ? L"Ctrl+Shift+B" : L"Ctrl+Alt+F";
  return L"";
}

void Browser::Schedule(A action, int param) {
  PostMessageW(window_, kCommand, static_cast<WPARAM>(action), param);
}

bool Browser::Keys(int key, bool ctrl, bool shift, bool alt) {
  A cmd = A::None;
  const bool edge = prefs_.Get(Pref::EdgeKeys) != 0;
  if (panel_ == P::Settings) {
    if (!alt) return SettingsKey(key, ctrl, shift);
    if (ctrl || key != VK_LEFT) return false;
    SetPanel(P::None);
    return true;
  }
  if (alt && ctrl && key == 'B') cmd = A::ToggleSidebar;
  if (alt && ctrl && key == 'F') cmd = A::ShowFavorites;
  if (alt && !ctrl) {
    if (key == 'F' || key == 'E') cmd = A::Menu;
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
        cmd = shift ? A::Duplicate : edge ? A::Address : A::Commands;
        break;
      case 'E':
        cmd = edge ? A::Address : A::Tabs;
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
        if (shift)
          cmd = edge ? A::ShowFavorites : A::SwitchLayout;
        else if (!edge)
          cmd = A::Bookmarks;
        break;
      case 'O':
        if (shift) cmd = A::Bookmarks;
        break;
      case 'H':
        cmd = A::History;
        break;
      case 'J':
        cmd = A::Downloads;
        break;
      case 'P':
        cmd = shift ? A::Commands : A::Print;
        break;
      case 'M':
        cmd = A::Mute;
        break;
      case VK_OEM_COMMA:
        cmd = shift ? A::SwitchLayout : A::Settings;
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
    if (key == VK_F4 && !shift) cmd = A::Address;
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
                             CefRefPtr<CefDownloadItemCallback> callback, const Text& savedPath) {
  if (shuttingDown_ || !item->IsValid()) return;
  auto it =
      std::find_if(downloads_.begin(), downloads_.end(), [&](auto& d) { return d.id == item->GetId(); });
  if (it == downloads_.end()) {
    it = downloads_.insert(downloads_.begin(), Download{});
    it->id = item->GetId();
    it->tab = id;
  }
  it->path = savedPath.empty() ? item->GetFullPath().ToWString() : savedPath;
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

void Browser::ShowDownloads() {
  if (!shuttingDown_ && panel_ != P::Downloads && panel_ != P::Settings) SetPanel(P::Downloads);
}

void Browser::SetPanel(P mode) {
  if (finding_) SetFind(false);
  if (mode != P::None && fullscreen_) ToggleFullscreen();
  const bool leavingSettings = panel_ == P::Settings;
  if (panel_ == mode) mode = P::None;
  panel_ = mode;
  selected_ = panelOffset_ = 0;
  changingEdit_ = true;
  SetWindowTextW(filter_, L"");
  changingEdit_ = false;
  if (mode == P::Settings) {
    settings_ = {};
    SettingsRows();
  }
  if (mode == P::Bookmarks || mode == P::Commands) favorites_ = store_.Bookmarks();
  if (mode == P::History || (mode == P::Commands && prefs_.Get(Pref::SuggestHistory))) {
    history_ = store_.SearchHistory();
    if (!store_.Error().empty()) Notify(L"Recent history may be incomplete");
  } else
    history_.clear();
  BuildRows();
  Layout();
  if (leavingSettings) PositionTabs();
  if (mode == P::None)
    FocusPage();
  else
    SetFocus(IsWindowVisible(filter_) ? filter_ : window_);
}

void Browser::BuildRows() {
  rows_.clear();
  if (panel_ == P::None || panel_ == P::Settings) return;
  const auto query = CefString(ReadEdit(filter_)).ToString();
  // Blood returns four ordered ranks for nonempty searches. Appending in
  // source order preserves ties (including recency), without a full sort.
  RankedRows ranked;
  auto add = [&](const Text& label, const Text& sub, A action, int value = 0) {
    if (query.empty()) {
      rows_.push_back({label, sub, action, value});
      return;
    }
    if (auto bucket = MatchBucket(ranked, query, CefString(label).ToString(), CefString(sub).ToString()))
      bucket->push_back({label, sub, action, value});
  };
  auto offerLoad = [&] {
    const auto waiting = WaitingTabs();
    if (!waiting.empty())
      add(L"Load waiting tabs",
          L"Open " + std::to_wstring(waiting.size()) + L" in " + WorkspaceName(Workspace()), A::LoadWaiting);
  };
  if (panel_ == P::Commands) {
    add(L"New tab", L"Ctrl+T", A::NewTab);
    add(L"Reopen closed tab", L"Ctrl+Shift+T", A::Reopen);
    add(L"Split view", L"Ctrl+\\", A::Split);
    add(L"Search open tabs", Binding(A::Tabs), A::Tabs);
    add(L"Bookmarks", Binding(A::Bookmarks), A::Bookmarks);
    add(L"Toggle favorites bar", Binding(A::ShowFavorites), A::ShowFavorites);
    add(L"Toggle compact sidebar", L"Ctrl+Alt+B", A::ToggleSidebar);
    add(L"Pin or unpin tab", L"Keep this tab in front", A::Pin);
    add(L"Name tab group", L"Group the current tab", A::NameGroup);
    if (Active() && !Active()->page.group.empty())
      add(L"Remove from group", Active()->page.group, A::Ungroup);
    add(L"Move tab earlier", L"Reorder tabs", A::MoveEarlier);
    add(L"Move tab later", L"Reorder tabs", A::MoveLater);
    for (int i = 0; i <= kLastWorkspace; ++i) {
      if (i == Workspace()) continue;
      add(L"Switch to " + WorkspaceName(i), L"Workspace", A::Workspace, i);
      add(L"Move tab to " + WorkspaceName(i), L"Workspace", A::SendToSpace, i);
    }
    add(L"History", L"Ctrl+H", A::History);
    add(L"Downloads", L"Ctrl+J", A::Downloads);
    add(L"Performance", L"Manage sleeping tabs", A::Performance);
    add(L"Settings", L"Ctrl+,", A::Settings);
    add(L"Switch tab layout", L"Vertical or horizontal", A::SwitchLayout);
    add(L"Print page", L"Ctrl+P", A::Print);
    offerLoad();
  }
  const bool combined = panel_ == P::Commands;
  if (panel_ == P::Tabs || (combined && prefs_.Get(Pref::SuggestTabs)) || panel_ == P::Performance) {
    int awake = 0, sleeping = 0, deferred = 0;
    const auto start = rows_.size();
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
      if (panel_ != P::Performance) {
        sub = WorkspaceName(t->page.workspace) + (t->page.group.empty() ? L"" : L" · " + t->page.group) +
              L" · " + sub;
      }
      if (!t->page.url.empty()) sub += L"  ·  " + t->page.url;
      add(DisplayName(t->page), sub, A::Activate, t->id);
    }
    if (panel_ == P::Performance) {
      const auto summary = rows_.size();
      add(std::to_wstring(awake) + L" awake    " + std::to_wstring(sleeping) + L" sleeping",
          std::to_wstring(deferred) + L" tabs waiting to load", A::None);
      add(L"Sleep inactive tabs", L"Skip pins, media, captures and downloads", A::Sleep);
      add(L"Wake sleeping tabs", L"Keep deferred tabs unloaded", A::WakeAll);
      offerLoad();
      std::rotate(rows_.begin() + start, rows_.begin() + summary, rows_.end());
    }
  }
  if (panel_ == P::Bookmarks || (combined && prefs_.Get(Pref::SuggestBookmarks)))
    for (const auto& l : favorites_) add(l.title, l.url, A::SelectRow);
  if (panel_ == P::History || (combined && prefs_.Get(Pref::SuggestHistory))) {
    rows_.reserve(rows_.size() + history_.size());
    for (size_t i = 0; i < history_.size(); ++i) {
      const auto& link = history_[i];
      auto bucket = query.empty() ? &rows_ : MatchBucket(ranked, query, link.title, link.url);
      if (bucket) bucket->push_back({{}, {}, A::SelectRow, 0, static_cast<int>(i)});
    }
  }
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
  for (auto& bucket : ranked)
    for (auto& row : bucket) rows_.push_back(std::move(row));
  selected_ = std::clamp(selected_, 0, std::max(0, static_cast<int>(rows_.size()) - 1));
  panelOffset_ = std::clamp(panelOffset_, 0, std::max(0, static_cast<int>(rows_.size()) - visibleRows_));
}

const Row& Browser::PanelRow(int index) {
  auto& row = rows_[index];
  // The snapshot remains immutable until BuildRows replaces these indices.
  // Enter may select a result before it has been painted.
  if (row.historyIndex >= 0) {
    const auto& link = history_[row.historyIndex];
    row.label = CefString(link.title).ToWString();
    row.sub = CefString(link.url).ToWString();
    row.historyIndex = -1;
  }
  return row;
}

void Browser::OpenRow(int index) {
  if (index < 0 || index >= static_cast<int>(rows_.size())) return;
  const Row row = PanelRow(index);
  if (row.action == A::None) return;
  if (row.action == A::SelectRow) {
    const auto& url = row.DestinationUrl();
    if (WebUrl(url)) Add({url, row.label, false, Workspace()}, true);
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

void Browser::SelectAction(A action, int param) {
  if (shuttingDown_) return;
  auto t = Active();
  if (!t) return;
  auto target = param && Get(param) ? Get(param) : t;
  auto web = t->web;
  auto host = web ? web->GetHost() : nullptr;
  const auto space = Workspace();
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
      if (target->page.pinned) {
        target->page.group.clear();
        Resume(*target);
      }
      OrderPins();
      PositionTabs();
      Layout();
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
        MoveToWorkspace(*t, param);
        split_ = 0;
        Activate(t->id);
      }
      break;
    case A::ToggleSidebar:
      if (horizontal_)
        Change(Pref::Horizontal, 0);
      else if (strip_.narrow) {
        // An automatic collapse at small widths never overwrites the wide-window choice.
        strip_.expandNarrow = strip_.compact;
        Layout();
        PositionTabs();
      } else
        Change(Pref::Collapsed, !prefs_.Get(Pref::Collapsed));
      break;
    case A::SwitchLayout:
      Change(Pref::Horizontal, !horizontal_);
      break;
    case A::ShowFavorites:
      Change(Pref::FavoritesBar, toolbar_.favorites ? 0 : 1);
      break;
    case A::FavoriteLink:
      if (param >= 0 && param < static_cast<int>(favorites_.size())) Navigate(favorites_[param].url);
      break;
    case A::ToggleGroup: {
      const auto key = std::make_pair(target->page.workspace, target->page.group);
      if (!strip_.folded.erase(key)) strip_.folded.insert(key);
      LayoutStrip();
      Redraw();
      break;
    }
    case A::NameGroup:
      NameGroup(target->id);
      break;
    case A::Ungroup:
      GroupTab(target->id, L"");
      break;
    case A::MoveEarlier:
    case A::MoveLater: {
      const int delta = action == A::MoveEarlier ? -1 : 1;
      for (int i = Index(target->id) + delta; i >= 0 && i < static_cast<int>(tabs_.size()); i += delta) {
        if (tabs_[i]->page.workspace != target->page.workspace) continue;
        MoveTab(target->id, tabs_[i]->id, delta > 0);
        break;
      }
      break;
    }
    case A::Home: {
      const auto& url = prefs_.TextFor(Pref::HomeUrl);
      if (url.empty())
        Add({{}, {}, false, space}, true);
      else
        Navigate(url);
      break;
    }
    case A::ToggleBlock:
      if (Change(Pref::Shield, !shield->enabled))
        Notify(shield->enabled ? L"Tracker filter on" : L"Tracker filter off");
      break;
    case A::Sleep:
      for (auto& x : tabs_) Freeze(*x);
      Notify(L"Checking inactive tabs for media…");
      break;
    case A::LoadWaiting: {
      const auto waiting = WaitingTabs();
      if (waiting.empty()) break;
      startup_.insert(startup_.end(), waiting.begin(), waiting.end());
      ScheduleStartup();
      BuildRows();
      Redraw();
      break;
    }
    case A::WakeAll:
      for (auto& x : tabs_) Resume(*x);
      BuildRows();
      Redraw();
      break;
    case A::Address:
      if (panel_ != P::None) SetPanel(P::None);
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
      if (param >= 0 && param < static_cast<int>(quick_.size())) EditPreference(QuickPref(param));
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
      if (panel_ == P::Settings && param > 0 && param < static_cast<int>(Group::Count))
        SettingsSection(static_cast<Group>(param));
      break;
    case A::SetSection:
      SettingsSection(static_cast<Group>(param));
      break;
    case A::SetPreference:
      SelectSetting(static_cast<Pref>(param));
      break;
    case A::SelectTheme:
      Change(Pref::Theme, param);
      break;
    case A::SelectAccent:
      Change(Pref::Accent, param);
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
        if (panel_ == P::Bookmarks && store_.SetBookmark({row.DestinationUrl(), row.label}, false)) {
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
        if (action == A::ZoomReset) {
          ResetPageZoom(*t);
          break;
        }
        auto level = host->GetZoomLevel() + (action == A::ZoomIn ? 0.5 : -0.5);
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
