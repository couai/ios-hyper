/*
 * How a haptic of Darwin's is meant to feel, from the waveform it plays: how strong (its peak) and how sharp (its pitch:
 * Core Haptics' sharpness is heard as a higher one). Whole numbers only, no state of a chip's: what a driver does with it
 * is the driver's (haptic_cs40l26.c). Tested by workbench/haptic_feel_test.c.
 *
 * The idea -- a level that follows the strength less than evenly, so that a light tap is still felt, and short for sharp,
 * long for dull -- is the haptic router's of OneiOS (github.com/akshaynexus/OneiOS, runtime/bridges/haptics/router.rs, MIT).
 */
#ifndef BOARD_HAPTIC_FEEL_H
#define BOARD_HAPTIC_FEEL_H

#define FEEL_FULL               32768u          /* a sample's most */
#define FEEL_MOST_QUARTER_DB    96u             /* the weakest a haptic is played: 24 dB under the strongest */

/* log2(FEEL_FULL / peak) in 256ths: 0 for the loudest, straight lines between the powers of two */
static inline unsigned
feel_octaves(unsigned peak)
{
	unsigned whole = 0;

	if (peak == 0) {
		peak = 1;
	}
	if (peak >= FEEL_FULL) {
		return 0;
	}
	while ((peak << whole) < FEEL_FULL) {
		whole++;
	}
	/* (peak << whole is in FEEL_FULL .. 2 * FEEL_FULL - 1) */
	return whole * 256 - ((peak << whole) - FEEL_FULL) * 256 / FEEL_FULL;
}

/* How much weaker than the strongest, in quarters of a dB: strength^0.65, so 0.65 * 6.02 dB for each halving */
static inline unsigned
feel_attenuation(unsigned peak)
{
	unsigned quarter_db = feel_octaves(peak) * 1565 / (256 * 100);

	return quarter_db > FEEL_MOST_QUARTER_DB ? FEEL_MOST_QUARTER_DB : quarter_db;
}

/* A waveform's pitch, from how often it passes through zero. A side counts once the wave is past an eighth of its peak. */
struct feel_pitch {
	unsigned at;                            /* samples seen */
	unsigned peak;
	unsigned begun;                         /* where its first side began */
	unsigned first, last;                   /* where the first and the latest passage were */
	unsigned passages;
	int side;                               /* +1, -1; 0 before the first */
};

static inline void
feel_pitch_add(struct feel_pitch *p, int sample)
{
	unsigned size = sample < 0 ? (unsigned)-sample : (unsigned)sample;
	int side = sample < 0 ? -1 : 1;

	p->peak = size > p->peak ? size : p->peak;
	if (size > p->peak / 8 && side != p->side) {
		if (p->side != 0) {
			if (p->passages++ == 0) {
				p->first = p->at;
			}
			p->last = p->at;
		} else {
			p->begun = p->at;
		}
		p->side = side;
	}
	p->at++;
}

/*
 * in Hz at `rate' samples a second; 0: not known yet (it has not passed through zero). From one passage alone: of its
 * first side's length, half a wave (many of Darwin's taps are a single wave, 2026-12-20: there is no second passage).
 */
static inline unsigned
feel_pitch_hz(const struct feel_pitch *p, unsigned rate)
{
	if (p->passages == 1 && p->first > p->begun) {
		return rate / (2 * (p->first - p->begun));
	}
	if (p->passages < 2 || p->last <= p->first) {
		return 0;
	}
	return (p->passages - 1) * rate / (2 * (p->last - p->first));
}

#endif /* BOARD_HAPTIC_FEEL_H */
