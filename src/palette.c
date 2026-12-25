/* Fading, flashing and other effects with the whole picture. */
#include "game.h"
#include "funcs.h"
#include "events.h"

#define BLACK 0x0F

/* colours: b4-5 brightness, b0-3 hue */
static u8 darker(u8 colour) { return colour < 0x10 ? BLACK : colour - 0x10; }

void show_palette(int frames) {
    vram_queue[0] = VRAM_PALETTE;
    vram_queue[1] = VRAM_END;
    send_vram_queue();
    while (frames--) wait_frame();
}

ENTRY(f_30_EEB5, .keeps = Y) { show_palette(rX); }
ENTRY(f_30_EEB3, .keeps = Y) { show_palette(1); }

void save_palette(void) {
    wait_vram_queue();
    for (int i = 0; i < 32; i++) other_palette[i] = palette[i];
}

void restore_palette(void) {
    wait_vram_queue();
    for (int i = 0; i < 32; i++) palette[i] = other_palette[i];
}

ENTRY(f_30_EE8E, .keeps = Y) { save_palette(); }
ENTRY(f_30_EE7F, .keeps = Y) { restore_palette(); }

void restore_and_show_palette(void) {
    restore_palette();
    show_palette(1);
}

ENTRY(f_30_EEB0, .keeps = Y) { restore_and_show_palette(); }

/* slow at first */
void fade_to_black(void) {
    for (int n = 5; n > 1; n--) {
        for (int i = 0; i < 32; i++) palette[i] = darker(palette[i]);
        show_palette(n);
    }
}

void fade_out(void) {
    save_palette();
    fade_to_black();
}

ENTRY(f_30_EDDF) { fade_to_black(); }
ENTRY(f_30_EDDC) { fade_out(); }

/* one step nearer to other_palette */
static u8 nearer(u8 from, u8 to) {
    if (from == to) return from;
    if ((from ^ to) & 0x0F) {
        if ((to & 0x0F) < 0x0D) return (from & 0x30) | (to & 0x0F);
        return darker(from);
    }
    return from > to ? darker(from) : from + 0x10;
}

void fade_in(void) {
    wait_vram_queue();
    for (int n = 5; n > 1; n--) {
        for (int i = 0; i < 32; i++) palette[i] = nearer(palette[i], other_palette[i]);
        show_palette(n);
    }
}

ENTRY(f_30_EE33) { fade_in(); }
ENTRY(f_30_EE30) { fade_in(); }

void fade_all_to(u8 colour) {
    wait_vram_queue();
    for (int i = 0; i < 32; i++) other_palette[i] = colour;
    fade_in();
}

ENTRY(f_30_EE21) { fade_all_to(rA); }

void fill_palette(u8 colour) {
    for (int i = 0; i < 32; i++) palette[i] = colour;
    show_palette(1);
}

ENTRY(f_30_EE03, .keeps = Y) { fill_palette(rA); }

void flash_to(u8 colour) {
    save_palette();
    fill_palette(colour);
}

ENTRY(f_30_EDFE) { flash_to(rA); }

void set_backdrop(u8 colour) {
    wait_vram_queue();
    for (int i = 0; i < 32; i += 4) palette[i] = colour;
    show_palette(1);
}

ENTRY(f_30_EE0E) { set_backdrop(rA); }

/* 32 colours at an address */
void load_palette(u16 a) {
    wait_vram_queue();
    for (int i = 0; i < 32; i++) palette[i] = rd(a + i);
    show_palette(1);
}

ENTRY(f_30_EE9D) { load_palette(temp = rX << 8 | rA); }

/* ---- picture position ---- */
void set_scroll(u8 x, u8 y) {
    wait_vram_queue();
    motion[0] = motion[1] = 0;
    irq_lines = 0;
    ppu_ctrl &= ~3;
    scroll_x = x;
    scroll_y = y;
    wait_frame();
}

ENTRY(f_30_EECC, .keeps = X | Y) { set_scroll(rX, rY); }
ENTRY(f_30_EEC8, .keeps = X | Y) {
    set_scroll(0, 0);
    rX = rY = 0;
}

void shake(void) {
    wait_vram_queue();
    scroll_x ^= 4;
    wait_frame();
}

ENTRY(f_30_EEE4, .keeps = X | Y) { shake(); }

void darken_background(void) {
    for (int i = 0; i < 16; i++)
        if (i != 14) palette[i] = darker(palette[i]);
    show_palette(1);
}

/* One event makes the ground shake now and then. */
void earthquake(void) {
    if (!(event_flags[0x1F] & 0x80) || random() & 0xC0) return;
    save_palette();
    darken_background();
    for (int i = 0; i < 10; i++) {
        sound_ram[0xF0] = 7;
        shake();
    }
    restore_palette();
    show_palette(1);
}

ENTRY(f_30_EEF0, .scratch = {0x60}) { earthquake(); }

/* ---- CHR banks ---- */
/* at this address: a bank for each of the 6 picture windows, 0 = keep */
void set_picture_banks(u16 a) {
    for (int slot = 5; slot >= 0; slot--) {
        u8 bank = rd(a + slot);
        if (bank) select_bank(slot, bank);
    }
}

ENTRY(f_30_CEE8) { set_picture_banks(temp = rX << 8 | rA); }

/* 2 KB of CHR bank `bank` to work RAM, 64 bytes per frame */
void read_picture_rom(u16 to, u8 bank) {
    wait_vram_queue();
    select_bank(1, bank);
    vram_queue[0] = VRAM_READ;
    vram_queue[1] = 64;
    vram_queue[0x44] = VRAM_END;
    for (int i = 0; i < 32; i++, to += 64) {
        u16 from = 0x1800 + i * 64;
        vram_queue[2] = from >> 8;
        vram_queue[3] = from;
        send_vram_queue();
        wait_vram_queue();
        unlock_save_ram();
        for (int k = 0; k < 64; k++) wr(to + k, vram_queue[4 + k]);
        lock_save_ram();
    }
    vram_queue[2] = 0x20;
    vram_queue[3] = 0;
}

ENTRY(f_30_CE08, .scratch = {0x60, 0x61}) { read_picture_rom(rX << 8 | rA, rY); }
ENTRY(f_30_CE02, .scratch = {0x60, 0x61}) { read_picture_rom(0x6C00, 0x5E); }

static void queue_64(u8 command, u16 address) {
    wait_vram_queue();
    vram_queue[0] = command;
    vram_queue[1] = 64;
    vram_queue[2] = address >> 8;
    vram_queue[3] = address;
    vram_queue[0x44] = VRAM_END;
    send_vram_queue();
}

/* 1 KB from PPU address 0 into the first name table */
void load_picture(void) {
    for (int i = 0; i < 16; i++) {
        queue_64(VRAM_READ, i * 64);
        queue_64(VRAM_ROW, 0x2000 + i * 64);
    }
}

ENTRY(f_30_CE6D, .scratch = {0x60, 0x61, 0x64, 0x65, 0x68}) { load_picture(); }

ENTRY(f_30_CED3, .keeps = A | X | Y | CARRY) { select_bank(rX = PRG_A000, rA = 19); }
ENTRY(f_30_CEDA, .keeps = A | X | Y | CARRY) { select_bank(rX = PRG_A000, rA = 23); }
ENTRY(f_30_CEE1, .keeps = A | X | Y | CARRY) { select_bank(rX = PRG_8000, rA = 20); }

ALSO(f_30_CEB2, f_30_EDE1, f_30_EE35, f_30_EF1B)
