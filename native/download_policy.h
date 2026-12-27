#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace blood {
struct DownloadTarget {
  std::wstring path;
  bool ask = true;
};

// Owned by the CEF download handler on its UI thread.
class DownloadPolicy {
 public:
  ~DownloadPolicy();
  DownloadTarget Begin(uint32_t id, const std::wstring& folder, const std::wstring& name, bool ask);
  std::wstring Finish(uint32_t id, bool complete);

 private:
  std::map<uint32_t, std::filesystem::path> pending_;
};
}  // namespace blood
