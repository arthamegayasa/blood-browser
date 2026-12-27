# 4. Share a CEF window per pane and schedule requested pages

Accepted 2026-12-27

This updates the window and loading details of [session lifecycle](0002-session-lifecycle.md). The [engine boundary](0001-windows-engine.md) stays the same. One CEF runtime and one on-disk profile keep site data, permissions and browser settings together.

## Window ownership

A separate native window for each tab made large sessions expensive to initialize and resize. Each tab now owns a CefBrowserView, a CefBrowser and a client. Visible documents share at most two Alloy window hosts, one for each pane. Create the second only when needed. The native shell owns the window controls, the address bar and keyboard focus.

Hide the outgoing view before showing or moving another. A host can contain many live views. Closing one releases its view after the CEF close decision. The other documents keep their own navigation history, forms and media. The Chromium sandbox, site isolation and renderer budget still apply.

CEF creates the underlying document when attaching the view. Hiding a view only before attachment allowed background documents to report themselves visible. Attach with a sized viewport, complete a visibility transition and then navigate. If Home or Settings covers the host, temporarily show it outside the client area with focus disabled. Test page visibility and native input separately on every CEF upgrade. Merely checking whether a Win32 child is hidden missed both errors.

Selecting a waiting page hides the previous document immediately and keeps the shared window visible while the new view attaches. Hiding and showing the whole window on each selection grew slower as more views accumulated. Home, Settings and a failed attachment still hide the pane. The desktop regression test checks the native window events and uses Home to confirm that it can detect a hide.

## Loading and recovery

A restored page has no network request until selected, opened in a split pane or explicitly requested with **Load waiting tabs** in its workspace. This action leaves other workspaces and live sleeping pages alone. The optional spare remains a single blank document.

For explicit launches, give the foreground document a head start. Blood limits uncommitted background navigations by elapsed time, available processors and memory pressure. Release a slot when the main document commits, fails or stops. An unrelated slow iframe can continue loading. Sleep and permission checks still require the full loading state.

Select the initial tab and lay out the native shell before starting its CEF view on the message loop. Keep the requested tab ID until that first attachment and recheck that it is still open. If the user has started typing, keep native focus through the first host's visibility change. A failed attachment must release its launch slot, expose the retry control and leave no pending spare to block shutdown.

Creating a view takes synchronous work on the UI thread. Group at most three starts per turn during the foreground load, then up to six. Check for queued input and elapsed time between starts. A single attachment can exceed the time budget. A timer keeps the queue moving when a site stalls. Explicitly service overdue paints and saves so a long sequence of posted messages cannot postpone them indefinitely.

Write the requested session before draining a new launch batch. Keep the six-column session format and group table. Update only changed rows and remove obsolete slots in one transaction. Completed background visits can share the next session transaction. Flush them on a foreground visit, history read, profile change or normal exit. Keep at most 64 queued entries, with a 65,536 UTF-16 code unit limit per queued URL and title pair. A failed batch rolls back. Retry the session independently so a history error cannot prevent saving the tabs.

The save timer targets 250 ms from the first change. A crash or failed write can still lose recent background visits and uncommitted session changes. Timer delivery depends on the message loop. Clearing history drops queued visits only after the delete succeeds.

## Native drawing and filtering

Render native controls into a reusable Windows Imaging Component bitmap. Copy the damaged scan lines to the window and keep the direct DC renderer available when the bitmap cannot be created. This trades a window-sized buffer for less repeated drawing work. Verify off-center partial paints and resizing at multiple display scales.

Keep history search text in UTF-8 for Blood. Preserve exact, prefix, title and URL ordering with stable buckets. Convert a caption back to UTF-16 when displaying or selecting it. Test non-ASCII results and selection before the next paint.

See the [comparison protocol](../../benchmarks/README.md) and [measurements](../performance.md) for elapsed times, resource costs and limitations.
