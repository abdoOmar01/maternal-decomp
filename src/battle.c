/* A battle from beginning to end. */
#include "battle.h"

/* ---- data in ROM ---- */
/* bank 22 */
#define BATTLES 0x8F98                  /* 10 bytes each: 4 enemies, kind and arrangement, colours and music */
#define ENEMY_LIST 0x8000               /* 32 bytes each */
/* bank 0 */
#define BATTLE_COLOURS 0x8E81
/* fixed banks */
#define BATTLE_PICTURES 0xECEC          /* see set_picture_banks */
#define SPLIT_HANDLERS 0xECF2

#define arrangement ram[0x5A]
#define enemy_number ram[0x5B]

static u16 battle_record(void) { return BATTLES + encounter * 10; }

ENTRY(f_30_F479, .scratch = {0x60, 0x61, 0x62, 0x64}) { *(u16_t *)&ram[0x5C] = battle_record(); }

/* ---- who fights ---- */
static void clear_battle(void) {
    pressed_latch[0] = pressed_latch[1] = 0;
    battle_line = auto_fight = 0;
    for (int i = 0; i < 5; i++) won_experience[i] = 0;          /* and money */
    for (int i = 0; i < 0x100; i++) ram[0x600 + i] = 0;
    for (int i = 0; i < 32; i++) ram[0x580 + i] = 0;
}

static void add_hero(Fighter *f, u8 id) {
    const Character *c = character(id);
    for (int i = 0; i < 15; i++) (&f->status)[i] = (&c->status)[i];     /* the same order */
    f->hp = c->hp;
    f->pp = c->pp;
    f->present = 0xFF;
    f->id = id;
    f->data = 0x7400 + id * 64;
}

/* `how`: b0-2 letter, b7 = waits until it is called */
static void add_enemy(Fighter *f, u8 number, u8 how) {
    f->place = how << 2;
    f->data = ENEMY_LIST + number * 32;
    for (int i = 1; i < 0x18; i++) ((u8 *)f)[i] = rd(f->data + i);
    f->present = encounter + 1;
    if (how & 0x80) f->effects |= HIDDEN;
    f->action = how & 0x80 ? 0 : APPEAR;
}

static void add_fighters(void) {
    Fighter *f = fighters;
    for (int i = 0; i < PARTY; i++)
        if (party[i]) add_hero(f++, party[i]);
    u16 record = battle_record();
    for (int i = 0; i < 4; i++) {
        u8 number = rd(record + i * 2);
        if (number != 0xFF) add_enemy(&fighters[4 + i], number, rd(record + i * 2 + 1));
    }
}

/* ---- the picture ---- */
static void clear_attributes(u16 at) {
    wait_vram_queue();
    vram_queue[0] = VRAM_FILL;
    vram_queue[1] = 0x40;
    vram_queue[2] = at >> 8;
    vram_queue[3] = at;
    vram_queue[4] = 0xFF;
    vram_queue[5] = VRAM_END;
    send_vram_queue();
}

#define tile_colours (&ram[0x580])      /* of the enemies' lowest row, one for each column */

/* two rows of attributes, from the palettes of the 32 columns */
static void colour_enemies(void) {
    for (int i = 0; i < 8; i++) {
        const u8 *c = &tile_colours[i * 4];
        u8 both = c[0] | c[1] | (c[2] | c[3]) << 2;
        tile_colours[i] = both | both << 4;
    }
    wait_vram_queue();
    vram_queue[0] = VRAM_ROW;
    vram_queue[1] = 16;
    vram_queue[2] = 0x23;
    vram_queue[3] = 0xD8;
    for (int i = 0; i < 8; i++) vram_queue[4 + i] = vram_queue[12 + i] = tile_colours[i];
    vram_queue[20] = VRAM_END;
    send_vram_queue();
}

static void draw_battle(void) {
    u16 record = battle_record();
    battle_kind = rd(record + 8) >> 5;
    arrangement = rd(record + 8) & 0x1F;
    u16 colours = BATTLE_COLOURS + (rd(record + 9) & 15) * 32;
    map_texts();
    wait_vram_queue();
    for (int i = 0; i < 32; i++) palette[i] = rd(colours + i);
    send_palette();
    map_battle_data();
    clear_attributes(0x23C0);
    clear_attributes(0x2BC0);
    show_party_status();
    actor_at = ENEMIES;
    for (enemy_number = 0; enemy_number < 4; enemy_number++, actor_at += NEXT_FIGHTER)
        if (actor->present) draw_enemy();
    colour_enemies();
}

/* ---- rules of special battles ---- */
#define LAMP_ROUNDS 4

static void prepare_rules(void) {
    battle_result = encounter = 0;
    for (int i = 4; i < FIGHTERS; i++) {        /* the upper bits said how they look */
        fighters[i].hp &= 0x3FF;
        fighters[i].pp &= 0x3FF;
        fighters[i].offense &= 0x3FF;
        fighters[i].defense &= 0x3FF;
    }
    rounds_left = 0;
    if (battle_kind == LAMP) {
        rounds_left = LAMP_ROUNDS;
        fighters[4].hp = 0xFFFF;
        for (int i = 1; i < PARTY; i++) fighters[i].present = 0;
    }
    if (ride) {
        battle_kind = 0;
        for (int i = 0; i < PARTY; i++) fighters[i].effects |= REFLECTS;
    }
    if (battle_kind == GIYGAS) {
        last_speech = 0x96;
        fighters[4].speed = fighters[0].speed;
    }
}

/* ---- rounds ---- */
static void split_picture(void) { irq_lines = 0x59 - scroll_y; }

ENTRY(f_30_ED1A, .keeps = X | Y) { split_picture(); }

/* the picture moves for the menus: up by 80 lines and back */
static void slide_picture(s8 step) {
    wait_vram_queue();
    motion[1] = step;
    for (int i = 0; i < 20; i++) {
        vram_request = 1;
        wait_vram_queue();
        split_picture();
    }
    motion[1] = 0;
}

ENTRY(f_30_ECFF, .keeps = Y) { slide_picture(4); }
ENTRY(f_30_ECFC, .keeps = Y) { slide_picture(-4); }

/* -> 0 = the battle is over */
static int play_until_menu(void) {
    show(MESSAGE_BOX);
    if (play_round()) return 0;
    wait_frames(20);
    show(NO_MESSAGES);
    battle_line = 0;
    slide_picture(4);
    return 1;
}

/* From the first command of a round on. A quick save made during the menus
 * starts here again. */
static void play_from_menu(void) {
    do {
        save_point(REST_OF_BATTLE);
        watch_for_b = 0;
        choose_commands();
        watch_for_b = 1;
        show(NO_MENUS);
        save_point(0);
        slide_picture(-4);
    } while (play_until_menu());
}

static void end_rounds(void) {
    nmi_call[0] = 0;
    wait_frame();
    pressed_latch[0] = pressed_latch[1] = 0;
}

static void begin_rounds(void) {
    clear_battle();
    add_fighters();
    draw_battle();
    prepare_rules();
    wait_frames(20);
    nmi_call[1] = 0x6A;                 /* 30:F76A, see battle_show.c */
    nmi_call[2] = 0xF7;
    nmi_call[0] = 0x4C;
}

ENTRY(f_23_A000, IN_BATTLE) {
    begin_rounds();
    if (play_until_menu()) play_from_menu();
    end_rounds();
}

/* ---- before and after ---- */
#define MIRROR_HORIZONTAL 1

static void prepare_picture(void) {
    fade_out();
    set_scroll(0, 8);
    set_picture_banks(BATTLE_PICTURES);
    wr(MMC3_MIRROR, MIRROR_HORIZONTAL);
    typing = 0x80;
    for (int i = 0; i < 4; i++) enemy_pictures[i] = NO_PICTURE;
    split_shown = split_mode = 0;
    for (int i = 0; i < 10; i++) irq_handlers[i] = rd(SPLIT_HANDLERS + i);
    split_picture();
    wait_frame();
}

ENTRY(f_30_EC65, IN_BATTLE) { prepare_picture(); }

#define SONG_LAST_BATTLES 0x2C

static void enter_battle(void) {
    select_bank(PRG_A000, 23);
    map_battle_data();
    u8 song = rd(battle_record() + 9) >> 4;
    change_music(song == 5 ? SONG_LAST_BATTLES : song);
    select_bank(PRG_8000, 20);
    start_battle_wipe();
    map_battle_data();
    hide_sprites();
    clear_name_tables();
    prepare_picture();
}

/* conditions that stay after a battle */
#define LASTING (UNCONSCIOUS | STONE | POISONED | COLD)

/* -> somebody is still awake */
static int leave_battle(void) {
    save_fighters(LASTING);
    wait_frames(30);
    int awake = update_party() != 0;
    if (awake) share_rewards();
    reorder_party();
    for (int i = 0; i < 60; i++) {
        wait_frame();
        if (held[0]) break;
    }
    wait_vram_queue();
    fade_to_black();
    restore_palette();
    select_bank(0, 0x60);
    wr(MMC3_MIRROR, 0);
    irq_lines = text_width = text_indent = encounter = typing = nmi_call[0] = 0;
    wait_frame();
    return awake;
}

ENTRY(f_30_ECA3, .keeps = CARRY, .ignored = battle_leftover, .scratch = {OBJECT_TEMPS, BATTLE_TEMPS}) { fC = !leave_battle(); }

int fight(void) {
    enter_battle();
    begin_rounds();
    if (play_until_menu()) play_from_menu();
    end_rounds();
    return !leave_battle();
}

ENTRY(f_30_F202, .keeps = CARRY, .ignored = battle_leftover, .scratch = {OBJECT_TEMPS, MAP_TEMPS, BATTLE_TEMPS}) {
    fC = fight();
}

/* a quick save goes on here, whatever was mapped */
int finish_battle(void) {
    select_bank(PRG_A000, 23);
    map_battle_data();
    play_from_menu();
    end_rounds();
    return !leave_battle();
}

ALSO(f_30_ED01, f_30_F74C, f_30_F759, f_30_F760, f_30_F765, f_30_FEE8, f_23_A1DD, f_23_A22D, f_23_A3D2)
