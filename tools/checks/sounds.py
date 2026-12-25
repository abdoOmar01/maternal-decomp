"""Every song and sound effect, C against original, every register write: sounds.py [FRAMES] [SEED] [only runs that begin with this]

The driver runs alone behind the title screen. Each run asks for songs and effects
at random times: first every one by itself, then several together. The ending has its
own bank of songs, chosen by $07."""
import os, random, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

E, O = os.path.abspath(os.environ.get("EXE", "build/cmake/maternal.exe")), "build/checks"
BEGIN = 200
EFFECTS = {0x7F0: 10, 0x7F1: 18, 0x7F3: 4, 0x7F4: 3}
SONGS = list(range(1, 0x33)) + [0x3F, 0xFF]
ENDING_SONGS = [1, 0x25, 0x33, 0x3F]


def poke(at, address, value, until=None):
    return ["--poke", "%X=%02X@%d-%d" % (address, value, at, at if until is None else until)]


def run(job):
    name, pokes, frames = job
    p = subprocess.run([E, "--headless", "--verify", "--frames", str(BEGIN + frames), "--sram", "%s/sound_%s.srm" % (O, name)] + pokes,
                       capture_output=True, text=True)
    bad = [l for l in p.stderr.splitlines() if "MISMATCH" in l]
    done = [l for l in p.stderr.splitlines() if l.startswith(("verify f_27_8000", "verify f_28_8000"))]
    return name, p.returncode, bad, done


def main():
    frames, seed = int(sys.argv[1]) if len(sys.argv) > 1 else 6000, int(sys.argv[2]) if len(sys.argv) > 2 else 1
    os.makedirs(O, exist_ok=True)
    r = random.Random(seed)
    jobs = []
    for s in SONGS:                                             # to the end, or a good part of it
        jobs.append(("song_%02X" % s, poke(BEGIN, 0x7F5, s) + poke(BEGIN, 0x761E, r.randrange(256), 99999), frames))
    for s in ENDING_SONGS:
        jobs.append(("ending_%02X" % s, poke(BEGIN - 20, 7, 0x1B, 99999) + poke(BEGIN, 0x7F5, s), frames * 2))
    alone = [(a, n + 1) for a, count in EFFECTS.items() for n in range(count)]
    jobs.append(("alone", sum((poke(BEGIN + 300 * i, a, n) for i, (a, n) in enumerate(alone)), []), 300 * len(alone)))
    for k in range(24):
        pokes, at = poke(BEGIN, 0x7F5, r.choice(SONGS[:-2])), BEGIN
        while at < BEGIN + frames and len(pokes) < 440:
            at += r.choice((1, 3, 10, 30, 60, 150))
            if r.randrange(12):
                a = r.choice(list(EFFECTS))
                pokes += poke(at, a, r.randrange(EFFECTS[a]) + 1)
            elif r.randrange(4):
                pokes += poke(at, 0x7F5, r.choice(SONGS))
            else:
                pokes += poke(at, 0x7F7, r.choice((0, 0xFF)))
        jobs.append(("mixed_%d" % k, pokes, frames))
    if len(sys.argv) > 3:
        jobs = [j for j in jobs if j[0].startswith(sys.argv[3])]
    bad = 0
    with ThreadPoolExecutor(12) as pool:
        for name, code, wrong, done in pool.map(run, jobs):
            if wrong or code or not done:
                bad += 1
                print(name, "exit code", code, *(done + wrong[:2]), sep="\n   ")
    print("%d runs, %d different" % (len(jobs), bad))
    return bad > 0


if __name__ == "__main__":
    sys.exit(main())
