"""Read the map object tables (doors, NPCs, presents...) from the ROM.

Banks 16-18 hold areas $00-$19, $1A-$2A and $2B-$3F. Each starts with a table of
pointers (one per area) to that area's zero-terminated table of object pointers.
An object starts with two words: X | type and Y | direction (6 low bits each).
"""
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rom import Rom  # noqa: E402

Obj = collections.namedtuple("Obj", "area bank addr type x y dir words")
AREA_BANKS = ((16, 0x00, 0x1A), (17, 0x1A, 0x2B), (18, 0x2B, 0x40))
DOORS = (0x01, 0x02, 0x03, 0x04)


def objects(rom):
    for bank, first, end in AREA_BANKS:
        for area in range(first, end):
            t = rom.word(bank, 0x8000 + (area - first) * 2)
            while 0x8000 <= t < 0x9FFF:
                p = rom.word(bank, t)
                if not 0x8000 <= p < 0xA000:
                    break
                w = [rom.word(bank, p + i) if p + i < 0x9FFF else 0 for i in range(0, 8, 2)]
                yield Obj(area, bank, p, w[0] & 0x3F, w[0] & 0xFFC0, w[1] & 0xFFC0, w[1] & 0x3F, w)
                t += 2


def door_target(o):
    return o.words[2] & 0xFFC0, o.words[3] & 0xFFC0


if __name__ == "__main__":
    n = collections.Counter()
    areas = collections.Counter()
    for o in objects(Rom()):
        n["%02X" % o.type] += 1
        areas["%02X" % o.area] += 1
    print("types", dict(n))
    print("areas", dict(areas))
