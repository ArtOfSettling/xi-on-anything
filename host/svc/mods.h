/*
 * Native mods (docs/mods.md): the folders under mods/, linked in at build
 * time. tools/mods.py writes the table from their manifests.
 *
 * A mod that is built and on runs its entry point once at setup. There it
 * adds what it needs through the services: frame steps, commands, overlay
 * layers, input layers, chat and packet handlers.
 *
 * Each mod is on unless [mods] <name> = off in mods.cfg. A change takes
 * effect at the next start.
 */
#ifndef XI_SVC_MODS_H
#define XI_SVC_MODS_H

#ifdef __cplusplus
extern "C" {
#endif

struct xi_mod {
	const char *name; /* its folder under mods/ */
	const char *title;
	const char *version;
	int (*setup)(void); /* 0, or -1 if it cannot run. NULL: not built */
	const char *off; /* why it is not built, when setup is NULL */
};

/* generated/mods/mods_table.c */
extern const struct xi_mod xi_mods[];
extern const int xi_nmods;

enum mod_state {
	MOD_ON,
	MOD_OFF, /* turned off in mods.cfg */
	MOD_FAILED, /* its setup returned -1 */
	MOD_NOT_BUILT, /* xi_mods[i].off says why */
};

/*
 * Runs the setup of each mod that is built and on, in name order, and logs
 * every mod's state. Call once, after config_load and before LIFE_SETUP.
 */
void mods_setup(void);

/* For Config pages and logs. i runs from 0 to xi_nmods - 1. */
enum mod_state mods_state(int i);
int mods_wanted(int i); /* on in mods.cfg */
void mods_want(int i, int on); /* saved now, applied at the next start */

#ifdef __cplusplus
}
#endif

#endif
