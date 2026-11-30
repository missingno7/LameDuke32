#!/usr/bin/env python3
"""Delete bulky raw validation traces under obj/, keeping one checkpoint baseline.

Raw per-step state traces (.ldv, .ldc, .ldt) and test saves (.lds) are only
needed for the newest validated checkpoint, which the next native comparison
uses as its baseline. Receipts, summaries, logs, schedules, screenshots and
archived executables are always kept. Directory junctions/symlinks are never
followed, so a kept baseline cannot be reached through a link.
"""
import argparse
import os
import stat
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RAW = {".ldv", ".ldc", ".ldt", ".lds"}


def is_link(entry: os.DirEntry) -> bool:
    if entry.is_symlink():
        return True
    try:
        attrs = entry.stat(follow_symlinks=False).st_file_attributes
    except AttributeError:
        return False
    return bool(attrs & stat.FILE_ATTRIBUTE_REPARSE_POINT)


def walk(path: Path):
    stack = [path]
    while stack:
        with os.scandir(stack.pop()) as entries:
            for entry in entries:
                if is_link(entry):
                    continue
                if entry.is_dir(follow_symlinks=False):
                    stack.append(Path(entry.path))
                else:
                    yield entry


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--keep", action="append", default=[], type=Path,
                        help="directory whose raw traces are kept (e.g. obj/checkpoints/<latest>); repeatable")
    parser.add_argument("--root", type=Path, default=ROOT / "obj")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    keep = [str(path.resolve()).lower() + os.sep for path in args.keep]
    freed = count = 0
    for entry in walk(args.root.resolve()):
        if Path(entry.name).suffix.lower() not in RAW:
            continue
        full = os.path.abspath(entry.path)
        if any(full.lower().startswith(prefix) for prefix in keep):
            continue
        size = entry.stat(follow_symlinks=False).st_size
        if not args.dry_run:
            os.remove(full)
        freed += size
        count += 1
    action = "would delete" if args.dry_run else "deleted"
    print(f"{action} {count} raw files, {freed / 2**30:.1f} GiB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
