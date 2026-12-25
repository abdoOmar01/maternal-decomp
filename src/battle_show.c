/* Pictures and effects in battles. */
#include "wide.h"
#include "battle.h"

/* ---- data in ROM ---- */
/* bank 22 */
#define SOUNDS 0x9EE9                   /* 4 bytes each: channel, sound, frames to wait */
#define PICTURES 0x960A                 /* addresses: rows, columns, bottom row, then the tiles */
#define PICTURE_COLUMNS 0x8F40          /* for each arrangement: where its 4 enemies stand */
#define PICTURE_SPRITES 0x97C8          /* 3 bytes each: tiles and shape of a Sprite */
/* fixed banks */
#define FLASH_COLOURS 0xF296

/* ---- sound ---- */
void battle_effect(u8 n) {
    if (!(u8)(n << 2)) return;
    u16 a = SOUNDS + (u8)(n * 4);
    u8 sound = rd(a + 1);
    switch (rd(a)) {
    case 0: noise_request = sound; break;
    case 1: sound_request = sound; break;
    case 2: sound2_request = sound; break;
    default: sound_ram[0xF4] = sound; break;
    }
    wait_frames(rd(a + 2));
    map_battle_data();
}

ENTRY(f_30_F41F, .keeps = A | Y, IN_BATTLE) { battle_effect(rA); }

/* 15 times the cursor's sound: a name is not allowed */
void buzz(void) {
    for (int i = 0; i < 15; i++) {
        sound_request = 5;
        wait_frames(2);
    }
}

ENTRY(f_30_F465) { buzz(); }

void change_music(u8 song) {
    if (song != music_playing) music_request = song;
}

ENTRY(f_30_F255, .keeps = A | X | Y) { change_music(rA); }

/* X = frames, 0 = none */
ENTRY(f_30_F25E, .keeps = Y) { wait_frames(rX); }

/* ---- colours ---- */
void send_palette(void) {
    vram_queue[0] = VRAM_PALETTE;
    vram_queue[1] = VRAM_END;
    send_vram_queue();
}

/* 32 colours at an address */
void send_colours(u16 from) {
    wait_vram_queue();
    for (int i = 0; i < 32; i++) palette[i] = rd(from + i);
    send_palette();
}

ENTRY(f_30_F496) { send_colours(temp); }

void set_battle_backdrop(u8 colour) {
    wait_vram_queue();
    for (int i = 0; i < 32; i += 4) palette[i] = colour;
    send_palette();
    wait_frame();
}

#define BLACK 0x0F

/* the whole background in all colours, `times` + 2 times */
void flash_colours(int times) {
    for (int n = times + 2; n; n--)
        for (int i = 0x2F; i; i--) {
            set_battle_backdrop(rd(FLASH_COLOURS + (i >> 1 & 7)));
            wait_frames(2);
        }
    set_battle_backdrop(BLACK);
}

ENTRY(f_30_F26B, IN_BATTLE) { flash_colours(rX); }

/* ---- enemies ---- */
static Sprite *sprite_of(const Fighter *f) { return &sprites[f->place & 3]; }
static u8 *picture_of(const Fighter *f) { return &enemy_pictures[f->place & 3]; }

static void show_sprites(void) {
    vram_request = 1;
    wait_frame();
}

/* The two halves of its lines move together, or apart. */
static void slide_halves(Fighter *f, u8 from, u8 to, int step) {
    *picture_of(f) = rd(f->data + ENEMY_PICTURES) | 0x80;
    split_mode = 0x80;
    for (u8 distance = from; distance != to; distance += step) {
        next_split = distance;
        if (!(distance & 1)) split_mode ^= 0x40;
        wait_frame();
    }
}

void appear(Fighter *f) {
    f->status &= ~UNCONSCIOUS;
    slide_halves(f, 0x22, 0xFF, -1);
    split_mode = 0;
    *picture_of(f) = rd(f->data + ENEMY_PICTURES);
    sprite_of(f)->count = f->sprite_tiles;
    show_sprites();
    vram_request = 0x80;
}

ENTRY(f_23_B513, .keeps = Y, IN_BATTLE) { appear(fighter_at(rY)); }

void vanish(Fighter *f) {
    sprite_of(f)->count = 0;
    show_sprites();
    vram_request = 0x80;
    f->present = 0;
    slide_halves(f, 0, 0x23, 1);
    *picture_of(f) = NO_PICTURE;
}

ENTRY(f_23_B555, .keeps = Y, IN_BATTLE) { vanish(fighter_at(rY)); }

/* `target` is hit */
void flash_enemy(u8 colour, int times) {
    battle_effect(2);
    Fighter *f = target;
    Sprite *s = sprite_of(f);
    wait_vram_queue();
    while (times--) {
        u8 tiles = s->count;
        s->count = 0;
        show_sprites();
        *picture_of(f) = NO_PICTURE;
        set_battle_backdrop(colour);
        wait_frame();
        s->count = tiles;
        show_sprites();
        *picture_of(f) = rd(f->data + ENEMY_PICTURES);
        set_battle_backdrop(BLACK);
        wait_frame();
    }
}

ENTRY(f_23_B626, IN_BATTLE) { flash_enemy(rA, rX); }

/* the final enemy, at last */
void burst_of_flashes(void) {
    for (int i = 0; i < 3; i++) {
        noise_request = 5;
        for (int n = (random() & 3) + 1; n; n--) {
            noise_request = 1;
            flash_enemy(n, 3);
        }
    }
}

/* `target` disappears for a moment */
void blink_enemy(void) {
    battle_effect(2);
    Fighter *f = target;
    u8 old = f->sprite_tiles;
    f->sprite_tiles = sprite_of(f)->count;
    sprite_of(f)->count = 0;
    show_sprites();
    vram_request = 0x80;
    appear(f);
    f->sprite_tiles = old;
}

ENTRY(f_23_B5FD, IN_BATTLE) { burst_of_flashes(); }

/* The path: how often, bytes in it, then pairs (y, x). */
void shake_party(u8 colour, u16 path) {
    battle_effect(0x10);
    wait_vram_queue();
    u8 length = rd(path + 1);
    for (u8 n = rd(path); n; n--)
        for (u8 i = 0; i != length; i += 2) {
            set_battle_backdrop(i & 2 ? colour : BLACK);
            motion[1] = rd(path + 2 + i);
            motion[0] = rd(path + 3 + i);
            show_sprites();
        }
    motion[0] = motion[1] = 0;
    wait_frame();
    set_battle_backdrop(BLACK);
}

ENTRY(f_23_B6FA, IN_BATTLE) { shake_party(rA, rY << 8 | rX); }

/* ---- drawing an enemy ---- */
#define tile_colours (&ram[0x580])      /* of the enemies' lowest row, one for each column */
#define enemy_number ram[0x5B]
#define arrangement ram[0x5A]

/* The upper bits of its numbers say how it looks: */
#define PICTURE(f) (((const u8 *)&(f)->hp)[1] >> 4)
#define COLOURS(f) (((const u8 *)&(f)->hp)[1] >> 2 & 3)
#define SPRITES_USED(f) (((const u8 *)&(f)->pp)[1] >> 2)
#define RAISED(f) (((const u8 *)&(f)->offense)[1] >> 5)     /* rows above the ground */

static void draw_picture(u16 picture, u16 place) {
    u8 rows = rd(picture), columns = rd(picture + 1);
    u16 at = picture + 3;
    for (; rows; rows--, place += 32) {
        wait_vram_queue();
        vram_queue[0] = VRAM_ROW;
        vram_queue[1] = columns;
        vram_queue[2] = place >> 8;
        vram_queue[3] = place;
        for (int i = 0; i < columns; i++) vram_queue[4 + i] = rd(at++) + enemy_number * 0x40;
        vram_queue[4 + columns] = VRAM_END;
        send_vram_queue();
    }
}

/* the fighter `actor` */
void draw_enemy(void) {
    Fighter *f = actor;
    if (f->effects & HIDDEN) f->present = 0;
    f->place |= enemy_number;
    u16 picture = rd16(PICTURES + PICTURE(f) * 2);
    u8 columns = rd(picture + 1), row = rd(picture + 2) - RAISED(f);
    u8 column = rd(PICTURE_COLUMNS + (u8)(arrangement * 4 + enemy_number));
    for (int i = 0; i < columns; i++) tile_colours[(u8)(column + i)] = COLOURS(f);
    u16 place = 0x2180 + (row & 7) * 32 + column;
    draw_picture(picture, place);

    if (!SPRITES_USED(f)) return;
    u16 with = PICTURE_SPRITES + SPRITES_USED(f) * 3;
    f->sprite_tiles = rd(with);
    sprites[enemy_number] = (Sprite){.x = place * 8 - 0x10, .y = (place >> 2 & 0xF8) - 0x19, .shape = rd16(with + 1)};
}

ENTRY(f_23_A28A, IN_BATTLE) { draw_enemy(); }

/* button B ends the automatic fight; called by every frame interrupt */
ENTRY(f_30_F76A, .keeps = X | Y) {
    if (!watch_for_b || !auto_fight || sprite_state & 0x40) return;
    u8 buttons = pressed_latch[0];
    pressed_latch[0] = 0;
    if (!(buttons & BUTTON_B)) return;
    auto_fight = 0;
    Sprite *sign = &sprites[28];
    sign->count = 0;
    hook_sprite_taken();
    for (int i = 0; i < 4; i++) oam[(sign->flags & 0x3F) + i].y = OAM_HIDDEN;
}

ALSO(f_30_F27C, f_30_F4A3, f_30_F4B6, f_30_F4B8, f_30_F772, f_23_B589, f_23_B5BC, f_23_B6E8)
