/* The small map without grain (the user's wish of 28 December 2026: "it appears grainy", "make sure it's accurate").
 * The game draws the ground once for each match: a real view of the land from above, into a texture of only 256 x 256 (WorldMapBackground::render). We let the game itself draw the same view at 1024 x 1024
 * and make it smooth for the size on the screen (ground_filter.h). Lakes, rivers, forests and mountains so stand exactly where the game puts them: no place is worked out here.
 * Fog, unexplored ground, borders, marks, clicks: the game's own, untouched; only how strong the colour over a nation's land is, and the marks' black frames, are softer.
 * d3dgl.dll cuts every drawing off at the window's own height, also in a larger picture (D3D11GLBuffer's viewport, 0x1001A350): in a window 900 high the last 124 of 1024 rows stayed black (28 December). So
 * 1024 only where it fits, else 512.
 * The size is one number in WorldMap::prep_buffers, which halves it by itself when there is no memory; it is changed only while that function runs. */
#include "ground_filter.h"
static struct { unsigned char *bg, *tex, *raw; int n, fine, look; float zoom, hw, hh; } ground;
static unsigned char *ground_tmp;
static int ground_off; /* a test's: 1 = as the game has it */
static int open_code(unsigned at, int n) { DWORD o; return VirtualProtect(AT(at), n, PAGE_EXECUTE_READWRITE, &o); }
static void set_byte(unsigned at, unsigned char v) { unsigned char *p = AT(at); if (*p != v) *p = v, FlushInstructionCache(GetCurrentProcess(), p, 1); }
static void *prep_old, *ground_old, *who_old;
static int ground_code(void) /* the numbers are where they were read: 1 = yes */
{
	static int ok = -1;
	if (ok >= 0) return ok;
	const unsigned char size[] = {0xBB, 0x00, 0x01, 0x00, 0x00}, in[] = {0xC6, 0x45, 0xCF, 0x50}, edge[] = {0xC6, 0x45, 0xCF, 0xC8};
	ok = !memcmp(AT(0x8D3931), size, 5) && !memcmp(AT(0x8D117D), in, 4) && !memcmp(AT(0x8D1284), edge, 4) && open_code(0x8D3931, 5) && open_code(0x8D117D, 4) && open_code(0x8D1284, 4);
	if (!ok) say("small map: not the known code, it stays the game's own");
	return ok;
}
static int ground_mine(void) { return look && !broken && !ground_off; }
static int ground_cut; /* it was cut off all the same: the game's own size from the next match on */
static int ground_fine(void) /* how many times as fine as the game's 256 the picture can be */
{
	unsigned char *g = *(unsigned char **)AT(0xE335A0);
	int w = g ? *(int *)(g + 0x360) : 0, h = g ? *(int *)(g + 0x364) : 0;
	if (h > w) h = w;
	return ground_cut || h < 512 ? 1 : h < 1024 ? 2 : 4;
}
static void __fastcall prep_new(void *map, int edx, int a, int b)
{
	int fine = ground_code() && !broken && !ground_off; /* in the game's own look, too: the look can be changed in the middle of a match, and the game draws the ground only at its start */
	(void)edx;
	if (fine) set_byte(0x8D3933, ground_fine());
	((void(__fastcall *)(void *, int, int, int))prep_old)(map, 0, a, b);
	if (fine) set_byte(0x8D3933, 0x01);
}
/* the texture: GSTexture of d3dgl.dll. Its lock gives the memory from which it is filled, which keeps what was written (C_get_mip_level_pitch, C_update_texture_mip_level) */
#define TEX(t, off, ret, ...) ((ret(__fastcall *)(void *, int, ##__VA_ARGS__))(*(void ***)(t))[(off) / 4])
static unsigned char *tex_lock(unsigned char *t, int *pitch) { unsigned char *p = TEX(t, 0x38, unsigned char *, int)(t, 0, 0); *pitch = TEX(t, 0x54, int)(t, 0); return p; }
static void tex_done(unsigned char *t) { TEX(t, 0x4C, void, int, int)(t, 0, 1, 0); }
static void ground_forget(void) { free(ground.raw), free(ground_tmp), ground_tmp = 0, memset(&ground, 0, sizeof ground); }
static void __fastcall ground_new(unsigned char *bg) /* after the game has drawn it: keep it as it came */
{
	((void(__fastcall *)(void *))ground_old)(bg);
	unsigned char *t = *(unsigned char **)(bg + 0x30), *p;
	int n = *(int *)(bg + 0x60), pitch = 0;
	ground_forget();
	if (!ground_code() || !t || n != *(int *)(bg + 0x64) || n < 64 || n > 2048 || n & 3) return;
	if (TEX(t, 0x58, int)(t, 0) != n || TEX(t, 0x5C, int)(t, 0) != n || !(p = tex_lock(t, &pitch))) return;
	if (pitch >= n * 4 && (ground.raw = malloc(n * n * 4))) {
		for (int v = 0; v < n; v++) memcpy(ground.raw + v * n * 4, p + v * pitch, n * 4);
		int black = 1;
		for (int u = 0; u < n && black; u++) black = !(*(DWORD *)(ground.raw + ((n - 1) * n + u) * 4) & 0xFFFFFF);
		if (black && n > 256) ground_cut = 1, say("small map: the ground is cut off, window %d x %d", *(int *)(*(unsigned char **)AT(0xE335A0) + 0x360), *(int *)(*(unsigned char **)AT(0xE335A0) + 0x364));
		ground.bg = bg, ground.tex = t, ground.n = n, ground.fine = n > 256 ? n / 256 : 1, ground.look = -1;
	}
	tex_done(t);
	say("small map: the ground at %d x %d%s", n, n, ground.raw ? "" : ", no memory");
}
static float zoom_now(void)
{
	unsigned char *d = d3dgl(), *sys = d ? *(unsigned char **)(d + 0xFB3A0) : 0;
	float z = sys && !IsBadReadPtr(sys, 0xD28) ? *(float *)(sys + 0x350) : 1;
	return z >= .5f && z <= 8 ? z : 1;
}
static void frames_soft(unsigned char *map, int soft) /* the marks of goods: small pictures with black frames, art\blipmap.tga. The frames let a little of the ground through */
{
	unsigned char *t = *(unsigned char **)(map + 0xE50 + 0x30), *p;
	static unsigned char *done;
	static int as;
	int pitch = 0, w, h;
	if (!t || IsBadReadPtr(t, 0x1C) || (done == t && as == soft)) return;
	done = t, as = soft;
	w = TEX(t, 0x58, int)(t, 0), h = TEX(t, 0x5C, int)(t, 0);
	if (w != 32 || h != 16 || TEX(t, 0x50, int)(t, 0) != 0x10 || !(p = tex_lock(t, &pitch))) return;
	if (pitch >= w * 4) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		unsigned char *q = p + y * pitch + x * 4;
		if (q[0] < 24 && q[1] < 24 && q[2] < 24 && q[3] > 100) q[3] = soft ? 190 : 255;
	}
	tex_done(t);
}
static void ground_now(unsigned char *map) /* before the marks of every picture: only when something has changed */
{
	if (!ground_code()) return;
	int mine = ground_mine();
	static int was = -1;
	if (mine != was) { /* the colours over the nations' land, at once and not at the next change of a border */
		if (was >= 0) ((void(__cdecl *)(void))AT(0x8D1070))();
		was = mine;
	}
	frames_soft(map, mine);
	if (!ground.raw || ground.bg != map + 0x294 || *(unsigned char **)(ground.bg + 0x30) != ground.tex) return;
	float z = zoom_now(), hw = (float)*(int *)(map + 0x1344), hh = (float)*(int *)(map + 0x1348);
	if (!(hw >= 40 && hw <= 1000 && hh >= 20 && hh <= 500)) return; /* not known before the first marks */
	if (ground.look == mine && ground.zoom == z && ground.hw == hw && ground.hh == hh) return;
	LARGE_INTEGER a, b;
	QueryPerformanceCounter(&a);
	int pitch = 0, n = ground.n;
	unsigned char *p = 0;
	if (mine && !ground_tmp && !(ground_tmp = malloc(n * n * 4))) return;
	if (!(p = tex_lock(ground.tex, &pitch))) return;
	if (mine) ground_smooth(ground.raw, n * 4, p, pitch, ground_tmp, n, hw * z, hh * z);
	else ground_plain(ground.raw, n * 4, p, pitch, n, ground.fine);
	tex_done(ground.tex), free(ground_tmp), ground_tmp = 0;
	ground.look = mine, ground.zoom = z, ground.hw = hw, ground.hh = hh;
	QueryPerformanceCounter(&b);
	say("small map: %s for %.0f x %.0f dots, %.0f ms", mine ? "smooth" : "as the game has it", 2 * hw * z, 2 * hh * z, (b.QuadPart - a.QuadPart) * 1000. / freq.QuadPart);
}
static void __cdecl who_new(void) /* WorldMapFog::fill_colors_who: the colour over a nation's land 80 of 255, its border 200 */
{
	if (ground_code()) set_byte(0x8D1180, ground_mine() ? 56 : 80), set_byte(0x8D1287, ground_mine() ? 232 : 200);
	((void(__cdecl *)(void))who_old)();
}
#ifndef SHIP
static void ground_picture(unsigned char *map) /* a test's: what lies in the texture now, and as the game drew it */
{
	char p[MAX_PATH + 16];
	(void)map;
	if (!ground.raw) return say("small map: no ground kept");
	int pitch = 0, n = ground.n;
	unsigned char *t = tex_lock(ground.tex, &pitch);
	for (int k = 0; k < 2; k++) {
		snprintf(p, sizeof p, "%s.ground%d", getenv("RH_CMD") ? getenv("RH_CMD") : dir, k);
		FILE *f = fopen(p, "wb");
		if (!f) continue;
		fwrite(&n, 4, 1, f);
		for (int v = 0; v < n; v++) fwrite(k ? t + v * pitch : ground.raw + v * n * 4, 4, n, f);
		fclose(f);
	}
	tex_done(ground.tex), say("small map: written, %d x %d, %.1f x %.1f, size %.2f", n, n, ground.hw * 2, ground.hh * 2, ground.zoom);
}
#endif
/* the white frame round what the screen shows (WorldMap::draw_view_rect, four calls of the buffer's line). Where the interface has grown the core draws thin lines as filled strips
 * (proxy/uiscale.c, L), and d3dgl.dll cuts those, unlike lines and pictures, at the part of the window that can be seen (buffer + 0x20; all of it: + 0x28). In look 2 the small map stands beside
 * its parent, so nothing of it counts as seen and the frame was gone at 3840 x 2160 (28 December 2026). For these four lines all of the map's window counts */
static void *frame_old;
static void __fastcall frame_new(unsigned char *map)
{
	unsigned char *b = *(unsigned char **)(map + 0x184), *d = d3dgl();
	SR was;
	int all = look == 2 && placed && b && d && !IsBadWritePtr(b, 0x30) && *(unsigned char **)b == d + 0xE5C78;
	if (all) was = *(SR *)(b + 0x20), *(SR *)(b + 0x20) = *(SR *)(b + 0x28);
	((void(__fastcall *)(unsigned char *))frame_old)(map);
	if (all) *(SR *)(b + 0x20) = was;
}
#define GROUND_HOOKS {0x8C7F70, 6, frame_new, &frame_old, "WorldMap::draw_view_rect", 6, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8}}, \
	{0x8D3870, 5, prep_new, &prep_old, "WorldMap::prep_buffers", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}}, \
	{0x8CFC40, 5, ground_new, &ground_old, "WorldMapBackground::render", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}}, \
	{0x8D1070, 6, who_new, &who_old, "WorldMapFog::fill_colors_who", 6, {0x53, 0x8B, 0xDC, 0x83, 0xEC, 0x08}},
