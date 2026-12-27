"""Exercise keyboard commands only in the Blood test window's input queue."""
from concurrent.futures import ThreadPoolExecutor
import ctypes
import unittest

import win32api
import win32con
import win32gui
import win32process

from desktop import Browser, click, enter, ready, text, until, user, wait_title, workload


def shortcut(app, key, shift=False, control=10, widget=None, *, ctrl=True, alt=False):
    def send():
        app.desktop.SetThreadDesktop()
        edit = widget or win32gui.GetDlgItem(app.window, control)
        target, pid = win32process.GetWindowThreadProcessId(edit)
        if pid != app.pid:
            raise AssertionError("Only the test browser may receive shortcuts")
        current = win32api.GetCurrentThreadId()
        # Share only the target's private input queue, never send global input.
        win32gui.PeekMessage(0, 0, 0, win32con.PM_NOREMOVE)
        win32process.AttachThreadInput(current, target, True)
        try:
            state = (ctypes.c_ubyte * 256)()
            state[win32con.VK_CONTROL] = 128 if ctrl else 0
            state[win32con.VK_SHIFT] = 128 if shift else 0
            state[win32con.VK_MENU] = 128 if alt else 0
            if not user.SetKeyboardState(state):
                raise ctypes.WinError()
            system_key = alt and not ctrl
            message = win32con.WM_SYSKEYDOWN if system_key else win32con.WM_KEYDOWN
            win32gui.SendMessageTimeout(edit, message, ord(key), (1 << 29) if system_key else 0,
                                        win32con.SMTO_ABORTIFHUNG, 2000)
        finally:
            user.SetKeyboardState((ctypes.c_ubyte * 256)())
            win32process.AttachThreadInput(current, target, False)

    with ThreadPoolExecutor(max_workers=1) as pool:
        pool.submit(send).result()


class Shortcuts(unittest.TestCase):
    def test_local_suggestions_do_not_reflow_page_or_fetch_matches(self):
        from settings import key

        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Workspace 0")
                pages.wait_frame(app.start)
                initial = pages.sizes[0]
                shortcut(app, "L")
                address = win32gui.GetDlgItem(app.window, 10)
                win32gui.SendMessage(address, win32con.WM_SETTEXT, 0, "Workspace 1")
                dropdown = win32gui.GetDlgItem(app.window, 14)
                until(lambda: dropdown and win32gui.IsWindowVisible(dropdown),
                      message="Local suggestions did not open below the address")
                address_rect = win32gui.GetWindowRect(address)
                dropdown_rect = win32gui.GetWindowRect(dropdown)
                self.assertLess(dropdown_rect[0], address_rect[0])
                self.assertGreaterEqual(dropdown_rect[1], address_rect[3])
                self.assertEqual(pages.sizes[0], initial)
                wait_title(app, "Workspace 0")
                key(address, win32con.VK_ESCAPE)
                until(lambda: not win32gui.IsWindowVisible(dropdown))
                self.assertEqual(text(app), "Workspace 1")
                win32gui.SendMessage(address, win32con.WM_SETTEXT, 0, "Workspace 1")
                until(lambda: win32gui.IsWindowVisible(dropdown))
                key(address, win32con.VK_DOWN)
                key(address, win32con.VK_RETURN)
                wait_title(app, "Workspace 1")
                self.assertEqual(text(app), pages.urls[1])
                self.assertFalse(win32gui.IsWindowVisible(dropdown))
                self.assertEqual(pages.sizes[0], initial)
                app.close()

    def test_address_suggestions_follow_source_toggles_and_never_request_a_match(self):
        from settings import key, leave_settings, select, settings

        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Workspace 0")
                app.close()
            pages.reset()
            with Browser("Blood", folder, []) as app:
                ready(app)
                pages.wait_frame(app.start)
                wait_title(app, "Workspace 0")
                address = win32gui.GetDlgItem(app.window, 10)
                dropdown = win32gui.GetDlgItem(app.window, 14)
                settings(app)
                select(app, "Include open tabs")
                select(app, "Include history")
                leave_settings(app)
                shortcut(app, "L")
                until(lambda: win32gui.SendMessage(address, win32con.EM_GETSEL, 0, 0) != 0)
                win32gui.SendMessage(address, win32con.WM_SETTEXT, 0, "Workspace 1")
                self.assertFalse(win32gui.IsWindowVisible(dropdown))
                settings(app)
                select(app, "Include open tabs")
                leave_settings(app)
                shortcut(app, "L")
                until(lambda: win32gui.SendMessage(address, win32con.EM_GETSEL, 0, 0) != 0)
                win32gui.SendMessage(address, win32con.WM_SETTEXT, 0, "Workspace 1")
                until(lambda: win32gui.IsWindowVisible(dropdown))
                self.assertEqual(set(pages.ready), {0})
                key(address, win32con.VK_DOWN)
                key(address, win32con.VK_RETURN)
                wait_title(app, "Workspace 1")
                until(lambda: 1 in pages.ready)
                app.close()

    def test_edge_preset_leaves_ctrl_b_to_web_editors(self):
        from downloads import descendants

        with workload(1) as (folder, pages):
            pages.pages[f"/{pages.key}/0"] = b"""<!doctype html><textarea></textarea><script>
                addEventListener('keydown', e => {
                  if (e.ctrlKey && e.key.toLowerCase() === 'b') document.title = 'Bold shortcut';
                });
                requestAnimationFrame(() => requestAnimationFrame(() => {
                  document.querySelector('textarea').focus();
                  document.title = 'Editor ready';
                }));</script>"""
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Editor ready")
                (widget,) = until(lambda: descendants(app, app.window, "Chrome_WidgetWin_1"))
                shortcut(app, "B", widget=widget)
                wait_title(app, "Bold shortcut")
                self.assertFalse(win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)))
                shortcut(app, "O", shift=True, widget=widget)
                until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)))
                app.close()

    def test_edge_keys_from_a_live_web_widget(self):
        from downloads import descendants
        from settings import key

        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_frame(app.start)
                (widget,) = until(lambda: descendants(app, app.window, "Chrome_WidgetWin_1"))
                search = win32gui.GetDlgItem(app.window, 12)
                shortcut(app, "A", shift=True, widget=widget)
                until(lambda: win32gui.IsWindowVisible(search), timeout=3,
                      message="Ctrl+Shift+A did not reach Blood from the web view")
                enter(app, 12, "Workspace 0")
                until(lambda: not win32gui.IsWindowVisible(search))
                shortcut(app, chr(0xBC), widget=widget)
                until(lambda: win32gui.IsWindowVisible(search), timeout=3,
                      message="Ctrl+comma did not reach Blood from the web view")
                self.assertFalse(win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 10)))
                key(search, win32con.VK_ESCAPE)
                wait_title(app, "Workspace 0")
                app.close()

    def test_tab_search_from_new_tab_and_reopen(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                shortcut(app, "T")
                wait_title(app, "New tab")
                shortcut(app, "A", shift=True, control=11)
                until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)),
                      message="Ctrl+Shift+A did not open tab search")
                enter(app, 12, "Workspace 0")
                wait_title(app, "Workspace 0")
                shortcut(app, "W")
                wait_title(app, "New tab")
                shortcut(app, "T", shift=True, control=11)
                wait_title(app, "Workspace 0")
                self.assertEqual(text(app), pages.urls[0])
                app.close()

    def test_two_adjacent_tabs_close_while_another_survives(self):
        with workload(3) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Workspace 0")
                click(app, 72, 155, middle=True)
                click(app, 72, 193, middle=True)
                wait_title(app, "Workspace 2")
                app.next_tab()
                until(lambda: text(app) == pages.urls[2])
                shortcut(app, "T")
                wait_title(app, "New tab")
                app.close()


if __name__ == "__main__":
    unittest.main()
