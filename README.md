# Blood Browser

A Windows desktop browser for working with many tabs. Its [Blood](https://github.com/anomalyco/blood) core decides which tabs to load, how to rank local results and when a background page can sleep. A native Windows interface hosts [Chromium Embedded Framework](https://github.com/chromiumembedded/cef) for web content.

**Experimental Windows x64 build, version 0.1.0.** This project has no automatic security updates or code signing. Use a separate profile for evaluation. Avoid sensitive accounts, private records and financial transactions.

![Blood Browser with vertical tabs, web search and six shortcuts](docs/images/new-tab.png)

[Light appearance](docs/images/light.png) · [Performance results](docs/performance.md) · [Benchmark instructions](benchmarks/README.md) · [Design decisions](docs/adr/0001-windows-engine.md) · [Glossary](GLOSSARY.md)

## What to expect

When you reopen a session, Blood loads the selected page first. Other pages wait for you to switch to them. Press Ctrl+E to find a tab across workspaces or Ctrl+K to search tabs, history, bookmarks and commands.

In three Windows trials with 20 saved tabs on 20 simulated local sites, Blood's median time to the first visible page was **492 ms**. Chrome took 532 ms and Edge took 515 ms. Before switching, Blood had loaded one page, Chrome 18 and Edge 13. On the first pass, the median switch took 61 ms in Blood, 15 ms in Chrome and 18 ms in Edge.

Once all 20 pages had loaded in a fresh profile, Blood used **290 MiB** of private RAM on one site and **417 MiB** across 20 sites. Only the one-site result was lower than both other browsers. With **100 pages** from one site loaded, Blood used 954 MiB, Chrome 1,585 MiB and Edge 1,544 MiB. Chrome and Edge both scored higher on Speedometer 3.1. See the [full measurements and limits](docs/performance.md) for the workloads, sample ranges and Speedometer scores.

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

| Action | Shortcut |
| --- | --- |
| Search or open an address | Ctrl+L or Alt+D |
| Create, close or reopen a tab | Ctrl+T, Ctrl+W, Ctrl+Shift+T |
| Cycle in this workspace | Ctrl+Tab or Ctrl+Shift+Tab |
| Select a tab by position or select the last tab | Ctrl+1 through Ctrl+8, Ctrl+9 |
| Search all open tabs | Ctrl+E or Ctrl+Shift+A |
| Find a command, tab, bookmark or history entry | Ctrl+K |
| Split the current workspace into two panes | Ctrl+\ |
| Toggle the tab layout | Ctrl+Shift+B |
| Bookmark the page or open bookmarks | Ctrl+D, Ctrl+B |
| Open history, downloads or settings | Ctrl+H, Ctrl+J, Ctrl+, |
| Go back or forward | Alt+Left, Alt+Right |
| Reload or bypass cache | Ctrl+R, Ctrl+Shift+R |
| Find on page, next or previous | Ctrl+F, F3, Shift+F3 |
| Mute the current tab or print | Ctrl+M, Ctrl+P |
| Zoom in, out or reset | Ctrl++, Ctrl+-, Ctrl+0 |
| Enter or leave full screen | F11 |

- Use the workspace menu to switch between Personal, Focus and Research or move the current tab. They share a browser profile. In horizontal mode the drop icon opens the menu.
- Right-click a tab to pin, duplicate, mute, close, copy its address or display it beside the current page. Middle-click closes a tab. Right-click a new-tab shortcut to replace it with a recent bookmark.
- In **Performance**, inspect which tabs are awake, sleeping or waiting to load. **Settings** offers a balanced five-minute delay, a one-minute delay, or no automatic sleep. The balanced policy also shortens the delay when memory pressure is high.
- DuckDuckGo is the default search provider. Switch to Google or Bing in **Settings**. Prefix a query with `?` to force a search. Use `!p` for PubMed, `!s` for Google Scholar, `!w` for Wikipedia, `!d` for DuckDuckGo, `!g` for Google and `!b` for Bing. Enter a publication identifier such as `PMID:1234567` or `doi:10.1000/182` for direct navigation.
- Select the icon beside the address to check the current origin and connection. The shield enables an optional filter for a short list of third-party trackers. The filter starts off to preserve site compatibility. Search providers receive submitted queries. Local tab search does not need a network service.

## Data and limitations

A restored workspace initially fetches only the selected document. Explicitly opened URLs load in batches. The browser may prepare one empty renderer while deferred tabs remain. [Session recovery](docs/adr/0002-session-lifecycle.md) restores up to 500 tabs, titles, URLs, workspaces, selection and pins. It cannot restore page memory, scroll position, form fields or an entire navigation stack. Recent changes can fall within the 250 ms save window.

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

Tests cover Blood logic, native DLL calls, SQLite persistence, real navigation, page visibility, media-aware sleep, link handling, download bytes, session recovery and Windows resources. They use isolated profiles and local fixtures. The portable ZIP and a SHA-256 sidecar appear in `dist`.

The [tab comparison](benchmarks/README.md) and [Speedometer 3.1 harness](benchmarks/SPEEDOMETER.md) run separately. Use measurements from the same hardware and viewport to compare workloads. These tests cannot establish that one browser is faster on every website or operating system.

## Source and third-party components

The source repository excludes executables, downloaded SDKs, profiles and caches. The generated application folder includes the CEF license, Chromium credits and Blood notices. The engine uses the official sandbox bootstrap with local icon and version resources. This is an independent project and is not affiliated with Anomaly, Chromium or the browser vendors.
