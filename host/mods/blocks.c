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
 */
#include <stdint.h>
#include <string.h>

#include "blocks.h"
#include "build.h"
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
#define LOG_BLOCK 1
static int chat_window(uint32_t win)
{
	static const char *const names[4] = {
		"menu    logwindo",
		"menu    logwin2 ",
		"menu    spoolmsg",
		"menu    splmsg2 ",
	};
	/* the window's layout; its name is at +0x46 */
	uint32_t layout = xi_mapped(win + 4, 4) ? rd32(win + 4) : 0;

	if (!layout)
		return 0;
	for (unsigned int i = 0; i < 4; ++i)
		if (name_is(layout + 0x46, names[i]))
			return 1;
	return 0;
}

static void wrap_win_draw(Guest *g)
{
	uint32_t win = g->ecx;
	int16_t lock;

	if (!mods_blocks(MOD_BLOCK_CHAT_LOG) || !chat_window(win)) {
		rt_orig_win_draw(g);
		return;
	}
	/* the timers first, so opening and closing still finish */
	guest_thiscall(FFXI_MODS_WIN_TICK, win, 0, NULL);
	lock = (int16_t)rd16(win + 0x56);
	if (lock > 0)
		wr16(win + 0x56, (uint16_t)(lock - 1));
	rt_return(g, 0, 0);
}
#endif

void mods_hooks_init(void)
{
#if defined(FFXI_WRAP_MENU_OPEN)
	rt_wrap_menu_open = wrap_menu_open;
#endif
#if defined(MACRO_BLOCK)
	rt_wrap_macro_update = wrap_macro_update;
#endif
#if defined(LOG_BLOCK)
	rt_wrap_win_draw = wrap_win_draw;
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
