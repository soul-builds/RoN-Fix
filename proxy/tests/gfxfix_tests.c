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
	*(unsigned char **)GT_D(GFX_SYS) = gt_sys;
}
/* after the checks: the pass and the rebind made callable (they jump to the counters above) */
static void gt_make_callable(void)
{
	gt_jmp(GT_D(GFX_AA_PASS), (void *)gt_orig);
	gt_jmp(GT_D(GFX_REBIND), (void *)gt_rebind);
	FlushInstructionCache(GetCurrentProcess(), gt_d3d, GFX_D3D_IMG);
}
static void gt_reset(void)
{
	gfx_release(&gfx_g);
	zero(&gfx_g, sizeof gfx_g);
	gfx_g.sharp = 0.5f;
	gfx_d3d = 0, gfx_level = 0, gfx_need_d3d = 0, gfx_slot_on = 0, gfx_off = 0, gfx_ini[0] = 0;
	gfx_said_level = -1, gfx_said_fail = 0, gfx_said_size = 0, gfx_n_dev = 0;
}

static void test_gfx_checks(void)
{
	static const char *pv[] = {"0", "1", "2", "3", "", "12", "a", "-1"};
	static const int pw[] = {0, 1, 2, -1, -1, -1, -1, -1};
	int p = 1;
	for (int i = 0; i < 8; i++)
		p &= gfx_parse(pv[i]) == pw[i];
	float d[8];
	gfx_cb_values(d, 64, 32, 0.5f);
	float e1 = d[4] - (-1.0f / 6.5f);
	int c1 = d[0] == 1.0f / 64 && d[1] == 1.0f / 32 && d[2] == 64 && d[3] == 32 && e1 < 1e-6f && e1 > -1e-6f;
	gfx_cb_values(d, 64, 32, -1);
	int c2 = d[4] == 0;
	gfx_cb_values(d, 64, 32, 3);
	float e3 = d[4] - (-1.0f / 5.0f);
	int c3 = e3 < 1e-6f && e3 > -1e-6f;
	check(p && c1 && c2 && c3, "graphics: [display] Graphics takes 0, 1 or 2 only; the CAS peak is -1 / lerp(8, 5, sharpness), 0 below 0, "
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
	int i2 = gfx_level == 0 && count_of("Graphics=7 is not 0, 1 or 2") == 1;
	WritePrivateProfileStringA("display", "Graphics", "2", ini);
	gfx_init(ini);
	int i3 = gfx_level == 2 && count_of("Graphics=2: sharper + smooth edges (SMAA)") == 1 && gfx_g.sharp == 0.5f;
	check(i1 && i2 && i3, "graphics: the setting read at start-up (0 when missing or not 0, 1 or 2, with a line), d3dgl waited for");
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
	int o1 = gfx_level == 1 && gfx_slot_on && *(void **)GT_D(GFX_AA_SLOT) == (void *)gfx_aa_pass && !lstrcmpA(v, "1");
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
	*(void **)(gt_sys + 0xd24) = gw->bb_rtv;
}
static unsigned char gt_px[64 * 32 * 4], gt_out[64 * 32 * 4];
/* the back buffer filled with gt_px; one frame of the FXAA pass slot; the result in gt_out */
static void gt_frame(struct gt_world *gw, int aa_on)
{
	D3D11_VIEWPORT vp;
	D3D11_MAPPED_SUBRESOURCE m;
	vp.TopLeftX = 0, vp.TopLeftY = 0, vp.Width = (float)gw->w, vp.Height = (float)gw->h, vp.MinDepth = 0, vp.MaxDepth = 1;
	ID3D11DeviceContext_RSSetViewports(gw->cx, 1, &vp);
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

static void test_gfxfix(void)
{
	test_gfx_checks();
	test_gfx_pass();
	test_gfx_options();
}

#pragma clang attribute pop
