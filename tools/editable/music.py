"""music/: the songs as text, one file for each.

A song has a tempo and a list for each of 4 voices, a list has patterns, a pattern has notes. See src/music.c for
the format in the ROM. The ending has a bank with its own songs.
"""
import os
import re

from .common import Mistake, arrange, read_text, write

VOICES = ["pulse1", "pulse2", "triangle", "drums"]
NOTES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
LENGTHS = ["1/16", "1/8", "1/4", "1/2", "1/1", "1/4.", "1/2.", "1/8.", "1/4t", "1/8t", "1/32", "1/64", "len12", "len13", "len14", "len15"]
PAUSE = 2
HIGHEST = 0x88                  # the last note of the table
MOST_BYTES = 255                # a voice counts the bytes of a pattern with 8 bits
SONG_OF_MELODIES, MELODY_LIST, MELODY_PARTS, MELODY_UNKNOWN = 1, 0x80E6, 0x8238, 0x9342

HEAD = """# Song %d%s
#
# tempo N              one of %s: that many quarter notes a minute
# transpose N          all notes N semitones higher, or lower with a minus
# pulse1, pulse2, triangle, drums    the list of patterns that each voice plays, or silent
#
# In lists: play PATTERN; again LIST N = go on with entry N of that list (0 = the first); goes_on_with LIST = the same
#   with its first entry; over = the song ends.
# In patterns:
#   1/4 1/8. 1/4t      length of the notes from here on; a point makes them half as long again, t is a triplet
#   C4 F#3 -           notes, - is a pause. The triangle sounds an octave lower.
#   3x( ... )          play what is inside 3 times. Not inside of each other.
#   instrument A B C   A: how the volume changes (0 = not at all, else a curve from 1 to %d), B: vibrato 0-7,
#                      C: volume 00-FF, hexadecimal: B0-BF is a full tone, 70-7F a thin one, 30-3F the thinnest.
#                      For the triangle, A says how short the notes are (0 = whole).
#   d3 d3+a d3+b       drums: a sound of the noise, from 0 on, and with it one of two recorded drums
#   tempo, transpose   as above, for all voices from here on
#   goes_on_with NAME  this pattern does not end here, the other one belongs to it
#   no_end             the same as the end of the text; the original has nothing here, as another voice ends the song before
# A pattern can have %d bytes: 1 for each note, length, bracket, 2 for tempo and transpose, 3 for instrument.
# Names of patterns and lists are only names. Other songs can use them too.
"""


class Player:
    def __init__(self, folder_name, bank, size, songs, more, headers, more_headers, last_header, lengths, curves, last, numbers, end):
        self.name, self.bank, self.size, self.last = folder_name, bank, size, last
        self.songs, self.more, self.headers, self.more_headers, self.last_header = songs, more, headers, more_headers, last_header
        self.lengths, self.curves, self.numbers, self.end = lengths, curves, numbers, end


# as in src/music.c; end: all from here on is filler
PLAYERS = (Player("song", 28, 0x4000, 0x90DC, 0x90F4, 0x910E, 0x91FE, 0x92F8, 0x9074, 28, 0x32, range(1, 0x33), None),
           Player("ending", 27, 0x2000, 0x898F, 0x89A7, 0x89C3, 0x89C3, 0x89CD, 0x891A, 28, 0x33, (1, 0x33), None))


class Memory:
    """the one or two banks of a player"""

    def __init__(self, img, player):
        self.prg, self.at, self.p = img.prg, player.bank * 0x2000 - 0x8000, player

    def byte(self, a):
        return self.prg[self.at + a]

    def word(self, a):
        return self.byte(a) | self.byte(a + 1) << 8

    def read(self, a, n):
        return bytes(self.prg[self.at + a:self.at + a + n])

    def put(self, a, data):
        assert 0x8000 <= a and a + len(data) <= 0x8000 + self.p.size
        self.prg[self.at + a:self.at + a + len(data)] = data

    def header(self, n):
        p = self.p
        if n == p.last:
            return p.last_header
        return p.more_headers + self.byte(p.more + n - 0x19) if n >= 0x19 else p.headers + self.byte(p.songs + n - 1)

    def inside(self, a):
        return 0x8000 <= a < 0x8000 + self.p.size


class Music:
    """where lists and patterns are: address -> end"""

    def __init__(self, img, player):
        self.m, self.p = m, p = Memory(img, player), player
        self.lists, self.patterns, self.first = {}, {}, {}
        starts = []
        for n in p.numbers:
            for v in range(4):
                a = m.word(m.header(n) + 2 + 2 * v)
                if m.inside(a):
                    starts.append(a)
                    self.first.setdefault(a, n)
        patterns = {m.word(a): self.first[a] for a in reversed(starts)}
        if p.bank == 28:
            self.melodies = [m.word(MELODY_LIST)] + [m.word(MELODY_PARTS + 2 * i) for i in range(8)]
            for a in self.melodies + [MELODY_UNKNOWN]:
                patterns[a] = SONG_OF_MELODIES
        for a in starts:                        # a list ends with a command, or where something else begins
            k = a
            while k == a or (k not in patterns and k not in starts):
                w = m.word(k)
                k += 2
                if w >> 8 == 0:
                    break
                if w >> 8 == 0xFF:
                    k += 2
                    break
                if not m.inside(w):
                    k -= 2
                    break
                patterns.setdefault(w, self.first[a])
            self.lists[a] = k
        for a in sorted(patterns):
            k = a
            while k == a or (k not in patterns and k not in self.lists):
                b = m.byte(k)
                k += 1 + (2 if b == 0x9F else 1 if b in (0x9C, 0x9E) else 0)
                if b == 0:
                    break
            self.patterns[a] = k
        self.first.update(patterns)
        # patterns that the noise plays
        self.drums = set()
        for n in p.numbers:
            a = m.word(m.header(n) + 8)
            if a in self.lists:
                self.drums.update(m.word(k) for k in range(a, self.lists[a], 2))

    def free(self):
        """filler at the end of the banks"""
        end = 0x8000 + self.p.size
        a = end
        while self.m.byte(a - 1) == 0xFF:
            a -= 1
        return min(a + 16, end), end


# ---- texts ----
def semitones(n):
    """the byte of `transpose`, see play_note() in src/music.c -> None if it is between two notes"""
    down = n & 0x80
    n = (n & 0x7F) + (1 if down else 0)
    return None if n & 1 else -(n // 2) if down else n // 2


def transpose_text(n):
    s = semitones(n)
    return "x%02X" % n if s is None or transpose_byte(str(s)) != n else str(s)


def transpose_byte(t):
    if re.match(r"^x[0-9A-F]{2}$", t):
        return int(t[1:], 16)
    s = int(t)
    if not -63 <= s <= 63:
        raise ValueError
    return 0x80 | -s * 2 - 1 if s < 0 else s * 2


def note_text(n, drums):
    if drums:
        d = n & 0x3F
        return "x%02X" % n if d % 3 != 1 or n >> 6 == 3 else "d%d%s" % (d // 3, ("", "+a", "+b")[n >> 6])
    if n & 1 or n > HIGHEST:
        return "x%02X" % n
    if n == PAUSE:
        return "-"
    if n == 0:
        return "x00"
    s = n // 2 - 2
    return NOTES[s % 12] + str(2 + s // 12)


def note_byte(t):
    m = re.match(r"^([A-G]#?)(\d)$", t)
    if t == "-":
        return PAUSE
    if m and m[1] in NOTES:
        n = (NOTES.index(m[1]) + 12 * (int(m[2]) - 2) + 2) * 2
        return n if 4 <= n <= HIGHEST else None
    m = re.match(r"^d(\d+)(\+[ab])?$", t)
    if m and int(m[1]) <= 15:
        n = int(m[1]) * 3 + 1 + {None: 0, "+a": 0x40, "+b": 0x80}[m[2]]
    elif re.match(r"^x[0-9A-F]{2}$", t):
        n = int(t[1:], 16)
    else:
        return None
    # bytes that mean something else
    return None if n == 0 or n in (0x9C, 0x9E, 0x9F) or n >= 0xB0 or n & 0xB0 == 0xB0 else n


def tempo_text(m, n):
    frames = m.byte(m.p.lengths + n + 2)
    return "%d" % round(3606 / frames) if tempos(m).get(round(3606 / frames)) == n else "x%02X" % n


def tempos(m):
    """beats a minute -> offset in the table of lengths"""
    out = {}
    for n in range(0, 0x5B):
        # a table begins where the next four lengths double
        f = [m.byte(m.p.lengths + n + i) for i in range(5)]
        if f[1] and f[3] == f[2] * 2 and f[4] in (f[3] * 2, f[3] * 2 & 0xFF) and abs(f[2] - f[1] * 2) <= 1 and abs(f[1] - f[0] * 2) <= 1 and f[2] >= 14:
            out.setdefault(round(3606 / f[2]), n)
    return out


def pattern_lines(mu, a, end):
    m, out, line = mu.m, [], []
    drums = a in mu.drums

    def flush():
        if line:
            out.append("  " + " ".join(line))
            line.clear()

    k, ended = a, False
    while k < end:
        b = m.byte(k)
        k += 1
        if b == 0:
            ended = True
            break
        if b == 0x9F:
            flush()
            i = m.byte(k)
            out.append("  instrument %d %d %02X" % (i & 0x1F, i >> 5, m.byte(k + 1)))
            k += 2
        elif b == 0x9E or b == 0x9C:
            flush()
            out.append("  tempo " + tempo_text(m, m.byte(k)) if b == 0x9E else "  transpose " + transpose_text(m.byte(k)))
            k += 1
        elif b == 0xFF:
            line.append(")")
            flush()
        elif b >= 0xC0:
            flush()
            line.append("%dx(" % (b & 0x3F))
        elif b & 0xB0 == 0xB0:
            if len(line) > 12:
                flush()
            line.append(LENGTHS[b & 15])
        else:
            line.append(note_text(b, drums))
    flush()
    if not ended:
        out.append("  goes_on_with %04X" % end if end in mu.patterns else "  no_end")
    return out


def list_lines(mu, a, end):
    m, out, k = mu.m, [], a
    while k < end:
        w = m.word(k)
        k += 2
        if w >> 8 == 0:
            out.append("  over" if w == 0 else "  over %d" % w)
        elif w >> 8 == 0xFF:
            t = m.word(k)
            k += 2
            home = next((l for l, e in mu.lists.items() if l <= t < e and not (t - l) & 1), None)
            if home is None:
                raise Mistake("list %04X goes on at %04X" % (a, t))
            out.append("  again %04X %d" % (home, (t - home) // 2))
        else:
            out.append("  play %04X" % w)
    if out[-1].startswith("  play") and end in mu.lists:
        out.append("  goes_on_with %04X" % end)
    return out


def file_name(p, n):
    return "music/%s_%02X.txt" % (p.name, n)


def song_lines(mu, n):
    m, h = mu.m, mu.m.header(n)
    out = ["tempo %s" % tempo_text(m, m.byte(h + 1)), "transpose %s" % transpose_text(m.byte(h))]
    for v, voice in enumerate(VOICES):
        a = m.word(h + 2 + 2 * v)
        out.append("%s %s" % (voice, "silent" if a >> 8 == 0xFF else "melodies" if a == 0x76C else "%04X" % a))
    if n == SONG_OF_MELODIES and mu.p.bank == 28:
        out += ["", "# what stands in front of the melodies, then the eight of them, each played once it is known",
                "melodies " + " ".join("%04X" % a for a in mu.melodies)]
    return out


def unpack(img, folder):
    for p in PLAYERS:
        mu = Music(img, p)
        same = {}
        for n in p.numbers:
            same.setdefault(mu.m.header(n), []).append(n)
        for n in p.numbers:
            title = ", the melodies found so far" if n == 1 and p.bank == 28 else ""
            out = [HEAD % (n, title, ", ".join(map(str, sorted(tempos(mu.m)))), p.curves, MOST_BYTES), "\n", "\n".join(song_lines(mu, n)), "\n"]
            for a, end in sorted([(a, e) for a, e in list(mu.lists.items()) + list(mu.patterns.items()) if mu.first[a] == n]):
                if a in mu.lists:
                    out.append("\n== list %04X\n%s\n" % (a, "\n".join(list_lines(mu, a, end))))
                else:
                    out.append("\n== pattern %04X\n%s\n" % (a, "\n".join(pattern_lines(mu, a, end))))
            write(folder, file_name(p, n), "".join(out))


# ---- back into the ROM ----
def assemble_pattern(m, lines, close, drums):
    """close: give it an end if it has none; drums: what plays it, None = nothing"""
    out, ended, inside = bytearray(), True, False
    for line, where in lines:
        f = line.split()
        try:
            if line == "no_end":
                ended = close
            elif f[0] == "goes_on_with":
                ended = False
                if len(f) != 2 or line is not lines[-1][0]:
                    raise Mistake("%s: goes_on_with PATTERN must be the last line of a pattern" % where)
            elif f[0] == "instrument":
                a, b, c = int(f[1]), int(f[2]), int(f[3], 16)
                if len(f) != 4 or not 0 <= a <= 31 or not 0 <= b <= 7 or not 0 <= c <= 255:
                    raise ValueError
                out += bytes([0x9F, a | b << 5, c])
            elif f[0] in ("tempo", "transpose"):
                if len(f) != 2:
                    raise ValueError
                out += bytes([0x9E, tempo_byte(m, f[1])] if f[0] == "tempo" else [0x9C, transpose_byte(f[1])])
            else:
                for t in f:
                    r = re.match(r"^(\d+)x\($", t)
                    if r:
                        if not 1 <= int(r[1]) <= 62:
                            raise Mistake("%s: %s can repeat 1 to 62 times" % (where, t))
                        out.append(0xC0 + int(r[1]))
                    elif t == ")":
                        out.append(0xFF)
                    elif t in LENGTHS:
                        out.append(0xB0 + LENGTHS.index(t))
                    else:
                        n = note_byte(t)
                        if n is None:
                            raise Mistake("%s: %r is no note, length or drum" % (where, t))
                        if drums is not None and t != "-" and t[0] != "x" and drums != (t[0] == "d"):
                            raise Mistake("%s: %s in a pattern for %s" % (where, t, "the drums" if drums else "tones"))
                        out.append(n)
        except (ValueError, IndexError):
            raise Mistake("%s: cannot read %r" % (where, line))
        except Mistake as e:
            raise e if str(e).startswith("music/") else Mistake("%s: %s" % (where, e))
    if ended:
        out.append(0)
    return bytes(out)


def tempo_byte(m, t):
    if re.match(r"^x[0-9A-F]{2}$", t):
        return int(t[1:], 16)
    known = tempos(m)
    if int(t) not in known:
        raise Mistake("the tempo can be %s, not %s" % (", ".join(map(str, sorted(known))), t))
    return known[int(t)]


def pack(img, folder):
    for p in PLAYERS:
        pack_player(img, folder, Music(img, p))


def pack_player(img, folder, old):
    p, m = old.p, old.m
    items, songs = {}, {}
    for n in p.numbers:
        name = file_name(p, n)
        current = songs[n] = {}
        for number, line in enumerate(read_text(folder, name).split("\n"), 1):
            line = re.sub(r"(^|\s)# .*|^#.*", "", line).strip()
            if not line:
                continue
            where = "%s, line %d" % (name, number)
            r = re.match(r"^== (list|pattern) (\w+)$", line)
            if r:
                if r[2] in items:
                    raise Mistake("%s: %s is there twice" % (where, r[2]))
                current = items[r[2]] = (r[1], [], where)
            elif isinstance(current, dict):
                f = line.split()
                if len(f) < 2 or f[0] not in ["tempo", "transpose", "melodies"] + VOICES:
                    raise Mistake("%s: cannot read %r" % (where, line))
                current[f[0]] = f[1:], where
            else:
                current[1].append((line, where))

    where_is = {}

    def address(name, where, kind):
        if name not in items or items[name][0] != kind:
            raise Mistake("%s: there is no %s %s" % (where, kind, name))
        return where_is.get(name, 0)

    # what plays the patterns
    player_of = {}
    for song in songs.values():
        for voice in VOICES:
            for line, _ in items.get(song.get(voice, [["silent"]])[0][0], ("", [], ""))[1]:
                if line.startswith("play ") and len(line.split()) == 2:
                    player_of.setdefault(line.split()[1], voice == "drums")

    # Some lists and patterns have no end, because another voice ends the song before. As soon as anything is
    # different they get one.
    close = False

    def content(name):
        kind, lines, where = items[name]
        if kind == "pattern":
            d = assemble_pattern(m, lines, close, player_of.get(name))
            if len(d) > MOST_BYTES:
                raise Mistake("%s: the pattern has %d bytes, it can have %d. Make two of it." % (where, len(d), MOST_BYTES))
            return d
        out = b""
        for line, where in lines:
            f = line.split()
            try:
                if f[0] == "goes_on_with":
                    target = address(f[1], where, "list")
                    if line is not lines[-1][0]:
                        raise Mistake("%s: goes_on_with must be the last line of a list" % where)
                    if close:
                        out += b"\xFF\xFF" + target.to_bytes(2, "little")
                elif f[0] == "over":
                    out += bytes([int(f[1]) if len(f) > 1 else 0, 0])
                elif f[0] == "play":
                    out += address(f[1], where, "pattern").to_bytes(2, "little")
                elif f[0] == "again":
                    if not 0 <= int(f[2]) < len(items[f[1]][1] if f[1] in items else []):
                        raise Mistake("%s: list %s has no entry %s" % (where, f[1], f[2]))
                    out += b"\xFF\xFF" + (address(f[1], where, "list") + 2 * int(f[2])).to_bytes(2, "little")
                else:
                    raise ValueError
            except (ValueError, IndexError, OverflowError):
                raise Mistake("%s: cannot read %r" % (where, line))
        if close and lines and lines[-1][0].split()[0] == "play":
            out += b"\0\0"
        if len(out) > 254:
            raise Mistake("%s: the list is too long, it can have 126 patterns" % where)
        return out

    # patterns that go on with another one stay in front of it
    follower = {}
    for name, (kind, lines, where) in items.items():
        if kind == "pattern" and lines and lines[-1][0].startswith("goes_on_with"):
            other = lines[-1][0].split()[1]
            address(other, lines[-1][1], "pattern")
            if other in follower.values() or other == name:
                raise Mistake("%s: only one pattern can go on with %s" % (lines[-1][1], other))
            follower[name] = other
    blocks = []
    for name in items:
        if name not in follower.values():
            block = [name]
            while block[-1] in follower:
                block.append(follower[block[-1]])
            blocks.append(block)
    if sum(map(len, blocks)) != len(items):
        raise Mistake("music: patterns go on with each other in a circle")

    was = {"%04X" % a: (a, e - a) for a, e in list(old.lists.items()) + list(old.patterns.items())}
    where_is.update((name, a) for name, (a, _) in was.items())
    close = set(items) != set(was) or any(content(name) != m.read(*was[name]) for name in items)
    where_is.clear()
    unknown = "%04X" % MELODY_UNKNOWN if p.bank == 28 else None         # src/music.c has its address
    if unknown and (unknown not in items or len(content(unknown)) > was[unknown][1]):
        raise Mistake("music: the pattern %s (for a melody that is not known yet) must stay and cannot get longer" % unknown)
    sizes, rooms, parts = {}, {k: v for k, v in was.items() if k != unknown}, {}
    for block in blocks:
        n = [len(content(name)) for name in block]
        if sum(n) > MOST_BYTES and len(block) > 1:
            raise Mistake("%s: %s have %d bytes together, they can have %d" % (items[block[0]][2], " and ".join(block), sum(n), MOST_BYTES))
        if all(x in was for x in block) and all(sum(was[x]) == was[y][0] for x, y in zip(block, block[1:])):
            rooms[block[0]] = was[block[0]][0], sum(was[x][1] for x in block)
            for x in block[1:]:
                del rooms[x]
        sizes[block[0]], parts[block[0]] = sum(n), (block, n)
    if unknown:
        del sizes[unknown], rooms[unknown]
    at = arrange(sizes, rooms, [old.free()])
    if isinstance(at, int):
        raise Mistake("music: no room, the songs of %s_*.txt are %d bytes too long together" % (p.name, at))
    if unknown:
        at[unknown] = MELODY_UNKNOWN
    for first, a in at.items():
        for name, n in zip(*parts[first]):
            where_is[name] = a
            a += n
    for name in items:
        m.put(where_is[name], content(name))

    for n, song in songs.items():
        h, name = m.header(n), file_name(p, n)
        for key in ["tempo", "transpose"] + VOICES:
            if key not in song:
                raise Mistake("%s: %s is missing" % (name, key))
        try:
            m.put(h, bytes([transpose_byte(song["transpose"][0][0]), tempo_byte(m, song["tempo"][0][0])]))
        except ValueError:
            raise Mistake("%s: cannot read tempo or transpose" % name)
        except Mistake as e:
            raise Mistake("%s: %s" % (name, e))
        for v, voice in enumerate(VOICES):
            (t, *_), where = song[voice]
            if t != "silent" or m.byte(h + 3 + 2 * v) != 0xFF:
                a = 0xFFFF if t == "silent" else 0x76C if t == "melodies" else address(t, where, "list")
                m.put(h + 2 + 2 * v, a.to_bytes(2, "little"))
        if "melodies" in song:
            names, where = song["melodies"]
            if len(names) != 9:
                raise Mistake("%s: there must be 9 patterns" % where)
            at = [address(x, where, "pattern").to_bytes(2, "little") for x in names]
            m.put(MELODY_LIST, at[0])
            m.put(MELODY_PARTS, b"".join(at[1:]))


def check(img):
    return 0
