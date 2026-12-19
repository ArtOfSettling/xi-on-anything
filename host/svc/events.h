/*
 * The event bus. Services raise what the game does (commands, chat lines,
 * packets, keys) and every client sees it in turn. The Lua addon host is
 * one client. Native mods can be others.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * One event. The service fills what the event has. A client may set
 * blocked, a modified buffer or mode, and the next client sees that.
 */
struct xi_event {
	/* command, text_in, text_out, packet_in, packet_out, key, mouse, ... */
	const char *name;
	int mode, injected, blocked;
	uint32_t id;
	const uint8_t *data;
	size_t size; /* the original: command line, chat text, packet */
	uint8_t *mod;
	/* the modified copy, updated by a client (mod_cap 0: none) */
	size_t mod_size, mod_cap;
	int mode_mod;
	const uint8_t *chunk;
	size_t chunk_size; /* packets: the whole buffer's packets */
	uint32_t sequence;
	int x, y, delta, msg; /* mouse: window message, game pixels, wheel */
	uint32_t key, flags, vk;
	int down; /* keys: DIK code, flags, virtual key */
	int handled; /* any client returned true */
};

/*
 * A client. kind is a Lua addon kind (xi, ashita, windower), or -1 for
 * all; a native client takes only -1. listens says whether it handles an
 * event by name. active says whether it wants events at all: services skip
 * work nobody would see.
 */
struct xi_events_client {
	void (*raise)(struct xi_event *e, int kind);
	int (*listens)(const char *name);
	int (*active)(void);
};

/* 0, or -1 if there are too many clients. */
int xi_events_add(const struct xi_events_client *c);

void xi_raise(struct xi_event *e);
/* Raises to Lua addons of one kind only (-1: every client). */
void xi_raise_kind(struct xi_event *e, int kind);
int xi_any_listens(const char *name);
int xi_events_active(void);

#ifdef __cplusplus
}
#endif
