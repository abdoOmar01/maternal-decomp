"""Do people and things stay in the picture when a window opens or closes?

  python tools/checks/windows.py [--count N] [--width 384] [--exe FILE] [--only N]

Stands next to people and things all over the map, opens windows and closes them
again. Nothing moves meanwhile, so each pixel must look as it did before or after,
or as the window does. One that shows bare ground instead is counted; a second run
without sprites tells what that looks like.
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys

sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")]
from PIL import Image, ImageChops  # noqa: E402
from objects import DOORS, objects  # noqa: E402
from rom import ROOT, Rom  # noqa: E402
from sweep import BOOT, STRONG  # noqa: E402

FIRST = 700
CLOSE = 45      # frames that closing takes at most


def press(key, wait=75):
    return ["4 " + key, "%d ." % wait]


KEYS = {
    "command": press("A") + press("B"),
    "talk": press("A") + press("A") + press("A") + press("B") * 3,
    "check": press("A") + press("R") + press("A") + press("A") + press("B") * 3,
    "goods": press("A") + press("D") + press("A") + press("A") + press("B") * 4,
    "state": press("S") + press("B") * 2,
}


def differ(a, b):
    d = ImageChops.difference(a, b).split()
    return ImageChops.lighter(ImageChops.lighter(*d[:2]), d[2]).point(lambda v: 255 * (v > 0))


def wrong(frame, refs, ground):
    """pixels of `frame` that show the ground, but do not in any of the pictures `refs`"""
    out = ImageChops.invert(differ(frame, ground))
    for r in refs:
        out = ImageChops.darker(out, differ(frame, r))
    return out.histogram()[255], out.getbbox()


def one(args, d, i, job):
    name, x, y = job
    base = os.path.join(d, "w%03d" % i)
    shots = base + "_shots"
    os.makedirs(shots)
    os.makedirs(shots + "/bare")
    keys = BOOT + ["85 .", "6 U", "40 ."] + KEYS[name] + ["60 ."]
    frames = sum(int(k.split()[0]) for k in keys)
    with open(base + ".txt", "w") as f:
        f.write("\n".join(keys) + "\n")
    warp = [sys.executable, os.path.join(ROOT, "tools", "warp.py"), base + ".srm", "%04X" % x, "%04X" % y]
    for s in STRONG + ["7450=63", "7419=FF", "7460=0102030405404142"]:
        warp += ["--set", s]
    subprocess.run(warp, check=True)
    cmd = [args.exe, "--headless", "--smooth", "--width", str(args.width), "--frames", str(frames), "--replay", base + ".txt",
           "--sram", base + ".srm", "--shots-from", str(FIRST)] + args.extra.split() + ["--shots"]
    shutil.copy(base + ".srm", base + "_bare.srm")
    subprocess.run([base + "_bare.srm" if c == base + ".srm" else c for c in cmd] + [shots + "/bare", "4", "--no-sprites"],
                   capture_output=True)
    p = subprocess.run(cmd + [shots, "1", "--wide-check"], capture_output=True, text=True)
    if p.returncode:
        return job, None, p.stderr[-300:]
    window = {}         # frame -> a window is open; only frames on the map
    for l in p.stderr.splitlines():
        m = re.match(r"wide-check frame (\d+): .* window (\d)", l)
        if m:
            window[int(m[1])] = m[2] == "1"
    cache = {}

    def picture(n):
        if n not in cache:
            with Image.open(os.path.join(shots, "frame%06d.bmp" % n)) as im:
                cache[n] = im.convert("RGB")
        return cache[n]

    spans, start = [], None
    for f in range(FIRST + 5, frames):
        if window.get(f) and start is None:
            start = f
        if start and not window.get(f):
            if f in window and all(k in window for k in range(start - 5, f + 8)) and f + 8 <= frames and f - start > 2 * CLOSE + 5:
                spans.append((start, f))
            start = None
    found = []
    for a, b in spans:
        with Image.open(os.path.join(shots, "bare", "frame%06d.bmp" % ((a - 2) // 4 * 4))) as im:
            ground = im.convert("RGB")
        sides = [picture(a - 2), picture(a)] + [picture(b + k) for k in (5, 6, 7)]
        opened, last = [picture(a + CLOSE + k) for k in range(0, 5, 2)], [picture(b - CLOSE - k) for k in range(0, 15, 3)]
        for kind, r, refs in (("opening", range(a + 1, a + CLOSE), opened), ("closing", range(b - CLOSE, b + 3), last)):
            bad = [(f, *wrong(picture(f), sides + refs, ground)) for f in r]
            bad = [t for t in bad if t[1]]
            if bad:
                found.append((kind, len(bad), max(t[1] for t in bad), bad[0]))
    if args.only is None:
        shutil.rmtree(shots)
    return job, len(spans), found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "cmake", "maternal.exe"))
    ap.add_argument("--count", type=int, default=60)
    ap.add_argument("--width", type=int, default=384)
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    ap.add_argument("--extra", default="", help="more options for the game, such as --original")
    ap.add_argument("--dir", default="windows", help="working folder below build/")
    ap.add_argument("--only", type=int, help="just this place, and keep its pictures (200 MB)")
    args = ap.parse_args()
    d = os.path.join(ROOT, "build", args.dir)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    # one block below people and things
    places = sorted({(o.x, o.y + 0x40 & 0xFFFF) for o in objects(Rom()) if o.type not in DOORS and o.type >= 0x10})
    names = list(KEYS)
    first = args.only or 0
    jobs = [(names[k % len(names)], *places[k * len(places) // args.count]) for k in range(args.count)]
    if args.only is not None:
        jobs = jobs[first:first + 1]
    windows = bad = 0
    kinds = {"opening": 0, "closing": 0}
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for i, (job, n, found) in enumerate(pool.map(lambda j: one(args, d, *j), enumerate(jobs, first)), first):
            if n is None:
                print("w%03d crashed: %s" % (i, found))
                bad += 1
                continue
            windows += n
            bad += bool(found)
            for k in found:
                kinds[k[0]] += 1
            if found and bad <= 12:
                print("w%03d %s at %04X,%04X:" % (i, *job),
                      "; ".join("%s: %d frames, up to %d pixels, first %s" % k for k in found))
    print("%d places, windows closed %d times, %d places with missing pixels, %s" % (len(jobs), windows, bad, kinds))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
