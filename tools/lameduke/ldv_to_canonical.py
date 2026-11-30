"""Convert current x86 LDV0001 plus its LDT0001 provenance to LDC0001."""
from __future__ import annotations

import argparse
from itertools import zip_longest
from pathlib import Path
import struct
from tempfile import NamedTemporaryFile

from canonical_trace import (CANONICAL_EXTENTS, LDC, LDT, LDV, RAW_EXTENTS, TAG_EXTENTS,
                             checked_steps, write_header, write_step)
from dos_trace import demo_count


SCRIPT_BASE = 0x0026B6C8
SCRIPT_WORDS = 6144


class SlotConverter:
    def __init__(self, positions):
        addresses = {name: address for name, (_, address) in positions.items()}
        if addresses["script"] != SCRIPT_BASE:
            raise ValueError("LDV0001 predates the historical CON storage boundary")

        self.animation = {0: (0, 0, 0)}
        for name, kind, stride, fields in (
            ("sector", 1, 37, ((12, 4), (16, 5))),
            ("wall", 2, 35, ((0, 1), (4, 2))),
            ("sprite", 3, 38, ((0, 1), (4, 2), (8, 3))),
        ):
            for index in range(RAW_EXTENTS[name] // stride):
                for offset, field in fields:
                    self.add_target(addresses[name] + stride * index + offset, (kind, index, field))
        tail = addresses["sector"] + RAW_EXTENTS["sector"] - 37
        self.add_target(tail + 2, (4, 0, 1))
        self.add_target(tail + 6, (4, 0, 2))

        self.music = {0: 0}
        for name, first in (("music_fn", 1), ("env_music_fn", 41)):
            for row in range(RAW_EXTENTS[name] // 13):
                address = addresses[name] + 13 * row
                if address in self.music or address > 0xffffffff:
                    raise ValueError("ambiguous LDV0001 song address")
                self.music[address] = first + row
        if not addresses["typemessage"]:
            raise ValueError("invalid typing buffer address")
        self.quotes = {0: 0, addresses["typemessage"]: 1}
        self.checked_tags = {}

    def add_target(self, address, target):
        if address in self.animation or address > 0xffffffff:
            raise ValueError("ambiguous LDV0001 animation address")
        self.animation[address] = target

    def players(self, data):
        players = bytearray(data)
        for row in range(17):
            slot = row * 176 + 134
            word, = struct.unpack_from("<I", players, slot)
            if word not in self.music:
                raise ValueError(f"ps[{row}].music has invalid LDV0001 address {word:#x}")
            struct.pack_into("<I", players, slot, self.music[word])
        return bytes(players)

    def animations(self, data, count):
        if not 0 <= count <= 512:
            raise ValueError(f"invalid animation count {count}")
        targets = bytearray()
        for slot, (word,) in enumerate(struct.iter_unpack("<I", data)):
            if word not in self.animation or (word == 0 and slot < count):
                raise ValueError(f"animateptr[{slot}] has invalid LDV0001 address {word:#x}")
            targets.extend(struct.pack("<III", *self.animation[word]))
        return targets

    def validate_tags(self, name, bits, tags):
        # Retain only the most recently validated pair for each block.
        for offset in range(0, len(bits), 2048):
            key = (name, offset)
            chunk = (bits[offset:offset + 2048], tags[2 * offset:2 * (offset + 2048)])
            if self.checked_tags.get(key) == chunk:
                continue
            for index, ((word,), (kind, value)) in enumerate(zip(
                struct.iter_unpack("<I", chunk[0]), struct.iter_unpack("<II", chunk[1])
            ), offset // 4):
                if kind in (0, 2) and value == 0:
                    continue
                if kind == 1 and value <= SCRIPT_WORDS and word == SCRIPT_BASE + 4 * value:
                    continue
                raise ValueError(f"invalid {name} tag at word {index}")
            self.checked_tags[key] = chunk

    def convert(self, state, positions, tags):
        def extent(name):
            start = positions[name][0]
            return state[start:start + RAW_EXTENTS[name]]

        for name, span in (("actorscrptr", 4), ("scriptptr", 0), ("insptr", 0), ("parsing_actor", 4)):
            for index, (word,) in enumerate(struct.iter_unpack("<I", extent(name))):
                offset = word - SCRIPT_BASE
                if word and (offset % 4 or not 0 <= offset <= 4 * (SCRIPT_WORDS - span)):
                    raise ValueError(f"invalid historical {name}[{index}] reference {word:#x}")
        quote, = struct.unpack("<I", extent("user_quote"))
        if quote not in self.quotes:
            raise ValueError(f"user_quote has invalid LDV0001 address {quote:#x}")
        count, = struct.unpack("<i", extent("animatecnt"))
        transformed = {"ps": self.players(extent("ps")),
                       "animateptr": self.animations(extent("animateptr"), count),
                       "user_quote": struct.pack("<I", self.quotes[quote])}
        offset = 0
        for name, size in TAG_EXTENTS.items():
            data = tags[offset:offset + size]
            self.validate_tags(name, extent(name.removesuffix("_tags")), data)
            offset += size
        return b"".join(transformed[name] if name in transformed else extent(name)
                        for name in RAW_EXTENTS) + tags


def convert(raw: Path, provenance: Path, demo: Path, output: Path):
    if output.resolve() in {path.resolve() for path in (raw, provenance, demo)}:
        raise ValueError("output must differ from the input paths")
    input_count = demo_count(demo)
    raw_steps = checked_steps(raw, demo, LDV, RAW_EXTENTS)
    tag_steps = checked_steps(provenance, demo, LDT, TAG_EXTENTS)
    temporary = None
    try:
        with NamedTemporaryFile(dir=output.parent, prefix=output.name + ".", delete=False) as stream:
            temporary = Path(stream.name)
            write_header(stream, LDC, CANONICAL_EXTENTS, input_count)
            previous = bytes(sum(CANONICAL_EXTENTS.values()))
            count = 0
            for legacy, tagged in zip_longest(raw_steps, tag_steps):
                if legacy is None or tagged is None or legacy[:2] != tagged[:2]:
                    raise ValueError("LDV0001 and LDT0001 input schedules differ")
                cursor, input8, state, _, positions = legacy
                if cursor == 0:
                    slots = SlotConverter(positions)
                try:
                    current = slots.convert(state, positions, tagged[2])
                except ValueError as error:
                    raise ValueError(f"cursor {cursor}: {error}") from error
                write_step(stream, cursor, input8, current, previous)
                previous = current
                count += 1
            if count == 0:
                raise ValueError("no input records to convert")
        temporary.replace(output)
        return count
    finally:
        raw_steps.close()
        tag_steps.close()
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("demo", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--provenance", type=Path, required=True,
                        help="LDT0001 tag companion captured with that LDV0001")
    args = parser.parse_args()
    try:
        count = convert(args.raw, args.provenance, args.demo, args.output)
    except (OSError, ValueError, struct.error) as error:
        parser.exit(2, f"{error}\n")
    print(f"{count} records converted to {args.output}")


if __name__ == "__main__":
    main()
