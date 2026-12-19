/*
 * Who hears of awdl0's events (drivers/board/awdl_watch.h): wifip2pd and wifid both watch, in either order, and each must
 * hear everything. The rings are the kernel's own (awdl_apple80211.c), read as IO80211 reads them.
 */
#include <stdio.h>

#include "awdl_watch.h"

#define RING 4096

static int failures;
#define CHECK(c, what) do { if (!(c)) { printf("FAIL: %s (%s:%d)\n", what, __FILE__, __LINE__); failures++; } } while (0)

static uint8_t ring[AWDL_WATCHERS + 1][RING] __attribute__((aligned(8)));
static uint32_t state[AWDL_WATCHERS + 1][2];
static char who[AWDL_WATCHERS + 1];
static unsigned woken[AWDL_WATCHERS + 1];

static void
wake(uint64_t reference[8])
{
	woken[reference[0]]++;
}

static int
opened(struct awdl_watch *w, unsigned i)
{
	return awdl_watch_open(w, &who[i], ring[i], RING, state[i]);
}

/* the next event in I's ring, 0: none */
static uint32_t
next(unsigned i)
{
	struct a80211_ring r = { .buf = ring[i], .size = RING, .state = state[i] };
	uint8_t payload[A80211_RING_MAX_PAYLOAD];
	uint32_t event = 0, length = 0;
	char name[16];

	return a80211_ring_take(&r, &event, name, payload, &length, sizeof(payload)) == 1 ? event : 0;
}

static void
both_hear(unsigned first, unsigned second)
{
	struct awdl_watch w = { .wake = wake };
	const uint64_t of_first[8] = { first }, of_second[8] = { second };

	memset(woken, 0, sizeof(woken));
	CHECK(opened(&w, first) == 0 && opened(&w, second) == 0, "both have a place");
	CHECK(awdl_watch_start(&w, &who[first], true) == 0, "the first watches");
	awdl_watch_arm(&w, &who[first], of_first);
	awdl_watch_post(&w, NULL, 46, "awdl0", NULL, 0);
	CHECK(awdl_watch_start(&w, &who[second], true) == 0, "the second watches");
	awdl_watch_arm(&w, &who[second], of_second);
	CHECK(awdl_watch_count(&w) == 2, "two watch");
	awdl_watch_post(&w, &who[second], 47, "awdl0", "now", 3);
	awdl_watch_post(&w, NULL, 48, "awdl0", "all", 3);
	CHECK(next(first) == 46 && next(first) == 48 && next(first) == 0, "the first still hears, and not what was the second's");
	CHECK(next(second) == 47 && next(second) == 48 && next(second) == 0, "the second hears from its own start on");
	CHECK(woken[first] == 2 && woken[second] == 2, "each is woken for its own");

	awdl_watch_close(&w, &who[second]);
	awdl_watch_post(&w, NULL, 46, "awdl0", NULL, 0);
	CHECK(next(first) == 46 && next(second) == 0 && woken[second] == 2, "one gone: the other hears on");
	awdl_watch_start(&w, &who[first], false);
	awdl_watch_post(&w, NULL, 46, "awdl0", NULL, 0);
	CHECK(next(first) == 0 && awdl_watch_count(&w) == 0, "stopped");
}

int
main(void)
{
	struct awdl_watch w = { .wake = wake };
	const uint64_t reference[8] = { 0 };

	both_hear(0, 1);
	both_hear(1, 0);

	/* one that does not read does not take the others' events with it */
	CHECK(opened(&w, 0) == 0 && opened(&w, 1) == 0, "open");
	awdl_watch_start(&w, &who[0], true);
	awdl_watch_start(&w, &who[1], true);
	for (unsigned i = 0; i < 500; i++) {
		awdl_watch_post(&w, NULL, 46, "awdl0", NULL, 0);
		CHECK(next(1) == 46, "read at once");
	}
	CHECK(w.dropped > 0 && w.dropped < 500, "the full ring's events are counted");

	/* an event that came before the wake-up was given is told with it */
	woken[0] = 0;
	awdl_watch_arm(&w, &who[0], reference);
	CHECK(woken[0] == 1, "woken for what waits");

	for (unsigned i = 2; i < AWDL_WATCHERS; i++) {
		CHECK(opened(&w, i) == 0, "room for all");
	}
	CHECK(opened(&w, AWDL_WATCHERS) == -1 && opened(&w, 0) == -1, "no more than that, none twice");
	CHECK(awdl_watch_start(&w, &who[AWDL_WATCHERS], true) == -1, "a stranger does not watch");
	awdl_watch_close(&w, &who[2]);
	CHECK(opened(&w, AWDL_WATCHERS) == 0, "a place given back is used again");

	if (failures == 0) {
		printf("awdl_watch_test: ok\n");
	}
	return failures != 0;
}
