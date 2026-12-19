/* The hook registry (runtime.h): order, chaining, skipping and removal. */
#include <stdio.h>
#include <string.h>

#include "runtime.h"

void rt_log(const char *fmt, ...)
{
	(void)fmt;
}

/* Stand-ins for a translation's slots (recomp.py --wraps and --hooks). */
GuestFn rt_wrap_demo, rt_hook_demo;
static char trail[64];

static void mark(char c)
{
	size_t n = strlen(trail);

	trail[n] = c;
	trail[n + 1] = 0;
}

static void game(Guest *g)
{
	(void)g;
	mark('G');
}

const GuestFn rt_orig_demo = game;

static void wa(Guest *g)
{
	mark('a');
	RT_NEXT(demo, wa, g);
}

static void wb(Guest *g)
{
	mark('b');
	RT_NEXT(demo, wb, g);
}

static void wskip(Guest *g)
{
	mark('s');
	rt_return(g, 7, 0);
}

static void ha(Guest *g)
{
	(void)g;
	mark('x');
}

static void hb(Guest *g)
{
	(void)g;
	mark('y');
	RT_UNHOOK(demo, hb);
}

static int failures;

static void call(GuestFn slot, const char *want)
{
	Guest g;

	memset(&g, 0, sizeof(g));
	trail[0] = 0;
	if (slot)
		slot(&g);
	else
		game(&g);
	if (strcmp(trail, want)) {
		printf("hooks_test: got \"%s\", want \"%s\"\n", trail, want);
		failures++;
	}
}

int main(void)
{
	RT_WRAP(demo, RT_ORDER_NORMAL, wb);
	if (rt_wrap_demo != wb)
		printf("hooks_test: one handler is not in the slot\n"),
			failures++;
	call(rt_wrap_demo, "bG");

	RT_WRAP(demo, RT_ORDER_EARLY, wa);
	RT_WRAP(demo, RT_ORDER_EARLY, wa); /* already there */
	call(rt_wrap_demo, "abG");

	RT_UNWRAP(demo, wa);
	call(rt_wrap_demo, "bG");

	RT_WRAP_IF(demo, 0, RT_ORDER_NORMAL, wb);
	if (rt_wrap_demo)
		printf("hooks_test: an empty site keeps a handler\n"),
			failures++;

	RT_WRAP(demo, RT_ORDER_LATE, wb);
	RT_WRAP(demo, RT_ORDER_NORMAL, wskip);
	RT_WRAP(demo, RT_ORDER_FIRST, wa);
	call(rt_wrap_demo, "as");
	RT_UNWRAP(demo, wskip);
	RT_UNWRAP(demo, wa);
	RT_UNWRAP(demo, wb);

	RT_HOOK(demo, RT_ORDER_NORMAL, ha);
	if (rt_hook_demo != ha)
		printf("hooks_test: one hook is not in the slot\n"), failures++;
	RT_HOOK(demo, RT_ORDER_FIRST, hb);
	call(rt_hook_demo, "yx");
	call(rt_hook_demo, "x"); /* hb removed itself */
	if (rt_hook_demo != ha)
		printf("hooks_test: the last hook is not in the slot\n"),
			failures++;
	RT_HOOK_IF(demo, 0, RT_ORDER_NORMAL, ha);
	if (rt_hook_demo)
		printf("hooks_test: an empty hook site keeps a handler\n"),
			failures++;

	if (failures)
		return 1;
	puts("hooks_test: ok");
	return 0;
}
