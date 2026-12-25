"""Warp all over the map, play randomly, and compare recompiled code with the interpreter.

  python tools/sweep.py [--count 120] [--seed 1] [--frames 4000] [--coverage] [--shots]

Start points are door destinations taken from the ROM's object tables, spread
evenly over them. Runs in parallel, one process per core.
"""
import argparse
import concurrent.futures
import os
import random
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from objects import DOORS, door_target, objects  # noqa: E402
from regress import first_diff, print_stats, verify_stats  # noqa: E402
from rom import ROOT, Rom  # noqa: E402

BOOT = ["100 .", "5 S", "130 .", "5 S", "130 .", "5 S", "130 .", "5 A", "120 ."]   # credits, title, Continue
STRONG = ["7408=01020304", "7443=E703E703", "7447=00020002", "7454=E703E703",   # party, HP/PP, offense/defense
          "7483=E703E703", "7494=E703E703", "74C3=E703E703", "74D4=E703E703", "7503=E703E703", "7514=E703E703"]


def targets(rom):
    seen = {}
    for o in objects(rom):
        if o.type in DOORS:
            seen.setdefault(door_target(o), o.area)
    return sorted(seen)


def replay(rng, frames):
    out, t = list(BOOT), 630
    while t < frames:
        r = rng.random()
        if r < .25:
            out += ["4 A", "%d ." % rng.randint(8, 30)]
            t += 22
        elif r < .31:
            out += ["4 B", "10 ."]
            t += 14
        elif r < .33:
            out += ["4 " + rng.choice("Ss"), "12 ."]
            t += 16
        else:
            n = rng.randint(8, 90)
            out.append("%d %s" % (n, rng.choice(["U", "D", "L", "R", "U", "D", "L", "R", "UL", "UR", "DL", "DR"])))
            t += n
    return "\n".join(out) + "\n"


def one(args, d, i, pos):
    base = os.path.join(d, "w%03d" % i)
    with open(base + ".txt", "w") as f:
        f.write(replay(random.Random(args.seed * 1000 + i), args.frames))
    warp = [sys.executable, os.path.join(ROOT, "tools", "warp.py"), base + ".srm", "%04X" % pos[0], "%04X" % pos[1]]
    for s in STRONG:
        warp += ["--set", s]
    subprocess.run(warp, check=True)
    errs, stats = [], {}
    for mode in ("rec", "int"):
        # each run gets its own copy: the exe writes the battery save back
        sram = "%s.%s.srm" % (base, mode)
        with open(base + ".srm", "rb") as a, open(sram, "wb") as b:
            b.write(a.read())
        cmd = [args.exe, "--headless", "--frames", str(args.frames), "--replay", base + ".txt", "--sram", sram,
               "--ramlog", "%s.%s.log" % (base, mode), "-v"] + args.extra.split()
        if mode == "rec":
            cmd += ["--verify", "--scramble", "--verify-waits", "300"] if args.verify else ["--original"]
        if mode == "int":
            cmd += ["--interp"] + (["--coverage", base + ".cov"] if args.coverage else [])
        elif args.shots:
            cmd += ["--shot", str(args.shot_at), base + ".bmp"]
        p = subprocess.run(cmd, capture_output=True, text=True)
        if mode == "rec" and args.verify:
            errs += verify_stats(p.stderr, stats)
        elif p.returncode:
            errs.append("%s rc=%d %s" % (mode, p.returncode, p.stderr[-400:]))
        if mode == "rec":
            falls = [l.split()[1] for l in p.stderr.splitlines() if l.startswith("  fallback")]
    if not errs:
        diff = first_diff(base + ".rec.log", base + ".int.log", args.verify)
        if diff:
            errs.append("DIVERGED " + diff)
    return i, pos, errs, falls, stats


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "cmake", "maternal.exe"))
    ap.add_argument("--count", type=int, default=120)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--frames", type=int, default=3000)
    ap.add_argument("--coverage", action="store_true")
    ap.add_argument("--verify", action="store_true", help="compare the C functions in src/ too")
    ap.add_argument("--shots", action="store_true")
    ap.add_argument("--shot-at", type=int, default=628)
    ap.add_argument("--extra", default="", help="more options for both runs")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    args = ap.parse_args()
    d = os.path.join(ROOT, "build", "sweep")
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        os.remove(os.path.join(d, f))
    t = targets(Rom())
    step = len(t) / args.count
    picks = [t[int((k + (args.seed * 0.37) % 1) * step) % len(t)] for k in range(args.count)]
    bad, falls, total = 0, {}, {}
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for i, pos, errs, fb, st in pool.map(lambda x: one(args, d, *x), enumerate(picks)):
            for f, t in st.items():
                total[f] = [a + b for a, b in zip(total.get(f, (0, 0, 0)), t)]
            for f in fb:
                falls[f] = falls.get(f, 0) + 1
            if errs:
                bad += 1
                print("w%03d at %04X,%04X:" % (i, *pos), *errs)
    print("%d runs, %d frames each, %d failed" % (args.count, args.frames, bad))
    if args.verify:
        print_stats(total)
    print("interpreter fallbacks:", dict(sorted(falls.items(), key=lambda kv: -kv[1])[:40]))
    if args.coverage:
        path = os.path.join(ROOT, "tests", "coverage.txt")
        lines = set(open(path).read().splitlines()) if os.path.exists(path) else set()
        n = len(lines)
        for f in os.listdir(d):
            if f.endswith(".cov"):
                lines |= set(open(os.path.join(d, f)).read().splitlines())
        with open(path, "w", newline="\n") as f:
            f.write("\n".join(sorted(lines, key=lambda l: (int(l.split()[1]), l.split()[2], l.split()[0]))) + "\n")
        print("coverage: %d lines, %d new" % (len(lines), len(lines) - n))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
