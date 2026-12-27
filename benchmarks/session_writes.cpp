// Measure storage alone, without a renderer, network access or user data.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <vector>

#include "storage.h"

namespace {
using Clock = std::chrono::steady_clock;
using namespace blood;

bool Measure(const std::filesystem::path& profile, int count) {
  Storage store;
  if (!store.Open(profile)) return false;
  Session session;
  for (int i = 0; i < count; ++i) {
    auto url = L"https://example.org/article/" + std::to_wstring(i) +
               L"/reading?source=related&language=English&sort=newest";
    auto title = L"Reading list item " + std::to_wstring(i) + L" — a sample title with some details";
    session.tabs.push_back({url, title, i < 3, i % 3, i % 8 == 6 ? L"Reading" : L""});
  }
  if (!store.SaveSession(session)) return false;
  for (const std::string_view mode : {"unchanged", "switch", "titles"}) {
    constexpr int rounds = 65;
    std::vector<double> samples;
    samples.reserve(rounds);
    IO_COUNTERS before{}, after{};
    if (!GetProcessIoCounters(GetCurrentProcess(), &before)) return false;
    for (int i = 0; i < rounds; ++i) {
      if (mode == "switch") session.active = (i + 1) % count;
      if (mode == "titles") {
        for (auto& tab : session.tabs)
          tab.title = L"Reading list item — a detailed title, updated " + std::to_wstring(i);
      }
      const auto start = Clock::now();
      if (!store.SaveSession(session)) return false;
      samples.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }
    if (!GetProcessIoCounters(GetCurrentProcess(), &after)) return false;
    const auto saved = store.LoadSession();
    if (saved.tabs.size() != session.tabs.size() || saved.active != session.active) return false;
    for (int i = 0; i < count; ++i) {
      const auto& a = session.tabs[i];
      const auto& b = saved.tabs[i];
      if (a.url != b.url || a.title != b.title || a.pinned != b.pinned || a.workspace != b.workspace ||
          a.group != b.group)
        return false;
    }
    std::printf("%d %s %llu", count, mode.data(), after.WriteTransferCount - before.WriteTransferCount);
    for (auto ms : samples) std::printf(" %.4f", ms);
    std::puts("");
  }
  return true;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc != 2 || !std::filesystem::path(argv[1]).is_absolute()) return 1;
  for (const int count : {20, 100, 500}) {
    const auto profile = std::filesystem::path(argv[1]) / std::to_wstring(count);
    if (!std::filesystem::create_directory(profile) || !Measure(profile, count)) return 2;
  }
  return 0;
}
