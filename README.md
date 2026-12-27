# Blood Browser

Blood is a Windows browser with vertical tabs, named workspaces and a native interface. Reopen a long reading list, search across workspaces and put two documents side by side. [Blood](https://github.com/anomalyco/blood) code decides which tabs to load, how to rank local results and when a background page can sleep. The Win32 and Direct2D shell hosts [Chromium Embedded Framework](https://github.com/chromiumembedded/cef) for web content.

**Experimental Windows x64 build, version 0.3.0.** This project has no automatic security updates or code signing. Use a separate profile for evaluation. Avoid sensitive accounts, private records and financial transactions.

![Blood with a vertical reading list, a pinned tray and a new tab in the Ocean theme](docs/images/new-tab.png)

[Light appearance](docs/images/light.png) · [Compact rail](docs/images/compact.png) · [Settings guide](docs/settings.md) · [Measurements](docs/performance.md) · [Build design](docs/adr/0001-windows-engine.md) · [Glossary](GLOSSARY.md)

## What to expect

- Drag the sidebar to resize it. Shrink the window and the tabs stay on the left as icons. Pin frequent destinations above your workspace or group the rest into a reading list.
- Press **Ctrl+Shift+A** to search all tabs or **Ctrl+Shift+P** to find an action, tab, bookmark or history entry. Type a workspace name to switch to it or move the current tab there.
- Open **Settings** with **Ctrl+,**. Search for a setting, choose its value and press **Esc** to return to the current page. Ten categories cover 62 preferences and seven actions. [Browse the settings](docs/settings.md).
- After a restart, Blood loads only the selected page. Other saved pages wait for you to visit them. To start them together, press **Ctrl+Shift+P** and choose **Load waiting tabs**. Only the current workspace will make those requests. See [measurements and limitations](docs/performance.md) for the tested versions and workloads.

![Settings with theme previews, six accents, vertical tab position and toolbar options](docs/images/settings.png)

## Performance on Windows

In six trials with 100 local pages from one site, Blood showed the first page in a median of 572 ms, Chrome in 2,005 ms and Edge in 2,259 ms. Once all pages had loaded, Blood used about half the private RAM of either browser. Chrome initialized the full set 55 ms sooner than Blood. Both peers scored higher on Speedometer 3.1.

The [full Windows results](docs/performance.md) cover fresh launches, session recovery, tab changes, article navigation and the tradeoff between loading a workspace on demand and [loading it all at once](docs/performance.md#should-i-load-waiting-tabs). These results describe one computer and synthetic workloads.

## Build and run

The repository contains source and build scripts. If you already have a locally built portable ZIP, extract the whole folder and run `Blood\Blood.exe`. Keep the DLLs, resources and `locales` folder together.

To build from source, use Windows 11 x64, a 64-bit Python 3.13 installation, Visual Studio C++ Build Tools with x64 compilers, a recent Windows SDK and 7-Zip. The development machine used MSVC 14.29 and Windows SDK 10.0.26100.0. The scripts use `curl.exe` and `tar.exe` supplied with Windows. Reserve about 5 GB for downloads, toolchains, objects and the application.

From the repository root in PowerShell, run the following commands.

```powershell
python -B scripts/toolchain.py
python -B scripts/build.py
$testProfile = Join-Path $PWD '.scratch\my-profile'
& .\dist\Blood\Blood.exe "--blood-profile=$testProfile"
```

The first command verifies and extracts [Blood 0.0.24](https://github.com/anomalyco/blood/releases/tag/v0.0.24), LLVM 21.1.8 and CEF 156.0.35 (Chromium 156.0.8078.149) under `.scratch`. It does not run a system-wide installer. The [download list](scripts/toolchain.py) pins the archives by SHA-256.

Run `dist\Blood\Blood.exe` directly to use the normal profile under `%LOCALAPPDATA%\BloodBrowser\Default`. An explicit profile must be an absolute local path. Do not point it at a Chrome, Edge or another application's profile. A command-line HTTP or HTTPS URL opens as an additional tab. Blood does not change the default browser.

## Daily use

New profiles use the Edge shortcut preset. Choose **Settings → Shortcuts → Keyboard preset** for the original Blood shortcuts. The in-app shortcut guide reflects the selected preset.

| Action | Shortcut |
| --- | --- |
| Search or open an address | Ctrl+L or Alt+D |
| Create, close or reopen a tab | Ctrl+T, Ctrl+W, Ctrl+Shift+T |
| Cycle in this workspace | Ctrl+Tab or Ctrl+Shift+Tab |
| Select a tab by position or select the last tab | Ctrl+1 through Ctrl+8, Ctrl+9 |
| Search all open tabs | Ctrl+Shift+A |
| Find a command, tab, bookmark or history entry | Ctrl+Shift+P |
| Split the current workspace into two panes | Ctrl+\ |
| Expand or collapse the vertical sidebar | Ctrl+Alt+B |
| Switch between vertical and horizontal tabs | Ctrl+Shift+, |
| Show or hide the favorites bar | Ctrl+Shift+B |
| Bookmark the page or open bookmarks | Ctrl+D, Ctrl+Shift+O |
| Open history, downloads or settings | Ctrl+H, Ctrl+J, Ctrl+, |
| Back, forward or home | Alt+Left, Alt+Right, Alt+Home |
| Reload or bypass cache | Ctrl+R, Ctrl+Shift+R |
| Find on page, next or previous | Ctrl+F, F3, Shift+F3 |
| Mute the current tab or print | Ctrl+M, Ctrl+P |
| Zoom in, out or reset | Ctrl++, Ctrl+-, Ctrl+0 |
| Enter or leave full screen | F11 |

- Use the workspace menu to switch between Personal, Focus and Research or move the current tab. You can rename each workspace. They share a browser profile. In horizontal mode the drop icon opens the menu.
- Right-click a tab to pin, group, duplicate, mute, close, copy its address or display it beside the current page. Drag a tab onto a group heading to join it. Middle-click closes a tab. Right-click a site shortcut to change its web address.
- In **Performance**, inspect which tabs are awake, sleeping or waiting to load. Choose a delay from one minute to one hour, keep specific sites awake or turn off automatic sleep. Balanced starts at five minutes and shortens the delay under high memory pressure.
- DuckDuckGo is the default search provider. Switch to Google, Bing, PubMed, Google Scholar or Wikipedia in **Settings → Search**. Prefix a query with `?` to force a search. Use `!p` for PubMed, `!s` for Google Scholar, `!w` for Wikipedia, `!d` for DuckDuckGo, `!g` for Google and `!b` for Bing. Enter a publication identifier such as `PMID:1234567` or `doi:10.1000/182` for direct navigation.
- Select the icon beside the address to check the current origin and connection. The shield enables an optional filter for a short list of third-party trackers. The filter starts off to preserve site compatibility. Search providers receive submitted queries. Local tab search does not need a network service.

## Data and limitations

A restored workspace initially fetches only the selected document. Explicitly opened URLs load in batches. The browser may prepare one empty renderer while deferred tabs remain. [Session recovery](docs/adr/0002-session-lifecycle.md) restores up to 500 tabs, titles, URLs, workspaces, groups, selection and pins. It cannot restore page memory, scroll position, form fields or an entire navigation stack. Session changes and completed background visits are [saved in batches](docs/adr/0004-shared-views.md) with a target delay of 250 ms. A crash before a save can lose recent changes.

The profile contains a local SQLite database, a Chromium data directory and an engine log. The database includes plain-text URLs, bookmarks, settings and up to 5,000 distinct history entries. Clearing history retains open tabs and bookmarks. Clearing cookies and HTTP cache leaves other site storage in place. Downloaded files stay wherever the user saved them. The downloads panel shows the current session.

The application uses a single window per profile. Top-level browsing supports HTTP and HTTPS. User-initiated popups open as tabs when a normal web URL is available. Workflows that require a scripted popup relationship can fail. Browser extensions, account sync, a password manager, private windows, DRM playback and a full phishing or malware reputation service are outside this build. Media checks are conservative but cannot recognize every form of audio or background activity. Explicit camera or microphone requests require a foreground, top-level page on verified HTTPS and a user decision. Screen capture is denied.

## Verify and package

Set up the test dependency inside the checkout and run the complete local checks.

```powershell
python -m venv .scratch\test-env
& .\.scratch\test-env\Scripts\python.exe -m pip install -r tests\requirements.txt
& .\.scratch\test-env\Scripts\python.exe -B scripts\build.py --test
& .\.scratch\test-env\Scripts\python.exe -B scripts\package.py
```

Tests cover Blood logic, native DLL calls, SQLite persistence, real navigation, page visibility, media-aware sleep, link handling, download bytes, session recovery and Windows resources, both tab layouts, preference upgrades and resets. They use isolated profiles and local fixtures. The portable ZIP and a SHA-256 sidecar appear in `dist`.

The [session and article tests](benchmarks/README.md) and [Speedometer 3.1 harness](benchmarks/SPEEDOMETER.md) run separately. Use measurements from the same hardware and viewport to compare workloads. These tests cannot establish that one browser is faster on every website or operating system.

## Source and third-party components

The source repository excludes executables, downloaded SDKs, profiles and caches. The generated application folder includes the CEF license, Chromium credits and Blood notices. The engine uses the official sandbox bootstrap with local icon and version resources. This is an independent project and is not affiliated with Anomaly, Chromium or the browser vendors.
