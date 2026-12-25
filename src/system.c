/* Frame interrupt, bank switching, controllers, clock and waiting. */
#include "game.h"
#include "funcs.h"

/* ---- banks ---- */
void select_bank(u8 slot, u8 bank) {
    mmc3_select = slot;
    bank_shadow[slot] = bank;
    wr(MMC3_SELECT, slot | mmc3_mode);
    wr(MMC3_BANK, bank);
}

ENTRY(f_30_FFD0, .keeps = A | X | Y | CARRY | ZERO | NEGATIVE | OVERFLOW_FLAG) {
    select_bank(rX, rA);
    NZ(rA);
}

void map_sound_banks(void) {
    select_bank(PRG_8000, sound_bank);
    select_bank(PRG_A000, 29);
}

ENTRY(f_30_FFC5, .keeps = Y | CARRY | OVERFLOW_FLAG) { map_sound_banks(); }

/* The battery-backed RAM is write protected except during a change. */
void unlock_save_ram(void) { wr(MMC3_WRAM, 0x80); }
void lock_save_ram(void) { wr(MMC3_WRAM, 0xC0); }

ENTRY(f_30_FDE7, .keeps = X | Y | CARRY | OVERFLOW_FLAG) { unlock_save_ram(); }
ENTRY(f_30_FDED, .keeps = X | Y | CARRY | OVERFLOW_FLAG) { lock_save_ram(); }

/* ---- waiting ---- */
void wait_vram_queue(void) {
    while (vram_request | motion_frames) wait_for_interrupt();
}

ENTRY(f_30_FD33, .keeps = A | X | Y | CARRY | ZERO | NEGATIVE | OVERFLOW_FLAG, .waits = 1) {
    wait_vram_queue();
    rA = 0;
    NZ(rA);
}

void wait_vram_request(void) {
    while (vram_request) wait_for_interrupt();
}

ENTRY(f_30_FD4A, .keeps = A | X | Y | CARRY | ZERO | NEGATIVE | OVERFLOW_FLAG, .waits = 1) {
    wait_vram_request();
    rA = 0;
    NZ(rA);
}

void wait_frame(void) {
    nmi_state = 1;
    while (nmi_state) wait_for_interrupt();
}

ENTRY(f_30_FD41, .keeps = A | X | Y | CARRY | ZERO | NEGATIVE | OVERFLOW_FLAG, .waits = 1) {
    wait_frame();
    rA = 0;
    NZ(rA);
}

void wait_frames(int n) { while (n--) wait_frame(); }

/* X = number of frames */
ENTRY(f_30_FD3A, .keeps = A | X | Y | CARRY | ZERO | NEGATIVE | OVERFLOW_FLAG) {
    wait_frames(rX ? rX : 256);
    rX = 0;
    rA = 0;
    NZ(rX);
}

/* until a button is pressed on the first controller */
u8 wait_button(void) {
    pressed_latch[0] = 0;
    while (!pressed_latch[0]) wait_for_interrupt();
    u8 buttons = pressed_latch[0];
    pressed_latch[0] = 0;
    return buttons;
}

ENTRY(f_30_FD4F, .keeps = A | X | Y | CARRY | ZERO | NEGATIVE | OVERFLOW_FLAG, .waits = 1) {
    rA = wait_button();
    NZ(rA);
}

void wait_for_a_or_b(void) {
    pressed_latch[0] = 0;
    u8 buttons;
    do {
        wait_frame();
        buttons = pressed_latch[0];
        pressed_latch[0] = 0;
    } while (!(buttons & (BUTTON_A | BUTTON_B)));
}

ENTRY(f_30_F29E) { wait_for_a_or_b(); }

void play_music(u8 song) {
    if (song != music_playing) music_request = song;
    wait_frame();
}

ENTRY(f_30_FD28, .keeps = A | X | Y | CARRY | ZERO | NEGATIVE | OVERFLOW_FLAG) {
    fC = rA >= music_playing;
    play_music(rA);
    rA = 0;
    NZ(rA);
}

/* ---- controllers ---- */
static u8 read_pad(int port) {
    u8 normal = 0, expansion = 0;
    wr(JOY1, 1);
    wr(JOY1, 0);
    for (int i = 0; i < 8; i++) {
        u8 r = rd(JOY1 + port);
        normal = normal << 1 | (r & 1);
        expansion = expansion << 1 | (r >> 1 & 1);
    }
    return normal | expansion;
}

static void read_controllers(void) {
    for (int port = 1; port >= 0; port--) {
        u8 first = read_pad(port), now = read_pad(port);
        if (now != first) now = held[port];     /* disturbed by the drum samples */
        pressed[port] = (now ^ held[port]) & first;
        held[port] = now;
    }
}

ENTRY(f_30_FE4B, .scratch = {0xC0, 0xC1}) { read_controllers(); }

/* ---- play time ---- */
static void count_play_time(void) {
    if (pressed[0]) idle_time = 0;
    else if (idle_time >= 42) return;
    if (++play_time[0]) return;
    idle_time++;
    if (++play_time[1] == 0) play_time[2]++;
}

ENTRY(f_30_FE86, .keeps = X | Y | OVERFLOW_FLAG) { count_play_time(); }

/* ---- start ---- */
static void init_memory(void) {
    hook_sprites_cleared();
    for (int i = 0; i < 0x100; i++) ram[i] = 0;
    for (int i = 0; i < 64; i++) oam[i].y = OAM_HIDDEN;
    ppu_ctrl = 0x08;            /* sprites use the second pattern table */
    wr(PPUCTRL, ppu_ctrl);
    mmc3_mode = 0x80;           /* background: four 1 KB banks */
    wr(MMC3_SELECT, mmc3_mode);
    ppu_mask = 0x18;            /* show background and sprites */
    wr(PPUMASK, ppu_mask);
    wr(MMC3_MIRROR, 0);
}

ENTRY(f_30_FCEE) { init_memory(); }

static void init_sound(void) {
    sound_bank = 28;
    for (int i = 0; i < 0x100; i++) sound_ram[i] = 0;
    map_sound_banks();
    call_6502(0x8006);
}

ENTRY(f_30_FD14) { init_sound(); }

/* ---- frame interrupt ---- */
/* Prepare the first raster interrupt: the counter is loaded by raising the
 * PPU's address line 12 twice. */
static void start_raster_irq(void) {
    wr(MMC3_IRQ_LINES, 0xFF);
    wr(MMC3_IRQ_RELOAD, 0xFF);
    for (int i = 0; i < 5; i++) {
        u8 half = i & 1 ? 0x10 : 0;
        wr(PPUADDR, half);
        wr(PPUADDR, half);
    }
    wr(MMC3_IRQ_LINES, irq_lines);
    wr(MMC3_IRQ_RELOAD, irq_lines);
    wr(MMC3_IRQ_ON, irq_lines);
    irq_active = irq_lines;
    irq_index = 0;
    fI = 0;
    IRQ_CHECK();
}

static void animate_tiles(void) {
    if (!tile_animation) return;
    u8 bank = 0x44 | (tile_animation >> 1 & 3);
    select_bank(2, bank);
    select_bank(3, bank);
    tile_animation--;
}

static void run_motion(void) {
    if (sprite_state & 0x80) return;    /* the list is being changed */
    motion_steps = motion_flags & 0x3F;
    if (motion_frames == 0) {
        shuffle_sprites();
        return;
    }
    if (motion_steps >= motion_frames) motion_steps = motion_frames - 1;
    motion_frames -= motion_steps + 1;
    move_and_draw_sprites();
}

static void frame_interrupt(void) {
    /* in vertical blank */
    wr(OAMADDR, 0);
    wr(OAMDMA, 2);
    if (vram_request) {
        int start = motion_frames == 0;
        if (start) motion_frames = vram_request & 0x7F;
        run_vram_queue();
    }
    if (irq_lines) start_raster_irq();
    wr(PPUSCROLL, scroll_x);
    wr(PPUSCROLL, scroll_y);
    wr(PPUCTRL, ppu_ctrl);
    wr(PPUMASK, ppu_mask);

    nmi_state = 0x80;
    u8 old_select = mmc3_select, old_8000 = bank_shadow[PRG_8000], old_a000 = bank_shadow[PRG_A000];
    animate_tiles();
    map_sound_banks();
    call_6502(0x8000);
    run_motion();
    select_bank(PRG_A000, old_a000);
    select_bank(PRG_8000, old_8000);
    mmc3_select = old_select;           /* the interrupted code may be between select and write */
    wr(MMC3_SELECT, old_select | mmc3_mode);

    read_controllers();
    pressed_latch[0] |= pressed[0];
    pressed_latch[1] |= pressed[1];
    count_play_time();
    if (nmi_call[0]) call_6502(0x00D7);
    nmi_state = 0;
}

ENTRY(f_30_F79F, .keeps = A | X | Y, .interrupt = 1,
      .scratch = {0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF,
                  SOUND_TEMPS}) {
    u8 a = rA, x = rX, y = rY;
    rd(PPUSTATUS);
    if (!(nmi_state & 0x80)) frame_interrupt();     /* else the last one is still running */
    rA = a;
    rX = x;
    rY = y;
}
ALSO(f_30_F7E5)
