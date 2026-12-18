/*
 * The host services' shared declarations (host/svc), built on every
 * platform. The Lua addon host (host/addons) uses them too.
 *
 * Callers run on the game thread with the guest lock held.
 *
 * Guest addresses are 32-bit (guest.h, rd32/wr32). Lua sees host
 * addresses (rt_guest_base + guest) so that `ffi.cast` on them works.
 * xi_guest_addr turns either kind back into a guest address.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "guest.h"
#include "runtime.h"

#if defined(_MSC_VER)
#include <string.h>
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* --- logging -------------------------------------------------------------- */

/* Logs to host64.log, prefixed "[addons] ". */
void xi_log(const char *fmt, ...);
/*
 * The same, but once per distinct key for the life of the process. For
 * repeating errors.
 */
void xi_log_once(const char *key, const char *fmt, ...);

/* --- guest memory --------------------------------------------------------- */

/* Whether [a, a+n) is committed guest memory (reads there are safe). */
int xi_mapped(uint32_t a, uint32_t n);

/*
 * FFXiMain's image: its guest range and its code (the unpacked .text, for
 * pattern scans).
 */
void xi_image(uint32_t *base, uint32_t *size, uint32_t *text,
	      uint32_t *text_size);
/*
 * Finds an Ashita-style pattern in [start, start+size), such as
 * "8B 0D ?? ?? ?? ?? 85 C9" or "8B0D????????85C9". ?? matches any byte.
 * Returns the address of match number `count` (from 0) plus `offset`, or
 * 0.
 */
uint32_t xi_find_pattern(uint32_t start, uint32_t size, const char *pattern,
			 int32_t offset, uint32_t count);

/* --- paths ---------------------------------------------------------------- */

/*
 * The data dir, with a trailing '/'. On macOS it is
 * ~/Library/Application Support/xi-on-anything/FFXI/.
 */
const char *xi_data_dir(void);
/*
 * The game's install folder on the host (the retail "FINAL FANTASY XI"
 * folder), with a trailing '/'.
 */
const char *xi_game_dir(void);
/*
 * Turns a Windows-style or host path from an addon into a host path. It
 * fixes slashes, maps the Ashita and Windower install prefixes, and looks
 * up without case each component that doesn't exist as written. Writes
 * out and returns it.
 */
char *xi_host_path(const char *in, char *out, size_t n);
/*
 * Where xi_host_path sends C:\Windows\Fonts\<file>: fn writes a font of
 * this system's and returns 1, or returns 0. The addon host's overlay sets it.
 */
void xi_paths_font_map(int (*fn)(const char *file, char *out, size_t n));

/* Which API an addon or script is written for. */
enum {
	XI_KIND_XI, /* ours: xi.* */
	XI_KIND_ASHITA, /* Ashita v4 */
	XI_KIND_WINDOWER, /* Windower 4 */
	XI_KINDS,
};
/* "xi", "ashita", "windower" */
extern const char *const xi_kind_name[XI_KINDS];
/*
 * <data dir>/<kind>/ (ashita/, windower/, xi/), with a trailing '/'. Each
 * follows that ecosystem's install layout.
 */
const char *xi_kind_root(int kind);

/* --- the game ------------------------------------------------------------- */

/*
 * Writes a line to the chat log in chat mode `mode` (Shift-JIS with
 * FFXI's codes). Lines written before the chat log exists wait for it.
 */
void xi_chat_write(int mode, const char *text);
/*
 * Runs a line as if typed ("/echo hi", "//addon load x") on the next
 * frame, with injected = 1.
 */
void xi_chat_queue(int mode, const char *line);

/*
 * --addon-harness: no game is running. Chat lines go to stdout, commands
 * are routed directly, and there is no GPU.
 */
extern int xi_headless;

/* Sets xi_data_dir and xi_game_dir. Each gets a trailing '/'. */
void xi_paths_set(const char *data_dir, const char *game_dir);

/* --- code patches (patch.c) ------------------------------------------------- */

/*
 * who (an addon) is about to write n bytes at addr. Reported if it is in
 * the game's code.
 */
void xi_code_patch(const char *who, uint32_t addr, const uint8_t *bytes,
		   uint32_t n);
/* Call every frame. Finds code changed by other means (ffi stores). */
void xi_patch_watch(void);
/*
 * How many code changes were seen so far: writes through xi.memory and
 * the watcher's finds. Cached pattern scans depend on it.
 */
uint32_t xi_code_changes(void);
/*
 * Whether code changes are seen at all, that is, the watcher has its
 * snapshot of the code.
 */
int xi_code_watched(void);
#ifdef __cplusplus
}
#endif
