"""enemies.yaml, battles.yaml, items.yaml, psi.yaml, heroes.yaml and journeys.yaml."""
import os
import re

from .common import (Mistake, decode, encode, entry, flag_names, load, place_texts, Record, records, text_length, write)

HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# ---- where everything is ----
NAME_BANK = 0
NAMES_FREE = [(0x9F8, 0xA4E), (0xA50, 0xAD0), (0x16CB, 0x1700), (0x1713, 0x174E), (0x175C, 0x1780)]     # filler (positions in the bank)
ITEMS, FIRST_PLACE, FIRST_JOURNEY, FIRST_CARD, HEROES, FIRST_PSI = 0x9800, 0x80, 0x90, 0x9C, 0xB8, 0xC0
LAST_ITEM, LAST_CARD = 0x7F, 0xA7
ARTICLES = 0x9780
ENEMY_BANK, ENEMIES, ENEMY_COUNT = 22, 0x8000, 122
BATTLES, BATTLE_COUNT = 0x8F98, 165
SCRIPTS = 0x97FB
BATTLE_MESSAGES, MESSAGE_BANK = 0x9081, 0
GROUP_BANK, GROUPS, GROUP_COUNT, AREA_ENEMIES, AREAS, CHANCES, CHANCES_WITH_RING = 20, 0x9200, 32, 0x9593, 64, 0x958A, 0x9F8F
RING_BANK, STRENGTHS, SAFE_LEVELS, STRENGTH_COUNT = 25, 0xA504, 0xA4F2, 18

STATUS = {"cold": 1, "poisoned": 2, "shocked": 4, "confused": 8, "asleep": 0x10, "numb": 0x20, "stone": 0x40, "unconscious": 0x80}
TRAITS = {"insect": 1, "resists light": 2, "resists weakening": 4, "bit 3": 8, "resists thunder": 0x10, "resists cold": 0x20,
          "resists heat": 0x40, "machine": 0x80}
USERS = {"Ninten": 1, "Ana": 2, "Lloyd": 4, "Teddy": 8, "Pippi": 0x10, "EVE": 0x20}
KINDS = ["weapon", "coin", "ring", "pendant"]
ARTICLE_NAMES = {0x00: "", 0x01: "a", 0x04: "an", 0x08: "some", 0x0E: "the"}
VALUES = ["fight", "speed", "wisdom", "strength", "force"]


def name_at(img, a):
    k = img.at(NAME_BANK, a)
    return decode(bytes(img.prg[k:k + text_length(img.prg, k)]))


def is_name(img, a):
    return 0x8000 <= a < 0x9780


def low(n):
    return n & 0x3FF, n >> 10


# ---- labels for comments ----
def effect_labels():
    """what an item does outside of battles: the names of the functions in src/goods.c"""
    text = open(os.path.join(HERE, "src", "goods.c"), encoding="utf-8").read()
    m = re.search(r"static int \(\*const effects\[\]\)\(void\) = \{(.*?)\};", text, re.S)
    names = re.sub(r"/\*.*?\*/", "", m[1]).replace("\n", " ").split(",") if m else []
    return [n.strip().replace("_", " ") for n in names if n.strip()]


def message_text(img, n):
    from . import messages
    p = messages.positions(img)[n]
    return decode(messages.stored(img, p)).split("\n")[0]


def action_label(img, action):
    """the first thing that a battle action says"""
    at, stack = img.word(ENEMY_BANK, SCRIPTS + action * 2), []
    for _ in range(40):
        if not 0x8000 <= at < 0xA000:
            return ""
        step, n = img.byte(ENEMY_BANK, at) >> 4, img.byte(ENEMY_BANK, at) & 15
        arg = img.byte(ENEMY_BANK, at + 1)
        if step == 0:
            if not stack:
                return ""
            at = stack.pop()
        elif step == 2:
            return "PSI " + name_at(img, img.word(NAME_BANK, ITEMS + (FIRST_PSI + arg) * 8))
        elif step == 3:
            return "uses " + name_at(img, img.word(NAME_BANK, ITEMS + arg * 8))
        elif step == 6 and n == 8:
            return message_text(img, img.word(MESSAGE_BANK, BATTLE_MESSAGES + arg * 2))
        elif step in (4, 6, 12):
            at += 2
        elif step in (7, 8):
            at += 3
        elif step == 9:
            stack.append(at + 3)
            at = img.word(ENEMY_BANK, at + 1)
        elif step == 10:
            at = img.word(ENEMY_BANK, at + 1)
        else:
            at += 1
    return ""


# ---- enemies ----
def decode_enemy(d):
    w = lambda i: d[i] | d[i + 1] << 8
    hp, a = low(w(3))
    pp, sprite = low(w(5))
    offense, b = low(w(7))
    defense, c = low(w(9))
    e = {"hp": hp, "pp": pp, "offense": offense, "defense": defense}
    e.update(zip(VALUES, d[11:16]))
    e["experience"], e["money"], e["item"] = w(26), w(28), d[30]
    e["actions"] = list(d[16:24])
    e["traits"] = flag_names(d[2], TRAITS)
    if d[1]:
        e["status"] = flag_names(d[1], STATUS)
    e["dies"], e["last_words"] = b & 7, c & 7
    e["picture"], e["colors"], e["sprite"] = d[31], a & 3, sprite
    if d[0] or a >> 2 or b >> 3 or c >> 3:
        e["other"] = [d[0], a >> 2, b >> 3, c >> 3]
    return e


def encode_enemy(r, old):
    """-> the 32 bytes, with the old address of the name"""
    other = r.numbers("other", 4, 0xFF) if "other" in r.fields else [0, 0, 0, 0]
    colors, sprite, dies, words = r.number("colors", 3), r.number("sprite", 63), r.number("dies", 7), r.number("last_words", 7)
    w = lambda n: n.to_bytes(2, "little")
    out = bytes([other[0], r.flags("status", STATUS), r.flags("traits", TRAITS)])
    out += w(r.number("hp", 1023) | colors << 10 | other[1] << 12) + w(r.number("pp", 1023) | sprite << 10)
    out += w(r.number("offense", 1023) | dies << 10 | other[2] << 13) + w(r.number("defense", 1023) | words << 10 | other[3] << 13)
    out += bytes(r.number(v, 255) for v in VALUES) + bytes(r.numbers("actions", 8, 0x8F)) + old[24:26]
    out += w(r.number("experience", 0xFFFF)) + w(r.number("money", 0xFFFF)) + bytes([r.number("item", 255), r.number("picture", 255)])
    r.done()
    return out


def enemy_data(img, n):
    return img.read(ENEMY_BANK, ENEMIES + n * 32, 32)


def enemy_name(img, n):
    return name_at(img, img.word(ENEMY_BANK, ENEMIES + n * 32 + 24))


def item_name(img, n):
    a = img.word(NAME_BANK, ITEMS + n * 8)
    return name_at(img, a) if n and is_name(img, a) else ""


def unpack_enemies(img, folder):
    out = ["""# The enemies. Everything behind a # is only a comment.
#
# hp, pp, offense, defense: at most 1023; the other values, up to force: at most 255
# item         number in items.yaml, 0 = nothing. Cheap things are left behind more often.
# actions      one of these eight at random, see the list at the end of this file
# dies, last_words     how it disappears, and which message follows
# picture, colors, sprite      its picture

enemies:
"""]
    used = set()
    for n in range(ENEMY_COUNT):
        e = {"enemy": n, "name": enemy_name(img, n)}
        e.update(decode_enemy(enemy_data(img, n)))
        used.update(e["actions"])
        out.append(entry(e, {"item": item_name(img, e["item"])}) + "\n")
    out.append("# ---- actions ----\n# number: what it says\n")
    for a in range(0x90):
        label = action_label(img, a)
        if label or a in used:
            out.append("# %3d: %s\n" % (a, label))
    write(folder, "enemies.yaml", "".join(out))


# ---- battles ----
def decode_battle(d):
    places = []
    for i in range(4):
        n, how = d[2 * i], d[2 * i + 1]
        if n == 0xFF:
            places.append({"none": how} if how else {})
            continue
        p = {"enemy": n}
        if how & 7:
            p["letter"] = " ABCDEFG"[how & 7]
        if how & 0x80:
            p["hidden"] = True
        if how & 0x78:
            p["other"] = how >> 3 & 15
        places.append(p)
    return {"enemies": places, "kind": d[8] >> 5, "places": d[8] & 31, "colors": d[9] & 15, "music": d[9] >> 4}


def encode_battle(r):
    out = bytearray()
    places = r.take("enemies")
    if not isinstance(places, list) or len(places) > 4:
        r.mistake("enemies must be a list of at most 4")
    for p in places + [{}] * (4 - len(places)):
        p = Record(p, r.where)
        if "enemy" not in p.fields:
            out += bytes([0xFF, p.number("none", 255, 0)])
        else:
            letter = p.take("letter", " ")
            if letter not in list(" ABCDEFG"):
                p.mistake("letter must be A to G")
            out += bytes([p.number("enemy", ENEMY_COUNT - 1), " ABCDEFG".index(letter) | p.yes("hidden") << 7 | p.number("other", 15, 0) << 3])
        p.done()
    out.append(r.number("kind", 7) << 5 | r.number("places", 31))
    out.append(r.number("music", 15) << 4 | r.number("colors", 15))
    return bytes(out)


def battle_names(img, places):
    return ", ".join(enemy_name(img, p["enemy"]) + (" " + p["letter"] if "letter" in p else "") + (" (hidden)" if "hidden" in p else "")
                     for p in places if "enemy" in p and p["enemy"] < ENEMY_COUNT)


def unpack_battles(img, folder):
    out = ["""# Who fights together, and where. Everything behind a # is only a comment.
#
# enemies      up to 4, numbers from enemies.yaml. letter: shown behind the name if there are several.
#              hidden: only comes when somebody calls for help
# kind         0 = an ordinary battle, 1 = the lamp, 3-6 = the story's special battles
# places       where the enemies stand in the picture
# colors, music        of the background; the battle music
# strength     while the repel ring is worn, this battle is avoided if Ninten's level is above safe_levels[strength]

battles:
"""]
    for n in range(BATTLE_COUNT):
        b = {"battle": n}
        b.update(decode_battle(img.read(ENEMY_BANK, BATTLES + n * 10, 10)))
        b["strength"] = img.byte(RING_BANK, STRENGTHS + n)
        places = b.pop("enemies")
        while places and not places[-1]:
            places.pop()
        rest = ", ".join("%s: %s" % (k, scalar_of(v)) for k, v in b.items())
        out.append("- {%s,  # %s\n   enemies: %s}\n" % (rest, battle_names(img, places), scalar_of(places)))
    out.append("""
# What can appear in one part of the world: 16 battles, each as likely as the others. 0 = try again.
groups:
""")
    for g in range(GROUP_COUNT):
        out.append("- {group: %d, battles: %s}\n" % (g, scalar_of(list(img.read(GROUP_BANK, GROUPS + g * 16, 16)))))
    out.append("""
# The groups of the areas of the world. often: 1-7, how fast battles become likely, see chances. An area that is
# not listed has no enemies. story_value: the story decides, scripts store the group in this value.
areas:
""")
    for a in range(AREAS):
        v = img.byte(GROUP_BANK, AREA_ENEMIES + a)
        if v & 7:
            out.append("- {area: %d, group: %d, often: %d}\n" % (a, v >> 3, v & 7))
        elif v:
            out.append("- {area: %d, story_value: %d}\n" % (a, v >> 3))
    out.append("\n# chance of a battle after each step, of 256: for often 0 to 8 (it rises by 1 and 2 after the first steps)\n")
    out.append("chances: %s\n" % scalar_of(list(img.read(GROUP_BANK, CHANCES, 9))))
    out.append("chances_with_ring: %s\n" % scalar_of(list(img.read(GROUP_BANK, CHANCES_WITH_RING, 9))))
    out.append("safe_levels: %s\n" % scalar_of(list(img.read(RING_BANK, SAFE_LEVELS, STRENGTH_COUNT))))
    write(folder, "battles.yaml", "".join(out))


def scalar_of(v):
    from .common import scalar
    return scalar(v)


def pack_battles(img, folder):
    f = "battles.yaml"
    for n, r in records(folder, f, "battle", "battles"):
        if n >= BATTLE_COUNT:
            r.mistake("the last battle is %d" % (BATTLE_COUNT - 1))
        strength = r.number("strength", STRENGTH_COUNT - 1)
        img.put(ENEMY_BANK, BATTLES + n * 10, encode_battle(r))
        img.put(RING_BANK, STRENGTHS + n, bytes([strength]))
        r.done()
    for g, r in records(folder, f, "group", "groups"):
        if g >= GROUP_COUNT:
            r.mistake("the last group is %d" % (GROUP_COUNT - 1))
        battles = r.numbers("battles", 16, BATTLE_COUNT - 1)
        r.done()
        img.put(GROUP_BANK, GROUPS + g * 16, bytes(battles))
    areas, used = bytearray(AREAS), {}
    for a, r in records(folder, f, "area", "areas"):
        if a >= AREAS:
            r.mistake("the last area is %d" % (AREAS - 1))
        if "story_value" in r.fields:
            areas[a] = r.number("story_value", 31) << 3
        else:
            areas[a] = r.number("group", GROUP_COUNT - 1) << 3 | r.number("often", 7)
            if not areas[a] & 7:
                r.mistake("often must be 1 to 7")
            used[areas[a] >> 3] = r
        r.done()
    img.put(GROUP_BANK, AREA_ENEMIES, areas)
    for g, r in used.items():
        if not any(img.read(GROUP_BANK, GROUPS + g * 16, 16)):
            r.mistake("group %d has no battles, the game would search forever" % g)
    top = Record({k: v for k, v in load(folder, f).items() if k not in ("battles", "groups", "areas")}, f)
    img.put(GROUP_BANK, CHANCES, bytes(top.numbers("chances", 9, 255)))
    img.put(GROUP_BANK, CHANCES_WITH_RING, bytes(top.numbers("chances_with_ring", 9, 255)))
    img.put(RING_BANK, SAFE_LEVELS, bytes(top.numbers("safe_levels", STRENGTH_COUNT, 255)))
    top.done()


# ---- items, PSI, heroes, journeys: 8 bytes each ----
def decode_item(d, article):
    e = {"a": ARTICLE_NAMES.get(article, article)}
    e["users"] = flag_names(d[2], USERS)
    if d[2] & 0x40:
        e["food"] = True
    if d[2] & 0x80:
        e["precious"] = True
    if d[3]:
        e["equip"], e["strength"] = KINDS[d[3] >> 6], d[3] & 63
    e["effect"], e["in_battle"], e["price"] = d[4], d[5], d[6] | d[7] << 8
    return e


def encode_item(r, old):
    """-> (8 bytes with the old address of the name, article)"""
    article = r.take("a", "")
    code = [k for k, v in ARTICLE_NAMES.items() if v == article]
    if not code and not isinstance(article, int):
        r.mistake("a: must be one of %s" % ", ".join(repr(v) for v in ARTICLE_NAMES.values()))
    users = r.flags("users", USERS) | r.yes("food") << 6 | r.yes("precious") << 7
    equip = 0
    if "equip" in r.fields or "strength" in r.fields:
        equip = r.choice("equip", KINDS) << 6 | r.number("strength", 63)
        if not equip:
            r.mistake("a weapon needs a strength of 1 or more")
    out = old[:2] + bytes([users, equip, r.number("effect", 0x2D), r.number("in_battle", 0x8F)]) + r.number("price", 0xFFFF).to_bytes(2, "little")
    r.done()
    return out, code[0] if code else article


def decode_psi(d):
    level = lambda n: "never" if n == 0xFF else n
    return {"Ninten": level(d[2]), "Ana": level(d[3]), "effect": d[4], "in_battle": d[5], "pp": d[7], **({"other": d[6]} if d[6] else {})}


def encode_psi(r, old):
    def level(name):
        if r.fields.get(name) == "never":
            r.fields.pop(name)
            return 0xFF
        return r.number(name, 0xFF)
    out = old[:2] + bytes([level("Ninten"), level("Ana"), r.number("effect", 0x2D), r.number("in_battle", 0x8F), r.number("other", 255, 0), r.number("pp", 255)])
    r.done()
    return out


def decode_hero(d):
    return {"needs": d[0], "learns_psi_as": {0: "nobody", 2: "Ninten", 3: "Ana"}[d[2]], **dict(zip(VALUES, d[3:8])), **({"other": d[1]} if d[1] else {})}


def encode_hero(r, old):
    out = bytes([r.number("needs", 255), r.number("other", 255, 0), {0: 0, 1: 2, 2: 3}[r.choice("learns_psi_as", ["nobody", "Ninten", "Ana"])]])
    out += bytes(r.number(v, 255) for v in VALUES)
    r.done()
    return out


def decode_journey(d):
    """where it ends: words X | music and Y | direction, as in an object"""
    x, y = d[2] | d[3] << 8, d[4] | d[5] << 8
    return {"to": [x >> 6, y >> 6], "song": x & 63, "way": y & 63, "price": d[6] | d[7] << 8}


def encode_journey(r, old):
    x, y = r.numbers("to", 2, 1023)
    out = old[:2] + (x << 6 | r.number("song", 63)).to_bytes(2, "little") + (y << 6 | r.number("way", 63)).to_bytes(2, "little")
    out += r.number("price", 0xFFFF).to_bytes(2, "little")
    r.done()
    return out


HERO_NAMES = {1: "Ninten", 2: "Ana", 3: "Lloyd", 4: "Teddy", 5: "Pippi", 6: "EVE", 7: "Flying Man", 0: "nobody"}
JOURNEYS = list(range(FIRST_PLACE, FIRST_PLACE + 8)) + list(range(FIRST_JOURNEY, FIRST_CARD))


def item_numbers(img):
    return [n for n in list(range(1, LAST_ITEM + 1)) + list(range(FIRST_CARD, LAST_CARD + 1))]


def psi_numbers():
    return range(FIRST_PSI, 0x100)


def record(img, n):
    return img.read(NAME_BANK, ITEMS + n * 8, 8)


def article(img, n):
    return img.byte(NAME_BANK, ARTICLES + n) if n <= LAST_ITEM else 0


def unpack_items(img, folder):
    effects = effect_labels()
    label = lambda e: effects[e] if e < len(effects) else ""
    out = ["""# The items. Everything behind a # is only a comment.
#
# a            the word before it in battles: "", a, an, some, the
# users        who can use or wear it
# food         it can be eaten; precious: it cannot be thrown away or sold
# equip        weapon, coin, ring or pendant, with its strength (0-63)
# effect       what it does outside of battles, in_battle: action in battles (list at the end of enemies.yaml)
# price        in shops

items:
"""]
    for n in item_numbers(img):
        e = {"item": n, "name": item_name(img, n)}
        e.update(decode_item(record(img, n), article(img, n)))
        out.append(entry(e, {"effect": label(e["effect"]) if e["effect"] else "", "in_battle": action_label(img, e["in_battle"]) if e["in_battle"] else ""}) + "\n")
    write(folder, "items.yaml", "".join(out))

    out = ["""# PSI. Everything behind a # is only a comment.
#
# Ninten, Ana  from which level on they can learn it, or never
# pp           what it costs
# effect       what it does outside of battles, in_battle: action in battles (list at the end of enemies.yaml)

psi:
"""]
    for n in psi_numbers():
        e = {"psi": n - FIRST_PSI, "name": item_name(img, n)}
        e.update(decode_psi(record(img, n)))
        out.append(entry(e, {"effect": label(e["effect"]) if e["effect"] else "", "in_battle": action_label(img, e["in_battle"]) if e["in_battle"] else ""}) + "\n")
    write(folder, "psi.yaml", "".join(out))

    out = ["""# How the heroes grow.
#
# needs        experience: level L needs (L+1) * (L+1) * (L+2) * needs / 256
# fight ... force      each level adds half of this, and up to 1.5 more at random (rounded down)

heroes:
"""]
    for n in range(8):
        out.append(entry({"hero": n, **decode_hero(record(img, HEROES + n))}).replace("\n", "   # %s\n" % HERO_NAMES[n], 1) + "\n")
    write(folder, "heroes.yaml", "".join(out))

    out = ["""# Where Teleport (128-135) and tickets (144-155) lead to.
#
# to           place in the world, in blocks of 16 pixels (as in the map)
# song, way    music there, and the direction in which one looks

journeys:
"""]
    for n in JOURNEYS:
        out.append(entry({"journey": n, "name": item_name(img, n), **decode_journey(record(img, n))}) + "\n")
    write(folder, "journeys.yaml", "".join(out))


def pack_names(img, new, free=NAMES_FREE):
    """new: ("item", n) or ("enemy", n) -> encoded name"""
    def place_of(key):
        kind, n = key
        return (NAME_BANK, ITEMS + n * 8) if kind == "item" else (ENEMY_BANK, ENEMIES + n * 32 + 24)
    bank = bytearray(img.read(NAME_BANK, 0x8000, 0x2000))
    old = {key: img.word(*place_of(key)) - 0x8000 for key in new if is_name(img, img.word(*place_of(key)))}
    where = place_texts(bank, old, new, free, "names of enemies, items and PSI")
    img.put(NAME_BANK, 0x8000, bank)
    for key, p in where.items():
        img.put(*place_of(key), (0x8000 + p).to_bytes(2, "little"))


def unpack(img, folder):
    unpack_enemies(img, folder)
    unpack_battles(img, folder)
    unpack_items(img, folder)


def pack(img, folder):
    names = {}
    for n, r in records(folder, "enemies.yaml", "enemy", "enemies"):
        if n >= ENEMY_COUNT:
            r.mistake("the last enemy is %d" % (ENEMY_COUNT - 1))
        names["enemy", n] = r.text("name")
        img.put(ENEMY_BANK, ENEMIES + n * 32, encode_enemy(r, enemy_data(img, n)))
    pack_battles(img, folder)
    for n, r in records(folder, "items.yaml", "item", "items"):
        if n not in item_numbers(img):
            r.mistake("there is no such number")
        names["item", n] = r.text("name")
        data, a = encode_item(r, record(img, n))
        img.put(NAME_BANK, ITEMS + n * 8, data)
        if n <= LAST_ITEM:
            img.put(NAME_BANK, ARTICLES + n, bytes([a]))
    for file, key, first, numbers, code in (("psi.yaml", "psi", FIRST_PSI, psi_numbers(), encode_psi), ("journeys.yaml", "journey", 0, JOURNEYS, encode_journey),
                                            ("heroes.yaml", "hero", HEROES, range(HEROES, HEROES + 8), encode_hero)):
        for n, r in records(folder, file, key, os.path.splitext(file)[0]):
            if n + first not in numbers:
                r.mistake("there is no such number")
            if key != "hero":
                names["item", n + first] = r.text("name")
            img.put(NAME_BANK, ITEMS + (n + first) * 8, code(r, record(img, n + first)))
    pack_names(img, names)


def check(img):
    """(the files themselves are checked by tools/assets.py)"""
    bad = 0
    for n in range(ENEMY_COUNT):
        d = enemy_data(img, n)
        if encode_enemy(Record(decode_enemy(d), "enemy %d" % n), d) != d:
            print("enemy", n)
            bad += 1
    for n in range(BATTLE_COUNT):
        d = img.read(ENEMY_BANK, BATTLES + n * 10, 10)
        if encode_battle(Record(decode_battle(d), "battle %d" % n)) != d:
            print("battle", n)
            bad += 1
    keys = [img.word(NAME_BANK, ITEMS + n * 8) for n in range(1, 256) if not HEROES <= n < FIRST_PSI]
    for a in keys + [img.word(ENEMY_BANK, ENEMIES + n * 32 + 24) for n in range(ENEMY_COUNT)]:
        k = img.at(NAME_BANK, a)
        d = bytes(img.prg[k:k + text_length(img.prg, k)])
        if encode(decode(d), "name") != d:
            print("name at %04X" % a, d.hex())
            bad += 1
    return bad


assert Mistake
