/* Raster interrupts: the picture changes while it is being drawn.
 *
 * irq_lines says after how many lines the first one comes. irq_handlers lists
 * what they do, as return addresses of the original's functions, up to a 0.
 * Each says how many lines later the next one comes.
 *
 * What is written appears from the next pixel on, so the moment matters. pass()
 * lets as many CPU cycles go by as the original needed; there are 3 pixels in
 * each and 113.7 in a line. */
#include "game.h"
#include "funcs.h"
#include "battle.h"

static void pass(int n) { CYC(n); }

/* The next interrupt comes after so many lines. The original waited here
 * until the line was drawn. */
static void next_after(u8 lines) {
    wr(MMC3_IRQ_LINES, lines);
    pass(34);
}

/* one of the 4 KB of tiles of the background */
static void switch_tiles(u8 slot, u8 bank) {
    pass(4);
    wr(MMC3_SELECT, slot | mmc3_mode);
    pass(4);
    wr(MMC3_BANK, bank);
}

/* ---- windows ----
 * Each line of a window has an interrupt, but none of them does anything. */
static void nothing(void) { ram[0x100] = 0x0F; }

/* ---- battles ----
 * See enemy_pictures in battle.h. The outer lines, the middle, the outer lines
 * again, then the windows below. While an enemy appears or vanishes, split_mode
 * says where it is shown now, and split_shown how large the middle is. */
#define LAST_LINES 0xC8

/* all: also pictures with b7 */
static void show_tiles(int all) {
    for (int i = 0; i < 4; i++) {
        u8 bank = enemy_pictures[i];
        pass(all ? 5 : bank & 0x80 ? 7 : 6);
        switch_tiles(2 + i, all ? bank & 0x7F : bank & 0x80 ? NO_PICTURE : bank);
        pass(2);
    }
}

static void outer_lines(void) {
    pass(17);
    next_after(split_shown + 2);
    int all = !(split_mode & 0x80);
    pass(all ? 6 : 5);
    show_tiles(all);
}

static void middle_lines(void) {
    pass(19);
    next_after((0x23 - split_shown) * 2);
    int all = !(split_mode & 0x40);
    pass(all ? 5 : 6);
    show_tiles(all);
}

static void below_enemies(void) {
    split_shown = next_split;
    pass(18);
    next_after(LAST_LINES);
    pass(4);
    wr(MMC3_IRQ_OFF, 0);
    for (int i = 0; i < 4; i++) {
        pass(3);
        switch_tiles(2 + i, bank_shadow[2 + i]);
        pass(2);
    }
}

/* ---- the scene of the last battle ----
 * The ground stands still below the picture that scrolls. */
#define GROUND 0x241F                   /* in the name table */

static void hold_ground(void) {
    pass(41);
    rd(PPUSTATUS);
    pass(4);
    wr(PPUADDR, GROUND >> 8);
    pass(4);
    wr(PPUADDR, GROUND & 0xFF);
}

/* ---- all of them ---- */
enum { NOTHING = 0xC225, OUTER_LINES = 0xED21, MIDDLE_LINES = 0xED61, BELOW_ENEMIES = 0xED9A, SCENE_GROUND = 0xEDCA };

static void run_handler(u16 address) {
    switch (address) {
    case NOTHING: nothing(); return;
    case OUTER_LINES: outer_lines(); return;
    case MIDDLE_LINES: middle_lines(); return;
    case BELOW_ENEMIES: below_enemies(); return;
    case SCENE_GROUND: hold_ground(); return;
    }
    fatal("no raster handler %04X", address);
}

static void raster_interrupt(void) {
    pass(29);
    wr(MMC3_IRQ_OFF, 0);
    pass(21);
    wr(MMC3_IRQ_ON, 0);
    pass(6);
    run_handler(irq_handlers[irq_index] | irq_handlers[irq_index + 1] << 8);
    wr(MMC3_SELECT, mmc3_select | mmc3_mode);       /* the interrupted code may be between select and write */
    irq_index += 2;
    if (!irq_handlers[irq_index + 1]) {
        wr(MMC3_IRQ_OFF, 0);
        irq_active = 0;
    }
}

ENTRY(f_30_FE13, .keeps = A | X | Y, .interrupt = 1) { raster_interrupt(); }

ALSO(f_30_C218, f_30_C226, f_30_ED22, f_30_ED2E, f_30_ED62, f_30_ED6F, f_30_ED9B, f_30_EDCB, f_30_FE3A)
