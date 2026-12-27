"""Settings are exercised through the real window on an isolated desktop."""
from contextlib import closing
import sqlite3
import unittest

import win32con
import win32gui

from desktop import Browser, click, enter, ready, until, wait_title, workload
from compare import Handler
from downloads import edit_value, save_dialog
from shortcuts import shortcut


def key(hwnd, vk):
    win32gui.SendMessageTimeout(hwnd, win32con.WM_KEYDOWN, vk, 0, win32con.SMTO_ABORTIFHUNG, 3000)


def settings(app):
    shortcut(app, chr(0xBC))  # VK_OEM_COMMA
    search = win32gui.GetDlgItem(app.window, 12)
    until(lambda: win32gui.IsWindowVisible(search), timeout=2, message="No Settings search box")
    return search


def select(app, name, action=win32con.VK_RIGHT, *, modal=False):
    search = win32gui.GetDlgItem(app.window, 12)
    if not win32gui.IsWindowVisible(search):
        raise AssertionError("Settings search is not visible")
    shortcut(app, "F", control=12)
    win32gui.SendMessage(search, win32con.WM_SETTEXT, 0, name)
    key(search, win32con.VK_DOWN)
    if modal or action == win32con.VK_RETURN:
        # Post when the selected command can open a modal window.
        win32gui.PostMessage(app.window, win32con.WM_KEYDOWN, action, 0)
    else:
        key(app.window, action)


def dialog(app, expected):
    hwnd = until(lambda: save_dialog(app), message="Expected a dialog for " + expected)
    until(lambda: win32gui.GetWindowText(hwnd) == expected, message="Unexpected dialog for " + expected)
    return hwnd


def answer(hwnd, button):
    win32gui.PostMessage(win32gui.GetDlgItem(hwnd, button), win32con.BM_CLICK, 0, 0)
    until(lambda: not win32gui.IsWindow(hwnd), message="Dialog stayed open")


def field(hwnd, value):
    win32gui.SendMessage(win32gui.GetDlgItem(hwnd, 101), win32con.WM_SETTEXT, 0, value)


def leave_settings(app):
    search = win32gui.GetDlgItem(app.window, 12)
    if edit_value(search):
        key(app.window, win32con.VK_ESCAPE)
        until(lambda: not edit_value(search))
    key(search, win32con.VK_ESCAPE)
    until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 10)))


def saved(folder):
    with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
        return dict(db.execute("SELECT key, value FROM settings"))


class SettingsTests(unittest.TestCase):
    def test_searchable_settings_returns_to_same_document(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                search = settings(app)
                self.assertFalse(win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 10)))
                key(search, win32con.VK_ESCAPE)
                until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 10)))
                wait_title(app, "Workspace 0")
                app.close()

    def test_alt_left_returns_to_browsing_without_changing_selected_setting(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                search = settings(app)
                win32gui.SendMessage(search, win32con.WM_SETTEXT, 0, "Save browsing history")
                key(search, win32con.VK_DOWN)
                shortcut(app, chr(win32con.VK_LEFT), widget=app.window, ctrl=False, alt=True)
                self.assertEqual(saved(folder).get("history", "1"), "1")
                until(lambda: not win32gui.IsWindowVisible(search), timeout=2)
                wait_title(app, "Workspace 0")
                app.close()

    def test_exact_search_prefers_the_privacy_setting_over_the_toolbar_button(self):
        with workload(1) as (folder, _):
            with Browser("Blood", folder, []) as app:
                ready(app)
                settings(app)
                select(app, "tracker FILTER")
                prefs = saved(folder)
                self.assertEqual(prefs.get("shield", "0"), "1")
                self.assertEqual(prefs.get("shieldButton", "1"), "1")
                select(app, "Tracker filter button")
                prefs = saved(folder)
                self.assertEqual(prefs["shield"], "1")
                self.assertEqual(prefs["shieldButton"], "0")
                app.close()

    def test_theme_keys_follow_the_light_system_dark_card_order(self):
        with workload(1) as (folder, _):
            with Browser("Blood", folder, []) as app:
                ready(app)
                settings(app)
                # The initial System selection sits between Light and Dark.
                select(app, "Theme", win32con.VK_RIGHT)
                self.assertEqual(saved(folder)["theme"], "1")
                key(app.window, win32con.VK_LEFT)
                self.assertEqual(saved(folder)["theme"], "2")
                key(app.window, win32con.VK_LEFT)
                self.assertEqual(saved(folder)["theme"], "0")
                app.close()

    def test_change_layout_and_preset_then_reset_without_losing_web_data(self):
        from vertical import bounds

        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Workspace 0")
                shortcut(app, "D")
                until(lambda: self.count(folder, "bookmarks") == 1)
                settings(app)
                select(app, "Tab position")
                select(app, "Accent color")
                select(app, "Keyboard preset")
                leave_settings(app)
                until(lambda: bounds(app)[1] > 45)
                # Blood preset maps Ctrl+E to tab search.
                shortcut(app, "E")
                until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)))
                key(win32gui.GetDlgItem(app.window, 12), win32con.VK_ESCAPE)
                wait_title(app, "Workspace 0")
                app.close()
            prefs = saved(folder)
            self.assertEqual([prefs[key] for key in ("horizontal", "accent", "edgeKeys")], ["1", "1", "0"])
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                self.assertGreater(bounds(app)[1], 45)
                settings(app)
                select(app, "Reset appearance", win32con.VK_RETURN)
                answer(dialog(app, "Reset settings"), win32con.IDNO)
                self.assertEqual(saved(folder)["horizontal"], "1")
                select(app, "Reset appearance", win32con.VK_RETURN)
                answer(dialog(app, "Reset settings"), win32con.IDYES)
                prefs = saved(folder)
                self.assertEqual([prefs[k] for k in ("horizontal", "accent", "edgeKeys")], ["0", "0", "0"])
                select(app, "Reset all preferences", win32con.VK_RETURN)
                answer(dialog(app, "Reset settings"), win32con.IDYES)
                leave_settings(app)
                self.assertEqual(saved(folder)["edgeKeys"], "1")
                self.assertLess(bounds(app)[1], 38)
                self.assertGreater(bounds(app)[0], 320)
                wait_title(app, "Workspace 0")
                app.next_tab()
                wait_title(app, "Workspace 1")
                app.close()
            self.assertEqual(self.count(folder, "bookmarks"), 1)
            self.assertEqual(self.count(folder, "history"), 2)
            self.assertEqual(self.count(folder, "session"), 2)

    @staticmethod
    def count(folder, table):
        if table not in ("bookmarks", "history", "session"):
            raise ValueError("Unexpected table")
        with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
            return db.execute("SELECT count(*) FROM " + table).fetchone()[0]

    def test_settings_shields_the_document_from_mouse_history_buttons(self):
        import time
        from desktop import text

        def mouse(button):
            # WM_XBUTTONUP with XBUTTON1 (back) or XBUTTON2 (forward).
            win32gui.SendMessageTimeout(app.window, 0x020C, button << 16, 0, win32con.SMTO_ABORTIFHUNG, 2000)

        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                enter(app, 10, pages.urls[1])
                wait_title(app, "Workspace 1")
                for button, current, target in ((1, 1, 0), (2, 0, 1)):
                    settings(app)
                    mouse(button)
                    time.sleep(.3)  # Allow a spurious asynchronous history navigation to complete.
                    leave_settings(app)
                    self.assertEqual(text(app), pages.urls[current])
                    mouse(button)
                    wait_title(app, f"Workspace {target}")
                app.close()

    def test_shortcut_guide_tracks_the_selected_preset(self):
        from downloads import descendants

        with workload(1) as (folder, _):
            with Browser("Blood", folder, []) as app:
                ready(app)
                settings(app)
                for edge in (True, False):
                    if not edge:
                        select(app, "Keyboard preset")
                    select(app, "Keyboard shortcuts", win32con.VK_RETURN)
                    guide = dialog(app, "Keyboard shortcuts")
                    body = "\n".join(edit_value(h) for h in descendants(app, guide, "Static"))
                    address = next(line for line in body.splitlines() if "Focus address" in line)
                    layout = next(line for line in body.splitlines() if "Switch tab layout" in line)
                    self.assertEqual("Ctrl+K" in address, edge)
                    self.assertEqual("Ctrl+E" in address, edge)
                    self.assertEqual("Ctrl+Shift+B" in layout, not edge)
                    win32gui.PostMessage(guide, win32con.WM_CLOSE, 0, 0)
                    until(lambda: not win32gui.IsWindow(guide))
                app.close()

    def test_disabling_session_restore_requires_explicit_confirmation(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                until(lambda: self.count(folder, "session") == 2)
                settings(app)
                select(app, "When Blood starts", win32con.VK_LEFT, modal=True)
                answer(dialog(app, "Stop restoring tabs?"), win32con.IDNO)
                self.assertEqual(saved(folder).get("restore", "1"), "1")
                self.assertEqual(self.count(folder, "session"), 2)
                app.close()
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                settings(app)
                select(app, "When Blood starts", win32con.VK_LEFT, modal=True)
                answer(dialog(app, "Stop restoring tabs?"), win32con.IDYES)
                until(lambda: self.count(folder, "session") == 0)
                self.assertEqual(saved(folder)["restore"], "0")
                leave_settings(app)
                app.next_tab()
                wait_title(app, "Workspace 1")
                app.close()
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "New tab")
                app.close()

    def test_failed_session_cleanup_keeps_previous_startup_choice(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                until(lambda: self.count(folder, "session") == 1)
                settings(app)
                with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                    db.execute("CREATE TRIGGER reject_cleanup BEFORE DELETE ON session "
                               "BEGIN SELECT RAISE(ABORT, 'cleanup blocked'); END")
                    try:
                        select(app, "When Blood starts", win32con.VK_LEFT, modal=True)
                        answer(dialog(app, "Stop restoring tabs?"), win32con.IDYES)
                        # Synchronize with the UI thread after the modal returns.
                        key(app.window, win32con.VK_ESCAPE)
                        self.assertEqual(saved(folder).get("restore", "1"), "1")
                        self.assertEqual(self.count(folder, "session"), 1)
                    finally:
                        db.execute("DROP TRIGGER reject_cleanup")
                app.close()

    def test_cache_cleanup_reloads_only_after_confirmation(self):
        class CacheHandler(Handler):
            def do_GET(self):
                if self.path != f"/{self.server.key}/sample":
                    return super().do_GET()
                self.server.fetches += 1
                body = str(self.server.fetches).encode("ascii")
                self.send_response(200)
                self.send_header("Content-Type", "text/plain")
                self.send_header("Cache-Control", "public, max-age=3600")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        with workload(3) as (folder, pages):
            pages.RequestHandlerClass = CacheHandler
            pages.fetches = 0
            for index, url in enumerate(pages.pages):
                pages.pages[url] = (
                    '<script>fetch("sample", {cache:"force-cache"}).then(r=>r.text()).then(n=>'
                    f'document.title="Page {index} fetch "+n)</script>').encode()
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                wait_title(app, "Page 0 fetch 1")
                for index, response in enumerate((win32con.IDNO, win32con.IDYES), 1):
                    settings(app)
                    select(app, "Clear cached files", win32con.VK_RETURN)
                    answer(dialog(app, "Clear cached files"), response)
                    leave_settings(app)
                    enter(app, 10, pages.urls[index])
                    wait_title(app, f"Page {index} fetch {index}")
                    self.assertEqual(pages.fetches, index)
                app.close()

    def test_cancel_and_confirm_cleanup_keep_open_tabs_and_bookmarks(self):
        with workload(2) as (folder, pages):
            key_path = f"/{pages.key}/"
            pages.pages[key_path+"0"] = (b'<script>document.cookie="sample=present;path=/";'
                                          b'document.title="Cookie created"</script>')
            pages.pages[key_path+"1"] = (
                b'<script>sessionStorage.n=1+Number(sessionStorage.n||0);'
                b'document.title=(document.cookie.includes("sample=present")?'
                b'"Cookie present ":"Cookie removed ")+sessionStorage.n</script>')
            with Browser("Blood", folder, pages.urls[:1]) as app:
                ready(app)
                wait_title(app, "Cookie created")
                shortcut(app, "D")
                until(lambda: self.count(folder, "bookmarks") == 1)
                shortcut(app, "T")
                wait_title(app, "New tab")
                enter(app, 11, pages.urls[1])
                wait_title(app, "Cookie present 1")
                until(lambda: self.count(folder, "history") == 2)
                settings(app)
                for label, caption in (("Clear cached files", "Clear cached files"),
                                       ("Clear cookies", "Clear cookies"),
                                       ("Clear browsing history", "Clear history")):
                    select(app, label, win32con.VK_RETURN)
                    answer(dialog(app, caption), win32con.IDNO)
                leave_settings(app)
                shortcut(app, "R")
                wait_title(app, "Cookie present 2")
                self.assertEqual(self.count(folder, "history"), 2)
                settings(app)
                for label, caption in (("Clear cached files", "Clear cached files"),
                                       ("Clear cookies", "Clear cookies"),
                                       ("Clear browsing history", "Clear history")):
                    select(app, label, win32con.VK_RETURN)
                    answer(dialog(app, caption), win32con.IDYES)
                until(lambda: self.count(folder, "history") == 0)
                self.assertEqual(self.count(folder, "bookmarks"), 1)
                leave_settings(app)
                shortcut(app, "R")
                wait_title(app, "Cookie removed 3")
                app.next_tab()
                wait_title(app, "Cookie created")
                app.close()

    def test_editor_rejects_invalid_urls_and_opens_a_custom_home_page(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                settings(app)
                select(app, "Home page", win32con.VK_RETURN)
                form = dialog(app, "Home page")
                field(form, "file:///invalid")
                win32gui.PostMessage(win32gui.GetDlgItem(form, win32con.IDOK), win32con.BM_CLICK, 0, 0)
                until(lambda: "HTTPS" in edit_value(win32gui.GetDlgItem(form, 102)))
                self.assertFalse(saved(folder).get("homeUrl"))
                field(form, pages.urls[0])
                answer(form, win32con.IDOK)
                select(app, "Home button")
                leave_settings(app)
                click(app, 364, 26)
                wait_title(app, "Workspace 0")
                app.close()
            self.assertEqual(saved(folder)["homeUrl"], pages.urls[0])

    def test_shortcut_and_workspace_name_survive_restart(self):
        from vertical import bounds

        with workload(1) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                settings(app)
                for label, value in (("Workspace 1 name", "Field notes"), ("Site shortcut 1", pages.urls[0])):
                    select(app, label, win32con.VK_RETURN)
                    form = dialog(app, label)
                    field(form, value)
                    answer(form, win32con.IDOK)
                app.close()
            self.assertEqual(saved(folder)["workspace0"], "Field notes")
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "New tab")
                left, top, right, bottom = bounds(app, 11)
                click(app, (left + right) // 2 - 165, bottom + 58)
                wait_title(app, "Workspace 0")
                app.close()


if __name__ == "__main__":
    unittest.main()
