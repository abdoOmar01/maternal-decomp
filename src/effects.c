/* Sound effects. Four can run at the same time, one of each kind; while one
 * runs, the song goes on without the voice it uses. An effect is a function
 * that starts it and one that is called in every frame afterwards. */
#include "sound.h"

/* The kinds, as positions in the variables. Effects for both pulse voices have
 * their own number and clock, but share the other variables with ON_PULSE. */
enum { ON_NOISE, ON_PULSE, ON_TRIANGLE = 3, ON_BOTH };

#define request (&sound_ram[0xF0])
#define running (&sound_ram[0xF8])
#define taken_by (&sound_ram[0xC7])     /* voice_taken, counted from the noise */
#define interval (&sound_ram[0xD5])     /* frames per step */
#define clock (&sound_ram[0xDA])
#define step (&sound_ram[0xDF])         /* three numbers for the effects' own use */
#define stage (&sound_ram[0xE3])
#define value (&sound_ram[0xE7])

/* Values for the 4 registers of a voice. The names of the sets are only offsets. */
#define SETS 0x8100

static void set_voice(int v, u8 set) {
    for (int i = 0; i < 4; i++) wr(VOICE(v, i), rd(SETS + set + i));
}

static int voice_of(int kind) {
    return kind == ON_NOISE ? NOISE : kind == ON_TRIANGLE ? TRIANGLE : PULSE_1;
}

static void begin(int kind, u8 number, u8 frames, u8 set) {
    interval[kind] = frames;
    taken_by[kind] = kind;
    set_voice(voice_of(kind), set);
    running[kind] = number;
    clock[kind] = 0;
    step[kind] = stage[kind] = value[kind] = 0;
    voices_freed = 0;
}

/* -> it is time for the next step */
static int due(int kind) {
    if (++clock[kind] != interval[kind]) return 0;
    clock[kind] = 0;
    return 1;
}

/* ---- noise ---- */
static void noise_volume(u8 v) { wr(VOICE(NOISE, VOLUME), v); }
static void noise_period(u8 p) { wr(VOICE(NOISE, PERIOD), p); }

static void end_noise(void) {
    running[ON_NOISE] = 0;
    noise_volume(SILENT);
}

/* lists of half bytes in the fixed bank, one for each frame */
static u8 from_list(u16 list) {
    u8 both = rd(list + (step[ON_NOISE] >> 1));
    return step[ON_NOISE] & 1 ? both & 0x0F : both >> 4;
}

static void play_lists(u16 periods, u16 volumes) {
    if (due(ON_NOISE)) { end_noise(); return; }
    noise_period(from_list(periods));
    noise_volume(from_list(volumes) | SILENT);
    step[ON_NOISE]++;
}

static void begin_noise(u8 number, u8 frames, u8 set) { begin(ON_NOISE, number, frames, set); }

static void noise_once(void) { if (due(ON_NOISE)) end_noise(); }

static void start_noise_1(void) { begin_noise(1, 0x10, 0x08); }
static void noise_1(void) { play_lists(0xC181, 0xC189); }

static void start_noise_2(void) { begin_noise(2, 0x40, 0x08); }
static void noise_2(void) { play_lists(0xC1B1, 0xC1D1); }

/* waits a bit, then falls again and again, each time a bit higher; ends with noise 2 */
static void start_noise_3(void) {
    begin_noise(3, 5, 0x0C);
    step[ON_NOISE] = rd(SETS + 0x0E);
}
static void noise_3(void) {
    int now = due(ON_NOISE);
    if (value[ON_NOISE] != 2) {
        if (now) value[ON_NOISE]++;
    } else if (!now) {
        noise_period(++step[ON_NOISE]);
    } else {
        step[ON_NOISE] -= 3;
        if (++stage[ON_NOISE] == 15) start_noise_2();
    }
}

/* gets louder */
static void start_noise_4(void) { begin_noise(4, 3, 0x10); }
static void noise_4(void) {
    if (!due(ON_NOISE)) return;
    u8 v = ++step[ON_NOISE] | SILENT;
    noise_volume(v);
    if (v == SILENT) end_noise();
}

static void start_noise_5(void) { begin_noise(5, 0x20, 0x08); }
static void noise_5(void) { play_lists(0xC191, 0xC1A1); }

static void start_noise_6(void) {
    begin_noise(6, 6, 0x18);
    step[ON_NOISE] = rd(SETS + 0x1A);
    stage[ON_NOISE] = rd(SETS + 0x18);
}
static void noise_6(void) {
    if (!due(ON_NOISE)) return;
    step[ON_NOISE]++;
    if (++stage[ON_NOISE] == 0x19) { end_noise(); return; }
    noise_volume(stage[ON_NOISE]);
    noise_period(step[ON_NOISE]);
}

/* a random pitch, together with triangle 2 */
static void start_noise_7(void) {
    begin_noise(7, 4, 0x14);
    request[ON_TRIANGLE] = 2;
    noise_period(noise_bits[0] & 7);
}

/* four times the same */
static void start_noise_8(void) { begin_noise(8, 12, 0x14); }
static void noise_8(void) {
    if (!due(ON_NOISE)) return;
    set_voice(NOISE, 0x14);
    if (++step[ON_NOISE] == 4) end_noise();
}

/* falls, then fades */
static void start_noise_9(void) { begin_noise(9, 8, 0x04); }
static void noise_9(void) {
    if (!due(ON_NOISE)) return;
    u8 at = step[ON_NOISE]++;
    if (at < 16) noise_period(at);
    else if (at == 40) end_noise();
    else if (at == 16 || at == 24 || at == 32) {
        noise_volume(at == 16 ? 0x33 : at == 24 ? 0x32 : 0x31);
        noise_period(15);
    }
}

static void start_noise_10(void) { begin_noise(10, 0x30, 0x1C); }

/* ---- both pulse voices ---- */
static void pulse_volume(u8 v) { wr(VOICE(PULSE_1, VOLUME), v); }
static void pulse_period(u8 p) { wr(VOICE(PULSE_1, PERIOD), p); }

static void end_pulse(void) {
    pulse_volume(SILENT);
    voice_taken[PULSE_1] = running[ON_PULSE] = 0;
    voices_freed++;
}

static void end_both(void) {
    end_pulse();
    wr(VOICE(PULSE_2, VOLUME), SILENT);
    voice_taken[PULSE_2] = sound_ram[0xFA] = 0;
    voices_freed++;
    running[ON_BOTH] = 0;
    wr(VOICE(PULSE_1, SWEEP), NO_SWEEP);
    wr(VOICE(PULSE_2, SWEEP), NO_SWEEP);
}

static void begin_both(u8 number, u8 frames, u8 set_1, u8 set_2) {
    set_voice(PULSE_1, set_1);
    interval[ON_BOTH] = frames;
    set_voice(PULSE_2, set_2);
    running[ON_BOTH] = number;
    voice_taken[PULSE_1] = PULSE_1 + 1;
    voice_taken[PULSE_2] = PULSE_2 + 1;
    clock[ON_BOTH] = running[ON_PULSE] = 0;
    step[ON_PULSE] = stage[ON_PULSE] = value[ON_PULSE] = 0;
    voices_freed = 0;
}

static void both_volumes(u8 v) {
    pulse_volume(v);
    wr(VOICE(PULSE_2, VOLUME), v);
}

/* swells and fades, trembling */
static void start_both_1(void) {
    begin_both(1, 10, 0x24, 0x20);
    step[ON_PULSE] = rd(SETS + 0x20);
}
static void both_1(void) {
    if (!due(ON_BOTH)) {
        pulse_period(clock[ON_BOTH] & 1 ? 0x1A : 0x1B);
        return;
    }
    if (!stage[ON_PULSE]) step[ON_PULSE]++;
    else if (!--step[ON_PULSE]) step[ON_PULSE]++;
    u8 v = step[ON_PULSE];
    if (v == 0xB0) { end_both(); return; }
    both_volumes(v);
    if (v == 0xBF) stage[ON_PULSE]++;
}

static void start_both_2(void) { begin_both(2, 3, 0x2C, 0x28); }
static void start_both_3(void) { begin_both(3, 8, 0x30, 0x34); }

static void tremble(void) {
    static const s8 wave[8] = {0, 1, 2, 1, 0, -1, -2, -1};
    s8 offset = wave[++stage[ON_PULSE] & 7];
    pulse_period(rd(SETS + 0x2A) + offset);
    wr(VOICE(PULSE_2, PERIOD), rd(SETS + 0x2E) + offset);
}

static void swell(void) {
    tremble();
    if (!due(ON_BOTH)) { tremble(); return; }
    u8 v = ++step[ON_PULSE];
    if (v == 18) end_both();
    else both_volumes(0xB0 | (v < 14 ? v : 14));
}

/* ---- pulse 1 ---- */
#define PULSE_SWEEPS 0x80FA
#define ARPEGGIO_VOLUMES 0x87E5
#define ARPEGGIOS 0x87EE
#define DESCENT 0x8830
#define FLICKER 0x85AB
#define TRILL_PERIODS 0x8999
#define TRILL_VOLUMES 0x89A1

static void begin_pulse(u8 number, u8 frames, u8 set) { begin(ON_PULSE, number, frames, set); }

static void pulse_once(void) { if (due(ON_PULSE)) end_pulse(); }

/* three tones, each with its own sweeps */
static void start_pulse_1(void) { begin_pulse(1, 8, 0x6C); }
static void pulse_1(void) {
    if (!due(ON_PULSE)) {
        if (value[ON_PULSE] != 2) { value[ON_PULSE]++; return; }
        value[ON_PULSE] = 0;
        wr(VOICE(PULSE_1, SWEEP), rd(PULSE_SWEEPS + stage[ON_PULSE]++));
        return;
    }
    stage[ON_PULSE] = 0;
    if (step[ON_PULSE] == 2) end_pulse();
    else if (step[ON_PULSE] < 2) set_voice(PULSE_1, step[ON_PULSE]++ ? 0x74 : 0x70);
}

/* Arpeggios: 8 tones from a list, each softer than the last one. stage = their
 * position in the list */
static void begin_arpeggio(u8 number, u8 frames, u8 set, u8 from) {
    begin_pulse(number, frames, set);
    stage[ON_PULSE] = from;
}
static void arpeggio(u8 set) {
    if (!due(ON_PULSE)) return;
    set_voice(PULSE_1, set);
    pulse_period(rd(ARPEGGIOS + (u8)(stage[ON_PULSE] + step[ON_PULSE])));
    u8 v = rd(ARPEGGIO_VOLUMES + step[ON_PULSE]);
    pulse_volume(v);
    if (v) step[ON_PULSE]++;
    else end_pulse();
}
static void start_pulse_2(void) { begin_arpeggio(2, 6, 0x60, 0); }
static void pulse_2(void) { arpeggio(0x60); }
static void start_pulse_3(void) { begin_arpeggio(3, 6, 0x58, 0x10); }
static void pulse_3(void) { arpeggio(0x58); }
static void start_pulse_7(void) { begin_arpeggio(7, 5, 0x5C, 0x08); }
static void pulse_7(void) { arpeggio(0x5C); }
static void start_pulse_16(void) { begin_arpeggio(16, 0x10, 0x3C, 0x18); }
static void pulse_16(void) { arpeggio(0x3C); }

static void start_pulse_4(void) { begin_pulse(4, 0x10, 0x8C); }

/* the cursor; it does not interrupt number 7 */
static void start_pulse_5(void) { if (running[ON_PULSE] != 7) begin_pulse(5, 3, 0x4C); }
static void pulse_5(void) {
    if (!due(ON_PULSE)) return;
    if (++step[ON_PULSE] == 2) end_pulse();
    else set_voice(PULSE_1, 0x50);
}

/* four tones upwards */
static void start_pulse_6(void) {
    begin_pulse(6, 4, 0x54);
    step[ON_PULSE] = rd(SETS + 0x56);
}
static void pulse_6(void) {
    if (!due(ON_PULSE)) return;
    if (++stage[ON_PULSE] == 5) { end_pulse(); return; }
    value[ON_PULSE] = step[ON_PULSE] >> 3;
    step[ON_PULSE] -= value[ON_PULSE] + 1;
    pulse_period(step[ON_PULSE]);
    wr(VOICE(PULSE_1, LENGTH), 0x28);
}

/* a siren: two tones that slide up in turns, later faster */
static void start_pulse_8(void) {
    begin_pulse(8, 15, 0x44);
    value[ON_PULSE] = rd(SETS + 0x46);
}
static void start_pulse_17(void) {      /* with a song at the end */
    song_after_effect++;
    start_pulse_8();
    running[ON_PULSE] = 17;
}
static void pulse_8(void) {
    if (!due(ON_PULSE)) {
        value[ON_PULSE] -= 2;
        pulse_period(value[ON_PULSE]);
        return;
    }
    stage[ON_PULSE]++;
    if (stage[ON_PULSE] == 36) {
        if (song_after_effect) {
            song_after_effect = 0;
            music_request = 0x25;
        }
        end_pulse();
        return;
    }
    if (stage[ON_PULSE] == 8) interval[ON_PULSE] = 2;
    u8 set = stage[ON_PULSE] & 1 ? 0x48 : 0x44;
    set_voice(PULSE_1, set);
    value[ON_PULSE] = rd(SETS + set + 2);
}

static void start_pulse_9(void) { begin_pulse(9, 4, 0x40); }
static void pulse_9(void) {
    if (!due(ON_PULSE)) return;
    u8 p = rd(DESCENT + step[ON_PULSE]++);
    if (!p) { end_pulse(); return; }
    pulse_period(p);
    wr(VOICE(PULSE_1, LENGTH), 0x88);
}

static void start_pulse_10(void) { begin_pulse(10, 4, 0x64); }
static void pulse_10(void) {
    if (!due(ON_PULSE)) return;
    u8 at = ++step[ON_PULSE];
    if (at == 1) set_voice(PULSE_1, 0x68);
    else if (at == 4) end_pulse();
}

/* counts frames itself; the interval is what the original happened to leave there */
static void start_pulse_11(void) { begin_pulse(11, 0x85, 0x78); }
static void pulse_11(void) {
    if (stage[ON_PULSE]) {
        if (++step[ON_PULSE] == 22) end_pulse();
        return;
    }
    pulse_volume(rd(FLICKER + (step[ON_PULSE] & 3)));
    if (++step[ON_PULSE] == 8) {
        stage[ON_PULSE]++;
        set_voice(PULSE_1, 0x7C);
    }
}

static void start_pulse_12(void) { begin_pulse(12, 6, 0x80); }
static void pulse_12(void) {
    if (!due(ON_PULSE)) return;
    u8 at = ++step[ON_PULSE];
    if (at == 1) set_voice(PULSE_1, 0x84);
    else if (at == 2) set_voice(PULSE_1, 0x88);
    else if (at == 3) end_pulse();
}

static void start_pulse_13(void) { begin_pulse(13, 2, 0x90); }
/* a letter appears; it does not interrupt number 7 */
static void start_pulse_14(void) { if (running[ON_PULSE] != 7) begin_pulse(14, 2, 0x94); }
static void start_pulse_15(void) { begin_pulse(15, 10, 0x98); }

/* 8 tones again and again, softer each time */
static void trill(void) {
    u8 at = step[ON_PULSE]++, v = rd(TRILL_VOLUMES + (at >> 3));
    if (!v) { end_pulse(); return; }
    pulse_volume(v);
    pulse_period(rd(TRILL_PERIODS + (at & 7)));
    wr(VOICE(PULSE_1, LENGTH), rd(SETS + 0x3B));
}
static void start_pulse_18(void) {
    begin_pulse(18, 3, 0x38);
    trill();
}
static void pulse_18(void) { if (due(ON_PULSE)) trill(); }

/* ---- triangle ---- */
#define RISING_TONES 0x886B             /* 0 = an octave higher from here on, $FF = end */
#define FALLING_TONES 0x88DB

static void triangle_tone(u8 period, u8 high) {
    wr(VOICE(TRIANGLE, PERIOD), period);
    wr(VOICE(TRIANGLE, LENGTH), high);
}

static void end_triangle(void) {
    wr(VOICE(TRIANGLE, VOLUME), 0);
    voice_taken[TRIANGLE] = running[ON_TRIANGLE] = 0;
    wr(VOICE(TRIANGLE, LENGTH), 0x18);
}

static void begin_triangle(u8 number, u8 frames, u8 set) { begin(ON_TRIANGLE, number, frames, set); }

static void start_triangle_1(void) {
    begin_triangle(1, 4, 0x9C);
    stage[ON_TRIANGLE] = 8;
}
static void triangle_1(void) {
    if (!due(ON_TRIANGLE)) return;
    u8 p;
    while (!(p = rd(RISING_TONES + step[ON_TRIANGLE]))) {
        stage[ON_TRIANGLE]++;
        step[ON_TRIANGLE]++;
    }
    if (p == 0xFF) { end_triangle(); return; }
    step[ON_TRIANGLE]++;
    triangle_tone(p, stage[ON_TRIANGLE]);
}

static void start_triangle_2(void) {
    begin_triangle(2, 4, 0xA0);
    triangle_tone(noise_bits[0], 10);
}
static void triangle_2(void) { if (due(ON_TRIANGLE)) end_triangle(); }

static void start_triangle_3(void) { begin_triangle(3, 3, 0xA4); }
static void triangle_3(void) {
    if (!due(ON_TRIANGLE)) return;
    u8 p = rd(FALLING_TONES + step[ON_TRIANGLE]++);
    if (p) triangle_tone(p, rd(SETS + 0xA7));
    else end_triangle();
}

static void start_triangle_4(void) { begin_triangle(4, 8, 0xA8); }
static void triangle_4(void) {
    if (!due(ON_TRIANGLE)) return;
    if (++step[ON_TRIANGLE] == 2) end_triangle();
    else set_voice(TRIANGLE, 0xAC);
}

/* ---- each frame ---- */
typedef struct { void (*start)(void), (*go_on)(void); } Effect;
static const Effect noise_effects[] = {
    {start_noise_1, noise_1}, {start_noise_2, noise_2}, {start_noise_3, noise_3}, {start_noise_4, noise_4},
    {start_noise_5, noise_5}, {start_noise_6, noise_6}, {start_noise_7, noise_once}, {start_noise_8, noise_8},
    {start_noise_9, noise_9}, {start_noise_10, noise_once},
};
static const Effect pulse_effects[] = {
    {start_pulse_1, pulse_1}, {start_pulse_2, pulse_2}, {start_pulse_3, pulse_3}, {start_pulse_4, pulse_once},
    {start_pulse_5, pulse_5}, {start_pulse_6, pulse_6}, {start_pulse_7, pulse_7}, {start_pulse_8, pulse_8},
    {start_pulse_9, pulse_9}, {start_pulse_10, pulse_10}, {start_pulse_11, pulse_11}, {start_pulse_12, pulse_12},
    {start_pulse_13, pulse_once}, {start_pulse_14, pulse_once}, {start_pulse_15, pulse_once}, {start_pulse_16, pulse_16},
    {start_pulse_17, pulse_8}, {start_pulse_18, pulse_18},
};
static const Effect triangle_effects[] = {
    {start_triangle_1, triangle_1}, {start_triangle_2, triangle_2}, {start_triangle_3, triangle_3},
    {start_triangle_4, triangle_4},
};
static const Effect both_effects[] = {{start_both_1, both_1}, {start_both_2, swell}, {start_both_3, swell}};

#define COUNT(a) (sizeof (a) / sizeof *(a))

/* A new effect replaces the one that is running. */
static void play_kind(int kind, const Effect *effects, u8 count) {
    u8 new = request[kind], old = running[kind];
    if (new) {
        if (new <= count) effects[new - 1].start();
    } else if (old && old <= count) effects[old - 1].go_on();
}

void play_effects(void) {
    play_kind(ON_NOISE, noise_effects, COUNT(noise_effects));
    play_kind(ON_BOTH, both_effects, COUNT(both_effects));
    play_kind(ON_TRIANGLE, triangle_effects, COUNT(triangle_effects));
    if (!running[ON_BOTH]) play_kind(ON_PULSE, pulse_effects, COUNT(pulse_effects));
}

/* and what music.c replaces in this bank */
ALSO(f_28_8095, f_28_8099, f_28_809D, f_28_80A1, f_28_80A3, f_28_80BC, f_28_80D3, f_28_81B0, f_28_81B8, f_28_81C0,
     f_28_81CD, f_28_81D3, f_28_8216, f_28_8237, f_28_8248, f_28_8299, f_28_829C, f_28_829F, f_28_82A1, f_28_82A8,
     f_28_82C6, f_28_82DC, f_28_8314, f_28_8320, f_28_8321, f_28_8328, f_28_832F, f_28_8346, f_28_8356, f_28_835C,
     f_28_836F, f_28_8374, f_28_8393, f_28_83A0, f_28_83A1, f_28_83D2, f_28_83D5, f_28_83D6, f_28_83DC, f_28_83E3,
     f_28_83FA, f_28_8401, f_28_8410, f_28_8415, f_28_841F, f_28_8420, f_28_8427, f_28_843A, f_28_8441, f_28_8450,
     f_28_845C, f_28_847C, f_28_847D, f_28_8484, f_28_84BC, f_28_84DD, f_28_84EF, f_28_84F6, f_28_8508, f_28_8509,
     f_28_8542, f_28_854D, f_28_8556, f_28_8559, f_28_857E, f_28_859B, f_28_85A4, f_28_85AF, f_28_85DF, f_28_85E6,
     f_28_85EB, f_28_85F2, f_28_860D, f_28_8610, f_28_861A, f_28_861E, f_28_866D, f_28_866E, f_28_867C, f_28_8683,
     f_28_8688, f_28_8698, f_28_8699, f_28_86A0, f_28_86C4, f_28_86CB, f_28_870E, f_28_870F, f_28_8726, f_28_875B,
     f_28_875E, f_28_8769, f_28_8772, f_28_877B, f_28_877E, f_28_877F, f_28_8786, f_28_87A8, f_28_87A9, f_28_87B7,
     f_28_87E1, f_28_87E4, f_28_880E, f_28_8829, f_28_8840, f_28_884E, f_28_885E, f_28_887E, f_28_88A3, f_28_88B0,
     f_28_88B3, f_28_88B4, f_28_88B9, f_28_88BA, f_28_88D4, f_28_88E5, f_28_88EC, f_28_8911, f_28_8962, f_28_896C,
     f_28_8971, f_28_8995, f_28_89CC, f_28_8A33, f_28_8ACC, f_28_8AEC, f_28_8B70, f_28_8BA0, f_28_8BA1, f_28_8C14,
     f_28_8C39, f_28_8C53, f_28_8C78, f_28_8C85, f_28_8C88, f_28_8C95, f_28_8E26, f_28_8E3E, f_28_8E7C)
