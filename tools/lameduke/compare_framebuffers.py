"""Replay and compare the indexed 320x200 classic presentation of two builds."""
from __future__ import annotations

import argparse
import base64
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import zlib

import numpy as np
from PIL import Image
from scipy import ndimage

from replay_schedule import read as read_schedule
from replay_shared import add_recording_options, recording_cases, replay_command


ROOT = Path(__file__).resolve().parents[2]
WIDTH, HEIGHT = 320, 200
MAGIC = b"LDFB0002"
PALETTE_SIZE = 256 * 3
FRAME_SIZE = 1 + PALETTE_SIZE + WIDTH * HEIGHT
OVERLAY_SIZE = WIDTH * HEIGHT // 8
CLASSES = ("unclassified", "hud-overlay", "sprites", "walls-floors", "sky", "palette-only")
PALETTE = CLASSES.index("palette-only")
DOCS = ROOT / "docs/lameduke"
BASELINE = DOCS / "FB_BASELINE.json"
ALLOWLIST = DOCS / "FB_ALLOWLIST.proposed.json"
HIGH_CONTRAST = 64
LARGE_REGION = 64
REGION_TOLERANCE = 24
FRACTION_TOLERANCE = 0.002
CELL = 16
CELLS_X, CELLS_Y = WIDTH // CELL, (HEIGHT + CELL - 1) // CELL
CELL_BYTES = (CELLS_X * CELLS_Y + 7) // 8
PERCENTILES = ("p50", "p99", "max")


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
    return allowed, reasons


def triptych(path, ref, port, diff, same_index):
    # Keep subtle RGB changes visible and distinguish fixed-index palette changes.
    rgb_diff = np.zeros_like(ref)
    rgb_diff[diff & same_index] = (32, 96, 176)
    rgb_diff[diff & ~same_index] = (255, 255, 255)
    Image.fromarray(np.concatenate((ref, port, rgb_diff), axis=1)).save(path)


def components(mask):
    labels, _ = ndimage.label(mask)
    sizes = np.bincount(labels.ravel())
    sizes[0] = 0
    return int(sizes.max()), sizes[labels] >= LARGE_REGION


def footprint(mask):
    cells = np.zeros((CELLS_Y, CELLS_X), dtype=bool)
    y, x = np.nonzero(mask)
    cells[y // CELL, x // CELL] = True
    return np.packbits(cells).tobytes()


def unpack_footprint(data):
    cells = np.unpackbits(np.frombuffer(data, dtype=np.uint8), count=CELLS_X * CELLS_Y)
    return cells.reshape(CELLS_Y, CELLS_X).repeat(CELL, 0).repeat(CELL, 1)[:HEIGHT].astype(bool)


def summarize(values):
    if not values:
        return []
    return [round(float(value), 8) for value in np.percentile(values, (50, 99, 100), method="higher")]


def encode_witnesses(witnesses):
    return base64.b64encode(zlib.compress(b"".join(witnesses), 9)).decode("ascii")


def decode_witnesses(baseline):
    raw = zlib.decompress(base64.b64decode(baseline["witnesses"], validate=True))
    if len(raw) != baseline["frames"] * (2 + CELL_BYTES):
        raise ValueError("invalid baseline witness length")
    return raw


def compare(reference, module, output, regions, rules, png_count, baseline=None, calibrate=False):
    schedules = [read_schedule(path / "schedule.tsv") for path in (reference, module)]
    ref_rows, mod_rows = schedules
    mod_keys = dict(zip(frame_keys(mod_rows), mod_rows))
    missing, frames = [], []
    totals = Counter()
    first = first_unexplained = None
    palette_mismatches = changed_frames = unexplained_frames = planar_frames = 0
    previous_palette_pair = None
    witnesses, regressions = [], []
    expected = decode_witnesses(baseline) if baseline else None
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
            # Recover DAC codes whether the exporter scales by 255/63 or shifts.
            ref_pal = ref_pal >> 2
            mod_pal = mod_pal >> 2
            palette_pair = (ref_pal.tobytes(), mod_pal.tobytes())
            if palette_pair != previous_palette_pair:
                contrast = np.abs(ref_pal[:, None, :].astype(np.int16) - mod_pal[None, :, :]).max(axis=2)
                same_palette = palette_pair[0] == palette_pair[1]
                previous_palette_pair = palette_pair
            contrast_pixels = contrast[ref_idx, mod_idx]
            same_index = ref_idx == mod_idx
            # The planar automap uses its own VGA palette. Its indices belong
            # to a different color space from the module's game-palette map.
            changed = contrast_pixels != 0 if planar else ~same_index
            diff = changed | (contrast_pixels != 0)
            count = int(np.count_nonzero(diff))
            entry = {**row, "module_frame": other["frame"], "pixels": count}
            frames.append(entry)
            if planar:
                entry["reference_planar"] = True
            palette_mismatches += not same_palette
            allowed = np.zeros_like(diff)
            if count:
                labels = classify(diff, same_index & (contrast_pixels != 0), frame, regions, bool(planar), overlay)
                allowed, reasons = explained_pixels(diff, labels, frame, rules)
                if reasons:
                    entry["reviewed_reasons"] = reasons
            high = (contrast_pixels >= HIGH_CONTRAST // 4) & ~allowed
            largest, large_mask = components(high) if np.any(high) else (0, high)
            fraction = np.count_nonzero(changed & ~allowed) / (WIDTH * HEIGHT)
            entry.update(changed_fraction=fraction, largest_high_contrast=largest)
            if calibrate:
                witnesses.append(largest.to_bytes(2, "little") + footprint(large_mask))
            if expected and frame <= baseline["frames"] and largest >= LARGE_REGION:
                start = (frame - 1) * (2 + CELL_BYTES)
                old_largest = int.from_bytes(expected[start:start + 2], "little")
                old_footprint = unpack_footprint(expected[start + 2:start + 2 + CELL_BYTES])
                new_largest, _ = components(high & ~old_footprint)
                if new_largest >= LARGE_REGION or largest > old_largest + REGION_TOLERANCE:
                    regressions.append({"frame": frame, "largest": largest, "baseline": old_largest,
                                        "outside_baseline": new_largest})
            if not count:
                continue
            changed_frames += 1
            counts = {CLASSES[i]: int(value) for i, value in
                      enumerate(np.bincount(labels[diff], minlength=len(CLASSES))) if value}
            totals.update(counts)
            explained = int(np.count_nonzero(allowed))
            ys, xs = np.nonzero(diff)
            entry.update(regions=counts, palette_changed=not same_palette,
                         index_pixels=int(np.count_nonzero(diff & ~same_index)),
                         bounds=[int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1],
                         unexplained=count - explained)
            if first is None:
                first = entry
            if count > explained:
                unexplained_frames += 1
                if first_unexplained is None:
                    first_unexplained = entry
            if (changed_frames <= png_count or
                (regressions and regressions[-1]["frame"] == frame and len(regressions) <= png_count)):
                triptych(output / f"frame-{frame:05d}.png", ref_pal[ref_idx] << 2, mod_pal[mod_idx] << 2,
                         diff, same_index)
    schedule_equal = ref_rows == mod_rows
    metrics = {name: summarize([entry[name] for entry in frames if name in entry])
               for name in ("changed_fraction", "largest_high_contrast")}
    metric_regressions = {}
    if baseline:
        for name, tolerance in (("changed_fraction", FRACTION_TOLERANCE),
                                ("largest_high_contrast", REGION_TOLERANCE)):
            for percentile, observed, previous in zip(PERCENTILES, metrics[name], baseline[name]):
                if observed > previous + tolerance:
                    metric_regressions[f"{name}.{percentile}"] = {"observed": observed, "baseline": previous}
    complete = bool(frames) and (baseline is None or len(frames) == baseline["frames"])
    return {
        "status": "pass" if complete and schedule_equal and not (regressions or metric_regressions) else "fail",
        "metrics": metrics, "metric_regressions": metric_regressions, "region_regressions": regressions,
        **({"witnesses": encode_witnesses(witnesses)} if calibrate else {}),
        "first_difference": first, "first_unexplained": first_unexplained,
        "reference_frames": len(ref_rows), "module_frames": len(mod_rows),
        "differing_frames": changed_frames, "unexplained_frames": unexplained_frames,
        "palette_changed_frames": palette_mismatches, "reference_planar_frames": planar_frames,
        "pixels_by_class": dict(totals),
        "schedule_equal": schedule_equal, "reference_only": missing, "module_only": list(mod_keys.values()),
        "frames": frames,
    }


def capture(exe, assets, work, case, module, timeout, steps):
    command = replay_command(exe, assets, work / "user", case)
    command.extend(("--schedule-out", str(work / "schedule.tsv"),
                    "--framebuffer-out", str(work / "frames.fb")))
    if module:
        command.append("--classic")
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
    parser.add_argument("--allowlist", type=Path, default=ALLOWLIST)
    baseline_options = parser.add_mutually_exclusive_group()
    baseline_options.add_argument("--baseline", type=Path, default=BASELINE)
    baseline_options.add_argument("--write-baseline", type=Path, help="calibrate from all 83 complete recordings")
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
    if args.write_baseline and (not args.all or args.steps):
        parser.error("--write-baseline requires --all and complete recordings")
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
        rules = read_regions(args.allowlist, allowlist=True)
        # A reviewed rectangle provides its own otherwise-unavailable world layer.
        regions = read_regions(args.regions) if args.regions else [rule for rule in rules if rule.category < PALETTE]
        baseline = None
        if not (args.write_baseline or args.steps):
            manifest = json.loads(args.baseline.read_text(encoding="utf-8"))
            if manifest["version"] != 1 or manifest["percentiles"] != list(PERCENTILES):
                raise ValueError("unsupported framebuffer baseline format")
            baseline = manifest["recordings"]
            missing = {case[0] for case in cases} - baseline.keys()
            if missing:
                raise ValueError(f"baseline missing recordings: {', '.join(sorted(missing))}")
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
                                 [item for item in rules if item.recording == name], args.diff_pngs,
                                 baseline[name] if baseline is not None else None, bool(args.write_baseline))
        except (OSError, ValueError, KeyError, zlib.error, subprocess.SubprocessError) as error:
            result = {"status": "error", "error": str(error)}
        write_json(result_dir / "frames.json", result)
        first = result.get("first_difference")
        print(name, result["status"],
              result.get("error") or (f"frame {first['frame']}: {first['pixels']} pixels" if first else ""),
              flush=True)
        return name, {key: value for key, value in result.items() if key != "frames"}

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = dict(pool.map(run, cases))
    if args.write_baseline and len(results) == 83 and all(row["status"] == "pass" for row in results.values()):
        metadata = {"version": 1, "percentiles": PERCENTILES,
                    "port_sha256": hashlib.sha256(port.read_bytes()).hexdigest(),
                    "reference_sha256": hashlib.sha256(oracle.read_bytes()).hexdigest()}
        header = json.dumps(metadata, separators=(",", ":"))
        lines = [header[:-1] + ',"recordings":{']
        for name, result in results.items():
            row = {"frames": result["reference_frames"], **result["metrics"], "witnesses": result.pop("witnesses")}
            lines.append(f'{json.dumps(name)}:{json.dumps(row, separators=(",", ":"))},')
        lines[-1] = lines[-1].removesuffix(",")
        args.write_baseline.write_text("\n".join((*lines, "}}", "")), encoding="utf-8")
    write_json(output / "results.json", results)
    return int(any(result["status"] != "pass" for result in results.values()) or bool(args.write_baseline and len(results) != 83))


if __name__ == "__main__":
    raise SystemExit(main())
