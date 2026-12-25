"""The last battle's scenes, the ending and the credits, and quick saves in them and
while a name is typed: ending.py

The last enemy is taken out of memory, so the battle is won at once."""
import os, shutil, subprocess, sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.chdir(ROOT)
O, E = "build/checks", os.path.abspath(os.environ.get("EXE", "build/cmake/maternal.exe"))
START, FRAMES = 3700, 26000             # the battle has begun; the credits are over
STATE = 0x2800                          # bytes of RAM and work RAM per frame


def write_replay(name, parts):
    with open(name, "w") as f:
        f.write("\n".join("%d %s" % p for p in parts) + "\n")


def into_battle():
    parts, n = [], 0
    for l in open("tests/replays/mash_a.txt"):
        f = l.split()
        if not f or l.startswith("#"):
            continue
        k = min(int(f[0]), 800 - n)
        parts.append((k, f[1]))
        n += k
        if n == 800:
            break
    write_replay(O + "/en.txt", parts + [(1300, ".")] + [(5, "A"), (25, ".")] * 120)
    values = "7408=01020304 7443=E703E703 7447=00020002 7454=E703E703 7483=E703E703 7494=E703E703 74C3=E703E703 74D4=E703E703 7503=E703E703 7514=E703E703"
    subprocess.run([sys.executable, "tools/warp.py", O + "/en.srm", "0AC0", "2940"] + sum((["--set", v] for v in values.split()), []),
                   check=True, stdout=subprocess.DEVNULL)


def run(name, *args, frames=FRAMES, log=True):
    save, out = "%s/en_%s.srm" % (O, name), "%s/en_%s.log" % (O, name)
    shutil.copy(O + "/en.srm", save)
    pokes = ["--poke", "48=A2@800-800"] + sum((["--poke", "%X=00@3200-6000" % (0x680 + 32 * i)] for i in range(4)), [])
    p = subprocess.run([E, "--headless", "--sram", save, "--frames", str(frames)] + (["--ramlog", out] if log else []) + list(args) + pokes,
                       capture_output=True, text=True)
    return p.returncode, [l.split()[3] for l in open(out)] if log and not p.returncode else p.stderr


def same_pictures(a, b, tolerate=0):
    """-> what is wrong, or "" if both show the same with a constant delay"""
    ca, cb = Counter(a), Counter(b)
    where = {h: i for i, h in enumerate(b) if cb[h] == 1}
    delays = {where[h] - i for i, h in enumerate(a) if ca[h] == 1 and h in where}
    if len(delays) != 1:
        return "delays %s" % sorted(delays)[:5]
    d = delays.pop()
    other = [i for i in range(max(0, -d), min(len(a), len(b) - d)) if a[i] != b[i + d]]
    return "%d other pictures, first %d" % (len(other), other[0]) if len(other) > tolerate else ""


def name_save():
    """a save while typing must happen at once and go on with the same letters"""
    typed = [(1500, "."), (5, "S"), (120, ".")] + [(4, "A"), (240, "."), (4, "A"), (30, "."), (4, "R"), (20, "."), (4, "A"), (30, ".")]
    at = sum(n for n, b in typed)
    write_replay(O + "/en_name.txt", typed + [(3000, ".")])
    state, dump = O + "/en_name.st", O + "/en_name.bin"
    for f in (state, dump, O + "/en_name.srm"):
        if os.path.exists(f):
            os.remove(f)
    first = subprocess.run([E, "--headless", "--smooth", "--replay", O + "/en_name.txt", "--frames", str(at + 60), "--sram", O + "/en_name.srm",
                            "--save-at", str(at), state], capture_output=True, text=True)
    if first.returncode or not os.path.exists(state):
        return "no save: " + first.stderr[-200:]
    # one more letter, then START, and the second name
    write_replay(O + "/en_name2.txt", [(at + 120, "."), (4, "A"), (30, "."), (4, "S"), (120, "."), (4, "A"), (60, ".")])
    p = subprocess.run([E, "--headless", "--smooth", "--load", state, "--replay", O + "/en_name2.txt", "--frames", str(at + 400), "--sram", O + "/en_name.srm",
                        "--ramdump", dump], capture_output=True, text=True)
    data = open(dump, "rb").read()
    names = [data[i + 0x800 + 0x1478:][:4] for i in range(0, len(data), STATE)]
    last = data[-STATE:]
    if p.returncode or names[-1][0] != 0xC1 or not names[-1][1]:
        return "the name was lost: %s %s" % (names[-1].hex(), p.stderr[-200:])
    return "" if last[0x5C] == 0xD0 else "it did not go on with the second name"


def main():
    os.makedirs(O, exist_ok=True)
    into_battle()
    play = ["--replay", O + "/en.txt", "--smooth"]
    wide = ["--width", "428", "--log-shown"]
    saves = [2500, 4300, 4900, 9000, 11700, 16500]
    parts = "f_27_8000 f_28_8000 f_26_A05D f_20_9779 f_20_9920 f_20_97D6"
    jobs = {"c": play, "o": play + ["--original"], "cw": play + wide, "ow": play + wide + ["--original"],
            "v": play + ["--verify", "--verify-waits", "60000", "--verify-only", parts]}
    for s in saves:
        jobs["s%d" % s] = play + ["--save-at", str(s), "%s/en_%d.st" % (O, s)]
    bad = []
    with ThreadPoolExecutor(10) as pool:
        futures = {n: pool.submit(run, n, *a, log=n != "v" and n[0] != "s", frames=int(n[1:]) + 400 if n[0] == "s" else FRAMES) for n, a in jobs.items()}
        name = pool.submit(name_save)
        done = {n: f.result() for n, f in futures.items()}
        loaded = {s: pool.submit(run, "l%d" % s, *(play if s < 3000 else ["--smooth"]), "--load", "%s/en_%d.st" % (O, s)) for s in saves}
        loaded = {s: f.result() for s, f in loaded.items()}
    def check(what, wrong):
        print("%-60s %s" % (what, wrong or "ok"))
        bad.extend([what] if wrong else [])
    check("every picture as in the original", same_pictures(done["c"][1][START:], done["o"][1][START:]))
    if done["cw"][1][-1] != done["ow"][1][-1]:
        check("the same end in widescreen", "different")
    end = lambda log: max(i for i in range(1, len(log)) if log[i] != log[i - 1])
    late = end(done["cw"][1]) - end(done["c"][1])
    check("widescreen takes as long", "" if abs(late) < 3 else "%d frames more" % late)
    code, text = done["v"]
    lines = [l for l in text.splitlines() if l.startswith("verify f_2") and l.split()[1].strip(":") in parts]
    check("sounds and parts, %s" % ", ".join("%s %d" % (l.split()[1][2:-1], int(l.split()[2]) + int(l.split()[8])) for l in lines),
          "\n".join([l[:300] for l in text.splitlines() if "MISMATCH" in l][:5]) or (code and "exit code %d" % code))
    for s in saves:
        code, log = loaded[s]
        # the scenes before the credits start again from their first picture
        # in the first one, overlapping characters may take turns in the other order: 3 pixels of some pictures
        check("quick save at %d" % s, same_pictures(log[4000 if s < 6000 else 0:], done["c"][1], 60 if s < 3000 else 0) if not code else "exit code %d %s" % (code, log[-200:]))
    check("quick save while typing a name", name.result())
    return len(bad) > 0


if __name__ == "__main__":
    sys.exit(main())
