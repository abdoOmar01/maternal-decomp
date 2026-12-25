"""Quick saves during a battle: battlesave.py

A save in the command menu must happen at once. After loading, the battle goes on
with the first member's command, with the same fighters, and can be finished."""
import os, shutil, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.chdir(ROOT)
O, E = "build/checks", os.path.abspath("build/cmake/maternal.exe")
SAVER = os.environ.get("SAVED_BY", E)    # another version of the program, for the save
BEGIN = 700                             # by then the saved game has started
STATE = 0x2800                          # bytes of RAM and work RAM per frame


def replay(name, parts):
    lines, n = [], 0
    for l in open("tests/replays/teleport.txt"):
        f = l.split()
        if not f or l.startswith("#") or n >= BEGIN:
            continue
        k = min(int(f[0]), BEGIN - n)
        n += k
        lines.append("%d %s" % (k, f[1]))
    open(name, "w").write("\n".join(lines + ["%d %s" % p for p in parts]) + "\n")


def run(name, buttons, frames, *args):
    replay("%s/bs_%s.txt" % (O, name), buttons)
    dump = "%s/bs_%s.bin" % (O, name)
    if os.path.exists(dump):
        os.remove(dump)
    p = subprocess.run([E if "--load" in args else SAVER, "--headless", "--smooth", "--replay", "%s/bs_%s.txt" % (O, name), "--frames", str(frames), "--ramdump", dump, *args],
                       capture_output=True, text=True)
    d = open(dump, "rb").read()
    return [d[i:i + STATE] for i in range(0, len(d), STATE)], p.stderr


def main():
    os.makedirs(O, exist_ok=True)
    subprocess.run([sys.executable, "tools/warp.py", O + "/bs.srm", "5880", "73C0", "--set", "7408=01020300", "--set", "7443=E703E703",
                    "--set", "7454=E703E703", "--set", "7483=E703E703", "--set", "7494=E703E703"], check=True, stdout=subprocess.DEVNULL)
    fight = ["--poke", "48=05@%d-%d" % (BEGIN, BEGIN + 1), "--sram"]
    attack = [(600, "."), (4, "A"), (40, "."), (4, "A"), (38, ".")]     # the first member attacks
    at = BEGIN + sum(n for n, b in attack)
    state = O + "/bs.st"
    bad = []

    def new(n):
        shutil.copy(O + "/bs.srm", "%s/bs_%s.srm" % (O, n))
        return "%s/bs_%s.srm" % (O, n)

    def check(what, ok):
        print("ok " if ok else "BAD", what)
        if not ok:
            bad.append(what)

    if os.path.exists(state):
        os.remove(state)
    frames, err = run("a", attack, at + 4, *fight, new("a"), "--save-at", str(at), state, "--shot", str(at), O + "/bs_a.bmp")
    before = frames[at]
    check("the second member chooses", before[0x53] == 0x20 and before[0x61D] == 1)
    check("saved at once", os.path.exists(state))
    mash = attack + [(4, "A"), (20, ".")] * 300
    after, err = run("b", mash, at + 6000, "--load", state, "--shot", str(at + 1), O + "/bs_b.bmp")
    fighters = [f[0x600:0x700] for f in after]
    check("the same fighters", all(fighters[2][i + k] == before[0x600 + i + k] for i in range(0, 256, 32) for k in range(0x1C)))
    first = next((i for i, f in enumerate(after) if f[0x53] == 0x20), None)
    check("the first member chooses again, then the second (after %s frames)" % first, after[2][0x53] == 0 and first)
    end = next((i for i, f in enumerate(after) if f[0xD7] == 0), None)
    check("the battle ends (after %s frames)" % end, end)
    left = next((i for i, f in enumerate(after) if end and i > end and f[0x48] == 0 and f[0x7EF] == 0), None)
    check("back on the map (after %s frames)" % left, left)
    if bad:
        print(err.strip()[-300:])
    return len(bad)


if __name__ == "__main__":
    sys.exit(main())
