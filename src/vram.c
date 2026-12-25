/* Video memory can only be written between two pictures. The game puts commands
 * into vram_queue and sets vram_request; the frame interrupt runs them. */
#include "game.h"

static u8 at;                   /* position in vram_queue; wraps at 256 like the original */

static u8 next(void) { return vram_queue[at++]; }

static void set_address(void) {
    wr(PPUADDR, next());
    wr(PPUADDR, next());
}

static void write_tiles(void) {
    int n = next();
    set_address();
    while (n--) wr(PPUDATA, next());
}

static void write_palette(void) {
    wr(PPUADDR, 0x3F);
    wr(PPUADDR, 0x00);
    for (int i = 0; i < 32; i++) wr(PPUDATA, palette[i]);
    /* leave the palette's address range, which would show as a flicker */
    wr(PPUADDR, 0x3F);
    wr(PPUADDR, 0x00);
    wr(PPUADDR, 0x00);
    wr(PPUADDR, 0x00);
}

/* Read 5 tiles of any picture bank into text_buffer. */
static void read_chr(void) {
    u8 old_select = mmc3_select, old_4 = bank_shadow[4], old_5 = bank_shadow[5];
    u8 bank = next();
    select_bank(4, bank);
    select_bank(5, bank + 1);
    set_address();
    rd(PPUDATA);                /* the first read returns old data */
    for (int i = 0; i < 0x50; i++) text_buffer[i] = rd(PPUDATA);
    select_bank(5, old_5);
    select_bank(4, old_4);
    mmc3_select = old_select;
    wr(MMC3_SELECT, old_select | mmc3_mode);
}

void run_vram_queue(void) {
    at = vram_index;
    for (;;) {
        u8 command = vram_queue[at];
        if (command & VRAM_PAUSE) {
            vram_queue[at] = command &= ~VRAM_PAUSE;
            if (command != VRAM_END) break;
        }
        if (command == VRAM_END) { vram_request = 0; break; }
        at++;
        switch (command) {
        case VRAM_NOP: break;
        case VRAM_SKIP: { u8 n = next(); at += n; break; }
        case VRAM_JUMP: at = vram_queue[at]; break;
        case VRAM_PALETTE: write_palette(); break;
        case VRAM_ROW: write_tiles(); break;
        case VRAM_COLUMN:
            wr(PPUCTRL, ppu_ctrl | 4);          /* address steps by 32 */
            write_tiles();
            while (vram_queue[at] == VRAM_COLUMN) { at++; write_tiles(); }
            wr(PPUCTRL, ppu_ctrl);
            break;
        case VRAM_BYTES:
            for (int n = next(); n; n--) { set_address(); wr(PPUDATA, next()); }
            break;
        case VRAM_FILL: {
            int n = next();
            set_address();
            u8 value = next();
            while (n--) wr(PPUDATA, value);
            break;
        }
        case VRAM_READ: {
            int n = next();
            set_address();
            rd(PPUDATA);
            while (n--) vram_queue[at++] = rd(PPUDATA);
            break;
        }
        case VRAM_READ_CHR: read_chr(); break;
        default: fatal("bad command %02X in the video queue", command);
        }
    }
    vram_index = at;
}
ALSO(f_30_F7CA, f_30_F8D7, f_30_F8DB, f_30_F8E5, f_30_F8ED, f_30_F916, f_30_F923, f_30_F93C, f_30_F95C, f_30_F97C,
     f_30_F99F, f_30_F9EF)

void send_vram_queue(void) {
    vram_index = 0;
    vram_request = 0x80;
}

/* copy 32 bytes of commands from ROM (address in X, Y) and start them */
static void send_commands(u16 from) {
    wait_vram_queue();
    temp = from;
    for (int i = 0; i < 32; i++) vram_queue[i] = rd(from + i);
    send_vram_queue();
}

ENTRY(f_30_F732, .keeps = X | CARRY | OVERFLOW_FLAG) { send_commands(rX | rY << 8); }

/* fill both screens with tile 0, 128 bytes per frame */
void clear_name_tables(void) {
    wait_vram_queue();
    vram_queue[0] = VRAM_FILL;
    vram_queue[1] = 0x80;
    vram_queue[4] = 0;
    vram_queue[5] = VRAM_END;
    for (u16 a = 0x2000; a < 0x2800; a += 0x80) {
        vram_queue[2] = a >> 8;
        vram_queue[3] = a & 0xFF;
        send_vram_queue();
        wait_vram_queue();
    }
    vram_queue[2] = 0x28;
    vram_queue[3] = 0;
}

ENTRY(f_30_FD80, .keeps = Y) { clear_name_tables(); }

/* the queue's bytes 68-99 are used by two programs at once: put them aside and back */
void backup_queue(void) {
    for (int i = 0; i < 32; i++) queue_backup[i] = vram_queue[0x44 + i];
}

void restore_queue(int n) {
    for (int i = 0; i < n; i++) vram_queue[0x44 + i] = queue_backup[i];
}

ENTRY(f_30_FEA2, .keeps = Y | CARRY | OVERFLOW_FLAG) { backup_queue(); }
ENTRY(f_30_FEB1, .keeps = Y | CARRY | OVERFLOW_FLAG) { restore_queue(32); }
ENTRY(f_30_FEB3, .keeps = Y | CARRY | OVERFLOW_FLAG) { restore_queue(rX ? rX : 256); }
