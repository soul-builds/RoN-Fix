/* ------------------------------------------------------------------ the landscape (core v36): [display] Graphics=3
 * Included by gfxfix.c. IRoN's own drawing inside the game's picture, on this PC only and nothing in the simulation: fine structure
 * on the ground, the mountains and the snow, trees of IRoN's own with real shadows, darker corners where things touch, and a
 * camera that goes closer. The game still decides what is where: its trees are taken from its own calls, the ground keeps the colours,
 * roads, borders and shores the map maker gave it, and the fog of war stays the game's. Notes: reverse/graphics-engine.md, section 13.
 *
 * In the game's frame (exe Scene::render 0x8B3270):
 *   the trees in view      ObjectsOut::sort_trees calls draw_tree_shadow 0x905910 for each of them when the view moves: remembered here, not drawn;
 *                          draw_tree 0x905A10 (only where a map cell is not kept from before): not drawn; RTreeData::clear 0x9234F0: begin again
 *   the rares, the ruins   draw_good 0x8E9080 and draw_item 0x8E7300, each of them for every picture: remembered here, not drawn
 *   land_hills_draw        in place of the game's mountains (gfxhill.c)
 *   land_before_units      at draw_all_zoomed_in 0x655D80: everything flat is in the picture, no unit or building yet
 *   land_after_units       after pop_all_zoomed_in(1) 0x655E70: units and buildings are in
 * The art and every number of the look come from ronfix\land.irl (tools/gfx/land/make-land.py): made for IRoN by code, no picture of the
 * game's in it; only the mountains follow the game's sixteen rough forms, as they stand where the game's do. The shaders are finished bytecode
 * (gfxland_shaders.h): nothing is compiled while the game runs. Needs Direct3D 11.0.
 * A card that cannot keep up gets less, step by step (land_easier): a match must never stutter for this. */

#include "gfxland_shaders.h"

static int land_begin(unsigned char *sys);
static void hill_forget(void); /* gfxhill.c */
static void build_release(void), build_match(void); /* gfxbuild.c */
static void build_ruins(void);
static void build_forget(void);
static void unit_frame(void), unit_draw(void), unit_stop(void), unit_config(const char *ini); /* gfxunit.c */
static int unit_want;
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#define LX(va) (exe_base + ((DWORD)(va) - 0x400000u))
#define LP(p, o) (*(unsigned char **)((unsigned char *)(p) + (o)))
#define LI(p, o) (*(int *)((unsigned char *)(p) + (o)))
#define LF(p, o) (*(float *)((unsigned char *)(p) + (o)))
#define LAND_MAGIC 0x4E4C5249u /* "IRLN" */
#define LAND_VERSION 7u
#define LAND_TREES 8192
#define LAND_KINDS 6
#define LAND_NUMS 24 /* float4 per landscape, as in land.hlsl from `layer` on */

#define LAND_PICS 96
struct land_pic { float frame[4], shade[4], bark[4]; }; /* one tree in one turn: corner, width and depth of its picture; of its shadow's shape; colour of its bark (roots) */
struct land_kind { int pic, n_pic; float weight, snow, size, spread, tint[3][3]; };
struct land_set { char name[24]; float num[LAND_NUMS][4]; struct land_kind kind[LAND_KINDS]; };
struct land_tex { UINT fmt, size, high, layers, mips, off; };
enum { LX_GROUND, LX_ROCK, LX_RELIEF, LX_LEAF, LX_BARK, LX_NEAR, LX_SHADE, LX_HILL0, LX_HILL1, LX_HILL2, LX_RARE, LX_RFAR, LX_REARTH, LX_N }; /* the pictures: ground; rock and its relief; trees: sun and sky on the leaves, light on the bark and cover, how near, their shadow's shape; mountains (hills.py): sun and sky, how light the rock is and what can lie there, height and cover; rares (rares.py): how they look and cover, how far and the shadow around them, where it is earth and what lies open to the sky */
struct land_head { UINT magic, version, size, n_set, set_off, set_size, n_pic, pic_off, n_hill, hill_off, n_rare, rare_off; struct land_tex tex[LX_N]; };
struct land_rare { int good; float rect[4], frame[4], deep, wind; unsigned name; }; /* which of the game's goods (by its name: land_rare_numbers; LAND_RUINS: the ruins, which have none); where in the big picture; its lower left corner, width and height in the world; */
struct land_inst { float at[4], size[4], frame[4], shade[4]; unsigned tint, bark; };

enum { LS_VTREE, LS_VSHADOW, LS_VFULL, LS_VTILE, LS_VHILL, LS_VRARE, LS_VBUILD, LS_PTREE, LS_PSHADOW, LS_PHALF, LS_PGROUND, LS_PLAST, LS_PNEAR, LS_PDEPTH, LS_PSOFT, LS_PSMALL, LS_PLOW, LS_PKEEP, LS_PHILL, LS_PHILLDEPTH, LS_PRARE, LS_PRAREDEPTH, LS_PBUILD, LS_N };
enum { LT_HILL, LT_GAME, LT_HALF, LT_MAP, LT_GROUND, LT_TREES, LT_KEEP, LT_UNITS, LT_LAST, LT_N };
#define LAND_NEARBY(h) ((h) > 1700 ? 4u : 2u) /* PSnear looks at every second or fourth pixel: with more of them that is as fine */
#define LAND_HALF(h) ((h) > 1700 ? 4u : 2u)   /* ... and so is the small copy of the game's ground */
#define LQ_N 8 /* pictures whose times are waited for */

static struct {
	float v0[4], v1[4], v2[4], pr[4], pc[4], l0[4], l1[4], l2[4], sun[4], tone[4], shp[4], hm[4], opt[4], hill[4], num[LAND_NUMS][4];
} land_cb;
static struct {
	ID3D11Device *dev;
	int ok, failed;
	ID3D11VertexShader *vs[LS_PTREE];
	ID3D11PixelShader *ps[LS_N - LS_PTREE];
	ID3D11InputLayout *lay_tree, *lay_hill;
	ID3D11Buffer *cb, *inst, *rares, *hill_vb, *hill_ib;
	ID3D11ShaderResourceView *tex[LX_N], *map, *half, *height, *before, *near_, *near2, *near0, *hard, *need, *low[2], *rock;
	ID3D11RenderTargetView *half_rt, *near_rt, *near2_rt, *near0_rt, *hard_rt, *need_rt, *before_rt, *map_rt, *low_rt[2], *rock_rt;
	ID3D11Texture2D *height_t;
	ID3D11SamplerState *s_wrap, *s_clamp;
	ID3D11BlendState *b_off, *b_tree, *b_least, *b_two, *b_mul, *b_hill, *b_over;
	ID3D11DepthStencilState *d_on, *d_off, *d_look;
	ID3D11RasterizerState *r_none;
	ID3D11Query *q[LQ_N][LT_N + 2];
	UINT map_size, w, h;
} L;
#include "gfxhill.h"
static struct land_set land_sets[24];
static struct land_pic land_pics[LAND_PICS];
#define LAND_RARES 64  /* kinds */
#define LAND_RARE_N 512 /* in view */
#define LAND_RUINS 1000
static struct land_rare land_rares[LAND_RARES];
static struct { float at[3], lit; int kind; unsigned seen; } land_ra[LAND_RARE_N]; /* seen: in which picture last */
static int land_n_rare, land_ra_n, land_draw_rares = 1, land_ra_named; /* named: the game has been asked for their numbers in this match */
static unsigned land_ra_now = 1;
static double land_ra_t = -1e9; /* when our pass drew them last */
static int land_ra_asked, land_ra_had, land_ra_drew, land_told; /* rares and ruins the game asked for in this picture; in the last one, and how many of them were ours; pictures of this match until the log says so */
static int land_ra_warm; /* pictures in a row our pass had a part in: from the second on the game leaves the rares to it */
static int land_n_set, land_n_pic, land_set_i = -1;
#define LAND_MARKS 1024
static int land_mark_at[LAND_MARKS][2], land_mark_n, land_mark_by;
static void *land_set_at; /* the game's TileSetData land_set_i belongs to */
static char land_file[MAX_PATH];
static struct { float at[3], s, sz, seed, snow, lit; unsigned rgb; unsigned key; short pic, next; char mark; } land_tr[LAND_TREES];
static short land_cell[64 * 64], land_near_by[LAND_TREES]; /* the trees by where they stand, squares of 1024: for the buildings, which ask who stands in front of them */
static int land_n, land_dirty, land_stale, land_hooks, land_began, land_draw_trees = 1, land_said;
static struct { unsigned key; float lit; } land_lit[16384];
static float *land_hgt;
static int land_hc, land_hr, land_hrow;
static float land_seen_view[20], land_soft = .055f;
#define LAND_OFF 3
static int land_easy;     /* 0 everything; each step leaves something out (land_easier) */
static int land_dbg = -1; /* a test build's view of one thing */
static float land_tick, land_px;
static int land_begun; /* this picture's constants and targets are ready */

static void land_cpy(void *d, const void *s, int n)
{
	volatile unsigned *a = (volatile unsigned *)d;
	const unsigned *b = (const unsigned *)s;
	for (; n >= 4; n -= 4)
		*a++ = *b++;
	for (int i = 0; i < n; i++)
		((volatile unsigned char *)a)[i] = ((const unsigned char *)b)[i];
}
static void land_zero(void *d, int n)
{
	for (int i = 0; i < n; i++)
		((volatile unsigned char *)d)[i] = 0;
}
static float land_sqrt(float x)
{
	__asm__("sqrtss %0, %0" : "+x"(x));
	return x;
}
static float land_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float land_floor(float x)
{
	float i = (float)(int)x;
	return i > x ? i - 1 : i;
}
static float land_ceil(float x) { return -land_floor(-x); }
static unsigned land_mix(unsigned h)
{
	h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15, h *= 0x2c1b3c6du;
	return h ^ h >> 12;
}
static float land_noise(float x, float y) /* 0..1, smooth */
{
	float i = land_floor(x), j = land_floor(y), u = x - i, v = y - j, r[4];
	for (int k = 0; k < 4; k++)
		r[k] = (float)(land_mix((unsigned)((int)i + (k & 1)) * 73856093u ^ (unsigned)((int)j + (k >> 1)) * 19349663u) & 0xffff) / 65535.f;
	u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
	return (r[0] * (1 - u) + r[1] * u) * (1 - v) + (r[2] * (1 - u) + r[3] * u) * v;
}
static double land_now(void)
{
	static double q;
	LARGE_INTEGER t;
	if (q == 0)
		QueryPerformanceFrequency(&t), q = 1000.0 / (double)t.QuadPart;
	QueryPerformanceCounter(&t);
	return (double)t.QuadPart * q;
}

/* ---- times: what our passes cost the card, and the whole frame */
static int land_qi, land_qused[LQ_N], land_tn;
static float land_t[LT_N], land_ms, land_frame; /* smoothed */
static float land_behind; /* how often the card is not done with a picture when the next one's landscape begins: near 1 = the card holds the frames up */
static double land_last_t, land_wait_until, land_slow, land_fine; /* ... since when the frames are slow, or fast */
static int land_taken; /* steps taken back */
#ifdef LAND_DEV
static double land_tsum[LT_N];
static int land_tcount;
static double land_cpu_sum;
/* the game's own share: from one Present to the landscape, from the landscape to the last pass, from there to the next Present */
static ID3D11Query *land_gq[8][10];
static int land_gi, land_gn;
static double land_gsum[10];
static void land_game_mark(ID3D11DeviceContext *cx, int k)
{
	if (land_gq[land_gi][k])
		ID3D11DeviceContext_End(cx, (ID3D11Asynchronous *)land_gq[land_gi][k]);
}
static void land_game_mark6(ID3D11DeviceContext *cx, int k) { land_game_mark(cx, k + 3); }
#else
#define land_game_mark(cx, k)
#endif
static void land_time_begin(ID3D11DeviceContext *cx)
{
	UINT64 t[LT_N + 1];
	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
	if (!L.q[0][0])
		for (int i = 0; i < LQ_N; i++)
			for (int k = 0; k < LT_N + 2; k++) {
				D3D11_QUERY_DESC d = {k ? D3D11_QUERY_TIMESTAMP : D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
				if (FAILED(ID3D11Device_CreateQuery(L.dev, &d, &L.q[i][k]))) {
					L.failed = 1;
					return;
				}
			}
	if (land_qused[land_qi])
		land_behind += ((ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)L.q[land_qi][LT_N + 1], &t[0], 8, 1) != S_OK) - land_behind) * .03f;
	land_qi = (land_qi + 1) % LQ_N;
	/* never more than two pictures waiting for the card: Windows' own limit is three, but not in every window (none at all in one that is not
	 * shown: 30 pictures, half a second between the mouse and what is seen, and no times ever). It costs nothing: the card is busy meanwhile. */
	int old = (land_qi + LQ_N - 3) % LQ_N;
	if (land_qused[old] && !gp_paced) {
		double from = land_now();
		while (ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)L.q[old][LT_N + 1], &t[0], 8, 0) == S_FALSE && land_now() - from < 100)
			Sleep(1);
	}
	if (land_qused[land_qi] && ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)L.q[land_qi][0], &dj, sizeof dj, 1) == S_OK && !dj.Disjoint && dj.Frequency) {
		int ok = 1;
		for (int k = 0; k <= LT_N; k++)
			ok &= ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)L.q[land_qi][k + 1], &t[k], 8, 1) == S_OK;
		if (ok) {
			float all = 0, f = 1000.f / (float)(LONGLONG)dj.Frequency;
			for (int k = 0; k < LT_N; k++) {
				land_t[k] = (float)(LONGLONG)(t[k + 1] - t[k]) * f;
				all += k == LT_UNITS || k == LT_GAME ? 0 : land_t[k];
#ifdef LAND_DEV
				land_tsum[k] += land_t[k];
#endif
			}
#ifdef LAND_DEV
			land_tcount++;
#endif
			land_ms = land_tn++ ? land_ms * .95f + all * .05f : all;
		}
	}
	ID3D11DeviceContext_Begin(cx, (ID3D11Asynchronous *)L.q[land_qi][0]);
	ID3D11DeviceContext_End(cx, (ID3D11Asynchronous *)L.q[land_qi][1]);
	land_qused[land_qi] = 0;
}
static void land_mark(ID3D11DeviceContext *cx, int k) { ID3D11DeviceContext_End(cx, (ID3D11Asynchronous *)L.q[land_qi][k + 2]); }

/* ---- IRoN's objects on the card */
static void land_release(void)
{
	/* every pointer between dev and map_size */
	gfx_g.only = NULL;
	build_release();
	GFX_REL(L.lay_tree);
	for (int i = 0; i < LS_PTREE; i++)
		GFX_REL(L.vs[i]);
	for (int i = 0; i < LS_N - LS_PTREE; i++)
		GFX_REL(L.ps[i]);
	GFX_REL(L.lay_hill); GFX_REL(L.hill_vb); GFX_REL(L.hill_ib); GFX_REL(L.rock); GFX_REL(L.rock_rt); GFX_REL(L.b_hill);
	GFX_REL(L.cb); GFX_REL(L.inst); GFX_REL(L.rares); GFX_REL(L.b_over);
	for (int i = 0; i < LX_N; i++)
		GFX_REL(L.tex[i]);
	GFX_REL(L.map); GFX_REL(L.half); GFX_REL(L.height); GFX_REL(L.before); GFX_REL(L.half_rt); GFX_REL(L.near_); GFX_REL(L.near_rt); GFX_REL(L.near2); GFX_REL(L.near2_rt); GFX_REL(L.near0); GFX_REL(L.near0_rt); GFX_REL(L.hard); GFX_REL(L.hard_rt); GFX_REL(L.need); GFX_REL(L.need_rt); GFX_REL(L.low[0]); GFX_REL(L.low[1]); GFX_REL(L.low_rt[0]); GFX_REL(L.low_rt[1]); GFX_REL(L.map_rt); GFX_REL(L.before_rt); GFX_REL(L.height_t);
	GFX_REL(L.s_wrap); GFX_REL(L.s_clamp); GFX_REL(L.b_off); GFX_REL(L.b_tree); GFX_REL(L.b_least); GFX_REL(L.b_two); GFX_REL(L.b_mul); GFX_REL(L.d_on); GFX_REL(L.d_off); GFX_REL(L.d_look); GFX_REL(L.r_none);
	for (int i = 0; i < LQ_N; i++)
		for (int k = 0; k < LT_N + 2; k++)
			GFX_REL(L.q[i][k]);
	land_zero(&L, sizeof L);
	land_zero(land_qused, sizeof land_qused);
	land_dirty = 1, land_hc = 0;
}
static ID3D11Buffer *land_buf(UINT size, UINT bind, int dyn, const void *init)
{
	D3D11_BUFFER_DESC d = {size, dyn ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT, bind, dyn ? D3D11_CPU_ACCESS_WRITE : 0, 0, 0};
	D3D11_SUBRESOURCE_DATA s = {init, 0, 0};
	ID3D11Buffer *b = NULL;
	return FAILED(ID3D11Device_CreateBuffer(L.dev, &d, init ? &s : NULL, &b)) ? NULL : b;
}
/* what the trees leave of the sun's light, seen from the sun; the smallest value of each kind wins, so nothing has to be sorted */
static int land_map_make(UINT size)
{
	D3D11_TEXTURE2D_DESC td = {size, size, 1, 1, DXGI_FORMAT_R16G16B16A16_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
	ID3D11Texture2D *t = NULL;
	GFX_REL(L.map); GFX_REL(L.map_rt);
	L.map_size = 0;
	if (FAILED(ID3D11Device_CreateTexture2D(L.dev, &td, NULL, &t)))
		return 0;
	int ok = SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.map_rt)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.map));
	GFX_REL(t);
	L.map_size = ok ? size : 0;
	land_seen_view[0] = 1e30f; /* draw it again */
	return ok;
}
static int land_states(void)
{
	D3D11_SAMPLER_DESC a;
	D3D11_BLEND_DESC bd;
	D3D11_DEPTH_STENCIL_DESC ds;
	D3D11_RASTERIZER_DESC r;
	int ok = 1;
	land_zero(&a, sizeof a), land_zero(&bd, sizeof bd), land_zero(&ds, sizeof ds), land_zero(&r, sizeof r);
	a.Filter = D3D11_FILTER_ANISOTROPIC, a.AddressU = a.AddressV = a.AddressW = D3D11_TEXTURE_ADDRESS_WRAP, a.MipLODBias = -.5f, a.MaxAnisotropy = 3, a.MaxLOD = 99, a.ComparisonFunc = D3D11_COMPARISON_NEVER;
	ok &= SUCCEEDED(ID3D11Device_CreateSamplerState(L.dev, &a, &L.s_wrap));
	a.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, a.AddressU = a.AddressV = a.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, a.MipLODBias = 0;
	ok &= SUCCEEDED(ID3D11Device_CreateSamplerState(L.dev, &a, &L.s_clamp));
	bd.RenderTarget[0].RenderTargetWriteMask = 7, bd.RenderTarget[0].SrcBlend = bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	bd.RenderTarget[0].DestBlend = bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO, bd.RenderTarget[0].BlendOp = bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	ok &= SUCCEEDED(ID3D11Device_CreateBlendState(L.dev, &bd, &L.b_off));
	bd.RenderTarget[0].BlendEnable = TRUE, bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ZERO, bd.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_COLOR;
	bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO, bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	ok &= SUCCEEDED(ID3D11Device_CreateBlendState(L.dev, &bd, &L.b_mul));
	bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE, bd.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_ALPHA; /* rgb + a * what is there: two whole colours would take this pass a third longer */
	ok &= SUCCEEDED(ID3D11Device_CreateBlendState(L.dev, &bd, &L.b_two));
	bd.RenderTarget[0].DestBlend = D3D11_BLEND_SRC1_COLOR; /* the rares: here two whole colours are worth it, they are small */
	ok &= SUCCEEDED(ID3D11Device_CreateBlendState(L.dev, &bd, &L.b_over));
	bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA, bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	ok &= SUCCEEDED(ID3D11Device_CreateBlendState(L.dev, &bd, &L.b_tree));
	bd.RenderTarget[0].RenderTargetWriteMask = 15, bd.RenderTarget[0].SrcBlend = bd.RenderTarget[0].DestBlend = bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	bd.RenderTarget[0].BlendOp = bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MIN;
	ok &= SUCCEEDED(ID3D11Device_CreateBlendState(L.dev, &bd, &L.b_least));
	bd.IndependentBlendEnable = TRUE, bd.RenderTarget[1] = bd.RenderTarget[0], bd.RenderTarget[1].BlendOp = bd.RenderTarget[1].BlendOpAlpha = D3D11_BLEND_OP_MAX;
	bd.RenderTarget[0].RenderTargetWriteMask = 7, bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA, bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA, bd.RenderTarget[0].BlendOp = bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	ok &= SUCCEEDED(ID3D11Device_CreateBlendState(L.dev, &bd, &L.b_hill)); /* the mountains: over what is there; in the second picture the most of each */
	ds.DepthEnable = TRUE, ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, ds.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok &= SUCCEEDED(ID3D11Device_CreateDepthStencilState(L.dev, &ds, &L.d_on));
	ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	ok &= SUCCEEDED(ID3D11Device_CreateDepthStencilState(L.dev, &ds, &L.d_look));
	ds.DepthEnable = FALSE;
	ok &= SUCCEEDED(ID3D11Device_CreateDepthStencilState(L.dev, &ds, &L.d_off));
	r.FillMode = D3D11_FILL_SOLID, r.CullMode = D3D11_CULL_NONE, r.DepthClipEnable = TRUE;
	ok &= SUCCEEDED(ID3D11Device_CreateRasterizerState(L.dev, &r, &L.r_none));
	return ok;
}
static int land_shaders(const unsigned *len, const unsigned char *code)
{
	const unsigned char *vtree = code, *vhill = code;
	for (int i = 0; i < LS_VHILL; i++)
		vhill += len[i];
	int ok = 1;
	for (int i = 0; i < LS_PTREE; i++)
		GFX_REL(L.vs[i]);
	for (int i = 0; i < LS_N - LS_PTREE; i++)
		GFX_REL(L.ps[i]);
	for (int i = 0; i < LS_N; code += len[i], i++)
		ok &= i < LS_PTREE ? SUCCEEDED(ID3D11Device_CreateVertexShader(L.dev, code, len[i], NULL, &L.vs[i])) : SUCCEEDED(ID3D11Device_CreatePixelShader(L.dev, code, len[i], NULL, &L.ps[i - LS_PTREE]));
	static const D3D11_INPUT_ELEMENT_DESC e[] = {
	    {"I", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1}, {"I", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	    {"I", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1}, {"I", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	    {"I", 4, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1}, {"I", 5, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 68, D3D11_INPUT_PER_INSTANCE_DATA, 1}};
	if (!L.lay_tree)
		ok &= SUCCEEDED(ID3D11Device_CreateInputLayout(L.dev, e, 6, vtree, len[0], &L.lay_tree));
	static const D3D11_INPUT_ELEMENT_DESC m[] = {
	    {"I", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"I", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0}};
	if (!L.lay_hill)
		ok &= SUCCEEDED(ID3D11Device_CreateInputLayout(L.dev, m, 2, vhill, len[LS_VHILL], &L.lay_hill));
	return ok;
}
static int land_inside(const struct land_head *h, UINT off, UINT n, UINT size) { return off <= h->size && size && n <= (h->size - off) / size; }
static int land_texture(const unsigned char *b, const struct land_head *h, int k)
{
	const struct land_tex *x = &h->tex[k];
	D3D11_TEXTURE2D_DESC d = {x->size, x->high, x->mips, x->layers, (DXGI_FORMAT)x->fmt, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
	static D3D11_SUBRESOURCE_DATA s[LAND_PICS * 12];
	UINT bytes = x->fmt == DXGI_FORMAT_BC4_UNORM ? 8 : 16;
	ID3D11Texture2D *t = NULL;
	UINT at = x->off, n = 0;
	if ((x->fmt != DXGI_FORMAT_BC7_UNORM && x->fmt != DXGI_FORMAT_BC5_UNORM && x->fmt != DXGI_FORMAT_BC4_UNORM) || x->layers < 1 || x->layers > LAND_PICS || (k >= LX_HILL0 ? x->layers != 1 : k >= LX_LEAF && x->layers != h->n_pic) || x->mips < 1 || x->mips > 12 || x->size > 4096 || x->high > 8192 || (x->size >> (x->mips - 1)) < 1 || (x->high >> (x->mips - 1)) < 1)
		return 0;
	for (UINT i = 0; i < x->layers; i++)
		for (UINT m = 0; m < x->mips; m++) {
			UINT w = ((x->size >> m) + 3) >> 2, z = w * (((x->high >> m) + 3) >> 2) * bytes;
			if (!land_inside(h, at, z, 1))
				return 0;
			s[n].pSysMem = b + at, s[n].SysMemPitch = w * bytes, s[n++].SysMemSlicePitch = 0, at += z;
		}
	if (FAILED(ID3D11Device_CreateTexture2D(L.dev, &d, s, &t)))
		return 0;
	GFX_REL(L.tex[k]);
	int ok = SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.tex[k]));
	GFX_REL(t);
	return ok;
}
static const char *land_why = "";
/* ronfix\land.irl: checked, then the numbers into land_sets / land_pics and, with a device, the art to the card */
static int land_art(void)
{
	HANDLE f = CreateFileA(land_file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL), m;
	const unsigned char *b;
	int ok = 0;
	land_why = "ronfix\\land.irl is missing";
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	UINT size = GetFileSize(f, NULL);
	m = size > sizeof(struct land_head) && size < 0x10000000 ? CreateFileMappingA(f, NULL, PAGE_READONLY, 0, 0, NULL) : NULL;
	b = m ? MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0) : NULL;
	const struct land_head *h = (const struct land_head *)b;
	land_why = "ronfix\\land.irl is not the file this version of IRoN needs";
	if (b && h->magic == LAND_MAGIC && h->version == LAND_VERSION && h->size == size && h->set_size == sizeof(struct land_set) && h->n_set <= 24 && h->n_pic <= LAND_PICS &&
	    land_inside(h, h->set_off, h->n_set, sizeof(struct land_set)) && land_inside(h, h->pic_off, h->n_pic, sizeof(struct land_pic)) &&
	    h->n_rare <= LAND_RARES && land_inside(h, h->rare_off, h->n_rare, sizeof(struct land_rare)) && h->n_hill == LAND_FORMS && land_inside(h, h->hill_off, LAND_FORMS, sizeof(struct land_hill))) {
		ok = 1;
		land_n_set = (int)h->n_set, land_n_pic = (int)h->n_pic;
		land_cpy(land_sets, b + h->set_off, land_n_set * (int)sizeof(struct land_set));
		land_cpy(land_pics, b + h->pic_off, land_n_pic * (int)sizeof(struct land_pic));
		land_cpy(land_hill, b + h->hill_off, LAND_FORMS * (int)sizeof(struct land_hill));
		land_n_rare = (int)h->n_rare;
		land_cpy(land_rares, b + h->rare_off, land_n_rare * (int)sizeof(struct land_rare)), land_ra_named = 0;
		for (int i = 0; i < LAND_FORMS; i++)
			ok &= land_hill[i].nx > 0 && land_hill[i].ny > 0 && land_hill[i].nx <= 64 && land_hill[i].ny <= 64 && land_hill[i].px > 0;
		HL.of = NULL;
		for (int i = 0; i < land_n_set; i++)
			for (int k = 0; k < LAND_KINDS; k++) {
				struct land_kind *e = &land_sets[i].kind[k];
				ok &= e->pic >= 0 && e->n_pic >= 0 && e->pic <= land_n_pic && e->n_pic <= land_n_pic - e->pic;
			}
		if (ok && L.dev) {
			land_why = "Direct3D could not make an object";
			for (int k = 0; k < LX_N; k++)
				ok = ok && land_texture(b, h, k);
		}
	}
	if (b)
		UnmapViewOfFile(b);
	if (m)
		CloseHandle(m);
	CloseHandle(f);
	land_set_at = NULL, land_set_i = -1, land_stale = 1;
	return ok;
}
static int land_make(void)
{
	double t0 = land_now();
	land_why = "Direct3D 11.0 is needed";
	if (ID3D11Device_GetFeatureLevel(L.dev) < D3D_FEATURE_LEVEL_11_0 || !land_art())
		return 0;
	land_why = "Direct3D could not make an object";
	L.cb = land_buf(sizeof land_cb, D3D11_BIND_CONSTANT_BUFFER, 0, NULL);
	L.inst = land_buf(LAND_TREES * sizeof(struct land_inst), D3D11_BIND_VERTEX_BUFFER, 1, NULL);
	L.rares = land_buf(LAND_RARE_N * sizeof(struct land_inst), D3D11_BIND_VERTEX_BUFFER, 1, NULL);
	if (!L.cb || !L.inst || !L.rares || !land_states() || !land_shaders(land_cs_len, land_cs) || !land_map_make(land_easy < 2 ? 2048 : 1024))
		return 0;
	logline("GFX landscape: ready in %d ms, %d landscapes, %d pictures of trees, %d of rares", (int)(land_now() - t0), land_n_set, land_n_pic, land_n_rare);
	return 1;
}

/* ---- the card's settings as the game has them, put back afterwards (its layer remembers what it set and would not set it again) */
static struct {
	ID3D11RenderTargetView *rt[4];
	ID3D11DepthStencilView *ds;
	D3D11_VIEWPORT vp[2];
	UINT nvp, bm, sr, st[2], of[2], io;
	D3D11_RECT sc[2];
	UINT nsc;
	ID3D11RasterizerState *rs;
	ID3D11BlendState *bs;
	float bf[4];
	ID3D11DepthStencilState *dss;
	ID3D11InputLayout *il;
	ID3D11Buffer *vb[2], *ib, *vcb[2], *pcb[2];
	DXGI_FORMAT ifm;
	D3D11_PRIMITIVE_TOPOLOGY tp;
	ID3D11VertexShader *vs;
	ID3D11PixelShader *ps;
	ID3D11GeometryShader *gs;
	ID3D11ShaderResourceView *psr[11], *vsr[11];
	ID3D11SamplerState *pss[3], *vss[3];
} LV;
static void land_save(ID3D11DeviceContext *cx)
{
	land_zero(&LV, sizeof LV);
	ID3D11DeviceContext_OMGetRenderTargets(cx, 4, LV.rt, &LV.ds);
	LV.nvp = 2, ID3D11DeviceContext_RSGetViewports(cx, &LV.nvp, LV.vp);
	LV.nsc = 2, ID3D11DeviceContext_RSGetScissorRects(cx, &LV.nsc, LV.sc);
	ID3D11DeviceContext_RSGetState(cx, &LV.rs);
	ID3D11DeviceContext_OMGetBlendState(cx, &LV.bs, LV.bf, &LV.bm);
	ID3D11DeviceContext_OMGetDepthStencilState(cx, &LV.dss, &LV.sr);
	ID3D11DeviceContext_IAGetInputLayout(cx, &LV.il);
	ID3D11DeviceContext_IAGetVertexBuffers(cx, 0, 2, LV.vb, LV.st, LV.of);
	ID3D11DeviceContext_IAGetIndexBuffer(cx, &LV.ib, &LV.ifm, &LV.io);
	ID3D11DeviceContext_IAGetPrimitiveTopology(cx, &LV.tp);
	ID3D11DeviceContext_VSGetShader(cx, &LV.vs, NULL, NULL);
	ID3D11DeviceContext_PSGetShader(cx, &LV.ps, NULL, NULL);
	ID3D11DeviceContext_GSGetShader(cx, &LV.gs, NULL, NULL);
	ID3D11DeviceContext_VSGetConstantBuffers(cx, 0, 2, LV.vcb);
	ID3D11DeviceContext_PSGetConstantBuffers(cx, 0, 2, LV.pcb);
	ID3D11DeviceContext_PSGetShaderResources(cx, 0, 11, LV.psr);
	ID3D11DeviceContext_VSGetShaderResources(cx, 0, 11, LV.vsr);
	ID3D11DeviceContext_PSGetSamplers(cx, 0, 3, LV.pss);
	ID3D11DeviceContext_VSGetSamplers(cx, 0, 3, LV.vss);
}
static void land_unbind(ID3D11DeviceContext *cx)
{
	static ID3D11ShaderResourceView *const none[11];
	ID3D11DeviceContext_VSSetShaderResources(cx, 0, 11, none), ID3D11DeviceContext_PSSetShaderResources(cx, 0, 11, none);
}
static void land_back(ID3D11DeviceContext *cx)
{
	land_unbind(cx);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 4, LV.rt, LV.ds);
	ID3D11DeviceContext_RSSetViewports(cx, LV.nvp, LV.vp);
	ID3D11DeviceContext_RSSetScissorRects(cx, LV.nsc, LV.sc);
	ID3D11DeviceContext_RSSetState(cx, LV.rs);
	ID3D11DeviceContext_OMSetBlendState(cx, LV.bs, LV.bf, LV.bm);
	ID3D11DeviceContext_OMSetDepthStencilState(cx, LV.dss, LV.sr);
	ID3D11DeviceContext_IASetInputLayout(cx, LV.il);
	ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 2, LV.vb, LV.st, LV.of);
	ID3D11DeviceContext_IASetIndexBuffer(cx, LV.ib, LV.ifm, LV.io);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, LV.tp);
	ID3D11DeviceContext_VSSetShader(cx, LV.vs, NULL, 0);
	ID3D11DeviceContext_PSSetShader(cx, LV.ps, NULL, 0);
	ID3D11DeviceContext_GSSetShader(cx, LV.gs, NULL, 0);
	ID3D11DeviceContext_VSSetConstantBuffers(cx, 0, 2, LV.vcb);
	ID3D11DeviceContext_PSSetConstantBuffers(cx, 0, 2, LV.pcb);
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 11, LV.psr);
	ID3D11DeviceContext_VSSetShaderResources(cx, 0, 11, LV.vsr);
	ID3D11DeviceContext_PSSetSamplers(cx, 0, 3, LV.pss);
	ID3D11DeviceContext_VSSetSamplers(cx, 0, 3, LV.vss);
	for (int i = 0; i < 4; i++)
		GFX_REL(LV.rt[i]);
	for (int i = 0; i < 2; i++) {
		GFX_REL(LV.vb[i]); GFX_REL(LV.vcb[i]); GFX_REL(LV.pcb[i]);
	}
	for (int i = 0; i < 11; i++) {
		GFX_REL(LV.psr[i]); GFX_REL(LV.vsr[i]);
	}
	for (int i = 0; i < 3; i++) {
		GFX_REL(LV.pss[i]); GFX_REL(LV.vss[i]);
	}
	GFX_REL(LV.ds); GFX_REL(LV.rs); GFX_REL(LV.bs); GFX_REL(LV.dss); GFX_REL(LV.il); GFX_REL(LV.ib); GFX_REL(LV.vs); GFX_REL(LV.ps); GFX_REL(LV.gs);
}
/* d3dgl keeps draws back to send them together: out with them, before ours come between */
static void land_flush(void)
{
	void *c = *(void **)GFX_D3(0x100fb39c);
	if (c)
		((void(__attribute__((thiscall)) *)(void *))GFX_D3(0x1002be40))(c);
}

/* ---- which landscape, and what grows there */
static int land_same(const WCHAR *a, const char *b)
{
	for (; *a && *b; a++, b++)
		if ((*a >= 'A' && *a <= 'Z' ? *a + 32 : *a) != (*b >= 'A' && *b <= 'Z' ? *b + 32 : *b))
			return 0;
	return !*a && !*b;
}
static const WCHAR *land_set_name(const unsigned char *t)
{
	const unsigned char *guts = LP(t, 0);
	/* a String: its text, or shared text behind a second pointer */
	return !*(unsigned short *)(t + 4) && guts ? *(const WCHAR **)guts + *(unsigned short *)(t + 6) : (const WCHAR *)guts;
}
static const struct land_set *land_now_set(void)
{
	unsigned char *t = *(unsigned char **)LX(0x00e885f0);
	if (t && t != land_set_at) {
		const WCHAR *n = land_set_name(t);
		land_set_at = t, land_set_i = -1;
		for (int i = 0; n && i < land_n_set; i++)
			if (land_same(n, land_sets[i].name))
				land_set_i = i;
		logline("GFX landscape: %ls%s", n ? n : L"?", land_set_i < 0 ? " is not known to IRoN: drawn like the first of its list" : "");
		if (land_set_i < 0)
			land_set_i = 0;
	}
	return land_set_i >= 0 && land_set_i < land_n_set ? &land_sets[land_set_i] : NULL;
}

/* ---- trees */
static int land_on(void) { return gfx_level == GFX_LAND && L.ok; }
static int land_own_trees(void) { return land_on() && land_draw_trees; }
static float land_light(const float *at)
{
	unsigned char *w = *(unsigned char **)LX(0x00c061d0), *g = *(unsigned char **)LX(0x00c061e8), *con = *(unsigned char **)LX(0x00c06210);
	if (!w || !g || !con)
		return 1;
	/* as RTreeData::adjust_tree_colors asks */
	unsigned short f = *(unsigned short *)(g + LI(con, 0x2a0) * 0x8c + 0x74);
	if ((g[0x820] & 0x42) || ((f & 0x1d0) && !((g[0x820] & 4) && (g[0x20] & 0x80))))
		return 1;
	int x = (int)at[0] / 384, y = (int)at[1] / 384;
	return ((unsigned char(__attribute__((thiscall)) *)(void *, int *, int *, int))LX(0x006b55c0))(w, &x, &y, LI(con, 0x298)) ? 1.f : .37f;
}
/* What was remembered belongs to one match. The game's own lists are what counts: the trees, rares and tiles it names while it draws; the mountains and the land
   are compared with it before every picture. But whatever is kept from one picture to the next has to go when the next one shows another match (the ghost
   mountains of 2026-12-25): another map, a recording that jumped back, a saved game. */
static struct { const void *world, *set; int c, r, frame; unsigned name; double t; } land_was;
static int land_cleared; /* the game has emptied its list of trees since the last picture: ours is as new as its own */
static void land_match(void)
{
	const unsigned char *w = *(unsigned char **)LX(0x00c061d0), *rec = *(unsigned char **)LX(0x00c061ec), *t = *(unsigned char **)LX(0x00e885f0);
	int c = w ? LI(w, 0) : 0, r = w ? LI(w, 4) : 0, f = rec ? LI(rec, 0x550) : 0;
	unsigned name = 0;
	double now = land_now();
	if (t) {
		const WCHAR *n = land_set_name(t);
		for (int i = 0; n && n[i] && i < 64; i++)
			name = land_mix(name * 31 + n[i]);
	}
	int other = w != land_was.world || t != land_was.set || c != land_was.c || r != land_was.r || name != land_was.name || f < land_was.frame;
	int maybe = !other && now - land_was.t > 1000 && f > land_was.frame + 5; /* a saved game of the same map, or only a window that was away */
	land_was.world = w, land_was.set = t, land_was.c = c, land_was.r = r, land_was.frame = f, land_was.name = name, land_was.t = now;
	if (other || maybe) {
		land_set_at = NULL, land_hc = 0, land_ra_n = land_ra_warm = land_ra_named = land_told = 0;
		hill_forget(), build_match();
		build_forget();
		land_zero(land_lit, sizeof land_lit);
		if (!land_cleared) {
			land_stale = 1; /* ask for the trees again */
			if (other)
				land_n = land_mark_n = 0, land_dirty |= 5;
		}
	}
	land_cleared = 0;
}
static void land_tree(const unsigned char *ch)
{
	const struct land_set *s = land_now_set();
	const float *p = (const float *)(ch + 0x2c);
	if (!s)
		return;
	if (land_n >= LAND_TREES) {
		static int said;
		if (!said++)
			logline("GFX landscape: more than %d trees in view: the rest is not drawn", LAND_TREES);
		return;
	}
	unsigned h = land_mix((unsigned)((int)p[0] * 7919 ^ (int)p[1] * 104729)), h2 = land_mix(h + 1);
	/* kinds stand together: which one grows here changes slowly over the land */
	float sum = 0, r;
	for (int i = 0; i < LAND_KINDS; i++)
		sum += s->kind[i].weight;
	r = (land_noise(p[0] / 2600 + 9, p[1] / 2600 + 9) * 1.6f - .3f) * .6f + (float)(h & 1023) / 1024 * .4f;
	r = (r < 0 ? 0 : r > .999f ? .999f : r) * sum;
	int k = 0;
	while (k < LAND_KINDS - 1 && (r -= s->kind[k].weight) >= 0)
		k++;
	const struct land_kind *d = &s->kind[k];
	if (!d->n_pic)
		return;
	float a = (float)(h >> 10 & 255) / 255, b = (float)(h >> 18 & 255) / 255, t = (float)(h2 & 1023) / 1023 * 2;
	int c0 = t < 1 ? 0 : 1;
	unsigned rgb = 0;
	t -= (float)c0;
	for (int c = 0; c < 3; c++) {
		float v = d->tint[c0][c] * (1 - t) + d->tint[c0 + 1][c] * t;
		rgb |= (unsigned)(land_sqrt(v < 0 ? 0 : v > 1 ? 1 : v) * 255.f) << 8 * c;
	}
	int i = land_n++;
	for (int c = 0; c < 3; c++)
		land_tr[i].at[c] = p[c];
	land_tr[i].seed = (float)(h2 >> 20 & 1023) / 1023;
	land_tr[i].s = d->size * (1 + d->spread * (a * 2 - 1)), land_tr[i].sz = d->size * (1 + d->spread * ((a * .5f + b * .5f) * 2 - 1));
	land_tr[i].snow = d->snow, land_tr[i].rgb = rgb, land_tr[i].pic = (short)(d->pic + (int)(h2 >> 5) % d->n_pic);
	land_tr[i].key = h ? h : 1;
	land_tr[i].lit = land_lit[h & 16383].key == land_tr[i].key ? land_lit[h & 16383].lit : land_light(p);
	land_dirty = 1;
}
/* The trees a woodcutter's camp would cover, or the one that is selected does: RTreeData::adjust_tree_colors 0x9236F0(tiles, colour, -) is called for every
   picture, its last call (ObjectsOut::sort_trees) with all of those tiles or none, and gives their trees more green by an amount that comes and goes. */
static int land_marked(const float *at)
{
	int x = (int)at[0] / 192, y = (int)at[1] / 192; /* as TreeTransformMethod::execute has it */
	for (int i = 0; i < land_mark_n; i++)
		if (land_mark_at[i][0] == x && land_mark_at[i][1] == y)
			return 1;
	return 0;
}
void __cdecl land_marks(const int *arg)
{
	const int *l = (const int *)arg[1];
	int n = l ? l[1] : 0, by = (int)(arg[2] >> 8 & 255) - 128, was = land_mark_n;
	const int *at = n > 0 ? (const int *)l[4] : 0;
	n = !at || n < 0 ? 0 : n > LAND_MARKS ? LAND_MARKS : n;
	int new = n != was;
	for (int i = 0; i < n; i++)
		if (land_mark_at[i][0] != at[2 * i] || land_mark_at[i][1] != at[2 * i + 1])
			land_mark_at[i][0] = at[2 * i], land_mark_at[i][1] = at[2 * i + 1], new = 1;
	land_mark_n = n;
	if (new || (n && by != land_mark_by))
		land_dirty |= 2 | (new ? 4 : 0);
	land_mark_by = by;
}
static void land_fill(struct land_inst *e, int i)
{
	const struct land_pic *c = &land_pics[land_tr[i].pic];
	e->at[0] = land_tr[i].at[0], e->at[1] = land_tr[i].at[1], e->at[2] = land_tr[i].at[2], e->at[3] = (float)land_tr[i].pic;
	e->size[0] = land_tr[i].s, e->size[1] = land_tr[i].sz, e->size[2] = land_tr[i].seed, e->size[3] = land_tr[i].snow;
	for (int j = 0; j < 4; j++)
		e->frame[j] = c->frame[j], e->shade[j] = c->shade[j];
	e->tint = land_tr[i].rgb | (unsigned)(land_tr[i].lit * 255.f) << 24;
	e->bark = (unsigned)(c->bark[0] * 255.f) | (unsigned)(c->bark[1] * 255.f) << 8 | (unsigned)(c->bark[2] * 255.f) << 16 |
	          (land_tr[i].mark && land_mark_by > 0 ? (unsigned)land_mark_by << 24 : 0);
}
static int land_square(float x, float y) { return ((int)x >> 10 & 63) * 64 + ((int)y >> 10 & 63); }
static void land_places(void)
{
	for (int k = 0; k < 64 * 64; k++)
		((volatile short *)land_cell)[k] = -1;
	for (int i = 0; i < land_n; i++) {
		int k = land_square(land_tr[i].at[0], land_tr[i].at[1]);
		land_near_by[i] = land_cell[k], land_cell[k] = (short)i;
	}
}
/* the list to the card, the farthest first; the fog's light moves slowly to where the game says */
static void land_send_trees(ID3D11DeviceContext *cx, float dt)
{
	static int turn;
	turn = (turn + 1) & 7;
	for (int i = 0; i < land_n; i++) {
		static float want[LAND_TREES];
		if (land_dirty || (i & 7) == turn)
			want[i] = land_light(land_tr[i].at);
		float d = want[i] - land_tr[i].lit, m = dt * 1.5f;
		if (d != 0) {
			land_tr[i].lit = d > m ? land_tr[i].lit + m : d < -m ? land_tr[i].lit - m : want[i];
			land_lit[land_tr[i].key & 16383].key = land_tr[i].key, land_lit[land_tr[i].key & 16383].lit = land_tr[i].lit;
			land_dirty |= 2;
		}
	}
	if (!land_dirty)
		return;
	if (land_dirty & 1)
		land_places();
	if (land_dirty & 5) /* other trees or other tiles */
		for (int i = 0; i < land_n; i++)
			land_tr[i].mark = land_mark_n && land_marked(land_tr[i].at);
	D3D11_MAPPED_SUBRESOURCE m;
	if (FAILED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)L.inst, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
		return;
	/* sorted by how far they stand: into 1024 drawers over the depth of this view, then drawer by drawer */
	static short head[1024];
	float lo = 1e30f, hi = -1e30f;
	for (int i = 0; i < land_n; i++) {
		float z = land_dot(land_cb.v2, land_tr[i].at);
		lo = z < lo ? z : lo, hi = z > hi ? z : hi;
	}
	for (int k = 0; k < 1024; k++)
		((volatile short *)head)[k] = -1;
	for (int i = 0; i < land_n; i++) {
		int k = (int)((hi - land_dot(land_cb.v2, land_tr[i].at)) / (hi - lo + 1) * 1023.f);
		land_tr[i].next = head[k], head[k] = (short)i;
	}
	struct land_inst *e = m.pData;
	for (int k = 0; k < 1024; k++)
		for (int i = head[k]; i >= 0; i = land_tr[i].next, e++)
			land_fill(e, i);
	ID3D11DeviceContext_Unmap(cx, (ID3D11Resource *)L.inst, 0);
	if (land_dirty & 1)
		land_seen_view[0] = 1e30f; /* other trees: other shadows */
	land_dirty = 0;
}
static void land_draw(ID3D11DeviceContext *cx)
{
	UINT st = sizeof(struct land_inst), of = 0;
	ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 1, &L.inst, &st, &of);
	ID3D11DeviceContext_IASetInputLayout(cx, L.lay_tree);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ID3D11DeviceContext_DrawInstanced(cx, 4, (UINT)land_n, 0, 0);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

/* ---- the rares and the ruins. The game asks for each of them once per picture; those it asked for since the last one are drawn, whether it does so before or after us.
   So one that is used up, or belongs to another match, is gone with the next picture. In the first picture after a pause the game draws its own: what it asked for before may no longer be there. */
/* Which number the game gives each of them: by the name in its own records (GoodType, the text at +0xB0), never by a list of ours. Its two data files do not count alike: the graphics have one
   more ("Seals") from 25 on, and by that count sugar cane stood where the game has diamonds. One whose name it does not know stays the game's own. */
static unsigned land_word(const WCHAR *s)
{
	unsigned h = 2166136261u;
	for (int i = 0; i < 64 && s[i]; i++)
		h = (h ^ (unsigned)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i])) * 16777619u;
	return h;
}
static void land_rare_numbers(void)
{
	unsigned char **t = *(unsigned char ***)LX(0x00c096f4);
	int n = LI(LX(0x00c096e8), 0), lost = 0;
	static int said;
	land_ra_named = 1;
	for (int k = 0; k < land_n_rare; k++)
		land_rares[k].good = land_rares[k].name ? -1 : LAND_RUINS;
	for (int i = 0; t && i < n && i < 256; i++) {
		const unsigned char *s = t[i] ? t[i] + 0xb0 : NULL;
		const WCHAR *w = s ? (const WCHAR *)LP(s, 0) : NULL;
		if (w && !(s[10] & 1))
			w = *(const WCHAR *const *)w;
		unsigned h = w ? land_word(w + *(const unsigned short *)(s + 6)) : 0;
		for (int k = 0; h && k < land_n_rare; k++)
			if (land_rares[k].name == h)
				land_rares[k].good = i;
	}
	for (int k = 0; k < land_n_rare; k++)
		lost += land_rares[k].good < 0;
	if (lost && !said++)
		logline("GFX landscape: the game does not know %d of the %d rares by name: those stay its own", lost, land_n_rare);
}
static int land_rare(const unsigned char *ch, int good) /* 1: ours */
{
	int kind = 0, old = -1;
	const float *p = (const float *)(ch + 0x2c);
	land_ra_asked++;
	if (!land_on() || !land_draw_rares || land_easy >= LAND_OFF || land_now() - land_ra_t > 1000)
		return 0; /* the last: another scene (Conquer the World's map), or a picture our pass had no part in: never a rare that nobody draws */
	if (!land_ra_named)
		land_rare_numbers();
	while (kind < land_n_rare && land_rares[kind].good != good)
		kind++;
	if (kind == land_n_rare)
		return 0;
	for (int i = 0; i < land_ra_n; i++) {
		if (land_ra[i].kind == kind && land_ra[i].at[0] == p[0] && land_ra[i].at[1] == p[1]) {
			land_ra[i].at[2] = p[2], land_ra[i].seen = land_ra_now;
			return land_ra_warm > 1;
		}
		if (old < 0 && land_ra_now - land_ra[i].seen > 600)
			old = i;
	}
	if (old < 0 && land_ra_n < LAND_RARE_N)
		old = land_ra_n++;
	if (old < 0)
		return 0;
	for (int c = 0; c < 3; c++)
		land_ra[old].at[c] = p[c];
	land_ra[old].kind = kind, land_ra[old].seen = land_ra_now, land_ra[old].lit = land_light(p);
	return land_ra_warm > 1;
}
static void land_draw_the_rares(ID3D11DeviceContext *cx, ID3D11RenderTargetView *rt, ID3D11DepthStencilView *ds, float dt)
{
	static short at[LAND_RARE_N];
	static float z[LAND_RARE_N];
	int n = 0;
	if (land_now() - land_ra_t > 1000)
		land_ra_n = land_ra_warm = 0;
	land_ra_warm += land_ra_warm < 2;
	for (int i = 0; i < land_ra_n && land_ra_warm > 1; i++) {
		if (land_ra[i].seen != land_ra_now)
			continue;
		float d = land_light(land_ra[i].at) - land_ra[i].lit, m = dt * 1.5f, f = land_dot(land_cb.v2, land_ra[i].at);
		land_ra[i].lit += d > m ? m : d < -m ? -m : d;
		int k = n++;
		for (; k > 0 && z[k - 1] < f; k--) /* the farthest first */
			z[k] = z[k - 1], at[k] = at[k - 1];
		z[k] = f, at[k] = (short)i;
	}
	land_ra_now++, land_ra_t = land_now(), land_ra_had = land_ra_asked, land_ra_asked = 0, land_ra_drew = n;
	D3D11_MAPPED_SUBRESOURCE m;
	if (!n || FAILED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)L.rares, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
		return;
	struct land_inst *e = m.pData;
	for (int k = 0; k < n; k++, e++) {
		const struct land_rare *r = &land_rares[land_ra[at[k]].kind];
		const float *p = land_ra[at[k]].at;
		e->at[0] = p[0], e->at[1] = p[1], e->at[2] = p[2], e->at[3] = land_ra[at[k]].lit;
		for (int j = 0; j < 4; j++)
			e->size[j] = r->frame[j], e->frame[j] = r->rect[j];
		e->shade[0] = r->deep, e->shade[1] = r->wind, e->shade[2] = (float)(land_mix((unsigned)((int)p[0] * 7919 ^ (int)p[1] * 104729)) & 1023) / 1023, e->shade[3] = r->good == LAND_RUINS;
		e->tint = e->bark = 0;
	}
	ID3D11DeviceContext_Unmap(cx, (ID3D11Resource *)L.rares, 0);
	UINT st = sizeof(struct land_inst), of = 0;
	ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 1, &L.rares, &st, &of);
	ID3D11DeviceContext_IASetInputLayout(cx, L.lay_tree);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ID3D11DeviceContext_PSSetShaderResources(cx, 4, 3, &L.tex[LX_RARE]);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, ds);
	ID3D11DeviceContext_OMSetBlendState(cx, L.b_over, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_look, 0);
	ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VRARE], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PRARE - LS_PTREE], NULL, 0);
	ID3D11DeviceContext_DrawInstanced(cx, 4, (UINT)n, 0, 0);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 0, NULL, ds);
	ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_on, 0);
	ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PRAREDEPTH - LS_PTREE], NULL, 0);
	ID3D11DeviceContext_DrawInstanced(cx, 4, (UINT)n, 0, 0);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11DeviceContext_PSSetShaderResources(cx, 4, 1, &L.tex[LX_RELIEF]), ID3D11DeviceContext_PSSetShaderResources(cx, 5, 2, &L.tex[LX_LEAF]);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, ds);
}

/* ---- the frame */
static void land_norm(float *a)
{
	float l = 1 / land_sqrt(land_dot(a, a));
	a[0] *= l, a[1] *= l, a[2] *= l;
}
static int land_constants(unsigned char *sys, const struct land_set *s)
{
	static const float sun_dir[3] = {.74f, -.42f, .66f}; /* where the game's own shadows say it stands */
	const float *v = (float *)(sys + 0x560), *p = v + 16;
	if (!(p[12] == 0 && p[13] == 0 && p[14] == 0 && p[15] > 1)) /* always a parallel view here; anything else: hands off */
		return 0;
	for (int i = 0; i < 4; i++)
		land_cb.v0[i] = v[i], land_cb.v1[i] = v[4 + i], land_cb.v2[i] = v[8 + i];
	land_cb.pr[0] = p[0], land_cb.pr[1] = p[5], land_cb.pr[2] = p[10], land_cb.pr[3] = p[11];
	land_cb.pc[0] = p[15], land_cb.pc[1] = v[52], land_cb.pc[2] = v[53], land_cb.pc[3] = (float)(GetTickCount() % 3600000) * .001f;
	land_px = land_cb.pr[0] / land_cb.pc[0] * land_cb.pc[1] * .5f; /* points of the picture per world unit: .33 at the game's closest step on a 2560 screen */
	float S[3] = {sun_dir[0], sun_dir[1], sun_dir[2]}, u[3], w[3], lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
	land_norm(S);
	u[0] = -S[1], u[1] = S[0], u[2] = 0, land_norm(u);
	w[0] = S[1] * u[2] - S[2] * u[1], w[1] = S[2] * u[0] - S[0] * u[2], w[2] = S[0] * u[1] - S[1] * u[0];
	/* the piece of world on screen, between the lowest land and the top of the highest tree */
	for (int i = 0; i < 8; i++) {
		float x = (i & 1 ? 1.05f : -1.05f) * land_cb.pc[0] / land_cb.pr[0] - land_cb.v0[3], y = (i & 2 ? 1.05f : -1.05f) * land_cb.pc[0] / land_cb.pr[1] - land_cb.v1[3], z = i & 4 ? 1500.f : -50.f;
		float q = (z - land_cb.v0[2] * x - land_cb.v1[2] * y) / land_cb.v2[2], g[3];
		for (int k = 0; k < 3; k++)
			g[k] = land_cb.v0[k] * x + land_cb.v1[k] * y + land_cb.v2[k] * q;
		float c[3] = {land_dot(u, g), land_dot(w, g), -land_dot(S, g)};
		for (int k = 0; k < 3; k++)
			lo[k] = c[k] < lo[k] ? c[k] : lo[k], hi[k] = c[k] > hi[k] ? c[k] : hi[k];
	}
	float size = hi[0] - lo[0] > hi[1] - lo[1] ? hi[0] - lo[0] : hi[1] - lo[1];
	size = land_ceil(size / 64) * 64;
	float ms = (float)L.map_size, tex = size / ms, x0 = land_floor(lo[0] / tex) * tex, y0 = land_floor(lo[1] / tex) * tex;
	/* steps in depth too, so that a still view gives the same map again */
	float z0 = land_floor(lo[2] / 256) * 256, dz = land_ceil((hi[2] - z0) / 256) * 256;
	for (int k = 0; k < 3; k++)
		land_cb.l0[k] = u[k] / size, land_cb.l1[k] = w[k] / size, land_cb.l2[k] = -S[k] / dz, land_cb.sun[k] = S[k];
	land_cb.l0[3] = -x0 / size, land_cb.l1[3] = -y0 / size, land_cb.l2[3] = -z0 / dz;
	land_cb.sun[3] = 4.6f;
	unsigned char *tm = LP(sys, 0x1370);
	land_cb.tone[0] = tm ? LF(tm, 0x60) : 1, land_cb.tone[1] = tm ? LF(tm, 0x64) : 1, land_cb.tone[2] = tm ? LF(tm, 0x6c) : 1;
	land_cb.shp[0] = 1 / ms, land_cb.shp[1] = tex, land_cb.shp[2] = 1 / dz, land_cb.shp[3] = land_soft;
	land_cb.hm[0] = (float)land_hc, land_cb.hm[1] = (float)land_hr, land_cb.hm[2] = 1.f / 192, land_cb.hm[3] = (float)LAND_NEARBY(land_cb.pc[2]);
	land_cb.opt[0] = land_n && land_own_trees() ? 1.f : 0.f;
	land_cb.opt[1] = land_easy < 1 && land_px > .12f ? 1.f : 0.f;
	land_cb.opt[2] = (float)LAND_HALF((UINT)land_cb.pc[2]);
	land_cb.opt[3] = land_dbg > 0 ? (float)land_dbg : 0;
	land_cpy(land_cb.num, s->num, sizeof land_cb.num);
	return 1;
}
/* the heights of the land, one per map tile corner: copied when a map is new; a look at some rows in every frame finds a change */
static int land_heights(ID3D11DeviceContext *cx) /* 2: they are new */
{
	unsigned char *ter = *(unsigned char **)LX(0x00c06218), *w = *(unsigned char **)LX(0x00c061d0);
	if (!ter || !w || !LI(ter, 0x498) || LI(ter, 0x4b7c) != 4 || !LP(ter, 0x4a4))
		return 0;
	const float *h = (const float *)LP(ter, 0x4a4);
	int c = LI(w, 0) * 4 + 1, r = LI(w, 4) * 4 + 1, other = 0;
	if (c < 9 || r < 9 || c > 1025 || r > 1025)
		return 0;
	if (c != land_hc || r != land_hr || !L.height) {
		D3D11_TEXTURE2D_DESC d = {(UINT)c, (UINT)r, 1, 1, DXGI_FORMAT_R32G32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
		GFX_REL(L.height); GFX_REL(L.height_t);
		if (land_hgt)
			HeapFree(GetProcessHeap(), 0, land_hgt);
		land_hgt = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)(c * r * 12)); /* the heights; then what the card gets: height and how steep it is around */
		if (!land_hgt || FAILED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &L.height_t)) || FAILED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)L.height_t, NULL, &L.height)))
			return 0;
		land_hc = c, land_hr = r, other = 1;
	}
	for (int k = 0; k < 8 && !other; k++) {
		const int *a = (const int *)(h + land_hrow * c), *b = (const int *)(land_hgt + land_hrow * c);
		for (int i = 0; i < c; i++)
			other |= a[i] != b[i];
		land_hrow = (land_hrow + 1) % r;
	}
	if (other) {
		static const signed char at[4][2] = {{-1, -2}, {2, -1}, {1, 2}, {-2, 1}};
		float *o = land_hgt + c * r;
		land_cpy(land_hgt, h, c * r * 4);
		for (int y = 0; y < r; y++)
			for (int x = 0; x < c; x++, o += 2) {
				float me = land_hgt[y * c + x], rise = 0;
				for (int k = 0; k < 4; k++) {
					int u = x + at[k][0], v = y + at[k][1];
					float d = land_hgt[(v < 0 ? 0 : v >= r ? r - 1 : v) * c + (u < 0 ? 0 : u >= c ? c - 1 : u)] - me;
					d = d < 0 ? -d : d, rise = d > rise ? d : rise;
				}
				o[0] = me, o[1] = rise;
			}
		ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)L.height_t, 0, NULL, land_hgt + c * r, (UINT)c * 8, 0);
		return 2;
	}
	return 1;
}
static void land_bind(ID3D11DeviceContext *cx, unsigned char *sys, int with_depth, ID3D11ShaderResourceView *before)
{
	ID3D11ShaderResourceView *r[11] = {L.map, with_depth ? *(ID3D11ShaderResourceView **)(sys + 0x548) : NULL, L.half, L.tex[LX_GROUND], L.tex[LX_RELIEF], L.tex[LX_LEAF], L.tex[LX_BARK], L.height, before, NULL, L.tex[LX_ROCK]};
	ID3D11SamplerState *s[3] = {NULL, L.s_wrap, L.s_clamp};
	ID3D11DeviceContext_VSSetShaderResources(cx, 0, 11, r), ID3D11DeviceContext_PSSetShaderResources(cx, 0, 11, r);
	ID3D11DeviceContext_VSSetSamplers(cx, 0, 3, s), ID3D11DeviceContext_PSSetSamplers(cx, 0, 3, s);
	ID3D11DeviceContext_VSSetConstantBuffers(cx, 0, 1, &L.cb), ID3D11DeviceContext_PSSetConstantBuffers(cx, 0, 1, &L.cb);
	ID3D11DeviceContext_GSSetShader(cx, NULL, NULL, 0);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}
static UINT land_tiles(UINT w, UINT h)
{
	UINT side = 16 * LAND_NEARBY(h);
	return ((w + side - 1) / side) * ((h + side - 1) / side);
}
static void land_view(ID3D11DeviceContext *cx, float w, float h)
{
	D3D11_VIEWPORT vp = {0, 0, w, h, 0, 1};
	ID3D11DeviceContext_RSSetViewports(cx, 1, &vp);
}
static void land_full(ID3D11DeviceContext *cx, unsigned char *sys, int ps, ID3D11ShaderResourceView *before)
{
	ID3D11RenderTargetView *rt = *(ID3D11RenderTargetView **)(sys + 0xd50 + 0x4e4);
	land_unbind(cx);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, NULL);
	land_bind(cx, sys, 1, before);
	land_view(cx, land_cb.pc[1], land_cb.pc[2]), ID3D11DeviceContext_RSSetState(cx, L.r_none);
	ID3D11DeviceContext_OMSetBlendState(cx, ps == LS_PGROUND ? L.b_two : L.b_mul, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_off, 0);
	ID3D11DeviceContext_IASetInputLayout(cx, NULL);
	ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VFULL], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[ps - LS_PTREE], NULL, 0);
	if (ps == LS_PGROUND)
		ID3D11DeviceContext_PSSetShaderResources(cx, 8, 2, L.low), ID3D11DeviceContext_PSSetShaderResources(cx, 5, 1, &L.rock);
	if (ps == LS_PLAST) { /* only the tiles with a unit, a building or something darkened */
		ID3D11DeviceContext_PSSetShaderResources(cx, 9, 1, &L.near2);
		ID3D11DeviceContext_VSSetShaderResources(cx, 8, 1, land_cb.opt[1] > 0 ? &L.need : &L.hard);
		ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VTILE], NULL, 0);
		ID3D11DeviceContext_Draw(cx, land_tiles(L.w, L.h) * 6, 0);
		return;
	}
	ID3D11DeviceContext_Draw(cx, 3, 0);
}
/* what depends on the picture's size: the half-size copy of the ground, the depth kept from before the units */
static int land_targets(ID3D11Texture2D *hdr, ID3D11ShaderResourceView *depth)
{
	D3D11_TEXTURE2D_DESC d, e;
	D3D11_SHADER_RESOURCE_VIEW_DESC v;
	ID3D11Resource *r = NULL;
	ID3D11Texture2D *t = NULL;
	ID3D11Texture2D_GetDesc(hdr, &d);
	if (L.half && L.w == d.Width && L.h == d.Height)
		return 1;
	GFX_REL(L.half); GFX_REL(L.half_rt); GFX_REL(L.near_); GFX_REL(L.near_rt); GFX_REL(L.near2); GFX_REL(L.near2_rt); GFX_REL(L.near0); GFX_REL(L.near0_rt); GFX_REL(L.before); GFX_REL(L.before_rt);
	GFX_REL(L.low[0]); GFX_REL(L.low[1]); GFX_REL(L.low_rt[0]); GFX_REL(L.low_rt[1]); GFX_REL(L.hard); GFX_REL(L.hard_rt); GFX_REL(L.need); GFX_REL(L.need_rt); GFX_REL(L.rock); GFX_REL(L.rock_rt);
	gfx_g.only = NULL;
	L.w = d.Width, L.h = d.Height;
	ID3D11ShaderResourceView_GetResource(depth, &r);
	if (!r)
		return 0;
	ID3D11Texture2D_GetDesc((ID3D11Texture2D *)r, &e);
	ID3D11ShaderResourceView_GetDesc(depth, &v);
	GFX_REL(r);
	land_why = "the picture is not laid out as expected";
	if (d.SampleDesc.Count != 1 || e.SampleDesc.Count != 1 || e.Width != d.Width || e.Height != d.Height || v.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D)
		return 0;
	land_why = "Direct3D could not make an object";
	d.Width = (d.Width + LAND_HALF(L.h) - 1) / LAND_HALF(L.h), d.Height = (d.Height + LAND_HALF(L.h) - 1) / LAND_HALF(L.h), d.MipLevels = 5, d.ArraySize = 1;
	d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS, d.CPUAccessFlags = 0, d.Usage = D3D11_USAGE_DEFAULT;
	int ok = SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.half)) &&
	         SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.half_rt));
	GFX_REL(t);
	d.Width = (L.w + LAND_NEARBY(L.h) - 1) / LAND_NEARBY(L.h), d.Height = (L.h + LAND_NEARBY(L.h) - 1) / LAND_NEARBY(L.h);
	d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, d.MipLevels = 1, d.MiscFlags = 0;
	ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.near_)) &&
	     SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.near_rt));
	GFX_REL(t);
	ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.near2)) &&
	     SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.near2_rt));
	GFX_REL(t);
	d.Width = (L.w + 3) / 4, d.Height = (L.h + 3) / 4;
	for (int i = 0; i < 2; i++) {
		ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.low[i])) &&
		     SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.low_rt[i]));
		GFX_REL(t);
	}
	d.Width = (L.w + LAND_NEARBY(L.h) - 1) / LAND_NEARBY(L.h), d.Height = (L.h + LAND_NEARBY(L.h) - 1) / LAND_NEARBY(L.h);
	d.Format = DXGI_FORMAT_R32_FLOAT;
	ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.near0)) &&
	     SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.near0_rt));
	GFX_REL(t);
	ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.before)) &&
	     SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.before_rt));
	GFX_REL(t);
	d.Format = DXGI_FORMAT_R8_UNORM, d.MipLevels = 4, d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.hard)) &&
	     SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.hard_rt));
	GFX_REL(t);
	ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.need)) &&
	     SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.need_rt));
	GFX_REL(t);
	d.Width = L.w, d.Height = L.h, d.Format = DXGI_FORMAT_R8G8_UNORM, d.MipLevels = 1, d.MiscFlags = 0;
	ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)t, NULL, &L.rock)) &&
	     SUCCEEDED(ID3D11Device_CreateRenderTargetView(L.dev, (ID3D11Resource *)t, NULL, &L.rock_rt));
	GFX_REL(t);
	return ok;
}
/* This PC's card cannot keep up for three seconds on end: leave something out, a step every few seconds, until the game is started again or the
 * setting is chosen again; the first two steps are also taken back, twice at most, after a minute in which it kept up with ease (another program was busy). Only when the card is what holds the
 * frame up (in a menu or on battery it is slow because it may be: that is no reason) and our part of it is worth mentioning. */
static const char *const land_easy_say[LAND_OFF + 1] = {"everything", "without the darker corners", "with coarser shadows", "the game's own landscape"};
static void land_easier(double now)
{
	float dt = land_last_t > 0 ? (float)(now - land_last_t) : 0;
	land_last_t = now;
	if (dt <= 0 || dt > 250)
		return; /* a load, a dialog */
	land_frame = land_frame > 0 ? land_frame * .98f + dt * .02f : dt;
	if (now < land_wait_until || land_wait_until == 0) {
		if (land_wait_until == 0)
			land_wait_until = now + 6000;
		land_slow = land_fine = 0;
		return;
	}
	if (land_frame > 1000.f / 52 || land_ms > 8)
		land_fine = 0;
	else if (land_fine == 0)
		land_fine = now;
	if (!(land_frame > 1000.f / 42 && land_behind > .6f && land_ms > .3f * land_frame && land_easy < LAND_OFF))
		land_slow = 0;
	else if (land_slow == 0)
		land_slow = now;
	if (land_fine > 0 && now - land_fine > 60e3 && land_easy > 0 && land_easy < LAND_OFF && land_taken < 2) {
		land_taken++, land_fine = 0, land_wait_until = now + 4000;
		if (land_easy-- == 2 && !land_map_make(2048))
			L.ok = 0;
		logline("GFX landscape: %d.%d ms a frame for a minute: again %s", (int)land_frame, (int)(land_frame * 10) % 10, land_easy_say[land_easy]);
	}
	if (land_slow > 0 && now - land_slow > 3000) {
		int from = land_easy;
		land_easy += land_ms > 16 && land_easy < LAND_OFF - 1 ? 2 : 1; /* far too much for it: quicker */
		if (from < 2 && land_easy >= 2 && !land_map_make(1024))
			L.ok = 0;
		logline("GFX landscape: %d.%d ms a frame, %d.%d of them for it: from now on %s", (int)land_frame, (int)(land_frame * 10) % 10, (int)land_ms, (int)(land_ms * 10) % 10, land_easy_say[land_easy]);
		land_wait_until = now + 4000;
		if (land_easy == LAND_OFF)
			land_stale = 1;
	}
}
static void land_give_up(void)
{
	L.ok = 0, L.failed = 1, land_stale = 1;
	logline("GFX the landscape could not be set up (%s): the game's own from now on", land_why);
}
static unsigned char *land_sys(void) { return gfx_d3d ? *(unsigned char **)GFX_D3(GFX_SYS) : NULL; }
#include "gfxhill.c"
/* ---- a closer look: LAND_NEAR more steps of the zoom beyond the game's last one. The game's zoom step stays 6 (many of its tables go by the
   step); only the distance (Camera +0x2f0) is a smaller one than the game's smallest (+0x338). Everything the game works out from the view -
   what lies under the mouse, names, bars, the frame on the small map - follows from that distance. */
#define LAND_NEAR 2
static const float land_near[LAND_NEAR + 1] = {1, .70f, .50f};
static int land_zoom, land_zoom_way; /* the step wanted; on the way there */
static float land_zoom_now = 1, land_zoom_free;
static double land_zoom_t, land_seen_t = -1e9;
static void(__stdcall *land_in3_orig)(int, int, int);
static void(__stdcall *land_out_orig)(unsigned);
static void(__attribute__((fastcall)) * land_in1_orig)(void *);
static unsigned char *land_cam(void) { return *(unsigned char **)LX(0x00c06200); }
static int land_closer(int by)
{
	unsigned char *cam = land_cam();
	if (!cam || gfx_level != GFX_LAND || !L.ok || land_easy >= LAND_OFF || land_now() - land_seen_t > 500)
		return 0;
	if (by > 0 ? LI(cam, 0x298) != 6 /* still on its way there: quick turns of the wheel count */ || (LI(cam, 0x360) & 1) || land_zoom >= LAND_NEAR : !land_zoom)
		return 0;
	land_zoom += by, land_zoom_way = 1, land_zoom_t = land_now();
	return 1;
}
static void __stdcall land_zoom_in3(int x, int y, int c) /* the wheel: x, y = the place under the mouse */
{
	unsigned char *cam = land_cam();
	if (land_closer(1) && LI(cam, 0x294) == 6) { /* the game's own way of moving towards that place: it wants a step it can still take */
		LI(cam, 0x294) = 5, LI(cam, 0x298) = 5;
		land_in3_orig(x, y, c);
		LI(cam, 0x294) = 6, LI(cam, 0x298) = 6;
	} else
		land_in3_orig(x, y, c);
}
static void __attribute__((fastcall)) land_zoom_in1(void *cam)
{
	if (!land_closer(1))
		land_in1_orig(cam);
}
static void __stdcall land_zoom_out(unsigned lock)
{
	if (!land_closer(-1))
		land_out_orig(lock);
}
static void land_zoom_tick(unsigned char *cam)
{
	float last = LF(cam, 0x338), to = land_near[land_zoom], now = land_zoom_now;
	double t = land_now();
	if (land_zoom_free > 0) { /* the test build's: any distance */
		if (LF(cam, 0x2f0) == last / land_zoom_free)
			return;
		LF(cam, 0x2f0) = last / land_zoom_free;
	} else {
		if (!land_zoom && now == 1)
			return;
		if (LI(cam, 0x298) == 6 && LI(cam, 0x294) != 6 && now == 1) {
			land_zoom_t = t;
			return; /* first to the game's own last step */
		}
		if (LI(cam, 0x294) != 6 || LI(cam, 0x298) != 6 || LF(cam, 0x2f0) != last * now) { /* the game has set a distance of its own meanwhile */
			land_zoom = 0, land_zoom_now = 1, land_zoom_way = 0;
			return;
		}
		if (gfx_level != GFX_LAND || !L.ok || land_easy >= LAND_OFF)
			land_zoom = 0, to = 1, land_zoom_way = 1;
		if (!land_zoom_way)
			return;
		float m = (float)(t - land_zoom_t) * .0022f, d = to - now;
		m = m > .07f ? .07f : m, land_zoom_t = t; /* a step takes about 150 ms */
		if (d < m && d > -m)
			now = to, land_zoom_way = 0;
		else
			now += d > 0 ? m : -m;
		land_zoom_now = now, LF(cam, 0x2f0) = last * now;
	}
	LI(cam, 0x290) = 1;
	((void(THISCALL *)(void *))LX(0x00844b80))(cam); /* Camera::outdate */
}

/* Between two frames (the network system's tick, on the game's main thread): the next frame goes through the trees again. Never inside a frame:
   the game drops both marks at its end (Scene::post_update_screen), and what it collects per map cell would be collected twice in this one. */
static void land_between(void)
{
	unsigned char *cam;
	ga_tick(GetTickCount());
	if (land_hooks <= 0 || !(cam = land_cam()))
		return;
	land_zoom_tick(cam);
	if (land_stale)
		LI(cam, 0x28c) = 1, LI(cam, 0x290) = 1;
}

/* once for each picture, at the mountains or, when the game draws none, before the units */
static int land_begin(unsigned char *sys)
{
	double t0 = land_now();
	if (land_begun)
		return land_begun > 0;
	land_begun = -1, land_hills_here = 0, land_seen_t = t0;
	ID3D11Device *dev = *(ID3D11Device **)(sys + 0x478);
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	ID3D11Texture2D *hdr = *(ID3D11Texture2D **)(sys + 0xd50 + 0x4b8);
	ID3D11ShaderResourceView *z = *(ID3D11ShaderResourceView **)(sys + 0x548);
	if (!dev || !cx || !hdr || !*(void **)(sys + 0xd50 + 0x4e4) || !*(void **)(sys + 0xd50 + 0x4e8) || !z || !*(void **)(sys + 0xd50 + 0x4c0))
		return 0;
	if (L.dev != dev) {
		if (L.dev)
			land_release();
		L.dev = dev;
		if (!(L.ok = land_make()))
			land_give_up();
		else
			land_stale = 1; /* the trees of the game's own that are still kept: away with them */
	}
	if (L.ok)
		land_match();
	const struct land_set *s = L.ok ? land_now_set() : NULL;
	int hh;
	land_easier(t0);
	if (!L.ok || !s || land_easy >= LAND_OFF || !(hh = land_heights(cx)) || !land_constants(sys, s))
		return 0;
	if (!land_targets(hdr, z)) {
		land_give_up();
		return 0;
	}
	land_hills(cx, hh == 2);
	land_time_begin(cx);
	land_begun = 1;
	return 1;
}
static void land_before_units(void)
{
	unsigned char *sys = land_sys();
	looks_picture();
	double t0 = land_now();
	(void)t0;
	land_began = 0, gfx_g.only = NULL;
	if (gfx_level != GFX_LAND || !sys)
		return;
	int at_hills = land_begun > 0, ready = land_begin(sys);
	land_begun = 0;
	if (!ready)
		return;
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	ID3D11RenderTargetView *rt = *(ID3D11RenderTargetView **)(sys + 0xd50 + 0x4e4);
	ID3D11ShaderResourceView *hdr_r = *(ID3D11ShaderResourceView **)(sys + 0xd50 + 0x4e8);
	ID3D11DepthStencilView *ds = *(ID3D11DepthStencilView **)(sys + 0xd50 + 0x4c0);
	int hills = land_hills_here && land_cb.hill[0] > 0;
	land_hills_here = 0;
	if (!hills)
		land_cb.hill[0] = 0;
	land_flush();
	land_save(cx);
	if (!at_hills)
		land_mark(cx, LT_HILL);
	land_mark(cx, LT_GAME);
	land_game_mark(cx, 0);
	int trees = land_own_trees() && land_n;
	if (land_own_trees())
		land_send_trees(cx, land_frame * .001f);
	ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)L.cb, 0, NULL, &land_cb, 0, 0);
	/* the game's picture of the bare ground at half size: what is grass and what is not */
	land_unbind(cx);
	land_bind(cx, sys, 0, NULL);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &L.half_rt, NULL);
	ID3D11DeviceContext_PSSetShaderResources(cx, 2, 1, &hdr_r);
	UINT hy = LAND_HALF(L.h);
	land_view(cx, (float)((L.w + hy - 1) / hy), (float)((L.h + hy - 1) / hy)), ID3D11DeviceContext_RSSetState(cx, L.r_none);
	ID3D11DeviceContext_OMSetBlendState(cx, L.b_off, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_off, 0);
	ID3D11DeviceContext_IASetInputLayout(cx, NULL);
	ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VFULL], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PHALF - LS_PTREE], NULL, 0);
	ID3D11DeviceContext_Draw(cx, 3, 0);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 0, NULL, NULL);
	ID3D11DeviceContext_GenerateMips(cx, L.half);
	/* what changes slowly from place to place, for four by four points at once */
	ID3D11DeviceContext_OMSetRenderTargets(cx, 2, L.low_rt, NULL);
	land_bind(cx, sys, 1, NULL);
	land_view(cx, (float)((L.w + 3) / 4), (float)((L.h + 3) / 4)), ID3D11DeviceContext_OMSetBlendState(cx, NULL, NULL, ~0u);
	ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PLOW - LS_PTREE], NULL, 0);
	ID3D11DeviceContext_Draw(cx, 3, 0);
	land_mark(cx, LT_HALF);
	/* the trees' shadows: only when the view or the trees have changed */
	if (trees) {
		int other = 0;
		const float *k = land_cb.l0;
		for (int i = 0; i < 12; i++)
			other |= land_seen_view[i] != k[i], land_seen_view[i] = k[i];
		if (other) {
			land_unbind(cx);
			static const float none[4] = {1, 1, 1, 1};
			ID3D11DeviceContext_ClearRenderTargetView(cx, L.map_rt, none);
			ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &L.map_rt, NULL);
			ID3D11DeviceContext_PSSetShaderResources(cx, 5, 1, &L.tex[LX_SHADE]);
			land_view(cx, (float)L.map_size, (float)L.map_size), ID3D11DeviceContext_RSSetState(cx, L.r_none);
			ID3D11DeviceContext_OMSetBlendState(cx, L.b_least, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_off, 0);
			ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VSHADOW], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PSHADOW - LS_PTREE], NULL, 0);
			land_draw(cx);
		}
	}
	land_mark(cx, LT_MAP);
	if (hills) { /* the rock is as near as it looks: what is behind it is hidden, and it does not get the shade of the land far behind it */
		land_unbind(cx);
		ID3D11DeviceContext_OMSetRenderTargets(cx, 0, NULL, ds);
		land_bind(cx, sys, 0, NULL);
		land_view(cx, land_cb.pc[1], land_cb.pc[2]);
		ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_on, 0);
		hill_draw(cx, LS_PHILLDEPTH);
		land_unbind(cx);
	}
	land_full(cx, sys, LS_PGROUND, NULL);
	land_mark(cx, LT_GROUND);
	land_unbind(cx);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, ds);
	land_bind(cx, sys, 0, NULL);
	land_draw_the_rares(cx, rt, ds, land_frame * .001f);
	build_ruins();
	if (trees) { /* first how they look, with soft edges; then how near they are, for all that is drawn later */
		ID3D11DeviceContext_PSSetShaderResources(cx, 9, 1, &L.tex[LX_NEAR]);
		ID3D11DeviceContext_OMSetBlendState(cx, L.b_tree, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_look, 0);
		ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VTREE], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PTREE - LS_PTREE], NULL, 0);
		land_draw(cx);
		ID3D11DeviceContext_OMSetRenderTargets(cx, 0, NULL, ds);
		ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_on, 0);
		ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PDEPTH - LS_PTREE], NULL, 0);
		land_draw(cx);
	}
	ID3D11DeviceContext_OMSetBlendState(cx, L.b_off, NULL, ~0u);
	land_unbind(cx);
	land_mark(cx, LT_TREES);
	{ /* what is drawn after this is a unit or a building */
		UINT by = LAND_NEARBY(L.h);
		ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &L.before_rt, NULL);
		land_bind(cx, sys, 1, NULL);
		land_view(cx, (float)((L.w + by - 1) / by), (float)((L.h + by - 1) / by)), ID3D11DeviceContext_RSSetState(cx, L.r_none);
		ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_off, 0), ID3D11DeviceContext_IASetInputLayout(cx, NULL);
		ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VFULL], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PKEEP - LS_PTREE], NULL, 0);
		ID3D11DeviceContext_Draw(cx, 3, 0);
		land_unbind(cx);
	}
	land_mark(cx, LT_KEEP);
	land_game_mark(cx, 1);
	land_back(cx);
	land_began = 1, looks_now.land = 1;
	if (!land_said++)
		logline("GFX landscape drawn: %u x %u, %d trees in view", L.w, L.h, land_n);
	if (land_told < 300 && ++land_told == 300) /* once per match, for a player's report: what is drawn against what the game has */
		logline("GFX landscape: the game has %d mountains here, %d drawn new; in view %d rares and ruins of the game's, %d drawn new, and %d trees", hill_data() ? LI(hill_data(), 0xc0) : 0, hill_true() ? HL.n : 0, land_ra_had, land_ra_drew, land_n);
#ifdef LAND_DEV
	land_cpu_sum += land_now() - t0;
#endif
}
static void land_after_units(void)
{
	unsigned char *sys = land_sys();
	if (!land_began || !sys)
		return;
	land_began = 0;
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	land_flush();
	land_save(cx);
	land_mark(cx, LT_UNITS);
	ID3D11RenderTargetView *two[2] = {L.near0_rt, L.hard_rt};
	{
		land_unbind(cx);
		ID3D11DeviceContext_OMSetRenderTargets(cx, 2, two, NULL); /* first: the depth cannot be read while it is still a target */
		land_bind(cx, sys, 1, L.before);
		UINT by = LAND_NEARBY(L.h);
		land_view(cx, (float)((L.w + by - 1) / by), (float)((L.h + by - 1) / by)), ID3D11DeviceContext_RSSetState(cx, L.r_none);
		ID3D11DeviceContext_OMSetBlendState(cx, L.b_off, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_off, 0);
		ID3D11DeviceContext_IASetInputLayout(cx, NULL);
		ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VFULL], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PSMALL - LS_PTREE], NULL, 0);
		ID3D11DeviceContext_Draw(cx, 3, 0);
		ID3D11DeviceContext_OMSetRenderTargets(cx, 0, NULL, NULL);
		ID3D11DeviceContext_GenerateMips(cx, L.hard);
		gfx_g.only = L.hard, gfx_g.only_by = 16 * by; /* the edges are smoothed only near a unit or a building */
	}
	if (land_cb.opt[1] > 0) {
		ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &L.near_rt, NULL);
		ID3D11DeviceContext_PSSetShaderResources(cx, 9, 1, &L.near0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PNEAR - LS_PTREE], NULL, 0);
		ID3D11DeviceContext_Draw(cx, 3, 0);
		two[0] = L.near2_rt, two[1] = L.need_rt;
		ID3D11DeviceContext_OMSetRenderTargets(cx, 2, two, NULL);
		ID3D11DeviceContext_PSSetShaderResources(cx, 9, 1, &L.near_), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PSOFT - LS_PTREE], NULL, 0);
		ID3D11DeviceContext_Draw(cx, 3, 0);
		ID3D11DeviceContext_OMSetRenderTargets(cx, 0, NULL, NULL);
		ID3D11DeviceContext_GenerateMips(cx, L.need);
	}
	if (land_cb.opt[0] > 0 || land_cb.opt[1] > 0)
		land_full(cx, sys, LS_PLAST, L.near0);
	land_unbind(cx);
	land_mark(cx, LT_LAST);
	land_game_mark(cx, 2);
	ID3D11DeviceContext_End(cx, (ID3D11Asynchronous *)L.q[land_qi][0]);
	land_qused[land_qi] = 1;
	land_back(cx);
}

/* ---- the hooks */
typedef int(__attribute__((thiscall)) *land_tree_fn)(void *, void *);
typedef void(__attribute__((thiscall)) *land_all_fn)(void *, int);
static land_tree_fn land_tree_orig, land_tshadow_orig;
static land_all_fn land_all_orig, land_pop_orig;
void *land_clear_orig;
static int __attribute__((fastcall)) land_draw_tree(void *gp, int edx, void *ch)
{
	(void)edx;
	return land_own_trees() && land_easy < LAND_OFF ? 0 : land_tree_orig(gp, ch);
}
static int __attribute__((fastcall)) land_draw_tshadow(void *gp, int edx, void *ch)
{
	(void)edx;
	if (!land_own_trees() || land_easy >= LAND_OFF)
		return land_tshadow_orig(gp, ch);
	land_tree(ch);
	return 0;
}
static land_tree_fn land_good_orig;
static int(__stdcall *land_item_orig)(void *, void *);
static int __attribute__((fastcall)) land_draw_good(void *gp, int edx, void *ch)
{
	(void)edx;
	return land_rare(ch, LI(ch, 4) - LI(gp, 0xd58)) ? 0 : land_good_orig(gp, ch);
}
static int __stdcall land_draw_item(void *ch, void *piece) /* the game does not even set ecx for it */
{
	unsigned char *gp = *(unsigned char **)LX(0x00c06214);
	return gp && LI(ch, 4) == LI(gp, 0xd60) && land_rare(ch, LAND_RUINS) ? 0 : land_item_orig(ch, piece);
}
/* RTreeData::clear, before the game walks the trees in view. Its callers keep things in registers across it (link-time optimisation), so every
   one is put back. */
void __cdecl land_trees_clear(unsigned char *rt)
{
	unsigned char *gp = *(unsigned char **)LX(0x00c06214);
	if (!gp || LP(gp, 0x60) != rt)
		return;
	land_cleared = 1;
	for (int i = 0; i < land_n; i++) /* the light a tree has now goes with it into the next list */
		land_lit[land_tr[i].key & 16383].key = land_tr[i].key, land_lit[land_tr[i].key & 16383].lit = land_tr[i].lit;
	if (land_n)
		land_n = 0, land_dirty |= 1;
	if (land_stale) { /* old or new trees: what the game keeps per map cell no longer fits */
		land_stale = 0;
		for (int i = 0; i < LI(rt, 0xe8); i++)
			((int **)LP(rt, 0xf4))[i][0xfe] = -4711;
	}
}
#define LAND_KEEP_ALL(CALL) \
	"pushfl\n\tpushal\n\tsubl $128, %esp\n\tmovups %xmm0, (%esp)\n\tmovups %xmm1, 16(%esp)\n\tmovups %xmm2, 32(%esp)\n\tmovups %xmm3, 48(%esp)\n\t" \
	"movups %xmm4, 64(%esp)\n\tmovups %xmm5, 80(%esp)\n\tmovups %xmm6, 96(%esp)\n\tmovups %xmm7, 112(%esp)\n\t" CALL \
	"movups (%esp), %xmm0\n\tmovups 16(%esp), %xmm1\n\tmovups 32(%esp), %xmm2\n\tmovups 48(%esp), %xmm3\n\t" \
	"movups 64(%esp), %xmm4\n\tmovups 80(%esp), %xmm5\n\tmovups 96(%esp), %xmm6\n\tmovups 112(%esp), %xmm7\n\t" \
	"addl $128, %esp\n\tpopal\n\tpopfl\n\t"
void *land_marks_orig;
__attribute__((naked)) static void land_marks_stub(void)
{
	__asm__(LAND_KEEP_ALL("leal 164(%esp), %eax\n\tpushl %eax\n\tcall _land_marks\n\taddl $4, %esp\n\t") "jmp *_land_marks_orig");
}
/* TerrainOut::render_mountains(int) and render_weathering(int, int): in place of the game's own when land_skip says so */
void *land_hills_orig, *land_caps_orig;
__attribute__((naked)) static void land_hills_stub(void)
{
	__asm__(LAND_KEEP_ALL("leal 164(%esp), %eax\n\tpushl %eax\n\tcall _land_hills_draw\n\taddl $4, %esp\n\t") "cmpl $0, _land_skip\n\tjne 1f\n\tjmp *_land_hills_orig\n1:\n\tret $4");
}
__attribute__((naked)) static void land_caps_stub(void)
{
	__asm__(LAND_KEEP_ALL("leal 164(%esp), %eax\n\tpushl %eax\n\tcall _land_snowcaps\n\taddl $4, %esp\n\t") "cmpl $0, _land_skip\n\tjne 1f\n\tjmp *_land_caps_orig\n1:\n\tret $8");
}
__attribute__((naked)) static void land_clear_stub(void)
{
	__asm__(LAND_KEEP_ALL("pushl %ecx\n\tcall _land_trees_clear\n\taddl $4, %esp\n\t") "jmp *_land_clear_orig");
}
#include "gfxbuild.c"
static void __attribute__((fastcall)) land_draw_all(void *o, int edx, int a)
{
	(void)edx;
	land_before_units();
	build_frame();
	unit_frame();
	land_all_orig(o, a);
}
static void __attribute__((fastcall)) land_pop_all(void *o, int edx, int a)
{
	(void)edx;
	land_pop_orig(o, a);
	if (a) /* 0: called inside draw_all, the queues are not complete yet; 1: Scene::render, after the last one */
		unit_draw(), land_after_units();
}

/* all of them or none; once, the first time the landscape is wanted */
#define LAND_HOOKED 13
static int land_hook(void)
{
	static const struct { DWORD at; const char *is; int n; } h[LAND_HOOKED] = {
	    {0x00905a10, "538bdc83ec0883e4f8", 9}, {0x00905910, "558beca1", 8}, {0x009234f0, "c7812401000000000000", 10}, {0x00655d80, "558bec568b750885f6", 9}, {0x00655e70, "558bec83ec20", 6},
	    {0x00843f10, "558bec5156", 5}, {0x00843ed0, "8b8194020000", 6}, {0x00843fe0, "558bec51a1", 9},
	    {0x009236f0, "558bec83ec40", 6}, {0x008551f0, "558bec6aff", 5}, {0x00852f70, "558bec6aff", 5},
	    {0x008e9080, "558bec6aff", 5}, {0x008e7300, "558bec64a100000000", 9}};
	void *to[LAND_HOOKED] = {(void *)land_draw_tree, (void *)land_draw_tshadow, (void *)land_clear_stub, (void *)land_draw_all, (void *)land_pop_all,
	             (void *)land_zoom_in3, (void *)land_zoom_in1, (void *)land_zoom_out, (void *)land_marks_stub, (void *)land_hills_stub, (void *)land_caps_stub,
	             (void *)land_draw_good, (void *)land_draw_item};
	void **orig[LAND_HOOKED] = {(void **)&land_tree_orig, (void **)&land_tshadow_orig, &land_clear_orig, (void **)&land_all_orig, (void **)&land_pop_orig,
	                (void **)&land_in3_orig, (void **)&land_in1_orig, (void **)&land_out_orig, &land_marks_orig, &land_hills_orig, &land_caps_orig,
	                (void **)&land_good_orig, (void **)&land_item_orig};
	unsigned char *b;
	DWORD old;
	if (land_hooks)
		return land_hooks > 0;
	land_hooks = -1;
	if (!exe_ok)
		return 0;
	for (int i = 0; i < LAND_HOOKED; i++)
		if (!bytes_are(LX(h[i].at), h[i].is)) {
			logline("GFX the landscape: the game's code at 0x%lX is not as expected: not used", (unsigned long)h[i].at);
			return 0;
		}
	/* the zoom key and the wheel give up before asking the camera when it is at step 6 (Options::exec, case 0x94); the camera asks once more itself */
	static const unsigned char seven = 7;
	if (!bytes_are(LX(0x00718a96), "83b89402000006")) {
		logline("GFX the landscape: the game's zoom key is not as expected: not used");
		return 0;
	}
	b = VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!b)
		return 0;
	for (int i = 0; i < LAND_HOOKED; i++) { /* the first instructions, then on into the function */
		unsigned char *t = b + i * 32, *f = LX(h[i].at);
		for (int k = 0; k < h[i].n; k++)
			((volatile unsigned char *)t)[k] = f[k];
		t[h[i].n] = 0xe9, *(int *)(t + h[i].n + 1) = (int)((f + h[i].n) - (t + h[i].n + 5));
		*orig[i] = t;
	}
	if (!VirtualProtect(b, 4096, PAGE_EXECUTE_READ, &old))
		return 0;
	FlushInstructionCache(GetCurrentProcess(), b, 4096);
	for (int i = 0; i < LAND_HOOKED; i++) {
		unsigned char j[12], *f = LX(h[i].at);
		j[0] = 0xe9, *(int *)(j + 1) = (int)((unsigned char *)to[i] - (f + 5));
		for (int k = 5; k < h[i].n; k++)
			((volatile unsigned char *)j)[k] = 0x90;
		if (!write_code(f, j, h[i].n)) {
			logline("GFX the landscape: the game's code could not be changed (error %lu)", GetLastError());
			return 0; /* what is hooked already only passes on: land_on() stays 0 */
		}
	}
	if (!write_code(LX(0x00718a9c), &seven, 1))
		logline("GFX the landscape: no closer zoom (error %lu)", GetLastError());
	land_hooks = 1;
	return 1;
}
/* the level has changed (Options, start-up): 1 = the landscape can be drawn */
static int land_wanted(int on)
{
	land_stale = 1;
	land_easy = land_taken = 0, land_wait_until = 0, land_frame = 0;
	if (!on) {
		unit_stop();
		return 1; /* IRoN's objects stay until the device goes: switching back is then quick */
	}
	L.failed = 0;
	if (!land_hook())
		return 0;
	build_hook();
	unit_config(land_file); /* lies one folder deeper than ronfix.ini */
	return 1;
}
static void land_path(const char *ini) /* ronfix.ini lies in the game's folder */
{
	int n = lstrlenA(ini);
	while (n > 0 && ini[n - 1] != '\\')
		n--;
	land_file[0] = 0;
	if (n < MAX_PATH - 24)
		lstrcpynA(land_file, ini, n + 1), lstrcatA(land_file, "ronfix\\land.irl"), lstrcpynA(build_file, ini, n + 1), lstrcatA(build_file, "ronfix\\build.irb");
	build_want = PART_BUILD && GetPrivateProfileIntA("display", "Buildings", 0, ini) != 0;
	unit_want = PART_UNITS && GetPrivateProfileIntA("display", "Units", 0, ini) != 0;
}
static int land_there_k;     /* looked at: 1 here, -1 not; 0 = look again */
static int land_there(void) /* the art is here and fits */
{
	if (!land_there_k)
		land_there_k = land_art() ? 1 : -1;
	return land_there_k > 0 && land_hooks >= 0;
}

#ifdef LAND_DEV
/* a test build takes commands from tools/gfx/land/drive.c */
static float land_num_at(const char **s)
{
	float v = 0, d = 1, n = 1;
	while (**s && **s != '-' && (**s < '0' || **s > '9'))
		(*s)++;
	if (**s == '-')
		n = -1, (*s)++;
	for (; (**s >= '0' && **s <= '9') || **s == '.'; (*s)++)
		if (**s == '.')
			d = .1f;
		else if (d == 1)
			v = v * 10 + (float)(**s - '0');
		else
			v += d * (float)(**s - '0'), d *= .1f;
	return v * n;
}
static int gp_dev_small, gp_dev_say; /* gfxflip.c */
__declspec(dllexport) void __stdcall land_dev(const char *c)
{
	static const char *nm[LT_N] = {"mountains", "(game)", "copy", "shadow map", "ground", "trees", "keep", "(units)", "last"};
	if (*c == 'P') { /* just before Present */
		unsigned char *sys = land_sys();
		if (!sys || !L.dev)
			return;
		ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
		D3D11_QUERY_DESC d = {D3D11_QUERY_TIMESTAMP, 0};
		if (!land_gq[0][0])
			for (int i = 0; i < 80; i++)
				ID3D11Device_CreateQuery(L.dev, &d, &land_gq[i / 10][i % 10]);
		gfx_dbg_mark = land_game_mark6;
		land_game_mark(cx, 9);
		int a = (land_gi + 2) & 7, b = (land_gi + 3) & 7, ok = 1; /* five and six pictures ago */
		UINT64 t[11];
		ok &= ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)land_gq[a][9], &t[0], 8, 1) == S_OK;
		for (int k = 0; k < 10; k++)
			ok &= ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)land_gq[b][k], &t[k + 1], 8, 1) == S_OK;
		if (ok && t[10] > t[0] && t[10] - t[0] < 10000000)
			for (int k = 0, one = ++land_gn; k < 10 && one; k++)
				land_gsum[k] += (double)(LONGLONG)(t[k + 1] - t[k]);
		land_gi = (land_gi + 1) & 7;
		return;
	}
	if (bytes_are((const unsigned char *)c, "7265") /* re(load) */) {
		char p[MAX_PATH];
		HANDLE f;
		DWORD n = 0;
		static unsigned char *b;
		int ok = land_art();
		lstrcpynA(p, land_file, MAX_PATH - 4), lstrcpyA(p + lstrlenA(p) - 3, "csb");
		f = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
		if (!b)
			b = VirtualAlloc(0, 0x100000, MEM_COMMIT, PAGE_READWRITE);
		if (f != INVALID_HANDLE_VALUE && ReadFile(f, b, 0x100000, &n, NULL) && n > LS_N * 4)
			ok = ok && land_shaders((const unsigned *)b, b + LS_N * 4);
		if (f != INVALID_HANDLE_VALUE)
			CloseHandle(f);
		land_seen_view[0] = 1e30f, land_dirty = 1;
		logline("LAND reload: %s (%lu bytes of shaders)", ok ? "done" : land_why, n);
	} else if (*c == 'w') { /* w TONE SMALL: the game's own way for the colours, for the small pictures (0) or ours (1) */
		gfx_tone_parts = c[2] == '1', gp_dev_small = c[4] != '1';
		gp_dev_say = 1, gfx_dev_same = c[6] == 's' ? 3 : 0;
	} else if (*c == 't') { /* times */
		char b[300];
		int k = 0;
		b[0] = 0;
		for (int i = 0; i < LT_N; i++) {
			int v = land_tcount ? (int)(land_tsum[i] / land_tcount * 100) : 0;
			k += wsprintfA(b + k, " %s %d.%02d", nm[i], v / 100, v % 100);
			land_tsum[i] = 0;
		}
		logline("LAND card, ms:%s; processor %d us; %d trees, %d rares known, step %d; behind %d%%, frame %d.%d ms", b, land_tcount ? (int)(land_cpu_sum / land_tcount * 1000) : 0, land_n, land_ra_n, land_easy, (int)(land_behind * 100), (int)land_frame, (int)(land_frame * 10) % 10);
		land_tcount = 0, land_cpu_sum = 0;
		if (land_gn) {
			static const char *gm[10] = {"game before", "landscape", "units + last", "water, tone, bloom", "copy", "edges", "weights", "blend", "sharpen", "interface"};
			k = 0;
			for (int i = 0; i < 10; i++) {
				int v = (int)(land_gsum[i] / land_gn / 192);
				k += wsprintfA(b + k, " %s %d.%02d", gm[i], v / 100, v % 100);
				land_gsum[i] = 0;
			}
			logline("LAND whole:%s (%d pictures)", b, land_gn);
			land_gn = 0;
		}
	} else if (*c == 'l')
		c++, gfx_set_level((int)land_num_at(&c));
	else if (*c == 'e')
		c++, land_easy = (int)land_num_at(&c), land_stale = 1, land_wait_until = land_now() + 1e9, land_map_make(land_easy < 2 ? 2048 : 1024);
	else if (*c == 'z')
		c++, land_zoom_free = land_num_at(&c);
	else if (*c == 'd')
		c++, land_dbg = (int)land_num_at(&c);
	else if (*c == 's')
		c++, gfx_land_sharp = land_num_at(&c);
	else if (*c == 'n')
		c++, land_draw_trees = (int)land_num_at(&c), land_stale = 1;
	else if (*c == 'g')
		c++, land_draw_rares = (int)land_num_at(&c);
	else if (*c == 'm')
		c++, land_hill_draw = (int)land_num_at(&c);
}
#endif

#pragma clang attribute pop
