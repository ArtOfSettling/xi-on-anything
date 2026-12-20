/*
 * The Mog House's Gardening. See gardenio.h.
 *
 * Addresses are recomp/meta/builds.json "names" (2026-12-03 in the
 * comments). The Mog House row runs "/garden", which lists the pots: the
 * item list with the pot source [0x106655d8]. A pot opens "plnt1" to
 * "plnt6", whose handlers are at 0x106655c0 + 4 * (n - 1) (0x10208360 and
 * on). Each sends its own packets (0xfc to 0xff). Sow opens the safe
 * picker with the callback 0x102083e0, which lists that safe's seeds with
 * the seed source [0x106655dc]. The windows are in gamewin.c.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "build.h"
#include "gamewin.h"
#include "gardenio.h"
#include "mods.h"

#if defined(FFXI_MODS_GARDEN_MENUS) && defined(FFXI_MODS_GARDEN_POTS) && \
	defined(FFXI_MODS_GARDEN_SEEDS)
#define GARDEN 1
#endif

enum {
	MENUS = 6,
	ROW_GARDEN = 4, /* the "myroom" row */
	FAKE_MENU = 1, /* "plnt1": Examine, Sow, Return */
	ROW_SOW = 2,
	ROW_RETURN = 3,
};

#if defined(GARDEN)
static const char *const NAMES[MENUS] = {
	"menu    plnt1   ", "menu    plnt2   ", "menu    plnt3   ",
	"menu    plnt4   ", "menu    plnt5   ", "menu    plnt6   ",
};
#endif

static struct {
	int fake;
	int fake_menu; /* the fake menu open, 0 for none */
	int fake_safes;
} g;

int gardenio_fake(void)
{
	static int read;
	const char *v;

	if (!read) {
		read = 1;
		v = getenv("XI_MODS_FAKE_GARDEN");
		g.fake = v && v[0] && strcmp(v, "0") != 0;
	}
	return g.fake;
}

int gardenio_ready(void)
{
#if defined(GARDEN)
	return 1;
#else
	return gardenio_fake();
#endif
}

int gardenio_start(void)
{
	if (gardenio_fake()) {
		fprintf(stderr, "[garden] fake start\n");
		g.fake_menu = FAKE_MENU;
		g.fake_safes = 0;
		return 1;
	}
	return mods_sub_menu_row(MOD_SUB_MOGHOUSE, ROW_GARDEN) == 2;
}

static uint32_t list_of(int *which)
{
#if defined(GARDEN)
	uint32_t w = gamewin_list(FFXI_MODS_GARDEN_POTS);

	*which = GARDENIO_POTS;
	if (w)
		return w;
	*which = GARDENIO_SEEDS;
	w = gamewin_list(FFXI_MODS_GARDEN_SEEDS);
	if (w)
		return w;
#endif
	*which = 0;
	return 0;
}

int gardenio_menu(void)
{
	static uint32_t names[MENUS];

	if (gardenio_fake())
		return g.fake_safes ? 0 : g.fake_menu;
#if defined(GARDEN)
	for (int i = 0; i < MENUS; ++i)
		if (gamewin_menu_open(NAMES[i], &names[i]))
			return i + 1;
#else
	(void)names;
#endif
	return 0;
}

int gardenio_safes(int *safe2)
{
	if (gardenio_fake()) {
		*safe2 = 1;
		return g.fake_safes;
	}
	return gamewin_safes(safe2);
}

int gardenio_on(void)
{
	int which, safe2;

	if (gardenio_fake())
		return g.fake_menu != 0;
	return gardenio_menu() || gardenio_safes(&safe2) ||
	       list_of(&which) != 0;
}

void gardenio_menu_pick(int menu, int row)
{
	if (gardenio_fake()) {
		fprintf(stderr, "[garden] fake menu %d row %d\n", menu, row);
		if (row == ROW_SOW)
			g.fake_safes = 1;
		else if (row == ROW_RETURN)
			g.fake_menu = 0;
		return;
	}
#if defined(GARDEN)
	if (menu < 1 || menu > MENUS || gardenio_menu() != menu)
		return;
	fprintf(stderr, "[garden] menu %d row %d\n", menu, row);
	gamewin_menu_pick(FFXI_MODS_GARDEN_MENUS + (uint32_t)(menu - 1) * 4,
			  row);
#else
	(void)row;
#endif
}

void gardenio_pick_safe(int row)
{
	if (gardenio_fake()) {
		fprintf(stderr, "[garden] fake safe row %d\n", row);
		g.fake_safes = 0;
		return;
	}
	fprintf(stderr, "[garden] safe row %d\n", row);
	gamewin_pick_safe(row);
}

int gardenio_items(struct gamewin_item *out, int max, int *n)
{
	int which;
	uint32_t w;

	*n = 0;
	if (gardenio_fake())
		return 0;
	w = list_of(&which);
	if (!w)
		return 0;
	*n = gamewin_list_rows(w, out, max);
	return which;
}

void gardenio_pick_item(int index)
{
	int which;
	uint32_t w;

	if (gardenio_fake())
		return;
	w = list_of(&which);
	fprintf(stderr, "[garden] list %d row %d\n", which, index);
	gamewin_list_pick(w, index);
}

void gardenio_cancel(void)
{
	int which, safe2, menu;
	uint32_t w;

	if (gardenio_fake()) {
		fprintf(stderr, "[garden] fake cancel\n");
		if (g.fake_safes)
			g.fake_safes = 0;
		else
			g.fake_menu = 0;
		return;
	}
	if (gardenio_safes(&safe2)) {
		gamewin_pick_safe(0);
		return;
	}
	menu = gardenio_menu();
#if defined(GARDEN)
	if (menu) {
		gamewin_menu_cancel(FFXI_MODS_GARDEN_MENUS +
				    (uint32_t)(menu - 1) * 4);
		return;
	}
#else
	(void)menu;
#endif
	w = list_of(&which);
	if (w)
		gamewin_list_cancel(w);
}
