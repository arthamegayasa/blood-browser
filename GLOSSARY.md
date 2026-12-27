# Browser terminology

- **Workspace** groups tabs for switching and cycling. All workspaces share the same profile, cookies and history.
- **Profile** is one directory containing browser metadata and Chromium site data. A separate test profile has no dependency on a user's everyday browser profile.
- **Session** is the last committed list of tabs, URLs, titles, pins, workspace assignments, group names and selected tab. It does not contain page memory, form fields or a copy of the web.
- **Deferred tab** is a restored URL without a live document. Selecting it or explicitly loading waiting tabs in its workspace starts the request.
- **Queued tab** is a requested page waiting for a background navigation slot. The browser starts it automatically when capacity is available.
- **Sleeping tab** keeps its document in memory with the Chromium page lifecycle frozen. Activating the tab resumes that document.
- **Spare renderer** is one blank page available to serve a later navigation. It carries no selected site URL.
- **Visible tab** is a document shown in the main pane or its split companion. Settings hides both documents. Only the active tab controls the address bar.
- **Fresh launch** uses a newly created profile and explicit URLs. An **interactive restore** measures how long it takes to see the first page after restarting with a saved session.
- **Private working set** measures resident private pages across a test process tree. It excludes shared allocations and does not account for all GPU memory.
- **Tab group** is a named collection of unpinned tabs in one **Workspace**. Folding the group hides its rows without unloading its documents.
- **Pinned tab** is a tab kept at the front of its **Workspace**. It can appear in the pinned tray and stays awake once loaded.
- **Compact sidebar** is a vertical strip of tab icons. It keeps the same **Workspace** and does not change the tab position setting.
- **Favorites bar** lists bookmarks below the address bar. Its links are independent of pinned tabs and the six new tab shortcuts.
