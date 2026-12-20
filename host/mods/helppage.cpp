/*
 * Help Desk: the game's Help Desk rows. See helppage.hpp.
 *
 * The rows are the first ones the game's Help Desk lists (0x10214ad0),
 * with the lines it shows for them, from string table 9. Config opens our
 * Config screen. The others open the game's own Help Desk, as its main
 * menu row does, and close the sheet: its searches, primer and mentor
 * windows stay the game's.
 */
#include <stdio.h>
#include <string.h>

#include "imgui.h"

#include "helppage.hpp"
#include "menulist.hpp"
#include "mods.h"
#include "../svc/res.h"

namespace
{

enum {
	CAT_HELPDESK = 9,
	CAT_TITLES = 0xd,
	T_HELP_DESK = 60,
	SOCIAL_PAGE = 1,
	SOCIAL_HELP_DESK = 8,
	NAME = 64,
	HELP = 320,
	NROWS = 5,
	ROW_CONFIG = 4,
};

/* Label and line ids in string table 9, in the game's order. */
const int LABEL[NROWS] = { 0xc3, 0x12b, 0xcf, 0xc5, 0xc6 };
const int LINE[NROWS] = { 0xd5, 0x12c, 0xd8, 0xd7, 0xd9 };

struct St {
	MenuList list;
	MenuRow rows[NROWS];
	char label[NROWS][NAME], help[NROWS][HELP];
	char title[NAME], crumb[96];
} S;

void game_text(int cat, int id, char *out, size_t n)
{
	char raw[HELP];

	out[0] = 0;
	if (mods_game_string(cat, id, raw, sizeof(raw)))
		res_utf8(raw, (size_t)-1, out, n, 0);
}

} // namespace

bool helpdesk_ready(void)
{
	char raw[NAME];

	return mods_game_string(CAT_HELPDESK, LABEL[0], raw, sizeof(raw)) != 0;
}

void helpdesk_open(void)
{
	menu_list_reset(&S.list);
	game_text(CAT_TITLES, T_HELP_DESK, S.title, sizeof(S.title));
	snprintf(S.crumb, sizeof(S.crumb), "Menu / %s", S.title);
	for (int i = 0; i < NROWS; ++i) {
		game_text(CAT_HELPDESK, LABEL[i], S.label[i], NAME);
		game_text(CAT_HELPDESK, LINE[i], S.help[i], HELP);
		S.rows[i] = MenuRow{ S.label[i], S.help[i], MENU_END_NAV,
				     false,	 0,	    NULL,
				     0 };
	}
}

void helpdesk_close(void)
{
	menu_list_reset(&S.list);
}

void helpdesk_draw(ImDrawList *dl, ImVec2 a, ImVec2 b, float pt)
{
	MenuListView v;

	v.crumb = S.crumb;
	v.title = S.title;
	v.side_title = "";
	v.side = NULL;
	v.nside = 0;
	v.side_lit = -1;
	v.rows = S.rows;
	v.nrows = NROWS;
	v.side_tags = NULL;
	v.side_warn = 0;
	menu_list_draw(&S.list, dl, a, b, pt, &v);
}

int helpdesk_pointer(int id, int phase, float x, float y)
{
	int i = -1, t = menu_list_pointer(&S.list, id, phase, x, y, &i);

	switch (t) {
	case MENU_TAP_BACK:
		return HELPDESK_BACK;
	case MENU_TAP_CLOSE:
		return HELPDESK_CLOSE;
	case MENU_TAP_ROW:
		if (i == ROW_CONFIG)
			return HELPDESK_CONFIG;
		if (i >= 0 && i < NROWS &&
		    mods_main_menu_row(SOCIAL_PAGE, SOCIAL_HELP_DESK))
			return HELPDESK_CLOSE;
		break;
	default:
		break;
	}
	return HELPDESK_STAY;
}
