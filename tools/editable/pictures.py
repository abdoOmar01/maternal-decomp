"""graphics/NNN.png: the tiles of the picture ROM, 64 in each file, as pictures with 4 colours."""
import os
import re

from .common import Mistake

HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BANKS = 128                     # of 1 KB; the other half of the picture ROM holds the messages
SHADES = (0, 0, 0, 90, 90, 90, 170, 170, 170, 255, 255, 255)
WIDTH, HEIGHT = 128, 32


def pillow():
    try:
        from PIL import Image
    except ImportError:
        raise Mistake("reading pictures needs Pillow: pacman -S mingw-w64-ucrt-x86_64-python-pillow")
    return Image


def name(bank):
    return "graphics/%03d.png" % bank


def system_colours():
    """-> the 64 colours of the NES as (red, green, blue), the same that the game shows"""
    with open(os.path.join(HERE, "runtime", "ppu.c"), encoding="utf-8") as f:
        table = re.search(r"nes_rgb\[64\] = \{(.*?)\};", f.read(), re.S)[1]
    return [tuple(bytes.fromhex(x)) for x in re.findall(r"0x([0-9A-Fa-f]{6})", table)]


def tile(chr_, bank, n):
    """-> 64 numbers 0-3"""
    d = chr_[bank * 1024 + n * 16:][:16]
    return [d[y] >> (7 - x) & 1 | (d[y + 8] >> (7 - x) & 1) << 1 for y in range(8) for x in range(8)]


def pixels(chr_, bank):
    out = bytearray(WIDTH * HEIGHT)
    for n in range(64):
        t = tile(chr_, bank, n)
        for y in range(8):
            a = (n // 16 * 8 + y) * WIDTH + n % 16 * 8
            out[a:a + 8] = bytes(t[y * 8:y * 8 + 8])
    return bytes(out)


def from_pixels(p):
    out = bytearray(1024)
    for n in range(64):
        for y in range(8):
            a = (n // 16 * 8 + y) * WIDTH + n % 16 * 8
            row = p[a:a + 8]
            out[n * 16 + y] = sum((v & 1) << (7 - x) for x, v in enumerate(row))
            out[n * 16 + y + 8] = sum((v >> 1) << (7 - x) for x, v in enumerate(row))
    return bytes(out)


def unpack(img, folder):
    Image = pillow()
    os.makedirs(os.path.join(folder, "graphics"), exist_ok=True)
    for bank in range(BANKS):
        p = Image.frombytes("P", (WIDTH, HEIGHT), pixels(img.chr, bank))
        p.putpalette(SHADES)
        p.save(os.path.join(folder, name(bank)), bits=2)


def load(path, what):
    Image = pillow()
    with Image.open(path) as p:
        if p.size != (WIDTH, HEIGHT):
            raise Mistake("%s: the size must stay %d x %d" % (what, WIDTH, HEIGHT))
        shades = {tuple(SHADES[i * 3:i * 3 + 3]): i for i in range(4)}
        table = {}
        out = bytearray()
        for c in p.convert("RGB").get_flattened_data() if hasattr(p, "get_flattened_data") else p.convert("RGB").getdata():
            if c not in table:
                if c not in shades:
                    raise Mistake("%s: only the 4 colours of the file can be used, not #%02X%02X%02X" % ((what,) + tuple(c)))
                table[c] = shades[c]
            out.append(table[c])
    return bytes(out)


def pack(img, folder):
    for bank in range(BANKS):
        img.chr[bank * 1024:bank * 1024 + 1024] = from_pixels(load(os.path.join(folder, name(bank)), name(bank)))


def check(img):
    bad = [b for b in range(BANKS) if from_pixels(pixels(img.chr, b)) != img.chr[b * 1024:b * 1024 + 1024]]
    if bad:
        print("pictures", bad)
    return len(bad)
