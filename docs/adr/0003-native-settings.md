# 3. Keep workspace layout and preferences in the native shell

Accepted 2026-12-27

## Decision

Keep settings, the address dropdown, the sidebar and the new tab page in the native shell. A [typed catalog](../../native/catalog.cpp) defines each preference's stable key, category, control, default and accepted choices. The same catalog drives validation, settings search, display and reset. Sensitive actions have no storage key. A web page has no bridge to this API.

Keep tab position, preferred sidebar width and explicit collapse state separate. In a narrow window, use a compact vertical rail and allow a temporary expansion. A change in geometry must not silently write another layout to the profile. Preserve an explicit horizontal choice when upgrading.

## Reasons

Settings should be available without a renderer or network request. Reuse the same native text inputs, DirectWrite styles and Windows dialogs as the rest of the shell. This keeps web documents out of the preference and download flows. It also means we own keyboard navigation, scrolling and hit testing. Refresh pending paint before acting on a click because a resize, group change or tab reorder can move the controls before Windows processes the next paint message.

The address dropdown is its own nonactivating child window. Showing matches keeps the document viewport stable. Read a bounded set of recent bookmarks and visits once per edit. Rank them locally with the Blood policy. Open the selected tab only when the user accepts the match.

## Persistence and downgrade

- Validate a candidate preferences snapshot before publishing it. Commit linked keys together in one SQLite transaction. Apply the new snapshot only after a successful write. Failed batches leave the old settings in memory and on disk. Reset is a preferences operation, separate from clearing web data. Leaving Continue session requires confirmation. The startup change and session deletion commit together so that a failed cleanup leaves the restore setting intact.
- Keep the six-column session table readable by 0.1. Save optional group names in a separate table using the same transaction. A delete trigger prevents stale group names from attaching to reused slots, including when 0.1 replaces the session. Saving from an old build drops group metadata.
- The Chromium process needs language preferences before initialization. Its early lookup uses a read-only SQLite connection and a small allowlist. The normal profile owner still initializes the schema. Workspaces share the same site data.
- Automatic downloads use an exclusive staging directory on the selected local volume. Publish the file with a no-replace move. Check for collisions at completion. If a move is denied, keep the completed file accessible in the staging directory. Save the canonical folder selected by the user. Check for an exact match both at startup and before staging a file. A changed destination, an unavailable folder or an unknown extension requires a dialog.

## Verification and upgrades

Keep the [native preference tests](../../tests/preference_tests.cpp), [workspace tests](../../tests/vertical.py), [settings checks](../../tests/settings.py) and [runtime checks](../../tests/runtime_preferences.py) together. Exercise real windows, relaunches, changes to site zoom and the observed effects of cookie and HTTP cache cleanup when upgrading CEF. Pass a live completion callback to HTTP cache cleanup. The pinned runtime stopped responding with a null callback, despite the optional annotation in its public header.

CEF font and zoom behavior depends on Chromium preference names. The root storage partition's default and the per-host overrides have different lifetimes. Default zoom changes must preserve explicit user overrides. Check both an increased default and a return to 100% across restarts.
