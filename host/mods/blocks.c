/*
 * The game's side of the mods: the parts of the game a mod turns off, and
 * the game functions a mod calls (recomp/meta/builds.json "wraps" and
 * "addresses", mods_*). A build without them keeps its own menu and
 * palettes, and the mods run the game's text commands instead.
 *
 *   menu_open     window *__thiscall (mgr, const char name[16], bool, bool),
 *                 ret 0xc
 * Every way the command menu opens comes here: confirm with or without a
 * target, by key, pad or mouse, and the Check window closing. Refusing its
 * two names ("playermo", and "mp_pmode" in Monstrosity) leaves nothing set:
 * the callers only skip a sound when no window came back.
 *
 *   macro_update  void __thiscall (ctl), once a frame from the main loop
 * Everything the game's macros do: the pad palettes, the Ctrl / Alt ones,
 * Ctrl / Alt + 1-0, the set keys, and running a macro's lines. Skipped while
 * blocked, after closing a palette left open and stopping a macro left
 * running.
 *
 *   win_draw      void __thiscall (window), once a frame per window shown
 * The chat log windows stay open, so the input line, the event window and
 * the party list keep their places, and the event window keeps the "more"
 * arrow it borrows from the log. Only their drawing is skipped, the way
 * the game skips windows under an expanded event window.
 * The party lists stay open the same way, so F1-F6, the party picks of
 * <stpt> and <stal>, and the party menus still work.
 * The target window stays open too: it keeps the target's arrows and the
 * sub-target pick. Its draw also draws those arrows, so they are drawn
 * here in its place.
 *
 *   magic_open    void __cdecl (int type, int arrange, int zero)
 * Opens a magic list: from the command menu and from Magic's type list.
 * Type 8 is Trust. The Trusts mod opens its sheet in its place. Arrange
 * stays the game's.
 *
 *   tgt_icons_draw void __thiscall (icons), from the buff window's draw
 * The target's status icons. They have no window of their own.
 */
#include <stdint.h>
#include <string.h>

#include "blocks.h"
#include "build.h"
#include "game.h"
#include "gthread.h"
#include "gwin.h"
#include "host.h"
#include "mods.h"

#if defined(FFXI_WRAP_MENU_OPEN) || defined(FFXI_WRAP_WIN_DRAW)
static int name_is(uint32_t p, const char *name)
{
	for (int i = 0; i < 16; ++i)
		if (!xi_mapped(p + (uint32_t)i, 1) ||
		    rd8(p + (uint32_t)i) != (uint8_t)name[i])
			return 0;
	return 1;
}
#endif

#if defined(FFXI_WRAP_MENU_OPEN)
static void wrap_menu_open(Guest *g)
{
	uint32_t name = rt_arg(g, 0);

	if (mods_blocks(MOD_BLOCK_COMMAND_MENU) &&
	    (name_is(name, "menu    playermo") ||
	     name_is(name, "menu    mp_pmode"))) {
		rt_return(g, 0, 0xc);
		return;
	}
	/* the full log opens only from the log's own input, which checks */
	if (mods_blocks(MOD_BLOCK_CHAT_LOG) &&
	    name_is(name, "menu    fulllog ")) {
		rt_return(g, 0, 0xc);
		return;
	}
	rt_orig_menu_open(g);
}
#endif

#if defined(FFXI_WRAP_MACRO_UPDATE) && defined(FFXI_MODS_MENU_CLOSE) && \
	defined(FFXI_MODS_MACRO_CLOSE_PAD) && defined(FFXI_MODS_MENU_MGR)
#define MACRO_BLOCK 1

enum {
	CTL_CONTAINER = 0x4, /* the macros of the current set */
	CTL_PAD = 0xc, /* a pad palette is open */
	CTL_HELD = 0xd, /* a Ctrl / Alt palette is shown: 1 or 2 */
	RUN_LINE = 0x21c4, /* the running macro's next line, -1 idle */
};

static void close_menu(const char *name)
{
	static uint32_t names[2];
	int k = name[11] == '1' ? 0 : 1; /* "menu    mcr1pall" or mcr2 */

	if (!names[k])
		names[k] = gheap_strdup(name);
	guest_thiscall(FFXI_MODS_MENU_CLOSE, FFXI_MODS_MENU_MGR, 1, &names[k]);
}

static void wrap_macro_update(Guest *g)
{
	uint32_t ctl = g->ecx, c;

	if (!mods_blocks(MOD_BLOCK_MACROS)) {
		rt_orig_macro_update(g);
		return;
	}
	if (rd8(ctl + CTL_PAD))
		guest_thiscall(FFXI_MODS_MACRO_CLOSE_PAD, ctl, 0, NULL);
	if (rd8(ctl + CTL_HELD)) {
		close_menu("menu    mcr1pall");
		close_menu("menu    mcr2pall");
		wr8(ctl + CTL_HELD, 0);
	}
	c = rd32(ctl + CTL_CONTAINER);
	if (c && rd32(c + RUN_LINE) != 0xffffffffu)
		wr32(c + RUN_LINE, 0xffffffffu);
	rt_return(g, 0, 0);
}
#endif

#if defined(FFXI_WRAP_WIN_DRAW) && defined(FFXI_MODS_WIN_TICK)
#define WIN_BLOCK 1
#define WIN_TARGET 7 /* hidden_window()'s target window entry */
/* The windows a block hides, by name; -1 when none. */
static int hidden_window(uint32_t win)
{
	static const struct {
		int block;
		char name[17];
	} wins[8] = {
		{ MOD_BLOCK_CHAT_LOG, "menu    logwindo" },
		{ MOD_BLOCK_CHAT_LOG, "menu    logwin2 " },
		{ MOD_BLOCK_CHAT_LOG, "menu    spoolmsg" },
		{ MOD_BLOCK_CHAT_LOG, "menu    splmsg2 " },
		{ MOD_BLOCK_PARTY_LIST, "menu    partywin" },
		{ MOD_BLOCK_PARTY_LIST, "menu    raid1   " },
		{ MOD_BLOCK_PARTY_LIST, "menu    raid2   " },
		{ MOD_BLOCK_TARGET, "menu    targetwi" },
	};
	/* the window's layout; its name is at +0x46 */
	uint32_t layout = xi_mapped(win + 4, 4) ? rd32(win + 4) : 0;

	if (!layout)
		return -1;
	for (unsigned int i = 0; i < 8; ++i)
		if (mods_blocks(wins[i].block) &&
		    name_is(layout + 0x46, wins[i].name))
			return (int)i;
	return -1;
}

#if FFXI_MODERN && defined(FFXI_MODS_TGT_PICK_COLOR)
#define TARGET_ARROWS 1
enum {
	PICK_FOE = 0xe0d04040u, /* the pick colour on a foe */
	ARROW_SUB = 0xe04040d0u,
	ARROW_MAIN = 0xe0808080u,
};

static void sprite(uint32_t shape, uint16_t x, uint16_t y, uint32_t colour)
{
	guest_thiscall(FFXI_MODERN_SPRITE_DRAW, shape, 5,
		       (uint32_t[]){ (uint32_t)(int32_t)(int16_t)x,
				     (uint32_t)(int32_t)(int16_t)y, colour, 0,
				     0 });
}

/*
 * The last lines of the target window's draw, kept while it is hidden:
 * the arrow over the target and, during a sub-target pick, the arrow
 * over the pick and its highlight. The window's per-frame step still
 * runs, so the arrows' places stay current.
 */
static void target_arrows(uint32_t win)
{
	uint32_t h = rd32(win + 0xc), log = rd32(FFXI_MODERN_LOG_INST);
	uint32_t ev = log ? rd32(log + 0x20) : 0, t = xi_game_target();
	uint32_t act, me, shape, colour = ARROW_SUB, id = 0x99;
	int32_t self = xi_game_player_index();

	/* the game draws nothing under an open event window */
	if (ev && rd8(ev + 0x48) && rd32(ev + 8) != win &&
	    !(rd8(win + 0x34) & 0x40))
		return;
	/* nor while the window closes */
	if (!h || !rd8(win + 0x6a) || rd32(win + 0x10) == 0xe)
		return;
	act = t && rd8(t + 0x20) ? rd32(t + 0xc) : 0;
	if (rd8(h + 0xb8)) {
		me = self >= 0 ? xi_game_entity((uint32_t)self) : 0;
		me = me ? rd32(me + 0xa0) : 0;
		colour = guest_thiscall(FFXI_MODS_TGT_PICK_COLOR, h, 5,
					(uint32_t[]){ me, act, ARROW_SUB,
						      PICK_FOE, 0xe0d0d040u });
		/* Config 0x99 bit 7 turns the highlight off; never on foes */
		if (!(guest_call(FFXI_MODERN_CONFIG_GET, 1, &id) & 0x80) &&
		    colour != PICK_FOE && act)
			wr32(act + 0x88, rd32(act + 0x88) | 0x600);
	}
	shape = rd32(h + 0x78 + 4u * rd8(h + 0xba));
	if (!shape)
		return;
	if (rd16(h + 0xbc))
		sprite(shape, rd16(h + 0xbc), rd16(h + 0xbe), ARROW_MAIN);
	if (rd8(h + 0xb8))
		sprite(shape, rd16(h + 0xc0), rd16(h + 0xc2), colour);
}
#endif

static void wrap_win_draw(Guest *g)
{
	uint32_t win = g->ecx, h;
	int16_t lock;
	int which;

	which = mods_blocks(MOD_BLOCK_CHAT_LOG) ||
				mods_blocks(MOD_BLOCK_PARTY_LIST) ||
				mods_blocks(MOD_BLOCK_TARGET) ?
			hidden_window(win) :
			-1;
	if (which < 0) {
		rt_orig_win_draw(g);
		return;
	}
	h = rd32(win + 0xc);
	/* The fishing and event gauges stay the game's. */
	if (which == WIN_TARGET && h && rd8(h + 0x65)) {
		rt_orig_win_draw(g);
		return;
	}
	/*
	 * The target's status icons step above the party list by its left
	 * edge, which only its drawing writes: put that edge off screen.
	 * Only partywin's handler has the field.
	 */
	if (which == 4 && h && xi_mapped(h + 0x5c, 2))
		wr16(h + 0x5c, 0x7fff);
	/* the timers first, so opening and closing still finish */
	guest_thiscall(FFXI_MODS_WIN_TICK, win, 0, NULL);
	lock = (int16_t)rd16(win + 0x56);
	if (lock > 0)
		wr16(win + 0x56, (uint16_t)(lock - 1));
#if defined(TARGET_ARROWS)
	if (which == WIN_TARGET)
		target_arrows(win);
#endif
	rt_return(g, 0, 0);
}
#endif

#if defined(FFXI_WRAP_TGT_ICONS_DRAW)
/* The target's status icons, drawn by the buff window's draw. */
static void wrap_tgt_icons_draw(Guest *g)
{
	if (!mods_blocks(MOD_BLOCK_TARGET)) {
		rt_orig_tgt_icons_draw(g);
		return;
	}
	rt_return(g, 0, 0);
}
#endif

#if defined(FFXI_WRAP_MAGIC_OPEN)
static void wrap_magic_open(Guest *g)
{
	/*
	 * The type list closes its own window right after this call, so not
	 * opening the list is safe (2026-12-03 0x10140bd6).
	 */
	if (mods_blocks(MOD_BLOCK_TRUST_LIST) && rt_arg(g, 0) == 8 &&
	    rt_arg(g, 1) == 0) {
		mods_request_open(MOD_BLOCK_TRUST_LIST);
		rt_return(g, 0, 0);
		return;
	}
	rt_orig_magic_open(g);
}
#endif

void mods_hooks_init(void)
{
#if defined(FFXI_WRAP_MAGIC_OPEN)
	rt_wrap_magic_open = wrap_magic_open;
#endif
#if defined(FFXI_WRAP_MENU_OPEN)
	rt_wrap_menu_open = wrap_menu_open;
#endif
#if defined(MACRO_BLOCK)
	rt_wrap_macro_update = wrap_macro_update;
#endif
#if defined(WIN_BLOCK)
	rt_wrap_win_draw = wrap_win_draw;
#endif
#if defined(FFXI_WRAP_TGT_ICONS_DRAW)
	rt_wrap_tgt_icons_draw = wrap_tgt_icons_draw;
#endif
}

int mods_game_hooks(void)
{
#if defined(FFXI_WRAP_MENU_OPEN) && defined(MACRO_BLOCK) && \
	defined(FFXI_MODS_CMD_ACTION)
	return 1;
#else
	return 0;
#endif
}

int mods_cmd_action(int id)
{
#if defined(FFXI_MODS_CMD_ACTION)
	uint32_t arg = (uint32_t)id;

	guest_thiscall(FFXI_MODS_CMD_ACTION, 0, 1, &arg);
	return 1;
#else
	(void)id;
	return 0;
#endif
}

int mods_macro_now(int *book, int *set)
{
#if defined(FFXI_MODS_MACRO_CTL)
	uint32_t ctl = rd32(FFXI_MODS_MACRO_CTL), c = ctl ? rd32(ctl + 4) : 0;

	if (!c || !xi_mapped(c + 0x1dc0, 4))
		return 0;
	*set = (int)(rd32(c + 0x1db8) / 2);
	*book = (int)rd32(c + 0x1dc0);
	return *set >= 0 && *set < 10 && *book >= 0 && *book < 40;
#else
	(void)book;
	(void)set;
	return 0;
#endif
}

/* --- party picks and targets --------------------------------------------- */

#if defined(FFXI_MODS_PARTY_PICK) && defined(FFXI_MODS_PARTY_LIST)
/* The party pick's cursor block (P) and its fields. */
enum {
	PICK_CALLBACK = 0x4, /* non-zero while a party pick is open */
	PICK_HI = 0x13, /* rows [lo, hi), int8; lo -1 allows the fellow */
	PICK_LO = 0x14,
	PICK_HI2 = 0x15, /* the same, at the alliance stage */
	PICK_LO2 = 0x16,
	PICK_STAGE = 0x1c,
};

static void pick_range(int *lo, int *hi)
{
	uint32_t p = FFXI_MODS_PARTY_PICK;
	int stage = rd32(p + PICK_STAGE) != 0;

	*hi = (int8_t)rd8(p + (stage ? PICK_HI2 : PICK_HI));
	*lo = (int8_t)rd8(p + (stage ? PICK_LO2 : PICK_LO));
}
#endif

int mods_party_pick(int *row, int *lo, int *hi)
{
#if defined(FFXI_MODS_PARTY_PICK) && defined(FFXI_MODS_PARTY_LIST)
	if (!rd32(FFXI_MODS_PARTY_PICK + PICK_CALLBACK))
		return 0;
	*row = (int32_t)rd32(FFXI_MODS_PARTY_PICK);
	pick_range(lo, hi);
	return 1;
#else
	(void)row;
	(void)lo;
	(void)hi;
	return 0;
#endif
}

/* Event 5 confirms the party pick, 6 cancels it, as keys and pad do. */
static int pick_event(int event, int row)
{
#if defined(FFXI_MODS_PARTY_PICK) && defined(FFXI_MODS_PARTY_LIST)
	uint32_t h = rd32(FFXI_MODS_PARTY_LIST), vt = h ? rd32(h) : 0;
	uint32_t args[2];

	if (!vt || !xi_mapped(vt + 0x48, 4) ||
	    !rd32(FFXI_MODS_PARTY_PICK + PICK_CALLBACK))
		return 0;
	if (event == 5) {
		/* the game's own mouse path: move the cursor, then confirm */
		wr32(FFXI_MODS_PARTY_PICK, (uint32_t)row);
		args[0] = (uint32_t)row;
		args[1] = 1;
		guest_thiscall(rd32(vt + 0x48), h, 2, args);
	}
	args[0] = (uint32_t)event;
	args[1] = 0;
	guest_thiscall(rd32(vt + 0x18), h, 2, args);
	return 1;
#else
	(void)event;
	(void)row;
	return 0;
#endif
}

int mods_party_pick_row(int row)
{
	int r, lo, hi;

	if (!mods_party_pick(&r, &lo, &hi) || row < lo || row >= hi)
		return 0;
	return pick_event(5, row);
}

void mods_party_pick_cancel(void)
{
	pick_event(6, 0);
}

int mods_target_member(uint32_t index, int row)
{
	uint32_t t = xi_game_target_manager();
	int r;

	if (!t)
		return 0;
#if defined(FFXI_MODS_TGT_CONFIRM)
	/* a <st> pick: only the rows it allows, as F1-F6 check */
	if (rd32(t + 0xc4) && !rd8(t + 0x59)) {
		uint32_t allow = rd32(t + 0x60);
		uint32_t need = row == 0 ? 0x200 : row < 6 ? 4 : 8;
		uint32_t zero = 0;

		if (!(allow & need))
			return 0;
		r = xi_game_set_target_as(index, 0);
		if (r == 1)
			guest_thiscall(FFXI_MODS_TGT_CONFIRM, t, 1, &zero);
		return r == 1;
	}
#endif
	(void)row;
	r = xi_game_set_target_as(index, 0);
	return r >= 0;
}

double mods_game_seconds(void)
{
#if defined(FFXI_MODS_GAME_CLOCK)
	return (double)guest_call(FFXI_MODS_GAME_CLOCK, 0, NULL);
#else
	return -1;
#endif
}
