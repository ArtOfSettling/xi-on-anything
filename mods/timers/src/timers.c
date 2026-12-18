/*
 * Timers: a native port of Windower's Timers plugin. It shows your ability
 * and spell recasts, and timers that addons and players make:
 *
 *	timers (c)reate <name> <seconds> <up|down> [icon]
 *	timers (d)elete <name>
 *
 * An icon is a PNG under the Windower folder's plugins/icons/, as
 * "spells/00001" or "abilities/00001.png". Addons send these through
 * windower.send_command, so they reach the plugin as they did on Windows.
 *
 * Not ported: the durations of buffs you cast, and plugins/settings/
 * timers.xml. The list's place is in mods.cfg ([timers] x and y).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xi_mod.h"

#define MAX_TIMERS 64
#define NAME_LEN 64
#define SPELLS 1024
#define ABILITY_SLOTS 31
#define TICKS 60.0f /* the game's recast timers count 1/60 s */

enum kind { CUSTOM, ABILITY, SPELL };

struct timer {
	char name[NAME_LEN];
	enum kind kind;
	int up; /* the bar fills, not drains */
	float total, left; /* seconds */
	uint64_t end_ns; /* custom timers */
	uint32_t icon;
	int key; /* recast id, for recasts */
};

static struct timer g_custom[MAX_TIMERS];
static int g_ncustom;
static struct timer g_shown[MAX_TIMERS];
static int g_nshown;
/* The longest each recast was seen at: the bar's full length. */
static float g_ability_total[256], g_spell_total[SPELLS];

static struct timer *custom(const char *name)
{
	for (int i = 0; i < g_ncustom; ++i)
		if (!strcmp(g_custom[i].name, name))
			return &g_custom[i];
	return NULL;
}

static void delete(const char *name)
{
	struct timer *t = custom(name);

	if (t)
		*t = g_custom[--g_ncustom];
}

static uint32_t icon(const char *spec)
{
	char path[512];
	size_t n;

	if (!spec || !*spec)
		return 0;
	n = (size_t)snprintf(path, sizeof(path), "%swindower/plugins/icons/%s",
			     xi_data_dir(), spec);
	if (n >= sizeof(path) - 4)
		return 0;
	if (n < 4 || strcmp(path + n - 4, ".png"))
		strcat(path, ".png");
	return draw_image_load(path);
}

static void create(const char *name, float secs, int up, const char *spec)
{
	struct timer *t = custom(name);

	if (secs <= 0)
		return;
	if (!t) {
		if (g_ncustom == MAX_TIMERS)
			return;
		t = &g_custom[g_ncustom++];
	}
	memset(t, 0, sizeof(*t));
	snprintf(t->name, sizeof(t->name), "%s", name);
	t->kind = CUSTOM;
	t->up = up;
	t->total = secs;
	t->end_ns = life_now_ns() + (uint64_t)(secs * 1e9f);
	t->icon = icon(spec);
}

static int command(const char *line, int console)
{
	char w[6][256];
	int n = xi_cmd_words(line, w, 6);

	(void)console;
	if (n >= 4 && (!strcmp(w[1], "create") || !strcmp(w[1], "c"))) {
		create(w[2], (float)atof(w[3]), n > 4 && !strcmp(w[4], "up"),
		       n > 5 ? w[5] : NULL);
		return 1;
	}
	if (n >= 3 && (!strcmp(w[1], "delete") || !strcmp(w[1], "d"))) {
		delete(w[2]);
		return 1;
	}
	xi_chat_write(207, "timers (c)reate <name> <seconds> <up|down> [icon]");
	xi_chat_write(207, "timers (d)elete <name>");
	return 1;
}

static void add_shown(const char *name, enum kind kind, float left, float total,
		      int up, uint32_t img)
{
	struct timer *t;

	if (g_nshown == MAX_TIMERS)
		return;
	t = &g_shown[g_nshown++];
	snprintf(t->name, sizeof(t->name), "%s", name);
	t->kind = kind;
	t->left = left;
	t->total = total > left ? total : left;
	t->up = up;
	t->icon = img;
}

static void abilities(void)
{
	for (uint32_t i = 0; i < ABILITY_SLOTS; ++i) {
		uint32_t timer, id;
		const ResAbility *a;
		float left;

		if (!xi_game_ability_recast(i, &timer, &id, NULL, NULL, NULL) ||
		    !timer || id > 255)
			continue;
		left = (float)timer / TICKS;
		if (left > g_ability_total[id])
			g_ability_total[id] = left;
		a = res_ability_by_recast(id);
		add_shown(a && *a->name[0] ? a->name[0] : "Ability", ABILITY,
			  left, g_ability_total[id], 0, 0);
	}
}

static void spells(void)
{
	static uint8_t seen[SPELLS];

	memset(seen, 0, sizeof(seen));
	for (uint32_t i = 0; i < res_spell_count() && i < SPELLS; ++i) {
		const ResSpell *s = res_spell(i);
		int32_t timer;
		float left;

		if (!s || !*s->name[0] || s->id >= SPELLS || seen[s->id])
			continue;
		seen[s->id] = 1;
		timer = xi_game_spell_recast(s->id);
		if (timer <= 0) {
			g_spell_total[s->id] = 0;
			continue;
		}
		left = (float)timer / TICKS;
		if (left > g_spell_total[s->id])
			g_spell_total[s->id] = left;
		add_shown(s->name[0], SPELL, left, g_spell_total[s->id], 0, 0);
	}
}

static void step(void)
{
	uint64_t now = life_now_ns();

	g_nshown = 0;
	for (int i = 0; i < g_ncustom; ++i) {
		struct timer *t = &g_custom[i];

		if (now >= t->end_ns) {
			*t = g_custom[--g_ncustom];
			--i;
			continue;
		}
		add_shown(t->name, CUSTOM, (float)(t->end_ns - now) / 1e9f,
			  t->total, t->up, t->icon);
	}
	abilities();
	spells();
}

static uint32_t bar_colour(enum kind k)
{
	return k == CUSTOM  ? 0xC04A9A5Au :
	       k == ABILITY ? 0xC0A8803Cu :
			      0xC0507ABEu;
}

static void draw(uint32_t w, uint32_t h)
{
	float s = xi_ui_scale(), size = 14 * s, row = 20 * s, width = 220 * s;
	float x = (float)w * config_get_float("timers", "x", 0.78f);
	float y = (float)h * config_get_float("timers", "y", 0.30f);

	for (int i = 0; i < g_nshown; ++i, y += row + 2 * s) {
		const struct timer *t = &g_shown[i];
		float part = t->total > 0 ? t->left / t->total : 0;
		float bx = x + (t->icon ? row + 2 * s : 0);
		float fill = t->up ? 1 - part : part;
		char clock[16];
		int secs = (int)(t->left + 0.999f);

		if (t->icon)
			draw_image(t->icon, x, y, x + row, y + row,
				   0xFFFFFFFFu);
		draw_rect(bx, y, x + width, y + row, 0xA0101010u);
		draw_rect(bx, y, bx + (x + width - bx) * fill, y + row,
			  bar_colour(t->kind));
		draw_text(bx + 4 * s, y + 3 * s, size, 0xFFFFFFFFu, t->name);
		snprintf(clock, sizeof(clock), "%d:%02d", secs / 60, secs % 60);
		draw_text(x + width - 4 * s - draw_text_width(size, clock),
			  y + 3 * s, size, 0xFFFFFFFFu, clock);
	}
}

int mod_timers(void)
{
	life_add(LIFE_FRAME, LIFE_ORDER_NORMAL, "timers", step);
	draw_add("timers", DRAW_OVER, draw);
	return xi_cmd_add("timers", command);
}
