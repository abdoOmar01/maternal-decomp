/* What the buttons do on the map: the command window with Talk, Check, Goods,
 * State, PSI and Setup; and what happens on touching somebody. */
#include "game.h"
#include "funcs.h"
#include "events.h"

/* ---- data in ROM, bank 19 ---- */
#define COMMAND_MENU 0xA1B0
#define STATE_TEXT 0xA0F5
#define STATE_PSI_TEXT 0xA0FE
#define STATE_MENU 0xA119
/* bank 25 */
#define SETUP_MENU 0xA3FA
#define SETUP_COLUMNS 0xA404            /* which positions each row has */
#define SETUP_VALUES 0xA408             /* by position */
#define TEXT_SPEEDS 0xA428

#define SOUND_OPEN 0x05
#define PRESENT 0x20                    /* type of object */

static int can_talk(u8 attr) { return (attr & 0x40) && (attr & 0x0F); }

/* ---- Talk ---- */
static void talk(void) {
    u8 attr = object_in_front(), message = MSG_WHO;
    if (attr & 0x40) {
        if (attr & 0x0F) {
            turn_to_leader();
            if (run_script_of_object(BY_TALKING)) {
                close_windows();
                return;
            }
        } else message = MSG_WHAT;
    }
    say(message);
    end_messages();
    close_windows();
}

/* ---- Check ---- */
static void mark_opened(void) {
    u8 *byte, bit;
    unlock_save_ram();
    present_flag(&byte, &bit);
    *byte |= bit;
    lock_save_ram();
}

static void say_last(u8 message) {
    say(message);
    end_messages();
}

static void open_present(void) {
    u8 *byte, bit;
    load_script();
    if (present_flag(&byte, &bit)) {
        say_last(MSG_EMPTY);
        return;
    }
    redraw_object(4);
    say(MSG_OPENED);
    sound_request = 0x0A;
    this_item = rd(script_ptr + 6) & 0x7F;
    if (!this_item) {
        mark_opened();
        say_last(MSG_EMPTY);
        return;
    }
    name_item();
    say(MSG_FOUND);
    for (int i = 0; i < PARTY; i++) {
        if (!is_hero(i)) continue;
        this_hero = party[i];
        if (!give_item()) continue;
        mark_opened();
        name_hero();
        say(MSG_TOOK);
        sound_request = 0x06;
        end_messages();
        return;
    }
    say_last(MSG_NO_ROOM);
}

static int is_present(u8 attr) { return attr && (object_at(object_ptr)->state & 0x3F) == PRESENT; }

static void check(void) {
    u8 attr = object_in_front();
    if (is_present(attr)) open_present();
    else if (!can_talk(attr) || !run_script_of_object(BY_CHECKING)) say_last(MSG_NO_PROBLEM);
    close_windows();
}

/* ---- State ----
 * The text shows a copy of the Character at $0600, the names of the equipment
 * at $0680 and four PSI at a time at $0640. */
#define SHOWN 0x0600
#define NAME_BYTES 16
#define PSI_PLACE 0x40
#define EQUIPMENT_PLACE 0x80
#define MELODY_PLACE 0xF0

static void copy_name(u8 place) {
    u16 name = rd16(item_address(this_item));
    for (int i = 0; i < NAME_BYTES; i++) ram[SHOWN + place + i] = rd(name + i);
}

/* the next four PSI from this_item on -> 0 = there are none */
static int show_psi(void) {
    u8 place = PSI_PLACE;
    while (place < EQUIPMENT_PLACE) {
        int n = this_item - FIRST_PSI;
        if (ram[SHOWN + offsetof(Character, psi) + n / 8] & 0x80 >> n % 8) {
            copy_name(place);
            place += NAME_BYTES;
        }
        if (++this_item) continue;
        this_item = FIRST_PSI;                  /* that was the last one */
        if (place == PSI_PLACE) return 0;
        for (; place < EQUIPMENT_PLACE; place += NAME_BYTES) ram[SHOWN + place] = 0;
    }
    set_text(STATE_PSI_TEXT);
    while (print_line_with_marks());
    return 1;
}

/* -> 0 = button B */
static int show_state(u8 id) {
    temp = 0x7400 + id * 64;
    for (int i = 0; i < 64; i++) ram[SHOWN + i] = rd(temp + i);
    for (int i = 0; i < 4; i++) {
        this_item = ram[SHOWN + offsetof(Character, equipment) + i];
        copy_name(EQUIPMENT_PLACE + i * NAME_BYTES);
    }
    open_window(STATE_WINDOW);
    print_at(STATE_TEXT);
    this_item = FIRST_PSI;
    show_psi();
    menu_at(STATE_MENU);
    for (;;) {
        if (menu_buttons & BUTTON_B) return 0;
        if (menu_choice == 0) return 1;
        if (!show_psi()) show_psi();            /* begin again with the first */
        cursor_x = 10;
        cursor_y = 3;
        menu_again();
    }
}

static void state(void) {
    for (int i = 0; i < 8; i++) ram[SHOWN + MELODY_PLACE + i] = event_flags[30] >> i & 1 ? 0x96 : 0xA5;
    ram[SHOWN + MELODY_PLACE + 8] = 0;
    for (int i = 0;; i = (i + 1) % PARTY)
        if (is_hero(i) && !show_state(party[i])) break;
    close_windows();
}

/* ---- Setup: what buttons A, B, SELECT do, and the text speed ---- */
#define settings (&wram[0x143C])
#define text_speed wram[0x1418]

/* a dot before the current value, in four or five columns */
static void show_setting(u8 row) {
    u8 value = settings[row], columns = rd(SETUP_COLUMNS + row);
    cursor_y = row * 4 + 13;
    for (cursor_x = 5; cursor_x < 25; cursor_x += 4, value <<= 1, columns <<= 1)
        if (columns & 0x80) put_tile(value & 0x80 ? 0x95 : 0x94);
}

static void setup_menu(void) {
    open_window(SETUP_WINDOW);
    for (int row = 0; row < 4; row++) show_setting(row);
    menu_by_rows = 1;
    menu_at(SETUP_MENU);
    while (menu_buttons & BUTTON_A) {
        u8 row = menu_choice / 8;
        unlock_save_ram();
        settings[row] = rd(SETUP_VALUES + menu_choice);
        if (row == 3) text_speed = rd(TEXT_SPEEDS + menu_choice % 8);
        lock_save_ram();
        u8 x = cursor_x, y = cursor_y;
        show_setting(row);
        cursor_x = x;
        cursor_y = y;
        menu_again();
    }
    menu_by_rows = 0;
}

static void setup(void) {
    select_bank(PRG_A000, 25);
    setup_menu();
    select_bank(PRG_A000, 19);
    close_windows();
}

/* ---- the command window ---- */
void command_menu(void) {
    static void (*const actions[])(void) = {talk, check, goods_command, state, psi_command, setup};
    sound_request = SOUND_OPEN;
    open_window(COMMAND_WINDOW);
    menu_at(COMMAND_MENU);
    if (!(menu_buttons & BUTTON_A)) {
        close_windows();
        return;
    }
    mark_choice(CURSOR);
    actions[menu_choice]();
}

/* ---- walking into somebody ---- */
int touch(void) {
    if (touched_object()) {
        if (!go_on_with_script(object_at(object_ptr)->resume)) return 1;
        close_windows();
        return 0;
    }
    u8 attr = object_at(object_ptr)->attr;
    if (is_present(attr)) return 1;
    if (!(attr & 0x40)) return 0;
    if (!(attr & 0x0F) || !run_script_of_object(BY_WALKING)) return 1;
    close_windows();
    return 0;
}

/* ---- Dad calls after 1 hour 45 minutes ---- */
#define calls ram[0xD4]                 /* b7 = he has called */
void call_from_dad(void) {
    if (calls & 0x80 || play_time[2] < 6 || play_time[1] < 0x90) return;
    calls |= 0x80;
    jingle(0x2F);
    say(MSG_DAD);
    say(MSG_DAD_BREAK);
    say(MSG_DAD_CHOICE);
    box_state = 0x37;
    ask_choice();
    if (menu_buttons & BUTTON_B || menu_choice == 0) {
        say(MSG_DAD_NO);
        say_last(MSG_DAD_LUCK);
        close_windows();
        return;
    }
    save_game();
    say(MSG_DAD_YES);
    back_to_title();
}

/* ---- buttons that open something without the command window ---- */
void open_state(void) {
    sound_request = SOUND_OPEN;
    state();
}

void open_town_map(void) {
    sound_request = SOUND_OPEN;
    show_town_map();
}

/* ---- entry points ---- */
ENTRY(f_19_A178, .ignored = old_script_pos, .scratch = {EVENT_AND_MAP_TEMPS}) { command_menu(); }
ENTRY(f_19_A1C6, .keeps = CARRY, .ignored = old_script_pos, .scratch = {EVENT_AND_MAP_TEMPS}) { fC = touch(); }
ENTRY(f_19_A000, .scratch = {EVENT_AND_MAP_TEMPS}) { open_state(); }
ENTRY(f_19_A82F, .scratch = {EVENT_AND_MAP_TEMPS}) { open_town_map(); }
ENTRY(f_19_A123, .scratch = {EVENT_AND_MAP_TEMPS}) { call_from_dad(); }
ALSO(f_19_A005, f_19_A08F, f_19_A0B3, f_19_A1BA, f_19_A1EA, f_19_A20F, f_19_A807, f_19_A80C, f_19_A811, f_19_A816,
     f_19_A825, f_25_A36E, f_25_A3CD)
