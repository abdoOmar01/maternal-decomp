/* Printing text.
 *
 * The game's letters take two rows of tiles: the letter itself, and above it a
 * row for marks, a leftover of the Japanese version. Text is printed into the
 * video queue. Bytes from $40 on are tiles; smaller ones go through a table in
 * ROM and are another tile or a command (enum below). */
#include "game.h"
#include "funcs.h"
#include <string.h>

#define SPACE 0xA0
#define COMMA 0xAC
#define PERIOD 0xAE

/* ---- data in ROM ---- */
#define SMALL_CODES 0xC22C      /* meaning of the bytes below $40 */
#define MESSAGE_BANK 24         /* 3 bytes for each message: its position in the text banks */

/* The text box shows four lines. The commands that typed them stay in
 * vram_queue behind each other, newest first, so that scrolling can repeat
 * them one row higher. */
#define NEW_LINE 0x15
#define LINE_BYTES 0x2F
#define LAST_LINE (NEW_LINE + LINE_BYTES)

enum {
    TEXT_END, TEXT_NEXT_LINE,   /* 0-3 all end the line; the caller looks at the number */
    TEXT_MOVE = 4,              /* x, y */
    TEXT_CALL,                  /* address: print that text, then go on */
    TEXT_REPEAT,                /* tile, count */
    TEXT_MEMORY,                /* address, bytes of a number or 0 for text, width */
    TEXT_JUMP,                  /* address */
    TEXT_NOP,
    TEXT_TILE                   /* everything from here on is a tile */
};

/* ---- the queue ---- */
static u8 at;                   /* where the next tile goes */
static u16 address;             /* and its place on the screen */
u8 text_kind;

/* name tables are 30 rows high but 32 rows apart */
static u16 address_of(u8 x_, u8 y_) {
    u8 top = ((ppu_ctrl & 2) << 6 | scroll_y >> 1) + 8;    /* in quarter tiles */
    u8 down = (y_ + 1) * 4;
    u8 y = top + down;
    int overflow = ~(top ^ down) & (top ^ y) & 0x80;
    if (!overflow) y -= 8;
    u8 x = ((ppu_ctrl & 1) << 5 | scroll_x >> 3) + x_;
    return 0x2000 | (y & 0x80) << 4 | (y & 0x7C) << 3 | (x & 0x20) << 5 | (x & 0x1F);
}

u16 cursor_address(void) { return address_of(cursor_x, cursor_y); }

ENTRY(f_30_C9D7, .keeps = X) {
    u16 a = cursor_address();
    ram[0x78] = a >> 8;
    ram[0x79] = a;
}

static u8 *queue_at(u8 i) { return &vram_queue[i]; }

/* ---- Arabic ----
 * The row is collected first, in the order in which one reads it. Then its
 * letters get the shape that fits their neighbours, and it goes into the queue
 * from the right edge of the screen on. Numbers stay as they are. */
typedef struct { u8 x, y, n; } Part;            /* tiles behind each other on the screen */
static Part parts[8];
static int part_count;
static u8 row_tiles[128], row_kept[128];        /* kept: from left to right, whatever it is */
static int row_length, keep_order;
enum { PADDING = 2 };                           /* in row_kept: a number with spaces before it */

static int turned(void) { return arabic && text_kind != TEXT_PICTURE; }

static void new_part(void) {
    if (part_count && !parts[part_count - 1].n) part_count--;
    if (part_count == 8) fatal("text %04X has too many parts", text_ptr);
    parts[part_count++] = (Part){cursor_x, cursor_y, 0};
}

/* who: a text that goes on at the name, or calls it */
int is_feminine(u16 who) {
    u16 name = rd16(who + 1);
    for (const u16_t *f = feminine_names; *f; f++)
        if (*f == name) return 1;
    return 0;
}

/* Arabic words behind a number: one, two, 3-10 (also 103-110...), and all others */
int counted_form(u16 n) {
    if (n == 1 || n == 2) return n - 1;
    return n % 100 >= 3 && n % 100 <= 10 ? 2 : 3;
}

#define DOT 0xC0
static int is_digit(u8 c) { return c >= 0xB0 && c <= 0xBA; }    /* $BA: the cents of a price */
static int is_drawing(u8 c) { return c < 0x80 || (c >= 0x97 && c <= 0x9F && c != 0x9C && c != 0x9D); }      /* 9C, 9D: a thin border */

static void join_letters(const u8 *from, u8 *to, int n) {
    enum { ALONE, LAST, FIRST, MIDDLE };
    for (int i = 0; i < n; i++) {
        const u8 *form = letter_forms[from[i]];
        int before = i && form[LAST] && letter_forms[from[i - 1]][FIRST];
        int behind = i + 1 < n && form[FIRST] && letter_forms[from[i + 1]][LAST];
        to[i] = form[ALONE] ? form[before * LAST + behind * FIRST] : from[i];
        if (before && from[i - 1] == letter_lam && after_lam[from[i]]) {
            to[i - 1] = letter_lam_alef;
            to[i] = after_lam[from[i]];
        }
    }
}

/* mark what reads from left to right: numbers with their signs, and drawings */
static void find_numbers(const u8 *c, u8 *kept, int n) {
    for (int i = 0; i < n; i++) {
        if (kept[i] == PADDING && !is_digit(c[i])) {
            int k = i;
            while (k < n && kept[k] == PADDING && c[k] == SPACE) k++;
            /* only prices end below each other */
            int price = i && c[i - 1] == 0xA4;
            for (; i < k; i++) kept[i] = price;
            i--;
        } else if (is_digit(c[i]) || is_drawing(c[i])) kept[i] = 1;
        else if (i && i + 1 < n && is_digit(c[i - 1]) && is_digit(c[i + 1]) && (c[i] == PERIOD || c[i] == 0xAF)) kept[i] = 1;
        else if (c[i] == 0xA4 && i + 1 < n && (is_digit(c[i + 1]) || kept[i + 1])) kept[i] = 1;     /* $ */
    }
}

static void turn_around(u8 *tiles, const u8 *kept, int n) {
    u8 old[128];
    memcpy(old, tiles, n);
    for (int i = 0; i < n;) {
        int k = i;
        while (k < n && kept[k] == kept[i]) k++;
        for (int j = i; j < k; j++) tiles[n - 1 - j] = kept[i] ? old[k - 1 - (j - i)] : old[j];
        i = k;
    }
}

/* the collected row -> end of its commands */
static u8 queue_parts(void) {
    u8 *from = row_tiles, *kept = row_kept, joined[128], to = vram_index;
    for (int p = 0; p < part_count; p++) {
        int n = parts[p].n;
        int keys = 0;
        if (text_kind == TEXT_KEYS) while (keys < n && from[keys] != DOT) keys++;
        memcpy(joined, from, keys);
        join_letters(from + keys, joined + keys, n - keys);
        find_numbers(from + keys, kept + keys, n - keys);
        turn_around(joined, kept, n);
        u16 place = address_of(32 - parts[p].x - n, parts[p].y);
        for (int i = 0; i < n;) {
            int many = 0x20 - (place & 0x1F);
            if (many > n - i) many = n - i;
            vram_queue[to++] = VRAM_ROW;
            vram_queue[to++] = many;
            vram_queue[to++] = place >> 8;
            vram_queue[to++] = place;
            for (int k = 0; k < many; k++) vram_queue[to++] = joined[i++];
            place = (place & ~0x1F) ^ 0x400;    /* go on in the other name table */
        }
        from += n;
        kept += n;
    }
    return to;
}

static void start_command(void) {
    if (turned()) { new_part(); return; }
    vram_index = at;
    *queue_at(at++) = VRAM_ROW;
    *queue_at(at++) = 0;
    *queue_at(at++) = address >> 8;
    *queue_at(at++) = address;
}

static int command_is_empty(void) {
    if (turned()) return 0;
    return !*queue_at(vram_index + 1);
}

static void put(u8 tile) {
    if (turned()) {
        if (row_length == 128) fatal("text %04X is too long", text_ptr);
        row_kept[row_length] = keep_order;
        row_tiles[row_length++] = tile;
        parts[part_count - 1].n++;
        text_length++;
        return;
    }
    *queue_at(at++) = tile;
    ++*queue_at(vram_index + 1);
    text_length++;
    if ((address & 0x1F) != 0x1F) { address++; return; }
    address = (address & ~0x1F) ^ 0x400;        /* go on in the other name table */
    start_command();
}

static void put_many(u8 tile, int n) { while (n-- > 0) put(tile); }

/* ---- one row ---- */
/* -> a command, or TEXT_TILE and *tile */
static int decode(u8 code, int marks, u8 *tile) {
    if (code >= 0x40) {
        *tile = marks ? SPACE : code;
        return TEXT_TILE;
    }
    u8 small = rd(SMALL_CODES + code);
    if (small < TEXT_TILE) return small;
    if (small < 0x20) *tile = 0xD0 | small;
    else if (small < 0x80) *tile = marks ? 0xFF : 0x80 | small;
    else *tile = marks ? 0xFE : small;
    return TEXT_TILE;
}

/* text at an address, or a number of so many bytes there; width 0 = as long as it is */
static void print_memory(u16 from, u8 bytes, u8 width, int marks) {
    if (bytes) {
        u32 n = 0;
        for (int i = bytes; i--;) n = n << 8 | rd(from + i);
        int first = number_text(n);
        if (!width) width = 8 - first;
        from = 0x68 + 8 - width;
    }
    keep_order = bytes ? PADDING : 0;           /* the spaces belong to the number */
    u8 tile;
    for (; decode(rd(from), marks, &tile) == TEXT_TILE; from++) {
        put(tile);
        if (!--width) break;
    }
    keep_order = 0;
    if (width) while (--width < 0x80) put(SPACE);
}

/* into the queue, or in Arabic only into row_tiles */
static u8 lay_out_row(int marks) {
    struct { u16 text; u8 pos; } outer[8];
    int depth = 0;
    u8 pos = 0, command, tile;

    if (marks) cursor_y--;
    address = cursor_address();
    at = vram_index;
    text_length = 0;
    part_count = row_length = 0;
    start_command();
    put_many(SPACE, text_indent);
    for (;;) {
        if (turned() && rd(text_ptr + pos) == CODE_CHOICE) {
            u16 choice = text_ptr + pos + 1;
            u8 one = rd(choice + 2), other = rd(choice + 3), second = is_feminine(rd16(choice));
            for (int i = 0; i < (second ? other : one); i++) put(marks ? SPACE : rd(choice + 4 + (second ? one : 0) + i));
            pos += 5 + one + other;
            continue;
        }
        if (turned() && rd(text_ptr + pos) == CODE_COUNT) {
            u16 count = text_ptr + pos + 1, n = rd16(rd16(count));
            int form = counted_form(n), first = number_text(n);
            pos += 7;
            for (int i = 0; i < 4; i++)
                for (int k = rd(count + 2 + i); k; k--, pos++) {
                    u8 c = rd(text_ptr + pos);
                    if (i != form) continue;
                    if (c != CODE_THE_NUMBER) put(marks ? SPACE : c);
                    else for (int d = first; d < 8; d++) put(marks ? SPACE : ram[0x68 + d]);
                }
            continue;
        }
        command = decode(rd(text_ptr + pos++), marks, &tile);
        u16 operand = text_ptr + pos;
        switch (command) {
        case TEXT_TILE: put(tile); break;
        case TEXT_MOVE:
            cursor_x = rd(operand);
            cursor_y = rd(operand + 1) - marks;
            pos += 2;
            if (command_is_empty()) at = vram_index;
            address = cursor_address();
            start_command();
            break;
        case TEXT_CALL:
            if (depth == 8) fatal("text %04X is nested too deeply", text_ptr);
            outer[depth].text = text_ptr;
            outer[depth++].pos = pos + 2;
            text_ptr = rd16(operand);
            pos = 0;
            break;
        case TEXT_REPEAT:
            put_many(marks ? SPACE : rd(operand), rd(operand + 1));
            pos += 2;
            break;
        case TEXT_MEMORY:
            print_memory(rd16(operand), rd(operand + 2), rd(operand + 3), marks);
            pos += 4;
            break;
        case TEXT_JUMP: text_ptr = rd16(operand); pos = 0; break;
        case TEXT_NOP: break;
        default:
            if (depth) {
                text_ptr = outer[--depth].text;
                pos = outer[depth].pos;
                break;
            }
            text_end = command | (marks ? 0x80 : 0);
            if (marks) cursor_y++;              /* the letters follow */
            else text_ptr += pos;
            return command_is_empty() ? vram_index : at;
        }
    }
}

u8 print_row(int marks) {
    u8 end = lay_out_row(marks);
    return turned() ? queue_parts() : end;
}

/* fill up to text_width -> end of the commands */
static u8 fill_row(u8 end) {
    if (text_width > text_length) {
        put_many(SPACE, text_width - text_length);
        end = command_is_empty() ? vram_index : at;
    }
    if (turned()) end = queue_parts();
    return vram_index = end;
}

/* ---- whole lines ---- */
/* messages are fetched piece by piece: the next piece begins with the next line */
static void next_line(void) {
    if (text_ptr & 0x8000) message_page = text_ptr >> 8;
    else {
        u32 source = (text_source[0] | text_source[1] << 8 | text_source[2] << 16) + ((text_ptr - 0x10) & 0xFF);
        text_source[0] = source;
        text_source[1] = source >> 8;
        text_source[2] = source >> 16;
    }
    if (text_end == TEXT_NEXT_LINE) cursor_y += 2;
}

static u8 finish_line(void) {
    *queue_at(fill_row(lay_out_row(0))) = VRAM_END;
    send_vram_queue();
    next_line();
    return text_end;
}

u8 print_line(void) {
    wait_vram_queue();
    vram_index = 0;
    return finish_line();
}

u8 print_line_with_marks(void) {
    wait_vram_queue();
    vram_index = 0;
    fill_row(lay_out_row(1));
    return finish_line();
}

u8 print_at(u16 text) {
    set_text(text);
    return print_line();
}

#define PRINT_TEMPS 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7F
ENTRY(f_30_C6D2, .keeps = A, .scratch = {PRINT_TEMPS}) { rA = print_line(); }
ENTRY(f_30_C6DB, .keeps = A, .scratch = {PRINT_TEMPS}) { rA = print_line_with_marks(); }

/* a window: all lines of its text, then the border below them */
u8 print_window(u16 text) {
    set_text(text);
    u8 end = print_line();
    while (end) end = print_line_with_marks();
    cursor_y++;
    return print_line();
}

ENTRY(f_30_C67A, .keeps = A, .scratch = {PRINT_TEMPS}) { rA = print_window(text_ptr); }

/* ---- the text box: one letter at a time ---- */
static void type_letter(u8 letter) {
    vram_queue[4] = letter;
    if (letter != SPACE && !(typing & 0x80)) {
        typing ^= 1;
        if (typing & 1) sound_request = 0x0E;
    }
    vram_queue[5] = VRAM_END;
    send_vram_queue();
    wait_vram_queue();
    if (typing & 0x40) wait_frames(letter == PERIOD || letter == COMMA ? 40 : 3);
    vram_queue[3]++;
}

/* the commands from `from` on: they begin at the left, but one reads from the right */
static u8 type_turned(u8 from, u8 end) {
    u8 commands[16], n = 0, to = end;
    for (u8 i = from; i < end && n < 16; i += 4 + vram_queue[i + 1]) commands[n++] = i;
    while (n--) {
        const u8 *c = &vram_queue[commands[n]];
        for (int i = c[1]; i--;) {
            vram_queue[2] = c[2];
            vram_queue[3] = c[3] + i;
            type_letter(c[4 + i]);
        }
        u16 below = (c[2] << 8 | c[3]) + 0x20;
        u8 fill[] = {VRAM_FILL, c[1], below >> 8, below, SPACE};
        for (int i = 0; i < 5; i++) vram_queue[to++] = fill[i];
    }
    return to;
}

/* The line is printed into the queue, but only its letters are sent, one by
 * one. A command that clears the row below is added for later scrolling. */
u8 type_line(void) {
    wait_vram_queue();
    vram_index = NEW_LINE;
    u8 end = lay_out_row(0);
    if (min_text_width) {
        text_width = min_text_width;
        end = fill_row(end);
        min_text_width = 0;
    } else if (turned()) end = queue_parts();
    vram_queue[0] = VRAM_ROW;
    vram_queue[1] = 1;
    u8 to = end;
    if (turned()) to = type_turned(NEW_LINE, end);
    else for (u8 from = NEW_LINE; from < end;) {
        u8 length = *queue_at(from + 1);
        u16 place = *queue_at(from + 2) << 8 | *queue_at(from + 3);
        vram_queue[2] = place >> 8;
        vram_queue[3] = place;
        *queue_at(to++) = VRAM_FILL;
        *queue_at(to++) = length;
        *queue_at(to++) = (place + 0x20) >> 8;
        *queue_at(to++) = place + 0x20;
        *queue_at(to++) = SPACE;
        from += 4;
        do type_letter(*queue_at(from++)); while (--length);
    }
    *queue_at(to) = VRAM_END;
    next_line();
    rY = to;                                    /* (only for who_was_hit() in battle_actions.c) */
    return text_end;
}

ENTRY(f_30_C707, .keeps = A, .scratch = {PRINT_TEMPS, 0x7E}) { rA = type_line(); }

/* make room for the next line in the queue */
void remember_line(void) {
    for (int i = 0x100 - LAST_LINE; i; i--) vram_queue[LAST_LINE - 1 + i] = vram_queue[NEW_LINE - 1 + i];
}

ENTRY(f_30_C7AF, .keeps = A | Y) {
    if (rA == TEXT_NEXT_LINE) remember_line();
}

static void move_up(u8 command) {
    u16 old = *queue_at(command + 2) << 8 | *queue_at(command + 3);
    u16 new = old - 0x20;
    if ((old ^ new) & 0x400) new = ((new - 0x440) & 0x0FFF) | 0x2000;
    *queue_at(command + 2) = new >> 8;
    *queue_at(command + 3) = new;
}

/* repeat the remembered lines from `oldest` on, one row higher */
static void scroll_one_row(u8 oldest, int second) {
    for (int line = oldest; line >= LAST_LINE; line -= LINE_BYTES) {
        wait_vram_queue();
        vram_index = line;
        for (int i = line; i < 0x100 && vram_queue[i] != VRAM_END;) {
            int is_text = vram_queue[i] == VRAM_ROW;
            if (!(is_text && second)) move_up(i);
            i += is_text ? 4 + *queue_at(i + 1) : 5;
        }
        second = 0;
        vram_request = 0x80;
    }
}

void scroll_text(u8 lines) {
    u8 oldest = NEW_LINE + lines * LINE_BYTES;
    scroll_one_row(oldest, 0);
    scroll_one_row(oldest, 1);
}

ENTRY(f_30_C7C1, .scratch = {0x7B, 0x7F}) { scroll_text(rX); }

/* ---- a single tile ---- */
void put_tile(u8 tile) {
    wait_vram_queue();
    u16 place = address_of(text_column(cursor_x, 1), cursor_y);
    vram_queue[0] = VRAM_ROW;
    vram_queue[1] = 1;
    vram_queue[2] = place >> 8;
    vram_queue[3] = place;
    vram_queue[4] = tile;
    vram_queue[5] = VRAM_END;
    send_vram_queue();
}

ENTRY(f_30_C68B, .keeps = X, .scratch = {0x78, 0x79}) { put_tile(rA); }

/* ---- messages ----
 * They are stored in the picture ROM. The next 80 bytes go to text_buffer. */
void fetch_message(void) {
    if (message_page & 0x80) {                  /* an ordinary address */
        text_ptr = message_page << 8 | (text_ptr & 0xFF);
        return;
    }
    if (message_page < 0x7F) {
        u16 entry = 0x8000 + 3 * (message_page << 8 | (text_ptr & 0xFF));
        u8 old_bank = bank_shadow[PRG_8000];
        select_bank(PRG_8000, MESSAGE_BANK);
        message_high = entry;                   /* open_text_box() may compare them later */
        message_low = entry >> 8;
        for (int i = 0; i < 3; i++) text_source[i] = rd(entry + i);
        select_bank(PRG_8000, old_bank);
        message_page = 0x7F;
    }
    u32 source = text_source[0] | text_source[1] << 8 | text_source[2] << 16;
    wait_vram_queue();
    vram_queue[0] = VRAM_READ_CHR;
    vram_queue[1] = 0x80 | source >> 10;
    vram_queue[2] = 0x08 | (source >> 8 & 3);
    vram_queue[3] = source;
    vram_queue[4] = VRAM_END;
    send_vram_queue();
    text_ptr = 0x0110;                          /* text_buffer */
    wait_vram_queue();
}

ENTRY(f_30_CAA2) { fetch_message(); }

ALSO(f_30_C6B6, f_30_C6E8, f_30_C6EB, f_30_C6EE, f_30_C6F0, f_30_C6F9, f_30_C7D4, f_30_C80E, f_30_C83D, f_30_C84F,
     f_30_C851, f_30_C86D, f_30_C881, f_30_C883, f_30_C8A1, f_30_C8C2, f_30_C8C4, f_30_C8D4, f_30_C8E2, f_30_C909,
     f_30_C92F, f_30_C950, f_30_C9D2, f_30_CA1F, f_30_CA3D, f_30_CA5C, f_30_CA7C, f_30_CB1A, f_30_FEC3, f_30_FF19)
