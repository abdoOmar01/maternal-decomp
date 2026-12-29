/* Menus: a cursor that moves between positions in rows and columns.
 *
 * A menu is described by 10 bytes in ROM (MENU_COLUMNS...). Which positions can
 * be chosen is a list of its own, one byte each, often the items on sale or in
 * somebody's bag. */
#include "game.h"
#include "funcs.h"

#define CURSOR_SPRITE oam[0]
#define BLINK_TIME 24
#define REPEAT_TIME 6                   /* while a direction is held */
#define SOUND_CHOICE 0x05
#define SOUND_MOVE 0x0D

u8 menu_digits;

static u8 menu(int field) { return rd(menu_ptr + field); }

/* In the menu at $xx0E the second column is one tile further right. */
static u8 column_step(void) {
    return (menu_ptr & 0xFF) == 0x0E && menu_column == 1 ? 2 : menu(MENU_STEP_X);
}

/* from the side where the text begins */
static u8 cursor_column(void) {
    u8 column = arabic && menu_digits ? menu_digits - 1 - menu_column : menu_column;
    return column_step() * column + cursor_x;
}

static void show_cursor(void) {
    CURSOR_SPRITE.tile = menu(MENU_CURSOR);
    CURSOR_SPRITE.x = text_pixel(cursor_column() * 8);
    CURSOR_SPRITE.y = (menu(MENU_STEP_Y) * menu_row + cursor_y) * 8 + 7;
}

/* -> buttons, or a held direction after a while */
static u8 wait_buttons(u8 *time) {
    for (;;) {
        pressed_latch[0] = 0;
        for (u8 i = *time; i; i--) {
            random();
            wait_frame();
            if (pressed_latch[0]) return pressed_latch[0];
        }
        CURSOR_SPRITE.tile ^= menu(MENU_CURSOR);
        if (held[0]) {
            *time = REPEAT_TIME;
            return held[0];
        }
        *time = BLINK_TIME;
    }
}

/* RIGHT = back in a row that begins at the right */
static u8 wait_input(u8 *time) {
    u8 input = wait_buttons(time);
    if (!arabic || menu_digits) return input;
    return (input & ~(LEFT | RIGHT)) | (input & LEFT ? RIGHT : 0) | (input & RIGHT ? LEFT : 0);
}

/* Behind the position the cursor came from there is a gap. Look for the next
 * one in use: beside it first, then further on. axis 0 = x, 1 = y.
 * -> 0 when both sides are used up */
static int look_aside(u8 *to, int from, int limit) {
    for (int turned = 0; turned < 2; turned++) {
        s8 distance = *to - from;
        *to = distance < 0 ? from - distance : from - distance - 1;
        if (distance < 0 ? *to < limit : *to < 0x80) return 1;
    }
    return 0;
}

/* -> 0 = there is nothing further in this direction */
static int move_cursor(int dx, int dy) {
    int columns = menu(MENU_COLUMNS), rows = menu(MENU_ROWS);
    u8 x = menu_column, y = menu_row;
    for (;;) {
        y += dy;
        if (y >= rows) return 0;
        x += dx;
        if (x >= columns) return 0;
        u8 choice = y * columns + x;
        if (rd(menu_items + choice)) {
            menu_column = x;
            menu_row = y;
            menu_choice = choice;
            return 1;
        }
        if (menu_by_rows ? dy : dx) {
            if (menu_by_rows) {
                if (!look_aside(&x, menu_column, columns)) return 0;
                y = menu_row;
            } else {
                if (!look_aside(&y, menu_row, rows)) return 0;
                x = menu_column;
            }
        }
    }
}

void menu_again(void) {
    wait_vram_queue();
    u8 time = BLINK_TIME;
    CURSOR_SPRITE.attr = text_flip();
    for (;;) {
        show_cursor();
        u8 input = wait_input(&time);
        pressed_latch[0] = 0;
        u8 end = input & 0xF0 & menu(MENU_BUTTONS);
        if (end) {
            menu_buttons = end;
            sound_request = SOUND_CHOICE;
            break;
        }
        menu_buttons = input &= 0x0F;
        int dx = 0, dy = 0;
        switch (input) {
        case UP: dy = -1; break;
        case DOWN: dy = 1; break;
        case LEFT: dx = -1; break;
        case RIGHT: dx = 1; break;
        default: continue;
        }
        if (move_cursor(dx, dy)) sound_request = SOUND_MOVE;
        else if (input & menu(MENU_BUTTONS)) {
            menu_buttons = input & menu(MENU_BUTTONS);
            sound_request = SOUND_MOVE;
            break;
        }
    }
    CURSOR_SPRITE.y = OAM_HIDDEN;
}

/* start at the first position in use; without one, menu_buttons = 0 */
static void start_menu(void) {
    u8 columns = menu(MENU_COLUMNS), positions = columns * menu(MENU_ROWS), i = 0;
    menu_column = columns;
    menu_row = 0;
    while (!rd(menu_items + i))
        if (++i >= positions) {
            menu_choice = menu_buttons = 0;
            return;
        }
    menu_choice = i;
    menu_column = i % columns;
    menu_row = i / columns;
    menu_again();
}

static void start_menu_there(void) {
    cursor_x = menu(MENU_X);
    cursor_y = menu(MENU_Y);
    start_menu();
}

void menu_here(u16 menu_address, u16 items) {
    menu_ptr = menu_address;
    menu_items = items;
    start_menu();
}

void menu_with(u16 menu_address, u16 items) {
    menu_ptr = menu_address;
    menu_items = items;
    start_menu_there();
}

void menu_at(u16 menu_address) { menu_with(menu_address, rd16(menu_address + MENU_ITEMS)); }

void mark_choice(u8 tile) {
    cursor_x = cursor_column();
    cursor_y += menu(MENU_STEP_Y) * menu_row;
    put_tile(tile);
}

#define MENU_TEMPS 0x60, 0x61, 0x64, 0x65, 0x68, 0x69, 0x6A, 0x6B
ENTRY(f_30_EF34, .scratch = {MENU_TEMPS}) { menu_at(menu_ptr); }
ENTRY(f_30_EF3F, .scratch = {MENU_TEMPS}) { start_menu_there(); }
/* callers checked: battles set $60 for the message that follows, and keep X without using it */
ENTRY(f_30_EF4B, .scratch = {MENU_TEMPS}) { start_menu(); }
ENTRY(f_30_EF7C, .scratch = {MENU_TEMPS}) { menu_again(); }
ENTRY(f_30_F0B0, .scratch = {0x60, 0x64, 0x78, 0x79}) { mark_choice(rA); }
ALSO(f_30_FECE)
