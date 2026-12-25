/* Sound: music.c plays the songs, effects.c everything else. Both run once per
 * frame, at the end of the frame interrupt. Their variables are in sound_ram. */
#ifndef SOUND_H
#define SOUND_H
#include "game.h"

/* registers: 4 for each voice. The triangle has its length in place of the volume. */
enum { PULSE_1, PULSE_2, TRIANGLE, NOISE, VOICES };
enum { VOLUME, SWEEP, PERIOD, LENGTH };         /* LENGTH also has the high bits of the period */
#define VOICE(v, r) (0x4000 + (v) * 4 + (r))
enum { SAMPLE_RATE = 0x4010, SAMPLE_LEVEL, SAMPLE_START, SAMPLE_SIZE, FRAME_COUNTER = 0x4017 };
#define SILENT 0x10                     /* volume 0, for the pulse voices and the noise */
#define NO_SWEEP 0x7F

/* shared by both */
#define voice_period (&sound_ram[0x80])         /* 4 bytes for each voice, low and high first */
#define voices_freed sound_ram[0x8A]    /* an effect has ended: 1 = pulse 1, 2 = both */
#define song_after_effect sound_ram[0x8B]
#define voice_taken (&sound_ram[0xC8])  /* by an effect; not used for the noise */
#define noise_effect sound_ram[0xF8]    /* running now */
#define no_samples sound_ram[0xF7]
#define noise_bits ((u8 *)&ram[0xBB])   /* 2 bytes, new ones in each frame */

void play_effects(void);


#endif
