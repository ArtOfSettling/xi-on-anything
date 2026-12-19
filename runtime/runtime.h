#pragma once

#include "guest.h"

#if defined(_MSC_VER)
#include <intrin.h>
#endif

typedef struct RtEntry {
	uint32_t addr;
	GuestFn fn;
} RtEntry;

/* Translated function at a guest address, or NULL. */
GuestFn rt_lookup(uint32_t addr);
/* Index of a translated function in rt_table, or -1. */
int rt_index(uint32_t addr);

/* Generated with the translation (table.c). */
extern const RtEntry rt_table[];
extern const unsigned rt_table_count;
extern const unsigned char rt_table_patch[];
extern const uint32_t rt_image_base, rt_image_timestamp, rt_image_size,
	rt_image_text_rva, rt_image_text_size, rt_image_packed_rva,
	rt_image_packed_len, rt_image_oep, rt_image_reloc_rva;

/* Addon code patches (recomp.py --patches): a run of bytes an addon writes over the game's code,
 * and the flag that selects the translated variant with them in place. */
typedef struct RtPatch {
	const char *group;
	uint32_t addr;
	const unsigned char *bytes;
	unsigned size;
	volatile int *on;
} RtPatch;
extern const RtPatch rt_patches[];
extern const unsigned rt_patch_count;

/* The image is at runtime_base: sets the relocation delta and the image range. */
void rt_set_image(uint32_t runtime_base);
#if defined(XI_WII_TRANSLATION)
/*
 * table.c of a translation made with XI_TRANSLATE_WII=1: 1 when the image's
 * read-only words it has as literals are the mapped image's, else 0, logged.
 * The loader calls it once the image is in place.
 */
int rt_rdata_check(void);
#endif

/* A second translated module (recomp.py --module, e.g. FFXi.dll): its table and pinned build in
 * one descriptor, and the variable its translation reads as RD. */
typedef struct RtModule {
	const char *name;
	const RtEntry *table;
	unsigned count;
	uint32_t *delta;
	uint32_t base, timestamp, size, text_rva, text_size, packed_rva,
		packed_len, oep, reloc_rva;
} RtModule;

/* The module is mapped at runtime_base: sets its delta; rt_call_indirect and rt_lookup_any then
 * resolve guest addresses inside it. */
void rt_add_module(const RtModule *m, uint32_t runtime_base);
/* The translation at a runtime guest address, in FFXiMain or any added module. */
GuestFn rt_lookup_any(uint32_t runtime_addr);
#ifdef FFXI_WII
/*
 * 1: rt_lookup_any also caches targets in no image or module (the imports'
 * thunks), so rt_call_indirect sends them to the native handler without the
 * range checks and the longjmp scan. 0, the default: only translations are
 * cached. Set at the start or between frames (the lookupneg lever).
 */
extern int rt_lookup_neg;
/*
 * The Wii's per-thread lookup cache: the entries this thread wants, asked
 * before its first lookup (0: LOOKUP_CACHE), and freed at the thread's end.
 */
void rt_lookup_thread_entries(uint32_t n);
void rt_lookup_thread_exit(void);
#endif

#include <stdio.h>

/* Diagnostics: everything goes to stderr and, once set, to a log file. The fatal hook runs just
 * before abort (the Windows host shows a message box there). */
void rt_log(const char *fmt, ...);
void rt_set_log_lock(void (*lock)(void),
		     void (*unlock)(void)); /* rt_log's, for threads that log */
void rt_set_log(FILE *f);
typedef void (*RtFatalHook)(uint32_t addr, const char *what);
void rt_set_fatal_hook(RtFatalHook h);

/* Monotonic nanoseconds, from the platform layer (64-bit hosts: rdtsc is built on it). */
uint64_t rt_monotonic_ns(void);

/* The guest lock's yield (release, let a waiter in, reacquire), run at safepoints. */
void rt_set_yield(void (*yield)(void));

/* Called for indirect targets with no translation (imports, mostly). Returns nonzero if handled. */
typedef int (*RtNativeHandler)(Guest *g, uint32_t target);
void rt_set_native_handler(RtNativeHandler h);

/* recomp.py --wraps: a host wrapper runs at the wrapped function's entry, where esp holds the return
 * address and the arguments sit above it. rt_arg reads argument n (0-based); rt_return returns for
 * the function without running it (argbytes: what a stdcall callee pops, 0 for cdecl). To run the
 * original, call rt_orig_<name>(g) as is: the stack is still the caller's. */
static inline uint32_t rt_arg(Guest *g, unsigned n)
{
	return rd32(g->esp + 4 + 4 * n);
}
static inline void rt_return(Guest *g, uint32_t value, unsigned argbytes)
{
	g->eax = value;
	g->esp += 4 + argbytes;
}

/*
 * Hook registry: many handlers on one wrap or hook slot (recomp.py --wraps
 * and --hooks). The registry owns the slots, so set them only through these
 * calls. Lower order runs first. Equal orders run in the order they were
 * added. Adding a handler that is already there does nothing.
 *
 * A wrap handler runs the rest of its chain, and then the game's function,
 * with RT_NEXT. It skips them by returning for the function (rt_return).
 * rt_orig_<name> runs only the game's function.
 *
 * Every handler on a hook site runs, in order.
 *
 * Change handlers on the guest thread, or before the game starts.
 */
enum {
	RT_ORDER_FIRST = -100,
	RT_ORDER_EARLY = -10,
	RT_ORDER_NORMAL = 0,
	RT_ORDER_LATE = 10,
};

int rt_wrap_add(GuestFn *slot, int order, GuestFn fn);
void rt_wrap_remove(GuestFn *slot, GuestFn fn);
void rt_wrap_next(GuestFn *slot, GuestFn orig, GuestFn self, Guest *g);
int rt_hook_add(GuestFn *slot, int order, GuestFn fn);
void rt_hook_remove(GuestFn *slot, GuestFn fn);

#define RT_WRAP(name, order, fn) rt_wrap_add(&rt_wrap_##name, order, fn)
#define RT_UNWRAP(name, fn) rt_wrap_remove(&rt_wrap_##name, fn)
#define RT_WRAP_IF(name, on, order, fn) \
	((on) ? RT_WRAP(name, order, fn) : (RT_UNWRAP(name, fn), 0))
#define RT_NEXT(name, self, g) \
	rt_wrap_next(&rt_wrap_##name, rt_orig_##name, self, g)
#define RT_HOOK(name, order, fn) rt_hook_add(&rt_hook_##name, order, fn)
#define RT_UNHOOK(name, fn) rt_hook_remove(&rt_hook_##name, fn)
#define RT_HOOK_IF(name, on, order, fn) \
	((on) ? RT_HOOK(name, order, fn) : (RT_UNHOOK(name, fn), 0))
