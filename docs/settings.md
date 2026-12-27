# Blood Browser settings

Open **Settings** with **Ctrl+,**, the gear at the bottom of the sidebar or the three-dot menu. Settings temporarily covers the current page and both panes of a split. The same documents return when you close it.

![Appearance settings with tab placement, sidebar, favorites and theme controls](images/settings.png)

[Tabs and workspaces](images/workspace.png) · [Privacy and sites](images/privacy.png) · [Performance](images/performance.png)

**Find a setting.** Press Ctrl+F and type part of a label, description, category or choice. For example, search for `Vertical`, `sleep` or `Bahasa Indonesia`. An exact label comes first, followed by partial labels and other matches. For example, “Tracker filter” selects the privacy control and “Tracker filter button” changes toolbar visibility. Press Esc once to clear your search and again to return to browsing. The back arrow and Alt+Left return immediately.

**Change a value.** Click a switch, menu, theme or color. For keyboard use, press Down to enter the results, use Up and Down to navigate and Left or Right to step through values. Enter or Space opens the selected control. Tab and Shift+Tab cycle between the search field, results and categories. Use Page Up, Page Down, Home and End in a list. Drag the scrollbar to move through longer lists.

Blood saves changes in the current profile. A failed save leaves the previous values in place. Text editors have Save and Cancel buttons. The ten sections below cover the 62 saved preferences and seven actions in [the settings catalog](../native/catalog.cpp).

## Appearance

- **Theme** follows Windows by default. Choose Light or Dark to fix it. **Accent color** offers Rose, Amber, Jade, Ocean, Iris and Slate. The accent also colors the Hills background.
- **Tab position** starts at Vertical. Horizontal mode is available by choice. Press Ctrl+Shift+, to switch. A saved horizontal layout from 0.1 stays horizontal.
- **Compact sidebar** keeps a vertical row of icons. Use Ctrl+Alt+B or the top-left toggle. At widths below 810 logical pixels the sidebar automatically contracts. Expand it temporarily to read labels. Widening the window restores the wide-window preference.
- **Sidebar width** starts at 240 logical pixels. Pick a size or drag the inside edge between 184 and 400. The window may temporarily limit the width to protect page space. **Tab density** offers Comfortable, Compact and Roomy.
- **Favorites bar** shows bookmarks below the address bar. Choose Never, Always or New tab only. Save a page with Ctrl+D. The arrow at the end opens all bookmarks.
- **Home**, **Bookmark**, **Tracker filter**, **Split view**, **Downloads**, **History** and **Performance** buttons are individually configurable. Bookmark, Tracker filter and Split view start visible. Blood hides optional buttons when the address field needs space. Hiding the shield does not change filtering.

## Tabs & workspaces

- The **Pinned tab tray** shows workspace pins above the workspace name. Overflow pins join the list. In compact and horizontal layouts all pins stay in the list. Right-click to pin or unpin, drag to reorder and middle-click to close. Pins precede ordinary tabs.
- **New tab position** places tabs at the end by default. Choose After active tab to keep the next tab next to the current one. If you insert into a group, the new tab joins it. **After closing a tab** chooses the next or previous neighbor. **Confirm closing multiple tabs** adds a window-close prompt.
- **Split view direction** offers side-by-side columns and stacked rows. Open two pages in one workspace, then press Ctrl+\\ or right-click a tab and choose **Split view with this tab**. Choose a **Split ratio** or drag the divider between 25% and 75%. Press Ctrl+\\ again to leave split view.
- **Workspace 1, 2 and 3 names** initially read Personal, Focus and Research. Use distinct names up to 32 characters. A blank name restores its default. The workspace menu switches workspaces or moves the active tab. The command palette accepts the workspace name. A moved tab goes to the end of the new workspace’s pinned or regular tabs and leaves its group behind. All workspaces share site data, settings, history and bookmarks.

**Organize a reading list.** Right-click a tab and choose **New group**. Drag related tabs onto the heading or choose a group in the tab menu. Click the heading to fold or expand it. Right-click a member to rename the group or remove the member. Groups belong to one workspace. Pinning a member removes it from its group. The expanded vertical layout shows group headings. Search can still find grouped tabs in compact or horizontal layouts.

## Home & startup

- **When Blood starts** defaults to Continue session. A restart restores up to 500 entries and loads the selected page first. Switching from Continue session to New tab or Home page asks for confirmation before clearing the saved tabs, pins and groups. Cancel keeps your session and startup setting. Confirming leaves current tabs open and turns off session saving. Set a valid **Home page** before selecting it for startup. An explicit launch URL takes precedence over opening Home. Use Alt+Home to go there.
- Choose Plain, Waves or Hills under **New tab background**. **Clock** offers 24-hour, 12-hour or Hidden. **Show date** is independent.
- **Show site shortcuts** and **Site shortcut labels** control the six new-tab links. Edit each address here or right-click its icon. Use an HTTP or HTTPS address without embedded credentials. A blank address restores the corresponding default of Google, YouTube, GitHub, Wikipedia, PubMed or Scholar. The links are independent of bookmarks and pins.

## Search

- Choose DuckDuckGo, Google, Bing, PubMed, Google Scholar or Wikipedia for the address bar and the new-tab search field.
- **Address bar suggestions** offers up to seven local matches. Choose whether to include history, bookmarks and tabs across workspaces. These three source switches also apply to the command palette. Explicit history, bookmarks and tab search remain available. The address dropdown checks up to 500 recent entries per saved source. It sends no partial queries to providers. Use arrows and Enter to accept a match, or Enter with nothing selected to open the typed input.
- **Search shortcuts** recognizes `!p`, `!s`, `!w`, `!d`, `!g` and `!b` for the providers in the [daily-use guide](../README.md#daily-use). DOI and PMID links work independently of this switch. Prefix text with `?` to search literally.

## Privacy & sites

- **Save browsing history** records visits in local SQLite storage. Turning it off retains existing history. Session saving, bookmarks, cookies and previously recorded suggestions have independent controls.
- **Tracker filter** starts off. The [Blood policy](../core/privacy.blood) covers a limited list of third-party requests. Enabling it can affect some sites.
- **Camera** and **Microphone** each offer Ask every time or Block. Only the active main page on verified HTTPS can prompt. A request for both devices requires both policies to allow a prompt. Changes apply to new requests. Close a capturing tab to end its access. Screen capture remains denied.
- **Load website images** and **JavaScript** start on and apply to new tabs. Sites may rely on both.
- **Clear browsing history**, **Clear cookies** and **Clear cached files** each require separate confirmation. History cleanup also clears the recently closed list. Cookie cleanup may sign you out. Cache cleanup targets the HTTP cache. Open tabs, bookmarks, downloaded files and other site storage survive these operations.

## Performance

- **Sleep inactive tabs** offers Off, Balanced, one minute, 15 minutes, 30 minutes and one hour. Balanced normally waits five minutes and shortens this to one minute once system memory load reaches 85%. Sleeping retains document state. Visible panes, pins, pending loads, downloads, media and uncertain media checks are protected.
- **Keep sites awake** accepts comma-separated host names such as `music.example.org, calls.example.org`. Exceptions include subdomains and apply to manual sleep. Omit protocols, paths and ports.
- **Prepare a blank renderer** lets Blood prepare a single empty web view for pending restored tabs under low memory pressure. This does not fetch waiting pages. The one-minute policy suppresses preparation.
- **Mark sleeping tabs** controls the dimmed label and sleep icon. **Tab activity** opens the performance panel to inspect, sleep or wake eligible pages. Waking sleeping documents leaves deferred pages unloaded.
- **Load waiting tabs** appears in Tab activity and the command menu when this workspace has saved pages still waiting to load. Use **Ctrl+Shift+P** with the default shortcuts and type `Load waiting tabs`. This starts real network requests in the background. It leaves the current selection in place, excludes other workspaces and does not wake sleeping pages. To keep a page offline, leave it deferred until you are ready to visit it.

## Downloads

Use **Download folder** to select a local directory. **Ask where to save** starts on. Turning it off requires a valid folder. Automatic saving is restricted to [recognized document and media extensions](../native/download_policy.cpp). Other types, invalid names, unavailable folders and folders that now point to a different destination still require a prompt. Automatic saves add a numeric suffix when a destination already exists. Blood never runs an attachment automatically.

**Open downloads when starting** shows the transfer panel for a new download. Use Ctrl+J at any time. A running item can be cancelled. A completed item opens its containing folder. The list covers the current session.

## Accessibility

- **Default page zoom** ranges from 67% to 200%. Ctrl+0 returns a site to that value. Explicit site zoom can override the default.
- **Default font size** ranges from 12 to 24 px. **Minimum font size** ranges from 10 to 20 px or None. Test changes in a new tab. Site styles may override default sizes.
- **Preferred web language** requests US English, Bahasa Indonesia or UK English after restart. A website can choose its own language. The browser interface is in English.
- **Interface scale** offers 90%, 100%, 110% and 125%, independent of page zoom. **Reduce motion** follows Windows or can be turned on or off. It changes the browser's progress indicator and does not control web animations.

## Shortcuts

**Keyboard preset** changes these bindings. **Keyboard shortcuts** opens the current guide.

| Action | Edge preset | Blood preset |
| --- | --- | --- |
| Address bar | Ctrl+L, Alt+D, F4, Ctrl+E or Ctrl+K | Ctrl+L, Alt+D or F4 |
| Find a tab | Ctrl+Shift+A | Ctrl+E or Ctrl+Shift+A |
| Commands | Ctrl+Shift+P | Ctrl+K or Ctrl+Shift+P |
| Bookmarks | Ctrl+Shift+O | Ctrl+B or Ctrl+Shift+O |
| Favorites bar | Ctrl+Shift+B or Ctrl+Alt+F | Ctrl+Alt+F |
| Switch tab position | Ctrl+Shift+, | Ctrl+Shift+B or Ctrl+Shift+, |

The Edge preset covers these common shortcuts. It has no connection to Microsoft Edge profiles or accounts.

## Reset settings

**Reset appearance** restores the theme, accent, sidebar, tab layout, density, favorites bar and toolbar choices. **Reset all preferences** also resets workspace names, shortcuts, startup, search, site policies, download choices and accessibility settings. Both require confirmation. Neither deletes open tabs, bookmarks, history, downloaded files or site data.

Upgrading from 0.1 preserves your existing layout, pins and saved pages. Version 0.1 cannot save group names. Opening a newer profile in 0.1 and saving a session loses those names. Use a separate test profile for older builds.
