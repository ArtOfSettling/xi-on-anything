/* What the mods draw with (ui.cpp): fonts, sizes and colours. */
#ifndef MOD_UI_H
#define MOD_UI_H

#include "imgui.h"

/* Inter, bold or regular, sized per call. Falls back to ImGui's font. */
ImFont *mod_font(int bold);
/* The addons' pixels per point of the window, for an overlay w wide. */
float mod_points(float w);

/* The tablet key style: dark keys, thin light edges, square corners. */
enum : ImU32 {
	MOD_KEY_BG = IM_COL32(16, 18, 22, 200),
	MOD_KEY_BG_DOWN = IM_COL32(70, 76, 88, 230),
	MOD_KEY_EDGE = IM_COL32(255, 255, 255, 60),
	MOD_KEY_MAIN = IM_COL32(255, 255, 255, 230),
	MOD_KEY_LIT = IM_COL32(240, 240, 240, 235),
	MOD_TEXT = IM_COL32(235, 238, 242, 255),
	MOD_TEXT_DIM = IM_COL32(235, 238, 242, 90),
	MOD_TEXT_DARK = IM_COL32(16, 18, 22, 255),
};

#endif
