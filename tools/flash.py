"""Look for characters that flash up: walk through every door of the map in
widescreen and check each frame's list of drawn characters (--sprite-log).

  python tools/flash.py [--count N] [--width 384] [--jobs N] [-v]

Reported:
  stale     drawn although it belongs to another area than the one shown
  no owner  no object of the game stands behind it
  late      a room is shown empty before its characters arrive
  blink     drawn for fewer than 6 frames, starting and ending inside the picture
"""
import argparse
import collections
import concurrent.futures
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from objects import DOORS, objects  # noqa: E402
from rom import ROOT, Rom  # noqa: E402
from sweep import BOOT, STRONG  # noqa: E402

STEP = {0: (0, -1, "U", "D"), 2: (1, 0, "R", "L"), 4: (0, 1, "D", "U"), 6: (-1, 0, "L", "R")}
START, FRAMES = 760, 1500


def replay(door):
    fwd, back = STEP[door.dir][2:]
    return BOOT + ["100 .", "70 " + fwd, "180 .", "70 " + back, "180 .", "70 " + fwd]


def late(path):
    """frames in which a new room is visible but empty, right before characters appear"""
    empty = 0
    for l in open(path):
        w = l.split()
        if int(w[0]) < START:
            continue
        lit, chars = int(w[4]), len(w) > 5
        if chars:
            if 0 < empty < 60:
                yield int(w[0]) - empty, empty
            empty = 0
        else:
            empty = empty + 1 if lit else 0


def read_log(path):
    for l in open(path):
        w = l.split()
        yield int(w[0]), int(w[1]), int(w[2]), w[3], [
            (int(e), own, area, int(x), int(y), int(px))
            for e, own, area, x, y, _, px in (s.split(":") for s in w[5:])]


def check(path, width):
    """-> list of (kind, frame, text), number of room changes"""
    margin, out, rooms, last = (width - 256) // 2, [], 0, None
    out += [("late", f, "%d frames empty" % n) for f, n in late(path)]
    runs = {}       # owner -> [first frame, last frame, first x, last x, last y]
    done, held = [], {}
    for f, wx, wy, area, sprites in read_log(path):
        if f < START:
            continue
        if last and (abs(wx - last[0]) > 64 or abs(wy - last[1]) > 64):
            rooms += 1
        last = wx, wy
        before, held = held, {}
        for e, own, a, x, y, px in sprites:
            # someone who leaves the party stays in view until the next redraw
            if own == "0000" and before.get(e, ("",))[1:] == (x, y):
                own, a = before[e][0], "FF"
            held[e] = own, x, y
            if a == "FF":       # companions come and go behind the leader
                continue
            if own == "0000":
                out.append(("no owner", f, "entry %d at %d,%d (%d pixels)" % (e, x, y, px)))
            elif a not in (area, "FF"):     # FF: the party
                out.append(("stale", f, "%s of area %s in %s at %d,%d (%d pixels)" % (own, a, area, x, y, px)))
            r = runs.get(own)
            if r and r[1] == f - 1:
                r[1:2], r[3:] = [f], [x, y]
            else:
                if r:
                    done.append((own, r))
                runs[own] = [f, f, x, x, y]
    done += [(o, r) for o, r in runs.items() if r[1] < FRAMES]
    inside = lambda x: -margin + 8 < x < 256 + margin - 24
    for own, r in done:
        if START < r[0] and r[1] - r[0] < 6 and inside(r[2]) and inside(r[3]):
            out.append(("blink", r[0], "%s for %d frames at %d,%d" % (own, r[1] - r[0] + 1, r[3], r[4])))
    return out, rooms


def one(args, d, i, door):
    base = os.path.join(d, "f%03d" % i)
    with open(base + ".txt", "w") as f:
        f.write("\n".join(replay(door)) + "\n")
    dx, dy = STEP[door.dir][:2]
    warp = [sys.executable, os.path.join(ROOT, "tools", "warp.py"), base + ".srm",
            "%04X" % (door.x - dx * 0x80 & 0xFFFF), "%04X" % (door.y - dy * 0x80 & 0xFFFF)]
    for s in STRONG:
        warp += ["--set", s]
    subprocess.run(warp, check=True)
    p = subprocess.run([args.exe, "--headless", "--frames", str(FRAMES), "--width", str(args.width), "--replay", base + ".txt",
                        "--sram", base + ".srm", "--sprite-log", base + ".log", "--smooth"] + args.extra.split(), capture_output=True, text=True)
    if p.returncode:
        return door, [("crash", 0, p.stderr[-300:])], 0
    return (door, *check(base + ".log", args.width))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "cmake", "maternal.exe"))
    ap.add_argument("--count", type=int, default=0, help="only this many doors, spread over the map")
    ap.add_argument("--width", type=int, default=384)
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument("--extra", default="", help="more options for the game, such as --original")
    ap.add_argument("--dir", default="flash", help="working folder below build/")
    ap.add_argument("-v", action="store_true")
    args = ap.parse_args()
    d = os.path.join(ROOT, "build", args.dir)
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        os.remove(os.path.join(d, f))
    doors = [o for o in objects(Rom()) if o.type in DOORS and o.dir in STEP]
    if args.count and args.count < len(doors):
        doors = [doors[k * len(doors) // args.count] for k in range(args.count)]
    kinds, bad, rooms = collections.Counter(), 0, 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for i, (door, found, n) in enumerate(pool.map(lambda x: one(args, d, *x), enumerate(doors))):
            rooms += n
            bad += bool(found)
            seen = collections.Counter(k for k, _, _ in found)
            kinds.update(seen)
            if found and (args.v or bad <= 12):
                first = {k: next(x for x in found if x[0] == k) for k in seen}
                print("f%03d door %04X,%04X:" % (i, door.x, door.y),
                      "; ".join("%d x %s, first in frame %d: %s" % (seen[k], *v) for k, v in first.items()))
    print("%d doors walked, %d room changes, %d walks with flashes %s" % (len(doors), rooms, bad, dict(kinds)))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
