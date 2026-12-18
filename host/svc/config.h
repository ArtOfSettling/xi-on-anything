/*
 * Settings for features and mods: mods.cfg in the data folder. Each owner
 * has its own [section], so no owner rewrites another's keys. Sections of
 * mods that are off or not built are kept as they are. Comment lines are
 * not.
 *
 * modern.cfg stays modern.c's own file: the launcher writes it too.
 *
 * Call from the guest thread.
 */
#ifndef XI_SVC_CONFIG_H
#define XI_SVC_CONFIG_H

/* Reads data_dir/mods.cfg. Without it, settings live until exit. */
void config_load(const char *data_dir);

/* The value, or dflt if the key is missing. */
const char *config_get(const char *section, const char *key, const char *dflt);
int config_get_int(const char *section, const char *key, int dflt);
float config_get_float(const char *section, const char *key, float dflt);

/* Sets a value, and writes the file if it changed. 0, or -1 if full. */
int config_set(const char *section, const char *key, const char *value);
int config_set_int(const char *section, const char *key, int value);
int config_set_float(const char *section, const char *key, float value);

/*
 * A setting shown on a Config page: one button per choice, under a header
 * of the page's. The value lives in mods.cfg as [section] key. Add rows in
 * a mod's setup: the pages take them as they are first built. r must
 * outlive the program.
 */
struct config_row {
	const char *page; /* the page's title: "Interface", "Display" ... */
	const char *group; /* its header there, added if the page has none */
	const char *label;
	const char *section, *key;
	int nopt; /* 2 to 5 */
	const char *opt[5];
	float val[5];
	float dflt;
	const char *help;
	void (*changed)(float v); /* or NULL */
};

/* 0, or -1 if the list is full. */
int config_row_add(const struct config_row *r);
int config_rows(void);
const struct config_row *config_row(int i);

#endif
