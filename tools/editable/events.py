"""People, doors, presents and their scripts.

    map/world.tmx, layer "objects"      where they are, and what they are
    map/scripts/area_NN.txt             what they say and do

In the ROM each area has a list of definitions in one of three banks. A definition starts with position, type and a
few values, then follows its script, see src/script.c. Paths that somebody walks along are separate.
If the scripts of a bank get too long, some of its areas move to an additional bank. Only the Windows program has it.
"""
import os
import re
import xml.etree.ElementTree as ET

from .common import Mistake, arrange, read_text, write
from .world import FIRST_ROW

HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
AREA_BANKS = ((16, 0x00, 0x1A), (17, 0x1A, 0x2B), (18, 0x2B, 0x40))
TYPES, TYPE_COUNT = 0xE105, 46
MOST_OBJECTS = 40
ROUTES = 0x3F                   # the "area" whose list holds the routes of the trains
MORE = 32                       # the first of the additional banks, one for each of the three
FREE = {16: [], 17: [(0x9EAB, 0xA000)], 18: [(0x9F7A, 0x9FE6)]}
EMPTY = [(0x8040, 0xA000)]     # an additional bank: all of it behind the table of areas

# name and operands of each command. b: a number, f: event flag, i: item, h: hero, m: message, w: a number of
# 2 bytes, t: a place in the world, c: script to call, p: path, j: label where to go on if the answer is no
COMMANDS = """end; go; call c; end_3; wait b; hidden_if f; hidden_unless f; hang; say m; if_yes j; if_talked_to j; if_checked j;
if_psi_used bj; if_item_used ij; hang_0E; reset_game; set f; clear f; if_set fj; count_down b; count_up b; clear_counter b;
if_counted bbj; set_story_value bb; if_member_chosen j; hero h; if_hero hj; if_earned j; if_amount_entered j; amount w; if_amount wj; show_cash;
if_chosen_from_bag j; if_chosen_from_closet j; if_chosen_to_buy iiiij; if_has ij; if_stored ij; item i; if_item ij; if_anyone_has ij;
if_earns_cash j; if_pays_cash j; if_pays_in j; if_draws_out j; if_sells j; if_receives j; if_loses j; if_stores j; if_taken_from_closet j;
if_bag_place_used bj; percent b; if_in_party hj; if_event_34 j; if_walked_into j; if_leader_faces j; ask mjj; if_anyone_has_items j;
if_anything_stored j; if_party_place bj; change_type b; scene b; go_to t; walk p; wake b; if_woken j; go_back; if_joins hj; if_leaves hj;
fight b; times_members; keep_vehicle b; board_plane b; board_boat b; board_tank b; start_rocket; board_train b; get_off b; land_plane;
remember_place; if_at_home j; if_hp_full j; recover_hp b; if_healthy bj; keep_conditions b; if_level bj; sleep; save; next_level;
amount_is_cash; add_conditions b; music b; play_noise b; play_sound b; play_sound2 b; hang_5E; learn_teleport; if_pp_full j; recover_pp b;
if_weapon_taken j; if_weapon_kept j; song; if_all_melodies j; enter_name; darken; flash; quake; merge; nothing"""
COMMANDS = [(c.split() + [""])[:2] for c in COMMANDS.replace("\n", " ").split(";")]
COMMANDS[1][1] = "l"            # the label where to go on, always
NUMBER = {name: i for i, (name, _) in enumerate(COMMANDS)}
SIZE = {"b": 1, "f": 1, "i": 1, "h": 1, "j": 1, "l": 1, "m": 2, "w": 2, "p": 2, "t": 4, "c": 3}
LAST = {"end", "end_3", "go", "hang", "hang_0E", "hang_5E", "reset_game"}
DIRECTIONS = ["up", "up_right", "right", "down_right", "down", "down_left", "left", "up_left"]
HEROES = ["nobody", "Ninten", "Ana", "Lloyd", "Teddy", "Pippi", "EVE", "Flying_Man"]
PATH_FLAGS = {"still": 0x80, "leader_too": 0x40, "visible": 0x20, "keep_look": 0x08}

HEAD = """# Scripts of area %d.
#
# "== 16:8E4C" is the script of the object with this id in map/world.tmx. It runs when something happens to the object:
# the leader talks to it, checks it, uses an item or walks into it. "if_..." tests something and goes to its label
# if the answer is no.
#
#   say 1F0              message with this number in messages.txt; what stands behind a # is only a comment
#   set 57, clear 57, if_set 57     flags from 0 to 255 for what happened in the story
#   go_to X Y song way   another place in the world, in blocks of 16 pixels
#   walk path 16:824E    walk along that path, then go on
#   call 16:81C3 L2      run that script from its label L2 on, then go on here
#   bytes ...            data without a known use
#
# Paths: direction and steps, or "still" and how long. leader_too: the leader does the same, visible: the object is shown,
# keep_look: without turning. "over" ends the path, "pause" too, but the object does not go back to its place's rules.
"""


def bank_of(area):
    for bank, first, end in AREA_BANKS:
        if first <= area < end:
            return bank, first
    raise Mistake("there is no area %d" % area)


def type_names():
    text = open(os.path.join(HERE, "src", "object_types.c"), encoding="utf-8").read()
    body = re.search(r"\(\*const types\[\]\)\(Object \*\) = \{(.*?)\};", text, re.S)[1]
    return [n.strip().replace("_", " ") for n in re.sub(r"/\*.*?\*/", "", body).replace("\n", " ").split(",") if n.strip()]


class Rules:
    """what the types of objects mean, from the ROM"""

    def __init__(self, img):
        self.attr = [img.byte(30, TYPES + t * 4 + 3) for t in range(TYPE_COUNT)]
        self.names = type_names()

    def header(self, t):
        return max(self.attr[t] & 15, 4) if t < TYPE_COUNT else 4

    def has_script(self, t):
        return bool(self.attr[t] & 0x40)


# ---- from the ROM ----
def lists(img, moved):
    """-> area -> (address of the list, addresses of the definitions); moved: those in the additional banks"""
    out = {}
    for i, (bank, first, end) in enumerate(AREA_BANKS):
        for area in range(first, end):
            if bool(img.moved[area]) != moved:
                continue
            bank = MORE + i if moved else bank
            t = img.word(bank, 0x8000 + (area - first) * 2)
            found = []
            while area != ROUTES and img.word(bank, t + 2 * len(found)) >> 8:
                found.append(img.word(bank, t + 2 * len(found)))
            out[area] = t, found
    return out


def name_of(bank, a):
    return "%d:%04X" % (bank, a)


class Bank:
    """all definitions and paths of one bank: address -> kind, area, end"""

    def __init__(self, img, bank, first, end, rules):
        self.img, self.bank, self.rules = img, bank, rules
        self.starts = {}                # address -> (kind, area)
        self.paths = {}
        self.lists = {a: v for a, v in lists(img, bank >= MORE).items() if first <= a < end}
        borders = {0x8000 + (end - first) * 2}
        for area, (t, found) in self.lists.items():
            borders |= {t, t + 2 * len(found) + 2}
            for d in found:
                self.starts[d] = "object", area
        if ROUTES in self.lists:
            t = self.lists[ROUTES][0]
            self.routes = [img.word(bank, t + 2 * i) for i in range(1, 13)]
            borders |= {t + 26} | set(self.routes)
        for a, b in FREE.get(bank, []):
            borders |= {a, b}
        self.borders = borders
        self.objects = sorted(self.starts)
        self.calls = []
        self.scripts = {}               # start -> {address: command}, and labels
        for d, (_, area) in sorted(self.starts.items()):
            t = img.byte(bank, d) & 63
            if rules.has_script(t):
                self.follow(d, [rules.attr[t] & 15])
        while self.calls:                       # scripts that others call, they can call more
            d, start = self.calls.pop()
            if d in self.starts and start not in self.scripts.get(d, ({}, ()))[1]:
                self.follow(d, [start])
        for p, area in self.paths.items():
            self.starts.setdefault(p, ("path", area))
        everything = sorted(set(self.starts) | borders | {0xA000})
        self.end = {a: next(b for b in everything if b > a) for a in self.starts}

    def follow(self, d, todo):
        """all commands of the script at d that can be reached"""
        img, bank = self.img, self.bank
        commands, labels = self.scripts.setdefault(d, ({}, set()))
        header = self.rules.header(img.byte(bank, d) & 63)
        limit = min((a for a in self.objects if a > d), default=0xA000) - d
        todo = list(todo)
        labels.update(todo[1:] if not commands else todo)
        while todo:
            at = todo.pop()
            while at not in commands and at < 256:
                c = img.byte(bank, d + at)
                if c >= len(COMMANDS):
                    break
                name, kinds = COMMANDS[c]
                commands[at] = name
                k = at + 1
                for kind in kinds:
                    v = img.byte(bank, d + k)
                    if kind in "jl" and header <= v < limit:        # a few go to 0, one far behind the script
                        todo.append(v)
                        labels.add(v)
                    elif kind == "p":
                        self.paths.setdefault(img.word(bank, d + k), self.starts[d][1])
                    elif kind == "c":
                        self.calls.append((img.word(bank, d + k), img.byte(bank, d + k + 2)))
                    k += SIZE[kind]
                at = k
                if name in LAST:
                    break


# ---- texts ----
def place_text(d):
    x, y = d[0] | d[1] << 8, d[2] | d[3] << 8
    return "%d %d %d %d" % (x >> 6, y >> 6, x & 63, y & 63)


def place_bytes(f, where):
    try:
        x, y, song, way = (int(v) for v in f)
        assert 0 <= x < 1024 and 0 <= y < 1024 and 0 <= song < 64 and 0 <= way < 64
    except (ValueError, AssertionError):
        raise Mistake("%s: a place is X Y song way, for example 412 380 6 4" % where)
    return (x << 6 | song).to_bytes(2, "little") + (y << 6 | way).to_bytes(2, "little")


def raw(d):
    return ["  bytes " + d[i:i + 16].hex(" ") for i in range(0, len(d), 16)]


def layout(b, d):
    """-> position -> size of the command there, 0 = a byte; and the names of the labels"""
    img, bank = b.img, b.bank
    commands, labels = b.scripts.get(d, ({}, set()))
    end = b.end[d] - d
    t = img.byte(bank, d) & 63
    at = b.rules.header(t)
    order = sorted(a for a in commands if at <= a)
    known = {}
    k = at
    while k < end:                      # one command after the other; what is left between them are bytes
        if k in commands:
            n = 1 + sum(SIZE[x] for x in COMMANDS[NUMBER[commands[k]]][1])
            if k + n <= end and not any(k < o < k + n for o in order):
                known[k] = n
                k += n
                continue
        k += 1
        known[k - 1] = 0
    # one jumps into the middle of a command: L7+1
    inside = {v: max(x for x in known if x < v) for v in labels if v not in known and any(x < v < x + n for x, n in known.items())}
    names = {v: "L%d" % (i + 1) for i, v in enumerate(sorted({x for x in labels if x in known} | set(inside.values())))}
    names.update({v: "%s+%d" % (names[x], v - x) for v, x in inside.items()})
    return known, names


def script_lines(b, d, comments):
    img, bank = b.img, b.bank
    commands = b.scripts.get(d, ({}, set()))[0]
    known, labels = layout(b, d)
    label = lambda v, names=labels: names.get(v, "@%d" % v)
    end, out = b.end[d] - d, []
    k, rest = b.rules.header(img.byte(bank, d) & 63), bytearray()

    def flush():
        if rest:
            out.extend(raw(bytes(rest)))
            rest.clear()

    while k < end:
        if k in labels and "+" not in labels[k]:
            flush()
            out.append(label(k) + ":")
        n = known[k]
        if not n:
            rest.append(img.byte(bank, d + k))
            k += 1
            continue
        flush()
        name, kinds = COMMANDS[NUMBER[commands[k]]]
        line, note, a = "  " + name, "", d + k + 1
        for i, kind in enumerate(kinds):
            v = img.byte(bank, a)
            if kind == "l":
                line += " " + label(v)
            elif kind == "j":
                line += " %s %s" % ("button_b" if kinds[i - 1:i] == "j" else "else", label(v))
            elif kind == "m":
                line += " %03X" % img.word(bank, a)
                note = comments.message(img.word(bank, a))
            elif kind == "h":
                line += " " + (HEROES[v] if v < len(HEROES) else str(v))
            elif kind == "i":
                line += " %d" % v
                note += (", " if note else "") + comments.item(v)
            elif kind == "w":
                line += " %d" % img.word(bank, a)
            elif kind == "p":
                line += " path " + name_of(bank, img.word(bank, a))
            elif kind == "t":
                line += " " + place_text(img.read(bank, a, 4))
            elif kind == "c":
                other = img.word(bank, a)
                line += " %s %s" % (name_of(bank, other), label(img.byte(bank, a + 2), layout(b, other)[1] if other in b.end else {}))
            else:
                line += " %d" % v
            a += SIZE[kind]
        out.append("%-34s # %s" % (line, note) if note else line)
        k += n
    flush()
    return out


def path_lines(b, d):
    out, k, end = [], d, b.end[d]
    while k < end:
        c = b.img.byte(b.bank, k)
        if c < 0x10:
            out.append({0: "  over", 3: "  pause"}.get(c, "  stop_%d" % c))
            k += 1
            break
        if k + 1 >= end:
            break
        if not c & 0x10:
            break
        way = DIRECTIONS[c & 7]
        out.append("  %s %d%s" % (way, b.img.byte(b.bank, k + 1), "".join(" " + n for n, v in PATH_FLAGS.items() if c & v)))
        k += 2
    return out + raw(b.img.read(b.bank, k, end - k))


class Comments:
    def __init__(self, img):
        from . import battles, messages
        self.img, self.battles, self.messages = img, battles, messages
        self.positions = messages.positions(img)

    def message(self, n):
        if n >= len(self.positions):
            return ""
        from .common import decode
        t = decode(self.messages.stored(self.img, self.positions[n])).replace("[page]\n", " ").replace("\n", " ")
        return re.sub(r"  +", " ", t).strip()[:70]

    def item(self, n):
        return self.battles.item_name(self.img, n) if n < 0x80 or n >= 0xC0 else ""


def banks(img):
    rules = Rules(img)
    out = [Bank(img, bank, first, end, rules) for bank, first, end in AREA_BANKS]
    return out + [Bank(img, MORE + i, first, end, rules) for i, (_, first, end) in enumerate(AREA_BANKS) if any(img.moved[first:end])]


def unpack(img, folder):
    """writes the scripts -> the objects for world.tmx"""
    comments = Comments(img)
    group = ET.Element("objectgroup", name="objects")
    number = 1
    for b in banks(img):
        for area, (_, found) in sorted(b.lists.items()):
            mine = sorted(a for a, (_, r) in b.starts.items() if r == area)
            out = [HEAD % area]
            for a in mine:
                kind = b.starts[a][0]
                if kind == "path":
                    lines = path_lines(b, a)
                    out.append("\n== path %s\n" % name_of(b.bank, a))
                else:
                    t = b.img.byte(b.bank, a) & 63
                    if not t:
                        continue
                    lines = script_lines(b, a, comments)
                    if not lines:
                        continue
                    out.append("\n== %s\n# number %d, %s\n" % (name_of(b.bank, a), found.index(a), b.rules.names[t]))
                out.append("\n".join(lines) + "\n")
            if len(out) > 1:
                write(folder, "map/scripts/area_%02d.txt" % area, "".join(out))
            for a in found:
                if not img.byte(b.bank, a) & 63:
                    continue            # only keeps the numbers of those behind it
                group.append(tiled_object(b, a, area, number, comments))
                number += 1
    return group


# ---- objects in Tiled ----
def tiled_object(b, a, area, number, comments):
    d = b.img.read(b.bank, a, 8)
    x, y = d[0] | d[1] << 8, d[2] | d[3] << 8
    t, header = x & 63, b.rules.header(x & 63)
    e = ET.Element("object", id=str(number), name=b.rules.names[t], type="%d" % t, x=str((x >> 6) * 16),
                   y=str(((y >> 6) - FIRST_ROW * 4) * 16), width="16", height="16")
    values = [("id", "string", name_of(b.bank, a)), ("area", "int", area), ("look", "int", y & 63)]
    if header == 8 and t < 0x10:
        for n, v in zip(("to_x", "to_y", "song", "way"), place_text(d[4:8]).split()):
            values.append((n, "int", v))
    elif header >= 6:
        values.append(("shape", "string", "%04X" % (d[4] | d[5] << 8)))
    if header == 8 and t >= 0x10:
        values += [("item", "int", d[6] & 0x7F), ("present", "int", (d[6] & 0x80) << 1 | d[7])]
        if comments.item(d[6] & 0x7F):
            e.set("name", "present: " + comments.item(d[6] & 0x7F))
    if header == 5:
        values.append(("flag", "int", d[4]))
    p = ET.SubElement(e, "properties")
    for n, kind, v in values:
        q = ET.SubElement(p, "property", name=n, value=str(v))
        if kind != "string":
            q.set("type", kind)
    e.tail = "\n  "
    return e


class Placed:
    """an object of world.tmx"""

    def __init__(self, e):
        self.where = "map/world.tmx, object %s" % e.get("id")
        self.values = {p.get("name"): p.get("value") for p in e.findall("properties/property")}
        self.id = self.values.get("id") or ""
        if not re.match(r"^\S+$", self.id):
            raise Mistake("%s needs a property \"id\" without spaces" % self.where)
        self.where += " (%s)" % self.id
        try:
            self.type = int((e.get("type") or e.get("class") or "").split()[0])
        except (ValueError, IndexError):
            raise Mistake("%s: its class must be the number of a type" % self.where)
        self.x, self.y = (int(float(e.get(k)) // 16) for k in "xy")
        self.y += FIRST_ROW * 4
        self.area = self.number("area", 63)

    def number(self, name, most):
        try:
            v = int(self.values[name])
            assert 0 <= v <= most
            return v
        except KeyError:
            raise Mistake("%s needs the property %r" % (self.where, name))
        except (ValueError, AssertionError):
            raise Mistake("%s: %s must be a number from 0 to %d" % (self.where, name, most))

    def header(self, rules):
        if self.type >= TYPE_COUNT or not 0 <= self.x < 1024 or not 0 <= self.y < 1024:
            raise Mistake("%s: there is no such type or place" % self.where)
        t, size = self.type, rules.header(self.type)
        out = (self.x << 6 | t).to_bytes(2, "little") + (self.y << 6 | self.number("look", 63)).to_bytes(2, "little")
        if size == 8 and t < 0x10:
            return out + place_bytes([self.number(n, 1023) for n in ("to_x", "to_y", "song", "way")], self.where)
        if size >= 6:
            try:
                out += int(self.values.get("shape", ""), 16).to_bytes(2, "little")
            except (ValueError, OverflowError):
                raise Mistake("%s: shape must be a hexadecimal address, as another object of this kind has it" % self.where)
        if size == 8:
            n = self.number("present", 511)
            out += bytes([self.number("item", 127) | (n >> 8) << 7, n & 255])
        if size == 5:
            out += bytes([self.number("flag", 255)])
        return out


# ---- back into the ROM ----
def parse_file(folder, area, found):
    """found: id -> (kind, lines, where), added to"""
    name = "map/scripts/area_%02d.txt" % area
    if not os.path.exists(os.path.join(folder, name)):
        return
    current = None
    for n, line in enumerate(read_text(folder, name).split("\n"), 1):
        line = line.split("#")[0].rstrip()
        if not line.strip():
            continue
        where = "%s, line %d" % (name, n)
        m = re.match(r"^== (path )?(\S+)$", line)
        if m:
            key = (m[1] or "") + m[2]
            if key in found:
                raise Mistake("%s: %s is there twice" % (where, key))
            current = found[key] = ["path" if m[1] else "object", [], where, area]
        elif current is None:
            raise Mistake("%s: a line before the first \"==\"" % where)
        else:
            current[1].append((line.strip(), where))


def assemble_path(lines):
    out = bytearray()
    for line, where in lines:
        f = line.split()
        try:
            if f[0] == "bytes":
                out += bytes(int(x, 16) for x in f[1:])
            elif f[0] in ("over", "pause"):
                out.append(0 if f[0] == "over" else 3)
            elif f[0].startswith("stop_"):
                out.append(int(f[0][5:]))
            else:
                c = 0x10 | DIRECTIONS.index(f[0])
                for x in f[2:]:
                    c |= PATH_FLAGS[x]
                out += bytes([c, int(f[1])])
        except (ValueError, IndexError, KeyError):
            raise Mistake("%s: cannot read %r" % (where, line))
    return bytes(out)


def find_labels(lines, start):
    """start: size of what stands before the script"""
    size, labels = start, {}
    for line, where in lines:                   # where the labels are
        f = line.split()
        if re.match(r"^\w+:$", line):
            if line[:-1] in labels:
                raise Mistake("%s: the label %s is there twice" % (where, line[:-1]))
            labels[line[:-1]] = size
        elif f[0] == "bytes":
            size += len(f) - 1
        elif f[0] in NUMBER:
            size += 1 + sum(SIZE[k] for k in COMMANDS[NUMBER[f[0]]][1])
        else:
            raise Mistake("%s: there is no command %r" % (where, f[0]))
    return labels


def assemble_script(lines, start, address, labels_of):
    """address: name of an object or path -> where it is; labels_of: name of an object -> its labels"""
    own = find_labels(lines, start)

    def label(name, where, labels=own):
        m = re.match(r"^(\w+)\+(\d+)$", name)
        v = int(name[1:]) if re.match(r"^@\d+$", name) else labels.get(name)
        if m and m[1] in labels:
            v = labels[m[1]] + int(m[2])
        if v is None:
            raise Mistake("%s: there is no label %s in that script" % (where, name))
        if v > 255:
            raise Mistake("%s: %s is too far away, a script can only jump within its first 256 bytes" % (where, name))
        return v

    out = bytearray()
    for line, where in lines:
        f = line.split()
        if line.endswith(":"):
            continue
        try:
            if f[0] == "bytes":
                out += bytes(int(x, 16) for x in f[1:])
                continue
            out.append(NUMBER[f[0]])
            rest = [x for x in f[1:] if x not in ("else", "button_b", "path")]
            for k in COMMANDS[NUMBER[f[0]]][1]:
                if k in "jl":
                    out.append(label(rest.pop(0), where))
                elif k == "m":
                    n = int(rest.pop(0), 16)
                    out += n.to_bytes(2, "little")
                elif k == "h":
                    h = rest.pop(0)
                    out.append(HEROES.index(h) if h in HEROES else int(h))
                elif k == "w":
                    out += int(rest.pop(0)).to_bytes(2, "little")
                elif k == "t":
                    out += place_bytes([rest.pop(0) for _ in range(4)], where)
                elif k == "p":
                    out += address("path " + rest.pop(0), where).to_bytes(2, "little")
                elif k == "c":
                    other = rest.pop(0)
                    out += address(other, where).to_bytes(2, "little") + bytes([label(rest.pop(0), where, labels_of(other))])
                else:
                    out.append(int(rest.pop(0)))
            if rest:
                raise ValueError
        except (ValueError, IndexError, OverflowError):
            raise Mistake("%s: %r: %s needs %s" % (where, line, f[0], ", ".join(EXPLAIN[k] for k in COMMANDS[NUMBER[f[0]]][1]) or "nothing"))
    return bytes(out)


EXPLAIN = {"b": "a number up to 255", "f": "a flag (0-255)", "i": "the number of an item", "h": "the name of a hero", "j": "\"else\" and a label",
           "l": "a label", "m": "the number of a message", "w": "a number up to 65535", "p": "\"path\" and its name", "t": "a place: X Y song way",
           "c": "a script and one of its labels"}


def pack(img, folder, world):
    objects = [Placed(e) for g in world.groups if g.get("name") == "objects" for e in g.findall("object")]
    rules = Rules(img)
    by_id = {}
    for o in objects:
        if o.id in by_id:
            raise Mistake("%s: another object has the same id" % o.where)
        by_id[o.id] = o
    for bank, first, end in AREA_BANKS:
        pack_bank(img, folder, Bank(img, bank, first, end, rules), first, end, objects, by_id)


def pack_bank(img, folder, old, first, end, objects, by_id):
    bank, rules = old.bank, old.rules
    texts = {}
    for area in range(first, end):
        parse_file(folder, area, texts)
    # what there is now: name -> (area, address and room that it had)
    was = {("path " if k == "path" else "") + name_of(bank, a): (a, old.end[a] - a) for a, (k, _) in old.starts.items()}
    mine = [o for o in objects if first <= o.area < end]
    for key, (kind, lines, where, area) in texts.items():
        if kind == "object" and key not in by_id:
            texts[key][1] = None                # its object was removed
        elif kind == "object" and by_id[key].area != area and lines:
            raise Mistake("%s: %s is now in area %d, move its script to that file" % (where, key, by_id[key].area))

    def labels_of(name):
        if name not in by_id or name not in texts or not texts[name][1]:
            return {}
        return find_labels(texts[name][1], rules.header(by_id[name].type))

    def content(o, address):
        header = o.header(rules)
        lines = texts[o.id][1] if o.id in texts else []
        if lines and not rules.has_script(o.type) and any(not l.startswith("bytes") for l, _ in lines):
            raise Mistake("%s: type %d has no script" % (o.where, o.type))
        if not lines and rules.has_script(o.type):
            raise Mistake("%s: there is no script for it in map/scripts/area_%02d.txt" % (o.where, o.area))
        return header + assemble_script(lines or [], len(header), address, labels_of)

    nowhere = lambda name, where: 0
    sizes = {o.id: len(content(o, nowhere)) for o in mine}
    paths = {k: assemble_path(v[1]) for k, v in texts.items() if v[0] == "path"}
    sizes.update({k: len(v) for k, v in paths.items()})

    # the lists: those that were there keep their number, new objects come behind them
    new_lists = {}
    for area, (t, found) in old.lists.items():
        if area == ROUTES:
            continue
        names = [name_of(bank, a) for a in found]
        here = {o.id for o in mine if o.area == area}
        more = [o.id for o in mine if o.area == area and o.id not in names]
        new_lists[area] = [n if n in here else None for n in names] + more
        while new_lists[area] and new_lists[area][-1] is None:
            new_lists[area].pop()
        if len(new_lists[area]) > MOST_OBJECTS:
            raise Mistake("map/world.tmx: area %d has %d objects, it can have %d" % (area, len(new_lists[area]), MOST_OBJECTS))

    rooms = {k: (a, n) for k, (a, n) in was.items()}
    for area, names in new_lists.items():
        t, found = old.lists[area]
        if names or found:
            sizes[area] = 2 * len(names) + 2
            rooms[area] = t, 2 * len(found) + 2
    holes = any(None in names for names in new_lists.values())
    if holes:
        sizes[None] = 1                         # an object of type 0: nothing

    # if they don't fit, whole areas move, together with those that use the same scripts or paths
    area_of = {name: v[3] for name, v in texts.items()}
    area_of.update({o.id: o.area for o in mine})
    area_of.update({a: a for a in new_lists})
    together = {a: {a} for a in new_lists}
    for name, (kind, lines, where, area) in texts.items():
        for line, _ in lines or []:
            f = line.split()
            other = "path " + f[2] if f[0] == "walk" and len(f) == 3 else f[1] if f[0] == "call" else None
            if other in area_of and area_of[other] not in together[area]:
                both = together[area] | together[area_of[other]]
                for a in both:
                    together[a] = both
    size_of = lambda areas: sum(n for k, n in sizes.items() if k is not None and area_of[k] in areas)
    away, choice = set(), sorted({frozenset(t) for t in together.values() if size_of(t)}, key=lambda t: (-size_of(t), min(t)))
    while True:
        home = {k: n for k, n in sizes.items() if k is None or area_of[k] not in away}
        where_is = arrange(home, rooms, FREE[bank])
        if isinstance(where_is, dict) or not choice:
            break
        away |= choice.pop(0)
    if away and isinstance(where_is, dict):
        more = arrange({k: n for k, n in sizes.items() if k is None or area_of[k] in away}, {}, EMPTY)
        where_is = more if isinstance(more, int) else {**where_is, **{k: a for k, a in more.items() if k is not None}}
        hole_away = more[None] if holes and isinstance(more, dict) else None
    if isinstance(where_is, int):
        raise Mistake("map/scripts: no room, the scripts of areas %d to %d are %d bytes too long together. A command has 1 to 5 bytes. "
                      "Make some of them shorter, or remove objects." % (first, end - 1, where_is))

    def address(name, where):
        if name not in where_is:
            raise Mistake("%s: there is no %s in areas %d to %d" % (where, name, first, end - 1))
        return where_is[name]

    extra = MORE + [b for b, _, _ in AREA_BANKS].index(bank)
    bank_of = lambda area: extra if area in away else bank
    for area in away:
        img.moved[area] = 1
    for o in mine:
        img.put(bank_of(o.area), where_is[o.id], content(o, address))
    for key, data in paths.items():
        img.put(bank_of(area_of[key]), where_is[key], data)
    if holes:
        img.put(bank, where_is[None], b"\0")
        if away:
            img.put(extra, hole_away, b"\0")
    for area, names in new_lists.items():
        if area in where_is:
            at = lambda n: hole_away if n is None and area in away else where_is[n]
            img.put(bank_of(area), where_is[area], b"".join(at(n).to_bytes(2, "little") for n in names) + b"\0\0")
            img.put(bank_of(area), 0x8000 + (area - first) * 2, where_is[area].to_bytes(2, "little"))
