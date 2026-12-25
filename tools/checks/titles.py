"""Title screen, save slots and names with random buttons: titles.py [COUNT] [SEED]

--verify runs every part from the same moment as C and as original and compares all
pictures, sounds and memory."""
import collections, os, random, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.chdir(ROOT)
O, E = "build/checks", os.path.abspath(os.environ.get("EXE", "build/cmake/maternal.exe"))
FRAMES = 7000
ONLY = "f_20_9400 f_20_9D60 f_20_94D7 f_20_9A4D f_20_9B7D f_20_9C1C f_20_9D0A f_25_A28B"


def buttons(r):
    parts, n = [(1500, "."), (5, "S"), (60, ".")], 1565
    letters = r.choice((1, 1, 2, 4, 12))
    while n < FRAMES:
        step = []
        for i in range(r.randrange(letters + 1)):
            for k in range(r.randrange(4)):
                step += [(4, r.choice("UDLR")), (r.choice((4, 8)), ".")]
            step += [(4, "B" if not r.randrange(9) else "A"), (r.choice((6, 12, 40)), ".")]
        step += [(4, "SSSSSSBA"[r.randrange(8)]), (r.choice((60, 90, 130)), ".")]
        parts += step
        n += sum(k for k, b in step)
    return parts


def play(job):
    n, seed, sram = job
    text, save = ("%s/ti_%d.%s" % (O, n, e) for e in ("txt", "srm"))
    open(text, "w").write("\n".join("%d %s" % p for p in buttons(random.Random(seed))) + "\n")
    if sram:
        shutil.copy(sram, save)
    elif os.path.exists(save):
        os.remove(save)
    p = subprocess.run([E, "--headless", "--verify", "--verify-waits", "100000", "--verify-only", ONLY, "--replay", text, "--frames", str(FRAMES), "--sram", save],
                       capture_output=True, text=True)
    return n, p.returncode, p.stderr


def main():
    count, seed = int(sys.argv[1]) if len(sys.argv) > 1 else 24, int(sys.argv[2]) if len(sys.argv) > 2 else 1
    os.makedirs(O, exist_ok=True)
    warp = [sys.executable, "tools/warp.py", O + "/ti_full.srm", "5880", "73C0", "--set", "7478=C1C2C3", "--set", "7450=17"]
    subprocess.run(warp, check=True, stdout=subprocess.DEVNULL)
    r, bad, compared = random.Random(seed), 0, collections.Counter()
    jobs = [(n, r.randrange(1 << 30), r.choice((None, O + "/ti_full.srm"))) for n in range(count)]
    with ThreadPoolExecutor(12) as pool:
        for n, code, text in pool.map(play, jobs):
            for m in re.finditer(r"verify (f_2[05]_\w+): (\d+) checked, \d+ skipped, \d+ failed, (\d+) timed", text):
                compared[m[1]] += int(m[2]) + int(m[3])
            wrong = [l[:400] for l in text.splitlines() if "MISMATCH" in l]
            if wrong or code:
                bad += 1
                print("run %d, exit code %d:" % (n, code), *wrong[:4], sep="\n   ")
    print(", ".join("%s %d" % p for p in sorted(compared.items())))
    print("%d runs, %d different" % (count, bad))
    return bad > 0


if __name__ == "__main__":
    sys.exit(main())
