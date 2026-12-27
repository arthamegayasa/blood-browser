#include "browser.h"
#include "pulse.h"

namespace blood {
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
  restoring_ = store_.Setting(L"restore", L"1") == L"1";
  dark_ = store_.Setting(L"dark", L"1") == L"1";
  horizontal_ = store_.Setting(L"horizontal") == L"1";
  artwork_ = store_.Setting(L"artwork", L"1") == L"1";
  shield->enabled = store_.Setting(L"shield") == L"1";
  engine_ = std::clamp(_wtoi(store_.Setting(L"engine").c_str()), 0, 2);
  sleepMode_ = std::clamp(_wtoi(store_.Setting(L"sleep", L"1").c_str()), 0, 2);
  favorites_ = store_.Bookmarks(15);
  quick_ = {{L"https://www.google.com/", L"Google"},
            {L"https://www.youtube.com/", L"YouTube"},
            {L"https://github.com/", L"GitHub"},
            {L"https://en.wikipedia.org/", L"Wikipedia"},
            {L"https://pubmed.ncbi.nlm.nih.gov/", L"PubMed"},
            {L"https://scholar.google.com/", L"Scholar"}};
  for (size_t i = 0; i < quick_.size(); ++i) {
    auto url = store_.Setting(L"quick" + std::to_wstring(i));
    if (WebUrl(url)) quick_[i] = {url, Host(url)};
  }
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
  if (session.tabs.empty()) session.tabs.emplace_back();
  if (session.tabs.size() > kMaxTabs) session.tabs.resize(kMaxTabs);
  const int index = std::clamp(session.active, 0, static_cast<int>(session.tabs.size()) - 1);
  for (auto& record : session.tabs) {
    if (!record.url.empty() && !WebUrl(record.url)) record = {};
    record.workspace = std::clamp(record.workspace, 0, kLastWorkspace);
    Add(std::move(record), false, false);
  }
  Activate(tabs_[index]->id, false);
  for (size_t i = 0; i < tabs_.size(); ++i) {
    if (tabs_[i]->id != active_ && bb_initial_state(static_cast<uint32_t>(i), index, i < restoredCount))
      startup_.push_back(tabs_[i]->id);
  }
  ScheduleStartup();
  if (Active()->page.url.empty()) SetFocus(search_);
}

void Browser::ScheduleStartup() {
  if (!startup_.empty()) {
    launchTime_ = GetTickCount64();
    // Coalesce renderer starts into short batches instead of creating a
    // replacement renderer in every navigation callback.
    SetTimer(window_, kDrain, 25, nullptr);
  }
}

void Browser::DrainStartup() {
  if (shuttingDown_ || startup_.empty()) return;
  uint32_t busy = 0;
  for (const auto& tab : tabs_) {
    if (tab->loading && !Visible(tab->id)) ++busy;
  }
  MEMORYSTATUSEX status{};
  status.dwLength = sizeof(status);
  GlobalMemoryStatusEx(&status);
  auto slots = bb_background_budget(GetTickCount64() - launchTime_, Active() && !Active()->loading, busy,
                                    status.dwMemoryLoad);
  while (slots && !startup_.empty()) {
    auto t = Get(startup_.front());
    startup_.pop_front();
    if (!t || t->web || t->creating || t->closing) continue;
    Load(*t);
    --slots;
  }
  if (startup_.empty()) KillTimer(window_, kDrain);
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
  tabs_.push_back(std::make_unique<Tab>(id, std::move(record)));
  auto& t = *tabs_.back();
  t.idleSince = GetTickCount64();
  if (select)
    Activate(id);
  else if (load) {
    Load(t);
    SaveSoon();
    Redraw();
  }
  return id;
}

void Browser::Load(Tab& t) {
  if (t.web || t.creating || t.page.url.empty() || t.closing || shuttingDown_) return;
  if (t.id != kSpare && spare_ && spare_->web && !spare_->loading && !spare_->closing &&
      spare_->error.empty()) {
    *spareKey_ = t.id;
    t.web = spare_->web;
    t.loading = true;
    spare_.reset();
    spareKey_.reset();
    t.web->GetMainFrame()->LoadURL(t.page.url);
    LayoutPage(t);
    return;
  }
  const auto area = PageRect(t.id);
  CefWindowInfo info;
  info.SetAsChild(window_, CefRect(area.left, area.top, area.right - area.left, area.bottom - area.top));

  if (!Visible(t.id)) {
    info.ex_style |= WS_EX_NOACTIVATE;
    info.bounds.x = -20000;
  }
  info.runtime_style = CEF_RUNTIME_STYLE_ALLOY;
  CefBrowserSettings settings;
  settings.background_color = dark_ ? CefColorSetARGB(255, 24, 24, 28) : CefColorSetARGB(255, 255, 255, 255);
  t.creating = t.loading = true;
  auto key = t.id == kSpare ? spareKey_ : std::make_shared<int>(t.id);
  if (!CefBrowserHost::CreateBrowser(info, MakeClient(*this, key), t.page.url, settings, nullptr, nullptr)) {
    t.creating = t.loading = false;
    t.error = L"The web engine could not start this page";
    Redraw();
  }
}

void Browser::Activate(int id, bool focus) {
  auto t = Get(id);
  if (!t || t->closing || shuttingDown_) return;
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
  Load(*t);
  if (focus) FocusPage();
  SaveSoon();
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
  if (!raw.empty()) Navigate(Resolve(raw, engine_));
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
  if (id == active_ && !editing_) EditAddress();
  SaveSoon();
  RedrawTab(id);
}

void Browser::Loaded(int id) {
  auto t = Get(id);
  if (t && !shuttingDown_ && !t->closing && t->error.empty() && WebUrl(t->page.url)) {
    if (t->committed && !store_.Visit({t->page.url, DisplayName(t->page)})) Notify(L"Could not save history");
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
  if (!bb_can_prepare(deferred, startup_.size(), memory.dwMemoryLoad, sleepMode_)) {
    if (spare_ && spare_->web && !spare_->closing) {
      spare_->closing = true;
      spare_->web->GetHost()->CloseBrowser(true);
    }
  } else if (!spare_) {
    spare_ = std::make_unique<Tab>(kSpare, SessionTab{L"about:blank", {}});
    spareKey_ = std::make_shared<int>(kSpare);
    Load(*spare_);
  }
}

void Browser::Focused(int id) {
  if (id == split_ && id != 0) Schedule(Action::Activate, id);
}

void Browser::SaveSoon() {
  if (shuttingDown_ || dirty_) return;
  dirty_ = true;
  SetTimer(window_, kSave, 250, nullptr);
}

bool Browser::Save() {
  KillTimer(window_, kSave);
  dirty_ = false;
  if (!sessionReadable_) return false;
  Session session;
  if (restoring_) {
    for (auto& t : tabs_) {
      if (t->id == active_) session.active = static_cast<int>(session.tabs.size());
      // A direct download is not a document. Do not repeat it on restart.
      if (t->attachment)
        session.tabs.push_back({{}, {}, false, t->page.workspace});
      else
        session.tabs.push_back(t->page);
    }
  }
  if (store_.SaveSession(session)) return true;
  Notify(L"Could not save your session");
  return false;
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
  const int next = other && !other->closing && active_ == id
                       ? split_
                       : Choose(id, record.workspace, TabChoice::AfterClose);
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
  if (Downloading() && MessageBoxW(window_, L"Closing Blood will stop active downloads. Close anyway?",
                                   L"Downloads in progress", MB_YESNO | MB_DEFBUTTON2) != IDYES)
    return;
  if (!Save() && MessageBoxW(window_, L"The current session could not be saved. Close anyway?",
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
  return Visible(t.id) | (t.page.pinned << 1) | (t.loading << 2) | (t.capturing << 3) |
         (Downloading(t.id) << 4) | (t.closing << 5) | (!t.error.empty() << 6);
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
