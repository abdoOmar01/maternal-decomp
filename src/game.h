/* Shared declarations of the decompiled game.
 *
 * Variables of the original live in emulated RAM, because code that is not
 * decompiled yet uses them too. Their names come from ram_names in
 * config/maternal.yaml (generated into gen/vars.h). */
#ifndef GAME_H
#define GAME_H
#include <stddef.h>
#include <stdint.h>
#include "nes.h"
#include "decomp.h"
#include "vars.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;

/* ---- hardware ---- */
enum {
    PPUCTRL = 0x2000, PPUMASK = 0x2001, PPUSTATUS = 0x2002, OAMADDR = 0x2003,
    PPUSCROLL = 0x2005, PPUADDR = 0x2006, PPUDATA = 0x2007,
    OAMDMA = 0x4014, APU_STATUS = 0x4015, JOY1 = 0x4016,
    MMC3_SELECT = 0x8000, MMC3_BANK = 0x8001, MMC3_MIRROR = 0xA000, MMC3_WRAM = 0xA001,
    MMC3_IRQ_LINES = 0xC000, MMC3_IRQ_RELOAD = 0xC001, MMC3_IRQ_OFF = 0xE000, MMC3_IRQ_ON = 0xE001,
};
enum { BUTTON_A = 0x80, BUTTON_B = 0x40, SELECT = 0x20, START = 0x10, UP = 8, DOWN = 4, LEFT = 2, RIGHT = 1 };

/* MMC3 bank registers: 0-5 pictures, 6 = code at $8000, 7 = code at $A000 */
enum { PRG_8000 = 6, PRG_A000 = 7 };

/* ---- structures in RAM ---- */
/* one of 32 pictures (a character, usually 2x2 tiles) in sprite_list */
typedef struct {
    u8 count;                   /* b0-5 tiles, 0 = unused; b7 = x bit 8 */
    u8 flags;                   /* b0-5 first sprite / 4; b6 follows a path; b7 = y bit 8 */
    u8 x, y;
    union {
        struct { u8 dx, dy; };  /* movement per step */
        u16_t path;             /* or address of a list of (dx, dy) */
    };
    u16_t shape;                /* address: tile list, first tile, palettes */
} Sprite;
#define sprites ((Sprite *)sprite_list)
#define SPRITES 32
#define SPRITE_X8 0x80
#define SPRITE_Y8 0x80
#define SPRITE_PATH 0x40

typedef struct { u8 y, tile, attr, x; } OamSprite;
#define oam ((OamSprite *)oam_buffer)
#define OAM_HIDDEN 0xF0

/* 44 characters and things on the map; the party comes first */
typedef struct {
    u8 state;                   /* b0-5 behaviour (see object_types.c), 0 = none; b7 = too far away */
    u8 area;                    /* only in this area */
    u16_t data;                 /* address of its definition, for the party: of the Character */
    u16_t x, y;                 /* world position */
    u8 tiles, flags;            /* these 6 bytes are copied to its Sprite */
    u8 sprite_x, sprite_y;
    u8 dx, dy;
    u16_t shape;
    u8 sprite;                  /* offset of its Sprite in sprite_list */
    u8 cell;                    /* occupancy cell it stands on */
    u16_t cell_page;
    u8 attr;                    /* b7 solid, b5 turns to who talks to it, b4 drawn first, b0-3 offset of the script */
    u8 facing;
    u16_t shapes;               /* address of its first shape */
    u8 unused;
    u8 step;                    /* party: next direction; scripts: current command */
    u8 timer;
    u8 touched_from;            /* b6 | direction in which the leader walked into it */
    u8 resume;                  /* offset at which its script goes on by itself */
    u8 type;                    /* party: facing to hand on; scripts: behaviour afterwards */
    union { u16_t path; struct { u8 route, route_step; }; };
} Object;
#define objects ((Object *)(wram + 0x780))
#define OBJECTS 44
#define PARTY 4
#define ANIMATED 0x40           /* in tiles: b6 */
static inline u16 object_address(const Object *o) { return 0x6780 + (o - objects) * 32; }
static inline Object *object_at(u16 address) { return (Object *)(wram + address - 0x6000); }

/* 64 bytes for each party member, from $7440 on */
typedef struct {
    u8 id, status;              /* b7 unconscious */
    u8 protection;
    u16_t max_hp, max_pp, offense, defense;
    u8 stats[5];                /* fight, speed, wisdom, strength, force */
    u8 level, experience[3];
    u16_t hp, pp;
    u8 unknown2[4];
    u8 behaviour, look;         /* for the Object: state; tiles and attr */
    u16_t shapes;
    u8 items[8], equipment[4];
    u16_t last_x, last_y;
    u8 psi[8];                  /* the first 32 bits: known PSI, $C0 first */
    u8 name[8];
} Character;
#define character(n) ((Character *)(wram + 0x1400 + (n) * 64))
#define character_of(o) character((o)->data >> 6 & 7)
#define FIRST_GUEST 6

/* 9 entries: 8 directions clockwise from up, and standing still */
typedef struct { u16_t x, y; u8 shape, unused; s8 step_x, step_y; } Direction;
#define STAND 0x88

/* commands in vram_queue */
enum {
    VRAM_END, VRAM_NOP, VRAM_SKIP, VRAM_JUMP, VRAM_PALETTE, VRAM_ROW, VRAM_COLUMN,
    VRAM_BYTES, VRAM_FILL, VRAM_READ, VRAM_READ_CHR,
    VRAM_PAUSE = 0x80,          /* added to a command: do it in the next frame */
};

/* ---- block buffer: 2 pages of 16x16 cells ---- */
#define block_map (wram + 0x000)        /* b7 = from tileset 2 */
#define block_palette (wram + 0x200)
#define occupancy (wram + 0x400)        /* who stands there: $FC-$FF party, $28-1 other objects */

/* zero page bytes that the original used for intermediate results */
#define MAP_TEMPS 0x88, 0x89, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E, 0x8F, 0x90, 0x91, 0x92, 0x94, 0x96, 0x97, \
    0x98, 0x99, 0x9A, 0x9B, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF
#define MATH_TEMPS 0x3A, 0x3B, 0x3C, 0x3D, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x68, 0x69, 0x6A, 0x6B
#define SOUND_TEMPS 0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB6, 0xB7, 0xBA, 0xBD, 0xBE, 0xBF
#define OBJECT_TEMPS 0x37, 0x38, 0x39, MATH_TEMPS

static inline const u8 *rom_address(u16 a) { return FIXED_PTR + (a - 0xC000); }    /* fixed banks only */

/* ---- system.c ---- */
void select_bank(u8 slot, u8 bank);
void init_memory(void);
void init_sound(void);
void map_sound_banks(void);
void unlock_save_ram(void);
void lock_save_ram(void);
void wait_vram_queue(void);     /* until queue and movement are done */
void wait_vram_request(void);   /* until its commands are done */
void wait_frame(void);
void wait_frames(int n);
u8 wait_button(void);
void wait_for_a_or_b(void);

void play_music(u8 song);

/* ---- vram.c ---- */
void run_vram_queue(void);
void send_vram_queue(void);     /* start at the queue's first command */
void clear_name_tables(void);
void send_commands(u16 from);   /* 32 bytes for the queue */
void backup_queue(void);
void restore_queue(int n);

/* ---- text.c ---- */
u8 print_row(int marks);        /* one row of the line at text_ptr into the queue -> its end */
u8 print_line(void);            /* -> how it ended */
u8 print_line_with_marks(void);
u8 type_line(void);
u8 print_at(u16 text);
u8 print_window(u16 text);
void remember_line(void);
void scroll_text(u8 lines);
void put_tile(u8 tile);
u16 cursor_address(void);       /* in the name tables */
/* what is printed: a drawing is never turned around; the letters of a keyboard are not joined, up to its first dot */
enum { TEXT, TEXT_PICTURE, TEXT_KEYS };
extern u8 text_kind;
/* The Arabic version shows windows, texts and menus from the other side: column 0 is at the right. */
static inline u8 text_column(u8 x, u8 n) { return arabic ? 32 - x - n : x; }        /* the left one of n columns from x on */
static inline u8 text_pixel(u8 x) { return arabic ? 248 - x : x; }                  /* for a sprite of 8 pixels */
static inline u8 text_flip(void) { return arabic ? 0x40 : 0; }                      /* its attributes */
/* Arabic only: two forms of a word, for a name that is masculine or feminine */
#define CODE_COUNT 0x27
#define CODE_THE_NUMBER 0x28        /* inside of it */
#define CODE_CHOICE 0x26
int is_feminine(u16 who);
int counted_form(u16 n);
void fetch_message(void);
static inline void set_text(u16 text) { text_ptr = text; }

/* ---- windows.c ---- */
enum { COMMAND_WINDOW = 0x91D9, PSI_WINDOW = 0x929B, GOODS_WINDOW = 0x929B, SHOP_WINDOW = 0x92CF, WHO_WINDOW = 0x9300,
       USE_WINDOW = 0x9319, NAME_WINDOW = 0x9361, CASH_WINDOW = 0x936C, STATE_WINDOW = 0x938F, SETUP_WINDOW = 0x9518 };
void open_window(u16 text);
void open_text_box(void);
void close_windows(void);
void update_status(void);       /* the text of the status window */
void print_status(void);        /* and the window */

/* ---- menu.c ---- */
enum { MENU_COLUMNS, MENU_ROWS, MENU_STEP_X, MENU_STEP_Y, MENU_BUTTONS, MENU_CURSOR, MENU_X, MENU_Y, MENU_ITEMS };
void menu_at(u16 menu);         /* everything as the menu says */
void menu_with(u16 menu, u16 items);    /* other items */
void menu_here(u16 menu, u16 items);    /* and at cursor_x, cursor_y */
void menu_again(void);          /* go on at the same position */
void mark_choice(u8 tile);      /* print a tile where the cursor is */
extern u8 menu_digits;          /* the columns are this many digits of a number, from left to right in Arabic too */
#define CURSOR 0xFF             /* tile: the choice stays visible */

/* ---- sprites.c ---- */
void move_and_draw_sprites(void);
void shuffle_sprites(void);
void hide_sprites(void);
void stop_motion(void);

/* ---- map.c ---- */
int cell_at(u16 x, u16 y);
int cell_next_to(int cell, int dx, int dy);
u8 event_value(u8 n);
const Direction *direction(u8 d);
void draw_map(void);
void step_camera(void);
void load_edges(void);
u8 queue_edge(int second);       /* what comes into view -> end of the queue */
void enter_room(void);
void find_sector_palette(u16 x, u16 y);
u8 area_at(u16 x, u16 y);

/* ---- party.c ---- */
void place_party(void);
void save_positions(void);
int is_hero(int i);             /* party[i] is somebody, but not a guest */
int remove_member(u8 id);
void fall_down(void);

/* ---- objects.c ---- */
u8 map_area_bank(u8 n);
void load_objects(void);
void set_type(Object *o, u8 type);
void set_shape(Object *o, u8 offset);
void find_next(Object *o);
/* the cell that belongs to next_x, next_y */
static inline int next_cell(void) { return (ram[0xA7] & 1) << 8 | ram[0xA1]; }
static inline void set_next_cell(int cell) {
    ram[0xA1] = cell;
    ram[0xA6] = 0;
    ram[0xA7] = 0x64 + (cell >> 8);
}
int next_occupant(int *index);
int visible(u16 x, u16 y);
void behave(Object *o);         /* object_types.c */
u8 pad_direction(void);
void move_others(void);
void move_party(void);
void list_sprites(void);
void end_animation(void);

/* ---- walk.c ---- */
void set_ride_step(u8 step);
u8 button_setting(u8 buttons);
void move_picture(void);

/* ---- title.c, ending.c ---- */
void run_title(void);           /* until a game is chosen */
void finish_naming(void);       /* the same after a quick save */
void show_last_scene(void);
void play_ending(void) __attribute__((noreturn));

/* ---- palette.c ---- */
void show_palette(int frames);
void save_palette(void);
void fill_palette(u8 colour);
void shake(void);
void earthquake(void);
void read_picture_rom(u16 to, u8 bank);  /* 2 KB of picture ROM to work RAM */

/* ---- math.c ---- */
u8 random(void);
u16 vary(u16 n);                /* about n: up to a quarter more or less */
u32 text_number(void);          /* the other way round */
int number_text(u32 n);          /* 8 characters at $68 -> position of the first digit */
static inline u16 rd16(u16 a) { return rd(a) | rd(a + 1) << 8; }

#endif
