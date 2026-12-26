/* Characters and things on the map: loading them, moving them, showing them. */
#include "wide.h"
#include "game.h"
#include "funcs.h"
#include "events.h"

#define TYPES 0xE105            /* {handler, tiles, attr} for each type */

/* ---- who stands where ---- */
static u8 occupant_number(const Object *o) {
    int i = o - objects;
    return i < PARTY ? 0xFC + i : 0x28 - (i - PARTY);
}

/* -> index in objects, -1 = nobody */
static int occupant(int cell) {
    u8 n = occupancy[cell];
    if (n == 0) return -1;
    return n & 0x80 ? (u8)(n + 4) : 0x28 - n + PARTY;
}

/* The same for the next place of the current object; script_ptr = who is there.
 * -> the attributes, 0 = nobody, or somebody who is in nobody's way.
 *
 * Places outside the loaded part of the map still hold what was in this memory
 * before (the title screen), so `i` may be no object at all. The original then
 * looks at whatever is at that address, and so does this. */
int next_occupant(int *index) {
    int i = occupant(next_cell());
    if (i < 0) return 0;
    if (index) *index = i;
    script_ptr = 0x6780 + i * 32;
    return rd(script_ptr + offsetof(Object, attr));
}

/* one step in direction move_dir */
void find_next(Object *o) {
    const Direction *d = direction(move_dir);
    next_x = o->x + d->x;
    next_y = o->y + d->y;
    set_next_cell(cell_at(next_x, next_y));
}

/* ---- loading ---- */
/* The definitions of all areas are spread over three banks (and more, if they were
 * edited and got too long) -> index in the bank */
u8 map_area_bank(u8 n) {
    int bank = n >= 0x2B ? 2 : n >= 0x1A;
    static const u8 first[] = {0, 0x1A, 0x2B};
    select_bank(PRG_8000, n < 64 && moved_areas[n] ? MORE_PRG + bank : 16 + bank);
    return n - first[bank];
}

ENTRY(f_30_DE6C, .keeps = A | X | Y | CARRY) {
    fC = rA >= 0x1A;
    rA = map_area_bank(rA);
    rX = PRG_8000;
    NZ(rA);
}

ENTRY(f_30_DE8B, .keeps = X | Y | CARRY) {
    select_bank(PRG_8000, 0);
    rX = PRG_8000;
}

void set_type(Object *o, u8 type) {
    const u8 *t = rom_address(TYPES + (u8)(type * 4));
    o->state = type;
    o->tiles = t[2];
    o->attr = t[3];
}

ENTRY(f_30_DE13) { set_type(object_at(object_ptr), rA); }

/* The area's list of definitions ends with 0. -> the next one, 0 = none */
static u16 next_definition(u16 *list) {
    if (!*list) return 0;
    u16 definition = rd16(*list);
    *list = definition >> 8 ? *list + 2 : 0;
    if (!(definition >> 8)) return 0;
    return script_ptr = definition;
}

static u16 area_definitions(void) { return rd16(0x8000 + (u8)(map_area_bank(current_area) * 2)); }

static void load_object(Object *o, u16 definition) {
    o->area = current_area;
    u8 type = definition ? rd(definition) & 0x3F : 0;
    if (!type) {
        o->state = 0;
        return;
    }
    set_type(o, type);
    o->facing = rd(definition + 2) & 0x3F;
    o->shapes = rd16(definition + 4);
    o->x = rd16(definition) & ~0x3F;
    o->y = rd16(definition + 2) & ~0x3F;
    o->data = definition;
    int cell = cell_at(o->x, o->y);
    o->cell = cell;
    o->cell_page = 0x6400 + (cell & 0x100);
    for (u8 *p = (u8 *)o + 0x18; p < (u8 *)(o + 1); p++) *p = 0;
}

void load_objects(void) {
    u16 list = area_definitions();
    unlock_save_ram();
    for (int i = PARTY; i < OBJECTS; i++) load_object(&objects[i], next_definition(&list));
    object_ptr = object_address(&objects[OBJECTS]);
    lock_save_ram();
}

/* ---- moving ---- */
/* Only objects near the picture are active; with a wide picture, further ones. */
int visible(u16 x, u16 y) {
    return ((u16)(y - camera_y) <= 0x3C0 && (u16)(x - camera_x + 0x40) <= 0x480) || wide_visible(x, y);
}

static int is_visible(const Object *o) {
    next_x = o->x;
    next_y = o->y;
    return visible(next_x, next_y);
}

/* After its behaviour has set move_dir and the next place: put it there, and
 * its picture where it is now (the movement then happens frame by frame). */
static void update_place(Object *o) {
    u8 me = occupant_number(o), *old = &occupancy[(o->cell_page & 0x100) | o->cell];
    if (!(o->state & 0x80)) {
        u16 x = o->x - (camera_x + 0x60), y = o->y - (camera_y + 0xA4);
        o->tiles |= x >> 3 & 0x80;
        o->flags |= y >> 3 & 0x80;
        o->sprite_x = x >> 2;
        o->sprite_y = y >> 2;
        if (move_dir & 0x80) {
            *old = me;
            return;
        }
        int cell = next_cell();
        o->x = next_x;
        o->y = next_y;
        o->cell = cell;
        o->cell_page = 0x6400 + (cell & 0x100);
        occupancy[cell] = me;
    }
    if (*old == me) *old = 0;
}

void move_party(void) {
    unlock_save_ram();
    for (int i = 0; i < PARTY; i++) {
        Object *o = &objects[i];
        if (!(o->state & 0x7F)) continue;
        if (!is_visible(o)) {
            o->state |= 0x80;
            continue;
        }
        o->state &= 0x3F;
        behave(o);
        update_place(o);
    }
    object_ptr = object_address(&objects[PARTY]);
    if (!room_change) {
        saved_x = (camera_x & ~0x3F) | music_playing;
        saved_y = (camera_y & ~0x3F) | objects[0].facing;
    }
    lock_save_ram();
}

ENTRY(f_30_DD01, .scratch = {0x36, 0x3F, MAP_TEMPS, OBJECT_TEMPS}) { move_party(); }

void move_others(void) {
    hook_objects();
    u16 list = area_definitions();
    unlock_save_ram();
    for (int i = PARTY; i < OBJECTS; i++) {
        Object *o = &objects[i];
        u16 definition = next_definition(&list);
        /* the ones of the last area stay as long as they can be seen */
        int seen = o->area != current_area && (o->state & 0x7F) && is_visible(o);
        if (o->area != current_area && !seen) load_object(o, definition);
        if (!seen) {
            if (!(o->state & 0x7F)) continue;
            seen = is_visible(o);
        }
        if (seen) o->state &= 0x3F;
        else o->state |= 0x80;
    }
    for (int i = PARTY; i < OBJECTS; i++) {
        Object *o = &objects[i];
        if (!o->state || o->state & 0x80) continue;
        behave(o);
        update_place(o);
    }
    object_ptr = object_address(&objects[OBJECTS]);
    lock_save_ram();
}

ENTRY(f_30_DE99, .scratch = {0x36, 0x3F, MAP_TEMPS, OBJECT_TEMPS}) { move_others(); }

/* ---- showing ---- */
void set_shape(Object *o, u8 offset) { o->shape = o->shapes + offset; }

void list_sprites(void) {
    int hidden = event_flags[0x1F] & 1;         /* the party */
    party_sprites_end = 3 * sizeof(Sprite);
    sprite_list[0] = 0;
    int n = 1;                                  /* 0 is for one that is in front of the party */
    unlock_save_ram();
    object_ptr = object_address(&objects[OBJECTS]);
    for (int i = hidden ? PARTY : 0; i < OBJECTS; i++) {
        Object *o = &objects[i];
        if (!o->state || o->state & 0x80 || !(o->tiles & 0x3F)) continue;
        int slot = o->attr & 0x10 ? 0 : n;
        o->sprite = slot * sizeof(Sprite);
        for (int k = 0; k < 6; k++) ((u8 *)&sprites[slot])[k] = (&o->tiles)[k];
        /* the walking animation starts with the second picture */
        sprites[slot].shape = o->shape + (o->tiles & ANIMATED ? 4 : 0);
        if (slot && ++n == SPRITES) {
            object_ptr = object_address(o);
            break;
        }
    }
    for (; n < SPRITES; n++) sprites[n].count = 0;
    hook_sprites_listed();
    lock_save_ram();
}

ENTRY(f_30_DFDA, .scratch = {0x36, 0x37}) { list_sprites(); }

/* halfway through a step: back to the first picture */
void end_animation(void) {
    for (int i = 0; i < SPRITES; i++)
        if (sprites[i].count & ANIMATED) sprites[i].shape -= 4;
}

ENTRY(f_30_E065, .keeps = Y) { end_animation(); }

/* The party in cutscenes: at the address {x, y, b7 x + 256 b6 y + 256, shape} for each */
void pose_party(u16 places) {
    int n = 1;
    object_ptr = object_address(&objects[PARTY]);
    for (int i = 0; i < PARTY; i++) {
        Object *o = &objects[i];
        if (!o->state || o->state & 0x80) continue;
        u16 a = places + i * 4;
        u8 high = rd(a + 2);
        Sprite *s = &sprites[n++];
        s->count = (o->tiles & 0x3F) | (high & 0x80);
        s->flags = 0x38 | (high << 1 & 0x80);
        s->x = rd(a);
        s->y = rd(a + 1);
        s->dx = s->dy = 0;
        s->shape = o->shapes + rd(a + 3);
    }
}

ENTRY(f_30_E087, .scratch = {0x36, 0x62, 0x63}) { pose_party(temp); }

/* Another shape for one character, without waiting for the next movement: its
 * hardware sprites are changed directly. */
static void redraw(Object *o, u8 offset) {
    u16 shape = o->shapes + offset;
    select_bank(PRG_8000, 21);
    Sprite *s = &sprites[o->sprite / sizeof(Sprite)];
    int count = s->count & 0x3F;
    if (!count) return;
    s->shape = shape;
    rY = o->sprite;
    hook_sprite_turned();
    u16 tiles = rd16(shape);
    u8 first_tile = rd(shape + 2), palettes = rd(shape + 3);
    while (sprite_state & 0x40) wait_for_interrupt();   /* until they are in the normal order */
    for (int n = (s->flags & 0x3F); count && n < 64; count--, n++, tiles += 4) {
        if (oam[n].y == OAM_HIDDEN) continue;
        u8 attr = rd(tiles + 2);
        oam[n].x = s->x + rd(tiles);
        oam[n].y = s->y + rd(tiles + 1);
        oam[n].attr = (attr & 0xFC) | (palettes >> (attr & 3) * 2 & 3);
        oam[n].tile = rd(tiles + 3) + (attr & 0x10 ? first_tile : 0);
    }
}

#define REDRAW_TEMPS 0x3F, 0x60, 0x61, 0x64, 0x65, 0x68, 0x69, 0x6A, 0x6B
void redraw_object(u8 offset) { redraw(object_at(object_ptr), offset); }

ENTRY(f_30_E2C2, .scratch = {REDRAW_TEMPS}) { redraw(object_at(object_ptr), rA); }
ENTRY(f_30_E2BF, .scratch = {REDRAW_TEMPS}) { redraw(object_at(object_ptr), direction(rX >> 3)->shape); }

/* ---- talking ---- */
/* object_ptr = script_ptr = the character -> its attr, 0 = nobody */
static u8 found(int i) {
    u8 attr = 0;
    if (i >= 0) {
        script_ptr = 0x6780 + i * 32;           /* `i` may be no object, see next_occupant */
        attr = rd(script_ptr + offsetof(Object, attr));
    }
    object_ptr = script_ptr;
    return attr;
}

static void return_object(void) {
    rX = object_ptr;
    rY = object_ptr >> 8;
}

/* who stands before the leader; ground = direction * 8 */
u8 object_in_front(void) {
    Object *leader = &objects[0];
    u8 dir = direction(leader->facing)->shape >> 2;     /* up, right, down or left */
    const Direction *d = direction(dir);
    ground = dir * 8;
    return found(occupant(cell_next_to((leader->cell_page & 0x100) | leader->cell, d->step_x, d->step_y)));
}

ENTRY(f_30_E20F, .keeps = A | X | Y, .scratch = {0x36, MAP_TEMPS}) {
    rA = object_in_front();
    return_object();
}

/* the one in `touched` -> its script goes on by itself */
int touched_object(void) {
    int by_itself = touched >> 7;
    found(touched & 0x7F);
    touched = 0;
    return by_itself;
}

ENTRY(f_30_E266, .keeps = A | X | Y | CARRY) {
    fC = touched_object();
    rA = object_at(object_ptr)->attr;
    return_object();
}

/* let it look at the leader, if it is a person */
void turn_to_leader(void) {
    Object *o = object_at(object_ptr);
    if (!(o->attr & 0x20)) return;
    unlock_save_ram();
    o->facing = (ground >> 3 ^ 4) & 7;
    lock_save_ram();
    redraw(o, direction(o->facing)->shape);
}

ENTRY(f_30_E2A2, .scratch = {REDRAW_TEMPS}) { turn_to_leader(); }

ALSO(f_30_DD57, f_30_DD64, f_30_DD88, f_30_DE29, f_30_DE3E, f_30_DE4B, f_30_DE5C, f_30_DEF9,
     f_30_E1BE, f_30_E1D4, f_30_E25D, f_30_E25F, f_30_E275, f_30_E286, f_30_E2A1)
