"""Real link and attachment tests on a private Windows desktop."""
import ctypes
import sqlite3
import time
import unittest

import win32con
import win32gui
import win32process

from desktop import Browser, click, ready, text, until, user, wait_title, workload
from compare import Handler, ROOT, WORK

SUGGESTED = "blood-test-source.txt"
PAYLOAD = b"Blood Browser local attachment test\r\nSecond line.\r\n"


class AttachmentHandler(Handler):
    def do_GET(self):
        if self.path != f"/{self.server.key}/payload":
            return super().do_GET()
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Disposition", f'attachment; filename="{SUGGESTED}"')
        self.send_header("Content-Length", str(len(PAYLOAD)))
        self.end_headers()
        self.wfile.write(PAYLOAD)


def descendants(app, parent, kind):
    found = []

    def collect(hwnd, _):
        if (win32gui.GetClassName(hwnd) == kind and win32gui.IsWindowVisible(hwnd)
                and win32process.GetWindowThreadProcessId(hwnd)[1] == app.pid):
            found.append(hwnd)
        return True

    win32gui.EnumChildWindows(parent, collect, None)
    return found


def click_link(app, middle=False):
    # The sole link covers the document. Send a mouse gesture to the content
    # widget without moving the user's cursor or changing the active desktop.
    (widget,) = until(lambda: descendants(app, app.window, "Chrome_WidgetWin_1"))
    _, _, width, height = win32gui.GetClientRect(widget)
    point = (width // 2) | ((height // 2) << 16)
    down = win32con.WM_MBUTTONDOWN if middle else win32con.WM_LBUTTONDOWN
    up = win32con.WM_MBUTTONUP if middle else win32con.WM_LBUTTONUP
    button = win32con.MK_MBUTTON if middle else win32con.MK_LBUTTON
    for message, state in ((win32con.WM_MOUSEMOVE, 0), (down, button), (up, 0)):
        win32gui.PostMessage(widget, message, state, point)


def link_page(title, attributes):
    return (f'<!doctype html><a {attributes} style="position:fixed;inset:0">Open</a>'
            f'<script>requestAnimationFrame(() => requestAnimationFrame(() => '
            f'document.title = "{title}"))</script>').encode()


def save_dialog(app):
    for handle in app.desktop.EnumDesktopWindows():
        if (win32process.GetWindowThreadProcessId(handle)[1] == app.pid
                and win32gui.GetClassName(handle) == "#32770"
                and win32gui.GetParent(handle) == app.window and win32gui.IsWindowVisible(handle)):
            return int(handle)


def edit_value(hwnd):
    buf = ctypes.create_unicode_buffer(4096)
    user.SendMessageW(hwnd, win32con.WM_GETTEXT, len(buf), ctypes.byref(buf))
    return buf.value


def completed_file(path):
    # Chromium can briefly hold the renamed file open after writing its bytes.
    try:
        if path.stat().st_size == len(PAYLOAD):
            return path.read_bytes()
    except (FileNotFoundError, PermissionError):
        return None


class DownloadTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not WORK.resolve().is_relative_to(ROOT / ".scratch"):
            raise RuntimeError("Tests require project-local profiles.")

    def test_background_link_appears_in_sidebar_without_resizing(self):
        with workload(2) as (folder, pages):
            pages.pages[f"/{pages.key}/0"] = link_page("Local source", 'href="1"')
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                wait_title(app, "Local source")
                click_link(app, middle=True)
                until(lambda: 1 in pages.ready, message="Background page never loaded")
                wait_title(app, "Local source")
                click(app, 75, 193)
                wait_title(app, "Workspace 1")
                self.assertEqual(text(app), pages.urls[1])
                app.close()

    def test_target_blank_preserves_opener_and_creates_exactly_one_tab(self):
        with workload(2) as (folder, pages):
            pages.pages[f"/{pages.key}/0"] = link_page("Local source", 'href="1" target="_blank"')
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                wait_title(app, "Local source")
                click_link(app)
                wait_title(app, "Workspace 1")
                self.assertEqual(text(app), pages.urls[1])
                for index in (0, 1, 0):
                    app.next_tab()
                    wait_title(app, "Workspace 1" if index else "Local source")
                    self.assertEqual(text(app), pages.urls[index])
                app.close()

    def test_cancelled_direct_download_does_not_create_a_history_entry(self):
        with workload(1) as (folder, pages):
            pages.RequestHandlerClass = AttachmentHandler
            attachment = pages.urls[0].rsplit("/", 1)[0] + "/payload"
            with Browser("Blood", folder, [attachment]) as app:
                ready(app)
                dlg = until(lambda: save_dialog(app), message="Missing download prompt")
                time.sleep(.35)
                button = win32gui.GetDlgItem(dlg, win32con.IDCANCEL)
                win32gui.PostMessage(button, win32con.BM_CLICK, 0, 0)
                until(lambda: not win32gui.IsWindow(dlg))
                time.sleep(.35)
                app.close()
            db = sqlite3.connect(folder / "browser.sqlite3")
            try:
                self.assertEqual(db.execute("SELECT url FROM history").fetchall(), [])
                self.assertNotIn((attachment,), db.execute("SELECT url FROM session").fetchall())
            finally:
                db.close()

    def test_attachment_save_as_uses_explicit_destination_and_preserves_bytes(self):
        with workload(1) as (folder, pages):
            pages.RequestHandlerClass = AttachmentHandler
            pages.pages[f"/{pages.key}/0"] = link_page("Local attachment", 'href="payload"')
            self.assertTrue(folder.resolve().is_relative_to(ROOT / ".scratch"))
            destination = folder.resolve() / "checked-attachment.txt"
            self.assertNotIn("%", str(destination))
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Local attachment")
                click_link(app)
                dialog = until(lambda: save_dialog(app), message="No owned Save As dialog")
                # Windows may replace the edit control during initial folder navigation.
                time.sleep(.35)
                field = until(lambda: next((h for h in descendants(app, dialog, "Edit")
                                            if edit_value(h) == SUGGESTED), None),
                              message="Missing suggested filename")
                win32gui.SendMessage(field, win32con.WM_SETTEXT, 0, str(destination))
                button = win32gui.GetDlgItem(dialog, win32con.IDOK)
                self.assertEqual(save_dialog(app), dialog)
                self.assertIn(button, descendants(app, dialog, "Button"))
                self.assertIn(field, descendants(app, dialog, "Edit"))
                self.assertEqual(edit_value(field), str(destination))
                self.assertEqual(destination.resolve(), destination)
                self.assertFalse(destination.exists())
                win32gui.PostMessage(button, win32con.BM_CLICK, 0, 0)
                data = until(lambda: completed_file(destination),
                             message="No complete attachment in the isolated profile")
                self.assertEqual(data, PAYLOAD)
                wait_title(app, "Local attachment")
                self.assertEqual(text(app), pages.urls[0])
                # The final CEF progress callback can follow the rename. Allow
                # it to finish before testing a clean exit without a warning.
                time.sleep(.6)
                app.close()


if __name__ == "__main__":
    unittest.main()
