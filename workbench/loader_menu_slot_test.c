/*
 * Which of the two boot partitions the loader takes for the boot menu's own (arch/arm64/boot/src/menu_slot.c), compiled as
 * it is into a host program. A wrong yes marks HyperOS's slot unbootable; a wrong no leaves no way from the menu to it.
 *
 *   loader_menu_slot_test slots
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "efi.h"

static void
print(const char *format, ...)
{
	(void)format;
}

static efi_block_io *partition_named(const char *want);
#include "src/menu_slot.c"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
	fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

/* ---- two boot partitions of 96 MiB: three 4 KB pieces of each hold something, the rest is zero -------------------- */

#define SIZE            (96ull << 20)
#define VBMETA_AT       (3ull << 20)

struct disk {
	efi_block_io io;                /* (first: the driver's "self") */
	efi_block_media media;
	const char *name;
	bool there, broken;
	uint8_t bundle[4096], vbmeta[4096], last[4096];
};
static struct disk disks[2];
static unsigned outside;                /* reads past a partition's end: there must be none */

static efi_status EFIAPI
disk_read(efi_block_io *self, uint32_t media_id, uint64_t lba, uint64_t size, void *buf)
{
	struct disk *d = (struct disk *)self;
	uint64_t at = lba * d->media.block_size;

	(void)media_id;
	if (at + size > SIZE || size != 4096) {
		outside++;
		return (efi_status)1 << 63;
	}
	if (d->broken) {
		return (efi_status)1 << 63;
	}
	memset(buf, 0, size);
	if (at == 8ull << 20) {
		memcpy(buf, d->bundle, size);
	} else if (at == VBMETA_AT) {
		memcpy(buf, d->vbmeta, size);
	} else if (at == SIZE - 4096) {
		memcpy(buf, d->last, size);
	}
	return 0;
}

static efi_block_io *
partition_named(const char *want)
{
	for (unsigned i = 0; i < 2; i++) {
		if (disks[i].there && strcmp(disks[i].name, want) == 0) {
			return &disks[i].io;
		}
	}
	return NULL;
}

static void
footer(struct disk *d, uint64_t at, const char *maker)
{
	uint8_t *f = d->last + 4096 - 64;

	memcpy(f, "AVBf", 4);
	for (int i = 0; i < 8; i++) {
		f[20 + i] = (uint8_t)(at >> (56 - 8 * i));
	}
	memset(d->vbmeta, 0, sizeof(d->vbmeta));
	memcpy(d->vbmeta, "AVB0", 4);
	memcpy(d->vbmeta + 128, maker, strlen(maker));
}

#define STOCK   "avbtool 1.3.0"
#define OURS    "avbtool 1.3.0 (ios-hyper)"     /* tools/ios-hyper/mkavbfooter.py */

/* HyperOS in slot HYPEROS (0 = a, 1 = b), the other one empty */
static struct disk *
phone(int hyperos, uint32_t block_size)
{
	static const char *const names[2] = { "boot_a", "boot_b" };

	memset(disks, 0, sizeof(disks));
	for (int i = 0; i < 2; i++) {
		disks[i].name = names[i];
		disks[i].there = true;
		disks[i].media.block_size = block_size;
		disks[i].media.last_block = SIZE / block_size - 1;
		disks[i].io.media = &disks[i].media;
		disks[i].io.read_blocks = disk_read;
	}
	footer(&disks[hyperos], VBMETA_AT, STOCK);
	memset(disks[hyperos].bundle, 0xa5, 4096);      /* (HyperOS's kernel is bigger than 8 MB) */
	return &disks[!hyperos];
}

static void
menu(struct disk *d)
{
	footer(d, VBMETA_AT, OURS);
	memcpy(d->bundle, "IOSHBOOT", 8);
}

static const char *
found(void)
{
	unsigned there;
	const char *name = menu_slot_find("boot_b,boot_a", &there);

	CHECK(there == (unsigned)disks[0].there + disks[1].there, "%u there", there);
	return name != NULL ? name : "none";
}

int
main(int argc, char **argv)
{
	if (argc < 2) {
		printf("slots\n");
		return 0;
	}
	CHECK(argc == 2 && strcmp(argv[1], "slots") == 0, "no scenario %s", argv[1]);
	for (int hyperos = 0; hyperos < 2; hyperos++) {
		for (uint32_t bs = 512; bs <= 4096; bs *= 8) {
			const char *mine = hyperos == 0 ? "boot_b" : "boot_a";
			struct disk *d = phone(hyperos, bs);

			CHECK(strcmp(found(), "none") == 0, "an empty slot is nobody's");
			menu(d);
			CHECK(strcmp(found(), mine) == 0, "%s: the menu's", mine);
			memset(d->bundle, 0, 4096);
			CHECK(strcmp(found(), mine) == 0, "%s: the bundle gone, the footer is enough", mine);
			menu(d);
			memset(d->last, 0, 4096);
			CHECK(strcmp(found(), mine) == 0, "%s: the footer gone, the bundle is enough", mine);
			/* a HyperOS update wrote over it: another HyperOS, not ours */
			footer(d, VBMETA_AT, STOCK);
			memset(d->bundle, 0x5a, 4096);
			CHECK(strcmp(found(), "none") == 0, "%s: a HyperOS there", mine);
			/* a footer that points anywhere: not followed past the end, nor taken */
			footer(d, SIZE - 1, OURS);
			CHECK(strcmp(found(), "none") == 0, "not a whole block");
			footer(d, SIZE, OURS);
			CHECK(strcmp(found(), "none") == 0, "past the end");
			footer(d, ~0ull & ~4095ull, OURS);
			CHECK(strcmp(found(), "none") == 0, "far past the end");
			/* storage that does not read, or is not connected yet */
			menu(d);
			d->broken = true;
			CHECK(strcmp(found(), "none") == 0, "not read");
			d->broken = false;
			d->there = false;
			CHECK(strcmp(found(), "none") == 0, "not there yet");
			/* HyperOS's slot is not there yet: the menu's is still found */
			d->there = true;
			disks[hyperos].there = false;
			CHECK(strcmp(found(), mine) == 0, "the menu's alone");
		}
	}
	CHECK(outside == 0, "%u reads past a partition's end", outside);

	/* the names: an older payload's one name; commas; a name too long for its place is cut, not written past it */
	{
		const char *list = "boot_b", *odd = ",,boot_b,,boot_a,", *longer = "a_name_that_is_much_too_long";
		char name[8];
		unsigned there;

		CHECK(menu_slot_next(&list, name, sizeof(name)) && strcmp(name, "boot_b") == 0 && !menu_slot_next(&list, name, sizeof(name)), "one");
		CHECK(menu_slot_next(&odd, name, sizeof(name)) && strcmp(name, "boot_b") == 0, "odd 1");
		CHECK(menu_slot_next(&odd, name, sizeof(name)) && strcmp(name, "boot_a") == 0 && !menu_slot_next(&odd, name, sizeof(name)), "odd 2");
		CHECK(menu_slot_next(&longer, name, sizeof(name)) && strlen(name) == 7, "cut");
		menu(phone(1, 4096));
		CHECK(menu_slot_find("boot_b", &there) == NULL && there == 1, "a payload that names boot_b only does not find boot_a");
	}
	if (failures == 0) {
		printf("loader_menu_slot_test: ok\n");
	}
	return failures != 0;
}
