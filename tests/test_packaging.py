"""Exercise the Windows resource and archive steps with isolated test copies."""
import ctypes as ct
from ctypes import wintypes as win
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))

from branding import brand
from package import FILES, package


def resource(path, kind, name):
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    kernel.LoadLibraryExW.restype = kernel.FindResourceW.restype = win.HANDLE
    kernel.LoadResource.restype = kernel.LockResource.restype = win.HANDLE
    module = win.HANDLE(kernel.LoadLibraryExW(str(path), None, 2 | 32))
    if not module:
        raise ct.WinError(ct.get_last_error())
    try:
        key = win.HANDLE(kernel.FindResourceW(module, name, kind))
        size = kernel.SizeofResource(module, key)
        data = win.HANDLE(kernel.LoadResource(module, key))
        pointer = kernel.LockResource(data)
        if not pointer or size <= 0:
            raise ct.WinError(ct.get_last_error())
        return ct.string_at(pointer, size)
    finally:
        kernel.FreeLibrary(module)


class Packaging(unittest.TestCase):
    def setUp(self):
        base = ROOT / ".scratch/branding"
        base.mkdir(parents=True, exist_ok=True)
        scratch = tempfile.TemporaryDirectory(dir=base)
        self.addCleanup(scratch.cleanup)
        self.app = Path(scratch.name) / "Blood"
        (self.app / "locales").mkdir(parents=True)

    def test_application_binaries_do_not_contain_the_build_directory(self):
        for name in ("Blood.exe", "Blood.dll", "pulse.dll"):
            data = (ROOT / "dist" / "Blood" / name).read_bytes()
            for path in (str(ROOT), ROOT.as_posix()):
                for encoding in ("utf-8", "utf-16le"):
                    with self.subTest(file=name, encoding=encoding):
                        self.assertEqual(data.count(path.encode(encoding)), 0)

    def test_logo_version_and_bootstrap_data(self):
        source = ROOT / ".scratch/cef/Release/bootstrap.exe"
        target = self.app / "Blood.exe"
        brand(source, target)
        self.assertEqual(resource(target, 14, 101), resource(target, 14, 32512))
        self.assertNotEqual(resource(target, 3, 1), resource(source, 3, 1))
        for text in ("Blood Browser", "Blood.exe", "0.1.0.0"):
            self.assertIn(text.encode("utf-16le"), resource(target, 16, 1))
        for kind, name in [(5, 200), (6, 7), (6, 14), (6, 15), (10, "CEF_REVOCATION_LIST"), (24, 1)]:
            self.assertEqual(resource(target, kind, name), resource(source, kind, name))

    def test_refuse_unknown_bootstrap_without_touching_existing_exe(self):
        source = self.app / "bootstrap.exe"
        source.write_bytes(b"unknown")
        target = self.app / "Blood.exe"
        target.write_bytes(b"last build")
        with self.assertRaises(ValueError):
            brand(source, target)
        self.assertEqual(target.read_bytes(), b"last build")

    def test_exact_tree_and_checksum(self):
        for name in FILES:
            (self.app / name).write_bytes(name.encode("ascii"))
        archive = package(self.app)
        with zipfile.ZipFile(archive) as z:
            self.assertEqual(z.namelist(), sorted(f"Blood/{name}" for name in FILES))
            self.assertIsNone(z.testzip())
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        self.assertEqual(Path(str(archive) + ".sha256").read_text(), f"{digest}  {archive.name}\n")

    def test_refuse_missing_files_and_profile_data(self):
        for name in FILES - {"pulse.dll"}:
            (self.app / name).write_bytes(b"test")
        with self.assertRaises(ValueError):
            package(self.app)
        (self.app / "pulse.dll").write_bytes(b"test")
        (self.app / "locales/browser.sqlite3").write_bytes(b"private")
        with self.assertRaises(ValueError):
            package(self.app)
        (self.app / "locales/browser.sqlite3").unlink()
        (self.app / "Web").mkdir()
        with self.assertRaises(ValueError):
            package(self.app)
        self.assertFalse(list(self.app.parent.glob("*.zip*")))


if __name__ == "__main__":
    unittest.main()
