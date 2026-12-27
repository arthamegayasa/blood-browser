#include "browser.h"

#include "include/views/cef_browser_view_delegate.h"
#include "include/views/cef_fill_layout.h"
#include "include/views/cef_window_delegate.h"

namespace blood {
namespace {
class PaneDelegate final : public CefWindowDelegate {
 public:
  cef_runtime_style_t GetWindowRuntimeStyle() override { return CEF_RUNTIME_STYLE_ALLOY; }
  bool IsFrameless(CefRefPtr<CefWindow>) override { return true; }
  bool CanResize(CefRefPtr<CefWindow>) override { return false; }
  bool CanMaximize(CefRefPtr<CefWindow>) override { return false; }
  bool CanMinimize(CefRefPtr<CefWindow>) override { return false; }

 private:
  IMPLEMENT_REFCOUNTING(PaneDelegate);
};

class PageDelegate final : public CefBrowserViewDelegate {
 public:
  cef_runtime_style_t GetBrowserRuntimeStyle() override { return CEF_RUNTIME_STYLE_ALLOY; }

 private:
  IMPLEMENT_REFCOUNTING(PageDelegate);
};
}  // namespace

// Share the native window and compositor for each visible pane. Each document
// still has its own CefBrowser, client, navigation stack and renderer policy.
bool Browser::Surface::Ensure(HWND parent, const RECT& area) {
  if (window) return true;
  auto host = CefWindow::CreateTopLevelWindow(new PaneDelegate);
  if (!host) return false;
  host->SetToFillLayout();
  auto hwnd = host->GetWindowHandle();
  // SetParent does not update WS_CHILD/WS_POPUP. Both windows are on the
  // browser UI thread and use the same per-monitor DPI awareness.
  auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  style &= ~(WS_POPUP | WS_OVERLAPPEDWINDOW);
  SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
  SetParent(hwnd, parent);
  if (GetParent(hwnd) != parent ||
      !SetWindowPos(hwnd, HWND_BOTTOM, area.left, area.top, area.right - area.left, area.bottom - area.top,
                    SWP_NOACTIVATE | SWP_FRAMECHANGED)) {
    host->Close();
    return false;
  }
  window = host;
  return true;
}

void Browser::Surface::Show(bool preserveFocus) {
  if (window->IsVisible()) return;
  // Showing a CEF host can otherwise take focus from an edit that the user
  // already reached while the first document was waiting for attachment.
  auto hwnd = window->GetWindowHandle();
  const bool restore = preserveFocus && !EnableWindow(hwnd, FALSE);
  window->Show();
  if (restore) EnableWindow(hwnd, TRUE);
}

size_t Browser::PageSlot(int id) const {
  // Focusing the other pane must not move either document.
  if (!split_ || (id != active_ && id != split_)) return 0;
  return (id == active_) == (Index(active_) < Index(split_)) ? 0 : 1;
}

bool Browser::CreatePage(Tab& tab, CefRefPtr<CefClient> client, const CefBrowserSettings& settings) {
  const bool visible = Visible(tab.id);
  auto area = PageRect(tab.id);
  auto& pane = surfaces_[PageSlot(tab.id)];
  // When Home or Settings covers both panes, CEF ignores child visibility
  // transitions in a hidden widget. Attach outside the client area instead.
  if (!visible && !pane.shown) OffsetRect(&area, -area.right, 0);
  if (!pane.Ensure(window_, area)) return false;
  if (visible) pane.Show(Typing());
  if (!visible && !pane.shown && !pane.window->IsVisible()) {
    auto hwnd = pane.window->GetWindowHandle();
    if (!SetWindowPos(hwnd, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
                      SWP_NOACTIVATE | SWP_NOZORDER))
      return false;
    pane.Show(true);
  }
  // Start each real navigation after placement, with the correct initial
  // visibility and viewport. Only the optional spare loads about:blank.
  const CefString initial = tab.id == kSpare ? tab.page.url : L"";
  tab.view = CefBrowserView::CreateBrowserView(client, initial, settings, nullptr, nullptr, new PageDelegate);
  if (!tab.view) return false;
  tab.view->SetVisible(visible);
  // CEF uses monitor DIPs independently of the native toolbar scale.
  tab.view->SetSize(CefSize(MulDiv(area.right - area.left, 96, systemDpi_),
                            MulDiv(area.bottom - area.top, 96, systemDpi_)));
  pane.window->AddChildView(tab.view);
  // OnAfterCreated runs during attachment, including for the spare. An
  // unattached browser cannot send the close callback that shutdown awaits.
  if (!tab.web) {
    ReleasePage(tab);
    return false;
  }
  if (!visible) {
    // The underlying WebContents is created on attachment. A view hidden
    // before that point alone can incorrectly start as document.visible.
    // Complete the transition before returning to the navigation loop.
    tab.view->SetVisible(true);
    tab.view->SetVisible(false);
  }
  if (visible || !pane.shown) LayoutPages();
  if (tab.id != kSpare) tab.web->GetMainFrame()->LoadURL(tab.page.url);
  return true;
}

void Browser::LayoutPages() {
  std::array<Tab*, 2> targets{};
  for (int id : {active_, split_}) {
    if (!id || !Visible(id)) continue;
    auto tab = Get(id);
    // SelectTab runs layout before a waiting page acquires its view. Keep
    // the pane mapped across that gap, while immediately hiding the old view.
    if (tab && !tab->page.url.empty() && tab->error.empty() && !tab->closing) targets[PageSlot(id)] = tab;
  }
  // Hide both previous views before moving one between panes.
  for (size_t i = 0; i < surfaces_.size(); ++i) {
    auto& pane = surfaces_[i];
    if (pane.shown && (!targets[i] || targets[i]->view != pane.shown)) {
      pane.shown->SetVisible(false);
      pane.shown = nullptr;
    }
    // Before the main window is shown, IsVisible() also reflects its hidden
    // parent. Clear the child's own visibility so it cannot cover Try again.
    if (!targets[i] && pane.window &&
        (GetWindowLongPtrW(pane.window->GetWindowHandle(), GWL_STYLE) & WS_VISIBLE))
      pane.window->Hide();
  }
  for (size_t i = 0; i < surfaces_.size(); ++i) {
    auto tab = targets[i];
    if (!tab || !tab->view) continue;
    auto& pane = surfaces_[i];
    const auto area = PageRect(tab->id);
    if (!pane.Ensure(window_, area)) {
      if (i == 1) {
        split_ = 0;
        Notify(L"Could not open a second pane");
        LayoutPages();
      } else {
        Notify(L"Could not open the browser window");
      }
      return;
    }
    auto hwnd = pane.window->GetWindowHandle();
    RECT bounds{};
    GetWindowRect(hwnd, &bounds);
    MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&bounds), 2);
    const bool resized = !EqualRect(&bounds, &area);
    if (resized)
      SetWindowPos(hwnd, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
    const bool changed = !pane.shown;
    if (changed) {
      auto previous = tab->view->GetWindow();
      if (previous && !previous->IsSame(pane.window)) {
        previous->RemoveChildView(tab->view);
        pane.window->AddChildView(tab->view);
      }
      pane.shown = tab->view;
      pane.shown->SetVisible(true);
    }
    pane.Show(Typing());
    if (changed || resized) pane.window->Layout();
  }
}

void Browser::ReleasePage(Tab& tab) {
  auto view = tab.view;
  if (!view) return;
  for (auto& pane : surfaces_)
    if (pane.shown == view) pane.shown = nullptr;
  tab.view = nullptr;
  if (auto window = view->GetWindow()) window->RemoveChildView(view);
}

void Browser::CloseSurfaces() {
  for (auto& pane : surfaces_) {
    if (pane.window) pane.window->Close();
    pane = {};
  }
}
}  // namespace blood
