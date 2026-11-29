"""Cross-check the local EXEV reader against the reconstruction's reference reader."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sys


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-work", type=Path, required=True,
                        help="read-only reconstruction exe work root")
    parser.add_argument("--demo", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True,
                        help="DOS observer trial directory containing steps.bin")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    # Never write __pycache__ files into the read-only reconstruction checkout.
    sys.dont_write_bytecode = True
    work = args.reference_work.resolve()
    recon = next((parent for parent in (work, *work.parents)
                  if (parent / "tools" / "exe" / "compare_state.py").is_file()), None)
    if recon is None:
        raise SystemExit("cannot locate reconstruction tools from --reference-work")
    os.environ["LAMEDUKE_EXE_WORK"] = str(work)
    local_tools = Path(__file__).resolve().parent
    sys.path.insert(0, str(local_tools))
    sys.path.insert(0, str(recon / "tools" / "exe"))
    sys.path.insert(0, str(recon / "tools"))

    import dos_trace as local
    import compare_state as reference

    local_symbols, local_base = local.symbols(work)
    reference_symbols, reference_base = reference.symbols("original")
    if local.WIDTHS != reference.WIDTHS:
        raise AssertionError("local DOS extent widths differ from compare_state.WIDTHS")
    if local.FIELDS != reference.FIELDS:
        raise AssertionError("local DOS field catalogue differs from compare_state.FIELDS")
    if local_base != reference_base:
        raise AssertionError(f"object-2 bases differ: {local_base:#x} vs {reference_base:#x}")
    symbol_differences = {
        name: {"local": local_symbols.get(name), "reference": reference_symbols.get(name)}
        for name in local.WIDTHS
        if local_symbols.get(name) != reference_symbols.get(name)
    }
    if symbol_differences:
        raise AssertionError(f"symbol bases differ: {symbol_differences}")

    from itertools import zip_longest
    pair_count = 0
    state_size = None
    for local_row, reference_row in zip_longest(
            local.steps(args.reference, args.demo),
            reference.steps(args.reference, args.demo)):
        if local_row is None or reference_row is None:
            raise AssertionError(f"reader step counts differ after {pair_count} paired steps")
        local_cursor, local_state = local_row
        reference_cursor, reference_state = reference_row
        if local_cursor != reference_cursor:
            raise AssertionError(f"cursor mismatch: {local_cursor} vs {reference_cursor}")
        if local_state != reference_state:
            first = next((i for i, (x, y) in enumerate(zip(local_state, reference_state)) if x != y), None)
            raise AssertionError(f"full state differs at cursor {local_cursor}, object byte {first}")
        state_size = len(local_state)
        pair_count += 1

    report = {
        "status": "pass",
        "demo": str(args.demo.resolve()),
        "reference_capture": str(args.reference.resolve()),
        "paired_steps": pair_count,
        "object2_bytes_per_state": state_size,
        "extent_count": len(local.WIDTHS),
        "extent_widths_equal": True,
        "field_catalogues_equal": True,
        "compared_field_symbol_bases_equal": True,
        "complete_state_bytes_equal_each_step": True,
        "provenance_sha256": {
            "local_reader": sha256(local_tools / "dos_trace.py"),
            "reference_reader": sha256(recon / "tools" / "exe" / "compare_state.py"),
            "reference_fields": sha256(recon / "tools" / "exe" / "fields.py"),
            "demo": sha256(args.demo.resolve()),
            "dos_steps": sha256(args.reference / "steps.bin"),
        },
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
