/*
 * Mods: our own replacements for parts of the game's interface, one file
 * each, built for touch first. Each can be turned on and off in
 * Config > Advanced > Mods, and the choice is kept in <data>/mods.cfg.
 *
 * A mod draws inside the overlay's ImGui frame (host/addons/gui.cpp), in the
 * addons' pixels (xi_ui_size). Pointers (fingers on a phone, the mouse on a
 * desktop) reach mods before the game. They arrive on the platform's event
 * thread, so mods.c queues them and hands them over on the game's thread.
 *
 * A mod may also turn off a part of the game it replaces (mods_blocks). The
 * game hooks check it (blocks.c).
 */
#ifndef MODS_H
#define MODS_H

#ifdef __cplusplus
extern "C" {
#endif

/* The parts of the game a mod can turn off. */
enum ModBlock {
	MOD_BLOCK_COMMAND_MENU, /* the combat / command menu */
	MOD_BLOCK_MACROS, /* the macro palettes, by key, pad or touch */
	MOD_BLOCK_FACE_BUTTONS, /* the on-screen pad's face buttons, Target */
	MOD_BLOCK_CHAT_LOG, /* the game's chat log windows */
	MOD_BLOCK_PARTY_LIST, /* the game's party and alliance lists */
	MOD_BLOCK_TARGET, /* the game's target window */
	MOD_BLOCK_TRUST_LIST, /* the game's Trust list */
	MOD_BLOCK_COUNT,
};

enum ModPhase { MOD_DOWN, MOD_MOVE, MOD_UP, MOD_CANCEL };

struct mod_rect {
	float x, y, w, h;
};

struct mod {
	const char *key; /* in mods.cfg */
	const char *name; /* Config's row */
	const char *help;
	unsigned int blocks; /* bits of enum ModBlock, while on */
	void (*on)(int on);
	void (*frame)(void); /* game thread, every frame while on */
	/* inside the overlay's frame; w x h in the addons' pixels */
	void (*draw)(float w, float h);
	/*
	 * A pointer, in the addons' pixels. Down is offered only where the
	 * mod's last hit rects (mods_set_hits) say it has something. The mod
	 * then gets every move and the up of that pointer.
	 */
	void (*pointer)(int id, int phase, float x, float y);
	/* a line on its way to the game's chat log: its mode, game text */
	void (*chat)(int mode, const char *text);
};

int mods_count(void);
const struct mod *mods_at(int i);
int mods_on(int i);
void mods_set_on(int i, int on);
int mods_blocks(int block);

/*
 * The mods, one file each: actions.cpp, chat.cpp, party.cpp,
 * target.cpp, trusts.cpp.
 */
extern const struct mod MOD_ACTIONS, MOD_CHAT, MOD_PARTY, MOD_TARGET,
	MOD_TRUSTS;

/* Host side: modern.c, gui.cpp, touch.c, keys.c. */
void mods_init(const char *data_dir);
void mods_frame(void);
int mods_wants_draw(void);
void mods_draw(float w, float h);
/*
 * A pointer in the addons' pixels, from any thread. Returns 1 if a mod took
 * it (down) or holds it (move, up).
 */
int mods_pointer(int id, int phase, float x, float y);

/*
 * The game's side (blocks.c), game thread only. mods_game_hooks: this build
 * has the blocks and cmd_do_action. mods_cmd_action runs a command menu
 * entry by its id, as the menu does. mods_macro_now: the game's current
 * macro book (0-39) and set (0-9).
 */
void mods_hooks_init(void);
int mods_game_hooks(void);
int mods_cmd_action(int id);
int mods_macro_now(int *book, int *set);
/*
 * The game's party pick (<stpt>, <stal>, the party menus): 1 while one is
 * open, with the cursor row and the rows [lo, hi) it allows. Rows 0-5 are
 * party 1, 6-17 the alliance, -1 the fellow.
 */
int mods_party_pick(int *row, int *lo, int *hi);
int mods_party_pick_row(int row); /* picks it, as a tap on the list */
void mods_party_pick_cancel(void);
/*
 * Targets party row `row` (entity `index`) as F1-F6 do, and finishes a
 * <st> pick that allows it. Returns 1 if targeted.
 */
int mods_target_member(uint32_t index, int row);
double mods_game_seconds(void); /* the game clock, -1 if unknown */

/* Game thread: a chat log line (host/addons/hooks.c), for every mod on. */
void mods_chat_line(int mode, const char *text);

/*
 * Presses a key for the game and lets it go a few frames later: the game
 * reads the keyboard once a frame. One key at a time.
 */
void mods_press_key(int scancode);

/*
 * The game tried to open a part a mod blocks (enum ModBlock): the mod opens
 * its own instead. mods_take_open returns 1 once per request. Game thread.
 */
void mods_request_open(int block);
int mods_take_open(int block);

/* A mod's own: where it has something to press, in the addons' pixels. */
void mods_set_hits(const struct mod *m, const struct mod_rect *r, int n);

#ifdef __cplusplus
}
#endif
#endif
