/*
 * Drawing for mods: rectangles, text and images over the game, in back
 * buffer pixels. A mod adds a draw step, and calls these only from it. The
 * steps run inside the overlay's frame, so they need the addon host (on
 * unless FFXI_ADDONS=0).
 */
#ifndef XI_SVC_DRAW_H
#define XI_SVC_DRAW_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Where a step's drawing goes. */
enum {
	DRAW_UNDER, /* under everything the addons draw */
	DRAW_OVER, /* with the addons' drawing, under their windows */
	DRAW_TOP, /* over every window, such as a pointer */
};

/*
 * name is shown in logs and must outlive the entry. 0, or -1 if full or
 * layer is not one of the above.
 */
int draw_add(const char *name, int layer, void (*fn)(uint32_t w, uint32_t h));
/* Moves the rest of this step's drawing to another layer. */
void draw_layer(int layer);
/* Runs the steps. The addon host calls it inside the overlay's frame. */
void draw_run(uint32_t w, uint32_t h);

/* Colours are 0xAARRGGBB. */
void draw_rect(float x0, float y0, float x1, float y1, uint32_t argb);
/* Text at size pixels. Returns its width. */
float draw_text(float x, float y, float size, uint32_t argb, const char *utf8);
float draw_text_width(float size, const char *utf8);

/* A PNG file, loaded once. 0 if it cannot be read. */
uint32_t draw_image_load(const char *path);
void draw_image(uint32_t image, float x0, float y0, float x1, float y1,
		uint32_t argb);

#ifdef __cplusplus
}
#endif

#endif
