"""Pinned, project-local dependencies for 64-bit Windows."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / ".scratch"
CEF = WORK / "cef"
LLVM = WORK / "llvm" / "bin"
BLOOD = WORK / "blood" / "bin" / "blood.exe"
OUT = ROOT / "build"
APP = ROOT / "dist" / "Blood"
CEF_RELEASE = "156.0.35+gee5e2fa+chromium-156.0.8078.149"
PACKAGES = {
    "blood.zip": (
        "https://github.com/anomalyco/blood/releases/download/v0.0.24/blood-0.0.24-windows-x86_64.zip",
        "4ccd1918b849cb54553112a2b00e8241a4e9b2b5f195dd6adef20937a86e1ab2",
    ),
    "cef.tar.xz": (
        "https://cef-builds.spotifycdn.com/cef_binary_" + CEF_RELEASE.replace("+", "%2B") + "_windows64_minimal.tar.xz",
        "4220c0606d745d0b1e2f0e268dedb98843137e22466efde4e190094d9ea89699",
    ),
    "llvm.exe": (
        "https://github.com/llvm/llvm-project/releases/download/llvmorg-21.1.8/LLVM-21.1.8-win64.exe",
        "7a5386c26497db1691f320121e5b113364dd0274b98e55f15f4dbc00c0450113",
    ),
}


def check_destinations():
    for path in (WORK, WORK / "tmp", WORK / "downloads", CEF, LLVM, BLOOD, OUT, APP):
        if not path.resolve().is_relative_to(ROOT):
            raise RuntimeError(f"Build destination outside project: {path}")


def run(*args, cwd=ROOT, **kwargs):
    return subprocess.run([str(x) for x in args], cwd=cwd, check=True, **kwargs)


def fetch(name):
    url, digest = PACKAGES[name]
    archive = WORK / "downloads" / name
    archive.parent.mkdir(parents=True, exist_ok=True)
    if not archive.exists():
        part = archive.with_suffix(".part")
        run("curl.exe", "-fLS", "--retry", "3", "--proto", "=https", url, "-o", part)
        part.replace(archive)
    with archive.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
            raise ValueError(f"SHA-256 mismatch for {archive}")
    return archive


def setup():
    check_destinations()
    for folder in ("tmp", "blood", "cef", "llvm"):
        (WORK / folder).mkdir(parents=True, exist_ok=True)
    os.environ.update({key: str(WORK / "tmp") for key in ("TEMP", "TMP", "TMPDIR")})
    if not BLOOD.exists():
        run("tar.exe", "-xf", fetch("blood.zip"), "-C", WORK / "blood")
    if not all((CEF / filename).is_file() for filename in
               ["Release/libcef.lib", "Release/bootstrap.exe", "Resources/resources.pak", "CREDITS.html"]):
        run("tar.exe", "-xf", fetch("cef.tar.xz"), "--strip-components=1", "-C", CEF)
    if not all((LLVM / exe).is_file() for exe in ("clang-cl.exe", "clang.exe", "lld-link.exe", "llvm-lib.exe")):
        seven = shutil.which("7z") or Path(os.environ["ProgramFiles"]) / "7-Zip/7z.exe"
        run(seven, "x", fetch("llvm.exe"), f"-o{WORK / 'llvm'}", "bin/clang.exe",
            "bin/clang-cl.exe", "bin/lld-link.exe", "bin/llvm-lib.exe",
            "bin/clang++.exe", "bin/clang-format.exe", "bin/*.dll", "lib/clang/*", "-y")
    configure()
    run(BLOOD, "--version")
    run(LLVM / "clang-cl.exe", "--version")


def configure():
    check_destinations()
    if sys.platform != "win32":
        raise OSError("This build targets Windows x64.")
    (WORK / "tmp").mkdir(parents=True, exist_ok=True)
    OUT.mkdir(exist_ok=True)
    pf = Path(os.environ["ProgramFiles(x86)"])
    vswhere = pf / "Microsoft Visual Studio/Installer/vswhere.exe"
    lines = run(vswhere, "-all", "-products", "*", "-requires",
                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-find", "**/Hostx64/x64/cl.exe",
                capture_output=True, text=True).stdout.splitlines()
    if not lines:
        raise RuntimeError("Install Visual Studio C++ Build Tools for x64.")
    vc = Path(lines[0]).parents[3]
    sdk = pf / "Windows Kits/10"
    ver = max((v.name for v in (sdk / "Lib").glob("10.*") if (v / "um/x64/kernel32.lib").exists()),
              key=lambda v: tuple(map(int, v.split("."))))
    inc, lib = sdk / "Include" / ver, sdk / "Lib" / ver
    env = os.environ
    env.update({key: str(WORK / "tmp") for key in ("TEMP", "TMP", "TMPDIR")})
    env.update(
        VCToolsInstallDir=str(vc) + "\\", WindowsSdkDir=str(sdk) + "\\", WindowsSDKVersion=ver + "\\",
        INCLUDE=os.pathsep.join(str(d) for d in [vc / "include", inc / "ucrt", inc / "um", inc / "shared", inc / "winrt"]),
        LIB=os.pathsep.join(str(d) for d in [vc / "lib/x64", lib / "ucrt/x64", lib / "um/x64"]),
        PATH=os.pathsep.join(str(d) for d in [LLVM, BLOOD.parent, vc / "bin/Hostx64/x64", sdk / "bin" / ver / "x64", env["PATH"]]),
        BLOOD_CC=str(LLVM / "clang.exe"), BLOOD_DB=str(WORK / "blood-db"),
        BLOOD_CPU="x86-64", PYTHONDONTWRITEBYTECODE="1", PYTHONUTF8="1",
    )


if __name__ == "__main__":
    setup()
