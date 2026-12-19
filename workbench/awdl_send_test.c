/*
 * How AWDL's frames are sent (drivers/board/awdl_send.h): the rate's steps, the window's end, a frame nobody acknowledged, and
 * several packets in one frame, read back by the engine's own reader (awdl_wire.c).
 */
#include <stdio.h>
#include <stdlib.h>

#include "awdl.h"
#include "awdl_send.h"

static int failures;
#define CHECK(c, what) do { if (!(c)) { printf("FAIL: %s (%s:%d)\n", what, __FILE__, __LINE__); failures++; } } while (0)

/* N frames; those lost, each long after the one before */
static void
results(struct awdl_rate *r, unsigned used, int acked, unsigned n, uint64_t now)
{
	while (n--) {
		awdl_rate_result(r, used, acked, now);
		now += acked ? 0 : AWDL_RATE_BURST;
	}
}

/* packets of these lengths, joined, then read back */
static void
joined(const unsigned *lengths, unsigned n)
{
	static const uint8_t self[6] = { 2, 1, 2, 3, 4, 5 };
	uint8_t eth[AWDL_JOIN_MOST][1514], next[1600];
	size_t length = 0;

	/* (exactly as long as it must be: the sanitizer sees a byte past it) */
	size_t room = 0;
	for (unsigned i = 0; i < n; i++) {
		room = i ? awdl_joined_length(room, i, lengths[i] + 26) : lengths[i] + 26;
	}
	uint8_t *air = malloc(room);

	for (unsigned i = 0; i < n; i++) {
		for (unsigned k = 0; k < lengths[i]; k++) {
			eth[i][k] = (uint8_t)(k * 7 + i * 31);
		}
		memcpy(eth[i], "\x8a\x14\xfc\x1a\x0f\xfe", 6);
		memcpy(eth[i] + 6, self, 6);
		memcpy(eth[i] + 12, "\x86\xdd", 2);
		size_t one = awdl_data_encap(eth[i], lengths[i], self, (uint16_t)(0x1230 + i), next, sizeof(next));
		CHECK(one == lengths[i] + 26, "the engine's frame is the packet and 26 bytes");
		if (i == 0) {
			memcpy(air, next, one);
			length = one;
			air[1] |= 0x08;
			continue;
		}
		/* (the sequence number in the 802.11 header differs, the rest of it must not) */
		CHECK(awdl_may_join(air, length, i, next, one), "the same neighbour: may be joined");
		length = awdl_join(air, length, i, next, one);
	}
	CHECK(length == room, "as long as foretold");

	struct awdl_msdu m[AWDL_MAX_MSDUS];
	uint16_t seq = 0;
	int retry = -1;
	CHECK(awdl_data_msdus(air, length, m, AWDL_MAX_MSDUS, &seq, &retry) == n, "the engine reads as many");
	CHECK(seq == 0x1230 && retry == (n == 1), "the first one's number; a joined frame is no repetition");
	for (unsigned i = 0; i < n; i++) {
		uint8_t back[1600];
		CHECK(awdl_msdu_ether(&m[i], back, sizeof(back)) == lengths[i] && memcmp(back, eth[i], lengths[i]) == 0, "unchanged");
	}
	free(air);
}

static void
joins(void)
{
	static const uint8_t self[6] = { 2, 1, 2, 3, 4, 5 };
	uint8_t eth[1514] = { 0x8a, 0x14, 0xfc, 0x1a, 0x0f, 0xfe }, a[4096], b[1600];

	joined((const unsigned[]){ 90 }, 1);
	joined((const unsigned[]){ 1514, 1514 }, 2);
	CHECK(awdl_joined_length(1540, 1, 1540) == 3088, "two full packets: 3,088 bytes");
	CHECK(awdl_joined_length(1540, 1, 1540) <= AWDL_JOIN_ROOM, "and there is room");
	joined((const unsigned[]){ 60, 61, 62, 63, 64, 65, 66, 67 }, 8);
	for (unsigned k = 0; k < 400; k++) {
		unsigned l[AWDL_JOIN_MOST], n = 2 + (unsigned)rand() % (AWDL_JOIN_MOST - 1);
		for (unsigned i = 0; i < n; i++) {
			l[i] = 14 + (unsigned)rand() % 400;
		}
		joined(l, n);
	}

	size_t one = awdl_data_encap(eth, 100, self, 1, a, sizeof(a));
	awdl_data_encap(eth, 100, self, 2, b, sizeof(b));
	CHECK(awdl_may_join(a, one, 1, b, one), "joined");
	CHECK(!awdl_may_join(a, one, AWDL_JOIN_MOST, b, one), "no more than eight");
	CHECK(!awdl_may_join(a, 39, 1, b, one) && !awdl_may_join(a, one, 1, b, 39), "nothing too short");
	b[9] ^= 2;
	CHECK(!awdl_may_join(a, one, 1, b, one), "another neighbour's stays out");
	b[9] ^= 2; b[0] = 0x88;
	CHECK(!awdl_may_join(a, one, 1, b, one), "a joined one is not joined again");
	b[0] = 0xd0;
	CHECK(!awdl_may_join(a, one, 1, b, one), "nor an action frame");

	struct awdl_joining j = { .room = AWDL_JOIN_ROOM };
	for (unsigned i = 0; i < 50; i++) {
		awdl_join_result(&j, 1, 1540, 0);
	}
	CHECK(j.room == AWDL_JOIN_ROOM, "single frames say nothing");
	for (unsigned i = 0; i < 6; i++) {
		awdl_join_result(&j, 2, 3088, 0);
	}
	CHECK(j.room == AWDL_JOIN_PLAIN, "the large ones never arrive: smaller");
	awdl_join_result(&j, 8, 900, 1);
	for (unsigned i = 0; i < 50; i++) {
		awdl_join_result(&j, 8, 900, 0);
		awdl_join_result(&j, 2, 3088, 0);
	}
	CHECK(j.room == AWDL_JOIN_PLAIN, "what worked once stays");
	j = (struct awdl_joining){ .room = AWDL_JOIN_PLAIN };
	for (unsigned i = 0; i < 6; i++) {
		awdl_join_result(&j, 3, 400, 0);
	}
	CHECK(j.room == 0, "none arrives: one packet a frame");
}

int
main(void)
{
	struct awdl_rate r;

	awdl_rate_start(&r, 2);
	CHECK(r.now == 0 && awdl_rate_for(&r, 1) == 0, "the firmware's own rate first");
	results(&r, 0, 1, 15, 0);
	CHECK(r.now == 0, "not up before 16");
	results(&r, 0, 1, 1, 0);
	CHECK(r.now == 1, "up after 16");
	results(&r, 1, 1, 16, 0);
	CHECK(r.now == 2, "up again");
	results(&r, 2, 1, 100, 0);
	CHECK(r.now == 2, "no higher than the highest");
	CHECK(awdl_rate_for(&r, 1) == 2 && awdl_rate_for(&r, 2) == 1 && awdl_rate_for(&r, 3) == 0, "each try slower");
	results(&r, 2, 0, 2, 1000);
	results(&r, 2, 1, 1, 1000);
	results(&r, 2, 0, 2, 1000);
	CHECK(r.now == 2, "two lost, one not, two lost: stays");
	results(&r, 2, 0, 1, 1000);
	CHECK(r.now == 1 && r.most == 2, "three in a row: down, and it may come back");
	results(&r, 1, 1, 40, 2000);
	CHECK(r.now == 1, "not up at once");
	results(&r, 2, 0, 9, 2000);
	CHECK(r.now == 1, "an older rate's losses do not count");
	results(&r, 1, 1, 1, 1000000);
	CHECK(r.now == 2, "up after a quarter of a second");
	results(&r, 2, 0, 3, 1000000);
	results(&r, 1, 1, 40, 1400000);
	CHECK(r.now == 1, "the second time it waits longer");
	results(&r, 1, 1, 1, 1600000);
	CHECK(r.now == 2, "half a second");
	for (unsigned k = 0; k < 9; k++) {
		results(&r, 2, 0, 3, 10000000ull * (k + 1));
		results(&r, 1, 1, 16, 10000000ull * (k + 1) + 4000000);
		CHECK(r.now == 2, "never more than 3 s");
	}
	results(&r, 2, 1, 200, 100000000);
	results(&r, 2, 0, 3, 100000000);
	results(&r, 1, 1, 16, 100300000);
	CHECK(r.now == 2, "after 200 good ones a quarter of a second again");
	for (unsigned i = 0; i < 8; i++) {
		awdl_rate_result(&r, 2, 0, 200000000 + i * 1000);
	}
	CHECK(r.now == 2, "eight lost together are one loss");

	awdl_rate_start(&r, 2);
	for (unsigned k = 1; k <= 3; k++) {
		results(&r, 0, 1, 16, k * 4000000ull);
		CHECK(r.now == 1, "tried");
		results(&r, 1, 0, 3, k * 4000000ull);
		CHECK(r.now == 0 && r.most == (k < 3 ? 2u : 0u), "a rate that never worked is given up the third time");
	}
	results(&r, 0, 1, 500, 99000000);
	CHECK(r.now == 0, "for good");
	results(&r, 0, 0, 50, 99000000);
	CHECK(r.now == 0, "nothing under the lowest");
	awdl_rate_start(&r, 0);
	results(&r, 0, 1, 500, 0);
	CHECK(r.now == 0, "the old way stays the old way");
	awdl_rate_start(&r, 99);
	CHECK(r.most == AWDL_RATES - 1, "never past the table");

	CHECK(awdl_send_us(0, 1540) > 2000 && awdl_send_us(0, 1540) < 2500, "1540 bytes at 6 Mb/s: 2.2 ms");
	CHECK(awdl_send_us(2, 1540) < 500, "at 54 Mb/s under half a ms");
	CHECK(awdl_send_us(77, 1540) == awdl_send_us(0, 1540), "an unknown rate is the slowest");
	CHECK(awdl_send_in_time(1000, 0, 500, 1500) && !awdl_send_in_time(1001, 0, 500, 1500), "the last moment");
	CHECK(!awdl_send_in_time(1000, 300, 500, 1500), "the frames ahead count");
	CHECK(!awdl_send_in_time(5000, 0, 1, 0), "a window long over");

	CHECK(awdl_send_verdict(1, 1, 9000, 500, 1) == AWDL_SEND_ACKED, "acknowledged is acknowledged, late or not");
	CHECK(awdl_send_verdict(0, 1, 0, 500, 60000) == AWDL_SEND_AGAIN, "again while there is time");
	CHECK(awdl_send_verdict(0, AWDL_SEND_TRIES, 0, 500, 60000) == AWDL_SEND_LOST, "not for ever");
	CHECK(awdl_send_verdict(0, 1, 58000, 500, 60000) == AWDL_SEND_NEXT_WINDOW, "at the window's end: the next one");
	CHECK(awdl_send_verdict(0, AWDL_SEND_TRIES, 58000, 500, 60000) == AWDL_SEND_NEXT_WINDOW, "there even after the last try");
	joins();
	printf(failures ? "awdl_send: %d failed\n" : "awdl_send: ok\n", failures);
	return failures != 0;
}
