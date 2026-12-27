"""Load saved settings into isolated profiles and observe the actual Windows browser."""
from contextlib import closing
import sqlite3
import threading
import time
import unittest

import win32con
import win32gui

from desktop import Browser, click, enter, ready, text, title, until, user, wait_title, workload
from compare import Handler, WORK
from downloads import (AttachmentHandler, PAYLOAD, SUGGESTED, click_link, descendants,
                       edit_value, link_page, save_dialog)
from lifecycle import lifecycle_page, observe_freeze
from shortcuts import shortcut


def seed(folder, **preferences):
    """Prepare only the settings fixture. Assertions use what a user or a site can observe."""
    if folder.resolve().parent != WORK.resolve() or folder.is_junction():
        raise ValueError("Expected an isolated browser profile")
    with closing(sqlite3.connect(folder / "browser.sqlite3")) as db, db:
        db.execute("CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY NOT NULL, value TEXT NOT NULL)")
        db.executemany("INSERT OR REPLACE INTO settings VALUES (?, ?)", preferences.items())


def cancel_save(app):
    dialog = until(lambda: save_dialog(app), message="Missing fallback Save As dialog")
    until(lambda: any(edit_value(f) for f in descendants(app, dialog, "Edit")),
          message="No suggested filename in the Save As dialog")
    win32gui.PostMessage(win32gui.GetDlgItem(dialog, win32con.IDCANCEL), win32con.BM_CLICK, 0, 0)
    until(lambda: not win32gui.IsWindow(dialog))
    time.sleep(.4)  # Wait for the asynchronous cancellation callback.


class PausedDownload(Handler):
    """Keep the response open while the user changes files or cancels the transfer."""

    # Exceed the network buffer so the browser starts before the final byte.
    data = PAYLOAD * 20_000

    def do_GET(self):
        if self.path != f"/{self.server.key}/payload":
            return super().do_GET()
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Disposition", f'attachment; filename="{SUGGESTED}"')
        self.send_header("Content-Length", str(len(self.data)))
        self.end_headers()
        self.wfile.write(self.data[:-1])
        self.server.release.wait(20)
        self.wfile.write(self.data[-1:])


class RuntimePreferences(unittest.TestCase):
    def test_site_exception_survives_manual_sleep(self):
        with workload(3, sites=3) as (folder, pages):
            seed(folder, keepAwake="127.0.0.2", edgeKeys=0)
            for index, label in enumerate(("Active", "Protected", "Inactive")):
                pages.pages[f"/{pages.key}/{index}"] = lifecycle_page(label)
            frozen = observe_freeze(pages, 2)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Active 0/0")
                shortcut(app, "K")
                field = win32gui.GetDlgItem(app.window, 12)
                until(lambda: win32gui.IsWindowVisible(field))
                enter(app, 12, "Performance")
                until(lambda: not win32gui.IsWindowVisible(field))
                scale = user.GetDpiForWindow(int(app.window)) / 96
                width = win32gui.GetClientRect(app.window)[2] / scale
                win32gui.UpdateWindow(app.window)
                click(app, width - 155, 195)
                self.assertTrue(frozen.wait(8), "Inactive page did not freeze")
                app.next_tab()
                wait_title(app, "Protected 0/0")
                app.next_tab()
                wait_title(app, "Inactive 1/1")
                app.close()

    def test_restart_sends_the_preferred_web_language(self):
        class LanguagePage(Handler):
            def do_GET(self):
                if self.path in self.server.pages:
                    self.server.requested_language = self.headers.get("Accept-Language", "")
                super().do_GET()

        with workload(1) as (folder, pages):
            pages.RequestHandlerClass = LanguagePage
            for choice, expected in ((1, "id"), (2, "en-gb")):
                seed(folder, language=choice, restore=0)
                with Browser("Blood", folder, pages.urls) as app:
                    ready(app)
                    wait_title(app, "Workspace 0")
                    self.assertTrue(pages.requested_language.lower().startswith(expected),
                                    pages.requested_language)
                    app.close()

    def test_auto_download_uses_configured_folder_without_overwriting(self):
        from settings import answer, dialog, leave_settings, select, settings

        with workload(1) as (folder, pages):
            destination = folder / "Saved articles"
            destination.mkdir()
            original = destination / SUGGESTED
            original.write_bytes(b"Existing notes")
            # Select a real folder, then reopen the same profile to download.
            with Browser("Blood", folder, []) as app:
                ready(app)
                settings(app)
                select(app, "Download folder", win32con.VK_RETURN)
                picker = dialog(app, "Download folder")
                (path,) = until(lambda: descendants(app, picker, "Edit"))
                win32gui.SendMessage(path, win32con.WM_SETTEXT, 0, str(destination))
                self.assertEqual(edit_value(path), str(destination))
                answer(picker, win32con.IDOK)
                select(app, "Ask where to save")
                select(app, "Open downloads when starting")
                leave_settings(app)
                app.close()
            pages.RequestHandlerClass = PausedDownload
            pages.release = threading.Event()
            pages.pages[f"/{pages.key}/0"] = link_page("Download test", 'href="payload"')
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Download test")
                click_link(app)
                late = original.with_stem(original.stem + " (1)")
                try:
                    until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)),
                          message="The Downloads panel did not open when the transfer started")
                    # The destination was free at the start, but now another
                    # program has used the first available suffix.
                    with late.open("xb") as file:
                        file.write(b"Concurrent edit")
                finally:
                    pages.release.set()
                saved = original.with_stem(original.stem + " (2)")

                def contents():
                    try:
                        return saved.read_bytes()
                    except (FileNotFoundError, PermissionError):
                        return None

                self.assertEqual(until(contents, message="No uniquely named attachment"), PausedDownload.data)
                self.assertEqual(original.read_bytes(), b"Existing notes")
                self.assertEqual(late.read_bytes(), b"Concurrent edit")
                self.assertEqual(set(destination.iterdir()), {original, late, saved})
                self.assertTrue(win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)))
                self.assertFalse(save_dialog(app))
                app.close()

    def test_cancelling_an_auto_download_leaves_no_files_or_directories(self):
        with workload(1) as (folder, pages):
            destination = folder / "Saved articles"
            destination.mkdir()
            seed(folder, downloadFolder=str(destination), askDownload=0, showDownloads=1)
            pages.RequestHandlerClass = PausedDownload
            pages.release = threading.Event()
            pages.pages[f"/{pages.key}/0"] = link_page("Download test", 'href="payload"')
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Download test")
                click_link(app)
                try:
                    until(lambda: any(destination.iterdir()), message="The download did not start")
                    until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)))
                    enter(app, 12, "Cancel")
                    until(lambda: not any(destination.iterdir()),
                          message="Cancellation left download data behind")
                finally:
                    pages.release.set()
                app.close()

    def test_cancel_retries_after_the_temporary_download_directory_is_unlocked(self):
        import win32file

        with workload(1) as (folder, pages):
            destination = folder / "Saved articles"
            destination.mkdir()
            seed(folder, downloadFolder=str(destination), askDownload=0, showDownloads=1)
            pages.RequestHandlerClass = PausedDownload
            pages.release = threading.Event()
            pages.pages[f"/{pages.key}/0"] = link_page("Download test", 'href="payload"')
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Download test")
                click_link(app)
                try:
                    stage = until(lambda: next(destination.glob("Blood-*"), None))
                    until(lambda: any(stage.iterdir()), message="No partial file")
                    # Hold the directory open without delete sharing. Chromium
                    # can still remove its partial file after cancellation.
                    handle = win32file.CreateFile(
                        str(stage), win32con.GENERIC_READ, win32con.FILE_SHARE_READ | win32con.FILE_SHARE_WRITE,
                        None, win32con.OPEN_EXISTING, win32con.FILE_FLAG_BACKUP_SEMANTICS, None)
                    try:
                        enter(app, 12, "Cancel")
                        until(lambda: not any(stage.iterdir()), message="Download was not cancelled")
                        self.assertTrue(stage.is_dir())
                        marker = stage / "unrelated.txt"
                        marker.write_bytes(b"keep me")
                    finally:
                        handle.Close()
                    time.sleep(.45)  # Span the first two cleanup attempts.
                    self.assertEqual(marker.read_bytes(), b"keep me")
                    marker.unlink()
                    until(lambda: not stage.exists(), message="Empty staging folder remained after unlock")
                finally:
                    pages.release.set()
                app.close()

    def test_unknown_file_types_require_save_as_even_with_a_download_folder(self):
        class UnknownFile(AttachmentHandler):
            def send_header(self, keyword, value):
                if keyword == "Content-Disposition":
                    value = 'attachment; filename="unknown.xyz"'
                super().send_header(keyword, value)

        with workload(1) as (folder, pages):
            destination = folder / "Saved articles"
            destination.mkdir()
            seed(folder, downloadFolder=str(destination), askDownload=0)
            pages.RequestHandlerClass = UnknownFile
            pages.pages[f"/{pages.key}/0"] = link_page("Download test", 'href="payload"')
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Download test")
                click_link(app)
                cancel_save(app)
                self.assertFalse(list(destination.iterdir()))
                app.close()

    def test_replacing_saved_download_folder_with_a_junction_requires_save_as(self):
        import _winapi

        with workload(1) as (folder, pages):
            selected = folder / "Downloads"
            other = folder / "Other folder"
            other.mkdir()
            seed(folder, downloadFolder=str(selected), askDownload=0)
            _winapi.CreateJunction(str(other), str(selected))
            try:
                self.assertTrue(selected.is_junction())
                self.assertEqual(selected.resolve(), other.resolve())
                pages.RequestHandlerClass = AttachmentHandler
                pages.pages[f"/{pages.key}/0"] = link_page("Download test", 'href="payload"')
                with Browser("Blood", folder, pages.urls) as app:
                    ready(app)
                    wait_title(app, "Download test")
                    click_link(app)
                    cancel_save(app)
                    self.assertFalse(list(other.iterdir()))
                    app.close()
            finally:
                if selected.is_junction() and selected.resolve() == other.resolve():
                    selected.rmdir()

    def test_missing_download_folder_still_prompts(self):
        with workload(1) as (folder, pages):
            destination = folder / "No longer mounted"
            seed(folder, downloadFolder=str(destination), askDownload=0)
            pages.RequestHandlerClass = AttachmentHandler
            pages.pages[f"/{pages.key}/0"] = link_page("Download test", 'href="payload"')
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Download test")
                click_link(app)
                cancel_save(app)
                self.assertFalse(destination.exists())
                app.close()

    def test_default_zoom_applies_to_web_pages_and_reset(self):
        def ratio(app):
            words = title(app).split()
            return float(words[1]) if words and words[0] == "Scale" else 0

        with workload(1) as (folder, pages):
            pages.pages[f"/{pages.key}/0"] = b"""<!doctype html><script>
              function update() { document.title = "Scale " + devicePixelRatio; }
              addEventListener('resize', update);
              update();
            </script>"""
            # Chromium may also scale web content according to the user's
            # accessibility settings. The real 100% viewport is the baseline.
            seed(folder, restore=0, pageZoom=100)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                baseline = until(lambda: ratio(app))
                app.close()
            seed(folder, pageZoom=125)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                def configured():
                    return abs(ratio(app) / baseline - 1.25) < .001
                until(configured, message="The initial zoom was not 125%")
                shortcut(app, chr(0xBB))  # VK_OEM_PLUS
                until(lambda: ratio(app) / baseline > 1.3, message="Zoom In had no effect")
                shortcut(app, "0")
                until(configured, message="Reset did not return to 125%")
                app.close()
            seed(folder, pageZoom=100)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                until(lambda: abs(ratio(app) / baseline - 1) < .001,
                      message="A previous default became a permanent site zoom")
                shortcut(app, chr(0xBB))
                site = until(lambda: ratio(app) if ratio(app) / baseline > 1.05 else 0)
                app.close()
            seed(folder, pageZoom=150)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                until(lambda: abs(ratio(app) - site) < .001,
                      message="An explicit site zoom was overwritten by a new page default")
                app.close()

    def test_javascript_permission_controls_script_execution(self):
        with workload(2) as (folder, pages):
            seed(folder, javascript=0)
            pages.pages[f"/{pages.key}/0"] = b"""<!doctype html>
              <noscript><meta http-equiv="refresh" content="0;url=1"></noscript>
              <script>document.title = 'Script executed'</script>"""
            pages.pages[f"/{pages.key}/1"] = b"<!doctype html><title>Script blocked</title>"
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                until(lambda: title(app).startswith("Script "))
                self.assertTrue(title(app).startswith("Script blocked"), title(app))
                app.close()

    def test_image_permission_controls_network_requests(self):
        with workload(1) as (folder, pages):
            pages.pages[f"/{pages.key}/0"] = b"""<!doctype html>
              <img src="0/ready" alt="local test image">
              <script>onload = () => document.title = "Image test finished"</script>"""
            for enabled in (0, 1):
                seed(folder, images=enabled, restore=0)
                with Browser("Blood", folder, pages.urls) as app:
                    ready(app)
                    wait_title(app, "Image test finished")
                    self.assertEqual(0 in pages.ready, bool(enabled))
                    app.close()

    def test_web_font_size_and_minimum_are_applied(self):
        with workload(1) as (folder, pages):
            seed(folder, fontSize=20, minFont=14)
            pages.pages[f"/{pages.key}/0"] = b"""<!doctype html>
              <span style="font: 2px Arial">tiny</span>
              <script>
              document.title = 'Fonts ' + getComputedStyle(document.body).fontSize + ' / '
                  + getComputedStyle(document.querySelector('span')).fontSize;
              </script>"""
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                until(lambda: title(app).startswith("Fonts "))
                self.assertTrue(title(app).startswith("Fonts 20px / 14px"), title(app))
                app.close()

    def test_pausing_history_keeps_old_entries_but_skips_new_visits(self):
        with workload(2) as (folder, pages):
            seed(folder, restore=0)
            with Browser("Blood", folder, [pages.urls[0]]) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                pages.wait_frame(app.start)
                app.close()
            seed(folder, history=0)
            with Browser("Blood", folder, [pages.urls[1]]) as app:
                ready(app)
                wait_title(app, "Workspace 1")
                pages.wait_frame(app.start)
                app.close()
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "New tab")
                shortcut(app, "H")
                field = win32gui.GetDlgItem(app.window, 12)
                until(lambda: win32gui.IsWindowVisible(field))
                for query in reversed(pages.urls):
                    win32gui.SendMessage(field, win32con.WM_SETTEXT, 0, query)
                    win32gui.SendMessage(field, win32con.WM_KEYDOWN, win32con.VK_RETURN, 0)
                    if query == pages.urls[1]:
                        self.assertTrue(win32gui.IsWindowVisible(field), "A paused visit appeared in History")
                wait_title(app, "Workspace 0")
                app.close()

    def test_insert_after_active_then_return_to_previous(self):
        with workload(3) as (folder, pages):
            seed(folder, newTabPosition=1, afterClose=1)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Workspace 0")
                shortcut(app, "T")
                wait_title(app, "New tab")
                app.next_tab()
                wait_title(app, "Workspace 1")
                shortcut(app, "W")
                wait_title(app, "New tab")
                app.next_tab()
                wait_title(app, "Workspace 2")
                app.close()

    def test_close_confirmation_preserves_the_tabs_on_cancel(self):
        with workload(2) as (folder, pages):
            seed(folder, confirmClose=1)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                app.send(win32con.WM_CLOSE)
                dialog = until(lambda: save_dialog(app), message="No multi-tab confirmation")
                win32gui.PostMessage(win32gui.GetDlgItem(dialog, win32con.IDNO), win32con.BM_CLICK, 0, 0)
                until(lambda: not win32gui.IsWindow(dialog))
                app.next_tab()
                wait_title(app, "Workspace 1")
                shortcut(app, "W")
                wait_title(app, "Workspace 0")
                app.close()

    def test_home_startup_yields_to_explicit_urls(self):
        with workload(2) as (folder, pages):
            seed(folder, restore=2, homeUrl=pages.urls[1])
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 1")
                self.assertEqual(text(app), pages.urls[1])
                app.close()
            pages.reset()
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                app.next_tab()
                self.assertEqual(pages.wait_frame(app.start)[0], 0)
                self.assertEqual(text(app), pages.urls[0])
                app.close()
                self.assertEqual(set(pages.ready), {0})


if __name__ == "__main__":
    unittest.main()
