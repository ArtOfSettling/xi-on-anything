/* Native mods (mods.h). */
#include "mods.h"

#include <string.h>

#include "../../runtime/runtime.h"
#include "config.h"

#define MODS_MAX 128

static enum mod_state g_state[MODS_MAX];

int mods_wanted(int i)
{
	return strcmp(config_get("mods", xi_mods[i].name, "on"), "off") != 0;
}

void mods_want(int i, int on)
{
	config_set("mods", xi_mods[i].name, on ? "on" : "off");
}

enum mod_state mods_state(int i)
{
	return i >= 0 && i < xi_nmods && i < MODS_MAX ? g_state[i] :
							MOD_NOT_BUILT;
}

void mods_setup(void)
{
	for (int i = 0; i < xi_nmods && i < MODS_MAX; ++i) {
		const struct xi_mod *m = &xi_mods[i];

		if (!m->setup) {
			g_state[i] = MOD_NOT_BUILT;
			rt_log("[mods] %s: not built: %s\n", m->name, m->off);
		} else if (!mods_wanted(i)) {
			g_state[i] = MOD_OFF;
			rt_log("[mods] %s: off\n", m->name);
		} else if (m->setup() < 0) {
			g_state[i] = MOD_FAILED;
			rt_log("[mods] %s %s: setup failed\n", m->name,
			       m->version);
		} else {
			g_state[i] = MOD_ON;
			rt_log("[mods] %s %s: on\n", m->name, m->version);
		}
	}
}
