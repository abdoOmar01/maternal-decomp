"""Compares translation/ar with the original texts: python tools/checks/arabic.py [FOLDER]

Reports messages that are missing, {names} that got lost, wrong {who:masculine/feminine} or {number:one/two/few/many},
lines that are too long when
the longest names are put in, descriptions that call an item differently from names.yaml, and pictures that still show
an English word. That everything fits into the ROM is checked by the build."""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from editable import arabic, common, signs  # noqa: E402
from editable.common import Image, Mistake, load  # noqa: E402
from rom import Rom  # noqa: E402

NOT_NEEDED = {"{a}"}                    # there is no "a" and "an" in Arabic
FIRST_ITEM, ITEMS = 0x3E7, 0x80         # their descriptions, by number
LINE, NARROW, BATTLE = 28, 20, 27
# tiles with a part of an English word: bank -> tiles
WORDS = {1: [0x30, 0x31, 0x32], 3: [0x1A, 0x1B, 0x1C, 0x1D], 5: [0x18, 0x19, 0x1C, 0x1D], 6: [0x14, 0x15, 0x18, 0x19],
         19: [0x31, 0x32], 27: [0x35, 0x36], 38: [0x11], 107: [0x2D, 0x2E, 0x3C, 0x3D, 0x3E, 0x3F],
         109: [0x28, 0x29, 0x38, 0x39], 121: [0x2F, 0x3D, 0x3E, 0x3F]}
BOARDS = 27, range(0x24, 0x35)          # no tile there may be one of these again
MAP_LABELS = [(4, 5), (7, 5), (1, 8), (5, 8), (9, 6), (16, 6), (23, 7), (25, 7), (9, 13), (14, 13), (20, 13), (22, 13),
              (11, 23), (13, 23), (19, 21), (22, 21), (26, 26), (29, 26), (2, 24), (4, 24), (6, 24)]     # columns, rows
CREDITS = 26, 0xBC76, 0xBED4            # everything there is a text, or a new logo from banks 72 and 73
LETTERS = 0x4B                          # the English ones of the credits


def english_pictures(old, new):
    """-> what still shows an English word"""
    def look(img, bank, tile):
        a = (bank * 64 + tile) * 16
        return bytes(img.chr[a:a + 16])

    def on_map(img, x, y):
        return look(img, signs.MAP_TILES, img.chr[signs.MAP_BANK * 1024 + y * 32 + x])
    bad = ["bank %d, tile %02X" % (b, t) for b, tiles in WORDS.items() for t in tiles if look(old, b, t) == look(new, b, t)]
    bank, tiles = BOARDS
    words = {look(old, bank, t) for t in tiles}
    bad += ["bank %d, tile %02X" % (bank, t) for t in range(64) if look(new, bank, t) in words]
    bad += ["town map, column %d, row %d" % p for p in MAP_LABELS if on_map(old, *p) == on_map(new, *p)]
    old_tiles = {look(old, 0x48 + (t >> 6), t & 63) for t in range(1, 128)} - {bytes(16)}
    bad += ["credits, tile %02X" % t for t in range(128) if look(new, 0x48 + (t >> 6), t & 63) in old_tiles]
    if LETTERS in new.read(CREDITS[0], CREDITS[1], 16):
        bad.append("credits, the letters")
    return ["still English: %s" % b for b in bad]


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "translation", "ar")
    rom = Rom()
    img = Image(rom)
    english, texts = arabic.originals(img), arabic.read_messages(folder)
    items = arabic.numbered(load(folder, "names.yaml")["items"], "items")
    bad = []
    for n, original in sorted(english.items()):
        if n == 0 or original.unused and n not in arabic.TITLES.values():
            continue
        if not texts.get(n):
            bad.append("%03X: not translated" % n)
            continue
        if n in arabic.TITLES.values():
            continue
        text = "\n".join(texts[n])
        # {who:one/other}: known only while that name is there too; everywhere: the leader
        for m in arabic.CHOICE_TOKEN.finditer(text):
            if m[1] != "leader" and "{%s}" % m[1] not in original.tokens:
                bad.append("%03X: %s, but the message has no {%s}" % (n, m[0], m[1]))
            if not m[2] or not m[3]:
                bad.append("%03X: %s needs two forms" % (n, m[0]))
        for m in arabic.COUNT_TOKEN.finditer(text):
            if not all(m.groups()):
                bad.append("%03X: %s needs four forms" % (n, m[0]))
        text = arabic.COUNT_TOKEN.sub(lambda m: "{%s}" % m[1], text)
        tokens = re.findall(r"\{[^}]*\}", arabic.CHOICE_TOKEN.sub("", text))
        lost = set(original.tokens) - set(tokens) - NOT_NEEDED
        if lost or set(tokens) - set(original.tokens):
            bad.append("%03X: %s instead of %s" % (n, " ".join(sorted(set(tokens))), " ".join(sorted(set(original.tokens)))))
        if ("$" in original.text.replace("[$", "")) != ("$" in text.replace("[$", "")):
            bad.append("%03X: $ is missing or too much" % n)
        if original.battle and n < arabic.FIRST_FITTED:
            continue
        limit = NARROW if original.narrow and "[exactly]" not in text else BATTLE if original.battle else LINE
        for line in arabic.compose(n, texts[n], original).split("\n"):
            if arabic.width(line) > limit and "[repeat" not in line:
                bad.append("%03X: %d instead of %d letters: %s" % (n, arabic.width(line), limit, line))
        m = re.match(r"“([^”]*)”", text)
        if m and FIRST_ITEM < n < FIRST_ITEM + ITEMS and m[1] not in items.values():
            bad.append("%03X: no item is called %s" % (n, m[1]))
    before = Image(rom)
    try:
        arabic.pack(img, rom, folder)
        bad += english_pictures(before, img)
    except Mistake as e:
        bad.append(str(e))
    print(*bad, sep="\n")
    print("%d messages, %d mistakes" % (len(texts), len(bad)))
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
