/*
 * The host services (host/svc): game state, DATs, chat, packets and code
 * patches, on every platform. Mods and the Lua addon host build on them.
 */
#pragma once

struct svc_setup {
	const char *data_dir; /* settings and addons (xi_data_dir) */
	const char *game_dir; /* the game's install folder on the host */
	/* DAT overlay folders, first wins */
	const char *const *dat_overlays;
	unsigned int ndat_overlays;
};

/*
 * Installs the game hooks and adds the services' frame steps (svc/life.h).
 * Call once, after the frame steps of host64.c and before the game starts.
 */
void svc_init(const struct svc_setup *s);
