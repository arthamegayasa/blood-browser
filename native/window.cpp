#include "browser.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <windowsx.h>

namespace blood {
using A = Action;
using P = Panel;
namespace {
void Place(HWND wnd, int x, int y, int w, int h, bool show) {
  if (!wnd) return;
  if (!show) {
    if (GetWindowLongPtrW(wnd, GWL_STYLE) & WS_VISIBLE) ShowWindow(wnd, SW_HIDE);
    return;
  }
  if (GetWindowLongPtrW(wnd, GWL_STYLE) & WS_VISIBLE) {
    RECT bounds;
    if (GetWindowRect(wnd, &bounds)) {
      MapWindowPoints(nullptr, GetParent(wnd), reinterpret_cast<POINT*>(&bounds), 2);
      if (bounds.left == x && bounds.top == y && bounds.right - x == w && bounds.bottom - y == h) return;
    }
  }
  SetWindowPos(wnd, nullptr, x, y, std::max(1, w), std::max(1, h),
               SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
LRESULT CALLBACK StatusProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
  if (msg == WM_NCHITTEST) return HTTRANSPARENT;
  return DefSubclassProc(hwnd, msg, wp, lp);
}
bool Down(int key) { return (GetKeyState(key) & 0x8000) != 0; }
}  // namespace

int Browser::Start(HINSTANCE instance, const Launch& launch) {
  if (!store_.Open(launch.profile)) {
    MessageBoxW(nullptr, store_.Error().c_str(), L"Cannot open the Blood profile", MB_ICONERROR);
    return 4;
  }
  WNDCLASSEXW cls{};
  cls.cbSize = sizeof(cls);
  cls.lpfnWndProc = WindowProc;
  cls.hInstance = instance;
  cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
  cls.lpszClassName = L"BloodWindow";
  if (!RegisterClassExW(&cls)) return 5;
  RECT desktop;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &desktop, 0);
  int w = std::min<int>(launch.width, desktop.right - desktop.left);
  int h = std::min<int>(launch.height, desktop.bottom - desktop.top);
  HWND hwnd = CreateWindowExW(
      WS_EX_APPWINDOW, cls.lpszClassName, L"Blood",
      WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
      (desktop.right + desktop.left - w) / 2, (desktop.bottom + desktop.top - h) / 2, w, h, nullptr, nullptr,
      instance, this);
  if (!hwnd) return 6;
  dpi_ = GetDpiForWindow(window_);
  SetWindowPos(window_, nullptr, 0, 0, 0, 0,
               SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_WIN95_CLASSES};
  InitCommonControlsEx(&controls);
  tooltip_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                             WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
                             CW_USEDEFAULT, CW_USEDEFAULT, window_, nullptr, instance, nullptr);
  if (tooltip_) {
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.hwnd = window_;
    ti.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    ti.uId = 1;
    ti.lpszText = const_cast<wchar_t*>(L"Blood");
    SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, Px(340));
  }
  auto edit = [&](int id) {
    auto control =
        CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, 0, 0, 1, 1,
                        window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    SetWindowSubclass(control, EditProc, id, reinterpret_cast<DWORD_PTR>(this));
    SendMessageW(control, EM_SETLIMITTEXT, 8192, 0);
    return control;
  };
  address_ = edit(10);
  search_ = edit(11);
  filter_ = edit(12);
  find_ = edit(13);
  status_ = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, L"STATIC", L"",
                            WS_CHILD | SS_CENTERIMAGE | SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX, 0, 0, 0, 0,
                            window_, nullptr, instance, nullptr);
  if (status_) SetWindowSubclass(status_, StatusProc, 1, 0);
  StartTabs(launch);
  ResizeFonts();
  Layout();
  ShowWindow(window_, SW_SHOWNORMAL);
  // Let CEF start navigation before dispatching the first paint.
  if (Active()->page.url.empty()) UpdateWindow(window_);
  SetTimer(window_, kPulse, 2000, nullptr);
  if (Active()->page.url.empty()) SetFocus(search_);
  return 0;
}

void Browser::ResizeFonts() {
  auto font = [&](int size) {
    return CreateFontW(-Px(size), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                       L"Segoe UI");
  };
  auto prev = font_, oldSearch = searchFont_;
  font_ = font(14);
  searchFont_ = font(17);
  for (HWND edit : {address_, search_, filter_, find_}) {
    SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(edit == search_ ? searchFont_ : font_), TRUE);
    SetWindowTheme(edit, dark_ ? L"DarkMode_Explorer" : L"Explorer", nullptr);
  }
  SendMessageW(status_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
  if (prev) DeleteObject(prev);
  if (oldSearch) DeleteObject(oldSearch);
  if (editBrush_) DeleteObject(editBrush_);
  if (searchBrush_) DeleteObject(searchBrush_);
  editBrush_ = CreateSolidBrush(dark_ ? RGB(39, 40, 46) : RGB(238, 239, 242));
  searchBrush_ = CreateSolidBrush(dark_ ? RGB(36, 36, 42) : RGB(255, 255, 255));
  BOOL dark = dark_;
  DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
  canvas_.reset();
}

void Browser::Tooltip(bool show) {
  if (!tooltip_) return;
  TOOLINFOW ti{};
  ti.cbSize = sizeof(ti);
  ti.hwnd = window_;
  ti.uId = 1;
  if (show) {
    const auto hit = HitTest(mouse_);
    if (!hit || hit->tip.empty()) return;
    tooltipText_ = hit->tip;
    ti.lpszText = tooltipText_.data();
    SendMessageW(tooltip_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
    POINT at{Px(mouse_.x + 6), Px(mouse_.y + 20)};
    ClientToScreen(window_, &at);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &mi)) {
      auto size = SendMessageW(tooltip_, TTM_GETBUBBLESIZE, 0, reinterpret_cast<LPARAM>(&ti));
      at.x = std::clamp<LONG>(at.x, mi.rcWork.left, std::max(mi.rcWork.left, mi.rcWork.right - LOWORD(size)));
      if (at.y + HIWORD(size) > mi.rcWork.bottom) at.y -= Px(30) + HIWORD(size);
    }
    SendMessageW(tooltip_, TTM_TRACKPOSITION, 0, MAKELPARAM(at.x, at.y));
  }
  SendMessageW(tooltip_, TTM_TRACKACTIVATE, show, reinterpret_cast<LPARAM>(&ti));
}

void Browser::Redraw() {
  if (window_ && !shuttingDown_) InvalidateRect(window_, nullptr, FALSE);
}

void Browser::RedrawProgress() {
  if (fullscreen_ || shuttingDown_) return;
  RECT area{Px(left_), Px(top_ - 3), Px(width_), Px(top_ + 1)};
  InvalidateRect(window_, &area, FALSE);
}

void Browser::RedrawTab(int id) {
  if (id == kSpare || shuttingDown_) return;
  if (Visible(id)) {
    Redraw();
    return;
  }
  if (fullscreen_) return;
  const RECT area = barY_ ? RECT{0, 0, Px(width_), Px(barY_)} : RECT{0, 0, Px(left_), Px(height_)};
  InvalidateRect(window_, &area, FALSE);
}

void Browser::RedrawPanel() {
  if (!pane_ || shuttingDown_) return;
  RECT area{Px(width_ - pane_), Px(top_), Px(width_), Px(height_)};
  InvalidateRect(window_, &area, FALSE);
}

void Browser::ShowStatus(const Text& message) {
  if (!status_ || shuttingDown_) return;
  if (!notice_.empty() && notice_ != message) return;
  if (message.empty() || !Active() || Active()->page.url.empty() || !Active()->error.empty()) {
    ShowWindow(status_, SW_HIDE);
    return;
  }
  auto box = PageRect(active_);
  auto line = L"  " + message.substr(0, 1024) + L"  ";
  HDC dc = GetDC(window_);
  auto old = SelectObject(dc, font_);
  SIZE size{};
  GetTextExtentPoint32W(dc, line.c_str(), static_cast<int>(line.size()), &size);
  SelectObject(dc, old);
  ReleaseDC(window_, dc);
  SetWindowTextW(status_, line.c_str());
  SetWindowPos(status_, HWND_TOP, box.left, box.bottom - Px(26),
               std::min<LONG>(box.right - box.left, size.cx + Px(5)), Px(26),
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

void Browser::Notify(const Text& msg) {
  notice_ = msg;
  ShowStatus(msg);
  SetTimer(window_, kNotice, 2400, nullptr);
  Redraw();
}

RECT Browser::PageRect(int id) const {
  int x = left_, y = top_, right = width_ - pane_, bottom = height_;
  if (split_) {
    int mid = (x + right) / 2;
    const bool first = Index(active_) < Index(split_);
    if ((id == active_) == first)
      right = mid - 2;
    else
      x = mid + 2;
  }
  return {Px(x), Px(y), Px(std::max(x + 1, right)), Px(std::max(y + 1, bottom))};
}

RECT Browser::HomeSearchRect() const {
  const int area = width_ - left_ - pane_;
  const int box = std::min(590, area - 62);
  const int x = left_ + area / 2 - box / 2;
  const int y = top_ + std::max(145, (height_ - top_) * 43 / 100);
  return {x, y, x + box, y + 58};
}

void Browser::LayoutPage(Tab& tab) {
  auto wnd = tab.Handle();
  if (!wnd) return;
  bool show = Visible(tab.id) && tab.error.empty() && !tab.closing;
  auto boxRect = PageRect(tab.id);
  // Minimize the inner Alloy widget while preserving its viewport size.
  // SW_HIDE alone can switch document.visibilityState back to visible.
  if (show)
    Place(wnd, boxRect.left, boxRect.top, boxRect.right - boxRect.left, boxRect.bottom - boxRect.top, true);
  if (auto widget = FindWindowExW(wnd, nullptr, L"Chrome_WidgetWin_1", nullptr)) {
    if (show && IsIconic(widget)) {
      // A minimized widget remembers its old width even if the CEF host
      // changed size in the background. Restore it without stealing focus.
      ShowWindow(widget, SW_SHOWNOACTIVATE);
      RECT client{};
      if (GetClientRect(wnd, &client)) Place(widget, 0, 0, client.right, client.bottom, true);
    }
    if (!show && !IsIconic(widget)) ShowWindow(widget, SW_SHOWMINNOACTIVE);
  }
  if (!show)
    Place(wnd, -20000, boxRect.top, boxRect.right - boxRect.left, boxRect.bottom - boxRect.top, true);
}

void Browser::Layout() {
  if (!address_ || shuttingDown_) return;
  if (status_ && IsWindowVisible(status_)) ShowWindow(status_, SW_HIDE);
  RECT r;
  GetClientRect(window_, &r);
  width_ = Dip(r.right);
  height_ = Dip(r.bottom);
  const bool rail = !fullscreen_ && !horizontal_ && width_ >= 850;
  left_ = rail ? 226 : 0;
  barY_ = !fullscreen_ && !rail ? 38 : 0;
  top_ = fullscreen_ ? 0 : barY_ + 56 + (finding_ ? 44 : 0);
  pane_ = panel_ == P::None ? 0 : std::min(350, std::max(270, width_ - left_ - 360));
  const int toolbarEnd = width_ - (barY_ ? 0 : 132);
  const int start = left_ + (rail ? 120 : 156);
  const int end = toolbarEnd - 116;
  Place(address_, Px(start + 36), Px(barY_ + 18), Px(end - start - 76), Px(21), !fullscreen_);
  const auto search = HomeSearchRect();
  const int box = search.right - search.left;
  const auto t = Active();
  bool home = t && t->page.url.empty() && !split_;
  Place(search_, Px(search.left + 54), Px(search.top + 17), Px(box - 113), Px(26), home && box > 145);
  Place(filter_, Px(width_ - pane_ + 28), Px(top_ + 66), Px(pane_ - 56), Px(21),
        panel_ != P::None && panel_ != P::Settings && panel_ != P::Performance);
  Place(find_, Px(left_ + 22), Px(top_ - 32), Px(std::min(300, width_ - left_ - 216)), Px(22), finding_);
  for (auto& item : tabs_) LayoutPage(*item);
  visibleTabs_ = barY_ ? std::max(1, (width_ - 245) / 160) : std::max(1, (height_ - 357) / 38);
  visibleRows_ =
      std::max(1, (height_ - top_ - ((panel_ == P::Settings || panel_ == P::Performance) ? 74 : 115)) / 56);
  Redraw();
}

void Browser::PositionTabs() {
  int i = 0, pos = 0;
  const int space = Workspace();
  for (auto& t : tabs_)
    if (t->page.workspace == space) {
      if (t->id == active_) pos = i;
      ++i;
    }
  if (pos < tabOffset_) tabOffset_ = pos;
  if (pos >= tabOffset_ + visibleTabs_) tabOffset_ = pos - visibleTabs_ + 1;
  tabOffset_ = std::clamp(tabOffset_, 0, std::max(0, i - visibleTabs_));
  Redraw();
}

void Browser::Scroll(int delta) {
  if (panel_ != P::None && mouse_.x >= width_ - pane_) {
    panelOffset_ =
        std::clamp(panelOffset_ + delta, 0, std::max(0, static_cast<int>(rows_.size()) - visibleRows_));
  } else {
    int n = 0;
    for (auto& t : tabs_)
      if (t->page.workspace == Workspace()) ++n;
    tabOffset_ = std::clamp(tabOffset_ + delta, 0, std::max(0, n - visibleTabs_));
  }
  Redraw();
}

void Browser::FocusPage() {
  if (auto t = Active()) {
    if (t->page.url.empty())
      SetFocus(search_);
    else if (t->web && t->error.empty())
      t->web->GetHost()->SetFocus(true);
    else
      SetFocus(window_);
  }
}

void Browser::EditAddress(bool focus) {
  if (auto t = Active()) {
    tabBookmarked_ = !t->page.url.empty() && store_.IsBookmarked(t->page.url);
    SetWindowTextW(address_, t->page.url.c_str());
    if (focus) {
      if (fullscreen_) ToggleFullscreen();
      SetFocus(address_);
      SendMessageW(address_, EM_SETSEL, 0, -1);
    }
  }
  Redraw();
}

void Browser::ToggleFullscreen() {
  if (!fullscreen_) {
    previous_.length = sizeof(previous_);
    GetWindowPlacement(window_, &previous_);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &mi);
    fullscreen_ = true;
    panel_ = P::None;
    split_ = 0;
    SetWindowLongPtrW(window_, GWL_STYLE, WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN);
    SetWindowPos(window_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                 mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                 SWP_FRAMECHANGED);
  } else {
    fullscreen_ = false;
    SetWindowLongPtrW(window_, GWL_STYLE,
                      WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_VISIBLE |
                          WS_CLIPCHILDREN);
    SetWindowPlacement(window_, &previous_);
    SetWindowPos(window_, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
  }
  Layout();
}

void Browser::FullscreenChanged(int id, bool on) {
  if (active_ == id && fullscreen_ != on) ToggleFullscreen();
}

const Hit* Browser::HitTest(POINT pt) const {
  for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
    if (PtInRect(&it->rect, pt)) return &*it;
  return nullptr;
}
}  // namespace blood

namespace blood {
LRESULT CALLBACK Browser::WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  auto self = reinterpret_cast<Browser*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    self = static_cast<Browser*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->window_ = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  return self ? self->Message(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK Browser::EditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ptr) {
  auto& app = *reinterpret_cast<Browser*>(ptr);
  if ((msg == WM_PAINT || msg == WM_PRINTCLIENT) && GetWindowTextLengthW(hwnd) == 0) {
    const auto result = DefSubclassProc(hwnd, msg, wp, lp);
    const bool paint = msg == WM_PAINT;
    HDC dc = paint ? GetDC(hwnd) : reinterpret_cast<HDC>(wp);
    if (!dc) return result;
    const int saved = SaveDC(dc);
    RECT box{};
    GetClientRect(hwnd, &box);
    box.left += app.Px(2);
    const wchar_t* hint = hwnd == app.search_    ? L"Search the web or enter an address"
                          : hwnd == app.address_ ? L"Search or enter address"
                          : hwnd == app.find_    ? L"Find in page"
                                                 : L"Search";
    SelectObject(dc, hwnd == app.search_ ? app.searchFont_ : app.font_);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, app.dark_ ? RGB(169, 170, 185) : RGB(90, 92, 110));
    DrawTextW(dc, hint, -1, &box, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    RestoreDC(dc, saved);
    if (paint) ReleaseDC(hwnd, dc);
    return result;
  }
  if (msg == WM_KEYDOWN) {
    if (wp == VK_RETURN) {
      if (hwnd == app.filter_)
        app.OpenRow(app.selected_);
      else if (hwnd == app.find_)
        app.Find(!Down(VK_SHIFT));
      else
        app.Go(hwnd);
      return 0;
    }
    if (hwnd == app.filter_ && (wp == VK_DOWN || wp == VK_UP)) {
      const int size = static_cast<int>(app.rows_.size());
      if (size) {
        app.selected_ = (app.selected_ + (wp == VK_DOWN ? 1 : size - 1)) % size;
        app.panelOffset_ = std::clamp(app.panelOffset_, app.selected_ - app.visibleRows_ + 1, app.selected_);
        app.RedrawPanel();
      }
      return 0;
    }
    if (wp == 'A' && Down(VK_CONTROL) && !Down(VK_SHIFT) && !Down(VK_MENU)) {
      SendMessageW(hwnd, EM_SETSEL, 0, -1);
      return 0;
    }
    if (app.Keys(static_cast<int>(wp), Down(VK_CONTROL), Down(VK_SHIFT), Down(VK_MENU))) return 0;
  }
  if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB || wp == 1)) return 0;
  if (msg == WM_LBUTTONDOWN && hwnd == app.address_ && GetFocus() != hwnd) {
    SetFocus(hwnd);
    SendMessageW(hwnd, EM_SETSEL, 0, -1);
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT Browser::Message(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_NCPAINT:
      return 0;
    case WM_NCACTIVATE:
      return TRUE;
    case WM_NCCALCSIZE:
      if (wp) {
        if (IsZoomed(window_) && !fullscreen_) {
          auto& rc = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0];
          MONITORINFO mi{};
          mi.cbSize = sizeof(mi);
          GetMonitorInfoW(MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST), &mi);
          rc = mi.rcWork;
        }
        return 0;
      }
      break;
    case WM_NCHITTEST: {
      if (fullscreen_) return HTCLIENT;
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(window_, &pt);
      pt = {Dip(pt.x), Dip(pt.y)};
      if (!IsZoomed(window_)) {
        bool left = pt.x < 5, right = pt.x >= width_ - 5, top = pt.y < 5, bottom = pt.y >= height_ - 5;
        if (left) return top ? HTTOPLEFT : bottom ? HTBOTTOMLEFT : HTLEFT;
        if (right) return top ? HTTOPRIGHT : bottom ? HTBOTTOMRIGHT : HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;
      }
      if (pt.y < (barY_ ? 38 : 50) && !HitTest(pt)) return HTCAPTION;
      return HTCLIENT;
    }
    case WM_GETMINMAXINFO: {
      auto limits = reinterpret_cast<MINMAXINFO*>(lp);
      limits->ptMinTrackSize = {Px(730), Px(500)};
      return 0;
    }
    case WM_DPICHANGED: {
      dpi_ = LOWORD(wp);
      auto rc = reinterpret_cast<RECT*>(lp);
      ResizeFonts();
      SetWindowPos(window_, nullptr, rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      Layout();
      return 0;
    }
    case WM_SIZE:
      if (wp != SIZE_MINIMIZED) {
        Layout();
        PositionTabs();
      }
      return 0;
    case WM_PAINT:
      Paint();
      return 0;
    case WM_PRINT:
    case WM_PRINTCLIENT:
      Paint(reinterpret_cast<HDC>(wp));
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
      if (Keys(static_cast<int>(wp), Down(VK_CONTROL), Down(VK_SHIFT), Down(VK_MENU))) return 0;
      break;
    case WM_CTLCOLORSTATIC:
      if (reinterpret_cast<HWND>(lp) != status_) break;
      [[fallthrough]];
    case WM_CTLCOLOREDIT: {
      auto dc = reinterpret_cast<HDC>(wp);
      bool home = reinterpret_cast<HWND>(lp) == search_;
      SetTextColor(dc, dark_ ? RGB(241, 241, 245) : RGB(24, 25, 29));
      SetBkColor(dc, home ? (dark_ ? RGB(36, 36, 42) : RGB(255, 255, 255))
                          : (dark_ ? RGB(39, 40, 46) : RGB(238, 239, 242)));
      return reinterpret_cast<LRESULT>(home ? searchBrush_ : editBrush_);
    }
    case WM_COMMAND: {
      if (LOWORD(wp) == 34016 && !lp) {
        SelectAction(A::Next);
        return 0;
      }
      auto edit = reinterpret_cast<HWND>(lp);
      if (HIWORD(wp) == EN_CHANGE && !changingEdit_) {
        if (edit) InvalidateRect(edit, nullptr, TRUE);
        if (edit == filter_) {
          selected_ = panelOffset_ = 0;
          BuildRows();
          RedrawPanel();
        }
        if (edit == find_ && finding_) Find(true);
      }
      if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) {
        if (edit == address_) {
          editing_ = HIWORD(wp) == EN_SETFOCUS;
          if (!editing_ && !shuttingDown_) EditAddress();
        }
        Redraw();
      }
      return 0;
    }
    case WM_TIMER:
      if (wp == kSave) Save();
      if (wp == kPulse) Tick();
      if (wp == kDrain) DrainStartup();
      if (wp == kPrepare) {
        KillTimer(window_, kPrepare);
        PrepareRenderer();
      }
      if (wp == kNotice) {
        KillTimer(window_, kNotice);
        notice_.clear();
        ShowStatus(L"");
        Redraw();
      }
      return 0;
    case WM_MOUSEMOVE: {
      mouse_ = {Dip(GET_X_LPARAM(lp)), Dip(GET_Y_LPARAM(lp))};
      auto hit = HitTest(mouse_);
      int index = hit ? static_cast<int>(hit - hits_.data()) : -1;
      if (index != hover_) {
        Tooltip(false);
        if (!IsRectEmpty(&hoverRect_)) InvalidateRect(window_, &hoverRect_, FALSE);
        SetRectEmpty(&hoverRect_);
        for (const auto& area : hits_) {
          if (!PtInRect(&area.rect, mouse_)) continue;
          const auto& box = area.rect;
          RECT px{Px(box.left - 2), Px(box.top - 2), Px(box.right + 2), Px(box.bottom + 2)};
          UnionRect(&hoverRect_, &hoverRect_, &px);
        }
        if (!IsRectEmpty(&hoverRect_)) InvalidateRect(window_, &hoverRect_, FALSE);
        hover_ = index;
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE | TME_HOVER, window_, 530};
        TrackMouseEvent(&track);
      }
      return 0;
    }
    case WM_MOUSEHOVER:
      Tooltip(true);
      return 0;
    case WM_MOUSELEAVE:
      Tooltip(false);
      mouse_ = {-1, -1};
      hover_ = -1;
      Redraw();
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT && HitTest(mouse_)) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
      }
      break;
    case WM_MOUSEWHEEL:
      Scroll(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -2 : 2);
      return 0;
    case WM_XBUTTONUP:
      SelectAction(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? A::Back : A::Forward);
      return TRUE;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
      Tooltip(false);
      POINT pt{Dip(GET_X_LPARAM(lp)), Dip(GET_Y_LPARAM(lp))};
      if (auto hit = HitTest(pt)) {
        auto [box, action, param, tip] = *hit;
        if (msg == WM_LBUTTONUP)
          SelectAction(action, param);
        else if (action == A::Activate || action == A::CloseTab) {
          if (msg == WM_MBUTTONUP)
            RequestClose(param);
          else
            Menu(A::MoreTabs, param);
        } else if (action == A::QuickLink && msg == WM_RBUTTONUP)
          SelectAction(A::EditQuickLink, param);
      } else if (msg == WM_LBUTTONUP && panel_ != P::None && pt.x < width_ - pane_)
        SetPanel(P::None);
      return 0;
    }
    case kCommand:
      SelectAction(static_cast<A>(wp), static_cast<int>(lp));
      return 0;
    case kNewPage:
      if (!queued_.empty()) {
        auto [url, background] = queued_.front();
        queued_.pop_front();
        Add({url, {}, false, Workspace()}, !background);
      }
      return 0;
    case kFinalize:
      if (auto t = Get(static_cast<int>(wp)); t && t->Handle()) DestroyWindow(t->Handle());
      return 0;
    case kClosed:
      Remove(static_cast<int>(wp));
      return 0;
    case WM_CLOSE:
      Exit();
      return 0;
    case WM_ENDSESSION:
      if (wp && !shuttingDown_) Save();
      return 0;
    case WM_DESTROY:
      canvas_.reset();
      for (HGDIOBJ object : {static_cast<HGDIOBJ>(font_), static_cast<HGDIOBJ>(searchFont_),
                             static_cast<HGDIOBJ>(editBrush_), static_cast<HGDIOBJ>(searchBrush_)})
        if (object) DeleteObject(object);
      CefQuitMessageLoop();
      return 0;
  }
  return DefWindowProcW(window_, msg, wp, lp);
}

void Browser::Menu(A action, int id) {
  auto menu = CreatePopupMenu();
  std::vector<std::pair<A, int>> ids;
  auto item = [&](Text label, A cmd, int value = 0) {
    ids.emplace_back(cmd, value);
    AppendMenuW(menu, MF_STRING, ids.size(), label.c_str());
  };
  auto line = [&] { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); };
  if (action == A::WorkMenu) {
    int n = 0;
    for (auto label : kWorkspaces) item(label, A::Workspace, n++);
    line();
    n = 0;
    for (auto label : kWorkspaces) item(Text(L"Move active tab to ") + label, A::SendToSpace, n++);
  } else if (action == A::MoreTabs && Get(id)) {
    auto t = Get(id);
    item(t->page.pinned ? L"Unpin tab" : L"Pin tab", A::Pin, id);
    item(L"Duplicate", A::Duplicate, id);
    item(L"Copy address", A::CopyURL, id);
    item(t->muted ? L"Unmute tab" : L"Mute tab", A::Mute, id);
    item(split_ ? L"Leave split view" : L"Split view with this tab", A::Split, id);
    line();
    item(L"Close tab\tCtrl+W", A::CloseTab, id);
    item(L"Reopen closed tab\tCtrl+Shift+T", A::Reopen);
  } else {
    item(L"New tab\tCtrl+T", A::NewTab);
    item(L"Reopen closed tab\tCtrl+Shift+T", A::Reopen);
    item(L"Search tabs\tCtrl+E", A::Tabs);
    item(L"Commands\tCtrl+K", A::Commands);
    item(L"Workspaces", A::WorkMenu);
    line();
    item(L"Bookmarks\tCtrl+B", A::Bookmarks);
    item(L"History\tCtrl+H", A::History);
    item(L"Downloads\tCtrl+J", A::Downloads);
    line();
    item(L"Find in page\tCtrl+F", A::Find);
    item(L"Print\tCtrl+P", A::Print);
    item(L"Zoom in\tCtrl++", A::ZoomIn);
    item(L"Zoom out\tCtrl+-", A::ZoomOut);
    item(L"Reset zoom\tCtrl+0", A::ZoomReset);
    item(L"Full screen\tF11", A::Fullscreen);
    item(horizontal_ ? L"Use vertical tabs" : L"Use horizontal tabs", A::SwitchLayout);
    line();
    item(L"Performance", A::Performance);
    item(L"Settings\tCtrl+,", A::Settings);
  }
  POINT pt;
  GetCursorPos(&pt);
  int picked = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, window_, nullptr);
  DestroyMenu(menu);
  if (picked > 0) Schedule(ids[picked - 1].first, ids[picked - 1].second);
}
}  // namespace blood
