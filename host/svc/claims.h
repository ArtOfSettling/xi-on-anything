/*
 * Things only one mod may own at a time. An interface that draws its own
 * pointer claims the cursor: the game's cursor and the system pointer hide
 * over the game. Claiming the target arrow hides the game's.
 */
#ifndef XI_SVC_CLAIMS_H
#define XI_SVC_CLAIMS_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
	CLAIM_CURSOR,
	CLAIM_TARGET_ARROW,
	CLAIM_COUNT,
};

/* owner is a name for logs and must outlive the claim. 0, or -1 if held. */
int claim_take(int what, const char *owner);
void claim_drop(int what, const char *owner);
/* The owner's name, or NULL. */
const char *claim_owner(int what);
/*
 * Whether the game drew its cursor this frame or the last, claimed or not,
 * so a mod's own pointer can show only when the game's would.
 */
int claim_game_cursor_shown(void);

#ifdef __cplusplus
}
#endif

#endif
