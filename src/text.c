/* Printing text.
 *
 * The game's letters take two rows of tiles: the letter itself, and above it a
 * row for marks, a leftover of the Japanese version. Text is printed into the
 * video queue. Bytes from $40 on are tiles; smaller ones go through a table in
 * ROM and are another tile or a command (enum below). */
#include "game.h"
#include "funcs.h"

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

/* name tables are 30 rows high but 32 rows apart */
u16 cursor_address(void) {
    u8 top = ((ppu_ctrl & 2) << 6 | scroll_y >> 1) + 8;    /* in quarter tiles */
    u8 down = (cursor_y + 1) * 4;
    u8 y = top + down;
    int overflow = ~(top ^ down) & (top ^ y) & 0x80;
    if (!overflow) y -= 8;
    u8 x = ((ppu_ctrl & 1) << 5 | scroll_x >> 3) + cursor_x;
    return 0x2000 | (y & 0x80) << 4 | (y & 0x7C) << 3 | (x & 0x20) << 5 | (x & 0x1F);
}

ENTRY(f_30_C9D7, .keeps = X) {
    u16 a = cursor_address();
    ram[0x78] = a >> 8;
    ram[0x79] = a;
}

static u8 *queue_at(u8 i) { return &vram_queue[i]; }

static void start_command(void) {
    vram_index = at;
    *queue_at(at++) = VRAM_ROW;
    *queue_at(at++) = 0;
    *queue_at(at++) = address >> 8;
    *queue_at(at++) = address;
}

static int command_is_empty(void) { return !*queue_at(vram_index + 1); }

static void put(u8 tile) {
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

/* (The variables below are only temporary, but battles still see them.) */
static void print_memory(u16 from, u8 bytes, u8 width, int marks) {
    ram[0x66] = bytes;
    ptr_a = from;
    if (bytes) {
        u32 n = 0;
        for (int i = bytes; i--;) n = n << 8 | rd(from + i);
        int first = number_text(n);
        if (!width) width = 8 - first;
        ptr_a = 0x68 + 8 - width;
        temp = ram[0x62] = 0;
        ram[0x63] = first;
    }
    u8 tile;
    for (int i = 0; decode(rd(ptr_a + i), marks, &tile) == TEXT_TILE; i++) {
        put(tile);
        if (!--width) { ram[0x67] = 0; return; }
    }
    while (--width < 0x80) put(SPACE);
    ram[0x67] = width;
}

u8 print_row(int marks) {
    struct { u16 text; u8 pos; } outer[8];
    int depth = 0;
    u8 pos = 0, command, tile;

    if (marks) cursor_y--;
    address = cursor_address();
    at = vram_index;
    text_length = 0;
    start_command();
    put_many(SPACE, text_indent);
    for (;;) {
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

/* fill up to text_width -> end of the commands */
static u8 fill_row(u8 end) {
    if (text_width > text_length) {
        put_many(SPACE, text_width - text_length);
        end = command_is_empty() ? vram_index : at;
    }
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
    *queue_at(fill_row(print_row(0))) = VRAM_END;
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
    fill_row(print_row(1));
    return finish_line();
}

u8 print_at(u16 text) {
    set_text(text);
    return print_line();
}

#define PRINT_TEMPS 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7F
ENTRY(f_30_C6D2, .keeps = A, .scratch = {PRINT_TEMPS}) { rA = print_line(); }
ENTRY(f_30_C6DB, .keeps = A, .scratch = {PRINT_TEMPS}) { rA = print_line_with_marks(); }

/* all lines of a text, then one more below it */
ENTRY(f_30_C67A, .keeps = A, .scratch = {PRINT_TEMPS}) {
    u8 end = print_line();
    while (end) end = print_line_with_marks();
    cursor_y++;
    rA = print_line();
}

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

/* The line is printed into the queue, but only its letters are sent, one by
 * one. A command that clears the row below is added for later scrolling. */
u8 type_line(void) {
    wait_vram_queue();
    vram_index = NEW_LINE;
    u8 end = print_row(0);
    if (min_text_width) {
        text_width = min_text_width;
        end = fill_row(end);
        min_text_width = 0;
    }
    vram_queue[0] = VRAM_ROW;
    vram_queue[1] = 1;
    u8 to = end;
    for (u8 from = NEW_LINE; from < end;) {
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
    rX = end;                                   /* battles still save these */
    rY = to;
    return text_end;
}

ENTRY(f_30_C707, .keeps = A | X | Y, .scratch = {PRINT_TEMPS, 0x7E}) { rA = type_line(); }

/* make room for the next line in the queue */
void remember_line(void) {
    for (int i = 0x100 - LAST_LINE; i; i--) vram_queue[LAST_LINE - 1 + i] = vram_queue[NEW_LINE - 1 + i];
}

ENTRY(f_30_C7AF, .keeps = A | X | Y) {
    if (rA != TEXT_NEXT_LINE) return;
    remember_line();
    rX = 0;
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

ENTRY(f_30_C7C1, .keeps = X, .scratch = {0x7B, 0x7F}) {
    scroll_text(rX);
    rX = NEW_LINE;
}

/* ---- a single tile ---- */
void put_tile(u8 tile) {
    wait_vram_queue();
    u16 place = cursor_address();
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

ENTRY(f_30_CAA2, .keeps = X) {
    if (message_page < 0x7F) rX = PRG_8000;
    fetch_message();
}

ALSO(f_30_C6B6, f_30_C6E8, f_30_C6EB, f_30_C6EE, f_30_C6F0, f_30_C6F9, f_30_C7D4, f_30_C80E, f_30_C83D, f_30_C84F,
     f_30_C851, f_30_C86D, f_30_C881, f_30_C883, f_30_C8A1, f_30_C8C2, f_30_C8C4, f_30_C8D4, f_30_C8E2, f_30_C909,
     f_30_C92F, f_30_C950, f_30_C9D2, f_30_CA1F, f_30_CA3D, f_30_CA5C, f_30_CA7C, f_30_CB1A, f_30_FEC3, f_30_FF19)
