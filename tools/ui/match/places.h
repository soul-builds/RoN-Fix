/* Look 2: the same windows of the game in other places. A window that is moved takes everything in it along, clicks too (reverse/ui-redesign.md 5m):
 * the orders into the middle, the small map to their left, the selection with its queue to their right; left and right of them the land goes down to the
 * screen's edge. The bar itself is not drawn, each block gets a plate of its own at the moment the bar's first piece comes, so behind everything else.
 * Every change is remembered with what was there before and taken back when the look changes. */
#define MAIN ((unsigned char *)U32(0xE37B9C))
typedef struct { short l, r, t, b; } SR;
static SR *rect(unsigned char *w) { return (SR *)(w + 0x126); }
static int same_rect(const SR *a, const SR *b) { return !memcmp(a, b, sizeof *a); }
static void move_to(unsigned char *w, int x, int y) { THIS(0xA54080, int, int, int)(w, 0, x, y); }
/* the children of a window: PtrArray (+4 count, +0x10 the pointers), class_ids by name */
static int kids(unsigned char *w, unsigned char ***list) { int n = *(int *)(w + 0x9C + 4); *list = *(unsigned char ***)(w + 0x9C + 0x10); return n < 0 || n > 400 || !*list ? 0 : n; }
static unsigned char *kid(unsigned char *w, const wchar_t *name)
{
	unsigned char **k;
	wchar_t n[40];
	for (int i = kids(w, &k) - 1; i >= 0; i--) if (k[i] && text_of(k[i] + 0x10, n, 40) && !lstrcmpW(n, name)) return k[i];
	return 0;
}
enum { BASE, ORDERS, SMALLMAP, CHOSEN, DISPLAY, OPTIONS, PING, DIPLO, CHAT, STATS, GOODS, PARTS };
static struct { const wchar_t *name; unsigned char *w; SR was, now; int moved; } part[PARTS] = {{L"ifacemainbase"}, {L"left_window"}, {L"mid_window"}, {L"right_window"}, {L"display"}, {L"advanced_options"}, {L"ping"}, {L"diplo"}, {L"chat"}, {L"stats"}, {L""}};
static SR block[2]; /* on the screen: the block at the bottom; the goods at the top */
static int placed;  /* the windows stand where look 2 wants them */
static unsigned char *goods_window(void) /* IFaceResources, beside the bar in the console: its first child is the market's catch at 3,3 */
{
	unsigned char **k, *up = *(unsigned char **)(MAIN + 0x74), **q;
	for (int i = up ? kids(up, &k) - 1 : -1; i >= 0; i--)
		if (k[i] && k[i] != MAIN && (*(unsigned *)k[i] == (unsigned)(UINT_PTR)AT(0xB33540) || *(unsigned *)k[i] == (unsigned)(UINT_PTR)AT(0xB34164) || *(unsigned *)k[i] == (unsigned)(UINT_PTR)AT(0xB3AB34)) && kids(k[i], &q) > 10) return k[i];
	return 0;
}
static int alive(int i) { return part[i].w && !IsBadReadPtr(part[i].w, 0x154); }
static struct { SR was[2]; int known; } drawn_at; /* IFaceMainBase::mid_window_rect, right_window_rect: where it draws those two */
static void places_back(void)
{
	for (int i = PARTS - 1; i >= 0; i--) {
		if (part[i].moved && alive(i) && same_rect(rect(part[i].w), &part[i].now)) {
			if (i == CHOSEN) rect(part[i].w)->r = rect(part[i].w)->l + part[i].was.r - part[i].was.l;
			move_to(part[i].w, part[i].was.l, part[i].was.t);
		}
		part[i].moved = 0;
	}
	if (drawn_at.known && MAIN && !IsBadReadPtr(MAIN, 0x19C4)) memcpy(MAIN + 0x11D0, drawn_at.was, sizeof drawn_at.was);
	drawn_at.known = placed = 0;
}
static void put_part(int i, int x, int y, int w) /* x, y in its parent; w: another width, or 0 */
{
	move_to(part[i].w, x, y);
	if (w) rect(part[i].w)->r = (short)(rect(part[i].w)->l + w);
	part[i].now = *rect(part[i].w), part[i].moved = 1;
}
/* the selection needs its whole width only for several units or for what is inside a building; else the land may be seen there */
static int wide(unsigned char *w)
{
	unsigned char *one = kid(w, L"main"), *in = kid(w, L"garrison"), **k;
	if (one && (((unsigned *)one)[2] & 1)) {
		for (int i = in && (((unsigned *)in)[2] & 1) ? kids(in, &k) - 1 : -1; i >= 0; i--) if (k[i] && (((unsigned *)k[i])[2] & 1)) return 1;
		return 0;
	}
	for (int i = kids(w, &k) - 1; i >= 0; i--) if (k[i] && k[i] != in && k[i] != one && (((unsigned *)k[i])[2] & 1)) return 1;
	return 0;
}
static int end_of(void) /* where the selection ends that is to be seen, in the bar's window; the handle at its end (the game's button "display") and the plate go with it */
{
	const SR *c = &part[CHOSEN].now;
	return c->l + (wide(part[CHOSEN].w) ? c->r - c->l : 297);
}
static void places_set(void)
{
	unsigned char *m = MAIN, *w[PARTS] = {m, m + 0x48C, m + 0x8F8, m + 0xD64};
	wchar_t n[40];
	int again = 0;
	for (int i = DISPLAY; i <= STATS; i++) w[i] = kid(m, part[i].name);
	w[GOODS] = goods_window();
	for (int i = 0; i < PARTS; i++) if (!w[i]) { say("look 2: no %ls here: today's places", i == GOODS ? L"IFaceResources" : part[i].name), places_back(), look = 1; return; }
	for (int i = 0; i < PARTS; i++) again |= !part[i].moved || part[i].w != w[i] || !same_rect(rect(w[i]), &part[i].now);
	if (!again) {
		int e = end_of();
		if (part[DISPLAY].now.l != e + 1) put_part(DISPLAY, e + 1, part[DISPLAY].now.t, 0);
		block[0].r = (short)(part[BASE].now.l + e + 14);
		return;
	}
	for (int i = 0; i < PARTS; i++) { /* the game has laid out some of them anew (another selection, another size of the picture): its places are the ones to go back to */
		if (i < GOODS && (!text_of(w[i] + 0x10, n, 40) || lstrcmpW(n, part[i].name))) { say("look 2: %ls is not where it should be: today's places", part[i].name), places_back(), look = 1; return; }
		if (!part[i].moved || part[i].w != w[i] || !same_rect(rect(w[i]), &part[i].now)) part[i].w = w[i], part[i].was = *rect(w[i]), part[i].moved = 0;
	}
	static int told;
	int all = part[BASE].was.r - part[BASE].was.l, top = part[BASE].was.t, ow = part[ORDERS].was.r - part[ORDERS].was.l, sw = part[SMALLMAP].was.r - part[SMALLMAP].was.l, ox = (all - ow) / 2, bx = ox - 4, cx = ox + ow + 6 - bx;
	int cw = all - 10 - (bx + cx); /* the selection: to the screen's edge at most */
	if (cw > 640) cw = 640;
	put_part(BASE, bx, top, 0);
	put_part(ORDERS, 4, part[ORDERS].was.t, 0), put_part(SMALLMAP, -sw, part[SMALLMAP].was.t, 0), put_part(CHOSEN, cx, part[CHOSEN].was.t, cw);
	if (!drawn_at.known) memcpy(drawn_at.was, m + 0x11D0, sizeof drawn_at.was), drawn_at.known = 1;
	memcpy(m + 0x11D0, rect(part[SMALLMAP].w), sizeof(SR)), memcpy(m + 0x11D8, rect(part[CHOSEN].w), sizeof(SR));
	int x = 240;
	for (int i = OPTIONS; i <= STATS; i++) put_part(i, x, part[i].was.t, 0), x += part[i].was.r - part[i].was.l + 3;
	put_part(DISPLAY, end_of() + 1, part[DISPLAY].was.t, 0);
	int gx = all / 2 - 195 - 4 - 316; /* the goods: to the left of the nation and its age, 390 wide */
	put_part(GOODS, gx > 0 ? gx : 0, part[GOODS].was.t, 0);
	block[0] = (SR){(short)(bx - sw - 4), (short)(bx + end_of() + 14), (short)(top + 4), (short)(part[BASE].was.b + 12)};
	if (told++ < 4) say("look 2: the block %d..%d, commands at %d, selection %d wide", block[0].l, block[0].r, ox, cw);
	placed = 1;
}
/* the pieces of the bar itself: not drawn in look 2; when its first one comes, the block's plate is, so everything else lies on it. ox, oy: where the drawing window begins */
static void add_raw(void *self, float x, float y, const Tex *t, float w, float h, unsigned c, int type);
static int less(int a, int b) { return a < b ? a : b; }
static void lay(void *self, const Tex *t, int k, int x, int y, int u, int v, int w, int h) /* w x h of the frame's sheet from u,v, in its own size */
{
	Tex q = {t->id, (short)(2 * u), (short)(2 * (u + w)), (short)(2 * v), (short)(2 * (v + h)), k};
	if (w > 0 && h > 0) add_raw(self, (float)x, (float)y, &q, (float)w, (float)h, 0xFFFFFFFF, 1);
}
static void plate_draw(void *self, const Tex *t, int k, const SR *r, int ox, int oy) /* nine pieces of 48 x 48 at 320,172 of the frame's sheet, 16 wide corners, 8 of it shadow */
{
	int X[4] = {r->l - 8, r->l + 8, r->r - 8, r->r + 8}, Y[4] = {r->t - 8, r->t + 8, r->b - 8, r->b + 8};
	for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
		Tex q = {t->id, (short)(2 * (320 + 16 * i)), (short)(2 * (336 + 16 * i)), (short)(2 * (172 + 16 * j)), (short)(2 * (188 + 16 * j)), k};
		if (X[i + 1] > X[i] && Y[j + 1] > Y[j]) add_raw(self, (float)(X[i] - ox), (float)(Y[j] - oy), &q, (float)(X[i + 1] - X[i]), (float)(Y[j + 1] - Y[j]), 0xFFFFFFFF, 1);
	}
	/* the wood on it, in tiles of 160 x 141 (at 0,371 of the sheet), and the moulding along its upper edge (122 x 5 at 390,135) */
	for (int y = r->t + 3; y < r->b - 2; y += 141) for (int x = r->l + 2; x < r->r - 2; x += 160) lay(self, t, k, x - ox, y - oy, 0, 371, less(160, r->r - 2 - x), less(141, r->b - 2 - y));
	for (int x = r->l + 3; x < r->r - 3; x += 120) lay(self, t, k, x - ox, r->t - 1 - oy, 390, 135, less(120, r->r - 3 - x), 9);
}
static int bar_piece(void *self, const Tex *t, int mine, float x) /* 1 = not to be drawn */
{
	if (!placed || !is_frame(sheet[map[t->k].mine].name)) return 0;
	int ox = ((int *)self)[0x465], oy = ((int *)self)[0x466];
	const SR *b = &part[BASE].now;
	if (ox == b->l && oy == b->t) {
		if (t->l == 390 && t->t == 131) { if (x == 0 && !glassy) plate_draw(self, t, mine, &block[0], ox, oy); return 1; }
		return !(t->l == 261 && t->t == 108) && oy + 0 == b->t && t->l != 279 && t->l != 385 && t->l != 407;
	}
	return t->l == 0 && t->t == 371 && oy > b->t;
}
/* does the bar take this click? In look 2 only its parts do, as in the game's own small form */
static void *bar_old;
static int __fastcall bar_new(void *w, int edx, int x, int y) { (void)edx; return look == 2 && placed && w == MAIN ? 0 : ((int(__fastcall *)(void *, int, int, int))bar_old)(w, 0, x, y); }
/* the explanations stand at the lower left today, 800 away from the commands they explain: in look 2 straight above the block */
static void *help_old;
static void __fastcall help_new(SR *r) /* the rectangle comes in ecx */
{
	((void(__fastcall *)(SR *))help_old)(r);
	if (look == 2 && placed && r && r->l < 40 && r->b > part[BASE].now.t - 60 && r->t > 200) {
		int h = r->b - r->t, n = r->r - r->l, x = part[BASE].now.l + part[ORDERS].now.l;
		if (x + n > part[BASE].was.r - 6) x = part[BASE].was.r - 6 - n;
		if (x > 0) r->l = (short)x, r->r = (short)(x + n), r->b = (short)(part[BASE].now.t - 6), r->t = (short)(r->b - h);
	}
}
/* the land moves when the mouse is at the left or right edge, but not beside the bar (from 40 above it): in look 2 there is no bar at the edges */
static void load_one(void), size_now(void);
static void *edge_old;
static void __cdecl edge_new(void)
{
	load_one();
	int on = look == 2 && placed && MAIN;
	if (on) rect(MAIN)->t += 20000;
	((void(__cdecl *)(void))edge_old)();
	if (on) rect(MAIN)->t -= 20000;
	size_now();
}
/* the small map lies left of the bar's own window now, and the game looks for the mouse only inside a window: there it goes on with the small map itself. The handle at the block's end
 * lies on the selection's window, which is wider than what is to be seen of it: the handle goes first, and beyond the plate there is land, not the bar */
static void *under_old;
static void *__cdecl under_new(unsigned char *w, int *x, int *y)
{
	if (look == 2 && placed && w == MAIN && part[SMALLMAP].w && THIS(0xA54740, int)(w, 0)) {
		const SR *m = rect(part[SMALLMAP].w), *b = rect(w);
		int X = *x - b->l, Y = *y - b->t;
		const SR *d = rect(part[DISPLAY].w), *c = rect(part[CHOSEN].w);
		if (X >= d->l && X < d->r && Y >= d->t && Y < d->b) {
			void *r = ((void *(__cdecl *)(unsigned char *, int *, int *))under_old)(part[DISPLAY].w, &X, &Y);
			if (r) return *x = X, *y = Y, r;
		}
		if (*x > block[0].r && X <= c->r && Y >= c->t && Y <= c->b) return 0;
		if (X < 0 && X >= m->l && X <= m->r && Y >= m->t && Y <= m->b) {
			void *r = ((void *(__cdecl *)(unsigned char *, int *, int *))under_old)(part[SMALLMAP].w, &X, &Y);
			if (r) return *x = X, *y = Y, r;
		}
	}
	return ((void *(__cdecl *)(unsigned char *, int *, int *))under_old)(w, x, y);
}
/* a long chat ends at the bar's upper edge, today behind the bar: in look 2 there is land beside it, so the lines below that edge are left out (MessageWin::on_redraw, its call of Buffer::wrap) */
static void *wrap_old;
static int notes_on(void), chat_line(unsigned char *b, Str *a, void *c, int x, int y, int wide); /* notes.h */
static void box_seen(const SR *r);
static int __fastcall wrap_new(unsigned char *buf, int edx, void *a, void *b, int x, int y, int wide_)
{
	(void)edx;
	if (look == 2 && placed && __builtin_return_address(0) == AT(0x7EAECD) && y + rect(buf - 0x154)->t + 18 > part[BASE].now.t) return y;
	if (__builtin_return_address(0) == AT(0x7EAECD) && notes_on()) return chat_line(buf, a, b, x, y, wide_);
	return ((int(__fastcall *)(void *, int, void *, void *, int, int, int))wrap_old)(buf, 0, a, b, x, y, wide_);
}
/* the explanation of what is under the mouse stands at the screen's lower left (Scene::render_mouseover_text); in look 2 above the block, beside the messages. The caller reads
 * the rectangle again for its text, so moving it here moves both */
static void *scroll_old;
static int __fastcall scroll_new(void *self, int edx, SR *r, int a, int b, void *c)
{
	(void)edx;
	if (look == 2 && placed && __builtin_return_address(0) == AT(0x8BDF86)) {
		int d = block[0].l - r->l, most = part[BASE].was.r - 10 - r->r;
		if (d > most) d = most;
		if (d > 0) r->l = (short)(r->l + d), r->r = (short)(r->r + d);
	}
	if (r) box_seen(r);
	return ((int(__fastcall *)(void *, int, SR *, int, int, void *))scroll_old)(self, 0, r, a, b, c);
}
/* the small map's marks of buildings and goods lie in a buffer with the map's place in them, made anew only when the scene's flag 22E says so (set at every other selection, SelectGroup::add,
 * and here by the function itself; read nowhere else, cleared after every picture by Scene::post_update_screen): so also when the map stands elsewhere than in the last picture */
static void *marks_old;
static void ground_now(unsigned char *map); /* ground.h */
static void __fastcall marks_new(void *map)
{
	static int X, Y;
	int x = 0, y = 0;
	unsigned char *scene = *(unsigned char **)AT(0xC0620C);
	THIS(0xA541C0, void, int *, int *)(map, 0, &x, &y);
	if (scene && (x != X || y != Y)) X = x, Y = y, scene[0x22E] = 1;
	((void(__fastcall *)(void *))marks_old)(map);
	ground_now(map);
}
#define PLACES_HOOKS {0x8CC700, 5, marks_new, &marks_old, "WorldMap::render_blips", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}}, \
	{0x51CDB0, 6, scroll_new, &scroll_old, "IFaceRenderManager::draw_scroll", 6, {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C}}, \
	{0xA4F1E0, 6, under_new, &under_old, "get_mouse_window_recurse", 6, {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10}}, \
	{0x50FCC0, 5, wrap_new, &wrap_old, "Buffer::wrap", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}}, \
	{0x811010, 8, bar_new, &bar_old, "IFaceMainBase::check_mouse_accept", 8, {0x33, 0xC0, 0x38, 0x81, 0x70, 0x04, 0x00, 0x00}}, \
	{0x8440F0, 6, edge_new, &edge_old, "Camera::check_scroll", 6, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8}}, \
	{0x7B9250, 6, help_new, &help_old, "HelpBox::adjust_rect", 6, {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0C}},
static void switch_now(void) /* once for every picture, on the game's thread, after everything is drawn */
{
	if (look == 2 && !broken && warm && in_match()) places_set();
	else if (placed) places_back();
}
static void places_command(const char *w, const char *b) { (void)w, (void)b; }
