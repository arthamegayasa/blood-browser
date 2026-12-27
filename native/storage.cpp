#include "storage.h"

#include <winsqlite/winsqlite3.h>

#include <limits>
#include <utility>

namespace blood {
namespace {
constexpr char kWriteVisit[] = "INSERT OR REPLACE INTO history(url,title) VALUES(?,?)";
constexpr char kWriteSetting[] = "INSERT OR REPLACE INTO settings(key,value) VALUES(?,?)";

struct StorageError {
  std::wstring message;
};

[[noreturn]] void Fail(sqlite3* db) {
  const auto* text = db ? static_cast<const wchar_t*>(sqlite3_errmsg16(db)) : nullptr;
  throw StorageError{text ? text : L"Profile database could not be opened"};
}

void Exec(sqlite3* db, const char* sql) {
  if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK) Fail(db);
}

class Transaction {
 public:
  explicit Transaction(sqlite3* db) : db_(db) { Exec(db_, "BEGIN IMMEDIATE"); }
  Transaction(const Transaction&) = delete;
  Transaction& operator=(const Transaction&) = delete;
  ~Transaction() {
    if (db_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
  }
  void Commit() {
    Exec(db_, "COMMIT");
    db_ = nullptr;
  }

 private:
  sqlite3* db_;
};

class Statement {
 public:
  Statement(sqlite3* db, const char* sql) : db_(db) {
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt_, nullptr) != SQLITE_OK) Fail(db_);
  }
  ~Statement() { sqlite3_finalize(stmt_); }
  Statement(const Statement&) = delete;
  Statement& operator=(const Statement&) = delete;

  void Bind(int index, const std::wstring& value) {
    if (value.size() > std::numeric_limits<int>::max() / sizeof(wchar_t))
      throw StorageError{L"Text value is too long"};
    const int bytes = static_cast<int>(value.size() * sizeof(wchar_t));
    if (sqlite3_bind_text16(stmt_, index, value.c_str(), bytes, SQLITE_TRANSIENT) != SQLITE_OK) Fail(db_);
  }
  void Bind(int index, int value) {
    if (sqlite3_bind_int(stmt_, index, value) != SQLITE_OK) Fail(db_);
  }
  bool Row() {
    const int result = sqlite3_step(stmt_);
    if (result == SQLITE_ROW) return true;
    if (result != SQLITE_DONE) Fail(db_);
    return false;
  }
  void Write() {
    if (sqlite3_step(stmt_) != SQLITE_DONE || sqlite3_reset(stmt_) != SQLITE_OK) Fail(db_);
  }
  void WritePair(const std::wstring& key, const std::wstring& value) {
    Bind(1, key);
    Bind(2, value);
    Write();
  }
  int Number(int index) const { return sqlite3_column_int(stmt_, index); }
  std::string Utf8(int index) const {
    const auto* bytes = reinterpret_cast<const char*>(sqlite3_column_text(stmt_, index));
    if (!bytes) Fail(db_);
    return {bytes, static_cast<size_t>(sqlite3_column_bytes(stmt_, index))};
  }
  std::wstring Text(int index) const {
    const auto* text = static_cast<const wchar_t*>(sqlite3_column_text16(stmt_, index));
    if (!text) Fail(db_);
    return {text, static_cast<size_t>(sqlite3_column_bytes16(stmt_, index)) / sizeof(wchar_t)};
  }

 private:
  sqlite3* db_;
  sqlite3_stmt* stmt_ = nullptr;
};

void WriteLink(sqlite3* db, const char* sql, const Link& link) {
  if (link.url.empty()) throw StorageError{L"URL required"};
  Statement statement(db, sql);
  statement.WritePair(link.url, link.title);
}

void WriteVisits(sqlite3* db, const std::vector<Link>& visits) {
  Statement insert(db, kWriteVisit);
  for (const auto& link : visits) insert.WritePair(link.url, link.title);
}

std::vector<Link> ReadLinks(sqlite3* db, const char* sql, int limit) {
  std::vector<Link> result;
  if (limit <= 0) return result;
  Statement query(db, sql);
  query.Bind(1, limit);
  while (query.Row()) result.push_back({query.Text(0), query.Text(1)});
  return result;
}
}  // namespace

template <typename F>
auto Storage::Try(F action) noexcept -> decltype(action()) {
  error_.clear();
  try {
    return action();
  } catch (StorageError& error) {
    error_ = std::move(error.message);
  } catch (...) {
    // Errors from the filesystem and allocator must not escape a CEF callback.
    try {
      error_ = L"Could not access browser profile";
    } catch (...) {
    }
  }
  return {};
}

Storage::~Storage() {
  FlushVisits();
  sqlite3_close_v2(db_);
}

std::wstring Storage::Error() const noexcept {
  try {
    return error_;
  } catch (...) {
    return {};
  }
}

bool Storage::Open(const std::filesystem::path& profile_dir) noexcept {
  if (!FlushVisits()) return false;
  sqlite3_close_v2(std::exchange(db_, nullptr));
  const bool ok = Try([&] {
    if (!profile_dir.is_absolute() || profile_dir.native().find(L'\0') != std::wstring::npos)
      throw StorageError{L"Expected an absolute profile directory"};
    std::filesystem::create_directories(profile_dir);
    const auto path = profile_dir / L"browser.sqlite3";
    if (sqlite3_open16(path.c_str(), &db_) != SQLITE_OK) Fail(db_);
    sqlite3_busy_timeout(db_, 100);
    sqlite3_limit(db_, SQLITE_LIMIT_LENGTH, 4 * 1024 * 1024);
    Exec(db_,
         "PRAGMA trusted_schema=OFF; PRAGMA temp_store=MEMORY;"
         "PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; PRAGMA secure_delete=ON;");
    Transaction tx(db_);
    Exec(db_,
         "CREATE TABLE IF NOT EXISTS session("
         "slot INTEGER PRIMARY KEY, url TEXT NOT NULL, title TEXT NOT NULL,"
         "pinned INTEGER NOT NULL, workspace INTEGER NOT NULL CHECK(workspace >= 0),"
         "active INTEGER NOT NULL);"
         // Keep the six-column session format. The 0.1 browser replaces the
         // whole session with DELETE + INSERT and does not enable foreign keys.
         "CREATE TABLE IF NOT EXISTS session_groups(slot INTEGER PRIMARY KEY, name TEXT NOT NULL);"
         "CREATE TRIGGER IF NOT EXISTS forget_tab_group AFTER DELETE ON session BEGIN"
         " DELETE FROM session_groups WHERE slot=OLD.slot; END;"
         "CREATE TABLE IF NOT EXISTS bookmarks(url TEXT UNIQUE NOT NULL, title TEXT NOT NULL);"
         "CREATE TABLE IF NOT EXISTS history(url TEXT UNIQUE NOT NULL, title TEXT NOT NULL);"
         "CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY NOT NULL, value TEXT NOT NULL);"
         "CREATE TRIGGER IF NOT EXISTS trim_history AFTER INSERT ON history"
         " WHEN (SELECT count(*) FROM history)>5000 BEGIN"
         " DELETE FROM history WHERE rowid=(SELECT min(rowid) FROM history); END;");
    tx.Commit();
    return true;
  });
  if (!ok) sqlite3_close_v2(std::exchange(db_, nullptr));
  return ok;
}

bool Storage::SaveSession(const Session& session) noexcept {
  // Share one durable commit in the common case. A failed history batch
  // remains queued and must never prevent saving the open tabs.
  if (!pendingVisits_.empty() && WriteSession(session, true)) return true;
  return WriteSession(session, false);
}

bool Storage::WriteSession(const Session& session, bool includeVisits) noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    if (session.active < 0 || session.tabs.size() > std::numeric_limits<int>::max() ||
        (session.tabs.empty() ? session.active != 0
                              : static_cast<size_t>(session.active) >= session.tabs.size()))
      throw StorageError{L"Invalid active tab"};
    Transaction tx(db_);
    // Slots are stable across ordinary tab switches. Updating just the two
    // active markers avoids rewriting every URL and group on each checkpoint.
    Statement trim(db_, "DELETE FROM session WHERE slot<0 OR slot>=?");
    trim.Bind(1, static_cast<int>(session.tabs.size()));
    trim.Write();
    Statement insert(db_,
                     "INSERT INTO session(slot,url,title,pinned,workspace,active) VALUES(?,?,?,?,?,?)"
                     " ON CONFLICT(slot) DO UPDATE SET url=excluded.url,title=excluded.title,"
                     " pinned=excluded.pinned,workspace=excluded.workspace,active=excluded.active"
                     " WHERE url!=excluded.url OR title!=excluded.title OR pinned!=excluded.pinned"
                     " OR workspace!=excluded.workspace OR active!=excluded.active");
    Statement group(db_,
                    "INSERT INTO session_groups(slot,name) VALUES(?,?)"
                    " ON CONFLICT(slot) DO UPDATE SET name=excluded.name WHERE name!=excluded.name");
    Statement ungroup(db_, "DELETE FROM session_groups WHERE slot=?");
    int slot = 0;
    for (const auto& tab : session.tabs) {
      insert.Bind(1, slot);
      insert.Bind(2, tab.url);
      insert.Bind(3, tab.title);
      insert.Bind(4, tab.pinned);
      insert.Bind(5, tab.workspace);
      insert.Bind(6, slot == session.active);
      insert.Write();
      if (!tab.group.empty()) {
        group.Bind(1, slot);
        group.Bind(2, tab.group);
        group.Write();
      } else {
        ungroup.Bind(1, slot);
        ungroup.Write();
      }
      ++slot;
    }
    if (includeVisits) WriteVisits(db_, pendingVisits_);
    tx.Commit();
    if (includeVisits) pendingVisits_.clear();
    return true;
  });
}

Session Storage::LoadSession() noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    Session session;
    Statement query(db_,
                    "SELECT url,title,pinned,workspace,active,COALESCE(name,'') "
                    "FROM session LEFT JOIN session_groups USING(slot) ORDER BY slot");
    while (query.Row()) {
      if (query.Number(4)) session.active = static_cast<int>(session.tabs.size());
      session.tabs.push_back(
          {query.Text(0), query.Text(1), query.Number(2) != 0, query.Number(3), query.Text(5)});
    }
    return session;
  });
}

bool Storage::SetBookmark(const Link& link, bool saved) noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    if (saved) {
      WriteLink(db_, "INSERT OR REPLACE INTO bookmarks(url,title) VALUES(?,?)", link);
    } else {
      Statement remove(db_, "DELETE FROM bookmarks WHERE url=?");
      remove.Bind(1, link.url);
      remove.Write();
    }
    return true;
  });
}

bool Storage::IsBookmarked(const std::wstring& url) noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    Statement query(db_, "SELECT 1 FROM bookmarks WHERE url=?");
    query.Bind(1, url);
    return query.Row();
  });
}

std::vector<Link> Storage::Bookmarks(int limit) noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    return ReadLinks(db_, "SELECT url,title FROM bookmarks ORDER BY rowid DESC LIMIT ?", limit);
  });
}

bool Storage::Visit(const Link& link, bool defer) noexcept {
  // Bound queued data, including on repeated disk failures. Write unusually
  // large entries individually so a SQLite size error cannot block a batch.
  const bool queue = defer && link.url.size() + link.title.size() <= 65536;
  if ((!queue || pendingVisits_.size() >= 64) && !FlushVisits()) return false;
  return Try([&] {
    if (!db_) Fail(nullptr);
    if (queue) {
      if (link.url.empty()) throw StorageError{L"URL required"};
      pendingVisits_.push_back(link);
    } else {
      WriteLink(db_, kWriteVisit, link);
    }
    return true;
  });
}

bool Storage::FlushVisits() noexcept {
  if (pendingVisits_.empty()) return true;
  return Try([&] {
    Transaction tx(db_);
    WriteVisits(db_, pendingVisits_);
    tx.Commit();
    pendingVisits_.clear();
    return true;
  });
}

std::vector<Link> Storage::History(int limit) noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    // WAL readers can still see committed rows if another writer blocks the
    // flush. Preserve the error and pending entries for a later retry.
    FlushVisits();
    return ReadLinks(db_, "SELECT url,title FROM history ORDER BY rowid DESC LIMIT ?", limit);
  });
}

std::vector<SearchLink> Storage::SearchHistory() noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    FlushVisits();
    Statement query(db_, "SELECT url,title FROM history ORDER BY rowid DESC LIMIT 5000");
    std::vector<SearchLink> snapshot;
    while (query.Row()) snapshot.push_back({query.Utf8(0), query.Utf8(1)});
    return snapshot;
  });
}

bool Storage::ClearHistory() noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    Exec(db_, "DELETE FROM history");
    pendingVisits_.clear();
    // Truncate stale WAL frames where possible, without requiring other readers to close.
    sqlite3_wal_checkpoint_v2(db_, "main", SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr);
    return true;
  });
}

bool Storage::SetSetting(const std::wstring& key, const std::wstring& value) noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    Statement insert(db_, kWriteSetting);
    insert.WritePair(key, value);
    return true;
  });
}

bool Storage::SetSettings(const std::vector<std::pair<std::wstring, std::wstring>>& values,
                          bool clearSession) noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    Transaction tx(db_);
    Statement insert(db_, kWriteSetting);
    for (const auto& [key, value] : values) insert.WritePair(key, value);
    // A failed session cleanup must roll back the startup choice as well.
    if (clearSession) Exec(db_, "DELETE FROM session");
    tx.Commit();
    return true;
  });
}

std::map<std::wstring, std::wstring> Storage::Settings() noexcept {
  return Try([&] {
    if (!db_) Fail(nullptr);
    std::map<std::wstring, std::wstring> result;
    Statement query(db_, "SELECT key,value FROM settings");
    while (query.Row()) result.emplace(query.Text(0), query.Text(1));
    return result;
  });
}

std::wstring Storage::Setting(const std::wstring& key, const std::wstring& fallback) noexcept {
  std::wstring result;
  const bool found = Try([&] {
    if (!db_) Fail(nullptr);
    Statement query(db_, "SELECT value FROM settings WHERE key=?");
    query.Bind(1, key);
    if (!query.Row()) return false;
    result = query.Text(0);
    return true;
  });
  if (found) return result;
  try {
    return fallback;
  } catch (...) {
    return {};
  }
}

}  // namespace blood
