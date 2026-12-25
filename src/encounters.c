/* What happens after every step on the map: poison and colds, and enemies. */
#include "wide.h"
#include "game.h"
#include "funcs.h"
#include "events.h"

/* ---- data in ROM ---- */
/* bank 20 */
#define CHANCES 0x958A                  /* of 256, by steepness 1-8 */
#define CHANCES_WITH_RING 0x9F8F
#define AREA_ENEMIES 0x9593             /* b0-2 steepness, b3-7 group; without steepness: b3-7 the area to use */
#define GROUPS 0x9200                   /* 16 battles each */
#define WIPE_PATH 0x96F1                /* tiles from the middle to the corner: b4-7 one way, b0-3 the other */
/* bank 25 */
#define STRENGTHS 0xA504                /* of each battle */
#define SAFE_LEVELS 0xA4F2              /* by strength: below it the repel ring does not help */

#define FINAL_BATTLE 0xA2
#define RING_WORN_OFF 0x6D1             /* number of a message */

/* times without a battle, up to 2: they become more likely */
#define calm_steps ram[0x24]

/* ---- poison and colds: 1 HP every 8 steps ---- */
static void lose_health(void) {
    for (int i = 0; i < PARTY; i++) {
        if (!party[i]) continue;
        Character *c = character(party[i]);
        if (!(c->status & (COLD | POISONED)) || (u8)(step_count + i) & 7) continue;
        unlock_save_ram();
        if (c->hp > 1) c->hp--;
        lock_save_ram();
        flash_to(0x16);
        restore_and_show_palette();
    }
}

ENTRY(f_20_95D3, .scratch = {0x60, 0x61, 0x64, 0x65}) { lose_health(); }

/* ---- the repel ring ---- */
static void use_ring(void) {
    if (!battles_avoided) return;
    if (rd(SAFE_LEVELS + rd(STRENGTHS + encounter)) >= character(1)->level) return;
    unlock_save_ram();
    battles_avoided--;
    lock_save_ram();
    encounter = 0;
    if (battles_avoided) return;
    select_bank(PRG_A000, 19);
    say_number(RING_WORN_OFF);
    end_messages();
    close_windows();
    select_bank(PRG_A000, 25);
    select_bank(PRG_8000, 20);
}

ENTRY(f_25_A4A7, .scratch = {EVENT_AND_MAP_TEMPS}) { use_ring(); }

/* ---- enemies ---- */
#define EASY_RING 0x37                  /* enemies stay away more often */

int easy_ring_worn(void) {
    for (int id = 1; id <= 3; id++)
        if (character(id)->equipment[2] == EASY_RING) return 1;
    return 0;
}

/* `r`: random */
static int is_calm(int steepness, u8 r) {
    u8 chance = rd((easy_ring_worn() ? CHANCES_WITH_RING : CHANCES) + steepness);
    return r >= chance;
}

static void look_for_enemies(void) {
    u8 enemies = rd(AREA_ENEMIES + current_area);
    while (enemies && !(enemies & 7)) enemies = event_value(enemies >> 3);     /* events can change it */
    encounter = 0;
    if (!enemies) {
        calm_steps = 0;
        return;
    }
    int steepness = (enemies & 7) + calm_steps;
    if (steepness > 8) steepness = 8;
    if (is_calm(steepness, random())) return;
    if (++calm_steps > 2) calm_steps = 2;
    u16 group = GROUPS + (enemies >> 3) * 16;
    do encounter = rd(group + (random() >> 4)); while (!encounter);
    select_bank(PRG_A000, 25);
    use_ring();
    select_bank(PRG_A000, 19);
}

/* after a step of the leader */
static void after_step(void) {
    if (encounter | room_change | touched | scripted_move | ride | ride_step || camera_dir & 0x80) return;
    lose_health();
    look_for_enemies();
}

ENTRY(f_20_9516, .scratch = {EVENT_AND_MAP_TEMPS}) { after_step(); }

/* ---- the wipe before a battle ----
 * Black tiles spread from the middle of the picture, symmetrical in all
 * directions. */
static void flush_tiles(void) {
    vram_index = 0;
    vram_request = 1;
}

static void clear_tile(u8 x, u8 y) {
    if (vram_queue[1] >= 20) {
        flush_tiles();
        wait_vram_queue();
        vram_queue[1] = 0;
    }
    cursor_x = x;
    cursor_y = y;
    u16 place = cursor_address();
    u8 *to = &vram_queue[2 + 3 * vram_queue[1]++];
    to[0] = place >> 8;
    to[1] = place;
    to[2] = 0;
    to[3] = VRAM_END;
}

static void clear_four(u8 dx, u8 dy) {
    u8 top = dy > 14 ? 0 : 14 - dy, bottom = 15 + dy > 29 ? 29 : 15 + dy;
    clear_tile(15 - dx, top);
    clear_tile(15 - dx, bottom);
    clear_tile(16 + dx, bottom);
    clear_tile(16 + dx, top);
}

#define wipe_step ram[0x60]              /* runtime/wide.c blacks out the sides in step */

void wipe_picture(void) {
    hook_iris();
    vram_queue[0] = VRAM_BYTES;
    vram_queue[1] = 0;
    for (wipe_step = 0;; wipe_step++) {
        u8 step = rd(WIPE_PATH + wipe_step), a = step >> 4, b = step & 0x0F;
        if (step == 0xFF) break;
        clear_four(a, b);
        clear_four(b, a);
    }
    if (vram_queue[1]) flush_tiles();
}

void start_battle_wipe(void) {
    if (encounter == FINAL_BATTLE) return;
    flash_to(0x30);
    restore_and_show_palette();
    stop_motion();
    wipe_picture();
}

ENTRY(f_20_9641, .scratch = {0x60, 0x61, 0x62, 0x78, 0x79}) { wipe_picture(); }
ENTRY(f_20_9630, .scratch = {0x60, 0x61, 0x62, 0x78, 0x79}) { start_battle_wipe(); }
ALSO(f_20_9643, f_20_9684, f_20_9685, f_20_96B8, f_20_9F73)
