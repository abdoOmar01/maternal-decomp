/* The music player.
 *
 * A song has a header of 10 bytes and a list of patterns for each voice. A
 * pattern is a row of these bytes:
 *   $00        end; the list has the next one
 *   $02-$7E    note: offset in the table of periods, 2 = pause
 *   $9C n      transpose; b7 = down
 *   $9E n      tempo: offset in the table of lengths
 *   $9F i v    instrument (b0-4 volume curve, b5-7 vibrato) and volume
 *   $Bn        length of the notes from here on
 *   $C0 + n    play what follows n times, up to...
 *   $FF        ...here
 *
 * The ending has a bank with its own songs. The original repeated the whole
 * player there; here it only gets other tables. */
#include "sound.h"

typedef struct {
    u16 drums;                          /* 3 bytes each: volume, period, length */
    u16 vibrato_deep, vibrato_late, vibrato, slide;
    u16 songs, more_songs;              /* offsets of their headers */
    u16 headers, more_headers, last_header;
    u16 curves;                         /* addresses of volume curves, 2 steps in a byte */
    u16 periods, lengths;
    u8 last_song;
} Player;
static const Player game_songs = {
    .drums = 0x89A7, .vibrato_deep = 0x8A85, .vibrato_late = 0x8A91, .vibrato = 0x8AB2, .slide = 0x8ABC,
    .songs = 0x90DC, .more_songs = 0x90F4, .headers = 0x910E, .more_headers = 0x91FE, .last_header = 0x92F8,
    .curves = 0x8E85, .periods = 0x8FEA, .lengths = 0x9074, .last_song = 0x32,
};
static const Player ending_songs = {
    .drums = 0x81F0, .vibrato_deep = 0x82DA, .vibrato_late = 0x82E6, .vibrato = 0x8307, .slide = 0x8311,
    .songs = 0x898F, .more_songs = 0x89A7, .headers = 0x89C3, .more_headers = 0x89C3, .last_header = 0x89CD,
    .curves = 0x86DA, .periods = 0x8890, .lengths = 0x891A, .last_song = 0x33,
};

/* ---- song numbers ---- */
#define SONG_MELODIES 1                 /* the Eight Melodies, as far as they are known */
#define SONG_ALONE 6
#define SONG_TOGETHER 7
#define SONG_ENDING_OVER 0x25
#define FIRST_OF_MORE 0x19
#define STOP_MUSIC 0x3F                 /* and all numbers above */

/* ---- state ---- */
#define header (&sound_ram[0x90])       /* its 10 bytes: */
#define transpose header[0]
#define tempo header[1]
#define pattern_list(v) (*(u16_t *)&header[2 + 2 * (v)])
#define instrument (&sound_ram[0x9A])
#define volume (&sound_ram[0x9D])
#define pattern(v) (*(u16_t *)&sound_ram[0xA0 + 2 * (v)])
#define list_position (&sound_ram[0xA8])
#define position (&sound_ram[0xAC])
#define repeat_from (&sound_ram[0xB0])
#define frames_left (&sound_ram[0xB4])
#define length (&sound_ram[0xB8])
#define repeats (&sound_ram[0xBC])
#define sweep (&sound_ram[0xC0])
#define note (&sound_ram[0xC3])
#define song_index sound_ram[0xCC]
#define curve_position (&sound_ram[0xCD])
#define vibrato_position (&sound_ram[0xD1])
#define effects_running (&sound_ram[0xF8])      /* 5 of them, then: */
#define song sound_ram[0xFD]
#define MELODIES (&sound_ram[0x6C])     /* pattern list of SONG_MELODIES: a start and 8 parts */

#define PAUSE 2
#define UNUSED 0xFF                     /* high byte of an address: the voice is silent */

/* ---- silence ---- */
static void silence_voices(void) {
    wr(SAMPLE_LEVEL, 0);
    wr(VOICE(PULSE_1, VOLUME), SILENT);
    wr(VOICE(PULSE_2, VOLUME), SILENT);
    wr(VOICE(NOISE, VOLUME), SILENT);
    wr(VOICE(TRIANGLE, VOLUME), 0);
}

static void silence_samples(void) {
    wr(SAMPLE_LEVEL, 0);
    instrument[TRIANGLE] = 0;
}

static void silence(void) {
    voice_taken[PULSE_1] = voice_taken[PULSE_2] = voice_taken[TRIANGLE] = 0;
    music_playing = voices_freed = 0;
    for (int i = 0; i < 6; i++) effects_running[i] = 0;         /* and the song */
    silence_voices();
    silence_samples();
}

/* ---- start of a song ---- */
#define MELODY_PATTERNS 0x8238
#define MELODY_UNKNOWN 0x9342

static void collect_melodies(void) {
    u8 known = event_flags[30];
    for (int i = 0; i < 8; i++) {
        u16 p = known >> i & 1 ? rd16(MELODY_PATTERNS + 2 * i) : MELODY_UNKNOWN;
        MELODIES[2 + 2 * i] = p;
        MELODIES[3 + 2 * i] = p >> 8;
    }
}

static void start_song(const Player *p, u8 n) {
    sweep[PULSE_1] = sweep[PULSE_2] = NO_SWEEP;
    silence_voices();
    silence_samples();
    song = n;
    u16 from = n == p->last_song ? p->last_header :
               n >= FIRST_OF_MORE ? p->more_headers + rd(p->more_songs + song_index) :
               p->headers + rd(p->songs + song_index);
    for (int i = 0; i < 10; i++) header[i] = rd(from + i);
    for (int v = 0; v < VOICES; v++) {
        frames_left[v] = 1;
        list_position[v] = position[v] = 0;
    }
    for (int v = 0; v < VOICES; v++) {
        u16 list = pattern_list(v);
        pattern(v) = list >> 8 == UNUSED ? UNUSED << 8 | UNUSED : rd16(list);
    }
}

/* ---- notes that go on ---- */
/* Volume curve. $F0 = silent, $FF = the volume of the instrument from here on. */
static void follow_curve(const Player *p, int v) {
    if (v > PULSE_2) return;
    u8 curve = instrument[v] & 0x1F, now;
    if (!curve) return;
    if (note[v] == PAUSE) {
        now = SILENT;
        curve_position[v]++;
    } else {
        u8 steps = rd(rd16(p->curves + 2 * (curve - 1)) + (curve_position[v] >> 1));
        if (steps == 0xFF) now = volume[v] ? volume[v] : SILENT;
        else if (steps == 0xF0) now = SILENT;
        else {
            u8 step = curve_position[v] & 1 ? steps & 0x0F : steps >> 4;
            now = (volume[v] & 0xF0) | step;
            curve_position[v]++;
        }
    }
    if (!voice_taken[v]) wr(VOICE(v, VOLUME), now);
}

/* what is added to the period now */
static u8 vibrato_offset(const Player *p, int v) {
    u8 at = vibrato_position[v], offset;
    switch (instrument[v] & 0xE0) {
    case 0x40:                          /* no vibrato: slides up at the start */
        return at < 16 ? rd(p->slide + at) : 0xF6;
    case 0x60:                          /* a bit too high */
        return 0xFE;
    case 0x80: case 0xC0:
        if (at == 49) at = 39;
        offset = note[v] == 0x46 ? 0 : rd(p->vibrato_deep + at);
        break;
    case 0xA0:
        if (at == 43) at = 33;
        offset = rd(p->vibrato_late + at);
        break;
    default:
        if (at == 10) at = 0;
        offset = rd(p->vibrato + at);
    }
    vibrato_position[v] = at;
    return offset;
}

static void vibrate(const Player *p, int v) {
    if (song == SONG_MELODIES || v == NOISE || !(instrument[v] & 0xE0)) return;
    if (note[v] != PAUSE) {
        u8 offset = vibrato_offset(p, v);
        if (!voice_taken[v]) wr(VOICE(v, PERIOD), voice_period[4 * v] + offset);
    }
    vibrato_position[v]++;
}

/* ---- new notes ---- */
static void play_drum(const Player *p, u8 n) {
    u8 sample = n >> 6;                 /* 1 or 2, or none */
    if (sample == 1 || sample == 2) {
        wr(SAMPLE_SIZE, sample == 1 ? 7 : 15);
        wr(SAMPLE_START, sample == 1 ? 0 : 2);
        if (!no_samples) {
            wr(SAMPLE_RATE, 14);
            wr(APU_STATUS, 0x0F);
            wr(SAMPLE_LEVEL, 0);
            wr(APU_STATUS, 0x1F);
        }
    }
    if (noise_effect) return;
    n &= 0x3F;
    wr(VOICE(NOISE, VOLUME), rd(p->drums + n));
    wr(VOICE(NOISE, PERIOD), rd(p->drums + n + 1));
    wr(VOICE(NOISE, LENGTH), rd(p->drums + n + 2));
}

static void play_note(const Player *p, int v, u8 n) {
    int sounds = rd(p->periods + n + 1) != 0;
    if (sounds) {
        u8 at = transpose & 0x80 ? n - (transpose & 0x7F) - 1 : n + transpose;
        voice_period[4 * v] = rd(p->periods + at + 1);
        voice_period[4 * v + 1] = rd(p->periods + at) | 8;
    }
    if (voice_taken[v] == v + 1) return;
    u8 loud = sounds ? volume[v] : v == TRIANGLE ? 0 : SILENT;
    if (v != TRIANGLE && instrument[v] & 0x1F && loud != SILENT) loud &= 0xF0;      /* the curve does it */
    wr(VOICE(v, VOLUME), loud);
    wr(VOICE(v, SWEEP), sweep[v]);
    wr(VOICE(v, PERIOD), voice_period[4 * v]);
    wr(VOICE(v, LENGTH), voice_period[4 * v + 1]);
}

/* The triangle has no volume; its instrument says how long a note sounds. */
static u8 triangle_length(u8 frames) {
    u8 fixed = instrument[TRIANGLE] & 0x1F, whole = instrument[TRIANGLE] & 0xC0;
    if (fixed) return fixed;
    if ((whole && whole != 0xC0) || !frames) return 0xFF;
    u8 quarters = (frames - 1) * 4;
    return quarters < 0x3C ? quarters : 0x3C;
}

static u8 next_byte(int v) { return rd(pattern(v) + position[v]++); }

/* -> 0 = the song is over */
static int next_pattern(int v) {
    list_position[v] += 2;
    for (;;) {
        u16 at = pattern_list(v) + list_position[v];
        pattern(v) = rd16(at);
        if (pattern(v) >> 8 == 0) return 0;
        if (pattern(v) >> 8 != 0xFF) break;
        pattern_list(v) = rd16(at + 2);         /* go on there */
        list_position[v] = 0;
    }
    position[v] = 0;
    return 1;
}

/* up to the next note -> 0 = the song is over */
static int read_pattern(const Player *p, int v) {
    curve_position[v] = vibrato_position[v] = 0;
    for (;;) {
        u8 b = next_byte(v);
        if (b == 0) {
            if (!next_pattern(v)) return 0;
        } else if (b == 0x9F) {
            instrument[v] = next_byte(v);
            volume[v] = next_byte(v);
        } else if (b == 0x9E) {
            tempo = next_byte(v);
        } else if (b == 0x9C) {
            transpose = next_byte(v);
        } else if (b == 0xFF) {
            if (repeats[v]) {
                repeats[v]--;
                position[v] = repeat_from[v];
            }
        } else if (b >= 0xC0) {
            repeats[v] = (b & 0x3F) - 1;
            repeat_from[v] = position[v];
        } else {
            if ((b & 0xB0) == 0xB0) {
                length[v] = rd(p->lengths + (u8)((b & 0x0F) + tempo));
                if (v == TRIANGLE) volume[v] = triangle_length(length[v]);
                b = next_byte(v);
            }
            note[v] = b;
            if (v == NOISE) play_drum(p, b);
            else play_note(p, v, b);
            frames_left[v] = length[v];
            return 1;
        }
    }
}

/* ---- each frame ---- */
/* after an effect: what the song has set before */
static void take_back_voices(void) {
    if (!voices_freed) return;
    for (int v = voices_freed == 1 ? PULSE_1 : PULSE_2; v >= PULSE_1; v--) {
        wr(VOICE(v, SWEEP), NO_SWEEP);
        wr(VOICE(v, PERIOD), voice_period[4 * v]);
        wr(VOICE(v, LENGTH), voice_period[4 * v + 1]);
    }
    voices_freed = 0;
}

static void play_song(const Player *p) {
    u8 n = music_request;
    if (n >= STOP_MUSIC) {
        silence();
        return;
    }
    if (n) {
        if (n == SONG_MELODIES && p == &game_songs) collect_melodies();
        music_playing = n;
        if (n == SONG_ALONE && wram[0x707] != 1) n = SONG_TOGETHER;     /* heroes in the status window */
        song_index = n - (n >= FIRST_OF_MORE ? FIRST_OF_MORE : 1);
        start_song(p, n);
    }
    if (!song) return;
    take_back_voices();
    for (int v = 0; v < VOICES; v++) {
        if (pattern(v) >> 8 == UNUSED) continue;
        if (--frames_left[v]) {
            follow_curve(p, v);
            vibrate(p, v);
        } else if (!read_pattern(p, v)) {
            silence();
            return;
        }
    }
}

static void new_noise_bits(void) {
    u8 first = noise_bits[0] & 2, second = noise_bits[1] & 2;
    sound_ram[0xFF] = first;
    u16 bits = noise_bits[0] << 8 | noise_bits[1];
    bits = (first != second) << 15 | bits >> 1;
    noise_bits[0] = bits >> 8;
    noise_bits[1] = bits;
}

static void play_frame(const Player *p) {
    wr(FRAME_COUNTER, 0xC0);
    new_noise_bits();
    if (p == &game_songs) play_effects();
    else if (music_request == SONG_ENDING_OVER) {
        silence();
        music_request = 0;
    }
    play_song(p);
    for (int i = 0xF0; i <= 0xF5; i++) sound_ram[i] = 0;        /* all requests */
}

static void start_player(void) {
    wr(APU_STATUS, 0x0F);
    noise_bits[0] = 0x55;
    sound_ram[0x86] = song_after_effect = 0;
    for (int i = 0; i < 20; i++) MELODIES[i] = rd(0x80E6 + i);
    silence();
}

ENTRY(f_28_8000, .scratch = {SOUND_TEMPS}) { play_frame(&game_songs); }
ENTRY(f_27_8000, .scratch = {SOUND_TEMPS}) { play_frame(&ending_songs); }
ENTRY(f_28_8006, .scratch = {SOUND_TEMPS}) { start_player(); }
ALSO(f_27_802E, f_27_807E, f_27_80AA, f_27_80AD, f_27_80B0, f_27_80B2, f_27_80B9, f_27_80D7, f_27_81A3, f_27_8221,
     f_27_8288, f_27_8321, f_27_8341, f_27_83C5, f_27_83F5, f_27_83F6, f_27_8469, f_27_848E, f_27_84A8, f_27_84CD,
     f_27_84DA, f_27_84DD, f_27_84EA, f_27_867B, f_27_8693, f_27_86D1)
