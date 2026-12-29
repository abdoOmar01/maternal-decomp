"""messages.txt: everything that is said, and what is written in battles.

They are stored in the picture ROM; bank 24 has the position of each."""
import re

from .common import (Mistake, decode, encode, place_texts, read_text, text_length, write)

FILE = "messages.txt"
COUNT = 2000
BANK = 24
TEXTS, SIZE = 0x20000, 0x20000          # in the picture ROM
FREE = [(0xFB17, 0x10000), (0x16800, 0x20000)]
NOBODY = 0                              # unused numbers have the position of message 0

HEAD = """# All messages of the game.
#
# "== 1F0" starts the message with this number (hexadecimal). Everything up to the next "==" belongs to it.
# Several numbers behind each other have the same text.
#
#   [page]      wait for a button, then a new paragraph
#   [stop]      in battles: end here without waiting
#   [space]     a space at the end of a line
#   {Ninten}    the name of a hero, as the player typed it; also {Ana} {Lloyd} {Teddy} {favorite food} {player}
#   {leader} {and party} {hero} {user} {item} {used item} {amount} {bank} {earned}      in conversations and menus
#   {actor} {target} {a} {thing} {number}                                               in battles
#
# The text box shows 28 characters in a line. A name counts as 8 or fewer.
# Lines are not broken automatically.
"""


def positions(img):
    d = img.read(BANK, 0x8000, 3 * COUNT)
    return [d[3 * n] | d[3 * n + 1] << 8 | d[3 * n + 2] << 16 for n in range(COUNT)]


def stored(img, p):
    a = TEXTS + p
    return bytes(img.chr[a:a + text_length(img.chr, a)])


def unpack(img, folder):
    numbers, order = {}, []
    for n, p in enumerate(positions(img)):
        if p == NOBODY and n:
            continue
        if p not in numbers:
            order.append(p)
        numbers.setdefault(p, []).append(n)
    out = [HEAD]
    for p in order:
        out.append("\n== %s\n%s\n" % (" ".join("%03X" % n for n in numbers[p]), decode(stored(img, p))))
    write(folder, FILE, "".join(out))


def parse(text):
    found, numbers, lines = {}, None, []

    def finish():
        if numbers is None:
            return
        body = "\n".join(lines)
        # one empty line separates the messages
        if body.endswith("\n"):
            body = body[:-1]
        for n in numbers:
            if n in found:
                raise Mistake("%s: message %03X is there twice" % (FILE, n))
            found[n] = body

    for line in text.split("\n"):
        m = re.match(r"^==((?: +[0-9A-Fa-f]+)+) *$", line)
        if m:
            finish()
            numbers, lines = [int(x, 16) for x in m[1].split()], []
            if max(numbers) >= COUNT:
                raise Mistake("%s: there is no message %X, the last one is %X" % (FILE, max(numbers), COUNT - 1))
        elif numbers is None:
            if line.strip() and not line.startswith("#"):
                raise Mistake("%s: text before the first \"==\"" % FILE)
        else:
            lines.append(line)
    if lines and lines[-1] == "":
        lines.pop()                     # the end of the file's last line
        lines.append("")
    finish()
    return found


def pack(img, folder):
    texts = parse(read_text(folder, FILE))
    if 0 not in texts:
        raise Mistake("%s: message 000 is missing, unused numbers show it" % FILE)
    store(img, {n: encode(t, "%s, message %03X" % (FILE, n)) for n, t in texts.items()})


def store(img, new):
    """new: number -> encoded text"""
    old = {n: p for n, p in enumerate(positions(img)) if p != NOBODY or n == 0}
    new = dict(new)
    half = bytearray(img.chr[TEXTS:TEXTS + SIZE])
    # message 0 stays where it is: its position marks unused numbers
    if new[0] != stored(img, 0):
        if len(new[0]) > text_length(half, 0):
            raise Mistake("%s: message 000 cannot be longer than it was" % FILE)
        half[:len(new[0])] = new[0]
    first = new.pop(0)
    old.pop(0)
    places = place_texts(half, old, new, FREE, FILE)
    img.chr[TEXTS:TEXTS + SIZE] = half
    for n in range(1, COUNT):
        img.put(BANK, 0x8000 + 3 * n, places.get(n, NOBODY).to_bytes(3, "little"))
    assert first


def check(img):
    bad = 0
    for n, p in enumerate(positions(img)):
        d = stored(img, p)
        if encode(decode(d), "message %X" % n) != d:
            print("message %X: %s -> %r" % (n, d.hex(), decode(d)))
            bad += 1
    return bad
