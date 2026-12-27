"""Compare how much Windows process I/O a session checkpoint needs."""
import argparse
import hashlib
import json
from pathlib import Path
from statistics import median
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from build import FLAGS
from toolchain import LLVM, ROOT, WORK, configure, run
from windows import before_trial


def compile_driver(source, folder):
    if not source.resolve().is_relative_to(ROOT) or source.resolve() != source.absolute():
        raise ValueError("Use a source directory inside the checkout.")
    folder.mkdir()
    inputs = [source / "storage.cpp", source / "storage.h"]
    hashes = {path.name: hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    run(LLVM / "clang-cl.exe", *FLAGS, "/W4", "/WX", f"/I{source}", inputs[0],
        Path(__file__).with_suffix(".cpp").resolve(), cwd=folder)
    run(LLVM / "lld-link.exe", "storage.obj", "session_writes.obj", "winsqlite3.lib", "kernel32.lib",
        "/out:session_writes.exe", "/subsystem:console", cwd=folder)
    return hashes


def sample(folder, key, trial):
    with TemporaryDirectory(dir=folder) as profile:
        output = run(folder / key / "session_writes.exe", profile, cwd=folder,
                     capture_output=True, text=True).stdout
    for line in output.splitlines():
        count, case, written, *values = line.split()
        timings = [float(t) for t in values]
        yield {"build": key, "trial": trial, "tabs": int(count), "case": case,
               "write_bytes": int(written), "ms": timings, "median_ms": median(timings),
               "kib_per_save": round(int(written) / len(timings) / 1024, 3)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, help="Directory with trusted older storage.cpp and storage.h")
    parser.add_argument("--trials", type=int, default=4)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error("Use at least one trial.")
    configure()
    sources = {"current": ROOT / "native"}
    if args.baseline:
        sources["baseline"] = args.baseline.absolute()
    work = WORK / "bench-work"
    if work.resolve() != work:
        raise ValueError("Use the local benchmark output directory.")
    work.mkdir(exist_ok=True)
    runs = []
    with TemporaryDirectory(dir=work) as temp:
        folder = Path(temp)
        hashes = {key: compile_driver(src, folder / key) for key, src in sources.items()}
        for i in range(args.trials):
            for key in (reversed(sources) if i % 2 else sources):
                load = before_trial()
                rows = list(sample(folder, key, i + 1))
                if len(rows) != 9 or any(len(row["ms"]) != 65 for row in rows):
                    raise ValueError("Incomplete session samples")
                runs.extend({**load, **row} for row in rows)
                print(key, "trial", i + 1, "verified", flush=True)
    path = work / time.strftime("writes-%Y%m%d-%H%M%S.json")
    data = {"source_sha256": hashes, "runs": runs, "complete": True}
    path.write_text(json.dumps(data, indent=2), encoding="utf-8")
    print(path.relative_to(ROOT))


if __name__ == "__main__":
    main()
