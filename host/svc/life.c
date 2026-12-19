/* The host's lifecycle (life.h). */
#include "life.h"

#include <string.h>

#define LIFE_MAX 64

struct life_entry {
	int order;
	const char *name;
	life_fn fn;
};

static struct life_entry g_life[LIFE_PHASES][LIFE_MAX];
static int g_life_n[LIFE_PHASES];

int life_add(enum life_phase phase, int order, const char *name, life_fn fn)
{
	struct life_entry *e = g_life[phase];
	int n = g_life_n[phase], i;

	for (i = 0; i < n; ++i)
		if (e[i].fn == fn)
			return 0;
	if (n == LIFE_MAX)
		return -1;
	for (i = n; i > 0 && e[i - 1].order > order; --i)
		e[i] = e[i - 1];
	e[i].order = order;
	e[i].name = name;
	e[i].fn = fn;
	g_life_n[phase] = n + 1;
	return 0;
}

void life_remove(enum life_phase phase, life_fn fn)
{
	struct life_entry *e = g_life[phase];
	int n = g_life_n[phase], i;

	for (i = 0; i < n && e[i].fn != fn; ++i)
		;
	if (i == n)
		return;
	memmove(&e[i], &e[i + 1], (size_t)(n - i - 1) * sizeof(*e));
	g_life_n[phase] = n - 1;
}

/* Runs a copy, so a handler may add or remove handlers as it runs. */
void life_run(enum life_phase phase)
{
	life_fn run[LIFE_MAX];
	int n = g_life_n[phase], i;

	for (i = 0; i < n; ++i)
		run[i] = g_life[phase][i].fn;
	for (i = 0; i < n; ++i)
		run[i]();
}

int life_count(enum life_phase phase)
{
	return g_life_n[phase];
}

const char *life_name(enum life_phase phase, int i)
{
	return i >= 0 && i < g_life_n[phase] ? g_life[phase][i].name : NULL;
}
