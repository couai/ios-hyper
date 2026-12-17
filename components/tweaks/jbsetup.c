/*
 * jbsetup: what a jailbreak does for the package manager's prefix (/var/jb) that this port's boot does not
 * do by itself. Run as root from the job list (darwin/userland/root26-darwin.sh: "/hakios/bin/jbsetup boot &").
 *
 *   jbsetup programs   the programs the tweaks name, for init: every name a TweakInject Filter gives under
 *                      Executables, and the daemons its Bundles name (a launchd job of that Label, or a
 *                      program named as the identifier's last part: com.apple.backboardd is backboardd),
 *                      one a line, into /var/jb/var/lib/ioshyper/tweak-programs. init adds them to the tweak
 *                      loader's line of etc/inject.conf at the next boot (init/init.c, add_tweak_programs):
 *                      the kernel then starts those programs with libhakios-tweaks in them, and the loader
 *                      opens each tweak where its Filter says, as everywhere else. The applications need
 *                      none of this: the loader's line names them by their place (the kernel's path words).
 *                      /var/jb/etc/ioshyper/no-tweaks (a program's file name a line, by hand) keeps the
 *                      loader out of those programs: "!NAME" in the list.
 *   jbsetup boot       that, then stays: every 20 s it looks whether TweakInject changed (a tweak installed or
 *                      removed by Sileo) and writes the list again, for the next boot.
 *
 * With the boot-arg notweaks=1 (safe mode) it does nothing at all, and init takes no list either.
 * Lines on the console: "jbsetup: ...".
 */
#include <CoreFoundation/CoreFoundation.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>

#define PREFIX          "/var/jb"
#define LIST            PREFIX "/var/lib/ioshyper/tweak-programs"
#define NO_TWEAKS       PREFIX "/etc/ioshyper/no-tweaks"
#define DAEMONS_DIR     PREFIX "/Library/LaunchDaemons"
#define SYSTEM_JOBS     "/System/Library/xpc/launchd.plist"
#define MAX_NAMES       128             /* init takes 2048 bytes of them */
#define MAX_NAME        63

static const char *const tweak_dirs[] = {
	PREFIX "/usr/lib/TweakInject",
	PREFIX "/Library/MobileSubstrate/DynamicLibraries",
};

/*
 * Never given the loader (init/init.c refuses the same): what every process waits on, our process 1 and its stage,
 * and SpringBoard, whose own library opens the loader at the moment it is meant to.
 */
static const char *const never_programs[] = {
	"launchd", "init", "stage0", "xpcproxy", "kernelmanagerd", "logd", "notifyd", "SpringBoard",
};

static void
say(const char *format, ...)
{
	char line[1024];
	va_list args;
	int n, fd;

	va_start(args, format);
	n = vsnprintf(line, sizeof(line) - 1, format, args);
	va_end(args);
	if (n <= 0) {
		return;
	}
	if (n > (int)sizeof(line) - 2) {
		n = (int)sizeof(line) - 2;
	}
	line[n++] = '\n';
	fd = open("/dev/console", O_WRONLY | O_NOCTTY);
	if (fd >= 0) {
		(void)write(fd, "jbsetup: ", 9);
		(void)write(fd, line, (size_t)n);
		close(fd);
	}
	if (isatty(1)) {
		(void)write(1, line, (size_t)n);
	}
}

/* notweaks=1 among the boot-args, as a word of its own */
static bool
safe_mode(void)
{
	char args[1024];
	size_t size = sizeof(args) - 1;

	if (sysctlbyname("kern.bootargs", args, &size, NULL, 0) != 0) {
		return false;
	}
	args[size < sizeof(args) ? size : sizeof(args) - 1] = 0;
	for (const char *at = strstr(args, "notweaks=1"); at != NULL; at = strstr(at + 1, "notweaks=1")) {
		if ((at == args || at[-1] == ' ') && (at[10] == 0 || at[10] == ' ')) {
			return true;
		}
	}
	return false;
}

/* A property list file (any of its three forms), or NULL. At most `max` bytes. */
static CFPropertyListRef
read_plist(const char *path, size_t max)
{
	struct stat st;
	CFPropertyListRef plist = NULL;
	CFDataRef data;
	uint8_t *bytes;
	ssize_t got = 0, n;
	int fd = open(path, O_RDONLY);

	if (fd < 0) {
		return NULL;
	}
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || (size_t)st.st_size > max ||
	    (bytes = malloc((size_t)st.st_size)) == NULL) {
		close(fd);
		return NULL;
	}
	while (got < st.st_size && (n = read(fd, bytes + got, (size_t)(st.st_size - got))) > 0) {
		got += n;
	}
	close(fd);
	data = got == st.st_size ? CFDataCreate(NULL, bytes, got) : NULL;
	free(bytes);
	if (data != NULL) {
		plist = CFPropertyListCreateWithData(NULL, data, kCFPropertyListImmutable, NULL, NULL);
		CFRelease(data);
	}
	return plist;
}

static bool
is(CFTypeRef value, CFTypeID type)
{
	return value != NULL && CFGetTypeID(value) == type;
}

static bool
c_string(CFTypeRef value, char *out, size_t size)
{
	return is(value, CFStringGetTypeID()) && CFStringGetCString(value, out, (CFIndex)size, kCFStringEncodingUTF8);
}

static CFTypeRef
lookup(CFDictionaryRef dict, const char *key)
{
	CFStringRef name = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
	CFTypeRef value = NULL;

	if (name != NULL) {
		value = CFDictionaryGetValue(dict, name);
		CFRelease(name);
	}
	return value;
}

/* a job's program: Program, else ProgramArguments' first */
static bool
job_program(CFDictionaryRef job, char *out, size_t size)
{
	CFTypeRef arguments = lookup(job, "ProgramArguments");

	if (c_string(lookup(job, "Program"), out, size)) {
		return true;
	}
	return is(arguments, CFArrayGetTypeID()) && CFArrayGetCount(arguments) > 0 &&
	       c_string(CFArrayGetValueAtIndex(arguments, 0), out, size);
}

static const char *
base_name(const char *path)
{
	const char *slash = strrchr(path, '/');

	return slash != NULL ? slash + 1 : path;
}

/* the lines of a small text file by hand (comments with #), each given to `take` */
static void
each_line(const char *path, void (*take)(const char *line, void *context), void *context)
{
	char line[256];
	FILE *f = fopen(path, "r");

	if (f == NULL) {
		return;
	}
	while (fgets(line, sizeof(line), f) != NULL) {
		size_t n = strcspn(line, "\r\n#");

		while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\t')) {
			n--;
		}
		line[n] = 0;
		if (n > 0) {
			take(line, context);
		}
	}
	fclose(f);
}

static bool
in_list(const char *const *list, size_t count, const char *name)
{
	for (size_t i = 0; i < count; i++) {
		if (strcmp(list[i], name) == 0) {
			return true;
		}
	}
	return false;
}

/* ---- the programs the tweaks name ------------------------------------------------------------------ */

struct names {
	char name[MAX_NAMES][MAX_NAME + 2];     /* (+2: a leading "!" and the end) */
	int count;
};

/* a file name init will take: letters, digits, . _ - +, as kern.exec_inject separates words by blanks */
static bool
plain_name(const char *name)
{
	size_t n = strlen(name);

	if (n == 0 || n > MAX_NAME) {
		return false;
	}
	for (size_t i = 0; i < n; i++) {
		char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
		    c == '-' || c == '+')) {
			return false;
		}
	}
	return true;
}

static void
add_name(struct names *names, const char *name, bool not, const char *why)
{
	char word[MAX_NAME + 2];

	if (!plain_name(name)) {
		say("\"%s\" (%s) is no program name init takes: left out", name, why);
		return;
	}
	if (!not && in_list(never_programs, sizeof(never_programs) / sizeof(never_programs[0]), name)) {
		return;                 /* (said once per run would be noise: SpringBoard is named by many tweaks) */
	}
	snprintf(word, sizeof(word), "%s%s", not ? "!" : "", name);
	for (int i = 0; i < names->count; i++) {
		if (strcmp(names->name[i], word) == 0) {
			return;
		}
	}
	if (names->count == MAX_NAMES) {
		say("more than %d programs named by tweaks: %s left out", MAX_NAMES, word);
		return;
	}
	strcpy(names->name[names->count++], word);
}

/* launchd's jobs: their labels and program names, for a Bundles identifier that is a daemon's */
struct jobs {
	CFMutableDictionaryRef by_label;        /* lower-case label -> program file name */
	CFMutableSetRef programs;               /* program file names */
};

static void
note_job(struct jobs *jobs, CFDictionaryRef job)
{
	char program[1024];
	CFStringRef label = lookup(job, "Label"), name;
	CFMutableStringRef lower;

	if (!is(label, CFStringGetTypeID()) || !job_program(job, program, sizeof(program))) {
		return;
	}
	name = CFStringCreateWithCString(NULL, base_name(program), kCFStringEncodingUTF8);
	lower = CFStringCreateMutableCopy(NULL, 0, label);
	if (name != NULL && lower != NULL) {
		CFStringLowercase(lower, NULL);
		CFDictionarySetValue(jobs->by_label, lower, name);
		CFSetAddValue(jobs->programs, name);
	}
	if (name != NULL) {
		CFRelease(name);
	}
	if (lower != NULL) {
		CFRelease(lower);
	}
}

static void
note_system_job(const void *key, const void *value, void *context)
{
	(void)key;
	if (is(value, CFDictionaryGetTypeID())) {
		note_job(context, value);
	}
}

static void
load_jobs(struct jobs *jobs)
{
	CFPropertyListRef cache = read_plist(SYSTEM_JOBS, 64u << 20);
	DIR *dir;
	struct dirent *entry;

	jobs->by_label = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	jobs->programs = CFSetCreateMutable(NULL, 0, &kCFTypeSetCallBacks);
	if (is(cache, CFDictionaryGetTypeID())) {
		CFTypeRef daemons = lookup(cache, "LaunchDaemons");

		if (is(daemons, CFDictionaryGetTypeID())) {
			CFDictionaryApplyFunction(daemons, note_system_job, jobs);
		}
	}
	if (cache != NULL) {
		CFRelease(cache);
	}
	if ((dir = opendir(DAEMONS_DIR)) != NULL) {
		while ((entry = readdir(dir)) != NULL) {
			char path[1024];
			CFPropertyListRef job;
			size_t n = strlen(entry->d_name);

			if (n < 7 || strcmp(entry->d_name + n - 6, ".plist") != 0) {
				continue;
			}
			snprintf(path, sizeof(path), "%s/%s", DAEMONS_DIR, entry->d_name);
			if ((job = read_plist(path, 1u << 20)) != NULL) {
				if (is(job, CFDictionaryGetTypeID())) {
					note_job(jobs, job);
				}
				CFRelease(job);
			}
		}
		closedir(dir);
	}
}

/* a Bundles identifier that names a daemon: the program of the job of that label, or the one its last part names */
static void
add_bundle(struct names *names, struct jobs *jobs, CFStringRef identifier)
{
	CFMutableStringRef lower = CFStringCreateMutableCopy(NULL, 0, identifier);
	CFStringRef program;
	char text[256], *last;

	if (lower == NULL) {
		return;
	}
	CFStringLowercase(lower, NULL);
	program = CFDictionaryGetValue(jobs->by_label, lower);
	CFRelease(lower);
	if (program != NULL && c_string(program, text, sizeof(text))) {
		add_name(names, text, false, "a daemon's bundle");
		return;
	}
	if (!c_string(identifier, text, sizeof(text)) || (last = strrchr(text, '.')) == NULL || last[1] == 0) {
		return;
	}
	{
		CFStringRef part = CFStringCreateWithCString(NULL, last + 1, kCFStringEncodingUTF8);

		if (part != NULL && CFSetContainsValue(jobs->programs, part)) {
			add_name(names, last + 1, false, "a daemon's bundle");
		}
		if (part != NULL) {
			CFRelease(part);
		}
	}
	/* (anything else -- an application, a framework such as com.apple.UIKit -- is reached where the loader already is) */
}

static void
add_filter(struct names *names, struct jobs *jobs, const char *path)
{
	CFPropertyListRef plist = read_plist(path, 1u << 20);
	CFTypeRef filter, list;

	if (!is(plist, CFDictionaryGetTypeID())) {
		if (plist != NULL) {
			CFRelease(plist);
		}
		return;
	}
	filter = lookup(plist, "Filter");
	if (is(filter, CFDictionaryGetTypeID())) {
		list = lookup(filter, "Executables");
		for (CFIndex i = 0, n = is(list, CFArrayGetTypeID()) ? CFArrayGetCount(list) : 0; i < n; i++) {
			char name[256];

			if (c_string(CFArrayGetValueAtIndex(list, i), name, sizeof(name))) {
				add_name(names, name, false, path);
			}
		}
		list = lookup(filter, "Bundles");
		for (CFIndex i = 0, n = is(list, CFArrayGetTypeID()) ? CFArrayGetCount(list) : 0; i < n; i++) {
			CFTypeRef identifier = CFArrayGetValueAtIndex(list, i);

			if (is(identifier, CFStringGetTypeID())) {
				add_bundle(names, jobs, identifier);
			}
		}
	}
	/* (no Filter: every program, which is more than a list of names; it reaches those that have the loader) */
	CFRelease(plist);
}

static void
take_no_tweaks(const char *line, void *context)
{
	add_name(context, line, true, NO_TWEAKS);
}

static int
compare_words(const void *a, const void *b)
{
	return strcmp(a, b);
}

/* mkdir -p, root's, 755 */
static void
make_dirs(const char *path)
{
	char part[1024];

	for (const char *p = strchr(path + 1, '/'); p != NULL; p = strchr(p + 1, '/')) {
		snprintf(part, sizeof(part), "%.*s", (int)(p - path), path);
		(void)mkdir(part, 0755);
	}
}

static void
write_programs(void)
{
	static struct names names;
	struct jobs jobs;
	char text[MAX_NAMES * (MAX_NAME + 3) + 256], old[sizeof(text)], temp[1024];
	size_t used;
	ssize_t had = -1;
	int fd;

	memset(&names, 0, sizeof(names));
	load_jobs(&jobs);
	for (unsigned d = 0; d < sizeof(tweak_dirs) / sizeof(tweak_dirs[0]); d++) {
		struct stat st;
		struct dirent *entry;
		DIR *dir;

		if (d > 0 && lstat(tweak_dirs[d], &st) == 0 && S_ISLNK(st.st_mode)) {
			continue;               /* (usually a link to the first) */
		}
		if ((dir = opendir(tweak_dirs[d])) == NULL) {
			continue;
		}
		while ((entry = readdir(dir)) != NULL) {
			char path[1024];
			size_t n = strlen(entry->d_name);

			if (n >= 7 && strcmp(entry->d_name + n - 6, ".plist") == 0) {
				snprintf(path, sizeof(path), "%s/%s", tweak_dirs[d], entry->d_name);
				add_filter(&names, &jobs, path);
			}
		}
		closedir(dir);
	}
	CFRelease(jobs.by_label);
	CFRelease(jobs.programs);
	each_line(NO_TWEAKS, take_no_tweaks, &names);
	qsort(names.name, (size_t)names.count, sizeof(names.name[0]), compare_words);
	used = (size_t)snprintf(text, sizeof(text), "# the programs the tweaks of %s name (jbsetup); init adds them to the tweak loader's line\n",
	    tweak_dirs[0]);
	for (int i = 0; i < names.count && used < sizeof(text) - MAX_NAME - 3; i++) {
		used += (size_t)snprintf(text + used, sizeof(text) - used, "%s\n", names.name[i]);
	}
	/* the same as before: nothing written (the file is read by init only) */
	if ((fd = open(LIST, O_RDONLY)) >= 0) {
		had = read(fd, old, sizeof(old));
		close(fd);
	}
	if (had == (ssize_t)used && memcmp(old, text, used) == 0) {
		return;
	}
	make_dirs(LIST);
	snprintf(temp, sizeof(temp), "%s.%d", LIST, getpid());
	fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || write(fd, text, used) != (ssize_t)used || fsync(fd) != 0) {
		say("%s: %s", temp, strerror(errno));
		if (fd >= 0) {
			close(fd);
		}
		unlink(temp);
		return;
	}
	close(fd);
	if (rename(temp, LIST) != 0) {
		say("%s: %s", LIST, strerror(errno));
		unlink(temp);
		return;
	}
	{
		char shown[1024] = "";
		size_t at = 0;

		for (int i = 0; i < names.count && at < sizeof(shown) - MAX_NAME - 3; i++) {
			at += (size_t)snprintf(shown + at, sizeof(shown) - at, " %s", names.name[i]);
		}
		say("the tweak loader goes into %d program(s) tweaks name from the next boot on:%s", names.count,
		    names.count ? shown : " none");
	}
}

/* ---- boot: the list, then a look every 20 s ----------------------------------------------------------- */

/* the modification times of a list of directories, summed with their identities: changes when any changes */
static long long
stamp(const char *const *dirs, unsigned count)
{
	long long sum = 0;

	for (unsigned i = 0; i < count; i++) {
		struct stat st;

		if (stat(dirs[i], &st) == 0) {
			sum += (long long)st.st_mtimespec.tv_sec * 1000003 + st.st_mtimespec.tv_nsec + (long long)st.st_ino * 7;
		} else {
			sum += 1 + (long long)i;
		}
	}
	return sum;
}

int
main(int argc, char **argv)
{
	const char *what = argc > 1 ? argv[1] : "";

	if (strcmp(what, "programs") != 0 && strcmp(what, "boot") != 0) {
		fprintf(stderr, "usage: jbsetup programs|boot\n");
		return 2;
	}
	if (safe_mode()) {
		say("notweaks=1: the tweaks' programs are left alone");
		return 0;
	}
	if (strcmp(what, "boot") == 0) {
		struct stat st;
		long long tweaks;

		/* the prefix is put in place by init before the job list; wait a little in case (30 s at most) */
		for (int i = 0; i < 30 && stat(PREFIX "/usr", &st) != 0; i++) {
			sleep(1);
		}
		if (stat(PREFIX "/usr", &st) != 0) {
			return 0;               /* (an image without the package manager) */
		}
		tweaks = stamp(tweak_dirs, sizeof(tweak_dirs) / sizeof(tweak_dirs[0]));
		write_programs();
		for (;;) {
			long long now;

			sleep(20);
			if ((now = stamp(tweak_dirs, sizeof(tweak_dirs) / sizeof(tweak_dirs[0]))) != tweaks) {
				sleep(2);       /* (a package manager writes several files) */
				tweaks = stamp(tweak_dirs, sizeof(tweak_dirs) / sizeof(tweak_dirs[0]));
				write_programs();
			}
		}
	}
	write_programs();
	return 0;
}
