/*
 * Help Desk (helppage.cpp): the game's Help Desk rows, a screen of the
 * main menu mod (hub.cpp) drawn in its sheet. Game thread.
 */
#ifndef MOD_HELPPAGE_H
#define MOD_HELPPAGE_H

#include "imgui.h"

/* What a tap asks of the hub. */
enum HelpTap {
	HELPDESK_STAY,
	HELPDESK_BACK,
	HELPDESK_CLOSE, /* close the sheet, also after the game's opened */
	HELPDESK_CONFIG, /* open our Config screen */
};

/* The build has the game's Help Desk. */
bool helpdesk_ready(void);
void helpdesk_open(void);
void helpdesk_close(void);
void helpdesk_draw(ImDrawList *dl, ImVec2 a, ImVec2 b, float pt);
/* A pointer that went down on the sheet. Returns enum HelpTap. */
int helpdesk_pointer(int id, int phase, float x, float y);

#endif
