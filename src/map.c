/* The map: which blocks are where, and keeping the picture filled while it moves.
 *
 * The world is 256x256 chunks of 4x4 blocks of 16x16 pixels. Positions are in
 * quarter pixels, so the high byte is the chunk number and a block is $40.
 * 32x16 blocks around the camera are kept in work RAM, for drawing and for
 * collision. A new row or column is loaded, then drawn, with every step. */
#include "wide.h"
#include "game.h"
#include "funcs.h"

#define BLOCK 0x40
#define ROWS_SHOWN 15

/* ---- data in ROM ---- */
#define AREA_SPRITES 0xD634     /* CHR bank with the characters of each area, 0 = keep */
#define SPRITE_PALETTES 0xCF9C
#define PALETTES 0x9000         /* bank 20: 16 colours for each palette number */

/* ---- block buffer ---- */
int cell_at(u16 x, u16 y) {
    return (x >> 2 & 0x100) | (y >> 2 & 0xF0) | (x >> 6 & 0x0F);
}

/* the cell a few blocks further; the buffer wraps around on all sides */
int cell_next_to(int cell, int dx, int dy) {
    int column = (cell >> 4 & 0x10) | (cell & 0x0F);
    column += dx;
    return (column & 0x10) << 4 | ((cell + dy * 16) & 0xF0) | (column & 0x0F);
}

/* bank 25 fills cells itself and needs the three addresses */
ENTRY(f_30_D55D, .scratch = {0}) {
    int cell = cell_at(ram[0xAA] | ram[0xAB] << 8, ram[0xAC] | ram[0xAD] << 8);
    ram[0xA1] = cell;
    for (int i = 0; i < 3; i++) {
        ram[0xA2 + 2 * i] = 0;
        ram[0xA3 + 2 * i] = 0x60 + 2 * i + (cell >> 8);
    }
}

/* Chunk numbers and palette colours with b7 set are looked up in RAM, so that
 * events can change them. */
u8 event_value(u8 n) { return wram[0x1400 + (n & 0x3F)]; }

ENTRY(f_30_E0F2, .keeps = A | Y | CARRY | ZERO | NEGATIVE) {
    rA = event_value(rA);
    NZ(rA);
}

/* A sector is 4x4 chunks: palette, area, two tilesets (b0-5 each).
 * Maps its bank at $A000. */
static u16 find_sector(u16 x, u16 y) {
    select_bank(PRG_A000, (y >> 12 & 0x0E) | 1);
    return 0xB800 | (y >> 10 & 7) << 8 | (x >> 8 & 0xFC);
}

static u8 sector_byte(u16 sector, int i) { return rd(sector + i) & 0x3F; }

/* Tilesets 1 and 2 lie in the banks at $8000 and $A000. */
static void map_tilesets(void) {
    select_bank(PRG_8000, tileset1 >> 1 | 1);
    select_bank(PRG_A000, tileset2 >> 1 | 1);
}

/* -> address of the 4x4 blocks of the chunk at x, y; *flip is added to them */
static u16 find_chunk(u16 x, u16 y, u8 *flip) {
    u8 chunk = filler_chunk;
    if (sector_byte(find_sector(x, y), 0) == sector_palette) {
        select_bank(PRG_8000, y >> 12 & 0x0E);
        chunk = rd(0x8000 | (y >> 8 & 0x1F) << 8 | x >> 8);
        if (chunk & 0x80) chunk = event_value(chunk);
    }
    map_tilesets();
    int second = chunk >> 6 & 1;
    *flip = second << 7;
    return 0x8000 + second * 0x2000 + ((second ? tileset2_row : tileset1_row) << 10 | (chunk & 0x3F) << 4);
}

static void load_blocks(u16 x, u16 y, int dx, int dy, int count) {
    u16 blocks = 0;
    u8 flip = 0;
    int chunk = -1;
    unlock_save_ram();
    for (; count; count--, x += dx, y += dy) {
        if (chunk != (y >> 8 << 8 | x >> 8)) {
            chunk = y >> 8 << 8 | x >> 8;
            blocks = find_chunk(x, y, &flip);
        }
        int cell = cell_at(x, y), i = (y >> 4 & 0x0C) | (x >> 6 & 3);
        block_map[cell] = rd(blocks + i) ^ flip;
        block_palette[cell] = (rd(blocks + 0x1000 + i) >> 6) * 0x55;
        occupancy[cell] = 0;
    }
    lock_save_ram();
}

/* ---- camera ---- */
const Direction *direction(u8 d) {
    return (const Direction *)rom_address(0xEBED + (u8)(d << 3));
}

static void find_scroll(void) {
    map_name_table = camera_x >> 10 & 1;
    map_scroll_x = camera_x >> 2 & 0xF0;
}

/* one block in the direction of camera_dir */
void step_camera(void) {
    if (camera_dir & 0x80) return;
    const Direction *d = direction(camera_dir);
    camera_x += d->x;
    camera_y += d->y;
    if (d->step_y) map_scroll_y = (map_scroll_y + 240 + d->step_y * 16) % 240;
    find_scroll();
}

ENTRY(f_30_D05E, .scratch = {0}) { step_camera(); }

/* The tilesets of the sector where the leader is; animations and vehicles
 * change the character graphics. */
static void load_tilesets(void) {
    u16 sector = find_sector(camera_x + 0x200, camera_y + 0x1C0);
    if (sector_byte(sector, 0) != sector_palette) {
        tileset2 = filler_tileset;
        select_bank(3, tileset2);
        tileset2_row = tileset2 & 3;
        return;
    }
    if (ride & 0x80) ride &= 0x7F;
    else if (ride) select_bank(1, ride);
    else {
        current_area = sector_byte(sector, 1);
        u8 sprites_bank = rd(AREA_SPRITES + current_area);
        if (sprites_bank) select_bank(1, sprites_bank);
    }
    tileset1 = sector_byte(sector, 2);
    select_bank(2, tileset1);
    tileset1_row = tileset1 & 3;
    tileset2 = sector_byte(sector, 3);
    select_bank(3, tileset2);
    tileset2_row = tileset2 & 3;
}

/* the row or column that comes into view; even direction */
static void load_edge(int dir) {
    static const struct { short x, y, dx, dy, count; } edges[4] = {
        {-BLOCK, 0, BLOCK, 0, 19}, {17 * BLOCK, 0, 0, BLOCK, 16},
        {-BLOCK, ROWS_SHOWN * BLOCK, BLOCK, 0, 19}, {-BLOCK, 0, 0, BLOCK, 16},
    };
    __typeof__(edges[0]) *e = &edges[dir >> 1 & 3];
    load_blocks((camera_x & ~0x3F) + e->x, (camera_y & ~0x3F) + e->y, e->dx, e->dy, e->count);
}

void load_edges(void) {
    load_tilesets();
    if (camera_dir & 0x80) return;
    load_edge(camera_dir);
    if (camera_dir & 1) load_edge(camera_dir + 1);
}

ENTRY(f_30_D0B1, .scratch = {MAP_TEMPS}) { load_edges(); }

/* ---- drawing ---- */
static u16 name_table_address(u16 x, int line) {
    return 0x2000 | (x >> 10 & 1) << 10 | (line & 0xF0) << 2 | (x >> 5 & 0x1E);
}

static u16 attribute_address(u16 name_address, int line) {
    return (name_address & 0x2400) | 0x03C0 | (line >> 2 & 0x38) | (name_address >> 2 & 7);
}

/* 4 tiles of a block: b7 = tileset 2 */
static void block_tiles(u8 block, u8 tiles[4]) {
    int second = block >> 7;
    u16 a = 0x9000 + second * 0x2000 + ((second ? tileset2_row : tileset1_row) << 9 | (block & 0x7F) << 2);
    for (int i = 0; i < 4; i++) tiles[i] = (rd(a + i) & 0x3F) | second << 6;
}

/* One attribute byte covers 2x2 blocks; its lower ones are `below` cells on. */
static void queue_attribute(u8 *q, u16 address, int page, u8 cell, u8 below) {
    const u8 *top = &block_palette[page | cell], *low = &block_palette[page | (u8)(cell + below)];
    q[0] = address >> 8;
    q[1] = address;
    q[2] = (top[0] & 0x03) | (top[1] & 0x0C) | (low[0] & 0x30) | (low[1] & 0xC0);
}

/* The name table has 30 lines of tiles and the buffer 16 rows of blocks, so
 * pairs of rows with one attribute byte start in even or odd buffer rows. */
static u8 attribute_cell(int cell, int line) {
    if (((line ^ cell) & 0x10) == 0) return cell & 0xEE;
    return ((cell - 0x10) | 0x10) & 0xFE;
}

static u8 *queue_strip(u8 *q, u8 command, int count, u16 address) {
    q[0] = command;
    q[1] = count;
    q[2] = address >> 8;
    q[3] = address;
    return q + 4;
}

/* 17 blocks from x, y on, at this line of the name table. `below`: see
 * queue_attribute; $F0 = the row is the lower one. -> end of the queue */
static u8 queue_row(u16 x, u16 y, int line, u8 below) {
    map_tilesets();
    int cell = cell_at(x, y);
    u16 address = name_table_address(x, line), attribute = attribute_address(address, line);
    u8 *upper = vram_queue, *lower = vram_queue + 42, tiles[4];
    int page = cell & 0x100;
    u8 pair = attribute_cell(cell, line);

    for (int left = 17; left;) {
        int count = 16 - (cell & 0x0F);         /* to the end of this name table */
        if (count > left) count = left;
        upper = queue_strip(upper, VRAM_ROW, count * 2, address);
        lower = queue_strip(lower, VRAM_ROW, count * 2, address | 0x20);
        for (left -= count; count; count--) {
            block_tiles(block_map[cell], tiles);
            *upper++ = tiles[0];
            *upper++ = tiles[1];
            *lower++ = tiles[2];
            *lower++ = tiles[3];
            cell = cell_next_to(cell, 1, 0);
        }
        address = (address & ~0x1F) ^ 0x0400;
    }

    u8 *q = vram_queue + 84;
    *q++ = VRAM_BYTES;
    *q++ = 9;
    if (below & 0x80) {
        below = 0x20;
        pair -= 0x10;
    }
    ram[0x93] = below;
    for (int i = 0; i < 9; i++, q += 3) {
        queue_attribute(q, attribute, page, pair, below);
        attribute++;
        pair += 2;
        if ((pair & 0x0F) == 0) {               /* next name table */
            pair -= 0x10;
            page ^= 0x100;
            attribute = (attribute - 8) ^ 0x0400;
        }
    }
    return q - vram_queue;
}

/* the 15 blocks of a column, from the top of the name table on */
static u8 queue_column(u16 x, u16 y, int line) {
    map_tilesets();
    int cell = cell_at(x, y), page = cell & 0x100;
    u16 address = name_table_address(x, line), attribute = attribute_address(address, line);
    u8 pair = attribute_cell(cell, line), tiles[4];
    u16 top = address & 0xFC1E;
    u8 *left = queue_strip(vram_queue, VRAM_COLUMN, 30, top);
    u8 *right = queue_strip(vram_queue + 34, VRAM_COLUMN, 30, top | 1);
    u8 row = cell + 240 - line, wrap = line;
    for (int i = 0; i < 15; i++, row += 0x10) {
        if (wrap < 0x10) row += 0x10;           /* the buffer has one row more */
        wrap -= 0x10;
        block_tiles(block_map[page | row], tiles);
        *left++ = tiles[0];
        *right++ = tiles[1];
        *left++ = tiles[2];
        *right++ = tiles[3];
    }

    ram[0x93] = 0x10;
    u8 *q = vram_queue + 68;
    *q++ = VRAM_BYTES;
    *q++ = 8;
    for (int i = 0; i < 8; i++, q += 3) {
        if (i == 0 && (line & 0x10)) queue_attribute(q, attribute, page, pair - 0x10, 0x20);
        else queue_attribute(q, attribute, page, pair, 0x10);
        pair += 0x20;
        if ((attribute & 0x38) == 0x38) {       /* back to the top */
            attribute -= 0x38;
            pair -= 0x10;
        } else attribute += 8;
    }
    return q - vram_queue;
}

/* What comes into view in direction camera_dir -> end of the queue.
 * Diagonal steps need a row and a column. */
u8 queue_edge(int second) {
    enum { ROW, COLUMN, NONE = 0xFF };
    static const struct { u16 x, y; int line; u8 kind, below, second; } edges[8] = {
        {0, 0, 0, ROW, 0xF0, NONE},                     /* up: top row */
        {0, 0, 0, ROW, 0xF0, 2},
        {16 * BLOCK, 0, 0, COLUMN, 0, NONE},            /* right */
        {0, 14 * BLOCK, -16, ROW, 0x20, 2},
        {0, 14 * BLOCK, -16, ROW, 0x20, NONE},          /* down: bottom row */
        {0, 14 * BLOCK, -16, ROW, 0x20, 6},
        {0, 0, 0, COLUMN, 0, NONE},                     /* left */
        {0, 0, 0, ROW, 0xF0, 6},
    };
    __typeof__(edges[0]) *e = &edges[camera_dir & 7];
    while (vram_request) wait_for_interrupt();
    if (camera_dir & 0x80) return 0;
    if (second) {
        if (e->second == NONE) return 0;
        e = &edges[e->second];
    }
    u16 x = (camera_x & ~0x3F) + e->x, y = (camera_y & ~0x3F) + e->y;
    int line = (map_scroll_y + 240 + e->line) % 240;
    if (e->kind == COLUMN) return queue_column(x, y, line);
    return queue_row(x, y, line, ((e->below ^ line) & 0x10) ? 0x10 : e->below);
}

ENTRY(f_30_D232, .keeps = X, .scratch = {MAP_TEMPS}) { rX = queue_edge(0); }
ENTRY(f_30_D21C, .keeps = X, .scratch = {MAP_TEMPS}) { rX = queue_edge(1); }

/* The whole picture, from the bottom row up. */
void draw_map(void) {
    hook_map_drawn();
    wait_vram_queue();
    scroll_x = map_scroll_x | 8;
    scroll_y = map_scroll_y;
    ppu_ctrl = (ppu_ctrl & ~3) | map_name_table;
    int line = map_scroll_y;
    u16 y = (camera_y & ~0x3F) + 14 * BLOCK;
    for (int row = 15;; y -= BLOCK) {
        line = (line + 240 - 16) % 240;
        u8 below = row == 15 ? 0x20 : row == 1 ? 0xF0 : 0x10;
        if ((below ^ line) & 0x10) below = 0x10;
        wait_vram_queue();
        vram_queue[queue_row(camera_x & ~0x3F, y, line, below)] = VRAM_END;
        send_vram_queue();
        ram[0x9B] = row;                        /* for the wide picture */
        hook_map_row();
        if (--row == 0) break;
        while (vram_request) wait_for_interrupt();
        irq_handlers[2 * row - 2] = 0x25;
    }
    wait_vram_queue();
    load_tilesets();
    vram_queue[0] = VRAM_PALETTE;
    vram_queue[1] = VRAM_END;
    send_vram_queue();
    camera_dir = STAND;
    irq_lines = 0;
    pressed_latch[0] = 0;
}

ENTRY(f_30_CFAC, .scratch = {MAP_TEMPS}) { draw_map(); }

/* ---- entering a room ---- */
static void load_palette(void) {
    select_bank(PRG_8000, 20);
    wait_vram_queue();
    for (int i = 0; i < 16; i++) {
        u8 colour = rd(PALETTES + sector_palette * 16 + i);
        palette[i] = colour & 0x80 ? event_value(colour) : colour;
        palette[16 + i] = rd(SPRITE_PALETTES + i);
    }
    /* two unused colours say what lies outside the room */
    filler_tileset = palette[12];
    filler_chunk = palette[14];
    palette[12] = 0x0F;
    palette[14] = 0x30;
}

void find_sector_palette(u16 x, u16 y) { sector_palette = sector_byte(find_sector(x, y), 0); }

void enter_room(void) {
    place_party();
    load_palette();
    load_tilesets();
    for (int row = 0; row < 16; row++)
        load_blocks((camera_x & ~0x3F) - BLOCK, (camera_y & ~0x3F) + row * BLOCK, BLOCK, 0, 19);
    find_scroll();
    map_scroll_y = 0;
    load_objects();
}

ENTRY(f_30_CEFC, .scratch = {0x36, MAP_TEMPS, OBJECT_TEMPS}) { enter_room(); }

/* The area of the sector at x, y */
u8 area_at(u16 x, u16 y) {
    select_bank(PRG_8000, (y >> 12 & 0x0E) | 1);
    return rd(0x9801 | (y >> 10 & 7) << 8 | (x >> 8 & 0xFC)) & 0x3F;
}

ALSO(f_30_D09E, f_30_D0B0, f_30_D0C4, f_30_D11D, f_30_D22F, f_30_D23F, f_30_D2C4, f_30_D480,
     f_30_D4B7, f_30_D537, f_30_D591, f_30_D59D, f_30_D5C4)
