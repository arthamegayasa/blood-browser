#include "preferences.h"

#include <algorithm>

#include "profile.h"

namespace blood {
bool WebUrl(const std::wstring& url);

bool IsPlainText(const std::wstring& value) {
  // Keep controls and bidirectional overrides out of labels and displayed URLs.
  for (auto c : value)
    if (c < 32 || (c >= 0x7f && c <= 0x9f) || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069))
      return false;
  return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.c_str(), -1, nullptr, 0, nullptr, nullptr) >
         0;
}

namespace {
using P = Pref;

bool Numeric(const Setting& item) { return item.type == Control::Toggle || !item.choices.empty(); }

std::wstring DefaultValue(const Setting& item) { return Numeric(item) ? std::to_wstring(item.initial) : L""; }

bool Allowed(const Setting& item, int number) {
  if (item.type == Control::Toggle) return number == 0 || number == 1;
  if (item.id == P::SidebarWidth) return number >= kSidebarMin && number <= kSidebarMax;
  if (item.id == P::SplitRatio) return number >= kSplitMin && number <= kSplitMax;
  return std::any_of(item.choices.begin(), item.choices.end(),
                     [number](const Choice& choice) { return choice.number == number; });
}

std::wstring Trim(const std::wstring& value) {
  constexpr auto spaces = L" \t\r\n";
  const auto first = value.find_first_not_of(spaces);
  return first == std::wstring::npos ? L"" : value.substr(first, value.find_last_not_of(spaces) - first + 1);
}

bool Address(const std::wstring& value) {
  // CEF can repair missing or extra slashes during navigation. A stored
  // destination must already have an explicit scheme and authority.
  size_t start = 0;
  if (!_wcsnicmp(value.c_str(), L"https://", 8)) start = 8;
  if (!_wcsnicmp(value.c_str(), L"http://", 7)) start = 7;
  return start && value.size() > start && value[start] != L'/' && WebUrl(value);
}

std::wstring LocalFolder(const std::wstring& value) {
  auto path = LocalProfile(value);
  std::error_code ec;
  return !path.empty() && std::filesystem::is_directory(path, ec) ? path.native() : L"";
}

bool UniqueName(const Preferences& prefs, Pref id) {
  const auto& name = prefs.TextFor(id);
  if (name.empty()) return true;
  const auto matches = [&](const std::wstring& other) {
    return CompareStringOrdinal(name.c_str(), -1, other.c_str(), -1, TRUE) == CSTR_EQUAL;
  };
  // Reserve each default so restoring one workspace never renames another.
  for (auto other : {P::Workspace0, P::Workspace1, P::Workspace2})
    if (other != id && (matches(Describe(other).placeholder) || matches(prefs.TextFor(other)))) return false;
  return true;
}

bool NormalizeHosts(std::wstring& value) {
  if (value.empty()) return true;
  if (value.size() > 2048) return false;
  std::wstring normalized;
  size_t start = 0;
  for (;;) {
    const auto comma = value.find(L',', start);
    auto host = Trim(value.substr(start, comma - start));
    if (host.ends_with(L'.')) host.pop_back();
    if (host.empty() || host.size() > 253) return false;
    for (auto& c : host)
      if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
    if (host.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789-.") != std::wstring::npos) return false;
    size_t label = 0;
    for (size_t i = 0; i <= host.size(); ++i) {
      if (i != host.size() && host[i] != L'.') continue;
      if (i == label || i - label > 63 || host[label] == L'-' || host[i - 1] == L'-') return false;
      label = i + 1;
    }
    if (!normalized.empty()) normalized += L',';
    normalized += host;
    if (comma == std::wstring::npos) break;
    start = comma + 1;
  }
  value = std::move(normalized);
  return true;
}
}  // namespace

std::wstring Preferences::Assign(const Setting& item, std::wstring value) {
  const size_t index = static_cast<size_t>(item.id);
  if (item.type == Control::Command) return L"This action cannot be saved.";
  if (Numeric(item)) {
    if (value.empty() || value.size() > 9 || (value.size() > 1 && value.front() == L'0') ||
        value.find_first_not_of(L"0123456789") != std::wstring::npos)
      return L"Choose a valid option.";
    int number = 0;
    for (auto c : value) number = number * 10 + (c - L'0');
    if (!Allowed(item, number)) return L"Choose a valid option.";
    numbers_[index] = number;
    values_[index] = std::to_wstring(number);
    return {};
  }
  value = Trim(value);
  if (!IsPlainText(value)) return L"Use plain text without control characters.";
  if (item.type == Control::Text && value.size() > 32) return L"Use up to 32 characters.";
  if (item.type == Control::Hosts && !NormalizeHosts(value))
    return L"Enter host names separated by commas, without paths or ports.";
  if (item.type == Control::Address && !value.empty() && !Address(value))
    return L"Enter a valid HTTP or HTTPS address.";
  if (item.type == Control::Folder && !value.empty()) {
    value = LocalFolder(value);
    if (value.empty()) return L"Choose an existing folder on a local drive.";
  }
  values_[index] = std::move(value);
  return {};
}

bool Preferences::Load(Storage& store) {
  auto saved = store.Settings();
  if (!store.Error().empty()) return false;
  // An explicit choice in the current format always takes priority over 0.1.
  for (auto [id, key] : {std::pair{P::Theme, L"dark"}, std::pair{P::Wallpaper, L"artwork"}}) {
    auto old = saved.find(key);
    if (old != saved.end() && (old->second == L"0" || old->second == L"1"))
      saved.try_emplace(Describe(id).key, old->second);
  }
  Preferences next;
  for (const auto& item : Catalog()) {
    if (item.type == Control::Command) continue;
    const auto it = saved.find(item.key);
    // Only a folder explicitly selected by the user may be canonicalized.
    // A new junction at a saved path must never redirect automatic downloads.
    if (it == saved.end() || !next.Assign(item, it->second).empty() ||
        (item.type == Control::Folder && next.TextFor(item.id) != it->second))
      next.Assign(item, DefaultValue(item));
  }
  if (next.Get(P::Startup) == 2 && next.TextFor(P::HomeUrl).empty()) next.Assign(Describe(P::Startup), L"0");
  if (next.TextFor(P::DownloadFolder).empty()) next.Assign(Describe(P::AskDownload), L"1");
  for (auto id : {P::Workspace2, P::Workspace1, P::Workspace0})
    if (!UniqueName(next, id)) next.Assign(Describe(id), L"");
  *this = std::move(next);
  return true;
}

std::wstring Preferences::Display(Pref id) const {
  const auto& item = Describe(id);
  if (item.type == Control::Toggle) return Get(id) ? L"On" : L"Off";
  if (id == P::SidebarWidth) return TextFor(id) + L" px";
  if (id == P::SplitRatio) return TextFor(id) + L" / " + std::to_wstring(100 - Get(id));
  for (const auto& choice : item.choices)
    if (choice.number == Get(id)) return choice.label;
  return TextFor(id).empty() ? item.placeholder : TextFor(id);
}

std::wstring Preferences::Save(Storage& store, const PreferenceBatch& changes) {
  if (changes.empty()) return {};
  Preferences next = *this;
  std::array<bool, static_cast<size_t>(P::Count)> changed{};
  auto touched = [&](P id) -> bool& { return changed[static_cast<size_t>(id)]; };
  for (const auto& [id, value] : changes) {
    if (static_cast<size_t>(id) >= changed.size()) return L"Unknown preference.";
    if (auto error = next.Assign(Describe(id), value); !error.empty()) return error;
    touched(id) = true;
  }
  for (auto id : {P::Workspace0, P::Workspace1, P::Workspace2})
    if (!UniqueName(next, id)) return L"Choose a different workspace name.";
  if (next.Get(P::Startup) == 2 && next.TextFor(P::HomeUrl).empty()) {
    if (touched(P::Startup)) return L"Set a home address first.";
    next.Assign(Describe(P::Startup), L"0");
  }
  if (!next.Get(P::AskDownload)) {
    const auto& folder = next.TextFor(P::DownloadFolder);
    if (touched(P::AskDownload) && (folder.empty() || LocalFolder(folder) != folder))
      return L"Choose a download folder first.";
    if (folder.empty()) next.Assign(Describe(P::AskDownload), L"1");
  }
  // Store linked choices together. Otherwise repairing a bad address or
  // folder can silently reactivate a previously rejected preference on restart.
  if (touched(P::HomeUrl)) touched(P::Startup) = true;
  if (touched(P::DownloadFolder)) touched(P::AskDownload) = true;
  if (touched(P::Workspace0) || touched(P::Workspace1) || touched(P::Workspace2))
    for (auto id : {P::Workspace0, P::Workspace1, P::Workspace2}) touched(id) = true;
  std::vector<std::pair<std::wstring, std::wstring>> updates;
  for (const auto& item : Catalog())
    if (touched(item.id)) updates.emplace_back(item.key, next.TextFor(item.id));
  const bool stopRestoring = Get(P::Startup) == 1 && next.Get(P::Startup) != 1;
  if (!store.SetSettings(updates, stopRestoring)) return L"Could not save preferences. Please try again.";
  *this = std::move(next);
  return {};
}

std::wstring Preferences::Reset(Storage& store, bool appearanceOnly) {
  PreferenceBatch changes;
  for (const auto& item : Catalog()) {
    if (item.type == Control::Command || (appearanceOnly && item.group != Group::Appearance)) continue;
    changes.emplace_back(item.id, DefaultValue(item));
  }
  return Save(store, changes);
}
}  // namespace blood
