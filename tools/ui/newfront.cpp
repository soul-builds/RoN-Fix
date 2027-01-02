/* IRoN's menus: every page of the game's menus drawn anew, over the game's own windows, which stay loaded underneath and are worked by the same functions a click there calls:
 *     SetupWin::on_combobox_select(control, value)   vtable + 0x398     on_check_clicked(box)   vtable + 0x31C     on_button_clicked(name)   0x5C5B50
 * so the game's rules, IRoN's Map Pool and maps, and everything a room would send stay what they are. This layer only reads the controls' values and shows them; it keeps none of its own.
 * It steps aside (draws nothing, takes no click) when the window is gone or another one, which it does not know, lies over it.
 * How a page looks: front_ink.h (letters, colours, parts) and front_ground.h (the painting); both know nothing of the game and serve the match screen, too.
 * The pages: front_home.h (main menu), front_online.h (rooms, filter, a new room), front_match.h (the room and Quick Battle), front_maps.h, front_options.h; front_lists.h (lists, questions).
 * Drawing: Direct2D and DirectWrite, only when something changed, on the graphics card or (without one, or "card 0") in memory; the picture is then copied over the finished frame.
 * Test commands (uiprobe.c hands them over):  front 1|0   card 1|0   areas (what can be clicked, to <cmd>.areas)   words   cards   state ... */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <d3d11.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwrite_1.h>
#include <wincodec.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <new>
#include "front_data.h"
#define N_OF(a) ((int)(sizeof(a) / sizeof *(a)))
typedef D2D1_RECT_F Rect;
extern "C" void say(const char *f, ...);

static DWORD tick_now() { return (GetTickCount() - 1) | 1; } /* now, but never 0 (= "not set") and never later than now: "GetTickCount() | 1" is a millisecond ahead every other time, and then now - then is 49 days */
enum { LATER = WM_APP + 0x3A1, VISIT, TOPMENU = 0xB3EE54 }; /* our own message; TopMenu's functions as a window */
#ifndef FRONT_SHIP
static LONG CALLBACK fault(EXCEPTION_POINTERS *e) /* where: for this study only */
{
	static int n;
	if (e->ExceptionRecord->ExceptionCode < 0xC0000000 || n > 5) return EXCEPTION_CONTINUE_SEARCH;
	n++;
	unsigned *sp = (unsigned *)e->ContextRecord->Esp, ip = e->ContextRecord->Eip;
	HMODULE m = 0, me = 0;
	char name[MAX_PATH] = "?";
	GetModuleHandleExA(6, (LPCSTR)fault, &me);
	if (GetModuleHandleExA(6, (LPCSTR)ip, &m)) GetModuleFileNameA(m, name, MAX_PATH);
	say("FAULT %08lX at %s+%X", e->ExceptionRecord->ExceptionCode, name, ip - (unsigned)m);
	for (int i = 0, k = 0; i < 400 && k < 12 && !IsBadReadPtr(sp + i, 4); i++) if (sp[i] > (unsigned)me + 0x1000 && sp[i] < (unsigned)me + 0x20000) say("   %X", sp[i] - (unsigned)me), k++;
	return EXCEPTION_CONTINUE_SEARCH;
}
#endif
/* ---- the game */
#ifndef FRONT_OFFLINE /* offline.cpp has a made-up game */
static unsigned char *va(unsigned a) { static unsigned char *b = (unsigned char *)GetModuleHandleA(0); return b - 0x400000 + a; }
#endif
static unsigned char *ptr(const void *p, int o) { return *(unsigned char **)((unsigned char *)p + o); }
static int num(const void *p, int o) { return *(int *)((unsigned char *)p + o); }
static void text_of(const unsigned char *s, wchar_t *out, int max) /* class String */
{
	unsigned char *d = ptr(s, 0);
	int off = *(unsigned short *)(s + 6), n = *(unsigned short *)(s + 8);
	out[0] = 0;
	if (!d || !n) return;
	if (!(s[10] & 1)) d = ptr(d, 0);
	if (!d || IsBadReadPtr(d + 2 * off, 2 * n)) return;
	if (n >= max) n = max - 1;
	memcpy(out, d + 2 * off, 2 * n), out[n] = 0;
}
static unsigned char *setup_win; /* the game's set-up window, looked up again for every frame */
static unsigned char *online_win, *create_win; /* the list of rooms (class GameSpyGroup) and, over it, its "create a room" (class GameSpyCreate) */
static unsigned char *filter_win; /* over the list, too: its filter (class GameSpyFilterWin) */
static unsigned char *load_win; /* the list of saved games, scenarios or recordings (class LoadWin), over a menu; in a match it stays the game's own */
enum { M_NONE, M_MODS, M_TESTS, M_ABOUT };
static unsigned char *more_win; /* Workshop, Skill Test or About, over the main menu */
static int more_kind;
static unsigned char *opt_win; /* the options (class OptionsWin), over any menu; in a match they stay the game's own */
static unsigned char *lobby_win; /* the list of rooms while a room lies over it: its chat goes on */
static bool menu_waits;          /* ... and it does wait */
static unsigned char *home_win; /* the main menu or one below it (class TopMenuSelection), while it waits for a click */
static int above;                /* another window lies over it: ours steps aside */
static unsigned char *pop;       /* one of the game's message boxes does: its words and buttons are shown in our style */
static bool room, host;          /* an online room; this PC decides (always, when no room) */
static int me;                   /* the place of this PC's player; -1 = not known yet */
static unsigned char *place(int k) { return ptr(va(0xC0622C), 0) + 0x3B * k; } /* PlayerConnectionData, what everybody in the room has: +0 the player's id, +0x3A ready */
static bool same_id(const unsigned char *a, const unsigned char *b) /* std::wstring */
{
	int n = num(a, 16);
	return n > 0 && n == num(b, 16) && !memcmp(num(a, 20) > 7 ? ptr(a, 0) : a, num(b, 20) > 7 ? ptr(b, 0) : b, 2 * n);
}
static unsigned char *child(unsigned char *w, const wchar_t *name, int depth)
{
	int n = num(w, 0xA0);
	unsigned char **k = (unsigned char **)ptr(w, 0xAC);
	wchar_t t[48];
	for (int i = 0; k && i < n; i++) {
		if (!k[i]) continue;
		text_of(k[i] + 0x10, t, 48);
		if (!_wcsicmp(t, name)) return k[i];
		if (depth) if (unsigned char *r = child(k[i], name, depth - 1)) return r;
	}
	return 0;
}
static bool alone; /* only a question box is up, over the main menu's picture */
static void look_up()
{
	unsigned char *all = va(0xED03DC), **p = (unsigned char **)ptr(all, 0x10);
	int n = num(all, 4);
	setup_win = online_win = create_win = home_win = filter_win = opt_win = lobby_win = load_win = more_win = 0;
	for (int i = 0; p && i < n; i++)
		if (p[i]) {
			if (*(unsigned char **)p[i] == va(0xB31C68) && (num(p[i], 8) & 1)) online_win = p[i];
			unsigned char **k = (unsigned char **)ptr(p[i], 0xAC);
			for (int j = 0; k && j < num(p[i], 0xA0); j++)
				if (k[j] && *(unsigned char **)k[j] == va(0xB3AB44) && (num(k[j], 8) & 1)) setup_win = k[j];
		}
	if (setup_win) lobby_win = online_win, online_win = 0; /* a room lies over the list */
	unsigned char *menu = !setup_win && !online_win ? ptr(va(0xE3A16C), 0) : 0; /* TopMenu; its menu, +0x534, is up while its +0x468 is set, and takes clicks only while TopMenu is the modal window (before and after that it slides in and out) */
	if (menu && *(unsigned char **)(menu + 0x9C) == va(TOPMENU) && (num(menu + 0x534, 8) & 1) && num(menu + 0x534, 0x468)) home_win = menu + 0x534;
	menu_waits = home_win && ptr(va(0xE334D8), 0) == menu + 0x9C;
	room = setup_win && !(setup_win[0x1F24] & 2), host = !room, me = room ? -1 : 0;
	if (room) {
		unsigned char *net = ptr(va(0xE335C8), 0), *own = net ? ptr(net, 0x28) : 0; /* NetSys, its local_player */
		if (!own || !ptr(va(0xC0622C), 0)) { setup_win = 0; return; } /* on the way out */
		host = num(net, 0x58) & 1;
		for (int k = 0; k < 8; k++) if (same_id(place(k), own + 0x2C)) me = k;
	}
	unsigned char *modal = ptr(va(0xE334D8), 0); /* the window that takes the clicks: the set-up window itself, or a message, a question, a list */
	if (online_win && modal && *(unsigned char **)modal == va(0xB58644)) create_win = modal;
	if (online_win && modal && *(unsigned char **)modal == va(0xB59124)) filter_win = modal;
	unsigned char *o = va(0xEBFD80); /* one object, always there */
	if ((setup_win || online_win || home_win) && *(unsigned char **)o == va(0xB3918C) && (num(o, 8) & 1)) opt_win = o;
	o = va(0xEBE4E0); /* one object, too */
	const unsigned char *top_ = ptr(va(0xE3A16C), 0);
	if (*(unsigned char **)o == va(0xB326C8) && (num(o, 8) & 1) && num(o, 0x51C) && !num(o, 0x4AC) && (setup_win || online_win || (top_ && *(unsigned char **)(top_ + 0x9C) == va(TOPMENU) && (num(top_ + 0x9C, 8) & 1)))) load_win = o;
	const unsigned kind_ = modal ? *(unsigned *)modal : 0;
	more_kind = kind_ == (unsigned)(ULONG_PTR)va(0xB46A0C) ? M_MODS : kind_ == (unsigned)(ULONG_PTR)va(0xB53A0C) ? M_TESTS : kind_ == (unsigned)(ULONG_PTR)va(0xB4F198) ? M_ABOUT : M_NONE;
	if (more_kind && !setup_win && !online_win && !load_win && !opt_win && (num(modal, 8) & 1) && top_ && *(unsigned char **)(top_ + 0x9C) == va(TOPMENU) && (num(top_ + 0x9C, 8) & 1)) more_win = modal;
	if (more_win && more_kind == M_MODS) for (int i = 0; p && i < n; i++) if (p[i] && (num(p[i], 8) & 1)) if (*(unsigned char **)p[i] == va(0xB21AA4) || *(unsigned char **)p[i] == va(0xB237B4) || *(unsigned char **)p[i] == va(0xB23D14)) more_win = 0; /* publishing, a download: the game's own windows over it */
	above = modal && modal != load_win && modal != more_win && modal != setup_win && modal != online_win && modal != create_win && modal != filter_win && modal != opt_win && !(home_win && (modal == home_win || modal == home_win - 0x534 + 0x9C));
	unsigned char *field_ = above && *(unsigned char **)modal == va(0xB50C9C) ? ptr(modal, 0x1690) : 0; /* class Popup: its words and buttons, perhaps fields to fill in (class EditGroup, +0x1690; how many: +0x15F4, their captions +0x1600); with a list in their place it stays the game's */
	pop = above && *(unsigned char **)modal == va(0xB50C9C) && (field_ ? *(unsigned char **)field_ == va(0xB66D5C) : !num(modal, 0x15F4)) ? modal : 0;
	if (pop) above = 0;
	/* a question between two pages (the first match of a new player, a new profile's name): the menu has slid out, the next window is not there yet. Only while nothing else of the game's is up */
	alone = pop && !setup_win && !online_win && !home_win && !load_win && !more_win && !opt_win && top_ && *(unsigned char **)(top_ + 0x9C) == va(TOPMENU) && (num(top_ + 0x9C, 8) & 1);
	for (int i = 0; alone && p && i < n; i++) if (p[i] && p[i] != pop && (num(p[i], 8) & 1) && *(unsigned char **)p[i] != va(TOPMENU) && *(unsigned char **)p[i] != va(0xB4FC48)) alone = false; /* HelpBox */
}
static bool classic, dead; /* the player wants the game's own menus; ours has failed (front_safe.h) */
static bool visit; /* only the page "New look" stands over the game's own menus (its main menu's row, proxy/newlook.c): they come back when it is left */
static bool visit_in;  /* the options have come since */
static bool visit_tab; /* the options come with the game's own first page: ours is still to be chosen */
static DWORD visit_at, visit_due; /* since when it is shown; since when it is asked for */
static bool ours() { return (setup_win || online_win || home_win || load_win || more_win || alone) && !above && !classic && !dead; } /* one of our pages is what the player sees */
enum { BANS = 2000, SETS = 2001, POOL = 2002 }; /* IRoN's lists of banned players, of the player's own rule sets and of the maps in the Map Pool: controls of ours in the game's window, known by their names */
static const wchar_t *const OWN[] = {L"ronfix_bans", L"ronfix_preset", L"ronfix_pool"};
enum { S_NOW = 0x100, S_FIRST = 0x140, S_SAVE = 0x180, S_DELETE = 0x181 }; /* the rows of the second one (proxy/presets.c): the set the settings are now, the sets, save, delete */
static unsigned char *combo(int c) { return c >= BANS && c <= POOL ? child(setup_win, OWN[c - BANS], 3) : ptr(setup_win, 0x20BC + 4 * c); }
static bool seen(unsigned char *w) { return w && (num(w, 8) & 1); }
static unsigned char *box_of(const Rule &r);
static bool here(const Rule &r) { return r.where != (room ? 2 : 1) && (host || r.check); } /* some rules are only for a room, one only without */
static bool may_edit() { return !room || (host && !place(0)[0x3A]); } /* the rules are the host's, until they say "ready" or the countdown runs */
static bool waits() { for (int i = 0; i < 9; i++) if (setup_win[0x33AC + i]) return true; return false; } /* a change of this PC's that the others do not have yet */
static int counting() { int v = room ? num(setup_win, 0x1F30) : -1; return v < 0 ? -1 : v < 10 ? 10 - v : 0; } /* seconds to the start, -1 = the countdown does not run */
/* A guest who stops the countdown leaves the host "ready", and with that every rule locked. The game's page has a box there which the host can empty, ours has only Start: so it is emptied for them, once, a moment after the countdown was stopped.
   Not after its last second: then the match begins */
static DWORD stopped_at;
static bool unlock_due()
{
	static bool counted;
	const int left = counting();
	if (!room || !host || left >= 0) { counted = room && host && left > 0, stopped_at = 0; return false; }
	if (counted) counted = false, stopped_at = tick_now();
	if (stopped_at && (!place(0)[0x3A] || GetTickCount() - stopped_at > 5000)) stopped_at = 0;
	return stopped_at && GetTickCount() - stopped_at > 400;
}
static int array(const unsigned char *a, unsigned char ***e) { *e = (unsigned char **)ptr(a, 0x10); return *e ? num(a, 4) : 0; } /* class PtrArray */
static bool usable(unsigned char *w) { return w && (num(w, 8) & 1) && !(num(w, 8) & 0x18); }
static int value_of(int c) { unsigned char *w = combo(c); return w ? num(w, 0x568) : -1; }
struct Row { int value; bool grey; wchar_t text[64]; };
static int rows_in(unsigned char *w, Row *r, int max)
{
	unsigned char **e = w ? (unsigned char **)ptr(w, 0x280) : 0;
	int n = w ? num(w, 0x274) : 0, k = 0;
	for (int i = 0; e && i < n && k < max; i++)
		if (e[i]) {
			r[k].value = num(e[i], 0x18), r[k].grey = num(e[i], 0x38) & 4, text_of(e[i] + 0x24, r[k].text, 64);
			if (!wcsncmp(r[k].text, L"#ICON", 5)) { wchar_t *q = r[k].text + 5; while (iswdigit(*q)) q++; wmemmove(r[k].text, q, wcslen(q) + 1); }
			for (size_t n = wcslen(r[k].text); n && r[k].text[n - 1] == ' '; ) r[k].text[--n] = 0;
			k++;
		}
	return k;
}
static int rows_of(int c, Row *r, int max) { return rows_in(combo(c), r, max); }
static unsigned char *box_of(const Rule &r) { return r.check >= 100 ? child(setup_win, r.check == 29702 ? L"ronfix_noarmageddon" : r.check == 29703 ? L"ronfix_nonukes" : L"ronfix_irononly", 3) : ptr(setup_win, 0x21F4 + 4 * r.check); }
static bool own_rules() /* the defender's two rules belong to these modes */ { int v = value_of(54); return v == 7 || v == 8; } /* Assassin, Barbarians: a rule set of their own; with custom rules the game drops the mode */
static bool fixed_set() { int v = value_of(54); return v >= 0 && v != 1 && v != 10 && !own_rules(); } /* one of the game's rule sets (Standard, Nomad ...): it locks nearly every rule, only "Custom" opens them */
static bool open_to(int c) { unsigned char *w = combo(c); return fixed_set() && c >= 56 && c != 63 && may_edit() ? seen(w) : usable(w); } /* here a rule may always be changed: the change itself makes the set the player's own (make_own) */
static bool can(const Rule &r) { return !(own_rules() && ((r.ctl >= 56 && r.ctl != 58 && r.ctl != 65) || (r.check > 0 && r.check < 100))) && (r.check >= 0 ? usable(box_of(r)) : open_to(r.ctl)); } /* the game itself locks some: cannon time against computers, everything for a guest */
static int now(const Rule &r) /* the rule's value as the game has it: the row's place in the game's own list, or the box */
{
	if (r.check >= 0) { unsigned char *b = box_of(r); return b ? b[0x284] & 1 : -1; }
	static Row w[40];
	int n = rows_of(r.ctl, w, 40), v = value_of(r.ctl);
	for (int i = 0; i < n; i++) if (w[i].value == v) return i;
	return -1;
}
static void choose(int c, int v) { if (c >= BANS && c <= POOL) { unsigned char *w = combo(c); if (!w) return; c = num(w, 12); } (*(int(__thiscall **)(void *, int, int))(*(unsigned char **)setup_win + 0x398))(setup_win, c, v); }
static void press_box(int k) { (*(int(__thiscall **)(void *, int))(*(unsigned char **)setup_win + 0x31C))(setup_win, k); }
static void press(const wchar_t *name) { unsigned char *b = child(setup_win, name, 3); if (usable(b)) ((int(__thiscall *)(void *, void *))va(0x5C5B50))(setup_win, b + 0x10); }
static void make_own();
static void set_rule(const Rule &r, int to)
{
	if (now(r) == to || !can(r)) return;
	if (r.check >= 0) { press_box(r.check); return; }
	if (r.ctl >= 56) make_own();
	static Row w[40];
	int n = rows_of(r.ctl, w, 40);
	if (to >= 0 && to < n && !w[to].grey) choose(r.ctl, w[to].value);
}

struct Rules { int of[N_OF(RULES)], end; }; /* the lists; a box is no part of a rule set */
static Rules rules_now() { Rules q; for (int i = 0; i < N_OF(RULES); i++) q.of[i] = RULES[i].ctl >= 56 && here(RULES[i]) ? now(RULES[i]) : -1; q.end = value_of(66); return q; }
static void rules_back(const Rules &q) /* "Custom" is a store of its own in the game, with the values it had last: so they are written again */
{
	if (own_rules()) return;
	if (value_of(54) != 1) choose(54, 1);
	for (int pass = 0; pass < 3; pass++) for (int i = 0; i < N_OF(RULES); i++) if (q.of[i] >= 0 && now(RULES[i]) != q.of[i]) set_rule(RULES[i], q.of[i]); /* the kind of victory moves others */
	if (value_of(66) != q.end) choose(66, q.end);
}
static void make_own() { if (fixed_set()) rules_back(rules_now()); }

/* ---- the engine: what is shown, clicked and typed */
#include "front_ink.h"
#include "front_ground.h"
static IWICBitmap *page;
static ID3D11Texture2D *tex;
static int card = 1; /* 1: Direct2D draws on the graphics card, with a device of our own (the game's is not made for it) into a texture both devices share; 0: in memory */
static ID3D11Device *mydev;
static ID3D11DeviceContext *mycx;
static ID3D11Texture2D *mytex;
static ID3D11Query *done; /* for the measurement: when the card has finished */
static double wait_ms;
static HWND window;
static bool active, dirty = true;
static int overlay; /* over the page: 1 all maps, 2 the name of a setup, 3 changed options */
static int map_kind;
static char back_to[40]; /* the control the keyboard goes back to */
static Rect map_box, seats_at; /* where the map and the players stand, for the cards */
static int slide_at = -1; /* a slider that is being dragged: where */
static float scroll_maps, scroll_chat, maps_high, chat_high;
static DWORD waited; /* ms a change has been waiting to be sent */
static double draw_ms;
static int draws;
static float last[64]; /* the last drawings, ms */
#include "front_words.h"
/* ---- the rules */
struct Line { int rule, ctl; bool last; }; /* a line of the page: a rule; the ages are two lines */
static bool there(const Line &l) /* is it to be seen now? The game hides what the way of winning does not use */
{
	const Rule &r = RULES[l.rule];
	if (!here(r)) return false;
	if (r.check >= 0) return box_of(r) != 0;
	return combo(l.ctl) && (l.ctl == 58 || l.ctl == 65 || (l.ctl >= 69 && l.ctl <= 74) ? seen(combo(l.ctl)) : true);
}
static int lines_of(int k, Line *l)
{
	int n = 0;
	for (int q = 0; q < N_OF(GROUPS[k].of) && GROUPS[k].of[q]; q++) {
		const bool last = !strcmp(GROUPS[k].of[q], "rules18");
		for (int i = 0; i < N_OF(RULES); i++) if (!strcmp(RULES[i].id, last ? "rules16" : GROUPS[k].of[q])) { const Line o = {i, last ? 66 : RULES[i].ctl, last}; if (there(o)) { l[n++] = o; break; } }
	}
	return n;
}
static const wchar_t *name_of(const Rule &r, int ctl) { return r.check >= 100 ? r.label : r.check >= 0 ? check_name(r.check, r.label) : title_of(ctl, r.kind == AGES ? ctl == 66 ? L"End Age" : L"Start Age" : r.label); }
static const wchar_t *name_of(const Line &l) { return name_of(RULES[l.rule], l.ctl); }
static bool usable_line(const Line &l) { return l.last ? !own_rules() && open_to(66) : can(RULES[l.rule]); }
static bool fixed_teams() { int m = value_of(48); return m >= 4 && m <= 6; }
static bool differs(const Line &l) { const Rule &r = RULES[l.rule]; if (r.where == 1) return false; /* the room's own: a rule set and "Reset" leave those alone */ if (r.ctl == 69 && now(r) == 8 && fixed_teams()) return false; /* the game's standard there */ return r.check != 0 && r.std >= 0 && (l.last ? value_of(66) != 6 : r.kind == AGES ? value_of(64) != 0 : now(r) != r.std && now(r) >= 0); }
static void value(const Line &l, wchar_t *out, int max) /* what the game has now */
{
	const Rule &r = RULES[l.rule];
	out[0] = 0;
	if (r.check >= 0) { lstrcpynW(out, now(r) == 1 ? L"On" : now(r) == 0 ? L"Off" : L"Not here", max); return; }
	static Row w[40];
	int n = rows_of(l.ctl, w, 40), v = value_of(l.ctl);
	for (int i = 0; i < n; i++) if (w[i].value == v) lstrcpynW(out, w[i].text, max);
	if (!n) lstrcpynW(out, L"Not here", max);
}
static int changes() { int n = 0; Line l[14]; for (int k = 0; k < N_OF(GROUPS); k++) for (int i = 0, m = lines_of(k, l); i < m; i++) n += differs(l[i]); return n; }
/* all maps: ours of front_data.h, and any other the game's list offers (a later IRoN's, a mod's): plain, without a picture and a line of its own, but there */
static const int KNOWN = sizeof MAPS / sizeof *MAPS;
static Map all_maps[KNOWN + 24];
static wchar_t more_names[24][40];
static int nmaps;
static struct { const Map *begin() const { if (!nmaps) memcpy(all_maps, MAPS, sizeof MAPS), nmaps = KNOWN; return all_maps; } const Map *end() const { return begin() + nmaps; } } EVERY;
static const wchar_t SET_NAME[] = L"Random from Set"; /* IRoN's Map Pool; the user's name for it (26 December 2026). The core's row may still say "Map Pool" */
static const Map *map_of(int v) { for (const Map &m : EVERY) if (m.value == v) return &m; return 0; }
static int map_id(const Row &r)
{
	const wchar_t *tag = wcsstr(r.text, L" (IRoN)");
	const bool moved = r.value == 3 || r.value == 0x3E; /* the two places that change hands */
	if (r.value == 63 || (moved && (!wcsncmp(r.text, L"Map Pool", 8) || !wcsncmp(r.text, SET_NAME, 15)))) return 63;
	if (!tag && (moved || map_of(r.value))) return moved ? 3 : r.value;
	wchar_t name[40];
	lstrcpynW(name, r.text, 40);
	if (tag && tag - r.text < 40) name[tag - r.text] = 0;
	for (const Map &m : EVERY) if (tag ? m.iron && !_wcsicmp(m.name, name) : m.value == r.value) return m.value;
	const int k = nmaps - KNOWN;
	if (k >= 24 || !*name) return r.value;
	int at = nmaps++;
	if (tag) while (at && !all_maps[at - 1].iron) all_maps[at] = all_maps[at - 1], at--; /* IRoN's stand together, in front */
	wcscpy(more_names[k], name), all_maps[at] = {moved ? 900 + k : r.value, more_names[k], L"map-any", L"", -5, tag != 0}; /* first seen as the chosen one: no number of its own yet, its name will do */
	return all_maps[at].value;
}
static void learn_maps() /* before anything goes through EVERY, which must not move meanwhile */
{
	static Row w[60];
	for (int n = rows_of(49, w, 60), i = 0; i < n; i++) map_id(w[i]);
}
static int map_now(int id = -1) /* the chosen map; or the value that picks this one now, -1 = not offered */
{
	static Row w[60];
	int n = rows_of(49, w, 60), v = value_of(49);
	for (int i = 0; i < n; i++) if (id < 0 ? w[i].value == v : map_id(w[i]) == id) return id < 0 ? map_id(w[i]) : w[i].grey ? -1 : w[i].value;
	return -1;
}
/* the Map Pool: its list has a row "[x] name" for every map that can be drawn (proxy/maplist.c), also while another map is chosen */
static Row pool_rows[60];
static int npool;
static void read_pool() { npool = host && map_now(63) >= 0 && combo(POOL) ? rows_of(POOL, pool_rows, 60) : 0; }
static const Row *pooled(const Map &m) { for (int i = 0; i < npool; i++) if (pool_rows[i].text[0] == '[' && !_wcsicmp(pool_rows[i].text + 4, m.name)) return &pool_rows[i]; return 0; }
static bool ticked(const Map &m) { const Row *r = pooled(m); return r && r->text[1] == 'x'; }
static int ticks() { int n = 0; for (const Map &m : EVERY) n += ticked(m); return n; }
static void tick(const Row *r) { if (r) choose(POOL, r->value), choose(POOL, 0x101); } /* 0x101 = its row "Done": or IRoN opens the old list again for the next map */
static const wchar_t *preset_name(int k) { const wchar_t *t = PRESETS[k].game >= 0 ? word_of(54, PRESETS[k].game) : L""; return *t ? t : PRESETS[k].name; }
static bool preset_now(int k) /* is this rule set what the game has now? */
{
	bool same = PRESETS[k].game >= 0 && value_of(54) == PRESETS[k].game;
	int end = 6;
	for (const Set *s = PRESETS[k].set; s->id; s++) if (!strcmp(s->id, "rules18")) end = s->value;
	for (const Rule &r : RULES) {
		if (r.ctl == 77 || r.check == 0 || r.where || r.std < 0 || now(r) < 0 || (same && r.ctl >= 56)) continue;
		int want = r.kind == AGES ? 0 : r.std;
		for (const Set *s = PRESETS[k].set; s->id; s++) if (!strcmp(s->id, r.id)) want = s->value;
		if (now(r) != want || (r.kind == AGES && value_of(66) != end)) return false;
	}
	return true;
}
/* the player's own rule sets (proxy/presets.c keeps them: rules, teams, map and size under a name) */
static bool own_row(int v, wchar_t *out, int max) { static Row q[40]; int n = usable(combo(SETS)) ? rows_of(SETS, q, 40) : 0; for (int i = 0; i < n; i++) if (q[i].value == v) { lstrcpynW(out, q[i].text, max); return true; } return false; }
static bool own_now(wchar_t *out, int max) { return own_row(S_DELETE, out, max) && own_row(S_NOW, out, max); } /* "delete" is only there while the settings are one of them */
static wchar_t set_name[25];
static ULONGLONG saving; /* since when a set waits to be saved */
static int own_named(const wchar_t *name, int *count) { static Row q[40]; int n = usable(combo(SETS)) ? rows_of(SETS, q, 40) : 0, hit = -1; *count = 0; for (int i = 0; i < n; i++) if (q[i].value >= S_FIRST && q[i].value < S_SAVE) { ++*count; if (!lstrcmpiW(q[i].text, name)) hit = q[i].value; } return hit; }
static void save_set() /* the name goes into the game's field; the core reads it there and names its "save" row after it; then that row is chosen */
{
	unsigned char *e = child(setup_win, L"ronfix_preset_name", 3), s[0x14] = {};
	size_t n = wcslen(set_name);
	if (!seen(e) || !n) return;
	const wchar_t *t = set_name;
	memcpy(s, &t, 4), *(unsigned short *)(s + 4) = *(unsigned short *)(s + 8) = (unsigned short)n, s[10] = 1, s[11] = *va(0xCC2311); /* a String with its text beside it, as the core makes them */
	((void(__thiscall *)(void *, void *))va(0x530F70))(e, s), saving = GetTickCount64();
}
static void save_on()
{
	wchar_t a[80], b[80];
	if (!saving) return;
	if (GetTickCount64() - saving > 4000) { saving = 0, say("front: the rule set was not saved"); return; }
	if (!own_row(S_SAVE, a, 80)) return;
	swprintf(b, 80, L"\"%ls\"", set_name), _wcslwr(a), _wcslwr(b);
	if (wcsstr(a, b)) saving = 0, choose(SETS, S_SAVE);
}
static unsigned char *box_of_id(const char *id) { for (const Rule &r : RULES) if (!strcmp(r.id, id) && here(r)) return box_of(r); return 0; }
static bool is_player(int k) { int v = value_of(k); return room ? seen(combo(k)) && v >= 0 && v < 4 : usable(combo(k)) && v != 6 && v >= 0; } /* 6 = nobody; in a room 0 = a person, 1 to 3 a computer, 4 open, 5 closed */
static int count() { int n = 0; for (int k = 0; k < 8; k++) n += is_player(k); return n; }
static void value_text(int ctl, int v, wchar_t *out, int max, bool open = false) { static Row q[60]; int n = rows_of(ctl, q, 60); out[0] = 0; for (int i = 0; i < n; i++) if (q[i].value == v && !(open && q[i].grey)) lstrcpynW(out, q[i].text, max); } /* open: only if it may be chosen now */
static void row_text(int ctl, wchar_t *out, int max) { value_text(ctl, value_of(ctl), out, max); }

/* a room. IRoN's core writes signs into the names (proxy/fontmark.c): E001 = has IRoN, E002 to E004 = the connection, good to bad */
static bool person(int k, wchar_t *name, int max, int *line = 0) /* the name without the signs; true = has IRoN */
{
	wchar_t b[96];
	int n = 0;
	bool iron = false;
	static Row q[12];
	b[0] = 0;
	for (int i = 0, m = rows_of(k, q, 12), v = value_of(k); i < m; i++) if (q[i].value == v) lstrcpynW(b, q[i].text, 96);
	if (line) *line = -1;
	for (const wchar_t *p = b; *p && n < max - 1; p++) { if (*p == 0xE001) iron = true; else if (*p >= 0xE002 && *p <= 0xE004) { if (line) *line = *p - 0xE002; } else if (*p < 0xE000 || *p > 0xF8FF) name[n++] = *p; }
	while (n && name[n - 1] == ' ') n--;
	name[n] = 0;
	if (name[0] == ' ') wmemmove(name, name + 1, n);
	return iron;
}
static bool is_ready(int k) { return place(k)[0x3A] != 0; }
static DWORD reminded; /* when the host last asked the others to click "Ready"; 0 = not lately */
static int waited_for(int *who) { int n = 0; for (int k = 0; k < 8; k++) if (is_player(k) && !value_of(k) && k != me && k && !is_ready(k)) who[n++] = k; return n; } /* place 0 is the host: Start is their "ready" */
static int has_rows(int k) { static Row q[12]; int n = rows_of(k, q, 12), m = 0; for (int i = 0; i < n; i++) m += !q[i].grey && q[i].value && q[i].value != 6 && q[i].value != value_of(k); return usable(combo(k)) ? m : 0; }
static void short_words(const Line &l, wchar_t *out, int max) /* a rule in as few words as it can be understood: "Nomad", "Resources: Low", "Free Pause" */
{
	const Rule &r = RULES[l.rule];
	wchar_t v[80];
	const Said_of *s = said_of(l.ctl);
	value(l, v, 80);
	if (r.check >= 0 && now(r) == 1) lstrcpynW(out, name_of(l), max);
	else if (s && s->alone) lstrcpynW(out, v, max);
	else swprintf(out, max, L"%ls: %ls", name_of(l), v);
}
static int lately[6], nlately = -1;
static void lately_file(bool save)
{
	wchar_t p[MAX_PATH + 20];
	swprintf(p, MAX_PATH + 20, L"%lslately.txt", folder);
	if (FILE *f = _wfopen(p, save ? L"w" : L"r")) {
		if (save) for (int i = 0; i < nlately; i++) fprintf(f, "%d\n", lately[i]);
		else for (nlately = 0; nlately < 6 && fscanf(f, "%d", &lately[nlately]) == 1; nlately++);
		fclose(f);
	} else if (!save) nlately = 0;
}
static void remember(int id)
{
	int n = 0, was[6], k = nlately < 0 ? 0 : nlately;
	if (!map_of(id) || id >= 900) return;
	memcpy(was, lately, sizeof was), lately[n++] = id;
	for (int i = 0; i < k && n < 6; i++) if (was[i] != id) lately[n++] = was[i];
	nlately = n, lately_file(true);
}
static const int FITS_LO[] = {0, 0, 2, 4, 5, 7, 8}, FITS_HI[] = {2, 2, 3, 4, 6, 8, 8};
static int size_for(int n) { return n < 2 ? -1 : n == 2 ? 1 : n == 3 ? 2 : n == 4 ? 3 : n < 7 ? 4 : 5; } /* the map size made for so many */
/* ---- a room's chat: the game's own lines, and its own field, which gets the letters, keeps the length and sends */
static unsigned char *chat_box() { return child(setup_win, L"chat_receive", 3); }
static unsigned char *say_box() { return child(setup_win, L"chat_send", 3); }
struct Said { wchar_t who[40], what[300]; };
static void split(const wchar_t *t, const wchar_t *name, Said *s) /* the game keeps "Name: " beside the words; a line of its own has none and stands in [[ ]] */
{
	const int k = (int)wcslen(t);
	if (*name) {
		int n = 0;
		for (const wchar_t *p = name; *p && n < 39; p++) if (*p < 0xE000 || *p > 0xF8FF) s->who[n++] = *p;
		while (n && (s->who[n - 1] == ' ' || s->who[n - 1] == ':')) n--;
		s->who[n] = 0, lstrcpynW(s->what, t, 300);
		return;
	}
	if (k > 4 && k < 300 && !wcsncmp(t, L"[[", 2) && !wcscmp(t + k - 2, L"]]")) { s->who[0] = 0, lstrcpynW(s->what, t + 2, k - 3); return; }
	const wchar_t *c = wcsstr(t, L": ");
	s->who[0] = 0;
	if (c && c - t < 36) { int n = 0; for (const wchar_t *p = t; p < c; p++) if (*p < 0xE000 || *p > 0xF8FF) s->who[n++] = *p; while (n && s->who[n - 1] == ' ') n--; s->who[n] = 0, t = c + 2; }
	lstrcpynW(s->what, t, 300);
}
static int room_name(wchar_t *out, int max) /* returns the room's visibility, -1 = not known */
{
	static wchar_t kept[80];
	static int open = -1;
	static unsigned char *of;
	static DWORD at;
	if (of != setup_win || !kept[0] || GetTickCount() - at > 5000) {
		of = setup_win, at = GetTickCount(), kept[0] = 0, open = -1;
		unsigned char *p = ptr(va(0xCC4B40), 0); /* MultiplayerManager; the same way SetupWin::countdown (0x5BC7A7) gets the room */
		if (p) p = ptr(p, 0);
		if (p) p = ptr(p, 0);
		if (p) p = ptr(p, 0x28);
		if (p) p = (*(unsigned char *(__thiscall **)(void *, int))(*(unsigned char **)p + 0x64))(p, -1); /* class Lobby; -1 = the one this PC is in. callcheck.py compares every such call with the exe */
		if (p && !IsBadReadPtr(p, 0xBC)) {
			const char *s = (const char *)ptr(p, 8);
			open = num(p, 0x80);
			if (s && !IsBadReadPtr(s, 1) && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, kept, 80)) kept[0] = 0;
			kept[79] = 0;
		}
	}
	lstrcpynW(out, kept, max);
	return open;
}
static int npool_maps();
static bool has_seat_menu(int k);
#include "front_match.h"
#include "front_maps.h"
static void options_items(int a);
static void online_items(int a);
static int opt_changes();
#include "front_lists.h"
#include "front_online.h"
#include "front_home.h"
#include "front_looks.h"
#include "front_options.h"
static void write_into(wchar_t *q, int max, WPARAM w);
#include "front_load.h"
#include "front_more.h"
/* ---- the picture */
static bool on_card(ID3D11Device *dev, UINT w, UINT h, DXGI_FORMAT f) /* the target on the graphics card; false: drawn in memory instead */
{
	typedef HRESULT(WINAPI *Make)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
	HRESULT hr = S_OK;
	if (!mydev) {
		IDXGIDevice *dx = 0; IDXGIAdapter *ad = 0;
		Make make = (Make)(void *)GetProcAddress(GetModuleHandleW(L"d3d11.dll"), "D3D11CreateDevice");
		if (make && SUCCEEDED(hr = dev->QueryInterface(IID_PPV_ARGS(&dx))) && SUCCEEDED(hr = dx->GetAdapter(&ad))) hr = make(ad, D3D_DRIVER_TYPE_UNKNOWN, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT, 0, 0, D3D11_SDK_VERSION, &mydev, 0, &mycx);
		drop(ad), drop(dx);
		if (!mydev) { say("front: no device of our own (%08lX)", hr); return false; }
		D3D11_QUERY_DESC q = {D3D11_QUERY_EVENT, 0};
		mydev->CreateQuery(&q, &done);
	}
	D3D11_TEXTURE2D_DESC t = {w, h, 1, 1, f, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_SHARED};
	IDXGISurface *su = 0; IDXGIResource *rs = 0; HANDLE h0 = 0;
	D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(f, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
	if (SUCCEEDED(hr = mydev->CreateTexture2D(&t, 0, &mytex)) && SUCCEEDED(hr = mytex->QueryInterface(IID_PPV_ARGS(&su))) && SUCCEEDED(hr = mytex->QueryInterface(IID_PPV_ARGS(&rs))) && SUCCEEDED(hr = rs->GetSharedHandle(&h0)) &&
	    SUCCEEDED(hr = dev->OpenSharedResource(h0, IID_PPV_ARGS(&tex)))) hr = d2->CreateDxgiSurfaceRenderTarget(su, p, &g);
	drop(rs), drop(su);
	if (!g) { say("front: not on the card (%08lX)", hr), drop(tex), drop(mytex); return false; }
	return true;
}
static bool lost; /* the card was reset, or has gone: everything that lives on it is made anew */
static bool start_up(ID3D11Device *dev, UINT w, UINT h, bool rgba)
{
	if (tex) { ID3D11Device *its = 0; tex->GetDevice(&its), lost |= its != dev, drop(its); } /* the game has made itself a new device (another resolution or kind of window) */
	if (g && !lost && W == (int)w && H == (int)h) return true;
	if (lost) say("front: the card's device is another one: starting again");
	HRESULT hr = CoInitializeEx(0, COINIT_APARTMENTTHREADED);
	(void)hr;
	ground_away(), ink_away(), drop(page), drop(tex), drop(mytex);
	if (lost) drop(done), drop(mycx), drop(mydev), lost = false;
	if (!d2 && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2))) return false;
	if (!wic && FAILED(CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
	if (!dw) {
		if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown **)&dw))) return false;
		if (!letters_up()) return false;
	}
	bool on = card && on_card(dev, w, h, rgba ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM);
	if (!on && FAILED(wic->CreateBitmap(w, h, rgba ? GUID_WICPixelFormat32bppPRGBA : GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &page))) return false;
	D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(rgba ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
	if ((!on && FAILED(d2->CreateWicBitmapRenderTarget(page, p, &g))) || FAILED(g->CreateSolidColorBrush(D2D1::ColorF(0), &br))) { drop(g), drop(page); return false; }
	W = w, H = h, scale = fminf(w / 1440.f, h / 1080.f), STAGE = fminf(2560, w / scale), OX = floorf((w - STAGE * scale) / 2), OY = floorf((h - 1080 * scale) / 2), dirty = true, g->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
	draws = 0, draw_ms = wait_ms = 0, say("front: a picture of %d x %d, scale %.3f, %s", W, H, scale, on ? "drawn by the card" : "drawn in memory");
	return true;
}
static unsigned state_now() /* anything the game shows differently now? */
{
	unsigned s = 17;
	for (int c = 0; c < 0x4E; c++) { unsigned char *w = combo(c); s = s * 31 + (w ? num(w, 0x568) * 8 + (num(w, 8) & 0x19) + num(w, 0x274) * 4096 : 5); }
	for (const Rule &r : RULES) if (r.check >= 0 && here(r)) { unsigned char *b = box_of(r); s = s * 31 + (b ? (b[0x284] & 1) + (num(b, 8) & 0x19) * 2 : 2); }
	s = s * 31 + (unsigned)pop + pop_sig();
	if (host && value_of(49) == 3 && combo(POOL)) { static Row q[60]; for (int i = 0, n = rows_of(POOL, q, 60); i < n; i++) s = s * 31 + q[i].text[1] + q[i].value; }
	if (unsigned char *w = combo(SETS)) { wchar_t t[80] = L""; own_now(t, 80), s = s * 31 + num(w, 0x274); for (wchar_t *p = t; *p; p++) s = s * 31 + *p; }
	if (room) {
		wchar_t t[300];
		unsigned char *f = say_box(), *c = chat_box();
		bool out = waits();
		static DWORD since;
		if (!out) since = 0; else if (!since) since = tick_now();
		waited = since ? GetTickCount() - since : 0;
		for (int k = 0; k < 8; k++) { person(k, t, 80); s = s * 31 + place(k)[0x3A] + (is_player(k) ? 2 : 0); for (wchar_t *p = t; *p; p++) s = s * 31 + *p; }
		if (f) { text_of(f + 0x284, t, 300), s = s * 31 + num(f, 0x2F0); for (wchar_t *p = t; *p; p++) s = s * 31 + *p; }
		if (c) { unsigned char **e; s = s * 31 + num(c, 0xBEC) + (ptr(c, 0xBC8) ? array(ptr(c, 0xBC8), &e) * 65536 : 0); }
		for (int i = 0; i < 3; i++) { static const wchar_t *const N[] = {L"start", L"invite", L"tab_switch_lobby"}; s = s * 31 + usable(child(setup_win, N[i], 3)); }
		s = s * 31 + num(setup_win, 0x1F30) + (me + 1) * 64 + host * 1024 + out * 2048 + (waited > 2500) * 4096;
	}
	watch_rules(), fresh_over();
	for (int k = 0; room && k < 8; k++) if (is_player(k) && !value_of(k) && k != me) { const Link l = link_of(k); s = s * 31 + l.kind + (l.n < 0 ? 0 : l.kind == L_QUIET ? l.n : l.n / 10) * 8; } /* a delay counts in steps of 10 ms */
	if (unsigned char *c = lobby_child(L"receive_chat", false)) s = s * 31 + num(c, 0xBEC);
	return s * 31 + fresh_.at + reminded;
}
#include "front_safe.h"
#include "front_sound.h"
#include "front_tips.h"
/* ---- one picture */
static void page_now() /* the page that is up; what lies over it covers it whole or stands on it */
{
	if (opt_win) options_page();
	else if (load_win) load_page();
	else if (more_win) more_page();
	else if (setup_win) learn_maps(), overlay == 1 ? maps_page() : match_page();
	else if (filter_win) filter_page();
	else if (online_win) online_page();
	else if (alone) home_ground();
	else home_page();
	/* the paintings of what can be opened from here */
	const wchar_t *under = setup_win ? room ? L"consummation" : L"savage" : online_win ? L"twilight" : L"back-home";
	if (opt_win || load_win || more_win) soon(under);
	else if (setup_win) soon(under, L"desolation", room ? L"twilight" : L"back-home");
	else if (online_win) soon(L"consummation", L"desolation", L"back-home");
	else soon(L"savage", L"twilight", L"desolation", L"consummation");
}
static void draw()
{
	LARGE_INTEGER a, b, f;
	QueryPerformanceCounter(&a);
	grid(), g->BeginDraw(), g->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(OX, OY));
	for (int pass = 0; pass < 2; pass++) { nareas = nwords = 0, page_now(); if (!sheets_changed()) break; } /* the mist lies where the words are: known only when they stand there */
	if (overlay == 2) name_page(); else if (overlay > 2 && opt_win) options_ask();
	if (*open_id) open_list();
	if (pop) popup_page();
	tip_draw();
	if (const int i = *focus ? twin(focus, focus_nth) : -1; i >= 0) { const Rect &r = areas[i].r; edge({r.left - 3, r.top - 3, r.right + 3, r.bottom + 3}, K->acc, 5, 2); } /* where the keyboard stands */
	memcpy(shown, areas, sizeof areas), nshown = nareas, memcpy(told, words, sizeof words), ntold = nwords;
	static int failed;
	if (FAILED(g->EndDraw())) { lost = dirty = true; if (++failed == 5) give_way("five pictures failed"); } /* nobody must be left without a screen */
	if (mytex) mycx->Flush();
	QueryPerformanceCounter(&b), QueryPerformanceFrequency(&f), draw_ms += (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart, last[draws++ % 64] = (float)((b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
	if (mytex && done) {
		LARGE_INTEGER e;
		mycx->End(done);
		while (mycx->GetData(done, 0, 0, 0) == S_FALSE) SwitchToThread();
		QueryPerformanceCounter(&e), wait_ms += (e.QuadPart - b.QuadPart) * 1000.0 / f.QuadPart;
	}
}
static bool tripped; /* for the test: the next picture fails */
static volatile bool on_top; /* as the last picture found it. The test commands come on a thread of their own: they read this and never call look_up, which would take the window away under the drawing */
static int show(IDXGISwapChain *sc)
{
	static unsigned was;
	static unsigned char *last_page;
	look_up();
	if (visit_due) { /* the row was clicked: as soon as the menu is seen waiting. Perhaps our file came a moment ago and has seen nothing yet */
		if (classic && home_win && menu_waits && !above && !pop) visit_due = 0, PostMessageW(window, VISIT, 0, 0); /* as a click of the player's: the options are a window of the game's own */
		else if (!classic || GetTickCount() - visit_due > 6000) visit_due = 0, say("front: the page could not be opened: own menus %d, menu %d, waiting %d, above %d, question %d", !classic, !!home_win, menu_waits, above, !!pop);
	}
	if (visit) { if (opt_win) { if (!visit_in && visit_tab) PostMessageW(window, VISIT, 0, 0); visit_in = true; } else if (visit_in || GetTickCount() - visit_at > 4000) visit = visit_tab = false, classic = true, dirty = true; }
	on_top = ours();
	if (!on_top) { /* a match, or a window of the game's own: after a while nothing of ours stays in the memory */
		static DWORD since;
		static bool away;
		if (was) was = 0, away = false, since = GetTickCount();
		else if (!away && GetTickCount() - since > 4000) away = true, ground_away(true), pics_away(), dirty = true;
		return 0;
	}
	if (tripped) tripped = false, *(volatile int *)16 = 1;
	unsigned char *now_ = opt_win ? opt_win : load_win ? load_win : more_win ? more_win : setup_win ? setup_win : create_win ? create_win : filter_win ? filter_win : online_win ? online_win : alone ? pop : home_win;
	if (now_ != last_page) last_page = now_, more_at = 0, tests_known = false, scroll_more = scroll_inside = 0, open_id[0] = focus[0] = back_to[0] = held[0] = 0, overlay = 0, slide_at = -1, dirty = true; /* another page: nothing of the last one stays open */
	ID3D11Texture2D *back = 0;
	if (FAILED(sc->GetBuffer(0, IID_PPV_ARGS(&back)))) return 0;
	D3D11_TEXTURE2D_DESC d;
	ID3D11Device *dev = 0;
	ID3D11DeviceContext *cx = 0;
	back->GetDesc(&d), back->GetDevice(&dev), dev->GetImmediateContext(&cx);
	bool rgba = d.Format == DXGI_FORMAT_R8G8B8A8_UNORM || d.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	if (d.SampleDesc.Count == 1 && start_up(dev, d.Width, d.Height, rgba)) {
		if (setup_win) save_on();
		if (!opt_win) learn_options(); /* forgets what it knew of the last time */
		unsigned s = opt_win ? options_state() : load_win ? load_state() : more_win ? more_state() : setup_win ? state_now() : online_win ? online_state() : home_state();
		if ((home_win && go_on_now()) || map_waits() || (setup_win && unlock_due())) PostMessageW(window, LATER, 0, 0); /* never from here: the game may open a window of its own at once */
		if (!s) s = 1;
		if (s != was || InterlockedExchange(&arrived, 0)) was = s, dirty = true;
		tip_clock();
		if (!tex) { D3D11_TEXTURE2D_DESC t = d; t.BindFlags = D3D11_BIND_SHADER_RESOURCE, t.Usage = D3D11_USAGE_DEFAULT, t.CPUAccessFlags = t.MiscFlags = 0, t.MipLevels = t.ArraySize = 1, dev->CreateTexture2D(&t, 0, &tex), dirty = true; }
		if (dirty && tex) {
			dirty = false, draw();
			IWICBitmapLock *l = 0;
			WICRect r = {0, 0, W, H};
			UINT st = 0, n = 0;
			BYTE *p = 0;
			if (page && SUCCEEDED(page->Lock(&r, WICBitmapLockRead, &l))) l->GetStride(&st), l->GetDataPointer(&n, &p), cx->UpdateSubresource(tex, 0, 0, p, st, 0), l->Release();
		}
		if (tex) cx->CopyResource(back, tex);
		if (tex) blind();
	} else { static int none; if (++none == 5) give_way("nothing to draw with"); }
	cx->Release(), dev->Release(), back->Release();
	return 1;
}
extern "C" int front_present(IDXGISwapChain *sc) /* before the frame is shown */
{
	int r = 0;
	if (sounds_are != (active && !classic && !dead && own_sounds)) guarded(false, [&]() { sounds_now(); });
	if (active && !dead) guarded(false, [&]() { r = show(sc); });
	return r;
}
/* ---- clicks */
static int wanted(int k, const Rule &r) { int w = r.kind == AGES ? 0 : r.std; for (const Set *s = PRESETS[k].set; s->id; s++) if (!strcmp(s->id, r.id)) w = s->value; return w; }
static void preset(int k)
{
	if (own_rules()) return;
	int end = 6;
	for (const Set *s = PRESETS[k].set; s->id; s++) if (!strcmp(s->id, "rules18")) end = s->value;
	if (PRESETS[k].game >= 0) choose(54, PRESETS[k].game); /* the game's own set of this name: it knows best (its Standard has more wonder points for fixed teams) */
	bool lists = value_of(54) != PRESETS[k].game;
	if (lists && value_of(54) != 1) choose(54, 1);
	for (int pass = 0; pass < 3; pass++) /* some rules open or change others; a box answers later than the lists, so it is pressed once, at the end */
		for (const Rule &r : RULES) {
			if (r.ctl == 77 || r.check == 0 || r.where || r.std < 0 || now(r) < 0 || (r.check > 0 ? pass < 2 : !lists && r.ctl >= 56)) continue;
			set_rule(r, wanted(k, r));
			if (r.kind == AGES && lists && value_of(66) != end) choose(66, end);
		}
}
static void mode(int v) /* with another team mode the game puts every rule back to the standard, without a word: the player's rules stay, also over a look at Assassin or Barbarians */
{
	static Rules mine;
	static bool kept;
	if (!own_rules()) mine = rules_now(), kept = true;
	choose(48, v);
	if (own_rules() || !kept) return;
	Rules is = rules_now();
	if (memcmp(&is, &mine, sizeof is)) rules_back(mine);
}
static bool target(const char *id) { static const char *const NO[] = {"nothing", "chat", "say", "people", "title", "keys", "list", "field", "find", "ofind", "lfind"}; for (const char *n : NO) if (!strcmp(n, id)) return false; return *id && strncmp(id, "hint:", 5); }
/* the sliders: a row of values the game accepts, nothing between them */
static int slider_rows(Row *q, int *at) { static Row all[40]; int n = 0; const int v = value_of(61); *at = -1; for (int i = 0, m = rows_of(61, all, 40); i < m && n < 40; i++) if (!all[i].grey) { if (all[i].value == v) *at = n; q[n++] = all[i]; } return n; }
static int slider_steps(const char *id, int *at)
{
	static Row q[40];
	*at = -1;
	if (!strncmp(id, "slide:o", 7)) { const int i = atoi(id + 7); return opt_win && i >= 0 && i < N_OF(OPTS) ? steps_of(OPTS[i], at) : 0; }
	if (!strcmp(id, "slide:places")) { const int n = create_win ? place_rows(q, 20) : 0; for (int i = 0; i < n; i++) if (q[i].value == create_of(L"max_players")) *at = i; return n; }
	return !strcmp(id, "slide:61") && setup_win ? slider_rows(q, at) : 0;
}
static void slider_set(const char *id, int to)
{
	static Row q[40];
	int at, n = slider_steps(id, &at);
	if (to < 0 || to >= n || to == at) return;
	if (!strncmp(id, "slide:o", 7)) slide_option(atoi(id + 7), to);
	else if (!strcmp(id, "slide:places")) { place_rows(q, 20); if (unsigned char *c = kid(create_win, L"max_players", false)) ((void(__thiscall *)(void *, int))va(0x527B60))(c, q[to].value); }
	else if (slider_rows(q, &at) > to && open_to(61)) strcpy(sent_id, id), make_own(), choose(61, q[to].value);
}
static void act_on(const char *id)
{
	char w[20] = "", was[40];
	int a = 0, b = 0, ctl = 0;
	sscanf(id, "%19[^:]:%d:%d", w, &a, &b), strcpy(was, open_id), sscanf(was, "list:%d", &ctl);
	open_id[0] = 0;
	if (*was && *back_to) strcpy(focus, back_to), back_to[0] = 0;
	if (!strcmp(w, "nothing") || !w[0] || !strcmp(w, "hint") || !strcmp(w, "chat") || !strcmp(w, "list") * !strchr(id, ':') || !strcmp(w, "field") || !strcmp(w, "slide")) return;
	if (!strcmp(w, "box")) { if (pop) (*(int(__thiscall **)(void *, int))(*(unsigned char **)pop + 0x2B0))(pop, a); return; }
	if (opt_win) { options_act(w, a, id, was); return; }
	if (load_win) { load_act(w, a); return; }
	if (more_win) { more_act(w, a); return; }
	if (online_win) { online_act(w, a, id, was); return; }
	if (home_win) { home_act(w, a, id, was); return; }
	if (!strcmp(w, "pick") || !strcmp(w, "flip") || !strcmp(w, "map")) strcpy(sent_id, *w == 'p' ? was : *w == 'f' ? id : "list:49");
	if (!strcmp(w, "list") || !strcmp(w, "man")) { if (strcmp(was, id)) open_at(id); }
	else if (!strcmp(w, "pick") && *was) { if (ctl == 48) mode(a); else if (ctl == 1000) preset(a); else { if (ctl >= 56 && ctl < 78 && ctl != 58 && ctl != 65) make_own(); choose(ctl, a); } }
	else if (!strcmp(w, "set54")) choose(54, a);
	else if (!strcmp(w, "again")) last_match();
	else if (!strcmp(w, "free")) { for (int k = 1, n = 0; k < 8; k++) if (!is_player(k) && usable(combo(k))) { const int to = n++ < a ? 4 : 5; if (value_of(k) != to) choose(k, to); } }
	else if (!strcmp(w, "flip")) { if (a >= 0 && a < N_OF(RULES)) set_rule(RULES[a], !now(RULES[a])); }
	else if (!strcmp(w, "reset")) preset(0);
	else if (!strcmp(w, "fit")) strcpy(sent_id, "list:50"), choose(50, a);
	else if (!strcmp(w, "who")) choose(a, b);
	else if (!strcmp(w, "press")) press(a ? L"tab_switch_lobby" : room ? L"options" : L"options_solo");
	else if (!strcmp(w, "chatin")) lobby_side = a, scroll_chat = 0;
	else if (!strcmp(w, "saysend")) say_send();
	else if (!strcmp(w, "ready")) press_box(-1);
	else if (!strcmp(w, "send")) press(L"apply");
	else if (!strcmp(w, "invite")) press(L"invite");
	else if (!strcmp(w, "drop")) choose(a, 6);
	else if (!strcmp(w, "add")) { /* against computers the game counts them in a field of its own */
		if (combo(51) && (num(combo(51), 8) & 1)) choose(51, value_of(51) + 1);
		else for (int k = 1; k < 8; k++) if (!is_player(k) && usable(combo(k))) { static Row q[12]; int n = rows_of(k, q, 12), v = 0; for (int i = 0; i < n && !v; i++) if (!q[i].grey && q[i].value > 0 && q[i].value < 4) v = q[i].value; if (v) { choose(k, v); break; } }
	}
	else if (!strcmp(w, "maps")) maps_open();
	else if (!strcmp(w, "mapsok") || !strcmp(w, "nameno")) overlay = 0;
	else if (!strcmp(w, "mine")) choose(SETS, a);
	else if (!strcmp(w, "name")) overlay = 2, set_name[0] = 0, focus[0] = 0;
	else if (!strcmp(w, "nameok")) { int n, old = own_named(set_name, &n); while (*set_name && set_name[wcslen(set_name) - 1] == ' ') set_name[wcslen(set_name) - 1] = 0; if (*set_name && (n < 16 || old >= 0)) save_set(), overlay = 0; }
	else if (!strcmp(w, "pool")) read_pool(), pool_view = npool != 0, scroll_maps = 0;
	else if (!strcmp(w, "usepool")) { if (map_now(63) >= 0) strcpy(sent_id, "list:49"), choose(49, map_now(63)); overlay = 0; }
	else if (!strcmp(w, "tick")) { if (map_of(a)) read_pool(), tick(pooled(*map_of(a))); }
	else if (!strcmp(w, "every") || !strcmp(w, "none")) { read_pool(); for (const Map &m : EVERY) if (pooled(m) && ticked(m) != (*w == 'e')) choose(POOL, pooled(m)->value); choose(POOL, 0x101); }
	else if (!strcmp(w, "kind")) map_kind = a, pool_view = false, scroll_maps = 0;
	else if (!strcmp(w, "map")) { if (map_now(a) >= 0) choose(49, map_now(a)); overlay = 0; }
	else if (!strcmp(w, "start")) {
		int who[8];
		if (!room || !waited_for(who)) remember(map_now()), keep_match();
		else {
			reminded = tick_now();
#ifndef FRONT_OFFLINE
			/* the line the game itself sends to the others when the host clicks Start too early (0x5C5F2F: NetDaemon::send_chat), without the box it shows the host then */
			((void(__stdcall *)(void *, void *, int))va(0x950DF0))(ptr(ptr(va(0xC06378), 0), 0x10) + 0x1D9C0, 0, 0);
			return;
#endif
		}
		press(L"start");
	}
	else if (!strcmp(w, "back")) press(L"cancel");
}
static void act(const char *id) { char q[40]; const int n = plays; lstrcpynA(q, id, 40), act_on(q); if (plays == n) own_sound(q); } /* one click, one sound */
/* the keyboard: Tab and the arrows go from control to control, Enter or the space bar presses, Escape goes one step back. What lies under a list or a question is out of reach */
static int reach(int *k) { int n = 0, from = 0; for (int i = 0; i < nareas; i++) if (!strcmp(areas[i].id, "nothing")) from = i + 1; for (int i = from; i < nareas; i++) { const Rect &r = areas[i].r; if (target(areas[i].id) && r.right - r.left > 0 && r.bottom - r.top > 4) k[n++] = i; } return n; }
static void go_focus(int dx, int dy, int step)
{
	int k[N_OF(areas)], n = reach(k), at = -1, best = -1;
	float least = 1e9f;
	const int is = *focus ? twin(focus, focus_nth) : -1;
	for (int i = 0; i < n; i++) if (k[i] == is) at = i;
	if (!n) return;
	if (at < 0) best = step < 0 ? n - 1 : 0;
	else if (step) best = (at + step + n) % n;
	else {
		const Rect &a = areas[k[at]].r;
		for (int i = 0; i < n; i++) {
			const Rect &b = areas[k[i]].r;
			float X = (b.left + b.right - a.left - a.right) / 2, Y = (b.top + b.bottom - a.top - a.bottom) / 2, way = X * dx + Y * dy, off = fabsf(X * dy) + fabsf(Y * dx);
			if (i != at && way > 4 && way + 3 * off < least) least = way + 3 * off, best = i;
		}
	}
	if (best < 0) return;
	strcpy(focus, areas[k[best]].id), hover[0] = 0, focus_nth = 0;
	for (int i = 0; i < k[best]; i++) focus_nth += !strcmp(areas[i].id, focus);
}
static void list_focus(int d) /* in an open list: also over what is rolled out of sight */
{
	int at = -1;
	for (int i = 0; i < nitems; i++) if (!strcmp(items[i].id, focus)) at = i;
	for (int i = 0, k = at < 0 ? (d > 0 ? 0 : nitems - 1) : (at + d + nitems) % nitems; i < nitems; i++, k = (k + d + nitems) % nitems) if (!items[k].name && *items[k].id) { strcpy(focus, items[k].id), hover[0] = 0, show_item(k); return; }
}
static bool to_game(UINT m, WPARAM w) /* a room: letters go into the game's own chat field, wherever the keyboard stood before; Enter sends them, Escape leaves */
{
	if (pop) { Field f[3]; return pop_fields(f) || m != WM_KEYDOWN || w == VK_RETURN || w == VK_ESCAPE || w == VK_SPACE; } /* a message box has keys of its own */
	if (!room || opt_win || load_win || lobby_side || overlay || *open_id) return false;
	if (m == WM_CHAR && w > 32) focus[0] = back_to[0] = 0, dirty = true;
	if (m != WM_KEYDOWN) return !*focus;
	if (w == VK_TAB || (*focus && (w == VK_RETURN || w == VK_SPACE || w == VK_ESCAPE || (w >= VK_LEFT && w <= VK_DOWN)))) return false;
	return w != VK_UP && w != VK_DOWN;
}
static bool key(WPARAM w, bool shift)
{
	int k[N_OF(areas)], at, n;
	if ((w == VK_LEFT || w == VK_RIGHT) && !*open_id && !strncmp(focus, "slide:", 6)) { n = slider_steps(focus, &at); if (at + (w == VK_LEFT ? -1 : 1) >= 0 && at + (w == VK_LEFT ? -1 : 1) < n) slider_set(focus, at + (w == VK_LEFT ? -1 : 1)); return true; }
	switch (w) {
	case VK_ESCAPE:
		if (*open_id) act("nothing"); else if (room && *focus) focus[0] = 0; else if (overlay) { overlay = 0; if (*back_to) strcpy(focus, back_to), back_to[0] = 0; } else if (setup_win) press(L"cancel");
		return true;
	case VK_TAB: *open_id ? list_focus(shift ? -1 : 1) : go_focus(0, 0, shift ? -1 : 1); return true;
	case VK_DOWN: *open_id ? list_focus(1) : go_focus(0, 1, 0); return true;
	case VK_UP: *open_id ? list_focus(-1) : go_focus(0, -1, 0); return true;
	case VK_LEFT: go_focus(-1, 0, 0); return true;
	case VK_RIGHT: go_focus(1, 0, 0); return true;
	case VK_SPACE: if (overlay == 2 && !*open_id) return true; /* a letter of the name */ /* fall through */
	case VK_RETURN: {
		char id[40];
		if (room && lobby_side && !*focus && !*open_id && !overlay) { if (w == VK_RETURN) act("saysend"); return true; }
		strcpy(id, overlay == 2 && !*focus ? "nameok" : focus);
		for (int i = 0, n = reach(k); i < n; i++) if (!strcmp(areas[k[i]].id, id)) {
			act(id);
			if (*open_id) { strcpy(back_to, id), make_items(), focus[0] = 0; for (int j = 0; j < nitems; j++) if (*items[j].id && (items[j].on || !focus[0])) strcpy(focus, items[j].id); }
			break;
		}
		return true; }
	}
	return false;
}
static bool key_down(WPARAM w, bool shift) { return (!pop && (opt_win ? options_key(w) : load_win ? load_key(w) : more_win ? more_key(w) : online_win ? online_key(w) : home_win && home_key(w))) || key(w, shift); } /* the page's own keys first */
static bool two_clicks(const char *id) { return !opt_win && !pop && !*open_id && (load_win ? load_twice(id) : more_win ? more_twice(id) : online_win && online_twice(id)); }
static void write_into(wchar_t *q, int max, WPARAM w) { const int n = (int)wcslen(q); if (w == 8 && n) q[n - 1] = 0; else if (w >= 32 && w != 127 && n < max - 1 && !(w == 32 && !n)) q[n] = (wchar_t)w, q[n + 1] = 0; }
static int take(UINT m, WPARAM w, LPARAM l)
{
	if (m == VISIT) { if (visit_tab && opt_win) visit_tab = false, opt_tab = T_LOOK, set_pane(OPT_TABS[T_LOOK].pane), dirty = true; else if (classic && home_win && !above && !pop) visit = true, visit_in = false, visit_at = GetTickCount(), classic = false, opt_tab = T_LOOK, visit_tab = dirty = true, press_menu(L"options"); return 1; }
	if (m == LATER && classic) return 1;
	if (m == LATER) return look_up(), map_waits() ? take_map() : setup_win && unlock_due() ? (void)(stopped_at = 0), press_box(-1) : home_win && ours() && !opt_win ? go_on_online() : (void)0, dirty = true, 1;
	bool mouse = m >= WM_MOUSEFIRST && m <= WM_MOUSELAST, keys = m == WM_KEYDOWN || m == WM_KEYUP || m == WM_CHAR;
	if (key_wait && (m == WM_SYSKEYDOWN || m == WM_SYSKEYUP || m == WM_SYSCHAR)) keys = true;
	if (!mouse && !keys) return 0;
	look_up();
	if (m == WM_KEYDOWN && w == VK_F8 && GetKeyState(VK_CONTROL) < 0 && !above && !key_wait && !load_win && !more_win && (setup_win || online_win || home_win)) return go_classic(!classic), 1;
	if (!ours()) return 0;
	if (opt_win && take_key(m, w)) return 1;
	if (keys && to_game(m, w)) return 0;
	if (mouse && m != WM_MOUSEWHEEL) {
		mx = ((short)LOWORD(l) - OX) / scale, my = ((short)HIWORD(l) - OY) / scale;
		char o[40] = "";
		for (int i = nareas - 1; i >= 0; i--) if (in(areas[i].r, mx, my)) { strcpy(o, areas[i].id); break; } /* the last drawn lies on top */
		if (strcmp(o, hover)) strcpy(hover, o), dirty = true;
	}
	if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK) { /* the second of two fast clicks may come as either */
		static char first[40];
		static DWORD at;
		const DWORD t = GetTickCount();
		const bool twice = t - at < GetDoubleClickTime() && !strcmp(first, hover);
		strcpy(tip_off, hover), focus[0] = back_to[0] = 0, strcpy(held, hover), strcpy(first, hover), at = twice ? 0 : t, dirty = true;
		if (twice && two_clicks(hover)) held[0] = 0;
	}
	if (!strncmp(held, "slide:", 6) && (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK || m == WM_MOUSEMOVE || m == WM_LBUTTONUP)) {
		int at;
		const int n = slider_steps(held, &at);
		for (int i = nareas - 1; i >= 0 && n > 1; i--) if (!strcmp(areas[i].id, held)) { const int to = slide_to(areas[i].r, mx, n); if (to != slide_at) slide_at = to, dirty = true; break; }
		if (m == WM_LBUTTONUP) { char id[40]; const int to = slide_at; strcpy(id, held), held[0] = 0, slide_at = -1, dirty = true; const int p_ = plays; slider_set(id, to); if (plays == p_) own_sound("tick"); }
		return 1;
	}
	if (m == WM_LBUTTONUP) { char id[40]; strcpy(id, held), held[0] = 0, dirty = true; if (!strcmp(id, hover)) act(id); }
	if (m == WM_MOUSEWHEEL) {
		const float turn = (short)HIWORD(w) / 120.f;
		const auto roll = [&](float &s, float most, float step) { s = fminf(fmaxf(s + step * turn, 0), most), dirty = true; };
		if (pop) {}
		else if (*open_id) roll(scroll_list, list_high, -3 * list_row);
		else if (opt_win) { if (opt_tab == T_KEYS && !overlay) roll(scroll_keys, keys_high, -120); }
		else if (load_win) roll(scroll_files, files_high, -120);
		else if (more_win) { if (!strcmp(hover, "inside")) roll(scroll_inside, inside_high, -81); else roll(scroll_more, more_high, -120); }
		else if (overlay) roll(scroll_maps, maps_high, -88);
		else if (setup_win) roll(scroll_chat, chat_high, 84); /* the only thing that rolls on this page */
		else if (online_win && !create_win && !filter_win) { if (chat_on && strcmp(hover, "people")) roll(scroll_chat, chat_high, 84); else if (!strcmp(hover, "people")) roll(scroll_people, people_high, -88); else roll(scroll_rooms, rooms_high, -120); }
	}
	if (m == WM_KEYDOWN && key_down(w, GetKeyState(VK_SHIFT) < 0)) dirty = true;
	if (m == WM_CHAR && !pop) {
		dirty = true;
		if (opt_win) options_char(w);
		else if (load_win) load_char(w);
		else if (more_win) {}
		else if (online_win) online_char(w);
		else if (setup_win && !*open_id && overlay == 2) { if (!*focus) write_into(set_name, N_OF(set_name), w == '[' ? '(' : w == ']' ? ')' : w); } /* as the core takes a name */
		else if (setup_win && !*open_id && !overlay && lobby_side && !(*focus && w <= 32)) focus[0] = 0, write_into(lobby_text, N_OF(lobby_text), w);
	}
	return 1;
}
extern "C" int front_message(HWND h, UINT m, WPARAM w, LPARAM l) /* 1 = ours, the game never sees it */
{
	int r = 0;
	window = h;
	if (active && !dead && (g || m == VISIT)) guarded(true, [&]() { r = take(m, w, l); });
	return r;
}
extern "C" int front_begin(int unless_set) /* the start, once: where the pictures lie, what the player has set (unless_set: the new menus or the game's own while nothing is set). 0 = another build of the game */
{
	wchar_t p[MAX_PATH];
	GetModuleFileNameW(0, ini, MAX_PATH), wcscpy(wcsrchr(ini, '\\') + 1, L"ronfix.ini");
	if (!folder[0]) {
		wcscpy(folder, ini), wcscpy(wcsrchr(folder, '\\') + 1, L"ronfix\\front\\"), swprintf(p, MAX_PATH, L"%lsback-home.jpg", folder);
		if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) wcscpy(folder, ini), wcscpy(wcsrchr(folder, '\\') + 1, L"newfront\\"); /* the test tool's place */
	}
	classic = !GetPrivateProfileIntW(L"interface", L"New", unless_set, ini), own_sounds = GetPrivateProfileIntW(L"interface", L"Sounds", 1, ini) != 0;
	if (!known_game()) return give_way("another build of the game"), 0;
	return active = dirty = true, 1;
}
extern "C" int front_open(int how, HWND h) /* the row in the game's own main menu */
{
	if (!active || dead) return 0;
	if (how == 2) return classic ? go_classic(false), 1 : 1;
	window = h, visit_due = GetTickCount() | 1;
	return 1;
}
extern "C" int front_drawn(void) { static int was; const int n = draws - was; was = draws; return n; }
#ifndef FRONT_SHIP /* what the tests ask and order */
extern "C" int front_command(const char *b, const char *base)
{
	char w[20] = "";
	int x = 0;
	sscanf(b, "%19s %i", w, &x);
	if (!strcmp(w, "front")) {
		static bool watched;
		if (!watched) watched = true, AddVectoredExceptionHandler(1, fault);
		if (!*ini) front_begin(1);
		if (x) classic = false; /* as after a click on the card; the setting stays */
		active = x, dirty = true, open_id[0] = focus[0] = back_to[0] = 0, overlay = 0;
		float t[64];
		int n = draws < 64 ? draws : 64;
		memcpy(t, last, sizeof t), qsort(t, n, sizeof *t, [](const void *a, const void *b) { return (*(float *)a > *(float *)b) - (*(float *)a < *(float *)b); });
		say("front %d; drawn %d times, %.1f ms each, half of them under %.1f ms, the longest %.1f, the card then %.1f ms", x, draws, draws ? draw_ms / draws : 0, n ? t[n / 2] : 0, n ? t[n - 1] : 0, draws ? wait_ms / draws : 0);
	} else if (!strcmp(w, "wheel")) PostMessageW(window, WM_MOUSEWHEEL, (WPARAM)((unsigned)(x * 120) << 16), 0); /* the test host has no wheel of its own */
	else if (!strcmp(w, "state")) say("state: pages %X %X %X %X %X %X, above %d, pop %d, classic %d, dead %d, active %d; W %d H %d, g %d, tex %d, mytex %d, page %d, areas %d, waits %d", (unsigned)setup_win, (unsigned)online_win, (unsigned)create_win, (unsigned)home_win, (unsigned)filter_win, (unsigned)opt_win, above, pop != 0, classic, dead, active, W, H, g != 0, tex != 0, mytex != 0, page != 0, nareas, menu_waits);
	else if (!strcmp(w, "sounds")) { char q[400]; int n = sprintf(q, "sounds: %d new, %s, played %d:", nswaps, sounds_are ? "on" : "off", plays); for (int i = plays > 24 ? plays - 24 : 0; i < plays; i++) n += sprintf(q + n, " %X", played[i & 63]); say("%s", q); }
	else if (!strcmp(w, "cards")) { /* for the offline test: the card of every control that is on the page */
		char q[MAX_PATH];
		static Tip t;
		sprintf(q, "%s.cards", base);
		if (FILE *f = fopen(q, "w")) {
			fprintf(f, "box|%d|%d|%d|%d|%d\n", (int)tip_box.left, (int)tip_box.top, (int)tip_box.right, (int)tip_box.bottom, (int)STAGE);
			for (int i = 0; i < nshown; i++) if (needs_card(shown[i].id) && !behind(shown[i].id)) {
				static char u[6000];
				static wchar_t all[2400];
				const bool ok = tip_of(shown[i].id, t);
				for (wchar_t *p = t.text; *p; p++) if (*p == 10) *p = '/';
				swprintf(all, 2400, L"%ls|%ls|%ls", t.head, t.text, t.note), WideCharToMultiByte(CP_UTF8, 0, all, -1, u, 6000, 0, 0), fprintf(f, "%s|%s|%s\n", shown[i].id, ok ? "ok" : "NONE", u);
			}
			fclose(f);
		}
	}
	else if (!strcmp(w, "trip")) tripped = dirty = true; /* the next picture fails, for the test */
	else if (!strcmp(w, "look")) look_next = x, dirty = true;
	else if (!strcmp(w, "card")) card = x, W = 0, dirty = true;
	else if (!strcmp(w, "again")) dirty = true; /* one more drawing, for the measurement */
	else if (!strcmp(w, "focus")) { char p[MAX_PATH + 10]; sprintf(p, "%s.focus", base); if (FILE *o = fopen(p, "w")) fputs(focus, o), fclose(o); }
	else if (!strcmp(w, "words")) {
		char p[MAX_PATH + 10], q[MAX_PATH + 10], u[600];
		sprintf(p, "%s.words~", base), sprintf(q, "%s.words", base);
		if (FILE *o = fopen(p, "wb")) {
			for (int i = 0; i < ntold && on_top; i++) { for (wchar_t *c = told[i].t; *c; c++) if (*c == 10 || *c == 13) *c = '|'; WideCharToMultiByte(CP_UTF8, 0, told[i].t, -1, u, sizeof u, 0, 0), fprintf(o, "%d %d %s\n", (int)(told[i].x * scale + OX), (int)(told[i].y * scale + OY), u); }
			fclose(o), MoveFileExA(p, q, MOVEFILE_REPLACE_EXISTING);
		}
	}
	else if (!strcmp(w, "areas")) {
		char p[MAX_PATH + 10], q[MAX_PATH + 10]; /* whole or not at all */
		sprintf(p, "%s.areas~", base), sprintf(q, "%s.areas", base);
		float dx = OX, dy = OY;
		if (FILE *o = fopen(p, "w")) {
			for (int i = 0; i < nshown && on_top; i++ /* while a window of the game's lies over the page nothing of it can be clicked */) { const Rect &r = shown[i].r; if (r.right > r.left) fprintf(o, "%s %d %d %d %d\n", shown[i].id, (int)(r.left * scale + dx), (int)(r.top * scale + dy), (int)(r.right * scale + dx), (int)(r.bottom * scale + dy)); }
			fclose(o), MoveFileExA(p, q, MOVEFILE_REPLACE_EXISTING);
		}
	} else return 0;
	return 1;
}
#endif
