/*
 * The host's lifecycle: setup, frame and shutdown, each a list of named
 * handlers run in order. Built-in features and mods add themselves here
 * instead of being called by hand from host64.c.
 *
 * Lower order runs first. Equal orders run in the order they were added.
 * All three phases run on the guest thread.
 */
#ifndef XI_SVC_LIFE_H
#define XI_SVC_LIFE_H

#include <stdint.h>

enum life_phase {
	LIFE_SETUP, /* once, after the host's own setup, before the game */
	LIFE_FRAME, /* every frame, at present, before frame pacing */
	LIFE_SHUTDOWN, /* once, after the game returns */
	LIFE_PHASES
};

typedef void (*life_fn)(void);

/*
 * Orders. In the frame phase the host's own steps sit at FIRST (probes),
 * FIXES (game fixes and fast paths), UI (the menus, cexi and the addon host)
 * and LATE (presence, logs, platform input). NORMAL runs after the addon
 * host and before LATE.
 */
enum {
	LIFE_ORDER_FIRST = -300,
	LIFE_ORDER_FIXES = -200,
	LIFE_ORDER_UI = -100,
	LIFE_ORDER_NORMAL = 0,
	LIFE_ORDER_LATE = 100,
};

/*
 * name is shown in logs and profiles, and must outlive the entry. Returns 0,
 * or -1 if the phase is full. Adding the same fn twice does nothing.
 */
int life_add(enum life_phase phase, int order, const char *name, life_fn fn);
void life_remove(enum life_phase phase, life_fn fn);
void life_run(enum life_phase phase);

/* A clock, in nanoseconds (clock.c, not in the service tests). */
uint64_t life_now_ns(void);

/* The phase's handlers, in run order, for Config pages and logs. */
int life_count(enum life_phase phase);
const char *life_name(enum life_phase phase, int i);

#endif
