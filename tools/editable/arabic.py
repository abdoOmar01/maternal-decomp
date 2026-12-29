"""translation/ar/: the Arabic version. It is laid over the game after everything else (tools/assets.py build).

The font has only Arabic letters (config/arabic_font.txt), so every text must be replaced. Texts hold plain letters;
src/text.c joins them and prints from right to left, with the table made here.

messages.txt     "== 1F0" starts a message, as in assets/messages.txt, but each line is a whole paragraph: one waits for
                 a button before the next one. Lines are broken automatically, also before a •. | is a line break,
                 "[choice] a, b" the two answers of a question, "[exactly] ..." a line that keeps its spaces.
                 {number:one/two/few/many} is the word that fits the number: for 1, 2, 3-10 and the rest. In it # is
                 the number and _ a space.
                 {target:X/Y} is X, or Y if the name of {target} is feminine; also with the other names of people.
windows.txt      "bank:address = text", a line of a window. It must be as wide as the original. chr = picture ROM.
                 + instead of = allows any width; := stands for all lines from there on, with | between them.
names.yaml       enemies, items (with PSI and places, from 192 and 128 on): number or range -> name; heroes: what they
                 are called at first; forbidden: names that a player cannot take; feminine: names from the other lists
"""
import os
import re

from . import battles, common, menus, messages, signs, title
from .common import CALL, END, MEMORY, NEXT_LINE, OPERANDS, REPEAT, Mistake, encode, load, read_text, text_length
from .pictures import HERE

FONT = os.path.join(HERE, "config", "arabic_font.txt")
FONT_BANK = 0x7E                                # of the picture ROM: tiles 80-BF, then C0-FF
TALL, TALL_FORMS = 11, ["alone", "last", "tight"]        # letters that reach into the tile below, see runtime/ppu.c
FORMS = ["alone", "last", "first", "middle"]    # the order in letter_forms, see src/text.c
# printed from the other side: these look into the other direction
FLIPPED = [0xA2, 0xA3, 0xA6, 0xA8, 0xA9, 0xDB, 0xDD, 0xDE, 0xDF, 0xE0, 0xFB, 0xFD, 0xFF]
LATIN = set(range(0xC1, 0xDB)) | set(range(0xE1, 0xFB))


def read_font():
    """-> [(code, letter, form, rows of 8 bits)]: 8 rows, or TALL if it reaches into the tile below"""
    pixels = re.compile(r"[.#]{8}( |$)")
    lines = [l for l in open(FONT, encoding="utf-8").read().split("\n") if pixels.match(l) or l.strip() and l[0] != "#"]
    out, k = [], 0
    while k < len(lines):
        names, end = lines[k].split(), k + 1
        while end < len(lines) and pixels.match(lines[end]):
            end += 1
        rows = [l.split() for l in lines[k + 1:end]]
        if len(rows) not in (8, TALL) or any(len(r) != len(names) or any(not re.fullmatch(r"[.#]{8}", x) for x in r) for r in rows):
            raise Mistake("%s: the letters below %r are not 8 x 8 or 8 x %d" % (os.path.basename(FONT), lines[k], TALL))
        for i, name in enumerate(names):
            m = re.fullmatch(r"([0-9A-F]{2}):(.)(?:-(\w+))?", name)
            if not m:
                raise Mistake("%s: cannot read %r" % (os.path.basename(FONT), name))
            out.append((int(m[1], 16), m[2], m[3], [int(r[i].replace(".", "0").replace("#", "1"), 2) for r in rows]))
        k = end
    codes = [c for c, _, form, rows in out if len(rows) == 8 or form == "alone"]
    if len(set(codes)) != len(codes):
        raise Mistake("%s: a code is there twice" % os.path.basename(FONT))
    return out


class Letters:
    def __init__(self):
        font = read_font()
        self.font = [f for f in font if len(f[3]) == 8]
        tall = {}
        for code, letter, form, rows in font:
            if len(rows) == TALL:
                tall.setdefault((code, letter), {})[form] = rows
        self.tall, self.tall_rows = bytearray(256), []          # code -> its number, from 1; its rows
        for n, ((code, letter), forms) in enumerate(tall.items()):
            self.tall[code] = n + 1
            self.font.append((code, letter, "end", forms["alone"][:8]))
            for form in TALL_FORMS:
                self.tall_rows.append(bytes(forms.get(form, forms["last"])))
        shapes = {}
        for code, letter, form, _ in self.font:
            shapes.setdefault(letter, {})[form] = code
        shapes["ى"]["start"] = shapes["ي"]["start"]      # inside of a name it can only be meant as ya
        self.codes, self.forms = {}, bytearray(256 * 4)
        self.lam_alef = bytearray(256)
        for letter, s in shapes.items():
            code = s.get("alone", s.get("end", s.get(None)))
            self.codes[letter] = code
            if None in s:
                continue                        # not a letter
            alone, last = code, s.get("last", s.get("end", 0))
            first = s.get("first", s.get("start", 0))
            if letter in "طظ":                  # one shape for everything
                first = code
            self.forms[code * 4:code * 4 + 4] = bytes([alone, last, first, s.get("middle", first)])
            self.lam_alef[code] = s.get("lam", 0)
        self.lam, self.lam_before_alef = self.codes["ل"], shapes["ل"]["alef"]

    def draw(self, img):
        def at(code):
            return (FONT_BANK * 64 + code - 0x80) * 16
        for code in FLIPPED:
            a = at(code)
            img.chr[a:a + 16] = bytes(int("{:08b}".format(b)[::-1], 2) for b in img.chr[a:a + 16])
        for code in LATIN:
            img.chr[at(code):at(code) + 16] = bytes(16)
        for code, _, _, rows in self.font:
            img.chr[at(code):at(code) + 16] = bytes(8) + bytes(rows)     # shade 2, like the other letters

    def joined(self, words):
        """-> [(code, form)] from right to left, like join_letters() in src/text.c"""
        codes, out = [self.codes.get(c, common.CODES.get(c)) for c in words], []
        if None in codes:
            raise Mistake("%s: there is no letter %r" % (os.path.basename(FONT), words[codes.index(None)]))
        forms = [self.forms[c * 4:c * 4 + 4] for c in codes]
        for i, code in enumerate(codes):
            before = i > 0 and forms[i][1] and forms[i - 1][2]
            behind = i + 1 < len(codes) and forms[i][2] and forms[i + 1][1]
            n = bool(before) + 2 * bool(behind)
            out.append((forms[i][n] if forms[i][0] else code, FORMS[n]))
            if before and codes[i - 1] == self.lam and self.lam_alef[code]:
                out[-2:] = [(self.lam_before_alef, "first"), (self.lam_alef[code], "last")]
        return out

    def use(self):
        """from now on encode() writes Arabic"""
        for table in (common.GLYPHS, ):
            for code in LATIN | {0xA2, 0xA7, 0xAB, 0xAC}:
                table.pop(code, None)
        new = {code: letter for letter, code in self.codes.items()}
        new.update({0xA2: "؟", self.codes["A"]: "A", self.codes["B"]: "B"})
        common.GLYPHS.update(new)
        common.CODES.clear()
        common.CODES.update({g: c for c, g in common.GLYPHS.items()})
        common.CODES['"'] = common.CODES["\u201d"]
        OPERANDS[COUNT] = 6
        OPERANDS[CHOICE] = 4                    # the letters behind them are skipped like any others


# ---- windows ----
COMMAND_STEP, COMMAND_COLUMNS = (19, 0xA1B2), 8   # from one column of the command window to the next
USE_CURSOR, USE_COLUMN = (19, 0xA2A0), 23        # of the item commands: their window begins one column earlier
FRAME = {"│": 0x24, "┃": 0x25}                  # these are drawn in the row for marks too
NOP = 0x05
# unused bytes, as addresses that the text can call: bank -> (address there, bank and address in the ROM, bytes)
POOLS = {0: [(0x8A50, 0x8A50, 128), (0x96CB, 0x96CB, 53), (0x9713, 0x9713, 59)], 25: [(0x6646, 0x9E46, 442)]}
NAMES_FREE = [(0x9F8, 0xA4E), (0x175C, 0x1780)]         # what is left of battles.NAMES_FREE
NARROW, WIDE = 20, 28


# {who:masculine/feminine} -> CHOICE, address of the name, both lengths, both texts; see lay_out_row() in src/text.c
CHOICE = 0x26
CHOICE_TOKEN = re.compile(r"\{(\w+):([^{}/ ]*)/([^{}/ ]*)\}")
WHO = ["leader", "hero", "user", "actor", "target"]
# {number:one/two/few/many} -> COUNT, address of the number, four lengths, four texts with THE_NUMBER
COUNT, THE_NUMBER = 0x27, 0x28
COUNT_TOKEN = re.compile(r"\{([a-z 2]+):([^{}/ ]*)/([^{}/ ]*)/([^{}/ ]*)/([^{}/ ]*)\}")
COUNTED = ["amount", "number", "number 2"]      # those of two bytes


def encode_count(m, where):
    if m[1] not in COUNTED:
        raise Mistake("%s: %s must begin with one of %s" % (where, m[0], ", ".join(COUNTED)))
    forms = [bytes([THE_NUMBER]).join(encode(x, where)[:-1] for x in form.replace("_", " ").split("#")) for form in m.groups()[1:]]
    return bytes([COUNT]) + common.NUMBERS[m[1]][0].to_bytes(2, "little") + bytes(map(len, forms)) + b"".join(forms)


def encode_text(text, where):
    m = COUNT_TOKEN.search(text)
    if m:
        return encode_text(text[:m.start()], where)[:-1] + encode_count(m, where) + encode_text(text[m.end():], where)
    out, at = b"", 0
    for m in CHOICE_TOKEN.finditer(text):
        if m[1] not in WHO:
            raise Mistake("%s: %s must begin with one of %s" % (where, m[0], ", ".join(WHO)))
        one, other = (encode(x, where)[:-1] for x in m.groups()[1:])
        out += encode(text[at:m.start()], where)[:-1] + bytes([CHOICE]) + common.NAMES[m[1]].to_bytes(2, "little")
        out += bytes([len(one), len(other)]) + one + other
        at = m.end()
    return out + encode(text[at:], where)


def window_code(text, where):
    out = bytearray()
    for piece in re.split("([│┃])", text):
        out += bytes([FRAME[piece]]) if piece in FRAME else encode(piece, where)[:-1]
    return bytes(out)


def cells(data):
    """how wide it is"""
    n = k = 0
    while k < len(data):
        c = data[k]
        if c == REPEAT:
            n += data[k + 2]
        elif c == MEMORY:
            n += data[k + 4]
        elif c == CALL:
            n += 100                            # as long as a name
        elif c >= 0x20 or c == 0x24 or c == 0x25:
            n += c not in OPERANDS
        k += 1 + OPERANDS.get(c, 0)
    return n


class Memory:
    """the part of the game that an address in windows.txt belongs to"""
    def __init__(self, img, place):
        bank, a = place.split(":")
        if bank == "chr":
            self.data, self.start, self.bank = img.chr, int(a, 16), None
        else:
            self.bank = int(bank)
            self.data, self.start = img.prg, img.at(self.bank, int(a, 16))
        k = self.start
        while self.data[k] > NEXT_LINE:
            k += 1 + OPERANDS.get(self.data[k], 0)
        self.end = k

    def whole(self):
        while self.data[self.end] != END:
            self.end += 1 + OPERANDS.get(self.data[self.end], 0)


def pack_window(img, pools, place, mode, text):
    """-> (from, to) in the ROM, None in the picture ROM"""
    where = "windows.txt, %s" % place
    at = Memory(img, place)
    if mode == ":=":
        at.whole()
    new = bytes([NEXT_LINE]).join(window_code(x, where) for x in (text.split("|") if mode == ":=" else [text]))
    size = at.end - at.start
    old = bytes(at.data[at.start:at.end])
    if mode == "=":
        if cells(new) != cells(old):
            raise Mistake("%s: is %d wide instead of %d" % (where, cells(new), cells(old)))
        for dot in b"\xC0\x94":             # the cursor goes there
            if [cells(old[:i]) for i, c in enumerate(old) if c == dot] != [cells(new[:i]) for i, c in enumerate(new) if c == dot]:
                raise Mistake("%s: %s must stay where it was" % (where, common.GLYPHS[dot]))
    if len(new) > size and mode != ":=":                     # elsewhere, with a command that prints it from there
        pool = next((p for p in pools.get(at.bank, []) if p[2] > len(new)), None)
        if not pool or size < 3:
            raise Mistake("%s: %d bytes, there is only room for %d" % (where, len(new), size))
        a = img.at(at.bank, pool[1])
        img.prg[a:a + len(new) + 1] = new + bytes([END])
        address = pool[0]
        for i, d in enumerate((len(new) + 1, len(new) + 1, -len(new) - 1)):
            pool[i] += d
        new = bytes([CALL]) + address.to_bytes(2, "little")
    if len(new) > size:
        raise Mistake("%s: %d bytes, there is only room for %d" % (where, len(new), size))
    # what follows a text goes on behind its end, so the end stays there
    at.data[at.start:at.end] = new + bytes([NOP]) * (size - len(new))
    return at.bank is not None and (at.start, at.end)


def pack_windows(img, folder):
    pools = {b: [list(x) for x in p] for b, p in POOLS.items()}
    slots, done = [(b, img.at(b, a), len(d)) for b, a, d, _ in menus.original], []
    mistakes = []
    for line in read_text(folder, "windows.txt").split("\n"):
        if not line.strip() or line.startswith("#"):
            continue
        m = re.fullmatch(r"((?:\d+|chr):[0-9A-F]+) (=|\+|:=) ?(.*)", line)
        if not m:
            raise Mistake("windows.txt: cannot read this line: %s" % line)
        try:
            done.append(pack_window(img, pools, m[1], m[2], m[3]))
        except Mistake as e:
            mistakes.append(str(e))
    if mistakes:
        raise Mistake("\n".join(mistakes))
    done = [d for d in done if d]
    left = ["%d:%04X" % (b, a % 0x2000 + 0x8000) for b, a, n in slots if not any(s <= a and a + n <= e for s, e in done)]
    left = [x for x in left if x not in UNREACHABLE]
    if left:
        raise Mistake("windows.txt: still English: %s" % " ".join(left))


UNREACHABLE = {"25:99DC"}


# ---- messages ----
WIDTHS = {"favorite food": 11, "player": 16, "item": 11, "used item": 11, "thing": 11, "amount": 5, "bank": 6, "earned": 6,
          "number": 4, "number 2": 4, "and party": 7, "actor": 9, "target": 9}
FIRST_BATTLE, FIRST_FITTED, LAST_BATTLE = 0x514, 0x66E, 0x688
SPOKEN = "• "
BUFFER = 80                                     # text_buffer: so much of a message is there at a time
# The credits: where a title is drawn as a picture -> an unused message that replaces it
CREDITS, CREDITS_END, CREDIT_BANKS = (26, 0xBC76), 0xBE78, (26, 0xBC7D)
TITLES = {0xBC84: 0x459, 0xBCA9: 0x45A, 0xBCC6: 0x45B, 0xBCE4: 0x45C, 0xBD01: 0x45D, 0xBD21: 0x45E, 0xBD39: 0x45F, 0xBD5A: 0x460,
          0xBD83: 0x461, 0xBDB5: 0x462, 0xBDD0: 0x463, 0xBDF0: 0x464, 0xBE29: 0x465, 0xBE3E: 0x452, 0xBE58: 0x466}
CREDIT_COLUMN = 6                                       # from the right, as far as the English names from the left
DRAW_COLUMN, DRAW_COLOURS, SET_COLOURS, GO_TO, ALL_BANKS, SHOW_TEXT = 5, 6, 7, 8, 13, 18       # as in src/ending.c
CREDIT_LENGTHS = {1: 2, 3: 1, 11: 2, SET_COLOURS: 17, ALL_BANKS: 7, SHOW_TEXT: 5, 19: 1}
TITLE_COLOUR = 0x16


def width(text):
    """at most"""
    n = 0
    for m in COUNT_TOKEN.finditer(text):
        n += max(len(form) + 4 * form.count("#") for form in m.groups()[1:])        # up to five digits
    text = COUNT_TOKEN.sub("", text)
    for m in CHOICE_TOKEN.finditer(text):
        n += max(len(m[2]), len(m[3]))
    for t in common.TOKEN.findall(CHOICE_TOKEN.sub("", text)):
        n += WIDTHS.get(t[1:-1], 3 if t.startswith("{more") else 7) if t[0] == "{" else t == "[space]" if t[0] == "[" else 1
    return n


def wrap(paragraph, limit, indent):
    lines = []
    for part in re.split(r"\|| (?=•)", paragraph):
        line = None
        for word in part.split(" "):
            if line is not None and width(line + " " + word) <= limit:
                line += " " + word
            else:
                if line is not None:
                    lines.append(line)
                line = word if not indent or word.startswith("•") else " " + word
        lines.append(line)
    return lines


class Original:
    """what is known from the English message"""
    def __init__(self, img, n, position, bounds):
        self.raw = messages.stored(img, position)
        self.text = common.decode(self.raw)
        self.unused = position in bounds or not self.text
        self.spoken = bool(self.text) and self.text[0] in SPOKEN or self.text.startswith("[space]")
        lines = [l for l in self.text.split("\n") if l != "[page]"]
        self.narrow = self.spoken and max(map(width, lines)) <= NARROW
        self.end = next((e for e in ("\n[stop]", "[stop]", "\n") if self.text.endswith(e)), "")
        self.tokens = sorted(re.findall(r"\{[^}]*\}", self.text))
        self.battle = FIRST_BATTLE <= n < LAST_BATTLE


def originals(img):
    """must be called before Letters.use()"""
    out, inside, end = {}, set(), -1
    places = messages.positions(img)
    for p in sorted({p for n, p in enumerate(places) if p or not n}):
        if p < end:
            inside.add(p)
        else:
            end = p + text_length(img.chr, messages.TEXTS + p)
    for n, p in enumerate(places):
        if p or not n:
            out[n] = Original(img, n, p, inside)
    return out


def paragraph_lines(line, n, original):
    if line.startswith("[exactly] "):
        return line[10:].split("|")
    if line.startswith("[choice] "):
        a, b = line[9:].split(", ")
        return [("   " + a).ljust(13) + b]
    if original.battle and n < FIRST_FITTED:
        return line.split("|")                  # the game breaks these lines itself, when the names are known
    return wrap(line, NARROW if original.narrow else 27 if original.battle else WIDE, original.spoken)


def read_messages(folder):
    """-> number -> [paragraph]"""
    out, now = {}, None
    for line in read_text(folder, "messages.txt").split("\n"):
        line = line.rstrip()
        m = re.fullmatch(r"==((?: +[0-9A-Fa-f]+)+)", line)
        if m:
            now = []
            for x in m[1].split():
                if int(x, 16) in out:
                    raise Mistake("messages.txt: message %s is there twice" % x)
                out[int(x, 16)] = now
        elif line and not line.startswith("#"):
            if now is None:
                raise Mistake('messages.txt: text before the first "=="')
            now.append(line)
    return out


def compose(n, paragraphs, original):
    text = "\n[page]\n".join("\n".join(paragraph_lines(p, n, original)) for p in paragraphs)
    return text + original.end


def pack_messages(img, folder, english):
    texts, new = read_messages(folder), {}
    for n in texts:
        if n not in english:
            raise Mistake("messages.txt: there is no message %X" % n)
    for n, original in english.items():
        where = "messages.txt, message %03X" % n
        if n in TITLES.values():
            new[n] = encode_text(texts[n][0] if n in texts else "%X" % n, where)
        elif n == 0 or original.unused:
            new[n] = encode(".", where)         # nobody sees these
        elif n in texts:
            text = compose(n, texts[n], original)
            new[n] = encode_text(text, where)
            for part in [text] if original.battle and n < FIRST_FITTED else text.split("\n"):
                size = len(encode_text(part, where))
                if size > BUFFER:
                    raise Mistake("%s: %r takes %d bytes, more than %d" % (where, part, size, BUFFER))
        else:
            new[n] = encode("%d%s" % (n, original.end), where)
    messages.store(img, new)
    return sorted(n for n, o in english.items() if n and (not o.unused or n in TITLES.values()) and n not in texts)


def pack_credits(img):
    """The titles become texts, everything stands at the right, and the letters are the usual ones. The colours of a
    title are for two rows, so it must begin in an even one."""
    bank, a = CREDITS
    up = 0
    img.put(*CREDIT_BANKS, bytes([ALL_BANKS, FONT_BANK, FONT_BANK + 1]))
    while a < CREDITS_END:
        at = img.at(bank, a)
        command = img.prg[at]
        length = 5 + img.prg[at + 3] * img.prg[at + 4] if command in (DRAW_COLUMN, DRAW_COLOURS) else CREDIT_LENGTHS[command]
        if command == DRAW_COLUMN:
            row = img.word(bank, a + 1) >> 5 & 31
            up = row & 1
            new = bytes([SHOW_TEXT]) + TITLES[a].to_bytes(2, "little") + bytes([CREDIT_COLUMN, row - up - 2, GO_TO])
            img.put(bank, a, new + (a + length).to_bytes(2, "little"))
        elif command == SHOW_TEXT:
            img.prg[at + 3] = CREDIT_COLUMN
            img.prg[at + 4] -= up
        elif command == SET_COLOURS:
            img.prg[at + 5:at + 9] = bytes([img.prg[at + 5]] + [TITLE_COLOUR] * 3)
        a += length


# ---- names ----
HERO_BANK, FOOD, FIRST_HERO = 24, 0xC089, 0xBE38
FORBIDDEN, FORBIDDEN_END = (25, 0x9B79), 0x9BF0


def numbered(table, where):
    out = {}
    for key, name in (table or {}).items():
        a, _, b = str(key).partition("-")
        for n in range(int(a), int(b or a) + 1):
            if n in out:
                raise Mistake("names.yaml, %s: %d is there twice" % (where, n))
            out[n] = str(name)
    return out


def pack_names(img, folder):
    """-> addresses of the feminine names"""
    data, names = load(folder, "names.yaml"), {}
    known = {"enemies": set(range(1, battles.ENEMY_COUNT)),
             "items": set(battles.item_numbers(img)) | set(battles.JOURNEYS) | set(range(battles.FIRST_PSI + 1, battles.FIRST_PSI + 55))}
    for kind, short, limit in (("enemies", "enemy", 13), ("items", "item", 11)):
        table = numbered(data.get(kind), kind)
        if known[kind] ^ set(table):
            raise Mistake("names.yaml, %s: missing or too many: %s" % (kind, sorted(known[kind] ^ set(table))))
        for n, name in table.items():
            if len(name) > limit:
                raise Mistake("names.yaml, %s: %r is longer than %d" % (kind, name, limit))
            names[short, n] = encode(name, "names.yaml, %s %d" % (kind, n))
    battles.pack_names(img, names, NAMES_FREE)
    feminine, found = set(data.get("feminine") or []), {}
    for n, name in numbered(data.get("enemies"), "enemies").items():
        found.setdefault(name, []).append(img.word(battles.ENEMY_BANK, battles.ENEMIES + n * 32 + 24))
    for n, name in numbered(data.get("heroes"), "heroes").items():
        found.setdefault(name, []).append(0x7438 + 64 * n)
        a, room = (FIRST_HERO + 64 * n - 64, 8) if n < 7 else (0xBFF5, 11)      # the last one is stored elsewhere
        img.put(HERO_BANK, a + 64 * (n < 7), encode(name, "names.yaml, heroes %d" % n).ljust(room, b"\0")[:room])
    out = b"".join(encode(str(x), "names.yaml, forbidden")[:-1] + b"\xA5\1" for x in data["forbidden"]) + b"\xA0\1\0"
    if len(out) > FORBIDDEN_END - FORBIDDEN[1]:
        raise Mistake("names.yaml, forbidden: too many")
    img.put(*FORBIDDEN, out)
    if feminine - set(found):
        raise Mistake("names.yaml, feminine: nobody is called %s" % ", ".join(sorted(feminine - set(found))))
    return sorted({a for name in feminine for a in found[name]})


def pack(img, rom, folder):
    """-> numbers of the messages that are not translated yet"""
    letters = Letters()
    english = originals(img)
    menus.original = list(menus.slots(img))
    letters.draw(img)
    letters.use()
    title.pack(img, letters, FONT_BANK)
    pack_credits(img)
    signs.pack(img)
    pack_windows(img, folder)
    img.put(*COMMAND_STEP, bytes([COMMAND_COLUMNS]))
    img.put(*USE_CURSOR, bytes([USE_COLUMN]))
    feminine = pack_names(img, folder)
    missing = pack_messages(img, folder, english)
    rom.letters = bytes(letters.forms), bytes(letters.lam_alef), letters.lam, letters.lam_before_alef, bytes(letters.tall), letters.tall_rows, feminine
    return missing
