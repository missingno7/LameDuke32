"""Compare a native LDV trace against a captured original DOS EXEV trace."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct
import sys


def native_steps(path: Path, demo: Path):
    return trace_steps(path, demo, b"LDV0001\0")


def trace_steps(path: Path, demo: Path, magic: bytes, expected_extents=None):
    """Decode the common sparse format, including address-free extent tables."""
    raw = magic == b"LDV0001\0"
    raw_demo = demo.read_bytes()
    if len(raw_demo) < 7:
        raise ValueError("DMO is shorter than its header")
    count, = struct.unpack_from("<I", raw_demo, 3)
    if not count or len(raw_demo) != 7 + 8 * count:
        raise ValueError("invalid DMO extent")
    with path.open("rb") as f:
        if f.read(8) != magic:
            label = magic[:-1].decode("ascii")
            raise ValueError(f"expected {label} format")
        state_size, extent_count, declared_count = struct.unpack("<III", f.read(12))
        if declared_count != count or not extent_count or not state_size:
            raise ValueError("trace header does not match the DMO")
        if expected_extents is not None and (extent_count != len(expected_extents)
                                             or state_size != sum(expected_extents.values())):
            raise ValueError(f"{path}: unexpected extent table size")
        extents, offsets = {}, {}
        cursor = 0
        for _ in range(extent_count):
            name_len, size = struct.unpack("<HI", f.read(6))
            address = struct.unpack("<I", f.read(4))[0] if raw else None
            name_bytes = f.read(name_len)
            name = name_bytes.decode("ascii")
            if (not 0 < name_len < 64 or len(name_bytes) != name_len or name in extents
                    or not size or cursor + size > state_size):
                raise ValueError("invalid native extent table")
            extents[name] = size
            offsets[name] = (cursor, address)
            cursor += size
        if cursor != state_size:
            raise ValueError("native extent sizes do not equal state size")
        if expected_extents is not None and list(extents.items()) != list(expected_extents.items()):
            raise ValueError(f"{path}: unexpected extent names, sizes, or order")
        state = bytearray(state_size)
        index = 0
        while True:
            header = f.read(12)
            if not header:
                return
            if len(header) != 12:
                raise ValueError("truncated native step header")
            ordinal, input8 = struct.unpack_from("<I8s", header)
            if ordinal != index or ordinal >= count:
                raise ValueError(f"native cursor mismatch: expected {index}, got {ordinal}")
            expected = bytes(raw_demo[7 + lane * count + ordinal] for lane in range(4))
            bits, = struct.unpack_from("<I", raw_demo, 7 + 4 * count + 4 * ordinal)
            expected += struct.pack("<I", bits & ~0x00180000)
            if input8 != expected:
                raise ValueError(f"native DMO input mismatch at cursor {ordinal}")
            last_page = -1
            while True:
                field = f.read(4)
                if len(field) != 4:
                    raise ValueError("truncated native page list")
                page, = struct.unpack("<I", field)
                if page == 0xffffffff:
                    break
                length_raw = f.read(2)
                if len(length_raw) != 2:
                    raise ValueError("truncated native page length")
                length, = struct.unpack("<H", length_raw)
                if (page <= last_page or page % 256 or not length or page + length > state_size
                        or (not raw and length != min(256, state_size - page))):
                    raise ValueError("invalid native state page")
                last_page = page
                payload = f.read(length)
                if len(payload) != length:
                    raise ValueError("truncated native state page")
                if not raw and payload == state[page:page + length]:
                    raise ValueError("unchanged page in address-free trace")
                state[page:page + length] = payload
            yield ordinal, input8, bytes(state), extents, offsets
            index += 1


def pointer_normalize(name, data, source, destination, widths):
    """Translate only pointer slots whose types are known from the DOS audit."""
    targets = {
        "ps": [(134, 176, ("music_fn", "env_music_fn"))],
        "hittype": [(4, 20, ("script",)), (16, 20, ("script",))],
        "animateptr": [(0, 4, ("sector", "wall", "sprite"))],
        "user_quote": [(0, 4, ("typemessage", "fta_quotes"))],
        "scriptptr": [(0, 4, ("script",))], "insptr": [(0, 4, ("script",))],
        "parsing_actor": [(0, 4, ("script",))], "actorscrptr": [(0, 4, ("script",))],
        "script": [(0, 4, ("script",))],
    }
    if name not in targets:
        return data
    out = bytearray(data)
    for offset, stride, target_names in targets[name]:
        end = len(out)
        for row in range(0, end, stride):
            slot = row + offset
            if slot + 4 > end:
                break
            value, = struct.unpack_from("<I", out, slot)
            for target in target_names:
                if target not in source or target not in destination or target not in widths:
                    continue
                low, high = source[target], source[target] + widths[target]
                if low <= value < high:
                    struct.pack_into("<I", out, slot, destination[target] + value - low)
                    break
    return bytes(out)


def touched_fields(name, a, b, fields):
    diff = [i for i, (x, y) in enumerate(zip(a, b)) if x != y]
    if not diff:
        return []
    if name not in fields:
        return [name]
    stride = {"ps": 176, "sprite": 38, "sector": 37, "wall": 35}.get(name, 0)
    found = set()
    for byte in diff:
        position = byte % stride if stride else byte
        desc = next((item for item in fields[name]
                     if item[0] <= position < item[0] + struct.calcsize("<" + item[2])), None)
        found.add(name + "." + (desc[1] if desc else f"byte{position}"))
    return sorted(found)


ARRAY_LAYOUTS = {
    # Audited non-record arrays. Format is the actual 32-bit DOS element type.
    "hittype": (20, "i", "hittype", {1, 4}),  # long hittype[4096][5]; cells 1 and 4 are pointers
    "headspritesect": (2, "h", "headspritesect", set()),
    "headspritestat": (2, "h", "headspritestat", set()),
    "prevspritesect": (2, "h", "prevspritesect", set()),
    "prevspritestat": (2, "h", "prevspritestat", set()),
    "nextspritesect": (2, "h", "nextspritesect", set()),
    "nextspritestat": (2, "h", "nextspritestat", set()),
    "script": (4, "i", "script", set()),
    "actorscrptr": (4, "I", "actorscrptr", set()),
    "animatesect": (2, "h", "animatesect", set()),
    "animateptr": (4, "I", "animateptr", set()),
    "animategoal": (4, "i", "animategoal", set()),
    "animatevel": (4, "i", "animatevel", set()),
    "syncbits": (4, "I", "syncbits", set()),
    "osyncbits": (4, "I", "osyncbits", set()),
    "syncvel": (1, "b", "syncvel", set()),
    "syncsvel": (1, "b", "syncsvel", set()),
    "syncangvel": (1, "b", "syncangvel", set()),
    "osyncvel": (1, "b", "osyncvel", set()),
    "osyncsvel": (1, "b", "osyncsvel", set()),
    "osyncangvel": (1, "b", "osyncangvel", set()),
    "synctics": (1, "B", "synctics", set()),
    "msx": (4, "i", "msx", set()),
    "msy": (4, "i", "msy", set()),
    "connectpoint2": (2, "h", "connectpoint2", set()),
}


def first_field(name, left, right, byte_offset, fields, extent_width):
    if name not in fields:
        layout = ARRAY_LAYOUTS.get(name)
        scalar_formats = {
            "animatecnt": "i", "numanimwalls": "h", "totalclock": "i",
            "totalclocklock": "i", "lockclock": "i", "reccnt": "i",
            "recstat": "i", "vel": "i", "svel": "i", "angvel": "i",
            "randomseed": "I", "libc_rand_state": "I", "labelcnt": "i",
            "numextras": "h",
        }
        if name in scalar_formats:
            fmt = scalar_formats[name]
            return {"field": name, "element": None,
                    "native_value": struct.unpack_from("<" + fmt, left)[0],
                    "reference_value": struct.unpack_from("<" + fmt, right)[0]}
        if layout:
            stride, fmt, label, pointer_columns = layout
            if name == "hittype":
                row, within_row = divmod(byte_offset, stride)
                column = within_row // 4
                fmt = "I" if column in pointer_columns else "i"
                element = row
                element_label = f"{label}[{row}][{column}]"
                lo = row * stride + column * 4
            else:
                element = byte_offset // stride
                element_label = f"{label}[{element}]"
                lo = element * stride
            value_fmt = "<" + fmt
            return {"field": element_label, "element": element,
                    "native_value": struct.unpack_from(value_fmt, left, lo)[0],
                    "reference_value": struct.unpack_from(value_fmt, right, lo)[0],
                    "element_byte_offset": lo,
                    **({"value_kind": "pointer-normalized"}
                       if (name == "hittype" and column in pointer_columns) or
                          name in {"actorscrptr", "animateptr"} else {})}
        context_before = 8
        lo = max(0, byte_offset - context_before)
        hi = min(extent_width, byte_offset + 9)
        return {"field": f"{name}.byte[{byte_offset}]", "element": byte_offset,
                "byte_offset": byte_offset, "context_offset": lo,
                "native_value": left[byte_offset],
                "reference_value": right[byte_offset],
                "native_context_hex": left[lo:hi].hex(),
                "reference_context_hex": right[lo:hi].hex()}
    stride = {"ps": 176, "sprite": 38, "sector": 37, "wall": 35}[name]
    element, position = divmod(byte_offset, stride)
    desc = next((item for item in fields[name]
                 if item[0] <= position < item[0] + struct.calcsize("<" + item[2])), None)
    if desc is None:
        return {"field": f"{name}[{element}].byte{position}", "element": element,
                "native_value": left[byte_offset], "reference_value": right[byte_offset]}
    start, field_name, fmt = desc
    width = struct.calcsize("<" + fmt)
    lo = element * stride + start
    return {"field": f"{name}[{element}].{field_name}", "element": element,
            "native_value": struct.unpack_from("<" + fmt, left, lo)[0],
            "reference_value": struct.unpack_from("<" + fmt, right, lo)[0]}


def _find_lasersites(data, sector, status):
    """Find aligned LASERSITE records with the requested sector/status pair."""
    sprite_stride = 38
    lasersite = struct.pack("<h", 214)
    found = set()
    scan = 0
    while True:
        picnum_offset = data.find(lasersite, scan)
        if picnum_offset < 0:
            break
        scan = picnum_offset + 1
        if picnum_offset % sprite_stride != 16:
            continue
        record = picnum_offset - 16
        if (data[record + 12] == 0 and
                struct.unpack_from("<h", data, record + 28)[0] == sector and
                struct.unpack_from("<h", data, record + 30)[0] == status):
            found.add(record // sprite_stride)
    return found


def update_lasersite_provenance(previous, left, right):
    """Track hidden LASERSITEs through free-list residency, clearing on reuse."""
    hidden_left = _find_lasersites(left, -1, 5)
    hidden_right = _find_lasersites(right, -1, 5)
    free_left = _find_lasersites(left, 1024, 1024)
    free_right = _find_lasersites(right, 1024, 1024)
    hidden_both = hidden_left & hidden_right
    free_both = free_left & free_right
    updated = {}
    sprite_stride = 38

    def metadata(data, index):
        record = index * sprite_stride
        # Coordinates/repeats are the only cosmetic fields. Sector/status may
        # make the one hidden-to-free transition; every other byte must retain
        # the values observed when this row first acquired provenance.
        return (data[record + 12:record + 14] + data[record + 16:record + 28] +
                data[record + 32:record + 38])

    # A current paired hidden row is a fresh observed miss and refreshes its
    # metadata fingerprint, including when EGS reused the slot between frames.
    for index in hidden_both:
        current = (metadata(left, index), metadata(right, index))
        updated[index] = current
    # A freed row keeps provenance only while all non-cosmetic metadata stays
    # exactly as it was for that same hidden marker in each snapshot.
    for index in set(previous) & free_both:
        if index in updated:
            continue
        current = (metadata(left, index), metadata(right, index))
        if current == previous[index]:
            updated[index] = current
    return updated


def mask_lasersite_coordinates(left, right, eligible):
    """Return left with coordinates masked only for proven hidden-miss rows."""
    masked = None
    first_cosmetic = None
    for index in sorted(eligible):
        record = index * 38
        for start, end in ((record, record + 12), (record + 14, record + 16)):
            if left[start:end] != right[start:end]:
                if first_cosmetic is None:
                    first_cosmetic = next(i for i in range(start, end) if left[i] != right[i])
                if masked is None:
                    masked = bytearray(left)
                masked[start:end] = right[start:end]
    return (bytes(masked) if masked is not None else left), first_cosmetic


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("native", type=Path, help="native LDV0001 trace")
    p.add_argument("demo", type=Path, help="the exact original DMO used for both traces")
    p.add_argument("reference", type=Path, help="DOS observer trial directory containing steps.bin")
    p.add_argument("--reference-work", type=Path, required=True,
                   help="read-only reconstruction exe work root containing cal/original")
    p.add_argument("--output", type=Path)
    p.add_argument("--allow-cosmetic", action="store_true",
                   help="exit 0 for complete traces differing only in hidden LASERSITE x/y/z/repeats; raw strict status remains divergent")
    a = p.parse_args()

    ref_root = a.reference_work.resolve()
    recon = next((parent for parent in (ref_root, *ref_root.parents)
                  if (parent / "tools" / "exe" / "fields.py").exists()), None)
    if recon is None:
        raise SystemExit("cannot locate reconstruction tools under --reference-work")
    sys.dont_write_bytecode = True
    import dos_trace as dos
    WIDTHS = dos.WIDTHS

    compared = native_count = reference_count = 0
    cosmetic_sprite_provenance = set()
    first_difference = None
    first_unexplained_difference = None
    first_cosmetic_difference = None
    counts = {}
    unexplained_counts = {}
    cosmetic_counts = {}
    decode_error = None
    input_count = None
    result = {"format": "LameDuke32 differential comparison v1",
              "native": str(a.native.resolve()), "reference": str(a.reference.resolve()),
              "demo": str(a.demo.resolve()), "status": "incomplete",
              "strict_status": "incomplete", "classification": "incomplete",
              "comparison_policy": "allow-hidden-lasersite-cosmetic" if a.allow_cosmetic else "strict",
              "expected_steps": None, "observed_steps": {"native": 0, "reference": 0, "paired": 0},
              "first_difference": None, "different_extents_by_step": counts,
              "first_unexplained_difference": None,
              "first_cosmetic_difference": None,
              "unexplained_extents_by_step": unexplained_counts,
              "cosmetic_extents_by_step": cosmetic_counts,
              "decode_error": None}

    def emit(exit_code):
        result["observed_steps"] = {"native": native_count, "reference": reference_count,
                                    "paired": compared}
        result["first_difference"] = first_difference
        result["first_unexplained_difference"] = first_unexplained_difference
        result["first_cosmetic_difference"] = first_cosmetic_difference
        result["decode_error"] = decode_error
        encoded = json.dumps(result, indent=2) + "\n"
        if a.output:
            a.output.parent.mkdir(parents=True, exist_ok=True)
            a.output.write_text(encoded, encoding="utf-8")
        print(encoded, end="")
        return exit_code

    try:
        input_count = dos.demo_count(a.demo)
        result["expected_steps"] = {"minimum": input_count - 1, "maximum": input_count}
        dos_sym, dos_base = dos.symbols(ref_root)
        native = iter(native_steps(a.native, a.demo))
        original = iter(dos.steps(a.reference, a.demo))
        native_symbols = {}
        pointer_widths = dict(WIDTHS)
        pointer_widths["fta_quotes"] = 13 * 32
        pointer_cache = {}
        while True:
            try:
                ni = next(native)
            except StopIteration:
                ni = None
            except Exception as error:
                decode_error = {"side": "native", "message": str(error)}
                break
            try:
                di = next(original)
            except StopIteration:
                di = None
            except Exception as error:
                decode_error = {"side": "reference", "message": str(error)}
                break
            if ni is not None:
                native_count += 1
            if di is not None:
                reference_count += 1
            if ni is None or di is None:
                break
            cursor, _inp, nstate, names, positions = ni
            dos_cursor, dstate = di
            if not native_symbols:
                native_symbols = {k: addr for k, (_, addr) in positions.items()}
                for name, width in WIDTHS.items():
                    if name not in names:
                        raise ValueError(f"native trace omits required state extent {name}")
                    if names[name] != width or name not in dos_sym:
                        raise ValueError(f"native/reference extent mismatch for {name}: {names[name]} vs {width}")
            if cursor != dos_cursor:
                first_difference = {"cursor": compared, "field": "demo.cursor",
                                    "native": cursor, "reference": dos_cursor}
                first_unexplained_difference = first_unexplained_difference or first_difference
                break
            compared += 1
            sprite_offset = positions["sprite"][0]
            native_sprites = nstate[sprite_offset:sprite_offset + WIDTHS["sprite"]]
            reference_sprites = bytes(dstate[dos_sym["sprite"] - dos_base:
                                              dos_sym["sprite"] - dos_base + WIDTHS["sprite"]])
            # Advance on every paired simulation return, even when the sprite
            # extent is byte-identical, so a reused row clears old provenance.
            cosmetic_sprite_provenance = update_lasersite_provenance(
                cosmetic_sprite_provenance, native_sprites, reference_sprites)
            for name, width in WIDTHS.items():
                nlo, _naddr = positions[name]
                dlo = dos_sym[name] - dos_base
                native_raw = nstate[nlo:nlo + width]
                right = bytes(dstate[dlo:dlo + width])
                if native_raw == right:
                    continue
                cache_key = (name, native_raw)
                left = pointer_cache.get(cache_key)
                if left is None:
                    left = pointer_normalize(name, native_raw, native_symbols, dos_sym, pointer_widths)
                    if len(pointer_cache) >= 64:
                        pointer_cache.pop(next(iter(pointer_cache)))
                    pointer_cache[cache_key] = left
                if left == right:
                    continue
                counts[name] = counts.get(name, 0) + 1
                diff = next(i for i in range(width) if left[i] != right[i])
                compared_left = left
                cosmetic_diff = None
                if name == "sprite":
                    compared_left, cosmetic_diff = mask_lasersite_coordinates(
                        left, right, cosmetic_sprite_provenance)
                if cosmetic_diff is not None:
                    cosmetic_counts[name] = cosmetic_counts.get(name, 0) + 1
                    if first_cosmetic_difference is None:
                        details = first_field(name, left, right, cosmetic_diff, dos.FIELDS, width)
                        first_cosmetic_difference = {"cursor": cursor, "extent": name,
                                                     "byte_offset": cosmetic_diff, **details}
                if compared_left != right:
                    unexplained_counts[name] = unexplained_counts.get(name, 0) + 1
                    unexplained_diff = next(i for i in range(width) if compared_left[i] != right[i])
                    if first_unexplained_difference is None:
                        details = first_field(name, compared_left, right, unexplained_diff,
                                              dos.FIELDS, width)
                        first_unexplained_difference = {"cursor": cursor, "extent": name,
                                                        "byte_offset": unexplained_diff, **details}
                if first_difference is None:
                    details = first_field(name, left, right, diff, dos.FIELDS, width)
                    first_difference = {"cursor": cursor, "extent": name,
                                        "byte_offset": diff, **details}
    except Exception as error:
        decode_error = {"side": "comparison", "message": str(error)}

    if decode_error is None and input_count is not None:
        minimum, maximum = input_count - 1, input_count
        if compared < minimum:
            decode_error = {"side": "comparison", "message":
                            f"incomplete paired trace: observed {compared}, expected at least {minimum}"}
        elif not minimum <= native_count <= maximum:
            decode_error = {"side": "native", "message":
                            f"observed {native_count} steps, expected {minimum} or {maximum}"}
        elif not minimum <= reference_count <= maximum:
            decode_error = {"side": "reference", "message":
                            f"observed {reference_count} steps, expected {minimum} or {maximum}"}
    if decode_error is not None:
        result["status"] = "incomplete"
        result["strict_status"] = "incomplete"
        result["classification"] = "incomplete"
        return emit(2)
    if native_count != reference_count:
        length_difference = {"cursor": compared, "field": "trace.length",
                             "native_steps": native_count,
                             "reference_steps": reference_count}
        first_difference = first_difference or length_difference
        first_unexplained_difference = first_unexplained_difference or length_difference
    strict_divergent = first_difference is not None
    result["status"] = "divergent" if strict_divergent else "equal"
    result["strict_status"] = result["status"]
    if first_unexplained_difference is not None:
        result["classification"] = "unexplained"
    elif first_cosmetic_difference is not None:
        result["classification"] = "cosmetic_only"
    else:
        result["classification"] = "equal"
    if a.allow_cosmetic and result["classification"] in {"equal", "cosmetic_only"}:
        return emit(0)
    return emit(1 if strict_divergent else 0)


if __name__ == "__main__":
    raise SystemExit(main())
