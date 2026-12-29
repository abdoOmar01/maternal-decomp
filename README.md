# MOTHER Decompilation

An unofficial decompilation of the NES game EarthBound Beginnings (*Mother*) that runs as a native Windows
program: true widescreen, no flicker, no slowdown.

| | |
|---|---|
| ![A village with the whole street in view](docs/screenshots/village.png) | ![A river bending through a forest](docs/screenshots/river.png) |
| ![A graveyard among bare trees](docs/screenshots/graveyard.png) | ![A house in the snow](docs/screenshots/snow.png) |
| ![A battle with the command menu](docs/screenshots/battle.png) | ![The goods menu in a town](docs/screenshots/menu.png) |

**This project needs *MOTHER Restored* v2.0.** There is no game data in this repository: you need your own copy of
that ROM to build it. A finished exe contains data from your ROM, so please don't share it.

## What is different from the NES

- **Widescreen without black bars or stretching.** The map, its characters and the room you are in continue to
  both sides, in whatever shape the window has.
- **Smooth picture.** No limit of 8 sprites per line, so characters don't flicker or lose parts, and busy places
  don't slow down.
- **Clean edges.** At the top and bottom the NES shows characters a step too late, and for half a step a strip of
  old landscape, which an old TV hid. Here everything scrolls in and out of the picture.
- **Windows close cleanly.** The NES brings back whoever was behind a window only after the whole picture is redrawn,
  with a hole in them until then. Here they return together with the ground.
- Full screen, keyboard and gamepad settings, and a quick save.

With `aspect = original` and `smooth = no` in `maternal.ini` you get the exact picture and timing of the NES.

## Building

You need [MSYS2](https://www.msys2.org/) with these packages, in its UCRT64 shell:

```sh
pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,pkgconf,SDL2,python,python-yaml}
```

Put the *MOTHER Restored* v2.0 ROM into this folder as `maternal.nes`. No other version works, because every
address in the code belongs to this one:

| | |
|---|---|
| Version | *MOTHER Restored* v2.0 |
| Size | 524,304 bytes (mapper 4, 256 KB PRG, 256 KB CHR) |
| SHA-1 | `320e027a6a138d73729161a54e182a2ddede75f6` |

*MOTHER Restored* is a modified version of EarthBound Beginnings. The plain EarthBound Beginnings ROM differs in
2.5 % of the instructions and does not work.

```sh
cmake -B build/cmake -G Ninja
cmake --build build/cmake
```

The game is `build/cmake/maternal.exe`. It is a single file that needs nothing else.
Its icon, the globe of the title screen, also comes from your ROM.

## Playing

| | Keyboard | Gamepad |
|---|---|---|
| Move | Arrow keys | D-pad, left stick |
| A | X | A |
| B | Z | B, X |
| Start | Enter | Start |
| Select | Right Shift, Backspace | Back |
| Full screen | F11, Alt+Enter | |
| Quick save, load | F5, F7 | |
| Quit | Esc | |

The first start writes `maternal.ini` next to the exe, with all settings explained: keys, picture shape, volume.
The game's own saves are in `maternal.srm`.

## Changing the game

```sh
python tools/assets.py unpack       # writes the game's data into assets/
cmake --build build/cmake           # builds the game with everything you changed there
```

| In `assets/` | What it is | Edit it with |
|---|---|---|
| `messages.txt`, `menus.txt` | Everything the game says, and the menus | a text editor |
| `enemies.yaml`, `battles.yaml`, `items.yaml`, `psi.yaml`, `heroes.yaml` | Values, prices, who carries what, who fights together | a text editor |
| `journeys.yaml` | Fixed ways to travel | a text editor |
| `map/world.tmx` | The whole world, with its people, doors and presents | [Tiled](https://www.mapeditor.org/) |
| `map/chunks/`, `map/blocks/` | The pieces the world is made of, and where one can walk | Tiled |
| `map/scripts/` | What people do and say, as readable commands | a text editor |
| `map/palettes.yaml` | Colors | a text editor |
| `graphics/` | All pictures, 4 shades of gray each | any program that saves PNG files |
| `music/` | The songs, as notes | a text editor |

- Each file explains itself at the top. If something does not fit, the build stops and says where, and why.
- After changes to chunks, blocks, colors or graphics, `python tools/assets.py redraw` brings the pictures that Tiled
  shows up to date. They need Pillow (`mingw-w64-ucrt-x86_64-python-pillow`).
- `python tools/assets.py pack OUT.nes` writes a ROM image instead. It has less room: if the scripts of a region
  grow a lot, they only fit into the Windows program.
- To start again, rename or delete `assets/`. Without that folder the game is built unchanged.
- The files contain the game's own text, pictures and music. Like the ROM, please don't share them.

## The Arabic version

```sh
cmake -B build/arabic -G Ninja -DLANGUAGE=ar
cmake --build build/arabic          # build/arabic/maternal-ar.exe
python tools/checks/arabic.py       # anything untranslated, too long, still drawn in English, or without a {name} of the original?
```

It reads from right to left, with all windows and menus mirrored, and has its own saves (`maternal-ar.srm`).

- The translation is the game's whole story, so it is not part of this project. The build expects it in
  `translation/ar/`, or in `-DTRANSLATION=FOLDER`. `tools/editable/arabic.py` explains its files.
- The letters are drawn in `config/arabic_font.txt`, the title and the "SMAAAASH!!" in `config/arabic_title.txt`, and
  signs, shop boards, the town map and the logos of the credits in `config/arabic_signs.txt`.
- The original code cannot print Arabic, so this version has no `--original`, `--verify` or `--interp`.

## How it works

1. `tools/recomp.py` translates the 6502 machine code in the ROM into C (`gen/`, never committed).
2. `src/` replaces that code, function by function, with C that people can read. It uses names from
   `config/maternal.yaml`.
3. `runtime/` is the machine around it: picture, sound, input, widescreen, saves.

Every instruction of the original now has a C version:

| Part | In C |
|---|---|
| Frame loop, sprites, saves | done |
| Map, camera, characters, party | done |
| Conversations, menus, shops, items | done |
| Battles | done |
| Title, naming, ending, sound | done |
| Main loop, raster splits, start-up | done |
| Map, text, pictures and music as editable files | done |

`python tools/progress.py` counts it exactly.

## How it is checked

Every C function carries the address of the original it replaces, and the original stays available:

- `maternal.exe --original` plays with the recompiled original code only.
- `--verify` runs both versions of each function from the same state and compares memory, video, sound and results.
- `--fuzz`, `--fuzz-events` and `--fuzz-battles` do the same in random situations, up to whole conversations and
  battles with random buttons.
- `--interp` runs a plain 6502 interpreter as the reference for the recompiled code.

```sh
python tools/regress.py --diff      # recompiled code against the interpreter
python tools/regress.py --verify    # C functions against the original
python tools/regress.py --play      # the pictures, as the game is played
python tools/asm.py                 # does the disassembly still build the same ROM?
python tools/assets.py check        # do the unpacked files give the same ROM?
```

`tools/checks/` has the longer checks: random conversations, random battles, random names, every door of the map,
every song and sound effect, the ending, widescreen, quick saves, random changes to the unpacked files. They need Bash and Python with PyYAML and
Pillow, and are run from this folder.

## Legal

This is a fan project for study and for playing a game you own. It is not connected with Nintendo, Shigesato Itoi
or the makers of *MOTHER Restored*. EarthBound Beginnings and everything in it belong to Nintendo.
