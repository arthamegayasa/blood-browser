# Speedometer 3.1 on Windows

This measures browser responsiveness on a synthetic web application workload. Use the [tab and session benchmarks](README.md) to measure browser startup, memory, CPU and tab switching separately.

Use the same Windows 11, Python 3.13, `pywin32` and release browser installations as the tab benchmarks. Run from the repository root with power connected, the same display settings and no competing tasks. Follow [WebKit's test instructions](https://github.com/WebKit/Speedometer/blob/1386415be8fef2f6b6bbdbe1828872471c5d802a/instructions.html) where possible. The private Windows desktop differs from a foreground interactive session. Record that limitation with any scores.

```powershell
python -B benchmarks/speedometer.py --smoke
python -B benchmarks/speedometer.py
```

The smoke check uses one iteration in each browser and produces no score report. The standard command runs three trials per browser, rotating the starting browser. Allow several minutes. Each full trial uses the official ten iterations, twenty default suites and 580 total steps. Keep the smoke test and the timed trials separate. Each launch follows the [same pre-trial CPU sampling rule](README.md#protocol) as the session tests.

## Source and isolation

The runner downloads the [WebKit release/3.1 snapshot](https://github.com/WebKit/Speedometer/tree/1386415be8fef2f6b6bbdbe1828872471c5d802a) on first use. The pinned ZIP has SHA-256 `e66df431922fd35d027d4efff047843eb4fe0bfa05d37fe4487b483f7149f076`. The archive stays in `.scratch/speedometer/` and is verified before every invocation. No npm installation or public score submission is required.

Each trial uses a fresh profile in a private job and desktop. The harness calibrates a 1040 × 720 CSS pixel viewport within two pixels and requires a common device pixel ratio. It uses the comparison harness's isolated-profile flags, including disabling native window occlusion detection to allow drawing on the private desktop. Browser sandboxing stays enabled.

The loopback server serves the archive's index and resources directly from memory. It adds a small reporter to the top-level HTML response. The official `startAutomatically` query parameter starts the run. The reporter reads the original metrics when the page enters its results view and returns them to the local Python process. It does not change the workloads, timing functions or scoring algorithm.

## Read the results

Use only `.scratch/speedometer/results-*.json` files with `complete` set to true. Full reports include build identifiers, trial order, viewport, iteration scores and median scores by browser. Higher scores indicate faster responses on this workload. Each trial's `score` is the official mean and `delta` is its 95% confidence interval half-width. Check the spread across trials before making claims.

The harness rejects missing assets, incomplete iterations, mismatched viewports, hidden documents, inconsistent focus at the results screen or invalid scores. On a private desktop the document can remain visible while `focused` is false. These are local comparisons. Other active applications, the installed browser versions and the private desktop may influence the result.
