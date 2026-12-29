/* Items: who has what, equipment, and the lists to choose from. */
#include "game.h"
#include "funcs.h"
#include "events.h"

/* ---- data in ROM ---- */
#define ARTICLES 0x9780                 /* bank 0: for each item the text before its name */
#define EQUIPMENT_STATS 0xBCE8          /* bank 19: position in Character that each kind raises */
#define KNOWN_PSI_SHOWN 0xB98B          /* which PSI can be used outside of battles */
#define PSI_KNOWN 0x30                  /* in Character: 32 bits */
#define BITS 0xEC5D                     /* $80 >> n */
#define EQUIPMENT 0x28                  /* in Character: weapon, coin, ring, pendant */
#define NAME 0x38

/* ---- names ---- */
static u16 character_address(u8 id) { return temp = 0x7400 + id * 64; }

u16 item_address(u8 item) {
    select_bank(PRG_8000, 0);
    return temp = ITEMS + item * 8;
}

u8 item_byte(u8 item, int field) { return rd(item_address(item) + field); }

static void copy_name(u8 *to, u16 from) {
    do *to = rd(from++); while (*to++);
}

static void set_address(u8 *to, u16 address) {
    to[0] = address;
    to[1] = address >> 8;
}

/* a text that begins with byte 4 goes on at the address behind it */
#define CONTINUE_AT 4

void name_hero(void) {
    u16 name = character_address(this_hero) + NAME;
    unlock_save_ram();
    wram[0xD00] = CONTINUE_AT;
    set_address(&wram[0xD01], name);
    lock_save_ram();
}

/* The article is a text of its own at $0598, called by the messages. */
void set_article(void) {
    ram[0x598] = 0x21;                  /* "call the text at" */
    ram[0x599] = rd(ARTICLES + this_item);
    ram[0x59A] = ARTICLES >> 8;
    ram[0x59B] = 0;
}

void name_item(void) {
    u16 name = rd16(item_address(this_item));
    set_article();
    unlock_save_ram();
    copy_name(&wram[0xD04], name);
    lock_save_ram();
    map_script_bank();
}

void name_user_and_item(void) {
    unlock_save_ram();
    hero_ptr = character_address(this_hero);
    wram[0xD20] = CONTINUE_AT;
    set_address(&wram[0xD21], hero_ptr + NAME);
    copy_name(&wram[0xD24], rd16(item_address(this_item)));
    lock_save_ram();
}

void load_price(void) {
    amount = rd16(item_address(this_item) + ITEM_PRICE);
    map_script_bank();
}

/* ---- bags ---- */
List bag_of(u8 id) { return (List){character(id)->items, 8}; }
List closet(void) { return (List){&wram[0x16B0], 80}; }

int find(List list, u8 item) {
    for (int i = 0; i < list.size; i++)
        if (list.items[i] == item) return i;
    return -1;
}

void take_out(List list, int i) {
    unlock_save_ram();
    for (; i < list.size - 1; i++) list.items[i] = list.items[i + 1];
    list.items[i] = 0;
    lock_save_ram();
}

int give_item(void) {
    List bag = bag_of(this_hero);
    int i = find(bag, 0);
    if (i < 0) return 0;
    unlock_save_ram();
    bag.items[i] = this_item;
    lock_save_ram();
    return 1;
}

int drop_item(void) {
    List bag = bag_of(this_hero);
    int i = find(bag, this_item);
    if (i < 0) return 0;
    take_out(bag, i);
    return 1;
}

/* ---- equipment ----
 * Four places: weapon (offense), coin and ring (defense), pendant (protection
 * from fire, ice...: b1-6 of byte 2). */
static void change_strength(Character *c, int kind, u8 old, u8 new) {
    u8 stat = rd(EQUIPMENT_STATS + kind);
    u8 *bytes = (u8 *)c;
    if (stat & 0x80) c->protection = (c->protection & ~(old << 1)) | new << 1;
    else *(u16_t *)&bytes[stat] += new - old;
}

static u8 strength_of(u8 item) { return item_byte(item, ITEM_EQUIP) & 0x3F; }

int equip_item(void) {
    u8 equip = item_byte(this_item, ITEM_EQUIP), kind = equip >> 6, strength = equip & 0x3F;
    List bag = bag_of(this_hero);
    Character *c = character(this_hero);
    int i = find(bag, this_item);
    if (i < 0) return 0;
    u8 old = c->equipment[kind], new = bag.items[i];
    u8 old_strength = strength_of(old);
    unlock_save_ram();
    change_strength(c, kind, old_strength, strength);
    if (old) bag.items[i] = old;
    else take_out(bag, i);
    unlock_save_ram();
    c->equipment[kind] = new;
    lock_save_ram();
    return 1;
}

void take_off(u8 kind) {
    Character *c = character(this_hero);
    u8 strength = strength_of(c->equipment[kind]);
    unlock_save_ram();
    change_strength(c, kind, strength, 0);
    c->equipment[kind] = 0;
    lock_save_ram();
}

/* ---- lists on the screen ---- */
void print_item_name(void) {
    print_at(rd16(item_address(this_item)));
    map_script_bank();
}

void print_hero_name(void) {
    text_width = 7;
    cursor_x = 9;
    cursor_y = 3;
    print_at(character_address(this_hero) + NAME);
}

/* the 8 items at menu_items in two columns */
static void print_items(void) {
    text_width = 11;
    cursor_y = 5;
    for (int i = 0; i < 8; i++) {
        cursor_x = i & 1 ? 0x13 : 7;
        this_item = rd(menu_items + i);
        print_item_name();
        if (i & 1) cursor_y += 2;
    }
    text_width = 0;
}

static int choose_marked(void) {
    mark_choice(CURSOR);
    this_item = rd(menu_items + menu_choice);
    return 1;
}

/* Every list has a heading and 8 items below it. */
enum { HEADING_MENU = 0xBB04, ITEMS_MENU = 0xBB19, PLACES_MENU = 0xB9DC, SHOP_MENU = 0xB877, MEMBER_MENU = 0xB7AC };
enum { NEXT_PAGE, SAME_PAGE, CHOSEN, CANCELLED };

static int choose_on_page(u16 items, int with_backup, int able) {
    if (with_backup) restore_queue(32);
    menu_at(HEADING_MENU);
    if (menu_buttons & BUTTON_B) return CANCELLED;
    if (menu_buttons & BUTTON_A || !(menu_buttons & (DOWN | LEFT))) return NEXT_PAGE;
    if (!able) return SAME_PAGE;
    menu_with(ITEMS_MENU, items);
    if (menu_buttons & BUTTON_B) return CANCELLED;
    return menu_buttons & BUTTON_A ? CHOSEN : SAME_PAGE;
}

static void open_list(void) {
    backup_queue();
    open_window(GOODS_WINDOW);
}

/* the next of three places in the party for which `can` holds */
static int next_page(int page, int (*can)(int)) {
    do if (++page >= 3) page = 0; while (!can(page));
    return page;
}

static int has_psi(int i) { return party[i] && party[i] < 3; }

int choose_from_bags(void) {
    open_list();
    for (int page = -1, result = NEXT_PAGE;;) {
        if (result == NEXT_PAGE) page = next_page(page, is_hero);
        this_hero = party[page];
        list_page = page;
        print_hero_name();
        menu_items = character_address(this_hero) + offsetof(Character, items);
        print_items();
        result = choose_on_page(menu_items, 1, 1);
        if (result == CANCELLED) return 0;
        if (result == CHOSEN) return choose_marked();
    }
}

int choose_from_closet(void) {
    u8 first = 0;
    open_list();
    print_at(0xBF07);                   /* "Stored Goods" */
    for (;;) {
        list_page = first;
        menu_items = 0x76B0 + first;
        print_items();
        int result = choose_on_page(menu_items, 1, 1);
        if (result == CANCELLED) return 0;
        if (result == CHOSEN) return choose_marked();
        if (result == NEXT_PAGE) first += 8;
        if (first >= 80 || !closet().items[first]) first = 0;
    }
}

int choose_from_shop(void) {
    backup_queue();
    open_window(SHOP_WINDOW);
    map_script_bank();
    menu_items = script_ptr + script_pos + 1;
    for (cursor_y = 3; cursor_y < 11; cursor_y += 2) {
        this_item = rd(script_ptr + ++script_pos);
        if (!this_item) continue;
        text_width = 12;
        cursor_x = 3;
        print_item_name();
        load_price();
        text_width = 0;
        cursor_x = 16;
        print_at(0xB86F);               /* "$" and `amount` */
    }
    restore_queue(32);
    menu_with(SHOP_MENU, menu_items);
    return menu_buttons & BUTTON_A ? choose_marked() : 0;
}

#define FOUND_ITEMS 0x0580              /* a list made for the menu */
static void set_found(int n, u8 item) { ram[FOUND_ITEMS + n] = item; }

static void list_psi(void) {
    u16 known = character_address(this_hero) + PSI_KNOWN;
    int n = 0;
    for (int i = 0; i < 32 && n < 8; i++)
        if (rd(known + i / 8) & rd(BITS + i % 8) & rd(KNOWN_PSI_SHOWN + i / 8)) set_found(n++, FIRST_PSI + i);
    while (n < 8) set_found(n++, 0);
    menu_items = FOUND_ITEMS;
}

int choose_psi(void) {
    open_window(PSI_WINDOW);
    for (int page = -1, result = NEXT_PAGE;;) {
        if (result == NEXT_PAGE) page = next_page(page, has_psi);
        this_hero = party[page];
        list_page = page;
        print_hero_name();
        list_psi();
        print_items();
        result = choose_on_page(FOUND_ITEMS, 0, !(character(this_hero)->status & UNABLE));
        if (result == CANCELLED) return 0;
        if (result == CHOSEN) return choose_marked();
    }
}

int choose_place(void) {
    open_window(PSI_WINDOW);
    print_at(0xBEF9);                   /* "Where to?" */
    for (int i = 0; i < 8; i++) set_found(i, event_flags[29] << i & 0x80 ? FIRST_PLACE + i : 0);
    menu_items = FOUND_ITEMS;
    print_items();
    menu_with(PLACES_MENU, FOUND_ITEMS);
    return menu_buttons & BUTTON_A ? choose_marked() : 0;
}

/* a member of the party, from the status window */
int choose_member(void) {
    cursor_x = 2;
    cursor_y = 0x19;
    for (int i = 2; i >= 0 && wram[0x704 + i]; i--) {
        put_tile(0xA0);
        cursor_y -= 2;
    }
    cursor_x--;
    cursor_y -= 4;
    open_window(WHO_WINDOW);
    map_script_bank();
    menu_at(MEMBER_MENU);
    if (!(menu_buttons & BUTTON_A)) return 0;
    mark_choice(CURSOR);
    this_hero = wram[0x704 + menu_choice];
    return 1;
}

/* ---- the player's own name ---- */
#define PLAYER_NAME (&wram[0x1420])
#define BLANK 0xA5
#define NAME_LENGTH 16
enum { KEY_BACK = 0x10, KEY_END = 0x26 };
#define NAME_KEYS 0xBAB9                /* two rows, 22 bytes apart */

/* the tiles are also the list of keys for the menu: 0 at the end of a row */
static void set_keys(void) {
    for (int row = 0; row < 2; row++)
        for (int i = 0; i < 22; i++) {
            int n = row * 22 + i;
            set_found(n, i < 17 && (i != 15 || arabic) ? rd(NAME_KEYS + n) : 0);
        }
}

static void show_name(void) {
    print_at(0xBAE5);
    oam[1] = (OamSprite){0x32, 1, text_flip(), text_pixel(0x48 + list_page * 8)};
    menu_ptr = 0xBAEF;
}

static void delete_letter(void) {
    if (!list_page) return;
    if (PLAYER_NAME[list_page] == BLANK) list_page--;
    PLAYER_NAME[list_page] = BLANK;
}

void enter_player_name(void) {
    backup_queue();
    open_window(NAME_WINDOW);
    text_kind = TEXT_KEYS;
    print_at(0xBAB6);
    print_line();
    text_kind = TEXT;
    set_keys();
    unlock_save_ram();
    wram[0x1431] = 0;
    list_page = 0;                      /* here: the cursor in the name */
    for (int i = NAME_LENGTH; i >= 0; i--) PLAYER_NAME[i] = BLANK;
    menu_by_rows = BLANK;
    show_name();
    menu_at(menu_ptr);
    for (;;) {
        int finished = 0;
        if (menu_buttons & BUTTON_A) {
            if (menu_choice == KEY_BACK) delete_letter();
            else if (menu_choice == KEY_END) finished = 1;
            else {
                PLAYER_NAME[list_page] = ram[FOUND_ITEMS + menu_choice];
                if (list_page < NAME_LENGTH) list_page++;
            }
        } else if (menu_buttons & BUTTON_B) delete_letter();
        else finished = 1;              /* START */
        if (finished && list_page) break;
        show_name();
        menu_again();
    }
    int end = list_page;
    if (PLAYER_NAME[end] != BLANK) end++;
    PLAYER_NAME[end] = 0;
    menu_by_rows = 0;
    oam[1].y = OAM_HIDDEN;
    restore_queue(32);
    lock_save_ram();
    map_script_bank();
}

/* ---- entry points for code that is not in C yet ---- */
ENTRY(f_19_A979, .keeps = CARRY, .scratch = {EVENT_TEMPS}) { fC = !give_item(); }
ENTRY(f_19_BB8C, .scratch = {EVENT_TEMPS}) { name_item(); }
ENTRY(f_19_BBC3, .scratch = {EVENT_TEMPS}) { load_price(); }
ENTRY(f_19_BBDF, .keeps = A | X | Y | CARRY | ZERO) {
    item_address(this_item);
    rA = temp >> 8;
    rX = PRG_8000;
    fC = 0;
    NZ(rA);
}
ALSO(f_19_B763, f_19_B7B6, f_19_B7F6, f_19_B803, f_19_B814, f_19_B87F, f_19_B8CA, f_19_B8E6, f_19_B935, f_19_B98F,
     f_19_B9AF, f_19_BA72, f_19_BA8D, f_19_BAF9, f_19_BB0E, f_19_BB12, f_19_BB21, f_19_BB40, f_19_BB6F, f_19_BBAF,
     f_19_BBD4, f_19_BBE2, f_19_BBE3, f_19_BBF0, f_19_BBF2, f_19_BF17, f_19_BF1D, f_19_BF23, f_19_BF29, f_19_BF2F,
     f_19_BF35, f_19_BF3B)
