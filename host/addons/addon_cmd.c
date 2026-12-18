/*
 * The addon host's own commands, added to the commands service
 * (svc/cmd.h):
 *
 *   - "//addon" and "/addon": load, unload, reload, list, prof.
 *   - Windower's "//lua": load, unload, reload, list, command.
 *   - Ashita's "/load", "/unload" and "/reload".
 *   - Windower's "//config" FrameRateDivisor.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "plat.h"

#define CHAT_MODE 207

static void chatf(const char *fmt, ...)
{
	char line[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	xi_chat_write(CHAT_MODE, line);
}

static int kind_of(const char *s)
{
	for (int k = 0; k < XI_KINDS; ++k)
		if (!strcasecmp(s, xi_kind_name[k]))
			return k;
	return -1;
}

/* The words of a line, without the slashes before the first. */
static int words(const char *line, char w[][256], int max)
{
	while (*line == '/')
		++line;
	return xi_cmd_words(line, w, max);
}

static void addon_list(void)
{
	unsigned int n = xi_addon_count();

	chatf("addons loaded: %u", n);
	for (unsigned int i = 0; i < n; ++i) {
		Addon *a = xi_addon_at(i);

		chatf("  %s (%s)%s", a->name, xi_kind_name[a->kind],
		      a->dead ? " - stopped (crashed)" : "");
	}
}

static void unload_or_say(const char *name)
{
	Addon *a = xi_addon_find(name);

	if (!a)
		chatf("addon: %s is not loaded", name);
	else
		xi_addon_unload(a);
}

static void reload_or_load(const char *name, int kind)
{
	Addon *a = xi_addon_find(name);

	if (!a)
		xi_addon_load(name, kind);
	else
		xi_addon_reload(a);
}

/*
 * load, unload, reload, list, prof (prof.c). kind_hint lets Windower's
 * "//lua" prefer its own folder.
 */
static int addon_command(char w[][256], int n, int kind_hint)
{
	const char *op = n > 1 ? w[1] : "list";
	int kind = n > 3 ? kind_of(w[3]) : kind_hint;

	if (!strcasecmp(op, "load") || !strcasecmp(op, "l")) {
		if (n < 3) {
			chatf("usage: addon load <name> [xi|ashita|windower]");
			return 1;
		}
		if (kind_hint >= 0 && n <= 3 && !xi_addon_load(w[2], kind_hint))
			return 1;
		if (kind_hint < 0 || n > 3)
			xi_addon_load(w[2], kind);
		return 1;
	}
	if (!strcasecmp(op, "unload") || !strcasecmp(op, "u")) {
		if (n < 3)
			chatf("usage: addon unload <name>");
		else
			unload_or_say(w[2]);
		return 1;
	}
	if (!strcasecmp(op, "reload") || !strcasecmp(op, "r")) {
		if (n < 3)
			chatf("usage: addon reload <name>");
		else
			reload_or_load(w[2], kind);
		return 1;
	}
	if (!strcasecmp(op, "unloadall")) {
		while (xi_addon_count())
			xi_addon_unload(xi_addon_at(xi_addon_count() - 1));
		return 1;
	}
	if (!strcasecmp(op, "list") || !strcasecmp(op, "l")) {
		addon_list();
		return 1;
	}
	if (!strcasecmp(op, "prof")) {
		xi_prof_command(w, n);
		return 1;
	}
	chatf("addon: load, unload, reload, list, prof");
	return 1;
}

/* "//addon" and "/addon"; "/addons" too. */
static int cmd_addon(const char *line, int console)
{
	char w[8][256];
	int n = words(line, w, 8);

	if (console && !strcasecmp(w[0], "addons"))
		return 0;
	return addon_command(w, n, -1);
}

/* Windower: lua load|l, unload|u, reload|r, list, command|c <name> <args> */
static int cmd_lua(const char *line, int console)
{
	char w[8][256], again[1100];
	int n = words(line, w, 8);

	if (!console)
		return 0;
	if (n > 1 && (!strcasecmp(w[1], "command") || !strcasecmp(w[1], "c") ||
		      !strcasecmp(w[1], "invoke") || !strcasecmp(w[1], "i"))) {
		if (n < 3) {
			chatf("usage: lua command <addon> <args>");
			return 1;
		}
		while (*line == '/')
			++line;
		snprintf(again, sizeof(again), "//%s %s", w[2],
			 xi_cmd_rest(line, 3));
		xi_command(again, 1, 1);
		return 1;
	}
	return addon_command(w, n, XI_KIND_WINDOWER);
}

/* Ashita: /load, /unload, /reload <name> */
static int cmd_load(const char *line, int console)
{
	char w[2][256];
	int n = words(line, w, 2);

	if (console || n < 2)
		return 0;
	if (!strcasecmp(w[0], "load")) {
		xi_addon_load(w[1], XI_KIND_ASHITA);
	} else if (!strcasecmp(w[0], "unload")) {
		Addon *a = xi_addon_find(w[1]);

		if (a)
			xi_addon_unload(a);
	} else {
		reload_or_load(w[1], XI_KIND_ASHITA);
	}
	return 1;
}

/*
 * Windower's Config plugin, FrameRateDivisor only. 0 uncaps the frame rate
 * (FastCS, through a cutscene). Any other value hands it back to the
 * player's own (Config > Display > Frame Rate). Taking FastCS's default
 * instead would hold it at 30 after every cutscene.
 */
static int cmd_config(const char *line, int console)
{
	char w[4][256], *end;
	int n = words(line, w, 4);
	long d;

	if (!console)
		return 0;
	if (n != 3 || strcasecmp(w[1], "FrameRateDivisor")) {
		chatf("config: %s is not supported here (FrameRateDivisor is)",
		      n > 1 ? w[1] : "a setting");
		return 1;
	}
	d = strtol(w[2], &end, 10);
	if (*end || d < 0) {
		chatf("config: FrameRateDivisor takes 0 (uncapped) or 1 and up (your own frame rate)");
		return 1;
	}
	xi_fps_request(d == 0 ? 0 : -1);
	return 1;
}

void xi_addon_commands_init(void)
{
	xi_cmd_add("addon", cmd_addon);
	xi_cmd_add("addons", cmd_addon);
	xi_cmd_add("lua", cmd_lua);
	xi_cmd_add("load", cmd_load);
	xi_cmd_add("unload", cmd_load);
	xi_cmd_add("reload", cmd_load);
	xi_cmd_add("config", cmd_config);
}
