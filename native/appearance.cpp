#include "ui.h"

namespace blood {
Color Blend(Color a, Color b, int percent) {
  auto component = [=](int shift) {
    return ((((a >> shift) & 255) * (100 - percent) + ((b >> shift) & 255) * percent) / 100) << shift;
  };
  return component(16) | component(8) | component(0);
}

Theme MakeTheme(bool dark, int accent) {
  auto color = (dark ? kDarkAccents : kLightAccents)[accent];
  auto button = kLightAccents[accent];
  if (dark) {
    auto background = Blend(0x191A21, color, 5);
    return {0x17181E,
            background,
            background,
            0x32323B,
            0x2B2B33,
            Blend(0x373842, color, 8),
            Blend(0x2A2A32, color, 6),
            0x42434C,
            0xF9F8FB,
            0xD1D0D7,
            0xACAAB8,
            color,
            button};
  }
  auto background = Blend(0xF1F2F6, color, 5);
  return {0xFAF9FB,
          background,
          background,
          0xFCFBFD,
          0xFFFFFF,
          0xFFFFFF,
          Blend(0xF8F8FA, color, 5),
          Blend(0xDADBE0, color, 4),
          0x24232D,
          0x454453,
          0x636273,
          color,
          button};
}

namespace {
bool WindowsDark() {
  DWORD light = 1, size = sizeof(light);
  RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
               L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
  return light == 0;
}
}  // namespace

void Browser::UpdateSystemTheme() {
  const bool oldDark = dark_;
  const int oldDpi = dpi_;
  BOOL animate = TRUE;
  SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
  const int motion = prefs_.Get(Pref::ReduceMotion);
  reducedMotion_ = motion == 1 || (motion == 0 && !animate);
  const int theme = prefs_.Get(Pref::Theme);
  dark_ = theme == 1 || (theme == 2 && WindowsDark());
  dpi_ = MulDiv(systemDpi_, prefs_.Get(Pref::Scale), 100);
  if (!font_ || oldDpi != dpi_ || oldDark != dark_) ResizeFonts();
}

void Browser::ApplyPreferences(bool initial, bool pageChanges) {
  const bool previousRestore = restoring_;
  horizontal_ = prefs_.Get(Pref::Horizontal) != 0;
  restoring_ = prefs_.Get(Pref::Startup) == 1;
  shield->enabled = prefs_.Get(Pref::Shield) != 0;
  engine_ = prefs_.Get(Pref::Engine);
  sleepMode_ = prefs_.Get(Pref::Sleep);
  quick_ = {{L"https://www.google.com/", L"Google"},
            {L"https://www.youtube.com/", L"YouTube"},
            {L"https://github.com/", L"GitHub"},
            {L"https://en.wikipedia.org/", L"Wikipedia"},
            {L"https://pubmed.ncbi.nlm.nih.gov/", L"PubMed"},
            {L"https://scholar.google.com/", L"Scholar"}};
  for (int i = 0; i < static_cast<int>(quick_.size()); ++i) {
    const auto& url = prefs_.TextFor(QuickPref(i));
    if (!url.empty()) quick_[i] = {url, Host(url)};
  }
  if (initial) favorites_ = store_.Bookmarks(32);
  UpdateSystemTheme();
  if (initial) return;
  if (pageChanges) RefreshPagePreferences();
  if (!previousRestore && restoring_) Save();
  if (panel_ == Panel::Settings)
    SettingsRows();
  else if (panel_ != Panel::None)
    BuildRows();
  Layout();
  PositionTabs();
}

bool Browser::SavePreferences(const PreferenceBatch& changes) {
  const auto error = prefs_.Save(store_, changes);
  if (!error.empty()) {
    Notify(error);
    return false;
  }
  const bool pageChanges = std::any_of(changes.begin(), changes.end(), [](const auto& change) {
    switch (change.first) {
      case Pref::PageZoom:
      case Pref::FontSize:
      case Pref::MinFont:
      case Pref::Images:
      case Pref::Javascript:
      case Pref::KeepAwake:
      case Pref::Prepare:
      case Pref::Sleep:
        return true;
      default:
        return false;
    }
  });
  ApplyPreferences(false, pageChanges);
  return true;
}

bool Browser::Change(Pref id, int number) {
  if (id == Pref::Startup && restoring_ && number != 1) {
    if (number == 2 && prefs_.TextFor(Pref::HomeUrl).empty()) {
      Notify(L"Set a home address first.");
      return false;
    }
    if (!sessionReadable_) {
      Notify(L"Cannot change startup while the saved session is unreadable.");
      return false;
    }
    if (MessageBoxW(window_,
                    L"Blood will clear the saved session, including pinned tabs and groups.\n\n"
                    L"Your current tabs will stay open, but will no longer be saved for the next launch.",
                    L"Stop restoring tabs?", MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES ||
        shuttingDown_)
      return false;
  }
  return SavePreferences({{id, std::to_wstring(number)}});
}

Text Browser::WorkspaceName(int index) const { return prefs_.Display(WorkspacePref(index)); }
}  // namespace blood
