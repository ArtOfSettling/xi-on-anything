/*
 * The hook registry (runtime.h). A site with one handler gets it in its
 * slot, so it costs nothing. A wrap site with more gets its first handler,
 * which reaches the others through rt_wrap_next. A hook site with more gets
 * a trampoline that runs them all.
 */
#include "runtime.h"

#include <string.h>

#define RT_SITES 512
#define RT_SITE_FNS 8
#define RT_TRAMPS 32

struct rt_site {
	GuestFn *slot;
	int n, tramp; /* tramp: -1, or the trampoline running this hook */
	GuestFn fn[RT_SITE_FNS];
	int order[RT_SITE_FNS];
};

static struct rt_site rt_sites[RT_SITES];
static unsigned int rt_nsites;
static uint16_t rt_site_at[RT_SITES * 2]; /* hash of slot -> index + 1 */
static struct rt_site *rt_tramp_site[RT_TRAMPS];

static unsigned int rt_site_hash(const GuestFn *slot)
{
	uintptr_t p = (uintptr_t)slot >> 3;

	return (unsigned int)((p ^ (p >> 11)) * 2654435761u) % (RT_SITES * 2);
}

static struct rt_site *rt_site(GuestFn *slot, int make)
{
	unsigned int h = rt_site_hash(slot);
	struct rt_site *s;

	while (rt_site_at[h]) {
		s = &rt_sites[rt_site_at[h] - 1];
		if (s->slot == slot)
			return s;
		h = (h + 1) % (RT_SITES * 2);
	}
	if (!make)
		return NULL;
	if (rt_nsites == RT_SITES) {
		rt_log("hooks: more than %d sites\n", RT_SITES);
		return NULL;
	}
	s = &rt_sites[rt_nsites++];
	s->slot = slot;
	s->tramp = -1;
	rt_site_at[h] = (uint16_t)rt_nsites;
	return s;
}

static void rt_hook_run(struct rt_site *s, Guest *g)
{
	/* A copy, since a handler may add or remove handlers. */
	GuestFn fn[RT_SITE_FNS];
	int n = s->n;

	memcpy(fn, s->fn, sizeof(fn));
	for (int i = 0; i < n; i++)
		fn[i](g);
}

/*
 * The trampolines, eight to a row: rt_tramp_row_<r>[c] runs the site in
 * rt_tramp_site[r * 8 + c].
 */
#define RT_TRAMP(r, c)                                        \
	static void rt_tramp_##r##c(Guest *g)                 \
	{                                                     \
		rt_hook_run(rt_tramp_site[(r) * 8 + (c)], g); \
	}
#define RT_TRAMP_ROW(r)                                            \
	RT_TRAMP(r, 0)                                             \
	RT_TRAMP(r, 1)                                             \
	RT_TRAMP(r, 2)                                             \
	RT_TRAMP(r, 3)                                             \
	RT_TRAMP(r, 4)                                             \
	RT_TRAMP(r, 5)                                             \
	RT_TRAMP(r, 6)                                             \
	RT_TRAMP(r, 7)                                             \
	static const GuestFn rt_tramp_row_##r[8] = {               \
		rt_tramp_##r##0, rt_tramp_##r##1, rt_tramp_##r##2, \
		rt_tramp_##r##3, rt_tramp_##r##4, rt_tramp_##r##5, \
		rt_tramp_##r##6, rt_tramp_##r##7                   \
	}

RT_TRAMP_ROW(0);
RT_TRAMP_ROW(1);
RT_TRAMP_ROW(2);
RT_TRAMP_ROW(3);

static const GuestFn *const rt_tramps[RT_TRAMPS / 8] = {
	rt_tramp_row_0,
	rt_tramp_row_1,
	rt_tramp_row_2,
	rt_tramp_row_3,
};

static void rt_site_install(struct rt_site *s, int hook)
{
	if (s->tramp >= 0 && (!hook || s->n < 2)) {
		rt_tramp_site[s->tramp] = NULL;
		s->tramp = -1;
	}
	if (s->n == 0) {
		*s->slot = NULL;
		return;
	}
	if (!hook || s->n == 1) {
		*s->slot = s->fn[0];
		return;
	}
	if (s->tramp < 0) {
		for (int i = 0; i < RT_TRAMPS && s->tramp < 0; i++)
			if (!rt_tramp_site[i])
				s->tramp = i;
		if (s->tramp < 0) {
			rt_log("hooks: more than %d shared hook sites\n",
			       RT_TRAMPS);
			*s->slot = s->fn[0];
			return;
		}
		rt_tramp_site[s->tramp] = s;
	}
	*s->slot = rt_tramps[s->tramp / 8][s->tramp % 8];
}

static int rt_site_add(GuestFn *slot, int order, GuestFn fn, int hook)
{
	struct rt_site *s = rt_site(slot, 1);
	int i;

	if (!s)
		return -1;
	for (i = 0; i < s->n; i++)
		if (s->fn[i] == fn)
			return 0;
	if (s->n == RT_SITE_FNS) {
		rt_log("hooks: more than %d handlers on one site\n",
		       RT_SITE_FNS);
		return -1;
	}
	for (i = s->n; i > 0 && s->order[i - 1] > order; i--) {
		s->fn[i] = s->fn[i - 1];
		s->order[i] = s->order[i - 1];
	}
	s->fn[i] = fn;
	s->order[i] = order;
	s->n++;
	rt_site_install(s, hook);
	return 0;
}

static void rt_site_remove(GuestFn *slot, GuestFn fn, int hook)
{
	struct rt_site *s = rt_site(slot, 0);

	if (!s)
		return;
	for (int i = 0; i < s->n; i++) {
		if (s->fn[i] != fn)
			continue;
		for (s->n--; i < s->n; i++) {
			s->fn[i] = s->fn[i + 1];
			s->order[i] = s->order[i + 1];
		}
		rt_site_install(s, hook);
		return;
	}
}

int rt_wrap_add(GuestFn *slot, int order, GuestFn fn)
{
	return rt_site_add(slot, order, fn, 0);
}

void rt_wrap_remove(GuestFn *slot, GuestFn fn)
{
	rt_site_remove(slot, fn, 0);
}

void rt_wrap_next(GuestFn *slot, GuestFn orig, GuestFn self, Guest *g)
{
	struct rt_site *s = rt_site(slot, 0);

	if (s)
		for (int i = 0; i + 1 < s->n; i++)
			if (s->fn[i] == self) {
				s->fn[i + 1](g);
				return;
			}
	orig(g);
}

int rt_hook_add(GuestFn *slot, int order, GuestFn fn)
{
	return rt_site_add(slot, order, fn, 1);
}

void rt_hook_remove(GuestFn *slot, GuestFn fn)
{
	rt_site_remove(slot, fn, 1);
}
