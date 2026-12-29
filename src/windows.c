/* Windows on top of the map.
 *
 * A window is a text whose lines are its borders and rows; its characters come
 * from another tile bank, which raster interrupts switch on for the lines that
 * the window covers. After every row of a window's text follow two bytes:
 * a value and an offset in irq_handlers, which is raised to that value. */
#include "wide.h"
#include "game.h"
#include "funcs.h"

/* ---- data in ROM ---- */
#define STATUS_WINDOW 0x9248            /* bank 0 */
#define PARTY_LINE 0xC37A               /* what the status window shows of a character */
#define PARTY_LINES 0xC616              /* the texts for 0-3 characters */
#define CONDITION_NAMES 0xC61E          /* one for each bit of the status byte */
#define PARTY_NAME 0xFF2C               /* "'s party" */
#define TEXT_BANK 0

#define status_text (&wram[0x700])      /* $6700 */
#define members_shown wram[0x707]       /* party members that are not guests */
#define member_ids (&wram[0x704])       /* the last ones of these 3 are in use */

/* ---- colours ----
 * A byte of the attribute table holds the palettes of 2x2 cells of 16x16
 * pixels. window_palettes keeps them for the whole screen, four times the
 * same two bits in each cell. */
#define window_palettes (&wram[0x600])

static void copy_map_palettes(void) {
    int cell = cell_at((camera_x + 0x40) & 0xFF80, camera_y);
    u8 to = camera_x >> 6 & 1;
    unlock_save_ram();
    for (int row = 0; row < 16; row++)
        for (int column = 0; column < 16; column++)
            window_palettes[to++] = block_palette[cell_next_to(cell, column, row)];
    lock_save_ram();
}

/* The row just printed (its first command is at the queue's start) gets palette
 * 3; the attribute bytes it touches are added to the queue. */
static void queue_palettes(void) {
    u8 cell = (cursor_y & 0x1E) << 3 | (text_column(cursor_x, text_length) + 1) >> 1;
    u16 place = vram_queue[2] << 8 | vram_queue[3];
    u8 at = vram_index;

    unlock_save_ram();
    for (int i = (text_length + 1) >> 1; i; i--) window_palettes[cell + i - 1] = 0xFF;
    lock_save_ram();

    u8 n = ((place & 3) + 3 + text_length) >> 2;
    u16 attribute = (place & 0x2C00) | 0x3C0 | (place >> 4 & 0x38) | (place >> 2 & 7);
    if (place & 0x40) cell -= 16;               /* the first cell of the attribute byte */
    if (place & 2) cell--;
    vram_queue[at++] = VRAM_BYTES;
    vram_queue[at++] = n;
    for (; n; n--, cell += 2) {
        vram_queue[at++] = attribute >> 8;
        vram_queue[at++] = attribute;
        vram_queue[at++] = (window_palettes[cell] & 0x03) | (window_palettes[(u8)(cell + 1)] & 0x0C) |
                           (window_palettes[(u8)(cell + 16)] & 0x30) | (window_palettes[(u8)(cell + 17)] & 0xC0);
        if ((attribute & 7) == 7) attribute = (attribute - 7) ^ 0x400;
        else attribute++;
    }
    vram_index = at;
}

/* sprites below the row just printed */
static void hide_covered_sprites(void) {
    u8 column = text_column(cursor_x, text_length), left = column * 8, right = (column + text_length) * 8 - 4;
    u8 top = (cursor_y & 0x1E) * 8, bottom = top + 12;
    ram[0x78] = left;                           /* for the wide picture */
    ram[0x79] = right;
    ram[0x7C] = top;
    ram[0x7D] = bottom;
    hook_sprites_covered();
    sprite_state &= ~1;
    for (int i = 0; i < 64; i++)
        if (oam[i].y < bottom && (u8)(oam[i].y + 4) >= top && oam[i].x < right && (u8)(oam[i].x + 4) >= left) oam[i].y = OAM_HIDDEN;
}

/* ---- drawing ---- */
static void send_rows(u8 end) {
    vram_index = end;
    queue_palettes();
    vram_queue[vram_index] = VRAM_END;
    send_vram_queue();
    hide_covered_sprites();
    wait_vram_request();
}

static void draw_window(void) {
    select_bank(PRG_8000, TEXT_BANK);
    do {
        wait_vram_queue();
        vram_index = 0;
        vram_index = print_row(0);
        cursor_y++;
        u8 value = rd(text_ptr), handler = rd(text_ptr + 1);
        text_ptr += 2;
        int inside = text_end != 0;             /* another line of text, not the lower border */
        if (inside) cursor_y++;
        send_rows(print_row(inside));
        if (irq_handlers[handler] < value) irq_handlers[handler] = value;
    } while (text_end);
}

#define NOTHING 0xC225                  /* raster handler: return address before 30:C226 */

/* the first window: switch from the walking picture to windows */
static void prepare_windows(void) {
    update_status();
    wait_vram_queue();
    copy_map_palettes();
    irq_lines = 0;
    sound_ram[0xF7] = 0xFF;
    wr(APU_STATUS, 0x0F);
    wait_frame();
    for (int i = 0; i < 26; i += 2) {
        irq_handlers[i] = NOTHING & 0xFF;
        irq_handlers[i + 1] = NOTHING >> 8;
    }
    irq_handlers[26] = irq_handlers[27] = 0;
    irq_lines = 0x0F;
}

void open_window(u16 text) {
    set_text(text);
    if (!irq_lines) prepare_windows();
    draw_window();
}

#define WINDOW_TEMPS 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7F, \
    0xAA, 0xAB, 0xAC, 0xAD, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7
ENTRY(f_30_C26C, .scratch = {WINDOW_TEMPS}) {
    set_text(COMMAND_WINDOW);
    prepare_windows();
    draw_window();
}
ENTRY(f_30_C3A4, .scratch = {WINDOW_TEMPS}) { open_window(rX << 8 | rA); }
ENTRY(f_30_C3B2, .scratch = {WINDOW_TEMPS}) { open_window(PSI_WINDOW); }
ENTRY(f_30_C3B9, .scratch = {WINDOW_TEMPS}) { open_window(SHOP_WINDOW); }
ENTRY(f_30_C3C0, .scratch = {WINDOW_TEMPS}) { open_window(WHO_WINDOW); }
ENTRY(f_30_C3C7, .scratch = {WINDOW_TEMPS}) { open_window(USE_WINDOW); }
ENTRY(f_30_C3CE, .scratch = {WINDOW_TEMPS}) { open_window(NAME_WINDOW); }
ENTRY(f_30_C3DF, .scratch = {WINDOW_TEMPS}) { open_window(CASH_WINDOW); }
ENTRY(f_30_C3E6, .scratch = {WINDOW_TEMPS}) { open_window(STATE_WINDOW); }
ENTRY(f_30_C3ED, .scratch = {WINDOW_TEMPS}) { open_window(SETUP_WINDOW); }

void print_status(void) {
    update_status();
    open_window(STATUS_WINDOW);
}

ENTRY(f_30_C3D5, .scratch = {WINDOW_TEMPS}) { print_status(); }

/* Most messages use a wide text box. A few long ones in the list have been laid
 * out for a narrower one further right. */
#define NARROW_MESSAGES 0xBF6C          /* bank 19 */
#define NARROW_BOX 0x9689
#define WIDE_BOX 0x926A

void open_text_box(void) {
    for (int i = 0; i < 40; i += 2)
        if (rd(NARROW_MESSAGES + i) == message_high && rd(NARROW_MESSAGES + i + 1) == message_low) {
            box_x = 10;
            open_window(NARROW_BOX);
            return;
        }
    box_x = 2;
    open_window(WIDE_BOX);
}

ENTRY(f_30_C3A0, .scratch = {WINDOW_TEMPS}) { open_text_box(); }

void close_windows(void) {
    draw_map();
    stop_motion();
    vram_request = 1;
    sound_ram[0xF7] = 0;
}

ENTRY(f_30_C3F4, .keeps = CARRY | ZERO | NEGATIVE, .scratch = {MAP_TEMPS}) { close_windows(); }

/* ---- the party's status ----
 * A text for each member is built in RAM; the window calls them. */
static int is_member(u8 id) { return id && id < FIRST_GUEST; }

static u8 *copy_text(u8 *to, u16 from, int n) {
    while (n--) *to++ = rd(from++);
    return to;
}

/* a "print from memory" command: border or format bytes, then a place in the Character */
static u8 *copy_field(u8 *to, int field, u16 character_address) {
    u16 from = PARTY_LINE + field * 5;
    to = copy_text(to, from, 3);
    u16 address = rd16(from + 3) + character_address;
    *to++ = address;
    *to++ = address >> 8;
    return to;
}

static u8 *member_text(u8 *to, u8 id) {
    u16 address = 0x7400 + id * 64;
    u8 status = character(id)->status;
    for (int field = 0; field < 4; field++) to = copy_field(to, field, address);    /* name, HP, PP, level */
    if (status) {
        int bit = 7;
        while (!(status >> bit & 1)) bit--;
        to = copy_text(to, PARTY_LINE + 30, 5);         /* a call of the condition's name */
        to = copy_text(to, CONDITION_NAMES + bit * 2, 2);
        return copy_text(to, PARTY_LINE + 27, 3);
    }
    to = copy_field(to, 4, address);                    /* experience */
    return copy_text(to, PARTY_LINE + 25, 5);
}

static void set_address(u8 *to, u16 address) {
    to[0] = address;
    to[1] = address >> 8;
}

void update_status(void) {
    int n = 0;
    u8 *to = status_text + 0x10;
    unlock_save_ram();
    for (int i = 0; i < 4 && n < 3; i++)
        if (is_member(party[i])) {
            to = member_text(to, party[i]);
            n++;
        }
    members_shown = n;
    for (int i = 0; i < 3; i++) member_ids[i] = 0;
    for (int i = 0, k = 3 - n; i < 4 && k < 3; i++)
        if (is_member(party[i])) member_ids[k++] = party[i];

    /* heading: the leader's name, with more than one member followed by "'s party" */
    status_text[0] = 4;
    set_address(status_text + 1, rd16(PARTY_LINES + n * 2));
    status_text[10] = 4;
    set_address(status_text + 11, status_text[0x13] | status_text[0x14] << 8);
    status_text[13] = n >= 2 ? 4 : 0;
    set_address(status_text + 14, PARTY_NAME);
    lock_save_ram();
}

ENTRY(f_30_C542, .scratch = {0x60, 0x61}) { update_status(); }

ENTRY(f_30_C665, .keeps = A | X | Y | CARRY) {
    temp = 0x7400 + rA * 64;
    rA = temp >> 8;
    fC = 0;
}

/* print the status window again where it is open; A = bank to leave at $8000 */
static void refresh_status(u8 bank) {
    select_bank(PRG_8000, TEXT_BANK);
    print_at(STATUS_WINDOW);
    for (;;) {
        text_ptr += 2;
        if (!text_end) break;
        print_line_with_marks();
    }
    cursor_y++;
    print_line();
    select_bank(PRG_8000, bank);
    restore_queue(32);
}

void update_open_status(void) {
    backup_queue();
    update_status();
    refresh_status(bank_shadow[PRG_8000]);
}

ENTRY(f_30_C43F, .scratch = {WINDOW_TEMPS}) { update_open_status(); }
ENTRY(f_30_C444, .scratch = {WINDOW_TEMPS}) { refresh_status(rA); }

/* ---- after and during battles ----
 * The first four fighters at $0600, 32 bytes each, are the party. */
void save_fighters(u8 status_kept) {
    unlock_save_ram();
    for (int i = 0; i < 4; i++) {
        const u8 *fighter = &ram[0x600 + i * 32];
        if (!fighter[0]) continue;
        u8 *c = &wram[(fighter[0x18] | fighter[0x19] << 8) - 0x6000];
        c[1] = fighter[1] & status_kept;
        for (int k = 0; k < 4; k++) c[0x14 + k] = fighter[3 + k];       /* HP, PP */
    }
    lock_save_ram();
    update_open_status();
}

ENTRY(f_30_C406, .scratch = {WINDOW_TEMPS}) { save_fighters(0xFF); }
ENTRY(f_30_C408, .scratch = {WINDOW_TEMPS}) { save_fighters(rA); }

ALSO(f_30_C274, f_30_C2B3, f_30_C306, f_30_C322, f_30_C442, f_30_C46E, f_30_C62E, f_30_C637, f_30_CB38, f_30_FEBD,
     f_19_BF43, f_25_A2B3, f_25_A31E)
