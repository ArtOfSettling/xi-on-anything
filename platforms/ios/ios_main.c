/*
 * SDL entry point of the iPhone app (docs/platforms/ios-dev.md). SDL_main.h
 * turns main() into SDL_main and runs it inside UIApplicationMain. This adds
 * the arguments in Documents/run.args, finds the game folder the player
 * copied into Documents, and logs to Documents/host64.log. Then it starts
 * the portable host (host64.c, with main renamed to xi_host_main).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <SDL3/SDL.h>
#ifdef XI_IOS_EMBED
/* In the launcher's app the launcher owns the app (UIApplicationMain): no SDL_main here */
#define SDL_MAIN_HANDLED
#endif
#include <SDL3/SDL_main.h>

#include "../../host/appdefaults.h"
#include "gfx.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include "stb_image.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

int xi_host_main(int argc, char **argv);
void touch_init(void); /* touch.c */

#define MAX_ARGS 64

#ifdef XI_IOS_EMBED
/* Temporary diagnostics for dead touch input in the launcher's game. */
#include <objc/message.h>
#include <objc/runtime.h>

typedef id (*msg_id)(id, SEL);
typedef id (*msg_id_l)(id, SEL, unsigned long);
typedef unsigned long (*msg_ul)(id, SEL);
typedef signed char (*msg_b)(id, SEL);
typedef long (*msg_l)(id, SEL);
typedef double (*msg_d)(id, SEL);
typedef struct {
	double x, y;
} diag_pt;
typedef struct {
	double x, y, w, h;
} diag_rect;
typedef diag_rect (*msg_r)(id, SEL);
typedef id (*msg_hit)(id, SEL, diag_pt, id);

static id diag_send(id o, const char *sel)
{
	return o ? ((msg_id)objc_msgSend)(o, sel_registerName(sel)) : NULL;
}

static const char *diag_class(id o)
{
	return o ? object_getClassName(o) : "nil";
}

static void diag_windows(const char *why)
{
	id app = diag_send((id)objc_getClass("UIApplication"),
			   "sharedApplication");
	SDL_Window *sw = NULL;
	int count = 0;
	SDL_Window **all = SDL_GetWindows(&count);
	if (all && count)
		sw = all[0];
	id sdl_win = sw ? (id)SDL_GetPointerProperty(
				  SDL_GetWindowProperties(sw),
				  SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL) :
			  NULL;
	fprintf(stderr, "[diag] %s: %d SDL windows, sdl uiwindow %p\n", why,
		count, (void *)sdl_win);
	for (int i = 0; i < count; ++i) {
		SDL_WindowFlags f = SDL_GetWindowFlags(all[i]);
		fprintf(stderr,
			"[diag]   sdl window %d flags %llx input_focus %d mouse_focus %d hidden %d\n",
			i, (unsigned long long)f,
			!!(f & SDL_WINDOW_INPUT_FOCUS),
			!!(f & SDL_WINDOW_MOUSE_FOCUS),
			!!(f & SDL_WINDOW_HIDDEN));
	}
	SDL_free(all);
	fprintf(stderr, "[diag]   app state %ld, ignoring events %d\n",
		((msg_l)objc_msgSend)(app,
				      sel_registerName("applicationState")),
		(int)((msg_b)objc_msgSend)(
			app, sel_registerName("isIgnoringInteractionEvents")));
	id scenes = diag_send(diag_send(app, "connectedScenes"), "allObjects");
	unsigned long ns = scenes ? ((msg_ul)objc_msgSend)(
					    scenes, sel_registerName("count")) :
				    0;
	for (unsigned long s = 0; s < ns; ++s) {
		id scene = ((msg_id_l)objc_msgSend)(
			scenes, sel_registerName("objectAtIndex:"), s);
		fprintf(stderr, "[diag]   scene %lu %s state %ld\n", s,
			diag_class(scene),
			((msg_l)objc_msgSend)(
				scene, sel_registerName("activationState")));
		if (!class_respondsToSelector(object_getClass(scene),
					      sel_registerName("windows")))
			continue;
		id wins = diag_send(scene, "windows");
		unsigned long nw =
			((msg_ul)objc_msgSend)(wins, sel_registerName("count"));
		for (unsigned long w = 0; w < nw; ++w) {
			id win = ((msg_id_l)objc_msgSend)(
				wins, sel_registerName("objectAtIndex:"), w);
			diag_rect r = ((msg_r)objc_msgSend)(
				win, sel_registerName("frame"));
			diag_pt c = { r.x + r.w / 2, r.y + r.h / 2 };
			id hit = ((msg_hit)objc_msgSend)(
				win, sel_registerName("hitTest:withEvent:"), c,
				NULL);
			fprintf(stderr,
				"[diag]     window %lu %s%s level %.0f key %d hidden %d alpha %.2f interaction %d frame %.0f,%.0f %.0fx%.0f root %s hit %s\n",
				w, diag_class(win),
				win == sdl_win ? " (SDL)" : "",
				((msg_d)objc_msgSend)(
					win, sel_registerName("windowLevel")),
				(int)((msg_b)objc_msgSend)(
					win, sel_registerName("isKeyWindow")),
				(int)((msg_b)objc_msgSend)(
					win, sel_registerName("isHidden")),
				((msg_d)objc_msgSend)(
					win, sel_registerName("alpha")),
				(int)((msg_b)objc_msgSend)(
					win,
					sel_registerName(
						"isUserInteractionEnabled")),
				r.x, r.y, r.w, r.h,
				diag_class(
					diag_send(win, "rootViewController")),
				diag_class(hit));
		}
	}
}

static bool SDLCALL diag_event(void *unused, SDL_Event *e)
{
	static int logged, moves;
	static Uint64 start, next = 2000;
	(void)unused;
	Uint64 now = SDL_GetTicks();
	if (!start)
		start = now;
	if (now - start >= next && next <= 60000) {
		char why[32];
		snprintf(why, sizeof why, "after %llu s",
			 (unsigned long long)(next / 1000));
		diag_windows(why);
		next *= 2;
	}
	if (e->type == SDL_EVENT_FINGER_MOTION ||
	    e->type == SDL_EVENT_MOUSE_MOTION) {
		if (++moves % 100 == 1)
			fprintf(stderr, "[diag] motion events %d\n", moves);
		return true;
	}
	if (logged >= 400 || e->type == SDL_EVENT_POLL_SENTINEL)
		return true;
	logged++;
	switch (e->type) {
	case SDL_EVENT_FINGER_DOWN:
	case SDL_EVENT_FINGER_UP:
	case SDL_EVENT_FINGER_CANCELED:
		fprintf(stderr,
			"[diag] finger %x id %llu win %u at %.3f,%.3f\n",
			e->type, (unsigned long long)e->tfinger.fingerID,
			e->tfinger.windowID, e->tfinger.x, e->tfinger.y);
		break;
	case SDL_EVENT_MOUSE_BUTTON_DOWN:
	case SDL_EVENT_MOUSE_BUTTON_UP:
		fprintf(stderr, "[diag] mouse %x which %u at %.1f,%.1f\n",
			e->type, e->button.which, e->button.x, e->button.y);
		break;
	default:
		fprintf(stderr, "[diag] event %x\n", e->type);
	}
	if (e->type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
	    e->type == SDL_EVENT_WINDOW_FOCUS_LOST ||
	    e->type == SDL_EVENT_WINDOW_SHOWN ||
	    e->type == SDL_EVENT_DID_ENTER_FOREGROUND)
		diag_windows("window event");
	return true;
}
#endif

/* Documents/run.args: one literal argument per line (no shell expansion), as on Android. */
static int read_args(const char *path, char **out, int room)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return 0;
	int n = 0;
	char line[2048];
	while (n < room && fgets(line, sizeof line, f)) {
		size_t len = strcspn(line, "\r\n");
		line[len] = 0;
		if (len)
			out[n++] = strdup(line);
	}
	fclose(f);
	return n;
}

/*
 * The picture behind the game's black bars (gfx_set_wallpaper):
 * Documents/wallpaper.png or .jpg (the player's own, through the Files app),
 * else the built-in one (build_ios.py --wallpaper). The source has none: the
 * player chooses it.
 */
static void wallpaper(const char *docs)
{
	static const char *const NAMES[] = { "wallpaper.png", "wallpaper.jpg",
					     "wallpaper.jpeg" };
	char path[1100];
	for (int pass = 0; pass < 2; ++pass)
		for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; ++i) {
			if (pass == 0)
				snprintf(path, sizeof path, "%s/%s", docs,
					 NAMES[i]);
			else if (!app_resource(NAMES[i], path, sizeof path))
				continue;
			int w, h, n;
			unsigned char *px = stbi_load(path, &w, &h, &n, 4);
			if (!px)
				continue;
			gfx_set_wallpaper(px, w, h);
			stbi_image_free(px);
			fprintf(stderr, "[ios] wallpaper %s (%dx%d)\n", path, w,
				h);
			return;
		}
}

static int has_arg(int argc, char **argv, const char *name)
{
	for (int i = 1; i < argc; ++i)
		if (!strcmp(argv[i], name))
			return 1;
	return 0;
}

/*
 * embedded: called by the launcher on the main thread, and returns when the
 * game ends. Otherwise this is SDL_main, and the app ends with the game.
 */
static int run_game(int argc, char **argv, int embedded)
{
	const char *home = getenv("HOME"); /* the app's container */
	char docs[1024], path[1100];
	snprintf(docs, sizeof docs, "%s/Documents", home ? home : ".");
	mkdir(docs, 0755);
	/* launched from the home screen there is no terminal; from simctl --console-pty there is */
	if (!isatty(2)) {
		snprintf(path, sizeof path, "%s/host64.log", docs);
		if (freopen(path, "w", stderr))
			setvbuf(stderr, NULL, _IOLBF, 0);
		freopen(path, "a", stdout);
		setvbuf(stdout, NULL, _IOLBF, 0);
	}
	static char *args[MAX_ARGS];
	int n = 0;
	for (int i = 0; i < argc && n < MAX_ARGS; ++i)
		args[n++] = argv[i];
	/*
	 * run.args holds the standalone app's arguments. The launcher gives its
	 * own, and a leftover file would override them, including the server
	 * address.
	 */
	if (!embedded) {
		snprintf(path, sizeof path, "%s/run.args", docs);
		n += read_args(path, args + n, MAX_ARGS - 2 - n);
	}
	static char game[1100];
	struct stat st;
	snprintf(game, sizeof game, "%s/FINAL FANTASY XI", docs);
	if (!has_arg(n, args, "--game") && stat(game, &st) == 0 &&
	    S_ISDIR(st.st_mode)) {
		args[n++] = "--game";
		args[n++] = game;
	}
	if (!has_arg(n, args, "--game"))
		fprintf(stderr,
			"[ios] no game folder: copy \"FINAL FANTASY XI\" into the app's Documents (Files app)\n");
	touch_init();
#ifdef XI_IOS_EMBED
	if (embedded) {
		SDL_AddEventWatch(diag_event, NULL);
		diag_windows("play");
	}
#endif
	wallpaper(docs);
	/* no Discord app to talk to on iOS */
	setenv("FFXI_DISCORD", "0", 0);
	/* the scene effects and the frame-rate gauge off by default: Config > Modern still turns them on */
	setenv("FFXI_FX", "0", 0);
	setenv("FFXI_FPS", "0", 0);
	args[n] = NULL;
	fprintf(stderr, "[ios] host64 with %d arguments\n", n - 1);
	int ret = xi_host_main(n, args);
	fprintf(stderr, "[ios] host exit %d\n", ret);
	fflush(NULL);
	if (embedded)
		return ret;
	/*
	 * The game ended (Shutdown, or Exit at its main menu), so end the app
	 * too. Returning from SDL_main leaves an iOS app running with a black
	 * window.
	 */
	exit(ret);
}

#ifdef XI_IOS_EMBED
/*
 * The launcher's Play button, with the launcher's own UIKit loop running.
 * SDL is told main is ready and the game runs here on the main thread, with
 * SDL pumping the run loop. The launcher's view comes back when it returns.
 */
int xi_ios_play(int argc, char **argv)
{
	SDL_SetMainReady();
	return run_game(argc, argv, 1);
}
#else
int main(int argc, char **argv)
{
	return run_game(argc, argv, 0);
}
#endif
