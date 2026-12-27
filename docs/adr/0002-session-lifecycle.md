# 2. Restore metadata first and retain live page state

Accepted 2026-12-27

The window, queue and persistence details below describe the original implementation. [Decision 4](0004-shared-views.md) updates them for 0.3.0.

## Decision

Record a bounded session in SQLite using a transaction and a write-ahead log. Batch saves for 250 ms from the first change and flush on normal exit. Further edits do not reset the timer, so activity cannot postpone a save indefinitely. Keep the previous commit if a write fails. Preserve a saved session when a later invocation supplies new URLs, subject to the 500-tab ceiling.

Select the saved active tab at launch and fetch only that document. Explicitly supplied URLs are all loaded, in batches, with priority for the first view. A single blank renderer can serve the next deferred tab under normal memory conditions. It never needs the destination URL before user activation. Distinct sites can use distinct renderer processes even after Chromium passes the process budget.

A window can contain many pages from the same site. Use one quarter of the logical processor count as the soft renderer budget, with a minimum of four and a memory-dependent maximum. The aim is to reduce the cost of duplicating processes for related documents while keeping capacity for the active page. Pages sharing a process can contend for its main thread. Distinct sites still require separate renderer processes, so the same savings do not apply across sites.

Use the Chromium Page Lifecycle API to freeze eligible hidden documents after checking their media state. Resume them without a reload. Keep pinned tabs, visible panes, active HTML media, captures, downloads, frames with uncertain playback state and pending navigations awake. A failed check must not freeze a page.

## Evidence and tradeoffs

- A restored session is lighter because most of its pages have not made requests yet. Compare fresh launches separately and measure the full first pass through restored tabs.
- A load-complete notification can arrive well before the visible page gets its first frames. Give that page a head start before preparing a single blank renderer. Refresh only the tab strip for background document changes. Keep initial creation asynchronous so the native controls can respond during launch.
- Freezing can save CPU while retaining page memory. Reloading pages might save more RAM but could lose form state or interrupt work. Session restore alone cannot recover an unsaved form after a process crash.
- CEF reports load activity for nested frames as well as the main document. Keep the full loading state for sleep and permission decisions. Only a top-level navigation changes Reload to Stop or animates the progress bar. A slow embedded frame must leave the user's Reload command available.
- Only report a lifecycle change after Chromium acknowledges it. A user who selects a tab during a pending freeze must still get an active document. A detected player or Web Audio context can conservatively keep a paused page awake.
- Closing the window honors the browser's before-unload prompt. When a later page vetoes closure, already closed tabs become deferred tabs. Site scripts that never request a prompt cannot be relied on to protect unfinished edits.
- The native widget's visibility flag alone did not reliably hide documents. The shell minimizes the inner Alloy widget while retaining its layout bounds. On restore the widget can remember an obsolete width, so synchronize it with its host and test both split panes. Recheck page visibility, resizing, freeze and resume whenever the CEF version changes.

See [browser terminology](../../GLOSSARY.md) and the [benchmark protocol](../../benchmarks/README.md).
