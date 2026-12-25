/* Moves the pictures in sprite_list and turns them into hardware sprites. */
#include "game.h"
#include "funcs.h"
#include "runtime.h"

#define FIRST_SPRITE 4          /* hardware sprites 0-3 are for cursors */

static u8 add9(u8 low, u8 *high_byte, u8 delta) {
    int v = (low | (*high_byte & 0x80) << 1) + (s8)delta;
    *high_byte = (*high_byte & 0x7F) | (v >> 1 & 0x80);
    return v;
}

/* sum of the next motion_steps + 1 movements at *path */
static void follow_path(u16 *path, u8 *dx, u8 *dy) {
    for (int i = 0; i <= motion_steps; i++) {
        *dx += rd((*path)++);
        *dy += rd((*path)++);
    }
}

static void move_camera(u8 dx, u8 dy) {
    int x = (scroll_x | (ppu_ctrl & 1) << 8) + (s8)dx, y = scroll_y + (s8)dy;
    scroll_x = x;
    ppu_ctrl = (ppu_ctrl & ~1) | (x >> 8 & 1);
    if (y >= 240) y -= 240;
    if (y < 0) y += 240;
    scroll_y = y;
}

/* Hardware sprites for one picture, from sprite n on -> next free one, 64 = full. */
static int draw_sprite(const Sprite *s, int n) {
    int x0 = s->x | (s->count & SPRITE_X8) << 1, y0 = s->y | (s->flags & SPRITE_Y8) << 1;
    u16 tiles = rd(s->shape) | rd(s->shape + 1) << 8;
    u8 first_tile = rd(s->shape + 2), palettes = rd(s->shape + 3);
    for (int i = s->count & 0x3F; i; i--, tiles += 4) {
        int x = (x0 + rd(tiles)) & 511, y = (y0 + rd(tiles + 1)) & 511;
        oam[n].x = x;
        if (x > 255) continue;
        oam[n].y = y;
        if (y > 255 && y < 512 - 14) continue;
        u8 attr = rd(tiles + 2);
        oam[n].attr = (attr & 0xFC) | (palettes >> (attr & 3) * 2 & 3);
        oam[n].tile = rd(tiles + 3) + ((attr & 0x10) ? first_tile : 0);
        if (++n == 64) break;
    }
    return n;
}

static int move_and_draw(Sprite *s, u8 camera_dx, u8 camera_dy, int n) {
    if (!(s->count & 0x3F)) return n;
    s->flags = (s->flags & 0xC0) | n;
    u8 dx = -camera_dx, dy = -camera_dy;
    if (s->flags & SPRITE_PATH) {
        u16 path = s->path;
        follow_path(&path, &dx, &dy);
        s->path = path;
    } else {
        dx += s->dx * (motion_steps + 1);
        dy += s->dy * (motion_steps + 1);
    }
    s->x = add9(s->x, &s->count, dx);
    s->y = add9(s->y, &s->flags, dy);
    return n == 64 ? 64 : draw_sprite(s, n);
}

void move_and_draw_sprites(void) {
    hook_sprites_moved();
    select_bank(PRG_8000, 21);          /* paths and shapes */
    u8 dx = 0, dy = 0;
    if (motion_flags & SPRITE_PATH) {
        u16 path = motion[0] | motion[1] << 8;
        follow_path(&path, &dx, &dy);
        motion[0] = path;
        motion[1] = path >> 8;
    } else {
        dx = motion[0] * (motion_steps + 1);
        dy = motion[1] * (motion_steps + 1);
    }
    move_camera(dx, dy);

    /* The party always comes first. The others are drawn from the front or the
     * back of the list in turn, so that not always the same ones are lost. */
    sprite_state = (sprite_state & 0x3F) ^ 0x20;
    oam_shuffle_start = 0;
    int n = FIRST_SPRITE, party_end = party_sprites_end / sizeof(Sprite);
    int backwards = 0;
    for (int i = 0;;) {
        n = move_and_draw(&sprites[i], dx, dy, n);
        /* The original stops here, and the rest of the characters stays behind
         * when the picture moves. */
        if (n == 64 && !(smooth && run_mode == RUN_C)) return;
        if (backwards) {
            if (--i < party_end) break;
        } else {
            if (++i == SPRITES) break;
            if (i == party_end) {
                oam_shuffle_start = n * 4;
                if (!(sprite_state & 0x20)) { backwards = 1; i = SPRITES - 1; }
            }
        }
    }
    for (; n < 64; n++) oam[n].y = OAM_HIDDEN;
}

ENTRY(f_30_FA81, .scratch = {0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF}) {
    move_and_draw_sprites();
}

/* While nothing moves: reverse the order of all sprites but the party's, for
 * the same reason. This is the flicker of the original. */
void shuffle_sprites(void) {
    sprite_state ^= 0x40;
    if (!oam_shuffle_start) return;
    for (int a = oam_shuffle_start / 4, b = 63; a < b; a++, b--) {
        OamSprite t = oam[a];
        oam[a] = oam[b];
        oam[b] = t;
    }
}

ENTRY(f_30_FC96, .scratch = {0xC0}) { shuffle_sprites(); }

/* X = 4 * first hardware sprite to hide */
ENTRY(f_30_FC8A, .keeps = Y | CARRY) {
    for (int i = rX / 4; i < 64; i++) oam[i].y = OAM_HIDDEN;
}
ALSO(f_30_FC95)

void hide_sprites(void) {
    wait_vram_queue();
    hook_sprites_cleared();
    for (int i = 0; i < SPRITES; i++) sprites[i].count = 0;
    for (int i = 0; i < 64; i++) oam[i].y = OAM_HIDDEN;
    sprite_state &= ~1;
}

ENTRY(f_30_FD5E, .keeps = Y) { hide_sprites(); }

void stop_motion(void) {
    wait_vram_queue();
    motion_flags &= ~SPRITE_PATH;
    motion[0] = motion[1] = 0;
    for (int i = 0; i < SPRITES; i++) {
        sprites[i].flags &= ~SPRITE_PATH;
        sprites[i].dx = sprites[i].dy = 0;
    }
}

ENTRY(f_30_FDC0, .keeps = Y) { stop_motion(); }
