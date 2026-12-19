/*
 * Search and Friend List (social.cpp): two screens of the main menu mod
 * (hub.cpp), drawn inside its sheet. The hub owns the sheet and hands each
 * screen the pointers that land on it. Game thread, but for social_draw.
 */
#ifndef MOD_SOCIAL_H
#define MOD_SOCIAL_H

#include "imgui.h"

enum SocialScreen { SOCIAL_SEARCH, SOCIAL_FRIENDS };

/* What a tap asks of the hub. */
enum SocialTap {
	SOCIAL_STAY,
	SOCIAL_BACK, /* back one level */
	SOCIAL_CLOSE, /* close the sheet: a game window opens */
};

/* The build has the screen, or XI_MODS_FAKE_SEARCH / _FRIENDS is set. */
bool social_ready(int screen);
void social_open(int screen);
/* Leaving the screen: the game's results window goes too. */
void social_close(void);
/* Reads the game: results, friends, your status. */
void social_frame(void);
void social_draw(ImDrawList *dl, ImVec2 a, ImVec2 b, float pt);
/* A pointer that went down on the sheet. Returns enum SocialTap. */
int social_pointer(int id, int phase, float x, float y);
/* Escape: 1 if the screen took it (a picker closed), else go back. */
int social_escape(void);

#endif
