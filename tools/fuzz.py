"""Compare the C functions with the original in made-up situations (runtime/fuzz.c).

  python tools/fuzz.py [--rounds 300] [--seed 1] [--exe build/cmake/maternal.exe]

Starts the game at several places of the map, all at once. Exit code 1 on a mismatch.
"""
import argparse
import concurrent.futures
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from regress import print_stats, verify_stats  # noqa: E402

PLACES = ["5880 73C0", "0AC0 2940", "2740 7C80", "2F40 6480", "C140 A0C0", "D780 F980", "5240 3A80",
          "6E80 EFC0", "E940 5E80", "C340 9DC0", "3680 8E00", "B240 7040", "A440 F140", "CB40 2580"]
STRONG = ["7408=01020304", "7443=E703E703", "7454=E703E703", "7494=E703E703", "74D4=E703E703", "7514=E703E703"]


def run(i, place, a, tmp):
    sram = os.path.join(tmp, "%d.srm" % i)
    sets = [w for s in STRONG for w in ("--set", s)]
    subprocess.run([sys.executable, os.path.join(ROOT, "tools", "warp.py"), sram, *place.split(), *sets], check=True, stdout=subprocess.DEVNULL)
    return subprocess.run([a.exe, "--headless", "--verify", "--replay", os.path.join(ROOT, "tests", "replays", "teleport.txt"),
                           "--frames", "740", "--sram", sram, "--fuzz", "680", str(a.rounds), str(a.seed * 100 + i), "-v",
                           *(["--fuzz-only", a.only] if a.only else [])],
                          capture_output=True, text=True, timeout=280)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "cmake", "maternal.exe"))
    ap.add_argument("--rounds", type=int, default=300)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", help="address of one function, e.g. DE99")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    a = ap.parse_args()
    a.exe = os.path.abspath(a.exe)
    total, bad = {}, 0
    with tempfile.TemporaryDirectory() as tmp, concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for place, p in zip(PLACES, pool.map(lambda t: run(t[0], t[1], a, tmp), enumerate(PLACES))):
            stats = {}
            errs = verify_stats(p.stderr, stats)
            ran = a.only or stats.get("f_30_F1A4", [0])[0] >= a.rounds      # called by nothing else
            for f, t in stats.items():
                total[f] = [x + y for x, y in zip(total.get(f, [0, 0, 0]), t)]
            if p.returncode or errs or not ran:
                bad += 1
                print(place, "rc", p.returncode, "" if ran else "did not reach the comparison")
                print(*errs, sep="\n")
    print_stats(total)
    print("FAILED at %d places" % bad if bad else "all passed")
    return bad > 0


if __name__ == "__main__":
    sys.exit(main())
