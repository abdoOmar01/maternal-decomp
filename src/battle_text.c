/* Messages, windows and the status of the party in battles.
 *
 * Unlike on the map, windows are printed over the empty background, and there is
 * one message box at the bottom whose lines scroll. */
#include "battle.h"

/* ---- data in ROM ---- */
/* bank 0 */
#define LAYOUTS 0x8C00                  /* addresses, see show() */
#define MESSAGES 0x9081                 /* number of each battle message in the message list */
#define ENEMY_NOTES 0x514               /* number of the first enemy's description */
#define MORE_TEXT 0xF5DF                /* menu of one position: the sign that waits for a button */
/* bank 22: shapes */
#define WEAK_MARK 0x970C
#define DOWN_MARK 0x9710

enum { CODE_END, CODE_NEXT_LINE, CODE_STOP, CODE_WAIT, CODE_CONTINUE_AT, CODE_CALL = 0x21, CODE_NUMBER = 0x23 };
#define SPACE 0xA0
#define LETTER_A 0xC1

/* ---- windows ----
 * A layout: distance of the rows, position ($FF = where the cursor is), then
 * texts, each with how often it is printed. $FC-$FE choose how: typed letter by
 * letter, with a row for marks above, or only the text. */
#define HERE 0xFF
enum { TYPED = 0xFC, WITH_MARKS, PLAIN, LAYOUT_END };

void show(u8 layout) {
    map_texts();
    u16 at = rd16(LAYOUTS + layout * 2);
    u8 step = rd(at), x = rd(at + 1), y = rd(at + 2), way = PLAIN;
    if (x == HERE) x = cursor_x;
    if (y == HERE) y = cursor_y;
    at += 3;
    for (u8 b; (b = rd(at++)) != LAYOUT_END;) {
        if (b >= TYPED) {
            way = b;
            continue;
        }
        u16 text = rd16(at);
        at += 2;
        do {
            wait_vram_queue();
            text_width = 0;
            cursor_x = x;
            set_text(text);
            if (way != PLAIN) y += step;
            cursor_y = y;
            if (way == TYPED) type_line();
            else if (way == WITH_MARKS) print_line_with_marks();
            else print_line();
            y += step;
        } while (--b);
    }
    map_battle_data();
}

ENTRY(f_30_F4CE, .keeps = X | Y, IN_BATTLE) {
    u8 x = rX, y = rY;
    show(rA);
    rX = x;
    rY = y;
}

#define message_delay wram[0x1418]      /* frames, set in the command menu */

/* ---- names ---- */
/* a text: the name, for several enemies of a kind with a letter behind it */
static void set_name(u8 *text, const Fighter *f) {
    *text++ = CODE_CALL;
    *text++ = rd(f->data + FIGHTER_NAME);
    *text++ = rd(f->data + FIGHTER_NAME + 1);
    u8 letter = f->place >> 2 & 7;
    if (letter) {
        *text++ = SPACE;
        *text++ = LETTER_A - 1 + letter;
    }
    *text = CODE_END;
}

void set_names(void) {
    set_name(actor_name, actor);
    set_name(target_name, target);
}

ENTRY(f_23_A4BB, IN_BATTLE) { set_names(); }

/* ---- messages: put in names and numbers, and break long lines ----
 * What does not fit into a line stays in whole_text for the next one. */
#define whole_text (&ram[0x160])
#define rest_of_text ram[0x05]          /* position, 0 = nothing left */
#define last_space ram[0x10D]
#define no_suffix ram[0x06]
#define LINE_LENGTH 27
/* messages from this one on have been laid out by hand */
#define FITTING_MESSAGES 0x934C

static u8 copy_to_whole(u8 to, u16 from) {
    for (u8 c; (c = rd(from)); from++) whole_text[to++] = c;
    return to;
}

static void put_in_names(void) {
    u8 from = 0, to = 0;
    for (u8 c;;) {
        c = text_buffer[from++];
        if (arabic && c == CODE_CHOICE) {
            const u8 *choice = &text_buffer[from];
            u8 one = choice[2], other = choice[3], second = is_feminine(choice[0] | choice[1] << 8);
            for (int i = 0; i < (second ? other : one); i++) whole_text[to++] = choice[4 + (second ? one : 0) + i];
            from += 4 + one + other;
            continue;
        }
        if (arabic && c == CODE_COUNT) {
            const u8 *count = &text_buffer[from];
            u16 n = rd16(count[0] | count[1] << 8);
            int form = counted_form(n), first = number_text(n);
            from += 6;
            for (int i = 0; i < 4; i++)
                for (int k = count[2 + i]; k; k--) {
                    c = text_buffer[from++];
                    if (i != form) continue;
                    if (c != CODE_THE_NUMBER) whole_text[to++] = c;
                    else for (int d = first; d < 8; d++) whole_text[to++] = ram[0x68 + d];
                }
            continue;
        }
        if (c != CODE_CALL && c != CODE_NUMBER) {
            whole_text[to++] = c;
            if (!c) return;
            continue;
        }
        message_high = text_buffer[from++];     /* (used as a pointer) */
        message_low = text_buffer[from++];
        u16 a = message_high | message_low << 8;
        if (c == CODE_CALL) {
            u8 first = rd(a);
            if (first == CODE_CALL || first == CODE_CONTINUE_AT) {
                u16 name = rd16(a + 1);
                message_high = name;
                message_low = name >> 8;
                to = copy_to_whole(to, name);
                if (!no_suffix) to = copy_to_whole(to, a + 3);
            } else {
                no_suffix++;
                to = copy_to_whole(to, a);
            }
            continue;
        }
        number_text(text_buffer[from] == 1 ? rd(a) : rd16(a));
        from += 2;
        for (int i = 3; i < 8; i++)
            if (ram[0x68 + i] != SPACE) whole_text[to++] = ram[0x68 + i];
    }
}

static void break_line(void) {
    for (int i = 1; i <= LINE_LENGTH; i++) {
        u8 c = whole_text[i - 1];
        if (!c) return;
        if (c == CODE_NEXT_LINE) {
            rest_of_text = i;
            return;
        }
        if (c == SPACE) last_space = i;
    }
    whole_text[last_space - 1] = CODE_NEXT_LINE;
    rest_of_text = last_space;
}

static void fit_text(void) {
    if (message_low == FITTING_MESSAGES >> 8 && message_high >= (FITTING_MESSAGES & 0xFF)) return;
    if (rest_of_text) {
        u8 from = rest_of_text, to = 0;
        rest_of_text = 0;
        do whole_text[to] = whole_text[from++]; while (whole_text[to++]);
    } else put_in_names();
    break_line();
    u8 i = 0;
    do text_buffer[i] = whole_text[i]; while (whole_text[i++]);
    ram[0x03] = min_text_width = no_suffix = 0;
}

/* ---- the message box ---- */
/* the sign that there is more; back when button A or B is pressed */
static void wait_for_more(void) {
    u8 watched = watch_for_b;
    watch_for_b = 0;
    menu_here(MORE_TEXT, MORE_TEXT);
    watch_for_b = watched;
}

ENTRY(f_30_F5C2, IN_BATTLE) { wait_for_more(); }

/* -> how the line ended */
static u8 type_message_line(void) {
    cursor_y = battle_line * 2 + 3;
    if (rd(text_position) == CODE_WAIT) {
        cursor_x = 15;
        wait_for_more();
        text_position++;
        rY = 0;                         /* (see who_was_hit in battle_actions.c) */
        if (rd(text_position) == CODE_STOP) return CODE_STOP;
    }
    text_width = 0;
    cursor_x = 3;
    wait_vram_queue();
    set_text(text_position);
    type_line();
    remember_line();
    return text_end;
}

void message(u8 n) {
    if (!n) return;
    set_names();
    map_texts();
    u16 number = n == 0xFF ? ENEMY_NOTES + (u8)((target->data - 0x8000) >> 5) : rd16(MESSAGES + n * 2);
    text_ptr = (text_ptr & 0xFF00) | (number & 0xFF);
    message_page = number >> 8;
    for (;;) {
        fetch_message();
        text_position = text_ptr;
        if (battle_line == 3) {
            scroll_text(3);
            battle_line--;
        }
        fit_text();
        u8 end = type_message_line();
        if (end == CODE_STOP) break;
        battle_line++;
        if (end == CODE_END) break;
    }
    map_battle_data();
    wait_frames(message_delay);
}

ENTRY(f_23_A3F8, .keeps = Y, IN_BATTLE) { message(rA); }

/* ---- status of the party ----
 * A mark beside the status window blinks for those with few HP. */
#define marks (&sprites[29])
#define members_shown wram[0x707]

int is_weak(const Fighter *f) { return f->hp < base_value(f, BASE_HP) / 4; }

static void set_mark(Sprite *s, u8 y, u8 count, u16 shape) {
    *s = (Sprite){.count = count, .flags = 8, .x = arabic ? 256 - 24 - 0x58 : 0x58, .y = y, .shape = shape};
}

static void blink_mark(Sprite *s, u8 count) {
    s->count = count;
    vram_request = 1;
    wait_frames(8);
}

static void mark_member(Sprite *s, const Fighter *f, u8 y) {
    if (f->status & UNCONSCIOUS) set_mark(s, y, 3, DOWN_MARK);
    else if (!is_weak(f)) set_mark(s, y, 0, WEAK_MARK);
    else {
        u8 before = s->count;
        set_mark(s, y, 3, WEAK_MARK);
        for (int i = 0; i < 4 && before != 3; i++) {
            blink_mark(s, 0);
            blink_mark(s, 3);
        }
    }
    vram_request = 1;
}

void show_party_status(void) {
    save_fighters(0xFF);
    wait_vram_queue();
    Sprite *s = marks;
    u8 y = 0xDF - members_shown * 16;
    for (int i = 0; i < 3; i++, y += 16) {
        wait_vram_queue();
        const Fighter *f = &fighters[i];
        if (!f->present || is_guest(f)) continue;
        wait_vram_queue();
        mark_member(s++, f, y);
    }
}

ENTRY(f_30_F5E5, .keeps = A | X | Y | CARRY, IN_BATTLE) {
    show_party_status();
    fC = 1;
}

ALSO(f_0_8AD0, f_0_8B45, f_0_8BE5, f_23_A479, f_23_A4DA, f_30_F52E, f_30_F562, f_30_F614, f_30_F673, f_30_F6AA, f_30_F6BA,
     f_30_F6BF, f_30_F6C8, f_30_F6F0, f_30_F6F9, f_30_F724, f_30_FEDD, f_30_FEF2, f_30_FEF5, f_30_F247, f_30_F239)
