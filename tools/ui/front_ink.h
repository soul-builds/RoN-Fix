/* The hand all of IRoN's new pages are written in (26 December 2026): letters, colours, and the parts a page is made of. The prototype is tools/ui/menus/draw.js and ground.js; the numbers are the same.
 * It knows nothing of the game, so the menus and the match screen can both start from it. Before it: windows.h, d3d11.h, d2d1.h, dwrite.h, dwrite_1.h, wincodec.h, math.h, stdio.h, wchar.h, N_OF, Rect, say().
 *   STAGE   a page is 1080 high and STAGE (1440 to 2560) wide, whatever the screen; `scale` makes pixels of it, OX and OY are what is left at the edges
 *   SURFACE none: words stand on the painting (front_ground.h). A list that opens is a plain sheet without a border
 *   SHAPES  straight edges, eased corners. Nothing round, no notches, no pills, no glass
 *   WORDS   a classic serif, 18 and 21 and 32. An arrow behind a value = you can change it. A bar before a row = not the standard. A tick in a square = on
 * y of a word is always its middle. Every word and everything that can be clicked is noted (words, areas): the tests read them. */
#pragma once

/* ---- what is drawn on */
static ID2D1Factory *d2;
static IDWriteFactory *dw;
static IWICImagingFactory *wic;
static ID2D1RenderTarget *g;
static ID2D1SolidColorBrush *br;
static int W, H; /* the picture's size in pixels */
static float scale = 1, OX, OY, STAGE = 1920;
static wchar_t folder[MAX_PATH]; /* where pictures and letters lie */
template <class I> static void drop(I *&p) { if (p) p->Release(), p = 0; }

/* ---- colours, aarrggbb */
struct Tone { unsigned bg, ink, soft, dim, head, acc, l0, l1, sel, hov, pop, edge, arrow, box, b0, b1, bink, ok, bad, off, btn, tick; };
/* the user, 26 December 2026: "reduce or replace the bownness too". PAPER: dark words on a light page; SLATE: light words on a deepened painting; both without brown, the gold only on what the page is for. NIGHT: the main menu, as approved */
static const Tone PAPER = {0xFFDCDCDA, 0xFF14171C, 0xFF1F242B, 0xFF2D333C, 0xFF0C0F14, 0xFF1C3657, 0xB8303C4C, 0x4026303E, 0x8CB4C4D8, 0x4DB4C4D8, 0xFFF1F1EF, 0x9E3E4A59, 0xFF333D49, 0xCCFFFFFF, 0xFFF3B860, 0xFFDC8C36, 0xFF1C0F06, 0xFF0F4318, 0xFF7F0F0C, 0xFF3B424C, 0xFFF8F8F6, 0xFFFFFFFF};
static const Tone SLATE = {0xFF0B0D11, 0xFFF2F1EE, 0xFFD9DADB, 0xFFC8CCD1, 0xFFFBF9F4, 0xFFF3CE8E, 0xFFDDE1E6, 0x52DDE3EA, 0x2AF6E7C8, 0x18F6E7C8, 0xFF14181E, 0xFF66717F, 0xFFA3ACB7, 0xE6141920, 0xFFF9DC9C, 0xFFE39544, 0xFF1C0E06, 0xFF8FD694, 0xFFFFA28C, 0xFFB3B8BF, 0x1AEEF3FA, 0xFF14181E};
static const Tone NIGHT = {0xFF0D0907, 0xFFEFE5D4, 0xFFD6C9B5, 0xFFB9A994, 0xFFF6E3BD, 0xFFF0BD68, 0xFFF3C479, 0xFF7A5230, 0xFF5A3419, 0xFF3B2414, 0xFF170F0A, 0xFF8A6440, 0xFFA5814F, 0xFF1C120B, 0xFFF9DC9C, 0xFFE39544, 0xFF1C0E06, 0xFF8FD694, 0xFFFFB88A, 0xFFA99B87, 0x1FFFF0D2, 0xFF1C0E06};
static const Tone *K = &PAPER;
static bool dark() { return K != &PAPER; }
static const unsigned COL[] = {0xFFD8342A, 0xFF2D6FD6, 0xFF8F45CC, 0xFF2F9E4A, 0xFFEFCF2C, 0xFF35B9CC, 0xFFF4F4EE, 0xFFEC7F1E}; /* the players', in the game's order */

/* ---- what was drawn, for the mouse, the keyboard and the tests */
struct Area { char id[40]; Rect r; };
static Area areas[900], shown[900]; /* being drawn; as last drawn (the tests ask from another thread) */
static int nareas, nshown;
static struct Word { float x, y, w, h; wchar_t t[160]; } words[900], told[900];
static int nwords, ntold;
static char hover[40], held[40], focus[40], open_id[40];
static float mx = -1, my = -1;
static bool over(const char *id) { return !strcmp(hover, id); }
static Rect box(float x, float y, float w, float h) { return {x, y, x + w, y + h}; }
static bool in(const Rect &r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
static void area(const char *id, const Rect &r) { if (nareas < N_OF(areas)) lstrcpynA(areas[nareas].id, id, 40), areas[nareas++].r = r; }
static void word(const wchar_t *s, float x, float y, float w = 0, float h = 0) { if (*s && nwords < N_OF(words)) words[nwords].x = x, words[nwords].y = y, words[nwords].w = w, words[nwords].h = h, lstrcpynW(words[nwords++].t, s, 160); }
static void over_page() { word(L"[over]", -999, -999); } /* for the tests: what is written from here on lies over the page */

/* ---- plain surfaces */
static ID2D1SolidColorBrush *ink(unsigned c) { br->SetColor(D2D1::ColorF(c & 0xFFFFFF, (c >> 24) / 255.f)); return br; }
static float snap(float v) { return roundf(v * scale) / scale; }
static void fill(const Rect &r, unsigned c, float rad = 0) { rad ? g->FillRoundedRectangle({r, rad, rad}, ink(c)) : g->FillRectangle(r, ink(c)); }
static void flat(float x, float y, float w, float h, unsigned c) /* a thin thing: on whole pixels, so that it is sharp on every screen */
{
	const float x0 = snap(x), y0 = snap(y), x1 = fmaxf(snap(x + w), x0 + 1 / scale), y1 = fmaxf(snap(y + h), y0 + 1 / scale);
	g->FillRectangle({x0, y0, x1, y1}, ink(c));
}
static void edge(const Rect &r, unsigned c, float rad, float w = 1.4f) { const float d = w / 2; g->DrawRoundedRectangle({{snap(r.left) + d, snap(r.top) + d, snap(r.right) - d, snap(r.bottom) - d}, rad, rad}, ink(c), w); }
static struct Blend { unsigned a, b; ID2D1RenderTarget *of; ID2D1LinearGradientBrush *br; } blends[6];
static ID2D1Brush *blend(unsigned a, unsigned b, float x0, float y0, float x1, float y1) /* from one colour to another */
{
	Blend *q = 0;
	for (Blend &e : blends) if (e.br && e.a == a && e.b == b && e.of == g) q = &e;
	if (!q) {
		static int next;
		q = &blends[next++ % N_OF(blends)], drop(q->br);
		D2D1_GRADIENT_STOP s[2] = {{0, D2D1::ColorF(a & 0xFFFFFF, (a >> 24) / 255.f)}, {1, D2D1::ColorF(b & 0xFFFFFF, (b >> 24) / 255.f)}};
		ID2D1GradientStopCollection *c = 0;
		if (SUCCEEDED(g->CreateGradientStopCollection(s, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c))) g->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {1, 0}), c, &q->br), c->Release();
		q->a = a, q->b = b, q->of = g;
		if (!q->br) return ink(a);
	}
	return q->br->SetStartPoint({x0, y0}), q->br->SetEndPoint({x1, y1}), q->br;
}
static void shadow(const Rect &r, float deep, float soft, unsigned most, float rad) /* most = the darkness right at the edge, 0 to 255 */
{
	const int n = (int)(soft / 2);
	for (int i = n; i > 0; i--) { const float d = i * 2.f; fill({r.left - d, r.top - d + deep, r.right + d, r.bottom + d + deep}, (most * 2 * (n - i + 1) / (n * (n + 1)) + 1) << 24 | 0x1E1004, rad + d); }
}

/* ---- letters: Linux Libertine, in files of ours beside the pictures; nothing is installed. Without the files: the system's, then Times New Roman */
static const wchar_t *const LETTERS[] = {L"LinLibertine_R_G.ttf", L"LinLibertine_RB_G.ttf", L"LinLibertine_DR_G.ttf"};
struct Letters final : IDWriteFontFileEnumerator {
	LONG refs = 1; int at = -1;
	static void *operator new(size_t n) noexcept { return malloc(n); } /* no C++ runtime comes along */
	static void operator delete(void *p) { free(p); }
	STDMETHOD(QueryInterface)(REFIID i, void **p) override { if (i == __uuidof(IUnknown) || i == __uuidof(IDWriteFontFileEnumerator)) return *p = this, AddRef(), S_OK; return *p = 0, E_NOINTERFACE; }
	STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&refs); }
	STDMETHOD_(ULONG, Release)() override { const LONG n = InterlockedDecrement(&refs); if (!n) delete this; return n; }
	STDMETHOD(MoveNext)(BOOL *is) override { wchar_t p[MAX_PATH + 40]; do at++; while (at < N_OF(LETTERS) && (path(p), GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES)); return *is = at < N_OF(LETTERS), S_OK; }
	STDMETHOD(GetCurrentFontFile)(IDWriteFontFile **f) override { wchar_t p[MAX_PATH + 40]; path(p); return dw->CreateFontFileReference(p, 0, f); }
	void path(wchar_t *p) { swprintf(p, MAX_PATH + 40, L"%ls%ls", folder, at < N_OF(LETTERS) ? LETTERS[at] : L""); }
};
struct LettersOf : IDWriteFontCollectionLoader { /* lives as long as the program */
	STDMETHOD(QueryInterface)(REFIID i, void **p) override { if (i == __uuidof(IUnknown) || i == __uuidof(IDWriteFontCollectionLoader)) return *p = this, S_OK; return *p = 0, E_NOINTERFACE; }
	STDMETHOD_(ULONG, AddRef)() override { return 2; }
	STDMETHOD_(ULONG, Release)() override { return 1; }
	STDMETHOD(CreateEnumeratorFromKey)(IDWriteFactory *, void const *, UINT32, IDWriteFontFileEnumerator **e) override { return *e = new Letters, *e ? S_OK : E_OUTOFMEMORY; }
};
static LettersOf letters_of;
static IDWriteTextFormat *font[3]; /* normal, bold, titles */
static bool has_family(IDWriteFontCollection *c, const wchar_t *n) { UINT32 at; BOOL is = FALSE; return c && SUCCEEDED(c->FindFamilyName(n, &at, &is)) && is; }
static bool letters_up()
{
	IDWriteFontCollection *own = 0, *sys = 0;
	if (SUCCEEDED(dw->RegisterFontCollectionLoader(&letters_of))) dw->CreateCustomFontCollection(&letters_of, "IRoN", 4, &own);
	dw->GetSystemFontCollection(&sys);
	static const wchar_t *const NAME[] = {L"Linux Libertine G", L"Linux Libertine G", L"Linux Libertine Display G"};
	for (int i = 0; i < 3; i++) {
		IDWriteFontCollection *c = has_family(own, NAME[i]) ? own : 0;
		const wchar_t *n = c || has_family(sys, NAME[i]) ? NAME[i] : L"Times New Roman";
		if (*n == 'T') say("front: the letters \"%ls\" are missing", NAME[i]);
		if (FAILED(dw->CreateTextFormat(n, c, i ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 20, L"en-us", &font[i]))) return false;
	}
	drop(own), drop(sys);
	return true;
}
enum { REG = 0, BOLD = 1, CAP = 2, CAP5 = 2 | 4, CAP6 = 2 | 8, CAP10 = 2 | 16 }; /* titles are capitals, 8 hundredths of their size apart; 5, 6 and 10 are for single places */
static float px(float n) { return roundf(n * 1.1f * 2) / 2; } /* the letters' own factor: 18 on the page = 20 of Libertine */
static IDWriteTextLayout *set(const wchar_t *s, int st, float size, float w, bool wrap = false)
{
	IDWriteTextLayout *l = 0;
	static wchar_t up[400];
	const UINT32 n = (UINT32)wcslen(s);
	if ((st & CAP) && n < 400) memcpy(up, s, 2 * n + 2), CharUpperW(up), s = up;
	if (FAILED(dw->CreateTextLayout(s, n, font[st & CAP ? 2 : st & BOLD], w, 2000, &l))) return 0;
	const DWRITE_TEXT_RANGE all = {0, n};
	const float z = st & CAP ? size : px(size);
	l->SetFontSize(z, all), l->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
	if (st & CAP) { IDWriteTextLayout1 *l1 = 0; if (SUCCEEDED(l->QueryInterface(__uuidof(IDWriteTextLayout1), (void **)&l1))) l1->SetCharacterSpacing(0, z * (st & 4 ? .05f : st & 8 ? .06f : st & 16 ? .10f : .08f), 0, all), l1->Release(); }
	return l;
}
static float width(const wchar_t *s, int st = REG, float size = 18, float *high = 0) /* measured once, then remembered */
{
	static struct { unsigned long long k; float w, h; } kept[2048];
	unsigned long long k = 1469598103934665603ull;
	for (const wchar_t *p = s; *p; p++) k = (k ^ *p) * 1099511628211ull;
	k = (k ^ (unsigned)(st * 4096 + (int)(size * 8))) * 1099511628211ull;
	auto &q = kept[k >> 53];
	if (q.k != k) {
		IDWriteTextLayout *l = set(s, st, size, 6000);
		DWRITE_TEXT_METRICS m = {};
		if (l) l->GetMetrics(&m), l->Release();
		q.k = k, q.w = m.widthIncludingTrailingWhitespace, q.h = m.height;
	}
	if (high) *high = q.h;
	return q.w;
}
static float T(const wchar_t *s, float x, float y, unsigned c, int st = REG, float size = 18) /* y = the middle; returns the width */
{
	float h, w = width(s, st, size, &h);
	if (IDWriteTextLayout *l = set(s, st, size, 6000)) g->DrawTextLayout({x, y - h / 2 - 1}, l, ink(c)), l->Release();
	return word(s, x, y - h / 2 - 1, w, h), w;
}
static float TR(const wchar_t *s, float xr, float y, unsigned c, int st = REG, float size = 18) { return T(s, xr - width(s, st, size), y, c, st, size); }
static float TC(const wchar_t *s, float x, float y, float w, unsigned c, int st = REG, float size = 18) { return T(s, x + (w - width(s, st, size)) / 2, y, c, st, size); }
static const wchar_t *cut(const wchar_t *s, float w, int st = REG, float size = 18) /* only when nothing else helps */
{
	static wchar_t t[4][200];
	static int at;
	if (width(s, st, size) <= w) return s;
	wchar_t *o = t[at++ & 3];
	lstrcpynW(o, s, 198);
	for (int n = (int)wcslen(o); n > 1; ) { do o[--n] = 0; while (n > 1 && o[n - 1] == ' '); o[n] = 0x2026, o[n + 1] = 0; if (width(o, st, size) <= w) break; o[n] = 0; }
	return o;
}
static float F(const wchar_t *s, float x, float y, float w, unsigned c, int st = REG, float size = 18) /* words that have to fit: a little smaller first, cut only when even that is not enough */
{
	const float k = fminf(1, w / fmaxf(width(s, st, size), 1));
	return k * size >= 15 ? T(s, x, y, c, st, floorf(k * size * 4) / 4) : T(cut(s, w, st, 15), x, y, c, st, 15);
}
static float FR(const wchar_t *s, float xr, float y, float w, unsigned c, int st = REG, float size = 18) { const float k = fminf(1, w / fmaxf(width(s, st, size), 1)), z = k * size >= 15 ? floorf(k * size * 4) / 4 : 15; s = cut(s, w, st, z); return T(s, xr - width(s, st, z), y, c, st, z); }
struct Lines { int n; wchar_t t[8][160]; };
static const Lines &lines(const wchar_t *s, float w, int st = REG, float size = 18, int most = 8, float first = 0) /* the words of s in lines of at most w; the last one of `most` ends in dots when there is more; first = what stands before the first line */
{
	static Lines L;
	const wchar_t *p = s;
	for (L.n = 0; *p && L.n < most; L.n++) {
		wchar_t *o = L.t[L.n];
		int n = 0, fits = 0;
		const float W_ = L.n ? w : w - first;
		while (*p == ' ') p++;
		if (L.n == most - 1 && width(p, st, size) > W_) { lstrcpynW(o, cut(p, W_, st, size), 160), L.n++; break; }
		while (n < 158 && p[n] && p[n] != '\n') {
			o[n] = p[n], n++;
			if (p[n] && p[n] != ' ' && p[n] != '\n') continue;
			o[n] = 0;
			if (width(o, st, size) > W_ && fits) break;
			fits = n;
		}
		if (!fits) fits = n;
		o[fits] = 0, p += fits;
		if (*p == '\n') p++;
	}
	return L;
}
static float TB(const wchar_t *s, float x, float y, float w, unsigned c, int st = REG, float size = 18, float step = 27, int most = 8) /* a text of several lines; y = the middle of the first; returns where the next line would be */
{
	const Lines L = lines(s, w, st, size, most);
	for (int i = 0; i < L.n; i++) T(L.t[i], x, y + step * i, c, st, size);
	return y + step * L.n;
}

/* ---- signs: the prototype's path texts, one unit = one of the page */
static float nextf(const char *&p) { while (*p == ' ' || *p == ',') p++; char *e; float v = strtof(p, &e); p = e; return v; } /* ".5.5" and "1-2" are two numbers each */
static void sign(const char *p, float x, float y, unsigned c, float w = 1.6f, bool solid = false, float k = 1)
{
	ID2D1PathGeometry *q = 0;
	ID2D1GeometrySink *s = 0;
	if (FAILED(d2->CreatePathGeometry(&q)) || FAILED(q->Open(&s))) { drop(q); return; }
	D2D1_POINT_2F at = {}, from = {};
	bool is_open = false;
	char m = 0;
	while (*p) {
		while (*p == ' ') p++;
		if (isalpha((unsigned char)*p)) m = *p++;
		else if (!*p) break;
		const bool rel = islower((unsigned char)m);
		const float bx = rel ? at.x : 0, by = rel ? at.y : 0;
		switch (toupper(m)) {
		case 'M': if (is_open) s->EndFigure(D2D1_FIGURE_END_OPEN); at.x = bx + nextf(p), at.y = by + nextf(p), from = at, s->BeginFigure(at, D2D1_FIGURE_BEGIN_FILLED), is_open = true, m = rel ? 'l' : 'L'; break;
		case 'L': at.x = bx + nextf(p), at.y = by + nextf(p), s->AddLine(at); break;
		case 'H': at.x = bx + nextf(p), s->AddLine(at); break;
		case 'V': at.y = by + nextf(p), s->AddLine(at); break;
		case 'Z': if (is_open) s->EndFigure(D2D1_FIGURE_END_CLOSED), is_open = false, at = from; break;
		default: p++;
		}
	}
	if (is_open) s->EndFigure(D2D1_FIGURE_END_OPEN);
	s->Close(), s->Release();
	D2D1_MATRIX_3X2_F was;
	g->GetTransform(&was), g->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
	if (solid) g->FillGeometry(q, ink(c)); else g->DrawGeometry(q, ink(c), w);
	g->SetTransform(was), q->Release();
}
#define S_BACK "M1 10L10 2V8H23V12H10V18Z"
#define S_ARROW "M0 0L5 3.7L10 0V1.8L5 6L0 1.8Z"
#define S_TICK "M2 8.5L7 13.5L16 2.5"
#define S_CROSS "M3 3L15 15M15 3L3 15"

/* ---- the parts of a page */
static bool NARROW; /* 16:10, 3:2, 4:3, 5:4 */
static float E0 = 72, E1 = 1848, A0, A1, B0, B1, C0, C1; /* the outer edges; three columns 7 : 6 : 5 */
enum { TOP = 128, FOOT = 1048 };
static float ROW(float n) { return 180 + 40 * n; }
static float GAP() { return NARROW ? 40.f : 64.f; }
static void grid() { NARROW = STAGE < 1600, E0 = NARROW ? 48.f : 72.f, E1 = STAGE - E0; const float g2 = GAP(), u = (E1 - E0 - 2 * g2) / 18; A0 = E0, A1 = E0 + 7 * u, B0 = A1 + g2, B1 = B0 + 6 * u, C0 = B1 + g2, C1 = E1; }
static bool lit(const char *id) { return over(id) || !strcmp(open_id, id); } /* the mouse is on it, or its list is open */
static void touch(const char *id, const Rect &r) { if (lit(id)) fill(r, K->hov, 4); area(id, r); } /* an area one may click: it answers to the mouse */
static void rule_off(float x, float y, float w) { x = snap(x), y = snap(y); g->FillRectangle({x, y, x + w, y + fmaxf(snap(2), 1 / scale)}, blend(K->l0, K->l1, x, 0, x + w, 0)); }
static float head(float x0, float x1, float y, const wchar_t *name, const wchar_t *note = 0, bool own = false) /* own: a name somebody gave, not a title. Returns where its words end */
{
	const float w = T(name, x0, y, K->head, own ? BOLD : CAP, 22);
	if (note && *note) T(note, x0 + w + 14, y + 1, K->dim);
	return rule_off(x0, y + 23, x1 - x0), x0 + w + 14 + (note && *note ? width(note) + 22 : 0);
}
static void label(const wchar_t *s, float x, float y, float w) { T(s, x, y, K->dim, CAP10, 15), flat(x, y + 12, w, 1, K->l1); } /* over a group of rows */
static void bar(float x, float y) { flat(x, y - 12, 4, 24, K->acc); } /* not the standard */
/* what is chosen: on the Dusk pages a soft light that fades out, with a thin gold edge (the user, 26 December 2026: "a better highlight than cobalt blue") */
static void band(const Rect &r)
{
	if (K != &SLATE) { fill(r, K->sel, 4); return; }
	g->FillRectangle(r, blend(K->sel, K->sel & 0xFFFFFF, r.left, 0, r.right, 0));
	flat(r.left, r.top, 3, r.bottom - r.top, K->acc);
}
static void chosen_at(float x, float y, float w, float h) { band(box(x, y, w, h)); }
static void arrow(float x, float y, bool on = false) { sign(S_ARROW, x, y - 3, on ? K->acc : K->arrow, 0, true); }
static void done_at(float x, float y) { sign(S_TICK, x, y - 8, K->ok, 2.6f); }
static void field(const char *id, const wchar_t *s, float x, float y, float w, int st = REG, float h = 36) /* a value that can be changed: the words, then the arrow at the right end */
{
	touch(id, box(x - 10, y - h / 2, w + 20, h)), F(s, x, y, w - 20, K->ink, st), arrow(x + w - 10, y, lit(id));
}
static void tick_at(float x, float y, bool on, bool can = true) /* on or off: a square with a tick */
{
	const Rect r = box(x + 1, y - 10, 20, 20);
	fill(r, on && can ? K->acc : K->box, 3), g->DrawRoundedRectangle({r, 3, 3}, ink(!can ? K->off : on ? K->acc : K->arrow), 1.6f);
	if (on) sign("M5.5 11.4L9.4 15.2L16.8 6.6", x, y - 11, can ? K->tick : K->off, 2.6f);
}
static float parts(const char *id, float xr, float y, float w, const wchar_t *const *names, int n, int at, bool can = true) /* two to four words side by side; clicks are id:0, id:1 ... */
{
	const float q = w / n, x = xr - w;
	fill(box(x, y - 16, w, 32), K->box, 4), edge(box(x, y - 16, w, 32), K->edge, 4);
	for (int k = 0; k < n; k++) {
		char a[40];
		const Rect r = box(x + q * k, y - 16, q, 32), in_ = {r.left + 2.4f, r.top + 2.4f, r.right - 2.4f, r.bottom - 2.4f};
		sprintf(a, "%s:%d", id, k);
		if (k == at) fill(in_, K->sel, 3); else if (can && over(a)) fill(in_, K->hov, 3);
		TC(names[k], r.left, y, q, can ? K->ink : K->off, k == at ? BOLD : REG);
		if (can) area(a, r);
	}
	return x;
}
static void slider(const char *id, float x, float y, float w, int i, int n, bool can = true, float h = 36) /* stands only where there is a value; the mouse: slide_to() */
{
	const float at = x + 6 + (w - 12) * i / (n > 1 ? n - 1 : 1);
	const bool on = can && (over(id) || !strcmp(held, id));
	flat(x, y - 1.5f, w, 3, K->l1), flat(x, y - 1.5f, at - x, 3, can ? K->l0 : K->off);
	if (n < 14) for (int k = 0; k < n; k++) flat(x + 5 + (w - 12) * k / (n - 1), y - 5, 2, 10, k <= i ? K->l0 : K->edge);
	const Rect r = box(at - 6, y - 11, 12, 22);
	if (on) fill({r.left - 4, r.top - 4, r.right + 4, r.bottom + 4}, K->hov, 5);
	fill(r, can ? K->acc : K->off, 3);
	if (can) area(id, box(x - 6, y - h / 2, w + 12, h));
}
static int slide_to(const Rect &r, float x, int n) { const float at = (x - r.left - 12) / fmaxf(r.right - r.left - 24, 1) * (n - 1); return at < 0 ? 0 : at > n - 1 ? n - 1 : (int)(at + .5f); }
static void main_button(const char *id, const wchar_t *s, const Rect &r, bool can = true) /* one on a page: what the page is for */
{
	const float x = r.left, y = r.top, w = r.right - x, h = r.bottom - y, down = can && !strcmp(held, id) && over(id) ? 1 : 0;
	float size = 24;
	while (size > 16 && *s && width(s, CAP10, size) > w - 24) size -= 1;
	if (!can) { fill(r, K->hov, 6), edge(r, K->edge, 6), TC(s, x, y + h / 2 + 1, w, K->off, CAP10, fminf(size, 22)); return; }
	shadow(r, 5, 14, 40, 6), g->FillRoundedRectangle({r, 6, 6}, blend(K->b0, K->b1, 0, y, 0, y + h));
	flat(x + 5, y + 1, w - 10, 1.5f, 0x99FFFFFF);
	if (over(id)) fill(r, down > 0 ? 0x14000000 : 0x26FFFFFF, 6);
	if (*s) TC(s, x, y + h / 2 + 1 + down, w, K->bink, CAP10, size);
	area(id, r);
}
static void main_button_but(const char *id, const wchar_t *s, const wchar_t *but, const Rect &r) /* the same place and size, but not the look of "go ahead": something speaks against it, and it says what */
{
	const float x = r.left, y = r.top, w = r.right - x, down = !strcmp(held, id) && over(id) ? 1 : 0;
	float size = 21;
	while (size > 14 && width(s, CAP10, size) > w - 24) size -= 1;
	fill(r, K->btn, 6), edge(r, K->edge, 6);
	if (lit(id)) fill(r, K->hov, 6);
	TC(s, x, y + 23 + down, w, K->ink, CAP10, size), TC(cut(but, w - 24, REG, 17), x, y + 46 + down, w, K->bad, REG, 17);
	area(id, r);
}
static void button(const char *id, const wchar_t *s, const Rect &r, bool can = true)
{
	const float down = can && !strcmp(held, id) && over(id) ? 1 : 0, w = r.right - r.left;
	fill(r, K->btn, 6), edge(r, K->edge, 6);
	if (can && lit(id)) fill(r, K->hov, 6);
	const float k = fminf(1, (w - 16) / fmaxf(width(s, BOLD), 1)) * 18;
	TC(s, r.left, (r.top + r.bottom) / 2 + .5f + down, w, can ? K->ink : K->off, BOLD, floorf(k * 4) / 4);
	if (can) area(id, r);
}
static float link(const char *id, const wchar_t *s, float x, float y, bool can = true) { const float w = width(s, BOLD); if (can) touch(id, box(x - 8, y - 18, w + 16, 36)); return T(s, x, y, !can ? K->off : lit(id) ? K->ink : K->acc, BOLD), w; }
static void colour(float x, float y, int c) /* a player's; not one of the eight: a question mark */
{
	const Rect r = box(x + 1, y - 10, 18, 20);
	const bool is = c >= 0 && c < N_OF(COL);
	fill(r, is ? COL[c] : K->box, 3), g->DrawRoundedRectangle({r, 3, 3}, ink(K->edge), 1.5f);
	if (!is) TC(L"?", x, y, 20, K->ink, BOLD);
}
static float title(const wchar_t *s, const char *back = "back", float most = 900) /* the page's name and the way out of it; returns where the name ends */
{
	touch(back, box(E0 - 42, 37, 40, 40)), sign(S_BACK, E0 - 36, 47, K->head, 0, true);
	float size = 32;
	while (size > 22 && width(s, CAP, size) > most) size -= 1;
	return E0 + T(cut(s, most, CAP, size), E0, 57, K->head, CAP, size) + 24;
}
static void typed(const char *id, const wchar_t *s, const wchar_t *hint, const Rect &r, bool typing, int caret = -1, bool frame = true, int from = -1) /* a field to write in; caret -1 = at the end; from = where the marked part begins, which the next letter replaces */
{
	const float L = r.left + 12, R = r.right - 12, y = (r.top + r.bottom) / 2;
	static wchar_t part[400];
	if (frame) fill(r, K->box, 4), edge(r, typing ? K->acc : lit(id) ? K->arrow : K->edge, 4, typing ? 2.f : 1.4f);
	area(id, r), lstrcpynW(part, s, 400);
	if (caret >= 0 && caret < 400) part[caret] = 0;
	const float at = *part ? width(part) : 0, off = fmaxf(0, at - (R - L - 4));
	float mark = at;
	if (from >= 0 && from < caret && caret < 400) part[from] = 0, mark = *part ? width(part) : 0;
	if (!*s) T(cut(hint, R - L - 6), L + 5, y, K->dim);
	g->PushAxisAlignedClip({L - 2, r.top, R + 2, r.bottom}, D2D1_ANTIALIAS_MODE_ALIASED);
	if (mark < at) flat(L - off + mark, y - 13, at - mark, 26, K == &SLATE ? 0x4CF6E7C8 : K->sel);
	if (*s) T(s, L - off, y, K->ink);
	if (typing) flat(L - off + at + 1, y - 12, 2, 24, K->acc);
	g->PopAxisAlignedClip();
}
static void bar_at(float x, float y0, float y1, float from, float all) /* how far a list has been rolled; from and all as its content has them */
{
	const float see = y1 - y0;
	if (all <= see + 1) return;
	const float len = fmaxf(24, see * see / all);
	flat(x + 2, y0, 2, see, K->l1), fill(box(x, y0 + (see - len) * from / (all - see), 6, len), K->l0, 2);
}
/* a place where words lie over everything else: a list that opened, a question, the card on hover. No border */
static void paper(const Rect &r) { shadow(r, 8, 26, 90, 4), fill(r, K->pop, 4); }

/* ---- pictures */
#include "front_work.h"
struct Pic { const wchar_t *name; ID2D1Bitmap *b; int pw, ph; float w, h; bool waits; };
static Pic pics[260];
static int npics;
static bool picture(const wchar_t *name, const Rect &r, bool later = false) /* fitted into r. Scaled once to the very pixels it covers (WIC's best filter), then only copied. later: a small one of many, the helper reads it; false = it is not there yet */
{
	int i;
	const int pw = (int)((r.right - r.left) * scale + .5f), ph = (int)((r.bottom - r.top) * scale + .5f);
	for (i = 0; i < npics && (pics[i].pw != pw || pics[i].ph != ph || wcscmp(pics[i].name, name)); i++);
	if (i == npics && npics < N_OF(pics)) pics[npics++] = {name, 0, pw, ph, 1, 1, true};
	if (i == N_OF(pics)) return false;
	Pic &q = pics[i];
	if (q.waits) {
		Rgb *p = 0;
		int w = 0, h = 0;
		const int got = later ? work_picture(name, pw, ph, &p, &w, &h) : -1;
		if (!got) return false;
		if (got < 0) p = read_picture(wic, name, pw, ph, &w, &h);
		if (p && SUCCEEDED(g->CreateBitmap(D2D1::SizeU(w, h), p, w * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &q.b))) q.w = (float)w, q.h = (float)h;
		free(p), q.waits = false;
	}
	if (!q.b) { edge(r, K->edge, 4); return true; }
	const float w = q.w / scale, h = q.h / scale; /* never ID2D1Bitmap::GetSize: clang for MinGW and Windows return a struct differently */
	return g->DrawBitmap(q.b, box(snap(r.left + (r.right - r.left - w) / 2), snap(r.top + (r.bottom - r.top - h) / 2), w, h)), true;
}
static void pics_away() { for (int i = 0; i < npics; i++) drop(pics[i].b); npics = 0; }
static void map_at(const wchar_t *pic, float x, float y, float w, bool later = false) /* a map: a square on its corner, 1200 x 635 */
{
	const float h = w * 635 / 1200, k = w / 1200;
	if (pic && wcsncmp(pic, L"map-any", 7)) { if (!picture(pic, box(x, y, w, h), later)) sign("M20 318L600 24L1180 318L600 612Z", x, y, K->hov, 0, true, k); return; }
	sign("M20 318L600 24L1180 318L600 612Z", x, y, K->sel, 0, true, k), sign("M20 318L600 24L1180 318L600 612Z", x, y, K->l0, 1.6f / k, false, k), TC(L"?", x, y + h * .52f, w, K->head, REG, fmaxf(12, 230 * k));
}
static void ink_away() { pics_away(); for (Blend &b : blends) drop(b.br), b.of = 0; drop(br), drop(g); } /* everything that lives on the card */
