/*
 * The game sites the chat and packet services wrap (recomp.py --wraps).
 * A build lacks the ones its recomp/meta/builds.json does not list.
 */
#pragma once

#include "build.h"
#include "runtime.h"

#if defined(FFXI_WRAP_PARSE_INPUT)
extern GuestFn rt_wrap_parse_input;
extern const GuestFn rt_orig_parse_input;
#endif
#if defined(FFXI_WRAP_WRITE_LINE)
extern GuestFn rt_wrap_write_line;
extern const GuestFn rt_orig_write_line;
#endif
#if defined(FFXI_WRAP_CHAT_ADD)
extern GuestFn rt_wrap_chat_add;
extern const GuestFn rt_orig_chat_add;
#endif
#if defined(FFXI_WRAP_PACKET_DECRYPT)
extern GuestFn rt_wrap_packet_decrypt;
extern const GuestFn rt_orig_packet_decrypt;
#endif
#if defined(FFXI_WRAP_PACKET_ENCRYPT)
extern GuestFn rt_wrap_packet_encrypt;
extern const GuestFn rt_orig_packet_encrypt;
#endif

/* gameui's, found by host/svc/sites.py */
#if defined(FFXI_WRAP_MENU_WINDOW_DRAW) && defined(FFXI_MENU_WINDOW_TICK)
extern GuestFn rt_wrap_menu_window_draw;
extern const GuestFn rt_orig_menu_window_draw;
#endif
#if defined(FFXI_WRAP_WINDOW_HIT) && defined(FFXI_WRAP_WINDOW_HIT_IN) && \
	defined(FFXI_WRAP_WINDOW_ROW_AT) &&                              \
	defined(FFXI_WRAP_WINDOW_ROW_POINT)
extern GuestFn rt_wrap_window_hit;
extern const GuestFn rt_orig_window_hit;
extern GuestFn rt_wrap_window_hit_in;
extern const GuestFn rt_orig_window_hit_in;
extern GuestFn rt_wrap_window_row_at;
extern const GuestFn rt_orig_window_row_at;
extern GuestFn rt_wrap_window_row_point;
extern const GuestFn rt_orig_window_row_point;
#endif
#if defined(FFXI_WRAP_MENU_TEXT_DRAW)
extern GuestFn rt_wrap_menu_text_draw;
extern const GuestFn rt_orig_menu_text_draw;
#endif
#if defined(FFXI_WRAP_COMPASS_DRAW)
extern GuestFn rt_wrap_compass_draw;
extern const GuestFn rt_orig_compass_draw;
#endif
