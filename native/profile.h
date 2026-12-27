#pragma once

#include <windows.h>

#include <filesystem>

namespace blood {
// Reject network paths before resolving their components. Normalize a second
// time after existing junctions are resolved, before any directory is created.
inline std::filesystem::path LocalProfile(std::filesystem::path path) {
  auto local = [](const std::filesystem::path& p) {
    const auto drive = p.root_name().native();
    if (!p.is_absolute() || p == p.root_path() || drive.size() != 2 || drive[1] != L':' ||
        !((drive[0] >= L'A' && drive[0] <= L'Z') || (drive[0] >= L'a' && drive[0] <= L'z')))
      return false;
    auto type = GetDriveTypeW(p.root_path().c_str());
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
  };
  path.make_preferred();
  if (!local(path)) return {};
  std::error_code ec;
  auto resolved = std::filesystem::weakly_canonical(path, ec);
  if (ec || !local(resolved)) return {};
  return resolved;
}
}  // namespace blood
