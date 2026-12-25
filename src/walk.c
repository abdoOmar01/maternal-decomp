/* One step of the leader: the picture moves by one block. */
#include "game.h"
#include "funcs.h"
#include "events.h"

#define RIDE_SPEEDS 0xCDB7      /* walk_speed for each ride_step */

void set_ride_step(u8 step) {
    ride_step = step;
    walk_speed = rom_address(RIDE_SPEEDS)[step];
}

ENTRY(f_30_CDAF, .keeps = X | Y | CARRY) { set_ride_step(rX); }

/* ---- one step ---- */
/* The new row or column of blocks goes to the screen in the next frame. With
 * `frames`, a movement of that many frames starts at the same time. */
static void send_edge(int second, u8 frames) {
    vram_queue[queue_edge(second)] = VRAM_END;
    vram_index = 0;
    vram_request = frames ? frames : 0x80;
}

/* Movement begins with the feet together, halfway they are back there. */
static void wait_half_step(void) {
    while (vram_request) wait_for_interrupt();
    while (motion_frames >= 9) wait_for_interrupt();
    end_animation();
    sprite_state &= ~1;
}

/* The picture moves one block in direction camera_dir, in 16 frames when
 * walking. Vehicles are faster: their speed is in steps per frame - 1. */
void move_picture(void) {
    if (walk_speed < 7) {
        vram_request = 16;
        step_camera();
        load_edges();
        wait_half_step();
        send_edge(0, 0);
    } else {
        step_camera();
        load_edges();
        send_edge(0, 16);
        if (walk_speed < 15) {
            while (vram_request) wait_for_interrupt();
            end_animation();
            sprite_state &= ~1;
        }
    }
    if (camera_dir & 1) send_edge(1, 0);
    if (!(camera_dir & 0x80)) step_count++;
}

ENTRY(f_30_CC2B, .scratch = {MAP_TEMPS}) { move_picture(); }

/* what a button is set to in the game's settings */
u8 button_setting(u8 buttons) {
    static const u8 numbers[8] = {0, 1, 2, 1};
    return wram[0x143C + numbers[buttons >> 4 & 7]];
}

ENTRY(f_30_CC9D, .keeps = A | ZERO | NEGATIVE) {
    rA = button_setting(rA);
    NZ(rA);
}

/* ---- teleporting ---- */
/* the leader walks on in the direction he came in */
static void walk_on(void) {
    unlock_save_ram();
    objects[0].step = saved_y & 0x0F;
    scripted_move = objects[0].step | 0x40;
    lock_save_ram();
}

ENTRY(f_30_CD9D) { walk_on(); }

static void ride_one_step(u8 step) {
    set_ride_step(step);
    move_others();
    wait_vram_queue();
    move_party();
    list_sprites();
    move_picture();
}

ENTRY(f_30_CD8B, .scratch = {0x36, MAP_TEMPS, OBJECT_TEMPS}) { ride_one_step(rX); }

/* ran into something */
static void crash(void) {
    play_music(0xFF);
    fall_down();
    sound_ram[0xF0] = 2;
    ppu_mask |= 1;                  /* black and white */
    for (int i = 0; i < 8; i++) shake();
    ppu_mask &= 0x1E;
    wait_button();
}

/* Run faster and faster, steered by the player, until the party disappears;
 * then arrive at the chosen place and slow down. */
void teleport(void) {
    u8 song = music_playing;
    no_touch = 0xFF;
    play_music(0xFF);
    draw_map();
    stop_motion();
    vram_request = 1;
    sound_ram[0xF7] = 0;
    sound_ram[0xF4] = 1;
    walk_on();
    for (u8 step = 5; step < 0x2D; step = ride_step + 1) {
        ride_one_step(step);
        if (camera_dir & 0x80) {
            crash();
            goto arrived;
        }
        u8 dir = pad_direction();
        if (!(dir & 0x80) && ((dir | 0x40) ^ scripted_move) != 4) scripted_move = dir | 0x40;   /* no turning back */
    }

    wait_vram_queue();
    for (int i = 1; i <= PARTY; i++) {
        sprites[i].dx <<= 1;
        sprites[i].dy <<= 1;
    }
    for (int i = 0; i < 10; i++) {          /* they run out of the picture */
        move_picture();
        wait_vram_queue();
    }
    sound_ram[0xF3] = 1;
    save_palette();
    fill_palette(0x22);
    select_bank(PRG_A000, 19);
    unlock_save_ram();
    start_room_change(item_address(this_item) + JOURNEY_TO);
    map_script_bank();
    save_positions();
    song = saved_x & 0x3F;
    saved_x &= ~0x3F;
    remove_member(7);
    remove_member(6);
    for (int i = 0; i < 20; i++) wait_frame();
    update_status();
    enter_room();
    hide_sprites();
    draw_map();
    walk_on();
    for (int step = 0x2C; step >= 0; step -= 2) ride_one_step(step);
arrived:
    scripted_move = 0;
    pressed_latch[0] = 0;
    no_touch = 0;
    set_ride_step(0);
    play_music(song);
}

ENTRY(f_30_CCD8) {
    teleport();
    jump_6502(0xCB76);                      /* main loop */
}

/* a short piece of music, then the old one; button B stops it */
void jingle(u8 song) {
    u8 old = music_playing;
    play_music(song);
    pressed_latch[0] = 0;
    while (!(pressed_latch[0] & BUTTON_B) && music_playing) wait_for_interrupt();
    pressed_latch[0] = 0;
    play_music(old);
}

ENTRY(f_30_CDE4, .keeps = X | Y) {
    u8 old = music_playing;
    jingle(rA);
    rX = old;
}
