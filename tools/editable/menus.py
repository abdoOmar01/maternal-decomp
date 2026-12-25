"""menus.txt: words in windows and on the title screens, each in a place of fixed length."""
import re

from .common import CODES, GLYPHS, OPERANDS, Mistake, read_text, write

FILE = "menus.txt"
# bank, from, to, what it is
PARTS = [
    (25, 0x98CA, 0x9A00, "saved games"), (25, 0x9DFF, 0x9E46, "saved games"), (25, 0x9B03, 0x9B79, "names for a new game"),
    (25, 0x9C50, 0x9DFF, "prologue"), (0, 0x91DE, 0x9248, "command window"), (0, 0x9248, 0x926A, "status window"),
    (0, 0x929B, 0x96BB, "other windows"), (19, 0xB8D8, 0xB8E6, "closet"), (19, 0xBEF9, 0xBF17, "headings of lists"),
    (0, 0x860E, 0x863F, "conditions"), (0, 0x8D60, 0x8E6D, "battle windows"), (30, 0xFF2C, 0xFF35, "behind the leader's name"),
]
LETTERS = {c for c in GLYPHS if 0xA0 <= c <= 0xBF or 0xC0 <= c <= 0xDA or 0xE0 <= c <= 0xFA}

HEAD = """# Words in windows and on the title screens.
#
# Each line is:  place in the ROM  |words|
# The words can be shorter than before, but not longer: the windows around them have a fixed size.
"""


def slots(img):
    """-> (bank, address, bytes, part)"""
    for bank, a, end, part in PARTS:
        start = a
        while a <= end:
            c = img.byte(bank, a) if a < end else 0
            if c not in LETTERS:
                d = img.read(bank, start, a - start)
                if len(re.findall(r"[A-Za-z]", "".join(GLYPHS[x] for x in d))) >= 2:
                    yield bank, start, d, part
                start = a + 1 + OPERANDS.get(c, 0)
                a = start
            else:
                a += 1


def unpack(img, folder):
    out, last = [HEAD], None
    for bank, a, d, part in slots(img):
        if part != last:
            out.append("\n# %s\n" % part)
            last = part
        out.append("%d:%04X |%s|\n" % (bank, a, "".join(GLYPHS[c] for c in d)))
    write(folder, FILE, "".join(out))


def pack(img, folder):
    places = {"%d:%04X" % (b, a): (b, a, len(d)) for b, a, d, _ in slots(img)}
    for line in read_text(folder, FILE).split("\n"):
        if not line.strip() or line.startswith("#"):
            continue
        m = re.match(r"^(\d+:[0-9A-F]{4}) \|(.*)\|\s*$", line)
        if not m or m[1] not in places:
            raise Mistake("%s: cannot read this line: %s" % (FILE, line))
        bank, a, n = places[m[1]]
        if len(m[2]) > n:
            raise Mistake("%s: %r has %d characters, there is only room for %d" % (FILE, m[2], len(m[2]), n))
        for c in m[2]:
            if CODES.get(c) not in LETTERS:
                raise Mistake("%s: %r: %r cannot be used here" % (FILE, m[2], c))
        img.put(bank, a, bytes(CODES[c] for c in m[2].ljust(n)))


def check(img):
    return 0
