# Windows performance measurements

**Blood Browser 0.1.0, 27 December 2026.** With 100 pages from one site fully loaded, Blood used 955 MiB of private RAM. That was 39.3% less private RAM than Chrome and 37.8% less private RAM than Edge. The median time to the first visible page after restoring those 100 tabs was 484 ms in Blood, 582 ms in Chrome and 753 ms in Edge.

With 20 loaded pages, Blood used 35.1% less private RAM than Chrome on one site and 3.4% more private RAM than Chrome across 20 sites. Chrome and Edge finished loading all 20 documents sooner, switched faster during the first pass after a 20-tab restart and scored higher in Speedometer 3.1.

The tab comparison covered 72 launches and 2,520 tab switches on one Windows computer. Each scenario used three trials per browser and synthetic documents served locally. We measured the first pass through restored tabs separately because each deferred tab has to fetch its page when selected. The memory figures immediately after a restart depend on how many documents each browser loads ahead of time.

## First visible document

Values in milliseconds are the median followed by the minimum and maximum of three trials. Shorter times are better. Timing starts just before process creation and stops when the local server receives the visible page's signal after two animation frame callbacks at the calibrated viewport. A resize schedules two new callbacks. The clock keeps running until the dimensions match. This includes engine startup, document loading and signaling. It does not measure physical display latency.

| Launch | Blood | Chrome | Edge |
| --- | --- | --- | --- |
| 1 tab, fresh profile | 560 (497–562) | 564 (534–570) | 573 (561–590) |
| 1 tab, restart | 478 (472–483) | 585 (524–585) | 476 (469–494) |
| 20 tabs, one site, fresh profile | 547 (539–557) | 703 (667–754) | 1151 (1040–1169) |
| 20 tabs, one site, restart | 493 (471–538) | 545 (531–582) | 523 (518–532) |
| 20 tabs, 20 sites, fresh profile | 584 (580–601) | 710 (703–888) | 1055 (1017–1210) |
| 20 tabs, 20 sites, restart | 495 (482–512) | 529 (521–545) | 526 (519–580) |

## All 20 pages loaded

Each browser received all 20 URLs in a fresh profile. The server verified 20 distinct loads before sampling. Private RAM is the resident private working set of the browser process tree. Parentheses show the minimum and maximum across three trials. Private commit may include paged-out memory. The CPU percentage is relative to the whole machine.

### Twenty URLs on one site

| Browser | Private RAM in MiB (range) | Private commit (MiB) | Idle CPU | All loaded (ms) | Switch median / p95 (ms) |
| --- | --- | --- | --- | --- | --- |
| Blood | 261.3 (259.9–275.8) | 405.4 | 0.254% | 1073 | 13.0 / 18.0 |
| Chrome | 402.4 (398.4–402.9) | 691.0 | 0.117% | 702 | 14.9 / 17.1 |
| Edge | 378.6 (378.3–382.8) | 708.7 | 0.156% | 950 | 17.9 / 19.7 |

**Variation between runs.** The [prior build's trials](https://github.com/arthamegayasa/blood-browser/blob/20545cc669bdd1404e3be261774b43f0005b0d10/docs/measurements/single-site.json) recorded 290.45 MiB in Blood and 401.39 MiB in Chrome, a 27.6% difference. That build ran the same browsing logic before the build scripts removed checkout-specific identifiers. The Blood jobs contained 12–13 processes then and 11–12 in this run. The 30% memory goal was met in the current set and missed in the earlier one. This variation cannot be attributed to a change in compiler paths.

### Twenty distinct sites

| Browser | Private RAM in MiB (range) | Private commit (MiB) | Idle CPU | All loaded (ms) | Switch median / p95 (ms) |
| --- | --- | --- | --- | --- | --- |
| Blood | 415.2 (413.4–416.0) | 651.1 | 0.430% | 1146 | 15.6 / 17.2 |
| Chrome | 401.6 (392.3–406.9) | 691.1 | 0.059% | 712 | 14.8 / 17.4 |
| Edge | 384.2 (382.5–384.9) | 710.5 | 0.137% | 889 | 18.2 / 20.1 |

The time for all documents counts load signals, including those from hidden pages. The visible document uses a later two-frame signal. Idle CPU comes from a five-second interval after four seconds of settling. Switch times are the medians of three per-trial statistics, each computed over one full cycle of 20 switches. A trial's p95 is the 19th ordered time.

## Restart with 20 saved tabs

Each browser was closed normally and reopened with the same profile. The loaded column is the observed range at the end of memory sampling. The first switch cycle includes any deferred page loads. The harness checked that the full cycle reached every page and returned to the starting tab.

| Sites | Browser | Loaded of 20 | Private RAM (MiB) | Idle CPU | Switch median (ms) | Switch p95 (ms) |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Blood | 1 | 107.3 | 0.020% | 56.9 | 61.4 |
| 1 | Chrome | 18–19 | 358.4 | 2.070% | 14.5 | 17.2 |
| 1 | Edge | 13 | 273.2 | 1.172% | 18.6 | 98.0 |
| 20 | Blood | 1 | 103.5 | 0.273% | 60.2 | 101.7 |
| 20 | Chrome | 18 | 355.5 | 2.265% | 14.6 | 80.9 |
| 20 | Edge | 13–16 | 316.3 | 1.758% | 18.4 | 89.9 |

## Scaling to 100 tabs

This comparison uses 100 distinct local URLs on one site. Fresh launches load every page before memory sampling. After restarting, each browser chooses which pages to load first. The final column covers the first full cycle of 100 switches, including any on-demand page loads. It shows the median of the three trial medians and the median of the three p95 times.

| Browser | Launch | First page in ms (range) | Loaded of 100 | Private RAM (MiB) | Switch median / p95 (ms) |
| --- | --- | --- | --- | --- | --- |
| Blood | Fresh | 577 (576–608) | 100 | 954.6 | 18.5 / 24.9 |
| Blood | Restart | 484 (472–500) | 1 | 105.0 | 59.1 / 77.0 |
| Chrome | Fresh | 1880 (1736–2007) | 100 | 1571.6 | 17.2 / 20.2 |
| Chrome | Restart | 582 (555–639) | 18 | 383.2 | 81.6 / 90.5 |
| Edge | Fresh | 2228 (2220–2252) | 100 | 1533.8 | 24.3 / 25.6 |
| Edge | Restart | 753 (717–768) | 13–16 | 303.3 | 96.1 / 118.0 |

On restart, the first pass through 100 tabs was faster in Blood. All three browsers deferred most pages in this larger session. With all 100 documents already loaded, Chrome had the shortest median switch time.

## Blood controls with 100 saved tabs

This separate test starts by opening 100 local pages and closing the window. Each restart loaded exactly one document before input. A window counted as responsive when it answered a Windows message. It could do this before the selected document was ready. Control timings include synchronous messages and a paint request, excluding device input and monitor latency.

| Action | Median (ms) | Run 1 | Run 2 | Run 3 |
| --- | --- | --- | --- | --- |
| Initial launch, window responds | 253.42 | 253.42 | 234.46 | 281.07 |
| Initial launch, first visible document | 555.04 | 555.04 | 545.58 | 637.53 |
| Restart, window responds | 214.21 | 207.85 | 236.17 | 214.21 |
| Restart, first visible document | 548.10 | 513.27 | 577.80 | 548.10 |
| Open tab search and filter to tab 100 | 21.79 | 20.73 | 24.81 | 21.79 |
| Select and display that deferred page | 61.02 | 53.41 | 70.93 | 61.02 |
| Create a new tab and reveal the search field | 29.99 | 25.53 | 30.90 | 29.99 |

## Speedometer 3.1

Higher scores are better. Each of nine runs used ten iterations, twenty suites and 580 steps of the [pinned Speedometer release](https://github.com/WebKit/Speedometer/tree/1386415be8fef2f6b6bbdbe1828872471c5d802a). The median uses three full runs per browser. Each run's score is the mean reported by Speedometer. The document was visible during the tests and unfocused at the results screen on the private desktop, so these scores should only be compared within this set.

| Browser | Median score | Run 1 | Run 2 | Run 3 |
| --- | --- | --- | --- | --- |
| Blood | 16.31 | 16.31 | 16.26 | 16.45 |
| Chrome | 21.83 | 21.83 | 21.17 | 22.31 |
| Edge | 21.34 | 21.34 | 22.51 | 20.93 |

## How the results compare with the goals

| Measure | Observed | Goal | Result |
| --- | --- | --- | --- |
| 100-tab window response after restart | 214.2 ms | Under 1000 ms | Met |
| Open and filter 100 tabs | 21.8 ms | Under 30 ms | Met |
| Open a new tab | 30.0 ms | Under 50 ms | Met |
| Switch, one site, loaded | 13.0 ms | Under 50 ms | Met |
| Switch, one site, first pass after restart | 56.9 ms | Under 50 ms | Missed |
| Idle CPU, one site, loaded | 0.254% | Under 1% | Met |
| Private RAM vs Chrome, one site | 35.1% less | At least 30% less | Met |
| First page after restart, one site | 493 ms | Faster than both | Met |
| Switch, 20 sites, loaded | 15.6 ms | Under 50 ms | Met |
| Switch, 20 sites, first pass after restart | 60.2 ms | Under 50 ms | Missed |
| Idle CPU, 20 sites, loaded | 0.430% | Under 1% | Met |
| Private RAM vs Chrome, 20 sites | 3.4% more | At least 30% less | Missed |
| First page after restart, 20 sites | 495 ms | Faster than both | Met |
| Speedometer 3.1 vs Chrome | -25.3% | Match or exceed | Missed |
| Speedometer 3.1 vs Edge | -23.5% | Match or exceed | Missed |

A fresh browser profile still benefits from operating-system caches. The harness does not flush disk caches or time the first native input across all three applications. The 253 ms fresh-profile and 214 ms restart measurements time the first Windows message response. They cannot establish the 500 ms cold-start and 200 ms warm-start interface goals under real user input. The threshold checks compare sample medians only. Three trials on one system are insufficient for a general performance claim.

## Reproduce and inspect

- Windows build 10.0.26300 with 16 logical processors. Blood 0.1.0.0 used CEF 156.0.35.0 and Chromium 156.0.8078.149. Chrome was 159.0.8154.113 and Edge was 159.0.4402.78. Engine versions differ.
- The [tab harness](../benchmarks/README.md) targeted a 1040 × 612 CSS pixel content area. The [Speedometer harness](../benchmarks/SPEEDOMETER.md) targeted 1040 × 720. Both accepted a maximum deviation of two CSS pixels and used a common device pixel ratio of 1.375. Browser order rotated between trials. Each launch used a private desktop and Windows job. Chrome and Edge ran with `--test-type=browser` to keep a warning from reducing the first tab’s viewport. All three browsers had background networking limited for the test.
- The tab comparisons used identical HTML served from one or twenty loopback IP addresses. There was no internet latency, account activity or extension workload. Browser services, shared allocations, graphics memory outside the job and other system activity can affect comparisons. Results cannot predict battery life or all real-world browsing.
- Current Safari was not tested. [Apple's Safari guidance](https://support.apple.com/en-us/102665) describes platform availability. A current Apple device and a comparable protocol are needed for that comparison.

The local Windows x64 package came from [these build inputs](https://github.com/arthamegayasa/blood-browser/tree/9a645e6ac2b62377fbafd78eda6fd924afdd580f). Two builds in different folders on the same computer produced byte-identical ZIPs with SHA-256 `04d5b60dca57350ab28d439be90e4726b2c24c198ef940ad95d045985ad98cbb`. This checks repeatability with this toolchain and Windows SDK. The public repository contains source and measurements only.

Raw samples and build fingerprints are available for [one site](measurements/single-site.json), [twenty sites](measurements/multi-site.json), [100 tabs](measurements/large-session.json), [native controls](measurements/controls.json) and [Speedometer](measurements/speedometer.json). All reports have `complete` set to `true`.
