"""ROM image that can be changed, texts, and small helpers for YAML files."""
import json
import os
import re

import yaml

FIXED = 30


class Mistake(Exception):
    """something in the files that cannot work; the text is for the person who edits them"""


class Image:
    def __init__(self, rom):
        self.prg, self.chr, self.moved = bytearray(rom.prg + rom.more), bytearray(rom.chr), bytearray(rom.moved)

    @staticmethod
    def at(bank, addr):
        if addr >= 0xC000:
            return FIXED * 0x2000 + addr - 0xC000
        return bank * 0x2000 + (addr & 0x1FFF)

    def read(self, bank, addr, n):
        a = self.at(bank, addr)
        return bytes(self.prg[a:a + n])

    def byte(self, bank, addr):
        return self.prg[self.at(bank, addr)]

    def word(self, bank, addr):
        return self.byte(bank, addr) | self.byte(bank, addr + 1) << 8

    def put(self, bank, addr, data):
        a = self.at(bank, addr)
        self.prg[a:a + len(data)] = data


# ---- texts ----
# The font has some characters at the places of others.
GLYPHS = {0xA2: "?", 0xA3: "\u201c", 0xA5: "\u00b7", 0xA6: "\u201d", 0xAA: ":", 0xBA: "\u00ba", 0xBB: "\u03b1", 0xBC: "\u03b2",
          0xBD: "\u03b3", 0xBE: "\u03c0", 0xBF: "\u03a9", 0xC0: "\u2022", 0xE0: "\u2192", 0x94: "\u25cb", 0x95: "\u25c9",
          0x96: "\u266a", 0xDB: "\u250c", 0xDC: "\u2500", 0xDD: "\u2510", 0xDE: "\u2502", 0xDF: "\u2503", 0xFB: "\u2514",
          0xFC: "\u2581", 0xFD: "\u2518", 0xFE: "\u2594", 0xFF: "\u25b6"}
for _c in range(0xA0, 0xFB):
    GLYPHS.setdefault(_c, chr(_c & 0x7F))
CODES = {g: c for c, g in GLYPHS.items()}
CODES['"'] = CODES["\u201d"]
CODES["\u2019"] = CODES["'"]

# bytes below $40 that are commands: code -> kind, see src/text.c
END, NEXT_LINE, STOP, PAGE, MOVE, CALL, REPEAT, MEMORY, JUMP = 0, 1, 2, 3, 0x20, 0x21, 0x22, 0x23, 0x04
OPERANDS = {MOVE: 2, CALL: 2, REPEAT: 2, MEMORY: 4, JUMP: 2}
NAMES = {
    "Ninten": 0x7478, "Ana": 0x74B8, "Lloyd": 0x74F8, "Teddy": 0x7538, "favorite food": 0x7689, "player": 0x7420,
    "leader": 0x670A, "and party": 0x670D, "hero": 0x6D00, "item": 0x6D04, "user": 0x6D20, "used item": 0x6D24,
    "actor": 0x0580, "target": 0x0588, "thing": 0x0590, "a": 0x0598,
}
NUMBERS = {
    "amount": (0x002A, 2, 0), "bank": (0x7412, 3, 0), "earned": (0x7415, 3, 0), "number": (0x0590, 2, 0), "number 2": (0x0592, 2, 0),
    "more fight": (0x58, 1, 0), "more speed": (0x59, 1, 0), "more wisdom": (0x5A, 1, 0), "more strength": (0x5B, 1, 0),
    "more force": (0x5C, 1, 0), "more points": (0x5D, 1, 0),
}
NAME_AT = {v: k for k, v in NAMES.items()}
NUMBER_AT = {v: k for k, v in NUMBERS.items()}


def text_length(data, at):
    """bytes of the text at this position, with its end"""
    k = at
    while True:
        c = data[k]
        k += 1 + OPERANDS.get(c, 0)
        if c == END:
            return k - at


def decode(data):
    """bytes with the end code -> text; [xx] = another code, {xx} = something put in by the game"""
    out, k = [], 0
    while k < len(data) - 1:
        c = data[k]
        k += 1
        if c == NEXT_LINE:
            out.append("\n")
        elif c == PAGE:
            out.append("[page]\n")
        elif c == STOP:
            out.append("[stop]")
        elif c == CALL:
            a = data[k] | data[k + 1] << 8
            out.append("{%s}" % NAME_AT.get(a, "text $%04X" % a))
        elif c == MEMORY:
            n = data[k] | data[k + 1] << 8, data[k + 2], data[k + 3]
            out.append("{%s}" % NUMBER_AT.get(n, "number $%04X %d %d" % n))
        elif c == MOVE:
            out.append("[at %d %d]" % (data[k], data[k + 1]))
        elif c == REPEAT:
            out.append("[repeat %s %d]" % (GLYPHS.get(data[k], "$%02X" % data[k]).replace(" ", "space"), data[k + 1]))
        elif c == JUMP:
            out.append("[go to $%04X]" % (data[k] | data[k + 1] << 8))
        else:
            out.append(GLYPHS.get(c, "[$%02X]" % c))
        k += OPERANDS.get(c, 0)
    text = "".join(out)
    text = re.sub(r" (?=\n|$)", "[space]", text)        # editors like to remove spaces there
    return text


TOKEN = re.compile(r"\[page\]\n?|\[[^\]\n]*\]|\{[^}\n]*\}|.", re.S)


def encode(text, where):
    out = bytearray()
    for t in TOKEN.findall(text):
        if t == "\n":
            out.append(NEXT_LINE)
        elif t.startswith("[page]"):
            out.append(PAGE)
        elif len(t) > 1:
            out += token(t, where)
        elif t in CODES:
            out.append(CODES[t])
        else:
            raise Mistake("%s: the game's font has no %r" % (where, t))
    out.append(END)
    return bytes(out)


def token(t, where):
    inner = t[1:-1]
    word = lambda s: list(int(s.strip("$"), 16).to_bytes(2, "little"))
    try:
        if t[0] == "{":
            if inner in NAMES:
                return bytes([CALL]) + NAMES[inner].to_bytes(2, "little")
            if inner in NUMBERS:
                a, n, width = NUMBERS[inner]
                return bytes([MEMORY]) + a.to_bytes(2, "little") + bytes([n, width])
            f = inner.split()
            if f[0] == "text":
                return bytes([CALL] + word(f[1]))
            if f[0] == "number":
                return bytes([MEMORY] + word(f[1]) + [int(f[2]), int(f[3])])
        else:
            f = inner.split()
            if inner == "space":
                return bytes([0xA0])
            if inner == "stop":
                return bytes([STOP])
            if f[0] == "at":
                return bytes([MOVE, int(f[1]), int(f[2])])
            if f[0] == "repeat":
                tile = 0xA0 if f[1] == "space" else int(f[1][1:], 16) if len(f[1]) > 1 else CODES[f[1]]
                return bytes([REPEAT, tile, int(f[2])])
            if f[0] == "go":
                return bytes([JUMP] + word(f[2]))
            if inner[0] == "$":
                return bytes([int(inner[1:], 16)])
    except (ValueError, IndexError, KeyError, OverflowError):
        pass
    raise Mistake("%s: %s is not known" % (where, t))


def place_texts(memory, old, new, free, what):
    """Store changed texts. old: key -> position of the text it has now; new: key -> bytes;
    free: [(start, end)] unused room. A text that no longer belongs to anybody makes room.
    -> key -> position"""
    result, changed, kept = {}, [], bytearray(len(memory))
    known = {}
    for key, data in new.items():
        p = old.get(key)
        if p is not None and bytes(memory[p:p + len(data)]) == data and text_length(memory, p) == len(data):
            result[key] = p
            known[data] = p
            kept[p:p + len(data)] = b"\1" * len(data)
        else:
            changed.append(key)
    if not changed:
        return result
    room = bytearray(len(memory))
    for a, b in free:
        room[a:b] = b"\1" * (b - a)
    for key in changed:
        if key in old:
            n = text_length(memory, old[key])
            room[old[key]:old[key] + n] = b"\1" * n
    for i, k in enumerate(kept):
        if k:
            room[i] = 0
    # each at its old place if it fits, the others wherever there is room, long ones first
    changed.sort(key=lambda key: (0, 0) if key in old and len(new[key]) <= text_length(memory, old[key]) else (1, -len(new[key])))
    old_length = {key: text_length(memory, old[key]) for key in changed if key in old}
    for key in changed:
        data = new[key]
        if data not in known:
            ones, p = b"\1" * len(data), old.get(key, -1)
            if not (p >= 0 and len(data) <= old_length[key] and room[p:p + len(data)] == ones):
                p = room.find(ones)
            if p < 0:
                raise Mistake("%s: no room for %r, make other texts shorter" % (what, decode(data)))
            memory[p:p + len(data)] = data
            room[p:p + len(data)] = bytes(len(data))
            known[data] = p
        result[key] = known[data]
    return result


# ---- YAML ----
PLAIN = re.compile(r"^[A-Za-z][A-Za-z0-9 .'!-]*$")
WORDS = {"yes", "no", "on", "off", "true", "false", "null", "y", "n"}


def scalar(v):
    if isinstance(v, bool):
        return "yes" if v else "no"
    if isinstance(v, (int, float)):
        return str(v)
    if isinstance(v, (list, tuple)):
        return "[" + ", ".join(scalar(x) for x in v) + "]"
    if isinstance(v, dict):
        return "{" + ", ".join("%s: %s" % (k, scalar(x)) for k, x in v.items()) + "}"
    if PLAIN.match(v) and v.lower() not in WORDS and not v.endswith(" "):
        return v
    return json.dumps(v, ensure_ascii=False)


def entry(d, notes={}):
    """a list entry in YAML; notes: field -> comment"""
    lines = []
    for k, v in d.items():
        line = "%s: %s" % (k, scalar(v))
        if notes.get(k):
            line = "%-28s # %s" % (line, notes[k])
        lines.append(("- " if not lines else "  ") + line)
    return "\n".join(lines) + "\n"


def write(folder, name, text):
    path = os.path.join(folder, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def load(folder, name):
    path = os.path.join(folder, name)
    try:
        with open(path, encoding="utf-8-sig") as f:
            return yaml.load(f, getattr(yaml, "CSafeLoader", yaml.SafeLoader))
    except yaml.YAMLError as e:
        raise Mistake("%s: %s" % (name, e))


def read_text(folder, name):
    with open(os.path.join(folder, name), encoding="utf-8-sig") as f:
        return f.read()


class Record:
    """one entry of a YAML file: takes its fields out, with checks"""

    def __init__(self, fields, where):
        if not isinstance(fields, dict):
            raise Mistake("%s: not a list of fields" % where)
        self.fields, self.where = dict(fields), where

    def mistake(self, text):
        raise Mistake("%s: %s" % (self.where, text))

    def take(self, name, default=None):
        if name not in self.fields and default is None:
            self.mistake("%s is missing" % name)
        return self.fields.pop(name, default)

    def number(self, name, most, default=None):
        v = self.take(name, default)
        if isinstance(v, bool) or not isinstance(v, int) or not 0 <= v <= most:
            self.mistake("%s is %r, but must be a number from 0 to %d" % (name, v, most))
        return v

    def numbers(self, name, count, most):
        v = self.take(name)
        if not isinstance(v, list) or len(v) != count or any(isinstance(x, bool) or not isinstance(x, int) or not 0 <= x <= most for x in v):
            self.mistake("%s must be %d numbers from 0 to %d" % (name, count, most))
        return v

    def text(self, name):
        v = self.take(name)
        if not isinstance(v, (str, int, float)):
            self.mistake("%s must be a text (put it in quotes)" % name)
        return encode(str(v), "%s, %s" % (self.where, name))

    def flags(self, name, names):
        v = self.take(name, [])
        bits = 0
        for x in v if isinstance(v, list) else [v]:
            if x not in names:
                self.mistake("%s: %r is not one of %s" % (name, x, ", ".join(n for n in names)))
            bits |= names[x]
        return bits

    def choice(self, name, names, default=None):
        v = self.take(name, default)
        if v not in names:
            self.mistake("%s: %r is not one of %s" % (name, v, ", ".join(str(n) for n in names)))
        return names.index(v)

    def yes(self, name):
        v = self.take(name, False)
        if not isinstance(v, bool):
            self.mistake("%s must be yes or no" % name)
        return v

    def done(self):
        if self.fields:
            self.mistake("unknown: %s" % ", ".join(map(str, self.fields)))


def flag_names(bits, names):
    return [n for n, b in names.items() if bits & b]


def records(folder, name, key, top=None):
    """-> [(number, Record)] of a YAML file, every number once"""
    data = load(folder, name)
    if top:
        data = (data or {}).get(top)
    seen, out = set(), []
    for d in data or []:
        r = Record(d, name)
        n = r.number(key, 0xFFFF)
        r.where = "%s, %s %s" % (name, key, n)
        if n in seen:
            r.mistake("is there twice")
        seen.add(n)
        out.append((n, r))
    return out


# ---- room in a bank ----
def arrange(sizes, was, free):
    """finds places. sizes: name -> bytes; was: name -> (address, bytes) that it had; free: more room, (from, to)
    -> name -> address, or how many bytes are missing.
    Everything stays where it was if it fits there, the rest goes where there is room. If the room is in too many
    pieces, all of it is arranged anew."""
    for keep in (True, False):
        out = {n: was[n][0] for n, size in sizes.items() if keep and n in was and size <= was[n][1]}
        holes = sorted([was[n] for n in was if n not in out] + [(a, b - a) for a, b in free])
        joined = []
        for a, n in holes:
            if joined and joined[-1][0] + joined[-1][1] == a:
                joined[-1][1] += n
            elif n:
                joined.append([a, n])
        for name in sorted((n for n in sizes if n not in out), key=lambda n: -sizes[n]):
            fits = [h for h in joined if h[1] >= sizes[name]]
            if not fits:
                break
            h = min(fits, key=lambda h: h[1])       # the smallest that is large enough
            out[name] = h[0]
            h[0] += sizes[name]
            h[1] -= sizes[name]
        else:
            return out
    return max(1, sum(sizes.values()) - sum(n for _, n in was.values()) - sum(b - a for a, b in free))
