"""Whole battles in widescreen, C against original, every picture: widebattles.py [COUNT] [SEED]

A few may differ on purpose: after "...'s confusion went away!" the original forgets
who was hit (see who_was_hit in src/battle_actions.c)."""
import os, random, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from battlesave import BEGIN, E, O, replay

FRAMES = 6000


def play(job):
    n, group, seed = job
    r = random.Random(seed)
    parts = [(420, ".")]
    while sum(k for k, b in parts) < FRAMES:
        for i in range(r.randrange(4)):
            parts += [(4, r.choice("DDDRLU")), (4, ".")]
        parts += [(4, "A" if r.randrange(12) else "B"), (r.choice((8, 16, 40)), ".")]
    text = "%s/wb_%d.txt" % (O, n)
    replay(text, parts)
    logs = []
    for m in "co":
        sram, log = "%s/wb_%d%s.srm" % (O, n, m), "%s/wb_%d%s.log" % (O, n, m)
        shutil.copy(O + "/bs.srm", sram)
        p = subprocess.run([E, "--headless", "--smooth", "--width", "428", "--log-shown", "--replay", text, "--frames", str(BEGIN + FRAMES), "--ramlog", log,
                            "--poke", "48=%02X@%d-%d" % (group, BEGIN, BEGIN + 1), "--sram", sram] + ["--original"] * (m == "o"), capture_output=True, text=True)
        if p.returncode:
            return n, group, "rc %d %s" % (p.returncode, p.stderr[-300:])
        logs.append([l.split()[3] for l in open(log)])
    seen = set(logs[1])
    other = [i for i, (a, b) in enumerate(zip(*logs)) if a != b]
    new = [i for i, a in enumerate(logs[0]) if a not in seen]
    return n, group, "%d at another time, first %d; %d never in the original, first %d" % (len(other), other[0], len(new), new[0] if new else 0) if other else ""


def main():
    count, seed = int(sys.argv[1]) if len(sys.argv) > 1 else 48, int(sys.argv[2]) if len(sys.argv) > 2 else 1
    os.makedirs(O, exist_ok=True)
    subprocess.run([sys.executable, "tools/warp.py", O + "/bs.srm", "5880", "73C0", "--set", "7408=01020300", "--set", "7443=E703E703",
                    "--set", "7454=E703E703", "--set", "7470=FFFFFFFFFFFFFF", "--set", "7483=E703E703", "--set", "7494=E703E703", "--set", "74B0=FFFFFFFFFFFFFF",
                    "--set", "74C3=E703E703", "--set", "7460=0D681A2045670711", "--set", "761C=80"], check=True, stdout=subprocess.DEVNULL)
    r = random.Random(seed)
    jobs = [(n, r.randrange(1, 0xA3), r.randrange(1 << 30)) for n in range(count)]
    bad = 0
    with ThreadPoolExecutor(12) as pool:
        for n, group, text in pool.map(play, jobs):
            if text:
                bad += 1
                print("battle %d, enemies %02X: %s" % (n, group, text))
    print("%d battles of %d frames, %d different" % (count, FRAMES, bad))
    return bad > 0


if __name__ == "__main__":
    sys.exit(main())
