/* Battery saves. The game works on a copy of the slot at $7400; the slots are
 * at $7700, $7A00 and $7D00. The words of a valid slot add up to 0. */
#include "game.h"
#include "events.h"

#define SLOT_SIZE 0x300
static u8 *const current = &wram[0x1400];

static u8 *slot_address(u8 slot) { return &wram[(0x1700 + (slot & 7) * SLOT_SIZE) & 0x1FFF]; }

static u16 checksum(void) {
    u16 sum = 0;
    for (int i = 0; i < SLOT_SIZE; i += 2) sum += current[i] | current[i + 1] << 8;
    return sum;
}

void save_game(void) {
    u8 *slot = slot_address(save_slot);
    u16 sum = checksum();
    unlock_save_ram();
    save_checksum -= sum;
    for (int i = 0; i < SLOT_SIZE; i++) slot[i] = current[i];
    lock_save_ram();
}

/* callers checked: phone call (19:A15C, 19:B4A2) and title menu (20:946F, 20:94BB) */
ENTRY(f_19_BE57, .scratch = {0x60, 0x61, 0x64, 0x65, 0x68, 0x69}) { save_game(); }

static void load_game(u8 n) {
    const u8 *slot = slot_address(n);
    unlock_save_ram();
    for (int i = 0; i < SLOT_SIZE; i++) current[i] = slot[i];
    lock_save_ram();
}

static int save_is_valid(void) {
    return (save_slot & 0xF0) == 0xB0 && save_magic == 0xE9 && checksum() == 0;
}

/* A = slot -> Z = valid; A = the value that decided it
 * callers checked: title menu (20:94AB, 20:94C0, 20:94DD) reads only A and Z */
ENTRY(f_19_BE88, .keeps = A | ZERO, .scratch = {0x60, 0x61, 0x64, 0x65, 0x68, 0x69}) {
    load_game(rA);
    fZ = save_is_valid();
    u8 slot_mark = save_slot & 0xF0;
    rA = slot_mark != 0xB0 ? slot_mark : save_magic != 0xE9 ? save_magic : checksum() | checksum() >> 8;
}
ALSO(f_19_BEBB, f_19_BECA, f_19_BED3)
