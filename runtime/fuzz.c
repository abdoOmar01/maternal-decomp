/* --fuzz: compare C functions with the original in made-up situations.
 *
 * A replay only shows what happens in it. This takes a real moment of the game,
 * changes a few things at random (who is in the party, what somebody rides,
 * walls, flags, timers...) and runs the original and the C version of each
 * function below, as --verify does. Nothing of it reaches the game itself. */
#include <stdarg.h>
#include <stdlib.h>
#include <time.h>
#include "decomp.h"
#include "runtime.h"
#include "vars.h"

int fuzz_rounds, fuzzing, fuzz_only;
long fuzz_frame;
uint32_t fuzz_seed = 1;
const char *fuzz_set;                   /* "ADDR=BYTE ..": these changes instead of random ones */
char fuzz_note[4096];

typedef struct { uint16_t addr; uint8_t a0, a1, x0, x1, y0, y1; } target_t;    /* sensible registers */
static const target_t targets[] = {
#define ANY 0, 255
    {0xCC9D, 0, 0x7F, ANY, ANY}, {0xCD9D, ANY, ANY, ANY}, {0xCDAF, ANY, 0, 0x2C, ANY}, {0xCEE8, 0x35, 0x35, 0x62, 0x62, ANY},
    {0xD05E, ANY, ANY, ANY}, {0xD0B1, ANY, ANY, ANY}, {0xD21C, ANY, ANY, ANY}, {0xD232, ANY, ANY, ANY},
    {0xD55D, ANY, ANY, ANY}, {0xE0F2, ANY, ANY, ANY}, {0xCEFC, ANY, ANY, ANY}, {0xCEFC, ANY, ANY, ANY},
    {0xD674, ANY, ANY, ANY}, {0xD674, ANY, ANY, ANY}, {0xD759, 1, 7, ANY, ANY}, {0xD78D, 1, 7, ANY, ANY},
    {0xD86C, 0, 47, ANY, ANY}, {0xD8BA, 0, 3, ANY, ANY}, {0xD8C9, ANY, ANY, ANY}, {0xD8CE, ANY, ANY, ANY},
    {0xD8D3, ANY, ANY, ANY}, {0xD8D3, ANY, ANY, ANY}, {0xD977, ANY, ANY, ANY}, {0xD9F1, ANY, 0, 3, ANY}, {0xD9FA, ANY, ANY, ANY},
    {0xDD01, ANY, ANY, ANY}, {0xDD01, ANY, ANY, ANY}, {0xDD01, ANY, ANY, ANY}, {0xDD01, ANY, ANY, ANY},
    {0xDE99, ANY, ANY, ANY}, {0xDE99, ANY, ANY, ANY}, {0xDE99, ANY, ANY, ANY}, {0xDE99, ANY, ANY, ANY},
    {0xDE13, 0, 45, ANY, ANY}, {0xDE6C, 0, 0x3F, ANY, ANY}, {0xDFDA, ANY, ANY, ANY}, {0xE065, ANY, ANY, ANY}, {0xE087, ANY, ANY, ANY},
    {0xE20F, ANY, ANY, ANY}, {0xE266, ANY, ANY, ANY}, {0xE2A2, ANY, ANY, ANY}, {0xE2BF, ANY, 0, 63, ANY}, {0xE2C2, 0, 28, ANY, ANY},
    {0xE646, ANY, ANY, 0, 20}, {0xE655, ANY, ANY, ANY}, {0xE6A1, ANY, ANY, 0, 20}, {0xE6A9, ANY, ANY, 0, 20}, {0xE772, ANY, ANY, ANY},
    {0xEE8E, ANY, ANY, ANY}, {0xEE7F, ANY, ANY, ANY}, {0xF0F1, ANY, ANY, ANY}, {0xF109, ANY, ANY, ANY}, {0xF125, ANY, ANY, ANY},
    {0xF13D, ANY, ANY, ANY}, {0xF161, ANY, ANY, ANY}, {0xF1A4, ANY, ANY, ANY}, {0xF1ED, ANY, ANY, ANY},
    {0xFA81, ANY, ANY, ANY}, {0xFC96, ANY, ANY, ANY}, {0xFD5E, ANY, ANY, ANY}, {0xFDC0, ANY, ANY, ANY}, {0xFE86, ANY, ANY, ANY},
};

/* the same with time running: conversations and menus, with random buttons */
static const struct { uint8_t bank; uint16_t addr; } events[] = {
    {19, 0xAB0F}, {19, 0xAB0F}, {19, 0xAB0F}, {19, 0xAB0F}, {19, 0xAB0F}, {19, 0xAB0F}, {19, 0xAB0F}, {19, 0xAB0F},
    {19, 0xA178}, {19, 0xA178}, {19, 0xA178}, {19, 0xA178}, {19, 0xA178}, {19, 0xA178},
    {19, 0xA1C6}, {19, 0xAB53}, {19, 0xA000}, {19, 0xA123}, {19, 0xBCEC}, {20, 0x9516}, {20, 0x9516},
    {19, 0xA82F}, {25, 0xA4A7}, {20, 0x95D3}, {20, 0x9630},
};

static int below(int n) {
    fuzz_seed = fuzz_seed * 1664525u + 1013904223u;
    return (int)((uint64_t)(fuzz_seed ^ fuzz_seed >> 15) * n >> 32);
}

static void set(uint16_t a, int v) {
    if (a < 0x800) ram[a] = v; else wram[a - 0x6000] = v;
    size_t n = strlen(fuzz_note);
    snprintf(fuzz_note + n, sizeof fuzz_note - n, " %04X=%02X", a, (uint8_t)v);
}

static int word(uint16_t a) { return wram[a - 0x6000] | wram[a - 0x5FFF] << 8; }

static void change_object(int i) {
    int o = 0x6780 + i * 32, d = below(8);
    switch (below(12)) {
    case 0: case 1: set(o, i < 4 ? 7 + below(9) : below(46)); break;
    case 2: set(o + 0x15, d); break;
    case 3: set(o + 0x19, (int[]){0x88, d, 0x10 * below(16) | below(9), 0x20 | d}[below(4)]); break;
    case 4: set(o + 0x1A, (int[]){0, 1, 2, below(8), 0xFA + below(6)}[below(5)]); break;
    case 5: set(o + 0x1D, i < 4 ? d : below(46) | 0x80); break;
    case 6: set(o + 0x14, below(3) ? (wram[o - 0x6000 + 0x14] & 0x4F) | (below(16) & 11) << 4 : 0); break;
    case 7:                                     /* a script or a railway line */
        if (below(2)) { set(o + 0x1E, below(4)); set(o + 0x1F, 4 + 2 * below(6)); }
        else { int p = word(0x6800 + 32 * below(8) + 2) + below(8); set(o + 0x1E, p); set(o + 0x1F, p >> 8); }
        break;
    case 8: set(o + 0x1B, below(2) ? 0x40 | d : 0); break;
    case 9: { int p = word(o + 4) + 0x40 * (below(5) - 2); set(o + 4, p); set(o + 5, p >> 8); break; }
    case 10: { int p = word(o + 6) + 0x40 * (below(5) - 2); set(o + 6, p); set(o + 7, p >> 8); break; }
    case 11: set(o + 1, below(4) ? current_area : below(64)); break;
    }
}

static void change_party(void) {
    int n = 1 + below(4), used = 0;
    for (int i = 0; i < 4; i++) {
        int id = 0;
        if (i < n) do id = 1 + below(7); while (used >> id & 1);
        used |= 1 << id;
        set(0x7408 + i, id);
    }
}

static void change(void) {
    int d = below(8);
    switch (below(30)) {
    case 0: case 1: case 2: case 3: change_object(0); break;
    case 4: case 5: change_object(1); break;
    case 6: change_object(2 + below(2)); break;
    case 7: case 8: case 9: case 10: case 11: change_object(4 + below(40)); break;
    case 12: change_party(); break;
    case 13: set(0x7441 + 64 * below(7), below(2) ? 0x80 : below(256)); break;
    case 14: set(0x7600 + below(32), below(256)); set(0x761F, below(2) ? 0x80 : below(256)); break;
    case 15: set(0x7620 + below(32), below(256)); break;
    case 16: set(0x23, (int[]){0, 0x70, 0x80, below(256)}[below(4)]); break;
    case 17: set(0x25, below(0x2D)); break;
    case 18: set(0x22, (int[]){0, 0x40 | d, 0xF8, 0x70 | d, below(256)}[below(5)]); break;
    case 19: case 20: set(0xDE, 1 << below(4) | below(16)); break;
    case 21: set(0x0D, 0x80 | d); break;
    case 22: set(0x20, (int[]){0, 0x40, 0x20, 0x80 | d}[below(4)]); break;
    case 23: set(0x0F, below(2) * 0xFF); set(0x21, below(2) ? 0 : below(44)); set(0x47, below(4)); break;
    case 24: set(0xA0, below(3) ? d : 0x88); break;
    case 25: case 26: {                         /* walls, water, ladders, other people around somebody */
        int o = below(3) ? 0x780 : 0x780 + 32 * below(20);
        int cell = (wram[o + 0x13] & 1) << 8 | wram[o + 0x11], page = 0x6000 | (cell & 0x100);
        for (int k = 4 + below(8); k; k--) {
            int c = (cell + (below(5) - 2) * 16 + below(5) - 2) & 0xFF;
            if (below(4)) set(page | c, below(256));
            else set(page | 0x400 | c, (int[]){0, 1 + below(40), 0xFC + below(4), 0x80 + below(0x44)}[below(4)]);
        }
        break; }
    case 27: set(0x1F, below(16)); set(0x36, below(5)); set(0x3E, below(2) ? d : 0x88); break;
    case 28: { int p = camera_x + 0x40 * (below(9) - 4), q = camera_y + 0x40 * (below(9) - 4);
        set(0x18, p); set(0x19, p >> 8); set(0x1A, q); set(0x1B, q >> 8); break; }
    case 29: set(0x7410, below(256)); set(0x7411, below(256)); set(0x7404, below(256)); set(0x7406, (wram[0x1406] & 0xF0) | d); break;
    }
}

static void change_variables(uint16_t addr) {
    fuzz_note[0] = 0;
    if (fuzz_set) {
        unsigned a, v;
        int n;
        for (const char *p = fuzz_set; sscanf(p, "%x=%x%n", &a, &v, &n) == 2; p += n) set(a, v);
        return;
    }
    set(0x26, below(256));
    set(0x27, below(256));
    set(0xE0, 0);                               /* nothing moves, or most of them would wait */
    set(0xE5, 0);
    if (addr == 0xD9FA || addr == 0xDE13 || addr == 0xE6A1 || addr == 0xE6A9) wr(0xA001, 0x80);    /* the callers do */
    if (addr >= 0xF000 && addr < 0xF200)
        for (int a = 0x60; a < 0x70; a++) set(a, addr == 0xF1A4 && a >= 0x68 ? 0xB0 + below(11) : a == 0x64 ? 1 + below(255) : below(256));
    if (addr == 0xD55D) for (int a = 0xAA; a < 0xAE; a++) set(a, below(256) & (a & 1 ? 0xFF : 0xC0));
    if (addr == 0xE087 || addr == 0xE6A9) { set(0x60, below(256)); set(0x61, 0x75 + below(7)); }
    if (addr == 0xEE8E || addr == 0xEE7F) for (int a = 0x520; a < 0x560; a += 1 + below(4)) set(a, below(64));
    if (addr == 0xFA81 || addr == 0xFDC0 || addr == 0xE065) {
        set(0xE1, below(4));
        set(0xE2, below(128));
        set(0xE3, below(6) * 8);
        for (int k = 0; k < 6; k++) {
            int s = 0x300 + 8 * below(32);
            set(s, (ram[s] & 0x3F) | (below(4) << 6));
            set(s + 1, (ram[s + 1] & 0x7F) | (below(2) << 7));
            set(s + 2, below(256));
            set(s + 3, below(256));
            set(s + 4, below(17) - 8);
            set(s + 5, below(17) - 8);
        }
        if (below(3) == 0) {                    /* the picture follows a path */
            int p = 0x8000 + below(0x1000);
            set(0xE7, 0x40 | below(4)); set(0xE8, p); set(0xE9, p >> 8);
        } else { set(0xE8, below(33) - 16); set(0xE9, below(33) - 16); }
    }
    if (addr >= 0xE266 && addr <= 0xE772) {
        int o = 0x6780 + 32 * below(20);
        set(0x30, o); set(0x31, o >> 8);
        o = word(0x6800 + 32 * below(8) + 2);
        if (o >= 0x8000) { set(0x32, o); set(0x33, o >> 8); }
        set(0x3F, 8 * below(8));
        set(0x21, below(44) | below(2) << 7);
    }
    for (int n = 1 + below(7); n; n--) change();
    if (addr == 0xD674 || addr == 0xCEFC) set(0x7404, wram[0x1404] & 0xC0);     /* no new music: it waits */
}

/* ---- events ---- */
static uint32_t pad_seed;
static int in_menu;                     /* move the cursor before each button A */

/* A new idea every few frames, mostly button A. */
uint8_t fuzz_pad(int frame) {
    static const uint8_t ideas[16] = {1, 1, 1, 1, 1, 1, 1, 2, 8, 0x10, 0x20, 0x20, 0x40, 0x80, 0x80, 0};    /* A B - Start Up Down Left Right */
    uint32_t h = (pad_seed + frame / 6) * 2654435761u;
    if (in_menu) {
        static const uint8_t any[4] = {0x80, 0x40, 0x20, 0x10}, down[4] = {0x80, 0x20, 0x20, 0x20};
        const uint8_t *arrows = fuzz_story == 2 && pad_seed & 4096 ? down : any;
        uint32_t g = (pad_seed + frame / 24) * 2246822519u;
        int part = frame / 6 % 4, first = frame < 24 + (int)(pad_seed / 64 % 8) * 6;       /* 4 tries: arrows, and at the end mostly A */
        if (frame % 6 >= 3) return 0;
        if (!first && part == 3) return (g >> 20 & 31) == 0 ? 2 : 1;
        return first || (g >> 25 & 3) > part ? arrows[h >> 13 & 3] : 0;
    }
    return frame % 6 < 3 ? ideas[(h ^ h >> 13) >> 11 & 15] : 0;
}

/* what stands behind each script command: b, f one byte; j where to go on; w, m two; p four */
static const char *const operands[] = {
    "", "j", "wb", "", "b", "b", "b", "", "m", "j", "j", "j", "bj", "bj", "", "",
    "f", "f", "fj", "b", "b", "b", "bbj", "bb", "j", "b", "bj", "j", "j", "w", "wj", "",
    "j", "j", "bbbbj", "bj", "bj", "b", "bj", "bj", "j", "j", "j", "j", "j", "j", "j", "j",
    "j", "bj", "b", "bj", "j", "j", "j", "mjj", "j", "j", "bj", "b", "b", "p", "w", "b",
    "j", "", "bj", "bj", "b", "", "b", "b", "b", "b", "", "b", "b", "", "", "j",
    "j", "b", "bj", "b", "bj", "", "", "", "", "b", "b", "b", "b", "b", "", "",
    "j", "b", "j", "j", "", "j", "", "", "", "", "", "",
};
#define COMMANDS (int)(sizeof operands / sizeof *operands)
#define ROM(b, a) prg_rom[(b) * 0x2000 + ((a) & 0x1FFF)]
#define ROM16(b, a) (ROM(b, a) | ROM(b, (a) + 1) << 8)

static int operand_bytes(int c) {
    int n = 0;
    for (const char *k = operands[c]; *k; k++) n += *k == 'p' ? 4 : *k == 'w' || *k == 'm' ? 2 : 1;
    return n;
}

/* where the script at `p`, `start` bytes into its definition, contains command `c`, or 0 */
static int find_command(int bank, int p, int start, int c) {
    int def, last = p;             /* last: the furthest jump */
    def = p - start;
    while (p <= last) {
        int k = ROM(bank, p);
        if (k == c) return p;
        if (k >= COMMANDS) return 0;
        int at = p + 1;
        for (const char *o = operands[k]; *o; o++) {
            if (*o == 'j' && def + ROM(bank, at) > last) last = def + ROM(bank, at);
            at += *o == 'p' ? 4 : *o == 'w' || *o == 'm' ? 2 : 1;
        }
        p += 1 + operand_bytes(k);
        if (p > last && k != 0 && k != 1 && k != 3 && k != 7 && k != 0x0E && k != 0x0F && k != 0x3E && k != 0x5E) last = p;
    }
    return 0;
}

/* a random thing on the map */
static int some_object(int *area, int *bank) {
    for (;;) {
        *area = below(64);
        *bank = *area >= 0x2B ? 18 : *area >= 0x1A ? 17 : 16;
        int list = ROM16(*bank, 0x8000 + (*area - (*bank == 18 ? 0x2B : *bank == 17 ? 0x1A : 0)) * 2), count = 0;
        if (list < 0x8000 || list >= 0xA000) continue;
        while (count < 60 && ROM(*bank, list + count * 2 + 1)) count++;
        if (!count) continue;
        list += 2 * below(count);
        int def = ROM16(*bank, list);
        if (def >= 0x8000 && def < 0xA000 && (ROM(*bank, def) & 0x3F) < 46) return def;
    }
}

static int script_of(int bank, int def) {
    int attr = ROM(31, 0xE108 + (ROM(bank, def) & 0x3F) * 4);
    return attr & 0x40 && attr & 0x0F ? def + (attr & 0x0F) : 0;
}

/* A new script in RAM, of commands as they stand somewhere in the ROM; every
 * jump goes to the next command. Rare commands come as often as others. */
#define OWN_SCRIPT 0x7E00
static void write_script(int bank, int def, int start) {
    for (int i = 0; i < start; i++) set(OWN_SCRIPT + i, ROM(bank, def + i));
    int at = start;
    for (int n = 2 + below(5); n; n--) {
        int c = below(COMMANDS), from = 0, a, b;
        if (c < 5) continue;                    /* the end, calls, waiting for ever */
        for (int tries = 6000; tries && !from; tries--) {
            int d = some_object(&a, &b), p = script_of(b, d);
            if (p && b == bank) from = find_command(b, p, p - d, c);
        }
        if (!from) continue;
        int next = at + 1 + operand_bytes(c);
        set(OWN_SCRIPT + at++, c);
        for (const char *k = operands[c]; *k; k++)
            for (int i = *k == 'p' ? 4 : *k == 'w' || *k == 'm' ? 2 : 1; i; i--) {
                from++;
                set(OWN_SCRIPT + at++, *k == 'j' ? next : c == 0x3F ? 1 : ROM(b, from));
            }
    }
    set(OWN_SCRIPT + at, 0);
    /* the object that command 3F wakes: it sets a flag and says something */
    static const uint8_t answer[] = {0x34, 5, 0, 0x10, 7, 0x08, 0xE8, 0x03, 0};
    for (int i = 0; i < start; i++) set(OWN_SCRIPT + 0x80 + i, ROM(bank, def + i));
    for (int i = 0; i < (int)sizeof answer; i++) set(OWN_SCRIPT + 0x80 + start + i, answer[i] + (i == 1 ? start - 2 : 0));
}

/* half of them by their effect, so that the ones with a rare effect come up too */
static int some_item(void) {
    static const uint8_t rare[] = {0x05, 0x0D, 0x10, 0x13, 0x14, 0x17, 0x19, 0x1A, 0x23};
    int effect = below(3) ? below(0x5C) : rare[below(sizeof rare)], item = 1 + below(0x71);
    if (effect < 0x2E) for (int i = 0; i < 0x71; i++) {
        int n = 1 + (item + i) % 0x71;
        if (prg_rom[0x1800 + n * 8 + 4] == effect) return n;    /* bank 0 */
    }
    return item;
}

/* who has what: only things that exist, and more often what matters */
static void change_people(void) {
    if (below(4)) for (int i = 0; i < 4; i++) set(0x7408 + i, i < 1 + fuzz_seed % 3 ? i + 1 : 0);
    else change_party();
    for (int id = 1; id < 6; id++) {
        int c = 0x7400 + id * 64;
        if (below(3) == 0) set(c + 1, (int[]){1, 2, 0x40, 0x80, 0x80, below(256)}[below(6)]);
        int bag = below(9);
        for (int i = 0; i < 8; i++) set(c + 0x20 + i, i < bag ? some_item() : 0);
        if (below(2)) for (int i = 0; i < 4; i++) set(c + 0x30 + i, below(256));
        if (below(2)) set(c + 0x10, 1 + below(99));
        if (below(2)) { set(c + 0x14, below(60)); set(c + 0x15, 0); set(c + 0x16, below(60)); set(c + 0x17, 0); }
    }
}

static void change_story(void) {
    fuzz_note[0] = 0;
    if (fuzz_set) { change_variables(0); return; }
    set(0x26, below(256));
    set(0x27, below(256));
    change_people();
    for (int i = 0; i < 32; i++) if (below(2)) set(0x7600 + i, below(3) ? below(256) & below(256) : below(256));
    for (int n = below(4); n; n--) set(0x7620 + below(32), below(256));
    for (int n = below(12), i = 0; i < 12; i++) set(0x76B0 + i, i < n ? some_item() : 0);
    if (below(2)) { set(0x7410, below(256)); set(0x7411, below(8)); }
    if (below(3) == 0) { set(0x7412, below(256)); set(0x7413, below(4)); }
    if (below(4) == 0) set(0x7415, 0);
    if (below(8) == 0) set(0x7411, 0xFF);
    set(0x7418, below(4) ? 0 : 0x40);
    if (below(4) == 0) set(0x763E, 0xFF);           /* all melodies */
    set(0x741F, 1 + below(3));
    set(0x7419, below(3));
    set(0x7680, below(2) * (0x10 + below(16)));
    set(0x07EF, below(8) ? 0x80 : below(256));
    for (int n = below(4); n; n--) set(0x7660 + below(32), below(8));
    /* an object of some area takes the place of the first one, and stands before the leader */
    int area, bank, def, type, wanted = below(COMMANDS), tries = 3000;
    for (;;) {
        def = some_object(&area, &bank);
        type = ROM(bank, def) & 0x3F;
        int script = script_of(bank, def);
        if (--tries > 0 && !(script && find_command(bank, script, script - def, wanted))) continue;
        if (script && find_command(bank, script, script - def, 0x3F)) continue;     /* wakes others of its room */
        if (script || (type == 0x20 && below(4) == 0)) break;       /* or a present */
    }
    set(0x6801, area);
    int own = script_of(bank, def) && below(2);
    if (own) write_script(bank, def, script_of(bank, def) - def);
    set(0x6802, own ? OWN_SCRIPT & 0xFF : def);
    set(0x6803, (own ? OWN_SCRIPT : def) >> 8);
    set(0x6800, type);
    set(0x6808, ROM(31, 0xE107 + type * 4));
    set(0x6814, ROM(31, 0xE108 + type * 4));
    set(0x6816, ROM(bank, def + 4));
    set(0x6817, ROM(bank, def + 5));
    set(0x6815, ROM(bank, def + 2) & 0x3F);
    if (!below(8)) set(0x6795, ROM(bank, def + 2) & 0x3F);
    static const int8_t beside[8] = {-16, 0, 1, 0, 16, 0, -1, 0};
    int cell = (wram[0x793] & 1) << 8 | wram[0x791], facing = wram[0x795] & 7;
    set(0x6400 + ((cell + beside[facing & 6]) & 0x1FF), 0x28);
    if (own) for (int i = 0; i < 32; i++)        /* the second object */
        set(0x6820 + i, i == 2 ? (OWN_SCRIPT + 0x80) & 0xFF : wram[0x800 + i]);
    set(0x30, 0x00);
    set(0x31, 0x68);
    set(0x21, 4 | below(2) << 7);
    set(0x35, ROM(31, 0xE108 + type * 4) & 0x0F);
    set(0x681C, ROM(31, 0xE108 + type * 4) & 0x0F);
    set(0x34, (int[]){0x0A, 0x0A, 0x0A, 0x0B, 0x0B, 0x0C, 0x0D, 0x0D, 0x35, 0x40}[below(10)]);
    set(0x28, 1 + below(5));
    set(0x29, below(3) ? 1 + below(0x71) : 0xC0 + below(48));
    /* what this script reacts to: a chain of "if talked to", "if item used".. at its start */
    int p = ROM(31, 0xE108 + type * 4) & 0x0F, found = 0, event = 0, item = 0;
    for (int n = 0; n < 12; n++) {
        int c = ROM(bank, def + p);
        if (c == 5 || c == 6) { p += 2; continue; }
        int plain = c == 0x0A || c == 0x0B || c == 0x34 || c == 0x35 || c == 0x40, with = c == 0x0C || c == 0x0D;
        if (!plain && !with) break;
        if (below(++found) == 0) { event = c; item = with ? ROM(bank, def + p + 1) + (c == 0x0C ? 0xC0 : 0) : 0; }
        p = ROM(bank, def + p + 1 + with);
    }
    if (found && !own && below(8)) {
        set(0x34, event);
        if (item) {
            set(0x29, item);
            if (item < 0x80) set(0x7460 + below(3), item);
        }
    }
    set(0x0E, below(8));
    set(0x24, below(3));
    if (own && below(3) == 0) set(0x023, below(2) ? 0x74 : 0xF2);            /* a vehicle */
    for (int i = 0; i < 2; i++) { set(0x642A + i * 64, fuzz_seed >> i); }
}

static void run_event(void) {
    int i = below(sizeof events / sizeof *events);
    if (fuzz_only) for (i = 0; events[i].addr != fuzz_only; i++) if (i == (int)(sizeof events / sizeof *events) - 1) return;
    change_story();
    if (ram[0x31] == 0x68 && (wram[0x800] & 0x3F) == 0x20) while (events[i].addr == 0xAB0F || events[i].addr == 0xAB53 || (events[i].addr == 0xA1C6 && ram[0x21] & 0x80)) i = below(sizeof events / sizeof *events);
    if (events[i].addr != 0xAB53) { uint8_t t = events[i].addr == 0xA1C6 ? ram[0x21] : 0; ram[0x21] = t; }
    if (events[i].addr == 0xA123) { ram[0xD4] = 0; ram[0xD2] = 6; ram[0xD1] = 0x95; }
    if (events[i].bank == 25) { ram[0x48] = 1 + below(0xA2); wram[0x1419] = 1 + below(2); }
    if (events[i].bank == 20) { ram[0x15] = below(64); ram[0xA0] = 2; ram[0x20] = ram[0x22] = ram[0x23] = ram[0x25] = 0; }
    uint8_t bank_a = events[i].bank == 25 ? 25 : 19, slot = mmc3_select;
    if (events[i].bank == 20) { bank_shadow[6] = 20; wr(0x8000, 6 | mmc3_mode); wr(0x8001, 20); }
    bank_shadow[7] = bank_a; wr(0x8000, 7 | mmc3_mode); wr(0x8001, bank_a);
    mmc3_select = slot; wr(0x8000, slot | mmc3_mode);
    in_menu = events[i].addr == 0xA178 || events[i].addr == 0xA000;
    pad_seed = fuzz_set ? fuzz_seed : fuzz_seed * 64;
    size_t l = strlen(fuzz_note);
    snprintf(fuzz_note + l, sizeof fuzz_note - l, " buttons %d", (int)pad_seed);
    push16(0xFFF0 - 1);
    shadow[ssp].ret = 0xFFF0;
    shadow[ssp].s = rS + 2;
    ssp++;
    lookup_fn(events[i].bank, events[i].addr)();
}

/* ---- battles ----
 * Any party against any enemies, and one function of the battle: a single action,
 * a menu, or a whole battle. The seed alone brings an event back. */
#define FIGHTER(n) (0x600 + (n) * 32)
#define WISDOM 13
#define MOST_ACTIONS 0x89
#define ENEMY_KINDS 0x7C
#define BATTLE_KINDS 0xA4

static void put16(uint16_t a, int v) { ram[a] = v; ram[a + 1] = v >> 8; }
static int sometimes(int n, int v) { return below(n) ? 0 : v; }

static void prepare_people(void) {
    change_people();
    int first = 0x7400 + wram[0x1408] * 64;
    wram[first - 0x6000 + 1] &= ~0xF0;                      /* somebody can act */
    for (int id = 1; id < 8; id++) {
        uint8_t *c = &wram[0x1400 + id * 64];
        for (int i = 0; i < 8; i++) {
            if (!below(3)) {                                /* something of use in battles */
                int item;
                do item = 1 + below(0x71); while (!prg_rom[0x1800 + item * 8 + 5]);
                c[0x20 + i] = item;
            }
            if (id < 6) c[0x30 + i] = below(3) ? below(256) : 0xFF;     /* PSI */
        }
        if (!below(6)) c[0x20 + below(8)] = 0x68;           /* the badge */
        c[0x16] = below(200);
        c[0x17] = 0;
        c[0x2A] = below(4) ? c[0x2A] : 0x37;
        if (id < 6) for (int i = 0; i < 5; i++) if (!below(4)) c[0x0B + i] = 1 + below(255);
    }
    wram[0x1418] = 0;                                       /* messages do not wait */
    wram[0x161C] = below(2) * 0x80;                         /* $761C: they can sing */
    wram[0x141F] = 1 + below(3);
}

static void prepare_fighters(void) {
    memset(ram + 0x600, 0, 0x100);
    memset(ram + 0x580, 0, 0x20);
    int n = 0;
    for (int i = 0; i < 4; i++) {
        int id = wram[0x1408 + i];
        if (!id) continue;
        uint8_t *f = &ram[FIGHTER(n)], *c = &wram[0x1400 + id * 64];
        memcpy(f + 1, c + 1, 15);
        memcpy(f + 3, c + 0x14, 4);
        f[0] = 0xFF;
        f[0x11] = id;
        put16(FIGHTER(n) + 0x18, 0x7400 + id * 64);
        n++;
    }
    int count = 1 + below(4);
    for (int i = 0; i < 4; i++) {
        uint8_t *f = &ram[FIGHTER(4 + i)];
        int kind = below(ENEMY_KINDS);
        ram[0x40 + i] = 0x7C;
        if (i >= count) continue;
        memcpy(f + 1, &ROM(22, kind * 32 + 1), 23);
        for (int k = 4; k < 12; k += 2) f[k] &= 3;
        f[0] = 1 + below(200);
        f[0x1A] = i | below(5) << 2;
        put16(FIGHTER(4 + i) + 0x18, 0x8000 + kind * 32);
        ram[0x40 + i] = ROM(22, kind * 32 + 31);
        if (i && !below(4)) { f[0] = 0; f[0x1E] = 1; }      /* can be called */
        else if (i && !below(8)) { f[0] = 0; f[1] = 0x80; }
    }
    for (int i = 0; i < 8; i++) {
        uint8_t *f = &ram[FIGHTER(i)];
        if (!f[0]) continue;
        if (i >= 4) f[1] = sometimes(3, 1 << below(7));
        else if (i) f[1] ^= sometimes(5, 1 << below(8));
        f[0x1E] |= sometimes(3, 2 << below(7)) | sometimes(5, 2 << below(7));
        if (i >= 4) f[0x1E] &= ~(below(20) ? 2 : 0);
        if (below(2)) { f[3] = 1 + below(below(6) ? 120 : 3); f[4] = 0; }
        if (!below(4)) { f[5] = below(30); f[6] = 0; }
        if (!below(6)) f[2] = below(256);
        if (!f[WISDOM]) f[WISDOM] = 1;                      /* else the original stops for ever */
        f[0x10] = i < 4 ? below(8) : f[0x10];
        f[0x1C] = 0x20 * below(8);
        f[0x1D] = below(6) ? below(MOST_ACTIONS) : 0xFF;
    }
}

static void prepare_battle(void) {
    prepare_people();
    prepare_fighters();
    ram[0x26] = below(256);
    ram[0x27] = below(256);
    int who;
    do who = below(8); while (!ram[FIGHTER(who)] || ram[FIGHTER(who) + 1] & 0x80);
    ram[0x53] = who * 32;
    do who = below(8); while (!ram[FIGHTER(who)] && below(4));
    ram[0x54] = who * 32;
    ram[0x56] = below(2) ? 0 : below(7);
    ram[0x55] = ram[0x56] == 6 ? 0x9E + below(11) : 0x96 + below(8);
    ram[0x23] = sometimes(10, 0x74);
    ram[0x21] = sometimes(4, 1 + below(40));
    ram[0x47] = sometimes(12, 1 + below(2));
    ram[0x48] = sometimes(3, 1 + below(0x71));
    ram[0x49] = below(256);
    ram[0x4A] = below(3) ? 0 : below(256);
    ram[0x4B] = 0;
    put16(0x4C, below(3000));
    put16(0x4E, below(4) ? below(100) : below(1000));
    ram[0x52] = below(4);
    memset(ram + 0x440, 0, 0xC0);                           /* earlier lines of the message box */
    ram[0x57] = sometimes(3, 1 << below(8));
    ram[0x58] = below(8);
    ram[0x59] = 0;
    ram[0x5A] = below(2);
    ram[0x5B] = below(4) ? 0 : 1 + below(2);
    ram[0x05] = ram[0x06] = 0;
    ram[0x07EF] = 0x80;
    ram[0x37] = 1 + below(3);
    ram[0x44] = ram[0x45] = ram[0x46] = 0;
    static const uint8_t jmp[3] = {0x4C, 0x6A, 0xF7};
    memcpy(ram + 0xD7, jmp, 3);
}

static void map(int slot, int bank) {
    int old = mmc3_select;
    bank_shadow[slot] = bank;
    wr(0x8000, slot | mmc3_mode);
    wr(0x8001, bank);
    mmc3_select = old;
    wr(0x8000, old | mmc3_mode);
}

/* `often`: of 100 */
static const struct { uint8_t bank; uint16_t addr; uint8_t often, a_below, menu; } battle_parts[] = {
    {23, 0xAD7B, 46, MOST_ACTIONS, 0}, {23, 0xAC6A, 3, 1, 0}, {23, 0xACD6, 6, 1, 0}, {23, 0xA50A, 6, 1, 1}, {23, 0xA7DA, 7, 1, 1}, {23, 0xA573, 6, 1, 0}, {23, 0xB3DD, 3, 1, 0},
    {23, 0xB75A, 3, 1, 0}, {23, 0xACA5, 1, 1, 0}, {23, 0xA28A, 3, 1, 0}, {23, 0xA3F8, 3, 0xAC, 0}, {30, 0xF4CE, 2, 0x15, 0},
    {30, 0xFEF8, 5, 1, 0}, {30, 0xF202, 6, 1, 1},
};

static void run_battle(void) {
    uint32_t seed = fuzz_seed;
    int part = 0, n = below(100);
    while (n >= battle_parts[part].often) n -= battle_parts[part++].often;
    uint16_t addr = battle_parts[part].addr;
    prepare_battle();
    rA = below(battle_parts[part].a_below);
    rX = ram[0x53];
    rY = addr == 0xB3DD ? ram[0x54] : below(256);
    if (addr == 0xA28A) {                       /* the upper bits of its numbers matter */
        int who = 4 + below(4), kind = below(ENEMY_KINDS);
        memcpy(&ram[FIGHTER(who) + 1], &ROM(22, kind * 32 + 1), 23);
        rX = ram[0x53] = who * 32;
        ram[0x5B] = who - 4;
        ram[0x5A] = below(20);
    }
    if (addr == 0xF202) {
        ram[0xD7] = 0;
        ram[0x47] = 0;
        ram[0x48] = 1 + below(BATTLE_KINDS);
        if (!below(3)) while (ROM(22, 0x0F98 + ram[0x48] * 10 + 8) < 0x20) ram[0x48] = 1 + below(BATTLE_KINDS);   /* a special one */
    }
    if (addr == 0xAD7B && !below(8)) {          /* what else hardly ever comes up */
        static const uint8_t rare[] = {0x1C, 0x1C, 0x1C, 0x1C, 0x6F, 0x6F, 0x65, 0x48, 0x88, 0x01};
        rA = rare[below(sizeof rare)];
        ram[0x56] = rA == 0x1C ? 5 + !!below(3) : below(7);
        ram[0x55] = ram[0x56] == 6 ? 0x9E + below(11) : 0x96 + below(8);
        if (rA == 0x01) {                       /* the guest falls */
            ram[FIGHTER(3)] = 0xFF;
            ram[FIGHTER(3) + 1] = 0;
            ram[FIGHTER(3) + 3] = 1;
            ram[FIGHTER(3) + 4] = 0;
            ram[FIGHTER(3) + 0x11] = 6;
            put16(FIGHTER(3) + 0x18, 0x7580);
            ram[0x53] = 0x80;
            ram[FIGHTER(4)] = 1;
            ram[FIGHTER(4) + 1] = 0;
            ram[FIGHTER(4) + 0x1C] = 0x60;
            ram[0x56] = 3;
        }
    }
    for (int i = 0; i < 8 && addr == 0xAC6A; i++)           /* nobody has acted yet */
        if (ram[FIGHTER(i) + 0x1D] == 0xFF) ram[FIGHTER(i) + 0x1D] = 0;
    if (addr == 0xB75A && below(3)) {           /* one side has lost */
        int side = below(2) * 4;
        for (int i = side; i < side + 4; i++) side ? (ram[FIGHTER(i)] = 0) : (ram[FIGHTER(i) + 1] = 0x80);
        ram[0x56] = below(7);
        ram[0x47] = 0;
    }
    for (int i = 0; i < 4 && addr == 0xB75A && ram[0x56] == 6; i++)     /* the original heals them by a leftover value */
        if (ram[FIGHTER(i)]) memcpy(&ram[FIGHTER(i) + 3], &wram[0x1400 + ram[FIGHTER(i) + 0x11] * 64 + 3], 2), ram[FIGHTER(i) + 4] &= 3;
    for (int i = 0; i < 4 && (addr == 0xAD7B || addr == 0xACD6 || addr == 0xAC6A); i++) {         /* pictures of the enemies' extra parts */
        int with = 0x97C8 + (1 + below(8)) * 3;
        ram[FIGHTER(4 + i) + 0x1C] = rA == 0x5E || ram[FIGHTER(4 + i) + 0x1D] == 0x5E ? ROM(22, with) : ram[FIGHTER(4 + i) + 0x1C];
        ram[0x306 + 8 * i] = ROM(22, with + 1);
        ram[0x307 + 8 * i] = ROM(22, with + 2);
    }
    if (addr == 0xA3F8 && rA >= 0x82) for (int a = 0x58; a < 0x5E; a++) ram[a] |= 1;      /* never says "0 more" */
    if (addr == 0xA3F8) ram[0xD7] = 0;          /* (button B would change numbers of the text) */
    map(6, 22);
    map(7, 23);
    if (addr == 0xA7DA) {
        ram[0x53] = 0;
        ram[FIGHTER(0) + 1] = 0;
    }
    in_menu = battle_parts[part].menu;
    pad_seed = below(1 << 24);
    snprintf(fuzz_note, sizeof fuzz_note, " %04X A=%02X seed %u", addr, rA, seed);
    if (fuzz_rounds < 0) fprintf(stderr, "battle%s\n", fuzz_note);
    push16(0xFFF0 - 1);
    shadow[ssp].ret = 0xFFF0;
    shadow[ssp].s = rS + 2;
    ssp++;
    lookup_fn(battle_parts[part].bank, addr)();
}

/* as many as possible in this number of seconds */
void fuzz_events(void) {
    uint8_t *before = malloc(trial_state(NULL, 1));
    trial_state(before, 1);
    int level = ssp;
    time_t start = time(NULL);
    long n = 0;
    fuzzing = 2;
    do {
        if (fuzz_story == 2) run_battle();
        else run_event();
        trial_state(before, 0);
        ssp = level;
        n++;
    } while (!fuzz_set && time(NULL) - start < fuzz_rounds);
    fprintf(stderr, "%ld events\n", n);
    runtime_shutdown();
    exit(verify_report());
}

void fuzz_run(void) {
    uint8_t *before = malloc(trial_state(NULL, 1));
    trial_state(before, 1);
    int level = ssp;
    fuzzing = 1;
    for (size_t i = 0; i < sizeof targets / sizeof *targets; i++)
        for (int n = 0; n < fuzz_rounds; n++) {
            const target_t *t = &targets[i];
            if (fuzz_only && fuzz_only != t->addr) continue;
            change_variables(t->addr);
            rA = t->a0 + below(t->a1 - t->a0 + 1);
            rX = t->x0 + below(t->x1 - t->x0 + 1);
            rY = t->y0 + below(t->y1 - t->y0 + 1);
            if (t->addr == 0xE2BF) rX &= 0x38;
            fC = below(2);
            size_t l = strlen(fuzz_note);
            snprintf(fuzz_note + l, sizeof fuzz_note - l, " A=%02X X=%02X Y=%02X", rA, rX, rY);
            push16(0xFFF0 - 1);
            shadow[ssp].ret = 0xFFF0;
            shadow[ssp].s = rS + 2;
            ssp++;
            lookup_fn(30, t->addr)();
            trial_state(before, 0);
            ssp = level;
        }
    fuzzing = 0;
    fuzz_note[0] = 0;
    free(before);
}
