# Windows performance measurements

**Blood Browser 0.1.0, 27 December 2026.** Blood had the shortest median time to the first visible page after restoring 20 or 100 tabs. The clearest memory saving came with 100 loaded pages from a single site. Blood used 954 MiB of private RAM, 39.8% less than Chrome and 38.2% less than Edge.

With 20 loaded pages, Blood used 27.6% less private RAM than Chrome on one site and 4.8% more across 20 sites. Chrome and Edge finished loading all 20 documents sooner, switched faster during the first pass after a 20-tab restart and scored higher in Speedometer 3.1.

The tab comparison covered 72 launches and 2,520 tab switches on one Windows computer. Each scenario used three trials per browser and synthetic documents served locally. We measured the first pass through restored tabs separately because each deferred tab has to fetch its page when selected. The memory figures immediately after a restart depend on how many documents each browser loads ahead of time.

## First visible document

Values in milliseconds are the median followed by the minimum and maximum of three trials. Shorter times are better. Timing starts just before process creation and stops when the local server receives the visible page's signal after two animation frame callbacks at the calibrated viewport. A resize schedules two new callbacks. The clock keeps running until the dimensions match. This includes engine startup, document loading and signaling. It does not measure physical display latency.

| Launch | Blood | Chrome | Edge |
| --- | --- | --- | --- |
| 1 tab, fresh profile | 532 (509–558) | 575 (530–575) | 558 (548–644) |
| 1 tab, restart | 488 (486–500) | 513 (496–610) | 488 (487–500) |
| 20 tabs, one site, fresh profile | 546 (545–575) | 680 (664–727) | 1052 (1042–1076) |
| 20 tabs, one site, restart | 509 (477–533) | 528 (526–590) | 517 (517–528) |
| 20 tabs, 20 sites, fresh profile | 581 (568–610) | 710 (692–783) | 1052 (1046–1156) |
| 20 tabs, 20 sites, restart | 492 (469–518) | 532 (512–562) | 515 (511–545) |

## All 20 pages loaded

Each browser received all 20 URLs in a fresh profile. The server verified 20 distinct loads before sampling. Private RAM is the resident private working set of the browser process tree. Parentheses show the minimum and maximum across three trials. Private commit may include paged-out memory. The CPU percentage is relative to the whole machine.

### Twenty URLs on one site

| Browser | Private RAM in MiB (range) | Private commit (MiB) | Idle CPU | All loaded (ms) | Switch median / p95 (ms) |
| --- | --- | --- | --- | --- | --- |
| Blood | 290.4 (271.6–295.1) | 448.0 | 0.215% | 1051 | 13.8 / 16.7 |
| Chrome | 401.4 (393.0–403.0) | 690.1 | 0.098% | 718 | 14.1 / 17.5 |
| Edge | 378.8 (376.2–382.0) | 711.1 | 0.195% | 872 | 18.4 / 20.6 |

### Twenty distinct sites

| Browser | Private RAM in MiB (range) | Private commit (MiB) | Idle CPU | All loaded (ms) | Switch median / p95 (ms) |
| --- | --- | --- | --- | --- | --- |
| Blood | 416.6 (412.7–418.8) | 655.8 | 0.332% | 1148 | 16.6 / 20.2 |
| Chrome | 397.4 (390.2–397.7) | 682.6 | 0.117% | 708 | 14.9 / 17.1 |
| Edge | 381.0 (377.2–384.1) | 707.5 | 0.234% | 902 | 18.2 / 20.8 |

The time for all documents counts load signals, including those from hidden pages. The visible document uses a later two-frame signal. Idle CPU comes from a five-second interval after four seconds of settling. Switch times are the medians of three per-trial statistics, each computed over one full cycle of 20 switches. A trial's p95 is the 19th ordered time.

## Restart with 20 saved tabs

Each browser was closed normally and reopened with the same profile. The loaded column is the observed range at the end of memory sampling. The first switch cycle includes any deferred page loads. The harness checked that the full cycle reached every page and returned to the starting tab.

| Sites | Browser | Loaded of 20 | Private RAM (MiB) | Idle CPU | Switch median (ms) | Switch p95 (ms) |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Blood | 1 | 105.1 | 0.098% | 57.3 | 62.2 |
| 1 | Chrome | 18 | 359.4 | 2.168% | 14.4 | 79.8 |
| 1 | Edge | 13–16 | 274.3 | 1.172% | 18.6 | 103.2 |
| 20 | Blood | 1 | 106.4 | 0.098% | 61.0 | 104.5 |
| 20 | Chrome | 18 | 354.5 | 2.441% | 14.7 | 18.0 |
| 20 | Edge | 13 | 271.1 | 1.133% | 18.4 | 93.0 |

## Scaling to 100 tabs

This comparison uses 100 distinct local URLs on one site. Fresh launches load every page before memory sampling. After restarting, each browser chooses which pages to load first. The final column covers the first full cycle of 100 switches, including any on-demand page loads. It shows the median of the three trial medians and the median of the three p95 times.

| Browser | Launch | First page in ms (range) | Loaded of 100 | Private RAM (MiB) | Switch median / p95 (ms) |
| --- | --- | --- | --- | --- | --- |
| Blood | Fresh | 549 (548–585) | 100 | 954.1 | 18.7 / 22.9 |
| Blood | Restart | 494 (488–533) | 1 | 103.5 | 58.2 / 67.7 |
| Chrome | Fresh | 1944 (1525–1960) | 100 | 1585.5 | 17.0 / 17.8 |
| Chrome | Restart | 564 (542–616) | 18 | 378.2 | 82.5 / 102.2 |
| Edge | Fresh | 2275 (2257–2292) | 100 | 1544.5 | 24.9 / 32.7 |
| Edge | Restart | 759 (735–772) | 13–16 | 341.1 | 96.6 / 117.7 |

On restart, the first pass through 100 tabs was faster in Blood. Chrome and Edge also deferred most pages in this larger session. With all 100 documents already loaded, Chrome had the shortest median switch time.

## Blood controls with 100 saved tabs

This separate test starts by opening 100 local pages and closing the window. Each restart loaded exactly one document before input. A window counted as responsive when it answered a Windows message. It could do this before the selected document was ready. Control timings include synchronous messages and a paint request, excluding device input and monitor latency.

| Action | Median (ms) | Run 1 | Run 2 | Run 3 |
| --- | --- | --- | --- | --- |
| Initial launch, window responds | 235.85 | 235.24 | 235.85 | 237.50 |
| Initial launch, first visible document | 540.81 | 546.73 | 538.81 | 540.81 |
| Restart, window responds | 184.73 | 186.67 | 176.46 | 184.73 |
| Restart, first visible document | 490.44 | 480.61 | 499.19 | 490.44 |
| Open tab search and filter to tab 100 | 20.73 | 22.39 | 20.73 | 20.16 |
| Select and display that deferred page | 55.03 | 52.88 | 55.03 | 60.68 |
| Create a new tab and reveal the search field | 26.32 | 26.82 | 26.32 | 26.07 |

## Speedometer 3.1

Higher scores are better. Each of nine runs used ten iterations, twenty suites and 580 steps of the [pinned Speedometer release](https://github.com/WebKit/Speedometer/tree/1386415be8fef2f6b6bbdbe1828872471c5d802a). The median uses three full runs per browser. Each run's score is the mean reported by Speedometer. The document was visible during the tests and unfocused at the results screen on the private desktop, so these scores should only be compared within this set.

| Browser | Median score | Run 1 | Run 2 | Run 3 |
| --- | --- | --- | --- | --- |
| Blood | 16.51 | 16.51 | 16.60 | 16.39 |
| Chrome | 21.32 | 20.76 | 22.49 | 21.32 |
| Edge | 21.18 | 21.13 | 21.18 | 22.29 |

## How the results compare with the goals

| Measure | Observed | Goal | Result |
| --- | --- | --- | --- |
| 100-tab window response after restart | 184.7 ms | Under 1000 ms | Met |
| Open and filter 100 tabs | 20.7 ms | Under 30 ms | Met |
| Open a new tab | 26.3 ms | Under 50 ms | Met |
| Switch, one site, loaded | 13.8 ms | Under 50 ms | Met |
| Switch, one site, first pass after restart | 57.3 ms | Under 50 ms | Missed |
| Idle CPU, one site, loaded | 0.215% | Under 1% | Met |
| Private RAM vs Chrome, one site | 27.6% less | At least 30% less | Missed |
| First page after restart, one site | 509 ms | Faster than both | Met |
| Switch, 20 sites, loaded | 16.6 ms | Under 50 ms | Met |
| Switch, 20 sites, first pass after restart | 61.0 ms | Under 50 ms | Missed |
| Idle CPU, 20 sites, loaded | 0.332% | Under 1% | Met |
| Private RAM vs Chrome, 20 sites | 4.8% more | At least 30% less | Missed |
| First page after restart, 20 sites | 492 ms | Faster than both | Met |
| Speedometer 3.1 vs Chrome | -22.6% | Match or exceed | Missed |
| Speedometer 3.1 vs Edge | -22.1% | Match or exceed | Missed |

A fresh browser profile still benefits from operating-system caches. The harness does not flush disk caches or time the first native input across all three applications. The 236 ms fresh-profile and 185 ms restart measurements time the first Windows message response. They cannot establish the 500 ms cold-start and 200 ms warm-start interface goals under real user input. The threshold checks compare sample medians only. Three trials on one system are insufficient for a general performance claim.

## Reproduce and inspect

- Windows build 10.0.26300 with 16 logical processors. Blood 0.1.0.0 used CEF 156.0.35.0 and Chromium 156.0.8078.149. Chrome was 159.0.8154.113 and Edge was 159.0.4402.78. Engine versions differ.
- The [tab harness](../benchmarks/README.md) targeted a 1040 × 612 CSS pixel content area. The [Speedometer harness](../benchmarks/SPEEDOMETER.md) targeted 1040 × 720. Both accepted a maximum deviation of two CSS pixels and used a common device pixel ratio of 1.375. Browser order rotated between trials. Each launch used a private desktop and Windows job. Chrome and Edge ran with `--test-type=browser` to keep a warning from reducing the first tab’s viewport. All three browsers had background networking limited for the test.
- The tab comparisons used identical HTML served from one or twenty loopback IP addresses. There was no internet latency, account activity or extension workload. Browser services, shared allocations, graphics memory outside the job and other system activity can affect comparisons. Results cannot predict battery life or all real-world browsing.
- Current Safari was not tested. [Apple's Safari guidance](https://support.apple.com/en-us/102665) describes platform availability. A current Apple device and a comparable protocol are needed for that comparison.

Raw samples and build fingerprints are available for [one site](measurements/single-site.json), [twenty sites](measurements/multi-site.json), [100 tabs](measurements/large-session.json), [native controls](measurements/controls.json) and [Speedometer](measurements/speedometer.json). All reports have `complete` set to `true`.
