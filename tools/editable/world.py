"""The world as maps for Tiled.

    map/world.tmx               256 x 224 chunks of 64x64 pixels
    map/chunks/NN.tmx           the 64 chunks of a tileset, each of 4x4 blocks
    map/blocks/NN.tmx           the 128 blocks of a tileset, each of 2x2 tiles, and what one can walk on
    map/scripts/                what people say and do, see events.py
    map/palettes.yaml           the colours, and which tilesets are used together
    map/pictures/               pictures of all that for Tiled. The build does not read them;
                                `tools/assets.py redraw` makes them again after changes.

The format in the ROM is described in runtime/wide.c. A sector of 4x4 chunks has one palette, one area and
two tilesets.
"""
import os
import re
from collections import Counter

from . import pictures, tiled
from .common import Mistake, records, scalar, write

HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
COLUMNS, FIRST_ROW, ROWS = 256, 32, 224     # the first 32 rows are not part of the world: other data is there
TILESETS, CHUNKS, BLOCKS, PALETTES = 32, 64, 128, 32
PALETTE_BANK, PALETTE_AT, GROUND_AT = 20, 0x9000, 0x8000
EVENT_CHUNKS = list(range(24, 32))          # numbers of values that scripts can change; the world uses 27 and 30
WALL, LEDGE, WATER, STAIRS = 0x10, 0x20, 0x40, 0x80
CORNERS = [(1, 0), (1, 1), (0, 1), (0, 0)]  # x, y of the quarter of a block for bits 0-3 of the ground


# ---- where things are in the ROM: positions in the program ROM ----
def sector_at(col, row):
    return (row >> 5) * 0x4000 + 0x3800 + ((row >> 2 & 7) << 8) + (col & 0xFC)


def chunk_at(col, row):
    return (row >> 5) * 0x4000 + ((row & 31) << 8) + col


def definition_at(tileset, chunk, i):
    """the block; 0x1000 further its palette in b6-7"""
    return (tileset >> 2) * 0x4000 + 0x2000 + ((tileset & 3) << 10 | chunk << 4 | i)


def tiles_at(tileset, block):
    return (tileset >> 2) * 0x4000 + 0x3000 + ((tileset & 3) << 9 | block << 2)


def low_bits(img, a, value):
    img.prg[a] = img.prg[a] & 0xC0 | value


def high_bits(img, a, value):
    img.prg[a] = img.prg[a] & 0x3F | value << 6


def sector(img, col, row):
    """-> palette, area, tileset 1, tileset 2"""
    a = sector_at(col, row)
    return tuple(b & 0x3F for b in img.prg[a:a + 4])


# ---- drawing ----
class Artist:
    """draws tiles, blocks and chunks from the image"""

    def __init__(self, img):
        self.img, self.Image = img, pictures.pillow()
        text = open(os.path.join(HERE, "runtime", "ppu.c"), encoding="utf-8").read()
        table = re.search(r"nes_rgb\[64\] = \{(.*?)\};", text, re.S)[1]
        self.rgb = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)", table)]
        self.blocks = {}
        self.values = img.read(24, 0x9E00, 64)      # values that scripts change, as in a new game

    def colour(self, palette, i):
        c = self.img.byte(PALETTE_BANK, PALETTE_AT + palette * 16 + (i if i & 3 else 0))
        if i == 14:
            c = 0x30
        elif i == 12:
            c = 0x0F
        if c & 0x80:
            c = self.values[c & 0x3F]
        n = self.rgb[c & 0x3F]
        return n >> 16 & 255, n >> 8 & 255, n & 255

    def block(self, tileset, number, palette, colours):
        key = tileset, number, palette, colours
        if key not in self.blocks:
            four = [self.colour(palette, colours * 4 + i) for i in range(4)]
            a = tiles_at(tileset, number)
            p = bytearray(16 * 16 * 3)
            for i in range(4):
                t = pictures.tile(self.img.chr, tileset, self.img.prg[a + i] & 0x3F)
                for y in range(8):
                    at = ((i >> 1) * 8 + y) * 48 + (i & 1) * 24
                    p[at:at + 24] = b"".join(bytes(four[v]) for v in t[y * 8:y * 8 + 8])
            self.blocks[key] = self.Image.frombytes("RGB", (16, 16), bytes(p))
        return self.blocks[key]

    def draw_chunk(self, to, x, y, both, chunk, palette):
        """both: the two tilesets of the sector; chunk: b6 = from the second"""
        own = both[chunk >> 6 & 1], both[~chunk >> 6 & 1]
        for i in range(16):
            a = definition_at(own[0], chunk & 63, i)
            b = self.img.prg[a]
            to.paste(self.block(own[b >> 7], b & 127, palette, self.img.prg[a + 0x1000] >> 6), (x + (i & 3) * 16, y + (i >> 2) * 16))

    def save(self, picture, folder, name):
        path = os.path.join(folder, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        picture.quantize(256, dither=0).save(path) if picture.mode == "RGB" else picture.save(path)


def numbers_picture(Image, count, size, text_of, colour_of):
    from PIL import ImageDraw
    p = Image.new("RGBA", (16 * size, (count + 15) // 16 * size))
    d = ImageDraw.Draw(p)
    for n in range(count):
        x, y = n % 16 * size, n // 16 * size
        d.rectangle((x, y, x + size - 1, y + size - 1), fill=colour_of(n), outline=(255, 255, 255, 160))
        d.text((x + 4, y + 2), text_of(n), fill=(255, 255, 255, 255))
    return p


def mix(n, alpha):
    import colorsys
    r, g, b = colorsys.hsv_to_rgb(n * 0.618 % 1, .7, .8)
    return int(r * 255), int(g * 255), int(b * 255), alpha


# ---- combinations of two tilesets and a palette ----
def combination_name(c):
    return "%02d+%02d_palette%02d.tsx" % c


def parse_combination(name):
    m = re.match(r"(\d+)\+(\d+)_palette(\d+)\.tsx$", name)
    return tuple(int(x) for x in m.groups()) if m else None


def combinations(img):
    """of the world, the most frequent first"""
    count = Counter()
    for row in range(FIRST_ROW, 256, 4):
        for col in range(0, 256, 4):
            p, _, a, b = sector(img, col, row)
            count[a, b, p] += 1
    return [c for c, _ in sorted(count.items(), key=lambda x: (-x[1], x[0]))]


def usual(known, tileset):
    """-> the most frequent partner of a tileset and their palette"""
    for a, b, p in known:
        if a == tileset or b == tileset:
            return (b if a == tileset else a), p
    return tileset, 1


PER_COMBINATION = 128 + len(EVENT_CHUNKS)


def draw(img, folder, known):
    """all pictures for Tiled"""
    art = Artist(img)
    for c in known:
        a, b, palette = c
        sheet = art.Image.new("RGB", (8 * 64, PER_COMBINATION // 8 * 64))
        for n in range(128):
            art.draw_chunk(sheet, n % 8 * 64, n // 8 * 64, (a, b), n, palette)
        for i, e in enumerate(EVENT_CHUNKS):
            n = 128 + i
            art.draw_chunk(sheet, n % 8 * 64, n // 8 * 64, (a, b), art.values[e] & 0x7F, palette)
        name = combination_name(c)
        art.save(sheet, folder, "map/pictures/" + name.replace(".tsx", ".png"))
        tiled.save_tileset(folder, "map/pictures/" + name, name.replace(".tsx", ".png"), 64, 8, PER_COMBINATION, sheet.width, sheet.height)
    for t in range(TILESETS):
        partner, palette = usual(known, t)
        sheet = art.Image.new("RGB", (256, 512))
        for colours in range(4):
            for n in range(BLOCKS):
                sheet.paste(art.block(t, n, palette, colours), (n % 16 * 16, (colours * 8 + n // 16) * 16))
        art.save(sheet, folder, "map/pictures/blocks%02d.png" % t)
        tiled.save_tileset(folder, "map/pictures/blocks%02d.tsx" % t, "blocks%02d.png" % t, 16, 16, 512, 256, 512)
        tiled.save_tileset(folder, "map/pictures/tiles%02d.tsx" % t, "../../" + pictures.name(t), 8, 16, 64, 128, 32)
    art.save(numbers_picture(art.Image, 64, 64, lambda n: "area %d" % n, lambda n: mix(n, 110)), folder, "map/pictures/areas.png")
    tiled.save_tileset(folder, "map/pictures/areas.tsx", "areas.png", 64, 16, 64, 1024, 256)
    marks = art.Image.new("RGBA", (40, 8))
    for i, c in enumerate(((255, 0, 0, 150), (255, 0, 255, 200), (255, 160, 0, 200), (0, 120, 255, 200), (0, 220, 0, 200))):
        marks.paste(c, (i * 8 + (i > 0) * 2, (i > 0) * 2, i * 8 + 8 - (i > 0) * 2, 8 - (i > 0) * 2))
    art.save(marks, folder, "map/pictures/ground.png")
    tiled.save_tileset(folder, "map/pictures/ground.tsx", "ground.png", 8, 5, 5, 40, 8)


# ---- palettes.yaml ----
def unpack_palettes(img, folder, known):
    out = ["""# The colours of the map.
#
# colors       4 times 4 colours of the NES (0x00-0x3F). The first of each four is the same everywhere: the background.
#              From 0x80 on: a value that scripts can change.
# outside      what is shown outside of a room: tileset, and number of the chunk (from 64 on in that tileset)
# unused       two colours without a meaning

palettes:
"""]
    for p in range(PALETTES):
        d = img.read(PALETTE_BANK, PALETTE_AT + p * 16, 16)
        out.append("- {palette: %d, colors: [%s], outside: [%d, %d], unused: [%d, %d]}\n" % (
            p, ", ".join("0x%02X" % c for c in d[:12]), d[12], d[14], d[13], d[15]))
    out.append("""
# Which two tilesets and which palette can be used together in a sector of the world (4x4 chunks). For each there is a
# tileset in Tiled. After adding one, run `python tools/assets.py redraw` and add its new .tsx file to world.tmx.
combinations:
""")
    out += ["- [%d, %d, %d]\n" % c for c in known]
    write(folder, "map/palettes.yaml", "".join(out))


def pack_palettes(img, folder):
    name = "map/palettes.yaml"
    for p, r in records(folder, name, "palette", "palettes"):
        if p >= PALETTES:
            r.mistake("the last palette is %d" % (PALETTES - 1))
        c, outside, unused = r.numbers("colors", 12, 255), r.numbers("outside", 2, 255), r.numbers("unused", 2, 255)
        r.done()
        img.put(PALETTE_BANK, PALETTE_AT + p * 16, bytes(c + [outside[0], unused[0], outside[1], unused[1]]))


def listed_combinations(folder):
    from .common import load
    out = []
    for c in (load(folder, "map/palettes.yaml") or {}).get("combinations") or []:
        if not isinstance(c, list) or len(c) != 3 or not (0 <= c[0] < TILESETS and 0 <= c[1] < TILESETS and 0 <= c[2] < PALETTES):
            raise Mistake("map/palettes.yaml, combinations: %s must be [tileset, tileset, palette]" % scalar(c))
        out.append(tuple(c))
    return out


# ---- the three kinds of maps ----
def unpack_blocks(img, folder):
    for t in range(TILESETS):
        size = 32, 16
        tiles, corners, kinds = ([[0] * 32 for _ in range(16)] for _ in range(3))
        for b in range(BLOCKS):
            x, y, a = b % 16 * 2, b // 16 * 2, tiles_at(t, b)
            ground = img.byte(PALETTE_BANK, GROUND_AT + t * 128 + b)
            for i in range(4):
                tiles[y + (i >> 1)][x + (i & 1)] = 1 + (img.prg[a + i] & 0x3F)
                if ground >> i & 1:
                    corners[y + CORNERS[i][1]][x + CORNERS[i][0]] = 65
                if ground >> (4 + i) & 1:
                    kinds[y + (i >> 1)][x + (i & 1)] = 66 + i
        tiled.save_map(folder, "map/blocks/%02d.tmx" % t, size, 8, [(1, "../pictures/tiles%02d.tsx" % t), (65, "../pictures/ground.tsx")],
                       [("tiles", tiles, {}), ("walls", corners, {}), ("ground", kinds, {})])


def pack_blocks(img, folder):
    for t in range(TILESETS):
        m = tiled.Map(folder, "map/blocks/%02d.tmx" % t, (32, 16))
        tiles, corners, kinds = m.layer("tiles"), m.layer("walls"), m.layer("ground")
        for b in range(BLOCKS):
            x, y, ground = b % 16 * 2, b // 16 * 2, 0
            for i in range(4):
                cx, cy = x + (i & 1), y + (i >> 1)
                f = m.tile(tiles[cy][cx], cx, cy)
                if not f or f[0] != "tiles%02d.tsx" % t:
                    raise Mistake("%s: column %d, row %d must have a tile of tiles%02d" % (m.name, cx, cy, t))
                low_bits(img, tiles_at(t, b) + i, f[1])
                if corners[y + CORNERS[i][1]][x + CORNERS[i][0]]:
                    ground |= 1 << i
                k = m.tile(kinds[cy][cx], cx, cy)
                if k:
                    if k[0] != "ground.tsx" or not 1 <= k[1] <= 4:
                        raise Mistake("%s: column %d, row %d: only the marks for wall, ledge, water and stairs belong into the layer ground" % (m.name, cx, cy))
                    ground |= 0x10 << (k[1] - 1)
            img.put(PALETTE_BANK, GROUND_AT + t * 128 + b, bytes([ground]))


def unpack_chunks(img, folder, known):
    for t in range(TILESETS):
        partner, _ = usual(known, t)
        rows = [[0] * 32 for _ in range(32)]
        for c in range(CHUNKS):
            for i in range(16):
                a = definition_at(t, c, i)
                rows[c // 8 * 4 + (i >> 2)][c % 8 * 4 + (i & 3)] = 1 + ((img.prg[a] >> 7) << 9 | (img.prg[a + 0x1000] >> 6) << 7 | img.prg[a] & 127)
        # the second one stands for "the other tileset of the sector", whichever that is
        tiled.save_map(folder, "map/chunks/%02d.tmx" % t, (32, 32), 16, [(1, "../pictures/blocks%02d.tsx" % t), (513, "../pictures/blocks%02d.tsx" % partner)],
                       [("blocks", rows, {})])


def pack_chunks(img, folder):
    for t in range(TILESETS):
        m = tiled.Map(folder, "map/chunks/%02d.tmx" % t, (32, 32))
        rows = m.layer("blocks")
        for y in range(32):
            for x in range(32):
                gid = rows[y][x]
                if not 1 <= gid <= 1024:
                    raise Mistake("%s: column %d, row %d must have a block of its two tilesets" % (m.name, x, y))
                n = gid - 1
                a = definition_at(t, y // 4 * 8 + x // 4, (y & 3) << 2 | x & 3)
                img.prg[a] = (n >> 9) << 7 | n & 127
                high_bits(img, a + 0x1000, n >> 7 & 3)


def unpack_world(img, folder, known, objects):
    first = {c: 1 + i * PER_COMBINATION for i, c in enumerate(known)}
    areas = 1 + len(known) * PER_COMBINATION
    chunks, area_rows = [], []
    for row in range(FIRST_ROW, FIRST_ROW + ROWS):
        line, area_line = [], []
        for col in range(COLUMNS):
            palette, area, a, b = sector(img, col, row)
            n = img.prg[chunk_at(col, row)]
            if n & 0x80:
                n = 128 + EVENT_CHUNKS.index(n & 0x3F)
            line.append(first[a, b, palette] + n)
            area_line.append(areas + area)
        chunks.append(line)
        area_rows.append(area_line)
    tilesets = [(first[c], "pictures/" + combination_name(c)) for c in known] + [(areas, "pictures/areas.tsx")]
    tiled.save_map(folder, "map/world.tmx", (COLUMNS, ROWS), 64, tilesets,
                   [("chunks", chunks, {}), ("areas", area_rows, {"visible": "0", "opacity": "0.6"})], objects)


def pack_world(img, folder):
    m = tiled.Map(folder, "map/world.tmx", (COLUMNS, ROWS))
    chunks, areas = m.layer("chunks"), m.layer("areas")
    for y in range(0, ROWS, 4):
        for x in range(0, COLUMNS, 4):
            where = "%s, sector at column %d, row %d" % (m.name, x, y)
            used, area = {}, {}
            for i in range(16):
                cx, cy = x + (i & 3), y + (i >> 2)
                f, g = m.tile(chunks[cy][cx], cx, cy), m.tile(areas[cy][cx], cx, cy)
                c = parse_combination(f[0]) if f else None
                if not c:
                    raise Mistake("%s: there is no chunk at column %d, row %d" % (where, cx, cy))
                if not g or g[0] != "areas.tsx":
                    raise Mistake("%s: there is no area at column %d, row %d" % (where, cx, cy))
                used[c], area[g[1]] = (cx, cy), (cx, cy)
                n = f[1]
                a = chunk_at(cx, cy + FIRST_ROW)
                if n >= 128:
                    # b6 of these numbers has no meaning, keep it
                    old, new = img.prg[a], 0x80 | EVENT_CHUNKS[n - 128]
                    n = old if old & 0xBF == new else new
                img.prg[a] = n
            if len(used) > 1:
                raise Mistake("%s: all 4x4 chunks of a sector must be of the same tileset, but there are %s" % (
                    where, " and ".join("%s (column %d, row %d)" % ((combination_name(c)[:-4],) + at) for c, at in used.items())))
            if len(area) > 1:
                raise Mistake("%s: a sector belongs to one area, but there are %s" % (where, sorted(area)))
            (a, b, palette), = used
            number, = area
            if a >= TILESETS or b >= TILESETS or palette >= PALETTES:
                raise Mistake("%s: %s does not exist" % (where, combination_name((a, b, palette))))
            at = sector_at(x, y + FIRST_ROW)
            for i, v in enumerate((palette, number, a, b)):
                low_bits(img, at + i, v)
    return m


def unpack(img, folder):
    from . import events
    objects = events.unpack(img, folder)
    known = combinations(img)
    unpack_palettes(img, folder, known)
    unpack_blocks(img, folder)
    unpack_chunks(img, folder, known)
    unpack_world(img, folder, known, objects)


def pack(img, folder):
    pack_palettes(img, folder)
    pack_blocks(img, folder)
    pack_chunks(img, folder)
    world = pack_world(img, folder)
    from . import events
    events.pack(img, folder, world)


def redraw(img, folder):
    """img: with all changes"""
    draw(img, folder, listed_combinations(folder))


def check(img):
    return 0
