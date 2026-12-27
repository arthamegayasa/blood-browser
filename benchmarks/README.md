# Windows browser comparison

Use 64-bit Python 3.13 with `pywin32`, a current Windows 11 desktop, a release build of Blood under `dist/Blood/`, and locally installed Chrome and Edge. Start from the repository root. Use the same power plan and display configuration for all runs. Close heavy workloads and let the machine settle first.

```powershell
python -B -m unittest discover -s benchmarks
python -B benchmarks/compare.py
python -B benchmarks/compare.py --skip-single --sites 20
python -B benchmarks/compare.py --tabs 100 --skip-single
python -B benchmarks/compare.py --tabs 100 --launch-switch
python -B benchmarks/reading.py
python -B benchmarks/native_controls.py
python -B benchmarks/waiting_tabs.py
python -B benchmarks/history_search.py
python -B benchmarks/session_writes.py
```

The default run rotates Blood, Chrome and Edge through first position across three trials. It takes several minutes. For a quick integration check, use the command below. For a longer comparison, add `--trials 6` to each session command. Keep the standard settling time and CPU interval when reporting results.

```powershell
python -B benchmarks/compare.py --browsers Blood --trials 1 --skip-single --settle 0.5 --seconds 0.5
```

Each invocation writes JSON in `.scratch/bench-work/` with version information, raw timings and per-scenario medians. A report is valid only when `complete` is true. Check `loaded_range` and the raw samples for spread before interpreting differences. The Blood executable carries the project version. The separate CEF version and DLL fingerprints distinguish the engine and local builds.

## Protocol

Before each timed browser launch in the session comparison, each reading pass and each Speedometer trial, sample overall machine CPU use for one second. Start when the sample is at most 25%, or after 30 samples regardless of load. This wait is outside the timed interval. Apply the same check before each Blood-only controls, history and storage trial. Keep every timed run. Report the preflight load and spread if the machine is busy.

1. Before measurement, calibrate each browser's outer window to the same 1040 × 612 CSS pixel viewport. Require a maximum deviation of two pixels and identical device pixel ratios. For a smaller display, pass `--viewport WIDTH HEIGHT` to all comparisons. Disable Chromium's native window occlusion detection in every test browser so an inactive desktop can still render the selected page.
2. Create a fresh profile and a separate Windows desktop for each launch. Only a clean restart reuses that profile. Start the test process suspended, attach a private Windows job object, then resume. The job scopes process counters and cleanup to the test. No global keyboard events, browser debugging ports or personal profiles are used.
3. Open one synthetic document, then close normally with `WM_CLOSE`. Relaunch with saved tabs using Blood's normal session restoration or `--restore-last-session` in Chrome and Edge. Repeat with a new profile and 20 distinct URLs. The fixture is an uncached local HTML document with 160 sections, progress controls and a filter. The default shares a single loopback IP. The second command uses 20 distinct loopback IPs with identical content. Each listener binds its assigned loopback address on a random port in 49152–65535. Some systems allocate [ports blocked by browsers](https://fetch.spec.whatwg.org/#port-blocking) when asked for an arbitrary port. Retry collisions before launching. This separates repeated visits to a single site from the cost of many different sites. The third tab comparison scales the one-site workload to 100 distinct URLs.
4. For the fresh URL launch, wait for every page to initialize. For the restart, wait for the first visible page and let each browser choose its own background loading policy. Allow four seconds to settle, then sample process CPU over five seconds and measure memory immediately afterward.
5. On multi-tab runs, send the [native Next Tab command](https://github.com/chromium/chromium/blob/main/chrome/app/chrome_command_ids.h) to the identified trial window. After each newly visible page signals readiness, wait 120 ms before switching again. Require a full cycle through every distinct page and a return to the starting tab. Confirm that every document has initialized, then repeat the full cycle. Keep first visits and revisits separate. Require a clean browser exit. An error aborts the run.
6. Run `--launch-switch` separately. On a fresh multi-tab launch, target Next Tab 120 ms after the first matching two-frame signal, even if background work is still running. Record the actual delay and count the documents initialized at that instant. Windows scheduling can delay the harness under load. Report both the observed delay before sending and the latency after sending. Verify the second visible tab and wait for all requested pages. This mode skips the settled cycles, memory sampling and restart.

## Reading the results

| JSON field | Interpretation |
|---|---|
| `first_visible_ms` | From just before process creation to the first matching local signal after the visible document loads and runs two animation frame callbacks. Includes job assignment and browser initialization. |
| `rejected_frames` | Count of frame signals outside the calibrated viewport or scale. A resize schedules two new frame callbacks. Only a matching signal can stop the clock, including on tab switches. A persistent mismatch fails the run. |
| `all_initialized_ms` | Time to the last page's load signal, including hidden pages. Omitted when some tabs are still deferred at sampling time. |
| `loaded_at_sample` | Distinct pages initialized at memory sampling, or immediately before the early switch in `--launch-switch`. The summary includes the median and range. |
| `machine_cpu_before_pct`, `preflight_samples` | Last one-second system CPU sample and number of samples before the timed operation. |
| `private_ws_mib` | Sum of resident private memory across the browser job, the primary RAM metric. Shared pages are excluded. |
| `private_mib` | Private committed memory, including memory that may be paged out. |
| `working_set_mib` | Sum of all working sets. Shared pages may be counted many times. |
| `idle_cpu_machine_pct` | Job user plus kernel CPU seconds divided by elapsed seconds and the logical CPU count, expressed as a percentage of the machine. Deferred work may continue during this interval. |
| `switch_ms` | From sending Next Tab to receiving the visible page's two-frame signal, including any deferred load. Each trial records a median and nearest-rank p95. The summary takes the median of those trial statistics. |
| `repeat_switch_ms` | A second cycle through the same documents after all have initialized, with separate median and p95. |
| `launch_switch_ms`, `input_after_first_ms` | Time from the early command to the next visible frame and the actual interval from the first visible frame to the command. |
| `second_visible_ms` | Time from process creation to the second visible document in the early switch test. |
| `window_px` | Outer dimensions reported by Windows after calibration. Browser controls take different amounts of space. |
| `viewport_css` | Width and height reported by the first visible document. |
| `device_pixel_ratio` | CSS pixel scale reported by the same document. |

Memory counters use [PROCESS_MEMORY_COUNTERS_EX2](https://learn.microsoft.com/en-us/windows/win32/api/psapi/ns-psapi-process_memory_counters_ex2). Windows job counters include child processes started inside the job. They exclude independent services and resources outside those processes, including some graphics memory.

## Reading articles in one tab

Run `python -B benchmarks/reading.py --trials 6` for a separate navigation test. The browser starts on a local list with a fresh profile. It visits 12 distinct local documents in order, alternating between another loopback IP and the original IP, and uses `history.back()` after each visit. The documents permit private caching for five minutes. The script records the `pageshow` event's `persisted` flag on each return. A return with a cached page can be much faster than a reload.

Wait 160 ms between actions. The local server starts timing on the departure signal just before it authorizes the next action. It stops on the destination signal after `pageshow` and two animation frame callbacks. This includes local HTTP signaling. Browser startup and reading delays are outside this interval. The test rejects hidden pages, incorrect dimensions, missing requests, skipped articles and incomplete return trips. The script drives navigation inside the document, so physical clicks, address-bar entry and the public internet are outside its scope.

Keep all 24 timings per trial. Summarize each of the four directions with a median of the six visits, then take the median of the trial medians. Use the raw arrays to check the spread. The same preflight CPU sampling, viewport, private desktops and browser order rotation apply as in the session runs.

## Native controls

`native_controls.py` creates 100 real tabs on a single loopback origin, closes the application normally, and launches it again. It records the first response to a Windows message from the visible main window and the first document's two-frame signal on both launches. The fields with the `fresh_` prefix describe the initial launch. The rest describe the restart. Then it opens tab search, filters to the last tab, confirms that selecting it loads the right page, and opens a new tab.

The control durations include synchronous Win32 messages and a paint request. They exclude physical input, keyboard latency and the time for a monitor to display the result. These controls belong to Blood. The test does not infer comparable numbers for other interfaces. Use `--tabs 20 --trials 1` for a quick check.

### Loading waiting tabs

`waiting_tabs.py` compares two ways to use the same 20- or 100-tab Blood session. Each pair starts with a new test profile and one site. It opens all pages, closes the browser, then restarts twice. The order alternates across trials. One restart leaves the saved pages waiting. The other invokes **Load waiting tabs** from the command palette. The test sends input only to the private desktop and checks for unexpected document requests before the command.

In both cases the first tab is visible for at least 750 ms before the test checks the initial state. The preparation timer includes opening the palette, submitting the command and waiting for all page initialization signals. Four seconds after preparation or the initial check, the test samples private RAM and cycles through each tab once. The preparation time and memory cost matter when comparing switch latency. This is a separate Blood-only test.

### History search

`history_search.py` seeds 5,000 synthetic history entries on a new local profile. It opens History and sends `research` one character at a time, including a synchronous paint after each character. The prefix initially matches every entry. Enter must select the oldest and only full match. The test rejects any early navigation.

### Session writes

`session_writes.py` compiles a small native driver using the same SQLite storage code as the browser. It measures 65 checkpoints each for unchanged state, a changed selection, and a full set of changed titles. Each profile has 20, 100 or 500 tabs. It reads the result back and verifies all tab fields. The Windows process write counter includes all process I/O during the sample. It does not measure physical device writes or SSD wear.

Use a trusted copy of the earlier storage sources to alternate the order of the two builds. For the 0.2.0 comparison, use the commands below with the pinned project toolchain installed.

```powershell
New-Item -ItemType Directory -Force .scratch/measure-02
git archive --format=tar --output=.scratch/measure-02/storage.tar a2327ac360f5030a411246bfaa5d36bab0759cdb native/storage.cpp native/storage.h
tar.exe -xf .scratch/measure-02/storage.tar -C .scratch/measure-02
python -B benchmarks/session_writes.py --baseline .scratch/measure-02/native --trials 4
```

### Comparing two Blood builds

Use the **same benchmark sources** with both executables. For the 0.3 report, keep the new checkout intact and create a separate directory under its `.scratch` folder for 0.2. Extract the complete older portable package into that directory's `dist` folder, or build commit `a2327ac360f5030a411246bfaa5d36bab0759cdb` there. Copy the new `benchmarks` directory alongside that `dist` folder under the name `current-benchmarks`. The harness resolves its Blood executable relative to its parent directory. Run the same commands from the older directory, using `current-benchmarks` in the path.

```powershell
python -B current-benchmarks/compare.py --tabs 100 --skip-single --browsers Blood --trials 6
python -B current-benchmarks/compare.py --tabs 100 --launch-switch --browsers Blood --trials 6
python -B current-benchmarks/native_controls.py --tabs 100 --trials 5
python -B current-benchmarks/history_search.py --trials 5
```

Verify the reported version and DLL hashes against the [0.2 records](../docs/performance-0.2.md). Only the session-write test compiles both implementations in one invocation.

For an application-level benchmark, run the separate [Speedometer 3.1 comparison](SPEEDOMETER.md).

## Limits

Compare the fresh 20-page samples for memory after equivalent page initialization. A restart with fewer loaded pages measures deferral as well as overhead. Use its first-pass switch latency to see the cost of loading the remaining pages.

The fixture cannot establish general web speed, battery life, network performance, compatibility or results on Safari. Animation callbacks and local HTTP signals approximate page readiness. They do not measure physical display latency or time until native browser controls are interactive. The disk cache is not flushed between trials. A fresh profile includes first-use costs.

The fixture requests no external resources. The harness restricts host resolution to loopback and uses `--test-type=browser` for Chrome and Edge. In the tested Chrome version, the resolver flag otherwise displays a warning only in the first tab, reducing its height by 56 CSS pixels. Command-line flags also limit first-run prompts, sync, updates and background services. Browser builds, launch settings and other system activity can affect the results.
