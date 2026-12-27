"""Build the official CEF C++ wrapper and the Blood desktop application."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import sys
import shutil

from branding import brand
from toolchain import APP, BLOOD, CEF, LLVM, OUT, ROOT, WORK, configure, run

# Remap __FILE__ diagnostics and pass source files relative to the working
# directory below. Clang also uses the input name in anonymous namespace IDs.
FLAGS = ["/nologo", "/std:c++20", "/MT", "/utf-8", "/c", "/EHsc", "/O2",
         "/Brepro", f"/clang:-ffile-prefix-map={ROOT}=.",
         "/DNDEBUG", "/DCEF_API_VERSION=15600", "/DCEF_USE_BOOTSTRAP", "/DNOMINMAX",
         "/DUNICODE", "/D_UNICODE", "/DWIN32_LEAN_AND_MEAN", "/D_WIN32_WINNT=0x0A00",
         "/D_CRT_SECURE_NO_WARNINGS", "/D_ENABLE_EXTENDED_ALIGNED_STORAGE", f"/I{CEF}"]
JOBS = min(8, os.cpu_count() or 2)


def wrapper():
    src = CEF / "libcef_dll"
    target = OUT / "cef_wrapper.lib"
    cache = OUT / "cef"
    cache.mkdir(exist_ok=True)
    sources = sorted(src.rglob("*.cc"))
    if not sources:
        raise RuntimeError("Run python scripts/toolchain.py first.")

    configuration = max(path.stat().st_mtime_ns for path in
                        (Path(__file__), CEF / "include/cef_version.h"))

    def compile_one(file):
        obj = cache / (str(file.relative_to(src)).replace("\\", "_") + ".obj")
        if not obj.exists() or obj.stat().st_mtime_ns < max(file.stat().st_mtime_ns, configuration):
            run(LLVM / "clang-cl.exe", *FLAGS, "/DWRAPPING_CEF_SHARED", "-Wno-undefined-var-template", f"/Fo{obj}",
                file.relative_to(ROOT))
        return obj

    with ThreadPoolExecutor(max_workers=JOBS) as pool:
        objects = list(pool.map(compile_one, sources))
    if not target.exists() or any(o.stat().st_mtime > target.stat().st_mtime for o in objects):
        run(LLVM / "llvm-lib.exe", f"/out:{target}", *(obj.relative_to(ROOT) for obj in objects))
    print(f"CEF wrapper ready ({len(objects)} objects)", flush=True)


def core(test=False):
    def blood(*args):
        run(BLOOD, "--db", os.environ["BLOOD_DB"], *args, cwd=ROOT / "core")

    if test:
        blood("test")
        blood("check")
        blood("lint")
    outputs = [OUT / f"pulse.{ext}" for ext in ("dll", "h", "lib")]
    if any(not p.exists() or any(s.stat().st_mtime > p.stat().st_mtime
                                 for s in (ROOT / "core").glob("*.blood")) for p in outputs):
        blood("build", "pulse", "--emit", "cdylib", "--emit-header", OUT / "pulse.h",
              "-o", OUT / "pulse.dll", "--release")


def copy_changed(src, dst):
    if not dst.exists() or dst.stat().st_mtime != src.stat().st_mtime:
        shutil.copy2(src, dst)


def package():
    APP.mkdir(exist_ok=True, parents=True)
    brand(CEF / "Release/bootstrap.exe", APP / "Blood.exe")
    for file in (CEF / "Release").iterdir():
        if file.suffix in (".dll", ".bin", ".json"):
            copy_changed(file, APP / file.name)
    for file in (CEF / "Resources").iterdir():
        if file.is_file():
            copy_changed(file, APP / file.name)
    (APP / "locales").mkdir(exist_ok=True)
    for lang in ["en-US", "en-GB", "id"]:
        copy_changed(CEF / f"Resources/locales/{lang}.pak", APP / f"locales/{lang}.pak")
    copy_changed(CEF / "LICENSE.txt", APP / "CEF-LICENSE.txt")
    copy_changed(CEF / "CREDITS.html", APP / "CREDITS.html")
    for name in ("LICENSE", "THIRD-PARTY-NOTICES.md", "UNICODE-LICENSE.txt"):
        copy_changed(BLOOD.parents[1] / name, APP / ("BLOOD-" + name))
    for name in ["pulse.dll", "Blood.dll"]:
        copy_changed(OUT / name, APP / name)


def build_native():
    src = ROOT / "native"
    headers = [*src.glob("*.h"), OUT / "pulse.h", Path(__file__)]
    def compile_one(file):
        obj = OUT / f"{file.stem}.obj"
        if not obj.exists() or any(s.stat().st_mtime > obj.stat().st_mtime for s in [file, *headers]):
            run(LLVM / "clang-cl.exe", *FLAGS, "/W4", "/WX", "-Wno-unused-parameter", "-Wno-missing-field-initializers", f"/I{OUT}",
                f"/Fo{obj}", file.relative_to(ROOT))
        return obj

    with ThreadPoolExecutor(max_workers=JOBS) as pool:
        objs = list(pool.map(compile_one, sorted(src.glob("*.cpp"))))
    libs = [OUT / "pulse.lib", OUT / "cef_wrapper.lib", CEF / "Release/libcef.lib"]
    dll = OUT / "Blood.dll"
    if dll.exists() and all(src.stat().st_mtime_ns <= dll.stat().st_mtime_ns for src in [*objs, *libs]):
        return
    run(LLVM / "lld-link.exe", "/dll", "/brepro", "/subsystem:windows", "/opt:ref", "/opt:icf",
        "/dynamicbase", "/nxcompat", "/highentropyva", f"/out:{OUT / 'Blood.dll'}", *objs,
        *libs,
        *[lib + ".lib" for lib in ("kernel32", "user32", "shell32", "advapi32", "ole32",
          "comctl32", "crypt32", "delayimp", "gdi32", "rpcrt4", "shlwapi", "wintrust",
          "ws2_32", "winsqlite3", "dwmapi", "d2d1", "dwrite", "windowscodecs", "uuid",
          "comdlg32", "uxtheme", "oleaut32", "version")])


def tests():
    folder = WORK / "storage-tests"
    folder.mkdir(exist_ok=True)
    run(LLVM / "clang-cl.exe", *FLAGS, "/W4", "/WX", ROOT / "native/storage.cpp",
        ROOT / "tests/storage_tests.cpp", cwd=folder)
    run(LLVM / "lld-link.exe", "storage.obj", "storage_tests.obj", "winsqlite3.lib",
        "kernel32.lib", "/out:storage_tests.exe", "/subsystem:console", cwd=folder)
    run(folder / "storage_tests.exe", folder, cwd=folder)
    run(LLVM / "clang-cl.exe", *FLAGS, "/W4", "/WX", "-Wno-unused-parameter",
        "-Wno-missing-field-initializers", ROOT / "native/canvas.cpp", ROOT / "tests/canvas_tests.cpp",
        cwd=folder)
    run(LLVM / "lld-link.exe", "canvas.obj", "canvas_tests.obj", "ole32.lib", "d2d1.lib", "dwrite.lib", "windowscodecs.lib",
        "uuid.lib", "gdi32.lib", "user32.lib", "kernel32.lib", "/out:canvas_tests.exe",
        "/subsystem:console", cwd=folder)
    run(folder / "canvas_tests.exe", cwd=folder)
    run(LLVM / "clang-cl.exe", *FLAGS, "/W4", "/WX", ROOT / "tests/preference_tests.cpp", cwd=folder)
    run(LLVM / "lld-link.exe", "preference_tests.obj", OUT / "storage.obj", OUT / "preferences.obj",
        OUT / "catalog.obj", OUT / "navigation.obj", OUT / "pulse.lib", OUT / "cef_wrapper.lib",
        CEF / "Release/libcef.lib", "winsqlite3.lib", "kernel32.lib", "user32.lib",
        "/out:preference_tests.exe", "/subsystem:console", cwd=folder)
    run(folder / "preference_tests.exe", folder, cwd=folder,
        env={**os.environ, "PATH": str(APP) + os.pathsep + os.environ["PATH"]})
    for file in sorted((ROOT / "tests").glob("*.py")):
        print("Testing", file.name, flush=True)
        run(sys.executable, "-B", file, "-v")
    run(sys.executable, "-B", "-m", "unittest", "discover", "-s", "benchmarks", "-v")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", action="store_true", help="Check Blood and run native and desktop tests")
    args = parser.parse_args()
    configure()
    core(args.test)
    wrapper()
    build_native()
    package()
    if args.test:
        tests()
    print(f"Ready: {APP / 'Blood.exe'}")
