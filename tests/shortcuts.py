"""Exercise keyboard commands only in the Blood test window's input queue."""
from concurrent.futures import ThreadPoolExecutor
import ctypes
import unittest

import win32api
import win32con
import win32gui
import win32process

from desktop import Browser, click, enter, ready, text, until, user, wait_title, workload


def shortcut(app, key, shift=False, control=10):
    def send():
        app.desktop.SetThreadDesktop()
        edit = win32gui.GetDlgItem(app.window, control)
        target, pid = win32process.GetWindowThreadProcessId(edit)
        if pid != app.pid:
            raise AssertionError("Only the test browser may receive shortcuts")
        current = win32api.GetCurrentThreadId()
        # Share only the target's private input queue, never send global input.
        win32gui.PeekMessage(0, 0, 0, win32con.PM_NOREMOVE)
        win32process.AttachThreadInput(current, target, True)
        try:
            state = (ctypes.c_ubyte * 256)()
            state[win32con.VK_CONTROL] = 128
            state[win32con.VK_SHIFT] = 128 if shift else 0
            if not user.SetKeyboardState(state):
                raise ctypes.WinError()
            win32gui.SendMessageTimeout(edit, win32con.WM_KEYDOWN, ord(key), 0,
                                        win32con.SMTO_ABORTIFHUNG, 2000)
        finally:
            user.SetKeyboardState((ctypes.c_ubyte * 256)())
            win32process.AttachThreadInput(current, target, False)

    with ThreadPoolExecutor(max_workers=1) as pool:
        pool.submit(send).result()


class Shortcuts(unittest.TestCase):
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
                click(app, 72, 203, middle=True)
                click(app, 72, 242, middle=True)
                wait_title(app, "Workspace 2")
                app.next_tab()
                until(lambda: text(app) == pages.urls[2])
                shortcut(app, "T")
                wait_title(app, "New tab")
                app.close()


if __name__ == "__main__":
    unittest.main()
