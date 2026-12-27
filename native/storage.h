#pragma once

#include <climits>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct sqlite3;

namespace blood {

struct SessionTab {
  std::wstring url, title;
  bool pinned = false;
  int workspace = 0;
  std::wstring group = {};
};

struct Session {
  std::vector<SessionTab> tabs;
  int active = 0;
};

struct Link {
  std::wstring url, title;
};

// Preserve SQLite's UTF-8 text for Blood's ranker. Only displayed history
// matches need to be converted to UTF-16 for the Windows UI.
struct SearchLink {
  std::string url, title;
};

// Use one instance on the browser UI thread. Consult Error() after a failed
// write or an empty read to distinguish a missing value from a database error.
class Storage {
 public:
  Storage() = default;
  ~Storage();
  Storage(const Storage&) = delete;
  Storage& operator=(const Storage&) = delete;

  bool Open(const std::filesystem::path& profile_dir) noexcept;

  // Also attempts to commit queued history. FlushVisits reports any remaining failure.
  bool SaveSession(const Session& session) noexcept;
  Session LoadSession() noexcept;

  bool SetBookmark(const Link& link, bool saved) noexcept;
  bool IsBookmarked(const std::wstring& url) noexcept;
  std::vector<Link> Bookmarks(int limit = INT_MAX) noexcept;

  // Defer background visits until the next save, history read or foreground visit.
  bool Visit(const Link& link, bool defer = false) noexcept;
  bool FlushVisits() noexcept;
  std::vector<Link> History(int limit = 500) noexcept;
  std::vector<SearchLink> SearchHistory() noexcept;
  bool ClearHistory() noexcept;

  bool SetSetting(const std::wstring& key, const std::wstring& value) noexcept;
  std::wstring Setting(const std::wstring& key, const std::wstring& fallback = L"") noexcept;
  bool SetSettings(const std::vector<std::pair<std::wstring, std::wstring>>& values,
                   bool clearSession = false) noexcept;
  std::map<std::wstring, std::wstring> Settings() noexcept;
  std::wstring Error() const noexcept;

 private:
  template <typename F>
  auto Try(F action) noexcept -> decltype(action());

  bool WriteSession(const Session& session, bool includeVisits) noexcept;
  std::vector<Link> pendingVisits_;
  sqlite3* db_ = nullptr;
  std::wstring error_;
};

}  // namespace blood
