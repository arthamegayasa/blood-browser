"""Guard user state across startup, split view and whole-window close."""
from contextlib import closing
import os
import sqlite3
import subprocess
import threading
import time
import unittest

import win32event
import win32job
import win32process
import win32service

import win32con
import win32gui

from desktop import Browser, click, enter, ready, text, title, until, user, wait_title, workload
from downloads import click_link, save_dialog
from shortcuts import shortcut


def focused_control(app):
    """Read only the test window's input queue on its isolated desktop."""
    from concurrent.futures import ThreadPoolExecutor
    import ctypes
    from ctypes.wintypes import DWORD, HWND, RECT

    class Info(ctypes.Structure):
        _fields_ = [("size", DWORD), ("flags", DWORD), ("active", HWND), ("focus", HWND),
                    ("capture", HWND), ("menu", HWND), ("move", HWND), ("caret", HWND), ("rect", RECT)]

    def read():
        app.desktop.SetThreadDesktop()
        thread, pid = win32process.GetWindowThreadProcessId(app.window)
        if not thread or pid != app.pid:
            raise AssertionError("Expected the test browser window")
        info = Info()
        info.size = ctypes.sizeof(info)
        if not user.GetGUIThreadInfo(thread, ctypes.byref(info)):
            raise ctypes.WinError(ctypes.get_last_error())
        return info.focus

    with ThreadPoolExecutor(max_workers=1) as pool:
        return pool.submit(read).result()


def size(app):
    _, _, width, height = win32gui.GetClientRect(app.window)
    scale = user.GetDpiForWindow(int(app.window)) / 96
    return width / scale, height / scale


def second_launch(app, urls):
    """Start the same profile on the initial private desktop, in its job."""
    command = Browser("Blood", app.folder, urls).command()
    startup = win32process.STARTUPINFO()
    startup.lpDesktop = win32service.GetUserObjectInformation(app.desktop, win32con.UOI_NAME)
    env = os.environ.copy()
    env.update({key: str(app.folder / "temp") for key in ("TEMP", "TMP", "TMPDIR")})
    process, thread, _, _ = win32process.CreateProcess(
        command[0], subprocess.list2cmdline(command), None, None, False,
        win32con.CREATE_SUSPENDED, env, str(app.folder), startup)
    try:
        try:
            win32job.AssignProcessToJobObject(app.job, process)
            win32process.ResumeThread(thread)
        except Exception:
            win32process.TerminateProcess(process, 1)
            raise
        if win32event.WaitForSingleObject(process, 8000) != win32event.WAIT_OBJECT_0:
            raise AssertionError("Same-profile relaunch did not hand off its URLs")
    finally:
        thread.Close()
        process.Close()


class SessionTests(unittest.TestCase):
    def test_first_navigation_preserves_early_address_input(self):
        from compare import Handler
        from native_controls import first_window

        release = threading.Event()

        class SlowPage(Handler):
            def do_GET(self):
                if self.path in self.server.pages:
                    release.wait(10)
                super().do_GET()

        with workload(1, handler=SlowPage) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                first_window(app)
                try:
                    shortcut(app, "L")
                    address = win32gui.GetDlgItem(app.window, 10)
                    until(lambda: focused_control(app) == address)
                    draft = "unsubmitted address text"
                    win32gui.SendMessage(address, win32con.WM_SETTEXT, 0, draft)
                    self.assertEqual(text(app), draft)
                    self.assertFalse(pages.ready)
                finally:
                    release.set()
                self.assertEqual(pages.wait_frame(app.start)[0], 0)
                self.assertEqual(focused_control(app), address)
                self.assertEqual(text(app), draft)
                self.assertEqual(pages.requests, (0,))
                app.close()

    def test_waiting_subframes_do_not_block_other_requested_pages(self):
        # Each document has its own origin. Only the subframes share the
        # deliberately slow server, so no socket limit blocks the last tab.
        # Exceed the maximum 24 simultaneous background navigations.
        with workload(26, sites=26) as (folder, pages):
            release = threading.Event()
            waiting = threading.Event()
            original = pages.signal

            def signal(path):
                if path == "/waiting":
                    waiting.set()
                    release.wait(30)
                else:
                    original(path)

            pages.signal = signal
            frame = f'<iframe src="http://127.0.0.1:{pages.server_port}/waiting"></iframe>'
            for slot in range(1, 25):
                pages.pages[f"/{pages.key}/{slot}"] += frame.encode()
            with Browser("Blood", folder, pages.urls) as app:
                try:
                    ready(app)
                    self.assertEqual(pages.wait_frame(app.start)[0], 0)
                    self.assertTrue(waiting.wait(4), "Missing slow iframe")
                    until(lambda: 25 in pages.ready,
                          message="Later URL waited for unrelated frames")
                    self.assertEqual(set(pages.ready), {0, 25})
                    self.assertEqual({i for i, _ in pages.frames}, {0})
                finally:
                    release.set()
                pages.wait_all()
                self.assertEqual(text(app), pages.urls[0])
                app.close()

    def test_history_ranks_unicode_matches_stably_after_refiltering(self):
        with workload(5) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                app.close()
            # Newer substring and prefix matches must rank below the two
            # exact matches. The most recent exact match wins their tie.
            titles = ["稿件 🧠", "稿件 🧠", "稿件 🧠 notes", "My 稿件 🧠", "Other"]
            with closing(sqlite3.connect(folder / "browser.sqlite3")) as db, db:
                db.executemany("INSERT INTO history(url,title) VALUES(?,?)", zip(pages.urls, titles))
            with Browser("Blood", folder, []) as app:
                ready(app)
                shortcut(app, "H")
                field = win32gui.GetDlgItem(app.window, 12)
                until(lambda: win32gui.IsWindowVisible(field))
                for term in ("Other", "", "no matches", "稿件"):
                    win32gui.SendMessage(field, win32con.WM_SETTEXT, 0, term)
                    win32gui.SendMessage(app.window, win32con.WM_PAINT, 0, 0)
                self.assertFalse(pages.ready)
                self.assertFalse(pages.requests)
                before = time.perf_counter()
                enter(app, 12, titles[0])
                self.assertEqual(pages.wait_frame(before)[0], 1)
                self.assertEqual(text(app), pages.urls[1])
                self.assertEqual(set(pages.ready), {1})
                app.close()

    def test_launch_session_is_durable_before_background_requests(self):
        with workload(5) as (folder, pages):
            snapshots = []

            class ObservedPages(dict):
                def get(self, path, default=None):
                    if path == f"/{pages.key}/1":
                        with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                            snapshots.append(db.execute("SELECT url,active FROM session ORDER BY slot").fetchall())
                    return super().get(path, default)

            pages.pages = ObservedPages(pages.pages)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                self.assertEqual(snapshots, [[(url, i == 0) for i, url in enumerate(pages.urls)]])
                app.close()

    def test_background_visits_reach_disk_without_opening_history(self):
        with workload(12) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                    def visited():
                        return {url for url, in db.execute("SELECT url FROM history")}

                    until(lambda: visited() == set(pages.urls),
                          message="A background visit never reached the profile")
                self.assertEqual(text(app), pages.urls[0])
                app.close()
            with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                self.assertEqual(db.execute("SELECT count(*) FROM history").fetchone()[0], len(pages.urls))

    def test_relaunch_prioritizes_first_url_and_loads_the_whole_batch(self):
        with workload(9) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                second_launch(app, pages.urls)
                pages.wait_all()
                self.assertEqual(text(app), pages.urls[0])
                app.next_tab()
                wait_title(app, "Workspace 1")
                app.close()

    def test_explicit_load_waiting_tabs_stays_in_the_active_workspace(self):
        with workload(5, sites=5) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                app.close()
            with closing(sqlite3.connect(folder / "browser.sqlite3")) as db, db:
                db.execute("DELETE FROM session")
                db.executemany("INSERT INTO session(slot,url,title,pinned,workspace,active) "
                               "VALUES(?,?,?,?,?,?)",
                               ((i, url, f"Page {i}", False, i % 2, i == 2)
                                for i, url in enumerate(pages.urls)))
            with Browser("Blood", folder, []) as app:
                ready(app)
                self.assertEqual(pages.wait_frame(app.start)[0], 2)
                time.sleep(.5)
                self.assertEqual(set(pages.ready), {2})
                self.assertEqual(pages.requests, (2,))
                shortcut(app, "P", shift=True)
                enter(app, 12, "Load waiting tabs")
                until(lambda: {0, 2, 4}.issubset(pages.ready),
                      message="The workspace did not load its deferred tabs")
                self.assertEqual(text(app), pages.urls[2])
                before = time.perf_counter()
                app.next_tab()
                self.assertEqual(pages.wait_frame(before, previous=2)[0], 4)
                app.close()
            self.assertEqual(set(pages.ready), {0, 2, 4})
            self.assertCountEqual(pages.requests, (0, 2, 4))

    def test_loading_waiting_tabs_from_home_keeps_every_document_hidden(self):
        from vertical import command, saved_tabs

        with workload(7) as (folder, pages):
            saved_tabs(folder, ["", *pages.urls])
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "New tab")
                self.assertFalse(pages.ready)
                self.assertFalse(pages.requests)
                command(app, "Load waiting tabs")
                pages.wait_all()
                time.sleep(.25)
                self.assertEqual(pages.sizes, {})
                self.assertEqual(text(app), "")
                search = win32gui.GetDlgItem(app.window, 11)
                self.assertTrue(win32gui.IsWindowVisible(search))
                self.assertEqual(focused_control(app), search)
                before = time.perf_counter()
                app.next_tab()
                self.assertEqual(pages.wait_frame(before)[0], 0)
                self.assertEqual(text(app), pages.urls[0])
                app.close()

    def test_activity_panel_can_start_loading_without_discarding_address_input(self):
        from vertical import command, saved_tabs

        with workload(16, sites=4) as (folder, pages):
            saved_tabs(folder, ["", *pages.urls])
            with Browser("Blood", folder, []) as app:
                ready(app)
                command(app, "Performance")
                win32gui.SendMessage(app.window, win32con.WM_PAINT, 0, 0)
                self.assertFalse(pages.ready)
                self.assertFalse(pages.requests)
                # The fourth row is Load waiting tabs. Keep typing as pages open.
                width, _ = size(app)
                click(app, width - 165, 304)
                shortcut(app, "L")
                address = win32gui.GetDlgItem(app.window, 10)
                until(lambda: focused_control(app) == address, message="Address field lost focus")
                win32gui.SendMessage(address, win32con.WM_SETTEXT, 0, "draft query")
                until(lambda: len(pages.ready) == len(pages.urls), message="Waiting tabs did not load")
                self.assertEqual(focused_control(app), address)
                self.assertEqual(text(app), "draft query")
                self.assertFalse(pages.sizes)
                app.close()

    def test_restore_at_tab_limit_keeps_every_workspace_and_only_loads_the_selection(self):
        with workload(3) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                app.close()

            # A separate URL for all other tabs makes an eager background
            # load observable, even if it happens to share a renderer.
            database = folder / "browser.sqlite3"
            urls = [pages.urls[2] + f"#{i}" for i in range(500)]
            urls[246], urls[499] = pages.urls[:2]
            with closing(sqlite3.connect(database)) as db, db:
                db.execute("DELETE FROM session")
                db.executemany("INSERT INTO session(slot,url,title,pinned,workspace,active) "
                               "VALUES(?,?,?,?,?,?)",
                               ((i, url, f"Research {i}", i < 3, i % 3, i == 246)
                                for i, url in enumerate(urls)))

            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                self.assertEqual(pages.wait_frame(app.start)[0], 0)
                time.sleep(.75)
                self.assertEqual(set(pages.ready), {0})
                shortcut(app, "T")
                shortcut(app, "A", shift=True)
                until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)))
                self.assertEqual(text(app), urls[246])
                enter(app, 12, "Research 499")
                wait_title(app, "Workspace 1")
                self.assertEqual(pages.wait_frame(app.start, previous=0)[0], 1)
                self.assertEqual(text(app), urls[499])
                app.close()
            self.assertEqual(set(pages.ready), {0, 1})

            with closing(sqlite3.connect(database)) as db:
                actual = db.execute("SELECT slot,url,pinned,workspace,active "
                                    "FROM session ORDER BY slot").fetchall()
            self.assertEqual(actual, [(i, url, i < 3, i % 3, i == 499)
                                      for i, url in enumerate(urls)])

    def test_old_bookmarks_remain_searchable(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                app.close()
            db = sqlite3.connect(folder / "browser.sqlite3")
            try:
                with db:
                    db.execute("INSERT INTO bookmarks VALUES (?,?)", (pages.urls[0], "Oldest bookmark"))
                    db.executemany("INSERT INTO bookmarks VALUES (?,?)",
                                   ((pages.urls[0] + f"#{i}", "More recent") for i in range(500)))
            finally:
                db.close()
            with Browser("Blood", folder, []) as app:
                ready(app)
                _, h = size(app)
                click(app, 33, h - 27)
                enter(app, 12, "Oldest bookmark")
                wait_title(app, "Workspace 0")
                self.assertEqual(text(app), pages.urls[0])
                app.close()

    def test_external_url_appends_to_saved_tabs(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, [pages.urls[0]]) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                app.close()
            pages.reset()
            with Browser("Blood", folder, [pages.urls[1]]) as app:
                ready(app)
                wait_title(app, "Workspace 1")
                self.assertEqual(pages.wait_frame(app.start)[0], 1)
                self.assertNotIn(0, pages.ready)
                app.next_tab()
                wait_title(app, "Workspace 0")
                self.assertEqual(text(app), pages.urls[0])
                app.close()

    def test_first_request_for_restored_split_uses_the_visible_pane_size(self):
        from vertical import saved_tabs

        with workload(2) as (folder, pages):
            saved_tabs(folder, pages.urls)
            first_layout = []
            original = pages.signal

            def signal(path):
                if path.startswith("/initial/"):
                    _, _, visibility, width = path.split("/")
                    first_layout.append((visibility, int(width)))
                else:
                    original(path)

            pages.signal = signal
            route = f"/{pages.key}/1"
            pages.pages[route] = pages.pages[route].replace(
                b"<title>", b'<script>fetch("/initial/"+document.visibilityState+"/"+innerWidth)</script><title>')
            with Browser("Blood", folder, []) as app:
                ready(app)
                self.assertEqual(pages.wait_frame(app.start)[0], 0)
                full = pages.sizes[0][0]
                # Allow the optional blank spare to finish before using it.
                time.sleep(.65)
                self.assertEqual(pages.requests, (0,))
                width, _ = size(app)
                click(app, width - 190, 28)
                pages.wait_all()
                until(lambda: first_layout)
                self.assertEqual(first_layout[0][0], "visible")
                self.assertAlmostEqual(first_layout[0][1], full / 2, delta=4)
                self.assertCountEqual(pages.requests, (0, 1))
                app.close()

    def test_split_view_shows_a_second_real_document(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                self.assertEqual(pages.wait_frame(app.start)[0], 0)
                full = pages.sizes[0][0]
                w, _ = size(app)
                start = time.perf_counter()
                click(app, w-190, 28)
                self.assertEqual(pages.wait_frame(start, previous=0)[0], 1)
                time.sleep(.25)
                # Both Chromium widgets must match the new pane widths. A
                # clipped child window can otherwise signal visible at full width.
                for i in (0, 1):
                    self.assertAlmostEqual(pages.sizes[i][0], full / 2, delta=4)
                self.assertTrue(title(app).startswith("Workspace 0"))
                click(app, w-190, 28)
                time.sleep(.2)
                active = 0 if title(app).startswith("Workspace 0") else 1
                start = time.perf_counter()
                app.next_tab()
                self.assertEqual(pages.wait_frame(start, previous=active)[0], 1-active)
                until(lambda: pages.sizes[1-active][0] == full, timeout=2,
                      message="A former split pane kept its narrow viewport")
                app.close()

    def test_cancel_window_close_preserves_unsaved_page(self):
        with workload(1) as (folder, pages):
            pages.pages[f"/{pages.key}/0"] = b"""
              <!doctype html><title>Saved</title>
              <button style="position:fixed;inset:0">Edit</button>
              <script>
              document.querySelector("button").onclick = () => {
                document.title = "Editing";
                window.onbeforeunload = e => { e.preventDefault(); e.returnValue = true; };
              };
              </script>"""
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Saved")
                time.sleep(.2)
                click_link(app)
                wait_title(app, "Editing")
                for choice in (win32con.IDNO, win32con.IDYES):
                    app.send(win32con.WM_CLOSE)
                    dialog = until(lambda: save_dialog(app), timeout=4, message="No unsaved changes prompt")
                    self.assertEqual(win32gui.GetWindowText(dialog), "Leave this page?")
                    button = win32gui.GetDlgItem(dialog, choice)
                    win32gui.PostMessage(button, win32con.BM_CLICK, 0, 0)
                    until(lambda: not win32gui.IsWindow(dialog))
                    if choice == win32con.IDNO:
                        time.sleep(.2)
                        wait_title(app, "Editing")
                        self.assertEqual(text(app), pages.urls[0])
                self.assertEqual(win32event.WaitForSingleObject(app.process, 5000), win32event.WAIT_OBJECT_0)
                self.assertEqual(win32process.GetExitCodeProcess(app.process), 0)


if __name__ == "__main__":
    unittest.main()
