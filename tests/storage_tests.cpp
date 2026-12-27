#include <process.h>
#include <windows.h>
#include <winsqlite/winsqlite3.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "../native/profile.h"
#include "../native/storage.h"

namespace fs = std::filesystem;
using namespace blood;

namespace {
#define CHECK(condition)                                                 \
  do {                                                                   \
    if (!(condition)) throw std::runtime_error("Failed at " #condition); \
  } while (false)

void profile_must_be_local(const fs::path& path) {
  CHECK(LocalProfile(path) == path);
  CHECK(LocalProfile(path.generic_wstring()) == path);
  CHECK(LocalProfile(L"relative").empty());
  CHECK(LocalProfile(L"//example.invalid/share/test").empty());
  CHECK(LocalProfile(L"\\\\example.invalid\\share\\test").empty());
  CHECK(LocalProfile(L"\\\\?\\UNC\\example.invalid\\share\\test").empty());
  CHECK(LocalProfile(path.root_path()).empty());
}

void checkpoint_updates_only_changed_slots(const fs::path& path) {
  Storage store;
  CHECK(store.Open(path));
  Session session{{{L"https://example.net/a", L"Reading", false, 1, L"Notes"},
                   {L"https://example.net/b", L"Pinned", true, 0},
                   {L"https://example.net/c", L"Third", false, 1, L"Sources"}},
                  0};
  CHECK(store.SaveSession(session));
  sqlite3* db = nullptr;
  CHECK(sqlite3_open16((path / "browser.sqlite3").c_str(), &db) == SQLITE_OK);
  // Observe the work from another connection, including writes that restore
  // identical values. Only the two active flags should change on selection.
  CHECK(sqlite3_exec(
            db,
            "CREATE TABLE edits(kind TEXT);"
            "CREATE TRIGGER added AFTER INSERT ON session BEGIN INSERT INTO edits VALUES('add'); END;"
            "CREATE TRIGGER changed AFTER UPDATE ON session BEGIN INSERT INTO edits VALUES('edit'); END;"
            "CREATE TRIGGER lost AFTER DELETE ON session BEGIN INSERT INTO edits VALUES('drop'); END;",
            nullptr, nullptr, nullptr) == SQLITE_OK);
  CHECK(store.SaveSession(session));
  session.active = 1;
  CHECK(store.SaveSession(session));
  sqlite3_stmt* read = nullptr;
  CHECK(sqlite3_prepare_v2(db, "SELECT count(*),sum(kind='edit') FROM edits", -1, &read, nullptr) ==
        SQLITE_OK);
  CHECK(sqlite3_step(read) == SQLITE_ROW);
  CHECK(sqlite3_column_int(read, 0) == 2 && sqlite3_column_int(read, 1) == 2);
  sqlite3_finalize(read);
  CHECK(sqlite3_exec(db, "DROP TRIGGER added;DROP TRIGGER changed;DROP TRIGGER lost;DROP TABLE edits;",
                     nullptr, nullptr, nullptr) == SQLITE_OK);
  CHECK(sqlite3_close(db) == SQLITE_OK);

  // Shrinking, editing groups and then reusing slots cannot revive stale data.
  session.tabs.resize(2);
  session.tabs[0].group.clear();
  session.tabs[1] = {L"https://example.net/new", L"Changed", false, 2, L"Research"};
  CHECK(store.SaveSession(session));
  session.tabs[1].group = L"Research 🧠";
  session.tabs.push_back({L"", L"New tab"});
  CHECK(store.SaveSession(session));
  auto saved = store.LoadSession();
  CHECK(saved.active == 1 && saved.tabs.size() == 3);
  CHECK(saved.tabs[0].group.empty() && saved.tabs[2].group.empty());
  const auto& updated = saved.tabs[1];
  CHECK(updated.group == L"Research 🧠" && updated.title == L"Changed" && !updated.pinned);
  CHECK(updated.url == L"https://example.net/new" && updated.workspace == 2);
}

void session_round_trip(const fs::path& path) {
  {
    Storage store;
    CHECK(store.Open(path));
    CHECK(store.LoadSession().tabs.empty());
    Session session{{{L"", L"New tab", false, 0, L"Today's reading 🧠"},
                     {L"https://example.org/頭", L"O'Brien 🧠", true, 2}},
                    1};
    CHECK(store.SaveSession(session));
  }
  Storage store;
  CHECK(store.Open(path));
  Session restored = store.LoadSession();
  CHECK(restored.active == 1);
  CHECK(restored.tabs.size() == 2);
  CHECK(restored.tabs[0].url.empty());
  CHECK(restored.tabs[0].group == L"Today's reading 🧠");
  CHECK(restored.tabs[1].group.empty());
  CHECK(restored.tabs[1].url == L"https://example.org/頭");
  CHECK(restored.tabs[1].title == L"O'Brien 🧠");
  CHECK(restored.tabs[1].pinned);
  CHECK(restored.tabs[1].workspace == 2);
}

// Exercise the on-disk contract of the older browser, including six-value inserts.
void write_legacy_session(const fs::path& path) {
  sqlite3* db = nullptr;
  CHECK(sqlite3_open16((path / L"browser.sqlite3").c_str(), &db) == SQLITE_OK);
  const char* sql =
      "BEGIN;"
      "CREATE TABLE IF NOT EXISTS session("
      "slot INTEGER PRIMARY KEY, url TEXT NOT NULL, title TEXT NOT NULL,"
      "pinned INTEGER NOT NULL, workspace INTEGER NOT NULL CHECK(workspace >= 0),"
      "active INTEGER NOT NULL);"
      "DELETE FROM session;"
      "INSERT INTO session VALUES(0,'https://example.org/old','Old tab',1,2,1);"
      "COMMIT;";
  const int result = sqlite3_exec(db, sql, nullptr, nullptr, nullptr);
  CHECK(sqlite3_close(db) == SQLITE_OK);
  CHECK(result == SQLITE_OK);
}

void legacy_session_upgrade(const fs::path& path) {
  CHECK(fs::create_directory(path));
  write_legacy_session(path);
  {
    Storage store;
    CHECK(store.Open(path));
    auto restored = store.LoadSession();
    CHECK(restored.tabs.size() == 1);
    CHECK(restored.tabs[0].pinned);
    CHECK(restored.tabs[0].workspace == 2);
    CHECK(restored.tabs[0].group.empty());
    restored.tabs[0].group = L"Journal";
    CHECK(store.SaveSession(restored));
  }
  // The old browser saved a new session in the same slots with the same URL.
  write_legacy_session(path);
  {
    Storage store;
    CHECK(store.Open(path));
    const auto restored = store.LoadSession();
    CHECK(restored.tabs.size() == 1);
    CHECK(restored.tabs[0].url == L"https://example.org/old");
    CHECK(restored.tabs[0].group.empty());
  }
  CHECK(fs::remove(path / L"browser.sqlite3"));
  CHECK(fs::remove(path));
}

void failed_update_preserves_session(const fs::path& path) {
  Storage store;
  CHECK(store.Open(path));
  CHECK(
      store.SaveSession({{{L"", L"New tab"}, {L"https://keep.example", L"Keep me", false, 0, L"Kept"}}, 1}));
  // The second tab violates a database constraint after the first has been written.
  Session invalid{{{L"https://new.example", L"First"}, {L"", L"Invalid", false, -1}}, 1};
  CHECK(!store.SaveSession(invalid));
  CHECK(!store.Error().empty());
  CHECK(!store.SaveSession({{{L"", L"Only tab"}}, 1}));
  CHECK(store.Open(path));
  auto restored = store.LoadSession();
  CHECK(restored.active == 1);
  CHECK(restored.tabs.size() == 2);
  CHECK(restored.tabs[1].title == L"Keep me");
  CHECK(restored.tabs[1].group == L"Kept");
  CHECK(store.SaveSession({}));
  CHECK(store.LoadSession().tabs.empty());
  CHECK(store.Error().empty());
}

void bookmarks_are_unique(const fs::path& path) {
  Storage store;
  CHECK(store.Open(path));
  const std::wstring url = L"https://example.org/?q=';DROP TABLE bookmarks;--";
  CHECK(!store.IsBookmarked(url));
  CHECK(store.SetBookmark({url, L"Original"}, true));
  CHECK(store.SetBookmark({L"https://example.net", L"Other"}, true));
  CHECK(store.SetBookmark({url, L"Revised 日本語"}, true));
  CHECK(store.Open(path));
  CHECK(store.IsBookmarked(url));
  const auto latest = store.Bookmarks(1);
  CHECK(latest.size() == 1);
  CHECK(latest.front().url == url);
  CHECK(latest.front().title == L"Revised 日本語");
  CHECK(store.Bookmarks().size() == 2);
  CHECK(store.Bookmarks(-1).empty());
  CHECK(store.SetBookmark({url, L""}, false));
  CHECK(!store.IsBookmarked(url));
  CHECK(store.Bookmarks().size() == 1);
  CHECK(store.SetBookmark({L"https://example.net", L""}, false));
}

void background_history_is_ordered_and_atomic(const fs::path& path) {
  Storage observer;
  CHECK(observer.Open(path));
  {
    Storage store;
    CHECK(!store.Visit({L"https://example.org", L"Closed"}, true));
    CHECK(store.Open(path));
    CHECK(!store.Visit({L"", L"New tab"}, true));
    CHECK(store.Visit({L"https://example.org", L"First"}, true));
    CHECK(store.Visit({L"https://example.net", L"Second"}, true));
    CHECK(observer.History().empty());
    CHECK(store.Visit({L"https://example.org", L"Latest"}));
    const auto written = observer.History();
    CHECK(written.size() == 2 && written[0].title == L"Latest" && written[1].title == L"Second");
    CHECK(store.Visit({L"https://example.com", L"Lookup"}, true));
    CHECK(store.History(1).at(0).title == L"Lookup");
    CHECK(store.Visit({L"https://example.net/検索", L"Catatan 🧠"}, true));
    const auto snapshot = store.SearchHistory();
    CHECK(snapshot.size() == 4);
    CHECK(snapshot.at(0).title == "Catatan 🧠");
    CHECK(snapshot.at(0).url == "https://example.net/検索");
    CHECK(snapshot.at(1).title == "Lookup");
    CHECK(observer.History().size() == 4);
    CHECK(store.Visit({L"https://example.org", L"Forget"}, true));
    CHECK(store.ClearHistory());
    CHECK(store.FlushVisits());
    CHECK(observer.History().empty());
    CHECK(store.SearchHistory().empty());

    // A normal session checkpoint also publishes queued visits to other readers.
    CHECK(store.Visit({L"https://example.org", L"Checkpoint"}, true));
    CHECK(store.SaveSession({{{L"https://example.org", L"Saved page"}}, 0}));
    const auto saved = observer.History();
    CHECK(saved.size() == 1 && saved[0].title == L"Checkpoint");
    CHECK(store.ClearHistory());

    sqlite3* db = nullptr;
    CHECK(sqlite3_open16((path / "browser.sqlite3").c_str(), &db) == SQLITE_OK);
    // A competing writer can prevent a flush while WAL still allows reads.
    CHECK(store.Visit({L"https://example.org/saved", L"Saved before lock"}));
    CHECK(store.Visit({L"https://example.org/later", L"Pending"}, true));
    CHECK(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    const auto whileLocked = store.SearchHistory();
    CHECK(whileLocked.size() == 1 && whileLocked[0].title == "Saved before lock");
    CHECK(!store.Error().empty());
    const auto suggestions = store.History();
    CHECK(suggestions.size() == 1 && suggestions[0].title == L"Saved before lock");
    CHECK(!store.Error().empty());
    CHECK(sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(store.FlushVisits());
    CHECK(observer.History().at(0).title == L"Pending");
    CHECK(store.ClearHistory());
    CHECK(sqlite3_exec(db,
                       "CREATE TRIGGER fail_visit BEFORE INSERT ON history WHEN NEW.title='Fail'"
                       " BEGIN SELECT RAISE(ABORT,'retry'); END",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(store.Visit({L"https://example.org", L"Retry"}, true));
    CHECK(store.Visit({L"https://example.net", L"Fail"}, true));
    // A failed history batch cannot prevent saving or restoring the session.
    CHECK(store.SaveSession({{{L"https://example.net", L"Independent"}}, 0}));
    CHECK(observer.LoadSession().tabs.at(0).title == L"Independent");
    CHECK(!store.FlushVisits());
    CHECK(!store.Error().empty());
    CHECK(!store.Open(path / L"other"));
    CHECK(observer.History().empty());
    CHECK(sqlite3_exec(db, "DROP TRIGGER fail_visit", nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(sqlite3_close(db) == SQLITE_OK);
    CHECK(store.FlushVisits());
    CHECK(observer.History().size() == 2);
    CHECK(store.Visit({L"https://example.com", L"Shutdown"}, true));
  }
  CHECK(observer.History(1).at(0).title == L"Shutdown");
  CHECK(observer.ClearHistory());
}

void visits_are_bounded(const fs::path& path) {
  Storage store;
  CHECK(store.Open(path));
  CHECK(store.SetBookmark({L"https://example.net", L"Retain me"}, true));
  CHECK(!store.Visit({L"", L"New tab"}));
  CHECK(store.Visit({L"https://example.org", L"Original"}));
  CHECK(store.Visit({L"https://example.net", L"Second"}));
  CHECK(store.Visit({L"https://example.org", L"Latest"}));
  CHECK(store.Open(path));
  const auto history = store.History();
  CHECK(history.size() == 2);
  CHECK(history.front().title == L"Latest");
  CHECK(history.back().title == L"Second");
  CHECK(store.History(1).size() == 1);
  CHECK(store.History(-1).empty());
  for (int i = 0; i < 5001; ++i) {
    CHECK(store.Visit({L"https://example.org/" + std::to_wstring(i), L"Page"}));
  }
  const auto limited = store.History(6000);
  CHECK(limited.size() == 5000);
  CHECK(limited.back().url == L"https://example.org/1");
  CHECK(store.History().size() == 500);
  CHECK(store.SearchHistory().size() == 5000);
  CHECK(store.ClearHistory());
  CHECK(store.Open(path));
  CHECK(store.History().empty());
  CHECK(store.IsBookmarked(L"https://example.net"));
}

void settings_are_profile_specific(const fs::path& path) {
  Storage store;
  CHECK(!store.SaveSession({}));
  CHECK(!store.Error().empty());
  CHECK(!store.Open(L"relative"));
  CHECK(!store.SetSetting(L"theme", L"dark"));
  CHECK(store.Setting(L"theme", L"system") == L"system");
  CHECK(store.Open(path));
  CHECK(store.Setting(L"theme", L"system") == L"system");
  CHECK(store.Error().empty());
  CHECK(store.SetSetting(L"theme", L"dark"));
  CHECK(store.SetSetting(L"theme", L"light"));
  CHECK(store.SetSetting(L"custom", L""));
  CHECK(store.SetSetting(L"search", L"論文 🔎"));
  CHECK(store.Open(path / L"other"));
  CHECK(store.Setting(L"theme", L"system") == L"system");
  CHECK(store.Open(path));
  CHECK(store.Setting(L"theme") == L"light");
  CHECK(store.Setting(L"custom", L"fallback").empty());
  CHECK(store.Setting(L"search") == L"論文 🔎");
  CHECK(!store.Open(path / L"browser.sqlite3"));
  CHECK(!store.SetSetting(L"theme", L"lost"));
  CHECK(store.Open(path));
  CHECK(store.Setting(L"theme") == L"light");
  fs::remove(path / "other" / "browser.sqlite3");
  CHECK(fs::remove(path / "other"));
}

void update_related_settings(const fs::path& path) {
  Storage store;
  CHECK(!store.SetSettings({{L"horizontal", L"0"}}));
  CHECK(!store.Error().empty());
  CHECK(store.Settings().empty());
  CHECK(!store.Error().empty());
  CHECK(store.Open(path));
  CHECK(store.SetSetting(L"unrelated", L"Keep me"));
  CHECK(store.SetSettings({{L"horizontal", L"0"}, {L"space0", L"旅行"}, {L"home", L""}}));
  CHECK(store.Open(path));
  const auto settings = store.Settings();
  CHECK(store.Error().empty());
  CHECK(settings.at(L"unrelated") == L"Keep me");
  CHECK(settings.at(L"horizontal") == L"0");
  CHECK(settings.at(L"space0") == L"旅行");
  CHECK(settings.at(L"home").empty());
  // Fail after a successful first update by exceeding the SQLite value limit.
  const std::wstring oversized(4 * 1024 * 1024 + 1, L'x');
  CHECK(!store.SetSettings({{L"horizontal", L"1"}, {L"space0", oversized}}));
  CHECK(!store.Error().empty());
  CHECK(store.Open(path));
  CHECK(store.Settings() == settings);
}

void unreadable_profile_is_not_replaced(const fs::path& path) {
  CHECK(fs::create_directory(path));
  const auto db = path / L"browser.sqlite3";
  const std::string original = "Unrecognized data, keep for recovery";
  {
    std::ofstream output(db, std::ios::binary);
    CHECK(output << original);
  }
  Storage store;
  CHECK(!store.Open(path));
  CHECK(!store.Error().empty());
  CHECK(!store.SaveSession({}));
  {
    std::ifstream input(db, std::ios::binary);
    std::string content;
    std::getline(input, content, '\0');
    CHECK(content == original);
  }
  CHECK(fs::remove(db));
  CHECK(fs::remove(path));
}

// Exit without destroying Storage or closing the SQLite connection.
[[noreturn]] void write_then_exit(const fs::path& path) {
  Storage store;
  Session session;
  for (int i = 0; i < 100; ++i)
    session.tabs.push_back({L"https://example.org/" + std::to_wstring(i), L"Restored"});
  session.active = 53;
  session.tabs[53].group = L"Reading list";
  std::_Exit(fs::create_directory(path) && store.Open(path) && store.SaveSession(session) ? 0 : 1);
}

void unclean_exit_recovers_last_commit(const fs::path& executable, const fs::path& path) {
  const std::wstring quoted = L"\"" + path.native() + L"\"";
  CHECK(_wspawnl(_P_WAIT, executable.c_str(), L"storage_tests", L"--unclean-exit", quoted.c_str(), nullptr) ==
        0);
  {
    Storage store;
    CHECK(store.Open(path));
    const auto session = store.LoadSession();
    CHECK(session.tabs.size() == 100);
    CHECK(session.active == 53);
    CHECK(session.tabs[53].url == L"https://example.org/53");
    CHECK(session.tabs[53].group == L"Reading list");
    CHECK(session.tabs[54].group.empty());
    CHECK(session.tabs.back().url == L"https://example.org/99");
  }
  fs::remove(path / "browser.sqlite3");
  CHECK(fs::remove(path));
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc == 3 && std::wstring(argv[1]) == L"--unclean-exit" && fs::path(argv[2]).is_absolute())
    write_then_exit(argv[2]);
  if (argc != 2 || !fs::path(argv[1]).is_absolute()) {
    std::puts("Usage: storage_tests ABSOLUTE_SCRATCH_DIRECTORY");
    return 2;
  }
  try {
    const auto path = fs::path(argv[1]) / (L"Profile データ " + std::to_wstring(GetCurrentProcessId()));
    CHECK(fs::create_directory(path));
    profile_must_be_local(path);
    session_round_trip(path);
    legacy_session_upgrade(path / L"Legacy");
    checkpoint_updates_only_changed_slots(path);
    failed_update_preserves_session(path);
    bookmarks_are_unique(path);
    settings_are_profile_specific(path);
    update_related_settings(path);
    unreadable_profile_is_not_replaced(path / L"Damaged");
    unclean_exit_recovers_last_commit(fs::absolute(argv[0]), path / L"Unclean exit");
    background_history_is_ordered_and_atomic(path);
    visits_are_bounded(path);
    fs::remove(path / "browser.sqlite3");
    CHECK(fs::remove(path));
    std::puts("Storage tests passed");
    return 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
  }
}
