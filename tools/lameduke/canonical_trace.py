"""LDC0001 extent layout and sparse encoding shared by the converter and controls."""
from __future__ import annotations

import struct

from compare_native import trace_steps
from dos_trace import WIDTHS


LDV = b"LDV0001\0"
LDC = b"LDC0001\0"
LDT = b"LDT0001\0"
RAW_EXTENTS = {**WIDTHS, "fta_quotes": 416}
TAG_EXTENTS = {"script_tags": 6144 * 8, "hittype_tags": 4096 * 5 * 8}
CANONICAL_EXTENTS = {**RAW_EXTENTS, "animateptr": 512 * 12, **TAG_EXTENTS}


def checked_steps(path, demo, magic, extents):
    return trace_steps(path, demo, magic, expected_extents=extents)


def write_header(stream, magic, extents, input_count):
    stream.write(struct.pack("<8sIII", magic, sum(extents.values()), len(extents), input_count))
    for name, size in extents.items():
        label = name.encode("ascii")
        stream.write(struct.pack("<HI", len(label), size) + label)


def write_step(stream, cursor, input8, current, previous):
    stream.write(struct.pack("<I8s", cursor, input8))
    for block in range(0, len(current), 4096):
        end = min(block + 4096, len(current))
        if current[block:end] == previous[block:end]:
            continue
        for page in range(block, end, 256):
            chunk = current[page:page + 256]
            if chunk != previous[page:page + 256]:
                stream.write(struct.pack("<IH", page, len(chunk)) + chunk)
    stream.write(b"\xff" * 4)
