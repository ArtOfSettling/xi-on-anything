/*
 * Menu hub: the game's main menu as one touch sheet.
 *
 *  - The menu key, or the Menu key on the left edge, opens a sheet of 16
 *    tiles in place of the game's main menu (blocks.c). A tile runs the
 *    game's own menu row, so its checks, sounds and messages stay.
 *    Equipment and Trusts open those mods when they are on.
 *  - Tiles show what changed: job and levels, bag space, party size, the
 *    zone, macro set, treasure waiting for your lot, new linkshell lines.
 *  - Recent lists the last tiles, equip sets and tells, newest first.
 *  - Game menu opens the game's own menu, for the rows the hub leaves out.
 *
 * Monstrosity keeps the game's menu. Game data is read in frame() on the
 * game thread. draw() uses only that.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "imgui.h"

#include "../svc/game.h"
#include "host.h"
#include "mods.h"
#include "../svc/res.h"
#include "ui.hpp"
#include "../svc/xi.h"

namespace
{

/* player_t, partymember_t, inventory_t (host/addons/game_fields.inc) */
enum : uint32_t {
	PL_MAIN_JOB = 0x8,
	PL_MAIN_LEVEL = 0x9,
	PL_SUB_JOB = 0xa,
	PL_SUB_LEVEL = 0xb,
	PM_TARGET_INDEX = 0x1c,
	PM_ZONE = 0x32,
	PM_ACTIVE = 0x7a,
	/* the treasure pool: 10 slots; Use 2 is in the pool, Status 0 unlotted */
	INV_POOL = 0xfcb4,
	POOL_SLOT = 0x58,
	POOL_USE = 0x0,
	POOL_STATUS = 0x30,
};

enum Tile {
	T_STATUS,
	T_EQUIP,
	T_ITEMS,
	T_MAGIC,
	T_ABILITIES,
	T_TRUSTS,
	T_PARTY,
	T_MAP,
	T_LINKSHELL,
	T_MACROS,
	T_TREASURE,
	T_EMOTES,
	T_KEY_ITEMS,
	T_CONFIG,
	T_GAME_MENU,
	T_LOG_OUT,
	NTILES,
};

const char *const NAMES[NTILES] = {
	"Status",    "Equipment", "Items",     "Magic",	  "Abilities", "Trusts",
	"Party",     "Map",	  "Linkshell", "Macros",  "Treasure",  "Emotes",
	"Key Items", "Config",	  "Game menu", "Log out",
};

enum {
	RECENT = 6,
	MAX_SPOTS = 48,
	POOL_SLOTS = 10,
};

/* points */
const float MARGIN = 8, KEY = 44, HEAD_H = 32, RECENT_W = 190, ROW_H = 44,
	    GAP = 4;

const ImU32 BADGE = IM_COL32(220, 70, 60, 255),
	    DOT = IM_COL32(240, 200, 90, 255),
	    SUB = IM_COL32(235, 238, 242, 170);

enum Kind { K_NONE, K_BACK, K_SHEET, K_KEY, K_CLOSE, K_TILE, K_RECENT };

struct Spot {
	Kind kind;
	int i;
	ImVec2 a, b;
};

struct TileNow {
	char sub[48];
	int badge;
	bool dot, grey;
};

struct RecentNow {
	int kind, arg;
	char text[48];
};

struct St {
	bool open = false, have = false;
	int tells = 0, linkshell = 0; /* lines since last looked */
	/* read in frame() */
	TileNow tiles[NTILES] = {};
	bool mog = false;
	RecentNow recent[RECENT] = {};
	int nrecent = 0;
	/* the held pointer */
	int held = -1;
	Spot press = {};
	/* this frame's layout */
	Spot spots[MAX_SPOTS];
	int nspots = 0;
	float pt = 1;
} S;

int lang(void)
{
	return xi_game_language() == 0 ? 1 : 0;
}

/* --- what the tiles show ------------------------------------------------- */

const char *job_abbr(int id)
{
	const ResJob *j = id ? res_job((uint32_t)id) : NULL;

	return j && j->abbr[lang()] ? j->abbr[lang()] : "";
}

void read_status(void)
{
	uint32_t p = xi_game_player();
	TileNow *t = &S.tiles[T_STATUS];
	int mj, sj;

	t->sub[0] = 0;
	if (!p)
		return;
	mj = xi_game_rd8(p + PL_MAIN_JOB);
	sj = xi_game_rd8(p + PL_SUB_JOB);
	if (sj)
		snprintf(t->sub, sizeof(t->sub), "%s%d / %s%d", job_abbr(mj),
			 xi_game_rd8(p + PL_MAIN_LEVEL), job_abbr(sj),
			 xi_game_rd8(p + PL_SUB_LEVEL));
	else if (mj)
		snprintf(t->sub, sizeof(t->sub), "%s%d", job_abbr(mj),
			 xi_game_rd8(p + PL_MAIN_LEVEL));
}

/* Party size, and how many of them are trusts you called. */
void read_party(void)
{
	int members = 0, trusts = 0;
	uint32_t pm0 = xi_game_party_member(0);
	const ResZone *z;

	for (uint32_t i = 0; i < 6; ++i) {
		uint32_t p = xi_game_party_member(i);

		if (!p || !xi_game_rd8(p + PM_ACTIVE))
			continue;
		++members;
		if (i && xi_game_own_trust(xi_game_entity(
				 xi_game_rd32(p + PM_TARGET_INDEX))))
			++trusts;
	}
	snprintf(S.tiles[T_PARTY].sub, sizeof(S.tiles[T_PARTY].sub), "%d/6",
		 members ? members : 1);
	S.tiles[T_TRUSTS].sub[0] = 0;
	if (trusts)
		snprintf(S.tiles[T_TRUSTS].sub, sizeof(S.tiles[T_TRUSTS].sub),
			 "%d called", trusts);
	S.tiles[T_PARTY].grey = mods_party_trusts_only() != 0;

	z = pm0 ? res_zone(xi_game_rd16(pm0 + PM_ZONE)) : NULL;
	snprintf(S.tiles[T_MAP].sub, sizeof(S.tiles[T_MAP].sub), "%s",
		 z && z->name[lang()] ? z->name[lang()] : "");
}

void read_treasure(void)
{
	uint32_t inv = xi_game_inventory();
	TileNow *t = &S.tiles[T_TREASURE];

	t->badge = 0;
	t->dot = false;
	for (uint32_t k = 0; inv && k < POOL_SLOTS; ++k) {
		uint32_t s = inv + INV_POOL + k * POOL_SLOT;

		if (xi_game_rd8(s + POOL_USE) != 2)
			continue;
		++t->badge;
		if (!xi_game_rd8(s + POOL_STATUS))
			t->dot = true;
	}
	t->grey = t->badge == 0;
}

void read_recent(void)
{
	const char *text;

	S.nrecent = 0;
	while (S.nrecent < RECENT) {
		RecentNow *r = &S.recent[S.nrecent];

		if (!mods_recent_get(S.nrecent, &r->kind, &r->arg, &text))
			break;
		snprintf(r->text, sizeof(r->text), "%s", text);
		++S.nrecent;
	}
}

void refresh(void)
{
	int c = xi_game_container_count(0), m = xi_game_container_max(0);
	int book, set, own;

	read_status();
	read_party();
	read_treasure();
	read_recent();
	/* slots run 1..max-1 */
	S.tiles[T_ITEMS].sub[0] = 0;
	if (c >= 0 && m > 1)
		snprintf(S.tiles[T_ITEMS].sub, sizeof(S.tiles[T_ITEMS].sub),
			 "%d/%d", c, m - 1);
	S.tiles[T_MACROS].sub[0] = 0;
	if (mods_macro_now(&book, &set))
		snprintf(S.tiles[T_MACROS].sub, sizeof(S.tiles[T_MACROS].sub),
			 "Book %d, Set %d", book + 1, set + 1);
	S.mog = mods_mog_house(&own) != 0;
	S.tiles[T_MAP].grey = S.mog && !own;
	S.tiles[T_LINKSHELL].badge = S.linkshell;
}

/* --- running a tile ------------------------------------------------------ */

void open_hub(void)
{
	S.open = true;
	S.tells = 0;
	mods_sheet_claim(&MOD_HUB);
	refresh();
}

void close_hub(void)
{
	S.open = false;
	mods_sheet_release(&MOD_HUB);
}

/* Mods that replace a window open it; otherwise the game's own row. */
void run_tile(int t)
{
	if (t != T_GAME_MENU && t != T_LOG_OUT)
		mods_recent_add(MOD_RECENT_TILE, t,
				t == T_MAP && S.mog ? "Mog House" : NAMES[t]);
	switch (t) {
	case T_STATUS:
		mods_main_menu_row(0, 1);
		break;
	case T_EQUIP:
		if (!mods_blocks(MOD_BLOCK_EQUIP_WINDOW))
			mods_main_menu_row(0, 2);
		else if (!mods_equip_open())
			mods_request_open(MOD_BLOCK_EQUIP_WINDOW);
		break;
	case T_ITEMS:
		mods_main_menu_row(0, 4);
		break;
	case T_MAGIC:
		mods_main_menu_row(0, 3);
		break;
	case T_ABILITIES:
		mods_main_menu_row(0, 5);
		break;
	case T_TRUSTS:
		if (mods_blocks(MOD_BLOCK_TRUST_LIST))
			mods_request_open(MOD_BLOCK_TRUST_LIST);
		else
			mods_game_trust_list();
		break;
	case T_PARTY:
		mods_main_menu_row(0, 6);
		break;
	case T_MAP: {
		int own;

		mods_map_mode(mods_mog_house(&own));
		mods_main_menu_row(0, 12);
		break;
	}
	case T_LINKSHELL:
		S.linkshell = 0;
		mods_main_menu_row(0, 9);
		break;
	case T_MACROS:
		mods_main_menu_row(1, 6);
		break;
	case T_TREASURE:
		mods_cmd_action(12); /* the command menu's Treasure */
		break;
	case T_EMOTES:
		mods_emote_list();
		break;
	case T_KEY_ITEMS:
		mods_main_menu_row(1, 3);
		break;
	case T_CONFIG:
		mods_main_menu_row(1, 7);
		break;
	case T_GAME_MENU:
		mods_game_main_menu();
		break;
	case T_LOG_OUT:
		/* the game's row asks first; /logout would not */
		mods_main_menu_row(1, 12);
		break;
	default:
		break;
	}
}

void run_recent(const RecentNow *r)
{
	if (r->kind == MOD_RECENT_TILE && r->arg >= 0 && r->arg < NTILES &&
	    !S.tiles[r->arg].grey)
		run_tile(r->arg);
	else if (r->kind == MOD_RECENT_EQSET && mods_eqset_apply(r->arg))
		mods_recent_add(MOD_RECENT_EQSET, r->arg, r->text);
}

/* --- drawing ------------------------------------------------------------- */

float P(float points)
{
	return points * S.pt;
}

void spot(Kind k, int i, ImVec2 a, ImVec2 b)
{
	if (S.nspots < MAX_SPOTS)
		S.spots[S.nspots++] = Spot{ k, i, a, b };
}

bool pressed(Kind k, int i)
{
	return S.held >= 0 && S.press.kind == k && S.press.i == i;
}

/* Text shrunk to fit w, then clipped to it. */
void text_fit(ImDrawList *dl, bool bold, float size, ImVec2 at, float w,
	      ImU32 col, const char *t, bool centre = false)
{
	ImFont *f = mod_font(bold);
	ImVec2 sz = f->CalcTextSizeA(size, FLT_MAX, 0, t);

	if (sz.x > w && sz.x > 0) {
		size = SDL_max(size * w / sz.x, size * 0.75f);
		sz = f->CalcTextSizeA(size, FLT_MAX, 0, t);
	}
	if (centre && sz.x < w)
		at.x += (w - sz.x) / 2;
	ImVec4 clip(at.x, at.y, at.x + w, at.y + sz.y + 2);
	dl->AddText(f, size, at, col, t, NULL, 0, &clip);
}

void key(ImDrawList *dl, Kind k, int i, ImVec2 a, ImVec2 b, const char *t,
	 bool lit = false, float size = 13)
{
	float pad = P(4),
	      th = mod_font(1)->CalcTextSizeA(P(size), FLT_MAX, 0, "A").y;

	dl->AddRectFilled(a, b,
			  lit		? MOD_KEY_LIT :
			  pressed(k, i) ? MOD_KEY_BG_DOWN :
					  MOD_KEY_BG);
	dl->AddRect(a, b, MOD_KEY_EDGE, 0, 0, P(1));
	text_fit(dl, true, P(size),
		 ImVec2(a.x + pad, a.y + (b.y - a.y - th) / 2),
		 b.x - a.x - 2 * pad, lit ? MOD_TEXT_DARK : MOD_TEXT, t, true);
	spot(k, i, a, b);
}

/* A count in a red pill, its right edge at x. */
void badge(ImDrawList *dl, float x, float y, int n)
{
	char t[8];
	float size = P(11), h = P(16), w;

	snprintf(t, sizeof(t), "%d", n > 99 ? 99 : n);
	w = SDL_max(h,
		    mod_font(1)->CalcTextSizeA(size, FLT_MAX, 0, t).x + P(8));
	dl->AddRectFilled(ImVec2(x - w, y), ImVec2(x, y + h), BADGE, h / 2);
	text_fit(dl, true, size, ImVec2(x - w, y + P(1)), w, MOD_TEXT, t, true);
}

void draw_tile(ImDrawList *dl, int t, ImVec2 a, ImVec2 b)
{
	const TileNow *n = &S.tiles[t];
	float pad = P(8), rx = b.x - pad;
	const char *name = t == T_MAP && S.mog ? "Mog House" : NAMES[t];

	dl->AddRectFilled(a, b,
			  pressed(K_TILE, t) && !n->grey ? MOD_KEY_BG_DOWN :
							   MOD_KEY_BG);
	dl->AddRect(a, b, MOD_KEY_EDGE, 0, 0, P(1));
	if (n->badge > 0) {
		badge(dl, rx, a.y + pad, n->badge);
		rx -= P(28);
	}
	if (n->dot)
		dl->AddCircleFilled(ImVec2(rx - P(4), a.y + pad + P(8)), P(5),
				    DOT);
	text_fit(dl, true, P(15), ImVec2(a.x + pad, a.y + pad),
		 rx - a.x - pad - P(10), n->grey ? MOD_TEXT_DIM : MOD_TEXT,
		 name);
	if (n->sub[0])
		text_fit(dl, false, P(12), ImVec2(a.x + pad, a.y + pad + P(22)),
			 b.x - a.x - 2 * pad, n->grey ? MOD_TEXT_DIM : SUB,
			 n->sub);
	spot(K_TILE, t, a, b);
}

void draw_recent(ImDrawList *dl, ImVec2 a, ImVec2 b)
{
	static const char *const KINDS[3] = { "Menu", "Equip set", "Tell" };
	float y = a.y + P(24), pad = P(6);

	dl->AddText(mod_font(1), P(13), ImVec2(a.x, a.y + P(4)), MOD_TEXT,
		    "Recent");
	if (!S.nrecent)
		dl->AddText(mod_font(0), P(12), ImVec2(a.x, y + P(4)),
			    MOD_TEXT_DIM, "Nothing yet");
	for (int i = 0; i < S.nrecent && y + P(ROW_H) <= b.y; ++i) {
		const RecentNow *r = &S.recent[i];
		ImVec2 ra(a.x, y), rb(b.x, y + P(ROW_H));

		dl->AddRectFilled(ra, rb,
				  pressed(K_RECENT, i) ? MOD_KEY_BG_DOWN :
							 MOD_KEY_BG);
		dl->AddRect(ra, rb, MOD_KEY_EDGE, 0, 0, P(1));
		text_fit(dl, false, P(10), ImVec2(ra.x + pad, ra.y + pad),
			 rb.x - ra.x - 2 * pad, MOD_TEXT_DIM,
			 r->kind >= 0 && r->kind < 3 ? KINDS[r->kind] : "");
		text_fit(dl, true, P(13),
			 ImVec2(ra.x + pad, ra.y + pad + P(14)),
			 rb.x - ra.x - 2 * pad, MOD_TEXT, r->text);
		spot(K_RECENT, i, ra, rb);
		y += P(ROW_H) + P(GAP);
	}
}

void draw_sheet(ImDrawList *dl, float w, float h)
{
	float pw = SDL_min(w - P(32), P(780)), ph = SDL_min(h - P(32), P(470));
	float m = P(MARGIN), x0 = (w - pw) / 2, y0 = (h - ph) / 2;
	float y, gw, tw, th;

	/* a tap outside the sheet closes it */
	dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), IM_COL32(0, 0, 0, 110));
	spot(K_BACK, 0, ImVec2(0, 0), ImVec2(w, h));
	dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + pw, y0 + ph),
			  IM_COL32(10, 12, 16, 235));
	dl->AddRect(ImVec2(x0, y0), ImVec2(x0 + pw, y0 + ph), MOD_KEY_EDGE, 0,
		    0, P(1));
	spot(K_SHEET, 0, ImVec2(x0, y0), ImVec2(x0 + pw, y0 + ph));

	dl->AddText(mod_font(1), P(16), ImVec2(x0 + m, y0 + m + P(7)), MOD_TEXT,
		    "Menu");
	key(dl, K_CLOSE, 0, ImVec2(x0 + pw - m - P(72), y0 + m),
	    ImVec2(x0 + pw - m, y0 + m + P(HEAD_H)), "Close");
	y = y0 + m + P(HEAD_H) + P(6);

	gw = pw - 2 * m - P(RECENT_W) - P(8);
	tw = (gw - 3 * P(GAP)) / 4;
	th = (y0 + ph - m - y - 3 * P(GAP)) / 4;
	for (int t = 0; t < NTILES; ++t) {
		float tx = x0 + m + (float)(t % 4) * (tw + P(GAP));
		float ty = y + (float)(t / 4) * (th + P(GAP));

		draw_tile(dl, t, ImVec2(tx, ty), ImVec2(tx + tw, ty + th));
	}
	draw_recent(dl, ImVec2(x0 + pw - m - P(RECENT_W), y),
		    ImVec2(x0 + pw - m, y0 + ph - m));
}

void draw(float w, float h)
{
	ImDrawList *dl = ImGui::GetForegroundDrawList();
	struct mod_rect hits[2];
	float kx, ky;
	int n = 0;

	S.nspots = 0;
	S.pt = mod_points(w);
	if (!xi_game_char()) {
		mods_set_hits(&MOD_HUB, NULL, 0);
		return;
	}
	if (S.open) {
		draw_sheet(dl, w, h);
		hits[n++] = mod_rect{ 0, 0, w, h };
	}
	/* over the Trusts mod's key, on the same edge */
	kx = P(4);
	ky = (h - P(KEY)) / 2 - P(KEY) - P(6);
	key(dl, K_KEY, 0, ImVec2(kx, ky), ImVec2(kx + P(KEY), ky + P(KEY)),
	    "Menu", S.open, 11);
	if (S.tells > 0 && !S.open)
		badge(dl, kx + P(KEY) + P(4), ky - P(4), S.tells);
	hits[n++] = mod_rect{ kx, ky, P(KEY), P(KEY) };
	mods_set_hits(&MOD_HUB, hits, n);
}

/* --- touch --------------------------------------------------------------- */

/* The last spot drawn is on top: the backdrop comes first. */
const Spot *spot_at(float x, float y)
{
	for (int i = S.nspots - 1; i >= 0; --i) {
		const Spot *s = &S.spots[i];

		if (x >= s->a.x && x < s->b.x && y >= s->a.y && y < s->b.y)
			return s;
	}
	return NULL;
}

void tap(const Spot *s)
{
	switch (s->kind) {
	case K_KEY:
		/* through the game's checks; the wrap asks for the hub */
		if (S.open)
			close_hub();
		else if (!mods_main_menu_key() && mods_main_menu_ok())
			open_hub();
		break;
	case K_BACK:
	case K_CLOSE:
		close_hub();
		break;
	case K_TILE:
		if (s->i < 0 || s->i >= NTILES || S.tiles[s->i].grey)
			break;
		close_hub();
		run_tile(s->i);
		break;
	case K_RECENT:
		if (s->i < 0 || s->i >= S.nrecent)
			break;
		close_hub();
		run_recent(&S.recent[s->i]);
		break;
	default:
		break;
	}
}

void pointer(int id, int phase, float x, float y)
{
	if (phase == MOD_DOWN) {
		const Spot *s = spot_at(x, y);

		if (S.held >= 0)
			return;
		S.held = id;
		S.press = s ? *s : Spot{};
		return;
	}
	if (id != S.held || phase == MOD_MOVE)
		return;
	Spot p = S.press;

	S.held = -1;
	S.press = Spot{};
	if (phase == MOD_CANCEL || p.kind == K_NONE)
		return;
	const Spot *over = spot_at(x, y);
	if (over && over->kind == p.kind && over->i == p.i)
		tap(&p); /* like a button: fires on release over it */
}

/* --- the mod ------------------------------------------------------------- */

void on(int on)
{
	if (!on) {
		S.open = false;
		S.held = -1;
	}
}

void frame(void)
{
	if (mods_take_open(MOD_BLOCK_MAIN_MENU)) {
		/* the menu key again closes it, as it closes the game's menu */
		if (S.open)
			close_hub();
		else if (mods_main_menu_ok())
			open_hub();
	}
	if (S.open && !mods_sheet_held(&MOD_HUB))
		S.open = false;
	if (!S.open)
		mods_sheet_release(&MOD_HUB);
	if (!xi_game_char()) {
		close_hub();
		return;
	}
	if (S.open && !mods_main_menu_ok())
		close_hub();
	if (S.open)
		refresh();
}

/* "Name>> text" for a tell to you. */
void tell_name(const char *t, char *out, size_t cap)
{
	const char *gt = strstr(t, ">>");
	size_t n;

	out[0] = 0;
	if (!gt || gt == t)
		return;
	n = SDL_min((size_t)(gt - t), cap - 1);
	memcpy(out, t, n);
	out[n] = 0;
	while (n && out[n - 1] == ' ')
		out[--n] = 0;
}

/* Tells and linkshell lines, counted until you look. */
void chat(int mode, const char *text)
{
	char line[160], name[40], entry[48];

	if (mode == 14 || mode == 214) {
		++S.linkshell;
		return;
	}
	if (mode != 12)
		return;
	if (!S.open)
		++S.tells;
	res_utf8(text, (size_t)-1, line, sizeof(line), 0);
	tell_name(line, name, sizeof(name));
	if (!name[0])
		return;
	snprintf(entry, sizeof(entry), "Tell from %s", name);
	mods_recent_add(MOD_RECENT_TELL, 0, entry);
}

} // namespace

extern "C" const struct mod MOD_HUB = {
	"hub",
	"Menu hub",
	"One touch sheet for the main menu, with what is new. Opens in place of the game's main menu.",
	1u << MOD_BLOCK_MAIN_MENU,
	on,
	frame,
	draw,
	pointer,
	chat,
};
