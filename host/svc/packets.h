/*
 * The packet service (packets.c): every packet the game sends and receives
 * is raised on the event bus, and packets can be injected.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Installs the packet hooks. Call once, before the game starts. */
void xi_packets_init(void);
/*
 * Calls tap with each packet received, before any client sees it. At most
 * four taps.
 */
void xi_packet_tap(void (*tap)(const uint8_t *p, size_t n));
/* Sends a whole packet, header included, with the next buffer. */
void xi_packet_send(const uint8_t *p, size_t n);
/*
 * Queues a whole packet, header included, for the next buffer. The addons
 * handle it there.
 */
void xi_packet_inject(int outgoing, const uint8_t *p, size_t n);
/*
 * An addon's packet (Ashita's AddOutgoingPacket and AddIncomingPacket,
 * Windower's packets.inject). It goes through the addons' handlers now,
 * with injected set, then is queued as they left it. Ashita does the same,
 * and LuAshitacast relies on it: it re-injects under a flag it clears
 * straight after.
 *
 * Injected from a handler of an injected or queued packet, it is still
 * handled at once, one level deep (packets.c, INJECT_DEPTH). Deeper than
 * that, it waits for the next buffer and is handled there.
 */
void xi_packet_inject_handled(int outgoing, const uint8_t *p, size_t n);
/*
 * The last packet of an id seen in a direction, up to 0x200 bytes.
 * Returns its size, or 0.
 */
size_t xi_packet_last(int outgoing, uint16_t id, uint8_t *out, size_t cap,
		      uint64_t *when_ms);
/*
 * Runs a plain buffer (0x1C header, then packets) through the pipeline as
 * the packet hooks do. For the harness.
 */
size_t xi_packets_process(int outgoing, const uint8_t *buf, size_t size,
			  uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif
