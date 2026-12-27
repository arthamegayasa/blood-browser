#include "ui.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <utility>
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
  if (!prefs_.Load(store_)) {
    MessageBoxW(nullptr, L"Could not read preferences. Your profile has not been reset.", L"Blood",
                MB_ICONERROR);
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
  systemDpi_ = dpi_ = GetDpiForWindow(window_);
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
  matches_.list = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS | SS_NOTIFY, 0,
                                  0, 0, 0, window_, reinterpret_cast<HMENU>(14), instance, nullptr);
  if (matches_.list &&
      !SetWindowSubclass(matches_.list, SuggestionProc, 14, reinterpret_cast<DWORD_PTR>(this))) {
    DestroyWindow(matches_.list);
    matches_.list = nullptr;
  }
  status_ = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, L"STATIC", L"",
                            WS_CHILD | SS_CENTERIMAGE | SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX, 0, 0, 0, 0,
                            window_, nullptr, instance, nullptr);
  if (status_) SetWindowSubclass(status_, StatusProc, 1, 0);
  ApplyPreferences(true, false);
  StartTabs(launch);
  // Enter the message loop before the first synchronous CEF attachment.
  // Bind it to the original tab, even if selection changes in the meantime.
  const bool home = Active()->page.url.empty();
  if (!home) {
    if (PostMessageW(window_, kAttachFirst, 0, 0))
      firstToAttach_ = active_;
    else
      Load(*Active());
  }
  ShowWindow(window_, SW_SHOWNORMAL);
  if (home) UpdateWindow(window_);
  SetTimer(window_, kPulse, 2000, nullptr);
  FocusPage();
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
  const auto theme = MakeTheme(dark_, prefs_.Get(Pref::Accent));
  editBrush_ = CreateSolidBrush(RGB((theme.edit >> 16), (theme.edit >> 8), theme.edit));
  searchBrush_ = CreateSolidBrush(RGB((theme.field >> 16), (theme.field >> 8), theme.field));
  BOOL dark = dark_;
  DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
  canvas_.reset();
  matchCanvas_.reset();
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
  if (fullscreen_ || shuttingDown_ || reducedMotion_ || panel_ == P::Settings) return;
  RECT area{Px(left_), Px(top_ - 3), Px(width_), Px(top_ + 1)};
  InvalidateRect(window_, &area, FALSE);
}

void Browser::RedrawTab(int id) {
  if (id == kSpare || shuttingDown_ || panel_ == P::Settings) return;
  if (Visible(id)) {
    const auto t = Get(id);
    if (!t || !t->web || !t->error.empty() || t->page.url.empty() || split_ || panel_ != P::None) {
      Redraw();
      return;
    }
    // CEF paints the document. A navigation changes the toolbar and tab
    // row, so leave the rest of the native surface alone.
    if (!fullscreen_) {
      const RECT bar{Px(left_), 0, Px(width_), Px(top_ + 1)};
      InvalidateRect(window_, &bar, FALSE);
    }
  }
  if (fullscreen_) return;
  // The hit map includes exactly the visible rows and pin tiles, even after
  // scrolling or folding a group. A structural change already invalidates it.
  for (const auto& hit : hits_) {
    if (hit.action != A::Activate || hit.param != id) continue;
    auto& row = hit.rect;
    const RECT area{Px(row.left - 1), Px(row.top - 1), Px(row.right + 1), Px(row.bottom + 1)};
    InvalidateRect(window_, &area, FALSE);
    return;
  }
}

void Browser::RedrawPanel() {
  if (!pane_ || shuttingDown_) return;
  RECT area{Px(width_ - pane_), Px(top_), Px(width_), Px(height_)};
  InvalidateRect(window_, &area, FALSE);
}

void Browser::ShowStatus(const Text& message) {
  if (!status_ || shuttingDown_ || panel_ == P::Settings) return;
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

void Browser::Layout() {
  if (!address_ || shuttingDown_) return;
  if (status_ && IsWindowVisible(status_)) ShowWindow(status_, SW_HIDE);
  RECT r;
  GetClientRect(window_, &r);
  width_ = Dip(r.right);
  height_ = Dip(r.bottom);
  const bool settings = panel_ == P::Settings;
  if (!settings) {
    LayoutStrip();
    LayoutToolbar();
    pane_ = panel_ == P::None ? 0 : std::min(350, std::max(245, width_ - left_ - 320));
  } else {
    pane_ = 0;
    LayoutSettings();
  }
  const auto& bar = toolbar_;
  Place(address_, Px(bar.start + 36), Px(barY_ + 17),
        Px(bar.end - bar.start - (prefs_.Get(Pref::BookmarkButton) ? 74 : 50)), Px(22),
        !fullscreen_ && !settings);
  const auto search = HomeSearchRect();
  const int box = search.right - search.left;
  const auto t = Active();
  bool home = t && t->page.url.empty() && !split_ && !settings;
  Place(search_, Px(search.left + 54), Px(search.top + 17), Px(box - 113), Px(26), home && box > 145);
  if (settings) {
    Place(filter_, Px(47), Px(77), Px(settings_.left - 77), Px(23), true);
  } else {
    Place(filter_, Px(width_ - pane_ + 28), Px(top_ + 66), Px(pane_ - 56), Px(21),
          panel_ != P::None && panel_ != P::Performance);
  }
  Place(find_, Px(left_ + 22), Px(top_ - 32), Px(std::min(300, width_ - left_ - 216)), Px(22),
        finding_ && !settings);
  LayoutPages();
  if (!notice_.empty()) ShowStatus(notice_);
  PlaceSuggestions();
  visibleRows_ = std::max(1, (height_ - top_ - (panel_ == P::Performance ? 74 : 115)) / 56);
  panelOffset_ = std::clamp(panelOffset_, 0, std::max(0, static_cast<int>(rows_.size()) - visibleRows_));
  Redraw();
}

void Browser::FocusPage() {
  if (panel_ == P::Settings) {
    SetFocus(filter_);
    return;
  }
  if (auto t = Active()) {
    if (t->page.url.empty())
      SetFocus(search_);
    else if (t->view && t->error.empty()) {
      if (auto host = t->view->GetWindow()) SetFocus(host->GetWindowHandle());
      t->view->RequestFocus();
    } else
      SetFocus(window_);
  }
}

void Browser::EditAddress(bool focus) {
  if (auto t = Active()) {
    tabBookmarked_ = !t->page.url.empty() && store_.IsBookmarked(t->page.url);
    changingEdit_ = true;
    SetWindowTextW(address_, t->page.url.c_str());
    changingEdit_ = false;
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
    const wchar_t* hint =
        hwnd == app.filter_ && app.panel_ == P::Settings ? L"Search settings"
        : hwnd == app.search_                            ? (app.Dip(box.right) < 180   ? L"Search"
                                                            : app.Dip(box.right) < 285 ? L"Search or enter address"
                                                                                       : L"Search the web or enter an address")
        : hwnd == app.address_ ? (app.Dip(box.right) < 166 ? L"Search" : L"Search or enter address")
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
  if (msg == WM_SYSKEYDOWN && app.Keys(static_cast<int>(wp), Down(VK_CONTROL), Down(VK_SHIFT), Down(VK_MENU)))
    return 0;
  if (msg == WM_KEYDOWN) {
    if (app.panel_ == P::Settings &&
        app.Keys(static_cast<int>(wp), Down(VK_CONTROL), Down(VK_SHIFT), Down(VK_MENU)))
      return 0;
    if (hwnd == app.address_ && app.SuggestionKey(static_cast<int>(wp))) return 0;
    if (wp == VK_RETURN) {
      if (hwnd == app.filter_)
        app.OpenRow(app.selected_);
      else if (hwnd == app.find_)
        app.Find(!Down(VK_SHIFT));
      else
        app.Go(hwnd);
      return 0;
    }
    if (app.panel_ == P::Settings && !Down(VK_CONTROL)) return DefSubclassProc(hwnd, msg, wp, lp);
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
      if (pt.y < (panel_ == P::Settings || barY_ ? 38 : 50)) {
        if (address_ && IsWindowVisible(window_)) UpdateWindow(window_);
        if (!HitTest(pt)) return HTCAPTION;
      }
      return HTCLIENT;
    }
    case WM_GETMINMAXINFO: {
      auto limits = reinterpret_cast<MINMAXINFO*>(lp);
      limits->ptMinTrackSize = {Px(730), Px(500)};
      return 0;
    }
    case WM_DPICHANGED: {
      systemDpi_ = LOWORD(wp);
      dpi_ = MulDiv(systemDpi_, prefs_.Get(Pref::Scale), 100);
      auto rc = reinterpret_cast<RECT*>(lp);
      ResizeFonts();
      SetWindowPos(window_, nullptr, rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      Layout();
      return 0;
    }
    case WM_SETTINGCHANGE:
      if (address_) {
        UpdateSystemTheme();
        Layout();
      }
      break;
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
      const auto theme = MakeTheme(dark_, prefs_.Get(Pref::Accent));
      const auto background = home ? theme.field : theme.edit;
      SetBkColor(dc, RGB((background >> 16), (background >> 8), background));
      return reinterpret_cast<LRESULT>(home ? searchBrush_ : editBrush_);
    }
    case WM_COMMAND: {
      if (LOWORD(wp) == 34016 && !lp && panel_ != P::Settings) {
        SelectAction(A::Next);
        return 0;
      }
      auto edit = reinterpret_cast<HWND>(lp);
      if (HIWORD(wp) == EN_CHANGE && !changingEdit_) {
        if (edit) InvalidateRect(edit, nullptr, TRUE);
        if (edit == address_ && panel_ != P::Settings) UpdateSuggestions();
        if (edit == filter_ && panel_ == P::Settings) {
          settings_.selected = settings_.offset = 0;
          settings_.keyboard = settings_.nav = false;
          SettingsRows();
          LayoutSettings();
          Redraw();
        } else if (edit == filter_) {
          selected_ = panelOffset_ = 0;
          BuildRows();
          RedrawPanel();
        }
        if (edit == find_ && finding_) Find(true);
      }
      if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) {
        if (edit == address_) {
          editing_ = HIWORD(wp) == EN_SETFOCUS;
          if (!editing_ && !shuttingDown_) {
            DismissSuggestions();
            matches_.cached = false;
            matches_.history.clear();
            matches_.bookmarks.clear();
            EditAddress();
          }
        }
        Redraw();
      }
      return 0;
    }
    case WM_TIMER:
      if (wp == kSave && saveDue_ && GetTickCount64() >= saveDue_) Save();
      if (wp == kPulse) Tick();
      if (wp == kDrain && !batchQueued_) DrainStartup();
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
      if (DragMove(mouse_, false)) return 0;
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
        const auto kind = HitTest(mouse_)->action;
        auto cursor = kind == A::ResizeSplit && prefs_.Get(Pref::SplitDirection) ? IDC_SIZENS
                      : kind == A::ResizeSplit || kind == A::ResizeRail          ? IDC_SIZEWE
                                                                                 : IDC_HAND;
        SetCursor(LoadCursorW(nullptr, cursor));
        return TRUE;
      }
      break;
    case WM_MOUSEWHEEL:
      Scroll(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -2 : 2);
      return 0;
    case WM_XBUTTONUP:
      if (panel_ != P::Settings) SelectAction(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? A::Back : A::Forward);
      return TRUE;
    case WM_LBUTTONDOWN: {
      DismissSuggestions();
      // Input can beat the pending paint after a resize or reorder. Hit areas
      // are rebuilt by Paint, so flush only pending damage before a click.
      UpdateWindow(window_);
      POINT pt{Dip(GET_X_LPARAM(lp)), Dip(GET_Y_LPARAM(lp))};
      auto hit = HitTest(pt);
      if (hit && IsTrack(hit->action)) {
        auto track = Track(hit->action);
        int anchor = pt.y - track.Position();
        if (anchor < 0 || anchor >= track.Thumb()) anchor = track.Thumb() / 2;
        drag_ = {hit->action, 0, anchor, pt};
        SetCapture(window_);
        DragTrack(pt.y);
      } else if (hit && (hit->action == A::Activate || hit->action == A::ResizeRail ||
                         hit->action == A::ResizeSplit)) {
        drag_ = {hit->action, hit->param, hit->action == A::ResizeRail ? left_ : prefs_.Get(Pref::SplitRatio),
                 pt};
        SetCapture(window_);
      }
      return 0;
    }
    case WM_CAPTURECHANGED:
      if (drag_.kind != A::None) {
        drag_ = {};
        Layout();
      }
      return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
      Tooltip(false);
      UpdateWindow(window_);
      POINT pt{Dip(GET_X_LPARAM(lp)), Dip(GET_Y_LPARAM(lp))};
      if (msg == WM_LBUTTONUP && DragMove(pt, true)) return 0;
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
      } else if (msg == WM_LBUTTONUP && panel_ != P::None && pt.x < width_ - pane_ && panel_ != P::Settings)
        SetPanel(P::None);
      return 0;
    }
    case kAttachFirst:
      if (auto t = Get(std::exchange(firstToAttach_, 0)); t && !t->web && !t->closing && !shuttingDown_) {
        Load(*t);
        if (Foreground(t->id) && !Typing()) FocusPage();
      }
      return 0;
    case kContinueLaunch:
      batchQueued_ = false;
      DrainStartup();
      return 0;
    case kIconReady:
      RedrawTab(static_cast<int>(wp));
      return 0;
    case kDataCleared:
      if (!shuttingDown_) Notify(wp ? L"Cookies cleared" : L"HTTP cache cleared");
      return 0;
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
      if (auto t = Get(static_cast<int>(wp))) ReleasePage(*t);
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
      matchCanvas_.reset();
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
    for (size_t at = 0; (at = label.find(L'&', at)) != Text::npos; at += 2) label.insert(at, L"&");
    ids.emplace_back(cmd, value);
    const bool selected = cmd == A::Workspace && value == Workspace();
    AppendMenuW(menu, MF_STRING | (selected ? MF_CHECKED : 0), ids.size(), label.c_str());
  };
  auto line = [&] { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); };
  if (action == A::WorkMenu) {
    for (int n = 0; n <= kLastWorkspace; ++n) item(WorkspaceName(n), A::Workspace, n);
    line();
    for (int n = 0; n <= kLastWorkspace; ++n)
      item(L"Move active tab to " + WorkspaceName(n), A::SendToSpace, n);
    line();
    item(L"Manage workspaces", A::Settings, static_cast<int>(Group::Tabs));
  } else if (action == A::MoreTabs && Get(id)) {
    auto t = Get(id);
    item(t->page.pinned ? L"Unpin tab" : L"Pin tab", A::Pin, id);
    item(L"Duplicate", A::Duplicate, id);
    item(L"Move earlier", A::MoveEarlier, id);
    item(L"Move later", A::MoveLater, id);
    line();
    item(t->page.group.empty() ? L"New group…" : L"Rename group…", A::NameGroup, id);
    if (!t->page.group.empty()) item(L"Remove from group", A::Ungroup, id);
    std::set<Text> listed;
    for (auto& other : tabs_) {
      const auto& name = other->page.group;
      if (other->page.workspace != t->page.workspace || name.empty() || name == t->page.group ||
          !listed.insert(name).second)
        continue;
      item(L"Move to " + name, A::JoinGroup, other->id);
    }
    line();
    item(L"Copy address", A::CopyURL, id);
    item(t->muted ? L"Unmute tab" : L"Mute tab", A::Mute, id);
    item(split_ ? L"Leave split view" : L"Split view with this tab", A::Split, id);
    line();
    item(L"Close tab\tCtrl+W", A::CloseTab, id);
    item(L"Reopen closed tab\tCtrl+Shift+T", A::Reopen);
  } else {
    item(L"New tab\tCtrl+T", A::NewTab);
    item(L"Reopen closed tab\tCtrl+Shift+T", A::Reopen);
    item(L"Search tabs\t" + Binding(A::Tabs), A::Tabs);
    item(L"Commands\t" + Binding(A::Commands), A::Commands);
    item(L"Workspaces", A::WorkMenu);
    line();
    item(L"Bookmarks\t" + Binding(A::Bookmarks), A::Bookmarks);
    item((toolbar_.favorites ? L"Hide favorites bar\t" : L"Show favorites bar\t") + Binding(A::ShowFavorites),
         A::ShowFavorites);
    item(L"History\tCtrl+H", A::History);
    item(L"Downloads\tCtrl+J", A::Downloads);
    line();
    item(L"Find in page\tCtrl+F", A::Find);
    item(L"Print\tCtrl+P", A::Print);
    item(L"Zoom in\tCtrl++", A::ZoomIn);
    item(L"Zoom out\tCtrl+-", A::ZoomOut);
    item(L"Reset zoom\tCtrl+0", A::ZoomReset);
    item(L"Full screen\tF11", A::Fullscreen);
    item(split_ ? L"Leave split view\tCtrl+\\" : L"Split view\tCtrl+\\", A::Split);
    if (!horizontal_)
      item(strip_.compact ? L"Expand sidebar\tCtrl+Alt+B" : L"Collapse sidebar\tCtrl+Alt+B",
           A::ToggleSidebar);
    item(horizontal_ ? L"Use vertical tabs" : L"Use horizontal tabs", A::SwitchLayout);
    line();
    item(L"Performance", A::Performance);
    item(L"Settings\tCtrl+,", A::Settings);
  }
  POINT pt;
  GetCursorPos(&pt);
  int picked = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, window_, nullptr);
  DestroyMenu(menu);
  if (picked > 0) {
    auto [chosen, param] = ids[picked - 1];
    if (chosen == A::JoinGroup) {
      if (auto target = Get(param); target && Get(id)) GroupTab(id, target->page.group);
    } else
      Schedule(chosen, param);
  }
}
}  // namespace blood
