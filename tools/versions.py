"""What differs between two ROMs of the game?

  python tools/versions.py beginnings.nes [-v]

Lists the changed code by function (-v: with the instructions) and the changed data by range.
"""
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import recomp  # noqa: E402
from live import replaced  # noqa: E402
from rom import Rom  # noqa: E402


def main():
    a, b = Rom(), Rom(sys.argv[1])
    an = recomp.Analyzer(a, recomp.load_config()).run()
    done, code = set(replaced()), {}
    for l, f in an.funcs.items():
        for i in f.body:
            code[l[0], i] = l
    changed, data, covered = collections.defaultdict(list), collections.Counter(), set()
    for loc, f in sorted(code.items()):
        n = an.decode(loc).size
        old, new = ([r.byte(loc[0], loc[1] + k) for k in range(n)] for r in (a, b))
        covered |= {(loc[0], loc[1] + k) for k in range(n)}
        if old != new:
            changed[f].append((loc[1], bytes(old).hex(" "), bytes(new).hex(" ")))
    ranges = []
    for bank in range(31):
        base = 0xC000 if bank == 30 else 0x8000
        for off in range(0x4000 if bank == 30 else 0x2000):
            pa, pb = (r.prg[bank * 0x2000 + off] for r in (a, b))
            if pa == pb:
                continue
            if any((bank, x + off) in covered for x in ((base,) if bank == 30 else (0x8000, 0xA000))):
                continue
            if ranges and ranges[-1][0] == bank and off - ranges[-1][2] <= 16:
                ranges[-1][2] = off
                ranges[-1][3] += 1
            else:
                ranges.append([bank, off, off, 1])
    print("%d of %d functions differ, %d instructions" % (len(changed), len(an.funcs), sum(map(len, changed.values()))))
    for f, l in sorted(changed.items()):
        print("  %-12s %3d%s" % (recomp.fname(f), len(l), "  (already C)" if f in done else ""))
        if "-v" in sys.argv:
            for addr, o, n in l:
                print("      %04X  %-9s -> %s" % (addr, o, n))
    print("changed data: %d ranges, %d bytes" % (len(ranges), sum(r[3] for r in ranges)))
    if "-v" in sys.argv:
        for bank, s, e, n in ranges:
            print("  bank %2d  +%04X-%04X  %d bytes" % (bank, s, e, n))


if __name__ == "__main__":
    main()
