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
