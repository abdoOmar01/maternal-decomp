"""Build a battery save that starts anywhere, for testing (never touches your own save).

  python tools/warp.py OUT.srm X Y [--template RAM_OR_SRM] [--set 7440=FF ...]

X, Y are world coordinates as used by the object tables (hex, 0x100 = 64 pixels).
The save holds the camera corner, which is (0x200, 0x1C0) up and left of the party.
The slot is that of a new game, as it stands in the ROM, or a copy from --template: an .srm
file or a play.py .ram dump.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rom import Rom  # noqa: E402

SLOT, SIZE = 0x1700, 0x300


def checksum_ok(s):
    return sum(s[i] | s[i + 1] << 8 for i in range(0, SIZE, 2)) & 0xFFFF == 0


def seal(s):
    s[0:2] = b"\0\0"
    v = -sum(s[i] | s[i + 1] << 8 for i in range(0, SIZE, 2)) & 0xFFFF
    s[0], s[1] = v & 0xFF, v >> 8


def new_game():
    """what the game copies for a new player, who is called A"""
    s = bytearray(Rom().banks[24][0x1E00:0x2000]) + bytes(SIZE - 0x200)
    s[0x78] = s[0x289] = 0xC1
    seal(s)
    return s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("x")
    ap.add_argument("y")
    ap.add_argument("--template")
    ap.add_argument("--set", action="append", default=[], help="ADDR=BYTES in $7400 terms (hex)")
    a = ap.parse_args()
    s = new_game()
    if a.template:
        with open(a.template, "rb") as f:
            s = bytearray(f.read()[-0x2000:][SLOT:SLOT + SIZE])
    assert checksum_ok(s), "template slot 1 has a bad checksum"
    x = (int(a.x, 16) - 0x200) & 0xFFC0 | s[4] & 0x3F
    y = (int(a.y, 16) - 0x1C0) & 0xFFC0 | s[6] & 0x3F
    s[4:8] = bytes((x & 0xFF, x >> 8, y & 0xFF, y >> 8))
    for p in a.set:
        ad, v = p.split("=")
        o, v = int(ad, 16) - 0x7400, bytes.fromhex(v)
        s[o:o + len(v)] = v
    seal(s)
    w = bytearray(0x2000)
    w[SLOT:SLOT + SIZE] = s
    w[0x1400:0x1700] = s
    with open(a.out, "wb") as f:
        f.write(w)


if __name__ == "__main__":
    main()
