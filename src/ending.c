/* The pictures before the last battle and after it, and the credits. */
#include "wide.h"
#include "game.h"
#include "funcs.h"
#include "events.h"

/* ---- the scene in the cave: bank 20 ----
 * A tall picture, 60 rows of 16 pixels in 4 screens, moves up or down. The rows
 * come from picture ROM; the screen has room for 15 of them. */
#define TALL_PICTURE 0x54               /* CHR bank */
#define ROWS 60
#define ROWS_SHOWN 11
#define SCENE_BANKS 0x99F9
#define FLASH_COLOURS 0x9A05
#define SCENE_RASTER 0x9A09
#define SCENE_COLOURS 0x9A0D
#define SCENE_PARTY 0x9A2D
#define SCENE_SPRITES 0x9A3D
/* moves: pairs of bytes, see play_moves */
#define BEFORE_BATTLE 0x99C2
#define ENEMY_LEAVES 0x99D5
#define SHIP_SHAKES 0x99E0
#define SHIP_LEAVES 0x99E9

#define top_row ram[0x6A]
#define SCENE_TEMPS 0x36, 0x37, 0x38, 0x39, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E

/* one row with its colours */
static void draw_row(u8 row, u8 name_table) {
    u8 page = row / 15, y = row % 15;
    u16 tiles = 0x6000 + (page & 3) * 0x400 + y * 64, colours = (tiles & 0xFC00) + 0x3C0 + y / 2 * 8;
    u8 *q = vram_queue;
    wait_vram_queue();
    q[0] = VRAM_ROW;
    q[1] = 64;
    q[2] = (tiles >> 8 & 3) | name_table;
    q[3] = tiles;
    for (int i = 0; i < 64; i++) q[4 + i] = page < 4 ? rd(tiles + i) : 0;
    q += 68;
    q[0] = VRAM_ROW;
    q[1] = 8;
    q[2] = (colours >> 8 & 3) | name_table;
    q[3] = colours;
    for (int i = 0; i < 8; i++) q[4 + i] = page < 4 ? rd(colours + i) : 0;
    q[12] = VRAM_END;
    vram_index = 0;
}

static void show_row(u8 row, u8 name_table) {
    draw_row(row, name_table);
    vram_request = 0x80;
}

static void show_scene(u8 row) {
    hook_scene_drawn();
    top_row = row;
    play_music(0x0B);
    set_scroll(0xFC, row * 16);
    hide_sprites();
    wait_vram_queue();
    for (int i = 0; i < 16; i++) sprite_list[64 + i] = rd(SCENE_SPRITES + i);
    pose_party(SCENE_PARTY);
    read_picture_rom(0x6000, TALL_PICTURE);
    read_picture_rom(0x6800, TALL_PICTURE + 2);
    set_picture_banks(SCENE_BANKS);
    vram_request = 1;
    for (int i = 4; i >= 0; i--) show_row(i, 0x20);         /* below the raster split: the ground */
    for (int i = ROWS_SHOWN; i >= 0; i--) show_row(row + i, 0x24);
    for (int i = 0; i < 4; i++) irq_handlers[i] = rd(SCENE_RASTER + i);
    irq_lines = 0x9F;
    for (int i = 0; i < 32; i++) other_palette[i] = rd(SCENE_COLOURS + i);
    fade_in();
}

ENTRY(f_20_9920, .scratch = {SCENE_TEMPS}) { show_scene(rA); }

enum { MOVE = 0x80, UPWARDS = 0x40, FASTER = 0x20, SHAKE = 0x04, FLASH = 0x03 };

/* by one pixel, if the picture goes on there */
static void move_scene(u8 how) {
    if (!(how & MOVE)) return;
    wait_vram_queue();
    u8 within = scroll_y & 15;
    if (how & UPWARDS) {
        if (within == 0) {
            u8 row = top_row - 1;
            if (row < 5) return;
            top_row = row;
            show_row(row, 0x24);
        }
        scroll_y = scroll_y ? scroll_y - 1 : 239;
    } else {
        if (within == 15) {
            u8 row = top_row + 1;
            if (row >= ROWS) return;
            top_row = row;
            show_row(row + 10, 0x24);
        }
        scroll_y = scroll_y >= 239 ? scroll_y - 239 : scroll_y + 1;
    }
}

/* pairs of bytes: number of frames, 0 = end; what happens in them */
static void play_moves(u16 moves) {
    u8 speed = 0;
    u8 frames;
    while ((frames = rd(moves++))) {
        u8 how = rd(moves++);
        if (how & FASTER) speed = speed << 1 | 1;
        if (how & FLASH) {
            set_backdrop(rd(FLASH_COLOURS + (how & FLASH)));
            wait_frame();
            set_backdrop(0x0F);
        }
        for (; frames; frames--) {
            wait_frame();
            if (speed || !(frames & 3))
                for (int n = speed / 2; n >= 0; n--) move_scene(how);
            if (how & SHAKE && frames & 1) {
                scroll_x ^= 2;
                noise_request = 10;
            }
        }
    }
}

ENTRY(f_20_97D6, .scratch = {SCENE_TEMPS}) { play_moves(rX << 8 | rA); }

/* The party goes to meet the last enemy. */
void show_last_scene(void) {
    fade_all_to(0x38);
    show_scene(5);
    play_moves(BEFORE_BATTLE);
    play_music(0xFF);
    wait_frames(180);
    flash_to(0x0F);
    irq_lines = 0;
    read_picture_rom(0x6C00, 0x5E);
    place_party();
}

ENTRY(f_20_9779, .waits = 1, .scratch = {SCENE_TEMPS, MAP_TEMPS, OBJECT_TEMPS}) { show_last_scene(); }

/* ---- the credits: bank 26 ----
 * A list of commands, one byte and its operands. */
#define CREDITS 0xA2D3
#define PLAYER_NAME 0x708               /* messages */
#define PLAYER_WORD 0x466               /* a title; the original has no texts for them */
#define CREDIT_SPRITE_COLOURS 0xA2C3
#define position hero_ptr
#define laps respawn_place
#define steps_left ram[0x5B]            /* of a movement that a quick save interrupted */
enum {
    THE_END, MOVE_SPRITES, WAIT_FOR_BUTTON, CLEAR_PICTURE, PICTURE_BANKS, DRAW_COLUMN, DRAW_COLOURS, SET_COLOURS, GO_TO,
    SHOW_SPRITE, CHANGE_SPRITE, PLAY_SONG, SPRITE_BANK, ALL_BANKS, BEGIN_LAPS, NEXT_LAP, HIDE_SPRITE, SHOW_MESSAGE,
    SHOW_TEXT, SHOW_COLOURS, CREDIT_COMMANDS
};

static u8 operand(int i) { return rd(position + i); }
static u16 operand_16(int i) { return rd16(position + i); }

/* ---- widescreen ----
 * At the end 19 groups walk through the picture. The original lets each appear
 * 56 pixels left of it and hides it when it has passed the right edge; then
 * nothing moves for two seconds. In a wide window they start farther left and
 * go on farther, and the pause is shorter by the same time. */
#define FIRST_WALKER 2                  /* sprites before it belong to the picture */
#define LAP 16                          /* pixels */
#define walking ram[0x59]               /* wide.c draws them outside of the picture */
#define frames_owed ram[0x5A]
enum { NOBODY, COMING, LEAVING };

static int margin(void) { return (wide_width - 256) / 2; }
static int laps_for(int distance) { return distance > 0 ? (distance + LAP - 1) / LAP : 0; }

static void owe(int frames) { frames_owed = frames_owed + frames < 255 ? frames_owed + frames : 255; }

/* the pause before a group: also the time it needs to come from farther away */
static u8 shorter_pause(u8 frames) {
    int i = 2, right = -256;
    if (!margin()) return frames;
    if (operand(i) == SPRITE_BANK) i += 2;
    for (; operand(i) == SHOW_SPRITE && operand(i + 2) & SPRITE_X8; i += 7)
        if (operand(i + 3) - 256 + 16 > right) right = operand(i + 3) - 256 + 16;
    if (right == -256) return frames;           /* no such group */
    for (i += 2; operand(i) == CHANGE_SPRITE; i += 6);
    owe(laps_for(right + margin()) * 2 * operand(i + 1));
    u8 less = frames_owed < frames ? frames_owed : frames - 1;
    frames_owed -= less;
    return frames - less;
}

/* A walk begins -> how many laps more than in the original. */
static int more_laps(void) {
    int left = 512, right = -256, more = 0;
    if (!margin()) return 0;
    for (int i = FIRST_WALKER; i < SPRITES; i++) {
        if (!sprites[i].count) continue;
        int x = sprites[i].x - (sprites[i].count & SPRITE_X8 ? 256 : 0);
        if (x < left) left = x;
        if (x + 16 > right) right = x + 16;
    }
    if (sprites[FIRST_WALKER].count & SPRITE_X8) {
        walking = COMING;
        more = laps_for(right + margin());
        for (int i = FIRST_WALKER; i < SPRITES; i++) {
            if (!sprites[i].count) continue;
            int x = 256 + sprites[i].x - more * LAP;
            sprites[i].x = x;
            sprites[i].count = (sprites[i].count & ~SPRITE_X8) | (x & 256 ? SPRITE_X8 : 0);
        }
    } else if (walking == COMING) {
        walking = LEAVING;
        more = laps_for(256 + margin() - (left + operand(1) * LAP));
        owe(more * 8);
    }
    return more;
}

static void move_sprites_on(u8 steps) {
    if (!steps_left) steps_left = shorter_pause(steps);
    do {
        wait_vram_queue();
        vram_request = 1;
    } while (--steps_left);
}

static void wait_for(u8 buttons) {
    pressed_latch[0] = 0;
    while (!(pressed_latch[0] & buttons)) wait_for_interrupt();
    pressed_latch[0] = 0;
}

static void clear_credits(void) {
    walking = NOBODY;
    fade_out();
    hide_sprites();
    clear_name_tables();
}

/* place, bytes in a row, number of rows, then the bytes -> how many */
static int draw_block(u8 next_row) {
    u16 place = operand_16(1);
    u8 length = operand(3);
    int at = 5;
    for (int rows = operand(4); rows; rows--, place += next_row) {
        wait_vram_queue();
        vram_queue[0] = VRAM_ROW;
        vram_queue[1] = length;
        vram_queue[2] = place >> 8;
        vram_queue[3] = place;
        for (int i = 0; i < length; i++) vram_queue[4 + i] = operand(at++);
        vram_queue[4 + length] = VRAM_END;
        send_vram_queue();
    }
    return at;
}

static void set_credit_colours(void) {
    wait_vram_queue();
    for (int i = 0; i < 16; i++) {
        palette[i] = operand(1 + i);
        palette[16 + i] = rd(CREDIT_SPRITE_COLOURS + i);
    }
    for (int i = 16; i < 32; i += 4) palette[i] = palette[0];
    send_palette();
}

static void show_credit_sprite(void) {
    wait_vram_queue();
    sprites[operand(1) & 31] = (Sprite){
        .flags = operand(1) & SPRITE_Y8, .count = operand(2), .x = operand(3), .y = operand(4), .shape = operand_16(5)};
}

static void change_credit_sprite(void) {
    wait_vram_queue();
    Sprite *s = &sprites[operand(1) & 31];
    s->shape += operand_16(2);
    s->dx = operand(4);
    s->dy = operand(5);
}

/* the empty row of the text box in one colour */
static void colour_message(void) {
    wait_vram_queue();
    vram_queue[0] = VRAM_FILL;
    vram_queue[1] = 7;
    vram_queue[2] = 0x23;
    vram_queue[3] = 0xE9;
    vram_queue[4] = 0xFF;
    vram_queue[5] = VRAM_END;
    send_vram_queue();
    wait_vram_queue();
    vram_queue[3] += 8;
    send_vram_queue();
}

static void show_message(void) {
    text_ptr = (text_ptr & 0xFF00) | operand(1);
    message_page = operand(2);
    cursor_x = 2;
    cursor_y = 19;
    text_width = 28;
    text_indent = 0;
    do fetch_message(); while (print_line_with_marks() && rd(text_ptr));
    colour_message();
}

/* The credits have letters of their own, A to Z, and pictures of the titles. In
 * Arabic everything is a text in the usual letters, see pack_credits in
 * tools/editable/arabic.py; a title only differs by its colour. */
static void colour_title(void) {
    static const u8 upper[] = {0x05, 0x0A}, lower[] = {0x50, 0xA0};
    int row = cursor_y + 2, player = (text_ptr & 0xFF) == (PLAYER_WORD & 0xFF);
    wait_vram_queue();
    vram_queue[0] = VRAM_FILL;
    vram_queue[1] = 8;
    vram_queue[2] = 0x23;
    vram_queue[3] = 0xC0 + row / 4 * 8;
    vram_queue[4] = (row & 2 ? lower : upper)[player];
    vram_queue[5] = VRAM_END;
    send_vram_queue();
}

static void show_credit_text(void) {
    int message = operand(1) | operand(2) << 8;
    text_ptr = (text_ptr & 0xFF00) | operand(1);
    message_page = operand(2);
    cursor_x = operand(3);
    cursor_y = operand(4);
    if (arabic && message < PLAYER_NAME) colour_title();
    text_width = text_indent = 0;
    fetch_message();
    if (!arabic && message != PLAYER_NAME) text_kind = TEXT_PICTURE;
    print_line_with_marks();
    text_kind = TEXT;
}

static void set_banks(const u8 *slots, int n) {
    for (int i = 0; i < n; i++) select_bank(slots[i], operand(1 + i));
}

/* the command at `position` -> its length, 0 = go on at `position` */
static int run_credit(void) {
    static const u8 picture_slots[] = {2, 3, 0, 1}, all_slots[] = {4, 5, 2, 3, 0, 1}, sprite_slot[] = {1};
    u8 command = operand(0);
    switch (command) {
    case MOVE_SPRITES: move_sprites_on(operand(1)); return 2;
    case WAIT_FOR_BUTTON: wait_for(operand(1)); return 2;
    case CLEAR_PICTURE: clear_credits(); return 1;
    case PICTURE_BANKS: set_banks(picture_slots, 4); return 5;
    case DRAW_COLUMN: return draw_block(32);
    case DRAW_COLOURS: return draw_block(8);
    case SET_COLOURS: set_credit_colours(); return 17;
    case GO_TO: position = operand_16(1); return 0;
    case SHOW_SPRITE: show_credit_sprite(); return 7;
    case CHANGE_SPRITE: change_credit_sprite(); return 6;
    case PLAY_SONG: play_music(operand(1)); return 2;
    case SPRITE_BANK: set_banks(sprite_slot, 1); return 2;
    case ALL_BANKS: set_banks(all_slots, 6); return 7;
    case BEGIN_LAPS: laps = operand(1) + more_laps(); return 2;
    case NEXT_LAP:
        if (--laps == 0) return 3;
        position = operand_16(1);
        return 0;
    case HIDE_SPRITE:
        wait_vram_queue();
        sprites[operand(1) & 31].count = 0;
        walking = NOBODY;
        return 2;
    case SHOW_MESSAGE: show_message(); return 3;
    case SHOW_TEXT: show_credit_text(); return 5;
    case SHOW_COLOURS: restore_and_show_palette(); return 1;
    }
    fatal("credits: unknown command %02X at %04X", command, position);
    return 0;
}

/* callers checked: nothing else runs during the credits */
ENTRY(f_26_A05D, .keeps = Y, .scratch = {0x43, 0x42, 0x59, 0x5A, 0x5B, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F}) {
    int length = run_credit();
    position += length & 0xFF00;
    rY = length;
}

/* A quick save goes on with the current command. */
static void __attribute__((noreturn)) play_credits(void) {
    while (operand(0) != THE_END) {
        save_point(REST_OF_ENDING);
        position += run_credit();
    }
    for (;;) wait_for_interrupt();
}

void rest_of_ending(void) {
    select_bank(PRG_A000, 26);
    play_credits();
}

static void begin_credits(void) {
    wait_frames(120);
    clear_credits();
    wait_vram_queue();
    wr(MMC3_MIRROR, 0);
    irq_lines = 0;
    motion_flags &= ~SPRITE_PATH;
    motion[0] = motion[1] = 0;
    ppu_ctrl &= ~3;
    scroll_x = 16;
    scroll_y = 8;
    play_music(0xFF);
    sound_bank = 27;                    /* its own songs */
    wait_frame();
    position = CREDITS;
    steps_left = walking = frames_owed = 0;
}

/* After the last battle: the enemy leaves, then the credits, which never end. */
void play_ending(void) {
    show_scene(14);
    play_moves(ENEMY_LEAVES);
    play_music(0xFF);
    play_moves(SHIP_SHAKES);
    noise_request = 9;
    sound_ram[0xF4] = 1;
    play_moves(SHIP_LEAVES);
    select_bank(PRG_A000, 26);
    save_point(0);
    begin_credits();
    play_credits();
}

ENTRY(f_20_97A3, .waits = 1) { play_ending(); }

ALSO(f_20_983D, f_20_9878, f_20_9883, f_20_988D, f_20_988F, f_20_9919, f_20_998B, f_20_99A3, f_20_99AD, f_26_A000,
     f_26_A05A, f_26_A090, f_26_A0A0, f_26_A0B1, f_26_A0BD, f_26_A0CD, f_26_A0CE, f_26_A0E5, f_26_A0E6, f_26_A0EF,
     f_26_A0F3, f_26_A0F5, f_26_A152, f_26_A18A, f_26_A1C4, f_26_A1F0, f_26_A1F8, f_26_A1FF, f_26_A206, f_26_A215,
     f_26_A226, f_26_A29A, f_26_A2BD)
