/* Start of the game and main loop. */
#include "game.h"
#include "funcs.h"
#include "events.h"
#include "battle.h"
#include "sound.h"

#define LAST_BATTLE 0xA2                /* encounter: with a scene before it, and the ending after it */
/* The song that comes back after the battle, or THE_END: the ending comes.
 * (The original kept it on the stack.) */
#define afterwards ram[0x102]
#define THE_END 0xFF
#define calm_steps ram[0x24]            /* since the last battle, see encounters.c */

/* where the loop begins again */
enum { NEW_SCENE, NEW_ROOM, SAME_ROOM, NEXT_STEP, STEP };

/* ---- one step ---- */
static void choose_speed(void) {
    if (ride_step) return;
    u8 buttons = held[0] & 0x70;
    walk_speed = buttons && button_setting(buttons) & 0x08;
}

/* what the player wants, if nothing else happens */
static void use_buttons(void) {
    select_bank(PRG_A000, 19);
    u8 buttons = pressed_latch[0];
    pressed_latch[0] = 0;
    if (scripted_move | ride | touched | room_change) return;
    if (buttons & BUTTON_A) command_menu();
    else if (!(buttons & 0xF0)) call_from_dad();
    else {
        u8 setting = button_setting(buttons & 0xF0);
        if (setting & 0x80) open_state();
        else if (setting & 0x20) open_town_map();
    }
    select_bank(PRG_8000, 20);
    after_step();
}

/* ---- battles ---- */
static int after_battle(int lost) {
    if (lost) return NEW_ROOM;
    if (afterwards == THE_END) {
        select_bank(PRG_8000, 20);
        play_ending();
    }
    play_music(afterwards);
    if (touched) {
        select_bank(PRG_A000, 19);
        go_on_after_battle();
        if (room_change) return NEW_ROOM;
    }
    return SAME_ROOM;
}

static int last_battle(void) {
    save_point(REST_OF_SCENE);
    select_bank(PRG_8000, 20);
    show_last_scene();
    save_point(0);
    afterwards = THE_END;
    return after_battle(fight());
}

static int meet_enemies(void) {
    if (!encounter) return NEXT_STEP;
    if (encounter == LAST_BATTLE) return last_battle();
    wait_vram_queue();
    afterwards = music_playing;
    return after_battle(fight());
}

/* ---- the loop ---- */
static void play(int from) {
    for (;;) {
        switch (from) {
        case NEW_SCENE:
            select_bank(PRG_A000, 19);
            show_next_scene();
            /* fallthrough */
        case NEW_ROOM:
            update_status();
            enter_room();
            calm_steps = 0;
            ignored_direction = (saved_y & 0x0F) ^ 0x84;
            /* fallthrough */
        case SAME_ROOM:
            hide_sprites();
            draw_map();
            /* fallthrough */
        case NEXT_STEP:
            move_others();
            earthquake();
            choose_speed();
        }
        save_point(REST_OF_STEP);
        wait_vram_queue();
        save_point(0);
        if (room_change) {
            from = NEW_SCENE;
            continue;
        }
        move_party();
        list_sprites();
        move_picture();
        int idle = 1;
        if (touched) {
            select_bank(PRG_A000, 19);
            idle = touch();
        }
        if (idle) use_buttons();
        from = meet_enemies();
    }
}

/* ---- start ---- */
static void wait_for_vertical_blank(void) {
    while (!(rd(PPUSTATUS) & 0x80)) {
        CYC(7);
        SYNC(0xFF5F);
    }
}

static void start_console(void) {
    wr(PPUCTRL, 8);
    fI = 1;
    fD = 0;
    wr(PPUMASK, 0);
    wr(APU_STATUS, 0);
    wr(SAMPLE_RATE, 0);
    wr(MMC3_IRQ_OFF, 0);
    wr(FRAME_COUNTER, 0x40);
    wr(MMC3_WRAM, 0x40);
    wait_for_vertical_blank();          /* the picture unit needs two frames */
    wait_for_vertical_blank();
    rd(PPUSTATUS);
    wr(PPUADDR, 0x3F);
    wr(PPUADDR, 0);
    for (int i = 0; i < 32; i++) wr(PPUDATA, 0x0F);     /* all black */
    wr(PPUADDR, 0x3F);
    for (int i = 0; i < 3; i++) wr(PPUADDR, 0);
    wr(PPUMASK, 0x1E);
    rd(PPUSTATUS);
    for (int i = 0; i < 32; i++) wr(PPUADDR, 0x10);
    rS = 0xFF;
}

static void play_from_title(void) {
    save_point(REST_OF_START);
    lock_save_ram();
    sound_ram[0xEF] = 0xC0;
    select_bank(PRG_8000, 20);
    run_title();
    save_point(0);
    sound_ram[0xEF] = 0;
    play(NEW_SCENE);
}

/* also after "End" in the menus */
ENTRY(f_30_FF40, .endless = 1) {
    start_console();
    wr(MMC3_SELECT, 0);
    init_memory();
    init_sound();
    select_bank(PRG_A000, 19);
    rd(PPUSTATUS);
    ppu_ctrl |= 0x80;                   /* the frame interrupt */
    wr(PPUCTRL, ppu_ctrl);
    fI = 0;
    IRQ_CHECK();
    play_from_title();
}

void rest_of_teleport(void) { play(NEXT_STEP); }

/* ---- a quick save was loaded ----
 * Those of earlier versions of this program were made below the original main
 * loop: there is a return address on the stack, and that goes on. */
#define OLD_SAVE (rS != 0xFF)

void rest_of_start(void) { play_from_title(); }
void rest_of_step(void) { play(STEP); }

void rest_of_naming(void) {
    finish_naming();
    if (OLD_SAVE) return;
    sound_ram[0xEF] = 0;
    play(NEW_SCENE);
}

void rest_of_battle(void) {
    int lost = finish_battle();
    fC = lost;
    if (!OLD_SAVE) play(after_battle(lost));
}

void rest_of_scene(void) {
    play(last_battle());
}

ALSO(f_30_CB57, f_30_CB5D, f_30_CB60, f_30_CB63, f_30_CB65, f_30_CB70, f_30_CB76, f_30_CB79, f_30_CB7C, f_30_CB7E,
     f_30_FDF3, f_30_FE0D, f_30_FFA3)
