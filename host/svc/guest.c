/*
 * The guest helpers every service uses (xi.h): the log, guest memory, the
 * game's image and pattern scans, and the data and game folders.
 */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#endif

#include "gwin.h"
#include "xi.h"

int xi_headless;

void xi_log(const char *fmt, ...)
{
	char line[2048];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	size_t n = strlen(line);

	rt_log("[addons] %s%s", line, n && line[n - 1] == '\n' ? "" : "\n");
}

void xi_log_once(const char *key, const char *fmt, ...)
{
	static uint64_t seen[4096];
	uint64_t h = 1469598103934665603ull;

	for (const unsigned char *p = (const unsigned char *)key; *p; ++p)
		h = (h ^ *p) * 1099511628211ull;
	h |= 1;
	for (unsigned int i = (unsigned int)h & 4095, n = 0; n < 4096;
	     i = (i + 1) & 4095, ++n) {
		if (seen[i] == h)
			return;
		if (!seen[i]) {
			seen[i] = h;
			break;
		}
	}
	char line[2048];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	xi_log("%s", line);
}

/* --- guest memory --------------------------------------------------------- */

int xi_mapped(uint32_t a, uint32_t n)
{
	if (a < 0x10000u || (uint64_t)a + n > 0xFFF00000ull)
		return 0;
	if (!n)
		return 1;
	for (uint32_t p = a & ~0xFFFu, end = a + n - 1;; p += 0x1000) {
		if (!gwin_is_committed(p))
			return 0;
		if (p >= (end & ~0xFFFu))
			break;
	}
	return 1;
}

void xi_image(uint32_t *base, uint32_t *size, uint32_t *text,
	      uint32_t *text_size)
{
	if (base)
		*base = rt_image_lo;
	if (size)
		*size = rt_image_hi - rt_image_lo;
	if (text)
		*text = rt_image_lo + rt_image_text_rva;
	if (text_size)
		*text_size = rt_image_text_size;
}

static int hexval(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	c = tolower(c);
	return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/*
 * Scans whose match lies in the image's headers or code are cached.
 * Addons scan every frame (hgather's moon phase and weather, rest's menu
 * check), a few MB each time.
 *
 * The cache stays valid because:
 * - The code changes only by a code patch. xi_code_changes counts a write
 *   through xi.memory at once, and any other store when the watcher next
 *   looks, once a second.
 * - The headers are compared with a copy taken at the first scan.
 * - The bytes at the match are checked again on every hit.
 *
 * A scan that fails or matches in data is never cached. Nor is any scan
 * while the code isn't watched.
 */
struct find_entry {
	uint32_t start, size, count, at, changes;
	int32_t offset;
	char pattern[128];
};
static struct find_entry g_finds[64];
static unsigned int g_find_next;
static uint8_t *
	g_headers; /* the image's headers, [base, text), as at the first scan */
static uint32_t g_headers_size;

/*
 * Whether the image's headers, which precede the code, are as they were
 * at the first scan.
 */
static int headers_same(uint32_t base, uint32_t text)
{
	if (!g_headers) {
		if (text <= base || !xi_mapped(base, text - base))
			return 0;
		g_headers = (uint8_t *)malloc(text - base);
		if (!g_headers)
			return 0;
		g_headers_size = text - base;
		memcpy(g_headers, GUEST_PTR(base), g_headers_size);
	}
	return g_headers_size == text - base &&
	       !memcmp(g_headers, GUEST_PTR(base), g_headers_size);
}

uint32_t xi_find_pattern(uint32_t start, uint32_t size, const char *pattern,
			 int32_t offset, uint32_t count)
{
	uint8_t want[512], any[512];
	size_t n = 0;

	for (const char *p = pattern; *p && n < sizeof(want);) {
		if (*p == ' ' || *p == '\t') {
			++p;
			continue;
		}
		if (p[0] == '?') {
			any[n] = 1;
			want[n++] = 0;
			p += p[1] == '?' ? 2 : 1;
			continue;
		}
		int h = hexval(p[0]), l = p[1] ? hexval(p[1]) : -1;

		if (h < 0 || l < 0)
			return 0;
		any[n] = 0, want[n++] = (uint8_t)(h << 4 | l);
		p += 2;
	}
	if (!n || size < n)
		return 0;
	const uint8_t *mem = GUEST_PTR(start);
	uint32_t base, image_size, text, text_size;

	xi_image(&base, &image_size, &text, &text_size);
	/*
	 * Only inside the image, which stays mapped, so a hit can skip
	 * xi_mapped's walk over its pages.
	 */
	int cacheable = strlen(pattern) < sizeof(g_finds[0].pattern) &&
			start >= base &&
			(uint64_t)start + size <= (uint64_t)base + image_size &&
			xi_code_watched() &&
			(start >= text || headers_same(base, text));
	for (unsigned int e = 0;
	     cacheable && e < sizeof(g_finds) / sizeof(*g_finds); ++e) {
		struct find_entry *f = &g_finds[e];

		if (f->at && f->start == start && f->size == size &&
		    f->offset == offset && f->count == count &&
		    f->changes == xi_code_changes() &&
		    !strcmp(f->pattern, pattern)) {
			size_t k = 0;

			while (k < n &&
			       (any[k] || mem[f->at - start + k] == want[k]))
				++k;
			if (k == n)
				return f->at + (uint32_t)offset;
			f->at = 0;
			break;
		}
	}
	if (!xi_mapped(start, size))
		return 0;
	/*
	 * Find candidates by the first byte that isn't a wildcard (memchr),
	 * then compare the rest at each.
	 */
	uint32_t nth = count;
	size_t lead = 0;

	while (lead < n && any[lead])
		++lead;
	for (uint32_t i = 0; i + n <= size; ++i) {
		if (lead < n) {
			const uint8_t *c = (const uint8_t *)memchr(
				mem + i + lead, want[lead], size - n - i + 1);
			if (!c)
				break;
			i = (uint32_t)(c - mem - lead);
		}
		size_t k = 0;

		while (k < n && (any[k] || mem[i + k] == want[k]))
			++k;
		if (k == n && count-- == 0) {
			uint32_t at = start + i;

			if (cacheable && at + n <= text + text_size) {
				struct find_entry *f =
					&g_finds[g_find_next++ %
						 (sizeof(g_finds) /
						  sizeof(*g_finds))];
				f->start = start;
				f->size = size;
				f->offset = offset;
				f->count = nth;
				f->at = at;
				f->changes = xi_code_changes();
				snprintf(f->pattern, sizeof(f->pattern), "%s",
					 pattern);
			}
			return at + (uint32_t)offset;
		}
	}
	return 0;
}

/* --- paths ---------------------------------------------------------------- */

static char g_data_dir[1024], g_game_dir[1024];

const char *const xi_kind_name[XI_KINDS] = { "xi", "ashita", "windower" };
static char g_kind_root[XI_KINDS][1100];

const char *xi_kind_root(int kind)
{
	return kind >= 0 && kind < XI_KINDS ? g_kind_root[kind] : g_data_dir;
}

static int (*g_font_map)(const char *file, char *out, size_t n);

void xi_paths_font_map(int (*fn)(const char *file, char *out, size_t n))
{
	g_font_map = fn;
}

static void with_slash(char *s, size_t n)
{
	size_t l = strlen(s);

	if (l && s[l - 1] != '/' && l + 1 < n)
		s[l] = '/', s[l + 1] = 0;
}

void xi_paths_set(const char *data_dir, const char *game_dir)
{
	snprintf(g_data_dir, sizeof(g_data_dir), "%s",
		 data_dir ? data_dir : ".");
	with_slash(g_data_dir, sizeof(g_data_dir));
	snprintf(g_game_dir, sizeof(g_game_dir), "%s",
		 game_dir ? game_dir : ".");
	with_slash(g_game_dir, sizeof(g_game_dir));
	for (int k = 0; k < XI_KINDS; ++k)
		snprintf(g_kind_root[k], sizeof(g_kind_root[k]), "%s%s/",
			 g_data_dir, xi_kind_name[k]);
}

const char *xi_data_dir(void)
{
	return g_data_dir;
}

const char *xi_game_dir(void)
{
	return g_game_dir;
}

#if !defined(_WIN32)
/*
 * Looks up, without case, one path component that doesn't exist as
 * written in its folder.
 */
static int fix_case(char *path, size_t start)
{
	struct stat st;

	if (!stat(path, &st))
		return 1;
	char *slash = strrchr(path, '/');

	if (!slash || (size_t)(slash - path) < start)
		return 0;
	*slash = 0;
	int parent_ok = fix_case(path, start);
	*slash = '/';
	if (!parent_ok)
		return 0;
	*slash = 0;
	DIR *d = opendir(path[0] ? path : "/");
	*slash = '/';
	if (!d)
		return 0;
	struct dirent *e;
	int found = 0;

	while ((e = readdir(d)))
		if (!strcasecmp(e->d_name, slash + 1)) {
			memcpy(slash + 1, e->d_name, strlen(e->d_name));
			found = 1;
			break;
		}
	closedir(d);
	return found;
}
#endif

char *xi_host_path(const char *in, char *out, size_t n)
{
	if (!n)
		return out;
	if (g_font_map) {
		/*
		 * C:\Windows\Fonts\<file> maps to a font of this system's
		 * that stands in for it.
		 */
		const char *p = in;

		for (; *p; ++p)
			if (!strncasecmp(p, "windows\\fonts\\", 14) ||
			    !strncasecmp(p, "windows/fonts/", 14))
				break;
		if (*p && g_font_map(p + 14, out, n))
			return out;
	}
	size_t o = 0;
	const char *p = in;
#if defined(_WIN32)
	/*
	 * Our own paths are Windows paths here. Keep the drive letter and
	 * make every separator a backslash.
	 */
	const char sep = '\\';
#else
	/*
	 * Drop a drive letter an addon put in front of our own paths. They
	 * are never Windows paths here.
	 */
	const char sep = '/';

	if (isalpha((unsigned char)p[0]) && p[1] == ':' &&
	    (p[2] == '\\' || p[2] == '/'))
		p += 2;
#endif
	for (; *p && o + 1 < n; ++p) {
		char c = (*p == '\\' || *p == '/') ? sep : *p;
#if defined(_WIN32)
		/* "\\\\server\\share", "\\\\?\\C:\\": the leading pair stays */
		if (c == sep && o == 1 && out[0] == sep) {
			out[o++] = c;
			continue;
		}
#endif
		if (c == sep && o && out[o - 1] == sep)
			continue; /* "a\\\\b", "dir/" .. "/file" */
		out[o++] = c;
	}
	out[o] = 0;
#if !defined(_WIN32)
	/*
	 * Strip "./" pieces the concatenations leave. Resolve case only
	 * below our own folders.
	 */
	size_t root = strlen(xi_data_dir());

	if (!strncmp(out, xi_data_dir(), root))
		fix_case(out, root ? root - 1 : 0);
#endif
	return out;
}
