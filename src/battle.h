/* Battles (bank 23 of the original). */
#ifndef BATTLE_H
#define BATTLE_H
#include "game.h"
#include "funcs.h"
#include "events.h"

/* ---- fighters ----
 * Places 0-3 are the party, 4-7 the enemies. Variables name one by its offset:
 * place * 32, so b7 = an enemy. */
typedef struct {
    u8 present;                 /* 0 = nobody, or gone */
    u8 status;                  /* conditions as in events.h, and those below */
    u8 traits;
    u16_t hp, pp, offense, defense;
    u8 fight, speed, wisdom, strength, force;
    union {
        u8 actions[8];          /* enemies: one of them at random */
        struct { u8 item_place; /* party: the item to use, position in the bag */
                 u8 id; };
    };
    u16_t data;                 /* address of the Character or Enemy: names and the usual values */
    u8 place;                   /* enemies: b0-1 place in the picture, b2-4 letter behind the name */
    u8 unused;
    union { u8 aim;             /* whom the action is for */
            u8 sprite_tiles; }; /* enemies: size of their Sprite */
    u8 action;                  /* DONE, or number of a script, see battle_actions.c */
    u8 effects;
    u8 unused2;
} Fighter;
#define fighters ((Fighter *)(ram + 0x600))
#define FIGHTERS 8
#define NEXT_FIGHTER 32
#define ENEMIES 0x80            /* offset of the first enemy */
static inline Fighter *fighter_at(u8 offset) { return (Fighter *)(ram + 0x600 + offset); }
static inline u8 offset_of(const Fighter *f) { return (const u8 *)f - (ram + 0x600); }
int fight(void);                        /* -> 1 = everybody is unconscious */
int finish_battle(void);                /* the same from the menus on, see save_point */
static inline int is_enemy(u8 offset) { return offset & ENEMIES; }

enum { SHOCKED = 0x04, CONFUSED = 0x08, ASLEEP = 0x10, NUMB = 0x20 };     /* status, besides COLD, POISONED... */
/* traits: protection from an element halves what it does */
enum { INSECT = 0x01, FROM_LIGHT = 0x02, FROM_WEAKENING = 0x04, FROM_THUNDER = 0x10, FROM_COLD = 0x20, FROM_HEAT = 0x40, MACHINE = 0x80 };
enum {                          /* effects, for this battle only */
    HIDDEN = 0x01,              /* waits to be called */
    ASTHMA = 0x02, REFLECTS = 0x04, GUARDS = 0x08, SHIELDED = 0x10, TIED = 0x20, PSI_BLOCKED = 0x40, BLINDED = 0x80,
};
enum {                          /* actions that the program itself knows */
    ATTACK = 0x01, DIE_WITH_FLASH = 0x19, DIE_IN_FLAMES = 0x1A, SING = 0x1C, RUN = 0x48, DEFEND = 0x53, GUARD = 0x59,
    APPEAR = 0x5E, CHECK = 0x6F, USE_INHALER = 0x76, GUEST_FALLS = 0x88, DONE = 0xFF,
};
enum { NINTEN = 1, LLOYD = 3, EVE = 6 };        /* Character.id; from 6 on nobody can give them commands */
static inline int is_guest(const Fighter *f) { return (f->id & 6) == 6; }

/* definitions in bank 22; the upper bits of some numbers hold something else */
enum {
    BASE_HP = 3, BASE_PP = 5, BASE_OFFENSE = 7, BASE_DEFENSE = 9, BASE_FIGHT = 11, BASE_SPEED = 12,  /* as in Fighter */
    ENEMY_DEATH = 8,            /* b2-4: how it dies */
    ENEMY_LAST_WORDS = 10,      /* b2-4: message about that */
    FIGHTER_NAME = 0x18, ENEMY_EXPERIENCE = 0x1A, ENEMY_MONEY = 0x1C, ENEMY_ITEM = 0x1E, ENEMY_PICTURES = 0x1F,
};
static inline u16 base_value(const Fighter *f, int field) { return rd16(f->data + field) & 0x3FF; }

/* ---- variables ---- */
#define actor_at ram[0x53]
#define target_at ram[0x54]
#define actor fighter_at(actor_at)
#define target fighter_at(target_at)

#define battle_kind ram[0x56]
enum { LAMP = 1, TOUGH_ROBOT = 3, LAST_ROBOT = 4, GIYGAS = 5, GIYGAS_SINGING = 6 };
#define battle_result respawn_place
enum { NO_RESULT, PARTY_FLED, ENEMY_FLED, LOST_TO_ROBOT };
#define rounds_left ram[0x5B]           /* 0 = 256 */
#define won_experience (&ram[0x49])     /* 3 bytes */
#define won_money (*(u16_t *)&ram[0x4C])
#define won_item encounter

#define battle_value (*(u16_t *)&ram[0x4E])     /* strength of the action */
#define battle_script (*(u16_t *)&ram[0x5E])
#define elements ram[0x57]              /* of the attack: traits that protect from it */
#define battle_sound ram[0x58]          /* for the next PSI or item */
#define last_speech ram[0x55]           /* message of the final enemy */

#define text_position (*(u16_t *)&ram[0x50])
#define battle_line ram[0x52]           /* of the message box */
#define auto_fight ram[0x59]
#define watch_for_b ram[0x5A]           /* button B ends auto_fight */

/* the name of an item or PSI, or numbers for a message */
#define actor_name (&ram[0x580])
#define target_name (&ram[0x588])
#define thing_name (&ram[0x590])
#define message_number(i) (*(u16_t *)&ram[0x590 + (i) * 2])

/* Enemies are part of the background. Raster interrupts give each its own
 * pictures, b7 = only in every other line while it appears or vanishes. */
#define enemy_pictures (&ram[0x40])
#define NO_PICTURE 0x7C
#define next_split ram[0x44]
#define split_mode ram[0x45]
#define split_shown ram[0x46]

/* ---- banks at $8000 ---- */
enum { TEXT_BANK = 0, BATTLE_BANK = 22 };
static inline void map_texts(void) { select_bank(PRG_8000, TEXT_BANK); }        /* and items and PSI */
static inline void map_battle_data(void) { select_bank(PRG_8000, BATTLE_BANK); }

#define PSI_LIST 0x9E00                 /* 8 bytes each, as items; for number - FIRST_PSI */

/* ---- battle_text.c ---- */
enum {
    MESSAGE_BOX, COMMANDS = 2, NO_MENUS, NO_MESSAGES = 7, WHO_ACTS = 0x0A, TARGETS, TARGET_NAME, MARK, THINGS, THING_NAME,
    CANNOT_USE, CANNOT_EQUIP_NOW, PSI_PAGE, COMMANDS_WITH_SING, NOT_FOR_YOU,
};
void show(u8 layout);
void set_names(void);                   /* actor_name and target_name */
void message(u8 n);                     /* 0 = none */
void show_party_status(void);
int is_weak(const Fighter *f);          /* less than a quarter of its HP */
void name_thing(u16 record);

/* ---- battle_menu.c ---- */
void choose_commands(void);
u8 usual_target(u8 action);
enum { NO_TARGET, OWN_SIDE, OTHER_SIDE };

/* ---- battle_actions.c ---- */
int play_round(void);                   /* -> the battle is over */
int find_food(const Fighter *f, u8 *place, u8 *action);
int is_known_psi(const Fighter *f, u8 n);

/* ---- battle_show.c ---- */
void draw_enemy(void);
void clear_battle_colours(void);
void battle_effect(u8 n);               /* a sound, and the time it takes */
void change_music(u8 song);
void send_palette(void);
void set_battle_backdrop(u8 colour);
void appear(Fighter *f);
void vanish(Fighter *f);
void flash_enemy(u8 colour, int times);
void blink_enemy(void);
void shake_party(u8 colour, u16 path);
#define SHAKE_ATTACK 0x9F41
#define SHAKE_EFFECT 0x9F4B
#define SHAKE_LONG 0x9F61
void flash_colours(int times);
void burst_of_flashes(void);

/* ---- rewards.c ---- */
void share_rewards(void);

/* ---- others ---- */
void save_fighters(u8 status_kept);     /* windows.c: to the Characters */
void update_open_status(void);
void set_article(void);                 /* bag.c */
void start_battle_wipe(void);           /* encounters.c */
int easy_ring_worn(void);

/* zero page bytes that the original used for intermediate results */
#define BATTLE_TEMPS 0x38, 0x39, 0x5C, 0x5D, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, \
    0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F, 0xF8
/* the same for the positions while names are put into a text */
static inline int battle_leftover(const u8 *memory, int a) { (void)memory; return a == 0x10E || a == 0x10F; }
#define IN_BATTLE .ignored = battle_leftover, .scratch = {BATTLE_TEMPS}

#endif
