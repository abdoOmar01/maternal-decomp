/* What happens in a round. Every action is a script of small steps. */
#include "battle.h"

/* ---- data in ROM, bank 22 ---- */
#define SCRIPTS 0x97FB                  /* address of the script of each action */

#define FRANKLIN_BADGE 0x68

/* messages */
enum {
    SAY_ATTACK_WHO = 0x03, SAY_DAMAGE = 0x0C, SAY_WON = 0x0D, SAY_LOST = 0x0E, SAY_FELL = 0x10, SAY_SHIELD = 0x17,
    SAY_STONE = 0x19, SAY_BLIND = 0x1B, SAY_TIED = 0x1C, SAY_OFFENSE_UP = 0x20, SAY_OFFENSE_DOWN, SAY_DEFENSE_UP, SAY_SPEED_UP,
    SAY_HAS_OFFENSE, SAY_HAS_DEFENSE, SAY_FIGHT_DOWN, SAY_DEFENSE_DOWN, SAY_CALLS = 0x2D, SAY_SOWS, SAY_EXPERIENCE,
    SAY_TANK_LOST = 0x31, SAY_CRITICAL = 0x38, SAY_CONFUSED, SAY_IS_CONFUSED, SAY_FELL_ASLEEP, SAY_IS_ASLEEP, SAY_PP_UP, SAY_HP_UP,
    SAY_NOBODY_CAME = 0x40, SAY_SILENCE, SAY_CAME, SAY_IS_NUMB = 0x46, SAY_IS_STONE, SAY_STOLE_PP, SAY_NUMB, SAY_POISONED = 0x4B,
    SAY_PSI_BLOCKED = 0x4D, SAY_TIED_UP, SAY_PSI_SHIELD, SAY_BLOCKED = 0x51, SAY_REFLECTED = 0x53, SAY_NO_PP, SAY_NO_EFFECT,
    SAY_ASTHMA, SAY_GUARDING = 0x59, SAY_OFFENSE_ROSE = 0x5C, SAY_POISON_GONE, SAY_CURED, SAY_CAN_MOVE = 0x60, SAY_WOKE, SAY_AWAKE_AGAIN,
    SAY_USES, SAY_TRIES, SAY_SHOCK = 0x67, SAY_IS_SHOCKED, SAY_SHIELD_GONE, SAY_CHECKS, SAY_RESISTS_HEAT, SAY_RESISTS_COLD,
    SAY_RESISTS_THUNDER, SAY_RESISTS_SPRAY = 0x6F, SAY_ASTHMA_GONE, SAY_SOFT, SAY_ASTHMA_BEGINS = 0x74, SAY_BROKE, SAY_JUST_A_STONE = 0x78,
    SAY_LAST_WORDS = 0x79, SAY_STOLE = 0x81, SAY_UNTIED = 0x8B, SAY_CLEAR_AGAIN = 0x8D, SAY_WAKES = 0x8E, SAY_TORE_SPACE,
    SAY_NOTHING_THERE, SAY_USED_UP, SAY_NO_END, SAY_ABOUT_LAST_ROBOT, SAY_ABOUT_ROBOT, SAY_HUGE, SAY_SPEECH, SAY_SONG = 0x9E,
    SAY_DEFEATED = 0xA9, SAY_END, SAY_DESCRIPTION = 0xFF,
};

#define SONG_VICTORY 5
#define SONG_EIGHT_MELODIES 0x19
#define SONG_GIYGAS 0x2C
#define SILENCE 0xFF

/* ---- small tests ---- */
static int is_up(const Fighter *f) { return f->present && !(f->status & UNCONSCIOUS); }
static int one_in(int n) { return random() < 256 / n; }
/* The guest is never hurt; nobody can be hurt by normal means in the last battles. */
static int is_eve(void) { return !is_enemy(target_at) && target->id == EVE; }
static int is_special_battle(void) { return battle_kind > LAMP; }
static int is_special_enemy(void) { return is_enemy(target_at) && is_special_battle(); }

static u16 varied_value(void) { return vary(battle_value); }

/* ---- conditions that scripts test ---- */
/* Chance that somebody hits: half the difference of the two values, from 102 less up. */
static u8 dodge_chance(u8 a, u8 b) {
    int chance = ((0x100 + a - b) >> 1 & 0xFF) - 0x66;
    return chance < 0 ? 0 : chance;
}

static int actor_hits(void) {
    if (ride || target->status & (ASLEEP | NUMB | STONE) || target->effects & BLINDED) return 1;
    return dodge_chance(target->fight, actor->fight) < random();
}

static int is_critical(void) {
    if (is_special_enemy()) return 0;
    u8 chance = dodge_chance(actor->fight, target->fight);
    return random() < chance;
}

static int has_badge(void) {
    if (is_enemy(target_at)) return 0;
    for (int i = 0; i < 8; i++)
        if (rd(target->data + offsetof(Character, items) + i) == FRANKLIN_BADGE) return 1;
    return 0;
}

static int test(u8 condition) {
    switch (condition) {
    case 0: return is_up(actor) && is_up(target);
    case 1: return actor_hits();
    case 2: return is_critical();
    case 3: return actor->effects & BLINDED && !(random() & 0x80);         /* and misses */
    case 4: return !is_enemy(actor_at) && ride;                            /* in the tank */
    case 5: return has_badge();
    case 6: return is_up(target);
    case 7: return (target->traits & (MACHINE | INSECT)) == INSECT;
    case 8: return !(random() & 0x80);
    case 9: return target->traits & MACHINE;
    case 10: return target->traits & FROM_WEAKENING;
    case 11: return touched != 0;                                          /* no way out */
    case 12: return is_guest(target);
    case 13: return battle_kind == GIYGAS || battle_kind == GIYGAS_SINGING;
    }
    fatal("battle script: condition %d", condition);
    return 0;
}

/* ---- targets ---- */
static int is_confused(void) { return actor->status & CONFUSED; }
static u8 side_of(u8 at) { return at & ENEMIES; }

static void find_target(u8 how) {
    switch (how) {
    case 0: break;
    case 1:                             /* the chosen one */
        if (!is_confused()) target_at = actor->aim;
        else do target_at = random() & 0xE0; while (!is_up(target));
        break;
    case 2:                             /* the first one of the other side */
        target_at = side_of(actor_at) ^ ENEMIES;
        if (is_confused() && random() & 0x80) target_at = side_of(actor_at);
        break;
    case 3:                             /* the first one of the own side */
        target_at = side_of(actor_at);
        if (is_confused() && random() & 0x80) target_at ^= ENEMIES;
        break;
    case 4: target_at = actor_at; break;
    case 5: target_at = side_of(actor_at); break;
    case 6: target_at += NEXT_FIGHTER; break;
    }
}

/* ---- bags ---- */
static u16 bag_address(const Fighter *f) { return f->data + offsetof(Character, items); }

static void take_from_bag(u16 bag, u8 place) {
    unlock_save_ram();
    for (; place < 7; place++) wr(bag + place, rd(bag + place + 1));
    wr(bag + 7, 0);
    lock_save_ram();
}

static void use_up_item(void) { take_from_bag(bag_address(actor), actor->item_place); }

int find_food(const Fighter *f, u8 *place, u8 *action) {
    for (int i = 0; i < 8; i++) {
        u8 item = rd(bag_address(f) + i);
        if (!item) continue;
        map_texts();
        *action = rd(ITEMS + item * 8 + ITEM_BATTLE_EFFECT);
        int is_food = rd(ITEMS + item * 8 + ITEM_USERS) & 0x40;
        map_battle_data();
        *place = i;
        if (is_food) return 1;
    }
    return 0;
}

/* of an item or PSI, for messages */
void name_thing(u16 record) {
    thing_name[0] = 0x21;               /* a text that begins with a call */
    thing_name[1] = rd(record);
    thing_name[2] = rd(record + 1);
    thing_name[3] = 0;
}

static void name_item_in_battle(u16 record) {
    map_texts();
    set_article();
    name_thing(record);
    map_battle_data();
}

/* ---- somebody falls ---- */
static void run_action(u8 action);

static void lose(Fighter *f) {
    f->hp = 0;
    f->status = UNCONSCIOUS;
    if (!is_enemy(offset_of(f))) battle_effect(0x15);
    else {
        f->present = 0;
        u32 sum = won_experience[0] | won_experience[1] << 8 | won_experience[2] << 16;
        sum += rd16(f->data + ENEMY_EXPERIENCE);
        for (int i = 0; i < 3; i++) won_experience[i] = sum >> (8 * i);
        won_money += rd16(f->data + ENEMY_MONEY);
        u8 item = rd(f->data + ENEMY_ITEM);
        if (item) won_item = item;
        noise_request = 6;
        vanish(f);
    }
    show_party_status();
}

/* some do something before */
static void die_with(u8 action, u8 who) {
    u8 old_target = target_at, old_actor = actor_at;
    u16 script = battle_script;
    actor_at = who;
    run_action(action);
    battle_script = script;
    actor_at = old_actor;
    target_at = old_target;
}

static void fall(u8 who) {
    Fighter *f = fighter_at(who);
    u8 way = rd(f->data + ENEMY_DEATH) >> 2 & 7;
    if (!is_enemy(who) && f->id == EVE) {
        battle_kind = 0;
        die_with(GUEST_FALLS, who);
        who = target_at;
    } else if (way == 1 || way == 2) {
        die_with(way == 1 ? DIE_WITH_FLASH : DIE_IN_FLAMES, who);
        who = target_at;
    } else lose(f);

    f = fighter_at(who);
    if (!is_enemy(who)) {
        if (f->id != EVE) message(SAY_FELL);
    } else if (battle_kind != GIYGAS_SINGING) message(SAY_LAST_WORDS + (rd(f->data + ENEMY_LAST_WORDS) >> 2 & 7));
}

ENTRY(f_23_B3DD, IN_BATTLE) { fall(rY); }

/* ---- changing values ----
 * They never leave the range from 1 (HP and PP: 0) to twice the usual value; HP
 * and PP end at the usual one. message_number(0) = how much it was. */
static u16_t *word_of(Fighter *f, int field) { return (u16_t *)((u8 *)f + field); }

static int note_change(int change) {
    message_number(0) = change > 0 ? change : 0;
    return change > 0;
}

static void raise_to(u16_t *value, u16 by, u16 most) {
    u32 new = *value + by;
    if (new > most) new = most;
    if (note_change((int)new - *value)) *value = new;
}

static void raise(Fighter *f, int field, u16 by) { raise_to(word_of(f, field), by, base_value(f, field) * 2); }
static void restore(Fighter *f, int field, u16 by) { raise_to(word_of(f, field), by, base_value(f, field)); }

static void lower(Fighter *f, int field, u16 by) {
    u16_t *value = word_of(f, field);
    int new = *value - by;
    if (new < 1) new = 1;
    if (note_change(*value - new)) *value = new;
}

static void raise_speed(Fighter *f, u8 by) {
    int new = f->speed + by;
    u8 most = rd(f->data + BASE_SPEED) * 2;     /* (too small from 128 on) */
    if (new > 0xFF) new = 0xFF;
    if (new > most) new = most;
    if (note_change(new - f->speed)) f->speed = new;
}

static void lower_fight(Fighter *f, u8 by) {
    int new = f->fight - by;
    if (new < 1) new = 1;
    if (note_change(f->fight - new)) f->fight = new;
}

#define EVERYTHING 0xFFFF

/* sound, status window, message */
static void report(u8 sound, u8 text) {
    if (sound) battle_effect(sound);
    show_party_status();
    message(text);
}

static void no_effect(void) { message(SAY_NO_EFFECT); }

/* -> 1 = it had not been so before */
static int change_bits(u8 *bits, u8 mask, int set, u8 text, u8 sound) {
    battle_sound = sound;
    if (set ? *bits & mask : !(*bits & mask)) {
        no_effect();
        return 0;
    }
    if (set) *bits |= mask;
    else *bits &= ~mask;
    report(sound, text);
    return 1;
}

static int give_condition(u8 mask, u8 text) { return change_bits(&target->status, mask, 1, text, 0); }
static void give_effect(u8 mask, u8 text, u8 sound) { change_bits(&target->effects, mask, 1, text, sound); }
static void cure(u8 mask, u8 text) { change_bits(&target->status, mask, 0, text, 10); }
static void end_effect(u8 mask, u8 text, u8 sound) { change_bits(&target->effects, mask, 0, text, sound); }

/* against the target's strength or force; the stronger the actor's wisdom, the better */
static int resists(u8 value) {
    u8 wisdom = actor->wisdom, half = value >> 1;
    if (!wisdom) fatal("no wisdom");            /* the original would stop for ever */
    u8 chance = wisdom > half ? (wisdom - half) * 0x100 / wisdom : 0;
    return random() >= chance;
}

/* ---- damage ---- */
static u16 weakened(const Fighter *f, u16 damage) {
    if (f->traits & elements) {
        damage >>= 1;
        if (!damage) damage = 1;
    }
    elements = 0;
    return damage;
}

/* What waking up from a hit looks at. The original forgets who it was: after a
 * message it takes whatever the text left in a register, so that somebody else
 * may lose a bit of a value. That is only repeated to compare both versions. */
static Fighter *who_was_hit(int forgotten) { return forgotten && run_mode == RUN_VERIFY ? fighter_at(rY) : target; }

static void wake_by_hit(int forgotten) {
    Fighter *f = who_was_hit(forgotten);
    if (f->status & (CONFUSED | SHOCKED) && one_in(4)) {
        f->status &= ~(CONFUSED | SHOCKED);
        message(SAY_CLEAR_AGAIN);
        f = who_was_hit(1);
    }
    if (f->status & ASLEEP && one_in(4)) {
        f->status &= ~ASLEEP;
        message(SAY_WOKE);
    }
}

static void damage(void) {
    u8 old_target = target_at;
    u16 n = varied_value();
    if (target->effects & REFLECTS) {
        message(SAY_REFLECTED);
        target_at = actor_at;
    }
    Fighter *f = target;
    if (f->effects & SHIELDED) n >>= 1;
    if (f->effects & GUARDS) n >>= 1;
    n = weakened(f, n);
    if (!n) n = 1;
    message_number(0) = n;
    message(SAY_DAMAGE);
    int unhurt = is_special_enemy();
    if (battle_kind != TOUGH_ROBOT && is_eve()) unhurt = 1;
    if (!unhurt) {
        int left = f->hp - n;
        f->hp = left;
        if (left <= 0) {
            fall(target_at);
            target_at = old_target;
            return;
        }
    }
    wake_by_hit(unhurt && battle_kind == TOUGH_ROBOT);
    target_at = old_target;
    show_party_status();
}

static void tiny_damage(void) {
    battle_value = random() & (actor->id == EVE ? 0x3F : 3);
    damage();
}

/* half of the defense counts; against more defense it gets harder */
static void set_attack_value(void) {
    int offense = actor->offense, defense = target->defense, n;
    if (offense >= defense) n = offense - defense / 2;
    else {
        n = (u16)(offense * 3) - defense;
        n = n < 0 ? 0 : n / 4;
    }
    if (battle_kind == LAMP) n = (random() & 7) | 4;
    battle_value = n ? n : 1;
}

static void set_critical_value(void) {
    battle_value = actor->offense;
    if (battle_kind == LAMP) battle_value = (random() & 15) | 8;
}

/* ---- effects ---- */
static void heal(u16 by) {
    restore(target, BASE_HP, by);
    report(10, SAY_HP_UP);
}

static void lower_by_half(int field, u8 text) {
    lower(target, field, vary(base_value(target, field) / 2));
    message(text);
}

static void raise_by_usual(int field, u8 text) {
    raise(target, field, vary(base_value(target, field)));
    report(9, text);
}

static void hurt_itself(void) {
    int left = actor->hp - varied_value();
    actor->hp = left;
    if (left > 0) {
        show_party_status();
        return;
    }
    target_at = actor_at;
    fall(actor_at);
}

static void defeat_at_once(void) {
    if (is_special_enemy() || is_eve()) tiny_damage();
    else fall(target_at);
}

static void leave_few_hp(void) {
    if (is_special_enemy() || is_eve()) {
        no_effect();
        return;
    }
    u8 n = (random() & 3) + 1;
    if (target->hp <= n) {
        no_effect();
        return;
    }
    target->hp = n;
    report(0, SAY_CRITICAL);
}

static void give_experience(void) {
    u16 by = varied_value();
    if (!is_enemy(target_at)) {
        u16 at = target->data + offsetof(Character, experience);
        u32 sum = (rd16(at) | rd(at + 2) << 16) + by;
        if (sum > 0xFFFFFF) sum = 0xFFFFFF;
        unlock_save_ram();
        for (int i = 0; i < 3; i++) wr(at + i, sum >> (8 * i));
        lock_save_ram();
    }
    report(10, SAY_EXPERIENCE);
}

static void steal_pp(void) {
    Fighter *f = target;
    if (!f->pp) {
        no_effect();
        return;
    }
    u8 n = f->pp < 10 ? f->pp : 10;
    message_number(0) = n;
    f->pp -= n;
    message(SAY_STOLE_PP);
    restore(actor, BASE_PP, message_number(0));
    target_at = actor_at;
    report(10, SAY_PP_UP);
}

static void steal_food(void) {
    u8 place, action;
    if (is_enemy(target_at) || !find_food(target, &place, &action)) {
        message(SAY_GUARDING);
        return;
    }
    u16 bag = bag_address(target);
    u16 item = ITEMS + rd(bag + place) * 8;
    take_from_bag(bag, place);
    name_item_in_battle(item);
    message(SAY_STOLE);
}

/* The song goes on a little longer each time. */
static void sing_to_giygas(void) {
    change_music(SONG_EIGHT_MELODIES);
    flash_colours(last_speech - SAY_SONG);
    noise_request = 3;
    shake_party(0x0F, SHAKE_LONG);
    message(last_speech);
    change_music(SONG_GIYGAS);
    if (last_speech + 1 != SAY_DEFEATED) {
        last_speech++;
        return;
    }
    burst_of_flashes();
    change_music(SILENCE);
    wait_frames(200);
    for (last_speech = SAY_DEFEATED;; last_speech++) {
        message(last_speech);
        if (last_speech == SAY_DEFEATED + 2) break;
    }
    fall(ENEMIES);
}

static void sing(void) {
    if (battle_kind == GIYGAS_SINGING) {
        sing_to_giygas();
        return;
    }
    change_music(SONG_EIGHT_MELODIES);
    u8 before = music_playing;
    flash_colours(0);
    noise_request = 3;
    wait_frames(56);
    if (before != music_playing) music_request = before;
}

static void do_effect(u8 n) {
    Fighter *f = target;
    switch (n) {
    case 0x00: heal(varied_value()); break;
    case 0x01: restore(f, BASE_PP, varied_value()); report(10, SAY_PP_UP); break;
    case 0x02: raise_speed(f, varied_value()); report(9, SAY_SPEED_UP); break;
    case 0x03: raise_by_usual(BASE_OFFENSE, SAY_OFFENSE_UP); break;
    case 0x04: raise_by_usual(BASE_DEFENSE, SAY_DEFENSE_UP); break;
    case 0x05: battle_value = 0xFFFF; heal(EVERYTHING); break;
    case 0x06:
        if (battle_kind != GIYGAS && battle_kind != GIYGAS_SINGING && is_special_enemy()) tiny_damage();
        else damage();
        break;
    case 0x07: lower(f, BASE_DEFENSE, weakened(f, varied_value())); message(SAY_DEFENSE_DOWN); break;
    case 0x08: lower_fight(f, varied_value()); message(SAY_FIGHT_DOWN); break;
    case 0x09: defeat_at_once(); break;
    case 0x0A: leave_few_hp(); break;
    case 0x0B: lower_by_half(BASE_OFFENSE, SAY_OFFENSE_DOWN); break;
    case 0x0C: lower_by_half(BASE_DEFENSE, SAY_DEFENSE_DOWN); break;
    case 0x0D: give_experience(); break;
    case 0x0E: lose(actor); break;
    case 0x0F: hurt_itself(); break;
    case 0x10: raise(actor, BASE_OFFENSE, varied_value()); message(SAY_OFFENSE_ROSE); break;
    case 0x11: raise(f, BASE_OFFENSE, varied_value()); message(SAY_OFFENSE_UP); break;
    case 0x12: is_special_enemy() || resists(f->strength) ? no_effect() : give_effect(BLINDED, SAY_BLIND, 0); break;
    case 0x13: is_special_enemy() || resists(f->strength) ? no_effect() : (void)give_condition(POISONED, SAY_POISONED); break;
    case 0x14: is_special_enemy() || is_eve() || resists(f->force) ? no_effect() : (void)give_condition(CONFUSED, SAY_CONFUSED); break;
    case 0x15: is_special_enemy() || is_eve() || resists(f->force) ? no_effect() : (void)give_condition(ASLEEP, SAY_FELL_ASLEEP); break;
    case 0x16: is_special_enemy() || is_eve() || resists(f->strength) ? no_effect() : (void)give_condition(NUMB, SAY_NUMB); break;
    case 0x17: is_special_enemy() || !rd16(f->data + BASE_PP) ? no_effect() : give_effect(PSI_BLOCKED, SAY_PSI_BLOCKED, 0); break;
    case 0x18: f->effects |= GUARDS; break;
    case 0x19: give_effect(SHIELDED, SAY_PSI_SHIELD, 10); break;
    case 0x1A: is_special_battle() ? no_effect() : give_effect(REFLECTS, SAY_SHIELD, 10); break;
    case 0x1B: is_special_enemy() || is_eve() ? no_effect() : give_effect(TIED, SAY_TIED_UP, 0); break;
    case 0x1C:
        if (is_special_enemy() || is_eve()) no_effect();
        else if (give_condition(STONE, SAY_STONE)) raise(f, BASE_DEFENSE, vary(base_value(f, BASE_DEFENSE)));
        break;
    case 0x1D:
        if (f->id != NINTEN || f->effects & ASTHMA) break;
        f->effects |= ASTHMA;
        message(SAY_ASTHMA_BEGINS);
        break;
    case 0x1E: resists(f->force) ? no_effect() : (void)give_condition(SHOCKED, SAY_SHOCK); break;
    case 0x1F: cure(POISONED, SAY_POISON_GONE); break;
    case 0x20: cure(ASLEEP, SAY_WOKE); break;
    case 0x21: cure(NUMB, SAY_CAN_MOVE); break;
    case 0x22: end_effect(ASTHMA, SAY_ASTHMA_GONE, 10); break;
    case 0x23: cure(CONFUSED | SHOCKED, SAY_CURED); break;
    case 0x24: end_effect(SHIELDED, SAY_SHIELD_GONE, 2); break;
    case 0x25:
        if (!(f->status & UNCONSCIOUS)) {
            no_effect();
            break;
        }
        f->status = 0;
        battle_value = 0xFFFF;
        restore(f, BASE_HP, EVERYTHING);
        report(10, SAY_AWAKE_AGAIN);
        break;
    case 0x26: cure(STONE, SAY_SOFT); break;
    case 0x27: steal_pp(); break;
    case 0x28: steal_food(); break;
    case 0x29: sing(); break;
    case 0x2A:
        if (f->status & CONFUSED) break;
        f->status |= CONFUSED;
        message(SAY_CONFUSED);
        break;
    default: fatal("battle script: effect %02X", n);
    }
}

/* ---- steps that show something ---- */
/* one of the enemies that wait: takes the actor's shape */
static void call_help(u8 text, u8 text_if_none) {
    message(text);
    for (int i = 4; i < FIGHTERS; i++) {
        Fighter *f = &fighters[i];
        if (f == actor || !(f->effects & HIDDEN)) continue;
        target_at = offset_of(f);
        appear(f);
        f->effects &= ~HIDDEN;
        f->action = 0;
        f->present = actor->present;
        message(SAY_CAME);
        return;
    }
    message(text_if_none);
}

static void show_step(u8 n) {
    static const struct { u8 colour; u16 path; } hits[] = {     /* from 7 on: fire, cold, thunder, light, critical */
        {0x16, SHAKE_ATTACK}, {0x12, SHAKE_ATTACK}, {0x31, SHAKE_ATTACK}, {0x28, SHAKE_ATTACK}, {0x2A, SHAKE_LONG}};
    int at_party = !is_enemy(target_at);
    switch (n) {
    case 0: appear(actor); break;
    case 1:
        if (at_party) battle_result = PARTY_FLED;
        else vanish(target);
        break;
    case 2: at_party ? shake_party(0x0F, SHAKE_ATTACK) : flash_enemy(0x0F, 3); break;
    case 3: at_party ? shake_party(0x0F, SHAKE_EFFECT) : blink_enemy(); break;
    case 4: call_help(SAY_CALLS, SAY_NOBODY_CAME); break;
    case 5: call_help(SAY_SOWS, SAY_SILENCE); break;
    case 6: battle_result = ENEMY_FLED; break;
    default: at_party ? shake_party(hits[n - 7].colour, hits[n - 7].path) : flash_enemy(hits[n - 7].colour, 3); break;
    }
}

/* ---- steps with a number ---- */
static void speech(void) {
    if (battle_kind != GIYGAS) return;
    message(last_speech);
    if (++last_speech == SAY_SONG) battle_kind++;       /* from now on they can sing */
}

static void check(void) {
    message(SAY_CHECKS);
    switch (battle_kind) {
    case 2: message(SAY_HUGE); return;
    case TOUGH_ROBOT: message(SAY_ABOUT_ROBOT); return;
    case LAST_ROBOT: message(SAY_ABOUT_LAST_ROBOT); return;
    case GIYGAS: case GIYGAS_SINGING: message(1); return;
    }
    if (!is_enemy(target_at)) {
        message(SAY_NOTHING_THERE);
        return;
    }
    message_number(0) = target->offense;
    message_number(1) = target->defense;
    message(SAY_HAS_OFFENSE);
    message(SAY_HAS_DEFENSE);
    u8 traits = target->traits;
    if (traits & FROM_HEAT) message(SAY_RESISTS_HEAT);
    if (traits & FROM_COLD) message(SAY_RESISTS_COLD);
    if (traits & FROM_THUNDER) message(SAY_RESISTS_THUNDER);
    if ((traits & (MACHINE | INSECT)) == INSECT) message(SAY_RESISTS_SPRAY);
    message(SAY_DESCRIPTION);
}

static void number_step(u8 step, u8 n) {
    switch (step) {
    case 0: set_attack_value(); break;
    case 1: set_critical_value(); break;
    case 2: battle_value = n; break;
    case 3: speech(); break;
    case 4: elements |= n; break;
    case 5: check(); break;
    case 6: battle_effect(is_enemy(actor_at) ? 15 : 1); break;
    case 7: battle_sound = n; break;
    case 8: message(n); break;
    case 9: battle_effect(n); break;
    }
}

/* ---- PSI and items ---- */
static void play_battle_sound(void) {
    battle_effect(battle_sound);
    battle_sound = 0;
}

/* -> 0 = it does not work, the script ends */
static int pay_psi(u8 n) {
    u16 psi = PSI_LIST + n * 8;
    map_texts();
    battle_value = rd(psi + PSI_COST);
    name_thing(psi);
    map_battle_data();
    message(SAY_TRIES);
    if (actor->effects & PSI_BLOCKED) {
        message(SAY_BLOCKED);
        return 0;
    }
    if (actor->pp < battle_value) {
        message(SAY_NO_PP);
        return 0;
    }
    actor->pp -= battle_value;
    show_party_status();
    play_battle_sound();
    return 1;
}

static void use_item(u8 item, int once) {
    this_item = item;
    name_item_in_battle(ITEMS + item * 8);
    if (!is_enemy(actor_at)) {
        unlock_save_ram();
        if (once) use_up_item();
    }
    message(SAY_USES);
    play_battle_sound();
}

#define bags_left wram[0x141F]          /* uses of the big bag */

/* some things break now and then */
static void wear_out(u8 item, u8 how) {
    name_item_in_battle(ITEMS + item * 8);
    if (is_enemy(actor_at)) return;
    if (how == 2) {
        unlock_save_ram();
        bags_left--;
        lock_save_ram();
        if (bags_left) return;
    } else if (random() & 0xE0) return;
    use_up_item();
    message(how == 0 ? SAY_BROKE : how == 1 ? SAY_JUST_A_STONE : SAY_USED_UP);
}

/* ---- scripts ---- */
enum { STEP_END, STEP_SHOW, STEP_PSI, STEP_ITEM, STEP_EFFECT, STEP_TARGET, STEP_NUMBER, STEP_IF, STEP_IF_NOT, STEP_CALL, STEP_JUMP,
       STEP_REPEAT, STEP_WEAR_OUT };

/* battle_script is left behind the end */
static void run_script(void) {
    for (;;) {
        u16 at = battle_script;
        u8 step = rd(at) >> 4, n = rd(at) & 15;
        switch (step) {
        case STEP_END: battle_script++; return;
        case STEP_SHOW: show_step(n); battle_script++; break;
        case STEP_PSI:
            if (!pay_psi(rd(at + 1))) return;
            battle_script += 2;
            break;
        case STEP_ITEM: use_item(rd(at + 1), n == 1); battle_script += 2; break;
        case STEP_EFFECT: do_effect(rd(at + 1)); battle_script += 2; break;
        case STEP_TARGET: find_target(n); battle_script++; break;
        case STEP_NUMBER: number_step(n, rd(at + 1)); battle_script += 2; break;
        case STEP_IF: battle_script = test(n) ? rd16(at + 1) : at + 3; break;
        case STEP_IF_NOT: battle_script = test(n) ? at + 3 : rd16(at + 1); break;
        case STEP_CALL:
            battle_script = rd16(at + 1);
            run_script();
            battle_script = at + 3;
            break;
        case STEP_JUMP: battle_script = rd16(at + 1); break;
        case STEP_REPEAT: {                     /* the rest up to an end, `n` times, then what follows it */
            u16 end = at;
            for (; n; n--) {
                battle_script = at + 1;
                run_script();
                end = battle_script;
            }
            battle_script = end;
            break; }
        case STEP_WEAR_OUT: wear_out(rd(at + 1), n); battle_script += 2; break;
        default: fatal("battle script %04X: step %02X", at, rd(at));
        }
    }
}

static void run_action(u8 action) {
    battle_script = rd16(SCRIPTS + action * 2);
    run_script();
}

ENTRY(f_23_AD7B, IN_BATTLE) { run_action(rA); }

/* ---- one fighter after the other ---- */
static void act(void) {
    Fighter *f = actor;
    if (!f->present || f->status & UNCONSCIOUS) return;
    if (f->status & STONE) { message(SAY_IS_STONE); return; }
    if (f->status & NUMB) { message(SAY_IS_NUMB); return; }
    if (f->status & ASLEEP) {
        if (random() & 0xE0) {
            message(SAY_IS_ASLEEP);
            return;
        }
        f->status &= ~ASLEEP;
        target_at = actor_at;
        show_party_status();
        message(SAY_WAKES);
        return;
    }
    if (f->status & SHOCKED) { message(SAY_IS_SHOCKED); return; }
    if (f->effects & ASTHMA && f->action != USE_INHALER) { message(SAY_ASTHMA); return; }
    if (f->effects & TIED) {
        if (random() & 0xC0) {
            message(SAY_TIED);
            return;
        }
        f->effects &= ~TIED;
        message(SAY_UNTIED);
        return;
    }
    if (f->status & CONFUSED) message(SAY_IS_CONFUSED);
    run_action(actor->action);
}

ENTRY(f_23_ACD6, IN_BATTLE) { act(); }

static u8 vary_byte(u8 n) {
    u16 varied = vary(n);
    return varied > 0xFF ? 0xFF : varied;
}

ENTRY(f_30_F3FD, .keeps = A) { rA = vary_byte(rA); }

/* The fastest one who has not acted yet, with some luck; who appears goes first. */
static void find_next_actor(void) {
    u8 best = 0;
    for (int i = 0; i < FIGHTERS; i++) {
        const Fighter *f = &fighters[i];
        if (f->action == DONE) continue;
        if (f->action == APPEAR) {
            actor_at = offset_of(f);
            return;
        }
        u8 speed = vary_byte(f->speed);
        if (speed < best) continue;
        best = speed;
        ram[0x62] = offset_of(f);
    }
    actor_at = ram[0x62];
}

ENTRY(f_23_ACA5, IN_BATTLE) { find_next_actor(); }

/* ---- the end ---- */
static int party_is_up(void) {
    for (int i = 0; i < PARTY; i++) {
        const Fighter *f = &fighters[i];
        if (f->present && !is_guest(f) && !(f->status & (UNCONSCIOUS | STONE | NUMB))) return 1;
    }
    return 0;
}

static void lose_battle(void) {
    for (int i = 0; i < PARTY; i++) fighters[i].status = UNCONSCIOUS;
    if (battle_kind == LAST_ROBOT) {
        battle_result = LOST_TO_ROBOT;
        battle_effect(4);
        message(SAY_TORE_SPACE);
        return;
    }
    actor_at = 0;
    message(SAY_LOST);
}

static void win_battle(void) {
    if (ride) message(SAY_TANK_LOST);
    if (battle_kind != GIYGAS_SINGING) {
        change_music(SONG_VICTORY);
        message(SAY_WON);
        return;
    }
    /* (The original forgets to say how much and adds what is left in a variable.) */
    for (target_at = 0; ; target_at += NEXT_FIGHTER) {
        battle_value = 0xFFFF;
        target->status = 0;
        restore(target, BASE_HP, EVERYTHING);
        report(10, 0);
        wait_frames(20);
        if (target_at == 2 * NEXT_FIGHTER) break;
    }
}

static int is_over(void) {
    if (battle_result == PARTY_FLED || battle_result == ENEMY_FLED) return 1;
    if (!party_is_up()) {
        lose_battle();
        return 1;
    }
    if (!(fighters[4].present | fighters[5].present | fighters[6].present | fighters[7].present)) {
        win_battle();
        return 1;
    }
    return battle_kind == LAMP && is_weak(&fighters[0]);        /* it stops by itself */
}

ENTRY(f_23_B75A, .keeps = CARRY, IN_BATTLE) { fC = is_over(); }

int play_round(void) {
    if (is_over()) return 1;
    for (int i = 0; i < FIGHTERS; i++) {
        find_next_actor();
        act();
        actor->action = DONE;
        if (is_over()) return 1;
    }
    if (--rounds_left) return 0;
    if (battle_kind != LAMP) {
        wait_frames(100);
        message(SAY_NO_END);
    }
    return 1;
}

ENTRY(f_23_AC6A, .keeps = CARRY, IN_BATTLE) { fC = play_round(); }

ALSO(f_23_AACC, f_23_AD9C, f_23_ADC4, f_23_ADC9, f_23_ADEC, f_23_ADF1, f_23_AE5D, f_23_AE8E, f_23_AEAB, f_23_AEBD, f_23_AECF,
     f_23_AEE5, f_23_AEE7, f_23_AEEA, f_23_AF03, f_23_AF08, f_23_AF2C, f_23_AF31, f_23_AF39, f_23_AF3E, f_23_AF4E, f_23_AF53,
     f_23_AF7A, f_23_AF7B, f_23_AF92, f_23_AF98, f_23_AFCD, f_23_AFD3, f_23_AFE1, f_23_AFED, f_23_AFF2, f_23_AFFE, f_23_B008,
     f_23_B012, f_23_B022, f_23_B032, f_23_B037, f_23_B041, f_23_B04B, f_23_B055, f_23_B05F, f_23_B069, f_23_B0A4, f_23_B0B0,
     f_23_B0BC, f_23_B0CA, f_23_B0CC, f_23_B0F7, f_23_B112, f_23_B125, f_23_B131, f_23_B150, f_23_B164, f_23_B169, f_23_B174,
     f_23_B180, f_23_B188, f_23_B194, f_23_B1A2, f_23_B1C5, f_23_B1D1, f_23_B1DF, f_23_B1E0, f_23_B202, f_23_B212, f_23_B21D,
     f_23_B22D, f_23_B238, f_23_B23D, f_23_B248, f_23_B250, f_23_B2D9, f_23_B2F9, f_23_B302, f_23_B319, f_23_B320, f_23_B3C2,
     f_23_B3CE, f_23_B3D3, f_23_B3D8, f_23_B42D, f_23_B4CA, f_23_B4E5, f_23_B4FC, f_23_B804, f_23_B863, f_23_B868, f_23_B86B,
     f_23_B86D, f_23_B879, f_23_B88A, f_23_B899, f_23_B8AA, f_23_B8AF, f_23_B8BD, f_23_B8CB, f_23_B8D4, f_23_B8F2, f_23_B915,
     f_23_B924, f_23_B93E, f_23_BA07, f_23_BA1B, f_23_BA2A, f_23_BA3C, f_23_BA6E, f_23_BA7A, f_23_BA86, f_23_BA95, f_23_BAE4,
     f_23_BAF7, f_23_BAFA, f_23_BB0D, f_23_BB25, f_23_BB3D, f_23_BB55, f_23_BB78, f_23_BB83, f_23_BB8C, f_23_BB9A, f_23_BB9D,
     f_23_BBB0, f_23_BBCD, f_23_BBEB, f_23_BBF9, f_23_BC02, f_23_BC0B, f_23_BC14, f_23_BC1D, f_23_BC26, f_23_BC2F, f_23_BC38,
     f_23_BC5D, f_23_BCD0, f_23_BD2B, f_23_BD44, f_23_BD5B, f_23_BD69, f_23_BD7F, f_23_BD95, f_23_BDAB, f_23_BDBE, f_23_BDC6,
     f_23_BDCC, f_23_BDD8, f_23_BDDD, f_23_BDE8, f_23_BDEB, f_23_BDEC, f_23_BE3B, f_23_BE72, f_23_BEC4, f_23_BEF2, f_23_BF00,
     f_23_BF15, f_23_BF2C, f_23_BF58, f_23_BF66, f_23_BF74, f_23_BF8C, f_23_BFAA, f_23_BFD8, f_23_BFE2, f_23_BFE6, f_23_BFEB,
     f_23_BFEF, f_25_A7FC, f_30_F2AE, f_30_F2D5, f_30_FF27, f_30_FEED)
