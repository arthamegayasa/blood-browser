"""Guard user state across startup, split view and whole-window close."""
import time
import unittest

import win32con
import win32gui

from desktop import Browser, click, ready, text, title, until, user, wait_title, workload
from downloads import click_link, save_dialog


def size(app):
    _, _, width, height = win32gui.GetClientRect(app.window)
    scale = user.GetDpiForWindow(int(app.window)) / 96
    return width / scale, height / scale


class SessionTests(unittest.TestCase):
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
                w, _ = size(app)
                start = time.perf_counter()
                click(app, w-192, 28)
                self.assertEqual(pages.wait_frame(start)[0], 1)
                time.sleep(.25)
                click(app, w-192, 28)
                time.sleep(.2)
                active = 0 if title(app).startswith("Workspace 0") else 1
                start = time.perf_counter()
                app.next_tab()
                self.assertEqual(pages.wait_frame(start)[0], 1-active)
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
                import win32event
                import win32process
                self.assertEqual(win32event.WaitForSingleObject(app.process, 5000), win32event.WAIT_OBJECT_0)
                self.assertEqual(win32process.GetExitCodeProcess(app.process), 0)


if __name__ == "__main__":
    unittest.main()
