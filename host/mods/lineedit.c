/*
 * Typing a short text through the game's input line. See lineedit.h.
 *
 * Enter hands the line to parse_input, which the host routes through
 * xi_command (svc/cmd.c). That raises a "command" event before the line
 * reaches the game, so a client on the event bus can take it there.
 * Escape closes the line with no event. While a line is taken, the host
 * skips its aliases and commands for typed lines (xi_cmd_typed_text).
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lineedit.h"
#include "mods.h"
#include "../svc/chat.h"
#include "../svc/cmd.h"
#include "../svc/events.h"
#include "../svc/keys.h"

enum {
	/* frames for the input line to open, and for Enter's event to come */
	OPEN_WAIT = 30,
	CLOSE_WAIT = 4,
	CAP = 256,
	PHRASE = 0xfd, /* an auto-translate phrase: 0xfd, 4 bytes, 0xfd */
	DIK_ESCAPE = 0x01,
};

static struct {
	int on, max, wait, done;
	char typed[CAP], taken[CAP];
} L;

/* Frames left before our Escape is let go; 0 when it is not down. */
static int g_escape;

static void stop(void)
{
	L.on = 0;
	xi_cmd_typed_text(0);
}

static int listens(const char *name)
{
	return L.on && !strcmp(name, "command");
}

static int active(void)
{
	return L.on;
}

/* Only a line the player typed: other mods' lines go on as before. */
static void on_event(struct xi_event *e, int kind)
{
	size_t n;

	(void)kind;
	if (!L.on || L.done || e->injected || strcmp(e->name, "command"))
		return;
	n = e->size < CAP - 1 ? e->size : CAP - 1;
	memcpy(L.taken, e->data, n);
	L.taken[n] = 0;
	L.done = 1;
	e->blocked = 1;
}

static const struct xi_events_client CLIENT = { on_event, listens, active };

static int sjis_lead(unsigned char c)
{
	return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc);
}

/* Cuts s to max bytes, keeping letters and phrases whole. */
static void cut(const char *s, int max, char *out, size_t n)
{
	const unsigned char *u = (const unsigned char *)s;
	size_t len = strlen(s), i = 0, step;

	while (i < len) {
		step = u[i] == PHRASE ? 6 : sjis_lead(u[i]) ? 2 : 1;
		if (i + step > len || (int)(i + step) > max || i + step >= n)
			break;
		i += step;
	}
	memcpy(out, s, i);
	out[i] = 0;
}

int le_begin(const char *text, int max)
{
	static int added;

	if (L.on || g_escape || xi_chat_typing())
		return 0;
	if (!added) {
		if (xi_events_add(&CLIENT))
			return 0;
		added = 1;
	}
	if (!mods_chat_open(text))
		return 0;
	memset(&L, 0, sizeof(L));
	L.on = 1;
	xi_cmd_typed_text(1);
	L.max = max;
	L.wait = OPEN_WAIT;
	snprintf(L.typed, sizeof(L.typed), "%s", text);
	return 1;
}

int le_poll(char *out, size_t n)
{
	char line[CAP];

	if (!L.on)
		return LE_IDLE;
	if (L.done) {
		cut(L.taken, L.max, out, n);
		stop();
		return LE_DONE;
	}
	if (xi_chat_typing()) {
		L.wait = CLOSE_WAIT;
		if (xi_chat_input(line, sizeof(line)) >= 0)
			snprintf(L.typed, sizeof(L.typed), "%s", line);
	} else if (--L.wait <= 0) {
		/* closed with no line: Escape, or Enter on an empty line */
		stop();
		return LE_CANCEL;
	}
	cut(L.typed, L.max, out, n);
	return LE_TYPING;
}

void le_end(void)
{
	/*
	 * Escape shuts the input line, as the player's would. It stays down
	 * a frame, so the game sees it whichever way it reads the keyboard.
	 */
	if (L.on && !g_escape && xi_chat_typing()) {
		xi_key_inject(DIK_ESCAPE, 1);
		g_escape = 2;
	}
	stop();
}

void le_frame(void)
{
	if (g_escape && --g_escape == 0)
		xi_key_inject(DIK_ESCAPE, 0);
}

int le_active(void)
{
	return L.on;
}
