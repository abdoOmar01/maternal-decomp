/* What everybody does in a round: chosen in the menu, or by the program. */
#include "battle.h"

/* ---- data in ROM, bank 22 ---- */
#define USUAL_TARGETS 0x9EC7            /* 2 bits for each action: NO_TARGET.. */
/* menus */
#define COMMAND_MENU 0x9F6B
#define COMMAND_ITEMS 0x9F73
#define COMMAND_ITEMS_WITH_SING 0x9F7B
#define COMMAND_ITEMS_LAMP 0x9F83
#define TARGET_MENU 0x9F8B
#define GOODS_MENU 0x9F95
#define PSI_MENU 0x9F9D
#define PSI_PAGE_MENU 0x9FA7
#define AUTO_SIGN 0x9714                /* shape */
#define THING_X 0x9FB2                  /* of the two columns */
#define THING_Y 0x9FB4                  /* of the four rows */

enum { USE_ANTIDOTE = 0x7C, USE_BREAD = 0x84 };
#define can_sing (event_flags[28] & 0x80)
#define things (*(u16_t *)&ram[0x5C])   /* 8 items, or the known PSI: address */

enum { UNABLE_TO_CHOOSE = 0xF4 };       /* conditions */

static int is_present(u8 at) { return fighter_at(at)->present != 0; }
static int is_awake(u8 at) { return is_present(at) && !(fighter_at(at)->status & UNCONSCIOUS); }

/* ---- lists ---- */
/* on its own side or the other one, or no target at all */
u8 usual_target(u8 action) { return rd(USUAL_TARGETS + (action >> 2)) >> (6 - 2 * (action & 3)) & 3; }

ENTRY(f_23_AC23, .keeps = A | ZERO, .scratch = {0x60, 0x61}) {
    rA = usual_target(rA);
    fZ = !rA;
}

/* a mark at the chosen position; the columns are `width` apart */
static void mark_chosen(u8 width) {
    cursor_y += menu_choice & ~1;
    if (menu_choice & 1) cursor_x += width;
    show(MARK);
}

#define listed (&ram[0x591])            /* offset + 1 of each fighter in the list; 0 = none */

/* names of the fighters on the side of `target`, except guests */
static void list_targets(void) {
    cursor_y = 18;
    listed[-1] = 1;
    for (int i = 0; i < 4; i++) listed[i] = 0;
    u8 first = target_at, n = 0;
    for (int i = 0; i < 4; i++, target_at += NEXT_FIGHTER) {
        if (!target->present || (!is_enemy(target_at) && is_guest(target))) continue;
        listed[n++] = target_at + 1;
        set_names();
        show(TARGET_NAME);
        cursor_y++;
    }
    target_at = first;
}

/* -> 0 = button B */
static int choose_from_side(void) {
    do {
        show(TARGETS);
        list_targets();
        menu_at(TARGET_MENU);
        if (menu_buttons & BUTTON_B) return 0;
    } while (!(menu_buttons & BUTTON_A));
    target_at = listed[menu_choice] - 1;
    actor->aim = target_at;
    return 1;
}

static int choose_target(u8 action) {
    u8 side = usual_target(action);
    if (side == NO_TARGET) return 1;
    target_at = (actor_at & ENEMIES) ^ (side == OTHER_SIDE ? ENEMIES : 0);
    return choose_from_side();
}

/* an item's or PSI's name at one of 8 positions */
static void show_thing(int i, u16 record) {
    cursor_x = rd(THING_X + (i & 1));
    cursor_y = rd(THING_Y + (i >> 1));
    map_texts();
    target_name[0] = 4;                 /* the text goes on at.. */
    target_name[1] = rd(record);
    target_name[2] = rd(record + 1);
    show(THING_NAME);
}

static int refuse(u8 layout) {
    show(layout);
    wait_for_a_or_b();
    return 0;
}

static u8 record_byte(u16 record, int field) {
    map_texts();
    u8 value = rd(record + field);
    map_battle_data();
    return value;
}

/* ---- the commands: -> 1 = something has been chosen, 0 = back ---- */
static int can_use(const Fighter *f, u16 item) { return record_byte(item, ITEM_USERS) >> (f->id - 1) & 1; }

static int choose_goods(void) {
    show(THINGS);
    for (int i = 0; i < 8; i++)
        if (rd(things + i)) show_thing(i, ITEMS + rd(things + i) * 8);
    do {
        menu_with(GOODS_MENU, things);
        if (menu_buttons & BUTTON_B) return 0;
    } while (!(menu_buttons & BUTTON_A));
    mark_chosen(12);
    actor->item_place = menu_choice;
    u16 item = ITEMS + rd(things + menu_choice) * 8;
    if (!can_use(actor, item)) {
        set_names();
        return refuse(NOT_FOR_YOU);
    }
    u8 action = record_byte(item, ITEM_BATTLE_EFFECT);
    if (!action) return refuse(record_byte(item, ITEM_EQUIP) ? CANNOT_EQUIP_NOW : CANNOT_USE);
    actor->action = action;
    return choose_target(action);
}

#define shown_psi (&ram[0x580])         /* number at each position */

static void show_psi_page(int page) {
    show(THINGS);
    show(PSI_PAGE);
    for (int i = 0; i < 8; i++) shown_psi[i] = rd(things + page) << i & 0x80 ? page * 8 + i : 0;
    for (int i = 0; i < 8; i++)
        if (shown_psi[i]) show_thing(i, PSI_LIST + shown_psi[i] * 8);
}

enum { NEXT_PAGE, CHOSEN, BACK };

/* first the page as a whole, then one of its positions */
static int choose_from_page(void) {
    for (;;) {
        menu_at(PSI_PAGE_MENU);
        if (menu_buttons & (LEFT | DOWN)) {
            menu_at(PSI_MENU);
            if (menu_buttons & UP) continue;
            if (menu_buttons & BUTTON_B) return BACK;
            if (menu_buttons & BUTTON_A) return CHOSEN;
            continue;
        }
        if (menu_buttons & (BUTTON_A | RIGHT)) return NEXT_PAGE;
        if (menu_buttons & BUTTON_B) return BACK;
    }
}

static int choose_psi_in_battle(void) {
    for (int page = 1;; page = page == 7 ? 1 : page + 1) {
        if (!rd(things + page)) continue;
        show_psi_page(page);
        int answer = choose_from_page();
        if (answer == BACK) return 0;
        if (answer == NEXT_PAGE) continue;
        u8 action = record_byte(PSI_LIST + shown_psi[menu_choice] * 8, ITEM_BATTLE_EFFECT);
        if (!action) return refuse(CANNOT_USE);
        actor->action = action;
        return choose_target(action);
    }
}

static int has_any(u16 list, int first) {
    for (int i = first; i < 8; i++)
        if (rd(list + i)) return 1;
    return 0;
}

static void start_auto_fight(void) {
    wait_vram_queue();
    auto_fight = 1;
    sprites[28] = (Sprite){.count = 4, .x = 0xD0, .y = 0x47, .shape = AUTO_SIGN};
    vram_request = 1;
}

static int check_enemy(void) {
    target_at = ENEMIES;
    if (!choose_from_side()) return 0;
    actor->action = CHECK;
    return 1;
}

static int can_choose(const Fighter *f) { return f->present && !(f->status & UNABLE_TO_CHOOSE) && !(f->effects & TIED); }

/* to the last one before who has chosen something, if there is one */
static void go_back(void) {
    while (actor_at) {
        actor_at -= NEXT_FIGHTER;
        if (can_choose(actor)) return;
    }
}

enum { FIGHT, AUTO, PSI, DEFENSE, GOODS, FLEE, LOOK, SONG };

static u8 choose_command(void) {
    u16 items = battle_kind == LAMP ? COMMAND_ITEMS_LAMP : can_sing ? COMMAND_ITEMS_WITH_SING : COMMAND_ITEMS;
    menu_with(COMMAND_MENU, items);
    if (menu_buttons & BUTTON_B) return 0xFF;
    mark_chosen(9);
    return menu_choice;
}

static void show_who_acts(void) {
    show(WHO_ACTS);
    set_names();
    map_texts();
    text_width = 0;
    set_text(0x8E7A);
    print_line_with_marks();
    map_battle_data();
}

/* -> 0 = back to somebody before */
static int command_menu_of_actor(void) {
    for (int whole = 1;;) {
        if (whole) show_who_acts();
        whole = 0;
        show(can_sing ? COMMANDS_WITH_SING : COMMANDS);
        switch (choose_command()) {
        case FIGHT:
            actor->action = ATTACK;
            if (choose_target(ATTACK)) return 1;
            break;
        case AUTO: start_auto_fight(); return 1;
        case PSI:
            things = actor->data + offsetof(Character, psi);
            if (!has_any(things, 1)) break;         /* the first 8 are of no use in battles */
            if (choose_psi_in_battle()) return 1;
            whole = 1;
            break;
        case DEFENSE: actor->action = GUARD; return 1;
        case GOODS:
            things = actor->data + offsetof(Character, items);
            if (!has_any(things, 0)) break;
            if (choose_goods()) return 1;
            whole = 1;
            break;
        case FLEE: actor->action = RUN; return 1;
        case LOOK: if (check_enemy()) return 1; break;
        case SONG: actor->action = SING; return 1;
        default: go_back(); return 0;
        }
    }
}

ENTRY(f_23_A7DA, .keeps = CARRY, IN_BATTLE) { fC = !command_menu_of_actor(); }

/* ---- the program chooses for the party ---- */
static u8 random_awake_fighter(void) {
    u8 at;
    do at = random() & 0xE0; while (!is_awake(at));
    return at;
}

static void random_enemy(void) {
    u8 at;
    do at = (random() & 0xE0) | ENEMIES; while (!is_awake(at));
    actor->aim = at;
}

int is_known_psi(const Fighter *f, u8 n) { return rd(f->data + offsetof(Character, psi) + (n >> 3)) & 0x80 >> (n & 7); }

/* -> 1 = `actor` can do that */
static int try_psi(u8 n) {
    if (!is_known_psi(actor, n)) return 0;
    actor->action = record_byte(PSI_LIST + n * 8, ITEM_BATTLE_EFFECT);
    battle_value = record_byte(PSI_LIST + n * 8, PSI_COST);
    return actor->pp >= battle_value && !(actor->effects & PSI_BLOCKED);
}

/* the first of the party, except guests, with one of these conditions (or few HP) -> found; else target = the last */
#define FEW_HP 0
static int find_patient(u8 conditions) {
    for (target_at = 0;; target_at += NEXT_FIGHTER) {
        const Fighter *f = target;
        int here = f->present && !is_guest(f);
        if (conditions == UNCONSCIOUS) { if (here && f->status & UNCONSCIOUS) return 1; }
        else if (here && !(f->status & UNCONSCIOUS) && (conditions == FEW_HP ? is_weak(f) : f->status & conditions)) return 1;
        if (target_at == 3 * NEXT_FIGHTER) return 0;
    }
}

enum { HEAL_1 = 8, HEAL_2, HEAL_3, CURE_NUMB = 0x11, CURE_STONE, CURE_SLEEP, REVIVE };     /* PSI numbers */

/* (The original was also meant to heal everybody at once, but its test for that
 * can never be true.) */
static int heal_somebody(void) {
    if (!find_patient(FEW_HP)) return 0;
    for (u8 at = 0; at < ENEMIES; at += NEXT_FIGHTER)       /* the last one */
        if (is_awake(at) && is_weak(fighter_at(at))) target_at = at;
    if (try_psi(HEAL_3) || try_psi(HEAL_2) || try_psi(HEAL_1)) return 1;
    u8 place, action;
    if (!find_food(actor, &place, &action) || action == USE_ANTIDOTE || action == USE_BREAD) return 0;
    actor->item_place = place;
    actor->action = action;
    return 1;
}

static int cure_somebody(void) {
    if (!find_patient(0x70)) return 0;
    u8 status = target->status;
    if (status & NUMB && try_psi(CURE_NUMB)) return 1;
    if (status & (NUMB | ASLEEP) && try_psi(CURE_SLEEP)) return 1;
    return try_psi(CURE_STONE);
}

static void choose_for_hero(void) {
    if ((find_patient(UNCONSCIOUS) && try_psi(REVIVE)) || heal_somebody() || cure_somebody()) {
        actor->aim = target_at;
        return;
    }
    actor->action = ATTACK;
    random_enemy();
}

/* ---- the enemies choose ---- */
static int target_is(u8 id) {
    for (int i = 3; i >= 0; i--)
        if (party[i] == id && is_awake(i * NEXT_FIGHTER)) {
            target_at = i * NEXT_FIGHTER;
            return 1;
        }
    return 0;
}

static void random_target_on(u8 side) {
    do target_at = random_awake_fighter(); while (is_enemy(target_at) != side);
}

static void choose_victim(void) {
    if (battle_kind == TOUGH_ROBOT && target_is(6)) return;
    if (battle_kind == LAST_ROBOT && (target_is(1) || target_is(2) || target_is(4))) return;
    if (target_is(7)) return;
    random_target_on(0);
}

static void choose_for_enemy(void) {
    actor->action = actor->actions[random() & 7];
    switch (usual_target(actor->action)) {
    case OWN_SIDE: random_target_on(ENEMIES); break;
    case OTHER_SIDE: choose_victim(); break;
    }
    actor->aim = target_at;
}

static void choose_by_itself(void) { is_enemy(actor_at) ? choose_for_enemy() : choose_for_hero(); }

ENTRY(f_23_A573, IN_BATTLE) { choose_by_itself(); }

/* ---- everybody in turn ---- */
/* -> 0 = back to somebody before */
static int choose_for_actor(void) {
    int by_player = !auto_fight && !is_enemy(actor_at) && !is_guest(actor);
    if (by_player) {
        if (!command_menu_of_actor()) return 0;
        by_player = !auto_fight;
    }
    if (!by_player) choose_by_itself();
    if (actor->action == DEFEND || actor->action == GUARD) actor->effects |= GUARDS;
    return 1;
}

void choose_commands(void) {
    int at = 0;
    while (at < FIGHTERS * NEXT_FIGHTER) {
        actor_at = at;
        actor->action = 0;
        actor->effects &= ~GUARDS;
        if (can_choose(actor) && !choose_for_actor()) at = actor_at;    /* somebody before, or the first one again */
        else at += NEXT_FIGHTER;
    }
    actor_at = 0;
}

ENTRY(f_23_A50A, IN_BATTLE) { choose_commands(); }

ALSO(f_23_A53F, f_23_A6C2, f_23_A740, f_23_A74A, f_23_A7A3, f_23_A7AB, f_23_A7BE, f_23_A7DD, f_23_A7DF, f_23_A801, f_23_A802,
     f_23_A814, f_23_A847, f_23_A86B, f_23_A87D, f_23_A87F, f_23_A888, f_23_A8BA, f_23_A8BF, f_23_A8E2, f_23_A8E7, f_23_A90D,
     f_23_A945, f_23_A962, f_23_A991, f_23_A9B3, f_23_AA08, f_23_AA67, f_23_AAA4, f_23_AABC, f_23_AAE9, f_23_AB10, f_23_AB61,
     f_23_ABC2, f_23_AC06, f_23_AC49, f_30_F5F7)
