/* The title screen, the three save slots and the names for a new game. */
#include "game.h"
#include "funcs.h"
#include "events.h"

/* ---- title picture: bank 20 ---- */
#define TITLE_BANKS 0x9E63
#define TITLE_COLOURS 0x9E6F
#define MENU_COLOURS_OF_TITLE 0x9E8F
#define CREDIT_PALETTES 0x9EAF          /* commands for the queue */
#define TITLE_PALETTES 0x9EB5
#define CREDIT_1 0x9EC4
#define CREDIT_2 0x9EEA
#define TITLE_TEXT 0x9F10
#define GLOBE_SHAPES 0x96B0             /* 7 pictures of 4 bytes */
#define SONG_TITLE 0x16

/* The game copies the rest from bank 25 to $6000, where the map is later. */
#define MENU_DATA 0xB800
#define SLOT_ACTIONS 0x6222             /* for a slot in use, then for an empty one */
#define MENU_BANKS 0x6235
#define MENU_COLOURS 0x623B
#define SLOT_TEXTS 0x6073               /* addresses: in use, empty; for each slot */
#define COPY_MENUS 0x6087               /* addresses: which of the other slots */
#define SLOT_MENU 0x620E
#define SURE_MENU 0x6218
#define SLOTS_WINDOW 0x6095
#define SURE_WINDOW 0x60AC
#define COPY_WINDOW 0x6620
#define NEW_GAME 0xBE00                 /* bank 24 */

/* the names */
#define NAMES 0x62CA                    /* 6 bytes each: shape of the character, question, where it goes */
#define KEY_MENU 0x62E8
#define KEYS 0x63F0                     /* 6 rows of 16 */
#define NAMES_MENU 0x62F0
#define NAMING_PALETTES 0x62FD
#define NOT_ALLOWED 0x6367
#define FORBIDDEN_NAMES 0x6379
#define PROLOGUE 0x6450
#define SUBTITLE 0x65D3
/* these windows come from picture ROM */
#define WINDOW_BANK 0x5E
#define NAME_BOX 0x6C00
#define NAME_LINE 0x6C24
#define KEYS_WINDOW 0x6C2D
#define KEYS_END 0x6C66
#define NAMES_WINDOW 0x6C8B
#define NAMES_WINDOW_2 0x6CC0

static void print_lines(u16 text) {
    set_text(text);
    do {
        print_line();
        cursor_y--;                     /* they stand close together */
    } while (text_end);
}

static void show_picture_text(u16 text) {
    text_kind = TEXT_PICTURE;
    print_lines(text);
    text_kind = TEXT;
    fade_in();
}

/* the time until START is held */
static void wait_or_start(int frames) {
    do {
        wait_frame();
        if (held[0] & START) return;
    } while (--frames);
}

static void show_credit(u16 text) {
    show_picture_text(text);
    wait_or_start(255);
    wait_or_start(64);
    fade_out();
    wait_or_start(64);
    clear_name_tables();
}

/* It reads the title picture back and compares it, but this version of the game
 * ignores the result. This only takes as long, so that recorded games stay in step. */
static void skip_picture_check(void) { wait_frame(); }

ENTRY(f_25_A000, .pointless = 1, .scratch = {0x60, 0x61, 0x62}) { skip_picture_check(); }

static void show_title(void) {
    hide_sprites();
    clear_name_tables();
    ppu_ctrl &= ~3;
    scroll_x = scroll_y = 0;
    set_picture_banks(TITLE_BANKS);
    send_colours(TITLE_COLOURS);
    fade_out();
    if (music_playing != SONG_TITLE) music_request = SONG_TITLE;
    send_commands(CREDIT_PALETTES);
    show_credit(CREDIT_1);
    send_commands(CREDIT_PALETTES);
    show_credit(CREDIT_2);
    send_commands(TITLE_PALETTES);
    send_colours(MENU_COLOURS_OF_TITLE);
    fade_out();
    show_picture_text(TITLE_TEXT);

    Sprite *globe = &sprites[28];
    globe->flags = globe->dx = globe->dy = 0;
    globe->x = 0x50;
    globe->y = 0x4F;
    globe->count = 16;
    pressed_latch[0] = 0;
    for (int shape = 0;; shape = (shape + 1) % 7) {
        globe->shape = GLOBE_SHAPES + shape * 4;
        vram_request = 10;
        do {
            if (pressed_latch[0] & START) {
                pressed_latch[0] = 0;
                fade_out();
                skip_picture_check();
                return;
            }
            wait_for_interrupt();
        } while (vram_request | motion_frames);
    }
}

#define TITLE_TEMPS 0x30, 0x31, 0x32, 0x33, 0x36, 0x37, 0x55, 0x56, 0x5C, 0x5D, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, \
    0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F

ENTRY(f_20_9D60, .scratch = {TITLE_TEMPS}) { show_title(); }

/* ---- names ---- */
#define typed (&ram[0x580])             /* up to 11 letters */
#define last_letter ram[0x56]           /* position of the last one that fits */
#define typing_at ram[0x55]
#define this_name (*(u16_t *)&ram[0x5C])
#define NAME_COUNT 5
#define FILLER 0xA5                     /* a dot: no letter yet */
#define SPACE 0xA0
enum { KEY_DELETE = 0xA1, KEY_DONE, KEY_BACK };

static void clear_picture(void) {
    fade_out();
    hide_sprites();
    clear_name_tables();
    send_commands(NAMING_PALETTES);
}

static void show_keys(void) {
    for (int row = 0; row < 4; row++) {
        cursor_x = 8;
        cursor_y = 14 + 2 * row;
        set_text(KEYS + 16 * row);
        text_kind = TEXT_KEYS;
        print_line_with_marks();
        text_kind = TEXT;
    }
    print_window(KEYS_END);
}

static void open_name_box(void) { print_window(NAME_BOX); }

static void show_naming_screen(void) {
    clear_picture();
    set_scroll(0, 0);
    print_window(KEYS_WINDOW);
    show_keys();
    open_name_box();
    fade_in();
}

/* The shape of the first character is followed by those of the others. It is
 * 16 pixels wide and stands 16 to the right of x. */
static void show_character(int sprite, u8 x, u8 y, u16 shape) {
    wait_vram_queue();
    sprites[sprite] = (Sprite){.count = 4, .flags = y & 0x80 ? SPRITE_Y8 : 0, .x = arabic ? 208 - x : x, .y = y, .shape = shape};
    vram_request = 1;
}

static void print_in_box(u16 text) {
    cursor_x = 9;
    cursor_y = 3;
    set_text(text);
    while (print_line_with_marks());
}

static void ask_for_name(void) {
    open_name_box();
    wait_frames(8);
    print_in_box(rd16(this_name + 2));
}

/* what has been typed, in the middle, with a mark below the next letter */
static void show_typed(void) {
    u8 old_x = cursor_x, old_y = cursor_y, left = 15 - last_letter / 2;
    wait_frame();
    oam[1] = (OamSprite){.y = 0x59, .tile = 1, .attr = 0, .x = text_pixel((left + typing_at) * 8)};
    cursor_x = left;
    cursor_y = 10;
    set_text(0x580);
    print_line_with_marks();
    cursor_y = old_y;
    cursor_x = old_x;
}

ENTRY(f_20_9D0A, .scratch = {TITLE_TEMPS}) { show_typed(); }

static void type_key(u8 key) {
    typed[typing_at] = key;
    if (typing_at != last_letter) typing_at++;
}

static void delete_letter(void) {
    if (typing_at == last_letter && typed[typing_at] != FILLER) {
        typed[typing_at] = FILLER;
        return;
    }
    typed[typing_at] = FILLER;
    if (typing_at) typed[--typing_at] = FILLER;
}

/* spaces at the end do not count -> length */
static int trim(void) {
    int i = typing_at;
    while (i >= 0 && (typed[i] == FILLER || typed[i] == SPACE)) typed[i--] = FILLER;
    if (i != last_letter) i++;
    return typing_at = i;
}

/* The list has names that the game uses itself, and a space for names that begin with one. */
static int is_forbidden(void) {
    u16 at = FORBIDDEN_NAMES;
    while (rd(at)) {
        int i = 0;
        while (rd(at) > 1 && rd(at) == typed[i]) at++, i++;
        if (rd(at) == 1) return 1;
        while (rd(at++) != 1);
    }
    return 0;
}

static void refuse_name(void) {
    buzz();
    open_name_box();
    print_in_box(NOT_ALLOWED);
    wait_for_a_or_b();
    show_keys();
    ask_for_name();
}

/* -> 1 = done, 0 = back to the name before */
static int type_name(void) {
    for (;;) {
        show_typed();
        menu_by_rows = 1;
        menu_with(KEY_MENU, KEYS);
        for (;;) {
            u8 key = menu_buttons & BUTTON_B ? KEY_DELETE :
                     menu_buttons & BUTTON_A ? rd(KEYS + menu_choice) : KEY_DONE;
            if (key == KEY_DONE) break;
            if (key == KEY_BACK) return 0;
            if (key == KEY_DELETE) delete_letter();
            else type_key(key);
            show_typed();
            menu_again();
        }
        if (!trim()) continue;
        if (!is_forbidden()) break;
        refuse_name();
    }
    menu_by_rows = 0;
    return 1;
}

ENTRY(f_20_9C1C, .keeps = CARRY, .scratch = {TITLE_TEMPS}) { fC = !type_name(); }

/* the name as it is so far, dots behind it */
static void start_name(void) {
    if (rd16(this_name)) show_character(0, 0x22, 0xFF, rd16(this_name));
    ask_for_name();
    print_window(NAME_LINE);
    text_width = 0;
    u16 name = rd16(this_name + 4);
    typed[last_letter + 1] = 0;
    typing_at = last_letter;
    for (int i = last_letter; i >= 0; i--) {
        typed[i] = rd(name + i);
        if (typed[i]) continue;
        typing_at = i;
        typed[i] = FILLER;
    }
}

static int finish_name(void) {
    int done = type_name();
    if (done) {
        u16 name = rd16(this_name + 4);
        unlock_save_ram();
        for (int i = 0; i <= last_letter; i++) wr(name + i, typed[i] == FILLER ? 0 : typed[i]);
        lock_save_ram();
    }
    hide_sprites();
    return done;
}

ENTRY(f_20_9B7D, .keeps = CARRY, .scratch = {TITLE_TEMPS}) {
    this_name = rX << 8 | rA;
    start_name();
    fC = !finish_name();
}

static void show_names(void) {
    clear_picture();
    print_window(NAMES_WINDOW);
    print_window(NAMES_WINDOW_2);
    for (int i = 0; i < 4; i++) show_character(i, 0x50, 8 + 24 * i, 0x8010 + 32 * i);
    fade_in();
}

static int names_are_right(void) {
    menu_at(NAMES_MENU);
    return menu_choice == 0;
}

static void type_text(u8 x, u8 y, u16 text) {
    cursor_x = x;
    cursor_y = y;
    text_width = 0;
    set_text(text);
    do {
        type_line();
        cursor_y--;
    } while (text_end);
    wait_for_a_or_b();
    clear_picture();
}

static void tell_prologue(void) {
    clear_picture();
    wait_frames(60);
    fade_in();
    type_text(2, 4, PROLOGUE);
    music_request = 0xFF;
    fade_in();
    type_text(5, 11, SUBTITLE);
}

/* All five; a quick save goes on with the one being typed. -> 0 = back from the first one */
static int enter_names(int go_on) {
    int n = go_on ? (this_name - NAMES) / 6 : 0;
    for (;;) {
        if (!go_on) show_naming_screen();
        while (n < NAME_COUNT) {
            this_name = NAMES + 6 * n;
            last_letter = n == NAME_COUNT - 1 ? 10 : 6;     /* the last one is the favourite food */
            if (go_on) ask_for_name();
            else start_name();
            go_on = 0;
            save_point(REST_OF_NAMING);
            int done = finish_name();
            save_point(0);
            if (done) n++;
            else if (!n--) return 0;
        }
        show_names();
        if (names_are_right()) break;
        n = 0;
    }
    tell_prologue();
    return 1;
}

ENTRY(f_20_9A4D, .keeps = CARRY, .scratch = {TITLE_TEMPS}) { fC = !enter_names(0); }

/* ---- save slots ---- */
static void copy_menu_data(void) {
    u8 old_bank = bank_shadow[PRG_A000];
    select_bank(PRG_A000, 25);
    unlock_save_ram();
    for (int i = 0; i < 0x800; i++) wram[i] = rd(MENU_DATA + i);
    lock_save_ram();
    select_bank(PRG_A000, old_bank);
}

ENTRY(f_25_A28B, .scratch = {0x60, 0x61, 0x64, 0x65}) {
    unlock_save_ram();
    for (int i = 0; i < 0x800; i++) wram[i] = rd(MENU_DATA + i);
    lock_save_ram();
}

/* Every slot is loaded: its text shows the name and level. */
static void show_slots(void) {
    for (int slot = 0; slot < 3; slot++) {
        load_game(slot);
        int empty = !save_is_valid();
        for (int i = 0; i < 4; i++) typed[4 + 4 * slot + i] = rd(SLOT_ACTIONS + 4 * empty + i);
        print_window(rd16(SLOT_TEXTS + 4 * slot + 2 * empty));
    }
    menu_ptr = SLOT_MENU;
    menu_by_rows = 0xFF;
}

ENTRY(f_20_94D7, .scratch = {TITLE_TEMPS, 0x76, 0x77}) { show_slots(); }

static void choose(u16 menu) {
    menu_at(menu);
    mark_choice(CURSOR);
}

/* Something would be lost: ask. An empty slot needs no question. */
static int sure_to_lose(u8 slot, int when_empty) {
    load_game(slot);
    if (!save_is_valid()) return when_empty;
    print_window(SURE_WINDOW);
    choose(SURE_MENU);
    return menu_choice == 0;
}

static void copy_slot(u8 from) {
    print_window(COPY_WINDOW);
    choose(rd16(COPY_MENUS + 4 * from));
    if (menu_buttons & BUTTON_B) return;
    u8 to = menu_choice;
    if (!sure_to_lose(to, 1)) return;
    load_game(from);
    unlock_save_ram();
    save_slot = 0xB0 | to;
    save_game();
}

static void erase_slot(u8 slot) {
    if (!sure_to_lose(slot, 0)) return;
    unlock_save_ram();
    wram[0x1700 + (save_slot & 7) * 0x300 + 3] = 0;     /* its save_magic */
    lock_save_ram();
}

static void prepare_new_game(u8 slot) {
    unlock_save_ram();
    select_bank(PRG_A000, 24);
    for (int i = 0; i < 0x200; i++) wram[0x1400 + i] = rd(NEW_GAME + i);
    for (int i = 0; i < 0x100; i++) wram[0x1600 + i] = 0;
    save_slot |= slot;
    lock_save_ram();
    select_bank(PRG_A000, 19);
}

/* -> 0 = back from the names */
static int choose_slot(void) {
    enum { LOAD = 0x80, COPY, ERASE, NEW };
    hide_sprites();
    clear_name_tables();
    read_picture_rom(0x6C00, WINDOW_BANK);
    wait_vram_queue();
    copy_menu_data();
    set_scroll(0, 0);
    set_picture_banks(MENU_BANKS);
    load_palette(MENU_COLOURS);
    for (;;) {
        print_window(SLOTS_WINDOW);
        show_slots();
        choose(SLOT_MENU);
        menu_by_rows = 0;
        u8 slot = menu_choice >> 2;
        switch (rd(menu_items + menu_choice)) {
        case LOAD: load_game(slot); return 1;
        case COPY: copy_slot(slot); break;
        case ERASE: erase_slot(slot); break;
        case NEW:
            prepare_new_game(slot);
            if (!enter_names(0)) return 0;
            save_game();
            return 1;
        }
    }
}

void run_title(void) {
    select_bank(PRG_A000, 19);
    show_title();
    while (!choose_slot());
}

ENTRY(f_20_9400, .waits = 1, .scratch = {TITLE_TEMPS}) { run_title(); }

void finish_naming(void) {
    select_bank(PRG_8000, 20);
    select_bank(PRG_A000, 19);
    if (enter_names(1)) save_game();
    else while (!choose_slot());
}

ALSO(f_20_9406, f_20_9409, f_20_940C, f_20_940F, f_20_9412, f_20_9414, f_20_942C, f_20_942E, f_20_9455, f_20_9472,
     f_20_948C, f_20_94C0, f_20_9505, f_20_950B, f_20_950E, f_20_9511, f_20_9513, f_20_9AD5, f_20_9AF3, f_20_9AF9,
     f_20_9B00, f_20_9B13, f_20_9B2A, f_20_9B40, f_20_9B76, f_20_9BED, f_20_9BF7, f_20_9C04, f_20_9C06, f_20_9D50,
     f_20_9E2C, f_20_9E44, f_20_9E54, f_25_A079, f_24_BE57)
