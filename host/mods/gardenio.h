/*
 * The Mog House's Gardening, through the game's own windows (gardenio.c).
 * Game thread.
 *
 * The Gardening row lists your flowerpots. A pot opens one of six picture
 * menus by what grows in it ("plnt1" to "plnt6"). Sow asks for a safe,
 * then lists its seeds.
 *
 * XI_MODS_FAKE_GARDEN=1 opens a fake "plnt1" and logs each pick without
 * sending it.
 */
#ifndef MOD_GARDENIO_H
#define MOD_GARDENIO_H

#include "gamewin.h"

#ifdef __cplusplus
extern "C" {
#endif

enum gardenio_list {
	GARDENIO_POTS = 1,
	GARDENIO_SEEDS,
};

int gardenio_ready(void);
int gardenio_fake(void);
/* Runs the Mog House menu's Gardening row: 1 when it ran. */
int gardenio_start(void);
/* 1 while one of Gardening's windows is open. */
int gardenio_on(void);
/* The pot menu open, 1 to 6 for "plnt1" to "plnt6", or 0. */
int gardenio_menu(void);
/* Runs row `row` of that menu as a confirm on it does. */
void gardenio_menu_pick(int menu, int row);
/* The safe picker, for Sow. */
int gardenio_safes(int *safe2);
void gardenio_pick_safe(int row);
/* The list open, enum gardenio_list, or 0. Fills up to max rows. */
int gardenio_items(struct gamewin_item *out, int max, int *n);
void gardenio_pick_item(int index);
/* Cancels the window open, as the game's cancel key does. */
void gardenio_cancel(void);

#ifdef __cplusplus
}
#endif

#endif
