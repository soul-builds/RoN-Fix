/* The new look, part by part (included by newfront.cpp): menus, battle screen, landscape, buildings, units, each with a switch of its own on the page "New look" of the options, "turn everything on"
 * there, and one way back to the original look, there and at the foot of the main menu. The row "New look (beta)" of the game's own main menu opens this page, too (proxy/newlook.c, visit).
 * What a part does and whether this PC can have it, the core knows (proxy/looks.c, ronfix_look). Everything counts at once and is kept in ronfix.ini by the core; only the menus are switched here.
 * [interface] Was: what was on when the player went back to the original look, two bits a part. */
#include "../../proxy/look_glass.h"
enum { LOOK_MENUS, LOOK_MATCH, LOOK_LAND, LOOK_BUILD, LOOK_UNITS, LOOKS_ };
enum { LOOK_HERE = 0x100, LOOK_COMING = 0x200, LOOK_LESS = 0x400, LOOK_NOT = 0x800 };
static const struct { const wchar_t *name, *does; } LOOKS[LOOKS_] = {
	{L"Menus", L"The main menu, the room, the list of rooms, the set-up and these options, drawn anew. Without it you have the game's own; New look (beta) in the main menu there leads back."},
	{L"Battle screen", GLASS_LOOK ? L"Original: the game's own. Faithful: everything in its place, drawn anew. Glass: a new layout in dark glass. In a match the game menu (F10) has this choice, too."
		: L"Original: the game's own. Faithful: everything in its place, drawn anew. In a match the game menu (F10) has this switch, too."},
	{L"Landscape", L"New ground, trees, cliffs, mountains and rare goods. It changes the picture, not the match, and needs a good graphics card."},
	{L"Buildings", L"New buildings for the Ancient Age; the later ages keep theirs. They stand on the new landscape, so that comes with them."},
	{L"Units", L"New figures for the Ancient Age; the later ages keep theirs. They stand on the new landscape, so that comes with them."}};
typedef int(__cdecl *LookFn)(int part, int value);
static int look_line = -1; /* where the game's own list of graphics stands after a click here */
#ifdef FRONT_OFFLINE
static int look_fake[LOOKS_] = {0, LOOK_HERE, LOOK_HERE, LOOK_HERE, LOOK_HERE};
static int __cdecl look_test(int p, int v)
{
	if (v >= 0 && look_fake[p] & LOOK_HERE) {
		fprintf(told_f, "look %d %d\n", p, v), look_fake[p] = (look_fake[p] & ~0xFF) | v;
		if (p > LOOK_LAND && v) look_fake[LOOK_LAND] |= 1;
		if (p == LOOK_LAND && !v) look_fake[LOOK_BUILD] &= ~1, look_fake[LOOK_UNITS] &= ~1;
	}
	return look_fake[p];
}
#endif
static LookFn look_fn();
/* the size of the battle screen (proxy/uiscale.c ronfix_size): 1 = fit my screen, 100 to 200 per cent; kept at once, in effect when this page is left */
#ifdef FRONT_OFFLINE
static int size_fake = 100 | 200 << 8;
static int __cdecl size_test(int v) { if (v > 0) fprintf(told_f, "size %d\n", v), size_fake = (size_fake & 0xFF00) | v | 1 << 16; if (v == -2 && size_fake >> 16) fprintf(told_f, "size now\n"), size_fake &= 0xFFFF; return size_fake; }
#endif
static int size_ask(int v)
{
#ifdef FRONT_OFFLINE
	return size_test(v);
#else
	static int(__cdecl *f)(int);
	static bool looked;
	if (!looked) { HMODULE m = GetModuleHandleW(L"ronfix-core.dll"); f = m ? (int(__cdecl *)(int))GetProcAddress(m, "ronfix_size") : 0, looked = true; }
	return f ? f(v) : 0;
#endif
}
static LookFn look_fn()
{
#ifdef FRONT_OFFLINE
	return look_test;
#else
	static LookFn f;
	static bool looked;
	if (!looked) { HMODULE m = GetModuleHandleW(L"ronfix-core.dll"); f = m ? (LookFn)GetProcAddress(m, "ronfix_look") : 0, looked = true; }
	return f;
#endif
}
static int look_ask(int p) { if (p == LOOK_MENUS) return LOOK_HERE | (!classic && !visit); const LookFn f = look_fn(); return f ? f(p, -1) & 0xFFFFFF : 0; }
static void look_set(int p, int v) { if (p == LOOK_MENUS) return visit && v ? visit = false, dirty = true, keep(L"New", 1) : go_classic(!v); if (const LookFn f = look_fn()) look_line = f(p, v) >> 24 & 0xFF, dirty = true; }
static int looks_on(int *of) { int n = 0; *of = 0; for (int p = 0; p < LOOKS_; p++) { const int s = look_ask(p); *of += (s & LOOK_HERE) != 0, n += (s & LOOK_HERE) && (s & 0xFF); } return n; }
static void looks_all()
{
	const int was = *ini ? GetPrivateProfileIntW(L"interface", L"Was", 0, ini) >> 2 * LOOK_MATCH & 3 : 0; /* who had Glass gets Glass again */
	if (visit) look_set(LOOK_MENUS, 1);
	for (int p = LOOK_MATCH; p < LOOKS_; p++) { const int s = look_ask(p); if (s & LOOK_HERE && !(s & 0xFF)) look_set(p, p == LOOK_MATCH && was ? look_kind(was) : 1); }
}
static const int SIZES[] = {100, 1, 125, 150, 175, 200};
static const wchar_t *const SIZE_NAMES[] = {L"Original", L"Fit screen", L"1.25", L"1.5", L"1.75", L"2"};
static int sizes_here() { const int most = size_ask(-1) >> 8 & 255; int n = most > 100 ? 2 : 0; while (n > 1 && n < 6 && SIZES[n] <= most) n++; return n; } /* how many of them this screen has room for; 0 = only the original */
static void looks_back() /* everything but the menus, which the caller puts away */
{
	int was = 0;
	for (int p = LOOKS_ - 1; p >= LOOK_MATCH; p--) if (const int v = look_ask(p) & 3) was |= v << 2 * p;
	for (int p = LOOKS_ - 1; p >= LOOK_MATCH; p--) if (look_ask(p) & 0xFF) look_set(p, 0);
	if (was) keep(L"Was", was);
}
static const wchar_t *look_says(int p, int s, wchar_t *b, int max) /* what there is to say about a part here */
{
	b[0] = 0;
	if (!(s & LOOK_HERE)) lstrcpynW(b, L"not on this PC", max);
	else if (s & LOOK_COMING) swprintf(b, max, L"on its way, %d %%", s >> 16 & 0xFF);
	else if (s & LOOK_NOT) lstrcpynW(b, L"too much for this PC", max);
	else if (s & LOOK_LESS && p == LOOK_LAND) lstrcpynW(b, L"a little less, to stay fast", max);
	return b;
}
