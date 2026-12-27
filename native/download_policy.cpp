#include "download_policy.h"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <utility>

#include "include/cef_task.h"
#include "profile.h"

namespace blood {
namespace {
using Path = std::filesystem::path;
using Text = std::wstring;

// Cancellation can arrive before Chromium releases its partial file. Only
// retry the original, empty staging directory, even if its path is reused.
class EmptyStage final : public CefTask {
 public:
  EmptyStage(Path stage, const FILE_ID_INFO& id) : stage_(std::move(stage)), id_(id) {}

  static void Remove(const Path& stage) {
    if (RemoveDirectoryW(stage.c_str())) return;
    const auto error = GetLastError();
    if (error != ERROR_SHARING_VIOLATION && error != ERROR_DIR_NOT_EMPTY && error != ERROR_ACCESS_DENIED)
      return;
    auto handle = Open(stage, FILE_READ_ATTRIBUTES);
    if (handle == INVALID_HANDLE_VALUE) return;
    FILE_ID_INFO id{};
    const bool valid = Identify(handle, id);
    CloseHandle(handle);
    if (valid) CefPostDelayedTask(TID_FILE_BACKGROUND, new EmptyStage(stage, id), 100);
  }

  void Execute() override {
    auto handle = Open(stage_, FILE_READ_ATTRIBUTES | DELETE);
    if (handle != INVALID_HANDLE_VALUE) {
      FILE_ID_INFO id{};
      const bool same = Identify(handle, id) && id.VolumeSerialNumber == id_.VolumeSerialNumber &&
                        !memcmp(&id.FileId, &id_.FileId, sizeof(id.FileId));
      // Windows rejects this operation on nonempty directories.
      FILE_DISPOSITION_INFO remove{TRUE};
      const bool done =
          same && SetFileInformationByHandle(handle, FileDispositionInfo, &remove, sizeof(remove));
      CloseHandle(handle);
      if (!same || done) return;
    }
    if (++attempt_ < 6) CefPostDelayedTask(TID_FILE_BACKGROUND, this, 100 << attempt_);
  }

 private:
  static HANDLE Open(const Path& path, DWORD access) {
    return CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  }
  static bool Identify(HANDLE handle, FILE_ID_INFO& id) {
    FILE_ATTRIBUTE_TAG_INFO tag{};
    return GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &tag, sizeof(tag)) &&
           (tag.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id));
  }

  Path stage_;
  FILE_ID_INFO id_;
  int attempt_ = 0;
  IMPLEMENT_REFCOUNTING(EmptyStage);
};

bool PlainName(const Text& name) {
  if (name.empty() || name.front() == L'.' || name.back() == L'.' || name.back() == L' ' ||
      name.find_first_of(L"<>:\"/\\|?*") != Text::npos)
    return false;
  for (wchar_t c : name) {
    if (c < 32 || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069)) return false;
  }
  const auto base = name.substr(0, name.find(L'.'));
  if (base.back() == L' ' || base == L"con" || base == L"prn" || base == L"aux" || base == L"nul" ||
      base == L"conin$" || base == L"conout$" || base == L"clock$")
    return false;
  if (base.size() == 4 && (base.starts_with(L"com") || base.starts_with(L"lpt"))) {
    // Windows also recognizes superscript digits in reserved device names.
    constexpr std::wstring_view devices = L"0123456789\u00b9\u00b2\u00b3";
    if (devices.find(base.back()) != std::wstring_view::npos) return false;
  }
  return true;
}

bool CanSaveWithoutPrompt(const Text& extension) {
  // Keep scripts, executables, shortcuts and unfamiliar formats behind Save As.
  static constexpr std::wstring_view types[]{L".pdf",  L".txt", L".csv",  L".docx", L".xlsx", L".pptx",
                                             L".odt",  L".ods", L".epub", L".jpg",  L".jpeg", L".png",
                                             L".webp", L".gif", L".avif", L".mp4",  L".webm", L".mov",
                                             L".mp3",  L".ogg", L".wav",  L".flac", L".m4a"};
  return std::find(std::begin(types), std::end(types), extension) != std::end(types);
}
}  // namespace

DownloadTarget DownloadPolicy::Begin(uint32_t id, const Text& folder, const Text& name, bool ask) {
  if (folder.empty() || folder.find(L'\0') != Text::npos || pending_.contains(id)) return {};
  auto lower = name;
  std::transform(lower.begin(), lower.end(), lower.begin(), std::towlower);
  if (!PlainName(lower)) return {};
  const auto base = LocalProfile(folder);
  std::error_code error;
  // Preferences store the canonical local path. A substituted junction should
  // trigger a prompt even if it currently resolves to another local directory.
  if (base.empty() || base.native() != folder || !std::filesystem::is_directory(base, error)) return {};
  const auto destination = base / name;
  if (ask || !CanSaveWithoutPrompt(Path(lower).extension().native())) return {destination.native(), true};

  // A destination that was vacant when the transfer began may no longer be
  // vacant when it finishes. Give CEF an exclusive directory on the same
  // volume, then publish the complete file with a single no-replace rename.
  GUID idValue{};
  wchar_t token[39]{};
  if (FAILED(CoCreateGuid(&idValue)) || !StringFromGUID2(idValue, token, 39)) return {};
  const auto stage = base / (Text(L"Blood-") + token);
  const auto temporary = stage / name;
  if (temporary.native().size() + 16 >= MAX_PATH || !CreateDirectoryW(stage.c_str(), nullptr)) return {};
  pending_.emplace(id, temporary);
  return {temporary.native(), false};
}

Text DownloadPolicy::Finish(uint32_t id, bool complete) {
  auto transfer = pending_.extract(id);
  if (transfer.empty()) return {};
  const auto& source = transfer.mapped();
  const auto stage = source.parent_path();
  if (!complete) {
    // Chromium owns incomplete bytes. Never recursively remove a directory.
    EmptyStage::Remove(stage);
    return {};
  }
  const auto folder = stage.parent_path();
  auto target = folder / source.filename();
  for (int n = 1; n <= 1000; ++n) {
    if (MoveFileW(source.c_str(), target.c_str())) {
      EmptyStage::Remove(stage);
      return target.native();
    }
    const auto error = GetLastError();
    if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS) break;
    target =
        folder / (source.stem().native() + L" (" + std::to_wstring(n) + L")" + source.extension().native());
  }
  // A denied rename must leave the completed file accessible in Downloads.
  return source.native();
}

DownloadPolicy::~DownloadPolicy() {
  for (auto& transfer : pending_) RemoveDirectoryW(transfer.second.parent_path().c_str());
}
}  // namespace blood
