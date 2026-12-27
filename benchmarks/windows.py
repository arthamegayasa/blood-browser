"""Scope launch, measurements, commands and teardown to one isolated Windows job."""
import ctypes as ct
import hashlib
import os
from pathlib import Path
import subprocess
import time
import uuid

import win32api
import win32con
import win32event
import win32gui
import win32job
import win32process
import win32service

ROOT = Path(__file__).resolve().parents[1]
# Chromium's native Next Tab command. Blood maps it to the same action as Ctrl+Tab.
# https://github.com/chromium/chromium/blob/main/chrome/app/chrome_command_ids.h
SELECT_NEXT_TAB = 34016


def system_times():
    idle, kernel, user = ct.c_uint64(), ct.c_uint64(), ct.c_uint64()
    if not ct.WinDLL("kernel32", use_last_error=True).GetSystemTimes(
            ct.byref(idle), ct.byref(kernel), ct.byref(user)):
        raise ct.WinError(ct.get_last_error())
    # Windows includes idle time in the kernel total.
    return idle.value, kernel.value + user.value


def before_trial(limit=30):
    """Apply the same bounded pre-launch wait to all browsers, outside timed work."""
    idle, total = system_times()
    for sample in range(1, limit + 1):
        time.sleep(1)
        next_idle, next_total = system_times()
        if next_total <= total:
            raise RuntimeError("System CPU clock did not advance")
        busy = 100 * (1 - (next_idle - idle) / (next_total - total))
        if busy <= 25 or sample == limit:
            return {"machine_cpu_before_pct": round(busy, 2), "preflight_samples": sample}
        idle, total = next_idle, next_total


def executable(name):
    if name == "Blood":
        candidates = [ROOT / "dist/Blood/Blood.exe"]
    else:
        relative = {"Chrome": "Google/Chrome/Application/chrome.exe",
                    "Edge": "Microsoft/Edge/Application/msedge.exe"}[name]
        candidates = [Path(os.environ[var]) / relative
                      for var in ("ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA")]
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(f"Cannot find an installed {name} browser.")


def version(path):
    info = win32api.GetFileVersionInfo(str(path), "\\")
    hi, lo = info["FileVersionMS"], info["FileVersionLS"]
    return f"{hi >> 16}.{hi & 65535}.{lo >> 16}.{lo & 65535}"


def blood_build():
    release = executable("Blood").parent
    return {
        "cef_version": version(release / "libcef.dll"),
        "blood_dll_sha256": {
            name: hashlib.sha256((release / name).read_bytes()).hexdigest()
            for name in ("Blood.dll", "pulse.dll")
        },
    }


class Counters(ct.Structure):
    # PROCESS_MEMORY_COUNTERS_EX2 from Windows 11 SDK, psapi.h
    _fields_ = [
        ("cb", ct.c_ulong), ("faults", ct.c_ulong), ("peak", ct.c_size_t), ("ws", ct.c_size_t),
        ("quota_and_pagefile", ct.c_size_t * 6), ("private", ct.c_size_t),
        ("private_ws", ct.c_size_t), ("shared_commit", ct.c_uint64),
    ]


get_memory = ct.WinDLL("kernel32", use_last_error=True).K32GetProcessMemoryInfo
get_memory.argtypes = [ct.c_void_p, ct.POINTER(Counters), ct.c_ulong]
get_memory.restype = ct.c_int


class Browser:
    def __init__(self, name, folder, urls, window=(1280,800)):
        self.bounds = window
        self.name, self.folder, self.urls = name, folder, urls
        self.job = self.desktop = self.process = self.window = None

    def command(self):
        cmd = [str(executable(self.name)), f"--window-size={self.bounds[0]},{self.bounds[1]}",
               "--disable-features=CalculateNativeWinOcclusion", "--disable-background-networking",
               "--disable-default-apps", "--disable-sync", "--disable-component-update",
               "--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.*"]
        if self.name == "Blood":
            cmd.append(f"--blood-profile={self.folder}")
        else:
            # The local resolver restriction triggers a 56 CSS px infobar in
            # Chrome's first tab only. Test mode keeps all viewports identical.
            cmd.extend([f"--user-data-dir={self.folder}", "--no-first-run", "--no-default-browser-check",
                        "--disable-background-mode", "--test-type=browser"])
            if not self.urls:
                cmd.append("--restore-last-session")
        return cmd + self.urls

    def __enter__(self):
        tag = "BrowserBench-" + uuid.uuid4().hex
        cmd = self.command()
        try:
            self.desktop = win32service.CreateDesktop(tag, 0, win32con.GENERIC_ALL, None)
            self.job = win32job.CreateJobObject(None, "Local\\" + tag)
            kind = win32job.JobObjectExtendedLimitInformation
            info = win32job.QueryInformationJobObject(self.job, kind)
            info["BasicLimitInformation"]["LimitFlags"] |= win32job.JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
            win32job.SetInformationJobObject(self.job, kind, info)
            startup = win32process.STARTUPINFO()
            startup.lpDesktop = tag
            temp = self.folder / "temp"
            temp.mkdir(exist_ok=True)
            env = os.environ.copy()
            env.update({key: str(temp) for key in ("TEMP", "TMP", "TMPDIR")})
            self.start = time.perf_counter()
            self.process, thread, self.pid, _ = win32process.CreateProcess(
                cmd[0], subprocess.list2cmdline(cmd), None, None, False, win32con.CREATE_SUSPENDED,
                env, str(self.folder), startup)
            try:
                win32job.AssignProcessToJobObject(self.job, self.process)
                win32process.ResumeThread(thread)
            except Exception:
                win32process.TerminateProcess(self.process, 1)
                raise
            finally:
                thread.Close()
            return self
        except Exception:
            self.__exit__()
            raise

    def find_window(self, *, minimum_client=None):
        expected = "BloodWindow" if self.name == "Blood" else "Chrome_WidgetWin_1"
        candidates = []
        for hwnd in self.desktop.EnumDesktopWindows():
            if (win32process.GetWindowThreadProcessId(hwnd)[1] != self.pid
                    or not win32gui.IsWindowVisible(hwnd) or win32gui.GetClassName(hwnd) != expected):
                continue
            if minimum_client is None:
                if "Workspace " not in win32gui.GetWindowText(hwnd):
                    continue
            else:
                # A visible document can signal before the native title changes.
                # Use the measured page dimensions to exclude auxiliary windows.
                width, height = win32gui.GetClientRect(hwnd)[2:]
                if width < minimum_client[0] or height < minimum_client[1]:
                    continue
            candidates.append(hwnd)
        if len(candidates) != 1:
            raise RuntimeError(f"Could not identify the {self.name} trial window.")
        self.window, = candidates
        left, top, right, bottom = win32gui.GetWindowRect(self.window)
        return [right - left, bottom - top]

    def send(self, message, command=0):
        if win32process.GetWindowThreadProcessId(self.window)[1] != self.pid:
            raise RuntimeError("The test window was replaced.")
        win32gui.PostMessage(self.window, message, command, 0)

    def next_tab(self):
        self.send(win32con.WM_COMMAND, SELECT_NEXT_TAB)

    def cpu(self):
        stats = win32job.QueryInformationJobObject(self.job, win32job.JobObjectBasicAccountingInformation)
        return (stats["TotalUserTime"] + stats["TotalKernelTime"]) / 10_000_000

    def pids(self):
        return set(win32job.QueryInformationJobObject(self.job, win32job.JobObjectBasicProcessIdList))

    def memory(self):
        # Retry short-lived process churn. Never publish a partial process tree.
        for _ in range(6):
            ids = self.pids()
            if self.pid not in ids:
                raise RuntimeError("Browser exited before sampling.")
            samples = []
            try:
                for pid in ids:
                    handle = win32api.OpenProcess(win32con.PROCESS_QUERY_INFORMATION |
                                                  win32con.PROCESS_VM_READ, False, pid)
                    try:
                        if not win32job.IsProcessInJob(handle, self.job):
                            break
                        m = Counters(cb=ct.sizeof(Counters))
                        if not get_memory(int(handle), ct.byref(m), m.cb):
                            raise ct.WinError(ct.get_last_error())
                        samples.append(m)
                    finally:
                        handle.Close()
            except (win32api.error, OSError):
                if ids == self.pids():
                    raise
            if ids == self.pids() and len(samples) == len(ids):
                if not any(m.private_ws for m in samples):
                    raise RuntimeError("This OS cannot report private working set.")
                def mib(field):
                    return round(sum(getattr(m, field) for m in samples) / 1048576, 2)
                return {"processes": len(ids), "private_mib": mib("private"),
                        "private_ws_mib": mib("private_ws"), "working_set_mib": mib("ws")}
            time.sleep(0.1)
        raise RuntimeError("No consistent process tree available for sampling.")

    def close(self):
        self.send(win32con.WM_CLOSE)
        if win32event.WaitForSingleObject(self.process, 15000) != win32event.WAIT_OBJECT_0:
            raise TimeoutError(f"{self.name} did not close cleanly.")
        code = win32process.GetExitCodeProcess(self.process)
        if code:
            raise RuntimeError(f"{self.name} exited with status {code}.")

    def __exit__(self, *_):
        if self.job:
            self.job.Close()
        if self.process:
            self.process.Close()
        if self.desktop:
            self.desktop.CloseDesktop()
            self.desktop = None
