#include "browser.h"

#include <shellapi.h>
#include <shlobj.h>
#include <winsqlite/winsqlite3.h>

#include "include/cef_sandbox_win.h"
#include "profile.h"
#include "pulse.h"

namespace blood {
namespace {
Launch Options() {
  Launch result;
  PWSTR local = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
    result.profile = std::filesystem::path(local) / L"BloodBrowser" / L"Default";
    CoTaskMemFree(local);
  }
  int count = 0;
  auto args = CommandLineToArgvW(GetCommandLineW(), &count);
  for (int n = 1; args && n < count; ++n) {
    Text arg(args[n]);
    if (arg.starts_with(L"--blood-profile=")) {
      result.profile = arg.substr(16);
    } else if (arg.starts_with(L"--window-size=")) {
      int x, y;
      if (swscanf_s(arg.c_str(), L"--window-size=%d,%d", &x, &y) == 2) {
        result.width = std::clamp(x, 700, 7680);
        result.height = std::clamp(y, 480, 4320);
      }
    } else if (!arg.starts_with(L"-") && result.urls.size() < kMaxTabs) {
      result.urls.push_back(arg);
    }
  }
  if (args) LocalFree(args);
  return result;
}

class App final : public CefApp, public CefBrowserProcessHandler {
 public:
  Browser* owner = nullptr;
  // Isolated test desktops can be classified as entirely occluded. Only accept
  // the fixed comparison switches with an explicit, separate profile.
  void OnBeforeCommandLineProcessing(const CefString& process, CefRefPtr<CefCommandLine> line) override {
    if (!process.empty()) return;
    SYSTEM_INFO system{};
    GetNativeSystemInfo(&system);
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    line->AppendSwitch("site-per-process");
    if (GlobalMemoryStatusEx(&memory)) {
      const auto budget = bb_renderer_budget(system.dwNumberOfProcessors, memory.ullTotalPhys >> 20);
      if (!blood_last_trap_code() && budget >= 4)
        line->AppendSwitchWithValue("renderer-process-limit", std::to_string(budget));
    }
    auto passed = CefCommandLine::CreateCommandLine();
    passed->InitFromString(GetCommandLineW());
    // The singleton forwards this sanitized command line to the first window.
    // Keep external switches disabled and preserve only validated URL arguments.
    CefCommandLine::ArgumentList args;
    passed->GetArguments(args);
    for (const auto& arg : args)
      if (WebUrl(arg.ToWString())) line->AppendArgument(arg);
    if (!passed->HasSwitch("blood-profile")) return;
    if (passed->GetSwitchValue("disable-features") == "CalculateNativeWinOcclusion")
      line->AppendSwitchWithValue("disable-features", "CalculateNativeWinOcclusion");
    for (auto arg : {"disable-background-networking", "disable-sync", "disable-component-update",
                     "disable-default-apps"})
      if (passed->HasSwitch(arg)) line->AppendSwitch(arg);
    if (passed->GetSwitchValue("host-resolver-rules") == "MAP * ~NOTFOUND, EXCLUDE 127.0.0.*")
      line->AppendSwitchWithValue("host-resolver-rules", passed->GetSwitchValue("host-resolver-rules"));
  }
  CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override { return this; }
  bool OnAlreadyRunningAppRelaunch(CefRefPtr<CefCommandLine> line, const CefString&) override {
    if (!owner) return true;
    CefCommandLine::ArgumentList args;
    line->GetArguments(args);
    std::vector<Text> urls;
    for (const auto& arg : args) {
      if (WebUrl(arg.ToWString()) && urls.size() < kMaxTabs) urls.push_back(arg.ToWString());
    }
    owner->Relaunch(urls);
    return true;
  }

 private:
  IMPLEMENT_REFCOUNTING(App);
};

// Chromium reads the profile language during initialization. A second launch
// must not create a database or run migrations while forwarding its URLs.
const char* WebLanguages(const std::filesystem::path& profile) {
  auto file = (profile / L"browser.sqlite3").u8string();
  sqlite3* db = nullptr;
  int language = 0;
  if (sqlite3_open_v2(reinterpret_cast<const char*>(file.c_str()), &db, SQLITE_OPEN_READONLY, nullptr) ==
      SQLITE_OK) {
    sqlite3_stmt* query = nullptr;
    constexpr auto sql = "SELECT value FROM settings WHERE key='language' AND value IN ('1','2')";
    if (sqlite3_prepare_v2(db, sql, -1, &query, nullptr) == SQLITE_OK && sqlite3_step(query) == SQLITE_ROW)
      language = sqlite3_column_int(query, 0);
    sqlite3_finalize(query);
  }
  if (db) sqlite3_close_v2(db);
  if (language == 1) return "id-ID,id,en-US,en";
  if (language == 2) return "en-GB,en";
  return "en-US,en";
}

int Run(HINSTANCE instance, void* sandbox, Launch options) {
  options.profile = LocalProfile(options.profile);
  if (options.profile.empty()) return 2;
  std::error_code ec;
  std::filesystem::create_directories(options.profile, ec);
  if (ec) return 3;
  CefSettings settings;
  settings.no_sandbox = false;
  settings.command_line_args_disabled = true;
  settings.log_severity = LOGSEVERITY_ERROR;
  CefString(&settings.locale) = "en-US";
  CefString(&settings.accept_language_list) = WebLanguages(options.profile);
  CefString(&settings.root_cache_path) = options.profile.wstring();
  CefString(&settings.cache_path) = (options.profile / L"Web").wstring();
  CefString(&settings.log_file) = (options.profile / L"engine.log").wstring();
  settings.persist_session_cookies = false;
  settings.background_color = CefColorSetARGB(255, 24, 24, 28);
  CefRefPtr<App> app = new App();
  if (!CefInitialize(CefMainArgs(instance), settings, app, sandbox)) return CefGetExitCode();
  int code = 0;
  {
    Browser browser;
    app->owner = &browser;
    code = browser.Start(instance, options);
    if (code == 0) CefRunMessageLoop();
    app->owner = nullptr;
  }
  CefShutdown();
  return code;
}
}  // namespace
}  // namespace blood

// CEF's prebuilt bootstrap owns the executable and supplies the sandbox to
// both the browser and its child processes. Never fall back to unsandboxed.
extern "C" __declspec(dllexport) int RunWinMain(HINSTANCE instance, LPWSTR, int, void* sandbox,
                                                cef_version_info_t* version) {
  if (!sandbox || !version || version->size < CEF_VERSION_INFO_SIZE_WITH_SANDBOX_HASH ||
      strcmp(version->sandbox_compat_hash, CEF_SANDBOX_COMPAT_HASH) != 0)
    return 1;
  const int child = CefExecuteProcess(CefMainArgs(instance), nullptr, sandbox);
  if (child >= 0) return child;
  return blood::Run(instance, sandbox, blood::Options());
}
