/* The event bus (events.h). */
#include "events.h"

#define XI_EVENT_CLIENTS 8

static const struct xi_events_client *g_clients[XI_EVENT_CLIENTS];
static int g_nclients;

int xi_events_add(const struct xi_events_client *c)
{
	for (int i = 0; i < g_nclients; ++i)
		if (g_clients[i] == c)
			return 0;
	if (g_nclients == XI_EVENT_CLIENTS)
		return -1;
	g_clients[g_nclients++] = c;
	return 0;
}

void xi_raise_kind(struct xi_event *e, int kind)
{
	for (int i = 0; i < g_nclients; ++i)
		if (g_clients[i]->raise)
			g_clients[i]->raise(e, kind);
}

void xi_raise(struct xi_event *e)
{
	xi_raise_kind(e, -1);
}

int xi_any_listens(const char *name)
{
	for (int i = 0; i < g_nclients; ++i)
		if (g_clients[i]->listens && g_clients[i]->listens(name))
			return 1;
	return 0;
}

int xi_events_active(void)
{
	for (int i = 0; i < g_nclients; ++i)
		if (g_clients[i]->active && g_clients[i]->active())
			return 1;
	return 0;
}
