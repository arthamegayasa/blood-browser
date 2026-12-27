# Windows performance measurements

**Blood Browser 0.2.0 · 27 December 2026**

With **100 loaded tabs from one site**, Blood used 948 MiB of private RAM, 40.1% less than Chrome and 38.4% less than Edge. Reopening the session took 533 ms to the first visible page in Blood, 571 ms in Chrome and 923 ms in Edge.

**Time to load the whole session.** On a fresh launch with those 100 URLs, Blood showed the first page in 606 ms and took 4.34 seconds to initialize all the pages. Chrome finished the set in 1.94 seconds and Edge in 2.45 seconds. Both also scored higher on Speedometer 3.1. With 20 pages from different sites, Blood used more private RAM than either browser.

Each browser completed three trials per workload on one Windows machine. The session comparison covered 72 launches and 2,520 tab switches. These are synthetic local pages. The tables show medians. Parentheses give the smallest and largest results across the three trials.

## First visible document

Shorter times are better. The timer starts before process creation. It ends when the visible page sends a local signal after loading and two animation frame callbacks at the calibrated size. It includes engine startup and signaling. It cannot measure physical display latency.

| Workload | Launch | Blood (ms) | Chrome (ms) | Edge (ms) |
| --- | --- | --- | --- | --- |
| 1 tab | Fresh | 527 (486–543) | 570 (534–641) | 556 (551–598) |
| 1 tab | Restart | 535 (486–571) | 529 (496–529) | 495 (495–520) |
| 20 tabs, 1 site | Fresh | 565 (548–568) | 703 (676–709) | 1097 (1071–1127) |
| 20 tabs, 1 site | Restart | 493 (490–568) | 531 (525–557) | 541 (540–624) |
| 20 tabs, 20 sites | Fresh | 594 (591–635) | 780 (726–785) | 1094 (1055–1219) |
| 20 tabs, 20 sites | Restart | 507 (498–568) | 544 (538–563) | 534 (526–595) |
| 100 tabs, 1 site | Fresh | 606 (578–792) | 1934 (1542–1960) | 2318 (2010–2351) |
| 100 tabs, 1 site | Restart | 533 (470–567) | 571 (560–580) | 923 (811–1018) |

## Loaded tabs

On a fresh launch the test passes every URL to the browser and checks that all pages initialize. Private RAM is the sum of resident private working sets in the browser job. Idle CPU is a share of the whole machine. Switch time gives the median and 95th percentile for a full pass through the tabs, summarized across trials. The last load signal can arrive before the visible page completes its two animation frames.

| Workload | Browser | Private RAM (MiB) | Idle CPU | All loaded (ms) | Switch median / p95 (ms) |
| --- | --- | --- | --- | --- | --- |
| 20 tabs, 1 site | Blood | 264.0 (261.2–284.0) | 0.176% | 1120 | 13.9 / 17.1 |
| 20 tabs, 1 site | Chrome | 394.9 (392.7–398.4) | 0.059% | 730 | 13.9 / 16.0 |
| 20 tabs, 1 site | Edge | 381.2 (378.7–384.1) | 0.098% | 918 | 18.3 / 21.3 |
| 20 tabs, 20 sites | Blood | 413.4 (409.9–419.9) | 0.352% | 1232 | 15.8 / 19.8 |
| 20 tabs, 20 sites | Chrome | 398.4 (397.4–403.9) | 0.078% | 719 | 14.4 / 16.2 |
| 20 tabs, 20 sites | Edge | 382.0 (379.1–387.0) | 0.176% | 911 | 18.2 / 20.6 |
| 100 tabs, 1 site | Blood | 948.2 (935.8–963.5) | 0.469% | 4340 | 18.6 / 21.8 |
| 100 tabs, 1 site | Chrome | 1583.1 (1559.7–1598.8) | 0.371% | 1936 | 15.7 / 18.6 |
| 100 tabs, 1 site | Edge | 1539.3 (1538.4–1543.0) | 0.410% | 2455 | 23.5 / 32.0 |

The [renderer policy](adr/0002-session-lifecycle.md) allows related documents to share processes and retains site isolation. With 100 URLs from one site, the Blood job used 36–39 processes compared with 107 in Chrome and Edge. With 20 distinct sites the counts were 24 and 27 respectively.

## First pass after a restart

Blood restores tab metadata and initially requests only the selected page. Other browsers may issue requests ahead of time. Check the number of loaded pages alongside RAM. The first pass includes the wait for each deferred page. Every trial visited all pages, returned to its starting tab and verified that all documents had initialized by the end.

| Workload | Browser | Loaded at sample | Private RAM (MiB) | Idle CPU | Switch median / p95 (ms) |
| --- | --- | --- | --- | --- | --- |
| 20 tabs, 1 site | Blood | 1 | 105.5 | 0.098% | 59.3 / 64.1 |
| 20 tabs, 1 site | Chrome | 18 | 355.2 | 2.656% | 14.2 / 90.7 |
| 20 tabs, 1 site | Edge | 13 | 272.2 | 1.172% | 18.2 / 92.5 |
| 20 tabs, 20 sites | Blood | 1 | 107.7 | 0.195% | 62.0 / 106.5 |
| 20 tabs, 20 sites | Chrome | 18–19 | 361.8 | 2.519% | 14.6 / 27.1 |
| 20 tabs, 20 sites | Edge | 13 | 278.0 | 1.211% | 18.6 / 98.5 |
| 100 tabs, 1 site | Blood | 1 | 106.5 | 0.137% | 61.1 / 73.8 |
| 100 tabs, 1 site | Chrome | 18 | 377.8 | 2.051% | 86.5 / 106.9 |
| 100 tabs, 1 site | Edge | 13–16 | 314.2 | 1.640% | 96.8 / 106.3 |

For 20 restored tabs, Blood took longer than Chrome and Edge to visit each page for the first time. At 100 restored tabs Blood had the lowest median first-pass switch time. Once all 100 pages were already loaded, Chrome had the lowest median switch time.

## Blood controls with 100 saved tabs

Both versions ran on this machine with the same 100 local pages. The [0.1 harness](https://github.com/arthamegayasa/blood-browser/blob/a52f6cead8f373e19297af65f0259d24cedab327/benchmarks/native_controls.py) and [0.2 harness](../benchmarks/native_controls.py) differ only in the two click positions. The runs were sequential, without alternating versions. Each restart loaded just the active page before input.

| Action | Blood 0.1.0 (ms) | Blood 0.2.0 (ms) |
| --- | --- | --- |
| First window response, fresh profile | 291.04 (258.89–297.84) | 239.56 (236.07–255.30) |
| First visible page, fresh profile | 651.40 (580.49–676.12) | 550.03 (543.85–612.09) |
| First window response, restart | 215.59 (202.02–237.45) | 188.05 (174.57–222.51) |
| First visible page, restart | 532.55 (529.66–605.09) | 501.78 (498.70–589.41) |
| Open and filter tab search | 23.32 (22.47–28.09) | 22.78 (22.73–24.81) |
| Select and load tab 100 | 66.08 (52.83–92.38) | 68.87 (58.38–70.08) |
| Open a new tab | 32.77 (27.07–38.89) | 25.43 (20.81–25.73) |

The controls test uses a fixed outer window and times the first response to a Windows message. The cross-browser test fixes the page viewport. Neither clears the operating system cache or measures the first keystroke after a cold boot. Small differences can be run-to-run variation.

## Speedometer 3.1

Higher scores are better on this web application workload. Each trial ran 20 suites for ten iterations and completed 580 steps. The private desktop reported the results page as visible and unfocused for every trial. Compare scores only within this set.

| Browser | Median | Trial 1 | Trial 2 | Trial 3 |
| --- | --- | --- | --- | --- |
| Blood | 16.89 | 17.16 | 16.48 | 16.89 |
| Chrome | 21.40 | 20.99 | 22.29 | 21.40 |
| Edge | 21.34 | 21.23 | 21.34 | 22.10 |

## Performance goals

These are the thresholds used for the [0.1 measurements](performance-0.1.md). Each result evaluates the sample median on this machine.

| Measure | Observed | Goal | Result |
| --- | --- | --- | --- |
| 100-tab window response on restart | 188.05 ms | Under 1000 ms | Met |
| Open and filter 100 tabs | 22.78 ms | Under 30 ms | Met |
| Open a new tab | 25.43 ms | Under 50 ms | Met |
| Switch, 20 tabs, 1 site, loaded | 13.9 ms | Under 50 ms | Met |
| Switch, 20 tabs, 1 site, first pass after restart | 59.3 ms | Under 50 ms | Missed |
| Idle CPU, 20 tabs, 1 site, loaded | 0.176% | Under 1% | Met |
| Private RAM vs Chrome, 20 tabs, 1 site | 33.2% less | At least 30% less | Met |
| First page on restart, 20 tabs, 1 site | 493 ms | Faster than both | Met |
| Switch, 20 tabs, 20 sites, loaded | 15.8 ms | Under 50 ms | Met |
| Switch, 20 tabs, 20 sites, first pass after restart | 62.0 ms | Under 50 ms | Missed |
| Idle CPU, 20 tabs, 20 sites, loaded | 0.352% | Under 1% | Met |
| Private RAM vs Chrome, 20 tabs, 20 sites | 3.7% more | At least 30% less | Missed |
| First page on restart, 20 tabs, 20 sites | 507 ms | Faster than both | Met |
| Speedometer 3.1 vs Chrome | -21.1% | Match or exceed | Missed |
| Speedometer 3.1 vs Edge | -20.9% | Match or exceed | Missed |

## Reproduce and inspect

- Windows build 10.0.26300, 16 logical processors. Blood 0.2.0.0 used CEF 156.0.35.0 with Chromium 156.0.8078.149. Chrome was 159.0.8154.113 and Edge was 159.0.4402.78. The browser engines differ in version.
- The [session harness](../benchmarks/README.md) calibrated a 1040 × 612 CSS pixel viewport. The [Speedometer harness](../benchmarks/SPEEDOMETER.md) used 1040 × 720. Both accepted a two-pixel tolerance with a common device pixel ratio of 1.375. Browser order rotated between trials.
- Each launch ran in a private Windows desktop and job. A restart reused only its paired synthetic profile. The harness limited background networking and disabled native window occlusion detection. Chrome and Edge used `--test-type=browser` to preserve viewport size. The Chromium sandbox stayed enabled.
- After four seconds to settle, the session harness sampled CPU over five seconds and collected memory counters before cycling tabs. The fixture ran on one or twenty loopback IPs. This omits internet latency, account activity and extensions. Shared pages, GPU allocations, background services and other work on the machine can affect the comparison.
- No Safari measurements were available on this Windows computer. These results cannot establish universal performance or battery life.

## Package verification

Two builds from [the same source revision](https://github.com/arthamegayasa/blood-browser/tree/18fea8e7533868afce088c253d0d8d54628d8d7a) in different directories on this Windows machine produced identical 23-file portable ZIPs. One build started from a clean Git archive with only the pinned toolchains. The package size was 177,127,735 bytes. Its SHA-256 was `a96d945988b401441f3713e3f4b217cd1b425174d9f35bed4c2077bba80f6984`. These results establish repeatability on the tested toolchain and SDK.

The extracted package passed 72 desktop checks. A separate walkthrough changed all 62 saved settings using native controls, reopened the profile and checked the full reset. The measured Blood and policy DLLs matched the extracted files byte for byte. The public repository contains the source and measurement records. The portable ZIP stays local.

Inspect the full samples and build fingerprints for [one site](measurements/0.2/single-site.json), [twenty sites](measurements/0.2/multi-site.json), [100 tabs](measurements/0.2/large-session.json), [0.1 controls](measurements/0.2/baseline-controls.json), [0.2 controls](measurements/0.2/controls.json) and [Speedometer](measurements/0.2/speedometer.json). All six reports have `complete` set to `true`.
