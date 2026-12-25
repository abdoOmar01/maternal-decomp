/* Using items and PSI outside of battles: what each of them does, and the
 * menu behind "Goods" and "PSI". */
#include "game.h"
#include "funcs.h"
#include "events.h"

#define USE_MENU 0xA29A                 /* bank 19: use, eat, give, throw away, look */
#define WHEN_UNABLE 0xA2A2              /* which of them somebody unconscious can do */
#define ALL_POSSIBLE 0xF0D1
#define LOOK_MESSAGES 0x03E8            /* number of the message about item 0 */

enum { SOUND_RECOVERED = 0x07, SOUND_EQUIPPED = 0x04 };
#define EVERYTHING 1000

/* what an effect returns */
enum {
    DONE,                               /* wait for a button, close the windows */
    AGAIN,                              /* nobody was chosen: back to the list */
    OVER                                /* the map is already back */
};

#define user ((Character *)(wram + hero_ptr - 0x6000))
#define members_shown wram[0x707]

/* who is it for? item_owner = who has it. Not asked if there is only one. */
static int choose_receiver(void) {
    item_owner = this_hero;
    if (members_shown >= 2) {
        u8 page = message_page, low = text_ptr;
        int chosen = choose_member();
        message_page = page;
        text_ptr = (text_ptr & 0xFF00) | low;
        if (!chosen) {
            this_hero = item_owner;
            return 0;
        }
    }
    name_hero();
    return 1;
}

static void set_user(void) { hero_ptr = 0x7400 + this_hero * 64; }
static int is_unable(void) { return user->status & UNABLE; }
static int is_unconscious(void) { return user->status & UNCONSCIOUS; }

static void owner_loses_item(void) {
    u8 id = this_hero;
    this_hero = item_owner;
    drop_item();
    this_hero = id;
}

static int nothing_happened(void) {
    say(MSG_NOTHING);
    return DONE;
}

/* ---- effects on a character ---- */
static u16 missing(u16 now, u16 max) {  /* `amount`, but not more than up to the maximum */
    u16 sum = now + amount;
    return sum > max ? amount + max - sum : amount;
}

void refresh_after_message(void) {
    wait_button();
    print_status();
}

static int recover_hp(void) {
    amount = missing(user->hp, user->max_hp);
    unlock_save_ram();
    user->hp += amount;
    lock_save_ram();
    sound_request = SOUND_RECOVERED;
    say(MSG_HP);
    say_more(MSG_RECOVERED);
    refresh_after_message();
    return DONE;
}

/* awake again: the angel becomes a person, and the order may change */
void revive(void) {
    u16 old = object_ptr;
    update_party();
    int i = 0;
    while (i < PARTY && party[i] != this_hero) i++;
    if (i < PARTY) {
        object_ptr = object_address(&objects[i]);
        u8 bank = bank_shadow[PRG_8000];
        redraw_object(direction(object_at(object_ptr)->facing)->shape);
        select_bank(PRG_8000, bank);
        jingle(0x1D);
        reorder_party();
    }
    unlock_save_ram();
    object_ptr = old;
}

static int cure(u8 condition, u8 message) {
    if (!(user->status & condition)) return nothing_happened();
    unlock_save_ram();
    user->status &= ~condition;
    if (condition & UNCONSCIOUS) {
        user->hp = user->max_hp;
        revive();
    }
    lock_save_ram();
    sound_request = SOUND_RECOVERED;
    say(message);
    refresh_after_message();
    return DONE;
}

/* one of the five stats, 0 = fight... */
static int raise(int stat) {
    u8 *value = &user->stats[stat];
    vary_amount(5);
    if (*value + amount > 0xFF) amount = 0xFF - *value;
    unlock_save_ram();
    *value += amount;
    lock_save_ram();
    say(MSG_FIGHT + stat * 2);
    say_more(MSG_WENT_UP);
    return DONE;
}

/* ---- food and medicine ---- */
static int give_away(void) {            /* somebody unconscious cannot use it */
    owner_loses_item();
    say(MSG_GAVE);
    return nothing_happened();
}

/* The message is set before somebody is chosen, but shown afterwards. */
static int hand_over(u8 message, int while_unconscious) {
    set_table_message(message);
    if (!choose_receiver()) return AGAIN;
    if (!while_unconscious) {
        set_user();
        if (is_unconscious()) return OVER;
    }
    name_user_and_item();
    show_set_message();
    owner_loses_item();
    return DONE;
}

static int feed(u8 message, u16 hp) {
    if (hp == EVERYTHING) amount = hp;
    else vary_amount(hp);
    switch (hand_over(message, 0)) {
    case AGAIN: return AGAIN;
    case OVER: return give_away();
    }
    return recover_hp();
}

static int orange_juice(void) { return feed(MSG_DRANK, 10); }
static int french_fries(void) { return feed(MSG_ATE, 20); }
static int magic_herb(void) { return feed(MSG_ATE, 30); }
static int hamburger(void) { return feed(MSG_ATE, 60); }
static int sports_drink(void) { return feed(MSG_DRANK, 100); }
static int medicine(void) { return feed(MSG_USED, EVERYTHING); }

static int cure_with(u8 condition, u8 message, u8 cured) {
    amount = condition | cured << 8;
    switch (hand_over(message, condition & UNCONSCIOUS)) {
    case AGAIN: return AGAIN;
    case OVER: return give_away();
    }
    return cure(condition, cured);
}
static int antidote(void) { return cure_with(POISONED, MSG_DRANK, MSG_POISON_GONE); }
static int mouthwash(void) { return cure_with(COLD, MSG_USED, MSG_COLD_GONE); }

static int capsule(int stat) {
    amount = (amount & 0xFF00) | (offsetof(Character, stats) + stat);   /* stays if nobody is chosen */
    switch (hand_over(MSG_DRANK, 0)) {
    case AGAIN: return AGAIN;
    case OVER: return give_away();
    }
    return raise(stat);
}
static int fight_capsule(void) { return capsule(0); }
static int speed_capsule(void) { return capsule(1); }
static int wisdom_capsule(void) { return capsule(2); }
static int strength_capsule(void) { return capsule(3); }
static int force_capsule(void) { return capsule(4); }

static int magic_ribbon(void) {
    say(MSG_RIBBON);
    drop_item();
    return raise(4);
}
static int magic_candy(void) {
    say(MSG_ATE);
    drop_item();
    return raise(0);
}

/* a bag with many magic herbs */
#define herbs_left wram[0x141F]
static int big_bag(void) {
    vary_amount(30);
    if (!choose_receiver()) return AGAIN;
    set_user();
    if (is_unconscious()) return give_away();
    name_user_and_item();
    say(MSG_HERB);
    unlock_save_ram();
    herbs_left--;
    lock_save_ram();
    if (!herbs_left) {
        owner_loses_item();
        say(MSG_BAG_EMPTY);
    }
    return recover_hp();
}

/* ---- other items ---- */
static int can_talk(u8 attr) { return (attr & 0x40) && (attr & 0x0F); }

/* Whoever stands there may react to it. -> did */
static int show_to_somebody(u8 event) {
    return can_talk(object_in_front()) && run_script_of_object(event);
}

static int story_item(void) { return show_to_somebody(BY_ITEM) ? DONE : nothing_happened(); }

#define USE_IT (menu_choice == 0)       /* else: eat it */

/* A trail of crumbs leads back to the last telephone. */
static int bread(void) {
    if (!USE_IT) return feed(MSG_ATE, 20);
    List bag = bag_of(this_hero);
    if (find(bag, BREAD_CRUMBS) >= 0) {
        say(MSG_OLD_CRUMBS);
        return DONE;
    }
    int i = find(bag, this_item);
    unlock_save_ram();
    bag.items[i] = BREAD_CRUMBS;
    user->last_x = saved_x;
    user->last_y = saved_y;
    lock_save_ram();
    say(MSG_CRUMBLED);
    return DONE;
}

static int bread_crumbs(void) {
    drop_item();
    unlock_save_ram();
    saved_x = user->last_x;
    saved_y = user->last_y;
    lock_save_ram();
    room_change = 0x40;
    scene = SCENE_CRUMBS;
    say(MSG_FOLLOWED_CRUMBS);
    return DONE;
}

static int berry_tofu(void) { return USE_IT ? story_item() : feed(MSG_ATE, 15); }

static int repel_ring(void) {
    drop_item();
    unlock_save_ram();
    battles_avoided = 10;
    lock_save_ram();
    say(MSG_USED);
    return DONE;
}

static int psi_stone(void) {
    vary_amount(20);
    say(MSG_GRIPPED);
    amount = missing(user->pp, user->max_pp);
    unlock_save_ram();
    user->pp += amount;
    lock_save_ram();
    say(MSG_PP);
    say_more(MSG_RECOVERED);
    if (random() < 0x19) {              /* one in ten */
        drop_item();
        say(MSG_STONE_DEAD);
    }
    refresh_after_message();
    return DONE;
}

static int is_held_back(void) {         /* somewhere PSI cannot take them away */
    if (!(event_flags[31] & 0x02)) return 0;
    say(MSG_FORCE);
    return 1;
}

static int onyx_hook(void) {            /* takes them to Magicant */
    static const u8 magicant[4] = {0x49, 0x9E, 0x44, 0xA8};
    if (is_held_back()) return DONE;
    if (event_flags[28] & 0x80) return nothing_happened();
    unlock_save_ram();
    saved_x = magicant[0] | magicant[1] << 8;
    saved_y = magicant[2] | magicant[3] << 8;
    save_positions();
    remove_member(6);
    scene = SCENE_HOOK;
    room_change = 0x40;
    say(MSG_USED);
    return DONE;
}

static int only_message(u8 message) {
    say(message);
    return DONE;
}
static int ultimate_weapon(void) { return only_message(MSG_POWER_OFF); }
static int ruler(void) { return only_message(MSG_RULER); }
static int diary(void) { return only_message(MSG_DIARY); }

static int ocarina(void) {
    say(MSG_OCARINA);
    jingle(1);
    return only_message(MSG_CATCH_THAT);
}

static int map(void) {
    say(MSG_MAP);
    show_town_map();
    return OVER;
}

/* ---- PSI ---- */
static void pay_psi(void) {
    unlock_save_ram();
    user->pp -= psi_cost;
    lock_save_ram();
}

static int battle_psi(void) {
    say(MSG_TRIED);
    return nothing_happened();
}

static int telepathy(void) {
    pay_psi();
    return show_to_somebody(BY_PSI) ? DONE : battle_psi();
}

static int teleport_psi(void) {
    if (is_held_back()) return DONE;
    if (!choose_place()) return AGAIN;
    pay_psi();
    say(MSG_TRIED);
    end_messages();
    teleport();
    rS = 0xFF;                          /* never back to who opened the menu */
    restart_6502(REST_OF_TELEPORT);     /* main loop, behind entering a room */
}

static int try_on_receiver(void) {
    if (!choose_receiver()) return 0;
    pay_psi();
    say(MSG_TRIED);
    name_user_and_item();
    return 1;
}

static int life_up(u16 hp) {
    if (hp == EVERYTHING) amount = hp;
    else vary_amount(hp);
    if (!try_on_receiver()) return AGAIN;
    return is_unconscious() ? nothing_happened() : recover_hp();
}
static int life_up_1(void) { return life_up(30); }
static int life_up_2(void) { return life_up(80); }
static int life_up_3(void) { return life_up(EVERYTHING); }

static int healing(u8 condition, u8 message) {
    amount = condition | message << 8;
    if (!try_on_receiver()) return AGAIN;
    if (!(condition & UNCONSCIOUS) && is_unconscious()) return nothing_happened();
    return cure(condition, message);
}
static int heal_poison(void) { return healing(POISONED, MSG_POISON_GONE); }
static int heal_stone(void) { return healing(STONE, MSG_SOFT_AGAIN); }
static int super_healing(void) { return healing(UNCONSCIOUS, MSG_REVIVED); }

/* ---- */
static int apply(void) {
    static int (*const effects[])(void) = {
        nothing_happened, story_item, nothing_happened, nothing_happened,
        nothing_happened, bread, berry_tofu, story_item,                        /* 7: phone card */
        repel_ring, nothing_happened, orange_juice, french_fries,
        magic_herb, hamburger, sports_drink, medicine,
        big_bag, antidote, mouthwash, psi_stone,
        magic_ribbon, magic_candy, speed_capsule, wisdom_capsule,
        strength_capsule, force_capsule, fight_capsule, diary,
        nothing_happened, nothing_happened, onyx_hook, bread_crumbs,
        ultimate_weapon, ruler, map, ocarina,
        battle_psi, telepathy, teleport_psi, life_up_1,
        life_up_2, life_up_3, heal_stone, battle_psi,
        heal_poison, super_healing,
    };
    u8 n = item_byte(this_item, ITEM_EFFECT);
    if (n >= sizeof effects / sizeof *effects) fatal("item %02X: unknown effect %02X", this_item, n);
    return effects[n]();
}

/* ---- the Goods menu ---- */
static int message(u8 n) { return only_message(n); }

/* the two guests count as one */
static int can_use(void) {
    static const u8 bits[8] = {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x20};
    return item_byte(this_item, ITEM_USERS) & bits[this_hero];
}

static int use(void) {
    if (item_byte(this_item, ITEM_EQUIP)) {
        if (!can_use() || !equip_item()) return message(MSG_CANNOT_EQUIP);
        say(MSG_EQUIPPED);
        sound2_request = SOUND_EQUIPPED;
        return DONE;
    }
    if (!(item_byte(this_item, ITEM_USERS) & 0x3F)) {   /* nobody can */
        say(MSG_USED);
        return nothing_happened();
    }
    return can_use() ? apply() : message(MSG_CANNOT_USE);
}

static int eat(void) { return item_byte(this_item, ITEM_USERS) & 0x40 ? apply() : message(MSG_DO_NOT); }

static int throw_away(void) {
    if (item_byte(this_item, ITEM_USERS) & 0x80 || !drop_item()) return message(MSG_KEEP_THAT);
    return message(is_unable() ? MSG_THREW_OUT : MSG_THREW_AWAY);
}

static int look(void) { return say_number(LOOK_MESSAGES + this_item), DONE; }

/* Those who are able do it themselves; else the leader does. */
static int give(void) {
    if (members_shown == 1) return message(MSG_NO_FRIENDS);
    if (this_item == BREAD_CRUMBS) return message(MSG_CANNOT_GIVE);
    if (!choose_receiver()) return AGAIN;
    int to_owner = this_hero == item_owner;
    if (give_item()) owner_loses_item();
    else if (!to_owner) return message(MSG_BAG_FULL);
    if (to_owner) return message(is_unable() ? MSG_MOVED : MSG_KEPT);
    int owner_unable = is_unable();
    set_user();
    if (owner_unable) return message(is_unable() ? MSG_MOVED : MSG_TOOK_FROM);
    return message(is_unable() ? MSG_PUT_IN_BAG : MSG_GAVE_TO);
}

static void finish(int result) {
    if (result == OVER) return;
    end_messages();
    close_windows();
}

/* -> AGAIN = back to the list */
static int use_chosen_item(void) {
    static int (*const actions[])(void) = {use, eat, give, throw_away, look};
    for (;;) {
        open_window(USE_WINDOW);
        set_user();
        menu_with(USE_MENU, is_unable() && this_item != BREAD_CRUMBS ? WHEN_UNABLE : ALL_POSSIBLE);
        if (!(menu_buttons & BUTTON_A)) return AGAIN;
        mark_choice(CURSOR);
        name_user_and_item();
        int result = actions[menu_choice]();
        if (result != AGAIN) return result;
    }
}

void goods_command(void) {
    int result;
    do {
        if (!choose_from_bags()) {
            close_windows();
            return;
        }
        result = use_chosen_item();
    } while (result == AGAIN);
    finish(result);
}

void psi_command(void) {
    int result;
    do {
        if (!choose_psi()) {
            close_windows();
            return;
        }
        name_user_and_item();
        psi_cost = item_byte(this_item, PSI_COST);
        result = user->pp >= psi_cost ? apply() : message(MSG_NO_POWER);
    } while (result == AGAIN);
    finish(result);
}
ALSO(f_19_A238, f_19_A262, f_19_A26A, f_19_A2C6, f_19_A315, f_19_A37D, f_19_A390, f_19_A3A9, f_19_A3BC, f_19_A427,
     f_19_A43E, f_19_A443, f_19_A445, f_19_A44B, f_19_A451, f_19_A465, f_19_A478, f_19_A49A, f_19_A4CF, f_19_A4DB,
     f_19_A4E0, f_19_A4E5, f_19_A4EB, f_19_A4F0, f_19_A4F5, f_19_A4FA, f_19_A4FF, f_19_A504, f_19_A50C, f_19_A53E,
     f_19_A542, f_19_A544, f_19_A54B, f_19_A564, f_19_A567, f_19_A56A, f_19_A56F, f_19_A577, f_19_A57A, f_19_A59B,
     f_19_A59D, f_19_A5C5, f_19_A5E2, f_19_A612, f_19_A62C, f_19_A63B, f_19_A63E, f_19_A641, f_19_A643, f_19_A659,
     f_19_A65E, f_19_A661, f_19_A681, f_19_A6A5, f_19_A6B4, f_19_A6D1, f_19_A6E0, f_19_A6F0, f_19_A728, f_19_A738,
     f_19_A73F, f_19_A746, f_19_A74D, f_19_A756, f_19_A75F, f_19_A79A, f_19_A7A7, f_19_A7B4, f_19_A7BB, f_19_A7C2,
     f_19_A7C9, f_19_A7D0, f_19_A7D7, f_19_A912, f_19_A924, f_19_A92D, f_19_A964, f_19_A972, f_19_A98B, f_19_A990,
     f_19_A9A1, f_19_A9A3, f_19_A9B1, f_19_A9C7, f_19_A9D6, f_19_AA3F, f_19_AA4E, f_19_AA7C)
