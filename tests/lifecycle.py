"""Observe real Page Lifecycle events from documents on loopback."""
import threading
import unittest

import win32gui

from desktop import Browser, click, ready, user, wait_title, workload


def lifecycle_page(label, *, media=""):
    # Use a muted canvas stream to exercise video playback without network or
    # audio devices. The title is observed through the public window caption.
    play = """
        const canvas = document.createElement("canvas");
        const video = document.createElement("video");
        window.player = video;
        if (placement === "shadow")
            document.body.appendChild(document.createElement("div")).attachShadow({mode:"open"}).append(video);
        else if (placement === "normal")
            document.body.append(video);
        video.muted = true;
        video.srcObject = canvas.captureStream(5);
        const ctx = canvas.getContext('2d');
        setInterval(() => ctx.fillRect(0, 0, 50, 50), 100);
        await video.play();
    """ if media else ""
    return f"""<!doctype html><body>
        <script>
        let frozen = 0, resumed = 0;
        function statusTitle() {{ document.title = "{label} " + frozen + "/" + resumed; }}
        document.addEventListener("freeze", () => ++frozen);
        document.addEventListener("resume", () => {{++resumed; statusTitle();}});
        document.addEventListener("visibilitychange", statusTitle);
        (async () => {{
            const placement = "{media}";
            {play}
            statusTitle();
            fetch(location.pathname + "/ready");
        }})();
        </script>""".encode()


def observe_freeze(pages, index):
    """Signal on the real freeze event, even when the page belongs to another origin."""
    frozen = threading.Event()
    original = pages.signal
    target = f"/{pages.key}/{index}/frozen"

    def signal(path):
        if path == target:
            frozen.set()
        else:
            original(path)

    pages.signal = signal
    path = f"/{pages.key}/{index}"
    host, port = pages.server_address
    pages.pages[path] += f"""<script>
        document.addEventListener("freeze", () => fetch("http://{host}:{port}{target}",
            {{mode: "no-cors", keepalive: true}}), {{once: true}});
    </script>""".encode()
    return frozen


class Lifecycle(unittest.TestCase):
    def test_sleep_and_resume_distinguish_active_idle_and_muted_video(self):
        with workload(5) as (folder, pages):
            pages.pages[f"/{pages.key}/0"] = lifecycle_page("Video", media="normal")
            pages.pages[f"/{pages.key}/1"] = lifecycle_page("Inactive")
            pages.pages[f"/{pages.key}/2"] = lifecycle_page("Foreground")
            pages.pages[f"/{pages.key}/3"] = lifecycle_page("Shadow", media="shadow")
            pages.pages[f"/{pages.key}/4"] = lifecycle_page("Detached", media="detached")
            frozen = observe_freeze(pages, 1)
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Video 0/0")
                app.next_tab()
                wait_title(app, "Inactive 0/0")
                app.next_tab()
                wait_title(app, "Foreground 0/0")
                scale = user.GetDpiForWindow(int(app.window)) / 96
                _, _, w, h = win32gui.GetClientRect(app.window)
                click(app, 162, h / scale - 27)
                win32gui.UpdateWindow(app.window)
                click(app, w / scale - 155, 195)
                self.assertTrue(frozen.wait(8), "Inactive page did not freeze")
                wait_title(app, "Foreground 0/0")
                app.next_tab()
                wait_title(app, "Shadow 0/0")
                app.next_tab()
                wait_title(app, "Detached 0/0")
                app.next_tab()
                wait_title(app, "Video 0/0")
                app.next_tab()
                wait_title(app, "Inactive 1/1")
                app.next_tab()
                wait_title(app, "Foreground 0/0")
                app.close()


if __name__ == "__main__":
    unittest.main()
