#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../addons/d3d_ffi.h"
#include "draw.h"

#define STEPS_MAX 32
#define IMAGES_MAX 256
#define FONT "Arial"
/* Gui texture ids for mods' images, apart from the addons' own. */
#define IMAGE_ID_BASE 0x7D000000u

static struct {
	const char *name;
	int layer;
	void (*fn)(uint32_t w, uint32_t h);
} g_steps[STEPS_MAX];
static int g_nsteps;

static struct {
	char path[512];
	uint32_t id;
} g_images[IMAGES_MAX];
static int g_nimages;

int draw_add(const char *name, int layer, void (*fn)(uint32_t w, uint32_t h))
{
	for (int i = 0; i < g_nsteps; ++i)
		if (g_steps[i].fn == fn)
			return 0;
	if (g_nsteps == STEPS_MAX || layer < DRAW_UNDER || layer > DRAW_TOP)
		return -1;
	g_steps[g_nsteps].name = name;
	g_steps[g_nsteps].layer = layer;
	g_steps[g_nsteps++].fn = fn;
	return 0;
}

void draw_layer(int layer)
{
	xi_gui_d3d_layer(layer);
}

void draw_run(uint32_t w, uint32_t h)
{
	for (int i = 0; i < g_nsteps; ++i) {
		xi_gui_d3d_layer(g_steps[i].layer);
		g_steps[i].fn(w, h);
	}
	xi_gui_d3d_layer(DRAW_OVER);
}

static void quad(uint32_t tex, float x0, float y0, float x1, float y1,
		 uint32_t argb)
{
	XiD3DVert v[6] = {
		{ x0, y0, 0, 0, argb }, { x1, y0, 1, 0, argb },
		{ x1, y1, 1, 1, argb }, { x0, y0, 0, 0, argb },
		{ x1, y1, 1, 1, argb }, { x0, y1, 0, 1, argb },
	};

	xi_gui_d3d_triangles(tex, v, 6, 0, 0, 0);
}

void draw_rect(float x0, float y0, float x1, float y1, uint32_t argb)
{
	quad(0, x0, y0, x1, y1, argb);
}

float draw_text(float x, float y, float size, uint32_t argb, const char *utf8)
{
	float w = 0, h = 0;

	xi_gui_d3d_text(FONT, size, 0, 0, utf8, strlen(utf8), x, y, argb, &w,
			&h, 1);
	return w;
}

float draw_text_width(float size, const char *utf8)
{
	float w = 0, h = 0;

	xi_gui_d3d_text(FONT, size, 0, 0, utf8, strlen(utf8), 0, 0, 0, &w, &h,
			0);
	return w;
}

static uint32_t upload(const char *path, uint32_t id)
{
	FILE *f = fopen(path, "rb");
	XiImageInfo info;
	uint8_t *file, *px = NULL;
	long n;

	if (!f)
		return 0;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	file = n > 0 ? malloc((size_t)n) : NULL;
	if (file && fread(file, 1, (size_t)n, f) == (size_t)n)
		px = xi_image_decode(file, (size_t)n, &info);
	fclose(f);
	free(file);
	if (!px)
		return 0;
	if (!xi_gui_d3d_texture_new(id, (int)info.width, (int)info.height)) {
		free(px);
		return 0;
	}
	xi_gui_d3d_texture_upload(id, px, 0, 0, (int)info.width,
				  (int)info.height, 4 * (int)info.width);
	free(px);
	return id;
}

uint32_t draw_image_load(const char *path)
{
	for (int i = 0; i < g_nimages; ++i)
		if (!strcmp(g_images[i].path, path))
			return g_images[i].id;
	if (g_nimages == IMAGES_MAX || strlen(path) >= sizeof(g_images[0].path))
		return 0;
	snprintf(g_images[g_nimages].path, sizeof(g_images[0].path), "%s",
		 path);
	g_images[g_nimages].id = upload(path, IMAGE_ID_BASE + g_nimages);
	return g_images[g_nimages++].id;
}

void draw_image(uint32_t image, float x0, float y0, float x1, float y1,
		uint32_t argb)
{
	if (image)
		quad(image, x0, y0, x1, y1, argb);
}
