"""Exercise layout choices on real Windows desktops without a personal browser profile."""
from contextlib import closing
import sqlite3
import time
import unittest

import win32con
import win32gui

from desktop import Browser, click, enter, ready, until, user, wait_title, workload
from settings import answer, dialog, field, leave_settings, saved, select, settings
from shortcuts import shortcut


def bounds(app, control=10):
    hwnd = win32gui.GetDlgItem(app.window, control)
    left, top, right, bottom = win32gui.GetWindowRect(hwnd)
    origin = win32gui.ClientToScreen(app.window, (0, 0))
    scale = user.GetDpiForWindow(int(app.window)) / 96
    return tuple(round((n - origin[index % 2]) / scale)
                 for index, n in enumerate((left, top, right, bottom)))


def resize(app, width, height=600):
    dpi = user.GetDpiForWindow(int(app.window)) / 96
    win32gui.SetWindowPos(app.window, 0, 0, 0, round(width*dpi), round(height*dpi),
                          win32con.SWP_NOMOVE | win32con.SWP_NOZORDER | win32con.SWP_NOACTIVATE)
    until(lambda: abs(win32gui.GetClientRect(app.window)[2] / dpi - width) <= 2)


def drag(app, start, end):
    scale = user.GetDpiForWindow(int(app.window)) / 96
    for message, state, (x, y) in (
        (win32con.WM_LBUTTONDOWN, win32con.MK_LBUTTON, start),
        (win32con.WM_MOUSEMOVE, win32con.MK_LBUTTON, end),
        (win32con.WM_LBUTTONUP, 0, end),
    ):
        point = round(x*scale) | (round(y*scale) << 16)
        win32gui.SendMessageTimeout(app.window, message, state, point, win32con.SMTO_ABORTIFHUNG, 3000)


def command(app, label):
    shortcut(app, "P", shift=True)
    search = win32gui.GetDlgItem(app.window, 12)
    until(lambda: win32gui.IsWindowVisible(search))
    enter(app, 12, label)
    until(lambda: not win32gui.IsWindowVisible(search))


def saved_tabs(folder, urls, *, active=0, pins=(), grouped=()):
    """Construct a saved session without fetching any of its pages."""
    with Browser("Blood", folder, []) as app:
        ready(app)
        app.close()
    with closing(sqlite3.connect(folder / "browser.sqlite3")) as db, db:
        db.execute("DELETE FROM session")
        db.executemany("INSERT INTO session(slot,url,title,pinned,workspace,active) VALUES(?,?,?,?,0,?)",
                       ((i, url, f"Original {i}", i in pins, i == active) for i, url in enumerate(urls)))
        db.executemany("INSERT INTO session_groups(slot,name) VALUES(?, 'Reading')", ((i,) for i in grouped))


class VerticalTests(unittest.TestCase):
    def test_old_session_restores_pin_first_without_loading_it_or_changing_selection(self):
        with workload(3) as (folder, pages):
            saved_tabs(folder, pages.urls, active=1, pins=(2,))
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 1")
                self.assertEqual(pages.wait_frame(app.start)[0], 1)
                self.assertEqual(set(pages.ready), {1})
                shortcut(app, "1")
                wait_title(app, "Workspace 2")
                app.next_tab()
                wait_title(app, "Workspace 0")
                app.close()

    def test_reopening_a_grouped_tab_from_a_pin_preserves_the_sidebar_order(self):
        from runtime_preferences import seed

        with workload(4) as (folder, pages):
            saved_tabs(folder, pages.urls, active=3, pins=(0,), grouped=(2, 3))
            seed(folder, newTabPosition=1)
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 3")
                shortcut(app, "W")
                until(lambda: "Workspace 3" not in win32gui.GetWindowText(app.window))
                shortcut(app, "1")
                wait_title(app, "Workspace 0")
                shortcut(app, "T", shift=True)
                wait_title(app, "Workspace 3")
                app.next_tab()
                wait_title(app, "Workspace 0")
                shortcut(app, "3")
                wait_title(app, "Workspace 2")
                app.close()

    def test_returning_a_tab_to_its_workspace_keeps_remaining_group_together(self):
        with workload(3) as (folder, pages):
            saved_tabs(folder, pages.urls, active=1, grouped=(0, 1, 2))
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 1")
                command(app, "Move tab to Focus")
                command(app, "Move tab to Personal")
                shortcut(app, "2")
                wait_title(app, "Workspace 2")
                app.next_tab()
                wait_title(app, "Workspace 1")
                app.close()
            with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                rows = db.execute("SELECT url,name FROM session LEFT JOIN session_groups "
                                  "USING(slot) ORDER BY slot").fetchall()
            self.assertEqual(rows, [(pages.urls[0], "Reading"), (pages.urls[2], "Reading"),
                                    (pages.urls[1], None)])

    def test_failed_divider_save_restores_geometry_and_shows_an_error(self):
        from downloads import descendants, edit_value

        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                wait_title(app, "Workspace 0")
                original = bounds(app)[0]
                with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                    # Reject just this write. Locking the whole database also fails
                    # concurrent session autosaves and replaces the notice under test.
                    db.execute("CREATE TRIGGER reject_width BEFORE INSERT ON settings "
                               "WHEN NEW.key = 'sidebarWidth' BEGIN SELECT RAISE(ABORT, 'blocked'); END")
                    try:
                        drag(app, (239, 301), (303, 301))
                        self.assertEqual(bounds(app)[0], original)
                        until(lambda: any("Could not save preferences" in edit_value(hwnd)
                                          for hwnd in descendants(app, app.window, "Static")),
                              timeout=1, message="The failure notice was hidden on a live page")
                    finally:
                        db.execute("DROP TRIGGER reject_width")
                app.close()

    def test_clicks_immediately_after_resize_use_new_button_locations(self):
        with workload(1) as (folder, _):
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "New tab")
                expanded = bounds(app)[0]
                resize(app, 780)
                collapsed = bounds(app)[0]
                self.assertLess(collapsed, expanded)
                # Consecutive inputs may arrive before the next WM_PAINT.
                for _ in range(3):
                    click(app, 27, 26)
                    self.assertEqual(bounds(app)[0], expanded)
                    click(app, 211, 26)
                    self.assertEqual(bounds(app)[0], collapsed)
                app.close()

    def test_narrow_window_keeps_vertical_tabs_and_restores_full_width(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Workspace 0")
                wide = bounds(app)
                self.assertGreater(wide[0], 320)
                resize(app, 780)
                until(lambda: bounds(app)[0] < 300)
                self.assertLess(bounds(app)[1], 38, "Address moved below a horizontal tab strip")
                click(app, 27, 191)
                wait_title(app, "Workspace 1")
                click(app, 27, 26)
                until(lambda: bounds(app)[0] > 320)
                click(app, 211, 26)
                until(lambda: bounds(app)[0] < 300)
                resize(app, 1080)
                until(lambda: bounds(app)[:2] == wide[:2])
                app.close()

    def test_temporary_expansion_preserves_an_explicit_compact_preference(self):
        with workload(1) as (folder, _):
            with Browser("Blood", folder, []) as app:
                ready(app)
                click(app, 211, 26)
                self.assertEqual(saved(folder)["collapsed"], "1")
                resize(app, 780)
                click(app, 27, 26)
                self.assertGreater(bounds(app)[0], 320)
                self.assertEqual(saved(folder)["collapsed"], "1")
                resize(app, 1000)
                self.assertLess(bounds(app)[0], 300)
                app.close()
            with Browser("Blood", folder, []) as app:
                ready(app)
                self.assertLess(bounds(app)[0], 300)
                self.assertLess(bounds(app)[1], 38)
                app.close()

    def test_sidebar_keyboard_shortcut_works_in_both_presets(self):
        with workload(1) as (folder, _):
            with Browser("Blood", folder, []) as app:
                ready(app)
                for edge in (True, False):
                    if not edge:
                        settings(app)
                        select(app, "Keyboard preset")
                        leave_settings(app)
                    shortcut(app, "B", alt=True)
                    until(lambda: bounds(app)[0] < 300, timeout=2)
                    self.assertLess(bounds(app)[1], 38)
                    shortcut(app, "B", alt=True)
                    until(lambda: bounds(app)[0] > 320, timeout=2)
                app.close()

    def test_horizontal_toolbar_returns_to_saved_compact_layout(self):
        with workload(1) as (folder, _):
            with Browser("Blood", folder, []) as app:
                ready(app)
                click(app, 211, 26)
                self.assertEqual(saved(folder)["collapsed"], "1")
                shortcut(app, chr(0xBC), shift=True)
                until(lambda: bounds(app)[1] > 45)
                click(app, 22, 66)
                until(lambda: bounds(app)[1] < 38)
                self.assertEqual(saved(folder)["collapsed"], "1")
                self.assertLess(bounds(app)[0], 300)
                app.close()

    def test_keyboard_steps_from_dragged_width_to_nearest_preset(self):
        with workload(1) as (folder, _):
            with Browser("Blood", folder, []) as app:
                ready(app)
                drag(app, (239, 301), (303, 301))
                self.assertEqual(saved(folder)["sidebarWidth"], "303")
                settings(app)
                select(app, "Sidebar width", win32con.VK_RIGHT)
                self.assertEqual(saved(folder)["sidebarWidth"], "320")
                leave_settings(app)
                drag(app, (319, 301), (303, 301))
                settings(app)
                select(app, "Sidebar width", win32con.VK_LEFT)
                self.assertEqual(saved(folder)["sidebarWidth"], "280")
                app.close()

    def test_drag_sidebar_and_reorder_across_restart(self):
        with workload(3) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                left = bounds(app)[0]
                drag(app, (239, 301), (303, 301))
                until(lambda: abs(bounds(app)[0] - left - 63) <= 1, message="Sidebar drag did not resize")
                drag(app, (68, 231), (68, 144))
                click(app, 68, 155)
                wait_title(app, "Workspace 2")
                app.close()
            self.assertEqual(saved(folder)["sidebarWidth"], "303")
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 2")
                self.assertAlmostEqual(bounds(app)[0] - left, 63, delta=1)
                app.next_tab()
                wait_title(app, "Workspace 0")
                click(app, 274, 26)
                until(lambda: bounds(app)[0] < 300)
                app.close()
            with Browser("Blood", folder, []) as app:
                ready(app)
                self.assertLess(bounds(app)[0], 300)
                self.assertLess(bounds(app)[1], 38)
                pages.wait_frame(app.start)
                click(app, 27, 151)
                wait_title(app, "Workspace 2")
                app.close()

    def test_pin_group_fold_and_search(self):
        with workload(3) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                command(app, "Pin or unpin tab")
                shortcut(app, "2")
                wait_title(app, "Workspace 1")
                command(app, "Name tab group")
                form = dialog(app, "New tab group")
                field(form, "Reading list")
                answer(form, win32con.IDOK)
                # With one pin, the header is row 1 and the group member is row 2.
                click(app, 80, 209)
                time.sleep(.1)
                click(app, 80, 247)
                wait_title(app, "Workspace 2")
                click(app, 36, 75)
                wait_title(app, "Workspace 0")
                shortcut(app, "A", shift=True)
                until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)))
                enter(app, 12, "Reading list")
                wait_title(app, "Workspace 1")
                app.close()
            with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                data = db.execute("SELECT url, pinned, name FROM session LEFT JOIN session_groups "
                                  "USING(slot) ORDER BY slot").fetchall()
            self.assertEqual(data, [(pages.urls[0], 1, None), (pages.urls[1], 0, "Reading list"),
                                    (pages.urls[2], 0, None)])
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "Workspace 1")
                pages.wait_frame(app.start)
                click(app, 36, 75)
                wait_title(app, "Workspace 0")
                app.close()

    def test_adjacent_new_tab_stays_in_group_and_keeps_keyboard_order(self):
        with workload(3) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                command(app, "Name tab group")
                form = dialog(app, "New tab group")
                field(form, "Collection")
                answer(form, win32con.IDOK)
                drag(app, (75, 231), (75, 155))
                settings(app)
                select(app, "New tab position")
                leave_settings(app)
                shortcut(app, "T")
                wait_title(app, "New tab")
                # Header, original tab, adjacent new tab, second grouped tab.
                click(app, 73, 193)
                wait_title(app, "Workspace 0")
                click(app, 73, 231)
                wait_title(app, "New tab")
                app.next_tab()
                wait_title(app, "Workspace 1")
                shortcut(app, "2")
                wait_title(app, "New tab")
                command(app, "Remove from group")
                shortcut(app, "2")
                wait_title(app, "Workspace 1")
                app.close()
            with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                result = db.execute("SELECT url, name FROM session LEFT JOIN session_groups "
                                    "USING(slot) ORDER BY slot").fetchall()
            self.assertEqual(result, [(pages.urls[0], "Collection"), (pages.urls[1], "Collection"),
                                      ("", None), (pages.urls[2], None)])

    def test_named_workspaces_preserve_pins_groups_and_search_scope(self):
        with workload(3) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                settings(app)
                select(app, "Workspace 2 name", win32con.VK_RETURN)
                form = dialog(app, "Workspace 2 name")
                field(form, "Writing")
                answer(form, win32con.IDOK)
                leave_settings(app)
                command(app, "Pin or unpin tab")
                shortcut(app, "2")
                wait_title(app, "Workspace 1")
                command(app, "Name tab group")
                form = dialog(app, "New tab group")
                field(form, "Current reading")
                answer(form, win32con.IDOK)
                shortcut(app, "3")
                wait_title(app, "Workspace 2")
                command(app, "Move tab to Writing")
                app.next_tab()
                wait_title(app, "Workspace 2")
                command(app, "Switch to Personal")
                wait_title(app, "Workspace 0")
                click(app, 75, 247)
                wait_title(app, "Workspace 1")
                command(app, "Switch to Writing")
                wait_title(app, "Workspace 2")
                shortcut(app, "A", shift=True)
                until(lambda: win32gui.IsWindowVisible(win32gui.GetDlgItem(app.window, 12)))
                enter(app, 12, "Current reading")
                wait_title(app, "Workspace 1")
                app.close()
            with closing(sqlite3.connect(folder / "browser.sqlite3")) as db:
                result = db.execute("SELECT pinned, workspace, name FROM session "
                                    "LEFT JOIN session_groups USING(slot) ORDER BY slot").fetchall()
            self.assertEqual(result, [(1, 0, None), (0, 0, "Current reading"), (0, 1, None)])

    def test_drag_scrollbars_to_reach_last_tab_and_last_setting(self):
        with workload(40) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                app.close()
            with closing(sqlite3.connect(folder / "browser.sqlite3")) as db, db:
                db.execute("DELETE FROM session")
                db.executemany("INSERT INTO session VALUES (?,?,?,0,0,?)",
                               ((i, url, f"Workspace {i}", i == 0) for i, url in enumerate(pages.urls)))
            with Browser("Blood", folder, []) as app:
                ready(app)
                pages.wait_frame(app.start)
                resize(app, 1024, 640)
                drag(app, (232, 154), (232, 556))
                click(app, 70, 535)
                until(lambda: 39 in pages.ready, timeout=3, message="The last tab was not reachable by drag")
                wait_title(app, "Workspace 39")
                self.assertEqual(set(pages.ready), {0, 39})
                settings(app)
                drag(app, (1015, 132), (1015, 626))
                click(app, 891, 586)
                self.assertEqual(saved(folder).get("performanceButton"), "1")
                app.close()

    def test_split_divider_persists_ratio_and_rotates(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                pages.wait_frame(app.start)
                full_w, full_h, _ = pages.sizes[0]
                scale = user.GetDpiForWindow(int(app.window)) / 96
                width = win32gui.GetClientRect(app.window)[2] / scale
                click(app, width-190, 28)
                until(lambda: 1 in pages.sizes and abs(pages.sizes[1][0]-full_w*.5) < 6)
                drag(app, (240+(width-240)*.5, 305), (240+(width-240)*.62, 305))
                until(lambda: abs(pages.sizes[0][0]-full_w*.62) < 8)
                self.assertEqual(saved(folder)["splitRatio"], "62")
                settings(app)
                select(app, "Split view direction")
                leave_settings(app)
                until(lambda: abs(pages.sizes[0][1]-full_h*.62) < 8 and
                      abs(pages.sizes[1][1]-full_h*.38) < 8 and
                      abs(pages.sizes[0][0]-full_w) < 6, message="Stacked panes do not occupy the full width")
                app.close()
            self.assertEqual(saved(folder)["splitDirection"], "1")


if __name__ == "__main__":
    unittest.main()
