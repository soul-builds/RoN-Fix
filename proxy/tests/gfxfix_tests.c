/* Unit tests for gfxfix.c / gfxpass.c ([display] Graphics: CAS and SMAA in place of d3dgl's FXAA pass). Included by
 * thunk_test.c after uiscale_tests.c: reuses zero(), check(), the log capture, ut_pe() and the Options fakes.
 * The checks on a fake d3dgl.dll image holding the real bytes at the real places; the pass itself on Direct3D 11's
 * software renderer (WARP, part of Windows) with the system's d3dcompiler_47.dll: a fake "game" around it (the FXAA
 * object's fields, the renderer object, a back buffer), the pictures read back and the state it leaves checked. */

#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

static unsigned char *gt_d3d; /* fake d3dgl.dll image */
static unsigned char gt_sys[0x1000];
#define GT_D(x) (gt_d3d + ((DWORD)(x) - 0x10000000u))

static int gt_orig_n, gt_rebind_n;
static unsigned char *gt_orig_aa;
static void __attribute__((fastcall)) gt_orig(unsigned char *aa)
{
	gt_orig_n++, gt_orig_aa = aa;
}
static void gt_rebind(void)
{
	gt_rebind_n++;
}
/* the game's tone mapper stood in: the finished scene (gt_scene) goes to whatever the renderer object calls the screen's picture */
static const unsigned char *gt_scene;
static void *gt_tone_tex, *gt_tone_view, *gt_tone_tm;
static int gt_tone_n, gt_tone_bloom;
static void __attribute__((fastcall)) gt_tone(void *tm, int edx, int bloom)
{
	(void)edx;
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(gt_sys + 0x47c);
	gt_tone_n++, gt_tone_tm = tm, gt_tone_bloom = bloom;
	gt_tone_tex = *(void **)(gt_sys + 0xcf8), gt_tone_view = *(void **)(gt_sys + 0xd24);
	ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)gt_tone_tex, 0, NULL, gt_scene, 64 * 4, 0);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, (ID3D11RenderTargetView **)&gt_tone_view, NULL); /* as it leaves it */
}
static void gt_jmp(unsigned char *at, void *to)
{
	at[0] = 0xE9;
	*(int *)(at + 1) = (int)((unsigned char *)to - (at + 5));
}
/* the real bytes of the two d3dgl functions and the slot (d3dgl 2024-06-20, reverse/bin/d3dgl.dll) */
static void gt_make_d3d(void)
{
	if (!gt_d3d)
		gt_d3d = VirtualAlloc(0, GFX_D3D_IMG, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	zero(gt_d3d, GFX_D3D_IMG);
	ut_pe(gt_d3d, GFX_D3D_TS, GFX_D3D_IMG);
	unsigned char *f = GT_D(GFX_AA_PASS), *rb = GT_D(GFX_REBIND);
	ut_put(f, "558bec83ec2ca1");
	*(unsigned char **)(f + 7) = GT_D(GFX_COOKIE);
	ut_put(f + 0x0b, "33c58945fc568bf1837e24000f");
	ut_put(rb, "558bec83ec08a1");
	*(unsigned char **)(rb + 7) = GT_D(GFX_COOKIE);
	ut_put(rb + 0x0b, "33c58945fc8b0d");
	*(unsigned char **)(rb + 0x12) = GT_D(GFX_SYS);
	*(unsigned char **)GT_D(GFX_AA_SLOT) = f;
	unsigned char *tone = GT_D(GFX_TONE);
	ut_put(tone, "558bec83e4f883ec18a1");
	*(unsigned char **)(tone + 10) = GT_D(GFX_COOKIE);
	ut_put(tone + 14, "33c489442414a1");
	*(unsigned char **)(tone + 21) = GT_D(GFX_SYS);
	*(unsigned char **)GT_D(GFX_TONE_SLOT) = tone;
	*(unsigned char **)GT_D(GFX_SYS) = gt_sys;
}
/* after the checks: the pass and the rebind made callable (they jump to the counters above) */
static void gt_make_callable(void)
{
	gt_jmp(GT_D(GFX_AA_PASS), (void *)gt_orig);
	gt_jmp(GT_D(GFX_REBIND), (void *)gt_rebind);
	gt_jmp(GT_D(GFX_TONE), (void *)gt_tone);
	FlushInstructionCache(GetCurrentProcess(), gt_d3d, GFX_D3D_IMG);
}
static void gt_reset(void)
{
	gfx_release(&gfx_g);
	zero(&gfx_g, sizeof gfx_g);
	gfx_g.sharp = 0.5f;
	gfx_d3d = 0, gfx_level = 0, gfx_need_d3d = 0, gfx_slot_on = 0, gfx_off = 0, gfx_ini[0] = 0;
	gfx_tone_ok = 0, gfx_tone_parts = 0, gfx_drew = 0;
	gp_flip = gp_paced = gp_whole = gp_small_seen = 0, gp_n = gp_small_n = 0, gp_chain = 0, gp_hwnd = 0, gp_want = 1, gp_said_full = 0;
	zero(&gp_t, sizeof gp_t);
	gfx_said_level = -1, gfx_said_fail = 0, gfx_said_size = 0, gfx_n_dev = 0;
}

static void test_gfx_checks(void)
{
	static const char *pv[] = {"0", "1", "2", "3", "4", "32", "a", "-1"};
	static const int pw[] = {0, 1, 2, 3, -1, -1, -1, -1};
	int p = 1;
	for (int i = 0; i < 8; i++)
		p &= gfx_parse(pv[i]) == pw[i];
	float d[8];
	gfx_cb_values(d, 64, 32, 0.5f, 64);
	float e1 = d[4] - (-1.0f / 6.5f);
	int c1 = d[0] == 1.0f / 64 && d[1] == 1.0f / 32 && d[2] == 64 && d[3] == 32 && d[5] == 64 && e1 < 1e-6f && e1 > -1e-6f;
	gfx_cb_values(d, 64, 32, -1, 0);
	int c2 = d[4] == 0;
	gfx_cb_values(d, 64, 32, 3, 0);
	float e3 = d[4] - (-1.0f / 5.0f);
	int c3 = e3 < 1e-6f && e3 > -1e-6f;
	check(p && c1 && c2 && c3, "graphics: [display] Graphics takes 0 to 3 only; the CAS peak is -1 / lerp(8, 5, sharpness), 0 below 0, "
	                           "sharpness at most 1");

	gt_reset();
	gt_make_d3d();
	int k1 = gfx_d3d_ok(gt_d3d) && gfx_d3d == gt_d3d;
	ut_pe(gt_d3d, GFX_D3D_TS + 1, GFX_D3D_IMG);
	gfx_d3d = 0; /* checked once, before anything is set: as at the real load */
	int k2 = !gfx_d3d_ok(gt_d3d) && !gfx_d3d;
	gt_make_d3d();
	*(unsigned char **)GT_D(GFX_AA_SLOT) = GT_D(GFX_AA_PASS) + 1;
	int k3 = !gfx_d3d_ok(gt_d3d);
	gt_make_d3d();
	GT_D(GFX_AA_PASS)[0x15] = 0x20; /* cmp [esi+0x20] in place of +0x24: another object layout */
	int k4 = !gfx_d3d_ok(gt_d3d);
	gt_make_d3d();
	*(unsigned char **)(GT_D(GFX_AA_PASS) + 7) = GT_D(GFX_COOKIE + 4);
	int k5 = !gfx_d3d_ok(gt_d3d);
	gt_make_d3d();
	*(unsigned char **)(GT_D(GFX_REBIND) + 0x12) = GT_D(GFX_SYS + 0x40);
	int k6 = !gfx_d3d_ok(gt_d3d) && !gfx_d3d;
	check(k1 && k2 && k3 && k4 && k5 && k6, "graphics: d3dgl.dll's checks pass on its real bytes and refuse another build, a slot that "
	                                        "is not the pass, other pass bytes, another cookie, another renderer pointer in the rebind");
	gt_make_d3d();
	int n1 = gfx_d3d_ok(gt_d3d) && gfx_tone_ok;
	GT_D(GFX_TONE)[8] = 0x1c; /* another stack frame: another function */
	int n2 = gfx_d3d_ok(gt_d3d) && !gfx_tone_ok;
	gt_make_d3d();
	*(unsigned char **)GT_D(GFX_TONE_SLOT) = GT_D(GFX_TONE) + 4;
	int n3 = gfx_d3d_ok(gt_d3d) && !gfx_tone_ok && gfx_hook() && *(unsigned char **)GT_D(GFX_TONE_SLOT) == GT_D(GFX_TONE) + 4;
	check(n1 && n2 && n3, "graphics: a tone mapper that is not as expected is left alone, and the passes work without it");

	/* the setting, then d3dgl as it loads: the slot only once a level other than 0 is wanted */
	char ini[MAX_PATH], v[8];
	GetTempPathA(MAX_PATH, ini);
	lstrcatA(ini, "ronfix_gfx_test.ini");
	DeleteFileA(ini);
	gt_reset();
	cap_clear();
	gfx_init(ini);
	int i1 = gfx_level == 0 && gfx_need_d3d == 1 && !count_of("GFX");
	WritePrivateProfileStringA("display", "Graphics", "7", ini);
	gfx_init(ini);
	int i2 = gfx_level == 0 && count_of("Graphics=7 is not 0, 1, 2 or 3") == 1;
	WritePrivateProfileStringA("display", "Graphics", "2", ini);
	gfx_init(ini);
	int i3 = gfx_level == 2 && count_of("Graphics=2: sharper + smooth edges (SMAA)") == 1 && gfx_g.sharp == 0.5f;
	check(i1 && i2 && i3, "graphics: the setting read at start-up (0 when missing or not 0 to 3, with a line), d3dgl waited for");
	gt_make_d3d();
	gfx_d3d_loaded((HMODULE)gt_d3d);
	int l1 = gfx_slot_on && *(void **)GT_D(GFX_AA_SLOT) == (void *)gfx_aa_pass && count_of("FXAA pass slot patched") == 1;
	gt_reset();
	gt_make_d3d();
	gfx_d3d_loaded((HMODULE)gt_d3d);
	int l2 = gfx_d3d == gt_d3d && !gfx_slot_on && *(unsigned char **)GT_D(GFX_AA_SLOT) == GT_D(GFX_AA_PASS);
	gt_reset();
	gt_make_d3d();
	ut_pe(gt_d3d, GFX_D3D_TS, GFX_D3D_IMG + 0x1000);
	gfx_level = 1;
	cap_clear();
	gfx_d3d_loaded((HMODULE)gt_d3d);
	int l3 = gfx_off && !gfx_d3d && *(unsigned char **)GT_D(GFX_AA_SLOT) == GT_D(GFX_AA_PASS) && count_of("not the build") == 1 &&
	         !gfx_available();
	check(l1 && l2 && l3, "graphics: as d3dgl loads, the slot is patched for a level other than 0, left alone at 0, and on another "
	                      "build nothing is changed and Options offers no levels");

	/* Options: a level applies at once and is saved */
	gt_reset();
	gt_make_d3d();
	lstrcpyA(gfx_ini, ini);
	gfx_d3d_loaded((HMODULE)gt_d3d);
	gfx_set_level(1);
	GetPrivateProfileStringA("display", "Graphics", "", v, sizeof v, ini);
	int o1 = gfx_level == 1 && gfx_slot_on && *(void **)GT_D(GFX_AA_SLOT) == (void *)gfx_aa_pass && *(void **)GT_D(GFX_TONE_SLOT) == (void *)gfx_tone && !lstrcmpA(v, "1");
	WritePrivateProfileStringA("display", "Graphics", "x", ini);
	gfx_set_level(1);
	gfx_set_level(5);
	GetPrivateProfileStringA("display", "Graphics", "", v, sizeof v, ini);
	int o2 = gfx_level == 1 && !lstrcmpA(v, "x");
	gfx_set_level(0);
	GetPrivateProfileStringA("display", "Graphics", "", v, sizeof v, ini);
	int o3 = gfx_level == 0 && gfx_slot_on && !lstrcmpA(v, "0");
	check(o1 && o2 && o3, "graphics: a level from Options applies at once and is saved; the same level or one outside 0..2 changes "
	                      "nothing; back at 0 the slot stays (it then runs the game's pass)");
	DeleteFileA(ini);

	/* the pass at level 0, or with nothing to work with: the game's own pass, the same object */
	gt_make_callable();
	gt_orig_n = 0;
	static unsigned char aa[0x40];
	zero(aa, sizeof aa);
	gfx_level = 0;
	gfx_aa_pass(aa);
	gfx_level = 1;
	zero(gt_sys, sizeof gt_sys);
	gfx_aa_pass(aa); /* no device, no copy */
	int a1 = gt_orig_n == 2 && gt_orig_aa == aa && !gfx_g.vs && gt_rebind_n == 0;
	check(a1, "graphics: at level 0, and while the renderer has no device or the pass no copy, the game's own pass runs on its object");
	gt_reset();
}

/* ---------------------------------------------------------------- the pass on WARP */
struct gt_world {
	ID3D11Device *dev;
	ID3D11DeviceContext *cx;
	ID3D11Texture2D *bb, *tmp, *st;
	ID3D11RenderTargetView *bb_rtv, *tmp_rtv;
	ID3D11ShaderResourceView *tmp_srv;
	ID3D11VertexShader *vs;
	ID3D11PixelShader *fx;
	ID3D11BlendState *bs;
	ID3D11RasterizerState *rs;
	ID3D11DepthStencilState *ds;
	unsigned char aa[0x40];
	UINT w, h;
};
static const char gt_hlsl[] =
	"Texture2D t : register(t0);\n"
	/* the game's FXAA stood in: inverts the colours, so whether it ran shows in the picture */
	"float4 FX(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target { float4 c = t.Load(int3(p.xy, 0));"
	" return float4(1.0 - c.rgb, c.a); }\n"
	/* the game's 4-vertex strip VS */
	"void QV(uint id : SV_VertexID, out float4 p : SV_Position, out float2 uv : TEXCOORD0)"
	" { float2 q = float2(id & 1, id >> 1); uv = q; p = float4(q * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0); }\n";

static ID3DBlob *gt_compile(const char *entry, const char *profile)
{
	ID3DBlob *b = NULL, *e = NULL;
	if (!gfx_g.compile || FAILED(gfx_g.compile(gt_hlsl, sizeof gt_hlsl - 1, "gt", NULL, NULL, entry, profile, 0, 0, &b, &e)))
		b = NULL;
	GFX_REL(e);
	return b;
}
static int gt_tex(struct gt_world *gw, UINT w, UINT h, UINT bind, D3D11_USAGE u, UINT cpu, ID3D11Texture2D **t)
{
	D3D11_TEXTURE2D_DESC td;
	zero(&td, sizeof td);
	td.Width = w, td.Height = h, td.MipLevels = 1, td.ArraySize = 1, td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	td.SampleDesc.Count = 1, td.Usage = u, td.BindFlags = bind, td.CPUAccessFlags = cpu;
	return SUCCEEDED(ID3D11Device_CreateTexture2D(gw->dev, &td, NULL, t));
}
/* a device and everything the game's FXAA object and renderer hold; tmp_w / tmp_h: the pass's copy */
static int gt_make_world(struct gt_world *gw, PFN_D3D11_CREATE_DEVICE create, UINT w, UINT h, UINT tmp_w, UINT tmp_h)
{
	static const D3D_FEATURE_LEVEL fl[3] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
	D3D_FEATURE_LEVEL got;
	zero(gw, sizeof *gw);
	gw->w = w, gw->h = h;
	if (FAILED(create(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, fl, 3, D3D11_SDK_VERSION, &gw->dev, &got,
	                  &gw->cx)))
		return 0;
	int ok = gt_tex(gw, w, h, D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, &gw->bb) &&
	         gt_tex(gw, tmp_w, tmp_h, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0, &gw->tmp) &&
	         gt_tex(gw, w, h, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, &gw->st);
	ok = ok && SUCCEEDED(ID3D11Device_CreateRenderTargetView(gw->dev, (ID3D11Resource *)gw->bb, NULL, &gw->bb_rtv)) &&
	     SUCCEEDED(ID3D11Device_CreateRenderTargetView(gw->dev, (ID3D11Resource *)gw->tmp, NULL, &gw->tmp_rtv)) &&
	     SUCCEEDED(ID3D11Device_CreateShaderResourceView(gw->dev, (ID3D11Resource *)gw->tmp, NULL, &gw->tmp_srv));
	ID3DBlob *bv = ok ? gt_compile("QV", "vs_4_0") : NULL, *bp = bv ? gt_compile("FX", "ps_4_0") : NULL;
	ok = bv && bp && SUCCEEDED(ID3D11Device_CreateVertexShader(gw->dev, ID3D10Blob_GetBufferPointer(bv), ID3D10Blob_GetBufferSize(bv), NULL, &gw->vs)) &&
	     SUCCEEDED(ID3D11Device_CreatePixelShader(gw->dev, ID3D10Blob_GetBufferPointer(bp), ID3D10Blob_GetBufferSize(bp), NULL, &gw->fx));
	GFX_REL(bv);
	GFX_REL(bp);
	D3D11_BLEND_DESC bd;
	D3D11_RASTERIZER_DESC rd;
	D3D11_DEPTH_STENCIL_DESC dd;
	zero(&bd, sizeof bd), zero(&rd, sizeof rd), zero(&dd, sizeof dd);
	bd.RenderTarget[0].SrcBlend = bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	bd.RenderTarget[0].DestBlend = bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
	bd.RenderTarget[0].BlendOp = bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE, rd.DepthClipEnable = TRUE;
	dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
	ok = ok && SUCCEEDED(ID3D11Device_CreateBlendState(gw->dev, &bd, &gw->bs)) &&
	     SUCCEEDED(ID3D11Device_CreateRasterizerState(gw->dev, &rd, &gw->rs)) &&
	     SUCCEEDED(ID3D11Device_CreateDepthStencilState(gw->dev, &dd, &gw->ds));
	*(void **)(gw->aa + 0x04) = gw->fx, *(void **)(gw->aa + 0x08) = gw->vs, *(void **)(gw->aa + 0x0c) = gw->bs;
	*(void **)(gw->aa + 0x10) = gw->rs, *(void **)(gw->aa + 0x14) = gw->ds, *(void **)(gw->aa + 0x18) = gw->tmp_rtv;
	*(void **)(gw->aa + 0x1c) = gw->tmp_srv, *(void **)(gw->aa + 0x20) = gw->tmp;
	return ok;
}
static void gt_free_world(struct gt_world *gw)
{
	GFX_REL(gw->ds);
	GFX_REL(gw->rs);
	GFX_REL(gw->bs);
	GFX_REL(gw->fx);
	GFX_REL(gw->vs);
	GFX_REL(gw->tmp_srv);
	GFX_REL(gw->tmp_rtv);
	GFX_REL(gw->bb_rtv);
	GFX_REL(gw->st);
	GFX_REL(gw->tmp);
	GFX_REL(gw->bb);
	if (gw->cx)
		ID3D11DeviceContext_ClearState(gw->cx);
	GFX_REL(gw->cx);
	GFX_REL(gw->dev);
}
/* the renderer object as d3dgl has it, pointing at this world */
static void gt_point_sys(struct gt_world *gw)
{
	zero(gt_sys, sizeof gt_sys);
	*(void **)(gt_sys + 0x478) = gw->dev, *(void **)(gt_sys + 0x47c) = gw->cx;
	*(unsigned char **)(gt_sys + 0xcf4) = GT_D(GFX_BUF_VT);
	*(void **)(gt_sys + 0xd24) = gw->bb_rtv, *(void **)(gt_sys + 0xcf8) = gw->bb;
	*(UINT *)(gt_sys + 0x2f8) = gw->w, *(UINT *)(gt_sys + 0x2fc) = gw->h;
}
static unsigned char gt_px[64 * 32 * 4], gt_out[64 * 32 * 4];
static int gt_with_tone; /* the frame begins with the tone mapper, through its slot; the screen's picture holds something else before it */
static void (*gt_between)(void);
/* the back buffer filled with gt_px; one frame of the FXAA pass slot; the result in gt_out */
static void gt_frame(struct gt_world *gw, int aa_on)
{
	D3D11_VIEWPORT vp;
	D3D11_MAPPED_SUBRESOURCE m;
	vp.TopLeftX = 0, vp.TopLeftY = 0, vp.Width = (float)gw->w, vp.Height = (float)gw->h, vp.MinDepth = 0, vp.MaxDepth = 1;
	ID3D11DeviceContext_RSSetViewports(gw->cx, 1, &vp);
	if (gt_with_tone) {
		static unsigned char old[64 * 32 * 4];
		for (int i = 0; i < (int)sizeof old; i++)
			((volatile unsigned char *)old)[i] = 77;
		ID3D11DeviceContext_UpdateSubresource(gw->cx, (ID3D11Resource *)gw->bb, 0, NULL, old, gw->w * 4, 0);
		gt_scene = gt_px;
		(*(gfx_tone_fn *)GT_D(GFX_TONE_SLOT))(gt_px, 0, 1);
		if (gt_between)
			gt_between();
	} else
		ID3D11DeviceContext_UpdateSubresource(gw->cx, (ID3D11Resource *)gw->bb, 0, NULL, gt_px, gw->w * 4, 0);
	*(int *)(gw->aa + 0x24) = aa_on;
	gfx_aa_pass(gw->aa);
	ID3D11DeviceContext_CopyResource(gw->cx, (ID3D11Resource *)gw->st, (ID3D11Resource *)gw->bb);
	zero(gt_out, sizeof gt_out);
	if (SUCCEEDED(ID3D11DeviceContext_Map(gw->cx, (ID3D11Resource *)gw->st, 0, D3D11_MAP_READ, 0, &m))) {
		for (UINT y = 0; y < gw->h; y++)
			for (UINT x = 0; x < gw->w * 4; x++)
				gt_out[y * gw->w * 4 + x] = ((unsigned char *)m.pData)[y * m.RowPitch + x];
		ID3D11DeviceContext_Unmap(gw->cx, (ID3D11Resource *)gw->st, 0);
	}
}
static void gt_fill(int kind)
{
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 64; x++) {
			unsigned char c = kind == 0 ? 100 : kind == 1 ? (x < 32 ? 100 : 150) : (x >= 20 + y / 4 ? 255 : 0);
			unsigned char *p = gt_px + (y * 64 + x) * 4;
			p[0] = p[1] = p[2] = c, p[3] = 255;
		}
}
/* every pixel's red within d of v; alpha 255 everywhere */
static int gt_all(int v, int d)
{
	for (int i = 0; i < 64 * 32; i++) {
		int r = gt_out[i * 4];
		if (r < v - d || r > v + d || gt_out[i * 4 + 3] != 255)
			return 0;
	}
	return 1;
}
static int gt_at(int x, int y)
{
	return gt_out[(y * 64 + x) * 4];
}

static int gt_same(const unsigned char *a, const unsigned char *b)
{
	for (int i = 0; i < (int)sizeof gt_px; i++)
		if (a[i] != b[i])
			return 0;
	return 1;
}
static void gt_fail_now(void) { gfx_g.failed = 1; }
static void gt_off_now(void) { gfx_level = GFX_OFF; }
static void gt_sharp_now(void) { gfx_level = GFX_SHARP; }

/* level 2 with the scene drawn straight into its own texture (gfx_tone), and with the edges smoothed in one place only */
static void test_gfx_smooth(struct gt_world *gw)
{
	static unsigned char want[64 * 32 * 4];
	void *bbv = gw->bb_rtv, *bbt = gw->bb;
	gfx_level = GFX_SMOOTH;
	gt_fill(2);
	gt_frame(gw, 1);
	for (int i = 0; i < (int)sizeof want; i++)
		((volatile unsigned char *)want)[i] = gt_out[i];
	gfx_drew = 0, gt_with_tone = 1, gt_tone_n = 0, gt_orig_n = 0;
	gt_frame(gw, 1); /* the first one: the pass has not been seen to follow */
	int a1 = gt_tone_n == 1 && gt_tone_tex == bbt && gt_tone_view == bbv && gt_same(gt_out, want) && gt_tone_tm == (void *)gt_px && gt_tone_bloom == 1;
	gt_frame(gw, 1);
	int a2 = gt_tone_n == 2 && gt_tone_tex == (void *)gfx_g.cpy && gt_tone_view == (void *)gfx_g.cpy_rtv && gt_same(gt_out, want);
	int a3 = *(void **)(gt_sys + 0xd24) == bbv && *(void **)(gt_sys + 0xcf8) == bbt && gt_orig_n == 0 && !gfx_g.in_cpy;
	check(a1 && a2 && a3, "graphics pass 2: from the second picture on the game draws its scene straight into SMAA's texture: the same picture without the copy, and "
	                      "the renderer's own pointers are back at once");
	/* the pass does not finish such a picture: the scene must still reach the screen, untouched */
	gt_between = gt_fail_now;
	gt_frame(gw, 1);
	int b1 = gt_tone_tex == (void *)gfx_g.cpy && gt_orig_n == 1 && gt_same(gt_out, gt_px);
	gfx_g.failed = 0, gt_between = 0;
	gt_frame(gw, 1); /* the first again */
	int b2 = gt_tone_tex == bbt && gt_same(gt_out, want);
	gt_between = gt_sharp_now;
	gt_fill(0);
	gt_frame(gw, 0);
	int b3 = gt_tone_tex != bbt && gt_all(100, 0);
	gfx_level = GFX_SMOOTH, gt_between = 0;
	gt_frame(gw, 1), gt_between = gt_off_now;
	gt_fill(2);
	gt_frame(gw, 1);
	int b4 = gt_tone_tex != bbt && gt_orig_n == 2 && gt_same(gt_out, gt_px) && !gfx_g.cpy;
	check(b1 && b2 && b3 && b4, "graphics pass 2: a failure, level 1 or level 0 between the scene and the pass: the scene is put back on the screen first");
	/* a tone mapper that is not followed by the pass, another size: straight to the screen */
	gfx_level = GFX_SMOOTH, gt_between = 0;
	gt_frame(gw, 1), gt_frame(gw, 1);
	int c1 = gt_tone_tex == (void *)gfx_g.cpy;
	(*(gfx_tone_fn *)GT_D(GFX_TONE_SLOT))(gt_px, 0, 0);
	int c2 = gt_tone_tex == (void *)gfx_g.cpy && gt_tone_bloom == 0;
	(*(gfx_tone_fn *)GT_D(GFX_TONE_SLOT))(gt_px, 0, 0);
	int c3 = gt_tone_tex == bbt;
	gt_frame(gw, 1);
	*(UINT *)(gt_sys + 0x2f8) = 65;
	gt_frame(gw, 1);
	int c4 = gt_tone_tex == bbt && gt_same(gt_out, want);
	*(UINT *)(gt_sys + 0x2f8) = 64;
	check(c1 && c2 && c3 && c4, "graphics pass 2: a scene that the pass does not follow is never taken a second time, nor one of another size");
	gt_with_tone = 0;

	/* the landscape's: only near a unit or a building. 16 x 8 points for 64 x 32, tiles of 16 pixels with a 2 x 1 fourth size */
	D3D11_TEXTURE2D_DESC td;
	ID3D11Texture2D *t = 0;
	ID3D11ShaderResourceView *only = 0;
	static unsigned char some[16 * 8], half[8 * 4], quarter[4 * 2], eighth[2];
	zero(&td, sizeof td);
	td.Width = 16, td.Height = 8, td.MipLevels = 4, td.ArraySize = 1, td.Format = DXGI_FORMAT_R8_UNORM, td.SampleDesc.Count = 1, td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	int ok = SUCCEEDED(ID3D11Device_CreateTexture2D(gw->dev, &td, NULL, &t)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(gw->dev, (ID3D11Resource *)t, NULL, &only));
	int d1 = 0, d2 = 0, d3 = 0;
	if (ok) {
		gfx_g.sharp = -1;
		gfx_g.only = only, gfx_g.only_by = 64; /* a tile is all of it; in the fourth size a point is 32 pixels */
		ID3D11DeviceContext_UpdateSubresource(gw->cx, (ID3D11Resource *)t, 0, NULL, some, 16, 0);
		ID3D11DeviceContext_UpdateSubresource(gw->cx, (ID3D11Resource *)t, 1, NULL, half, 8, 0);
		ID3D11DeviceContext_UpdateSubresource(gw->cx, (ID3D11Resource *)t, 2, NULL, quarter, 4, 0);
		ID3D11DeviceContext_UpdateSubresource(gw->cx, (ID3D11Resource *)t, 3, NULL, eighth, 2, 0);
		gt_frame(gw, 1);
		d1 = gt_same(gt_out, gt_px) && !gfx_g.only; /* nowhere; and of this picture only */
		gfx_g.only = only;
		((volatile unsigned char *)eighth)[0] = 200;
		ID3D11DeviceContext_UpdateSubresource(gw->cx, (ID3D11Resource *)t, 3, NULL, eighth, 2, 0);
		ID3D11ShaderResourceView *mine = gw->tmp_srv, *after = 0;
		ID3D11DeviceContext_VSSetShaderResources(gw->cx, 9, 1, &mine);
		gt_frame(gw, 1);
		ID3D11DeviceContext_VSGetShaderResources(gw->cx, 9, 1, &after);
		d3 = after == mine;
		GFX_REL(after);
		mine = 0;
		ID3D11DeviceContext_VSSetShaderResources(gw->cx, 9, 1, &mine);
		int mid = 0;
		for (int y = 0; y < 32; y++)
			for (int x = 0; x < 64; x++)
				mid += gt_at(x, y) > 10 && gt_at(x, y) < 245;
		d2 = mid >= 8;
		gfx_g.sharp = .5f;
	}
	GFX_REL(only);
	GFX_REL(t);
	check(ok && d1 && d2 && d3, "graphics pass 2: with the landscape the edges are smoothed only where a unit or a building is near, and the slot it looks that up in is put back");
}

static void test_gfx_pass(void)
{
	HMODULE d11 = LoadLibraryA("d3d11.dll"), dc = LoadLibraryA("d3dcompiler_47.dll");
	PFN_D3D11_CREATE_DEVICE create = d11 ? (PFN_D3D11_CREATE_DEVICE)GetProcAddress(d11, "D3D11CreateDevice") : 0;
	struct gt_world gw, gw2;
	gt_reset();
	gfx_g.compile = dc ? (gfx_compile_fn)GetProcAddress(dc, "D3DCompile") : 0;
	if (!create || !gfx_g.compile) {
		check(0, "graphics: Direct3D 11 and d3dcompiler_47.dll (both part of Windows) for the pass tests");
		return;
	}
	if (!gt_make_world(&gw, create, 64, 32, 64, 32)) {
		check(0, "graphics: a WARP device with the game's objects stood in");
		gt_free_world(&gw);
		return;
	}
	gt_make_d3d();
	gfx_d3d_ok(gt_d3d);
	gt_make_callable();
	gfx_hook();
	gt_point_sys(&gw);
	gt_orig_n = gt_rebind_n = 0;
	cap_clear();

	/* level 1: a flat picture stays exactly as it is; the game's FXAA runs first when its checkbox is on */
	gfx_level = GFX_SHARP;
	gt_fill(0);
	gt_frame(&gw, 0);
	int f1 = gt_all(100, 0) && gt_orig_n == 0 && gt_rebind_n == 1;
	gt_frame(&gw, 1);
	int f2 = gt_all(155, 0) && gt_rebind_n == 2;
	/* and what it leaves bound: the back buffer as the only target, the game's shaders and copy, strip topology */
	ID3D11RenderTargetView *rt[2] = {0, 0};
	ID3D11ShaderResourceView *t0 = 0;
	ID3D11VertexShader *vs = 0;
	ID3D11PixelShader *ps = 0;
	D3D11_PRIMITIVE_TOPOLOGY topo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
	ID3D11DeviceContext_OMGetRenderTargets(gw.cx, 2, rt, NULL);
	ID3D11DeviceContext_PSGetShaderResources(gw.cx, 0, 1, &t0);
	ID3D11DeviceContext_VSGetShader(gw.cx, &vs, NULL, NULL);
	ID3D11DeviceContext_PSGetShader(gw.cx, &ps, NULL, NULL);
	ID3D11DeviceContext_IAGetPrimitiveTopology(gw.cx, &topo);
	int s1 = rt[0] == gw.bb_rtv && !rt[1] && t0 == gw.tmp_srv && vs == gw.vs && ps == gw.fx && topo == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
	GFX_REL(rt[0]);
	GFX_REL(rt[1]);
	GFX_REL(t0);
	GFX_REL(vs);
	GFX_REL(ps);
	check(f1 && f2 && s1 && count_of("GFX graphics 1 (sharper) drawn: 64 x 32") == 1,
	      "graphics pass 1: a flat picture unchanged; with the game's Anti-Aliasing on its FXAA runs first; afterwards what the game's "
	      "own pass leaves bound, then d3dgl's rebind");
	/* sharpening raises the contrast at an edge and nowhere else */
	gt_fill(1);
	gt_frame(&gw, 0);
	int e1 = gt_at(31, 16) < 95 && gt_at(32, 16) > 155 && gt_at(5, 16) == 100 && gt_at(60, 16) == 150 && gt_at(31, 0) < 95;
	check(e1, "graphics pass 1: at an edge from 100 to 150 the dark side gets darker and the bright side brighter; flat parts unchanged");

	/* level 2: SMAA in place of the game's FXAA (also with its checkbox on); its slots put back */
	gfx_level = GFX_SMOOTH;
	ID3D11SamplerState *mark_s = 0;
	D3D11_SAMPLER_DESC sd;
	zero(&sd, sizeof sd);
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	sd.ComparisonFunc = D3D11_COMPARISON_NEVER, sd.MaxLOD = 1;
	ID3D11Device_CreateSamplerState(gw.dev, &sd, &mark_s);
	ID3D11DeviceContext_PSSetShaderResources(gw.cx, 9, 1, &gw.tmp_srv);
	ID3D11DeviceContext_PSSetSamplers(gw.cx, 14, 1, &mark_s);
	gt_fill(0);
	gt_frame(&gw, 1);
	int m1 = gt_all(100, 1) && gt_orig_n == 0;
	ID3D11ShaderResourceView *t9 = 0, *t8 = 0;
	ID3D11SamplerState *s14 = 0, *s15 = 0;
	ID3D11DeviceContext_PSGetShaderResources(gw.cx, 9, 1, &t9);
	ID3D11DeviceContext_PSGetShaderResources(gw.cx, 8, 1, &t8);
	ID3D11DeviceContext_PSGetSamplers(gw.cx, 14, 1, &s14);
	ID3D11DeviceContext_PSGetSamplers(gw.cx, 15, 1, &s15);
	int m2 = t9 == gw.tmp_srv && !t8 && s14 == mark_s && !s15;
	GFX_REL(t9);
	GFX_REL(t8);
	GFX_REL(s14);
	GFX_REL(s15);
	ID3D11ShaderResourceView *none = NULL;
	ID3D11SamplerState *nos = NULL;
	ID3D11DeviceContext_PSSetShaderResources(gw.cx, 9, 1, &none);
	ID3D11DeviceContext_PSSetSamplers(gw.cx, 14, 1, &nos);
	GFX_REL(mark_s);
	check(m1 && m2 && count_of("GFX graphics 2 (sharper + smooth edges (SMAA)) drawn: 64 x 32") == 1 && gfx_g.cpy,
	      "graphics pass 2: a flat picture unchanged and the game's FXAA not run; the texture and sampler slots SMAA uses are put back");
	/* SMAA alone (no sharpening) on a stepped edge: values between black and white along the steps, the rest untouched */
	gfx_g.sharp = -1;
	gt_fill(2);
	gt_frame(&gw, 0);
	int mid = 0, far_ok = 1;
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 64; x++) {
			int r = gt_at(x, y), edge = 20 + y / 4;
			if (r > 10 && r < 245)
				mid++;
			if ((x < edge - 4 && r > 1) || (x > edge + 4 && r < 254))
				far_ok = 0;
		}
	gfx_g.sharp = 0.5f;
	check(mid >= 8 && far_ok, "graphics pass 2: SMAA smooths a stepped edge (values between black and white along it) and leaves the "
	                          "picture away from the edge as it was");

	test_gfx_smooth(&gw);

	/* level 1 again: SMAA's screen-size textures go; a pass whose copy differs from the back buffer: the game's own */
	gfx_level = GFX_SHARP;
	gt_fill(0);
	gt_frame(&gw, 0);
	int b1 = !gfx_g.cpy && gfx_g.mid == 0 && gt_all(100, 0);
	gt_make_world(&gw2, create, 64, 32, 32, 32);
	gt_point_sys(&gw2);
	gt_orig_n = 0;
	gt_frame(&gw2, 1);
	int b2 = gt_orig_n == 1 && count_of("and the FXAA pass's copy (32 x 32, format 28) differ") == 1 && count_of("new Direct3D device") == 1;
	gt_free_world(&gw2);
	/* a failed set-up: the game's own pass until the next device */
	gt_point_sys(&gw);
	gt_frame(&gw, 1); /* back on the first device */
	gfx_g.failed = 1;
	gt_orig_n = 0;
	gt_frame(&gw, 1);
	int b3 = gt_orig_n == 1;
	gfx_g.failed = 0;
	/* back at level 0: IRoN's objects go */
	gfx_level = GFX_OFF;
	gt_frame(&gw, 1);
	int b4 = gt_orig_n == 2 && !gfx_g.vs && !gfx_g.dev;
	check(b1 && b2 && b3 && b4, "graphics: from level 2 to 1 SMAA's textures go; a copy of another size, a failed set-up and level 0 run "
	                            "the game's own pass; a new device makes IRoN's objects again; at level 0 they go");
	gt_free_world(&gw);
	gt_reset();
}

/* ---------------------------------------------------------------- the Graphics dropdown in Options */
static unsigned char gt_combo[0x600];
static unsigned char *THISCALL gt_find_ctl(void *pane, void *g, int a, int b)
{
	(void)pane, (void)a, (void)b;
	return !lstrcmpW(*(WCHAR **)g, L"ronfix_graphics") ? gt_combo : 0;
}
static void test_gfx_options(void)
{
	static const char lay[] = "<A>\r\n\t\t\t<POSITIONING x=\"1\">\r\n\t\t\t\t<CHECKBOX name=\"show_units_behind\"/>\r\n\t\t\t</POSITIONING>\r\n<B/>";
	DWORD on = 0;
	char *o = uis_insert_after(lay, (DWORD)lstrlenA(lay), "name=\"show_units_behind\"", "</POSITIONING>", uis_layout_ins, "ronfix_uiscale", &on);
	int l1 = o && uis_find(o, on, "<POSITIONING x=\"300\" y=\"112\" inc_y=\"24\">\r\n\t\t\t\t<COMBOBOX name=\"ronfix_graphics\" id=\"7303\"") > 0 &&
	         uis_find(uis_help_ins, sizeof uis_help_ins - 1, "<ENTRY name=\"RONFIX_GRAPHICS\">") > 0;
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	check(l1, "graphics Options: the layout copy gets the Graphics dropdown under the game's Anti-Aliasing, the help copy its line");

	unsigned char *save = exe_base;
	struct uis_regs r;
	DWORD sp[8];
	char ini[MAX_PATH], v[8];
	ut_make_exe();
	exe_base = ut_exe;
	UT_X(0x00526cd0)[0] = 0xE9, *(int *)(UT_X(0x00526cd0) + 1) = (int)((unsigned char *)ut_clear - (UT_X(0x00526cd0) + 5));
	UT_X(0x00526fa0)[0] = 0xE9, *(int *)(UT_X(0x00526fa0) + 1) = (int)((unsigned char *)ut_add - (UT_X(0x00526fa0) + 5));
	FlushInstructionCache(GetCurrentProcess(), ut_exe, 0xbb4000);
	zero(gt_combo, sizeof gt_combo);
	zero(&r, sizeof r);
	ut_pane_vt[0x68 / 4] = (void *)gt_find_ctl, ut_pane[0] = ut_pane_vt;
	gt_reset();
	gt_make_d3d();
	gfx_d3d_loaded((HMODULE)gt_d3d);
	GetTempPathA(MAX_PATH, ini);
	lstrcatA(ini, "ronfix_gfx_opt_test.ini");
	DeleteFileA(ini);
	lstrcpyA(gfx_ini, ini);
	gfx_level = 1;
	ut_add_n = 0, ut_clear_n = 0;
	uis_opt_setup_leave(&r, (DWORD)ut_pane);
	int g1 = uis_opt_combo[2] == gt_combo && !uis_opt_combo[0] && !uis_opt_combo[1] && ut_clear_n == 1 && ut_add_n == 3 &&
	         ut_add_v[0] == 1000 && ut_add_v[2] == 1002 && !lstrcmpW(ut_add_text[0], L"Graphics: normal") &&
	         !lstrcmpW(ut_add_text[1], L"Graphics: sharper") &&
	         !lstrcmpW(ut_add_text[2], L"Graphics: sharper + SMA") /* the stand-in keeps 23 characters */ &&
	         *(int *)(gt_combo + 0x568) == 1001;
	/* a click on row 2: stored by IRoN with the parent hidden; then read at OK: level 2 at once, saved */
	static unsigned char rows[0x200];
	*(unsigned char **)(gt_combo + 0x74) = (unsigned char *)0x5150;
	*(int *)(gt_combo + 0x524) = 2, *(int *)(gt_combo + 0x504) = 3;
	*(unsigned char **)(gt_combo + 0x510) = rows;
	*(int *)(rows + 0x34 + 2 * 0x40) = 1002;
	r.ecx = (DWORD)gt_combo;
	DWORD u = uis_commit_enter(&r, sp);
	uis_commit_leave(&r, u);
	int k1 = u == 1 && *(unsigned char **)(gt_combo + 0x74) == (unsigned char *)0x5150 && *(int *)(gt_combo + 0x568) == 1002;
	uis_opt_read((unsigned char *)ut_pane);
	GetPrivateProfileStringA("display", "Graphics", "", v, sizeof v, ini);
	int k2 = gfx_level == 2 && !lstrcmpA(v, "2") && gfx_slot_on;
	WritePrivateProfileStringA("display", "Graphics", "x", ini);
	uis_opt_read((unsigned char *)ut_pane); /* read again (Change to Resolution, then OK): nothing new */
	GetPrivateProfileStringA("display", "Graphics", "", v, sizeof v, ini);
	int k3 = !lstrcmpA(v, "x");
	check(g1 && k1 && k2 && k3, "graphics Options: the dropdown filled with the three levels and the current one; a click stored; read "
	                            "at OK it applies at once and is saved, once");
	/* every row the dropdown can have is taken when clicked (2026-12-24: the fourth, "enhanced", was not) */
	int rows_ok = 0;
	for (int i = 0; i < GFX_LINES; i++) {
		*(int *)(gt_combo + 0x524) = i, *(int *)(gt_combo + 0x504) = GFX_LINES;
		*(int *)(rows + 0x34 + i * 0x40) = UIS_GFX_V + i;
		*(int *)(gt_combo + 0x568) = -5;
		r.ecx = (DWORD)gt_combo;
		uis_commit_leave(&r, uis_commit_enter(&r, sp));
		rows_ok += *(int *)(gt_combo + 0x568) == UIS_GFX_V + i;
	}
	*(int *)(rows + 0x34) = UIS_GFX_V + GFX_LINES, *(int *)(gt_combo + 0x524) = 0, *(int *)(gt_combo + 0x568) = -5;
	uis_commit_leave(&r, uis_commit_enter(&r, sp));
	check(rows_ok == GFX_LINES && *(int *)(gt_combo + 0x568) == -5 && (int)(sizeof uis_gfx_text / sizeof *uis_gfx_text) == GFX_LINES,
	      "graphics Options: a click on each of the lines, the landscape's two as well, is stored; a value that is none of them is not");
	/* another d3dgl build: only "normal" */
	gfx_off = 1;
	ut_add_n = 0;
	uis_opt_setup_leave(&r, (DWORD)ut_pane);
	int n1 = ut_add_n == 1 && ut_add_v[0] == 1000 && *(int *)(gt_combo + 0x568) == 1000;
	check(n1, "graphics Options: with d3dgl.dll not the known build the dropdown offers only the game's own picture");
	DeleteFileA(ini);
	uis_opt_combo[0] = uis_opt_combo[1] = uis_opt_combo[2] = 0;
	exe_base = save;
	gt_reset();
}

/* ---- the enhanced landscape (gfxland.c): its file, the choice without it, the hooks, the closer zoom, the step-down */
static unsigned char *lt_exe;
#define LT_X(x) (lt_exe + ((DWORD)(x) - 0x400000u))
static int lt_outdated;
static void __attribute__((thiscall)) lt_outdate(void *cam) { (void)cam, lt_outdated++; }
static void lt_file(const char *path, const void *b, DWORD n)
{
	HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	DWORD w;
	WriteFile(f, b, n, &w, NULL), CloseHandle(f);
}
static void lt_reset(void)
{
	zero(&L, sizeof L);
	land_easy = 0, land_taken = 0, land_slow = land_fine = 0, land_wait_until = 0, land_frame = 0, land_last_t = 0, land_ms = 0, land_behind = 0, land_stale = 0, land_n = 0;
	land_zoom = 0, land_zoom_now = 1, land_zoom_way = 0, land_seen_t = -1e9;
}
/* the mountains (gfxhill.c): the hooks are in, lt_exe is the game */
static int lt_ran;
static void lt_hills(void)
{
	/* the game's two functions behind the hooks count their calls; called as Scene::render calls them */
	static const unsigned char out1[] = {0x8b, 0xe5, 0x5d, 0xc2, 4, 0}, out2[] = {0x8b, 0xe5, 0x5d, 0xc2, 8, 0}, at1[] = {0x6a, 0}, at2[] = {0x6a, 4, 0x6a, 4};
	unsigned char *a = LT_X(0x8551f5), *b = LT_X(0x852f75), *c = LT_X(0x8b3841), *d = LT_X(0x8b384f);
	a[0] = b[0] = 0xff, a[1] = b[1] = 5, *(int **)(a + 2) = *(int **)(b + 2) = &lt_ran;
	land_cpy(a + 6, out1, 6), land_cpy(b + 6, out2, 6), land_cpy(c, at1, 2), land_cpy(d, at2, 4);
	c[2] = 0xe8, *(int *)(c + 3) = (int)(LT_X(0x8551f0) - (c + 7)), c[7] = 0xc3;
	d[4] = 0xe8, *(int *)(d + 5) = (int)(LT_X(0x852f70) - (d + 9)), d[9] = 0xc3;
	int save_level = gfx_level;
	gfx_level = 2, land_hills_here = 0, lt_ran = 0;
	((void (*)(void))(void *)c)(), ((void (*)(void))(void *)d)();
	int a1 = lt_ran == 2;
	gfx_level = GFX_LAND; /* the landscape is on, but there is no picture to draw into */
	((void (*)(void))(void *)c)(), ((void (*)(void))(void *)d)();
	a1 &= lt_ran == 4;
	land_hills_here = 1; /* IRoN's mountains are in the picture: no snow of the game's on them, everywhere else as ever */
	((void (*)(void))(void *)d)();
	int a2 = lt_ran == 4;
	d[1] = 3; /* render_weathering(4, 3) */
	((void (*)(void))(void *)d)();
	((void(__attribute__((stdcall)) *)(int, int))(void *)LT_X(0x852f70))(4, 4); /* from elsewhere */
	a2 &= lt_ran == 6;
	gfx_level = save_level, land_hills_here = 0;
	check(a1 && a2, "landscape: the game draws its own mountains and their snow unless IRoN's are in the picture");

	/* sixteen forms like the game's: a cone each, on a flat land of 300 */
	enum { W = 80 };
	static unsigned char m[8], tbl[16], md[0x100], rg[LAND_FORMS][0x140], rt[16];
	static float pt[LAND_FORMS][9 * 9][3], land[W * W], at[2][3] = {{192 * 20, 192 * 20, 0}, {192 * 50, 192 * 50, 0}};
	static void *rp[LAND_FORMS];
	static int ty[2] = {0, 3};
	zero(land_hill, sizeof land_hill), zero(&HL, sizeof HL);
	*(void **)(m + 4) = tbl, *(int *)(tbl + 8) = (int)(md - (m + 4));
	*(int *)(rt + 0xc) = 0x10;
	for (int k = 0; k < LAND_FORMS; k++) {
		struct land_hill *w = &land_hill[k];
		int n = 0;
		rp[k] = rg[k], *(void **)(rg[k] + 4) = rt;
		w->hi[0] = w->hi[1] = w->hi[2] = -1e9f;
		for (int y = 0; y < 9; y++)
			for (int x = 0; x < 9; x++, n++) {
				float r = (float)((x - 4) * (x - 4) + (y - 4) * (y - 4)), h = 60.f * (float)(k + 5) * (1 - r / 16);
				pt[k][n][0] = 192.f * (float)(x - 4), pt[k][n][1] = 192.f * (float)(y - 4), pt[k][n][2] = h > 0 ? h : 0;
				w->sum += pt[k][n][2];
				for (int i = 0; i < 3; i++)
					w->hi[i] = pt[k][n][i] > w->hi[i] ? pt[k][n][i] : w->hi[i];
			}
		w->points = n, w->px = 5, w->nx = w->ny = 14, w->u0 = -1120, w->v0 = 1000;
		*(int *)(rg[k] + 0x14 + 0x108) = n, *(void **)(rg[k] + 0x14 + 0x114) = pt[k];
	}
	*(int *)(md + 0x50) = LAND_FORMS, *(void **)(md + 0x5c) = rp, *(int *)(md + 0xc0) = 2, *(void **)(md + 0xcc) = ty, *(void **)(md + 0xb0) = at;
	*(unsigned char **)LT_X(0xc061cc) = m;
	int b1 = hill_data() == md && hill_forms(md), b2 = 1;
	pt[7][40][2] += 5, b2 &= !hill_forms(md), pt[7][40][2] -= 5; /* a higher top */
	pt[9][10][2] += 40, b2 &= !hill_forms(md), pt[9][10][2] -= 40; /* the same top, another slope */
	*(int *)(rg[2] + 0x14 + 0x108) -= 1, b2 &= !hill_forms(md), *(int *)(rg[2] + 0x14 + 0x108) += 1;
	*(int *)(md + 0x50) = 15, b2 &= !hill_forms(md), *(int *)(md + 0x50) = 16;
	b2 &= hill_forms(md);
	check(b1 && b2, "landscape: IRoN's mountains only where the game's sixteen forms are the ones they were made from");

	/* the picture lies on the land: the land's height less the form's, wherever the look meets the mountain */
	float *save_h = land_hgt;
	int save_c = land_hc, save_r = land_hr;
	land_hgt = land, land_hc = land_hr = W;
	for (int y = 0; y < W; y++)
		for (int x = 0; x < W; x++)
			land[y * W + x] = 300 + hill_grid(hill_form[0].h, hill_form[0].nx, hill_form[0].ny, ((float)x * 192 - at[0][0] - hill_form[0].x0) / 192, ((float)y * 192 - at[0][1] - hill_form[0].y0) / 192);
	static struct hill_v v[15 * 15];
	HL.n = 1, HL.type[0] = 0, HL.at[0][0] = at[0][0], HL.at[0][1] = at[0][1];
	hill_points(0, v);
	int c1 = 1, up = 0;
	float t = 0;
	for (int i = 0; i < 15 * 15; i++)
		c1 &= v[i].at[2] > 299.5f && v[i].at[2] < 300.5f && v[i].t >= 0 && v[i].t <= 600.f + 48, up += v[i].t > 0, t = v[i].t > t ? v[i].t : t;
	c1 &= up > 20 && up < 200 && t > 480; /* the top is 300 high: 600 nearer */
	int s0 = hill_sum(0);
	/* the land rises behind it: the picture's upper edge goes up with the game's own outline */
	static float keep[W * W];
	static struct hill_v v2[15 * 15];
	land_cpy(keep, land, sizeof land);
	for (int y = 0; y < W; y++)
		for (int x = 0; x < W; x++)
			land[y * W + x] += x + y < 40 ? (float)(40 - x - y) * 60 : 0;
	hill_points(0, v2);
	float topv, rise = hill_over(0, 0, &topv);
	int c3 = rise > 20 && topv > 200, high = 0;
	for (int i = 0; i < 15 * 15; i++)
		c3 &= v2[i].at[2] > v[i].at[2] - .5f, high += v2[i].at[2] > v[i].at[2] + rise * .9f;
	c3 &= high > 5 && v2[14 * 15 + 7].at[2] < 300.5f; /* the foot in front stays where it is */
	land_cpy(land, keep, sizeof land);
	c3 &= hill_over(0, 0, &topv) < 1;
	land[70 * W + 70] += 9;
	int c2 = hill_sum(0) == s0;
	land[21 * W + 21] += 9;
	c2 &= hill_sum(0) != s0;
	check(c1 && c2, "landscape: a mountain's picture stands on the land there, and is moved only when the land under it changes");
	check(c3, "landscape: where the land rises behind a mountain, its picture reaches as high as the game's own outline");

	/* which are in the picture, the farthest first */
	HL.n = 3, HL.type[1] = HL.type[2] = 3;
	HL.at[1][0] = HL.at[1][1] = 192 * 25, HL.at[2][0] = 192 * 60, HL.at[2][1] = 192 * 5;
	for (int i = 0; i < 3; i++)
		land_cb.v0[i] = hill_right[i], land_cb.v1[i] = hill_up[i], land_cb.v2[i] = -hill_near[i];
	land_cb.v0[3] = 0, land_cb.v1[3] = .70710678f * 192 * 22, land_cb.pc[0] = 20000, land_cb.pr[0] = 10, land_cb.pr[1] = 16;
	int d1 = hill_seen() == 2 && HL.order[0] == 0 && HL.order[1] == 1;
	check(d1, "landscape: only the mountains in the picture are drawn, the farthest first");
	/* only what the game has right now is drawn; the match after one with mountains may have none (Scarcity, 2026-12-25) */
	static int gty[3];
	static float gat[3][3];
	ID3D11ShaderResourceView *save_tex = L.tex[LX_HILL0];
	for (int i = 0; i < 3; i++)
		gty[i] = HL.type[i], gat[i][0] = HL.at[i][0], gat[i][1] = HL.at[i][1];
	L.tex[LX_HILL0] = (ID3D11ShaderResourceView *)&L; /* never used here, only looked at */
	*(int **)(md + 0xcc) = gty, *(float **)(md + 0xb0) = gat[0], *(int *)(md + 0xc0) = 3;
	HL.of = md, HL.ok = 1;
	int g1 = hill_true();
	gat[2][0] += 192, g1 &= !hill_true(), gat[2][0] -= 192; /* one stands elsewhere */
	gty[1] = 5, g1 &= !hill_true(), gty[1] = 3;             /* another form */
	*(int *)(md + 0xc0) = 2, g1 &= !hill_true();            /* one less */
	*(int *)(md + 0xc0) = 3, g1 &= hill_true();
	int g2 = 1;
	for (int c = 0; c < 4; c++) { /* no mountains, more than there is room for, no list, no places */
		*(int *)(md + 0xc0) = c == 0 ? 0 : c == 1 ? LAND_HILLS + 1 : 3;
		*(int **)(md + 0xcc) = c == 2 ? NULL : gty, *(float **)(md + 0xb0) = c == 3 ? NULL : gat[0];
		HL.of = md, HL.n = 3, HL.ok = 1, HL.shown = 2, land_cb.hill[0] = 1;
		g2 &= !land_hills(NULL, 1) && !HL.ok && !HL.n && !HL.shown && !HL.of && land_cb.hill[0] == 0 && !hill_true();
	}
	check(g1, "landscape: a mountain is drawn only where the game has that mountain right now");
	check(g2, "landscape: a map without mountains shows none of the match before");
	L.tex[LX_HILL0] = save_tex;
	land_hgt = save_h, land_hc = save_c, land_hr = save_r;
	for (int k = 0; k < LAND_FORMS; k++)
		HeapFree(GetProcessHeap(), 0, hill_form[k].h), hill_form[k].h = NULL;
	zero(land_hill, sizeof land_hill), zero(&HL, sizeof HL), zero(&land_cb, sizeof land_cb);
}
#include "gfxbuild_cases.h"
/* the new buildings (gfxbuild.c): their file, which picture belongs to which, when the game draws its own, where ours goes */
static int bt_piece_ran, bt_exec_ran;
static unsigned char bt_method[0x20];
static int __attribute__((thiscall)) bt_exec(void *m, void *rd) { (void)m, (void)rd, bt_exec_ran++; return 7; }
static int __attribute__((thiscall)) bt_piece(void *gp, void *chad, void *rd)
{
	(void)gp, (void)chad, bt_piece_ran++;
	return ((int(__attribute__((thiscall)) *)(void *, void *))(void *)LT_X(0x91ca30))(bt_method, rd);
}
static void test_gfx_build(void)
{
	static struct { struct build_head h; struct build_pic p[2]; struct build_part m[2]; unsigned char a[2][16 * 16 + 4 * 16], b[2][4 * 16 + 16]; } f, g;
	char save_file[MAX_PATH], tmp[MAX_PATH];
	lstrcpynA(save_file, build_file, MAX_PATH);
	GetTempPathA(MAX_PATH, tmp), lstrcatA(tmp, "ronfix_build_test.irb");
	lstrcpynA(build_file, tmp, MAX_PATH);
	check(build_word(L".\\art\\Village_0ma.tga", 21) == build_word(L"village_0ma", 11) && build_word(L".\\art\\snow\\village_0ma_snow.tga", 31) == build_word(L"VILLAGE_0MA_SNOW", 16) &&
	      build_word(L"village_0ma", 11) != build_word(L"village_0ma_snow", 16), "buildings: a picture is known by the name of the game's file, without folder, ending and large letters");

	zero(&f, sizeof f);
	f.h.magic = BUILD_MAGIC, f.h.version = BUILD_VERSION, f.h.size = sizeof f, f.h.n_pic = 2, f.h.pic_size = sizeof(struct build_pic), f.h.pic_off = sizeof f.h;
	for (int i = 0; i < 2; i++) {
		struct build_pic *q = &f.p[i];
		q->name = build_word(i ? L"tower_0m" : L"village_0ma", i ? 8 : 11), q->box[0] = -100, q->box[1] = -200, q->box[2] = 300, q->box[3] = 250, q->gain = .85f, q->lift = .1f, q->hurt[0] = q->hurt[1] = q->hurt[2] = BUILD_NO;
		q->tex[0].fmt = DXGI_FORMAT_BC7_UNORM, q->tex[0].w = q->tex[0].h = 16, q->tex[0].mips = 2, q->tex[0].off = (UINT)((char *)f.a[i] - (char *)&f), q->tex[0].size = sizeof f.a[i];
		q->tex[1].fmt = DXGI_FORMAT_BC5_UNORM, q->tex[1].w = q->tex[1].h = 8, q->tex[1].mips = 2, q->tex[1].off = (UINT)((char *)f.b[i] - (char *)&f), q->tex[1].size = sizeof f.b[i];
		for (int k = 0; k < (int)sizeof f.a[i]; k++)
			f.a[i][k] = (unsigned char)(k * 7 + i);
		for (int k = 0; k < (int)sizeof f.b[i]; k++)
			f.b[i][k] = (unsigned char)(k * 5 + 100 + i);
	}
	static const struct build_part loop = {0, 1, PART_LOOP, 4, 2, 7, 100, 7, {-20, -180, 40, 30}, {0}}, smoke = {0, 1, PART_SMOKE, 2, 2, 5500, 500, 7, {27, -258, 6, 27}, {62, 74, .3f, .64f}};
	f.h.n_part = 2, f.h.part_off = (UINT)((char *)f.m - (char *)&f), f.m[0] = loop, f.m[1] = smoke;
	int a1 = 1;
	cap_clear();
	for (int k = 0; k < 19; k++) {
		DWORD n = sizeof f;
		land_cpy(&g, &f, sizeof f);
		switch (k) {
		case 0: g.h.magic++; break;
		case 1: g.h.version++; break;
		case 2: n -= 4; break;                         /* cut off */
		case 3: g.h.n_pic = BUILD_PICS + 1; break;
		case 4: g.h.pic_off = 0xfffffff0u; break;
		case 5: g.h.pic_size -= 4; break;              /* another layout */
		case 6: g.p[1].tex[0].off += 200; break;       /* past the end */
		case 7: g.p[1].tex[1].size -= 16; break;       /* not what its measures need */
		case 8: g.p[0].tex[0].w = 18; break;
		case 9: g.p[0].tex[1].fmt = DXGI_FORMAT_BC7_UNORM; break;
		case 10: g.p[0].box[2] = 0; break;
		case 11: g.p[0].tex[0].mips = 6; break;        /* smaller than a point */
		case 12: g.m[0].from = 2; break;               /* a picture that is not there */
		case 13: g.m[0].frames = 9; break;             /* more than there are in it */
		case 14: g.m[1].frames = 500 * BUILD_PUFFS; break;
		case 15: g.h.n_part = BUILD_PARTS + 1; break;
		case 16: g.h.part_off = sizeof f - 8; break;
		case 17: g.p[0].hurt[1] = 2; break;            /* a damaged picture that is not there */
		case 18: g.m[0].levels = 0; break;             /* a part that is never seen */
		}
		lt_file(tmp, &g, n);
		zero(&BU, sizeof BU);
		a1 &= !build_open() && !BU.n && !BU.file && !build_open();
	}
	a1 &= count_of("GFX buildings: ronfix\\build.irb") == 19;
	DeleteFileA(tmp);
	zero(&BU, sizeof BU), cap_clear();
	a1 &= !build_open() && count_of("GFX buildings") == 0; /* most players have none */
	lt_file(tmp, &f, sizeof f);
	zero(&BU, sizeof BU);
	int a2 = build_open() && BU.n == 2 && BU.n_part == 2 && BU.first[0] == 0 && BU.last[0] == 2 && !BU.last[1];
	check(a1 && a2, "buildings: their file read, and refused when cut off, of another version or holding a picture that cannot be right; none is no fault");

	unsigned char *save = exe_base;
	int save_ok = exe_ok, save_level = gfx_level;
	lt_exe = VirtualAlloc(0, 0xb00000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	exe_base = lt_exe, exe_ok = 1, build_want = 1;
	/* the game's two functions: their first bytes, undone again, then on into ours */
	ut_put(LT_X(0x8e7610), "538bdc83ec0883e4f8"), ut_put(LT_X(0x91ca30), "558bec6aff69");
	build_hook();
	int b1 = BU.hooked < 0 && LT_X(0x8e7610)[0] == 0x53; /* the second is another build's: neither is changed */
	ut_put(LT_X(0x8e7610), "538bdc83ec088be35b"), gt_jmp(LT_X(0x8e7619), (void *)bt_piece);
	ut_put(LT_X(0x91ca30), "558bec6aff68"), BU.hooked = 0;
	build_hook();
	b1 &= BU.hooked == 1 && LT_X(0x8e7610)[0] == 0xe9 && LT_X(0x91ca30)[0] == 0xe9;
	ut_put(LT_X(0x91ca35), "83c4045d"), gt_jmp(LT_X(0x91ca39), (void *)bt_exec);

	static unsigned char rd[0xa4], pk[0x34], sp[0x90], bd[0x30], chad[0x80], st68[0x168], st64[0x168];
	static unsigned char *states[32];
	static const WCHAR n1[] = L".\\art\\village_0ma.tga", n2[] = L".\\art\\village_9x.tga";
	zero(rd, sizeof rd), zero(pk, sizeof pk), zero(sp, sizeof sp), zero(bd, sizeof bd), zero(chad, sizeof chad), zero(st68, sizeof st68), zero(st64, sizeof st64);
	*(unsigned char **)(rd + 0x44) = pk, *(unsigned char **)(rd + 0x98) = bd, *(unsigned char **)(pk + 8) = sp;
	*(const WCHAR **)(sp + 0x5c) = n1, *(unsigned short *)(sp + 0x64) = 21, sp[0x66] = 1;
	LI(bd, 0xc) = 500, LI(bd, 0x10) = 400, LF(bd, 0x14) = 9000, LF(bd, 0x18) = 18000, *(unsigned *)(bd + 0x1c) = 0xff102030u;
	states[0x68 / 4] = st68, states[0x64 / 4] = st64, *(unsigned char ***)LT_X(0xc11d3c) = states;
	st68[0x5c] = 255, st68[0x5d] = 128, st68[0x5e] = 0;
	typedef int(__attribute__((thiscall)) * piecefn)(void *, void *, void *);
	piecefn piece = (piecefn)(void *)LT_X(0x8e7610);
	bt_piece_ran = bt_exec_ran = 0;
	gfx_level = 2, L.ok = 1, land_easy = 0, land_seen_t = land_now();
	int c1 = piece(NULL, chad, rd) == 7 && BU.at[0].state == BP_NONE; /* another look is chosen */
	gfx_level = GFX_LAND, land_easy = LAND_OFF;
	c1 &= piece(NULL, chad, rd) == 7 && BU.at[0].state == BP_NONE;
	land_easy = 0, land_seen_t = land_now() - 1500;
	c1 &= piece(NULL, chad, rd) == 7 && BU.at[0].state == BP_NONE; /* another scene */
	land_seen_t = land_now(), build_want = 0;
	c1 &= piece(NULL, chad, rd) == 7 && BU.at[0].state == BP_NONE;
	build_want = 1;
	c1 &= ((int(__attribute__((thiscall)) *)(void *, void *))(void *)LT_X(0x91ca30))(bt_method, rd) == 7 && BU.at[0].state == BP_NONE; /* a picture that is no building of the match */
	*(const WCHAR **)(sp + 0x5c) = n2;
	c1 &= piece(NULL, chad, rd) == 7 && BU.at[0].state == BP_NONE && BU.at[1].state == BP_NONE;
	c1 &= bt_piece_ran == 5 && bt_exec_ran == 6 && !build_chad;
	check(b1 && c1, "buildings: two places in the game's code changed only when both are as expected; its own picture is drawn whenever ours is not wanted or missing");

	*(const WCHAR **)(sp + 0x5c) = n1, BU.sent = 1; /* no Direct3D here: ours never gets to the card */
	int d1 = piece(NULL, chad, rd) == 7;
	for (int i = 0; i < 200 && BU.at[0].state == BP_ASKED; i++)
		Sleep(5);
	d1 &= BU.at[0].state == BP_READ && BU.at[1].state == BP_NONE && piece(NULL, chad, rd) == 7;
	for (int k = 0; d1 && k < (int)sizeof f.a[0]; k++)
		d1 &= BU.at[0].mem[k] == f.a[0][k];
	for (int k = 0; d1 && k < (int)sizeof f.b[0]; k++)
		d1 &= BU.at[0].mem[sizeof f.a[0] + k] == f.b[0][k];
	/* the text of a name can also lie behind a second pointer, and begin later */
	static const void *guts[1];
	static const WCHAR n3[] = L"xxart\\tower_0m.tga";
	guts[0] = n3, *(const void **)(sp + 0x5c) = guts, *(unsigned short *)(sp + 0x62) = 2, *(unsigned short *)(sp + 0x64) = 16, sp[0x66] = 0;
	d1 &= build_which(rd) == 1;
	LF(bd, 0x20) = 30, d1 &= build_which(rd) == 1, LF(bd, 0x20) = 0; /* falling: ours too, not the game's old picture at the last moment */
	*(unsigned char **)(pk + 8) = NULL, d1 &= build_which(rd) == -1, *(unsigned char **)(pk + 8) = sp;
	check(d1, "buildings: a picture is read when its building is first seen, only that one, and the game's own is drawn until ours is on the card");

	/* where it goes: half the size at this step of the zoom, around the same point as the game's */
	D3D11_VIEWPORT vp = {0, 0, 1000, 800, 0, 1};
	struct land_inst e;
	*(unsigned char **)(bt_method + 0xc) = st68;
	int e1 = build_place(&e, &BU.pic[0], bt_method, rd, &vp, 0) == 1;
	e1 &= e.at[0] > -.101f && e.at[0] < -.099f && e.at[2] > .199f && e.at[2] < .201f && e.at[1] > .249f && e.at[1] < .251f && e.at[3] > -.0626f && e.at[3] < -.0624f;
	e1 &= e.shade[0] == 1 && e.shade[1] > .5f && e.shade[1] < .51f && e.shade[2] == 0 && e.tint == 0xff102030u && e.frame[0] == .85f && e.frame[2] == 0 && e.size[3] == 0;
	*(unsigned char **)(bt_method + 0xc) = st64;
	e1 &= build_place(&e, &BU.pic[0], bt_method, rd, &vp, 0) == 1 && e.frame[2] == 1;
	LI(bd, 0xc) = 1051, e1 &= build_place(&e, &BU.pic[0], bt_method, rd, &vp, 0) < 0, LI(bd, 0xc) = 1049, e1 &= build_place(&e, &BU.pic[0], bt_method, rd, &vp, 0) == 1;
	zero(&land_cb, sizeof land_cb); /* how near: what its place on the map is on the screen */
	land_cb.v2[2] = -.5f, land_cb.v2[3] = 100, land_cb.pr[1] = 2, land_cb.pr[2] = .5f, land_cb.pr[3] = 10, land_cb.pc[0] = 1000, LF(chad, 0x34) = 40, build_chad = chad;
	e1 &= build_place(&e, &BU.pic[0], bt_method, rd, &vp, 1) == 1 && e.size[0] > .0499f && e.size[0] < .0501f && e.size[1] == 0 && e.size[3] == .0005f && e.size[2] > .432f && e.size[2] < .434f;
	build_chad = NULL;
	check(e1, "buildings: ours stands on the same point as the game's, at the same size, with its colours, and as near as its place on the map");

	/* moving parts: they follow from the building and the clock alone */
	static struct land_inst mv[BUILD_PUFFS + 1], mw[BUILD_PUFFS + 1];
	LF(chad, 0x34) = 0, *(short *)(chad + 0xa) = 3, build_chad = chad;
	*(unsigned char **)(bt_method + 0xc) = st68, st68[0x5d] = st68[0x5e] = 255, LI(bd, 0xc) = 500;
	int g1 = build_place(&e, &BU.pic[0], bt_method, rd, &vp, 0) == 1 && build_now(bt_method, rd);
	*(short *)(chad + 0xa) = -1, g1 &= !build_now(bt_method, rd), *(short *)(chad + 0xa) = 3;                    /* not built yet: only shown under the mouse */
	st68[0x5c] = 128, g1 &= build_place(&e, &BU.pic[0], bt_method, rd, &vp, 0) == 1 && !build_now(bt_method, rd), st68[0x5c] = 255; /* only remembered */
	*(unsigned *)(bd + 0x1c) = 0x80102030u, g1 &= build_place(&e, &BU.pic[0], bt_method, rd, &vp, 0) == 1 && !build_now(bt_method, rd), *(unsigned *)(bd + 0x1c) = 0xff102030u;
	g1 &= build_place(&e, &BU.pic[0], bt_method, rd, &vp, 0) == 1 && build_now(bt_method, rd);
	int seen = 0, other = 0, step = 1;
	for (unsigned t = 0; t < 700; t += 10) {
		int c = build_moves(mv, &BU.part[0], &e, &vp, 500, 400, .5f, 2003, t, 0), d = build_moves(mw, &BU.part[0], &e, &vp, 500, 400, .5f, 2003, t + 700 * 1000, 0);
		unsigned cell = (mv[0].bark & 255) + (mv[0].bark >> 8 & 255) * 4;
		g1 &= c == 1 && d == 1 && mv[0].bark == mw[0].bark && cell < 7 && mv[0].bark >> 16 == (4 | 2 << 8);
		seen |= 1 << cell;
		build_moves(mw, &BU.part[0], &e, &vp, 500, 400, .5f, 2004, t, 0), other |= mw[0].bark != mv[0].bark;
	}
	g1 &= seen == 127 && other && mv[0].at[0] > -.0201f && mv[0].at[0] < -.0199f && mv[0].at[1] > .2249f && mv[0].at[1] < .2251f && mv[0].tint == 0xff102030u;
	g1 &= build_moves(mv, &BU.part[0], &e, &vp, 500, 400, .05f, 2003, 0, 0) == 0; /* too far away to be seen */
	unsigned last = 0;
	for (unsigned t = 0; t < 40000; t += 37) {
		int c = build_moves(mv, &BU.part[1], &e, &vp, 500, 400, 1, 2003, t, 0), d = build_moves(mw, &BU.part[1], &e, &vp, 500, 400, 1, 2003, t, 1);
		step &= c <= 12 && d <= c && (t < 6000 || (c >= 10 && d >= 5 && d <= 6));
		for (int k = 0; k < c; k++)
			step &= mv[k].at[1] > mv[k].at[3] && mv[k].at[0] < mv[k].at[2] && mv[k].shade[0] > .25f && mv[k].shade[0] < .8f && (mv[k].bark & 255) < 2 && (mv[k].bark >> 8 & 255) < 2;
		if (c)
			step &= t == 0 || last == 0 || (int)(mv[0].tint >> 24) - (int)last < 40, last = mv[0].tint >> 24; /* the oldest: thin before it is gone */
	}
	struct build_part lamp = {0, 1, PART_LIGHT, 1, 1, 0, 0, 7, {-20, -40, 40, 30}, {1, .6f, .2f, .5f}};
	for (unsigned t = 0; t < 48000; t += 50)
		step &= build_moves(mv, &lamp, &e, &vp, 500, 400, 1, 2003, t, 0) == 1 && mv[0].frame[2] == -1 && mv[0].shade[0] >= .499f && mv[0].shade[0] <= 1.001f && mv[0].shade[1] < mv[0].shade[0];
	build_chad = NULL;
	check(g1 && step, "buildings: flags, lights and smoke move with the game's clock, each building in its own time, and only where one stands finished and seen");

	/* how many in each match */
	build_match(), cap_clear();
	BU.drew = BU.own = 0, build_chad = chad, chad[8] = 1;
	for (int i = 0; i < 40; i++) /* twenty buildings, each seen twice */
		*(short *)(chad + 0xa) = (short)(2000 + i / 2), build_count(0); /* the game counts buildings from 2000 */
	int m1 = BU.met[0] == 20 && !BU.met[1];
	chad[8] = 2, *(short *)(chad + 0xa) = 3, build_count(0), build_count(1); /* the same number, but another player's */
	*(short *)(chad + 0xa) = -1, build_count(0);                              /* only shown under the mouse */
	chad[8] = 255, *(short *)(chad + 0xa) = 5, build_count(0);                /* nobody's */
	m1 &= BU.met[0] == 21 && BU.met[1] == 1;
	BU.drew = 9, build_frame(), build_frame(); /* said once until there are twice as many */
	m1 &= count_of("this match so far: 21 buildings drawn new (at most 9 at once), 1 without a new picture") == 1 && count_of("this match so far") == 1 && BU.next == 44;
	build_match();
	m1 &= count_of("the match before: 21 buildings drawn new (at most 9 at once), 1 without") == 1 && !BU.met[0] && !BU.met[1] && !BU.most;
	build_match(), build_frame(); /* one without any: nothing is said */
	m1 &= count_of("the match before") == 1 && count_of("this match so far") == 1;
	chad[8] = 1, *(short *)(chad + 0xa) = 7, build_count(0), m1 &= BU.met[0] == 1; /* the same building's number in the next match counts again */
	build_match(), chad[8] = 0, build_chad = NULL;

	/* the trees in front of a building: seen from the south (small x + y is near, as v2 says), a plot of 4 x 4 tiles at 10000 10000 */
	{
		static const float at[8][2] = {{9400, 10000}, {10000, 9400}, {9500, 9500}, {10600, 10000}, {10000, 10600}, {9500, 10700}, {9500, 12500}, {6000, 6000}};
		float save_v[12], mid[3] = {10000, 10000, 0}, was[4];
		short which[BUILD_WOOD];
		int save_n = land_n, t1;
		land_cpy(save_v, land_cb.v0, sizeof save_v), land_cpy(was, land_pics[0].frame, sizeof was);
		land_cb.v0[0] = .7071f, land_cb.v0[1] = -.7071f, land_cb.v0[2] = 0, land_cb.v1[0] = land_cb.v1[1] = .3536f, land_cb.v1[2] = .866f, land_cb.v2[0] = land_cb.v2[1] = .6124f, land_cb.v2[2] = -.5f;
		land_pics[0].frame[0] = -.5f, land_pics[0].frame[1] = 0, land_pics[0].frame[2] = 1;
		land_n = 8;
		for (int i = 0; i < 8; i++)
			land_tr[i].at[0] = at[i][0], land_tr[i].at[1] = at[i][1], land_tr[i].at[2] = 0, land_tr[i].s = land_tr[i].sz = 500, land_tr[i].pic = 0;
		land_places();
		which[BUILD_WOOD - 1] = -1;
		int n = build_wood(which, mid, 384);
		t1 = n == 3 && which[2] == 2 && which[0] + which[1] == 1; /* the two at its near sides, then the nearest; none behind it, beside it or far in front */
		check(t1, "buildings: the trees on the near side of a building are drawn over it, the farthest first; those behind it, beside it and far away are not");
		for (int i = 0; i < 200; i++)
			land_tr[i].at[0] = 9400 - (float)(i % 20), land_tr[i].at[1] = 9400 - (float)(i / 20), land_tr[i].at[2] = 0, land_tr[i].s = land_tr[i].sz = 500, land_tr[i].pic = 0;
		land_n = 200, land_places(), which[BUILD_WOOD - 1] = -1, n = build_wood(which, mid, 384), t1 = n == BUILD_WOOD;
		for (int i = 1; i < n; i++)
			t1 &= land_dot(land_cb.v2, land_tr[which[i - 1]].at) >= land_dot(land_cb.v2, land_tr[which[i]].at) && which[i] != which[i - 1];
		check(t1, "buildings: with more trees in front than there is room for, no more than that are drawn, in their order");
		land_n = save_n, land_places(), land_cpy(land_cb.v0, save_v, sizeof save_v), land_cpy(land_pics[0].frame, was, sizeof was);
	}
	check(m1, "buildings: the log says for each match how many were drawn new, every building once");
	build_damage_cases();

	/* the reader waits for ever and keeps BU: it stays as it is, only out of use */
	BU.n = BU.n_part = 0, BU.told = 0, exe_base = save, exe_ok = save_ok, gfx_level = save_level, land_seen_t = -1e9, zero(&land_cb, sizeof land_cb);
	VirtualFree(lt_exe, 0, MEM_RELEASE);
	CloseHandle(BU.file), BU.file = NULL;
	DeleteFileA(tmp);
	lstrcpynA(build_file, save_file, MAX_PATH);
	lt_reset();
}
static void test_gfx_land(void)
{
	/* the file */
	static struct { struct land_head h; struct land_set s; struct land_pic p; struct land_hill m[LAND_FORMS]; struct land_rare r[2]; } f, g;
	char save_file[MAX_PATH], tmp[MAX_PATH], ini[MAX_PATH], v[8];
	lstrcpynA(save_file, land_file, MAX_PATH);
	GetTempPathA(MAX_PATH, tmp);
	lstrcpynA(ini, tmp, MAX_PATH), lstrcatA(ini, "ronfix_land_test.ini");
	lstrcatA(tmp, "ronfix_land_test.irl");
	zero(&f, sizeof f);
	f.h.magic = LAND_MAGIC, f.h.version = LAND_VERSION, f.h.size = sizeof f, f.h.n_set = 1, f.h.set_size = sizeof(struct land_set), f.h.n_pic = 1;
	f.h.set_off = (UINT)((char *)&f.s - (char *)&f), f.h.pic_off = (UINT)((char *)&f.p - (char *)&f);
	f.h.n_hill = LAND_FORMS, f.h.hill_off = (UINT)((char *)&f.m - (char *)&f);
	f.h.n_rare = 2, f.h.rare_off = (UINT)((char *)&f.r - (char *)&f), f.r[0].good = 8, f.r[1].good = LAND_RUINS;
	f.s.kind[0].n_pic = 1;
	for (int k = 0; k < LAND_FORMS; k++)
		f.m[k].nx = f.m[k].ny = 2, f.m[k].px = 5;
	lt_reset();
	lstrcpynA(land_file, tmp, MAX_PATH);
	lt_file(tmp, &f, sizeof f);
	int a1 = land_art() == 1 && land_n_set == 1 && land_n_pic == 1 && land_n_rare == 2 && land_rares[1].good == LAND_RUINS;
	int a2 = 1;
	for (int k = 0; k < 14; k++) {
		DWORD n = sizeof f;
		land_cpy(&g, &f, sizeof f);
		switch (k) {
		case 0: g.h.magic++; break;
		case 1: g.h.version++; break;
		case 8: g.h.version = 2; break;        /* the first test builds' */
		case 2: n -= 4; break;                 /* cut off */
		case 3: g.s.kind[0].n_pic = 2; break;  /* more pictures than there are */
		case 4: g.h.pic_off = sizeof f - 4; break; /* past the end of the file */
		case 5: g.s.kind[0].pic = 1; break;    /* a tree that is not there */
		case 6: g.h.pic_off = 0xfffffff0u; break;
		case 7: g.h.set_size -= 4; break;      /* another layout */
		case 9: g.h.n_hill = 0; break;         /* without mountains */
		case 10: g.h.hill_off += 4; break;
		case 11: g.m[15].nx = 65; break;       /* wider than there is room for */
		case 12: g.h.n_rare = LAND_RARES + 1; break;
		case 13: g.h.rare_off += 4; break;
		}
		lt_file(tmp, &g, n);
		a2 &= land_art() == 0;
	}
	DeleteFileA(tmp);
	int a3 = land_art() == 0 && !lstrcmpA(land_why, "ronfix\\land.irl is missing");
	check(a1 && a2 && a3, "landscape: its file read, and refused when missing, cut off, of another version or pointing outside itself");

	/* Graphics=3 without the file: level 2, the setting kept */
	WritePrivateProfileStringA("display", "Graphics", "3", ini);
	gt_reset();
	cap_clear();
	gfx_init(ini);
	GetPrivateProfileStringA("display", "Graphics", "", v, sizeof v, ini);
	check(gfx_level == 2 && !lstrcmpA(v, "3") && count_of("enhanced landscape is not possible") == 1, "landscape: without its file Graphics=3 is level 2, and the setting stays");
	DeleteFileA(ini);
	gt_reset();

	/* the hooks: all of the places or none, and the game's own code still runs behind them */
	unsigned char *save = exe_base;
	int save_ok = exe_ok, save_hooks = land_hooks;
	lt_exe = VirtualAlloc(0, 0xb00000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	exe_base = lt_exe, exe_ok = 1, land_hooks = 0;
	static const struct { DWORD at; const char *is; } p[13] = {{0x905a10, "538bdc83ec0883e4f8"}, {0x905910, "558beca1"}, {0x9234f0, "c7812401000000000000"}, {0x655d80, "558bec568b750885f6"}, {0x655e70, "558bec83ec20"},
	    {0x843f10, "558bec5156"}, {0x843ed0, "8b8194020000c7819802000006000000c3"}, {0x843fe0, "558bec51a1"}, {0x9236f0, "558bec83ec40"}, {0x8551f0, "558bec6aff"}, {0x852f70, "558bec6aff"},
	    {0x8e9080, "558bec6affb8050000008be55dc20400"}, {0x8e7300, "558bec64a100000000b8060000008be55dc20800"}};
	for (int i = 0; i < 13; i++)
		ut_put(LT_X(p[i].at), p[i].is);
	ut_put(LT_X(0x718a96), "83b89402000006");
	LT_X(0x655e70)[2] ^= 1; /* one of them is another build's */
	int b1 = !land_hook() && land_hooks < 0;
	for (int i = 0; i < 13; i++)
		b1 &= LT_X(p[i].at)[0] != 0xe9;
	LT_X(0x655e70)[2] ^= 1;
	land_hooks = 0;
	int b2 = land_hook() && land_hooks == 1 && LT_X(0x718a9c)[0] == 7;
	for (int i = 0; i < 13; i++)
		b2 &= LT_X(p[i].at)[0] == 0xe9;
	static unsigned char cam[0x400];
	zero(cam, sizeof cam);
	*(unsigned char **)LT_X(0xc06200) = cam;
	gt_jmp(LT_X(0x844b80), (void *)lt_outdate);
	void(__attribute__((fastcall)) * in1)(void *) = (void(__attribute__((fastcall)) *)(void *))(void *)LT_X(0x843ed0);
	LI(cam, 0x294) = 5, LI(cam, 0x298) = 5;
	in1(cam);
	int b3 = LI(cam, 0x298) == 6 && land_zoom == 0;
	check(b1 && b2 && b3, "landscape: thirteen places in the game's code changed only when all are as expected; the game's own function runs behind the change");
	lt_hills();

	/* the closer zoom: only with the landscape on and in view, two steps, back to exactly the game's distance */
	LI(cam, 0x294) = 6, LF(cam, 0x338) = 18541.2f, LF(cam, 0x2f0) = 18541.2f;
	in1(cam);
	int c1 = land_zoom == 0;
	gfx_level = GFX_LAND, L.ok = 1, land_seen_t = land_now();
	LI(cam, 0x360) = 1; /* the game holds the camera */
	in1(cam);
	int c2 = land_zoom == 0;
	LI(cam, 0x360) = 0;
	in1(cam), in1(cam), in1(cam);
	int c3 = land_zoom == 2;
	lt_outdated = 0;
	for (int i = 0; i < 40 && land_zoom_way; i++)
		Sleep(16), land_between();
	int c4 = LF(cam, 0x2f0) == 18541.2f * .5f && lt_outdated >= 5 && LI(cam, 0x290) == 1;
	land_seen_t = land_now();
	int c5 = land_closer(-1) && land_closer(-1) && !land_closer(-1);
	for (int i = 0; i < 40 && land_zoom_way; i++)
		Sleep(16), land_between();
	c5 &= LF(cam, 0x2f0) == 18541.2f;
	land_seen_t = land_now();
	in1(cam);
	for (int i = 0; i < 40 && land_zoom_way; i++)
		Sleep(16), land_between();
	LF(cam, 0x2f0) = 27811.7f; /* the game goes to a distance of its own */
	land_between();
	int c6 = land_zoom == 0 && land_zoom_now == 1 && LF(cam, 0x2f0) == 27811.7f;
	check(c1 && c2 && c3 && c4 && c5 && c6, "landscape: the closer zoom has two steps, only with the landscape on and a free camera, glides there and back, and gives way to the game's own");

	/* the rares and the ruins: ours are remembered and not drawn, all else goes to the game's own functions, called as GraphicPieces::draw calls them */
	{
		typedef int(__attribute__((thiscall)) * goodfn)(void *, void *);
		typedef int(__stdcall * itemfn)(void *, void *);
		goodfn good = (goodfn)(void *)LT_X(0x8e9080);
		itemfn item = (itemfn)(void *)LT_X(0x8e7300);
		static unsigned char gp[0xe00], ch[0x100];
		int save_n = land_n_rare, save_draw = land_draw_rares, save_level = gfx_level;
		zero(gp, sizeof gp), zero(ch, sizeof ch), zero(land_ra, sizeof land_ra);
		land_ra_n = 0, land_ra_now = 5, land_ra_warm = 2, land_draw_rares = 1, land_ra_t = land_now(), land_n_rare = 2, land_rares[0].good = 5, land_rares[1].good = 7;
		/* their numbers come from the names in the game's records: two texts of the game's kinds, one it keeps itself and one that is only pointed at */
		static unsigned char ty[10][0x100];
		static unsigned char *tl[10];
		static const WCHAR w1[] = L"..Diamonds", w2[] = L"Sugar";
		static const void *guts[4];
		zero(ty, sizeof ty), zero(tl, sizeof tl);
		for (int i = 0; i < 10; i++)
			tl[i] = i == 3 ? NULL : ty[i];
		guts[0] = w1, *(const void **)(ty[8] + 0xb0) = guts, *(unsigned short *)(ty[8] + 0xb6) = 2;
		*(const void **)(ty[7] + 0xb0) = w2, ty[7][0xba] = 1;
		*(unsigned char ***)LT_X(0xc096f4) = tl, LI(LT_X(0xc096e8), 0) = 10;
		land_rares[0].name = land_word(L"diamonds"), land_rares[1].name = 0, land_ra_named = 0;
		land_rare_numbers();
		int n1 = land_rares[0].good == 8 && land_rares[1].good == LAND_RUINS && land_ra_named;
		land_rares[0].name = land_word(L"SUGAR"), land_rare_numbers();
		n1 &= land_rares[0].good == 7;
		land_rares[0].name = land_word(L"seals"), land_rare_numbers();
		n1 &= land_rares[0].good == -1; /* unknown: the game's own */
		check(n1, "landscape: the rares take their numbers from the names in the game's records, and one it does not know stays the game's");
		land_rares[0].name = land_word(L"diamonds"), land_ra_named = 0; /* asked for with the first rare of a match */
		LI(gp, 0xd58) = 500, LI(gp, 0xd60) = 900, *(unsigned char **)LT_X(0xc06214) = gp;
		LF(ch, 0x2c) = 1000, LF(ch, 0x30) = 2000, LF(ch, 0x34) = 30, LI(ch, 4) = 508;
		gfx_level = 2, L.ok = 1;
		int r1 = good(gp, ch) == 5 && !land_ra_n; /* another look is chosen */
		gfx_level = GFX_LAND, land_easy = LAND_OFF;
		r1 &= good(gp, ch) == 5 && !land_ra_n; /* the card could not keep up */
		land_easy = 0, land_ra_t = land_now() - 1500;
		r1 &= good(gp, ch) == 5 && !land_ra_n; /* our pass does not run: another scene */
		land_ra_t = land_now();
		int r2 = good(gp, ch) == 0 && land_ra_n == 1 && land_ra[0].seen == 5 && land_ra[0].at[1] == 2000;
		land_ra_now = 6;
		r2 &= good(gp, ch) == 0 && land_ra_n == 1 && land_ra[0].seen == 6; /* the same again */
		LF(ch, 0x2c) = 1192;
		r2 &= good(gp, ch) == 0 && land_ra_n == 2;
		LI(ch, 4) = 509;
		int r3 = good(gp, ch) == 5 && land_ra_n == 2; /* no picture for this one */
		LI(ch, 4) = 900;
		r3 &= item(ch, gp) == 0 && land_ra_n == 3 && land_ra[2].kind == 1;
		LI(ch, 4) = 901;
		r3 &= item(ch, gp) == 6 && land_ra_n == 3;
		LI(ch, 4) = 508;
		for (int i = 0; i < LAND_RARE_N + 5; i++) /* more than there is room for: the game draws them; long unseen ones make room */
			LF(ch, 0x2c) = 5000.f + (float)i, good(gp, ch);
		int r4 = land_ra_n == LAND_RARE_N && good(gp, ch) == 5;
		land_ra_now += 700;
		r4 &= good(gp, ch) == 0 && land_ra_n == LAND_RARE_N;
		check(r1 && r2 && r3 && r4, "landscape: the rares and the ruins it has pictures of are remembered for our pass, all others stay the game's");

		/* those asked for before a pause (the last picture of a match, then a load) are not drawn in the picture after it; the game draws its own until ours are known */
		land_ra_n = 1, land_ra[0].seen = land_ra_now, land_ra[0].kind = 0, land_ra_t = land_now() - 5000;
		land_draw_the_rares(NULL, NULL, NULL, .016f); /* nothing to draw: no Direct3D needed */
		int q1 = land_ra_n == 0 && land_ra_warm == 1;
		LI(ch, 4) = 508, LF(ch, 0x2c) = 1000;
		q1 &= good(gp, ch) == 5 && land_ra_n == 1 && land_ra[0].seen == land_ra_now; /* remembered, and drawn by the game this once */
		land_ra_now++;
		land_draw_the_rares(NULL, NULL, NULL, .016f);
		q1 &= good(gp, ch) == 0 && land_ra_n == 1;
		check(q1, "landscape: after a pause no rare of the time before it is drawn, and none is missing");

		/* another match: nothing that was remembered outlives it */
		static unsigned char world[0x40], rec[0x600], set[0x40];
		static const WCHAR *names[2] = {L"Dirty", L"Snowy"};
		void *save_w = *(void **)LT_X(0xc061d0), *save_r = *(void **)LT_X(0xc061ec), *save_s = *(void **)LT_X(0xe885f0);
		zero(world, sizeof world), zero(rec, sizeof rec), zero(set, sizeof set);
		LI(world, 0) = LI(world, 4) = 60, LI(rec, 0x550) = 100, *(const WCHAR **)set = names[0], *(unsigned short *)(set + 4) = 1;
		*(void **)LT_X(0xc061d0) = world, *(void **)LT_X(0xc061ec) = rec, *(void **)LT_X(0xe885f0) = set;
		int m[6] = {0};
		for (int k = 0; k < 6; k++) {
			if (k == 1)
				land_match(); /* the match the lists are of */
			land_n = 3, land_mark_n = 2, land_ra_n = 1, land_ra_warm = 2, land_told = 300, land_hc = 241, HL.of = world, HL.ok = 1, land_stale = 0, land_dirty = 0, land_lit[7].key = 9;
			land_cleared = k == 3;
			if (k == 1 || k == 5)
				LI(rec, 0x550) += k == 1 ? 1 : 900;
			if (k == 2)
				*(const WCHAR **)set = names[1]; /* another landscape at the same address */
			if (k == 3)
				LI(rec, 0x550) = 4; /* a new match on the same map, or a recording that jumped back; the game has named its trees anew */
			if (k == 4)
				LI(world, 0) = 72; /* another size */
			if (k == 5)
				land_was.t -= 2000; /* a saved game of the same map, further on */
			land_match();
			int gone = land_ra_n == 0 && land_ra_warm == 0 && land_told == 0 && land_hc == 0 && !HL.of && !HL.ok && !land_lit[7].key && !land_cleared;
			int kept = land_ra_n == 1 && land_ra_warm == 2 && land_told == 300 && land_hc == 241 && HL.of == world && HL.ok && land_lit[7].key == 9;
			m[k] = k == 1 ? kept && land_n == 3 && land_mark_n == 2 && !land_stale : k == 3 ? gone && land_n == 3 && !land_stale : k == 5 ? gone && land_n == 3 && land_stale : gone && land_n == 0 && land_mark_n == 0 && land_stale;
		}
		check(m[0] && m[1] && m[2] && m[3] && m[4] && m[5], "landscape: trees, rares, mountains, land and marked tiles of one match are forgotten when another one begins, and kept while it runs");
		*(void **)LT_X(0xc061d0) = save_w, *(void **)LT_X(0xc061ec) = save_r, *(void **)LT_X(0xe885f0) = save_s;
		land_n = land_mark_n = land_hc = land_stale = land_dirty = land_ra_warm = land_told = 0, HL.of = NULL, HL.ok = 0, land_lit[7].key = 0, zero(&land_was, sizeof land_was);
		land_n_rare = save_n, land_draw_rares = save_draw, gfx_level = save_level, land_ra_n = 0, land_ra_now = 1, land_ra_t = -1e9;
		*(unsigned char **)LT_X(0xc06214) = NULL;
	}

	/* the trees a woodcutter's camp would cover: the game's last call per picture names their tiles, and how much greener */
	lt_reset();
	static int tiles[4] = {10, 20, 11, 20}, list[8];
	int arg[4] = {0, (int)list, (128 + 77) << 8, 0};
	float in[3] = {10 * 192 + 5, 20 * 192 + 190, 0}, out[3] = {12 * 192 + 5, 20 * 192 + 190, 0};
	list[1] = 2, list[4] = (int)tiles;
	land_dirty = 0, land_mark_n = 0;
	land_marks(arg);
	int m1 = land_mark_n == 2 && land_mark_by == 77 && land_dirty == 6 && land_marked(in) && !land_marked(out);
	land_dirty = 0, land_marks(arg);
	int m2 = land_dirty == 0; /* nothing new */
	arg[2] = (128 + 78) << 8, land_marks(arg);
	int m3 = land_dirty == 2; /* the green comes and goes: the same trees */
	tiles[2] = 12, land_dirty = 0, land_marks(arg);
	int m4 = land_dirty == 6 && land_marked(out);
	arg[1] = 0, land_dirty = 0, land_marks(arg);
	int m5 = !land_mark_n && !land_marked(in) && land_dirty == 6;
	list[1] = 1 << 20, list[4] = 0, arg[1] = (int)list, land_marks(arg); /* a list without tiles */
	int m6 = !land_mark_n;
	check(m1 && m2 && m3 && m4 && m5 && m6, "landscape: the trees under a woodcutter's camp are the ones on the tiles the game names, until it names none");

	/* the step-down */
	lt_reset();
	cap_clear();
	gfx_level = GFX_LAND;
	double t = 1000;
	land_ms = 4;
	for (int i = 0; i < 2000; i++)
		land_easier(t += 16.7);
	int d1 = land_easy == 0; /* 60 a second */
	for (int i = 0; i < 400; i++)
		land_easier(t += 40);
	int d2 = land_easy == 0; /* slow, but not for the landscape: 4 of 40 ms */
	land_ms = 14;
	for (int i = 0; i < 400; i++)
		land_easier(t += 40);
	d2 &= land_easy == 0; /* a card that is not asked for more: it clocks down in a menu */
	land_behind = .9f;
	for (int i = 0; i < 60; i++)
		land_easier(t += 40);
	int d3 = land_easy == 0; /* for less than three seconds: something else was busy for a moment */
	for (int i = 0; i < 30; i++)
		land_easier(t += 40);
	d3 &= land_easy == 1;
	for (int i = 0; i < 50; i++)
		land_easier(t += 40);
	int d4 = land_easy == 1; /* time to take effect */
	land_ms = 1;
	for (int i = 0; i < 400; i++)
		land_easier(t += 40);
	int d5 = land_easy == 1 && count_of("without the darker corners") == 1;
	land_easier(t += 3000); /* a load is not a slow frame */
	d5 &= land_easy == 1;
	land_ms = 14, land_easy = 2; /* from 1 to 2 the shadows' map is made again: that needs a device */
	for (int i = 0; i < 2000; i++)
		land_easier(t += 40);
	int d6 = land_easy == LAND_OFF && count_of("from now on the game's own landscape") == 1; /* the last step: nothing of it */
	check(d1 && d2 && d3 && d4 && d5 && d6, "landscape: less of it only while the frames are slow because of it for three seconds, one step at a time");
	int e[4];
	for (int k = 0; k < 4; k++) { /* a minute and a bit at 60 a second, from the first step; the last one from the end */
		land_ms = 3, land_easy = k < 3 ? 1 : LAND_OFF, land_taken = k < 3 ? k : 0;
		for (int i = 0; i < 3000; i++)
			land_easier(t += 16.7);
		int soon = land_easy;
		for (int i = 0; i < 1500; i++)
			land_easier(t += 16.7);
		e[k] = soon * 10 + land_easy;
	}
	check(e[0] == 10 && e[1] == 10 && e[2] == 11 && e[3] == LAND_OFF * 11 && count_of("for a minute: again everything") == 2,
	      "landscape: a step is taken back after a minute of fast frames, twice at most, and never the last one");
	lt_reset();
	gt_reset();
	exe_base = save, exe_ok = save_ok, land_hooks = save_hooks;
	VirtualFree(lt_exe, 0, MEM_RELEASE);
	lstrcpynA(land_file, save_file, MAX_PATH);
}

/* ---------------------------------------------------------------- the picture's way to the screen (gfxflip.c)
 * Only with -DGT_FLIP: never run so far. gt_run makes small pieces of machine code, and on 2026-12-24 this PC's security software refused the whole
 * test library with it in. That is respected: these points were checked in the copy of the game instead (reverse/graphics-engine.md, 13d). */
#ifdef GT_FLIP
static void gt_put_gp(void) /* the real bytes */
{
	unsigned char *f = GT_D(GP_SHOW), *st = GT_D(GP_STATE);
	ut_put(f, "833d"), *(unsigned char **)(f + 2) = GT_D(GP_MAY), ut_put(f + 6, "0074188b910805000085d2740e8b026a00ffb15005000052ff5020c20400");
	*(unsigned char **)GT_D(GP_SHOW_SLOT) = f;
	ut_put(GT_D(GP_NEW), "8b0850ff512885c0"), ut_put(GT_D(GP_FULL_A), "508b08ff5128"), ut_put(GT_D(GP_FULL_B), "5052ff5128"), ut_put(GT_D(GP_FULL_C), "5056ff5228");
	ut_put(st, "558bec83e4f883ec0ca1"), *(unsigned char **)(st + 10) = GT_D(GFX_COOKIE), ut_put(st + 14, "33c48944240853568b75"), ut_put(st + 0x44, "f7465000002000");
	*(unsigned char **)GT_D(GP_STATE_SLOT) = st;
	ut_put(GT_D(GP_SMALL), "558bec83ec14a1"), ut_put(GT_D(GP_SMALL_AT), "e85dbeffff33c05e");
}
static int gt_goes(DWORD at, void *to) { return GT_D(at)[0] == 0xE8 && *(int *)(GT_D(at) + 1) == (int)((unsigned char *)to - (GT_D(at) + 5)); }
/* the places in d3dgl.dll, run as they are there: registers and arguments as at each of them; *stack = how far the stack is off afterwards */
static int __attribute__((noinline)) gt_run(DWORD at, int nbytes, const int *regs, const int *args, int n, int *stack)
{
	static unsigned char *code;
	if (!code)
		code = VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	unsigned char *c = code;
	/* push ebp / mov ebp,esp / push ebx / push esi / push edi, the arguments, the registers, the place itself, what is left of the stack */
	*c++ = 0x55, *c++ = 0x89, *c++ = 0xE5, *c++ = 0x53, *c++ = 0x56, *c++ = 0x57;
	for (int i = n - 1; i >= 0; i--)
		*c++ = 0x68, *(int *)c = args[i], c += 4;
	*c++ = 0xB8, *(int *)c = regs[0], c += 4; /* eax */
	*c++ = 0xB9, *(int *)c = regs[1], c += 4; /* ecx */
	*c++ = 0xBA, *(int *)c = regs[2], c += 4; /* edx */
	*c++ = 0xBE, *(int *)c = regs[3], c += 4; /* esi */
	unsigned char *from = GT_D(at);
	for (int i = 0; i < nbytes; i++)
		c[i] = from[i];
	if (c[0] == 0xE8)
		*(int *)(c + 1) = (int)(from + 5 + *(int *)(from + 1) - (c + 5));
	c += nbytes;
	*c++ = 0x0F, *c++ = 0x98, *c++ = 0xC2; /* sets dl: the sign, as the game's jump after the test sees it */
	*c++ = 0x8D, *c++ = 0x4D, *c++ = 0xF4; /* lea ecx,[ebp-12] */
	*c++ = 0x29, *c++ = 0xE1;              /* sub ecx,esp */
	*c++ = 0x89, *c++ = 0x0D, *(int **)c = stack, c += 4;
	*c++ = 0x88, *c++ = 0x15, *(int **)c = stack + 1, c += 4;
	*c++ = 0x8D, *c++ = 0x65, *c++ = 0xF4, *c++ = 0x5F, *c++ = 0x5E, *c++ = 0x5B, *c++ = 0x5D, *c++ = 0xC3;
	FlushInstructionCache(GetCurrentProcess(), code, 4096);
	return ((int (*)(void))code)();
}
/* an object with one function at +28h, for the calls that end in it */
static int gt_was[5], gt_was_n, gt_was_r;
static int WINAPI gt_full_fn(int s, int full, int out) { return gt_was[0] = s, gt_was[1] = full, gt_was[2] = out, gt_was_n++, gt_was_r; }
static int WINAPI gt_new_fn(int f, int dev, int desc, int out)
{
	gt_was[0] = f, gt_was[1] = dev, gt_was[2] = desc, gt_was[3] = out, gt_was_n++;
	DXGI_SWAP_CHAIN_DESC *d = (DXGI_SWAP_CHAIN_DESC *)desc;
	gt_was[4] = (int)d->SwapEffect * 100 + (int)d->BufferCount * 10 + d->Windowed;
	return gt_was_r && gt_was_n == 1 ? gt_was_r : (*(int *)out = 4711, 0);
}
static int gt_small_n, gt_state_n;
static void gt_small_fn(void) { gt_small_n++; }
static void __attribute__((fastcall)) gt_state_fn(void *c, int edx, void *st) { (void)c, (void)edx, (void)st, gt_state_n++; }

static void test_gfx_flip(void)
{
	static void *vt[16], *obj[2];
	int st[2], out = 0;
	/* the checks */
	unsigned char *other[2], *was = gt_d3d; /* checked once for each d3dgl.dll */
	for (int i = 0; i < 2; i++)
		other[i] = VirtualAlloc(0, GFX_D3D_IMG, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	gt_reset(), gt_d3d = other[0], gt_make_d3d();
	gfx_d3d = gt_d3d;
	cap_clear();
	gp_hook();
	int a1 = count_of("not as expected in d3dgl.dll") == 1 && *(void **)GT_D(GP_SHOW_SLOT) == 0 && GT_D(GP_NEW)[0] == 0;
	gt_d3d = other[1], gt_make_d3d(), gt_put_gp(), gfx_d3d = gt_d3d;
	/* the calls as the game makes them, before and after */
	vt[10] = (void *)gt_new_fn, obj[0] = vt;
	DXGI_SWAP_CHAIN_DESC d;
	zero(&d, sizeof d);
	d.BufferCount = 2, d.Windowed = TRUE, d.SampleDesc.Count = 1, d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM, d.OutputWindow = (HWND)77;
	int regs[4] = {(int)obj, 0, 0, 0}, args[3] = {55, (int)&d, (int)&out};
	gt_was_n = gt_was_r = 0;
	int b0 = gt_run(GP_NEW, 8, regs, args, 3, st) == 0 && st[0] == 0 && gt_was_n == 1 && gt_was[0] == (int)obj && gt_was[1] == 55 && gt_was[3] == (int)&out && gt_was[4] == 21 && out == 4711; /* the test's own check */
	gp_hook();
	int a2 = gt_goes(GP_NEW, (void *)gp_new_at) && gt_goes(GP_FULL_A, (void *)gp_full_a) && gt_goes(GP_FULL_B, (void *)gp_full_b) && gt_goes(GP_FULL_C, (void *)gp_full_c) && GT_D(GP_NEW)[7] == 0x90 && GT_D(GP_FULL_A)[5] == 0x90 &&
	         *(void **)GT_D(GP_SHOW_SLOT) == (void *)gp_show && *(void **)GT_D(GP_STATE_SLOT) == (void *)gp_state && gt_goes(GP_SMALL_AT, (void *)gp_small) && GT_D(GP_SMALL_AT)[5] == 0x33;
	check(a1 && a2, "way to the screen: d3dgl's five places and two slots are changed when every byte is as expected, else none");
	gt_was_n = 0, out = 0;
	int b1 = gt_run(GP_NEW, 8, regs, args, 3, st) == 0 && st[0] == 0 && st[1] == 0 && gt_was_n == 1 && gt_was[0] == (int)obj && gt_was[1] == 55 && gt_was[2] != (int)&d && gt_was[3] == (int)&out && gt_was[4] == 331 && out == 4711 && gp_flip &&
	         d.BufferCount == 2 && !d.SwapEffect;
	gt_was_n = 0, gt_was_r = (int)0x80070005, gp_hwnd = 0;
	int b2 = gt_run(GP_NEW, 8, regs, args, 3, st) == 0 && st[0] == 0 && gt_was_n == 2 && gt_was[2] == (int)&d && !gp_flip && count_of("the game's own way") == 1; /* refused: the game's own request */
	gt_was_n = 0, gt_was_r = 0, d.Windowed = FALSE;
	int b3 = gt_run(GP_NEW, 8, regs, args, 3, st) == 0 && gt_was_n == 1 && gt_was[2] == (int)&d && !gp_flip; /* exclusive full screen */
	gp_hwnd = (HWND)77, gt_was_n = 0;
	int b4 = gt_run(GP_NEW, 8, regs, args, 3, st) == 0 && gt_was[4] == 331 && gp_flip; /* the window has had such a chain: never one of the old kind again */
	gp_want = 0, d.Windowed = TRUE, gt_was_n = 0;
	int b5 = gt_run(GP_NEW, 8, regs, args, 3, st) == 0 && gt_was[2] == (int)&d && !gp_flip;
	gp_want = 1, gt_was_n = 0, gt_was_r = 0;
	check(b0 && b1 && b2 && b3 && b4 && b5, "way to the screen: a window's pictures are asked for as flips of three; exclusive full screen, Flip=0 and a refusal get the game's own request, arguments and stack as before");
	/* full screen */
	vt[10] = (void *)gt_full_fn;
	int ok = 1;
	for (int k = 0; k < 3; k++) {
		static const DWORD at[3] = {GP_FULL_A, GP_FULL_B, GP_FULL_C};
		int one[2] = {1, 99}, last[1] = {99};
		int r1[4] = {k ? 1 : (int)obj, (int)vt, k == 1 ? (int)obj : (int)vt, (int)obj};
		for (int way = 0; way < 3; way++) { /* the game's way; a flip chain to full screen: not now; and back to the window */
			gp_flip = way > 0, gp_chain = (IDXGISwapChain *)obj, gt_was_n = 0;
			one[0] = way < 2, r1[0] = k ? way < 2 : (int)obj;
			int h = gt_run(at[k], k ? 5 : 6, r1, k ? last : one, k ? 1 : 2, st);
			ok &= h == 0 && st[0] == 0 && gt_was_n == (way != 1) && (way == 1 || (gt_was[0] == (int)obj && gt_was[1] == (way < 2) && gt_was[2] == 99));
		}
	}
	check(ok && count_of("exclusive full screen: from the next start") == 1, "way to the screen: the three places that change to full screen do so with the game's own chain, and leave a flip chain a window");
	/* the small pictures: always while a material asks for them, else every thirtieth */
	gt_jmp(GT_D(GP_SMALL), (void *)gt_small_fn), gt_jmp(GT_D(GP_STATE), (void *)gt_state_fn);
	FlushInstructionCache(GetCurrentProcess(), gt_d3d, GFX_D3D_IMG);
	static unsigned char state[0x60];
	gp_n = 1, gt_small_n = gt_state_n = 0;
	for (; gp_n < 301; gp_n++)
		gp_state(0, 0, state), gp_small();
	int c1 = gt_small_n == 10 && gt_state_n == 300;
	*(UINT *)(state + 0x50) = 0x200010, gp_state(0, 0, state), gt_small_n = 0, *(UINT *)(state + 0x50) = 0x10;
	for (; gp_n < 421; gp_n++)
		gp_state(0, 0, state), gp_small();
	int c2 = gt_small_n == 120;
	for (; gp_n < 721; gp_n++)
		gp_small();
	check(c1 && c2 && gt_small_n == 130, "way to the screen: the small copies of the scene are made while the water asks for them and two seconds more, else for one picture in thirty");
	/* a real chain on a window nobody sees */
	HMODULE dx = LoadLibraryA("dxgi.dll"), d3 = LoadLibraryA("d3d11.dll");
	HRESULT(WINAPI * mk)(const GUID *, void **) = dx ? (void *)GetProcAddress(dx, "CreateDXGIFactory1") : 0;
	PFN_D3D11_CREATE_DEVICE cd = d3 ? (void *)GetProcAddress(d3, "D3D11CreateDevice") : 0;
	static const GUID iid_f = {0x7b7166ec, 0x21c7, 0x44ae, {0xb2, 0x1a, 0xc9, 0xae, 0x32, 0x1a, 0xe3, 0x69}}, iid_t = {0x6f15aaf2, 0xd208, 0x4e89, {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};
	IDXGIFactory *f = 0;
	ID3D11Device *dev = 0;
	ID3D11DeviceContext *cx = 0;
	IDXGISwapChain *sc = 0;
	ID3D11Texture2D *bb = 0, *rd = 0;
	ID3D11RenderTargetView *rt = 0, *now = 0;
	HWND w = CreateWindowExA(0, "STATIC", "ronfix test", WS_POPUP, 0, 0, 64, 32, 0, 0, 0, 0);
	gt_reset();
	gfx_d3d = gt_d3d;
	d.OutputWindow = w, d.BufferDesc.Width = 64, d.BufferDesc.Height = 32, d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, d.Windowed = TRUE;
	int real = mk && cd && w && SUCCEEDED(mk(&iid_f, (void **)&f)) && SUCCEEDED(cd(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dev, NULL, &cx)) && SUCCEEDED(gp_new(f, (IUnknown *)dev, &d, &sc));
	if (!real || !gp_flip)
		say("info: no flip chain here: the last check of the way to the screen is left out\r\n");
	else {
		static unsigned char sys[0x600];
		static const float col[3][4] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
		D3D11_TEXTURE2D_DESC td;
		D3D11_MAPPED_SUBRESOURCE m;
		unsigned seen[3] = {0, 0, 0};
		int bound = 1;
		zero(sys, sizeof sys);
		*(void **)(sys + 0x478) = dev, *(void **)(sys + 0x47c) = cx, *(void **)(sys + 0x508) = sc, *(int *)(sys + 0x550) = 0, *(int *)GT_D(GP_MAY) = 1;
		IDXGISwapChain_GetBuffer(sc, 0, &iid_t, (void **)&bb);
		ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)bb, NULL, &rt);
		ID3D11Texture2D_GetDesc(bb, &td);
		td.Usage = D3D11_USAGE_STAGING, td.BindFlags = 0, td.CPUAccessFlags = D3D11_CPU_ACCESS_READ, td.MiscFlags = 0;
		ID3D11Device_CreateTexture2D(dev, &td, NULL, &rd);
		for (int k = 0; k < 9; k++) { /* one colour, shown; what does the next picture start from? The last three times it does not matter: a match */
			ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, NULL);
			ID3D11DeviceContext_ClearRenderTargetView(cx, rt, col[k % 3]);
			gp_whole = k > 5;
			gp_show(sys, 0, 0);
			ID3D11DeviceContext_OMGetRenderTargets(cx, 1, &now, NULL);
			bound &= now == rt && gp_n == (unsigned)k + 1 && !gp_whole;
			GFX_REL(now);
			ID3D11DeviceContext_CopyResource(cx, (ID3D11Resource *)rd, (ID3D11Resource *)bb);
			if (k < 6 && SUCCEEDED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)rd, 0, D3D11_MAP_READ, 0, &m))) {
				seen[k % 3] += (*(unsigned *)m.pData & 0xffffff) == 0xffu << (k % 3 * 8);
				ID3D11DeviceContext_Unmap(cx, (ID3D11Resource *)rd, 0);
			}
		}
		check(bound && seen[0] == 2 && seen[1] == 2 && seen[2] == 2, "way to the screen: after a picture is shown its target is bound again, and outside a match the next one starts from what was shown");
	}
	/* the times */
	cap_clear();
	gp_flip = 1, gp_whole = 1, gfx_level = GFX_LAND, land_ms = 3.5f, gp_t.card = 90, gp_t.n_card = 10;
	double t = 5000;
	gp_count(t), gp_count(t += 5000), zero(gp_t.ms, sizeof gp_t.ms), gp_t.n = 0, gp_t.sum = 0; /* a load is no picture */
	for (int i = 0; i < 3100; i++)
		gp_count(t += i % 10 ? 17.1 : 47.1);
	int e1 = count_of("1 minutes of play: 50.0 pictures a second, half of them within 17.25 ms, 95 of 100 within 47.25; the card works up to 9.0 ms on one, 3.5 of them for IRoN's landscape; from the mouse to the screen 0 ms") == 1;
	check(count_of("GFX memory now: the game has ") == 1 && count_of("has 0 MB of addresses") == 0 && count_of("largest piece 0 MB") == 0, "graphics memory: what the game and the card have left is a line of its own in the log");
	check(e1 && gp_t.n < 200, "way to the screen: how long the pictures of a match took is in the log, after the first minute for the first time");
	GFX_REL(rt);
	GFX_REL(rd);
	GFX_REL(bb);
	zero(&gp_t, sizeof gp_t);
	GFX_REL(sc);
	GFX_REL(cx);
	GFX_REL(dev);
	GFX_REL(f);
	if (w)
		DestroyWindow(w);
	gt_reset();
	gt_d3d = was, gfx_d3d = 0;
	VirtualFree(other[0], 0, MEM_RELEASE), VirtualFree(other[1], 0, MEM_RELEASE);
}

#endif

/* "enhanced" chosen without its files (gfxfetch.c): a wish, fetched by the updater, on once they are in */
static int gf_ini(const char *want)
{
	char v[8];
	GetPrivateProfileStringA("display", "Graphics", "", v, sizeof v, gfx_ini);
	return !lstrcmpA(v, want);
}
/* the units' one file (gfxunit.c, tools/units/one.py) */
static void test_units_skirt(void)
{
	static struct unit_mesh m;
	static float out[5 * 12];
	zero(&m, sizeof m);
	m.nb = 5;
	m.start[0] = 7, m.num[0] = 0;   /* a thigh */
	m.start[1] = 9, m.num[1] = 4;   /* a part this figure does not have */
	m.start[2] = -2, m.num[2] = 0;  /* cloth: with the thigh */
	m.start[3] = -5, m.num[3] = 1;  /* cloth: with what is not there */
	m.start[4] = -3, m.num[4] = 99; /* cloth: with no bone of the file */
	for (int i = 0; i < 12; i++)
		out[i] = (float)i + 1, out[24 + i] = out[36 + i] = out[48 + i] = -1;
	unsigned long long got = unit_standins(&m, out, 1);
	int same = 1;
	for (int i = 0; i < 12; i++)
		same &= out[24 + i] == (float)i + 1 && out[36 + i] == -1 && out[48 + i] == -1;
	check(got == 1ull << 2 && same, "units: a skirt's bone goes with its thigh until a clip of ours moves it, and with no bone that is not there");
}
/* the rare spies (gfxunit.c): the same choice from the same numbers, about as often as the table says */
static void test_units_rare(void)
{
	int n50 = 0, n500 = 0, same = 1, other = 0, all = 0;
	for (int who = 0; who < 8; who++)
		for (int u = 0; u < 2000; u++) {
			unsigned lot = unit_lot(12345, who, u);
			n50 += unit_lucky(lot, 50), n500 += unit_lucky(lot, 500), all += unit_lucky(lot, 1);
			same &= lot && lot == unit_lot(12345, who, u);
			other += unit_lucky(lot, 50) != unit_lucky(unit_lot(12346, who, u), 50);
		}
	check(same && all == 16000 && n50 > 256 && n50 < 384 && n500 > 14 && n500 < 54 && other > 400 && !unit_lucky(0, 50) && unit_lucky(0, 1),
	      "units: a rare look comes to one unit in so many, to others in another match, and to nothing that is no unit");
	char p[MAX_PATH];
	int ok = 1;
	unit_picture_name(p, "C:\\a~1\\units\\spy~6na-near.msh", "-n"), ok &= !lstrcmpA(p, "C:\\a~1\\units\\spy-near-n");
	unit_picture_name(p, "C:\\units\\a1-bowman-far.msh", ""), ok &= !lstrcmpA(p, "C:\\units\\a1-bowman-far");
	check(ok, "units: one set of pictures for the same figure's meshes, whatever the folder's name");
	static struct unit_mesh m;
	static float out[2 * 12];
	zero(&m, sizeof m);
	m.nb = 2, m.start[0] = 7, m.start[1] = -6, m.num[1] = 0;
	for (int i = 0; i < 24; i++)
		out[i] = 5;
	unsigned long long got = unit_standins(&m, out, 1);
	int none = 1;
	for (int i = 0; i < 12; i++)
		none &= out[12 + i] == 0 && out[i] == 5;
	check(got == 2 && none, "units: the towel is not seen where no clip of ours plays");
}
static void test_units_file(void)
{
	struct { DWORD h[4]; struct unit_named f[3]; char data[12]; } g, bad;
	char dir[MAX_PATH], in[MAX_PATH + 16], p[MAX_PATH + 80];
	DWORD n;
	int a = 1;
	zero(&g, sizeof g);
	g.h[0] = UNIT_MAGIC, g.h[1] = UNIT_VERSION, g.h[2] = 3, g.h[3] = sizeof g;
	static const char *const name[3] = {"a-n.dds", "a.dds", "units.txt"}; /* '-' stands before '.' */
	for (int i = 0; i < 3; i++)
		lstrcpyA(g.f[i].name, name[i]), g.f[i].at = 16 + 3 * sizeof g.f[0] + i * 4, g.f[i].size = 4;
	land_cpy(g.data, "one2two3tab4", 12);
	GetTempPathA(MAX_PATH - 40, dir), lstrcatA(dir, "ronfix-units\\"), CreateDirectoryA(dir, NULL);
	lstrcpyA(in, dir), lstrcatA(in, "land.irl");
	unit_paths(in);
	DeleteFileA(unit_file);
	int none = !unit_loose() && !unit_list() && !unit_n_in;
	lt_file(unit_file, &g, sizeof g);
	int good = unit_list() && unit_n_in == 3;
	for (int i = 0; i < 3; i++) {
		lstrcpyA(p, unit_dir), lstrcatA(p, i == 1 ? "A.DDS" : name[i]);
		unsigned char *b = unit_bytes(p, 1, 100, &n);
		good &= b && n == 4 && *(DWORD *)b == *(DWORD *)(g.data + i * 4);
		if (b)
			HeapFree(GetProcessHeap(), 0, b);
	}
	lstrcpyA(p, unit_dir), lstrcatA(p, "a.dds");
	good &= !unit_bytes(p, 5, 100, &n) && !unit_bytes(p, 1, 4, &n); /* too small, too large for what is wanted */
	lstrcpyA(p, unit_dir), lstrcatA(p, "a.dd");
	good &= !unit_bytes(p, 1, 100, &n) && !n;
	for (int i = 0; i < 8; i++) {
		land_cpy(&bad, &g, sizeof g);
		n = sizeof g;
		switch (i) {
		case 0: bad.h[0]++; break;
		case 1: bad.h[1]++; break;
		case 2: bad.h[2] = 0; break;
		case 3: bad.h[2] = UNIT_NAMED + 1; break;
		case 4: n -= 4; break;                    /* cut off */
		case 5: bad.f[1].at = 8; break;           /* in the list itself */
		case 6: bad.f[2].size = 5; break;         /* past the end */
		case 7: bad.f[0].name[63] = 'x'; break;
		}
		lt_file(unit_file, &bad, n);
		a &= !unit_list() && !unit_n_in;
	}
	DeleteFileA(unit_file), RemoveDirectoryA(dir);
	unit_list(), unit_dir[0] = unit_file[0] = 0;
	check(none, "units: without their file there are none");
	check(good, "units: every file of the one file found by its name, large letters or small, and none that is not in it");
	check(a, "units: a file cut off, of another version or with a list that cannot be right is refused");
}
static void test_gfx_fetch(void)
{
	static char dir[MAX_PATH], p[MAX_PATH], q[MAX_PATH], land_was[MAX_PATH], build_was[MAX_PATH], ini_was[MAX_PATH];
	unsigned char *save = exe_base;
	int save_ok = exe_ok, k_was = land_there_k, hooks_was = land_hooks;
	lstrcpyA(land_was, land_file), lstrcpyA(build_was, build_file), lstrcpyA(ini_was, gfx_ini);
	gt_reset();
	gt_make_d3d();
	gfx_d3d_loaded((HMODULE)gt_d3d);
	GetTempPathA(MAX_PATH, dir);
	lstrcatA(dir, "ronfix_fetch_test\\");
	CreateDirectoryA(dir, NULL);
	wsprintfA(p, "%sronfix", dir), CreateDirectoryA(p, NULL);
	wsprintfA(p, "%sronfix-update.dll", dir), DeleteFileA(p);
	wsprintfA(gfx_ini, "%sronfix.ini", dir), DeleteFileA(gfx_ini);
	land_path(gfx_ini);
	DeleteFileA(land_file);
	zero(&ga, sizeof ga);
	*(void **)(gt_sys + 0x478) = NULL; /* an earlier test's device is gone */
	land_there_k = 0, exe_ok = 0, land_hooks = 0, gfx_level = 1;
	gfx_set_level(GFX_LAND);
	check(!ga_possible() && !ga.wish && gfx_level == 1 && gf_ini(""), "graphics files: without them and without the updater, enhanced cannot be chosen");

	lt_file(p, "no dll", 6);
	int a1 = ga_possible() && !lstrcmpW(ga_label(0), L"Graphics: enhanced (72 MB)");
	gfx_set_level(GFX_LAND);
	int a2 = ga.wish && gfx_level == 1 && gf_ini("3");
	ga.t.all = 70000, ga.t.done = 30100;
	int a3 = !lstrcmpW(ga_label(0), L"Graphics: enhanced 43 %");
	gfx_set_level(1); /* the level that is on: only the wish ends */
	int a4 = !ga.wish && ga.t.stop && gfx_level == 1 && gf_ini("1");
	gfx_set_level(GFX_LAND);
	gfx_set_level(2);
	int a5 = !ga.wish && gfx_level == 2 && gf_ini("2");
	check(a1 && a2 && a3 && a4 && a5, "graphics files: enhanced chosen without them is a wish that is saved; the picture stays, the list says how far it is, another choice ends it");

	/* a card that is too old, and what the list says of a slow PC */
	{
		ID3D11Device *dev = NULL, *old = NULL, **at = (ID3D11Device **)(gt_sys + 0x478);
		D3D_FEATURE_LEVEL ten = D3D_FEATURE_LEVEL_10_0;
		HMODULE d11 = LoadLibraryA("d3d11.dll");
		PFN_D3D11_CREATE_DEVICE create = d11 ? (void *)GetProcAddress(d11, "D3D11CreateDevice") : 0;
		int made = create && SUCCEEDED(create(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dev, NULL, NULL)) &&
		           SUCCEEDED(create(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &ten, 1, D3D11_SDK_VERSION, &old, NULL, NULL));
		*(unsigned char **)GT_D(GFX_SYS) = gt_sys;
		*at = NULL;
		int d0 = ga_card() == 0 && ga_possible();
		*at = dev;
		int d1 = made && ga_card() == 1 && ga_possible();
		gfx_set_level(GFX_LAND);
		*at = old, ga.card = 0;
		int d2 = made && ga.wish && ga_card() == -1 && !ga_possible();
		ga.seen = 0;
		ga_tick(5000);
		int d3 = !ga.wish && gfx_level == 2 && gf_ini("2");
		check(d0 && d1 && d2 && d3, "graphics files: a card below Direct3D 11.0 is not offered them, and an open wish ends there");
		*at = NULL, ga.card = 0;
		GFX_REL(dev);
		GFX_REL(old);
		int easy = land_easy, failed = L.failed;
		land_there_k = 1, gfx_level = GFX_LAND, L.failed = 0, land_easy = 0;
		int e0 = !lstrcmpW(ga_label(0), L"Graphics: enhanced");
		land_easy = 2;
		int e1 = !lstrcmpW(ga_label(0), L"Graphics: enhanced (reduced)");
		land_easy = LAND_OFF;
		int e2 = !lstrcmpW(ga_label(0), L"Graphics: enhanced (too slow)");
		L.failed = 1;
		int e3 = !lstrcmpW(ga_label(0), L"Graphics: enhanced (not possible)");
		gfx_level = 2;
		int e4 = !lstrcmpW(ga_label(0), L"Graphics: enhanced");
		check(e0 && e1 && e2 && e3 && e4, "graphics files: the list says when this PC gets less of it, or nothing");
		land_easy = easy, L.failed = failed, land_there_k = 0, ga.seen = 0, ga.next = 0, ga.asked = 0;
	}
	/* the thread: not at once after the start, not while a match runs; an updater Windows does not load is asked once */
	ut_make_exe();
	exe_base = ut_exe, exe_ok = 1;
	*(unsigned *)(ut_exe + 0xA863E8) = 5;
	gfx_set_level(GFX_LAND);
	ga.next = 0, ga.seen = 0;
	DWORD now = 1000000;
	ga_tick(now); /* the counter moved: a match */
	int b1 = ga.t.pause && !ga.busy && !ga.asked;
	ga.next = now;
	ga_tick(now + 1000);
	b1 = b1 && ga.t.pause && !ga.asked;
	cap_clear();
	ga_tick(now + 5000);
	int b2 = !ga.t.pause && ga.asked == 1;
	for (int i = 0; i < 200 && ga.busy; i++)
		Sleep(20);
	ga_tick(now + 6000);
	int b3 = ga.result == -1 && ga.asked == 2 && !ga.busy && count_of("no luck (result -1") == 1 && ga.wish && gfx_level == 2;
	ga_tick(now + 6000 + 2 * GA_AGAIN_MS);
	check(b1 && b2 && b3 && !ga.busy && ga.asked == 2, "graphics files: fetched on a thread of its own, never while a match runs; an updater that cannot be loaded is asked once");

	/* the next start of the game with the wish still open; and a new file that waited beside the old one */
	exe_ok = 0;
	zero(&ga, sizeof ga), land_there_k = 0, gfx_level = 0;
	char text[8];
	DWORD n = 0;
	wsprintfA(q, "%s.new", land_file);
	lt_file(q, "new one", 7);
	WritePrivateProfileStringA("display", "Graphics", "3", gfx_ini);
	lstrcpyA(q, gfx_ini);
	gfx_init(q);
	HANDLE f = CreateFileA(land_file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	int c1 = f != INVALID_HANDLE_VALUE && ReadFile(f, text, 7, &n, NULL) && n == 7 && text[0] == 'n' && text[6] == 'e';
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	check(c1 && ga.wish && gfx_level == GFX_SMOOTH && gf_ini("3"), "graphics files: a new file that waited takes its place at the start; one of another version is a wish again, with sharper + SMAA until then");

	/* the new buildings are a line of their own: off at first, their file fetched only for who took it */
	{
		char d[4];
		int hooked = BU.hooked, tried = BU.tried;
		DeleteFileA(q);
		zero(&ga, sizeof ga), build_want = 1;
		land_path(gfx_ini);
		int g1 = !build_want; /* nothing in ronfix.ini */
		DeleteFileA(build_file);
		land_there_k = 1, land_hooks = 1, gfx_level = GFX_LAND, L.failed = 0, land_easy = 0, BU.hooked = 0, BU.tried = 0;
		ga_look();
		g1 = g1 && gfx_line() == GFX_LAND && !ga.need && !lstrcmpW(ga_label(0), L"Graphics: enhanced") && !lstrcmpW(ga_label(1), L"+ buildings, units (155 MB)");
		ga.asked = 2, ga.next = 99;
		gfx_choose(GFX_LAND + 1);
		GetPrivateProfileStringA("display", "Buildings", "", d, sizeof d, gfx_ini);
		int g2 = build_want && gfx_line() == GFX_LAND + 1 && gfx_level == GFX_LAND && ga.need && !ga.asked && !ga.next && d[0] == '1';
		ga.t.all = 1000, ga.t.done = 500;
		g2 = g2 && !lstrcmpW(ga_label(1), L"+ buildings, units 50 %") && !lstrcmpW(ga_label(0), L"Graphics: enhanced");
		ga.result = 1, ga.asked = 1, ga.t.want[1] = ga.t.want[2] = 1;
		ga_ended(5); /* offline: again later */
		int g3 = ga.need && ga.asked == 1;
		unit_paths(land_file), lt_file(unit_file, "not one", 7);
		lt_file(build_file, "not one", 7);
		BU.hooked = 1, ga.result = 0;
		ga_ended(6); /* it came: opened at once, and this one is not what it says */
		g3 = g3 && !ga.need && BU.tried == -1 && !BU.n && !lstrcmpW(ga_label(1), L"Enhanced + buildings, units");
		gfx_choose(GFX_LAND);
		GetPrivateProfileStringA("display", "Buildings", "", d, sizeof d, gfx_ini);
		int g4 = !build_want && !unit_want && gfx_line() == GFX_LAND && d[0] == '0';
		gfx_choose(GFX_LAND + 1), DeleteFileA(build_file), DeleteFileA(unit_file);
		gfx_level = 0, ga_look(); /* the game's own picture: nothing of it is fetched */
		g4 = g4 && !ga.need && gfx_line() == 0;
		gfx_choose(GFX_LINES), gfx_choose(-1);
		g4 = g4 && gfx_line() == 0;
		check(g1 && g2 && g3 && g4, "graphics files: the new buildings are off at first, a line of their own, fetched only when chosen, and gone again one line higher");
		/* one switch for each part, as the new menus use them (looks.c) */
		char w[4], u[MAX_PATH];
		static WCHAR match_was[MAX_PATH];
		int what_was = ml_what;
		lstrcpyW(match_was, ml_file);
		BU.hooked = 0, build_want = unit_want = unit_there_k = 0, land_there_k = 1, land_hooks = 1, L.failed = 0, land_easy = 0, gfx_level = 1;
		zero(&ga, sizeof ga);
		int h1 = ronfix_look(0, -1) == 0 && ronfix_look(5, 1) == 0 && (ronfix_look(LOOK_LAND, -1) & 0xffff) == LOOK_HERE && (ronfix_look(LOOK_BUILD, -1) & 0xffff) == LOOK_HERE &&
		         (ronfix_look(LOOK_UNITS, -1) & 0xffff) == LOOK_HERE && !unit_want && !build_want && gfx_level == 1; /* asked only: nothing is chosen by it */
		land_hooks = -1; /* a PC that cannot have them */
		h1 = h1 && !(ronfix_look(LOOK_UNITS, -1) & 0xfff) && !(ronfix_look(LOOK_UNITS, 1) & 0x1ff) && !unit_want && gfx_level == 1;
		land_hooks = 1;
		h1 = h1 && (ronfix_look(LOOK_UNITS, 1) & (LOOK_COMING | LOOK_HERE | 1)) == (LOOK_COMING | LOOK_HERE | 1) && ga.need; /* their file is fetched */
		check(h1, "new look: asking chooses nothing; what this PC cannot have cannot be chosen; what is not here yet is fetched");
		ronfix_look(LOOK_LAND, 0), ronfix_look(LOOK_UNITS, 0), zero(&ga, sizeof ga), gfx_level = 1;
		wsprintfA(u, "%sronfix\\units", dir), CreateDirectoryA(u, NULL);
		wsprintfA(u, "%sronfix\\units\\units.txt", dir), lt_file(u, "", 0);
		int h2 = (ronfix_look(LOOK_UNITS, 1) & 0x1ff) == (LOOK_HERE | 1) && unit_want && !build_want && gfx_level == GFX_LAND && gf_ini("3") && (ronfix_look(LOOK_LAND, -1) & 1) && !U.on; /* an empty table: the game's own figures */
		GetPrivateProfileStringA("display", "GraphicsWas", "", w, sizeof w, gfx_ini);
		h2 = h2 && w[0] == '1';
		int s = ronfix_look(LOOK_BUILD, 1);
		int h3 = (s & 0x1ff) == (LOOK_HERE | 1) && (s & LOOK_COMING) && s >> 24 == GFX_LAND + 1 && ga.need;
		land_easy = LAND_OFF, h3 = h3 && (ronfix_look(LOOK_LAND, -1) & LOOK_NOT), land_easy = 0;
		ronfix_look(LOOK_LAND, 0);
		h3 = h3 && gfx_level == 1 && gf_ini("1") && !(ronfix_look(LOOK_UNITS, -1) & 0xff) && !(ronfix_look(LOOK_BUILD, -1) & 0xff); /* the picture from before; nothing stands without the land */
		ronfix_look(LOOK_UNITS, 0), ronfix_look(LOOK_BUILD, 0);
		h3 = h3 && !unit_want && !build_want && gfx_level == 1;
		ml_file[0] = 0, ml_what = 0;
		int h4 = !(ronfix_look(LOOK_MATCH, 2) & 0xfff) && !ml_what; /* its file is not here */
		ml_file[0] = 'x', lstrcpyA(ml_ini, gfx_ini);
		ga.asked = 2;
		h4 = h4 && (ronfix_look(LOOK_MATCH, 2) & 0xfff) == (LOOK_HERE | LOOK_COMING | 2) && (ronfix_look(LOOK_MATCH, 7) & 0xff) == 2 && !ga.asked && !ml_loaded; /* its art is still to come */
		h4 = h4 && nl_lack(4) == LOOK_BATTLE_VERSION && !nl_lack(3);
		GetPrivateProfileStringA("interface", "Match", "", w, sizeof w, gfx_ini);
		h4 = h4 && w[0] == '2' && (ronfix_look(LOOK_MATCH, 0) & 0xff) == 0;
		check(h2 && h3, "new look: each part has its own switch, is kept, brings the land along where it needs it and gives back the picture from before");
		check(h4, "new look: the battle screen can be chosen before its art is here; without its file it cannot");
		lstrcpyW(ml_file, match_was), ml_what = what_was, ml_ini[0] = 0;
		DeleteFileA(u), wsprintfA(u, "%sronfix\\units", dir), RemoveDirectoryA(u);
		BU.hooked = hooked, BU.tried = tried, build_want = unit_want = unit_there_k = 0;
	}
	DeleteFileA(land_file), DeleteFileA(p), DeleteFileA(q);
	wsprintfA(p, "%sronfix", dir), RemoveDirectoryA(p), RemoveDirectoryA(dir);
	zero(&ga, sizeof ga);
	lstrcpyA(land_file, land_was), lstrcpyA(build_file, build_was), lstrcpyA(gfx_ini, ini_was);
	exe_base = save, exe_ok = save_ok, land_there_k = k_was, land_hooks = hooks_was, gfx_need_d3d = 0;
	gt_reset();
}

static void test_gfxfix(void)
{
	test_gfx_checks();
	test_gfx_pass();
	test_gfx_options();
	test_gfx_land();
	test_gfx_build();
	test_units_skirt();
	test_units_rare();
	test_units_file();
	test_gfx_fetch();
#ifdef GT_FLIP
	test_gfx_flip();
#endif
}

#pragma clang attribute pop
