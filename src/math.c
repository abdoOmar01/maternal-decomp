/* Arithmetic the 6502 has no instructions for, and random numbers. */
#include "game.h"
#include "funcs.h"

static u32 number24(void) { return ram[0x60] | ram[0x61] << 8 | ram[0x62] << 16; }

static void set_number24(u32 n) {
    ram[0x60] = n;
    ram[0x61] = n >> 8;
    ram[0x62] = n >> 16;
}

u8 random(void) {
    random_seed = random_seed * 0x101 + 0x6375;
    return random_seed >> 8;
}

ENTRY(f_30_F1ED, .keeps = A | X | Y | CARRY) {
    u16 before = random_seed * 0x101;
    rA = random();
    fC = random_seed < before;
}

#define VARIATIONS 0xF37D               /* percent, small ones are more frequent */

/* works for the low 10 bits */
u16 vary(u16 n) {
    u32 fine = (n & 0x3FF) << 6;
    u8 r = random();
    u32 change = fine / 100 * rd(VARIATIONS + (r >> 1));
    return (n & 0xFC00) | (r & 1 ? fine - change : fine + change) >> 6;
}

ENTRY(f_30_F2ED, .keeps = A | X | Y) { temp = vary(temp); }

/* X:A = A * X */
ENTRY(f_30_F125, .keeps = A | X | Y, .scratch = {0x60, 0x64}) {
    u16 n = rA * rX;
    rA = n;
    rX = n >> 8;
}

/* $60-$62 = $60-$61 * $64 */
ENTRY(f_30_F0F1, .keeps = Y) { set_number24(temp * ram[0x64]); }

/* $60-$63 = $60-$62 * $64 */
ENTRY(f_30_F109, .keeps = Y) {
    u32 n = number24() * ram[0x64];
    set_number24(n);
    ram[0x63] = n >> 24;
}

/* $60-$62 = $60-$62 / $64, $68 = remainder */
ENTRY(f_30_F13D, .keeps = Y) {
    u32 n = number24(), d = ram[0x64];
    if (!d) fatal("division by zero");
    set_number24(n / d);
    ram[0x68] = n % d;
}

/* ---- decimal numbers as text: 8 characters at $68 ---- */
#define DIGIT_0 0xB0
#define SPACE 0xA0

/* $63 = position of the first digit */
int number_text(u32 n) {
    int i = 8;
    do ram[0x68 + --i] = DIGIT_0 + n % 10; while (n /= 10);
    int first = i;
    while (i) ram[0x68 + --i] = SPACE;
    return first;
}

ENTRY(f_30_F161) {
    ram[0x63] = number_text(number24());
    set_number24(0);
}

/* everything that is not a digit counts as 0 */
u32 text_number(void) {
    u32 n = 0;
    for (int i = 0; i < 8; i++) {
        u8 digit = ram[0x68 + i] - DIGIT_0;
        n = n * 10 + (digit < 10 ? digit : 0);
    }
    return n;
}

ENTRY(f_30_F1A4) { set_number24(text_number()); }
