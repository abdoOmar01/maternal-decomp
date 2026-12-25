/* What each type of object does before every step: choose a direction
 * (move_dir), find the next place and set picture and movement. */
#include "game.h"
#include "funcs.h"
#include "events.h"

#define PAD_DIRECTIONS 0xEBDD   /* direction for each combination of the pad's buttons */
#define VEHICLE_SHAPES 0xEC35   /* for each direction: b0-4 shape, b6 animated */
#define CIRCLING 0xEC3D         /* path: a small circle */

/* ---- event flags ---- */
/* A definition names a flag in one byte: b0-2 bit from the left, b3-7 byte. */
static u8 flag_bit(u8 name) { return 0x80 >> (name & 7); }

int event_flag(u16 at, u8 **byte, u8 *bit) {
    u8 name = rd(at);
    *byte = &event_flags[name >> 3];
    *bit = flag_bit(name);
    return (**byte & *bit) != 0;
}

ENTRY(f_30_E646, .keeps = A | X | Y) {
    u8 name = rd(script_ptr + rY);
    rX = name & 7;
    rY = name >> 3;
    rA = event_flags[rY];
}

ENTRY(f_30_E655, .keeps = X) { script_ptr = object_at(object_ptr)->data; }

/* number of a present, in bytes 6 and 7 */
static u16 present_number(u16 definition) { return (rd(definition + 6) & 0x80) << 1 | rd(definition + 7); }

int present_flag(u8 **byte, u8 *bit) {
    u16 n = present_number(script_ptr);
    *byte = &opened[n >> 3];
    *bit = flag_bit(n);
    return (**byte & *bit) != 0;
}

ENTRY(f_30_E772, .keeps = A | X | Y) {
    u16 n = present_number(script_ptr);
    rX = n & 7;
    rY = n >> 3;
    rA = opened[rY];
}

/* Scripts can begin with "only if flag" (5: hidden if set, 6: hidden if not).
 * -> hidden */
static int is_hidden(Object *o) {
    script_ptr = o->data;
    u16 script = script_ptr + (o->attr & 0x0F);
    u8 command = rd(script);
    if (command != 5 && command != 6) return 0;
    u8 name = rd(script + 1);
    int set = (event_flags[name >> 3] & flag_bit(name)) != 0;
    if (set != (command == 5)) return 0;
    o->state |= 0x80;
    return 1;
}

/* ---- pictures ---- */
static void set_step(Object *o, u8 dir) {
    o->dx = direction(dir)->step_x;
    o->dy = direction(dir)->step_y;
}

/* walking or standing, looking where it is facing */
static void show_walking(Object *o) {
    o->tiles = (o->tiles & 0x3F) | (move_dir & 0x80 ? 0 : ANIMATED);
    o->flags = 0x38;
    set_shape(o, direction(o->facing)->shape);
}

static void walk(Object *o) {
    set_step(o, move_dir);
    show_walking(o);
}

static void stop_animation(Object *o) { o->tiles &= 0x3F; }
static void animate(Object *o) { o->tiles |= ANIMATED; }

static void stand(Object *o) {
    move_dir = STAND;
    walk(o);
}

/* a thing: one picture */
static void lie(Object *o, u8 shape) {
    o->dx = o->dy = 0;
    stop_animation(o);
    o->flags = 0x38;
    set_shape(o, shape);
    move_dir = STAND;
}

static void lie_there(Object *o) { lie(o, 0); }
static void lie_if_there(Object *o) { if (!is_hidden(o)) lie(o, 0); }

/* ---- collision ---- */
/* The collision table in bank 20 has a byte for each block of each tileset:
 * b0-3 wall in a corner, b4 wall, b5 a ledge, b6 water, b7 stairs. */
static u8 ground_at(int dx, int dy) {
    u8 block = block_map[cell_next_to(next_cell(), dx, dy)];
    return rd(0x8000 + (block & 0x80 ? tileset2 : tileset1) * 128 + (block & 0x7F));
}

static int is_free(u8 dir) {
    static const struct { s8 dx, dy; u8 walls; } checks[8][4] = {
        {{0, 0, 0x16}, {0, 1, 0x09}},
        {{0, 0, 0x14}, {0, 1, 0x08}, {-1, 0, 0x02}, {-1, 1, 0x01}},
        {},
        {{0, 0, 0x18}, {0, -1, 0x04}, {-1, 0, 0x01}, {-1, -1, 0x02}},
        {{0, 0, 0x19}, {0, -1, 0x06}},
        {{0, 0, 0x11}, {0, -1, 0x02}, {1, 0, 0x08}, {1, -1, 0x04}},
        {},
        {{0, 0, 0x12}, {0, 1, 0x01}, {1, 0, 0x04}, {1, 1, 0x08}},
    };
    if (dir >= 8) return 0;
    ground = ground_at(0, 0);
    if (dir == 2 || dir == 6) {         /* sideways, ledges can be passed */
        u8 walls = dir == 2 ? 0x1C : 0x13, behind = ground_at(dir == 2 ? -1 : 1, 0);
        if ((ground & 0x30) && (!(ground & 0x20) || ground & walls)) return 0;
        return !(behind & 0x20) || !(behind & (dir == 2 ? 0x03 : 0x0C));
    }
    for (int i = 0; i < 4; i++)
        if (ground_at(checks[dir][i].dx, checks[dir][i].dy) & checks[dir][i].walls) return 0;
    return 1;
}

/* can the block at next_x, next_y be entered? */
static int can_walk(u8 dir) {
    select_bank(PRG_8000, 20);
    int ok = is_free(dir);
    map_area_bank(current_area);
    return ok;
}

/* others stay in their area and in the picture */
static void try_to_walk(Object *o, u8 dir) {
    move_dir = dir;
    find_next(o);
    int same_area = area_at(next_x, next_y) == o->area;
    map_area_bank(current_area);
    if (!same_area || !visible(next_x, next_y) || next_occupant(0) || !can_walk(dir))
        move_dir = STAND;
    walk(o);
}

/* ---- people ---- */
/* `n`: random; from 8 on they stay where they are */
static void wander(Object *o, u8 n) {
    if (n >= 8) {
        stand(o);
        return;
    }
    o->facing = n;
    try_to_walk(o, n);
}

static void walk_often(Object *o) {
    if (ride_step) stand(o);
    else wander(o, (random() & 0xE0) >> 4);
}

static void walk_sometimes(Object *o) {
    if (ride_step) stand(o);
    else wander(o, (random() & 0xF8) >> 2);
}

static void turn_around(Object *o) {
    u8 dir = ride_step ? 0xFF : (random() & 0xE0) >> 4;
    if (dir >= 8) {
        stand(o);
        return;
    }
    o->facing = dir;
    stand(o);
    animate(o);
}

static void walk_often_if_there(Object *o) { if (!is_hidden(o)) walk_often(o); }
static void walk_sometimes_if_there(Object *o) { if (!is_hidden(o)) walk_sometimes(o); }
static void turn_around_if_there(Object *o) { if (!is_hidden(o)) turn_around(o); }
static void stand_if_there(Object *o) { if (!is_hidden(o)) stand(o); }
static void nothing(Object *o) { (void)o; }

/* ---- floating things ---- */
static void circle(Object *o) {
    o->dx = (u8)CIRCLING;
    o->dy = CIRCLING >> 8;
    stop_animation(o);
    o->flags = 0x38 | SPRITE_PATH;
    set_shape(o, 0);
    move_dir = STAND;
}

static void float_around(Object *o) {
    if (is_hidden(o)) return;
    if (ride_step) {
        stand(o);
        return;
    }
    u8 dir = (random() & 0xF0) >> 3;
    if (dir >= 8) {
        circle(o);
        return;
    }
    try_to_walk(o, dir);
    stop_animation(o);
}

static void float_sometimes(Object *o) {
    if (is_hidden(o)) return;
    if (ride_step) stand(o);
    else if (random() & 0xF0) lie(o, 0);
    else circle(o);
}

/* ---- things ---- */
static void present(Object *o) {
    script_ptr = o->data;
    u16 n = present_number(script_ptr);
    lie(o, opened[n >> 3] & flag_bit(n) ? 4 : 0);
}

static void set_flag(Object *o, int on) {
    script_ptr = o->data;
    u8 name = rd(script_ptr + 4), bit = flag_bit(name);
    if (on) event_flags[name >> 3] |= bit;
    else event_flags[name >> 3] &= ~bit;
    lie(o, 0);
}

static void set_flag_on(Object *o) { set_flag(o, 1); }
static void set_flag_off(Object *o) { set_flag(o, 0); }

/* their pictures are in another bank */
static void special_picture(Object *o, u8 bank) {
    if (is_hidden(o)) return;
    stand(o);
    select_bank(1, bank);
}

static void special_picture_74(Object *o) { special_picture(o, 0x74); }
static void special_picture_72(Object *o) { special_picture(o, 0x72); }

static void march_special(Object *o) {
    if (is_hidden(o)) return;
    stand(o);
    animate(o);
    select_bank(1, 0x74);
}

/* ---- doors ---- */
/* Go where the 4 bytes at `a` say: x, y of the leader, with music and
 * direction in the low bits. */
void start_room_change(u16 a) {
    saved_x = rd16(a) - 0x0200;
    saved_y = rd16(a + 2) - 0x01C0;
    room_change = 0x40;
}

ENTRY(f_30_E6A1, .keeps = X | Y, .scratch = {0x60, 0x61}) {
    start_room_change(script_ptr + rY);
    rY += 3;
}
ENTRY(f_30_E6A9, .keeps = X | Y) {
    start_room_change(temp + rY);
    rY += 3;
}

static void enter_door(Object *o) {
    script_ptr = o->data;
    start_room_change(script_ptr + 4);
    move_dir = STAND;
}

static void door(Object *o) {
    if (o->touched_from) enter_door(o);
    else move_dir = STAND;
}

/* only in one direction -> entered */
static int is_entered(Object *o) {
    if (((o->facing | 0x40) ^ o->touched_from) & 0x4F) {
        move_dir = STAND;
        return 0;
    }
    enter_door(o);
    return 1;
}

static void stairs(Object *o) { is_entered(o); }
static void hole(Object *o) { if (is_entered(o)) ram[0x0E] = 1; }

/* ---- scripted walks ---- */
/* Commands: a byte from $10 on, and how many steps: b7 stand still, b6 the
 * leader too, b5 visible, b3 keep looking the same way, b0-2 direction. */
static void follow_script(Object *o) {
    if (o->timer == 0) {
        script_ptr = o->path;
        o->path += 2;
        u8 command = rd(script_ptr);
        if (command < 0x10) {
            if (command) {
                stand(o);
                return;
            }
            scripted_move = 0;                  /* 0: over, back to its type */
            set_type(o, o->type & 0x7F);
            behave(o);
            return;
        }
        o->step = command;
        o->timer = rd(script_ptr + 1);
    }
    if (--o->timer == 0) {
        script_ptr = o->path;
        int i = o - objects;                    /* go on with its text */
        /* for the party the original counts wrongly and names nobody */
        if (rd(script_ptr) < 0x10) touched = 0x80 | (i < PARTY ? 0x30 - i : i);
    }
    u8 command = o->step;
    o->tiles = command & 0x20 ? rom_address(0xE107)[(u8)(o->type * 4)] : 0;
    if (!(command & 0x08)) o->facing = command & 7;
    move_dir = STAND;
    if (!(command & 0x80)) {
        move_dir = command & 7;
        find_next(o);
    }
    scripted_move = (command & 0x40) << 1 | 0x70 | move_dir;
    walk(o);
}

/* walks two blocks at a time until it has left the picture, with the leader */
static void leave(Object *o) {
    if (o->timer == 0) {
        o->timer = 1;
        o->facing = (o->facing ^ 4) & 0x0F;
    }
    move_dir = o->facing;
    const Direction *d = direction(move_dir);
    next_x = o->x + 2 * d->x;
    next_y = o->y + 2 * d->y;
    set_next_cell(cell_at(next_x, next_y));
    if (!visible(next_x, next_y)) {
        scripted_move = 0;
        o->state = 0x80;
        return;
    }
    scripted_move = 0xF8;
    o->dx = 2 * d->step_x;
    o->dy = 2 * d->step_y;
    show_walking(o);
}

/* ---- the party ---- */
u8 pad_direction(void) { return rom_address(PAD_DIRECTIONS)[held[0] & 0x0F]; }

/* where the player, or a script, wants to go; b7 = nowhere */
static u8 wanted_direction(Object *o) {
    if (scripted_move & 0x80) return scripted_move;
    if (scripted_move) {
        u8 dir = o->step;
        o->step = scripted_move;
        return dir & 0x8F;
    }
    u8 dir = pad_direction();
    if (ignored_direction & 0x80) {
        if ((ignored_direction & 0x0F) == dir) return STAND;
        ignored_direction &= 0x0F;
    }
    return dir;
}

/* Somebody at the next place? -> in the way */
static int touch_occupant(void) {
    int i, attr = next_occupant(&i);
    if (!attr) return 0;
    int solid = attr >> 7;
    if (!(solid && move_dir & 1) && !no_touch) {        /* not diagonally */
        wr(script_ptr + offsetof(Object, touched_from), move_dir | 0x40);
        if (!(touched & 0x80)) touched = i;
    }
    return solid && !(scripted_move & 0x10);
}

/* the picture moves with the leader */
static void move_camera_along(Object *o) {
    camera_dir = move_dir;
    motion_flags = (o->flags & SPRITE_PATH) | walk_speed;
    motion[0] = o->dx;
    motion[1] = o->dy;
}

static void no_animation_if_stiff(Object *o) {
    script_ptr = o->data;
    if (rd(script_ptr + 1) & 0x40) stop_animation(o);
}

static void end_ride(Object *o, u8 state) {
    move_dir = 0;
    ride = 0;
    o->state = state;
}

static void lead(Object *o) {
    if (ride & 0x7F) {
        camera_dir = STAND;
        motion_flags = motion[0] = motion[1] = 0;
        o->dx = o->dy = 0;
        end_ride(o, ride & 0x80 ? 0x10 : 0x80);
        return;
    }
    u8 dir = wanted_direction(o);
    if (dir & 0x80) move_dir = STAND;
    else {
        o->facing = party_facing = dir;
        for (;;) {
            move_dir = dir;
            find_next(o);
            if (ride_step >= 0x28) break;
            if (touch_occupant() || !can_walk(dir)) {
                move_dir = STAND;
                break;
            }
            if (!(ground & 0x80)) break;
            if (ground & 0x40) {                /* ladder: seen from behind */
                o->facing = party_facing = 0;
                break;
            }
            dir = (dir - 1) & 0x0F;             /* stairs: up or down as well */
        }
    }
    walk(o);
    no_animation_if_stiff(o);
    move_camera_along(o);
}

/* Each does what the one in front did a step ago. */
static void follow(Object *o) {
    if (ride) {
        end_ride(o, 0x80);
        return;
    }
    if (!(move_dir & 0x80)) {
        u8 facing = o->type, step = o->step;
        o->type = party_facing;
        o->facing = party_facing = facing;
        o->step = move_dir;
        move_dir = step;
        if (!(step & 0x80)) find_next(o);
    }
    walk(o);
    no_animation_if_stiff(o);
    if ((o->tiles & 0x0F) == 10) select_bank(1, 0x70 | (step_count << 1 & 2));
}

/* ---- vehicles ---- */
/* -> its entry in VEHICLE_SHAPES, or move_dir if it stands still */
static u8 show_vehicle(Object *o) {
    set_step(o, move_dir);
    stop_animation(o);
    o->flags = 0x38;
    if (move_dir & 0x80) return move_dir;
    u8 shape = rom_address(VEHICLE_SHAPES)[o->facing];
    o->tiles |= shape & ANIMATED;
    return shape;
}

/* The train: `route` is the number of an object of this area whose definition
 * holds {command, steps}, ending with the place to get out. */
static void train(Object *o) {
    if (o->timer == 0) {
        u16 list = rd16(0x8000 + (u8)(map_area_bank(current_area) * 2));
        script_ptr = rd16(list + (u8)(o->route * 2));
        u8 command = rd(script_ptr + o->route_step);
        if (command < 0x10) {
            if (command == 0) ride = 0;
            start_room_change(script_ptr + (u8)(o->route_step + 1));
            o->route_step += 5;
            if (!ride) {
                ride = 0x80;
                save_positions();
                set_ride_step(0);
            }
            move_dir = STAND;
            show_vehicle(o);
            move_camera_along(o);
            return;
        }
        o->step = command;
        o->timer = rd(script_ptr + (u8)(o->route_step + 1));
        o->route_step += 2;
    }
    o->timer--;
    if (o->step & 0x80) {
        move_dir = STAND;
        show_vehicle(o);
    } else {
        o->facing = move_dir = o->step & 0x0F;
        find_next(o);
        set_shape(o, show_vehicle(o) & 0x1F);
    }
    move_camera_along(o);
}

/* the wagon behind it */
static void wagon(Object *o) {
    if (move_dir & 0x80) {
        move_dir = STAND;
        show_vehicle(o);
        return;
    }
    u8 step = o->step;
    o->step = move_dir;
    if (step & 0x80) {
        move_dir = STAND;
        show_vehicle(o);
        return;
    }
    move_dir = step;
    o->facing = step ^ 4;
    if (objects[0].y >= o->y) o->attr &= ~0x10;         /* drawn first if it is lower */
    else o->attr |= 0x10;
    find_next(o);
    u8 shape = show_vehicle(o);
    set_shape(o, (shape & 0x1F) - (shape >= 0x40 ? 4 : 0));
}

/* steered as usual, but the vehicle drifts sideways */
static void drift(Object *o) {
    u8 dir = wanted_direction(o);
    if (dir & 0x80) camera_dir = move_dir = STAND;
    else {
        o->facing = camera_dir = move_dir = dir;
        if (o->timer & 0x80) {
            if (o->timer++ < 0xFD) move_dir = 5;
        } else if (o->timer) {
            if (--o->timer < 5) move_dir = 7;
        }
        find_next(o);
    }
    walk(o);
    animate(o);
    move_dir = camera_dir;
    motion_flags = walk_speed;
    motion[0] = direction(move_dir)->step_x;
    motion[1] = direction(move_dir)->step_y;
}

static void boat(Object *o) {
    u8 dir = wanted_direction(o);
    move_dir = STAND;
    if (!(dir & 0x80)) {
        o->facing = move_dir = dir;
        find_next(o);
        if (touch_occupant()) move_dir = STAND;
        else if (!scripted_move) {
            select_bank(PRG_8000, 20);
            ground = ground_at(0, 0);
            map_area_bank(current_area);
            if (!(ground & 0x40)) move_dir = STAND;     /* only on water */
        }
    }
    walk(o);
    move_camera_along(o);
}

static void animated_boat(Object *o) {
    boat(o);
    animate(o);
    select_bank(1, 0x74);
}

static void fly(Object *o) {
    move_dir = wanted_direction(o);
    if (!(move_dir & 0x80)) find_next(o);
    walk(o);
    stop_animation(o);
    move_camera_along(o);
}

/* ---- */
void behave(Object *o) {
    static void (*const types[])(Object *) = {
        nothing, stairs, stairs, hole, door, nothing, nothing, follow_script,
        /* the party */
        lead, drift, boat, animated_boat, follow, train, wagon, fly,
        /* people */
        stand, walk_sometimes, walk_often, turn_around, stand_if_there, walk_sometimes_if_there,
        walk_often_if_there, turn_around_if_there,
        /* things */
        lie_there, lie_there, lie_there, lie_there, lie_if_there, lie_if_there, lie_if_there, lie_if_there,
        present, float_sometimes, walk_often, lie_there, lie_there, lie_there, leave, float_around,
        march_special, set_flag_on, set_flag_off, special_picture_72, special_picture_74, lie_if_there,
    };
    u8 type = o->state & 0x3F;
    if (type < sizeof types / sizeof *types) types[type](o);
}

ALSO(f_30_E0F9, f_30_E1BD, f_30_E376, f_30_E3B4, f_30_E3DE, f_30_E400, f_30_E403, f_30_E425, f_30_E428,
     f_30_E43C, f_30_E466, f_30_E490, f_30_E497, f_30_E49E, f_30_E4B2, f_30_E4DC, f_30_E506, f_30_E510,
     f_30_E567, f_30_E577, f_30_E59B, f_30_E5AF, f_30_E5BD, f_30_E5C0, f_30_E5C1, f_30_E5EF, f_30_E607,
     f_30_E60E, f_30_E641, f_30_E661, f_30_E669, f_30_E672, f_30_E678, f_30_E681, f_30_E694, f_30_E6CF,
     f_30_E6D9, f_30_E6F1, f_30_E6FE, f_30_E71A, f_30_E720, f_30_E72E, f_30_E730, f_30_E733, f_30_E73D,
     f_30_E746, f_30_E74D, f_30_E756, f_30_E788, f_30_E7B8, f_30_E7BE, f_30_E7C7, f_30_E7CD, f_30_E7D2,
     f_30_E7DC, f_30_E7F5, f_30_E7F9, f_30_E7FC, f_30_E808, f_30_E80E, f_30_E814, f_30_E83F, f_30_E8D2,
     f_30_E8DE, f_30_E8E1, f_30_E8E4, f_30_E8E6, f_30_E8E8, f_30_E8F5, f_30_E900, f_30_E905, f_30_E95B,
     f_30_E95D, f_30_E965, f_30_E967, f_30_E96C, f_30_E9B3, f_30_E9B5, f_30_E9CD, f_30_E9FA, f_30_EA24,
     f_30_EA38, f_30_EAC5, f_30_EB0B, f_30_EB3A, f_30_EB92, f_30_EBCA)
