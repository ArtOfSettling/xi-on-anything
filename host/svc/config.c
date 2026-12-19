/* Settings for features and mods (config.h). */
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CFG_MAX 512
#define ROWS_MAX 32

struct cfg_entry {
	char section[48];
	char key[48];
	char value[256];
};

static struct cfg_entry g_cfg[CFG_MAX];
static int g_cfg_n;
static char g_cfg_path[1100];

static void copy(char *dst, const char *src, size_t n)
{
	snprintf(dst, n, "%s", src);
}

static struct cfg_entry *find(const char *section, const char *key)
{
	for (int i = 0; i < g_cfg_n; ++i)
		if (!strcmp(g_cfg[i].section, section) &&
		    !strcmp(g_cfg[i].key, key))
			return &g_cfg[i];
	return NULL;
}

static struct cfg_entry *put(const char *section, const char *key,
			     const char *value)
{
	struct cfg_entry *e = find(section, key);

	if (!e) {
		if (g_cfg_n == CFG_MAX)
			return NULL;
		e = &g_cfg[g_cfg_n++];
		copy(e->section, section, sizeof(e->section));
		copy(e->key, key, sizeof(e->key));
	}
	copy(e->value, value, sizeof(e->value));
	return e;
}

/* Each section once, in the order it first appears, then its keys. */
static void save(void)
{
	char tmp[1110];
	FILE *f;

	if (!g_cfg_path[0])
		return;
	snprintf(tmp, sizeof(tmp), "%s.tmp", g_cfg_path);
	f = fopen(tmp, "w");
	if (!f) {
		fprintf(stderr, "[config] cannot write %s\n", tmp);
		return;
	}
	for (int i = 0; i < g_cfg_n; ++i) {
		int seen = 0;

		for (int j = 0; j < i && !seen; ++j)
			seen = !strcmp(g_cfg[j].section, g_cfg[i].section);
		if (seen)
			continue;
		fprintf(f, "%s[%s]\n", i ? "\n" : "", g_cfg[i].section);
		for (int j = i; j < g_cfg_n; ++j)
			if (!strcmp(g_cfg[j].section, g_cfg[i].section))
				fprintf(f, "%s=%s\n", g_cfg[j].key,
					g_cfg[j].value);
	}
	if (fclose(f)) {
		fprintf(stderr, "[config] cannot write %s\n", tmp);
		return;
	}
#ifdef _WIN32
	/* rename() on Windows will not replace a file */
	remove(g_cfg_path);
#endif
	if (rename(tmp, g_cfg_path))
		fprintf(stderr, "[config] cannot replace %s\n", g_cfg_path);
}

void config_load(const char *data_dir)
{
	char line[512], section[48] = "";
	size_t n;
	int slash;
	FILE *f;

	g_cfg_n = 0;
	g_cfg_path[0] = 0;
	if (!data_dir || !data_dir[0])
		return;
	n = strlen(data_dir);
	slash = data_dir[n - 1] == '/' || data_dir[n - 1] == '\\';
	snprintf(g_cfg_path, sizeof(g_cfg_path), "%s%smods.cfg", data_dir,
		 slash ? "" : "/");
	f = fopen(g_cfg_path, "r");
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		char *eq;

		line[strcspn(line, "\r\n")] = 0;
		if (line[0] == '[') {
			char *end = strchr(line, ']');

			if (end) {
				*end = 0;
				copy(section, line + 1, sizeof(section));
			}
			continue;
		}
		eq = strchr(line, '=');
		if (!section[0] || line[0] == '#' || line[0] == ';' || !eq)
			continue;
		*eq = 0;
		if (!put(section, line, eq + 1))
			break;
	}
	fclose(f);
}

const char *config_get(const char *section, const char *key, const char *dflt)
{
	const struct cfg_entry *e = find(section, key);

	return e ? e->value : dflt;
}

int config_get_int(const char *section, const char *key, int dflt)
{
	const char *v = config_get(section, key, NULL);
	char *end;
	long n;

	if (!v)
		return dflt;
	n = strtol(v, &end, 0);
	return end != v ? (int)n : dflt;
}

float config_get_float(const char *section, const char *key, float dflt)
{
	const char *v = config_get(section, key, NULL);
	char *end;
	float x;

	if (!v)
		return dflt;
	x = strtof(v, &end);
	return end != v ? x : dflt;
}

int config_set(const char *section, const char *key, const char *value)
{
	const char *old = config_get(section, key, NULL);

	if (old && !strcmp(old, value))
		return 0;
	if (!put(section, key, value))
		return -1;
	save();
	return 0;
}

int config_set_int(const char *section, const char *key, int value)
{
	char v[16];

	snprintf(v, sizeof(v), "%d", value);
	return config_set(section, key, v);
}

int config_set_float(const char *section, const char *key, float value)
{
	char v[32];

	snprintf(v, sizeof(v), "%g", (double)value);
	return config_set(section, key, v);
}

static const struct config_row *g_rows[ROWS_MAX];
static int g_nrows;

int config_row_add(const struct config_row *r)
{
	if (g_nrows == ROWS_MAX || r->nopt < 2 || r->nopt > 5)
		return -1;
	g_rows[g_nrows++] = r;
	return 0;
}

int config_rows(void)
{
	return g_nrows;
}

const struct config_row *config_row(int i)
{
	return i >= 0 && i < g_nrows ? g_rows[i] : NULL;
}
