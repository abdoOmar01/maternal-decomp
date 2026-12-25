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
    uint8_t filler;             /* its object is in a sector that is not shown */
    uint8_t area;               /* of its object */
    uint16_t owner;             /* ROM address of its object, 0 = none */
} sprite_t;
#define MAX_SPRITES 1024
typedef struct { int count; sprite_t s[MAX_SPRITES]; } list_t;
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

/* object a list entry belongs to; one that was just switched off still counts */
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

/* tiles of one entry of the list at $0300 -> number added at s */
static int build_entry(sprite_t *s, int room, int entry) {
    const uint8_t *m = &ram[0x300 + entry * 8];
    int count = m[0] & 0x3F;
    if (!count) return 0;
    if (count > room) count = room;
    /* positions have 9 bits: the object tells the far left from the far right */
    int walkers = ram[SOUND_BANK] == 27 ? ram[WALKERS] : 0;
    const uint8_t *o = walkers ? NULL : entry_owner(entry);
    int near = walkers == 1 ? 0 : walkers == 2 ? 256 : 128, x = m[2] | (m[0] & 0x80) << 1, y = m[3] - ((m[1] & 0x80) << 1);
    sprite_t t = {.entry = entry};
    if (o) {
        chunk_t c;
        load_chunk(&c, o[5], o[7]);
        near = (int16_t)((o[4] | o[5] << 8) - ram16(CAMERA_X) - 0x60) / 4;
        t.owner = o[2] | o[3] << 8;
        t.area = o[1];
        t.filler = !c.visible;
    }
    x = near + ((x - near + 256) & 511) - 256;
    uint16_t def = m[6] | m[7] << 8;
    uint16_t p = sprite_rd(def) | sprite_rd(def + 1) << 8;
    uint8_t base = sprite_rd(def + 2), palettes = sprite_rd(def + 3);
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

/* The list matching the game's sprite buffer, to follow a direct change of it. */
static list_t *latest(void) {
    list_t *l = &lists[!shown];
    if (!pending) {
        l->count = lists[shown].count;
        memcpy(l->s, lists[shown].s, l->count * sizeof l->s[0]);
        pending = 1;
    }
    return l;
}

/* ---- hooks: everything the game does to its sprite buffer ---- */
/* (a trial run of decomp.c must not change the lists) */
void hook_sprites_moved(void) { if (!suspended) rebuild = 1; }
void hook_sprites_cleared(void) { if (!suspended) latest()->count = 0; }

/* a window opens: tiles in its rectangle go away */
void hook_sprites_covered(void) {
    if (suspended) return;
    int left = ram[0x78], right = ram[0x79], top = ram[0x7C], bottom = ram[0x7D];
    list_t *l = latest();
    for (int i = 0; i < l->count; i++) {
        sprite_t *s = &l->s[i];
        if (s->y - 1 < bottom && s->y + 3 >= top && s->x < right && s->x + 4 >= left) s->covered = 1;
    }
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
        l->s[i] = tiles[k++];
    }
}

/* the pick-up entry (28) is taken away */
void hook_sprite_taken(void) {
    if (suspended) return;
    list_t *l = latest();
    for (int i = 0; i < l->count; i++)
        if (l->s[i].entry == 28) l->s[i].covered = 1;
}

void wide_nmi_done(void) {
    if (!rebuild) return;
    rebuild = 0;
    pending = 1;
    list_t *l = &lists[!shown];
    l->count = 0;
    for (int e = 0; e < 32; e++) l->count += build_entry(l->s + l->count, MAX_SPRITES - l->count, e);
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
 * frame, world position, area, 1 if not black, then entry:owner:area:x:y:tiles:pixels */
FILE *wide_sprite_log;
static int drawn[32];           /* pixels per list entry */

static void log_sprites(int wx, int wy, int lit) {
    const list_t *l = &lists[shown];
    fprintf(wide_sprite_log, "%ld %d %d %02X %d", frame_no, wx, wy, ram[0x15], lit);
    for (int e = 0; e < 32; e++) {
        int tiles = 0, x = 9999, y = 9999;
        const sprite_t *first = NULL;
        for (int i = 0; i < l->count; i++) {
            const sprite_t *s = &l->s[i];
            if (s->entry != e) continue;
            if (!first) first = s;
            tiles++;
            if (s->x < x) x = s->x;
            if (s->y < y) y = s->y;
        }
        if (first && drawn[e])
            fprintf(wide_sprite_log, " %d:%04X:%02X:%d:%d:%d:%d", e, first->owner, first->area, x, y, tiles, drawn[e]);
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
        if (used[k] || s->covered || s->x < 0 || s->x > 255 || s->y < 1 || s->y >= NES_H) continue;
        if (!extra++) snprintf(where + strlen(where), 30, " extra %d,%d", s->x, s->y);
    }
    if (missing || extra) fprintf(stderr, "sprite-check frame %ld: %d missing, %d extra: %s\n", frame_no, missing, extra, where);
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
        if (s->covered || s->x + margin <= -8 || s->x >= NES_W + margin) continue;
        for (int row = 0; row < height; row++) {
            int y = s->y + row;
            if (y < 0 || y >= NES_H) continue;
            int r = (s->attr & 0x80) ? height - 1 - row : row;
            uint16_t a = height == 16 ? (s->tile & 1) << 12 | (s->tile & 0xFE) << 4 | (r & 8) << 1 | (r & 7)
                                      : (ctrl & 8) << 9 | s->tile << 4 | r;
            uint8_t lo = chr_ptr[a >> 10][a & 0x3FF], hi = chr_ptr[a >> 10][(a & 0x3FF) + 8];
            for (int b = 0; b < 8; b++) {
                int x = s->x + b;
                if (x < -margin || x >= NES_W + margin) continue;
                if (s->filler && (x < 0 || x >= NES_W)) continue;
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
    if (wide_width == NES_W) return;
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
    return o;
}

size_t wide_trial_state(uint8_t *buf, int save) {
    size_t o = wide_state(buf, save);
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
        else if (margin) {
            uncover_edge(f, margin);
            extend_edges(f, margin);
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
        int bad = 0, y0 = NES_H, y1 = -1, xa = NES_W, xb = -1;
        for (int y = 0; y < NES_H; y++)
            for (int x = (f->mask & 2) ? 0 : 8; x < NES_W; x++) {
                if (colors[bg[y * wide_width + x + margin]] == colors[f->bg[y * NES_W + x]]) continue;
                bad++;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
                if (x < xa) xa = x;
                if (x > xb) xb = x;
            }
        wide_checked++;
        wide_mismatched += bad != 0;
        fprintf(stderr, "wide-check frame %ld: %d differ, world %d,%d lines %d-%d cols %d-%d scroll %d,%d x%d cam %04X,%04X\n",
                frame_no, bad, wx, wy, y0, y1, xa, xb, sx, sy, lines, ram16(CAMERA_X), ram16(CAMERA_Y));
    }
    if (check) check_sprites(f->oam);

    /* The centre comes from the real picture, which may show windows. The first
     * and last lines are drawn late by the original while it scrolls, so they
     * come from the map; windows never reach them. The 8 leftmost pixels are
     * blanked by the game. */
    int hidden = (f->mask & 2) ? 0 : 8;
    for (int y = 0; y < NES_H; y++) {
        if ((y < 2 || y == NES_H - 1) && iris < 0) continue;
        memcpy(bg + y * wide_width + margin + hidden, f->bg + y * NES_W + hidden, NES_W - hidden);
    }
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
    if (f->mask & 0x10) draw_sprites(bg, margin, f->ctrl, f->oam, colors);
    if (wide_sprite_log) log_sprites(wx, wy, lit);
}
