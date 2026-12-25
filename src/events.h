/* Shared by the command menu, scripts and lists (bank 19 of the original). */
#ifndef EVENTS_H
#define EVENTS_H
#include "game.h"

/* ---- items and PSI: 8 bytes each in bank 0 ----
 * Numbers from $C0 on are PSI, $80-$87 places to teleport to, $90-$9B journeys
 * by vehicle. */
#define ITEMS 0x9800
enum {
    ITEM_NAME,                  /* address */
    ITEM_USERS = 2,             /* b0-5 who can use it, b6 can be eaten, b7 cannot be thrown away */
    ITEM_EQUIP,                 /* b6-7 which kind, b0-5 strength */
    ITEM_EFFECT,                /* outside of battles, see goods.c */
    ITEM_BATTLE_EFFECT,
    ITEM_PRICE,                 /* 2 bytes */
    PSI_COST = 7,
    JOURNEY_TO = 2,             /* 4 bytes: where a journey ends */
};
#define FIRST_PSI 0xC0
#define FIRST_PLACE 0x80
enum { BIG_BAG = 1, BREAD_CRUMBS = 3 };

/* a bag, or the closet of goods that the sister keeps */
typedef struct { u8 *items; int size; } List;
List bag_of(u8 hero);
List closet(void);
int find(List list, u8 item);           /* -> position, -1 = not there; item 0 = a free place */
void take_out(List list, int i);

u8 item_byte(u8 item, int field);       /* maps the items' bank */
u16 item_address(u8 item);              /* the same */
int give_item(void);                    /* this_item to this_hero -> 1 = there was room */
int drop_item(void);                    /* -> 1 = this_hero had it */
int equip_item(void);
void take_off(u8 kind);
void load_price(void);                  /* of this_item -> amount */

/* names in messages */
void name_hero(void);                   /* this_hero at $6D00 */
void name_item(void);                   /* this_item at $6D04 */
void name_user_and_item(void);          /* at $6D20 and $6D24; this_hero -> hero_ptr */

/* Lists to choose from. They set this_hero or this_item. -> 0 = button B */
int choose_member(void);
int choose_from_bags(void);
int choose_from_closet(void);
int choose_from_shop(void);             /* items in the script behind script_pos */
int choose_psi(void);
int choose_place(void);
void enter_player_name(void);
void print_hero_name(void);
void print_item_name(void);

/* ---- Character ---- */
#define hero ((Character *)(wram + hero_ptr - 0x6000))
enum { COLD = 0x01, POISONED = 0x02, STONE = 0x40, UNCONSCIOUS = 0x80 };
#define UNABLE 0xF0                     /* bits of conditions in which nobody can act */

/* ---- messages ---- */
/* position in a table of message numbers */
enum {
    MSG_WHO = 0x02, MSG_WHAT = 0x04, MSG_NO_PROBLEM = 0x06, MSG_NO_FRIENDS = 0x0C, MSG_TRIED = 0x0E,
    MSG_NO_POWER = 0x10, MSG_FORCE = 0x12, MSG_REVIVED = 0x14, MSG_USED = 0x16, MSG_CANNOT_USE = 0x18,
    MSG_DO_NOT = 0x1A, MSG_EQUIPPED = 0x1C, MSG_CANNOT_EQUIP = 0x1E, MSG_THREW_AWAY = 0x20,
    MSG_KEEP_THAT = 0x22, MSG_GAVE_TO = 0x24, MSG_CANNOT_GIVE = 0x26, MSG_BAG_FULL = 0x28,
    MSG_NOTHING = 0x2A, MSG_ATE = 0x2C, MSG_DRANK = 0x2E, MSG_RECOVERED = 0x30, MSG_WENT_UP = 0x32,
    MSG_HP = 0x34, MSG_PP = 0x36, MSG_FIGHT = 0x38, MSG_HERB = 0x42, MSG_CRUMBLED = 0x44,
    MSG_OLD_CRUMBS = 0x46, MSG_FOLLOWED_CRUMBS = 0x48, MSG_RIBBON = 0x4A, MSG_PUT_IN_BAG = 0x4C,
    MSG_TOOK_FROM = 0x4E, MSG_KEPT = 0x50, MSG_MOVED = 0x52, MSG_THREW_OUT = 0x54, MSG_BAG_EMPTY = 0x56,
    MSG_GAVE = 0x58, MSG_POISON_GONE = 0x5A, MSG_COLD_GONE = 0x5C, MSG_GRIPPED = 0x5E,
    MSG_STONE_DEAD = 0x60, MSG_POWER_OFF = 0x62, MSG_RULER = 0x64, MSG_OPENED = 0x66, MSG_FOUND = 0x68,
    MSG_TOOK = 0x6A, MSG_SOFT_AGAIN = 0x6C, MSG_NO_ROOM = 0x6E, MSG_OCARINA = 0x70, MSG_CATCH_THAT = 0x72,
    MSG_DIARY = 0x74, MSG_EMPTY = 0x76, MSG_MAP = 0x78, MSG_NOT_ON_MAP = 0x7A,
    MSG_DAD = 0x7C, MSG_DAD_BREAK = 0x7E, MSG_DAD_CHOICE = 0x80, MSG_DAD_NO = 0x82, MSG_DAD_LUCK = 0x84, MSG_DAD_YES = 0x86,
};
void say(u8 message);                   /* wait for a button first if the last one has not been read */
void say_more(u8 message);              /* right behind the last one */
void say_number(u16 number);
void set_table_message(u8 message);     /* for show_set_message later */
void show_set_message(void);
int end_messages(void);                 /* wait for a button if there was a message -> there was one */
#define NO_BOX 0
#define BOX_TEXT 8

/* ---- scripts ---- */
/* what somebody does with a character or thing: the script tests for it */
enum { BY_TALKING = 0x0A, BY_CHECKING, BY_PSI, BY_ITEM, BY_WALKING = 0x35, BY_SCRIPT = 0x40 };
int run_script_of_object(u8 event);     /* object_ptr -> 1 = it had something to say */
int go_on_with_script(u8 offset);       /* the same from somewhere else */
void back_to_title(void) __attribute__((noreturn));
void load_script(void);                 /* its definition: script_ptr, with its bank */
void map_script_bank(void);
void go_on_after_battle(void);
void show_next_scene(void);             /* scenes.c */
int old_script_pos(const u8 *memory, int a);    /* for .ignored of an ENTRY */
int ask_choice(void);                   /* two answers below the last line: menu_choice, menu_buttons */
void open_cash_window(void);

static inline void vary_amount(u16 n) { amount = vary(n); }
#define battles_avoided wram[0x1419]    /* by the repel ring */
enum { SCENE_CRUMBS = 1, SCENE_HOOK = 2 };      /* scenes.c */
void refresh_after_message(void);       /* wait for a button, then print the status again */
void goods_command(void);
void psi_command(void);
void command_menu(void);
void open_state(void);
void open_town_map(void);
void call_from_dad(void);
int touch(void);                        /* -> 1 = nothing happened, and the pad can be used */
void after_step(void);                  /* encounters.c */
void revive(void);                      /* hero_ptr is awake again */
void rest(void);                        /* everyone recovers */
void flash_screen(void);
void merge_in_flash(void);
void sway_to_song(void);
void show_town_map(void);
void wipe_picture(void);                /* encounters.c */

/* objects.c, object_types.c, party.c, walk.c, palette.c, save.c */
u8 object_in_front(void);               /* -> attr, 0 = nobody */
int touched_object(void);               /* -> its script goes on by itself */
void turn_to_leader(void);
void redraw_object(u8 shape);
int event_flag(u16 at, u8 **byte, u8 *bit);     /* named by the byte at this address -> set */
int present_flag(u8 **byte, u8 *bit);
void start_room_change(u16 a);
int add_member(u8 id);
int update_party(void);
void reorder_party(void);
void jingle(u8 song);
void save_game(void);
void load_game(u8 slot);
int save_is_valid(void);                /* the one just loaded */
void teleport(void);
void fade_out(void);
void fade_to_black(void);
void restore_palette(void);
void fade_in(void);
void flash_to(u8 colour);
void set_backdrop(u8 colour);
void load_palette(u16 a);
void send_colours(u16 from);            /* the same without waiting for the frame */
void send_palette(void);
void buzz(void);
void restore_and_show_palette(void);
void fade_all_to(u8 colour);
void darken_background(void);
void set_scroll(u8 x, u8 y);
void load_picture(void);
void set_picture_banks(u16 a);
void pose_party(u16 a);

/* zero page bytes that the original used for intermediate results */
#define EVENT_TEMPS 0x3F, 0x36, 0x37, 0x38, 0x39, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, \
    0x6D, 0x6E, 0x6F, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F
#define EVENT_AND_MAP_TEMPS MAP_TEMPS, EVENT_TEMPS

#endif
