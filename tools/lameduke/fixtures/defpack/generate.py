#!/usr/bin/env python3
"""Generate the DEF fixture's original PNG and KVX assets."""

from pathlib import Path
from struct import pack

from PIL import Image, ImageDraw


ROOT = Path(__file__).resolve().parent


def wall(name, colors):
    image = Image.new("RGB", (128, 128), "#103141")
    draw = ImageDraw.Draw(image)
    for y in range(0, 128, 32):
        tile = colors[(y // 32) % 2]
        draw.rectangle((0, y, 127, y + 28), fill=tile)
        draw.rectangle((8, y + 4, 119, y + 24), outline="#d1fffc", width=2)
        for x in range(16, 120, 16):
            draw.line((x, y + 7, x, y + 21), fill="#103141", width=4)
    image.save(ROOT / name, optimize=True)


def signal():
    image = Image.new("RGBA", (64, 128))
    draw = ImageDraw.Draw(image)
    draw.rectangle((27, 38, 36, 124), fill="#f35fbb")
    draw.polygon(((32, 0), (63, 24), (32, 48), (0, 24)), fill="#ffb6fa")
    draw.polygon(((32, 6), (55, 24), (32, 42), (8, 24)), fill="#a02b85")
    draw.ellipse((23, 15, 41, 33), fill="#fff1bc")
    image.save(ROOT / "signal.png", optimize=True)


def sky():
    for name, shift in (("sky", 0), ("sky-top", -128), ("sky-bottom", 128)):
        image = Image.new("RGB", (128, 128))
        draw = ImageDraw.Draw(image)
        for y in range(128):
            band = max(0, min(255, y + shift + 64))
            draw.line((0, y, 127, y), fill=(42 + band // 4, 27 + band // 3, 108 + band // 4))
        if shift <= 0:
            for x, y in ((9, 15), (22, 38), (31, 11), (56, 20), (68, 43), (94, 11), (111, 28)):
                draw.point((x, y), fill="#dcfaff")
            draw.ellipse((49, 40, 78, 69), fill="#ffcb91")
        image.save(ROOT / (name + ".png"), optimize=True)


def beacon():
    width, length, height = 12, 12, 28
    data = bytearray()
    x_offsets = []
    xy_offsets = []
    table_size = 4 * (width + 1) + 2 * width * (length + 1)
    for x in range(width):
        x_offsets.append(table_size + len(data))
        start = len(data)
        for y in range(length):
            xy_offsets.append(len(data) - start)
            distance = abs(2*x - width + 1) + abs(2*y - length + 1)
            top = min(height - 2, distance)
            if distance > 14:
                continue
            pixels = bytes(1 + (z // 4) % 3 for z in range(top, height))
            data.extend(bytes((top, len(pixels), 63)) + pixels)
        xy_offsets.append(len(data) - start)
    x_offsets.append(table_size + len(data))

    palette = bytearray(256 * 3)
    palette[3:12] = bytes((0, 47, 42, 0, 62, 53, 50, 63, 23))
    header = pack("<6i", width, length, height, width * 128, length * 128, height * 256)
    mip = header + pack(f"<{len(x_offsets)}I", *x_offsets)
    mip += pack(f"<{len(xy_offsets)}H", *xy_offsets) + data
    (ROOT / "beacon.kvx").write_bytes(pack("<I", len(mip)) + mip + palette)


if __name__ == "__main__":
    wall("wall.png", ("#20756c", "#359998"))
    wall("wall-alt.png", ("#694b96", "#8554b2"))
    signal()
    sky()
    beacon()
