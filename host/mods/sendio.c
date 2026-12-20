/*
 * The Delivery Box's send side. See sendio.h.
 *
 * Addresses are recomp/meta/builds.json "names" (2026-12-03 in the
 * comments).
 *
 * The send window [0x10579350] keeps its step in word +0x1b4 and runs it
 * every frame. 6 waits for the name window, 9 for a slot, Send, Cancel or
 * gil, 0xa for the gil window, and 0x10 is the cancel delivery mode.
 * Every other step talks to the server or shows a message, and moves on
 * by itself.
 *
 * Its input (0x101301d0, event, row) reads the row from its menu's
 * cursor, word [[+8]+0x4c], so a tap writes the cursor first. In step 9
 * an empty slot hands the focus to the item list, whose source is
 * [0x10579354]. A pick there opens the count window for a stack, and the
 * count lands in the slot at +0x14 (8 of 0x34 bytes: a used byte, the
 * item word at +8, the count at +0xc). A full slot is taken back out.
 *
 * The name window [0x1057962c] keeps the typed name at +0x58 and its
 * answer at word +0x15c, which the send window reads and clears: 1 the
 * name is right, 2 cancel, 5 the cancel delivery mode (the game's key
 * for it sets 5 too). In the cancel delivery mode it asks about a
 * slot: 3 yes, 4 no.
 *
 * The send box is the character's [0x104e0f48], 8 records of 0x48 bytes
 * at +0x2c7d8: +0 a state, +4 the recipient, +0x20 the item, +0x28 the
 * count.
 *
 * Menus stamp byte +0x71 from a counter each time they take the focus,
 * so the newest stamp has it.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "build.h"
#include "gamewin.h"
#include "gthread.h"
#include "gwin.h"
#include "postio.h"
#include "sendio.h"

#if defined(FFXI_MODS_SEND_WIN) && defined(FFXI_MODS_SEND_WIN_INPUT) &&       \
	defined(FFXI_MODS_SEND_SOURCE) && defined(FFXI_MODS_SEND_NAME_WIN) && \
	defined(FFXI_MODS_HOUSE_CHAR)
#define SEND 1
#endif

enum {
	EV_CONFIRM = 5,
	WIN_MENU = 0x8,
	MENU_CURSOR = 0x4c,
	MENU_STAMP = 0x71,
	WIN_STAGED = 0x14,
	STAGE_SIZE = 0x34,
	STAGE_ITEM = 0x8,
	STAGE_COUNT = 0xc,
	WIN_STEP = 0x1b4,
	WIN_TO = 0x1c6,
	NAME_TEXT = 0x58,
	NAME_TEXT_MAX = 0x7f,
	NAME_ANSWER = 0x15c,
	BOX = 0x2c7d8,
	BOX_SIZE = 0x48,
	BOX_STATE = 0x0,
	BOX_TO = 0x4,
	BOX_TO_LEN = 0x1c,
	BOX_ITEM = 0x20,
	BOX_COUNT = 0x28,
	STEP_NAME = 6,
	STEP_SLOTS = 9,
	STEP_GIL = 0xa,
	STEP_CANCEL_MODE = 0x10,
	ANSWER_NAME = 1,
	ANSWER_CANCEL = 2,
	ANSWER_YES = 3,
	ANSWER_NO = 4,
	ANSWER_CANCEL_MODE = 5,
	FAKE_GIL = 50000,
	/* the game's labels, category 9 */
	L_PREPARING = 47,
	L_SENT = 48,
	L_CANCELED = 49,
	SAMPLE_MAX = 4,
};

/* The fake window's steps follow the real one's. */
static struct {
	int step, slot, cancel_mode;
	char to[POSTIO_NAME];
	struct sendio_slot slot_of[POSTIO_SLOTS];
} f;

static const struct {
	uint16_t item;
	int count;
} SAMPLE[SAMPLE_MAX] = {
	{ 4096, 12 },
	{ 4112, 3 },
	{ 4509, 1 },
	{ 13014, 1 },
};

int sendio_ready(void)
{
#if defined(SEND)
	return 1;
#else
	return postio_fake();
#endif
}

static void fake_stage(int count)
{
	struct sendio_slot *s = &f.slot_of[f.slot];

	s->used = 1;
	s->count = (uint32_t)count;
	fprintf(stderr, "[send] fake slot %d gets item %u x%d\n", f.slot + 1,
		s->item, count);
	f.step = SENDIO_SLOTS;
}

int sendio_open(void)
{
	if (postio_fake()) {
		memset(&f, 0, sizeof(f));
		f.step = SENDIO_NAME;
		fprintf(stderr, "[send] fake open\n");
		return 1;
	}
	return postio_send_window();
}

#if defined(SEND)
static uint32_t win(void)
{
	uint32_t w = rd32(FFXI_MODS_SEND_WIN);

	return w && rd32(w + WIN_MENU) ? w : 0;
}

static int step_of(uint32_t w)
{
	return w ? (int16_t)rd16(w + WIN_STEP) : 0;
}

/* Menu a took the focus after menu b. */
static int newer(uint32_t a, uint32_t b)
{
	return a && b &&
	       (int8_t)(rd8(a + MENU_STAMP) - rd8(b + MENU_STAMP)) > 0;
}

static uint32_t name_win(void)
{
	uint32_t k = rd32(FFXI_MODS_SEND_NAME_WIN);

	return k && rd32(k + WIN_MENU) ? k : 0;
}

static void copy_text(uint32_t at, int len, char *out, size_t n)
{
	size_t k;

	for (k = 0; k < (size_t)len && k + 1 < n; ++k) {
		out[k] = (char)rd8(at + (uint32_t)k);
		if (!out[k])
			break;
	}
	out[k] = 0;
}

static int label_of(uint32_t state)
{
	switch (state) {
	case 1:
		return L_PREPARING;
	case 3:
		return L_SENT;
	case 5:
	case 0x10:
		return L_CANCELED;
	default:
		return 0;
	}
}

static void read_slots(uint32_t w, struct sendio *out)
{
	uint32_t c = rd32(FFXI_MODS_HOUSE_CHAR);

	for (int i = 0; c && i < POSTIO_SLOTS; ++i) {
		uint32_t b = c + BOX + (uint32_t)i * BOX_SIZE;
		uint32_t st = rd32(b + BOX_STATE);
		uint32_t g = w + WIN_STAGED + (uint32_t)i * STAGE_SIZE;
		struct sendio_slot *s = &out->slot[i];

		if (st) {
			s->used = 1;
			s->item = rd16(b + BOX_ITEM);
			s->count = rd32(b + BOX_COUNT);
			s->label = label_of(st);
			copy_text(b + BOX_TO, BOX_TO_LEN, s->to, sizeof(s->to));
		} else if (rd8(g)) {
			s->used = 1;
			s->item = rd16(g + STAGE_ITEM);
			s->count = rd32(g + STAGE_COUNT);
		}
	}
}

static int cursor(uint32_t w)
{
	return (int16_t)rd16(rd32(w + WIN_MENU) + MENU_CURSOR);
}
#endif

void sendio_read(struct sendio *out)
{
	memset(out, 0, sizeof(*out));
	if (postio_fake()) {
		out->step = f.step;
		memcpy(out->slot, f.slot_of, sizeof(f.slot_of));
		snprintf(out->to, sizeof(out->to), "%s", f.to);
		out->cancel_mode = f.cancel_mode;
		out->ask = f.slot;
		if (f.step == SENDIO_COUNT) {
			out->count = 1;
			out->most = (int)f.slot_of[f.slot].count;
		} else if (f.step == SENDIO_GIL) {
			out->count = 0;
			out->most = FAKE_GIL;
		}
		return;
	}
#if defined(SEND)
	{
		uint32_t w = win(), list, k;
		int st = step_of(w), n, most;

		if (!w || !st)
			return;
		copy_text(w + WIN_TO, POSTIO_NAME - 1, out->to,
			  sizeof(out->to));
		read_slots(w, out);
		list = gamewin_list(FFXI_MODS_SEND_SOURCE);
		k = name_win();
		out->step = SENDIO_BUSY;
		if (st == STEP_NAME && k && !rd16(k + NAME_ANSWER)) {
			out->step = SENDIO_NAME;
		} else if (st == STEP_SLOTS) {
			if (gamewin_count(&n, &most)) {
				out->step = SENDIO_COUNT;
				out->count = n;
				out->most = most;
			} else if (list && newer(rd32(list + WIN_MENU),
						 rd32(w + WIN_MENU))) {
				out->step = SENDIO_ITEMS;
			} else {
				out->step = SENDIO_SLOTS;
			}
		} else if (st == STEP_GIL && gamewin_gil(&n, &most)) {
			out->step = SENDIO_GIL;
			out->count = n;
			out->most = most;
		} else if (st == STEP_CANCEL_MODE) {
			out->cancel_mode = 1;
			out->step = SENDIO_SLOTS;
			if (k && !rd16(k + NAME_ANSWER) &&
			    newer(rd32(k + WIN_MENU), rd32(w + WIN_MENU))) {
				out->step = SENDIO_ASK;
				out->ask = cursor(w) - 1;
			}
		}
	}
#endif
}

int sendio_items(struct gamewin_item *out, int max)
{
	if (postio_fake()) {
		int n = 0;

		for (int i = 0; i < SAMPLE_MAX && n < max; ++i)
			out[n++] =
				(struct gamewin_item){ i, SAMPLE[i].item, 0 };
		return n;
	}
#if defined(SEND)
	return gamewin_list_rows(gamewin_list(FFXI_MODS_SEND_SOURCE), out, max);
#else
	(void)out;
	(void)max;
	return 0;
#endif
}

static void fake_tap(int row)
{
	struct sendio_slot *s;

	if (f.step != SENDIO_SLOTS)
		return;
	if (row == SENDIO_ROW_CANCEL) {
		fprintf(stderr, "[send] fake cancel\n");
		f.step = SENDIO_NONE;
		return;
	}
	if (f.cancel_mode) {
		/* as the game: only a slot in the box asks */
		if (row < 1 || row > POSTIO_SLOTS || !f.slot_of[row - 1].used)
			return;
		f.slot = row - 1;
		f.step = SENDIO_ASK;
		fprintf(stderr, "[send] fake slot %d asks\n", row);
		return;
	}
	if (row == SENDIO_ROW_GIL) {
		for (int i = 0; i < POSTIO_SLOTS; ++i) {
			if (f.slot_of[i].used)
				continue;
			f.slot = i;
			f.step = SENDIO_GIL;
			fprintf(stderr, "[send] fake gil for slot %d\n", i + 1);
			return;
		}
		return;
	}
	if (row == SENDIO_ROW_SEND) {
		for (int i = 0; i < POSTIO_SLOTS; ++i) {
			s = &f.slot_of[i];
			if (!s->used || s->label)
				continue;
			fprintf(stderr,
				"[send] fake send slot %d: item %u x%u to %s\n",
				i + 1, s->item, s->count, f.to);
			s->label = L_SENT;
			snprintf(s->to, sizeof(s->to), "%s", f.to);
		}
		return;
	}
	if (row < 1 || row > POSTIO_SLOTS)
		return;
	s = &f.slot_of[row - 1];
	if (s->used) {
		fprintf(stderr, "[send] fake slot %d taken back\n", row);
		memset(s, 0, sizeof(*s));
		return;
	}
	f.slot = row - 1;
	f.step = SENDIO_ITEMS;
	fprintf(stderr, "[send] fake slot %d opens the item list\n", row);
}

void sendio_tap(int row)
{
	if (postio_fake()) {
		fake_tap(row);
		return;
	}
#if defined(SEND)
	{
		uint32_t w = win(), args[2] = { EV_CONFIRM, (uint32_t)row };
		int st = step_of(w);

		if (st != STEP_SLOTS && st != STEP_CANCEL_MODE)
			return;
		fprintf(stderr, "[send] row %d (step %d)\n", row, st);
		wr16(rd32(w + WIN_MENU) + MENU_CURSOR, (uint16_t)row);
		guest_thiscall(FFXI_MODS_SEND_WIN_INPUT, w, 2, args);
	}
#endif
}

void sendio_name(const char *name)
{
	if (postio_fake()) {
		if (f.step != SENDIO_NAME)
			return;
		if (!name) {
			fprintf(stderr, "[send] fake name canceled\n");
			f.step = SENDIO_NONE;
			return;
		}
		snprintf(f.to, sizeof(f.to), "%s", name);
		fprintf(stderr, "[send] fake name %s\n", f.to);
		f.step = SENDIO_SLOTS;
		return;
	}
#if defined(SEND)
	{
		uint32_t k = name_win();
		size_t i, n;

		if (step_of(win()) != STEP_NAME || !k)
			return;
		if (!name) {
			fprintf(stderr, "[send] name canceled\n");
			wr16(k + NAME_ANSWER, ANSWER_CANCEL);
			return;
		}
		n = strlen(name);
		if (n > POSTIO_NAME - 1)
			n = POSTIO_NAME - 1;
		for (i = 0; i < n && i < NAME_TEXT_MAX; ++i)
			wr8(k + NAME_TEXT + (uint32_t)i, (uint8_t)name[i]);
		wr8(k + NAME_TEXT + (uint32_t)i, 0);
		fprintf(stderr, "[send] name given (%u bytes)\n",
			(unsigned int)i);
		wr16(k + NAME_ANSWER, ANSWER_NAME);
	}
#endif
}

void sendio_pick(int index)
{
	if (postio_fake()) {
		struct sendio_slot *s = &f.slot_of[f.slot];

		if (f.step != SENDIO_ITEMS)
			return;
		if (index < 0 || index >= SAMPLE_MAX) {
			fprintf(stderr, "[send] fake item list canceled\n");
			f.step = SENDIO_SLOTS;
			return;
		}
		s->item = SAMPLE[index].item;
		s->count = (uint32_t)SAMPLE[index].count;
		fprintf(stderr, "[send] fake item %u picked\n", s->item);
		if (SAMPLE[index].count > 1)
			f.step = SENDIO_COUNT;
		else
			fake_stage(1);
		return;
	}
#if defined(SEND)
	{
		uint32_t list = gamewin_list(FFXI_MODS_SEND_SOURCE);

		if (!list)
			return;
		fprintf(stderr, "[send] item list %s %d\n",
			index < 0 ? "cancel" : "pick", index);
		if (index < 0)
			gamewin_list_cancel(list);
		else
			gamewin_list_pick(list, index);
	}
#endif
}

void sendio_count(int n)
{
	if (postio_fake()) {
		if (f.step != SENDIO_COUNT)
			return;
		if (n <= 0) {
			fprintf(stderr, "[send] fake count canceled\n");
			memset(&f.slot_of[f.slot], 0, sizeof(f.slot_of[0]));
			f.step = SENDIO_SLOTS;
			return;
		}
		fake_stage(n);
		return;
	}
	fprintf(stderr, "[send] count %d\n", n);
	gamewin_count_pick(n);
}

void sendio_gil(int n)
{
	if (postio_fake()) {
		struct sendio_slot *s = &f.slot_of[f.slot];

		if (f.step != SENDIO_GIL)
			return;
		f.step = SENDIO_SLOTS;
		if (n <= 0) {
			fprintf(stderr, "[send] fake gil canceled\n");
			return;
		}
		s->item = POSTIO_GIL;
		fake_stage(n < FAKE_GIL ? n : FAKE_GIL);
		return;
	}
	fprintf(stderr, "[send] gil %d\n", n);
	gamewin_gil_pick(n);
}

void sendio_cancel_mode(void)
{
	if (postio_fake()) {
		if (f.step != SENDIO_NAME)
			return;
		/* two sent samples to call back */
		for (int i = 0; i < 2; ++i) {
			struct sendio_slot *s = &f.slot_of[i];

			s->used = 1;
			s->item = SAMPLE[i].item;
			s->count = (uint32_t)SAMPLE[i].count;
			s->label = L_SENT;
			snprintf(s->to, sizeof(s->to), "Testname");
		}
		f.cancel_mode = 1;
		f.step = SENDIO_SLOTS;
		fprintf(stderr, "[send] fake cancel delivery mode\n");
		return;
	}
#if defined(SEND)
	{
		uint32_t k = name_win();

		if (step_of(win()) != STEP_NAME || !k)
			return;
		fprintf(stderr, "[send] cancel delivery mode\n");
		wr16(k + NAME_ANSWER, ANSWER_CANCEL_MODE);
	}
#endif
}

void sendio_answer(int yes)
{
	if (postio_fake()) {
		struct sendio_slot *s = &f.slot_of[f.slot];

		if (f.step != SENDIO_ASK)
			return;
		fprintf(stderr, "[send] fake answer %s for slot %d\n",
			yes ? "yes" : "no", f.slot + 1);
		if (yes)
			s->label = L_CANCELED;
		f.step = SENDIO_SLOTS;
		return;
	}
#if defined(SEND)
	{
		uint32_t k = name_win();

		if (step_of(win()) != STEP_CANCEL_MODE || !k)
			return;
		fprintf(stderr, "[send] answer %s\n", yes ? "yes" : "no");
		wr16(k + NAME_ANSWER, yes ? ANSWER_YES : ANSWER_NO);
	}
#else
	(void)yes;
#endif
}

void sendio_close(void)
{
	struct sendio s;

	sendio_read(&s);
	if (s.step == SENDIO_NAME)
		sendio_name(NULL);
	else if (s.step == SENDIO_GIL)
		sendio_gil(0);
	/* a canceled gil window is back at the slots at once */
	if (s.step == SENDIO_SLOTS || s.step == SENDIO_GIL)
		sendio_tap(SENDIO_ROW_CANCEL);
}
