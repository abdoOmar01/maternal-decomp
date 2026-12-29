"""config/arabic_title.txt: the two credits and the title picture of the Arabic version, see show_title() in src/title.c,
and the word for an extra strong hit."""
import os
import re

from .common import END, JUMP, MOVE, NEXT_LINE, REPEAT, Mistake
from .pictures import HERE

PICTURES = os.path.join(HERE, "config", "arabic_title.txt")
TILE_BANK = 0x40                                # of the picture ROM: tiles 80-BF, then C0-FF
SCREENS = {"credit 1": 0x9EC4, "credit 2": 0x9EEA, "title": 0x9F10}     # bank 20: their texts, with END behind each
LINES = {"credit 1": 5, "credit 2": 4, "title": 7}      # a line takes a frame: as many as in the original, so that
                                                        # recorded games stay in step
TEXT_BANK, TEXTS_END = 20, 0x9F63
FREE = [(0x9F99, 0xA000), (0xBFD2, 0xC000)]     # the second one in bank 19, which is there at the same time
GLOBE = [[0x85 + 16 * y + x for x in range(4)] for y in range(4)]       # its tiles stay where they are
GLOBE_PLACE = 10, 10                            # the sprite and the colours are there, too
COLUMNS, ROWS = 32, 30
SMASH, SMASH_TILES = "smash", [0x97, 0x98, 0x99, 0x9A, 0x9B, 0x9B, 0x9B, 0x9E, 0x9F]      # of the font, as in message 5E7
MOVE_SIZE = REPEAT_SIZE = JUMP_SIZE = 3
COLOURS = ".-o#"
LINE_ROW = 5                                    # of a tile
NOTHING = bytes(16)


def tile_of(rows):
    """8 rows of COLOURS -> as in the picture ROM"""
    return bytes(sum((COLOURS.index(c) >> plane & 1) << 7 - x for x, c in enumerate(row)) for plane in (0, 1) for row in rows)


class Screen:
    def __init__(self, where):
        self.where, self.tiles = where, {}      # (row, column) -> 16 bytes, or the code of a tile of the globe

    def put(self, column, row, tile):
        if tile == NOTHING:
            return
        if not (0 <= column < COLUMNS and 0 <= row < ROWS):
            raise Mistake("%s: column %d, row %d is not on the screen" % (self.where, column, row))
        if (row, column) in self.tiles:
            raise Mistake("%s: two things at column %d, row %d" % (self.where, column, row))
        self.tiles[row, column] = tile

    def picture(self, column, row, rows):
        width = len(rows[0]) if rows else 0
        if not width or width % 8 or len(rows) % 8 or any(len(r) != width for r in rows):
            raise Mistake("%s: the picture at %d %d is not made of whole tiles of 8 x 8" % (self.where, column, row))
        for y in range(0, len(rows), 8):
            for x in range(0, width, 8):
                self.put(column + x // 8, row + y // 8, tile_of([r[x:x + 8] for r in rows[y:y + 8]]))

    def text(self, right, row, words, letters, font):
        if words.isdigit():
            words = words[::-1]                 # from left to right
        for i, (code, form) in enumerate(letters.joined(words)):
            tall = letters.tall[code]
            if tall:
                rows = letters.tall_rows[(tall - 1) * 3 + (form == "last")]
                self.put(right - 1 - i, row, bytes(8) + rows[:8])
                self.put(right - 1 - i, row + 1, bytes(8) + rows[8:].ljust(8, b"\0"))
            else:
                self.put(right - 1 - i, row, font(code))

    def globe(self, column, row):
        if (column, row) != GLOBE_PLACE:
            raise Mistake("%s: the globe must be at %d %d, the game shows it there" % ((self.where, ) + GLOBE_PLACE))
        for y, codes in enumerate(GLOBE):
            for x, code in enumerate(codes):
                self.put(column + x, row + y, code)


def read_screens(letters, font):
    out, screen = {}, None
    lines = [l.rstrip() for l in open(PICTURES, encoding="utf-8").read().split("\n")]
    lines = [l for l in lines if l and not l.startswith("# ")  and l != "#"]
    k = 0
    while k < len(lines):
        line, k = lines[k], k + 1
        name = re.fullmatch("== (.*)", line)
        m = re.fullmatch(r"(picture|globe|line|text) (\d+) (\d+)(?: (.+))?", line)
        if name and name[1] in [*SCREENS, SMASH]:
            screen = out[name[1]] = Screen("%s, %s" % (os.path.basename(PICTURES), name[1]))
            continue
        if not m or not screen:
            raise Mistake("%s: cannot read %r" % (os.path.basename(PICTURES), line))
        column, row = int(m[2]), int(m[3])
        if m[1] == "picture":
            rows = []
            while k < len(lines) and re.fullmatch("[%s]+" % re.escape(COLOURS), lines[k]):
                rows.append(lines[k])
                k += 1
            screen.picture(column, row, rows)
        elif m[1] == "globe":
            screen.globe(column, row)
        elif m[1] == "text":
            screen.text(column, row, m[4], letters, font)
        else:
            for x in range(int(m[4])):
                screen.put(column + x, row, tile_of(["-" * 8 if y == LINE_ROW else "." * 8 for y in range(8)]))
    if set(out) != {*SCREENS, SMASH} or not any(GLOBE[0][0] == t for t in out["title"].tiles.values()):
        raise Mistake("%s: needs %s, and a globe in the title" % (os.path.basename(PICTURES), ", ".join([*SCREENS, SMASH])))
    return out


def number_tiles(screens):
    """-> tile -> code"""
    codes = [c for c in range(0x80, 0x100) if not any(c in row for row in GLOBE)]
    out = {}
    for s in screens.values():
        for place in sorted(s.tiles):
            out.setdefault(s.tiles[place], None)
    tiles = [t for t in out if isinstance(t, bytes)] + [NOTHING]
    if len(tiles) > len(codes):
        raise Mistake("%s: %d different tiles, there is only room for %d" % (os.path.basename(PICTURES), len(tiles) - 1, len(codes) - 1))
    return dict(zip(tiles, codes))


def commands(screen, codes, lines):
    """-> the text that prints it, as pieces that cannot be divided"""
    rows = sorted({r for r, _ in screen.tiles})
    first = {rows[-(-i * len(rows) // lines)] for i in range(1, min(lines, len(rows)))}      # these begin a line
    out, x, last = [], 0, None                  # x: where a line begins without a MOVE
    for row in rows:
        columns = [c for r, c in screen.tiles if r == row]
        line = [screen.tiles.get((row, c), NOTHING) for c in range(max(columns) + 1)]
        line = [codes.get(t, t) for t in line]
        c, moved = min(columns), False
        if row in first:
            out.append(bytes([NEXT_LINE]))
            if last == row - 1 and 0 <= c - x < MOVE_SIZE:
                c, moved = x, True
        while c < len(line):
            n = 1
            while c + n < len(line) and line[c + n] == line[c]:
                n += 1
            if line[c] == codes[NOTHING] and n > MOVE_SIZE:
                c, moved = c + n, False
                continue
            if not moved:
                out.append(bytes([MOVE, c, row - 1]))       # the first row is printed one lower
                x, moved = c, True
            out += [bytes([REPEAT, line[c], n])] if n > REPEAT_SIZE else [bytes([line[c]])] * n
            c += n
        last = row
    return out + [bytes([END])]


def pack_texts(img, texts):
    """Each begins at its old address. What does not fit there goes on where something is free."""
    def bank(a):
        return TEXT_BANK if a < 0xA000 else TEXT_BANK - 1

    for a, b in FREE:
        if set(img.read(bank(a), a, b - a)) != {0xFF}:
            raise Mistake("bank %d is not free from %04X on" % (bank(a), a))
    starts = sorted(texts) + [TEXTS_END]
    ends, free = dict(zip(starts, starts[1:])), list(FREE)
    for start in sorted(texts, key=lambda a: sum(map(len, texts[a])) > ends[a] - a):     # those that fit leave some room
        at, end = start, ends[start]
        for i, piece in enumerate(texts[start]):
            rest = sum(map(len, texts[start][i:]))
            if at + rest > end and at + len(piece) + JUMP_SIZE > end:
                free.sort(key=lambda part: part[1] - part[0])
                if not free or free[-1][1] - free[-1][0] < len(piece) + JUMP_SIZE:
                    raise Mistake("%s: %d bytes too much, use fewer or simpler pictures" % (os.path.basename(PICTURES), rest))
                part = free.pop()
                img.put(bank(at), at, bytes([JUMP]) + part[0].to_bytes(2, "little"))
                at, end = part
            img.put(bank(at), at, piece)
            at += len(piece)
        free.append((at, end))


def pack(img, letters, font_bank):
    def font(code):
        a = (font_bank * 64 + code - 0x80) * 16
        return bytes(img.chr[a:a + 16])

    screens = read_screens(letters, font)
    smash = screens.pop(SMASH)
    if any(row or column >= len(SMASH_TILES) for row, column in smash.tiles):
        raise Mistake("%s: only %d x 1 tiles at 0 0" % (smash.where, len(SMASH_TILES)))
    for column, code in enumerate(SMASH_TILES):
        a, tile = (font_bank * 64 + code - 0x80) * 16, smash.tiles.get((0, column), NOTHING)
        if tile != smash.tiles.get((0, SMASH_TILES.index(code)), NOTHING):
            raise Mistake("%s: the 5th to 7th tile must be equal" % smash.where)
        img.chr[a:a + 16] = tile
    codes = number_tiles(screens)
    for tile, code in codes.items():
        a = (TILE_BANK * 64 + code - 0x80) * 16
        img.chr[a:a + 16] = tile
    pack_texts(img, {SCREENS[name]: commands(s, codes, LINES[name]) for name, s in screens.items()})
