/* Look 2 stands on glass (the user's choice of 27 December 2026). BaseScene::render_end closes every picture of a match: first the windows draw (the small map at once, everything else as pieces),
 * then the pieces go out. At its very start the land is finished and nothing of the interface is there yet: here the panes are drawn (glass.h), once for each picture.
 * On a pane a piece of the frame's sheet comes from the sheet's lower half, where it has no ground of its own; anywhere else (menus, hints) from the upper half, with a smoked one.
 * If anything is not as expected (another d3dgl.dll, a picture of another kind, no memory on the chip): the wood of before, for the rest of the game. */
#include "glass.h"
static int glass_state; /* 0 not tried yet, 1 it is drawn, -1 not possible here: the wood */
static LARGE_INTEGER freq;
static void redraw_all(void);
static Pane pane[PANES]; /* in the interface's own dots */
static int pane_n;
static void pane_add(int l, int t, int r, int b, float round, int kind) { if (pane_n < PANES && r - l > 3 && b - t > 3) pane[pane_n++] = (Pane){(float)l, (float)t, (float)r, (float)b, round, kind}; }
static int on_pane(float x, float y)
{
	for (int i = 0; i < pane_n; i++) if (x >= pane[i].l && x < pane[i].r && y >= pane[i].t && y < pane[i].b) return 1;
	return 0;
}
static int seen_now(unsigned char *w) { return w && !IsBadReadPtr(w, 0x154) && (((unsigned *)w)[2] & 1); }
static void panes_now(void) /* from where the windows stand in this picture */
{
	pane_n = 0;
	if (!placed || !alive(BASE) || !alive(ORDERS) || !alive(SMALLMAP) || !alive(CHOSEN)) return;
	const SR *b = rect(part[BASE].w), *o = rect(part[ORDERS].w), *m = rect(part[SMALLMAP].w), *c = rect(part[CHOSEN].w);
	if (seen_now(part[SMALLMAP].w)) {
		int x = b->l + m->l, y = b->t + m->t; /* the diamond in the map's panel: its middle 168.5, 105.5, half its size 157.6 x 78.8 (frame.py small_map) */
		pane_add(x + 5, y + 24, x + 332, y + 187, 0, 1);
		unsigned char **k;
		for (int n = kids(part[SMALLMAP].w, &k), i = 0; i < n; i++) /* the round buttons beside it */
			if (seen_now(k[i])) {
				const SR *q = rect(k[i]);
				int w = q->r - q->l;
				if (w > 28 && w < 52 && w == q->b - q->t) pane_add(x + q->l, y + q->t, x + q->r, y + q->b, w / 2.f, 0);
			}
	}
	int split = b->l + (o->r + c->l) / 2; /* between the commands and the selection */
	if (seen_now(part[ORDERS].w)) pane_add(b->l + o->l - 6, b->t + 5, split - 3, b->b + 12, 7, 0);
	if (seen_now(part[CHOSEN].w)) pane_add(split + 3, b->t + 5, b->l + end_of() + 14, b->b + 12, 7, 0);
	if (alive(GOODS) && seen_now(part[GOODS].w)) {
		int x = 0, y = 0;
		THIS(0xA541C0, void, int *, int *)(part[GOODS].w, 0, &x, &y); /* Window::to_screen */
		const SR *g = rect(part[GOODS].w);
		pane_add(x - 2, y - 12, x + g->r - g->l + 2, y + g->b - g->t + 2, 7, 0);
	}
}
/* the device: d3dgl.dll keeps it in its D3D11GLSys. The same places as proxy/gfxfix.c (its checks and notes there) */
static unsigned char *d3dgl(void)
{
	static unsigned char *d;
	static int tried;
	if (tried) return d;
	unsigned char *m = (unsigned char *)GetModuleHandleA("d3dgl.dll");
	if (!m) return 0;
	const IMAGE_NT_HEADERS32 *n = (const IMAGE_NT_HEADERS32 *)(m + ((IMAGE_DOS_HEADER *)m)->e_lfanew);
	return tried = 1, d = n->FileHeader.TimeDateStamp == 0x667485A4 && n->OptionalHeader.SizeOfImage == 0x116000 ? m : 0;
}
static double glass_ms; /* the processor's time for it, all pictures */
static int glass_try(void)
{
	unsigned char *d = d3dgl(), *sys = d ? *(unsigned char **)(d + 0xFB3A0) : 0;
	if (!sys || IsBadReadPtr(sys, 0xD28)) return glass.why = "d3dgl.dll is not the known one", 0;
	ID3D11Device *dev = *(ID3D11Device **)(sys + 0x478);
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47C);
	ID3D11RenderTargetView *to = *(ID3D11RenderTargetView **)(sys + 0xD24);
	float zoom = *(float *)(sys + 0x350); /* how large the interface is drawn (proxy/uiscale.c) */
	if (!dev || !cx || !to || *(unsigned char **)(sys + 0xCF4) != d + 0xE5D8C) return glass.why = "no picture of the known kind", 0;
	if (!(zoom >= .5f && zoom <= 8)) return glass.why = "an unknown size of the interface", 0;
	Pane p[PANES];
	for (int i = 0; i < pane_n; i++) p[i] = (Pane){pane[i].l * zoom, pane[i].t * zoom, pane[i].r * zoom, pane[i].b * zoom, pane[i].round * zoom, pane[i].kind};
	return glass_panes(dev, cx, to, p, pane_n, zoom);
}
static void glass_now(void)
{
	pane_n = 0;
	if (look != 2 || broken || !warm || !placed || glass_state < 0 || !in_match()) return;
	panes_now();
	if (!pane_n) return;
	LARGE_INTEGER a, b;
	QueryPerformanceCounter(&a);
	int ok = glass_try();
	QueryPerformanceCounter(&b), glass_ms += (b.QuadPart - a.QuadPart) * 1000. / freq.QuadPart;
	if (ok && !glass_state) glass_state = 1, say("look 2 stands on glass: %d panes", pane_n), redraw_all();
	else if (!ok) glass_state = -1, pane_n = 0, say("no glass (%s): the wood", glass.why ? glass.why : "?"), glass_close(), redraw_all();
}
static void *end_old;
static int __fastcall end_new(void *scene, int edx, int show, int draw) { (void)edx; if (draw) glass_now(); return ((int(__fastcall *)(void *, int, int, int))end_old)(scene, 0, show, draw); }
#define GLASS_HOOKS {0x538C40, 5, end_new, &end_old, "BaseScene::render_end", 8, {0x55, 0x8B, 0xEC, 0x56, 0x57, 0x8B, 0x7D, 0x0C}},
