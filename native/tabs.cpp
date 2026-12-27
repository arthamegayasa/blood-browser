#include "browser.h"
#include "pulse.h"

#include <cmath>
#include <limits>

#include "include/cef_request_context.h"

namespace blood {
namespace {
bool InputPending() { return (HIWORD(GetQueueStatus(QS_INPUT)) & QS_INPUT) != 0; }

double ZoomLevel(int percent) { return std::log(percent / 100.0) / std::log(1.2); }

void ApplyProfilePreferences(const Preferences& prefs) {
  // Chrome's profile font defaults take precedence over CefBrowserSettings
  // for ordinary documents. Set them once per change, before creating views.
  const auto context = CefRequestContext::GetGlobalContext();
  if (!context) return;
  const auto set = [&](const char* key, Pref id) {
    auto current = context->GetPreference(key);
    const int size = prefs.Get(id);
    if (!current || current->GetType() != VTYPE_INT || current->GetInt() == size ||
        !context->CanSetPreference(key))
      return;
    CefString error;
    auto value = CefValue::Create();
    value->SetInt(size);
    context->SetPreference(key, value, error);
  };
  set("webkit.webprefs.default_font_size", Pref::FontSize);
  set("webkit.webprefs.minimum_font_size", Pref::MinFont);

  // Chromium keys the profile's root storage partition as "x". Keep only its
  // default in sync so a previous default does not become a site override on
  // restart. Leave Chromium's separate per-host zoom dictionary untouched.
  constexpr auto key = "partition.default_zoom_level";
  auto value = context->GetPreference(key);
  if (!value || value->GetType() != VTYPE_DICTIONARY || !context->CanSetPreference(key)) return;
  auto defaults = value->GetDictionary();
  const auto level = ZoomLevel(prefs.Get(Pref::PageZoom));
  if (!defaults || defaults->IsReadOnly() || std::abs(defaults->GetDouble("x") - level) < .0001) return;
  if (level == 0)
    defaults->Remove("x");
  else
    defaults->SetDouble("x", level);
  CefString error;
  context->SetPreference(key, value, error);
}

bool KeepAwake(const Text& url, const Preferences& prefs) {
  const auto& list = prefs.TextFor(Pref::KeepAwake);
  if (list.empty() || url.empty()) return false;
  CefURLParts parts;
  if (!CefParseURL(url, parts)) return true;
  auto host = CefString(&parts.host).ToString();
  if (host.ends_with('.')) host.pop_back();
  const auto domains = CefString(list).ToString();
  return bb_keep_awake(reinterpret_cast<const uint8_t*>(host.data()), host.size(),
                       reinterpret_cast<const uint8_t*>(domains.data()), domains.size()) ||
         blood_last_trap_code();
}

void ApplyDefaultZoom(Tab& tab, int percent, bool reset = false) {
  if (!tab.web || tab.closing || !tab.web->IsValid()) return;
  auto host = tab.web->GetHost();
  const auto current = host->GetZoomLevel();
  // CEF may have restored a site-specific zoom. Only follow the preference
  // for tabs still at the engine default or the size we applied previously.
  constexpr double epsilon = .0001;
  const auto engineDefault = host->GetDefaultZoomLevel();
  if (!reset && std::abs(current - engineDefault) > epsilon &&
      (!tab.zoomApplied || std::abs(current - tab.defaultZoom) > epsilon)) {
    tab.zoomApplied = false;
    return;
  }
  tab.defaultZoom = ZoomLevel(percent);
  tab.zoomApplied = true;
  if (std::abs(current - tab.defaultZoom) <= epsilon) return;
  // CEF reserves 0.0 for its startup default. When that default has just
  // changed, request a nonzero level whose 1.2^level still rounds to 1.0.
  if (percent == 100 && std::abs(engineDefault) > epsilon)
    host->SetZoomLevel(std::numeric_limits<double>::epsilon());
  else
    host->SetZoomLevel(tab.defaultZoom);
}
}  // namespace

Tab* Browser::Get(int id) {
  if (id == kSpare) return spare_.get();
  for (auto& tab : tabs_)
    if (tab->id == id) return tab.get();
  return nullptr;
}

int Browser::Index(int id) const {
  for (size_t i = 0; i < tabs_.size(); ++i)
    if (tabs_[i]->id == id) return static_cast<int>(i);
  return -1;
}

int Browser::Workspace() const {
  auto i = Index(active_);
  return i < 0 ? 0 : tabs_[i]->page.workspace;
}

int Browser::Choose(int from, int space, TabChoice action) const {
  std::vector<uint32_t> spaces;
  for (auto& tab : tabs_) spaces.push_back(tab->closing ? UINT32_MAX : tab->page.workspace);
  const auto pos =
      bb_choose_tab(spaces.data(), spaces.size(), Index(from), space, static_cast<uint32_t>(action));
  return !blood_last_trap_code() && pos && pos <= tabs_.size() ? tabs_[pos - 1]->id : 0;
}

void Browser::StartTabs(const Launch& launch) {
  ApplyProfilePreferences(prefs_);
  appliedZoom_ = prefs_.Get(Pref::PageZoom);
  Session session;
  if (restoring_) {
    session = store_.LoadSession();
    sessionReadable_ = store_.Error().empty() && session.tabs.size() <= kMaxTabs;
    if (!sessionReadable_) Notify(L"Previous session could not be read. Saving paused.");
  }
  const size_t restoredCount = session.tabs.size();
  for (const auto& url : launch.urls) {
    if (!WebUrl(url)) continue;
    if (session.tabs.size() >= kMaxTabs) {
      Notify(L"Tab limit reached");
      break;
    }
    if (session.tabs.size() == restoredCount) session.active = static_cast<int>(restoredCount);
    session.tabs.push_back({url, {}});
  }
  if (session.tabs.empty() && prefs_.Get(Pref::Startup) == 2) {
    const auto& home = prefs_.TextFor(Pref::HomeUrl);
    if (WebUrl(home)) session.tabs.push_back({home, {}});
  }
  if (session.tabs.empty()) session.tabs.emplace_back();
  if (session.tabs.size() > kMaxTabs) session.tabs.resize(kMaxTabs);
  const int index = std::clamp(session.active, 0, static_cast<int>(session.tabs.size()) - 1);
  for (auto& record : session.tabs) {
    if (!record.url.empty() && !WebUrl(record.url)) record = {};
    record.workspace = std::clamp(record.workspace, 0, kLastWorkspace);
    if (record.pinned || record.group.size() > 40 || !IsPlainText(record.group)) record.group.clear();
    Add(std::move(record), false, false);
  }
  const int selected = tabs_[index]->id;
  for (size_t i = 0; i < tabs_.size(); ++i) {
    if (tabs_[i]->id != selected && bb_initial_state(static_cast<uint32_t>(i), index, i < restoredCount))
      startup_.push_back(tabs_[i]->id);
  }
  // A 0.1 session can have reopened pins after ordinary tabs. Bind launch
  // decisions to IDs before restoring the visible and keyboard order.
  if (restoredCount) OrderPins();
  SelectTab(selected);
  ScheduleStartup();
}

std::vector<int> Browser::WaitingTabs() const {
  std::vector<int> waiting;
  const int space = Workspace();
  for (const auto& t : tabs_) {
    if (t->page.workspace != space || t->web || t->creating || t->closing || t->attachment ||
        t->page.url.empty() || !t->error.empty())
      continue;
    if (std::find(startup_.begin(), startup_.end(), t->id) == startup_.end()) waiting.push_back(t->id);
  }
  return waiting;
}

void Browser::ScheduleStartup() {
  if (!startup_.empty()) {
    lastLaunchPaint_ = launchTime_ = GetTickCount64();
    // Record the requested URLs on the first drain, before starting the
    // background requests. Keep synchronous disk work out of window creation.
    if (saveDue_) saveDue_ = launchTime_;
    // The timer also handles slow sites, failed views and memory pressure.
    SetTimer(window_, kDrain, 16, nullptr);
  }
}

void Browser::QueueStartupBatch() {
  if (!shuttingDown_ && !startup_.empty() && !batchQueued_ && !InputPending())
    batchQueued_ = PostMessageW(window_, kContinueLaunch, 0, 0) != FALSE;
}

void Browser::ReleaseStartupSlot(Tab& tab) {
  if (!tab.awaitingCommit) return;
  tab.awaitingCommit = false;
  QueueStartupBatch();
}

void Browser::DrainStartup() {
  if (shuttingDown_ || startup_.empty()) return;
  // Posted work can starve WM_TIMER and WM_PAINT during long bursts.
  const auto now = GetTickCount64();
  if (saveDue_ && now >= saveDue_) Save();
  if (now - lastLaunchPaint_ >= 125) {
    lastLaunchPaint_ = now;
    UpdateWindow(window_);
  }
  if (InputPending()) return;
  uint32_t busy = 0;
  for (const auto& tab : tabs_) {
    if (tab->awaitingCommit && tab->loading && !tab->closing && !Visible(tab->id)) ++busy;
  }
  MEMORYSTATUSEX status{};
  status.dwLength = sizeof(status);
  const auto pressure = GlobalMemoryStatusEx(&status) ? status.dwMemoryLoad : 100;
  const auto front = Active();
  auto slots = bb_background_budget(GetTickCount64() - launchTime_, front && !front->loading, busy, pressure,
                                    GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
  // Attaching a view is synchronous. Keep turns small until the foreground
  // document is ready, then overlap more work between input and CEF events.
  int batch = front && front->loading ? 3 : 6;
  while (slots && batch && !startup_.empty()) {
    auto t = Get(startup_.front());
    startup_.pop_front();
    if (!t || t->web || t->creating || t->closing) continue;
    t->awaitingCommit = true;
    Load(*t);
    --batch;
    --slots;
    if (InputPending() || GetTickCount64() - now >= 48) break;
  }
  if (startup_.empty())
    KillTimer(window_, kDrain);
  else if (slots)
    QueueStartupBatch();
}

void Browser::Relaunch(const std::vector<Text>& urls) {
  if (shuttingDown_ || !window_) return;
  if (IsIconic(window_)) ShowWindow(window_, SW_RESTORE);
  SetForegroundWindow(window_);
  const int space = Workspace();
  int first = 0;
  for (const auto& url : urls) {
    const int id = Add({url, {}, false, space}, false, false);
    if (!id) break;
    if (!first)
      first = id;
    else
      startup_.push_back(id);
  }
  if (first) {
    Activate(first);
    ScheduleStartup();
  }
}

void Browser::QueueURL(const Text& url, bool background) {
  if (!shuttingDown_ && WebUrl(url) && queued_.size() + tabs_.size() < kMaxTabs) {
    queued_.emplace_back(url, background);
    PostMessageW(window_, kNewPage, 0, 0);
  }
}

int Browser::Add(SessionTab record, bool select, bool load) {
  if (shuttingDown_ || tabs_.size() >= kMaxTabs) {
    Notify(L"Tab limit reached");
    return 0;
  }
  int id = ++nextId_;
  auto where = tabs_.end();
  // Startup and relaunch batches keep their existing order. Manual additions
  // stay on their own side of the pinned partition, even after reopening.
  if (load) {
    auto current = Active();
    bool adjacent =
        prefs_.Get(Pref::NewTabPosition) && current && current->page.workspace == record.workspace;
    if (!record.group.empty()) {
      // An existing group takes precedence over adjacency to a selected pin.
      where = GroupEnd(record.workspace, record.group, tabs_.end());
    } else if (record.pinned || (adjacent && current->page.pinned)) {
      where = std::find_if(tabs_.begin(), tabs_.end(), [](const auto& tab) { return !tab->page.pinned; });
    } else if (adjacent) {
      // Keep the session's traversal order equal to the grouped visual order.
      record.group = current->page.group;
      where = tabs_.begin() + Index(active_) + 1;
    }
  }
  auto& t = **tabs_.insert(where, std::make_unique<Tab>(id, std::move(record)));
  t.idleSince = GetTickCount64();
  if (select)
    Activate(id);
  else if (load) {
    // Background links never call Activate. Rebuild the cached rows without
    // scrolling the sidebar or moving focus away from the current document.
    if (panel_ != Panel::Settings) LayoutStrip();
    Load(t);
    SaveSoon();
    Redraw();
  }
  return id;
}

void Browser::Load(Tab& t) {
  if (t.web || t.creating || t.page.url.empty() || t.closing || shuttingDown_) return;
  t.keepAwake = KeepAwake(t.page.url, prefs_);
  if (t.id != kSpare && spare_ && spare_->web && !spare_->loading && !spare_->closing &&
      spare_->error.empty()) {
    *spareKey_ = t.id;
    t.web = spare_->web;
    t.view = spare_->view;
    t.loading = true;
    spare_.reset();
    spareKey_.reset();
    LayoutPages();
    t.web->GetMainFrame()->LoadURL(t.page.url);
    return;
  }
  CefBrowserSettings settings;
  settings.background_color = dark_ ? CefColorSetARGB(255, 24, 24, 28) : CefColorSetARGB(255, 255, 255, 255);
  settings.default_font_size = prefs_.Get(Pref::FontSize);
  settings.minimum_font_size = prefs_.Get(Pref::MinFont);
  if (!prefs_.Get(Pref::Images)) settings.image_loading = STATE_DISABLED;
  if (!prefs_.Get(Pref::Javascript)) settings.javascript = STATE_DISABLED;
  t.creating = t.loading = true;
  auto key = t.id == kSpare ? spareKey_ : std::make_shared<int>(t.id);
  if (!CreatePage(t, MakeClient(*this, key), settings)) {
    t.creating = t.loading = false;
    t.error = L"The web engine could not start this page";
    ReleaseStartupSlot(t);
    LayoutPages();
    Redraw();
  }
}

Tab* Browser::SelectTab(int id) {
  auto t = Get(id);
  if (!t || t->closing || shuttingDown_) return nullptr;
  if (finding_) SetFind(false);
  if (auto old = Active(); old && old != t) {
    old->idleSince = GetTickCount64();
    if (old->web) old->web->GetHost()->SetFocus(false);
    if (split_ == t->id)
      split_ = old->id;
    else if (t->page.workspace != old->page.workspace || t->page.url.empty())
      split_ = 0;
  }
  active_ = t->id;
  panel_ = Panel::None;
  editing_ = false;
  Resume(*t);
  SetWindowTextW(search_, L"");
  EditAddress();
  SetCaption();
  Layout();
  PositionTabs();
  SaveSoon();
  return t;
}

void Browser::Activate(int id) {
  if (auto t = SelectTab(id)) {
    Load(*t);
    FocusPage();
  }
}

void Browser::SwitchSpace(int space) {
  if (space == Workspace()) return;
  int id = Choose(active_, space, TabChoice::FirstInWorkspace);
  if (id)
    Activate(id);
  else
    Add({{}, {}, false, space}, true);
}

void Browser::Navigate(const Text& url) {
  auto t = Active();
  if (!t || !WebUrl(url)) {
    Notify(L"Enter an HTTP or HTTPS address, or a search term");
    return;
  }
  panel_ = Panel::None;
  if (finding_) SetFind(false);
  t->error.clear();
  editing_ = false;
  if (t->web) {
    t->web->GetMainFrame()->LoadURL(url);
  } else {
    if (t->creating) {
      Notify(L"Page is starting. Try again in a moment.");
      return;
    }
    t->page.url = url;
    t->page.title.clear();
    Load(*t);
  }
  SetWindowTextW(address_, url.c_str());
  Layout();
  FocusPage();
  SaveSoon();
}

void Browser::Go(HWND edit) {
  const auto raw = ReadEdit(edit);
  if (!raw.empty()) Navigate(Resolve(raw, engine_, prefs_.Get(Pref::SearchShortcuts) != 0));
}

void Browser::SetCaption() {
  if (auto t = Active()) SetWindowTextW(window_, (DisplayName(t->page) + L" — Blood").c_str());
}

void Browser::TitleChanged(int id, const Text& title) {
  if (id == kSpare) return;
  if (auto t = Get(id); t && t->page.title != title && !shuttingDown_) {
    t->page.title = title;
    if (id == active_) SetCaption();
    SaveSoon();
    RedrawTab(id);
  }
}

void Browser::AddressChanged(int id, const Text& url) {
  auto t = Get(id);
  if (!t || !WebUrl(url) || shuttingDown_) return;
  if (t->icon && Origin(t->icon->url) != Origin(url)) t->icon.reset();
  t->page.url = url;
  t->keepAwake = KeepAwake(url, prefs_);
  ApplyDefaultZoom(*t, appliedZoom_);
  if (id == active_ && !editing_) EditAddress();
  SaveSoon();
  RedrawTab(id);
}

void Browser::Loaded(int id) {
  auto t = Get(id);
  if (t && !shuttingDown_ && !t->closing && t->error.empty() && WebUrl(t->page.url)) {
    if (t->committed && prefs_.Get(Pref::History)) {
      const bool background = !Visible(id);
      if (!store_.Visit({t->page.url, DisplayName(t->page)}, background))
        Notify(L"Could not save history");
      else if (background)
        SaveSoon();
    }
    t->committed = false;
    // Let the active page paint before starting a spare renderer.
    if (Visible(id)) {
      if (startup_.empty() && tabs_.size() > 1) SetTimer(window_, kPrepare, firstPage_ ? 225 : 60, nullptr);
      firstPage_ = false;
    }
  }
}

void Browser::PrepareRenderer() {
  if (shuttingDown_) return;
  const bool deferred = std::any_of(tabs_.begin(), tabs_.end(), [](const auto& tab) {
    return !tab->web && !tab->creating && !tab->closing && !tab->page.url.empty();
  });
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof(memory);
  if (!GlobalMemoryStatusEx(&memory)) return;
  if (!prefs_.Get(Pref::Prepare) ||
      !bb_can_prepare(deferred, startup_.size(), memory.dwMemoryLoad, sleepMode_)) {
    if (spare_ && spare_->web && !spare_->closing) {
      spare_->closing = true;
      spare_->web->GetHost()->CloseBrowser(true);
    }
  } else if (!spare_) {
    spare_ = std::make_unique<Tab>(kSpare, SessionTab{L"about:blank", {}});
    spareKey_ = std::make_shared<int>(kSpare);
    Load(*spare_);
    if (spare_ && !spare_->web && !spare_->creating) {
      spare_.reset();
      spareKey_.reset();
    }
  }
}

void Browser::RefreshPagePreferences() {
  ApplyProfilePreferences(prefs_);
  // A spare inherits web settings at creation. Never hand an old spare to a
  // new tab after the user has changed a content or font setting.
  if (spare_ && !spare_->closing) {
    spare_->closing = true;
    if (spare_->web)
      spare_->web->GetHost()->CloseBrowser(true);
    else if (!spare_->creating) {
      spare_.reset();
      spareKey_.reset();
    }
  }
  if (prefs_.Get(Pref::Prepare)) SetTimer(window_, kPrepare, 225, nullptr);
  const auto zoom = prefs_.Get(Pref::PageZoom);
  for (auto& tab : tabs_) {
    if (tab->closing || (!tab->web && !tab->creating)) continue;
    if (zoom != appliedZoom_) ApplyDefaultZoom(*tab, zoom);
    tab->keepAwake = KeepAwake(tab->page.url, prefs_);
    if (!sleepMode_ || tab->keepAwake) Resume(*tab);
  }
  appliedZoom_ = zoom;
}

void Browser::ResetPageZoom(Tab& tab) {
  ApplyDefaultZoom(tab, appliedZoom_, true);
  Notify(L"Zoom " + std::to_wstring(appliedZoom_) + L"%");
}

void Browser::Focused(int id) {
  if (id == split_ && id != 0) Schedule(Action::Activate, id);
}

void Browser::SaveSoon() {
  if (shuttingDown_ || saveDue_) return;
  constexpr UINT delay = 250;
  saveDue_ = GetTickCount64() + delay;
  SetTimer(window_, kSave, delay, nullptr);
}

bool Browser::Save() {
  KillTimer(window_, kSave);
  saveDue_ = 0;
  Session session;
  if (sessionReadable_ && restoring_) {
    session.tabs.reserve(tabs_.size());
    for (auto& t : tabs_) {
      if (t->id == active_) session.active = static_cast<int>(session.tabs.size());
      // A direct download is not a document. Do not repeat it on restart.
      if (t->attachment)
        session.tabs.push_back({{}, {}, false, t->page.workspace});
      else
        session.tabs.push_back(t->page);
    }
  }
  const bool sessionSaved = sessionReadable_ && store_.SaveSession(session);
  const bool historySaved = store_.FlushVisits();
  if (!historySaved) Notify(L"Could not save history");
  if (sessionReadable_ && !sessionSaved) Notify(L"Could not save your session");
  return sessionSaved && historySaved;
}

void Browser::RequestClose(int id) {
  auto t = Get(id);
  if (!t || shuttingDown_) return;
  if (t->web) {
    Resume(*t);
    t->web->GetHost()->CloseBrowser(false);
  } else if (t->creating) {
    t->closing = true;
  } else
    Remove(id);
}

void Browser::Closed(int id) {
  if (auto t = Get(id)) {
    t->observer = nullptr;
    t->web = nullptr;
    t->closing = true;
  }
  PostMessageW(window_, kClosed, id, 0);
}

void Browser::Remove(int id) {
  if (id == kSpare) {
    spare_.reset();
    spareKey_.reset();
    if (shuttingDown_) ContinueExit();
    return;
  }
  auto index = Index(id);
  if (index < 0) return;
  if (shuttingDown_) {
    ContinueExit();
    return;
  }
  const auto record = tabs_[index]->page;
  if (!record.url.empty() && !tabs_[index]->attachment) {
    undo_.push_front(record);
    if (undo_.size() > 30) undo_.pop_back();
  }
  const auto other = Get(split_);
  const auto neighbor = prefs_.Get(Pref::AfterClose) ? TabChoice::PreviousAfterClose : TabChoice::AfterClose;
  const int next =
      other && !other->closing && active_ == id ? split_ : Choose(id, record.workspace, neighbor);
  if (split_ == id || active_ == id) split_ = 0;
  tabs_.erase(tabs_.begin() + index);
  if (!Active() || Active()->closing) {
    active_ = 0;
    if (next && Get(next) && !Get(next)->closing)
      Activate(next);
    else {
      const auto open =
          std::find_if(tabs_.begin(), tabs_.end(), [](const auto& tab) { return !tab->closing; });
      if (open != tabs_.end())
        Activate((*open)->id);
      else
        Add({{}, {}, false, record.workspace}, true);
    }
  } else {
    if (panel_ == Panel::Tabs || panel_ == Panel::Commands || panel_ == Panel::Performance) BuildRows();
    Layout();
    PositionTabs();
    SaveSoon();
  }
}

void Browser::Exit() {
  if (shuttingDown_) return;
  if (prefs_.Get(Pref::ConfirmClose) && tabs_.size() > 1 &&
      MessageBoxW(window_, (L"Close all " + std::to_wstring(tabs_.size()) + L" tabs?").c_str(),
                  L"Close Blood?", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
    return;
  if (Downloading() && MessageBoxW(window_, L"Closing Blood will stop active downloads. Close anyway?",
                                   L"Downloads in progress", MB_YESNO | MB_DEFBUTTON2) != IDYES)
    return;
  if (!Save() && MessageBoxW(window_, L"Some browsing data could not be saved. Close anyway?",
                             L"Session not saved", MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES)
    return;
  shuttingDown_ = true;
  ContinueExit();
}

void Browser::ContinueExit() {
  // One beforeunload prompt at a time, starting with the foreground page.
  // Keep the metadata until every live tab has agreed to close.
  auto next = Active();
  if (!next || (!next->web && !next->creating)) {
    next = nullptr;
    for (auto& tab : tabs_) {
      if (tab->web || tab->creating) {
        next = tab.get();
        break;
      }
    }
  }
  if (!next && spare_ && (spare_->web || spare_->creating)) next = spare_.get();
  if (next) {
    if (!next->closing) {
      next->closing = true;
      Resume(*next);
      if (next->web) next->web->GetHost()->CloseBrowser(false);
    }
    return;
  }
  downloads_.clear();
  CloseSurfaces();
  DestroyWindow(window_);
}

void Browser::CancelExit(int id) {
  if (!shuttingDown_) return;
  shuttingDown_ = false;
  // Earlier pages that have already closed become deferred tabs.
  for (auto& tab : tabs_) {
    if (!tab->web) {
      tab->loading = tab->navigating = tab->frozen = tab->wantFrozen = false;
      tab->transition = 0;
      tab->probe = {};
      tab->back = tab->forward = false;
    }
    tab->closing = false;
  }
  split_ = 0;
  Activate(id);
}

uint32_t Browser::SleepProtection(const Tab& t) const {
  // Opening Settings temporarily hides both panes without deactivating them.
  return (active_ == t.id || split_ == t.id) | (t.page.pinned << 1) | (t.loading << 2) | (t.capturing << 3) |
         (Downloading(t.id) << 4) | (t.closing << 5) | (!t.error.empty() << 6) | (t.keepAwake << 7);
}

void Browser::Freeze(Tab& t) {
  if (t.web && !t.frozen && !t.probe.Pending() && !t.transition && !SleepProtection(t)) ProbeMedia(*this, t);
}

void Browser::MediaResult(int id, bool safe) {
  auto t = Get(id);
  if (!t) return;
  t->probe = {};
  if (safe && t->web && !SleepProtection(*t)) {
    SetLifecycle(*t, true);
    Redraw();
  } else
    t->idleSince = GetTickCount64();
}

void Browser::Resume(Tab& t) {
  t.probe = {};
  if (t.web && (t.frozen || t.transition)) SetLifecycle(t, false);
  t.idleSince = GetTickCount64();
}

void Browser::Tick() {
  if (shuttingDown_) return;
  SYSTEMTIME now;
  GetLocalTime(&now);
  if (minute_ != now.wMinute) {
    minute_ = now.wMinute;
    if (Active() && Active()->page.url.empty()) Redraw();
  }
  if (panel_ == Panel::Performance) {
    BuildRows();
    RedrawPanel();
  }
  if (spare_) PrepareRenderer();
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof(memory);
  GlobalMemoryStatusEx(&memory);
  const auto millis = GetTickCount64();
  for (auto& tab : tabs_) {
    auto& t = *tab;
    if (!t.web || t.probe.Pending() || t.transition) continue;
    if (t.frozen) {
      if (!t.wantFrozen || SleepProtection(t)) Resume(t);
      continue;
    }
    if (sleepMode_ && bb_can_sleep(millis - t.idleSince, memory.dwMemoryLoad, SleepProtection(t), sleepMode_))
      Freeze(t);
  }
}
}  // namespace blood
