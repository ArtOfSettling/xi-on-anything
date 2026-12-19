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

#endif
