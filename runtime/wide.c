/* Widescreen: extends the finished 256x240 picture to the sides.
 *
 * The original picture is still produced exactly. On the map, a new one is put
 * together from its background, map data from ROM for the sides, and the game's
 * own sprite list; on every other screen the background is continued outwards.
 *
 * Map data (world = 256x256 chunks of 64x64 pixels, packed coordinates are in
 * quarter pixels, so the high byte is the chunk number):
 *   PRG banks 2n / 2n+1 (n = chunk row / 32) hold, per 16 KB:
 *     $0000 chunk map, 1 byte per chunk: b0-5 chunk type, b6 tileset, b7 event chunk
 *     $2000 chunk types, 4 tilesets x 64 x 16 blocks: b0-6 block, b7 flips the tileset
 *     $3000 blocks, 4 tilesets x 128 x 4 tiles (b0-5)
 *     $3000 b6-7: palette of each block of a chunk type (same layout as $2000)
 *     $3800 sectors (4x4 chunks): palette, area, tileset 1, tileset 2 (b0-5)
 * A sector whose palette is not the current one is shown as filler chunks.
 */
#include <math.h>
#include <string.h>
#include "nes.h"
#include "runtime.h"
#include "wide.h"
#include "funcs.h"
#include "decomp.h"

int wide_width = NES_W;
uint32_t wide_fb[WIDE_MAX * NES_H];
int wide_on_map;
int wide_no_sprites;
long wide_checked, wide_mismatched;

/* game variables */
#define TILESET1 0x10
#define TILESET2 0x12
#define SECTOR_PALETTE 0x14
#define FILLER_CHUNK 0x16
#define CAMERA_X 0x18
#define CAMERA_Y 0x1A
#define CAMERA_NT_Y 0x1D        /* name table line that shows CAMERA_Y */
#define EVENT_CHUNKS 0x1400     /* work RAM: replacements for chunks with b7 set */
#define OBJECTS 0x0780          /* work RAM: 32 bytes each */
#define OBJECT_COUNT 48
#define SOUND_BANK 0x07         /* 27 only during the credits */
#define WALKERS 0x59            /* credits: 1 = characters come in from the left, 2 = they leave (src/ending.c) */

static uint16_t ram16(int a) { return ram[a] | ram[a + 1] << 8; }

/* ---- map decoding ---- */
typedef struct {
    int row, col;               /* chunk */
    int visible;                /* sector has the current palette */
    uint8_t type;               /* chunk type incl. b6 */
    uint8_t ts[2];
} chunk_t;

static uint8_t map_rom(int pair, uint16_t a) { return prg_rom[pair * 0x4000 + a]; }

static void load_chunk(chunk_t *c, int col, int row) {
    c->col = col;
    c->row = row;
    c->ts[0] = ram[TILESET1];
    c->ts[1] = ram[TILESET2];
    c->type = ram[FILLER_CHUNK];
    c->visible = 0;
    col &= 0xFF;                /* the world wraps around, as the game's 8-bit chunk numbers do */
    row &= 0xFF;
    int pair = row >> 5;
    uint16_t sector = 0x3800 | (row >> 2 & 7) << 8 | (col & 0xFC);
    if ((map_rom(pair, sector) & 0x3F) != ram[SECTOR_PALETTE]) return;
    uint8_t t = map_rom(pair, (row & 0x1F) << 8 | col);
    if (t & 0x80) t = wram[EVENT_CHUNKS + (t & 0x3F)];
    c->visible = 1;
    c->type = t;
    c->ts[0] = map_rom(pair, sector + 2) & 0x3F;
    c->ts[1] = map_rom(pair, sector + 3) & 0x3F;
}

/* one 1 KB CHR window holds one tileset; prefer the live one (animations) */
static const uint8_t *tileset_chr(uint8_t ts) {
    if (ts == ram[TILESET1]) return chr_ptr[0];
    if (ts == ram[TILESET2]) return chr_ptr[1];
    return chr_rom + ts * 0x400;
}

static uint16_t block_def(const chunk_t *c, int bx, int by) {
    return (c->ts[c->type >> 6 & 1] & 3) << 10 | (c->type & 0x3F) << 4 | by << 2 | bx;
}

/* Block (bx, by in 0..3) of a chunk: 4 tile patterns and the palette number. */
static void load_block(const chunk_t *c, int bx, int by, const uint8_t *tiles[4], int *palette) {
    int second = c->type >> 6 & 1;
    uint8_t ts = c->ts[second];
    int pair = ts >> 2;
    uint16_t def = block_def(c, bx, by);
    uint8_t block = map_rom(pair, 0x2000 + def);
    *palette = map_rom(pair, 0x3000 + def) >> 6;
    if (block & 0x80) second ^= 1;
    ts = c->ts[second];
    pair = ts >> 2;
    const uint8_t *chr = tileset_chr(ts);
    uint16_t a = 0x3000 | (ts & 3) << 9 | (block & 0x7F) << 2;
    for (int i = 0; i < 4; i++) tiles[i] = chr + (map_rom(pair, a + i) & 0x3F) * 16;
}

/* ---- objects beyond the original picture ---- */
/* The game's buffer of blocks around the camera has room for 32 columns; the
 * original keeps -1..17 up to date. */
#define BLOCKS 0x0000           /* work RAM: 2 pages of 16x16 */
#define BLOCK_ATTRS 0x0200
#define OCCUPANCY 0x0400        /* which object stands on a block */

/* extra columns on each side in which objects are active */
static int side_columns(void) {
    int n = ((wide_width - NES_W) / 2 + 15) / 16;
    return n > 6 ? 6 : n;
}

/* before the objects move: load the map blocks they can walk on */
static uint32_t owner_block[512];       /* world block each buffer cell stands for */

void hook_objects(void) {
    int n = side_columns();
    if (!n) return;
    int cx = ram16(CAMERA_X) >> 6, cy = ram16(CAMERA_Y) >> 6;
    chunk_t c = {.col = -9999};
    for (int x = cx - 1 - n; x <= cx + 17 + n + (n == 6); x++) {
        int original = x >= cx - 1 && x <= cx + 17;
        for (int y = cy; y < cy + 16; y++) {
            int cell = (x & 16) << 4 | (y & 15) << 4 | (x & 15);
            uint32_t id = 0x80000000u | (uint32_t)(y & 0xFFFF) << 12 | (x & 0xFFF);
            if (original) { owner_block[cell] = id; continue; }
            if (x >> 2 != c.col || y >> 2 != c.row) load_chunk(&c, x >> 2, y >> 2);
            uint16_t def = block_def(&c, x & 3, y & 3);
            int pair = c.ts[c.type >> 6 & 1] >> 2;
            wram[BLOCKS + cell] = map_rom(pair, 0x2000 + def) ^ (c.type & 0x40) << 1;
            wram[BLOCK_ATTRS + cell] = (map_rom(pair, 0x3000 + def) >> 6) * 0x55;
            if (owner_block[cell] != id) wram[OCCUPANCY + cell] = 0;
            owner_block[cell] = id;
        }
    }
}

/* The game compares the object's position, relative to one block left of the
 * picture, with 18 blocks; the vertical test came first and leaves carry clear. */
int wide_visible(uint16_t x, uint16_t y) {
    int n = side_columns();
    if (!n) return 0;
    int dy = (uint16_t)(y - ram16(CAMERA_Y));
    int dx = (int16_t)(x - ram16(CAMERA_X)) + 0x40;
    return dy <= 0x3C0 && dx >= -n * 0x40 && dx <= 0x480 + n * 0x40;
}

void hook_visible(void) {
    if (wide_visible(ram16(0x3A), ram16(0x3C))) fC = 1;
}

/* Draw the map as palette indexes (0 = backdrop) for x0 <= x < x1 (screen
 * pixels); world_x/world_y = world pixel at the screen's top left corner. */
static void draw_map(uint8_t *out, int stride, int x0, int x1, int world_x, int world_y) {
    chunk_t c = {.col = -9999};
    for (int by = world_y >> 4; by <= (world_y + NES_H - 1) >> 4; by++) {
        for (int bx = (world_x + x0) >> 4; bx <= (world_x + x1 - 1) >> 4; bx++) {
            if (bx >> 2 != c.col || by >> 2 != c.row) load_chunk(&c, bx >> 2, by >> 2);
            const uint8_t *tiles[4];
            int palette;
            load_block(&c, bx & 3, by & 3, tiles, &palette);
            for (int py = 0; py < 16; py++) {
                int y = by * 16 + py - world_y;
                if (y < 0 || y >= NES_H) continue;
                const uint8_t *l = tiles[(py >> 3) * 2] + (py & 7), *r = tiles[(py >> 3) * 2 + 1] + (py & 7);
                unsigned lo = l[0] << 8 | r[0], hi = l[8] << 8 | r[8];
                for (int px = 0; px < 16; px++) {
                    int x = bx * 16 + px - world_x;
                    if (x < x0 || x >= x1) continue;
                    int p = (lo >> (15 - px) & 1) | (hi >> (15 - px) & 1) << 1;
                    out[y * stride + x - x0] = p ? palette << 2 | p : 0;
                }
            }
        }
    }
}

/* ---- sprites ---- */
/* On the map every sprite is drawn from the list at $0300, from which the game
 * itself fills the sprite memory: at most 32 entries of up to 63 tiles. The
 * NES shows only 64 tiles, 8 per line, none that start left of the picture. */
typedef struct {
    int16_t x, y;
    uint8_t tile, attr;
    uint8_t entry;              /* number in the game's list */
    uint8_t covered;            /* hidden by the game, below a window */
    uint8_t taken;              /* hidden by the game, picked up */
    uint8_t filler;             /* its object is in a sector that is not shown */
    uint8_t area;               /* of its object */
    uint8_t bank;               /* graphics its object will select when it wakes up, 0 = the present ones */
    uint16_t owner;             /* ROM address of its object, 0 = none */
} sprite_t;
#define MAX_SPRITES 1024
/* The game hides whole tiles below a window, and brings them back only when the
 * window is gone and the ground is redrawn. Smooth mode knows where the window
 * is instead: 32 columns (bits) in each row of blocks. */
#define WINDOW_ROWS (NES_H / 16)
typedef struct { int count; sprite_t s[MAX_SPRITES]; uint32_t window[WINDOW_ROWS]; } list_t;
static list_t lists[2];
static int shown;               /* lists[shown] is what the sprite memory holds */
static int pending;             /* the other one goes on screen with the next DMA */
/* After a room change the original shows the new room empty and adds the
 * characters some frames later. Smooth mode keeps the screen black until then,
 * for at most this many frames (a scene may have no characters). */
#define ENTER_FRAMES 20
static int entering;
static int rebuild;             /* the game refilled its sprite buffer in this NMI */

/* pointers as the sprite builder sees them: banks 21 and 29 are mapped */
static uint8_t sprite_rd(uint16_t a) {
    if (a < 0x2000) return ram[a & 0x7FF];
    if (a >= 0xC000) return FIXED_PTR[a - 0xC000];
    if (a >= 0xA000) return prg_rom[29 * 0x2000 + (a & 0x1FFF)];
    if (a >= 0x8000) return prg_rom[21 * 0x2000 + (a & 0x1FFF)];
    if (a >= 0x6000) return wram[a & 0x1FFF];
    return 0;
}

/* The objects in the list, as they were when the game made it: half a step
 * later it already prepares the next one, and wakes and moves objects. */
#define ENTRIES 32
typedef struct { uint8_t known, area; uint16_t data, x, y; } owner_t;
static owner_t owners[ENTRIES];

/* The object of an entry that something else put into the list (scenes, or
 * after loading a quick save); one that was just switched off still counts. */
static const uint8_t *entry_owner(int entry) {
    const uint8_t *off = NULL;
    for (int i = 0; i < OBJECT_COUNT; i++) {
        const uint8_t *o = &wram[OBJECTS + i * 32];
        if (!o[0] || o[0x10] != entry * 8) continue;
        if (!(o[0] & 0x80)) return o;
        off = o;
    }
    return off;
}

/* the tiles of a picture; `t` has what they have in common -> number added at s */
static int build_tiles(sprite_t *s, int room, sprite_t t, int count, uint16_t def) {
    int x = t.x, y = t.y;
    uint16_t p = sprite_rd(def) | sprite_rd(def + 1) << 8;
    uint8_t base = sprite_rd(def + 2), palettes = sprite_rd(def + 3);
    if (count > room) count = room;
    for (int i = 0; i < count; i++, p += 4) {
        uint8_t attr = sprite_rd(p + 2);
        t.x = x + sprite_rd(p);
        t.y = y + sprite_rd(p + 1) + 1;
        t.attr = (attr & 0xFC) | (palettes >> (attr & 3) * 2 & 3);
        t.tile = sprite_rd(p + 3) + ((attr & 0x10) ? base : 0);
        s[i] = t;
    }
    return count;
}

static void set_owner(sprite_t *t, uint16_t data, uint8_t area, uint16_t x, uint16_t y) {
    chunk_t c;
    load_chunk(&c, x >> 8, y >> 8);
    t->owner = data;
    t->area = area;
    t->filler = !c.visible;
}

/* tiles of one entry of the list at $0300 -> number added at s */
static int build_entry(sprite_t *s, int room, int entry) {
    const uint8_t *m = &ram[0x300 + entry * 8];
    int count = m[0] & 0x3F;
    if (!count) return 0;
    /* positions have 9 bits: the object tells the far left from the far right */
    int walkers = ram[SOUND_BANK] == 27 ? ram[WALKERS] : 0;
    owner_t o = owners[entry];
    if (walkers) o.known = 0;
    else if (!o.known) {
        const uint8_t *p = entry_owner(entry);
        if (p) o = (owner_t){1, p[1], p[2] | p[3] << 8, p[4] | p[5] << 8, p[6] | p[7] << 8};
    }
    int near = walkers == 1 ? 0 : walkers == 2 ? 256 : 128, x = m[2] | (m[0] & 0x80) << 1, y = m[3] - ((m[1] & 0x80) << 1);
    sprite_t t = {.entry = entry};
    if (o.known) {
        near = (int16_t)(o.x - ram16(CAMERA_X) - 0x60) / 4;
        set_owner(&t, o.data, o.area, o.x, o.y);
    }
    t.x = near + ((x - near + 256) & 511) - 256;
    t.y = y;
    return build_tiles(s, room, t, count, m[6] | m[7] << 8);
}

/* ---- characters at the upper and lower edge ----
 * The game shows an object only while it stands in one of the 16 rows of blocks
 * from the top of the picture on, and finds out before the picture moves: those
 * who come into view appear a step late, with half of them already inside. (Its
 * map memory has just these 16 rows, so they can't be active any earlier.)
 * Until then they are drawn from here, standing where they will wake up. */
static list_t outside;
#define NEIGHBOURS 64           /* at most so many from other areas, numbered after the objects */
static int neighbours;
static int outside_x, outside_y;        /* scroll for which their positions are */
static int8_t speed_x[OBJECT_COUNT], speed_y[OBJECT_COUNT];
#define IN_GAME 0
static uint8_t left[OBJECT_COUNT];      /* steps since it walked off, IN_GAME = it has not */
static uint8_t was_shown[OBJECT_COUNT]; /* its type in the last list, 0 = not in it */
#define WALKS_OFF 0x26

static int scroll_now_x(void) { return ram[0xFD] | (ram[0xFF] & 1) << 8; }

/* a byte of an area's definitions and scripts */
static uint8_t area_rd(uint8_t area, uint16_t a) {
    int bank = area >= 0x2B ? 2 : area >= 0x1A;
    int extra = area < 64 && moved_areas[area];
    return prg_rom[(extra ? PRG_BANKS + bank : 16 + bank) * 0x2000 + (a & 0x1FFF)];
}

static int flag_set(const uint8_t *flags, int n) { return flags[n >> 3] >> (7 - (n & 7)) & 1; }

#define EVENT_FLAGS 0x1600      /* work RAM */
#define OPENED 0x1620
#define DIRECTIONS 0xEBED       /* 8 bytes each, [4] = shape of who looks there */

/* some types have their pictures in another bank */
static uint8_t special_bank(int type) { return type == 0x2B ? 0x72 : type == 0x28 || type == 0x2C ? 0x74 : 0; }

/* What an object looks like when it wakes up, see src/object_types.c -> offset
 * from its first shape, -1 = nothing */
static int shape_at_rest(const uint8_t *o) {
    int type = o[0] & 0x3F;
    uint16_t data = o[2] | o[3] << 8;
    if ((type >= 0x14 && type <= 0x17) || (type >= 0x1C && type <= 0x1F) || type == 0x21 || type == 0x27 || type == 0x28
        || type >= 0x2B) {
        uint16_t script = data + (o[20] & 0x0F);
        uint8_t command = area_rd(o[1], script);        /* 5: not there if the flag is set, 6: if it is not */
        if ((command == 5 || command == 6) && flag_set(wram + EVENT_FLAGS, area_rd(o[1], script + 1)) == (command == 5)) return -1;
    }
    if ((type >= 0x10 && type <= 0x17) || type == 0x22 || special_bank(type)) return sprite_rd(DIRECTIONS + (uint8_t)(o[21] << 3) + 4);
    if (type == 0x20)
        return flag_set(wram + OPENED, (area_rd(o[1], data + 6) & 0x80) << 1 | area_rd(o[1], data + 7)) ? 4 : 0;
    if ((type >= 0x18 && type <= 0x1F) || type == 0x21 || (type >= 0x23 && type <= 0x25) || type == 0x27 || type == 0x29
        || type == 0x2A || type == 0x2D) return 0;
    return -1;          /* doors */
}

static void add_outside(const uint8_t *o, int i, int x, int y, uint16_t def) {
    sprite_t t = {.entry = ENTRIES + i, .bank = special_bank(o[0] & 0x3F)};
    t.x = (int16_t)(x - ram16(CAMERA_X) - 0x60) / 4;
    t.y = (int16_t)(y - ram16(CAMERA_Y) - 0xA4) / 4;
    set_owner(&t, o[2] | o[3] << 8, o[1], x, y);
    outside.count += build_tiles(outside.s + outside.count, MAX_SPRITES - outside.count, t, o[8] & 0x3F, def);
}

/* one that sleeps because it is above or below the 16 rows, or in a very wide
 * picture too far to the side */
static void add_sleeper(const uint8_t *o, int i) {
    int x = o[4] | o[5] << 8, y = o[6] | o[7] << 8, side = side_columns() * 0x40, shape;
    int dx = (int16_t)(x - ram16(CAMERA_X)), dy = (int16_t)(y - ram16(CAMERA_Y));
    if (dy >= 0 && dy <= 0x3C0 && dx >= -0x40 - side && dx <= 0x440 + side) return;     /* see wide_visible() */
    if (dy < -0x100 || dy > 0x500 || dx < -0x400 || dx > 0x800 || !(o[8] & 0x3F) || (shape = shape_at_rest(o)) < 0) return;
    add_outside(o, i, x, y, (o[22] | o[23] << 8) + shape);
}

/* ---- characters of the areas around ----
 * The game loads the objects of an area when the leader enters it. The picture
 * shows places of other areas long before, above all a wide one: until then
 * their characters stand where they will be. */
#define CAMERA_DIR 0xA0
#define CURRENT_AREA 0x15
#define TYPES 0xE105            /* 4 bytes each: handler, tiles, attributes */

/* the area at x, y, -1 = not shown */
static int shown_area(uint16_t x, uint16_t y) {
    int pair = y >> 13;
    uint16_t sector = 0x3800 | (y >> 10 & 7) << 8 | (x >> 8 & 0xFC);
    if ((map_rom(pair, sector) & 0x3F) != ram[SECTOR_PALETTE]) return -1;
    return map_rom(pair, sector + 1) & 0x3F;
}

static void add_area(uint8_t area) {
    uint16_t list = 0x8000 + (area - (area >= 0x2B ? 0x2B : area >= 0x1A ? 0x1A : 0)) * 2;
    list = area_rd(area, list) | area_rd(area, list + 1) << 8;
    for (int i = 4; i < OBJECT_COUNT - 4; i++, list += 2) {
        uint16_t data = area_rd(area, list) | area_rd(area, list + 1) << 8;
        if (data < 0x100) break;
        uint8_t o[32] = {area_rd(area, data) & 0x3F, area, data, data >> 8};
        uint16_t type = TYPES + o[0] * 4;
        o[4] = area_rd(area, data) & 0xC0;
        o[5] = area_rd(area, data + 1);
        o[6] = area_rd(area, data + 2) & 0xC0;
        o[7] = area_rd(area, data + 3);
        o[8] = sprite_rd(type + 2);
        o[20] = sprite_rd(type + 3);
        o[21] = area_rd(area, data + 2) & 0x3F;
        o[22] = area_rd(area, data + 4);
        o[23] = area_rd(area, data + 5);
        const uint8_t *old = &wram[OBJECTS + i * 32];
        if (old[1] == area && old[2] == o[2] && old[3] == o[3]) continue;       /* the game has it */
        int x = o[4] | o[5] << 8, y = o[6] | o[7] << 8, shape;
        int dx = (int16_t)(x - ram16(CAMERA_X)), dy = (int16_t)(y - ram16(CAMERA_Y));
        if (dy < -0x100 || dy > 0x500 || dx < -0x400 || dx > 0x800 || shown_area(x, y) != area) continue;
        if (!(o[8] & 0x3F) || (shape = shape_at_rest(o)) < 0 || neighbours == NEIGHBOURS) continue;
        add_outside(o, OBJECT_COUNT + neighbours++, x, y, (o[22] | o[23] << 8) + shape);
    }
}

/* every area with a sector (0x400 x 0x400) in or next to the picture */
static void add_areas_around(void) {
    int side = (wide_width - NES_W) / 2 * 4 + 0x80;
    int x0 = ram16(CAMERA_X) - side, x1 = ram16(CAMERA_X) + NES_W * 4 + side;
    int y0 = ram16(CAMERA_Y) - 0x100, y1 = ram16(CAMERA_Y) + 0x500;
    uint64_t done = 0;
    neighbours = 0;
    for (int y = y0 >> 10; y <= y1 >> 10; y++)
        for (int x = x0 >> 10; x <= x1 >> 10; x++) {
            int area = shown_area(x << 10, y << 10);
            if (area < 0 || done >> area & 1) continue;
            done |= (uint64_t)1 << area;
            add_area(area);
        }
}

/* the game has made its list for the next step; the picture has not moved yet */
void hook_sprites_listed(void) {
    if (suspended) return;
    memset(owners, 0, sizeof owners);
    outside.count = 0;
    outside_x = scroll_now_x();
    outside_y = ram[0xFC];
    int n = 1, full = 0;
    for (int i = (wram[EVENT_FLAGS + 0x1F] & 1) ? 4 : 0; i < OBJECT_COUNT - 4 && !full; i++) {
        const uint8_t *o = &wram[OBJECTS + i * 32];
        if (!o[0] || o[0] & 0x80 || !(o[8] & 0x3F)) continue;
        int slot = o[20] & 0x10 ? 0 : n;
        owners[slot] = (owner_t){1, o[1], o[2] | o[3] << 8, o[4] | o[5] << 8, o[6] | o[7] << 8};
        full = slot && ++n == ENTRIES;
    }
    for (int i = 0; i < OBJECT_COUNT - 4; i++) {
        const uint8_t *o = &wram[OBJECTS + i * 32];
        int shown_before = was_shown[i], x = o[4] | o[5] << 8, y = o[6] | o[7] << 8;
        was_shown[i] = o[0] & 0x80 ? 0 : o[0];
        speed_x[i] = speed_y[i] = 0;
        if (o[0] != 0x80) left[i] = IN_GAME;
        else if (smooth && (shown_before == WALKS_OFF || left[i])) {
            /* It walks off two blocks at a time, and the game takes it away as
             * soon as the next place is outside: let it go on. */
            if (left[i] == 8) continue;
            speed_x[i] = o[12];
            speed_y[i] = o[13];
            add_outside(o, i, x + left[i] * 64 * speed_x[i], y + left[i] * 64 * speed_y[i], o[14] | o[15] << 8);
            left[i]++;
            continue;
        }
        if (smooth && i >= 4 && o[0] & 0x80 && o[0] & 0x3F && o[1] == ram[0x15]) add_sleeper(o, i);
    }
    if (smooth) add_areas_around();
}

/* they move with the ground */
static void move_outside(void) {
    int x = scroll_now_x(), y = ram[0xFC], frames = ram[0xE1] + 1;
    int dx = ((x - outside_x + 256) & 511) - 256, dy = (y - outside_y + 360) % 240 - 120;
    outside_x = x;
    outside_y = y;
    for (int k = 0; k < outside.count; k++) {
        sprite_t *s = &outside.s[k];
        int i = s->entry - ENTRIES;
        s->x += (i < OBJECT_COUNT ? speed_x[i] * frames : 0) - dx;
        s->y += (i < OBJECT_COUNT ? speed_y[i] * frames : 0) - dy;
    }
}

/* The list matching the game's sprite buffer, to follow a direct change of it. */
static list_t *latest(void) {
    list_t *l = &lists[!shown];
    if (!pending) {
        l->count = lists[shown].count;
        memcpy(l->s, lists[shown].s, l->count * sizeof l->s[0]);
        memcpy(l->window, lists[shown].window, sizeof l->window);
        pending = 1;
    }
    return l;
}

/* ---- hooks: everything the game does to its sprite buffer ---- */
/* (a trial run of decomp.c must not change the lists) */
void hook_sprites_moved(void) { if (!suspended) rebuild = 1; }
void hook_sprites_cleared(void) {
    if (suspended) return;
    list_t *l = latest();
    l->count = outside.count = 0;
    memset(l->window, 0, sizeof l->window);
    memset(owners, 0, sizeof owners);
    memset(was_shown, 0, sizeof was_shown);
    memset(left, IN_GAME, sizeof left);
}

/* a row of a window is drawn: tiles in its rectangle go away */
void hook_sprites_covered(void) {
    if (suspended) return;
    int left = ram[0x78], right = ram[0x79], top = ram[0x7C], bottom = ram[0x7D];
    list_t *l = latest();
    for (int i = 0; i < l->count; i++) {
        sprite_t *s = &l->s[i];
        if (s->y - 1 < bottom && s->y + 3 >= top && s->x < right && s->x + 4 >= left) s->covered = 1;
    }
    for (int column = left / 8; column < (right + 4) / 8 && column < 32; column++)
        if (top / 16 < WINDOW_ROWS) l->window[top / 16] |= 1u << column;
}

/* a row of the map is drawn again, $9B = its number from 1 on: no window there now */
void hook_map_row(void) {
    if (suspended) return;
    int row = ram[0x9B] - 1;
    if (row >= 0 && row < WINDOW_ROWS && (pending ? &lists[!shown] : &lists[shown])->window[row]) latest()->window[row] = 0;
}

/* a character turns while nothing moves; Y = its entry */
void hook_sprite_turned(void) {
    if (suspended) return;
    static sprite_t tiles[64];
    int entry = rY / 8, n = build_entry(tiles, 64, entry), k = 0;
    list_t *l = latest();
    for (int i = 0; i < l->count && k < n; i++) {
        if (l->s[i].entry != entry) continue;
        tiles[k].covered = l->s[i].covered;
        tiles[k].taken = l->s[i].taken;
        l->s[i] = tiles[k++];
    }
}

/* the pick-up entry (28) is taken away */
void hook_sprite_taken(void) {
    if (suspended) return;
    list_t *l = latest();
    for (int i = 0; i < l->count; i++)
        if (l->s[i].entry == 28) l->s[i].covered = l->s[i].taken = 1;
}

void wide_nmi_done(void) {
    if (!rebuild) return;
    rebuild = 0;
    pending = 1;
    list_t *l = &lists[!shown];
    l->count = 0;
    memset(l->window, 0, sizeof l->window);
    for (int e = 0; e < ENTRIES; e++) l->count += build_entry(l->s + l->count, MAX_SPRITES - l->count, e);
    move_outside();
    for (int i = 0; i < outside.count && l->count < MAX_SPRITES; i++) l->s[l->count++] = outside.s[i];
}

void wide_oam_dma(void) {
    if (pending) {
        shown = !shown;
        if (lists[shown].count) entering = 0;
    }
    pending = 0;
}

/* ---- checks ---- */
/* --sprite-log: one line per frame with the characters in the picture:
 * frame, world position, area, 1 if not black, then entry:owner:area:x:y:bottom:pixels */
FILE *wide_sprite_log;
static int drawn[ENTRIES + OBJECT_COUNT + NEIGHBOURS];           /* pixels per list entry */

static void log_sprites(int wx, int wy, int lit) {
    const list_t *l = &lists[shown];
    fprintf(wide_sprite_log, "%ld %d %d %02X %d", frame_no, wx, wy, ram[0x15], lit);
    for (int e = 0; e < ENTRIES + OBJECT_COUNT + NEIGHBOURS; e++) {
        int x = 9999, y = 9999, bottom = -9999;
        const sprite_t *first = NULL;
        for (int i = 0; i < l->count; i++) {
            const sprite_t *s = &l->s[i];
            if (s->entry != e) continue;
            if (!first) first = s;
            if (s->x < x) x = s->x;
            if (s->y < y) y = s->y;
            if (s->y + 8 > bottom) bottom = s->y + 8;
        }
        if (first && drawn[e])
            fprintf(wide_sprite_log, " %d:%04X:%02X:%d:%d:%d:%d", e, first->owner, first->area, x, y, bottom, drawn[e]);
    }
    fputc('\n', wide_sprite_log);
}

static int same_sprite(const sprite_t *s, const uint8_t *o) {
    return !s->covered && s->x == o[3] && s->y == o[0] + 1 && s->tile == o[1] && s->attr == o[2];
}

/* The game writes its cursors straight into the first two sprites. */
#define CURSORS 2
static int is_cursor(const uint8_t *oam, int i) {
    const list_t *l = &lists[shown];
    if (i >= CURSORS || oam[i * 4] >= NES_H - 1) return 0;
    for (int k = 0; k < l->count; k++)
        if (same_sprite(&l->s[k], oam + i * 4)) return 0;
    return 1;
}

/* --wide-check: the list and the real sprite memory must agree in the centre */
static void check_sprites(const uint8_t *oam) {
    const list_t *l = &lists[shown];
    static uint8_t used[MAX_SPRITES];
    memset(used, 0, sizeof used);
    int missing = 0, extra = 0, n = 0;
    char where[64] = "";
    for (int i = 0; i < 64; i++) {
        const uint8_t *o = oam + i * 4;
        if (o[0] >= NES_H - 1) { n += o[0] < 0xF0; continue; }
        n++;
        if (is_cursor(oam, i)) continue;
        int k = 0;
        while (k < l->count && (used[k] || !same_sprite(&l->s[k], o))) k++;
        if (k < l->count) used[k] = 1;
        else if (!missing++) snprintf(where, sizeof where, "missing %d,%d", o[3], o[0] + 1);
    }
    for (int k = 0; k < l->count && n < 64; k++) {
        const sprite_t *s = &l->s[k];
        if (used[k] || s->covered || s->entry >= ENTRIES || s->x < 0 || s->x > 255 || s->y < 1 || s->y >= NES_H) continue;
        if (!extra++) snprintf(where + strlen(where), 30, " extra %d,%d", s->x, s->y);
    }
    if (missing || extra) fprintf(stderr, "sprite-check frame %ld: %d missing, %d extra: %s\n", frame_no, missing, extra, where);
}

/* Each area has its own pictures of characters, and the game loads those of the
 * area where the leader is. -> bank for characters of another one, 0 = as loaded */
#define AREA_SPRITES 0xD634
static uint8_t picture_bank(const sprite_t *s) {
    if (s->bank || !s->owner || s->area >= 64 || s->area == ram[CURRENT_AREA]) return s->bank;
    return sprite_rd(AREA_SPRITES + s->area);
}

/* bg = background as palette indexes, for sprites that go behind it */
static void draw_sprites(const uint8_t *bg, int margin, uint8_t ctrl, const uint8_t *oam, const uint32_t *colors) {
    static uint8_t taken[WIDE_MAX * NES_H];
    memset(taken, 0, sizeof taken);
    memset(drawn, 0, sizeof drawn);
    int height = (ctrl & 0x20) ? 16 : 8;
    const list_t *l = &lists[shown];
    for (int i = -CURSORS; i < l->count; i++) {
        sprite_t cursor;
        const sprite_t *s = &l->s[i < 0 ? 0 : i];
        if (i < 0) {
            const uint8_t *o = oam + (i + CURSORS) * 4;
            if (!is_cursor(oam, i + CURSORS)) continue;
            cursor = (sprite_t){.x = o[3], .y = o[0] + 1, .tile = o[1], .attr = o[2]};
            s = &cursor;
        }
        if ((smooth ? s->taken : s->covered) || s->x + margin <= -8 || s->x >= NES_W + margin) continue;
        uint8_t bank = picture_bank(s);
        for (int row = 0; row < height; row++) {
            int y = s->y + row;
            if (y < 0 || y >= NES_H) continue;
            int r = (s->attr & 0x80) ? height - 1 - row : row;
            uint16_t a = height == 16 ? (s->tile & 1) << 12 | (s->tile & 0xFE) << 4 | (r & 8) << 1 | (r & 7)
                                      : (ctrl & 8) << 9 | s->tile << 4 | r;
            const uint8_t *chr = chr_ptr[a >> 10];
            if (bank && a >> 10 >= 6) chr = chr_rom + ((bank & 0xFE) | (a >> 10 & 1)) * 0x400;
            uint8_t lo = chr[a & 0x3FF], hi = chr[(a & 0x3FF) + 8];
            for (int b = 0; b < 8; b++) {
                int x = s->x + b;
                if (x < -margin || x >= NES_W + margin) continue;
                if (s->filler && (x < 0 || x >= NES_W)) continue;
                if (smooth && i >= 0 && x >= 0 && x < NES_W && l->window[y / 16] >> (x / 8) & 1) continue;
                int bit = (s->attr & 0x40) ? b : 7 - b;
                int p = (lo >> bit & 1) | (hi >> bit & 1) << 1;
                size_t at = (size_t)y * wide_width + x + margin;
                if (!p || taken[at]) continue;
                taken[at] = 1;
                if ((s->attr & 0x20) && bg[at]) continue;
                uint32_t color = colors[16 + (s->attr & 3) * 4 + p];
                if (color != wide_fb[at]) drawn[s->entry]++;    /* not while faded to black */
                wide_fb[at] = color;
            }
        }
    }
}

/* ---- battle transition ---- */
/* The game blacks out 8x8 cells in 135 steps, from the centre outwards and from
 * the corners inwards, meeting about 11 cells from the centre. */
#define IRIS_STEP 0x60
static int iris = -1;           /* steps done, -1 = no transition */

void hook_iris(void) {
    if (wide_width == NES_W && !smooth) return;
    iris = 0;
    ram[IRIS_STEP] = 0;         /* the game is about to do this too */
}

static void draw_iris(uint8_t *bg, int margin, int hidden) {
    if (ram[IRIS_STEP] > iris) iris = ram[IRIS_STEP];
    /* outside the original picture only the outer edge is seen; it has to arrive
     * when the middle of the picture's edge goes black (step 50) */
    float corner = hypotf(16 + margin / 8.0f, 15), done = iris / 50.0f;
    float radius = done >= 1 ? 0 : corner + (16 - corner) * done;
    for (int y = 0; y < NES_H; y++)
        for (int x = 0; x < margin + hidden; x++) {
            float dx = (x + margin % 8) / 8 - (margin + 7) / 8 - 16 + 0.5f, dy = y / 8 - 15 + 0.5f;
            if (dx * dx + dy * dy < radius * radius) continue;
            bg[y * wide_width + x] = 0;
            if (x < margin) bg[y * wide_width + wide_width - 1 - x] = 0;
        }
}

/* ---- composition ---- */
static int map_live;             /* the name tables show the map around the camera */

void hook_map_drawn(void) {
    map_live = 1;
    if (smooth && !suspended && !latest()->count) entering = ENTER_FRAMES;
}
void hook_scene_drawn(void) { map_live = 0; }

size_t wide_state(uint8_t *buf, int save) {
    size_t o = 0;
    STATE_FIELD(buf, o, save, map_live);
    if (!save) memset(owners, 0, sizeof owners), outside.count = 0;     /* until the next step */
    return o;
}

size_t wide_trial_state(uint8_t *buf, int save) {
    size_t o = 0;                       /* (the lists: the hooks do nothing in a trial run) */
    STATE_FIELD(buf, o, save, map_live);
    STATE_FIELD(buf, o, save, owner_block);
    STATE_FIELD(buf, o, save, entering);
    STATE_FIELD(buf, o, save, iris);
    return o;
}

/* ...and its two tilesets are what the background uses: menus and battles
 * switch them. */
static int map_on_screen(const ppu_frame_t *f) {
    return map_live && (f->mask & 0x08) && !(f->ctrl & 0x10) && ram[TILESET1] < 32 && ram[TILESET2] < 32 &&
           chr_ptr[0] == chr_rom + ram[TILESET1] * 0x400 && chr_ptr[1] == chr_rom + ram[TILESET2] * 0x400;
}

/* The scroll most lines share. The first lines can still have the previous
 * frame's, when the game's NMI handler runs into the visible picture. */
static int main_scroll(const ppu_frame_t *f, int *sx, int *sy) {
    int n = 0, count = 0;
    for (int y = 0; y < NES_H; y++) {
        if (n == 0) { *sx = f->line_x[y]; *sy = f->line_y[y]; }
        n += f->line_x[y] == *sx && f->line_y[y] == *sy ? 1 : -1;
    }
    for (int y = 0; y < NES_H; y++) count += f->line_x[y] == *sx && f->line_y[y] == *sy;
    return count;
}

/* When much is sent to the PPU at once, as in the wipe before a battle, the NMI
 * handler sets the scroll too late: the first line shows some other row, a
 * different one in each frame. A TV hid that; smooth mode draws it again. */
#define LATE_LINES 8
static uint8_t late[LATE_LINES][NES_W];
static int repair_late_lines(const ppu_frame_t *f, int sx, int sy) {
    int n = 0;
    if (!smooth || !(f->mask & 0x08)) return 0;
    while (n < LATE_LINES && (f->line_x[n] != sx || f->line_y[n] != sy)) n++;
    if (n == LATE_LINES) return 0;      /* another part of the picture, not a late start */
    for (int y = 0; y < n; y++) ppu_background(sx, (sy + y) % 480, late[y]);
    return n;
}

/* the same for a fixed picture, which is already in wide_fb */
static void show_late_lines(const ppu_frame_t *f, int margin) {
    int sx, sy;
    main_scroll(f, &sx, &sy);
    int n = repair_late_lines(f, sx, sy);
    uint32_t colors[32];
    ppu_colors(colors);
    for (int y = 0; y < n; y++)
        for (int x = margin || f->mask & 2 ? 0 : 8; x < NES_W; x++) wide_fb[y * wide_width + margin + x] = colors[late[y][x]];
}

/* World pixel at the top left corner, from the scroll the PPU really used:
 * while walking it lags behind the camera, which jumps a whole block. */
static void world_position(int sx, int sy, int *wx, int *wy) {
    static int last_x, last_y, last_sx, last_sy, corrected;
    int cx = (ram16(CAMERA_X) & 0xFFC0) / 4, cy = (ram16(CAMERA_Y) & 0xFFC0) / 4;
    int x = cx + ((sx - cx + 256) & 511) - 256;
    int y = cy + (sy - ram[CAMERA_NT_Y] + 360) % 240 - 120;
    /* the frame may end while the game is between updating CAMERA_Y and
     * CAMERA_NT_Y: y is then off by exactly one block */
    int expect = last_y + (sy - last_sy + 360) % 240 - 120;
    if (last_x + ((sx - last_sx + 256) & 511) - 256 == x
        && (y - expect == 16 || expect - y == 16) && corrected < 2) {
        y = expect;
        corrected++;
    } else corrected = 0;
    last_x = x; last_y = y;
    last_sx = sx; last_sy = sy;
    *wx = x;
    *wy = y;
}

/* The final battle's landscape: the ground is a pattern that repeats every 256
 * pixels, the horizon above it runs on flat. A raster split takes the ground
 * from the lower half of the name tables. Everything is scrolled by -4, so the
 * 4 leftmost pixels belong to another picture (the game blanks them). */
#define LANDSCAPE_CHR 80
#define LANDSCAPE_X 4
static void extend_landscape(const ppu_frame_t *f, int margin) {
    uint32_t colors[32];
    ppu_colors(colors);
    for (int y = 0; y < NES_H; y++) {
        uint32_t *line = wide_fb + y * wide_width;
        const uint8_t *b = f->bg + y * NES_W;
        int ground = f->line_y[y] >= NES_H;
        for (int i = 0; i < wide_width; i++) {
            int x = i - margin;
            if (x >= 8 && x < NES_W) continue;
            if (ground) x = ((x - LANDSCAPE_X) & 255) + LANDSCAPE_X;
            else x = x < LANDSCAPE_X ? LANDSCAPE_X : x >= NES_W ? NES_W - 1 : x;
            line[i] = colors[x < NES_W ? b[x] : f->beyond[y][x - NES_W]];
        }
    }
    /* The split starts one line late and the ground ends two lines early; a TV
     * hid the garbage there. */
    if (!smooth) return;
    size_t size = wide_width * sizeof wide_fb[0];
    memcpy(wide_fb, wide_fb + wide_width, size);
    for (int y = NES_H - 2; y < NES_H; y++)
        memcpy(wide_fb + y * wide_width, wide_fb + (NES_H - 3) * wide_width, size);
}

/* The town map is drawn on squared paper, which repeats every 16 pixels: more of
 * it at both sides, from a place without a drawing. The last lines are the top of
 * the picture again, where one line of the paper is missing. */
#define TOWN_MAP_CHR 88
#define SQUARE 16
#define TOP_AGAIN 8
static void extend_town_map(const ppu_frame_t *f, int margin) {
    uint32_t colors[32];
    ppu_colors(colors);
    for (int y = 0; y < NES_H; y++) {
        uint32_t *line = wide_fb + y * wide_width;
        const uint8_t *paper = f->bg + (y < NES_H - TOP_AGAIN ? y % SQUARE : y) * NES_W + SQUARE;
        for (int x = -margin; x < 0; x++) line[margin + x] = colors[paper[x & (SQUARE - 1)]];
        for (int x = NES_W; x < NES_W + margin; x++) line[margin + x] = colors[paper[x & (SQUARE - 1)]];
    }
}

/* The game blanks the 8 leftmost pixels, but its fixed pictures go on below:
 * without this a line that starts at the edge would begin with a gap. */
static void uncover_edge(const ppu_frame_t *f, int margin) {
    if (!(f->mask & 0x08) || f->mask & 2) return;
    uint32_t colors[32];
    ppu_colors(colors);
    for (int y = 0; y < NES_H; y++)
        for (int x = 0; x < 8; x++) wide_fb[y * wide_width + margin + x] = colors[f->bg[y * NES_W + x]];
}

/* Continue a fixed picture sideways: repeat each line's edge pixel, or what is
 * behind it if a sprite is there. */
static void extend_edges(const ppu_frame_t *f, int margin) {
    uint8_t covered[2][NES_H] = {{0}};
    int height = (f->ctrl & 0x20) ? 16 : 8;
    for (const uint8_t *o = f->oam; o < f->oam + 256; o += 4)
        for (int y = o[0] + 1; y <= o[0] + height && y < NES_H; y++) {
            if (o[3] == 0) covered[0][y] = 1;
            if (o[3] >= NES_W - 8) covered[1][y] = 1;
        }
    uint32_t colors[32];
    ppu_colors(colors);
    for (int y = 0; y < NES_H; y++) {
        uint32_t *line = wide_fb + y * wide_width;
        const uint8_t *bg = f->bg + y * NES_W;
        uint32_t left = covered[0][y] ? colors[bg[0]] : line[margin];
        uint32_t right = covered[1][y] ? colors[bg[NES_W - 1]] : line[margin + NES_W - 1];
        for (int x = 0; x < margin; x++) {
            line[x] = left;
            line[margin + NES_W + x] = right;
        }
    }
}

/* The NES has room for exactly one height of landscape, and the game loads the
 * next row only when the picture has moved by half a block: until then up to 8
 * lines at the edge show what has just left at the other one. Those lines come
 * from the map instead. Windows never reach the outermost ones; while one is
 * open nothing moves, and the game draws the others in time. */
#define WINDOW_LINES 0xEC       /* lines until the first raster interrupt, 0 = no window */
static int line_from_map(int y) {
    if (iris >= 0) return 0;
    if (ram[WINDOW_LINES]) return y < 2 || y == NES_H - 1;
    return y < 16 || y >= NES_H - 16;
}

/* Two rows of blocks share the bytes with their palettes: when a window closes,
 * the row above the one drawn again gets the colours of the map a frame early.
 * Windows always have palette 3. */
static void keep_window_colors(uint8_t *bg, int margin) {
    const list_t *l = &lists[shown];
    for (int y = 0; y < NES_H; y++) {
        if (!l->window[y / 16] || line_from_map(y)) continue;
        uint8_t *line = bg + y * wide_width + margin;
        for (int x = 0; x < NES_W; x++)
            if (l->window[y / 16] >> (x / 8) & 1 && line[x]) line[x] |= 3 << 2;
    }
}

void wide_compose(int check) {
    static uint8_t bg[WIDE_MAX * NES_H];
    const ppu_frame_t *f = ppu_frame();
    int margin = (wide_width - NES_W) / 2;
    wide_on_map = map_on_screen(f);
    if (!wide_on_map) {
        iris = -1;
        for (int y = 0; y < NES_H; y++)
            memcpy(wide_fb + y * wide_width + margin, framebuffer + y * NES_W, NES_W * 4);
        if (chr_ptr[0] == chr_rom + LANDSCAPE_CHR * 0x400 && f->line_y[200] >= NES_H) extend_landscape(f, margin);
        else if (!margin) show_late_lines(f, 0);
        else {
            uncover_edge(f, margin);
            show_late_lines(f, margin);
            if (chr_ptr[0] == chr_rom + TOWN_MAP_CHR * 0x400) extend_town_map(f, margin);
            else extend_edges(f, margin);
            if (ram[SOUND_BANK] == 27 && ram[WALKERS] && f->mask & 0x10) {      /* beyond the old edges too */
                uint32_t colors[32];
                ppu_colors(colors);
                memset(bg, 0, sizeof bg);
                for (int y = 0; y < NES_H; y++) memcpy(bg + y * wide_width + margin, f->bg + y * NES_W, NES_W);
                draw_sprites(bg, margin, f->ctrl, f->oam, colors);
            }
        }
        return;
    }

    int wx, wy, sx, sy;
    int lines = main_scroll(f, &sx, &sy);
    world_position(sx, sy, &wx, &wy);
    draw_map(bg, wide_width, -margin, NES_W + margin, wx, wy);
    uint32_t colors[32];
    ppu_colors(colors);
    if (check && iris < 0) {
        int bad = 0, seen = 0, y0 = NES_H, y1 = -1, xa = NES_W, xb = -1;
        for (int y = 0; y < NES_H; y++)
            for (int x = (f->mask & 2) ? 0 : 8; x < NES_W; x++) {
                if (colors[bg[y * wide_width + x + margin]] == colors[f->bg[y * NES_W + x]]) continue;
                bad++;
                seen += !line_from_map(y);
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
                if (x < xa) xa = x;
                if (x > xb) xb = x;
            }
        wide_checked++;
        wide_mismatched += bad != 0;
        fprintf(stderr, "wide-check frame %ld: %d differ, world %d,%d lines %d-%d cols %d-%d scroll %d,%d x%d cam %04X,%04X window %d shown %d\n",
                frame_no, bad, wx, wy, y0, y1, xa, xb, sx, sy, lines, ram16(CAMERA_X), ram16(CAMERA_Y),
                ram[WINDOW_LINES] != 0, seen);
    }
    if (check) check_sprites(f->oam);

    /* The centre comes from the real picture, which may show windows. The 8
     * leftmost pixels are blanked by the game. */
    int hidden = (f->mask & 2) ? 0 : 8, repaired = repair_late_lines(f, sx, sy);
    for (int y = 0; y < NES_H; y++) {
        if (line_from_map(y)) continue;
        const uint8_t *line = y < repaired ? late[y] : f->bg + y * NES_W;
        memcpy(bg + y * wide_width + margin + hidden, line + hidden, NES_W - hidden);
    }
    if (smooth) keep_window_colors(bg, margin);
    if (iris >= 0) draw_iris(bg, margin, hidden);
    int lit = 0;
    for (int i = 0; i < wide_width * NES_H && !lit; i++) lit = (colors[bg[i]] & 0xFFFFFF) != 0;
    if (entering) {
        entering -= lit;        /* the wait starts when there is something to see */
        if (wide_sprite_log) log_sprites(wx, wy, 0);
        memset(wide_fb, 0, (size_t)wide_width * NES_H * sizeof wide_fb[0]);
        return;
    }
    for (int i = 0; i < wide_width * NES_H; i++) wide_fb[i] = colors[bg[i]];
    if (f->mask & 0x10 && !wide_no_sprites) draw_sprites(bg, margin, f->ctrl, f->oam, colors);
    if (wide_sprite_log) log_sprites(wx, wy, lit);
}
