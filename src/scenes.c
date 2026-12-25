/* Scenes: effects shown before entering a room, the town map, and what scripts
 * show with the whole picture. */
#include "game.h"
#include "funcs.h"
#include "events.h"

/* ---- data in ROM ---- */
/* bank 19 */
#define MAP_BANKS 0xA8E3
#define MAP_COLOURS 0xA8E9
#define RISING_PARTY 0xBE1F             /* where they stand, see pose_party */
#define RISING_COLOURS 0xBE2F
/* bank 25 */
#define BEAM_SPRITES 0xA6A1
#define SWAY_MOVES 0xA73E
#define WARNING_COLOURS 0xA26B

#define WARNING 0x6F4                   /* number of a message */

/* ---- effects ---- */
void flash_screen(void) {
    save_palette();
    noise_request = 2;
    for (int i = 0; i < 20; i++) {
        fill_palette(0x34);
        fill_palette(0x38);
        fill_palette(0x30);
    }
}

/* everyone who is awake recovers */
void rest(void) {
    unlock_save_ram();
    for (int i = 0; i < PARTY; i++) {
        if (!party[i]) continue;
        Character *c = character(party[i]);
        if (c->status & UNCONSCIOUS) continue;
        c->hp = c->max_hp;
        c->pp = c->max_pp;
    }
    lock_save_ram();
    jingle(0x20);
}

/* ---- the town map ---- */
/* the leader's position on it: b7 of the coordinate = the other half */
static u8 map_position(u8 high, u8 mirrored) {
    if (!(high & 0x80)) return high;
    oam[0].attr |= mirrored;
    return high - 7;
}

void show_town_map(void) {
    if (sector_palette != 1 && sector_palette != 2) {
        say(MSG_NOT_ON_MAP);
        end_messages();
        close_windows();
        return;
    }
    end_messages();
    fade_out();
    hide_sprites();
    set_scroll(0, 8);
    ppu_mask |= 6;                      /* show the borders too */
    select_bank(2, 0x5B);
    load_picture();
    set_picture_banks(MAP_BANKS);
    oam[0].tile = 0xDF;
    oam[0].attr = 0;
    oam[0].x = map_position(objects[0].x >> 8, 0x40) - 8;
    oam[0].y = map_position(objects[0].y >> 8, 0x80) - 0x21;
    load_palette(MAP_COLOURS);
    pressed_latch[0] = 0;
    do {
        wait_frames(8);
        oam[0].tile ^= 0xDF;            /* blink */
    } while (!(pressed_latch[0] & BUTTON_B));
    pressed_latch[0] = 0;
    oam[0].y = OAM_HIDDEN;
    wait_vram_queue();
    fade_to_black();
    restore_palette();
    ppu_mask &= ~6;
    select_bank(4, 0x7E);
    sound_ram[0xF7] = 0;
    hide_sprites();
    draw_map();
}

/* ---- before entering a room ---- */
/* The game believes that it has been copied. */
static void show_warning(void) {
    fade_out();
    stop_motion();
    hide_sprites();
    clear_name_tables();
    wait_vram_queue();
    irq_lines = scroll_x = scroll_y = 0;
    play_music(0xFF);
    select_bank(4, 0x7E);
    select_bank(5, 0x7F);
    message_page = WARNING >> 8;
    text_ptr = (text_ptr & 0xFF00) | (WARNING & 0xFF);
    cursor_x = cursor_y = 2;
    text_width = text_indent = 0;
    do fetch_message(); while (print_line_with_marks() && rd(text_ptr));
    load_palette(WARNING_COLOURS);
    for (;;) wait_for_interrupt();
}
#define copy_suspected ram[0x06]

static void follow_crumbs(void) {
    noise_request = 8;
    fade_out();
}

static void use_hook(void) {
    sound_request = 0x10;
    fade_all_to(0x34);
    if (copy_suspected) {
        select_bank(PRG_A000, 25);
        show_warning();
    }
    wait_frames(60);
}

static void fade_and_come_back(void) {
    room_change = 0x20;
    fade_out();
}

static void flash_and_come_back(void) {
    flash_screen();
    fade_and_come_back();
}

/* They fly up, turning around. */
static void rise(void) {
    noise_request = 9;
    fade_all_to(0x11);
    hide_sprites();
    set_scroll(0, 0);
    select_bank(2, 0x5D);
    load_picture();
    select_bank(2, 0x5C);
    pose_party(RISING_PARTY);
    load_palette(RISING_COLOURS);
    for (int n = 22; n; n--) {
        for (int i = 1; i <= PARTY; i++) {
            wait_vram_queue();
            sprites[i].dy = 1;
            sprites[i].shape += sprites[i].y & 0x1F ? 8 : -24;     /* the next of 4 directions */
        }
        vram_request = 8;
    }
    hide_sprites();
    fade_out();
    wait_frames(90);
}

/* They are blown apart. */
static void burst(void) {
    static const struct { s8 dx, dy; } moves[PARTY] = {{1, -2}, {-1, -2}, {2, -1}, {-2, -1}};
    set_backdrop(0x11);
    noise_request = 3;
    stop_motion();
    for (int i = 0; i < PARTY; i++) {
        sprites[1 + i].dx = moves[i].dx;
        sprites[1 + i].dy = moves[i].dy;
    }
    select_bank(PRG_8000, 20);
    wipe_picture();
    flash_to(0x11);
    wait_frames(90);
}

static void sleep_and_come_back(void) {
    fade_and_come_back();
    play_music(0xFF);
    wait_frames(90);
    rest();
}

static void play_scene(u8 n) {
    static void (*const scenes[])(void) = {
        fade_out, follow_crumbs, use_hook, flash_and_come_back, rise, burst, fade_and_come_back, sleep_and_come_back,
    };
    if (n >= sizeof scenes / sizeof *scenes) fatal("unknown scene %02X", n);
    scenes[n]();
}

/* `scene`: chosen by a script or item; 0 = only leave the room */
void show_next_scene(void) {
    u8 n = scene;
    scene = 0;
    play_scene(n);
}

ENTRY(f_19_BCEC, .scratch = {EVENT_AND_MAP_TEMPS}) { show_next_scene(); }

/* ---- shown by scripts: bank 25 ---- */
/* 4 pictures from the object meet the party in a flash and become one */
void merge_in_flash(void) {
    box_state = NO_BOX;
    close_windows();
    select_bank(PRG_A000, 25);          /* drawing the map took its place */
    select_bank(1, 0x6A);
    wait_vram_queue();
    for (int i = 0xDF; i >= 0; i--) sprite_list[i + 32] = sprite_list[i];
    for (int i = 0; i < 32; i++) sprite_list[i] = rd(BEAM_SPRITES + i);
    const Object *o = object_at(object_ptr);
    u8 x = (u16)(o->x - (camera_x + 0x60)) >> 2, y = (u16)(o->y - (camera_y + 0xA4)) >> 2;
    for (int i = 0; i < 4; i++) {
        sprites[i].x = x;
        sprites[i].y = y;
    }
    vram_request = 0x5A;
    flash_to(0x30);
    wait_vram_queue();
    sprites[0].dx = sprites[0].dy = 0;
    for (int i = 1; i < 4; i++) sprites[i].count = 0;
    sprites[0].x = x;
    sprites[0].y = y;
    sprites[0].shape = 0x99FC;
    vram_request = 1;
    restore_and_show_palette();
    wait_frames(60);
}

/* Three characters sway to a song. */
#define SWAYING 3

/* the feet of everybody move; one step of the three */
static void sway_one_step(s8 dx, s8 dy) {
    for (int i = 1; i < SPRITES; i++) {
        wait_vram_queue();
        sprites[i].shape += 4;
        sprites[i].dx = i <= SWAYING ? dx : 0;
        sprites[i].dy = i <= SWAYING ? dy : 0;
    }
    vram_request = 2;
    for (int i = 1; i < SPRITES; i++) {
        wait_vram_queue();
        sprites[i].dx = sprites[i].dy = 0;
    }
    vram_request = 22;
    for (int i = 1; i < SPRITES; i++) {
        wait_vram_queue();
        sprites[i].shape -= 4;
    }
    vram_request = 24;
}

static void sway(s8 dx, s8 dy) {
    sway_one_step(dx, dy);
    sway_one_step(dx, dy);
}

/* four moves */
static void sway_part(int n) {
    for (int i = 0; i < 4; i++) sway(rd(SWAY_MOVES + n * 8 + i * 2), rd(SWAY_MOVES + n * 8 + i * 2 + 1));
}

static void turn_one_by_one(int shape) {
    for (int i = 1; i <= SWAYING; i++) {
        wait_vram_queue();
        sprites[i].shape += shape;
        vram_request = 48;
    }
    wait_vram_queue();
    vram_request = 48;
}

void sway_to_song(void) {
    static const s8 parts[] = {-1, -1, -1, -1, 0, 1, 0, 1, -1, -1, 2, 3, 2, 3};     /* -1 = on the spot */
    stop_motion();
    play_music(0xFF);
    wait_frames(60);
    music_request = 0x23;
    turn_one_by_one(-8);
    turn_one_by_one(16);
    for (int i = 0; i < 14; i++) {
        if (parts[i] < 0) sway(0, 0);
        else sway_part(parts[i]);
    }
    wait_vram_queue();
    wait_frames(96);
    sway_part(0);
    sway_part(1);
    sway_part(0);
    sway(0, 0);
    wait_frames(120);
}

/* The original adds up the whole ROM before these two scenes, and does nothing
 * with the result. */
ENTRY(f_25_A81A, .pointless = 1, .scratch = {0x60, 0x61, 0x62, 0x64, 0x65}) {}
ENTRY(f_25_A42D, .pointless = 1, .scratch = {0x60, 0x61, 0x62, 0x64, 0x65}) {}
ALSO(f_19_A834, f_19_A8D4, f_19_A909, f_19_A90C, f_19_A90F, f_19_BD0D, f_19_BD15, f_19_BD31, f_19_BD34, f_19_BD36,
     f_19_BD3B, f_19_BD5C, f_19_BDD9, f_19_BE0F, f_25_A1F8, f_25_A5CC, f_25_A6C1, f_25_A6C2, f_25_A71F, f_25_A723,
     f_25_A727, f_25_A72B, f_25_A72D, f_25_A75E, f_25_A77A, f_25_A78F, f_25_A79E, f_25_A7A7, f_25_A7AD, f_25_A7B0,
     f_25_A7B2, f_25_A7B4, f_25_A7BB, f_25_A7BD)
