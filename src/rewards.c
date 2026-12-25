/* After a battle: money, experience, higher levels and new PSI. */
#include "battle.h"

/* ---- data in ROM, bank 0 ----
 * The records behind the items and PSI tell how each hero grows. */
#define GROWTH (0xB8 + this_hero)       /* as an item number */
enum { NEEDS = 0, PSI_COLUMN = 2, GROWS = 3 };  /* 5 bytes from GROWS on: for the five values from fight on */

#define member character_of(object_at(object_ptr))
#define MOST_LEVELS 99
#define grown (&ram[0x58])              /* by how much each value goes up: 5 bytes */
#define grown_most ram[0x5D]            /* the same for HP or PP */

enum { SAY_LEVEL_UP = 0x82, SAY_NEW_PSI, SAY_MOST_HP, SAY_MOST_PP, SAY_FIGHT, SAY_PICKED_UP = 0x8C };
#define SONG_LEVEL_UP 0x1F
#define SILENCE 0xFF

/* a number of 3 bytes, at most $FFFFFF */
static u32 number3(const u8 *n) { return n[0] | n[1] << 8 | n[2] << 16; }

static void add_to(u8 *n, u32 by) {
    u32 sum = number3(n) + by;
    if (sum > 0xFFFFFF) sum = 0xFFFFFF;
    for (int i = 0; i < 3; i++) n[i] = sum >> (8 * i);
}

/* ---- levels ---- */
static u32 experience_for(u8 level) {
    u32 n = level + 1;
    return (n + 1) * n * n * rd(item_address(GROWTH) + NEEDS) >> 8;
}

ENTRY(f_30_DB40, .scratch = {0x60, 0x61, 0x62, 0x63, 0x68, 0x69}) {
    u32 n = experience_for(rA);
    ptr_a = n;
    ram[0x66] = n >> 16;
}

/* `most` HP or PP follow a value; the further behind, the faster */
static void grow_most(u16_t *most, u16 goal, u8 text) {
    int behind = goal - *most;
    u8 step = behind < 0 ? 1 : behind > 0xFF ? 8 : behind;
    step *= 2;
    if (step > 16) step = 16;
    grown_most = (random() >> 4) * step >> 4;
    *most += grown_most;
    if (grown_most) message(text);
}

/* -> 0 = there are no higher levels */
static int level_up(void) {
    if (member->level >= MOST_LEVELS) return 0;
    member->level++;
    update_open_status();
    unlock_save_ram();
    play_music(SILENCE);
    play_music(SONG_LEVEL_UP);
    message(SAY_LEVEL_UP);
    u16 growth = item_address(GROWTH);
    for (int i = 0; i < 5; i++) grown[i] = (u8)((random() >> 6) + rd(growth + GROWS + i)) >> 1;
    for (int i = 0; i < 5; i++) {
        int room = 0xFF - member->stats[i];
        if (grown[i] > room) grown[i] = room;
        member->stats[i] += grown[i];
        if (grown[i]) message(SAY_FIGHT + i);
    }
    member->offense += grown[0];
    member->defense += grown[1];
    u8 strength = member->stats[3], force = member->stats[4];
    grow_most(&member->max_hp, strength + (strength + 20 > 0xFF ? 0xFF : strength + 20), SAY_MOST_HP);
    if (this_hero < LLOYD) grow_most(&member->max_pp, force + force / 2, SAY_MOST_PP);
    return 1;
}

ENTRY(f_30_DB6C, .keeps = CARRY, IN_BATTLE) { fC = !level_up(); }

/* each PSI that this hero is able to learn at this level, with 1 chance in 4 */
static void learn_psi(void) {
    if (touched) return;
    u8 column = rd(item_address(GROWTH) + PSI_COLUMN);
    if (!column) return;
    for (int psi = FIRST_PSI; psi <= 0xFF; psi++) {
        this_item = psi;
        if (rd(item_address(psi) + column) >= member->level) continue;
        u8 *known = &member->psi[(psi - FIRST_PSI) >> 3], bit = 0x80 >> (psi & 7);
        if (*known & bit || random() & 0xC0) continue;
        *known |= bit;
        sound_request = 9;
        message(SAY_NEW_PSI);
    }
}

ENTRY(f_30_DC87, IN_BATTLE) { learn_psi(); }

static void reward_hero(int i, u32 experience) {
    this_hero = party[i];
    actor_at = i * NEXT_FIGHTER;
    object_ptr = object_address(&objects[i]);
    if (member->status & UNCONSCIOUS) return;
    if (!battle_result) {
        add_to(member->experience, experience);
        while (number3(member->experience) >= experience_for(member->level) && level_up());
    }
    learn_psi();
}

/* ---- what the enemies had ---- */
/* The cheaper it is, the more often they leave it behind. */
static int find_item(void) {
    this_item = won_item;
    select_bank(PRG_A000, 19);
    load_price();
    u8 mask = 0xFE;
    for (u8 high = (amount >> 8) | 0x1F; !(high & 0x80); high <<= 1) mask <<= 1;
    amount = (amount & 0xFF00) | mask;
    if (random() & mask) return 0;
    name_item();
    for (int i = 0; i < PARTY; i++) {
        if (!is_hero(i)) continue;
        this_hero = party[i];
        if (!give_item()) continue;
        select_bank(PRG_A000, 23);
        sound_request = 6;
        message(SAY_PICKED_UP);
        return 1;
    }
    return 0;
}

void share_rewards(void) {
    if (easy_ring_worn()) {                     /* four times the experience, twice the money */
        u16 quadrupled = (won_experience[0] | won_experience[1] << 8) * 4;
        won_experience[0] = quadrupled;
        won_experience[1] = quadrupled >> 8;
        won_money *= 2;
    }
    u32 share = (number3(won_experience) + list_page - 1) / list_page;      /* list_page: how many are awake */
    for (int i = 0; i < 3; i++) won_experience[i] = share >> (8 * i);
    unlock_save_ram();
    for (int i = 0; i < PARTY; i++)
        if (is_hero(i)) reward_hero(i, share);
    update_open_status();
    if (!battle_result) {
        unlock_save_ram();
        add_to(&wram[0x1412], won_money);       /* the bank account */
        add_to(&wram[0x1415], won_money);       /* what Dad tells about it */
        if (won_item && find_item()) return;    /* (the save RAM stays unlocked) */
    }
    lock_save_ram();
}

ENTRY(f_30_FEF8, IN_BATTLE) { share_rewards(); }
ALSO(f_30_DC11, f_30_DC38, f_30_DC3F, f_30_DC64, f_30_DC70, f_30_DC71, f_30_DCCD, f_30_DCDF, f_30_DCE6, f_30_DCE8)
