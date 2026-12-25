"""garbage.py OUT.c: the ROM's data with garbage in all places that the tools think are unused.
Build the game with it; tools/regress.py must not notice a difference."""
import os
import random
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from editable import battles, messages  # noqa: E402
from editable.common import Image  # noqa: E402
from rom import Rom, emit_rom_c  # noqa: E402

img, rnd = Image(Rom()), random.Random(1)
areas = [(img.chr, messages.TEXTS, messages.FREE), (img.prg, 0, battles.NAMES_FREE)]
for memory, base, free in areas:
    for a, b in free:
        old = set(memory[base + a:base + b])
        print("%X-%X: %d bytes, all %s" % (base + a, base + b, b - a, sorted(old)[:4]))
        memory[base + a:base + b] = bytes(rnd.randrange(256) for _ in range(b - a))
rom = Rom()
rom.replace(img.prg, img.chr)
emit_rom_c(rom, sys.argv[1])
