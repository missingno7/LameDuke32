"""Replay and compare the indexed 320x200 classic presentation of two builds."""
from __future__ import annotations

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

import numpy as np
from PIL import Image

from replay_schedule import read as read_schedule
from replay_shared import add_recording_options, recording_cases


ROOT = Path(__file__).resolve().parents[2]
WIDTH, HEIGHT = 320, 200
MAGIC = b"LDFB0002"
PALETTE_SIZE = 256 * 3
FRAME_SIZE = 1 + PALETTE_SIZE + WIDTH * HEIGHT
OVERLAY_SIZE = WIDTH * HEIGHT // 8
CLASSES = ("unclassified", "hud-overlay", "sprites", "walls-floors", "sky", "palette-only")
PALETTE = CLASSES.index("palette-only")


@dataclass(frozen=True)
class Region:
    recording: str
    category: int
    first: int
    last: int
    rect: tuple[int, int, int, int]
    max_pixels: int = 0
    reason: str = ""

    @property
    def area(self):
        x1, y1, x2, y2 = self.rect
        return np.s_[y1:y2, x1:x2]

    def applies(self, frame):
        return self.first <= frame <= self.last


def read_regions(path, allowlist=False):
    entries = json.loads(path.read_text(encoding="utf-8-sig"))
    if not isinstance(entries, list):
        raise ValueError(f"{path}: expected an array")
    regions = []
    for i, entry in enumerate(entries, 1):
        try:
            expected = {"recording", "class", "frames", "rect"}
            if allowlist:
                expected |= {"reason", "max_pixels"}
            if not isinstance(entry, dict) or set(entry) != expected:
                raise ValueError(f"expected fields {', '.join(sorted(expected))}")
            name, category = entry["recording"], entry["class"]
            if not isinstance(name, str) or not name.strip():
                raise ValueError("recording must be a nonempty ID")
            valid = CLASSES[1:] if allowlist else CLASSES[1:PALETTE]
            if category not in valid:
                raise ValueError(f"class must be one of {', '.join(valid)}")
            frames, rect = entry["frames"], entry["rect"]
            if (not isinstance(frames, list) or len(frames) != 2 or
                any(type(n) is not int for n in frames) or not 1 <= frames[0] <= frames[1]):
                raise ValueError("frames must be a positive inclusive range")
            if (not isinstance(rect, list) or len(rect) != 4 or
                any(type(n) is not int for n in rect) or
                not (0 <= rect[0] < rect[2] <= WIDTH and 0 <= rect[1] < rect[3] <= HEIGHT)):
                raise ValueError("rect must be a nonempty half-open rectangle within 320x200")
            limit, reason = entry.get("max_pixels", 0), entry.get("reason", "")
            if allowlist and (type(limit) is not int or
                              not 1 <= limit <= (rect[2] - rect[0]) * (rect[3] - rect[1]) or
                              not isinstance(reason, str) or not reason.strip()):
                raise ValueError("a rule needs a reason and a positive max_pixels within the rectangle area")
            regions.append(Region(name, CLASSES.index(category), *frames, tuple(rect), limit, reason))
        except ValueError as error:
            raise ValueError(f"{path}: entry {i}: {error}") from error
    return regions


def frame_keys(schedule):
    counts = Counter()
    for row in schedule:
        key = (row["cursor"], row["totalclock"], row["lockclock"])
        counts[key] += 1
        yield (*key, counts[key])


def read_frame(stream, frame, reference=False):
    size = FRAME_SIZE + (OVERLAY_SIZE if reference else 0)
    expected_offset = len(MAGIC) + (frame - 1) * size
    if stream.tell() != expected_offset:
        stream.seek(expected_offset)
    record = stream.read(size)
    if len(record) != size or record[0] not in ((0, 1) if reference else (0,)):
        raise ValueError(f"{stream.name}: invalid frame {frame}")
    palette = np.frombuffer(record, dtype=np.uint8, count=PALETTE_SIZE, offset=1).reshape(256, 3)
    indexed = np.frombuffer(record, dtype=np.uint8, count=WIDTH * HEIGHT,
                            offset=1 + PALETTE_SIZE).reshape(HEIGHT, WIDTH)
    return palette, indexed, record[0], record[FRAME_SIZE:]


def verify_stream(stream, count, reference=False):
    expected = len(MAGIC) + count * (FRAME_SIZE + (OVERLAY_SIZE if reference else 0))
    if Path(stream.name).stat().st_size != expected or stream.read(len(MAGIC)) != MAGIC:
        raise ValueError(f"{stream.name}: invalid header or length for {count} schedule rows")


def classify(diff, same_index, frame, regions, planar, overlay):
    labels = np.zeros(diff.shape, dtype=np.uint8)
    for region in regions:
        if region.applies(frame):
            assigned = labels[region.area]
            if np.any((assigned != 0) & (assigned != region.category)):
                raise ValueError(f"overlapping region classes at frame {frame} of {region.recording}")
            assigned[:] = region.category
    hud = np.unpackbits(np.frombuffer(overlay, dtype=np.uint8), bitorder="little").reshape(diff.shape)
    labels[planar | hud.astype(bool)] = CLASSES.index("hud-overlay")
    labels[diff & same_index] = PALETTE
    return labels


def explained_pixels(diff, labels, frame, rules):
    allowed = np.zeros_like(diff)
    reasons = []
    for rule in rules:
        if rule.applies(frame):
            pixels = diff[rule.area] & (labels[rule.area] == rule.category)
            count = np.count_nonzero(pixels)
            if 0 < count <= rule.max_pixels:
                allowed[rule.area] |= pixels
                reasons.append(rule.reason)
    return int(np.count_nonzero(allowed)), reasons


def triptych(path, ref, port, diff, same_index):
    # Keep subtle RGB changes visible and distinguish fixed-index palette changes.
    rgb_diff = np.zeros_like(ref)
    rgb_diff[diff & same_index] = (32, 96, 176)
    rgb_diff[diff & ~same_index] = (255, 255, 255)
    Image.fromarray(np.concatenate((ref, port, rgb_diff), axis=1)).save(path)


def compare(reference, module, output, regions, rules, png_count):
    schedules = [read_schedule(path / "schedule.tsv") for path in (reference, module)]
    ref_rows, mod_rows = schedules
    mod_keys = dict(zip(frame_keys(mod_rows), mod_rows))
    missing, frames = [], []
    totals = Counter()
    first = first_unexplained = None
    palette_mismatches = changed_frames = unexplained_frames = planar_frames = 0
    previous_palette_pair = None
    with (reference / "frames.fb").open("rb") as ref, (module / "frames.fb").open("rb") as mod:
        verify_stream(ref, len(ref_rows), reference=True)
        verify_stream(mod, len(mod_rows))
        for key, row in zip(frame_keys(ref_rows), ref_rows):
            frame = row["frame"]
            other = mod_keys.pop(key, None)
            if other is None:
                missing.append(row)
                frames.append({**row, "module_frame": None, "pixels": None})
                continue
            ref_pal, ref_idx, planar, overlay = read_frame(ref, frame, reference=True)
            mod_pal, mod_idx, _, _ = read_frame(mod, other["frame"])
            planar_frames += planar
            palette_pair = (ref_pal.tobytes(), mod_pal.tobytes())
            if palette_pair != previous_palette_pair:
                same_color = np.all(ref_pal[:, None, :] == mod_pal[None, :, :], axis=2)
                same_palette = palette_pair[0] == palette_pair[1]
                previous_palette_pair = palette_pair
            diff = ~same_color[ref_idx, mod_idx]
            count = int(np.count_nonzero(diff))
            entry = {**row, "module_frame": other["frame"], "pixels": count}
            frames.append(entry)
            if planar:
                entry["reference_planar"] = True
            palette_mismatches += not same_palette
            if not count:
                continue
            changed_frames += 1
            same_index = ref_idx == mod_idx
            labels = classify(diff, same_index, frame, regions, bool(planar), overlay)
            counts = {CLASSES[i]: int(value) for i, value in
                      enumerate(np.bincount(labels[diff], minlength=len(CLASSES))) if value}
            totals.update(counts)
            explained, reasons = explained_pixels(diff, labels, frame, rules)
            ys, xs = np.nonzero(diff)
            entry.update(regions=counts, palette_changed=not same_palette,
                         index_pixels=int(np.count_nonzero(diff & ~same_index)),
                         bounds=[int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1],
                         unexplained=count - explained)
            if reasons:
                entry["reviewed_reasons"] = reasons
            if first is None:
                first = entry
            if count > explained:
                unexplained_frames += 1
                if first_unexplained is None:
                    first_unexplained = entry
            if changed_frames <= png_count:
                triptych(output / f"frame-{frame:05d}.png", ref_pal[ref_idx], mod_pal[mod_idx], diff, same_index)
    schedule_equal = ref_rows == mod_rows
    return {
        "status": "pass" if schedule_equal and not unexplained_frames else "fail",
        "first_difference": first, "first_unexplained": first_unexplained,
        "reference_frames": len(ref_rows), "module_frames": len(mod_rows),
        "differing_frames": changed_frames, "unexplained_frames": unexplained_frames,
        "palette_changed_frames": palette_mismatches, "reference_planar_frames": planar_frames,
        "pixels_by_class": dict(totals),
        "schedule_equal": schedule_equal, "reference_only": missing, "module_only": list(mod_keys.values()),
        "frames": frames,
    }


def capture(exe, assets, work, case, module, timeout, steps):
    _, demo, aliases, debug = case
    user = work / "user"
    user.mkdir(parents=True)
    for alias in aliases:
        shutil.copyfile(demo.parent / alias, user / alias)
    command = [str(exe), "--headless", "--data", str(assets), "--userdir", str(user),
               "--demo", str(user / demo.name if aliases else demo),
               "--schedule-out", str(work / "schedule.tsv"), "--framebuffer-out", str(work / "frames.fb")]
    if module:
        command.append("--classic")
    if debug:
        command.append("--debug")
    if steps:
        command.extend(("--steps", str(steps)))
    result = subprocess.run(command, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            timeout=timeout)
    if result.returncode:
        raise ValueError(f"{exe.name} exited {result.returncode}\n{result.stdout.decode(errors='replace')}")


def write_json(path, value):
    path.write_text(json.dumps(value, separators=(",", ":")) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, default=ROOT / "lameduke32.exe")
    parser.add_argument("--oracle", type=Path, default=ROOT / "lameduke32-reference.exe")
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True, help="empty or new output directory")
    parser.add_argument("--allowlist", type=Path, default=ROOT / "docs/lameduke/FB_ALLOWLIST.json")
    parser.add_argument("--regions", type=Path, help="reference screen rectangles with reviewed layer labels")
    parser.add_argument("--diff-pngs", type=int, default=3, help="first N differing frames per recording")
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--timeout", type=int, default=180, help="seconds per executable per recording")
    parser.add_argument("--steps", type=int, help="optional simulation step limit for a capture smoke test")
    add_recording_options(parser)
    args = parser.parse_args()
    if (args.jobs < 1 or args.timeout < 1 or args.diff_pngs < 0 or
        (args.steps is not None and not 1 <= args.steps <= 0xffffffff)):
        parser.error("jobs, timeout and steps must be positive, and diff-pngs must be nonnegative")
    if args.all and not args.capture_root:
        parser.error("--all requires --capture-root")
    port, oracle, assets, output = (getattr(args, key).resolve()
                                    for key in ("port", "oracle", "assets", "output"))
    capture_root = args.capture_root.resolve() if args.capture_root else None
    if not all(exe.is_file() for exe in (port, oracle)):
        parser.error("both executables must exist")
    if not assets.is_dir() or (capture_root and not capture_root.is_dir()):
        parser.error("assets and capture root must exist")
    if any(output.is_relative_to(path) or path.is_relative_to(output)
           for path in (assets, capture_root) if path):
        parser.error("--output must be separate from assets and original capture inputs")
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error("--output must be new or empty")
    try:
        cases = recording_cases(parser, args, assets, capture_root)
        regions = read_regions(args.regions) if args.regions else []
        rules = read_regions(args.allowlist, allowlist=True)
    except (OSError, ValueError, KeyError) as error:
        parser.error(str(error))
    output.mkdir(parents=True, exist_ok=True)

    def run(case):
        name = case[0]
        result_dir = output / name
        result_dir.mkdir()
        try:
            with tempfile.TemporaryDirectory(prefix="capture-", dir=output) as temporary:
                reference, module = (Path(temporary) / side for side in ("reference", "module"))
                for exe, work, is_module in ((oracle, reference, False), (port, module, True)):
                    capture(exe, assets, work, case, is_module, args.timeout, args.steps)
                result = compare(reference, module, result_dir,
                                 [item for item in regions if item.recording == name],
                                 [item for item in rules if item.recording == name], args.diff_pngs)
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            result = {"status": "error", "error": str(error)}
        write_json(result_dir / "frames.json", result)
        first = result.get("first_difference")
        print(name, result["status"],
              result.get("error") or (f"frame {first['frame']}: {first['pixels']} pixels" if first else ""),
              flush=True)
        return name, {key: value for key, value in result.items() if key != "frames"}

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = dict(pool.map(run, cases))
    write_json(output / "results.json", results)
    return int(any(result["status"] != "pass" for result in results.values()))


if __name__ == "__main__":
    raise SystemExit(main())
