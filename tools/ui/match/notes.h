/* The messages of a match, in the new looks only. Drawn differently, nothing else: what the game stores, sends, records and plays stays as it is (its message list is part of a saved game).
 *
 *   chat            its place; names in a lighter player's colour, "to whom" dim, the words bold and larger, what is over and done small and grey, a soft shade behind instead of a box
 *   danger          (attacks, a capital lost, a nuclear launch) from the chat to the first line under the age bar; in the history (Page Up) they stand as always
 *   announcements   from the middle of the screen to the next line, with their picture (AnimNotice)
 *   refusals        "too many people": the third line, at the place where the game has them
 *   floating words  over a building: they stay there, on a soft shade
 *   pause, explanations, the lessons' instructions: unchanged */
#include "notes_text.h"
#define GAME_T (*(int *)((char *)U32(0xC061E8) + 0x844))
#define LAYER (*(int *)((char *)U32(0xE335A0) + 0x164))
#define SCREEN_W (*(int *)((char *)U32(0xE335A0) + 0x360))
static void __attribute__((naked)) add_raw(void *self, float x, float y, const Tex *t, float w, float h, unsigned c, int type);
static void __cdecl add_new(void *self, float x, float y, const Tex *t, float w, float h, unsigned c, int type); /* a picture: through our own hook, so it comes from the new sheet */
static struct { int off, in, box, chat, x, y0, y1, w, dim, hidden, danger, event, answer, shade, floats, said; } msg;

/* ---- letters: the game's list has no size of its own for us, so these are made beside it (fonts_make) */
enum { F_SMALL, F_CHAT, F_DIM, F_ROW, F_ROWB, F_ANSB, OWN_FONTS };
static const struct { const wchar_t *file; int size; } own_is[OWN_FONTS] = {{L"georgia.ttf", 12}, {L"georgiab.ttf", 14}, {L"georgia.ttf", 14}, {L"georgia.ttf", 17}, {L"georgiab.ttf", 17}, {L"georgiab.ttf", 14}};
static void *own[OWN_FONTS];
static void own_fonts(void *g, unsigned char *all, int n)
{
	for (int k = 0; k < OWN_FONTS && font_n < FONTS; k++) {
		static wchar_t path[OWN_FONTS][MAX_PATH + 40];
		int style = -1;
		wchar_t f[MAX_PATH], w[MAX_PATH];
		for (int i = 0; i < n && style < 0; i++) if (text_of(all + 0x34 * i, f, MAX_PATH) && !_wcsicmp(leaf(f), own_is[k].file)) style = *(int *)(all + 0x34 * i + 0x30);
		MultiByteToWideChar(CP_ACP, 0, dir, -1, w, MAX_PATH), wsprintfW(path[k], L"%s%s", w, own_is[k].file);
		if (style < 0 || GetFileAttributesW(path[k]) == INVALID_FILE_ATTRIBUTES) { say("messages: no letters %ls", own_is[k].file); continue; }
		void **h = &own[k];
		Str sf, sn;
		*h = 0, str_w(&sf, path[k]), str_w(&sn, L"IRoN Libertine");
		void *o = ((void *(__fastcall *)(void *, int, void *))(*(void ***)g)[0x90 / 4])(g, 0, h);
		int bad = !o || ((int(__fastcall *)(void *, int, Str *, Str *, int, int, int))(*(void ***)o)[3])(o, 0, &sf, &sn, own_is[k].size, own_is[k].size, style);
		str_free(&sf), str_free(&sn);
		*h = 0;
		if (bad) { say("messages: letters %ls %d not made", own_is[k].file, own_is[k].size); continue; }
		font[font_n].handle = h, font[font_n].old = 0, font[font_n++].mine = o;
	}
}
static int font_h(void *f, int at) { return f ? ((int(__fastcall *)(void *))(*(void ***)f)[at / 4])(f) : 0; } /* 0x20 the letters' height, 0x24 a line's */
static int notes_on(void)
{
	if (msg.off || !look || broken || !warm || only == 2 || !in_match()) return 0;
	for (int k = 0; k < OWN_FONTS; k++) if (!own[k]) return 0;
	return 1;
}

/* ---- text: class Buffer has five kinds of letters side by side: fonts at 7C, colours at 90, their shadows at CC, two switches at 108 and 10D */
static void slot(unsigned char *b, int k, int f, unsigned c)
{
	if (f >= 0) *(void ***)(b + 0x7C + 4 * k) = &own[f];
	memcpy(b + 0x90 + 12 * k, AT(0xC8D26C), 12), *(unsigned *)(b + 0x90 + 12 * k) = c; /* Color WHITE and BLACK: only their first number is ours */
	memcpy(b + 0xCC + 12 * k, AT(0xC8D260), 12), *(unsigned *)(b + 0xCC + 12 * k) = c & 0xFF000000;
	b[0x108 + k] = b[0x10D + k] = 1;
}
static int width_of(unsigned char *b, const wchar_t *t)
{
	Str s;
	int w = ((int(__fastcall *)(void *, int, Str *, int))AT(0x50EF70))(b, 0, str_w(&s, t), (int)wcslen(t));
	return str_free(&s), w;
}
static int height_of(unsigned char *b, const wchar_t *t, int w)
{
	Str s;
	int h = ((int(__fastcall *)(void *, int, Str *, void *, int, void *))AT(0x50E940))(b, 0, str_w(&s, t), AT(0xEB437C), w, 0);
	return str_free(&s), h;
}
static void write_at(unsigned char *b, const wchar_t *t, int x, int y, int wide) /* wide: in lines of this width, each in the middle (Buffer::wrap_cent) */
{
	Str s;
	if (wide) { ((int(__fastcall *)(void *, int, Str *, void *, int, int, int))AT(0x50FE70))(b, 0, str_w(&s, t), AT(0xEB437C), x, y, wide), str_free(&s); return; }
	((int(__fastcall *)(void *, int, Str *, int, int, int))AT(0x50F680))(b, 0, str_w(&s, t), x, y, (int)wcslen(t)), str_free(&s);
}

/* ---- grounds */
static void plate(int x, int y, int w, int h, unsigned c) { if (w > 0 && h > 0 && c >> 24) add_raw(AT(0xEBD1C0), (float)x, (float)y, 0, (float)w, (float)h, c, 1); }
static void shade(int x, int y, int w, int h, int dark, int soft) /* no edge anywhere: seven plates, each a little smaller */
{
	for (int i = 0, left = dark; i < 7; i++) {
		int a = left / (7 - i), dx = soft * (6 - i) / 6, dy = dx * 2 / 3;
		left -= a, plate(x - dx, y - dy, w + 2 * dx, h + 2 * dy, (unsigned)a << 24);
	}
}
static void board(int x, int y, int w, int h, unsigned c, unsigned edge) /* corners softly eased by two dots */
{
	plate(x + 2, y, w - 4, 1, edge), plate(x + 2, y + h - 1, w - 4, 1, edge), plate(x, y + 2, 1, h - 4, edge), plate(x + w - 1, y + 2, 1, h - 4, edge);
	plate(x + 1, y + 1, 1, 1, edge), plate(x + w - 2, y + 1, 1, 1, edge), plate(x + 1, y + h - 2, 1, 1, edge), plate(x + w - 2, y + h - 2, 1, 1, edge);
	plate(x + 2, y + 1, w - 4, 1, c), plate(x + 1, y + 2, w - 2, h - 4, c), plate(x + 2, y + h - 2, w - 4, 1, c);
}

/* ---- danger: the game's own patterns, so it works in every language */
static const struct { int text, top; } danger_is[] = {{2690, 1}, {2688, 1}, {2685, 1}, {2687, 1}, {2683, 279}, {2684, 279}, {2686, 1}, {2689, 1}, {2682, 1}, {2308, 279}, {2309, 279}, {113, 212}, {114, 212}}; /* number of the text, sign on the sheet of alerts */
static const wchar_t *pattern(int i, wchar_t *o) { unsigned all = U32(0xC8CD00); return all && text_of((void *)(all + 20 * i), o, NOTE_N) ? o : (o[0] = 0, o); }
static int alerts(void) /* the number of the sheet of alerts */
{
	static int k;
	wchar_t f[MAX_PATH];
	if (k && id_of(k, f) && !_wcsnicmp(leaf(f), L"iface_alerts", 12)) return k;
	for (k = 1; k < 256; k++) if (id_of(k, f) && !_wcsnicmp(leaf(f), L"iface_alerts", 12)) return k;
	return k = 0;
}
static void danger_now(unsigned char *w) /* the newest messages of the window's list (a ring; 484 the last one, 480 how many) */
{
	static int last;
	static void *newest;
	static int newest_born;
	unsigned char *fresh[64];
	int t = GAME_T, n = *(int *)(w + 0x480), c = 0;
	if (t < last || t > last + 1500) note_clear(); /* another match, a jump in a recording */
	last = t;
	for (unsigned char *at = *(unsigned char **)(w + 0x484); at && n-- > 0 && c < 64; at = *(unsigned char **)at) { /* back to the one we saw last; none older than two seconds */
		unsigned char *e = *(unsigned char **)(at + 8);
		if (!e || t - *(int *)(e + 0x18) > 30 || t < *(int *)(e + 0x18) || (e == newest && *(int *)(e + 0x18) == newest_born)) break;
		fresh[c++] = e;
	}
	if (c) newest = fresh[0], newest_born = *(int *)(fresh[0] + 0x18);
	while (c-- > 0) { /* in the order they came */
		unsigned char *e = fresh[c];
		wchar_t s[NOTE_N], p[NOTE_N], q[NOTE_N], m[NOTE_N * 2];
		if (*(unsigned short *)(e + 0x34) >= NOTE_N || !text_of(e + 0x2C, s, NOTE_N) || note_written(s)) continue;
		note_plain(s, p, NOTE_N);
		for (unsigned i = 0; i < sizeof danger_is / sizeof *danger_is; i++) if (note_match(pattern(danger_is[i].text, q), p, m, NOTE_N * 2) >= 0) {
			m[0] = 0, note_add(m, 0, NOTE_N * 2, p, NOTE_N);
			Note *r = note_put(DANGER, p, m, GetTickCount(), 8000);
			int k = alerts(), top = danger_is[i].top, pic[5] = {k, top == 1 ? 64 : 0, top, (top == 1 ? 64 : 0) + 63, top == 1 ? 64 : top + (top == 212 ? 47 : 45)};
			memcpy(r->pic, pic, sizeof pic), note_take(e, *(int *)(e + 0x18), r), msg.danger++;
			break;
		}
	}
}

/* ---- the window of messages: MessageWin::on_redraw */
static void *redraw_old, *chatfont_old;
static int answer_now(unsigned char *w) /* the refusal the game would show now: 518 the text, 52C since when, 530 how long */
{
	wchar_t s[NOTE_N], p[NOTE_N], m[NOTE_N * 2];
	if (!*(int *)(w + 0x530) || !*(short *)(w + 0x520) || GAME_T - *(int *)(w + 0x52C) > *(int *)(w + 0x530)) return 0;
	if (*(unsigned short *)(w + 0x520) >= NOTE_N || !text_of(w + 0x518, s, NOTE_N)) return 0;
	note_plain(s, p, NOTE_N), m[0] = 0, note_add(m, 0, NOTE_N * 2, p, NOTE_N); /* one colour, one weight: the game names no part of it */
	static wchar_t said[NOTE_N];
	if (wcscmp(said, p)) lstrcpynW(said, p, NOTE_N), msg.answer++;
	note_put(ANSWER, p, m, GetTickCount(), 600);
	return 1;
}
static void __fastcall redraw_msgs(unsigned char *w)
{
	unsigned char *scene = *(unsigned char **)AT(0xC0620C);
	int on = notes_on() && scene && scene[0x202] & 0x20, hide = 0;
	short len = *(short *)(w + 0x520);
	void **was = *(void ***)(w + 0x1D0);
	msg.in = on, msg.box = msg.w = 0, msg.y0 = 0;
	if (on) danger_now(w), hide = answer_now(w);
	if (hide) *(short *)(w + 0x520) = 0; /* for this one drawing: no box of the game's */
	((void(__fastcall *)(void *))redraw_old)(w);
	if (hide) *(short *)(w + 0x520) = len;
	msg.in = 0;
	void **h = *(void ***)(w + 0x1D0);
	if (h >= own && h < own + OWN_FONTS) *(void ***)(w + 0x1D0) = was;
	if (on && !msg.said) msg.said = 1, say("messages: new letters, chat line %d dots, small %d, row %d", font_h(own[F_CHAT], 0x24), font_h(own[F_SMALL], 0x24), font_h(own[F_ROWB], 0x24));
}
static void *__fastcall chat_font(void *self, int edx, void *name, int size, int style, int make) /* FontFamily::get, asked by on_redraw for the chat: widths and heights are then those of our letters */
{
	(void)edx;
	void *f = ((void *(__fastcall *)(void *, int, void *, int, int, int))chatfont_old)(self, 0, name, size, style, make);
	return msg.in && __builtin_return_address(0) == AT(0x7EA885) ? &own[F_CHAT] : f;
}
static int chat_line(unsigned char *b, Str *a, void *c, int x, int y, int wide) /* Buffer::wrap for one message; returns where the next one stands */
{
	unsigned char *w = b - 0x154, *e = *(unsigned char **)(w + 0x474), was[0xD4];
	wchar_t s[NOTE_N * 4], m[NOTE_N * 4 + 8];
	if (*(int *)(w + 0x568) < 0 && e && note_covered(e, *(int *)(e + 0x18))) return msg.hidden++, y;
	if (*(unsigned short *)((char *)a + 8) >= NOTE_N * 4 || !text_of(a, s, NOTE_N * 4)) return ((int(__fastcall *)(void *, int, void *, void *, int, int, int))wrap_old)(b, 0, a, c, x, y, wide); /* never cut a long one */
	int named = note_has_name(s), chat = note_chat(s, m, NOTE_N * 4 + 8), grey;
	unsigned c0 = *(unsigned *)(b + 0x90), c1 = *(unsigned *)(b + 0x9C);
	memcpy(was, b + 0x40, sizeof was);
	grey = note_grey(c0) && !chat;
	slot(b, 0, grey ? F_SMALL : F_CHAT, grey ? 0xFFBDB7AA : (c0 & 0xFFFFFF) == 0xFFFFFF ? 0xFFF7F0E1 : note_lift(c0, 150));
	slot(b, 1, grey ? F_SMALL : F_CHAT, note_grey(c1) ? 0xFFBDB7AA : note_lift(c1, 150));
	slot(b, 3, F_DIM, 0xFFC4BCAC);
	Str t, *use = chat ? str_w(&t, m) : a;
	int len = chat ? (int)wcslen(m) : (int)wcslen(s), long_ = ((int(__fastcall *)(void *, int, Str *, int))AT(0x50EF70))(b, 0, use, len);
	int end = ((int(__fastcall *)(void *, int, void *, void *, int, int, int))wrap_old)(b, 0, use, c, x, y, wide);
	if (chat) str_free(&t);
	memcpy(b + 0x40, was, sizeof was);
	if (!msg.w) msg.x = x, msg.y0 = y;
	if (long_ > wide) long_ = wide;
	if (long_ > msg.w) msg.w = long_;
	msg.y1 = end, msg.chat += named, msg.dim += chat;
	return end;
}
static int chat_ground(const Tex *t, unsigned c) /* the game's one box behind all lines: ours is as large as the lines that stand there, and has no edge */
{
	if (!msg.in || t || c != 0x50000000) return 0;
	if (msg.w) shade(msg.x, msg.y0, msg.w, msg.y1 - msg.y0, 118, 14), msg.shade++;
	return 1;
}
static void box_seen(const SR *r) { if (msg.in && r->l < SCREEN_W / 2 && r->r > SCREEN_W / 2 && r->b > msg.box) msg.box = r->b; } /* a box of the game's own at the top (instructions, a long refusal): ours begin under it */

/* ---- announcements: AnimNotice {0 state 1 new 2 runs 0 over, 14 picture, 34 text, 48 colour, 54 font, 58 how long it flies, 5C since when, 60 how long it stands} */
static void *notice_old, *notices_old;
static void __fastcall notice_new(unsigned char *p)
{
	static struct { void *p; DWORD at; } ours[16];
	static int next;
	wchar_t s[NOTE_N], q[NOTE_N], plain[NOTE_N], m[NOTE_N * 2];
	const Tex *t = (Tex *)(p + 0x14);
	int i;
	for (i = 0; i < 16 && !(ours[i].p == p && *p == 2 && ours[i].at == *(DWORD *)(p + 0x5C)); i++);
	if (i == 16) {
		if (*p != 1 || !notes_on() || t->k < 1 || *(unsigned short *)(p + 0x3C) >= NOTE_N || !text_of(p + 0x34, s, NOTE_N)) { ((void(__fastcall *)(void *))notice_old)(p); return; } /* the pause, a picture alone, one that was there before the switch */
		DWORD hold = *(DWORD *)(p + 0x60) + *(DWORD *)(p + 0x58);
		static const int of[] = {109, 108, 2302, 135, 107, 106};
		*p = 2, *(DWORD *)(p + 0x5C) = GetTickCount();
		ours[next].p = p, ours[next].at = *(DWORD *)(p + 0x5C), next = (next + 1) % 16;
		note_plain(s, plain, NOTE_N), m[0] = 0;
		int parts = -1;
		for (unsigned k = 0; k < sizeof of / sizeof *of && parts < 0; k++) parts = note_match(pattern(of[k], q), plain, m, NOTE_N * 2);
		if (parts < 0) m[0] = '{', i = note_add(m, 1, NOTE_N * 2 - 1, plain, NOTE_N), m[i] = '}', m[i + 1] = 0; /* another one: all of it bold */
		Note *n = note_put(EVENT, plain, m, GetTickCount(), hold < 5000 ? 5000 : hold); /* counted while it is seen */
		int pic[5] = {t->k, t->l, t->t, t->r, t->b};
		memcpy(n->pic, pic, sizeof pic), n->who = parts > 0 && p[0x50] ? *(unsigned *)(p + 0x48) : 0, msg.event++;
	}
	if (GetTickCount() - *(DWORD *)(p + 0x5C) >= *(DWORD *)(p + 0x60) + *(DWORD *)(p + 0x58)) *p = 0; /* over: the game takes it away, as always */
}
static void notes_draw(void)
{
	Note *n[3];
	DWORD now = GetTickCount();
	int c = note_order(now, n), most = SCREEN_W / 2, y = 0x2D + (U32(0xECD114) ? 0x37 : 0), layer = LAYER;
	unsigned char *b = AT(0xED8010), was[0xD4];
	if (!c) return;
	if (msg.box + 6 > y && msg.box) y = msg.box + 6;
	memcpy(was, b + 0x40, sizeof was);
	LAYER = U32(0xC8C33C);
	for (int i = 0; i < c; i++) {
		int a = note_alpha(n[i], now), k = n[i]->kind, small = k == ANSWER, fh, ph = 0, pw = 0, w, h, x, tall;
		const int glass = look == 2 && glassy;
		unsigned cream = note_fade(0xFFF7F0E1, a);
		b[0x50] = 0, b[0x53] = 1;
		slot(b, 0, k == DANGER ? F_ROWB : small ? F_ANSB : F_ROW, cream);
		slot(b, 1, small ? F_ANSB : F_ROWB, n[i]->who && (n[i]->who & 0xFFFFFF) != 0xFFFFFF ? note_fade(0xFF000000 | note_lift(n[i]->who & 0xFFFFFF, 150), a) : cream);
		slot(b, 2, small ? F_ANSB : F_ROWB, note_fade(0xFFF0C565, a));
		w = width_of(b, n[i]->text), tall = fh = font_h(own[small ? F_ANSB : F_ROWB], 0x20);
		if (w > most) w = most, tall = height_of(b, n[i]->text, w) - font_h(own[small ? F_ANSB : F_ROWB], 0x24) + fh; /* a long one: two lines or three, each in the middle */
		h = tall + (small ? 8 : 11);
		if (n[i]->pic[0]) ph = fh + 5, pw = ph * (n[i]->pic[3] - n[i]->pic[1]) / max(1, n[i]->pic[4] - n[i]->pic[2]);
		x = (SCREEN_W - w - (pw ? pw + 8 : 0)) / 2;
		static const unsigned grounds[2][3] = {{0xE0451512, 0xDC16120E, 0xD016120E}, {0xC2501A17, 0xB01A1C1F, 0xA01A1C1F}}, edges[3] = {0xF0A8382C, 0xC0B8893A, 0x60000000};
		shade(x - 10, y, w + 20 + (pw ? pw + 8 : 0), h, 70 * a / 255, 6);
		board(x - 10, y, w + 20 + (pw ? pw + 8 : 0), h, note_fade(grounds[glass][k], a), note_fade(edges[k], a));
		if (pw) {
			Tex t = {0, (short)n[i]->pic[1], (short)n[i]->pic[3], (short)n[i]->pic[2], (short)n[i]->pic[4], n[i]->pic[0]};
			add_new(AT(0xEBD1C0), (float)x, (float)(y + (h - ph) / 2), &t, (float)pw, (float)ph, note_fade(~0u, a), 1);
		}
		write_at(b, n[i]->text, x + (pw ? pw + 8 : 0), y + (h - tall) / 2, tall > fh ? w : 0);
		y += h + 5;
	}
	memcpy(b + 0x40, was, sizeof was), LAYER = layer;
}
static void __cdecl notices_new(void)
{
	((void(__cdecl *)(void))notices_old)();
	if (notes_on()) notes_draw();
}

/* ---- words that float over a building (TextBubble::draw_update): the same place and movement, a lighter colour, a soft shade */
static void *cent_old;
static int __stdcall cent_new(void **f, const Str *s, const SR *r, int n)
{
	if (__builtin_return_address(0) == AT(0x7E6A7C) && notes_on() && *f && n > 0) {
		unsigned *c = AT(0xED80A0), a = *c >> 24;
		int w = ((int(__fastcall *)(void *, int, const Str *, int, int))(*(void ***)*f)[0x28 / 4])(*f, 0, s, n, 0), h = font_h(*f, 0x20);
		*c = note_lift(*c, 165);
		if (w > 0 && w < 900 && h > 0 && h < 90) shade((r->l + r->r - w) / 2, (r->t + r->b - h) / 2, w, h, 105 * a / 255, 10), msg.floats++;
	}
	return ((int(__stdcall *)(void **, const Str *, const SR *, int))cent_old)(f, s, r, n);
}
static void notes_command(int x)
{
	if (x < 2) msg.off = !x;
	int now = 0;
	for (int i = 0; i < NOTES; i++) now += rows[i].on && note_alive(&rows[i], GetTickCount());
	say("messages %s: %d chat lines, %d with a dim part, %d left out, %d dangers, %d events, %d answers, %d shades, %d floating; now %d lines", msg.off ? "off" : "on", msg.chat, msg.dim, msg.hidden, msg.danger, msg.event, msg.answer, msg.shade, msg.floats, now);
}
#define NOTES_HOOKS {0x7EA640, 5, redraw_msgs, &redraw_old, "MessageWin::on_redraw", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}}, \
	{0x522050, 5, chat_font, &chatfont_old, "FontFamily::get", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}}, \
	{0x7B0C50, 6, notice_new, &notice_old, "AnimNotice::process", 6, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8}}, \
	{0x7B06C0, 9, notices_new, &notices_old, "AnimNotice::process_all", 9, {0x55, 0x8B, 0xEC, 0x64, 0xA1, 0, 0, 0, 0}}, \
	{0x50E400, 6, cent_new, &cent_old, "Buffer::write_cent_l", 6, {0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08}},
