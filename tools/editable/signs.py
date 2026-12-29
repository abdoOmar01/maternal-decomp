"""config/arabic_signs.txt: words that are part of pictures in the Arabic version: signs, shop boards, the town map, logos."""
import os
import re

from . import world
from .common import Mistake
from .pictures import HERE, tile
from .title import COLOURS, tile_of

PICTURES = os.path.join(HERE, "config", "arabic_signs.txt")
HEIGHT = 11                                     # of the small letters
FORMS = "first", "middle", "last", "alone"
LAM_ALEF = "ل[اأ]"
NUMBERS = r"(-?\d+)"
MAP_BANK, MAP_TILES, MAP_CODES = 0x5B, 0x58, 192        # of the picture ROM: the layout, and its tiles 00-BF
MAP_COLUMNS, MAP_ROWS = 32, 30
SQUARE = 16                                     # of the paper of the map
PAPER = 16, 16                                  # there it is empty
LOGO_BANK, LOGOS, LOGOS_END = 0x48, (26, 0xBE7A), 0xBED4        # tiles 00-7F of the credits; the commands that draw the logos
DRAW_COLUMN, GO_TO, WAIT = 5, 8, 1              # commands, see src/ending.c


class Canvas:
    """a part of a picture, as numbers 0-3"""
    def __init__(self, where, columns, rows, tile_at):
        """tile_at(column, row) -> 64 numbers"""
        self.where, self.columns, self.rows = where, columns, rows
        self.dots = [[0] * (columns * 8) for _ in range(rows * 8)]
        for y in range(rows):
            for x in range(columns):
                t = tile_at(x, y)
                for i in range(8):
                    self.dots[y * 8 + i][x * 8:x * 8 + 8] = t[i * 8:i * 8 + 8]
        self.old = [list(r) for r in self.dots]

    def mistake(self, text):
        raise Mistake("%s, %s: %s" % (os.path.basename(PICTURES), self.where, text))

    def put(self, x, y, colour):
        if not (0 <= y < self.rows * 8 and 0 <= x < self.columns * 8):
            self.mistake("%d %d is outside of it" % (x, y))
        self.dots[y][x] = colour

    def fill(self, x, y, width, height, colour):
        for i in range(height):
            for k in range(width):
                self.put(x + k, y + i, colour)

    ink = put

    def write(self, right, top, colour, words, letters):
        rows = letters.line(words, self)
        left = right + 1 - len(rows[0])
        for y, row in enumerate(rows):
            for x, c in enumerate(row):
                if c == "#":
                    self.ink(left + x, top + y, colour)

    def picture(self, x, y, rows):
        for i, row in enumerate(rows):
            for k, c in enumerate(row):
                if c != "_":
                    self.put(x + k, y + i, COLOURS.index(c))

    def tile(self, column, row):
        """-> 16 bytes"""
        return tile_of(["".join(COLOURS[v] for v in self.dots[row * 8 + i][column * 8:column * 8 + 8]) for i in range(8)])

    def changed(self):
        return self.dots != self.old


class SmallLetters:
    def __init__(self):
        self.shapes = {}                        # (letter, form) -> rows

    def add(self, names, rows):
        rows = [r.split() for r in rows]
        if len(rows) != HEIGHT or any(len(r) != len(names) for r in rows):
            raise Mistake("%s: %s need %d lines with %d parts" % (os.path.basename(PICTURES), " ".join(names), HEIGHT, len(names)))
        for i, name in enumerate(names):
            letter, _, form = name.partition("-")
            shape = [r[i] for r in rows]
            if form not in FORMS or len(set(map(len, shape))) != 1 or not re.fullmatch("[.#]+", "".join(shape)):
                raise Mistake("%s: cannot read %s" % (os.path.basename(PICTURES), name))
            self.shapes[letter, form] = shape

    def word(self, word, canvas):
        """- in front: joined to something before it"""
        joined, word = word[0] == "-", word.lstrip("-")
        letters, out = re.findall(LAM_ALEF + "|.", word), [""] * HEIGHT
        for i, letter in enumerate(letters):
            behind = i + 1 < len(letters) and any((letter, f) in self.shapes for f in ("first", "middle"))
            form = ("middle" if behind else "last") if joined else ("first" if behind else "alone")
            if (letter, form) not in self.shapes:
                canvas.mistake("there is no small letter %s-%s for %r" % (letter, form, word))
            gap = "." if i and not joined else ""
            out = [a + gap + b for a, b in zip(self.shapes[letter, form], out)]
            joined = behind
        return out

    def line(self, words, canvas):
        words = [self.word(w, canvas) for w in reversed(words.split())]
        return ["...".join(w[i] for w in words) for i in range(HEIGHT)]


# ---- three places for a canvas ----
class Tiles(Canvas):
    """tiles that nothing else uses"""
    def __init__(self, img, where, bank, codes):
        self.img, self.bank, self.codes = img, bank, codes
        super().__init__(where, len(codes[0]), len(codes), lambda x, y: tile(img.chr, bank, codes[y][x]))

    def store(self):
        for y, row in enumerate(self.codes):
            for x, code in enumerate(row):
                a = (self.bank * 64 + code) * 16
                self.img.chr[a:a + 16] = self.tile(x, y)


class Wall(Canvas):
    """a part of chunks beside each other; other chunks can have the same blocks, so changed blocks get new numbers"""
    def __init__(self, img, where, tileset, chunks, place, size):
        self.img, self.tileset, self.chunks, self.place = img, tileset, chunks, place

        def tile_at(x, y):
            a, i = self.block(x, y)
            return tile(img.chr, tileset, img.prg[world.tiles_at(tileset, img.prg[a] & 127) + i] & 63)
        super().__init__(where, size[0], size[1], tile_at)

    def block(self, column, row):
        """-> position of its definition, which quarter"""
        x, y = self.place[0] + column, self.place[1] + row
        if not (0 <= x < len(self.chunks) * 8 and 0 <= y < 8):
            self.mistake("goes beyond the chunks")
        a = world.definition_at(self.tileset, self.chunks[x // 8], (y >> 1) << 2 | (x & 7) >> 1)
        if self.img.prg[a] & 0x80:
            self.mistake("a block there is from the other tileset")
        return a, (y & 1) << 1 | x & 1

    def colours(self, column, like):
        """the block there gets the colours of another one"""
        to, a = self.block(column, 0)[0], self.block(like, 0)[0]
        world.high_bits(self.img, to + 0x1000, self.img.prg[a + 0x1000] >> 6)


def store_walls(img, tileset, walls, room):
    """room: tiles that are free as soon as the old words are gone"""
    codes = {bytes(img.chr[(tileset * 64 + n) * 16:][:16]): n for n in reversed(range(64)) if n not in room}
    free_tiles, blocks, new = sorted(room), {}, {}
    for wall in walls:
        for y in range(wall.rows):
            for x in range(wall.columns):
                a, i = wall.block(x, y)
                data = wall.tile(x, y)
                if new.setdefault((a, i), data) != data:
                    wall.mistake("column %d, row %d looks different in another sign with the same chunk" % (x, y))
                blocks.setdefault(a, [img.prg[world.tiles_at(tileset, img.prg[a] & 127) + k] & 63 for k in range(4)])
    for (a, i), data in new.items():
        if data not in codes:
            if not free_tiles:
                raise Mistake("%s: the signs of tileset %d need %d tiles more than there are" % (
                    os.path.basename(PICTURES), tileset, len({d for d in new.values() if d not in codes})))
            codes[data] = free_tiles.pop(0)
            at = (tileset * 64 + codes[data]) * 16
            img.chr[at:at + 16] = data
        blocks[a][i] = codes[data]
    for n in free_tiles:                        # nothing uses them now
        img.chr[(tileset * 64 + n) * 16:(tileset * 64 + n + 1) * 16] = bytes(16)

    def ground(block):
        return img.at(world.PALETTE_BANK, world.GROUND_AT + tileset * 128 + block)
    known = {}
    used = blocks_in_use(img, tileset, blocks)
    for b in sorted(used):
        known.setdefault((*(img.prg[world.tiles_at(tileset, b) + k] & 63 for k in range(4)), img.prg[ground(b)]), b)
    free_blocks = [b for b in range(world.BLOCKS) if b not in used]
    for a, four in blocks.items():
        if any(n in room and n not in codes.values() for n in four):
            raise Mistake("%s: a part of an old sign is left in tileset %d" % (os.path.basename(PICTURES), tileset))
        key = (*four, img.prg[ground(img.prg[a] & 127)])
        if key not in known:
            if not free_blocks:
                raise Mistake("%s: tileset %d has no blocks left" % (os.path.basename(PICTURES), tileset))
            known[key] = b = free_blocks.pop(0)
            for k in range(4):
                world.low_bits(img, world.tiles_at(tileset, b) + k, four[k])
            img.prg[ground(b)] = key[4]
        img.prg[a] = known[key]


def blocks_in_use(img, tileset, except_for):
    """of a tileset, by its own chunks and those of the tilesets beside it"""
    beside = {(b if a == tileset else a) for a, b, _ in world.combinations(img) if tileset in (a, b)}
    out = set()
    for t in beside | {tileset}:
        for i in range(world.CHUNKS * 16):
            a = world.definition_at(t, i >> 4, i & 15)
            if a not in except_for and (img.prg[a] >> 7) == (t != tileset):
                out.add(img.prg[a] & 127)
    return out


class TownMap(Canvas):
    def __init__(self, img, where):
        self.img = img
        super().__init__(where, MAP_COLUMNS, MAP_ROWS, lambda x, y: tile(img.chr, MAP_TILES, img.chr[MAP_BANK * 1024 + y * 32 + x]))

    def paper(self, x, y, width, height):
        for i in range(y, y + height):
            for k in range(x, x + width):
                self.put(k, i, self.on_paper(k, i))

    def on_paper(self, x, y):
        return self.old[PAPER[1] + y % SQUARE][PAPER[0] + x % SQUARE]

    def ink(self, x, y, colour):
        if self.dots[y][x] != self.on_paper(x, y):
            self.mistake("letters over a part of the map at %d %d" % (x, y))
        self.put(x, y, colour)

    def store(self):
        codes = {}
        for y in range(self.rows):
            for x in range(self.columns):
                self.img.chr[MAP_BANK * 1024 + y * 32 + x] = codes.setdefault(self.tile(x, y), len(codes)) & 0xFF
        if len(codes) > MAP_CODES:
            self.mistake("%d different tiles, there is only room for %d" % (len(codes), MAP_CODES))
        for data, code in codes.items():
            a = (MAP_TILES * 64 + code) * 16
            self.img.chr[a:a + 16] = data


class Logo(Canvas):
    """in the credits: a picture on the empty screen"""
    def __init__(self, where, place, size):
        self.place = place
        super().__init__(where, size[0], size[1], lambda x, y: [0] * 64)


def store_logos(img, logos):
    """They take the place of the old ones and of the titles, which are texts now."""
    codes, commands = {bytes(16): 0}, b""
    for logo in logos:
        commands += bytes([DRAW_COLUMN]) + (0x2000 + logo.place[1] * 32 + logo.place[0]).to_bytes(2, "little") + bytes([logo.columns, logo.rows])
        commands += bytes(codes.setdefault(logo.tile(x, y), len(codes)) for y in range(logo.rows) for x in range(logo.columns))
    left = LOGOS_END - LOGOS[1] - len(commands)
    if len(codes) > 128 or left < 0 or left == 1:
        raise Mistake("%s: the logos take %d tiles and %d bytes, there is only room for 128 and %d (and one byte must not be left)" % (
            os.path.basename(PICTURES), len(codes), len(commands), LOGOS_END - LOGOS[1]))
    if left:
        commands += bytes([WAIT, 1]) if left == 2 else bytes([GO_TO]) + LOGOS_END.to_bytes(2, "little")
    img.put(*LOGOS, commands)
    img.chr[LOGO_BANK * 1024:(LOGO_BANK + 2) * 1024] = b"".join(codes).ljust(2048, b"\0")


# ---- the file ----
def read(img):
    """-> [canvas], tileset -> free tiles"""
    lines = [l.rstrip() for l in open(PICTURES, encoding="utf-8").read().split("\n")]
    lines = [l for l in lines if l and not l.startswith("# ") and l != "#"]
    letters, out, room, canvas, k = SmallLetters(), [], {}, None, 0
    pixels = re.compile("[%s_]+" % re.escape(COLOURS))
    while k < len(lines):
        line, k = lines[k], k + 1
        kind, _, rest = line.partition(" ")
        numbers = [int(x) for x in re.findall(r"-?\d+", rest)]
        m = re.fullmatch(r"tiles (\d+): ([0-9A-F /]+)", line)
        if m:
            codes = [[int(x, 16) for x in r.split()] for r in m[2].split("/")]
            canvas = Tiles(img, line, int(m[1]), codes)
            out.append(canvas)
            continue
        m = re.fullmatch(r"wall (\d+)\.([\d+]+): (\d+) (\d+) (\d+) (\d+)", line)
        if m:
            canvas = Wall(img, line, int(m[1]), [int(c) for c in m[2].split("+")], (int(m[3]), int(m[4])), (int(m[5]), int(m[6])))
            out.append(canvas)
            continue
        m = re.fullmatch(r"logo (\d+) (\d+) (\d+) (\d+)", line)
        if m:
            canvas = Logo(line, (int(m[1]), int(m[2])), (int(m[3]), int(m[4])))
            out.append(canvas)
            continue
        m = re.fullmatch(r"room (\d+): ([0-9A-F]+)-([0-9A-F]+)", line)
        if m:
            room[int(m[1])] = set(range(int(m[2], 16), int(m[3], 16) + 1))
            continue
        if line == "map":
            canvas = TownMap(img, line)
            out.append(canvas)
            continue
        if kind == "letters":
            letters.add(rest.split(), lines[k:k + HEIGHT])
            k += HEIGHT
            continue
        m = re.fullmatch(r"write %s %s ([%s]) (.+)" % (NUMBERS, NUMBERS, re.escape(COLOURS)), line)
        if canvas and m:
            canvas.write(int(m[1]), int(m[2]), COLOURS.index(m[3]), m[4], letters)
            continue
        m = re.fullmatch(r"fill (\d+) (\d+) (\d+) (\d+) ([%s])" % re.escape(COLOURS), line)
        if canvas and m:
            canvas.fill(*numbers, COLOURS.index(m[5]))
        elif isinstance(canvas, TownMap) and kind == "paper" and len(numbers) == 4:
            canvas.paper(*numbers)
        elif isinstance(canvas, Wall) and kind == "colours" and len(numbers) == 2:
            canvas.colours(*numbers)
        elif canvas and kind == "picture" and len(numbers) == 2:
            rows = []
            while k < len(lines) and pixels.fullmatch(lines[k]):
                rows.append(lines[k])
                k += 1
            canvas.picture(*numbers, rows)
        else:
            raise Mistake("%s: cannot read %r" % (os.path.basename(PICTURES), line))
    return out, room


def pack(img):
    canvases, room = read(img)
    walls = {}
    for c in canvases:
        if not c.changed():
            c.mistake("nothing is new in it")
        if isinstance(c, Wall):
            walls.setdefault(c.tileset, []).append(c)
        elif not isinstance(c, Logo):
            c.store()
    store_logos(img, [c for c in canvases if isinstance(c, Logo)])
    for tileset, some in walls.items():
        store_walls(img, tileset, some, room.get(tileset, set()))
