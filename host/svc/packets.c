/*
 * The game hooks the packet service relies on (recomp.py --wraps).
 *
 *   packet_decrypt  int __cdecl (out, capacity, key, table, in, size)
 * After it runs, the plain buffer (a 0x1C-byte header, then packets) goes
 * through the addons (packet_in).
 *
 *   packet_encrypt  int __cdecl (out, capacity, key, in, size, table)
 * Before it runs, the same for the buffer the game sends (packet_out).
 *
 * A packet starts with a u16: the id in bits 0-8 and the size in 4-byte units
 * in bits 9-15. A u16 sequence number follows. Addons may block packets, change
 * them, and inject their own. Injected packets also go through the addons, with
 * injected set.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "build.h"
#include "gthread.h"
#include "gwin.h"
#include "plat.h"
#include "packets.h"
#include "events.h"
#include "sites.h"
#include "xi.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* A scratch buffer in guest memory that the host hands the game for packets. */
static uint32_t guest_scratch(int which, uint32_t size)
{
	static uint32_t buf[4], cap[4];

	if (cap[which] < size) {
		if (buf[which])
			gheap_free(buf[which]);
		buf[which] = gheap_alloc(size, 1);
		cap[which] = buf[which] ? size : 0;
	}
	return buf[which];
}

/* --- packets -------------------------------------------------------------- */

struct last_packet {
	uint16_t size;
	uint64_t when;
	uint8_t data[0x200];
};
#ifdef FFXI_WII
/* only what the game receives: the Wii is short of memory */
enum { LAST_DIRS = 1 };
#else
enum { LAST_DIRS = 2 };
#endif
static struct last_packet g_last[LAST_DIRS][0x200];

struct inject {
	size_t size;
	int handled; /* handlers already ran (xi_packet_inject_handled) */
	struct inject *next;
	uint8_t data[];
};
static struct inject *g_inject[2];
/*
 * How deep injected packet handling (or queue draining) is.
 *
 * A packet injected from a handler is handled at once, one level deep, as
 * Ashita does. LuAshitacast blocks an injected action and re-injects it under a
 * flag it clears when AddOutgoingPacket returns, so the re-injected packet must
 * reach the handlers before then.
 *
 * Deeper packets wait for the next buffer. So an addon that injects a packet
 * for every packet it sees costs packets, not a hang. Each such chain moves one
 * buffer at a time. All chains together are capped at INJECT_MAX, and packets
 * past that are dropped.
 */
static int g_handling;
enum { INJECT_MAX = 256 }; /* queued per direction; more are dropped */
enum { INJECT_DEPTH = 2 };

/*
 * Set the header's size to the padded length in 4-byte units. The id stays as
 * written.
 */
static void set_size(uint8_t *p, size_t padded)
{
	uint16_t h = (uint16_t)((p[0] | p[1] << 8) & 0x1FF);

	h |= (uint16_t)((padded / 4) << 9);
	p[0] = (uint8_t)h, p[1] = (uint8_t)(h >> 8);
}

static void queue_packet(int outgoing, const uint8_t *p, size_t n, int handled)
{
	if (n < 4 || n > 0x1FC)
		return;
	struct inject **tail = &g_inject[outgoing];
	unsigned int queued = 0;

	while (*tail)
		tail = &(*tail)->next, ++queued;
	if (queued >= INJECT_MAX) {
		xi_log_once(
			outgoing ? "inject-out" : "inject-in",
			"packets: %d %s packets already wait; more are dropped",
			INJECT_MAX, outgoing ? "outgoing" : "incoming");
		return;
	}
	size_t padded = (n + 3) & ~(size_t)3;
	struct inject *in = (struct inject *)calloc(1, sizeof(*in) + padded);

	if (!in)
		return;
	in->size = padded;
	in->handled = handled;
	memcpy(in->data, p, n);
	set_size(in->data, padded);
	*tail = in;
}

void xi_packet_inject(int outgoing, const uint8_t *p, size_t n)
{
	queue_packet(outgoing, p, n, 0);
}

size_t xi_packet_last(int outgoing, uint16_t id, uint8_t *out, size_t cap,
		      uint64_t *when_ms)
{
	struct last_packet *l;
	size_t n;

	if (outgoing && LAST_DIRS < 2)
		return 0;
	l = &g_last[outgoing ? LAST_DIRS - 1 : 0][id & 0x1FF];
	n = l->size < cap ? l->size : cap;
	memcpy(out, l->data, n);
	if (when_ms)
		*when_ms = l->when;
	return l->size ? n : 0;
}

/*
 * Run one packet through the addons. Returns 0 if blocked, else the padded
 * size, with its bytes (maybe changed) in out.
 */
static size_t one_packet(int outgoing, const uint8_t *p, size_t size,
			 const uint8_t *chunk, size_t chunk_size, int injected,
			 uint8_t *out, size_t cap)
{
	struct xi_event e;

	memset(&e, 0, sizeof(e));
	e.name = outgoing ? "packet_out" : "packet_in";
	e.id = (uint32_t)((p[0] | p[1] << 8) & 0x1FF);
	e.sequence = (uint32_t)(p[2] | p[3] << 8);
	e.injected = injected;
	e.data = p;
	e.size = size;
	e.chunk = chunk;
	e.chunk_size = chunk_size;
	uint8_t mod[0x200]; /* own copy: an injected packet reenters here */

	memcpy(mod, p, size);
	e.mod = mod, e.mod_size = size, e.mod_cap = 0x1FC;
	xi_raise(&e);
	if (e.blocked)
		return 0;
	size_t n = e.mod_size;

	if (n < 4)
		return 0;
	size_t padded = (n + 3) & ~(size_t)3;

	if (padded > cap)
		return 0;
	memset(out, 0, padded);
	memcpy(out, e.mod, n);
	set_size(out,
		 padded); /* an addon changed the size: update the header */
	return padded;
}

void xi_packet_inject_handled(int outgoing, const uint8_t *p, size_t n)
{
	if (n < 4 || n > 0x1FC)
		return;
	if (g_handling >= INJECT_DEPTH) {
		queue_packet(outgoing, p, n, 0);
		return;
	}
	uint8_t in[0x200] = { 0 }, out[0x200];
	size_t padded = (n + 3) & ~(size_t)3;

	memcpy(in, p, n);
	set_size(in, padded);
	++g_handling;
	size_t w =
		one_packet(outgoing, in, padded, NULL, 0, 1, out, sizeof(out));
	--g_handling;
	if (w)
		queue_packet(outgoing, out, w, 1);
}

/*
 * Run a buffer (header + packets) through the addons into out. Returns the new
 * size.
 */
static size_t process(int outgoing, const uint8_t *buf, size_t size,
		      uint8_t *out, size_t cap)
{
	if (size < 0x1C || cap < 0x1C) {
		memcpy(out, buf, size < cap ? size : cap);
		return size < cap ? size : cap;
	}
	memcpy(out, buf, 0x1C);
	size_t o = 0x1C, off = 0x1C;
	/*
	 * Every packet in a buffer carries the buffer's sequence number. The
	 * server drops a packet numbered like an earlier buffer as already
	 * seen. A buffer may hold no game packet to copy the number from.
	 */
	const uint16_t seq = (uint16_t)(buf[0] | buf[1] << 8);
	uint64_t now = rt_monotonic_ns() / 1000000ull;

	while (off + 4 <= size) {
		const uint8_t *p = buf + off;
		size_t n = (size_t)((p[1] >> 1) & 0x7F) * 4;

		if (n < 4 || off + n > size)
			break;
		uint16_t id = (uint16_t)((p[0] | p[1] << 8) & 0x1FF);
		size_t w = one_packet(outgoing, p, n, buf + 0x1C, size - 0x1C,
				      0, out + o, cap - o);
		if (w && outgoing < LAST_DIRS) {
			struct last_packet *l = &g_last[outgoing][id];

			l->size = (uint16_t)w;
			l->when = now;
			memcpy(l->data, out + o, w);
		}
		o += w;
		off += n;
	}
	/* Keep anything that does not parse as it came. */
	if (off < size && o + (size - off) <= cap) {
		memcpy(out + o, buf + off, size - off);
		o += size - off;
	}
	/*
	 * Append the addons' own packets. Packets injected while this runs wait
	 * for the next buffer.
	 */
	struct inject *list = g_inject[outgoing];

	g_inject[outgoing] = NULL;
	++g_handling;
	while (list) {
		struct inject *in = list;

		if (o + in->size > cap)
			break; /* the rest wait for the next buffer */
		in->data[2] = (uint8_t)seq, in->data[3] = (uint8_t)(seq >> 8);
		size_t w = in->size;

		if (in->handled)
			memcpy(out + o, in->data, w);
		else
			w = one_packet(outgoing, in->data, in->size, buf + 0x1C,
				       size - 0x1C, 1, out + o, cap - o);
		o += w;
		list = in->next;
		free(in);
	}
	--g_handling;
	/* what didn't fit goes first next time */
	if (list) {
		struct inject **tail = &list;

		while (*tail)
			tail = &(*tail)->next;
		*tail = g_inject[outgoing];
		g_inject[outgoing] = list;
	}
	return o;
}

size_t xi_packets_process(int outgoing, const uint8_t *buf, size_t size,
			  uint8_t *out, size_t cap)
{
	return process(outgoing, buf, size, out, cap);
}

static int packets_wanted(int outgoing)
{
	return xi_events_active() || g_inject[outgoing];
}

/*
 * Even with no addon loaded, keep the last copy of each packet id. An addon
 * loaded later (after login) starts from them (xi.packets.last, Windower's
 * last_incoming).
 */
static void record_last(int outgoing, const uint8_t *buf, size_t size)
{
	uint64_t now = rt_monotonic_ns() / 1000000ull;

	if (outgoing >= LAST_DIRS)
		return;
	for (size_t off = 0x1C; off + 4 <= size;) {
		const uint8_t *p = buf + off;
		size_t n = (size_t)((p[1] >> 1) & 0x7F) * 4;

		if (n < 4 || off + n > size)
			break;
		struct last_packet *l =
			&g_last[outgoing][(p[0] | p[1] << 8) & 0x1FF];

		l->size = (uint16_t)n;
		l->when = now;
		memcpy(l->data, p, n);
		off += n;
	}
}

static uint8_t g_pbuf[2][0x4000];

static void (*g_taps[4])(const uint8_t *p,
			 size_t n); /* xi_packet_tap's: cexi.c's, host64.c's */
static unsigned int g_ntaps;

static void tap(const uint8_t *buf, size_t size)
{
	for (size_t off = 0x1C; off + 4 <= size;) {
		const uint8_t *p = buf + off;
		size_t n = (size_t)((p[1] >> 1) & 0x7F) * 4;

		if (n < 4 || off + n > size)
			break;
		for (unsigned int i = 0; i < g_ntaps; ++i)
			g_taps[i](p, n);
		off += n;
	}
}

#if defined(FFXI_WRAP_PACKET_DECRYPT)
static void wrap_packet_decrypt(Guest *g)
{
	static uint64_t thread;

	if (!thread) {
		thread = plat_thread_id();
		xi_log("packet decrypt runs on thread %llu",
		       (unsigned long long)thread);
	}
	uint32_t out = rt_arg(g, 0), capacity = rt_arg(g, 1);

	RT_NEXT(packet_decrypt, wrap_packet_decrypt, g);
	int32_t n = (int32_t)g->eax;

	if (n <= 0x1C || (uint32_t)n > capacity || !xi_mapped(out, (uint32_t)n))
		return;
	if (g_ntaps)
		tap(GUEST_PTR(out), (size_t)n);
	if (!packets_wanted(0)) {
		record_last(0, GUEST_PTR(out), (size_t)n);
		return;
	}
	size_t cap = capacity < sizeof(g_pbuf[0]) ? capacity :
						    sizeof(g_pbuf[0]);
	size_t w = process(0, GUEST_PTR(out), (size_t)n, g_pbuf[0], cap);

	memcpy(GUEST_PTR(out), g_pbuf[0], w);
	g->eax = (uint32_t)w;
}
#endif

#if defined(FFXI_WRAP_PACKET_ENCRYPT)
static void wrap_packet_encrypt(Guest *g)
{
	uint32_t in = rt_arg(g, 3), size = rt_arg(g, 4);

	if (!packets_wanted(1) || size < 0x1C || size > sizeof(g_pbuf[1]) ||
	    !xi_mapped(in, size)) {
		if (size >= 0x1C && size <= sizeof(g_pbuf[1]) &&
		    xi_mapped(in, size))
			record_last(1, GUEST_PTR(in), size);
		RT_NEXT(packet_encrypt, wrap_packet_encrypt, g);
		return;
	}
	/*
	 * The game builds its outgoing buffer in place with little room. Use
	 * the host's own buffer of 0x2000 bytes.
	 */
	uint32_t buf = guest_scratch(1, 0x2000);

	if (!buf) {
		RT_NEXT(packet_encrypt, wrap_packet_encrypt, g);
		return;
	}
	size_t w = process(1, GUEST_PTR(in), size, g_pbuf[1], 0x2000);

	memcpy(GUEST_PTR(buf), g_pbuf[1], w);
	wr32(g->esp + 4 + 12, buf);
	wr32(g->esp + 4 + 16, (uint32_t)w);
	RT_NEXT(packet_encrypt, wrap_packet_encrypt, g);
	wr32(g->esp + 12, in);
	wr32(g->esp + 16, size);
}
#endif

void xi_packet_tap(void (*fn)(const uint8_t *p, size_t n))
{
	if (g_ntaps < ARRAY_SIZE(g_taps))
		g_taps[g_ntaps++] = fn;
}

void xi_packet_send(const uint8_t *p, size_t n)
{
	xi_packet_inject(1, p, n);
}

/* --- setup ---------------------------------------------------------------- */

void xi_packets_init(void)
{
#if defined(FFXI_WRAP_PACKET_DECRYPT)
	RT_WRAP(packet_decrypt, RT_ORDER_NORMAL, wrap_packet_decrypt);
#endif
#if defined(FFXI_WRAP_PACKET_ENCRYPT)
	RT_WRAP(packet_encrypt, RT_ORDER_NORMAL, wrap_packet_encrypt);
#endif
#if !defined(FFXI_WRAP_PACKET_DECRYPT) || !defined(FFXI_WRAP_PACKET_ENCRYPT)
	xi_log("build %s lacks some packet hooks (recomp/meta/builds.json wraps): packets are not seen",
	       FFXI_BUILD);
#endif
}
