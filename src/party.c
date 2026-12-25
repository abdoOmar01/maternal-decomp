/* The party: who belongs to it, and where they stand. */
#include <stddef.h>
#include "game.h"
#include "funcs.h"
#include "events.h"

_Static_assert(sizeof(Object) == 32 && offsetof(Object, cell) == 0x11 && offsetof(Object, type) == 0x1D, "Object");
_Static_assert(sizeof(Character) == 64 && offsetof(Character, hp) == 0x14 && offsetof(Character, last_x) == 0x2C, "Character");
_Static_assert(sizeof(Direction) == 8, "Direction");

#define DEATH_SHAPE 0x8180
#define STANDARD_FOLLOWER 12    /* object types */
#define GHOST_SHAPES 0xA0       /* unconscious members follow as angels */

/* Where new members are put: position, cell and direction, in the variables
 * that all movement uses. */
static struct { u16 x, y; } spot;

static void place(Object *o) {
    int cell = cell_at(spot.x, spot.y);
    o->x = spot.x;
    o->y = spot.y;
    o->cell = cell;
    o->cell_page = 0x6400 + (cell & 0x100);
    o->facing = o->type = move_dir;
}

/* -> is unconscious */
static int choose_shapes(Object *o, Character *c) {
    o->shapes = c->shapes;
    if (!(c->status & 0x80)) return 0;
    c->status = 0x80;
    o->shapes += GHOST_SHAPES;
    return 1;
}

static void set_character(Object *o, u8 id) {
    Character *c = character(id & 7);
    o->data = 0x7400 + (id & 7) * 64;
    o->attr = c->look & 0xF0;
    o->tiles = c->look & 0x0F;
    choose_shapes(o, c);
}

/* the place one step behind */
static void find_place_behind(const Object *o) {
    move_dir = o->facing;
    const Direction *d = direction(move_dir ^ 4);
    spot.x = o->x + d->x;
    spot.y = o->y + d->y;
}

/* `after`: the member in front */
static void add_behind(int after, u8 id) {
    find_place_behind(&objects[after]);
    party[after + 1] = id;
    Object *o = &objects[after + 1];
    set_character(o, id);
    place(o);
    o->step = move_dir;
    o->state = STANDARD_FOLLOWER;
    object_ptr = object_address(o);
}

/* -> there was room */
int add_member(u8 id) {
    for (int i = 0; i < PARTY - 1; i++) {
        if (party[i + 1]) continue;
        unlock_save_ram();
        add_behind(i, id);
        lock_save_ram();
        return 1;
    }
    return 0;
}

ENTRY(f_30_D759, .keeps = CARRY, .scratch = {MAP_TEMPS, OBJECT_TEMPS}) { fC = !add_member(rA); }

/* -> was in the party */
int remove_member(u8 id) {
    int i = 0;
    while (i < PARTY && party[i] != id) i++;
    if (i == PARTY) return 0;
    unlock_save_ram();
    for (; i < PARTY - 1 && party[i + 1]; i++) party[i] = party[i + 1];
    party[i] = 0;
    occupancy[(objects[i].cell_page & 0x100) | objects[i].cell] = 0;
    objects[i].state = 0;
    for (i = 0; i < PARTY; i++) {
        u8 state = 0;
        if (party[i]) {
            set_character(&objects[i], party[i]);
            state = i ? STANDARD_FOLLOWER : character(party[i] & 7)->behaviour;
        }
        objects[i].state = state;
    }
    object_ptr = object_address(&objects[PARTY]);
    heroes = 0xFC;              /* so nobody changes places after a game over with a guest */
    lock_save_ram();
    return 1;
}

ENTRY(f_30_D78D, .keeps = CARRY, .scratch = {MAP_TEMPS, OBJECT_TEMPS}) { fC = !remove_member(rA); }

ENTRY(f_30_D8C9, .scratch = {MAP_TEMPS, OBJECT_TEMPS}) {
    remove_member(7);
    remove_member(6);
}
ENTRY(f_30_D8CE, .scratch = {MAP_TEMPS, OBJECT_TEMPS}) { remove_member(6); }

/* on entering a room, after a battle... */
void place_party(void) {
    if (room_change & 0x80) {
        move_dir = room_change & 0x0F;
        spot.x = objects[0].x & ~0x3F;
        spot.y = objects[0].y & ~0x3F;
    } else {
        move_dir = saved_y & 0x3F;
        camera_x = saved_x & ~0x3F;
        camera_y = saved_y & ~0x3F;
        spot.x = camera_x + 0x200;
        spot.y = camera_y + 0x1C0;
        find_sector_palette(spot.x, spot.y);
    }
    unlock_save_ram();
    if (ride) {
        place(&objects[0]);
        object_ptr = object_address(&objects[0]);
        if ((objects[0].state & 0x3F) == 13) {          /* pulls a trailer */
            find_place_behind(&objects[0]);
            objects[1].step = move_dir;
            move_dir ^= 4;
            place(&objects[1]);
            object_ptr = object_address(&objects[1]);
        }
    } else if (room_change & 0xC0) {                    /* all in one place */
        for (int i = 0; i < PARTY; i++) {
            u8 state = 0;
            if (party[i]) {
                set_character(&objects[i], party[i]);
                place(&objects[i]);
                objects[i].step = STAND;
                state = i ? STANDARD_FOLLOWER : character(party[i] & 7)->behaviour;
            }
            objects[i].state = state;
        }
        object_ptr = object_address(&objects[PARTY]);
    } else {                                            /* in a row */
        u8 state = 0;
        if (party[0]) {
            set_character(&objects[0], party[0]);
            place(&objects[0]);
            objects[0].step = STAND;
            state = character(party[0] & 7)->behaviour;
        }
        objects[0].state = state;
        for (int i = 0; i < PARTY - 1; i++) {
            if (party[i + 1]) add_behind(i, party[i + 1]);
            else objects[i + 1].state = 0;
        }
        object_ptr = object_address(&objects[PARTY - 1]);
    }
    u8 song = saved_x & 0x3F;
    if (song) play_music(song);
    room_change = 0;
    scripted_move &= ~0x30;
    lock_save_ram();
}

ENTRY(f_30_D674, .scratch = {0x36, MAP_TEMPS, OBJECT_TEMPS}) { place_party(); }

/* ---- the real members, without guests ---- */
int is_hero(int i) { return party[i] && party[i] < FIRST_GUEST; }

ENTRY(f_30_D9F1, .keeps = A | X | Y | CARRY) {
    fC = !is_hero(rX);
    rA = party[rX];
}

/* A = place in the party -> object_ptr, $38 = its Character */
ENTRY(f_30_D8BA, .keeps = X) {
    object_ptr = 0x6780 + rA * 32;
    *(u16_t *)&ram[0x38] = object_at(object_ptr)->data;
}
ENTRY(f_30_D86C, .keeps = X | Y) { object_ptr = 0x6780 + rA * 32; }

/* After a change of the members' condition -> how many are awake. If nobody is
 * left, the game goes on where the last call was made. */
int update_party(void) {
    for (int guest = 6; guest <= 7; guest++)
        if (character(guest)->status & 0x80) remove_member(guest);
    int awake = 0;
    unlock_save_ram();
    for (heroes = 0; heroes < PARTY && is_hero(heroes); heroes++) {
        Object *o = &objects[heroes];
        Character *c = character_of(o);
        object_ptr = object_address(o);
        *(u16_t *)&ram[0x38] = o->data;
        if (!choose_shapes(o, c)) awake++;
    }
    lock_save_ram();
    ram[0x37] = awake ? awake : 1;
    if (awake) return awake;

    static const u16 places[2][2] = {{0xDF5C, 0x2400}, {0xDF8B, 0xDB40}};
    remove_member(7);
    remove_member(6);
    unlock_save_ram();
    Character *ninten = character(1);
    ninten->status = 0;
    ninten->pp = 0;
    ninten->hp = ninten->max_hp;
    money = (money >> 1) + (money & 1);
    touched = ride = 0;
    saved_x = places[respawn_place == 3][0];
    saved_y = places[respawn_place == 3][1];
    room_change = (saved_y & 0x0F) | 0x20;
    scripted_move = room_change ^ 0x60;
    lock_save_ram();
    return 0;
}

ENTRY(f_30_D8D3, .keeps = CARRY | ZERO | NEGATIVE, .scratch = {MAP_TEMPS, 0x38, 0x39, MATH_TEMPS}) {
    int awake = update_party();
    fC = !awake;
    NZ(awake ? awake : 0xC0);
}

/* ---- order ---- */
/* the first of the heroes goes to the end */
static void rotate_party(void) {
    unlock_save_ram();
    for (int i = 0; i < heroes; i++) {
        u8 id = party[i], *a = (u8 *)&objects[i], *b = (u8 *)&objects[i + 1];
        party[i] = party[i + 1];
        party[i + 1] = id;
        for (int k = 2; k <= 0x17; k++) {
            if ((k > 3 && k < 8) || (k > 0x10 && k < 0x16)) continue;   /* the places stay */
            u8 t = a[k];
            a[k] = b[k];
            b[k] = t;
        }
    }
    lock_save_ram();
}

/* Ninten first, or the next one who is awake; `heroes` counts them */
void reorder_party(void) {
    heroes--;
    if (heroes == 0 || heroes & 0x80) return;
    object_ptr = object_address(&objects[0]);
    while (party[0] != 1) rotate_party();
    while (character_of(&objects[0])->status & 0x80) rotate_party();
}

ENTRY(f_30_D977, .scratch = {OBJECT_TEMPS}) { reorder_party(); }

/* ---- */
void save_positions(void) {
    for (int i = 0; i < PARTY; i++) {
        if (!party[i]) continue;
        Character *c = character(party[i]);
        c->last_x = saved_x;
        c->last_y = saved_y;
    }
}

ENTRY(f_30_D9FA, .scratch = {0x60, 0x61}) { save_positions(); }

/* everyone who is awake falls down */
void fall_down(void) {
    wait_vram_queue();
    stop_motion();
    for (int i = 0; i < PARTY; i++) {
        if (!is_hero(i) || character_of(&objects[i])->status & 0x80) continue;
        *(u16_t *)&sprite_list[objects[i].sprite + 6] = DEATH_SHAPE;
    }
    vram_request = 1;
    wait_vram_queue();
}

ENTRY(f_30_DA16, .scratch = {0x30, 0x31, 0x38, 0x39}) { fall_down(); }

ALSO(f_30_D768, f_30_D769, f_30_D7DF, f_30_D7E2, f_30_D7E4, f_30_D813, f_30_D840, f_30_D884, f_30_D8D0,
     f_30_D998, f_30_D9DE, f_30_DFBF)
