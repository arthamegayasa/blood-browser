"""Create a portable Windows ZIP from exactly the expected release files."""
import hashlib
from pathlib import Path
import shutil
import stat
import zipfile

from branding import VERSION, project_path, staging
from toolchain import APP

FILES = frozenset({
    "Blood.exe", "Blood.dll", "pulse.dll",
    "BLOOD-LICENSE", "BLOOD-THIRD-PARTY-NOTICES.md", "BLOOD-UNICODE-LICENSE.txt",
    "CEF-LICENSE.txt", "CREDITS.html",
    "chrome_100_percent.pak", "chrome_200_percent.pak", "chrome_elf.dll",
    "d3dcompiler_47.dll", "dxcompiler.dll", "icudtl.dat", "libcef.dll", "resources.pak",
    "v8_context_snapshot.bin", "vk_swiftshader.dll", "vk_swiftshader_icd.json", "vulkan-1.dll",
    "locales/en-GB.pak", "locales/en-US.pak", "locales/id.pak",
})


def _validate(app):
    """Reject unknown directories before walking them, including empty profiles."""
    def check(path, directory=False):
        info = path.lstat()
        if info.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError(f"Link or junction in release: {path}")
        if directory:
            if not stat.S_ISDIR(info.st_mode):
                raise ValueError(f"Expected directory: {path}")
        elif not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or not info.st_size:
            raise ValueError(f"Expected a nonempty, standalone file: {path}")

    check(app, directory=True)
    found = set()
    for folder in (app, app / "locales"):
        for path in folder.iterdir():
            name = path.relative_to(app).as_posix()
            if name == "locales":
                check(path, directory=True)
            elif name in FILES:
                check(path)
                found.add(name)
            else:
                raise ValueError(f"Unexpected release item: {name}")
        if folder == app and not (app / "locales").is_dir():
            raise ValueError("Missing locales directory")
    if found != FILES:
        raise ValueError(f"Missing release files: {sorted(FILES - found)}")


def package(app: Path = APP) -> Path:
    project_path(app)
    _validate(app)
    version = ".".join(map(str, VERSION[:3]))
    output = app.parent / f"Blood-Browser-{version}-windows-x64.zip"
    checksum = output.with_suffix(".zip.sha256")
    project_path(output)
    project_path(checksum)
    with staging() as folder:
        archive = Path(folder) / output.name
        with zipfile.ZipFile(archive, "w") as writer:
            for name in sorted(FILES):
                # Use fixed timestamps, no paths or local filesystem metadata.
                entry = zipfile.ZipInfo("Blood/" + name)
                entry.compress_type = zipfile.ZIP_DEFLATED
                with (app / name).open("rb") as src, writer.open(entry, "w") as dst:
                    shutil.copyfileobj(src, dst, 1024 * 1024)
        _validate(app)
        with zipfile.ZipFile(archive) as reader:
            if reader.namelist() != sorted("Blood/" + n for n in FILES) or reader.testzip():
                raise ValueError("ZIP verification failed")
        with archive.open("rb") as file:
            digest = hashlib.file_digest(file, "sha256").hexdigest()
        sidecar = Path(folder) / checksum.name
        sidecar.write_text(f"{digest}  {output.name}\n", encoding="ascii", newline="\n")
        archive.replace(output)
        sidecar.replace(checksum)
    return output


if __name__ == "__main__":
    print(package())
