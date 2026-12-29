/* The script language of the game: conversations, shops and events.
 *
 * Every character and thing on the map has a definition in ROM with a script
 * inside. A script is a list of commands, one byte each with operands behind
 * it. Commands that ask or test something end with an offset, where the script
 * goes on if the answer is no. Positions are offsets from the definition. */
#include "game.h"
#include "funcs.h"
#include "events.h"

/* ---- data in ROM, bank 19 ---- */
#define MESSAGES 0xAA87                 /* message numbers */
#define CONTINUE_MENU 0xAD91            /* menus with a single position: wait for button A */
#define YES_NO_TEXT 0xADDF
#define YES_NO_MENU 0xADEC
#define CHOICE_MENU 0xADF3
#define NUMBER_TEXT 0xB166              /* the 8 characters at $68 */
#define NUMBER_MENU 0xB16C
#define EMPTY_NUMBER 0xB15E             /* "  $ 0000" */
#define TWINKLING 0xACFD                /* 8 colours */
#define ANY_POSITION 0xF0D1             /* a list without gaps for menus */

#define BOX_BOTTOM 0x1B                 /* the row below the last line of the text box */
#define BOX_TOP 0x13

/* ---- the text box ---- */
static void open_box(void) {
    u8 page = message_page;
    u16 text = text_ptr;
    open_text_box();
    message_page = page;
    text_ptr = (text_ptr & 0xFF00) | (text & 0xFF);
    box_lines = 0;
    cursor_x = box_x;
    cursor_y = BOX_TOP;
    map_script_bank();
}

static void scroll_box(void) {
    scroll_text(4);
    cursor_y -= 2;
}

static void count_lines(void) { box_lines = (u8)(cursor_y - BOX_TOP) >> 1; }

/* a menu below the text, in the columns of the box */
static void menu_in_box(u16 menu) {
    u8 x = rd(menu + MENU_X) + box_x;
    cursor_x = x == 0x17 ? 0x13 : x;
    menu_here(menu, ANY_POSITION);
    cursor_x = box_x;
}

static void wait_to_go_on(void) {
    count_lines();
    menu_in_box(CONTINUE_MENU);
}

/* type the message in message_page and text_ptr */
static void type_message(int wait_first) {
    if (wait_first) goto wait;
    for (;;) {
        if (cursor_y >= BOX_BOTTOM) {
            scroll_box();
            if (--box_lines & 0x80) goto wait;
        }
        if (!box_lines && cursor_y >= BOX_BOTTOM) goto wait;
    type:
        fetch_message();
        text_indent = 0;
        if (type_line() == 0) break;
        if (text_end == 1) remember_line();
        u8 next = rd(text_ptr);
        if (next == 0) break;
        if (next != 3) continue;
        text_ptr = (text_ptr & 0xFF00) | (u8)(text_ptr + 1);     /* 3: a new paragraph */
        if (cursor_y >= BOX_BOTTOM) scroll_box();
    wait:
        wait_to_go_on();
        goto type;
    }
    map_script_bank();
    text_width = text_indent = 0;
    count_lines();
}

static void set_message(u16 number) {
    message_page = number >> 8;
    text_ptr = (text_ptr & 0xFF00) | (number & 0xFF);
}

/* a message that is not the first waits until the last one has been read */
static void show_message(void) {
    if (!box_state) open_box();
    if (box_state == BOX_TEXT) {
        if (cursor_y >= BOX_BOTTOM) scroll_box();
        type_message(1);
    } else {
        box_state = BOX_TEXT;
        type_message(0);
    }
}

/* for something else than reading: the next message need not wait */
static void show_question(u8 state) {
    box_state = state;
    type_message(0);
}

void say_number(u16 number) {
    set_message(number);
    show_message();
}

static u16 message_number(u8 message) {
    u16 number = rd16(MESSAGES + message);
    /* "drank" would be wrong for the capsules: the message before */
    if (message == MSG_DRANK && this_item >= 0x4E && this_item < 0x53) number = (number & 0xFF00) | 0xAE;
    return number;
}

void set_table_message(u8 message) { set_message(message_number(message)); }
void say(u8 message) { say_number(message_number(message)); }
void show_set_message(void) { show_message(); }

void say_more(u8 message) {
    set_table_message(message);
    type_message(0);
}

int end_messages(void) {
    if (!box_state) return 0;
    box_state = NO_BOX;
    wait_button();
    return 1;
}

/* the next line typed erases the answers */
int ask_choice(void) {
    u8 length = 1;
    while (text_buffer[length]) length++;
    min_text_width = length;
    menu_in_box(CHOICE_MENU);
    return menu_choice;
}

static void ask_yes_no(void) {
    message_page = YES_NO_TEXT >> 8;
    text_ptr = (text_ptr & 0xFF00) | (YES_NO_TEXT & 0xFF);
    show_question(0x09);
    min_text_width = 12;
    menu_in_box(YES_NO_MENU);
}

void open_cash_window(void) {
    u8 x = cursor_x, y = cursor_y;
    open_window(CASH_WINDOW);
    cursor_x = x;
    cursor_y = y;
    map_script_bank();
}

/* ---- the end ---- */
void back_to_title(void) {
    end_messages();
    fade_out();
    restart_6502(0xFF40);
}

/* ---- running a script ---- */
#define this_object object_at(object_ptr)
#define this_object_number ((object_ptr - 0x6780) >> 5)
#define leader (&objects[0])

static u8 at;                           /* offset of the next byte of the script */
static u8 event;                        /* number of the current command */

/* where the party is, and where the game goes on after losing */
#define here (&wram[0x1404])            /* saved_x, saved_y */
#define place_to_return (&wram[0x140C])

/* what a command returns */
enum { NEXT, END, WAS_SILENT };         /* END: the script is over; something was shown or not */

static u8 operand(void) { return rd(script_ptr + at++); }
static u16 operand16(void) {
    u8 low = operand();
    return low | operand() << 8;
}

/* The last operand is where to go on if the condition is not fulfilled. */
static int only_if(int condition) {
    if (condition) at++;
    else at = rd(script_ptr + at);
    return NEXT;
}

void map_script_bank(void) { map_area_bank(this_object->area); }

void load_script(void) {
    script_ptr = this_object->data;
    map_script_bank();
}

static int run_script(void);

/* The script goes on after something else: `resume` is where. */
static int finish(void) { return end_messages() ? END : WAS_SILENT; }

/* a script can end by waking up another object */
static int finish_or_hand_over(void) {
    if (!touched) return finish();
    touched_object();
    return run_script_of_object(BY_SCRIPT) ? END : WAS_SILENT;
}

int go_on_with_script(u8 offset) {
    load_script();
    at = offset;
    return run_script();
}

int run_script_of_object(u8 what) {
    script_event = what;
    return go_on_with_script(this_object->attr & 0x0F);
}

/* ---- commands: order ---- */
static int jump(void) { at = operand(); return NEXT; }
static int stop(void) { return END; }
static int skip_flag(void) { at++; return NEXT; }       /* conditions for the object to be there */

static int call(void) {
    u16 old = script_ptr, target = operand16();
    u8 start = operand(), back = at;
    script_ptr = target;
    at = start;
    run_script();
    script_ptr = old;
    at = back;
    return NEXT;
}

static int hang(void) { for (;;) wait_for_interrupt(); return END; }
static int reset_game(void) { back_to_title(); }

/* Some scenes let the water or lights twinkle while they wait. */
static int wait_some_time(void) {
    u8 song = saved_x & 0x3F, time;
    if (song < 0x24 || song >= 0x2C) {
        time = operand();
        wait_frames(time ? time : 256);
        return NEXT;
    }
    save_palette();
    for (time = tile_animation = operand();; time = tile_animation) {
        u8 colour = rd(TWINKLING + (time >> 3 & 7));
        for (int i = 1; i < 16; i += 4) palette[i] = colour;
        show_palette(1);
        if (!tile_animation) break;
    }
    select_bank(2, tileset1);
    select_bank(3, tileset2);
    restore_and_show_palette();
    return NEXT;
}

static int wake_object(void) { touched = operand() + PARTY; return NEXT; }
static int set_scene(void) { scene = operand(); return NEXT; }

/* ---- commands: messages and questions ---- */
static int message(void) {
    u8 low = operand();
    text_ptr = (text_ptr & 0xFF00) | low;
    message_low = low;                          /* for open_text_box */
    message_page = message_high = operand();
    show_message();
    return NEXT;
}

static int yes_or_no(void) {
    ask_yes_no();
    return only_if(menu_choice == 0);
}

/* message with two answers; offsets for the second answer and for button B */
static int two_answers(void) {
    set_message(operand16());
    show_question(0x37);
    ask_choice();
    if (menu_buttons & BUTTON_B) at = rd(script_ptr + at + 1);
    else if (menu_choice) at = rd(script_ptr + at);
    else at += 2;
    return NEXT;
}

static int show_cash(void) { open_cash_window(); return NEXT; }

/* four digits, changed with up and down */
static int enter_amount(void) {
    open_cash_window();
    for (int i = 0; i < 8; i++) ram[0x68 + i] = rd(EMPTY_NUMBER + i);
    message_page = NUMBER_TEXT >> 8;
    text_ptr = (text_ptr & 0xFF00) | (NUMBER_TEXT & 0xFF);
    cursor_x++;
    show_question(0x1C);
    menu_ptr = NUMBER_MENU;
    menu_items = 0x6C;                          /* the digits themselves */
    menu_column = menu_row = menu_choice = 0;
    menu_digits = 4;
    for (;;) {
        cursor_x = 7;
        menu_again();
        if (!(menu_buttons & (UP | DOWN))) break;
        u8 digit = ram[0x6C + menu_choice];
        if (menu_buttons & UP) digit = digit == 0xB9 ? 0xB0 : digit + 1;
        else digit = digit == 0xB0 ? 0xB9 : digit - 1;
        ram[0x6C + menu_choice] = digit;
        mark_choice(digit);
    }
    menu_digits = 0;
    amount = text_number();
    cursor_x = 2;
    return only_if(!(menu_buttons & BUTTON_B));
}

/* ---- commands: what the player did ---- */
static int if_event(void) { return only_if(script_event == event); }
static int if_event_with(u8 item) { return only_if(this_item == item && script_event == event); }
static int if_psi_used(void) { return if_event_with(operand() + FIRST_PSI); }
static int if_item_used(void) { return if_event_with(operand()); }

/* ---- commands: flags and counters ---- */
static void change_flag(int set) {
    u8 *byte, bit;
    event_flag(script_ptr + at++, &byte, &bit);
    unlock_save_ram();
    if (set) *byte |= bit;
    else *byte &= ~bit;
    lock_save_ram();
}
static int set_flag(void) { change_flag(1); return NEXT; }
static int clear_flag(void) { change_flag(0); return NEXT; }
static int if_flag(void) {
    u8 *byte, bit;
    return only_if(event_flag(script_ptr + at++, &byte, &bit));
}

#define counters (&wram[0x1660])
static void set_counter(u8 n, u8 value) {
    unlock_save_ram();
    counters[n] = value;
    lock_save_ram();
}
static int count_down(void) { u8 n = operand(); set_counter(n, counters[n] - 1); return NEXT; }
static int count_up(void) { u8 n = operand(); set_counter(n, counters[n] + 1); return NEXT; }
static int clear_counter(void) { set_counter(operand(), 0); return NEXT; }
static int if_counted(void) {
    u8 n = counters[operand()];
    return only_if(n >= operand());
}

/* see event_value() */
static int set_event_value(void) {
    u8 n = operand() & 0x3F;
    unlock_save_ram();
    wram[0x1400 + n] = operand();
    lock_save_ram();
    return NEXT;
}

static int if_all_melodies(void) {
    static const u8 place[4] = {0xD2, 0x00, 0x80, 0x47};
    if (event_flags[30] == 0xFF) {
        unlock_save_ram();
        for (int i = 0; i < 4; i++) place_to_return[i] = place[i];
        lock_save_ram();
        return only_if(1);
    }
    return only_if(0);
}

/* ---- commands: characters ---- */
static void set_hero(u8 id) {
    this_hero = id;
    name_hero();
}
static int name_a_hero(void) { set_hero(operand()); return NEXT; }

static int choose_a_member(void) {
    u8 x = cursor_x, y = cursor_y;
    box_state = 0x18;
    int chosen = choose_member();
    cursor_x = x;
    cursor_y = y;
    if (chosen) name_hero();
    return only_if(chosen);
}

static int if_hero_is(void) { return only_if(this_hero == operand()); }

static int if_place_taken(void) {
    u8 i = operand();
    if (i >= PARTY || !party[i]) return only_if(0);
    set_hero(party[i]);
    return only_if(1);
}

static int if_in_party(void) {
    set_hero(operand());
    int i = 0;
    while (i < PARTY && party[i] != this_hero) i++;
    return only_if(i < PARTY);
}

static int join(void) {
    set_hero(operand());
    u16 old = object_ptr;
    int room = add_member(this_hero);
    object_ptr = old;
    return only_if(room);
}

static int leave(void) {
    set_hero(operand());
    u16 old = object_ptr;
    int was_there = remove_member(this_hero);
    object_ptr = old;
    return only_if(was_there);
}

static Character *current_hero(void) { return character(this_hero); }

static int if_hp_full(void) { return only_if(current_hero()->hp >= current_hero()->max_hp); }
static int if_pp_full(void) { return only_if(current_hero()->pp >= current_hero()->max_pp); }
static int if_healthy(void) { return only_if(!(current_hero()->status & operand())); }
static int if_level(void) { return only_if(current_hero()->level >= operand()); }

static int keep_conditions(void) {
    Character *c = current_hero();
    u8 kept = operand(), old = c->status;
    unlock_save_ram();
    c->status &= kept;
    if (!(kept & UNCONSCIOUS)) {
        c->hp = c->max_hp;
        if (old & UNCONSCIOUS) revive();
    }
    lock_save_ram();
    return NEXT;
}

static int add_conditions(void) {
    unlock_save_ram();
    current_hero()->status |= operand();
    lock_save_ram();
    return NEXT;
}

static u16 raised(u16 value, u8 by, u16 max) {
    u16 sum = value + by;
    return sum > max ? max : sum;
}

static int recover_hp(void) {
    Character *c = current_hero();
    unlock_save_ram();
    c->hp = raised(c->hp, operand(), c->max_hp);
    lock_save_ram();
    return NEXT;
}

static int recover_pp(void) {
    Character *c = current_hero();
    unlock_save_ram();
    c->pp = raised(c->pp, operand(), c->max_pp);
    lock_save_ram();
    return NEXT;
}

static int learn_teleport(void) {
    unlock_save_ram();
    character(1)->psi[0] |= 0x20;
    character(2)->psi[0] |= 0x20;
    lock_save_ram();
    return NEXT;
}

static int enter_name(void) {
    u8 x = cursor_x, y = cursor_y;
    box_state = 0x66;
    enter_player_name();
    cursor_x = x;
    cursor_y = y;
    return NEXT;
}


/* experience at which the next level begins: rises with the cube of the level,
 * for each character with another factor (stored among the items) */
#define GROWTH 0xB8
static u32 experience_after(u8 level) {
    return (level + 2) * (level + 1) * (level + 1) * item_byte(GROWTH + this_hero, 0) >> 8;
}

/* what everybody has earned since the last call */
#define earned (&wram[0x1415])

/* Dad says how much experience is missing, and where the game goes on later */
static int next_level(void) {
    Character *c = current_hero();
    amount = experience_after(c->level) - (c->experience[0] | c->experience[1] << 8);
    map_script_bank();
    unlock_save_ram();
    for (int i = 0; i < 4; i++) place_to_return[i] = here[i];
    for (int i = 0; i < 3; i++) earned[i] = 0;
    lock_save_ram();
    return NEXT;
}

/* ---- commands: items ---- */
static void set_item(u8 item) {
    this_item = item;
    load_price();
    name_item();
}
static int name_an_item(void) { set_item(operand()); return NEXT; }
static int if_item_is(void) { return only_if(this_item == operand()); }

static int choose_item(u8 state, int (*choose)(void)) {
    u8 x = cursor_x, y = cursor_y;
    box_state = state;
    script_pos = at - 1;
    int chosen = choose();
    at = script_pos + 1;
    cursor_x = x;
    cursor_y = y;
    if (chosen) set_item(this_item);
    return only_if(chosen);
}
static int choose_from_bag(void) { return choose_item(0x20, choose_from_bags); }
static int choose_stored(void) { return choose_item(0x21, choose_from_closet); }
static int choose_to_buy(void) { return choose_item(0x22, choose_from_shop); }

static int if_hero_has(void) {
    set_item(operand());
    return only_if(find(bag_of(this_hero), this_item) >= 0);
}
static int if_stored(void) {
    set_item(operand());
    return only_if(find(closet(), this_item) >= 0);
}

static int if_anyone_has(void) {
    set_item(operand());
    for (int i = 0; i < PARTY; i++) {
        if (!is_hero(i)) continue;
        this_hero = party[i];
        if (find(bag_of(this_hero), this_item) >= 0) return only_if(1);
    }
    return only_if(0);
}

static int if_anyone_has_items(void) {
    for (int i = 0; i < PARTY; i++)
        if (is_hero(i))
            for (int k = 0; k < 8; k++)
                if (character(party[i])->items[k]) return only_if(1);
    return only_if(0);
}
static int if_anything_stored(void) {
    for (int i = 0; i < 80; i++)
        if (closet().items[i]) return only_if(1);
    return only_if(0);
}

static int take_item(void) { return only_if(drop_item()); }
static int sell_item(void) {
    int precious = item_byte(this_item, ITEM_USERS) & 0x80;
    map_script_bank();
    return precious ? only_if(0) : take_item();
}
static int receive_item(void) { return only_if(give_item()); }

static int store_item(void) {
    List list = closet();
    int i = find(list, 0);
    if (i < 0) return only_if(0);
    unlock_save_ram();
    list.items[i] = this_item;
    lock_save_ram();
    return only_if(1);
}
static int take_from_closet(void) {
    int i = find(closet(), this_item);
    if (i < 0) return only_if(0);
    take_out(closet(), i);
    return only_if(1);
}

static int if_bag_place_used(void) {
    u8 item = current_hero()->items[operand()];
    if (!item) return only_if(0);
    set_item(item);
    return only_if(1);
}

/* the weapon is taken away, and can be given back */
#define kept_weapon wram[0x1680]
static int take_weapon(void) {
    u8 weapon = current_hero()->equipment[0];
    if (!weapon) return only_if(0);
    unlock_save_ram();
    kept_weapon = weapon;
    take_off(0);
    map_script_bank();
    return only_if(1);
}
static int if_weapon_kept(void) {
    if (!kept_weapon) return only_if(0);
    set_item(kept_weapon);
    return only_if(1);
}

/* ---- commands: money ---- */
static int set_amount(void) { amount = operand16(); return NEXT; }
static int amount_is_cash(void) { amount = money; return NEXT; }
static int if_amount(void) { return only_if(amount >= operand16()); }

static int change_cash(int new) {
    if (new < 0 || new > 0xFFFF) return only_if(0);
    unlock_save_ram();
    money = new;
    lock_save_ram();
    return only_if(1);
}
static int earn_cash(void) { return change_cash(money + amount); }
static int spend_cash(void) { return change_cash(money - amount); }

#define account (&wram[0x1412])         /* 3 bytes */
static int change_account(int by) {
    int new = (account[0] | account[1] << 8 | account[2] << 16) + by;
    if (new < 0 || new > 0xFFFFFF) return only_if(0);
    unlock_save_ram();
    for (int i = 0; i < 3; i++) account[i] = new >> 8 * i;
    lock_save_ram();
    return only_if(1);
}
static int pay_in(void) { return change_account(amount); }
static int draw_out(void) { return change_account(-(int)amount); }

static int percent_of_amount(void) {
    u32 n = amount * operand() / 100;
    amount = n > 0xFFFF ? 0xFFFF : n;
    return NEXT;
}

/* once for everyone who is awake */
static int times_members(void) {
    u32 n = amount;
    for (int i = 1; i < PARTY; i++)
        if (is_hero(i) && !(character(party[i])->status & UNCONSCIOUS)) {
            n += amount;
            if (n > 0xFFFF) n = 0xFFFF;
        }
    amount = n;
    return NEXT;
}

static int if_earned(void) { return only_if(earned[0] | earned[1] | earned[2]); }

/* ---- commands: places ---- */
static int go_to(void) {
    unlock_save_ram();
    start_room_change(script_ptr + at);
    at += 4;
    lock_save_ram();
    return NEXT;
}

static int go_back(void) {
    unlock_save_ram();
    for (int i = 0; i < 4; i++) here[i] = place_to_return[i];
    room_change = 0x20;
    scripted_move = 0;
    lock_save_ram();
    return NEXT;
}

static int remember_place(void) {
    unlock_save_ram();
    save_positions();
    lock_save_ram();
    return NEXT;
}

static int fight(void) {
    encounter = operand();
    touched = this_object_number;               /* its script goes on afterwards */
    script_pos = at;
    return finish();
}

/* ---- commands: movement ---- */
static int change_type(void) {
    unlock_save_ram();
    set_type(this_object, operand());
    lock_save_ram();
    return NEXT;
}

/* The definition begins with position and type: x, y, with low bits */
static u8 definition_type(void) { return rd(script_ptr) & 0x3F; }

/* the object walks along a path; then its script goes on */
static int walk_path(void) {
    Object *o = this_object;
    unlock_save_ram();
    o->path = operand16();
    o->state = 7;
    o->type = definition_type();
    o->attr &= ~0x40;
    o->resume = at;
    leader->step = direction(leader->facing)->shape >> 2;
    lock_save_ram();
    return finish_or_hand_over();
}

static int if_leader_faces(void) { return only_if(leader->facing == (rd(script_ptr + 2) & 0x3F)); }

static int if_at_home(void) {
    const Object *o = this_object;
    return only_if(o->x == (rd16(script_ptr) & 0xFFC0) && o->y == (rd16(script_ptr + 2) & 0xFFC0));
}

/* ---- commands: vehicles ----
 * `ride` is the CHR bank with the vehicle; the map is drawn again when it
 * changes, and then the script begins this command again. */
static int change_vehicle(u8 bank) {
    if (!((ride ^ bank) & 0x7F)) return 0;
    unlock_save_ram();
    ride = bank;
    this_object->resume = at - 1;
    touched = 0x80 | this_object_number;
    lock_save_ram();
    return 1;
}

static void set_vehicle(Object *o, u8 type) {
    unlock_save_ram();
    set_type(o, type);
}

static void face(u8 dir) { leader->facing = leader->step = dir; }

static int keep_vehicle(void) {
    if (change_vehicle(bank_shadow[1])) return finish();
    at++;
    return NEXT;
}

static int board_plane(void) {
    if (change_vehicle(0x74)) return finish();
    set_vehicle(leader, 9);
    leader->shapes = 0x8AFC;
    face(operand());
    leader->timer = 15;
    set_ride_step(0x10);
    lock_save_ram();
    return NEXT;
}
static int land_plane(void) {
    unlock_save_ram();
    leader->timer = 0xF8;
    lock_save_ram();
    return NEXT;
}
static int board_boat(void) {
    if (change_vehicle(0x74)) return finish();
    set_vehicle(leader, 10);
    leader->shapes = 0x8B1C;
    face(operand());
    set_ride_step(8);
    lock_save_ram();
    return NEXT;
}
static int board_tank(void) {
    if (change_vehicle(0x74)) return finish();
    set_vehicle(leader, 11);
    leader->shapes = 0x8B3C;
    face(operand());
    lock_save_ram();
    return NEXT;
}
static int board_train(void) {
    if (change_vehicle(0xF2)) return finish();
    set_vehicle(leader, 15);
    face(operand());
    lock_save_ram();
    return NEXT;
}
static int start_rocket(void) {
    ride = 0xF0;
    current_area = 0x3F;
    unlock_save_ram();
    objects[2].state = objects[3].state = 0;
    for (int i = 0; i < 2; i++) {
        set_type(&objects[i], 13 + i);
        objects[i].shapes = 0x8A28;
    }
    leader->route = this_item - 0x8F;
    leader->route_step = 0;
    leader->timer = 0;
    start_room_change(item_address(this_item) + JOURNEY_TO);
    map_script_bank();
    set_ride_step(0x10);
    lock_save_ram();
    return NEXT;
}
static int get_off(void) {
    room_change = operand() | 0x80;
    ride = 0;
    set_ride_step(0);
    u16 old = object_ptr;
    place_party();
    object_ptr = old;
    return NEXT;
}

/* ---- commands: effects ---- */
static int change_music(void) {
    u8 song = operand();
    play_music(song);
    unlock_save_ram();
    saved_x = (saved_x & ~0x3F) | song;
    lock_save_ram();
    return NEXT;
}
static int play_noise(void) { noise_request = operand(); return NEXT; }
static int play_sound(void) { sound_request = operand(); return NEXT; }
static int play_sound2(void) { sound2_request = operand(); return NEXT; }

static int sleep(void) {
    wait_frames(60);
    fade_out();
    rest();
    open_box();
    box_state = 0x55;
    wait_vram_queue();
    fade_in();
    return NEXT;
}
static int save(void) { save_game(); return NEXT; }

static int darken(void) {
    wait_vram_queue();
    darken_background();
    return NEXT;
}
static int flash(void) {
    flash_screen();
    restore_and_show_palette();
    return NEXT;
}
static int quake(void) {
    for (int i = 0; i < 16; i++) shake();
    return NEXT;
}
static int in_bank_25(void (*show)(void)) {
    select_bank(PRG_A000, 25);
    show();
    select_bank(PRG_A000, 19);
    return NEXT;
}
static int merge(void) {
    in_bank_25(merge_in_flash);
    map_script_bank();
    return NEXT;
}
static int nothing(void) { map_script_bank(); return NEXT; }
static int song(void) { return in_bank_25(sway_to_song); }

static int (*const commands[])(void) = {
    stop, jump, call, stop, wait_some_time, skip_flag, skip_flag, hang,
    message, yes_or_no, if_event, if_event, if_psi_used, if_item_used, hang, reset_game,
    set_flag, clear_flag, if_flag, count_down, count_up, clear_counter, if_counted, set_event_value,
    choose_a_member, name_a_hero, if_hero_is, if_earned, enter_amount, set_amount, if_amount, show_cash,
    choose_from_bag, choose_stored, choose_to_buy, if_hero_has, if_stored, name_an_item, if_item_is, if_anyone_has,
    earn_cash, spend_cash, pay_in, draw_out, sell_item, receive_item, take_item, store_item,
    take_from_closet, if_bag_place_used, percent_of_amount, if_in_party, if_event, if_event, if_leader_faces, two_answers,
    if_anyone_has_items, if_anything_stored, if_place_taken, change_type, set_scene, go_to, walk_path, wake_object,
    if_event, go_back, join, leave, fight, times_members, keep_vehicle, board_plane,
    board_boat, board_tank, start_rocket, board_train, get_off, land_plane, remember_place, if_at_home,
    if_hp_full, recover_hp, if_healthy, keep_conditions, if_level, sleep, save, next_level,
    amount_is_cash, add_conditions, change_music, play_noise, play_sound, play_sound2, hang, learn_teleport,
    if_pp_full, recover_pp, take_weapon, if_weapon_kept, song, if_all_melodies, enter_name, darken,
    flash, quake, merge, nothing,
};

static int run_command(void) {
    event = operand();
    if (event >= sizeof commands / sizeof *commands) fatal("script %04X: unknown command %02X", script_ptr, event);
    return commands[event]();
}

/* -> something was shown */
static int run_script(void) {
    for (;;) {
        int result;
        if (rd(script_ptr + at)) result = run_command();
        else result = finish_or_hand_over();
        if (result != NEXT) return result == END;
    }
}

/* ---- entry points ---- */
/* Not read again, except after a command that starts a battle. */
int old_script_pos(const u8 *memory, int a) { return a == 0x35 && !memory[0x48]; }

ALSO(f_19_AB3E, f_19_AB41, f_19_AB43, f_19_AB48)

/* the script that started the battle */
void go_on_after_battle(void) {
    u8 offset = script_pos;
    touched_object();
    go_on_with_script(offset);
}

/* A = command, Y = its position: only called while the original runs, so that
 * --verify compares every command by itself */
ENTRY(f_19_AB5E, .keeps = Y, .ignored = old_script_pos, .scratch = {EVENT_AND_MAP_TEMPS}) {
    at = rY;
    rY = run_command() == NEXT ? at : 0xEE;     /* those that end the script do not return here */
}

ENTRY(f_19_AB0F, .keeps = CARRY, .ignored = old_script_pos, .scratch = {EVENT_AND_MAP_TEMPS}) { fC = !run_script_of_object(script_event); }
ENTRY(f_19_AB53, .ignored = old_script_pos, .scratch = {EVENT_AND_MAP_TEMPS}) { go_on_after_battle(); }
ENTRY(f_19_AD1A, .ignored = old_script_pos, .scratch = {EVENT_AND_MAP_TEMPS}) { show_message(); }
ENTRY(f_19_AB30, .keeps = CARRY, .scratch = {EVENT_AND_MAP_TEMPS}) { fC = !end_messages(); }
ALSO(f_19_AB19, f_19_AB23, f_19_AC41, f_19_AC44, f_19_AC4B, f_19_AC54, f_19_AC57, f_19_AC61, f_19_AC6A, f_19_AC6D,
     f_19_AC71, f_19_AC77, f_19_AC7A, f_19_AC7E, f_19_AC82, f_19_AC86, f_19_AC88, f_19_AC8D, f_19_ACB7, f_19_ACBA,
     f_19_AD0D, f_19_AD27, f_19_AD29, f_19_AD40, f_19_AD6C, f_19_AD7B, f_19_AD84, f_19_AD87, f_19_AD89, f_19_AD98,
     f_19_ADA2, f_19_ADAE, f_19_ADC1, f_19_ADC5, f_19_ADFA, f_19_AE23, f_19_AE35, f_19_AE4A, f_19_AE58, f_19_AE5E,
     f_19_AE6C, f_19_AE7A, f_19_AE8A, f_19_AE97, f_19_AE9E, f_19_AEAA, f_19_AEB6, f_19_AEBD, f_19_AEC5, f_19_AED3,
     f_19_AEDB, f_19_AEEE, f_19_AEFF, f_19_AF12, f_19_AF15, f_19_AF2F, f_19_AF47, f_19_AF5E, f_19_AF87, f_19_AF8E,
     f_19_AFAC, f_19_AFB8, f_19_AFC4, f_19_AFD1, f_19_AFDC, f_19_AFEA, f_19_AFEC, f_19_AFF5, f_19_AFFE, f_19_B00C,
     f_19_B015, f_19_B01E, f_19_B020, f_19_B023, f_19_B028, f_19_B032, f_19_B03C, f_19_B058, f_19_B063, f_19_B068,
     f_19_B07E, f_19_B089, f_19_B09A, f_19_B0A3, f_19_B0AD, f_19_B0C4, f_19_B0CC, f_19_B0D1, f_19_B0E4, f_19_B172,
     f_19_B184, f_19_B196, f_19_B1A5, f_19_B1A6, f_19_B1B3, f_19_B1B5, f_19_B1B8, f_19_B1BD, f_19_B1D8, f_19_B1E1,
     f_19_B1E8, f_19_B1ED, f_19_B1FD, f_19_B216, f_19_B218, f_19_B220, f_19_B223, f_19_B235, f_19_B246, f_19_B290,
     f_19_B295, f_19_B297, f_19_B29C, f_19_B2C3, f_19_B2D8, f_19_B2DE, f_19_B2FC, f_19_B317, f_19_B323, f_19_B339,
     f_19_B34A, f_19_B38B, f_19_B3A8, f_19_B3B5, f_19_B3D8, f_19_B3E8, f_19_B420, f_19_B42B, f_19_B432, f_19_B440,
     f_19_B459, f_19_B472, f_19_B484, f_19_B48D, f_19_B4A0, f_19_B4A9, f_19_B4EB, f_19_B505, f_19_B511, f_19_B546,
     f_19_B561, f_19_B587, f_19_B598, f_19_B5A9, f_19_B5C2, f_19_B5C4, f_19_B5C9, f_19_B5E2, f_19_B5F1, f_19_B600,
     f_19_B629, f_19_B640, f_19_B64A, f_19_B652, f_19_B695, f_19_B6AC, f_19_B6B4, f_19_B6BC, f_19_B6C4, f_19_B6DB,
     f_19_B6EA, f_19_B70C, f_19_B725, f_19_B72D, f_19_B735, f_19_B73F, f_19_B751, f_19_BC04, f_19_BC0A, f_19_BC28,
     f_19_BC3A, f_19_BC5A, f_19_BC5E, f_19_BF94, f_19_BFA2, f_19_BFA7, f_19_BFBC, f_19_BFC9)
