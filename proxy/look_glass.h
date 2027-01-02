/* The Glass style of the battle screen is paused and in no release (the user, 29 December 2026): 0 = nobody can choose it, and who had chosen it gets Faithful.
 * 1 brings it back in the core, the menus and the match screen; its art: WITH_GLASS=1 tools/ui/match/build.py, its tests: WITH_GLASS=1, too. */
#ifndef GLASS_LOOK
#define GLASS_LOOK 0
#endif
static int look_kind(int v) { return v == 2 && !GLASS_LOOK ? 1 : v; } /* [interface] Match as it counts: 0 the game's own, 1 Faithful, 2 Glass */
