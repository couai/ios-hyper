/*
 * The arithmetic of drivers/board/haptic_feel.h: how strong and how sharp a waveform of Darwin's is.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "haptic_feel.h"

#define PI 3.14159265358979323846

static unsigned wrong;

static void
check(const char *what, int ok)
{
	printf("%-48s %s\n", what, ok ? "ok" : "WRONG");
	wrong += !ok;
}

/* `ms' of a sine of `hz' dying away (or not), at 48000 samples a second */
static unsigned
pitch_of(double hz, double ms, double size, double decay)
{
	struct feel_pitch p = { 0 };

	for (unsigned i = 0; i < 48 * ms; i++) {
		feel_pitch_add(&p, (int)(size * exp(-decay * i / 48000) * sin(2 * PI * hz * i / 48000)));
	}
	return feel_pitch_hz(&p, 48000);
}

int
main(void)
{
	unsigned last = 0, worst = 0;
	int falls = 0, near = 1;

	check("the loudest is not weakened", feel_attenuation(32768) == 0 && feel_attenuation(65535) == 0);
	check("silence is the weakest", feel_attenuation(0) == FEEL_MOST_QUARTER_DB);
	for (unsigned peak = 32768; peak > 0; peak--) {
		unsigned now = feel_attenuation(peak);

		falls += now < last;
		last = now;
		if (peak > 600) {
			double exact = -0.65 * 20 * log10(peak / 32768.0) * 4;

			worst = fabs(exact - now) > worst ? (unsigned)fabs(exact - now) : worst;
		}
	}
	check("weaker is never played stronger", falls == 0);
	check("within half a dB of strength^0.65", worst < 2);
	check("what iOS was seen to ask for is told apart", feel_attenuation(852) > feel_attenuation(4124) + 8 &&
	    feel_attenuation(4124) > feel_attenuation(8987) + 8 && feel_attenuation(8987) > feel_attenuation(21334) + 8 &&
	    feel_attenuation(852) < FEEL_MOST_QUARTER_DB);

	for (double hz = 80; hz <= 260; hz += 15) {
		unsigned heard = pitch_of(hz, 30, 20000, 0), dying = pitch_of(hz, 30, 20000, 40);

		near &= fabs(heard - hz) < hz * 0.06 && fabs(dying - hz) < hz * 0.08;
	}
	check("the pitch of 80 to 260 Hz", near);
	check("of a quiet one too", fabs(pitch_of(170, 20, 800, 0) - 170.0) < 12);
	check("not known from half a wave", pitch_of(80, 5.3, 20000, 0) == 0);
	near = 1;
	for (double hz = 80; hz <= 260; hz += 15) {             /* one wave and no more: one passage */
		near &= fabs(pitch_of(hz, 900 / hz, 32000, 0) - hz) < hz * 0.08;
	}
	check("from a single wave", near);
	check("nor from silence", pitch_of(170, 20, 0, 0) == 0);
	return wrong != 0;
}
