/*
 * The colour of the light around the phone, as iOS wants it of an iPhone's light sensor (hid_hub.h, for True Tone): the
 * sensor hub gives the brightness in lux and the colour temperature in kelvin; CoreBrightness reads CIE XYZ, Y in lux.
 * Plain C, tested on the host: workbench/light_colour_test.c.
 */
#ifndef HAKIOS_LIGHT_COLOUR_H
#define HAKIOS_LIGHT_COLOUR_H

#include <stdbool.h>

#define LIGHT_KELVIN_MIN        1700    /* the curve below is for 1667 K (a candle: 1900) to 25000 K (a blue sky) */
#define LIGHT_KELVIN_MAX        20000
#define LIGHT_KELVIN_DAY        6504    /* daylight, D65: what the display shows white as; nothing to adapt to */
#define LIGHT_LUX_FOR_COLOUR    2000    /* thousandths of a lux: in less light the sensor's colour is a guess */

/* the light's x and y: a glowing body's of that temperature (the cubic fits of Kim and others, 2002) */
static inline void
light_chromaticity(double kelvin, double *x, double *y)
{
	double t = 1000 / kelvin, a;

	if (kelvin < 4000) {
		a = ((-0.2661239 * t - 0.2343589) * t + 0.8776956) * t + 0.179910;
	} else {
		a = ((-3.0258469 * t + 2.1070379) * t + 0.2226347) * t + 0.240390;
	}
	*x = a;
	if (kelvin < 2222) {
		*y = ((-1.1063814 * a - 1.34811020) * a + 2.18555832) * a - 0.20219683;
	} else if (kelvin < 4000) {
		*y = ((-0.9549476 * a - 1.37418593) * a + 2.09137015) * a - 0.16748867;
	} else {
		*y = ((3.0817580 * a - 5.87338670) * a + 3.75112997) * a - 0.37001483;
	}
}

/*
 * The temperature to go by: the sensor's, if it is one and there is light enough to tell, else the last one that was
 * (LIGHT_KELVIN_DAY before the first). MILLILUX and MILLIKELVIN as the kernel gives them; the sensor says -1 K for "unknown".
 */
static inline int
light_kelvin(long long millilux, long long millikelvin, int last)
{
	long long kelvin = millikelvin / 1000;

	if (millilux < LIGHT_LUX_FOR_COLOUR || kelvin < LIGHT_KELVIN_MIN || kelvin > LIGHT_KELVIN_MAX) {
		return last;
	}
	return (int)kelvin;
}

/* X, Y and Z of so many lux of that light. In the dark a tenth of a lux: the colour stays told, none is 0, 0, 0. */
static inline void
light_xyz(double lux, int kelvin, double xyz[3])
{
	double x, y, big = lux > 0.1 ? lux : 0.1;

	light_chromaticity(kelvin, &x, &y);
	xyz[0] = big * x / y;
	xyz[1] = big;
	xyz[2] = big * (1 - x - y) / y;
}

#endif /* HAKIOS_LIGHT_COLOUR_H */
