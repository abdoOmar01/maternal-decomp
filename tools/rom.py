"""iNES ROM loader for EarthBound Beginnings, mapper 4 (MMC3).

Code locations are (bank, address). Banks are 8 KB; banks 30 and 31 are
hard-wired at $C000-$FFFF and treated as one 16 KB region called bank 30.
"""
import hashlib
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_ROM = os.path.join(ROOT, "maternal.nes")
EXPECTED_SHA1 = "320e027a6a138d73729161a54e182a2ddede75f6"

BANK_SIZE = 0x2000
FIXED_BANK = 30
MORE_BANKS = 3


class Rom:
    def __init__(self, path=DEFAULT_ROM):
        with open(path, "rb") as f:
            data = f.read()
        if data[:4] != b"NES\x1a":
            raise ValueError("not an iNES file")
        self.sha1 = hashlib.sha1(data).hexdigest()
        prg_size, chr_size = data[4] * 0x4000, data[5] * 0x2000
        self.mapper = (data[6] >> 4) | (data[7] & 0xF0)
        self.header = data[:16]
        self.prg_banks = prg_size // BANK_SIZE
        # additional banks for scripts that got too long, see tools/editable/events.py; and which areas are there
        self.more, self.moved = b"\xFF" * MORE_BANKS * BANK_SIZE, bytes(64)
        # the Arabic version (tools/editable/arabic.py): letter_forms, after_lam, letter_lam, letter_lam_alef, tall_letter, tall_rows,
        # feminine_names
        self.letters = None
        self.replace(data[16:16 + prg_size], data[16 + prg_size:16 + prg_size + chr_size])

    def replace(self, prg, chr_):
        """prg: with or without the additional banks"""
        self.prg, self.chr = bytes(prg[:self.prg_banks * BANK_SIZE]), bytes(chr_)
        self.more = bytes(prg[self.prg_banks * BANK_SIZE:]) or self.more
        self.banks = [self.prg[i * BANK_SIZE:(i + 1) * BANK_SIZE] for i in range(self.prg_banks)]

    def check(self):
        if self.sha1 != EXPECTED_SHA1:
            wrong = "\nThis is a different ROM (SHA-1 %s).\nOnly the one with SHA-1 %s works: all code addresses belong to it." % (
                self.sha1, EXPECTED_SHA1)
        else:
            wrong = ""
        if (self.mapper, len(self.prg), len(self.chr)) != (4, 0x40000, 0x40000):
            raise SystemExit("not an EarthBound Beginnings ROM (need MMC3, 256 KB PRG, 256 KB CHR)" + wrong)
        if wrong:
            raise SystemExit(wrong.strip())

    def save(self, path):
        if any(self.moved):
            raise SystemExit("\nThe scripts are too long for a ROM file, they only fit into the Windows program.\n")
        with open(path, "wb") as f:
            f.write(self.header + self.prg + self.chr)

    def byte(self, bank, addr):
        """Byte at a CPU address; `bank` is the 8 KB bank mapped at that address."""
        if addr >= 0xC000:
            return self.prg[FIXED_BANK * BANK_SIZE + addr - 0xC000]
        if addr >= 0x8000:
            return self.prg[bank * BANK_SIZE + (addr & 0x1FFF)]
        raise ValueError("not ROM: %04X" % addr)

    def word(self, bank, addr):
        return self.byte(bank, addr) | (self.byte(bank, addr + 1) << 8)

    def vectors(self):
        return {
            "nmi": self.word(FIXED_BANK, 0xFFFA),
            "reset": self.word(FIXED_BANK, 0xFFFC),
            "irq": self.word(FIXED_BANK, 0xFFFE),
        }


def emit_rom_c(rom, path):
    """Write PRG and CHR ROM as C arrays (generated at build time, never committed)."""
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    with open(path, "w") as f:
        f.write("/* generated from the user's ROM by tools/rom.py - do not commit */\n")
        f.write("#include <stdint.h>\n")
        for name, data in (("prg_rom", rom.prg + rom.more), ("chr_rom", rom.chr), ("moved_areas", rom.moved)):
            f.write("const uint8_t %s[%d] = {\n" % (name, len(data)))
            for i in range(0, len(data), 32):
                f.write(",".join(str(b) for b in data[i:i + 32]) + ",\n")
            f.write("};\n")
        forms, after_lam, lam, lam_alef, tall, tall_rows, feminine = rom.letters or (bytes(1024), bytes(256), 0, 0, bytes(256), [bytes(11)], [])
        table = lambda data: ",".join(map(str, data))
        f.write("const int arabic = %d;\n" % (rom.letters is not None))
        f.write("const uint8_t letter_forms[256][4] = {%s};\n" % ",".join("{%s}" % table(forms[i:i + 4]) for i in range(0, 1024, 4)))
        f.write("const uint8_t after_lam[256] = {%s};\nconst uint8_t letter_lam = %d, letter_lam_alef = %d;\n" % (table(after_lam), lam, lam_alef))
        f.write("const uint8_t tall_letter[256] = {%s};\n" % table(tall))
        f.write("const uint8_t tall_rows[][11] = {%s};\n" % ",".join("{%s}" % table(r) for r in tall_rows))
        f.write("const uint16_t feminine_names[] = {%s};\n" % table([*feminine, 0]))


if __name__ == "__main__":
    r = Rom()
    r.check()
    print("sha1", r.sha1, "mapper", r.mapper, "prg banks", r.prg_banks)
    print({k: "%04X" % v for k, v in r.vectors().items()})
