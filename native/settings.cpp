#include "browser.h"

#include <shobjidl.h>
#include <wrl/client.h>

#include "include/cef_cookie.h"

namespace blood {
using A = Action;
using P = Panel;
constexpr int kSections = static_cast<int>(Group::Count);

int ItemHeight(Pref id, int width) {
  if (id == Pref::Theme) return width < 500 ? 110 : 125;
  if (id == Pref::Accent && width < 500) return 92;
  if (width < 455 && Describe(id).type != Control::Toggle) return 112;
  return width < 668 ? 79 : 66;
}

namespace {
// This CEF build binds ClearHttpCache's completion even when its header
// marks it optional. Only report success after the network service responds.
// The callback may outlive Browser, so do not retain an owner pointer.
class CleanupDone final : public CefCompletionCallback, public CefDeleteCookiesCallback {
 public:
  explicit CleanupDone(HWND window) : window_(window) {}
  void OnComplete() override { PostMessageW(window_, kDataCleared, FALSE, 0); }
  void OnComplete(int) override { PostMessageW(window_, kDataCleared, TRUE, 0); }

 private:
  HWND window_;
  IMPLEMENT_REFCOUNTING(CleanupDone);
};

bool Contains(const Text& field, const Text& search) {
  return FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | NORM_IGNORECASE, field.c_str(), -1,
                         search.c_str(), -1, nullptr, nullptr, nullptr, 0) >= 0;
}
}  // namespace

void Browser::SettingsRows() {
  auto& view = settings_;
  view.items.clear();
  view.query = ReadEdit(filter_);
  // Exact names win over similar controls such as "Tracker filter button".
  // Descriptions, sections and values follow all label matches.
  std::vector<Pref> secondary;
  for (const auto& item : Catalog()) {
    if (view.query.empty()) {
      if (item.group == view.group) view.items.push_back(item.id);
    } else if (CompareStringOrdinal(item.label, -1, view.query.c_str(), -1, TRUE) == CSTR_EQUAL)
      view.items.insert(view.items.begin(), item.id);
    else if (Contains(item.label, view.query))
      view.items.push_back(item.id);
    else if (Contains(item.description, view.query) || Contains(SectionName(item.group), view.query) ||
             std::any_of(item.choices.begin(), item.choices.end(),
                         [&](auto& choice) { return Contains(choice.label, view.query); }))
      secondary.push_back(item.id);
  }
  view.items.insert(view.items.end(), secondary.begin(), secondary.end());
  view.selected = std::clamp(view.selected, 0, std::max(0, static_cast<int>(view.items.size()) - 1));
}

void Browser::SettingsSection(Group group) {
  if (group >= Group::Count || panel_ != P::Settings) return;
  auto& view = settings_;
  view.group = group;
  view.selected = view.offset = 0;
  view.keyboard = view.nav = false;
  changingEdit_ = true;
  SetWindowTextW(filter_, L"");
  changingEdit_ = false;
  SettingsRows();
  LayoutSettings();
  SetFocus(window_);
  Redraw();
}

void Browser::LayoutSettings() {
  auto& v = settings_;
  v.left = std::clamp(width_ / 4, 194, 242);
  v.width = std::min(770, width_ - v.left - std::clamp((width_ - v.left) / 8, 28, 100));
  v.x = v.left + (width_ - v.left - v.width) / 2;
  v.top = height_ < 540 ? 88 : 110;
  v.navTop = 119;
  v.navStep = std::clamp((height_ - v.navTop - 8) / kSections, 23, 43);
  v.contentHeight = 21;
  for (auto id : v.items) v.contentHeight += ItemHeight(id, v.width);
  v.offset = std::clamp(v.offset, 0, std::max(0, v.top + v.contentHeight - height_));
}

void Browser::RevealSetting() {
  auto& v = settings_;
  int y = 0;
  if (v.items.empty() || v.nav) return;
  for (int i = 0; i < v.selected; ++i) y += ItemHeight(v.items[i], v.width);
  const int last = y + ItemHeight(v.items[v.selected], v.width);
  v.offset = std::clamp(v.offset, std::max(0, last - height_ + v.top), y);
}

bool Browser::SettingsKey(int key, bool ctrl, bool shift) {
  auto& v = settings_;
  const bool search = GetFocus() == filter_;
  if (key == VK_ESCAPE || (ctrl && key == VK_OEM_COMMA)) {
    if (key == VK_ESCAPE && !v.query.empty()) {
      SetWindowTextW(filter_, L"");
      SetFocus(filter_);
    } else
      SetPanel(P::None);
    return true;
  }
  if (ctrl && (key == 'F' || key == 'L')) {
    SetFocus(filter_);
    SendMessageW(filter_, EM_SETSEL, 0, -1);
    return true;
  }
  if (key == VK_TAB) {
    if ((search && shift) || (!search && !v.nav && !shift)) {
      v.nav = true;
      v.keyboard = true;
      SetFocus(window_);
    } else if ((search && !shift) || (v.nav && shift)) {
      v.nav = false;
      v.keyboard = true;
      SetFocus(window_);
      RevealSetting();
    } else {
      v.nav = false;
      v.keyboard = false;
      SetFocus(filter_);
    }
    Redraw();
    return true;
  }
  if (search && key != VK_RETURN && key != VK_DOWN && key != VK_UP && key != VK_NEXT && key != VK_PRIOR)
    return false;
  if (key == VK_UP || key == VK_DOWN || key == VK_NEXT || key == VK_PRIOR || key == VK_HOME ||
      key == VK_END) {
    int step = (key == VK_UP || key == VK_PRIOR) ? -1 : 1;
    if (key == VK_NEXT || key == VK_PRIOR) step *= std::max(1, (height_ - v.top) / 72);
    if (v.nav) {
      const int target = key == VK_HOME ? 0
                         : key == VK_END
                             ? kSections - 1
                             : (static_cast<int>(v.group) + kSections + step % kSections) % kSections;
      SettingsSection(static_cast<Group>(target));
      v.nav = true;
    } else if (!v.items.empty()) {
      const int last = static_cast<int>(v.items.size()) - 1;
      v.selected = key == VK_HOME                            ? 0
                   : key == VK_END                           ? last
                   : search && !v.keyboard && key == VK_DOWN ? 0
                                                             : std::clamp(v.selected + step, 0, last);
      SetFocus(window_);
      RevealSetting();
    }
    v.keyboard = true;
    Redraw();
    return true;
  }
  if (key == VK_RETURN || key == VK_SPACE || key == VK_RIGHT || key == VK_LEFT) {
    if (v.nav) {
      auto group = v.group;
      SettingsSection(group);
      v.keyboard = true;
    } else if (!v.items.empty()) {
      v.keyboard = true;
      RevealSetting();
      auto id = v.items[v.selected];
      int step = key == VK_RIGHT ? 1 : key == VK_LEFT ? -1 : 0;
      SelectSetting(id, step);
    }
    Redraw();
    return true;
  }
  return false;
}

void Browser::SelectSetting(Pref id, int step) {
  if (panel_ != P::Settings || id >= Pref::Count) return;
  auto& v = settings_;
  auto it = std::find(v.items.begin(), v.items.end(), id);
  if (it == v.items.end()) return;
  v.selected = static_cast<int>(it - v.items.begin());
  v.nav = false;
  const auto& item = Describe(id);
  if (item.type == Control::Toggle) {
    if (Change(id, !prefs_.Get(id)) && id == Pref::Collapsed) strip_.expandNarrow = !prefs_.Get(id);
    return;
  }
  if (!item.choices.empty()) {
    const auto& choices = item.choices;
    const auto current = prefs_.Get(id);
    if (step) {
      // Visual order may differ from the numeric IDs of stored choices.
      const auto found = std::find_if(choices.begin(), choices.end(),
                                      [&](const auto& choice) { return choice.number == current; });
      const int size = static_cast<int>(choices.size());
      int next = (static_cast<int>(found - choices.begin()) + step + size) % size;
      if (found == choices.end()) {
        // A dragged sidebar or split divider may sit between two numeric presets.
        const auto upper = std::find_if(choices.begin(), choices.end(),
                                        [&](const auto& choice) { return choice.number > current; });
        next = std::clamp(static_cast<int>(upper - choices.begin()) - (step < 0), 0, size - 1);
      }
      Change(id, choices[next].number);
    } else {
      auto menu = CreatePopupMenu();
      if (!menu) return;
      UINT n = 0;
      for (const auto& choice : choices) {
        AppendMenuW(menu, MF_STRING | (choice.number == current ? MF_CHECKED : 0), ++n, choice.label.c_str());
      }
      int y = v.top - v.offset;
      for (auto before = v.items.begin(); before != it; ++before) y += ItemHeight(*before, v.width);
      y += ItemHeight(id, v.width) - 10;
      POINT p{Px(v.x + v.width - 8), Px(std::clamp(y, v.top, height_ - 8))};
      ClientToScreen(window_, &p);
      auto picked =
          TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_NONOTIFY, p.x, p.y, 0, window_, nullptr);
      DestroyMenu(menu);
      if (picked > 0 && !shuttingDown_) Change(id, choices[picked - 1].number);
    }
    return;
  }
  if (step) return;
  switch (id) {
    case Pref::ResetAppearance:
      ResetPreferences(true);
      break;
    case Pref::ResetAll:
      ResetPreferences(false);
      break;
    case Pref::Activity:
      SetPanel(P::Performance);
      break;
    case Pref::ClearHistory:
      SelectAction(A::ClearHistory);
      break;
    case Pref::ClearCookies:
    case Pref::ClearCache:
      ClearWebData(id);
      break;
    case Pref::ShortcutGuide:
      ShowShortcuts();
      break;
    default:
      EditPreference(id);
      break;
  }
}

void Browser::ResetPreferences(bool appearance) {
  const auto msg = appearance
                       ? L"Restore the default appearance, sidebar and toolbar?"
                       : L"Reset all Blood preferences, including workspace names and site "
                         L"shortcuts?\n\nYour open tabs, bookmarks, history and site data will be kept.";
  if (MessageBoxW(window_, msg, L"Reset settings", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES ||
      shuttingDown_)
    return;
  auto error = prefs_.Reset(store_, appearance);
  if (!error.empty())
    Notify(error);
  else {
    strip_.expandNarrow = false;
    ApplyPreferences(false, !appearance);
    Notify(appearance ? L"Appearance reset" : L"Settings reset");
  }
}

void Browser::ClearWebData(Pref id) {
  const bool cookies = id == Pref::ClearCookies;
  const auto msg = cookies ? L"Clear all cookies? You may be signed out. Other site storage stays in place."
                           : L"Clear the HTTP cache? Saved files, cookies and history will stay in place.";
  if (MessageBoxW(window_, msg, Describe(id).label, MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES ||
      shuttingDown_)
    return;
  if (cookies) {
    auto manager = CefCookieManager::GetGlobalManager(nullptr);
    if (!manager || !manager->DeleteCookies("", "", new CleanupDone(window_)))
      Notify(L"Could not clear cookies");
    else
      Notify(L"Clearing cookies…");
  } else {
    auto context = CefRequestContext::GetGlobalContext();
    if (!context) {
      Notify(L"Could not clear HTTP cache");
      return;
    }
    context->ClearHttpCache(new CleanupDone(window_));
    Notify(L"Clearing HTTP cache…");
  }
}

void Browser::EditPreference(Pref id) {
  const auto& item = Describe(id);
  if (id == Pref::DownloadFolder) {
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    if (FAILED(
            CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
      Notify(L"Folder picker is unavailable");
      return;
    }
    DWORD flags{};
    dialog->GetOptions(&flags);
    if (FAILED(dialog->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                                  FOS_DONTADDTORECENT)))
      return;
    dialog->SetTitle(item.label);
    Microsoft::WRL::ComPtr<IShellItem> result;
    PWSTR path = nullptr;
    if (SUCCEEDED(dialog->Show(window_)) && SUCCEEDED(dialog->GetResult(&result)) &&
        SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
      if (!shuttingDown_) SavePreferences({{id, path}});
      CoTaskMemFree(path);
    }
    return;
  }
  auto title = Text(item.label);
  const bool fieldName = item.type == Control::Text;
  Text note = fieldName                     ? L"Leave blank to use " + item.placeholder + L"."
              : item.type == Control::Hosts ? L"Example: music.example.org, calls.example.org"
                                            : L"Enter an HTTP or HTTPS address. Leave blank to reset.";
  EditText(title, note, prefs_.TextFor(id),
           fieldName                     ? 32
           : item.type == Control::Hosts ? 2048
                                         : 8192,
           [this, id](const Text& text) {
             auto message = prefs_.Save(store_, {{id, text}});
             if (message.empty()) ApplyPreferences(false, id == Pref::KeepAwake);
             return message;
           });
}

void Browser::ShowShortcuts() {
  Text message = L"Current preset    " + prefs_.Display(Pref::EdgeKeys) + L"\n\n";
  const bool edge = prefs_.Get(Pref::EdgeKeys) != 0;
  message += L"Focus address\t\tCtrl+L / Alt+D / F4";
  if (edge) message += L" / Ctrl+E / Ctrl+K";
  message += L"\nFind a tab\t\t" + Binding(A::Tabs);
  if (!edge) message += L" / Ctrl+Shift+A";
  message += L"\nCommands\t\t" + Binding(A::Commands);
  if (!edge) message += L" / Ctrl+Shift+P";
  message += L"\nBookmarks\t\t" + Binding(A::Bookmarks);
  if (!edge) message += L" / Ctrl+Shift+O";
  message += L"\nFavorites bar\t\t" + Binding(A::ShowFavorites);
  if (edge) message += L" / Ctrl+Alt+F";
  message += L"\nCollapse sidebar\t\tCtrl+Alt+B\nSwitch tab layout\t\tCtrl+Shift+,";
  if (!edge) message += L" / Ctrl+Shift+B";
  message += L"\nSplit view\t\tCtrl+\\";
  message +=
      L"\nNew tab\t\t\tCtrl+T\nClose tab\t\tCtrl+W\nReopen tab\t\tCtrl+Shift+T\nNext tab\t\t\tCtrl+Tab";
  message += L"\nHistory\t\t\tCtrl+H\nDownloads\t\tCtrl+J\nFind on page\t\tCtrl+F\nSettings\t\t\tCtrl+,";
  MessageBoxW(window_, message.c_str(), L"Keyboard shortcuts", MB_OK);
}
}  // namespace blood
