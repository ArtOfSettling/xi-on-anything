/*
 * Drawing over the finished frame, on every platform. d3d8 has one overlay
 * slot (d3d8_set_overlay). This service owns it and runs a list of draw
 * layers in order. The addon host's ImGui overlay is one of them.
 *
 * A layer draws with gfx.h into the back buffer it is given. It sets its
 * own targets and state; the next layer cannot rely on what it left.
 * Layers run on the game's thread, at each Present.
 */
#ifndef XI_SVC_OVERLAY_H
#define XI_SVC_OVERLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct GfxTex;

/* Lower order draws first, so later layers end up on top. */
enum {
	OVERLAY_ORDER_UNDER = -100, /* under the addons' windows */
	OVERLAY_ORDER_ADDONS = 0, /* the addon host's ImGui and text objects */
	OVERLAY_ORDER_OVER = 100, /* over everything */
};

/*
 * name is shown in logs and must outlive the entry. Returns 0, or -1 if the
 * list is full. Adding the same fn twice does nothing.
 */
int overlay_add(int order, const char *name,
		void (*fn)(struct GfxTex *backbuffer, uint32_t w, uint32_t h));
void overlay_remove(void (*fn)(struct GfxTex *backbuffer, uint32_t w,
			       uint32_t h));
int overlay_count(void);
const char *overlay_name(int i);

#ifdef __cplusplus
}
#endif

#endif
