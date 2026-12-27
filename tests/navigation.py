"""Exercise the address bar, site information and HTTP navigation through Win32."""
import threading
import time
import unittest
from urllib.parse import urlsplit

import win32con
import win32gui

from desktop import Browser, click, enter, ready, text, title, until, user, wait_title, workload
from downloads import descendants, edit_value, save_dialog


class NavigationTests(unittest.TestCase):
    def test_site_information_matches_the_foreground_http_origin(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_frame(app.start)
                wait_title(app, "Workspace 0")
                scale = user.GetDpiForWindow(int(app.window)) / 96
                point = round(363 * scale) | (round(28 * scale) << 16)
                win32gui.PostMessage(app.window, win32con.WM_LBUTTONUP, 0, point)
                dlg = until(lambda: save_dialog(app), message="No site information dialog")
                self.assertEqual(win32gui.GetWindowText(dlg), "Site information")
                message = " ".join(edit_value(h) for h in descendants(app, dlg, "Static"))
                self.assertIn("http://" + urlsplit(pages.urls[0]).netloc + "/", message)
                self.assertNotIn("reports a verified HTTPS connection", message)
                (button,) = descendants(app, dlg, "Button")
                win32gui.PostMessage(button, win32con.BM_CLICK, 0, 0)
                until(lambda: not win32gui.IsWindow(dlg))
                app.close()

    def test_background_frame_does_not_turn_the_reload_button_into_stop(self):
        with workload(1) as (folder, pages):
            pending, release, reloaded = threading.Event(), threading.Event(), threading.Event()
            original = pages.signal

            def signal(path):
                if path == "/slow-frame":
                    pending.set()
                    release.wait(6)
                else:
                    if pending.is_set() and path.startswith(f"/{pages.key}/0/ready?"):
                        reloaded.set()
                    original(path)

            pages.signal = signal
            pages.pages[f"/{pages.key}/0"] += b"""
              <script>
              addEventListener("load", () => setTimeout(() => {
                const frame = document.createElement("iframe");
                frame.src = "/slow-frame";
                document.body.append(frame);
              }, 300));
              </script>"""
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_frame(app.start)
                try:
                    self.assertTrue(pending.wait(4), "Missing frame request")
                    time.sleep(.15)
                    click(app, 320, 28)
                    self.assertTrue(reloaded.wait(3), "Reload only stopped the iframe")
                finally:
                    release.set()
                app.close()

    def test_stop_can_cancel_a_main_document_before_commit(self):
        with workload(2) as (folder, pages):
            pending, release = threading.Event(), threading.Event()
            target = f"/{pages.key}/1"

            class DelayedResponse(dict):
                def get(self, path, default=None):
                    if path == target:
                        pending.set()
                        release.wait(6)
                    return super().get(path, default)

            pages.pages = DelayedResponse(pages.pages)
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                pages.wait_frame(app.start)
                try:
                    enter(app, 10, pages.urls[1])
                    self.assertTrue(pending.wait(4), "Missing top-level request")
                    time.sleep(.15)
                    click(app, 320, 28)
                    time.sleep(.15)
                finally:
                    release.set()
                time.sleep(.35)
                self.assertEqual(set(pages.ready), {0})
                wait_title(app, "Workspace 0")
                enter(app, 10, pages.urls[1])
                wait_title(app, "Workspace 1")
                app.close()

    def test_unsafe_input_does_not_replace_the_page_or_reach_the_server(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                pages.wait_frame(app.start)
                wait_title(app, "Workspace 0")
                for raw in ("javascript:void(0)", "file:///unused", "data:text/plain,unused",
                            pages.urls[1].replace("http://", "http://test:test@")):
                    enter(app, 10, raw)
                    time.sleep(.15)
                    self.assertEqual(set(pages.ready), {0})
                    self.assertTrue(title(app).startswith("Workspace 0"))
                enter(app, 10, pages.urls[1])
                wait_title(app, "Workspace 1")
                click(app, 252, 28)
                wait_title(app, "Workspace 0")
                self.assertEqual(text(app), pages.urls[0])
                click(app, 286, 28)
                wait_title(app, "Workspace 1")
                self.assertEqual(text(app), pages.urls[1])
                app.close()


if __name__ == "__main__":
    unittest.main()
