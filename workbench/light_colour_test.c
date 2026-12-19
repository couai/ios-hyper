/* The light sensor's colour for True Tone (userland/userland/src/light_colour.h). */
#include <math.h>
#include <stdio.h>

#include "light_colour.h"

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
	printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the temperature back from x and y (McCamy 1992) */
static double
temperature(const double xyz[3])
{
	double sum = xyz[0] + xyz[1] + xyz[2], x = xyz[0] / sum, y = xyz[1] / sum, n = (x - 0.3320) / (0.1858 - y);

	return ((449 * n + 3525) * n + 6823.3) * n + 5520.33;
}

int
main(void)
{
	/* known points of the curve (CIE 1931) */
	static const struct { int kelvin; double x, y; } known[] = {
		{ 2000, 0.5267, 0.4133 }, { 2856, 0.4476, 0.4074 }, { 4000, 0.3805, 0.3768 }, { 5000, 0.3451, 0.3516 },
		{ 6500, 0.3135, 0.3237 }, { 10000, 0.2807, 0.2884 },
	};
	double xyz[3], before = 0;

	for (unsigned i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
		double x, y;

		light_chromaticity(known[i].kelvin, &x, &y);
		CHECK(fabs(x - known[i].x) < 0.002 && fabs(y - known[i].y) < 0.002, "%d K: %f %f", known[i].kelvin, x, y);
	}
	for (int k = LIGHT_KELVIN_MIN; k <= LIGHT_KELVIN_MAX; k += 50) {
		light_xyz(300, k, xyz);
		CHECK(xyz[0] > 0 && xyz[1] == 300 && xyz[2] > 0, "%d K: %f %f %f", k, xyz[0], xyz[1], xyz[2]);
		CHECK(xyz[2] > before, "the colder the light the more blue: %d K: %f after %f", k, xyz[2], before);
		before = xyz[2];
		if (k >= 2500 && k <= 9000) {
			CHECK(fabs(temperature(xyz) - k) < k * 0.02, "%d K comes back as %f", k, temperature(xyz));
		}
	}
	light_xyz(0, 4000, xyz);
	CHECK(xyz[1] > 0 && fabs(temperature(xyz) - 4000) < 80, "dark: %f %f %f", xyz[0], xyz[1], xyz[2]);

	/* samples of the phone's */
	CHECK(light_kelvin(12000, 4882000, LIGHT_KELVIN_DAY) == 4882, "an evening lamp");
	CHECK(light_kelvin(8000, 4501000, 4882) == 4501, "another");
	CHECK(light_kelvin(0, 2492000, 4501) == 4501, "no light: the colour it had");
	CHECK(light_kelvin(0, -1000, 4501) == 4501 && light_kelvin(300000, -1000, 4501) == 4501, "unknown: the colour it had");
	CHECK(light_kelvin(300000, 900000000, 4501) == 4501, "not a temperature");

	printf("light_colour_test: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
