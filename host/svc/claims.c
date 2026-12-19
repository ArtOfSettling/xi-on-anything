#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../../runtime/portable/winapi/d3d8.h"
#include "../../runtime/portable/winapi/user32.h"
#include "claims.h"

static const char *g_owner[CLAIM_COUNT];

static void apply(int what, int on)
{
	switch (what) {
	case CLAIM_CURSOR:
		d3d8_hide_cursor = on;
		user32_hide_cursor(on);
		break;
	case CLAIM_TARGET_ARROW:
		d3d8_hide_target_arrow = on;
		break;
	default:
		break;
	}
}

int claim_take(int what, const char *owner)
{
	if (what < 0 || what >= CLAIM_COUNT || !owner)
		return -1;
	if (g_owner[what] && strcmp(g_owner[what], owner)) {
		fprintf(stderr, "[claims] %s cannot have claim %d: %s has it\n",
			owner, what, g_owner[what]);
		return -1;
	}
	g_owner[what] = owner;
	apply(what, 1);
	return 0;
}

void claim_drop(int what, const char *owner)
{
	if (what < 0 || what >= CLAIM_COUNT || !owner || !g_owner[what] ||
	    strcmp(g_owner[what], owner))
		return;
	g_owner[what] = NULL;
	apply(what, 0);
}

const char *claim_owner(int what)
{
	return what < 0 || what >= CLAIM_COUNT ? NULL : g_owner[what];
}

int claim_game_cursor_shown(void)
{
	return d3d8_cursor_shown();
}
