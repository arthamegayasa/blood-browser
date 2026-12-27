#include "browser.h"
#include "download_policy.h"
#include "pulse.h"

namespace blood {
namespace {
class Filter final : public CefResourceRequestHandler {
 public:
  explicit Filter(std::shared_ptr<Shield> shield) : shield_(std::move(shield)) {}
  ReturnValue OnBeforeResourceLoad(Web, CefRefPtr<CefFrame>, CefRefPtr<CefRequest>,
                                   CefRefPtr<CefCallback>) override {
    ++shield_->blocked;
    return RV_CANCEL;
  }

 private:
  std::shared_ptr<Shield> shield_;
  IMPLEMENT_REFCOUNTING(Filter);
};

class ReceivedIcon final : public CefDownloadImageCallback {
 public:
  ReceivedIcon(std::weak_ptr<SiteIcon> icon, HWND window) : icon_(std::move(icon)), window_(window) {}
  void OnDownloadImageFinished(const CefString&, int response, CefRefPtr<CefImage> image) override {
    auto icon = icon_.lock();
    if (!icon || !image || response < 200 || response >= 300) return;
    int w = 0, h = 0;
    auto data = image->GetAsBitmap(2.f, CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, w, h);
    if (!data || w < 1 || h < 1 || w > 128 || h > 128) return;
    const size_t size = size_t(w) * h * 4;
    if (size != data->GetSize()) return;
    std::vector<uint8_t> pixels(size);
    if (data->GetData(pixels.data(), size, 0) != size) return;
    icon->pixels = std::move(pixels);
    icon->width = w;
    icon->height = h;
    InvalidateRect(window_, nullptr, FALSE);
  }

 private:
  std::weak_ptr<SiteIcon> icon_;
  HWND window_;
  IMPLEMENT_REFCOUNTING(ReceivedIcon);
};

class Client final : public CefClient,
                     public CefLifeSpanHandler,
                     public CefDisplayHandler,
                     public CefLoadHandler,
                     public CefRequestHandler,
                     public CefKeyboardHandler,
                     public CefFocusHandler,
                     public CefDownloadHandler,
                     public CefFindHandler,
                     public CefJSDialogHandler,
                     public CefPermissionHandler {
 public:
  Client(Browser& owner, std::shared_ptr<int> key)
      : owner_(owner), key_(std::move(key)), id_(*key_), shield_(owner.shield) {}
  CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
  CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
  CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }
  CefRefPtr<CefRequestHandler> GetRequestHandler() override { return this; }
  CefRefPtr<CefKeyboardHandler> GetKeyboardHandler() override { return this; }
  CefRefPtr<CefFocusHandler> GetFocusHandler() override { return this; }
  CefRefPtr<CefDownloadHandler> GetDownloadHandler() override { return this; }
  CefRefPtr<CefFindHandler> GetFindHandler() override { return this; }
  CefRefPtr<CefJSDialogHandler> GetJSDialogHandler() override { return this; }

  CefRefPtr<CefPermissionHandler> GetPermissionHandler() override { return this; }
  bool OnRequestMediaAccessPermission(Web web, CefRefPtr<CefFrame> frame, const CefString& source,
                                      uint32_t requested,
                                      CefRefPtr<CefMediaAccessCallback> callback) override {
    static_assert(CEF_MEDIA_PERMISSION_DEVICE_AUDIO_CAPTURE == 1 &&
                  CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE == 2);
    const auto site = Origin(source.ToWString());
    auto canAsk = [&] {
      auto t = owner_.Get(id_);
      if (!t || t->closing || t->loading || !t->error.empty() || site.empty() || !frame ||
          !frame->IsValid() || !web->IsValid() || GetForegroundWindow() != owner_.window())
        return false;
      uint32_t flags = owner_.Foreground(id_) | (frame->IsMain() << 1) |
                       ((site == Origin(frame->GetURL().ToWString()) && site == Origin(t->page.url)) << 2) |
                       ((site.starts_with(L"https://") && Secure(web)) << 3) |
                       ((owner_.prefs().Get(Pref::Microphone) != 0) << 4) |
                       ((owner_.prefs().Get(Pref::Camera) != 0) << 5);
      return bb_media_prompt(requested, flags) && !blood_last_trap_code();
    };
    if (canAsk()) {
      Text devices = requested == 1 ? L"microphone" : requested == 2 ? L"camera" : L"camera and microphone";
      auto question = site + L"\n\nAllow this page to use your " + devices + L" for this request?";
      if (MessageBoxW(owner_.window(), question.c_str(), L"Media access",
                      MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES &&
          canAsk()) {
        callback->Continue(requested);
        return true;
      }
    }
    callback->Cancel();
    return true;
  }

  bool OnBeforeUnloadDialog(Web web, const CefString&, bool reload,
                            CefRefPtr<CefJSDialogCallback> callback) override {
    const auto frame = web->GetMainFrame();
    const auto host = frame ? Host(frame->GetURL().ToWString()) : L"this page";
    const Text question = (reload ? L"Reload " : L"Leave ") + host + L"? Changes you made may not be saved.";
    const bool leave = MessageBoxW(owner_.window(), question.c_str(), L"Leave this page?",
                                   MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES;
    if (!leave) owner_.CancelExit(id_);
    callback->Continue(leave, CefString());
    return true;
  }

  void OnAfterCreated(Web web) override {
    if (auto t = owner_.Get(id_)) {
      t->creating = false;
      t->web = web;
      if (t->closing) {
        web->GetHost()->CloseBrowser(true);
        return;
      }
      if (id_ == kSpare) {
        if (auto child = FindWindowExW(t->Handle(), nullptr, L"Chrome_WidgetWin_1", nullptr))
          ShowWindow(child, SW_SHOWMINNOACTIVE);
      } else {
        owner_.LayoutPage(*t);
        owner_.RedrawTab(id_);
      }
    }
  }
  bool DoClose(Web) override {
    // A tab closes its own child HWND, never the top-level window.
    PostMessageW(owner_.window(), kFinalize, id_, 0);
    return true;
  }
  void OnBeforeClose(Web) override { owner_.Closed(id_); }

  bool OnBeforePopup(Web, CefRefPtr<CefFrame>, int, const CefString& target, const CefString&,
                     WindowOpenDisposition where, bool gesture, const CefPopupFeatures&, CefWindowInfo&,
                     CefRefPtr<CefClient>&, CefBrowserSettings&, CefRefPtr<CefDictionaryValue>&,
                     bool*) override {
    if (gesture) owner_.QueueURL(target.ToWString(), where == CEF_WOD_NEW_BACKGROUND_TAB);
    return true;
  }
  bool OnOpenURLFromTab(Web, CefRefPtr<CefFrame>, const CefString& url, WindowOpenDisposition where,
                        bool gesture) override {
    if (where == CEF_WOD_CURRENT_TAB) return false;
    if (gesture) owner_.QueueURL(url.ToWString(), where == CEF_WOD_NEW_BACKGROUND_TAB);
    return true;
  }
  bool OnBeforeBrowse(Web, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> req, bool, bool) override {
    if (!frame->IsMain()) return false;
    const Text url = req->GetURL().ToWString();
    if (id_ == kSpare) return url != L"about:blank";
    if (WebUrl(url)) {
      if (auto t = owner_.Get(id_); t && !t->navigating) {
        t->navigating = true;
        t->progress = 0;
        owner_.RedrawTab(id_);
      }
      return false;
    }
    if (owner_.Visible(id_)) owner_.Notify(L"Only HTTP and HTTPS pages are allowed");
    return true;
  }

  // Runs on CEF's IO thread. Never access window state or a tab here.
  CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(Web, CefRefPtr<CefFrame>,
                                                                 CefRefPtr<CefRequest> request,
                                                                 bool navigation, bool download,
                                                                 const CefString& origin, bool&) override {
    if (!shield_->enabled || navigation || download || origin.empty()) return nullptr;
    CefURLParts parts, site;
    if (!CefParseURL(request->GetURL(), parts) || !CefParseURL(origin, site)) return nullptr;
    const auto host = CefString(&parts.host).ToString();
    const auto from = CefString(&site.host).ToString();
    if (bb_tracker(reinterpret_cast<const uint8_t*>(host.data()), host.size(),
                   reinterpret_cast<const uint8_t*>(from.data()), from.size()) &&
        !blood_last_trap_code())
      return new Filter(shield_);
    return nullptr;
  }
  void OnRenderProcessTerminated(Web, TerminationStatus, int, const CefString&) override {
    if (auto t = owner_.Get(id_)) {
      t->error = L"This tab stopped unexpectedly";
      t->loading = t->navigating = t->frozen = t->wantFrozen = false;
      t->transition = 0;
      t->probe = {};
      owner_.Layout();
    }
  }
  void OnStatusMessage(Web, const CefString& value) override {
    if (!owner_.Foreground(id_)) return;
    auto url = value.ToWString();
    owner_.ShowStatus(WebUrl(url) ? url : L"");
  }
  void OnLoadingProgressChange(Web, double progress) override {
    auto t = owner_.Get(id_);
    if (!t || !t->navigating) return;
    if (static_cast<int>(t->progress * 50) != static_cast<int>(progress * 50)) {
      t->progress = std::clamp(progress, 0.0, 1.0);
      if (owner_.Visible(id_) && t->loading) owner_.RedrawProgress();
    }
  }
  void OnFaviconURLChange(Web web, const std::vector<CefString>& urls) override {
    auto t = owner_.Get(id_);
    if (!t || id_ == kSpare || t->closing || t->icon) return;
    const auto origin = Origin(t->page.url);
    if (origin.empty()) return;
    for (auto& url : urls) {
      if (origin != Origin(url.ToWString())) continue;
      t->icon = std::make_shared<SiteIcon>();
      t->icon->url = url.ToWString();
      // Only use the page's same-origin icon, without credentials.
      web->GetHost()->DownloadImage(url, true, 32, false, new ReceivedIcon(t->icon, owner_.window()));
      break;
    }
  }
  void OnAddressChange(Web, CefRefPtr<CefFrame> frame, const CefString& url) override {
    if (frame->IsMain()) owner_.AddressChanged(id_, url.ToWString());
  }
  void OnTitleChange(Web, const CefString& title) override {
    owner_.TitleChanged(id_, title.ToWString().substr(0, 512));
  }
  void OnFullscreenModeChange(Web, bool on) override { owner_.FullscreenChanged(id_, on); }
  void OnMediaAccessChange(Web, bool video, bool audio) override {
    if (auto t = owner_.Get(id_)) {
      t->capturing = video || audio;
      owner_.Redraw();
    }
  }
  void OnLoadingStateChange(Web, bool loading, bool back, bool forward) override {
    if (auto t = owner_.Get(id_)) {
      if (loading) {
        t->progress = 0;
        t->committed = false;
        t->probe = {};
        if (t->frozen || t->transition) SetLifecycle(*t, false);
      }
      const bool controlsChanged = t->back != back || t->forward != forward;
      t->loading = loading;
      t->back = back;
      t->forward = forward;
      // An iframe starting or finishing a request must not replace Reload
      // with Stop or invalidate the entire native window.
      const bool finished = !loading && t->navigating;
      if (finished) {
        t->navigating = false;
        owner_.Loaded(id_);
      }
      if (finished || controlsChanged) owner_.RedrawTab(id_);
    }
  }
  void OnLoadStart(Web, CefRefPtr<CefFrame> frame, TransitionType) override {
    if (frame->IsMain()) {
      if (auto t = owner_.Get(id_)) {
        t->navigating = t->committed = true;
        t->attachment = false;
        if (!t->error.empty()) {
          t->error.clear();
          owner_.Layout();
        }
      }
    }
  }
  void OnLoadError(Web, CefRefPtr<CefFrame> frame, ErrorCode code, const CefString& why,
                   const CefString& url) override {
    if (!frame->IsMain()) return;
    if (auto t = owner_.Get(id_)) {
      t->committed = false;
      if (code == ERR_ABORTED) return;
      t->error = why.ToWString();
      if (WebUrl(url.ToWString())) owner_.AddressChanged(id_, url.ToWString());
      owner_.Layout();
    }
  }

  bool OnSetFocus(Web, FocusSource source) override {
    return !owner_.Visible(id_) || (source == FOCUS_SOURCE_NAVIGATION && owner_.Typing());
  }
  void OnGotFocus(Web) override { owner_.Focused(id_); }
  bool OnPreKeyEvent(Web, const CefKeyEvent& event, CefEventHandle, bool*) override {
    if (event.type != KEYEVENT_RAWKEYDOWN) return false;
    return owner_.Keys(event.windows_key_code, event.modifiers & EVENTFLAG_CONTROL_DOWN,
                       event.modifiers & EVENTFLAG_SHIFT_DOWN, event.modifiers & EVENTFLAG_ALT_DOWN);
  }
  void OnFindResult(Web, int, int count, const CefRect&, int active, bool final) override {
    if (final) owner_.FindResult(id_, active, count);
  }
  bool OnBeforeDownload(Web, CefRefPtr<CefDownloadItem> item, const CefString& suggested,
                        CefRefPtr<CefBeforeDownloadCallback> callback) override {
    if (!item->IsValid()) return false;
    if (auto t = owner_.Get(id_); t && (t->page.url == item->GetOriginalUrl().ToWString() ||
                                        t->page.url == item->GetURL().ToWString())) {
      t->attachment = true;
      owner_.SaveSoon();
    }
    const auto& prefs = owner_.prefs();
    auto target = downloads_.Begin(item->GetId(), prefs.TextFor(Pref::DownloadFolder), suggested.ToWString(),
                                   prefs.Get(Pref::AskDownload) != 0);
    callback->Continue(target.path, target.ask);
    if (prefs.Get(Pref::ShowDownloads)) owner_.ShowDownloads();
    return true;
  }
  void OnDownloadUpdated(Web, CefRefPtr<CefDownloadItem> item,
                         CefRefPtr<CefDownloadItemCallback> callback) override {
    if (!item->IsValid()) return;
    Text saved;
    if (item->IsComplete() || item->IsCanceled() || item->IsInterrupted())
      saved = downloads_.Finish(item->GetId(), item->IsComplete());
    owner_.UpdateDownload(id_, item, callback, saved);
    if (!saved.empty() && saved == item->GetFullPath().ToWString())
      owner_.Notify(L"File saved in a subfolder. See Downloads.");
  }

 private:
  Browser& owner_;
  // The UI thread can assign the unused blank renderer to a real tab once.
  std::shared_ptr<int> key_;
  const int& id_;
  std::shared_ptr<Shield> shield_;
  DownloadPolicy downloads_;
  IMPLEMENT_REFCOUNTING(Client);
};

// Freeze only after a successful media check. Unknown state leaves a page awake.
class MediaCheck final : public CefDevToolsMessageObserver {
 public:
  MediaCheck(Browser& owner, int id) : owner_(owner), id_(id) {}
  void OnDevToolsEvent(Web, const CefString& method, const void*, size_t) override {
    auto t = owner_.Get(id_);
    if (t && t->probe.Pending() &&
        (method == "Media.playerCreated" || method == "Media.playersCreated" ||
         method == "WebAudio.contextCreated"))
      t->probe.safe = false;
  }
  void OnDevToolsAgentDetached(Web) override {
    if (auto t = owner_.Get(id_)) {
      t->probe = {};
      t->transition = 0;
      t->wantFrozen = false;
    }
  }
  void OnDevToolsMethodResult(Web, int request, bool success, const void* data, size_t size) override {
    auto t = owner_.Get(id_);
    if (!t || !t->web || !request) return;
    if (request == t->transition) {
      t->transition = 0;
      if (success) {
        t->frozen = t->requestedFrozen;
        // The user may have switched to this page while freeze was in flight.
        if (t->frozen != t->wantFrozen) SetLifecycle(*t, t->wantFrozen);
      } else {
        t->wantFrozen = false;
        t->idleSince = GetTickCount64();
      }
      owner_.Redraw();
      return;
    }
    auto& probe = t->probe;
    if (request == probe.player)
      probe.player = 0;
    else if (request == probe.audio)
      probe.audio = 0;
    else if (request == probe.document) {
      probe.document = 0;
      auto json = success ? CefParseJSON(data, size, JSON_PARSER_RFC) : nullptr;
      auto object = json && json->GetType() == VTYPE_DICTIONARY ? json->GetDictionary() : nullptr;
      auto result = object ? object->GetDictionary("result") : nullptr;
      if (!result || result->GetType("value") != VTYPE_BOOL || !result->GetBool("value")) probe.safe = false;
    } else
      return;
    if (!success) probe.safe = false;
    if (!probe.Pending()) owner_.MediaResult(id_, probe.safe);
  }

 private:
  Browser& owner_;
  int id_;
  IMPLEMENT_REFCOUNTING(MediaCheck);
};
}  // namespace

CefRefPtr<CefClient> MakeClient(Browser& owner, std::shared_ptr<int> key) {
  return new Client(owner, std::move(key));
}

void ProbeMedia(Browser& owner, Tab& t) {
  auto host = t.web->GetHost();
  if (!t.observer) t.observer = host->AddDevToolsMessageObserver(new MediaCheck(owner, t.id));
  if (!t.observer) return;
  auto args = CefDictionaryValue::Create();
  args->SetString("expression", R"JS((() => {
    if (!document.hidden || window.frames.length || document.pictureInPictureElement ||
        navigator.mediaSession?.playbackState === 'playing') return false;
    const idle = root => {
      for (const node of root.querySelectorAll('*')) {
        if (node instanceof HTMLMediaElement && !node.paused && !node.ended) return false;
        if (node.shadowRoot && !idle(node.shadowRoot)) return false;
      }
      return true;
    };
    return idle(document);
  })())JS");
  args->SetBool("returnByValue", true);
  // Listen only for the duration of this check. A player may be detached
  // from the DOM, and Web Audio may not have an HTML media element at all.
  auto& probe = t.probe;
  probe = {};
  probe.player = host->ExecuteDevToolsMethod(0, "Media.enable", nullptr);
  probe.audio = host->ExecuteDevToolsMethod(0, "WebAudio.enable", nullptr);
  probe.document = host->ExecuteDevToolsMethod(0, "Runtime.evaluate", args);
  host->ExecuteDevToolsMethod(0, "Media.disable", nullptr);
  host->ExecuteDevToolsMethod(0, "WebAudio.disable", nullptr);
  if (!probe.player || !probe.audio || !probe.document) owner.MediaResult(t.id, false);
}

void SetLifecycle(Tab& tab, bool frozen) {
  tab.wantFrozen = frozen;
  if (tab.transition || tab.frozen == frozen) return;
  auto params = CefDictionaryValue::Create();
  params->SetString("state", frozen ? "frozen" : "active");
  tab.requestedFrozen = frozen;
  tab.transition = tab.web->GetHost()->ExecuteDevToolsMethod(0, "Page.setWebLifecycleState", params);
  if (!tab.transition) tab.wantFrozen = false;
}
}  // namespace blood
