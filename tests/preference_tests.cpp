#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <set>
#include <stdexcept>

#include "../native/preferences.h"

namespace fs = std::filesystem;
using namespace blood;
using P = Pref;

namespace {
#define CHECK(condition)                                                 \
  do {                                                                   \
    if (!(condition)) throw std::runtime_error("Failed at " #condition); \
  } while (false)

void new_and_upgraded_profiles(Storage& store) {
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::Horizontal) == 0);
  CHECK(prefs.Get(P::Theme) == 2);
  CHECK(prefs.Get(P::Wallpaper) == 2);
  CHECK(prefs.Get(P::Startup) == 1);
  CHECK(prefs.Get(P::AskDownload) == 1);
  CHECK(prefs.Get(P::PageZoom) == 100);
  CHECK(prefs.Display(P::Workspace0) == L"Personal");
  CHECK(prefs.Display(P::Quick0) == L"Google");
  CHECK(prefs.Display(P::Theme) == L"System");
  CHECK(prefs.Display(P::History) == L"On");
  CHECK(prefs.Display(P::ResetAppearance) == L"Reset…");

  CHECK(store.SetSettings({{L"dark", L"0"},
                           {L"artwork", L"1"},
                           {L"horizontal", L"1"},
                           {L"quick1", L"https://example.org/reading"}}));
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::Theme) == 0);
  CHECK(prefs.Get(P::Wallpaper) == 1);
  CHECK(prefs.Get(P::Horizontal) == 1);
  CHECK(prefs.Display(P::Quick1) == L"https://example.org/reading");
}

void save_and_reject_batches(Storage& store) {
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(prefs.Save(store, {{P::SidebarWidth, L"237"}, {P::SplitRatio, L"42"}, {P::Camera, L"1"}}).empty());
  CHECK(prefs.Display(P::SidebarWidth) == L"237 px");
  CHECK(prefs.Display(P::SplitRatio) == L"42 / 58");
  CHECK(prefs.Display(P::Camera) == L"Block");
  for (const auto& invalid : PreferenceBatch{{P::SidebarWidth, L"183"},
                                             {P::SidebarWidth, L"401"},
                                             {P::SplitRatio, L"24"},
                                             {P::SplitRatio, L"76"},
                                             {P::History, L"2"},
                                             {P::Theme, L"1x"},
                                             {P::PageZoom, L"-100"},
                                             {P::Engine, L"12345678901234567890"},
                                             {P::Scale, L"999"},
                                             {P::ResetAll, L"1"},
                                             {P::Count, L"0"}}) {
    CHECK(!prefs.Save(store, {{P::Camera, L"0"}, invalid}).empty());
    CHECK(prefs.Get(P::Camera) == 1);
  }
  Storage unavailable;
  CHECK(!prefs.Save(unavailable, {{P::Camera, L"0"}}).empty());
  CHECK(prefs.Get(P::Camera) == 1);
  CHECK(!prefs.Load(unavailable));
  CHECK(prefs.Get(P::Camera) == 1);
  Preferences reopened;
  CHECK(reopened.Load(store));
  CHECK(reopened.Get(P::Camera) == 1);
  CHECK(reopened.Get(P::SidebarWidth) == 237);
  CHECK(reopened.Get(P::SplitRatio) == 42);
}

void home_and_shortcut_addresses(Storage& store) {
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(!prefs.Save(store, {{P::Startup, L"2"}}).empty());
  CHECK(
      prefs.Save(store, {{P::Startup, L"2"}, {P::HomeUrl, L"  https://example.org/news?q=a%20b  "}}).empty());
  CHECK(prefs.TextFor(P::HomeUrl) == L"https://example.org/news?q=a%20b");
  for (auto address : {L"javascript:alert(1)", L"file:///C:/", L"chrome://settings", L"example.org",
                       L"https:example.org", L"https:///example.org", L"https://a:b@example.org/",
                       L"https://example.org/\ntext", L"http://example.org/\u202Etxt"}) {
    CHECK(!prefs.Save(store, {{P::Quick1, address}}).empty());
  }
  CHECK(prefs.Save(store, {{P::Quick0, L"http://localhost:8080/?x=1"}}).empty());
  CHECK(prefs.Save(store, {{P::HomeUrl, L" "}}).empty());
  CHECK(prefs.Get(P::Startup) == 0);
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::Startup) == 0);
  CHECK(prefs.TextFor(P::Quick0) == L"http://localhost:8080/?x=1");
}

void distinct_workspace_names(Storage& store) {
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(prefs.Save(store, {{P::Workspace0, L"  Reading  "}, {P::Workspace1, L"旅行"}}).empty());
  CHECK(prefs.Display(P::Workspace0) == L"Reading");
  CHECK(!prefs.Save(store, {{P::Workspace2, L"rEADing"}}).empty());
  CHECK(!prefs.Save(store, {{P::Workspace0, L"Focus"}}).empty());
  CHECK(!prefs.Save(store, {{P::Workspace0, std::wstring(33, L'x')}}).empty());
  CHECK(!prefs.Save(store, {{P::Workspace0, L"hidden\ttext"}}).empty());
  CHECK(!prefs.Save(store, {{P::Workspace0, std::wstring(1, 0xd800)}}).empty());
  CHECK(prefs.Save(store, {{P::Workspace0, L"旅行"}, {P::Workspace1, L"Reading"}}).empty());
  CHECK(prefs.Save(store, {{P::Workspace0, L"  "}}).empty());
  CHECK(prefs.Load(store));
  CHECK(prefs.Display(P::Workspace0) == L"Personal");
  CHECK(prefs.Display(P::Workspace1) == L"Reading");
  CHECK(store.SetSettings({{L"workspace0", L"READING"}, {L"workspace2", L"Personal"}}));
  CHECK(prefs.Load(store));
  CHECK(prefs.Display(P::Workspace0) == L"READING");
  CHECK(prefs.Display(P::Workspace1) == L"Focus");
  CHECK(prefs.Display(P::Workspace2) == L"Research");
}

void host_exceptions(Storage& store) {
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(prefs.Save(store, {{P::KeepAwake, L"  Example.Org , MAIL.example.org., 127.0.0.1  "}}).empty());
  for (auto host : {L"http://example.org", L"example.org/", L"*.example.org", L"user@example.org",
                    L"example.org:9000", L"x,,y", L".bad", L"-a", L"bad-.net", L"bad..name", L"réservé.org"})
    CHECK(!prefs.Save(store, {{P::KeepAwake, host}}).empty());
  CHECK(!prefs.Save(store, {{P::KeepAwake, std::wstring(64, L'x') + L".org"}}).empty());
  std::wstring tooLong = L"example.org";
  while (tooLong.size() <= 2048) tooLong += L",test.org";
  CHECK(!prefs.Save(store, {{P::KeepAwake, tooLong}}).empty());
  CHECK(prefs.Load(store));
  CHECK(prefs.TextFor(P::KeepAwake) == L"example.org,mail.example.org,127.0.0.1");
}

void downloads_require_an_existing_local_folder(Storage& store, const fs::path& path) {
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(!prefs.Save(store, {{P::AskDownload, L"0"}}).empty());
  for (auto folder : {fs::path(L"relative"), fs::path(L"//example.invalid/share/test"), path.root_path(),
                      path / L"browser.sqlite3", path / L"missing"})
    CHECK(!prefs.Save(store, {{P::DownloadFolder, folder.native()}}).empty());
  const auto folder = path / L"Test Downloads";
  CHECK(fs::create_directory(folder));
  CHECK(prefs.Save(store, {{P::AskDownload, L"0"}, {P::DownloadFolder, folder.native()}}).empty());
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::AskDownload) == 0);
  CHECK(prefs.TextFor(P::DownloadFolder) == folder.native());
  CHECK(store.SetSetting(L"downloadFolder", (folder / L".." / L"Test Downloads").native()));
  CHECK(prefs.Load(store));
  CHECK(prefs.TextFor(P::DownloadFolder).empty());
  CHECK(prefs.Get(P::AskDownload) == 1);
  CHECK(prefs.Save(store, {{P::DownloadFolder, folder.native()}, {P::AskDownload, L"0"}}).empty());
  CHECK(fs::remove(folder));
  CHECK(prefs.Load(store));
  CHECK(prefs.TextFor(P::DownloadFolder).empty());
  CHECK(prefs.Get(P::AskDownload) == 1);
  CHECK(prefs.Save(store, {{P::DownloadFolder, path.native()}}).empty());
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::AskDownload) == 1);
  CHECK(prefs.Save(store, {{P::AskDownload, L"0"}}).empty());
  CHECK(prefs.Save(store, {{P::DownloadFolder, L""}}).empty());
  CHECK(prefs.Get(P::AskDownload) == 1);
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::AskDownload) == 1);
}

void reset_scope(Storage& store) {
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(store.SetSetting(L"future-option", L"untouched"));
  CHECK(store.SaveSession({{{L"https://example.org/", L"Saved", false, 1, L"Journal"}}, 0}));
  CHECK(store.SetBookmark({L"https://example.org/", L"Kept"}, true));
  CHECK(store.Visit({L"https://example.org/", L"Visited"}));
  CHECK(prefs
            .Save(store, {{P::Theme, L"1"},
                          {P::Horizontal, L"1"},
                          {P::Engine, L"3"},
                          {P::Quick2, L"https://example.org/news"},
                          {P::Wallpaper, L"0"}})
            .empty());
  CHECK(prefs.Reset(store, true).empty());
  CHECK(prefs.Get(P::Theme) == 2);
  CHECK(prefs.Get(P::Horizontal) == 0);
  CHECK(prefs.Get(P::SidebarWidth) == 240);
  CHECK(prefs.Get(P::Wallpaper) == 0);
  CHECK(prefs.Get(P::Engine) == 3);
  CHECK(prefs.TextFor(P::Quick2) == L"https://example.org/news");
  Storage unavailable;
  CHECK(!prefs.Reset(unavailable, false).empty());
  CHECK(prefs.Get(P::Engine) == 3);
  CHECK(prefs.Reset(store, false).empty());
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::Theme) == 2);
  CHECK(prefs.Get(P::Wallpaper) == 2);
  CHECK(prefs.Get(P::Engine) == 0);
  CHECK(prefs.TextFor(P::KeepAwake).empty());
  CHECK(prefs.Display(P::Quick2) == L"GitHub");
  CHECK(store.Setting(L"future-option") == L"untouched");
  CHECK(store.LoadSession().tabs.at(0).group == L"Journal");
  CHECK(store.IsBookmarked(L"https://example.org/"));
  CHECK(store.History().at(0).title == L"Visited");
}

void malformed_profile_cannot_resume_unsafe_options(Storage& store, const fs::path& path) {
  CHECK(store.SetSettings({{L"sidebarWidth", L"499"},
                           {L"splitRatio", L"30garbage"},
                           {L"theme", L"-1"},
                           {L"wallpaper", L""},
                           {L"workspace0", L"Study"},
                           {L"workspace1", L"STUDY"},
                           {L"restore", L"2"},
                           {L"homeUrl", L"file:///tmp"},
                           {L"keepAwake", L"example.org:8080"},
                           {L"askDownload", L"00"},
                           {L"downloadFolder", path.native()}}));
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::SidebarWidth) == 240);
  CHECK(prefs.Get(P::SplitRatio) == 50);
  CHECK(prefs.Get(P::Theme) == 2);
  CHECK(prefs.Get(P::Wallpaper) == 2);
  CHECK(prefs.Get(P::Startup) == 0);
  CHECK(prefs.TextFor(P::HomeUrl).empty());
  CHECK(prefs.TextFor(P::KeepAwake).empty());
  CHECK(prefs.Get(P::AskDownload) == 1);
  CHECK(prefs.Display(P::Workspace1) == L"Focus");
  CHECK(prefs.Save(store, {{P::Workspace0, L"New topics"}, {P::HomeUrl, L"https://example.org/"}}).empty());
  CHECK(prefs.Load(store));
  CHECK(prefs.Get(P::Startup) == 0);
  CHECK(prefs.Display(P::Workspace1) == L"Focus");
}

void every_listed_choice_can_be_saved(Storage& store, const fs::path& path) {
  Preferences prefs;
  CHECK(prefs.Load(store));
  CHECK(prefs.Reset(store, false).empty());
  CHECK(
      prefs.Save(store, {{P::HomeUrl, L"https://example.org/"}, {P::DownloadFolder, path.native()}}).empty());
  std::set<std::wstring> keys;
  CHECK(Catalog().size() == static_cast<size_t>(P::Count));
  for (const auto& item : Catalog()) {
    CHECK(Describe(item.id).id == item.id);
    if (item.type == Control::Command) continue;
    CHECK(*item.key && keys.insert(item.key).second);
    auto choices = item.choices;
    if (item.type == Control::Toggle) choices = {{0, L"Off"}, {1, L"On"}};
    for (const auto& choice : choices) {
      CHECK(prefs.Save(store, {{item.id, std::to_wstring(choice.number)}}).empty());
      Preferences reopened;
      CHECK(reopened.Load(store));
      CHECK(reopened.Get(item.id) == choice.number);
      CHECK(reopened.Display(item.id) == choice.label);
    }
  }
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc != 2 || !fs::path(argv[1]).is_absolute()) return 2;
  try {
    const auto path = fs::path(argv[1]) / (L"Preferences " + std::to_wstring(GetCurrentProcessId()));
    CHECK(fs::create_directory(path));
    {
      Storage store;
      CHECK(store.Open(path));
      new_and_upgraded_profiles(store);
      save_and_reject_batches(store);
      home_and_shortcut_addresses(store);
      distinct_workspace_names(store);
      host_exceptions(store);
      downloads_require_an_existing_local_folder(store, path);
      reset_scope(store);
      malformed_profile_cannot_resume_unsafe_options(store, path);
      every_listed_choice_can_be_saved(store, path);
    }
    CHECK(fs::remove(path / L"browser.sqlite3"));
    CHECK(fs::remove(path));
    std::puts("Preference tests passed");
    return 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
  }
}
