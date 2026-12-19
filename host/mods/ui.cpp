/* What the mods draw with. See ui.hpp. */
#include <SDL3/SDL.h>

#include "host.h"
#include "ui.hpp"

ImFont *mod_font(int bold)
{
	static ImFont *fonts[2];
	ImFont **f = &fonts[bold ? 1 : 0];

	if (!*f) {
		size_t n = 0;
		const char *ttf = xi_embedded(
			bold ? "font/Inter-Bold" : "font/Inter-Regular", &n);
		ImFontConfig cfg;

		cfg.FontDataOwnedByAtlas = false;
		*f = ttf ? ImGui::GetIO().Fonts->AddFontFromMemoryTTF(
				   (void *)ttf, (int)n, 16.0f, &cfg) :
			   ImGui::GetFont();
	}
	return *f;
}

float mod_points(float w)
{
	SDL_Window *win = SDL_GetKeyboardFocus();
	int pw = 0;
	float ds;

	if (!win || !SDL_GetWindowSizeInPixels(win, &pw, NULL) || pw <= 0)
		return 1;
	ds = SDL_GetWindowDisplayScale(win);
	if (ds <= 0)
		ds = 1;
	return w / ((float)pw / ds);
}
