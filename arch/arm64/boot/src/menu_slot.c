/* Part of the loader (included by loader.c, not compiled alone): which of the two boot partitions is the boot menu's own. */
/* ------------------------------------------------------------------------ */
/* The menu's partition (popsicle 2026-12-19)                               */

/*
 * The menu lives in the slot HyperOS does not run from: boot_b on a phone whose HyperOS is in slot a, boot_a on one whose
 * HyperOS is in slot b (a phone flashed there, GitHub issue 14). One image serves both: the payload's entry "autoboot"
 * names both partitions, and the menu's is the one that holds our image. That is looked for in the partition itself and
 * not asked of the firmware, since the menu marks this slot unbootable to get to HyperOS: marked by mistake, HyperOS's own
 * slot would no longer start. Two signs, either one enough, so that a damaged bundle does not cost the way to HyperOS:
 *
 *   the bundle's "IOSHBOOT" at AUTOBOOT_OFFSET (autoboot.c)
 *   the AVB footer (the partition's last 64 bytes) whose vbmeta says "(ios-hyper)" (tools/ios-hyper/mkavbfooter.py)
 *
 * A menu started from the flash always has the second one: the phone's bootloader refuses a boot partition without it. No
 * sign in either partition is then a menu sent by `fastboot boot' to a phone without our image: there is no slot to mark,
 * and a restart starts HyperOS.
 */
#define MENU_BUNDLE_OFFSET      0x00800000ULL   /* AUTOBOOT_OFFSET */
#define MENU_BLOCK              4096u

static uint8_t menu_slot_block[MENU_BLOCK] __attribute__((aligned(4096)));

/* the 4 KB at byte AT of BIO into menu_slot_block */
static int
menu_slot_read(efi_block_io *bio, uint64_t at)
{
	uint64_t bs = bio->media->block_size, size = (bio->media->last_block + 1) * bs;

	return bs != 0 && bs <= MENU_BLOCK && MENU_BLOCK % bs == 0 && at % MENU_BLOCK == 0 && size >= MENU_BLOCK &&
	       at <= size - MENU_BLOCK &&
	       !EFI_ERROR(bio->read_blocks(bio, bio->media->media_id, at / bs, MENU_BLOCK, menu_slot_block));
}

static int
menu_slot_is_ours(efi_block_io *bio)
{
	static const char maker[] = "(ios-hyper)";
	uint64_t size = (bio->media->last_block + 1) * bio->media->block_size, at = 0;
	const uint8_t *footer = menu_slot_block + MENU_BLOCK - 64;

	if (menu_slot_read(bio, MENU_BUNDLE_OFFSET) && memcmp(menu_slot_block, "IOSHBOOT", 8) == 0) {
		return 1;
	}
	if (size < MENU_BLOCK || !menu_slot_read(bio, size - MENU_BLOCK) || memcmp(footer, "AVBf", 4) != 0) {
		return 0;
	}
	for (int i = 0; i < 8; i++) {           /* the vbmeta's place, big endian */
		at = at << 8 | footer[20 + i];
	}
	if (!menu_slot_read(bio, at) || memcmp(menu_slot_block, "AVB0", 4) != 0) {
		return 0;
	}
	for (unsigned i = 128; i + sizeof(maker) - 1 <= 176; i++) {     /* (its maker: 48 letters at 128) */
		if (memcmp(menu_slot_block + i, maker, sizeof(maker) - 1) == 0) {
			return 1;
		}
	}
	return 0;
}

/* the next of the names in *LIST ("boot_b,boot_a") into NAME; 0 when there is none left */
static int
menu_slot_next(const char **list, char *name, unsigned size)
{
	const char *p = *list;
	unsigned k = 0;

	while (*p == ',') {
		p++;
	}
	while (*p != 0 && *p != ',' && k + 1 < size) {
		name[k++] = *p++;
	}
	name[k] = 0;
	*list = p;
	return k > 0;
}

/* the partition among NAMES that is the menu's (the first, were there two), or NULL; *FOUND: how many of them there are */
static const char *
menu_slot_find(const char *names, unsigned *found)
{
	static char mine[40];
	char name[40];
	unsigned ours = 0;

	*found = 0;
	mine[0] = 0;
	while (menu_slot_next(&names, name, sizeof(name))) {
		efi_block_io *bio = partition_named(name);

		if (bio == NULL) {
			continue;
		}
		++*found;
		if (menu_slot_is_ours(bio) && ours++ == 0) {
			memcpy(mine, name, sizeof(mine));
		}
	}
	if (ours > 1) {
		print("ios-hyper: the menu is in %d partitions: taken as in %s\n", (uint64_t)ours, mine);
	}
	return ours != 0 ? mine : NULL;
}
