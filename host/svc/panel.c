#include <SDL3/SDL.h>

#include "../../runtime/portable/gfx.h"
#include "../../runtime/portable/winapi/d3d8.h"
#include "../../runtime/portable/winapi/user32.h"
#include "panel.h"

static SDL_Scancode g_close_key;
static int (*g_close_open)(void);

void panel_ui_size(float *w, float *h)
{
	d3d8_ui_target(w, h);
}

void panel_clip(float x0, float y0, float x1, float y1)
{
	d3d8_ui_clip(1, x0, y0, x1, y1);
}

void panel_unclip(void)
{
	d3d8_ui_clip(0, 0, 0, 0, 0);
}

void panel_mouse_box(float x0, float y0, float x1, float y1)
{
	user32_set_mouse_box(x0, y0, x1, y1);
}

void panel_input(struct panel_input *in)
{
	struct user32_box_input u;

	user32_box_input(&u);
	in->zoom = u.zoom;
	in->dx = u.dx;
	in->dy = u.dy;
	in->grow = u.grow;
	in->mx = u.mx;
	in->my = u.my;
	in->placed = u.placed;
}

static int closer(int scancode, int mods)
{
	if (scancode != (int)g_close_key ||
	    (mods &
	     (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI | SDL_KMOD_SHIFT)))
		return 0;
	return g_close_open && g_close_open();
}

void panel_close_key(const char *key, int (*open)(void))
{
	g_close_key = SDL_GetScancodeFromName(key);
	g_close_open = open;
	user32_box_closer = g_close_key != SDL_SCANCODE_UNKNOWN ? closer : NULL;
}

uint64_t panel_now_ns(void)
{
	return gfx_now_ns();
}
