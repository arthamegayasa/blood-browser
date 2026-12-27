"""Guard user state across startup, split view and whole-window close."""
from contextlib import closing
import os
import sqlite3
import subprocess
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
                click(app, 75, h - 143)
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

    def test_split_view_shows_a_second_real_document(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                self.assertEqual(pages.wait_frame(app.start)[0], 0)
                full = pages.sizes[0][0]
                w, _ = size(app)
                start = time.perf_counter()
                click(app, w-192, 28)
                self.assertEqual(pages.wait_frame(start, previous=0)[0], 1)
                time.sleep(.25)
                # Both Chromium widgets must match the new pane widths. A
                # clipped child window can otherwise signal visible at full width.
                for i in (0, 1):
                    self.assertAlmostEqual(pages.sizes[i][0], full / 2, delta=4)
                self.assertTrue(title(app).startswith("Workspace 0"))
                click(app, w-192, 28)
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
