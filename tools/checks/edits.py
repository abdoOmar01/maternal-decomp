"""Random changes in the unpacked files: packed into a ROM and unpacked again they must
come back exactly, and nothing else may change: edits.py [ROUNDS] [SEED]"""
import os
import random
import re
import sys
import tempfile
from collections import Counter
from concurrent.futures import ProcessPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import assets  # noqa: E402
from editable import messages  # noqa: E402
from editable.common import Mistake  # noqa: E402
from rom import Rom  # noqa: E402

# largest values, as in the files' headers
MOST = {"hp": 1023, "pp": 255, "offense": 1023, "defense": 1023, "fight": 255, "speed": 255, "wisdom": 255, "strength": 17, "force": 255,
        "experience": 65535, "money": 65535, "price": 65535, "music": 15, "colors": 3, "kind": 7}
WORDS = "a big bad blue cat dog eats every friend good home in king likes moon not of old quiet rat sees the tree under".split()


def comments_off(text):
    """names in comments follow the names in other files"""
    return "\n".join(l if l.startswith("==") else re.sub(r"\s+# .*", "", l) for l in text.split("\n") if not l.startswith("#"))


def edit_messages(text, rnd):
    parts = re.split(r"(?m)(?=^== )", text)
    for i in rnd.sample(range(2, len(parts)), 60):
        head = parts[i].split("\n", 1)[0]
        body = "\n".join(" ".join(rnd.choices(WORDS, k=rnd.randint(1, 5))) for _ in range(rnd.randint(1, 9))) + " %d" % i
        if rnd.random() < .5:
            body = body.replace("\n", "\n[page]\n{Ninten}", 1) + "?!"
        parts[i] = "%s\n%s\n\n" % (head, body)
    return "".join(parts)


def edit_yaml(text, rnd):
    lines = text.split("\n")
    numbers = [i for i, l in enumerate(lines) if re.match(r"  (%s): \d+( |$)" % "|".join(MOST), l)]
    for i in rnd.sample(numbers, min(40, len(numbers))):
        lines[i] = re.sub(r": \d+", lambda m: ": %d" % rnd.randint(1, MOST[lines[i].split(":")[0].strip()]), lines[i], count=1)
    names = [i for i, l in enumerate(lines) if re.match(r"  name: [A-Za-z]{4}", l)]
    for i in rnd.sample(names, min(6, len(names))):
        lines[i] = "  name: " + " ".join(rnd.choices(WORDS, k=2)).capitalize()[:rnd.randint(5, 11)].strip()
    return "\n".join(lines)


# ---- map, scripts, pictures, music ----
def edit_menus(text, rnd):
    lines = text.split("\n")
    for i in rnd.sample([i for i, l in enumerate(lines) if re.match(r"^\d+:\w+ \|", l)], 10):
        place, words, _ = lines[i].split("|")
        lines[i] = "%s|%s|" % (place, "".join(rnd.choices(WORDS, k=4))[:rnd.randint(2, max(2, len(words)))].ljust(len(words)))
    return "\n".join(lines)


def edit_blocks(text, rnd):
    """the first layer of map/blocks: other tiles; the last: other ground"""
    def change(m):
        n = m[1].split(",")
        for i in rnd.sample(range(len(n)), 20):
            n[i] = re.sub(r"\d+", str(pick()), n[i])
        return "\"csv\">" + ",".join(n) + "</data>"
    layers = re.split(r"(?=<layer )", text)
    for k, pick in ((1, lambda: rnd.randint(1, 64)), (2, lambda: rnd.choice((0, 65))), (3, lambda: 0)):
        if k < len(layers) - (k > 1) + 1 and len(layers) > 2 or k == 1:
            layers[k] = re.sub(r"\"csv\">(.*?)</data>", change, layers[k], flags=re.S)
    return "".join(layers)


def edit_chunks(text, rnd):
    def change(m):
        n = m[1].split(",")
        for i in rnd.sample(range(len(n)), 40):
            n[i] = re.sub(r"\d+", str(rnd.randint(1, 1024)), n[i])
        return "\"csv\">" + ",".join(n) + "</data>"
    return re.sub(r"\"csv\">(.*?)</data>", change, text, flags=re.S)


def edit_world(text, rnd, callers):
    """other sectors, moved, new and removed objects -> text, ids of new objects with the one they are a copy of, removed ids"""
    layers = re.findall(r"\"csv\">(.*?)</data>", text, re.S)
    for number, old in enumerate(layers):
        rows = [r.split(",") for r in old.strip().rstrip(",").replace(",\n", "\n").split("\n")]
        for _ in range(60):
            x, y, x2, y2 = (rnd.randrange(0, 256, 4) if k % 2 == 0 else rnd.randrange(0, 224, 4) for k in range(4))
            for i in range(4):
                rows[y + i][x:x + 4] = rows[y2 + i][x2:x2 + 4]
        if number == 0:                     # other chunks of the same tileset
            for _ in range(200):
                x, y = rnd.randrange(256), rnd.randrange(224)
                n = int(rows[y][x]) - 1
                rows[y][x] = str(n - n % 136 + rnd.randrange(128) + 1)
        text = text.replace(old, "\n" + ",\n".join(",".join(r) for r in rows) + "\n")
    head, body = text.split("<objectgroup", 1)
    objects = re.findall(r"<object .*?</object>", body, re.S)
    for o in rnd.sample(objects, 80):
        new = re.sub(r" x=\"\d+\" y=\"\d+\"", " x=\"%d\" y=\"%d\"" % (16 * rnd.randrange(1024), 16 * rnd.randrange(896)), o)
        body = body.replace(o, new, 1)
    objects = re.findall(r"<object .*?</object>", body, re.S)
    area = lambda o: re.search(r"name=\"area\" value=\"(\d+)\"", o)[1]
    name = lambda o: re.search(r"name=\"id\" value=\"(.*?)\"", o)[1]
    count = Counter(map(area, objects))
    alone = [o for o in objects if count[area(o)] < 30]
    copies, removed = {}, set()
    for o in rnd.sample(alone, 4):
        copies["new_%d" % len(copies)] = name(o)
        new = o.replace("value=\"%s\"" % name(o), "value=\"new_%d\"" % (len(copies) - 1))
        body = body.replace("</objectgroup>", new + "\n </objectgroup>")
    for o in rnd.sample(alone, 6):
        if name(o) not in copies.values() and name(o) not in callers:
            body = body.replace(o, "", 1)
            removed.add(name(o))
    return head + "<objectgroup" + body, copies, removed


def edit_scripts(folder, rnd, copies, removed):
    """longer and shorter scripts; copies of scripts for new objects"""
    d = os.path.join(folder, "map/scripts")
    grow = rnd.choice((.01, .1, .4))       # with much more text, areas move to an additional bank
    called = set()
    for n in os.listdir(d):
        called.update(re.findall(r"(?m)^  call (\S+)", open(os.path.join(d, n), encoding="utf-8").read()))
    for n in sorted(os.listdir(d)):
        p = os.path.join(d, n)
        text = open(p, encoding="utf-8").read()
        parts = re.split(r"(?m)(?=^== )", text)
        extra = []
        for i in range(1, len(parts)):
            head, body = parts[i].split("\n", 1)
            for new, old in copies.items():
                if head == "== " + old:
                    extra.append("== %s\n%s" % (new, body.replace("call %s " % old, "call %s " % new)))
            r, plain = rnd.random(), "path" not in head and "bytes" not in body and "@" not in body
            if plain and r < grow and len(body) < 1500:
                body = "  set %d\n  if_set 7 else X1\n  say %03X\nX1:\n" % (rnd.randrange(256), rnd.randrange(1, 1900)) + body
            elif plain and r < .1:
                body = re.sub(r"(?m)^  say \w+", lambda m: "  say %03X" % rnd.randrange(1, 1900), body)
            elif plain and r < .3:
                body = re.sub(r"(?m)^  say .*\n", lambda m: m[0] if rnd.random() < .5 else "", body)
            elif "path" in head and r < .1 and "over" in body:
                body = "  up %d visible\n" % rnd.randint(1, 9) + body
            parts[i] = head + "\n" + body
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            f.write("".join(parts) + "\n" + "\n".join(extra))
    return called


def edit_music(folder, rnd):
    d = os.path.join(folder, "music")
    for n in os.listdir(d):
        p = os.path.join(d, n)
        parts = re.split(r"(?m)(?=^== )", open(p, encoding="utf-8").read())
        for i in range(1, len(parts)):
            r = rnd.random()
            if not parts[i].startswith("== pattern") or "goes_on" in parts[i] or parts[i].startswith("== pattern 9342"):
                continue
            head, body = parts[i].split("\n", 1)
            if r < .04 and len(body) < 300:
                body = "  tempo 150\n  transpose -3\n  instrument 3 2 7A\n  3x( 1/8. %s )\n" % ("d2 1/32 d1+a" if re.search(r"\bd\d", body) else "C#4 - 1/32 G5") + body
            elif r < .2:
                body = re.sub(r"\bC4\b", "F#3", body)
            parts[i] = head + "\n" + body
        parts[0] = re.sub(r"(?m)^tempo \d+", "tempo %d" % rnd.choice((225, 150, 90)), parts[0])
        open(p, "w", encoding="utf-8", newline="\n").write("".join(parts))


def edit_pictures(folder, rnd):
    from PIL import Image
    for bank in rnd.sample(range(128), 5):
        p = os.path.join(folder, "graphics/%03d.png" % bank)
        with Image.open(p) as im:
            im = im.convert("RGB")
        for _ in range(50):
            im.putpixel((rnd.randrange(128), rnd.randrange(32)), (rnd.choice((0, 90, 170, 255)),) * 3)
        im.save(p)


# ---- what files mean, without the names that change when something moves ----
def sections(folder, where):
    out = {}
    d = os.path.join(folder, where)
    for n in sorted(os.listdir(d)):
        for part in re.split(r"(?m)^== ", open(os.path.join(d, n), encoding="utf-8").read())[1:]:
            head, body = part.split("\n", 1)
            body = [re.sub(r"\s+# .*", "", l).strip() for l in body.split("\n") if l.strip() and not l.startswith("#")]
            out[head.strip()] = body
    return out


def positions(lines):
    """labels -> how many commands stand before them"""
    out, n = {}, 0
    for l in lines:
        if l.endswith(":"):
            out[l[:-1]] = "to_%d" % n
        n += not l.endswith(":")
    return out


def no_leftovers(lines):
    """what was behind a script before it got shorter; bytes of the original stay in the comparison: they follow no end"""
    lines = list(lines)
    if all(l.startswith("bytes") for l in lines):
        return []
    while lines and lines[-1].startswith("bytes") and any(l.split()[0] in ("end", "end_3", "go", "over", "pause", "reset_game") for l in lines):
        lines.pop()
    return lines


def meaning_of_scripts(folder):
    """-> area -> its objects in order, with their scripts"""
    parts = sections(folder, "map/scripts")
    text = open(os.path.join(folder, "map/world.tmx"), encoding="utf-8").read()
    found, place = {}, {}
    objects = []
    for o in re.findall(r"<object .*?</object>", text, re.S):
        v = dict(re.findall(r"<property name=\"(\w+)\" value=\"(.*?)\"", o))
        mine = found.setdefault(v["area"], [])
        place[v["id"]] = v["area"], len(mine)
        objects.append((v.pop("id"), re.search(r"type=\"(\d+)\" x=\"\d+\" y=\"\d+\"", o)[0], v, mine))
        mine.append(None)
    for name, kind, v, mine in objects:
        labels = positions(parts.get(name, []))
        out = []
        for l in parts.get(name, []):
            f = l.split()
            if l.endswith(":"):
                continue
            if f[0] == "walk":
                l = "walk " + "; ".join(no_leftovers(parts["path " + f[2]]))
            elif f[0] == "call":
                l = "call %s %s" % (place[f[1]], positions(parts[f[1]]).get(f[2], f[2]))
            else:
                l = " ".join(labels.get(w.split("+")[0], w) for w in f)
            out.append(l)
        mine[place[name][1]] = kind, sorted(v.items()), no_leftovers(out)
    return {a: [o for o in m if not o[0].startswith("type=\"0\"")] for a, m in found.items()}


def meaning_of_music(folder):
    out = {}
    parts = sections(folder, "music")
    d = os.path.join(folder, "music")

    def pattern(name):
        lines = parts["pattern " + name]
        notes = " ".join(l for l in lines if not l.startswith("goes_on") and l != "no_end")
        return notes + (" & " + pattern(lines[-1].split()[1]) if lines[-1].startswith("goes_on") else "")

    for n in os.listdir(d):
        head = open(os.path.join(d, n), encoding="utf-8").read().split("\n==")[0]
        for l in head.split("\n"):
            f = l.split()
            if not f or f[0].startswith("#"):
                continue
            if f[0] == "melodies":
                out[n, f[0]] = [pattern(x) for x in f[1:]]
            elif len(f) == 2 and "list " + f[1] in parts:
                steps = []
                for s in parts["list " + f[1]]:
                    g = s.split()
                    if g[0] == "goes_on_with":
                        g = ["again", g[1], "0"]
                    if g[0] == "again":
                        rest = parts["list " + g[1]][int(g[2]):]
                        s = "again %s" % ([pattern(x.split()[1]) if x.startswith("play") else x for x in rest if not x.startswith(("again", "goes_on_with"))]
                                          + ["over"] * rest[-1].startswith("play"))
                    steps.append(pattern(g[1]) if g[0] == "play" else s)
                out[n, f[0]] = steps + ["over"] * (parts["list " + f[1]][-1].startswith("play"))
            else:
                out[n, f[0]] = f[1:]
    return out


def files(folder):
    out = {}
    for d, _, names in os.walk(folder):
        for n in names:
            p = os.path.join(d, n)
            if not n.endswith(".png"):
                out[os.path.relpath(p, folder).replace("\\", "/")] = open(p, encoding="utf-8").read()
    return out


def pixels(folder):
    from PIL import Image
    out = {}
    for n in os.listdir(os.path.join(folder, "graphics")):
        with Image.open(os.path.join(folder, "graphics", n)) as im:
            out[n] = im.convert("RGB").tobytes()
    return out


def differs(p, q):
    """the part of two long values that is not the same"""
    p, q = repr(p), repr(q)
    k = max(0, next((i for i, (s, t) in enumerate(zip(p, q)) if s != t), min(len(p), len(q))) - 60)
    return "...%s became ...%s" % (p[k:k + 250], q[k:k + 250])


def compare(x, y, what):
    return ["%s: %s differs: %s" % (what, k, next((differs(p, q) for p, q in zip(x.get(k, []), y.get(k, [])) if p != q), "%d and %d entries" % (len(x.get(k, [])), len(y.get(k, [])))))
            for k in sorted(set(x) | set(y), key=str) if x.get(k) != y.get(k)]


def layers_only(text):
    """without objects, and with the tilesets' names in place of their numbers"""
    first = sorted((int(n), s) for n, s in re.findall(r"firstgid=\"(\d+)\" source=\"(.*?)\"", text))
    def name(n):
        k = [f for f in first if f[0] <= n]
        return (k[-1][1], n - k[-1][0]) if n else 0
    return {i: [name(int(n)) for n in l.replace("\n", "").split(",")] for i, l in enumerate(re.findall(r"\"csv\">(.*?)</data>", text, re.S))}


def round_trip(seed):
    rnd = random.Random(seed)
    with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
        assets.unpack(Rom(), a, draw=False)
        changed, copies, removed = 0, {}, set()
        callers = {n for n, l in sections(a, "map/scripts").items() if any(x.startswith("call") for x in l)}
        for name, text in files(a).items():
            new = text
            if name == messages.FILE:
                new = edit_messages(text, rnd)
            elif name == "menus.txt":
                new = edit_menus(text, rnd)
            elif name == "map/world.tmx":
                new, copies, removed = edit_world(text, rnd, callers)
            elif name.startswith("map/chunks"):
                new = edit_chunks(text, rnd)
            elif name.startswith("map/blocks"):
                new = edit_blocks(text, rnd)
            elif name.endswith(".yaml") and not name.startswith("map/"):
                new = edit_yaml(text, rnd)
            changed += new != text
            with open(os.path.join(a, name), "w", encoding="utf-8", newline="\n") as f:
                f.write(new)
        called = edit_scripts(a, rnd, copies, removed)
        if removed & called:                    # somebody else needs that script
            text = open(os.path.join(a, "map/world.tmx"), encoding="utf-8").read()
            try:
                assets.pack(Rom(), a)
                return changed, ["the removed script %s is called, but that was not noticed" % (removed & called)]
            except Mistake:
                return changed, []
        edit_music(a, rnd)
        edit_pictures(a, rnd)
        rom = Rom()
        try:
            assets.pack(rom, a)
        except Mistake as e:
            return changed, ["refused: %s" % e]
        assets.unpack(rom, b, draw=False)
        x, y = files(a), files(b)
        bad = []
        for name in x:
            if name.startswith(("map/", "music/")) and not name.endswith(".yaml"):
                if name.startswith(("map/world", "map/chunks", "map/blocks")):
                    p, q = layers_only(x[name]), layers_only(y[name])
                    if name.startswith("map/chunks"):       # the second tileset only means "the other one"
                        p, q = ({i: [(s != l[0], n) for s, n in l] for i, l in m.items()} if False else {i: [n for _, n in l] for i, l in m.items()} for m in (p, q))
                    bad += compare(p, q, name)
                continue
            if name == "map/palettes.yaml":
                continue                                    # its list of combinations follows the map
            p, q = comments_off(x[name]).split("\n"), comments_off(y[name]).split("\n")
            if p != q:
                k = next((i for i, (s, t) in enumerate(zip(p, q)) if s != t), min(len(p), len(q)))
                bad.append("%s: %r became %r" % (name, p[k:k + 2], q[k:k + 2]))
        bad += compare(meaning_of_scripts(a), meaning_of_scripts(b), "scripts of area")
        bad += compare(meaning_of_music(a), meaning_of_music(b), "music")
        p, q = pixels(a), pixels(b)
        bad += ["graphics/%s differs" % n for n in p if p[n] != q[n]]
        return changed, bad, sum(rom.moved)


CASES = [
    ("enemies.yaml", "  hp: 70\n", "  hp: 7000\n"), ("enemies.yaml", "name: Dragon", "name: Drag\u00f6n"), ("items.yaml", "  equip: weapon", "  equip: gun"),
    ("messages.txt", "== 002", "== 001"), ("messages.txt", None, "\n== 7D0\nx\n"), ("messages.txt", "{Ninten}, you", "{Nobody}, you"),
    ("battles.yaml", "enemy: 63}", "enemy: 200}"), ("enemies.yaml", "  hp: 70\n", "  hq: 70\n"), ("items.yaml", "  name: Boomerang", "  name: [Boomerang"),
    ("map/scripts/area_01.txt", "else L2", "else L99"), ("map/scripts/area_01.txt", "  say 35C", "  sag 35C"), ("map/scripts/area_01.txt", "  say 35C", "  say"),
    ("map/scripts/area_01.txt", "== 16:80A0", "== 16:80A1"), ("map/scripts/area_01.txt", "walk path 16:824E\n", "walk path 16:9999\n"),
    ("map/scripts/area_01.txt", "  play_sound 6\n", "  play_sound 6\n" * 160), ("map/scripts/area_01.txt", "  say 35C", "  hero Bob"),
    ("map/world.tmx", 'value="16:80A0"', 'value="16:80D0"'), ("map/world.tmx", 'name="area" value="1"', 'name="area" value="99"'),
    ("map/world.tmx", 'width="256"', 'width="255"'), ("map/world.tmx", '"csv">\n', '"csv">\n5000'), ("map/world.tmx", 'name="to_x"', 'name="to_z"'),
    ("map/chunks/09.tmx", '"csv">\n', '"csv">\n9999'), ("map/blocks/09.tmx", '"csv">\n', '"csv">\n70'), ("map/palettes.yaml", "[0x0F", "[0x0F, 1"),
    ("music/song_02.txt", "C4 - G4", "H4 - G4"), ("music/song_02.txt", "\ntempo ", "\ntempo 9"), ("music/song_02.txt", "again 93B2 1", "again 93B2 9"),
    ("music/song_02.txt", "play 93DE", "play 93DF"), ("music/song_02.txt", "  tempo 225\n", "  tempo 225\n" + "  C4 D4 E4 F4 G4\n" * 60),
    ("music/song_01.txt", "\ntriangle melodies", ""), ("music/song_02.txt", "C4 - G4", "d1 - G4"),
]


def mistakes(cases):
    """wrong files must be refused with an explanation -> those that were not"""
    bad = []
    with tempfile.TemporaryDirectory() as a:
        assets.unpack(Rom(), a, draw=False)
        for name, old, new in cases:
            p = os.path.join(a, name)
            text = open(p, encoding="utf-8").read()
            if old is not None and old not in text:
                bad.append("the case %s %r does not exist" % (name, old))
                continue
            open(p, "w", encoding="utf-8", newline="\n").write(text + new if old is None else text.replace(old, new, 1))
            try:
                assets.pack(Rom(), a)
                bad.append("NOT REFUSED %s %r" % (name, new[:60]))
            except Mistake as e:
                print("refused:", str(e).split("\n")[0][:170])
            open(p, "w", encoding="utf-8", newline="\n").write(text)
    return bad


def main():
    rounds, seed = (int(x) for x in (sys.argv[1:] + ["16", "1"][len(sys.argv) - 1:]))
    with ProcessPoolExecutor(12) as pool:
        refused = [pool.submit(mistakes, CASES[i::3]) for i in range(3)]
        tries = [pool.submit(round_trip, seed * 1000 + i) for i in range(rounds)]
        bad = [w for r in refused for w in r.result()]
        for i, t in enumerate(tries):
            bad += ["round %d: %s" % (seed * 1000 + i, w) for w in t.result()[1]]
    print("\n".join(b[:900] for b in bad[:12]))
    print("areas in additional banks:", [t.result()[2] if len(t.result()) > 2 else None for t in tries])
    print("%d wrong files, %d rounds of changes: %s" % (len(CASES), rounds, "%d WRONG" % len(bad) if bad else "all as it should be"))
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
