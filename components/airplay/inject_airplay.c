/*
 * libhakios-airplay.dylib, in airplayd: the AirPlay sender's sound plug-in is taken from the boot image (2026-12-20).
 *
 * airplayd makes its endpoint manager only when it can load /System/Library/Audio/Plug-Ins/HAL/AirPlayHalogen.driver
 * (manager_createAirPlayHALDriver, iOS 27); a system image made without it ends the daemon with -71790, and no AirPlay
 * receiver is ever listed. When the file is in the system, nothing is done. Otherwise AirPlaySender's constant for that
 * directory is given the boot image's. (The call is from one library of the shared cache to another:
 * __interpose does not reach it.) Line on /dev/console: "hakios-airplay: ...".
 */
#include <CoreFoundation/CoreFoundation.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach/mach.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char system_path[] = "/System/Library/Audio/Plug-Ins/HAL/AirPlayHalogen.driver";
static const char our_path[] = "/hakios/lib/AirPlayHalogen.driver";
/* what AirPlaySender makes the path with (CarPlay's plug-in too, which is not there either way) */
static const char system_format[] = "/System/Library/Audio/Plug-Ins/HAL/%@";
static const char our_format[] = "/hakios/lib/%@";

/* a constant CFString as the compiler lays it out */
struct constant_string {
	uintptr_t isa;
	uint64_t flags;
	const char *text;
	uint64_t length;
};

static void
say(const char *format, ...)
{
	char line[300];
	int n = snprintf(line, sizeof(line), "hakios-airplay: "), fd;
	va_list ap;

	va_start(ap, format);
	n += vsnprintf(line + n, sizeof(line) - (size_t)n, format, ap);
	va_end(ap);
	if (n > (int)sizeof(line) - 2) {
		n = sizeof(line) - 2;
	}
	line[n++] = '\n';
	fd = open("/dev/console", O_WRONLY | O_NOCTTY | O_NONBLOCK);
	if (fd >= 0) {
		(void)write(fd, line, (size_t)n);
		close(fd);
	}
}

static unsigned
repoint(const struct mach_header_64 *image, const char *segment)
{
	unsigned long size = 0;
	struct constant_string *s = (struct constant_string *)(void *)getsectiondata(image, segment, "__cfstring", &size);
	unsigned changed = 0;

	for (unsigned long i = 0; s != NULL && i < size / sizeof(*s); i++) {
		vm_address_t page = (vm_address_t)&s[i] & ~(vm_address_t)(vm_page_size - 1);
		vm_size_t span = (vm_address_t)(&s[i] + 1) - page;

		if (s[i].length != sizeof(system_format) - 1 || s[i].text == NULL || strcmp(s[i].text, system_format) != 0) {
			continue;
		}
		if (vm_protect(mach_task_self(), page, span, FALSE, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) != KERN_SUCCESS) {
			say("the path cannot be written");
			continue;
		}
		s[i].text = our_format;
		s[i].length = sizeof(our_format) - 1;
		(void)vm_protect(mach_task_self(), page, span, FALSE, VM_PROT_READ);
		changed++;
	}
	return changed;
}

__attribute__((constructor))
static void
hakios_airplay_init(void)
{
	struct stat st;
	unsigned changed = 0;

	if (strcmp(getprogname(), "airplayd") != 0 || stat(system_path, &st) == 0) {
		return;
	}
	if (stat(our_path, &st) != 0) {
		say("no AirPlayHalogen.driver in the system or in the boot image: AirPlay does not start");
		return;
	}
	for (uint32_t i = 0; i < _dyld_image_count(); i++) {
		const char *name = _dyld_get_image_name(i);

		if (name != NULL && strstr(name, "/AirPlaySender.framework/") != NULL) {
			const struct mach_header_64 *image = (const struct mach_header_64 *)(const void *)_dyld_get_image_header(i);

			changed += repoint(image, "__AUTH_CONST") + repoint(image, "__DATA_CONST");
		}
	}
	say("the sound plug-in is %s", changed != 0 ? "taken from the boot image" : "not asked for by this AirPlaySender: left alone");
}
