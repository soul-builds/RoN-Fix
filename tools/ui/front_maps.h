/* All maps as pictures, and the Map Pool with its ticks: a page of its own over the match page. Prototype: maps() in tools/ui/menus/pages.js. Part of newfront.cpp.
 * A click takes a map at once, as in the game's list; the button only leads back. Only what the game's own list offers is here. */
static bool pool_view; /* the page shows the Map Pool's ticks */
static int npool_maps() { int n = 0; for (int i = 0; i < npool; i++) n += pool_rows[i].text[0] == '['; return n; }
static int kind_of(const Map &m) { return m.kind == 2 ? 2 : m.iron ? 0 : 1; } /* IRoN's own, the game's, drawn by chance */
static bool fits(const Map &m)
{
	if (pool_view) return pooled(m) != 0;
	return map_now(m.value) >= 0 && kind_of(m) == map_kind;
}
static void maps_open() { overlay = 1, pool_view = map_now() == 63, scroll_maps = 0, strcpy(back_to, "maps"), focus[0] = 0; const Map *m = map_of(map_now()); map_kind = m ? kind_of(*m) : 0; }
static void maps_page()
{
	static const wchar_t *const TABS[] = {L"IRoN's own", L"The game's", L"Random"};
	wchar_t b[120], sz[80];
	char id[40];
	ground(room ? L"consummation" : L"savage"), ground_draw(), title(L"Choose a map", "mapsok");
	read_pool(), pool_view = pool_view && npool;
	const int v = map_now();
	float x = head(A0, B1, TOP, L"Maps") + 12;
	for (int i = 0; i < 4; i++) {
		if (i == 3 && !npool) break;
		const wchar_t *s = i < 3 ? TABS[i] : SET_NAME;
		const bool on = i < 3 ? !pool_view && map_kind == i : pool_view;
		const float w = width(s, BOLD);
		const Rect r = box(x - 12, TOP - 18, w + 24, 34);
		if (i < 3) sprintf(id, "kind:%d", i); else strcpy(id, "pool");
		on ? chosen_at(r.left, r.top, w + 24, 34) : (void)0, touch(id, r), T(s, x, TOP + 1, K->ink, on ? BOLD : REG), x += w + 28;
	}
	int n = 0;
	for (const Map &m : EVERY) n += fits(m);
	const float full = B1 - A0, top = TOP + 40, end = FOOT;
	const int per = !pool_view && n <= 25 ? 5 : full / 7 < 140 ? 6 : 7 /* on a narrow screen seven names would be cut */, rows = (n + per - 1) / per;
	const float cw = full / per, iw = fminf(per > 5 ? 156 : 184, cw - 20), rh = per > 5 ? 126 : 146;
	maps_high = fmaxf(0, rows * rh - (end - top)), scroll_maps = fminf(scroll_maps, maps_high);
	const int first = nareas;
	const Map *aim = 0;
	g->PushAxisAlignedClip({A0 - 4, top, B1 + 4, end}, D2D1_ANTIALIAS_MODE_ALIASED);
	int k = 0;
	for (const Map &m : EVERY) {
		if (!fits(m)) continue;
		const float X = A0 + cw * (k % per), Y = top + rh * (k / per) - scroll_maps;
		const bool on = pool_view ? ticked(m) : m.value == v;
		k++, sprintf(id, pool_view ? "tick:%d" : "map:%d", m.value);
		if (over(id)) aim = &m;
		if (Y > end || Y + rh < top) continue;
		const Rect r = box(X + 2, Y, cw - 4, rh - 6);
		if (on) { if (K == &SLATE) fill(r, K->sel), flat(r.left, r.bottom - 3, r.right - r.left, 3, K->acc); else fill(r, K->sel, 4); } /* a picture: the edge lies under its name */
		touch(id, r), map_at(m.pic, X + (cw - iw) / 2, Y + 5, iw, true);
		const float wide_ = width(m.name, on ? BOLD : REG);
		TC(cut(m.name, cw - 8, on ? BOLD : REG, 15), X, Y + rh - 20, cw, K->ink, on ? BOLD : REG, wide_ > cw - 8 ? 15.f : 18.f);
		if (pool_view) tick_at(X + 8, Y + 16, on);
	}
	g->PopAxisAlignedClip();
	for (int i = first; i < nareas; i++) { Rect &r = areas[i].r; if (r.top < top) r.top = top; if (r.bottom > end) r.bottom = end; }
	if (maps_high > 0) bar_at(B1 + 8, top, end, scroll_maps, maps_high + end - top);
	if (!n) T(L"The game offers none of these here.", A0, top + 30, K->dim);
	/* the right column: the map the mouse is on, else the chosen one */
	const Map *m = aim ? aim : map_of(v);
	const float w = C1 - C0, pw = fminf(392, w - 8), ph = pw * .53f;
	row_text(50, sz, 80);
	const float sw = fminf(w * .6f, width(sz) + 30);
	head(C0, C1, TOP, pool_view && !aim ? SET_NAME : L"Map");
	if (usable(combo(50))) field("list:50", sz, C1 - sw, TOP, sw); else TR(sz, C1, TOP, K->ink);
	if (pool_view && !aim) {
		const int t = ticks();
		swprintf(b, 120, t == 1 ? L"One map is ticked" : L"%d maps are ticked", t), T(b, C0, ROW(0), K->ink, BOLD);
		TB(t ? L"For each match the game draws one of them." : L"With no tick the game draws one of its own maps.", C0, ROW(1) - 14, w, t ? K->dim : K->bad);
		const float a = link("every", L"Tick all", C0, ROW(3), t < n);
		link("none", L"None", C0 + a + 34, ROW(3), t > 0);
	} else {
		map_at(m ? m->pic : 0, (C0 + C1 - pw) / 2, 276 - ph / 2, pw);
		T(cut(m ? m->name : v == 63 ? SET_NAME : L"Another map", w, BOLD, 24), C0, ROW(6) - 6, K->head, BOLD, 24);
		char key[20];
		const wchar_t *t = m ? m->text : v == 63 ? L"One of the maps in your set, until you choose a map here." : L"";
		if (m && !m->iron && m->value >= 0 && m->value < 23) { sprintf(key, "MAPSTYLE%d", m->value); if (*set_help(key)) t = set_help(key); }
		const float y = TB(t, C0, ROW(7) - 8, w, K->dim);
		if (m && m->iron) TB(L"One of IRoN's own maps: it is played when everybody in the room has IRoN.", C0, y + 8, w, K->dim);
	}
	const bool use = pool_view && v != 63;
	main_button(use ? "usepool" : "mapsok", use ? L"Use this set" : pool_view ? L"Done" : L"Take this map", box(C1 - fminf(w, 320), FOOT - 64, fminf(w, 320), 64));
	sheet(A0, B1, fminf(FOOT, fmaxf(top + rh * rows + 12, ROW(11) + 28))), sheet(C0, C1, FOOT);
}
