"""The game's data as files that can be edited.

    assets.py unpack [FOLDER]           ROM -> files (default: assets/). Never overwrites an existing folder.
    assets.py pack OUT.nes [FOLDER]     ROM + files -> a ROM image with the changes
    assets.py build OUT.c ROM [FOLDER [TRANSLATION]]
                                        the same as C code, for CMakeLists.txt; without the folder: the plain ROM.
                                        TRANSLATION: a folder for tools/editable/arabic.py
    assets.py redraw [FOLDER]           draw the pictures for Tiled again (map/pictures), after changes
    assets.py check                     unpack and pack must give the same ROM again

The files contain the game's data: like the ROM they must not be shared or committed.
"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from editable import arabic, battles, menus, messages, music, pictures, world  # noqa: E402
from editable.common import Image, Mistake  # noqa: E402
from rom import ROOT, Rom, emit_rom_c  # noqa: E402

MODULES = [messages, menus, battles, pictures, world, music]
FOLDER = os.path.join(ROOT, "assets")


def unpack(rom, folder, draw=True):
    img = Image(rom)
    for m in MODULES:
        m.unpack(img, folder)
    if draw:
        world.redraw(img, folder)


def pack(rom, folder):
    """puts the files into `rom`"""
    img = Image(rom)
    for m in MODULES:
        m.pack(img, folder)
    rom.replace(img.prg, img.chr)
    rom.moved = bytes(img.moved)


def translate(rom, folder):
    img = Image(rom)
    try:
        missing = arabic.pack(img, rom, folder)
    except Mistake as e:
        raise SystemExit("\n%s: %s\n" % (folder, e))
    except FileNotFoundError as e:
        raise SystemExit("\n%s is missing\n" % e.filename)
    if missing:
        print("%s: %d messages are not translated yet, they show their number" % (folder, len(missing)))
    rom.replace(img.prg, img.chr)


def check():
    bad = sum(m.check(Image(Rom())) for m in MODULES)
    with tempfile.TemporaryDirectory() as folder:
        unpack(Rom(), folder, draw=False)
        rom, old = Rom(), Rom()
        pack(rom, folder)
    for name in ("prg", "chr"):
        a, b = getattr(old, name), getattr(rom, name)
        other = [i for i in range(len(a)) if a[i] != b[i]]
        print("%s: %d bytes differ %s" % (name, len(other), [hex(i) for i in other[:8]]))
        bad += len(other)
    print("assets: %s" % ("DIFFERENT" if bad else "the files give the same ROM"))
    return bad > 0


def main(args):
    if not args or args[0] not in ("unpack", "pack", "build", "redraw", "check"):
        raise SystemExit(__doc__)
    if args[0] == "check":
        return check()
    rom = Rom(args[2]) if args[0] == "build" else Rom()
    rom.check()
    if args[0] == "unpack":
        folder = args[1] if len(args) > 1 else FOLDER
        if os.path.isdir(folder) and os.listdir(folder):
            raise SystemExit("%s exists already. Rename or remove it first, so that no changes are lost." % folder)
        unpack(rom, folder)
        print("unpacked to", folder)
    elif args[0] == "redraw":
        folder = args[1] if len(args) > 1 else FOLDER
        try:
            pack(rom, folder)
            world.redraw(Image(rom), folder)
        except Mistake as e:
            raise SystemExit("\n%s: %s\n" % (folder, e))
    else:
        build = args[0] == "build"
        folder = args[2 + build] if len(args) > 2 + build else FOLDER
        if not build or os.path.isdir(folder):
            try:
                pack(rom, folder)
            except Mistake as e:
                raise SystemExit("\n%s: %s\n" % (folder, e))
            except FileNotFoundError as e:
                raise SystemExit("\n%s is missing\n" % e.filename)
        if build and len(args) > 4:
            translate(rom, args[4])
        if build:
            emit_rom_c(rom, args[1])
        else:
            rom.save(args[1])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
