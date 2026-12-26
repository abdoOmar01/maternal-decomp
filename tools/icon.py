"""Icon of the exe: the globe of the title screen, from the ROM.  icon.py OUT.ico ROM

Like the ROM, the icon must not be shared or committed. See show_title in src/title.c.
"""
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from editable.pictures import system_colours, tile  # noqa: E402
from rom import Rom  # noqa: E402

TITLE_BANK, TITLE_BANKS, TITLE_COLOURS = 20, 0x9E63, 0x9E8F
SHAPE_BANK, GLOBE_SHAPES = 21, 0x96B0
GLOBE_PARTS = 16
GLOBE = 32                      # pixels
SIDE = GLOBE + 2                # with an outline, for windows with a light background
SIZES = 16, 20, 24, 32, 40, 48, 64, 128, 256
AS_PNG = 256                    # Windows wants bitmaps for the smaller ones


def globe(rom):
    """-> SIDE rows of SIDE colours, None = transparent"""
    parts = rom.word(SHAPE_BANK, GLOBE_SHAPES)
    first_tile, palettes = rom.byte(SHAPE_BANK, GLOBE_SHAPES + 2), rom.byte(SHAPE_BANK, GLOBE_SHAPES + 3)
    rgb = system_colours()
    out = [[None] * SIDE for _ in range(SIDE)]
    for i in range(GLOBE_PARTS):
        x0, y0, attr, n = (rom.byte(SHAPE_BANK, parts + 4 * i + k) for k in range(4))
        n += first_tile if attr & 0x10 else 0
        palette = TITLE_COLOURS + 16 + (palettes >> (attr & 3) * 2 & 3) * 4
        bank = rom.byte(TITLE_BANK, TITLE_BANKS + (n >> 7)) + (n >> 6 & 1)      # the first two are of 2 KB
        for k, v in enumerate(tile(rom.chr, bank, n & 63)):
            if v:
                out[y0 + k // 8 + 1][x0 + k % 8 + 1] = rgb[rom.byte(TITLE_BANK, palette + v) & 0x3F]
    inside = {(x, y) for y in range(SIDE) for x in range(SIDE) if out[y][x]}
    for x, y in inside:
        for at in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
            if at not in inside:
                out[at[1]][at[0]] = (0, 0, 0)
    return out


def shares(size):
    """for each new pixel: which old ones it covers, and how much of them"""
    out = []
    for i in range(size):
        a, b = i * SIDE / size, (i + 1) * SIDE / size
        out.append([(n, min(b, n + 1) - max(a, n)) for n in range(SIDE) if min(b, n + 1) - max(a, n) > 1e-9])
    return out


def scale(picture, size):
    """-> rows of (red, green, blue, alpha)"""
    parts = shares(size)
    whole = (SIDE / size) ** 2
    out = []
    for rows in parts:
        line = []
        for columns in parts:
            seen, total = 0, [0, 0, 0]
            for y, h in rows:
                for x, w in columns:
                    if picture[y][x]:
                        seen += w * h
                        total = [t + c * w * h for t, c in zip(total, picture[y][x])]
            line.append(tuple(round(t / seen) for t in total) + (round(255 * seen / whole),) if seen else (0, 0, 0, 0))
        out.append(line)
    return out


def png(rows):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    n = len(rows)
    data = b"".join(b"\0" + b"".join(map(bytes, row)) for row in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(data, 9)) + chunk(b"IEND", b""))


def bitmap(rows):
    """from the bottom up, then a mask with 1 bit per pixel for programs that don't know alpha"""
    n = len(rows)
    colours = b"".join(bytes((b, g, r, a)) for row in reversed(rows) for r, g, b, a in row)
    width = (n + 31) // 32 * 32
    mask = b"".join(int("".join("0" if p[3] >= 128 else "1" for p in row).ljust(width, "0"), 2).to_bytes(width // 8, "big")
                    for row in reversed(rows))
    return struct.pack("<IiiHHIIiiII", 40, n, 2 * n, 1, 32, 0, len(colours) + len(mask), 0, 0, 0, 0) + colours + mask


def icon(picture):
    images = [(png if n == AS_PNG else bitmap)(scale(picture, n)) for n in SIZES]
    out, at = struct.pack("<HHH", 0, 1, len(SIZES)), 6 + 16 * len(SIZES)
    for n, image in zip(SIZES, images):
        out += struct.pack("<BBBBHHII", n & 255, n & 255, 0, 0, 1, 32, len(image), at)     # 0 = 256
        at += len(image)
    return out + b"".join(images)


def main(args):
    if len(args) != 2:
        raise SystemExit(__doc__)
    rom = Rom(args[1])
    rom.check()
    with open(args[0], "wb") as f:
        f.write(icon(globe(rom)))


if __name__ == "__main__":
    main(sys.argv[1:])
