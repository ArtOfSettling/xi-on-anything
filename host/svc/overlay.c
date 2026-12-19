/*
 * The overlay's draw layers (overlay.h).
 */
#include <string.h>

#include "../../runtime/portable/winapi/d3d8.h"
#include "overlay.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

struct layer {
	int order;
	const char *name;
	void (*fn)(struct GfxTex *backbuffer, uint32_t w, uint32_t h);
};

static struct layer g_layers[16];
static int g_n;

/* d3d8's overlay hook. Runs a copy, so a layer may add or remove layers. */
static void draw(struct GfxTex *bb, uint32_t w, uint32_t h)
{
	struct layer run[ARRAY_SIZE(g_layers)];
	int n = g_n;

	memcpy(run, g_layers, sizeof(run[0]) * n);
	for (int i = 0; i < n; ++i)
		run[i].fn(bb, w, h);
}

int overlay_add(int order, const char *name,
		void (*fn)(struct GfxTex *backbuffer, uint32_t w, uint32_t h))
{
	int at;

	for (int i = 0; i < g_n; ++i)
		if (g_layers[i].fn == fn)
			return 0;
	if (g_n == (int)ARRAY_SIZE(g_layers))
		return -1;
	at = g_n;
	while (at > 0 && g_layers[at - 1].order > order) {
		g_layers[at] = g_layers[at - 1];
		--at;
	}
	g_layers[at].order = order;
	g_layers[at].name = name;
	g_layers[at].fn = fn;
	if (g_n++ == 0)
		d3d8_set_overlay(draw);
	return 0;
}

void overlay_remove(void (*fn)(struct GfxTex *backbuffer, uint32_t w,
			       uint32_t h))
{
	for (int i = 0; i < g_n; ++i) {
		if (g_layers[i].fn != fn)
			continue;
		memmove(&g_layers[i], &g_layers[i + 1],
			sizeof(g_layers[0]) * (g_n - i - 1));
		if (--g_n == 0)
			d3d8_set_overlay(NULL);
		return;
	}
}

int overlay_count(void)
{
	return g_n;
}

const char *overlay_name(int i)
{
	return i >= 0 && i < g_n ? g_layers[i].name : NULL;
}
