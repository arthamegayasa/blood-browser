# Windows performance measurements

**Blood Browser 0.3.0 · 27–28 December 2026**

On this Windows PC Blood had the lowest median time to the first visible page in all eight session tests. With 100 pages from one site it showed the first page in 572 ms and used about half the private RAM of Chrome or Edge after all pages had loaded. Chrome finished the full set sooner and led on repeat tab switches. Blood took longer to open waiting tabs in 20-tab restarts and trailed both browsers on Speedometer 3.1.

Each of the three browsers ran each comparison six times on one Windows computer. The tab tests include 144 launches and 10,080 tab changes. The early switch, article navigation and Speedometer tests ran separately. Unless noted, numbers are medians with the minimum and maximum trial values in parentheses. Ranges describe these runs only. A small difference within overlapping ranges may be noise.

## Opening a session

Time in milliseconds from process launch to the first visible document. The page signals after loading and two animation frame callbacks at the calibrated size. This includes local signaling and scheduling. It does not measure the physical display. A fresh launch takes explicit URLs in a new profile. A restart reopens the saved session after a normal exit.

| First visible document, ms | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| 1 tab · fresh | 479 (472–558) | 536 (513–711) | 635 (550–793) |
| 1 tab · restart | 475 (471–534) | 495 (487–638) | 489 (471–552) |
| 20 tabs, 1 site · fresh | 579 (535–713) | 1014 (679–1074) | 1065 (1041–1091) |
| 20 tabs, 1 site · restart | 479 (470–493) | 514 (509–588) | 532 (506–599) |
| 20 tabs, 20 sites · fresh | 698 (634–735) | 1068 (701–1221) | 1062 (1031–1134) |
| 20 tabs, 20 sites · restart | 486 (469–521) | 533 (501–563) | 523 (498–639) |
| 100 tabs, 1 site · fresh | 572 (549–1294) | 2005 (1579–2227) | 2259 (1919–2292) |
| 100 tabs, 1 site · restart | 474 (468–553) | 564 (542–672) | 729 (712–837) |

### When all requested pages are ready

A fresh launch must initialize every requested page, including background documents. The last page can initialize before the first page has completed two animation callbacks. A restart can defer pages, so it has a separate loaded count below.

| All initialized, ms | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| 1 tab | 415 (393–457) | 460 (433–593) | 582 (541–657) |
| 20 tabs, 1 site | 740 (731–789) | 725 (710–741) | 884 (866–903) |
| 20 tabs, 20 sites | 896 (851–1018) | 729 (694–812) | 896 (888–983) |
| 100 tabs, 1 site | 2032 (2007–2605) | 1977 (1879–2208) | 2344 (2288–2373) |

Blood finished the single-page launch first by median. Chrome had the lowest median time to initialize the complete set in all three multi-tab tests. For 100 pages on one site, Blood took 55 ms longer than Chrome and 312 ms less than Edge. For 20 separate sites, the medians for Blood and Edge were less than 1 ms apart.

## Switching during a 100-tab launch

A separate run asks for the next tab at least 120 ms after the first visible frame. Under load, the harness may resume later. The actual delay includes window identification and scheduling. The command-to-frame row starts when sending the command. Launch-to-second includes the delay and the different amounts of background work completed before input. Individual medians need not add up.

| Early switch, 1 site | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| Launch to first tab, ms | 591 (541–636) | 2023 (1941–2160) | 2260 (1981–2484) |
| Actual delay before command, ms | 120.2 (120.1–120.5) | 120.2 (120.1–120.5) | 120.5 (120.4–287.4) |
| Pages ready at input | 14.5 (13.0–16.0) | 100.0 (100.0–100.0) | 100.0 (90.0–100.0) |
| Command to next tab, ms | 93.5 (79.5–136.2) | 209.2 (180.8–228.2) | 831.6 (759.3–1032.8) |
| Launch to second tab, ms | 802 (787–855) | 2368 (2255–2497) | 3232 (3127–3637) |
| All initialized, ms | 2082 (2047–2125) | 1961 (1890–2113) | 2370 (2303–2614) |

Blood displayed the second tab sooner than both competitors in each of six rounds. Its median command-to-frame time was 94 ms, down from 128 ms in 0.2. The browsers were at different stages when the command arrived. Blood had initialized 13–16 pages, Chrome 100 and Edge 90–100. Blood finished all 100 in 2.08 seconds, down from 3.99 seconds in 0.2. Chrome reached that point 121 ms sooner than Blood.

## Switching through a settled session

Each cell shows **median / 95th percentile** in milliseconds. Both numbers are medians of six trial statistics. A cycle visits every tab once and returns to the starting tab. The first pass after restart includes any deferred page loads. The repeat pass starts only after every page is ready. All samples include the two-frame signal. The 120 ms pause between actions is outside each timing.

| Fresh launch, ms | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| 20 tabs, 1 site · first | 11.4 / 17.0 | 14.4 / 17.0 | 18.3 / 20.2 |
| 20 tabs, 1 site · repeat | 9.9 / 10.6 | 9.1 / 9.7 | 9.2 / 10.0 |
| 20 tabs, 20 sites · first | 13.7 / 17.5 | 14.9 / 17.3 | 18.2 / 20.2 |
| 20 tabs, 20 sites · repeat | 10.0 / 11.0 | 9.3 / 9.8 | 9.3 / 10.0 |
| 100 tabs, 1 site · first | 11.2 / 14.3 | 17.1 / 17.9 | 24.2 / 28.2 |
| 100 tabs, 1 site · repeat | 10.1 / 11.2 | 9.3 / 10.2 | 16.9 / 17.8 |

| Restart, ms | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| 20 tabs, 1 site · first | 52.5 / 57.7 | 15.8 / 83.4 | 18.2 / 95.4 |
| 20 tabs, 1 site · repeat | 9.8 / 10.6 | 9.2 / 9.7 | 9.5 / 10.2 |
| 20 tabs, 20 sites · first | 56.7 / 99.5 | 14.8 / 17.7 | 18.8 / 93.8 |
| 20 tabs, 20 sites · repeat | 10.1 / 10.8 | 9.4 / 9.9 | 9.5 / 10.1 |
| 100 tabs, 1 site · first | 52.7 / 63.5 | 81.1 / 94.9 | 94.5 / 110.0 |
| 100 tabs, 1 site · repeat | 10.1 / 11.5 | 9.3 / 10.4 | 16.9 / 17.7 |

Blood had the lowest first-pass medians in all three fresh multi-tab tests. After a restart, visiting the 20 tabs for the first time took longer in Blood because more pages still had to load. With 100 restored tabs the first-pass median and 95th percentile were lower in Blood than in both peers in all six rounds. Chrome led Blood by less than 1 ms per switch on every repeat pass by median.

## Memory and idle CPU

Private RAM is the sum of resident private working sets in the browser's Windows job. CPU is the job's share of the machine over five seconds after a four-second settling delay. Fresh runs wait for all documents before settling. Restarts wait for the first visible document. The number loaded at the end of sampling is part of the comparison.

| Private RAM, MiB | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| 1 tab · fresh | 99 (97–106) | 113 (112–116) | 105 (103–106) |
| 1 tab · restart | 99 (96–105) | 112 (107–113) | 98 (98–101) |
| 20 tabs, 1 site · fresh | 262 (256–277) | 398 (388–403) | 385 (379–390) |
| 20 tabs, 1 site · restart | 108 (108–112) | 353 (352–361) | 275 (271–319) |
| 20 tabs, 20 sites · fresh | 412 (409–421) | 400 (397–406) | 386 (379–390) |
| 20 tabs, 20 sites · restart | 111 (106–115) | 366 (360–376) | 273 (269–277) |
| 100 tabs, 1 site · fresh | 815 (806–822) | 1579 (1559–1591) | 1533 (1516–1548) |
| 100 tabs, 1 site · restart | 110 (105–112) | 385 (379–391) | 304 (300–339) |

| Pages ready at restart, min–max | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| 20 tabs, 1 site | 1–1 | 18–18 | 13–16 |
| 20 tabs, 20 sites | 1–1 | 18–19 | 13–13 |
| 100 tabs, 1 site | 1–1 | 18–18 | 12–16 |

| CPU, % · fresh / restart | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| 1 tab | 0.185 / 0.166 | 0.118 / 0.127 | 0.088 / 0.108 |
| 20 tabs, 1 site | 0.166 / 0.175 | 0.098 / 2.304 | 0.088 / 1.192 |
| 20 tabs, 20 sites | 0.488 / 0.156 | 0.118 / 2.441 | 0.205 / 1.113 |
| 100 tabs, 1 site | 0.362 / 0.127 | 0.469 / 2.061 | 0.390 / 1.015 |

After loading 100 pages on one site, Blood used 48% less private RAM than Chrome and 47% less than Edge. The idle CPU ranges for that workload overlap. With 20 different sites, Blood used 412 MiB, about 12 MiB more than Chrome and 26 MiB more than Edge. The low restart figures reflect the choice to load only the selected page.

### Should I load waiting tabs?

The [paired Blood test](measurements/0.3/waiting.json) reopens the same saved session twice. One restart uses the default. The other runs **Ctrl+Shift+P → Load waiting tabs**. The order alternates across six trials. All tabs belong to one workspace on one site. The test requires just one document request before input. Preparation includes the automated command and the time for all remaining documents to initialize. After a four-second pause the test samples memory and visits every tab. Switch times exclude preparation.

| Blood 0.3.0 | Preparation, ms | Pages ready | Private RAM, MiB | First cycle, ms per switch |
| --- | ---: | ---: | ---: | ---: |
| 20 tabs · default | — | 1 | 111 (105–113) | 52.5 (48.0–57.4) |
| 20 tabs · Load waiting tabs | 370 (355–383) | 20 | 257 (252–264) | 10.4 (10.2–10.7) |
| 100 tabs · default | — | 1 | 109 (106–112) | 53.7 (51.8–54.8) |
| 100 tabs · Load waiting tabs | 1819 (1749–1898) | 100 | 809 (806–823) | 11.2 (10.9–11.4) |

Use the default when you need only a few pages or want to avoid contacting the other sites. If you plan to read across the entire workspace, the command moves most of that wait up front. In the 100-tab test it reduced the median first switch cycle from 53.7 to 11.2 ms per tab, after 1.82 seconds of preparation. Private RAM rose from 109 to 809 MiB. Remote sites may take longer and transfer more data.

## Opening an article and going back

A script opens 12 cacheable local documents from a list, alternating between a second loopback IP and the list's own IP. Each visit is followed by a return to the list. The server measures from the departure request to a signal after the destination's page-show event and two animation frame callbacks. The figures exclude the 160 ms reading pause. Each trial contributes the median of six visits per direction.

| Same tab, ms | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| Open on same site | 29.4 (28.5–33.6) | 24.7 (23.9–26.8) | 35.4 (33.7–38.7) |
| Return from same site | 12.4 (12.1–12.6) | 10.1 (9.9–10.2) | 17.4 (13.4–17.8) |
| Open on other site | 45.7 (42.3–50.1) | 46.1 (45.5–53.6) | 53.7 (51.6–64.2) |
| Return from other site | 13.0 (12.5–13.3) | 10.0 (9.6–10.1) | 14.4 (10.8–18.0) |

Each browser used the back/forward cache on all 72 returns to the list. The test exercises scripted navigation and history traversal. Public sites, manual clicks and a real network add other costs.

Blood and Chrome were within half a millisecond when opening the other site, with overlapping ranges. Chrome opened a same-site article 4.7 ms sooner by median and returned to the list sooner on both paths. Blood had lower medians than Edge in all four directions.

## Web application performance

| Higher is better | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| Speedometer 3.1 | 16.73 (16.52–17.47) | 21.28 (20.80–22.59) | 21.48 (21.05–22.52) |

Each [Speedometer test](../benchmarks/SPEEDOMETER.md) used ten iterations of all 20 suites and finished 580 steps per trial. All documents were visible at the calibrated size. The results screen reported focus as `false` in all three browsers on the private desktop.

Blood scored about 21% below Chrome and 22% below Edge. The six Blood scores were all below the lowest peer score. Faster session handling did not remove the application performance gap on this CEF build.

## Changes since Blood 0.2

The same harness ran both versions with the same CEF release. These samples were collected in separate runs. Machine load and file caches can vary. The native controls and history tests use five trials. The 100-page tests use six. The separate early-switch test sends one command before waiting for all pages.

| Blood, ms | 0.2.0 | 0.3.0 |
| --- | ---: | ---: |
| Launch to first of 100 | 624 (594–639) | 572 (549–1294) |
| Launch to all 100 ready | 3915 (3756–4313) | 2032 (2007–2605) |
| Restart to first of 100 | 499 (480–539) | 474 (468–553) |
| First pass, all 100 ready | 18.3 (18.0–18.6) | 11.2 (10.9–11.8) |
| Repeat pass, all 100 ready | 12.7 (11.7–17.2) | 10.1 (9.9–10.2) |
| First pass after restart | 57.8 (56.9–59.5) | 52.7 (51.8–53.8) |
| 95th percentile, first pass after restart | 74.1 (65.9–78.7) | 63.5 (56.7–67.9) |
| Repeat pass after restart | 13.9 (11.8–17.3) | 10.1 (9.9–10.1) |
| Early switch, command to next tab | 128.2 (109.2–171.3) | 93.5 (79.5–136.2) |
| Launch to second tab | 873 (844–909) | 802 (787–855) |
| Responsive window, fresh | 237.4 (217.8–295.9) | 243.8 (233.4–248.2) |
| Responsive window, restart | 181.8 (178.6–191.7) | 182.7 (176.3–190.2) |
| Open and filter 100 saved tabs | 21.42 (21.05–25.32) | 10.99 (10.10–12.24) |
| Select last saved tab to visible page | 59.64 (55.13–62.55) | 54.53 (53.46–55.29) |
| Open New tab to visible search box | 19.22 (18.65–23.37) | 14.60 (14.44–15.29) |
| Open 5,000 history entries | 22.38 (21.76–23.17) | 10.64 (9.53–11.07) |
| Filter history, median per character | 12.88 (12.22–13.85) | 4.90 (4.44–5.31) |
| Filter history, slowest character | 21.62 (17.59–25.14) | 6.10 (5.64–6.20) |

Loading all 100 pages took 48% less time in 0.3.0 than in 0.2.0. The 95th percentile for the first pass after restart fell by 14%.

The native window measurement requires a visible main window that responds to a Windows message. The search test types `research` one character at a time and checks that only the oldest matching entry opens after Enter. The 100-tab control trial starts with just the selected page loaded. Opening a new tab measures the appearance of the search field.

Median filtering time fell 62% per character in History and 49% for opening and filtering the tab list. The median time to show the new-tab search box fell 24%. The window itself responded slightly later in these runs, with overlapping trial ranges.

During testing, switching to a waiting tab repeatedly hid and showed the entire CEF window. [An earlier candidate](https://github.com/arthamegayasa/blood-browser/tree/515dd21ac8c4550d087a7f8f3ceb1199def5b499) recorded a median first-pass 95th percentile of 83.3 ms on 100-tab restarts ([earlier trial data](measurements/0.3/before-pane-fix.json)). The release keeps the window visible and switches the document inside it. The same measure was 63.5 ms in the release run. A [desktop test](../tests/visibility.py) checks the window events. The earlier trials are separate from the release tables.

### Saving the session

Each cell shows **milliseconds / KiB per save**. Four trials alternate the two storage implementations, with 65 saves per case and trial. The time is the median of the trial medians. Each trial divides the change in Windows process write bytes by 65, then the table takes the median across trials. These are process I/O counters. They cannot establish how many bytes an SSD physically wrote.

| Operation | 0.2.0 | 0.3.0 |
| --- | ---: | ---: |
| 20 tabs · unchanged | 1.717 / 20.117 | 0.040 / 0.000 |
| 20 tabs · change active tab | 1.760 / 20.117 | 1.695 / 4.395 |
| 20 tabs · change all titles | 1.751 / 20.117 | 1.711 / 8.047 |
| 100 tabs · unchanged | 1.914 / 44.258 | 0.121 / 0.000 |
| 100 tabs · change active tab | 1.869 / 45.304 | 1.817 / 4.271 |
| 100 tabs · change all titles | 1.816 / 44.935 | 1.900 / 32.188 |
| 500 tabs · unchanged | 2.853 / 170.377 | 0.496 / 0.000 |
| 500 tabs · change active tab | 2.773 / 172.532 | 2.257 / 4.271 |
| 500 tabs · change all titles | 2.697 / 170.008 | 2.921 / 158.122 |

Changing the selected tab in a 100-tab session reduced process writes from 45.3 to 4.3 KiB per save. Unchanged sessions recorded zero write bytes. Updating every title still rewrites most of a large session and took slightly longer in the 100- and 500-tab runs. The browser retains SQLite's full synchronous setting and batches background visits with a session save. A crash can still lose recent changes before the transaction commits. See [loading and recovery](adr/0004-shared-views.md#loading-and-recovery).

## Test conditions and reproducibility

One Windows PC (OS build 10.0.26300) with 16 logical processors ran Blood 0.3.0.0 on CEF 156.0.35.0 with Chromium 156.0.8078.149. Chrome was 159.0.8154.113 and Edge was 159.0.4402.78. These are different Chromium builds. Blood used the same CEF runtime and profile format as 0.2.

All launch and navigation comparisons used disposable profiles on private Windows desktops with the Chromium sandbox enabled. The harness used synthetic loopback pages, native occlusion detection disabled for the private desktop, 1040 × 612 CSS pixels for tabs and reading, and 1040 × 720 for Speedometer. It allowed a two-pixel difference and required a common device pixel ratio. Browser order rotated in each head-to-head comparison. The comparisons do not cover Safari, a real network, an established personal profile, battery life or every website.

The harness waited for a one-second system CPU sample at or below 25%, for up to 30 samples. Reaching the limit starts the trial regardless of load. The wait is outside the timer. The table shows machine load immediately before the measured launches. Other applications could run during the test.

| Pre-launch CPU, % | Blood | Chrome | Edge |
| --- | ---: | ---: | ---: |
| [single-site](measurements/0.3/single-site.json) | 1.5 (0.5–24.5) | 2.9 (0.6–24.7) | 2.6 (1.3–23.1) |
| [multi-site](measurements/0.3/multi-site.json) | 2.9 (0.5–19.9) | 3.6 (1.0–24.0) | 5.3 (0.6–24.8) |
| [large-session](measurements/0.3/large-session.json) | 2.4 (0.9–17.8) | 7.0 (1.0–24.1) | 4.4 (0.6–23.4) |
| [launch-switch](measurements/0.3/launch-switch.json) | 12.2 (2.1–18.6) | 11.3 (3.3–21.7) | 14.4 (8.7–19.2) |
| [reading](measurements/0.3/reading.json) | 3.5 (2.2–21.9) | 11.5 (1.7–25.0) | 3.2 (1.8–24.9) |
| [speedometer](measurements/0.3/speedometer.json) | 1.9 (1.1–3.4) | 2.4 (1.4–24.4) | 5.6 (1.1–22.6) |

All 198 head-to-head launches started after a CPU sample at or below 25%. The raw reports retain individual timings and preflight counts.

One Blood launch with 100 URLs took 1,294 ms to show the first page and 2,605 ms to initialize them all. The other five took 549–603 ms to show the first page. All six trials are included. The recorded measurements do not establish the cause of the slower launch.

### Repeat the measurements

Build the [measured browser source](https://github.com/arthamegayasa/blood-browser/tree/505231aaf07ba03f709fbadafda67fe9e1153346) and use the benchmark scripts in this checkout. Follow the [comparison protocol](../benchmarks/README.md). For the baseline, use [0.2.0](https://github.com/arthamegayasa/blood-browser/tree/a2327ac360f5030a411246bfaa5d36bab0759cdb) with the same harness. Keep each command separate from other tests.

~~~powershell
python -B benchmarks/compare.py --trials 6
python -B benchmarks/compare.py --skip-single --sites 20 --trials 6
python -B benchmarks/compare.py --tabs 100 --skip-single --trials 6
python -B benchmarks/compare.py --tabs 100 --launch-switch --trials 6
python -B benchmarks/reading.py --trials 6
python -B benchmarks/speedometer.py --trials 6
python -B benchmarks/native_controls.py --tabs 100 --trials 5
python -B benchmarks/waiting_tabs.py --trials 6
python -B benchmarks/history_search.py --trials 5
python -B benchmarks/session_writes.py --baseline .scratch/measure-02/native --trials 4
~~~

The pre-launch CPU table links to the six full comparisons. The [waiting tabs section](#should-i-load-waiting-tabs) includes the separate paired test. Additional raw data covers [0.2 sessions](measurements/0.3/baseline-large-session.json), [0.2 early switches](measurements/0.3/baseline-launch-switch.json), [0.2 controls](measurements/0.3/baseline-controls.json), [0.3 controls](measurements/0.3/controls.json), [0.2 history](measurements/0.3/baseline-history.json), [0.3 history](measurements/0.3/history.json), [session writes](measurements/0.3/writes.json). For earlier protocols, see the [0.2 report](performance-0.2.md) and [0.1 report](performance-0.1.md).

### Package verification

An independent build from a clean source archive reproduced all 23 files, the ZIP and the SHA-256 sidecar byte for byte. The local Windows x64 ZIP is 177,209,870 bytes with SHA-256 `70d126c16a679af2eaed45ab5569a0e6c83fad85a70c0a8303b63456fdaf5adf`. The DLLs in the extracted package match the measurement records. The release checks cover 21 Blood tests, native storage, drawing and preference tests and 116 Python tests, including the paired comparison and native window event checks. The extracted package passed the 84 desktop tests. A disposable profile retained its session, selected tab, pins, groups, history, bookmarks, workspace label, tab orientation, persistent cookie and local storage through 0.2 → 0.3 → 0.2 → 0.3.
