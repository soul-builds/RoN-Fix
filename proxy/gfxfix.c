/* ------------------------------------------------------------------ graphics (core v33): [display] Graphics
 * Included by netproxy.c before uiscale.c, whose Options code shows the Graphics dropdown (under the game's own
 * Anti-Aliasing checkbox). Rendering on this PC only, nothing in the simulation: no lobby agreement needed, safe with
 * players without IRoN. Notes and measurements: reverse/better-graphics.md (prototype: tools/frida/better_graphics.py).
 *   0 the game's own picture, 1 sharper (CAS after the game's FXAA), 2 sharper + smooth edges (SMAA in place of the
 *   game's FXAA, then CAS). At 4K on the user's Intel Arc B390: +0.9 / +1.0 ms of GPU per frame, 60 fps kept.
 *
 * The hook: one pointer, slot 0 of d3dgl's D3D11AntiAlias vtable (0x100E44AC -> C_d3d11antialias_apply_fxaa_pass
 * 0x100186D0), called once per drawn frame after the scene, the tone mapper and bloom, before the interface (exe
 * 0x008B3270 through GraphSys +0xC0). Patched only once a level other than 0 is chosen (at start-up or in Options);
 * with the level back at 0 it calls the game's own pass. IRoN's pass makes the game's opening (its rasterizer, depth
 * and blend states, no vertex buffer, the back buffer copied into the pass's texture; level 2 copies into its own),
 * draws gfxpass.c's passes into the back buffer, then the game's closing (the back buffer as the only target, its FXAA
 * shaders and copy bound, strip topology, d3dgl's own state rebind 0x1002E900). Nothing at Present: the Steam
 * overlay's hook there is not involved. Checks: d3dgl's build, the slot holds the pass, the pass's and the rebind's
 * first bytes (with their relocated addresses); per frame: the screen buffer's vtable is D3D11GLBuffer's and the
 * pass's copy has the back buffer's size and format, else the game's own pass. d3dgl makes a new device at each
 * resolution change: IRoN's objects are made again. A shader or texture that cannot be made: the game's own picture
 * from then on, with a log line. */

#include "gfxpass.c"

/* this DLL has no C library: no loop here may become a memcpy / memset / strlen call */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#define GFX_D3D_TS 0x667485a4u
#define GFX_D3D_IMG 0x116000u
#define GFX_D3(x) (gfx_d3d + ((DWORD)(x) - 0x10000000u))
#define GFX_AA_PASS 0x100186d0u /* C_d3d11antialias_apply_fxaa_pass */
#define GFX_AA_SLOT 0x100e44acu /* its D3D11AntiAlias vtable slot */
#define GFX_REBIND 0x1002e900u  /* C_d3d11glbuffer_bind_constant_state */
#define GFX_SYS 0x100fb3a0u     /* the D3D11GLSys pointer */
#define GFX_BUF_VT 0x100e5d8cu  /* D3D11GLBuffer::vftable */
#define GFX_COOKIE 0x100f50a8u  /* __security_cookie, read by both functions' first instructions */

typedef void(__attribute__((fastcall)) * gfx_pass_fn)(unsigned char *aa);
typedef void (*gfx_rebind_fn)(void);

static unsigned char *gfx_d3d;  /* d3dgl.dll once its checks passed */
static volatile int gfx_level;  /* 0 the game's own picture, 1 sharper, 2 sharper + smooth edges */
static int gfx_need_d3d;        /* the game's LoadLibraryW hook reports d3dgl.dll (soundfix.c) */
static int gfx_slot_on;         /* the slot holds gfx_aa_pass */
static int gfx_off;             /* d3dgl.dll is not as expected: the setting does nothing in this run */
static char gfx_ini[MAX_PATH];
static struct gfx gfx_g;
static int gfx_said_level = -1, gfx_said_fail, gfx_said_size, gfx_n_dev;
static const char *const gfx_names[3] = {"the game's own picture", "sharper", "sharper + smooth edges (SMAA)"};

/* the level, from the ini's value: 0, 1 or 2; -1 = not one of them */
static int gfx_parse(const char *v)
{
	return v[0] >= '0' && v[0] <= '2' && !v[1] ? v[0] - '0' : -1;
}

static void __attribute__((fastcall)) gfx_aa_pass(unsigned char *aa)
{
	gfx_pass_fn orig = (gfx_pass_fn)GFX_D3(GFX_AA_PASS);
	int m = gfx_level;
	unsigned char *sys = 0;
	if (m == GFX_OFF) {
		if (gfx_g.vs) { /* back at the game's own picture: IRoN's objects go */
			gfx_release(&gfx_g);
			gfx_g.dev = 0;
		}
		orig(aa);
		return;
	}
	if (!safe_read(GFX_D3(GFX_SYS), &sys, 4) || !sys) {
		orig(aa);
		return;
	}
	ID3D11Device *dev = *(ID3D11Device **)(sys + 0x478);
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	ID3D11Texture2D *tmp = *(ID3D11Texture2D **)(aa + 0x20);
	ID3D11ShaderResourceView *tmp_srv = *(ID3D11ShaderResourceView **)(aa + 0x1c);
	ID3D11RenderTargetView *bb = *(ID3D11RenderTargetView **)(sys + 0xd24);
	int game_aa = *(int *)(aa + 0x24);
	if (!dev || !cx || !tmp || !tmp_srv || !bb || *(unsigned char **)(sys + 0xcf4) != GFX_D3(GFX_BUF_VT)) {
		orig(aa);
		return;
	}
	if (gfx_g.dev != dev) {
		/* a new device (d3dgl makes one at each resolution change): IRoN's objects belonged to the old one */
		if (gfx_g.dev && ++gfx_n_dev <= 5)
			logline("GFX a new Direct3D device (a resolution change): IRoN's graphics passes are made again");
		gfx_release(&gfx_g);
		gfx_g.dev = dev, gfx_g.failed = 0;
	}
	if (!gfx_g.compile) {
		HMODULE dc = GetModuleHandleA("d3dcompiler_47.dll"); /* d3dgl imports it */
		gfx_g.compile = dc ? (gfx_compile_fn)GetProcAddress(dc, "D3DCompile") : 0;
	}
	if (gfx_g.failed) {
		orig(aa);
		return;
	}
	ID3D11Resource *bbres = NULL;
	D3D11_TEXTURE2D_DESC bd, td;
	((ID3D11View *)bb)->lpVtbl->GetResource((ID3D11View *)bb, &bbres);
	if (!bbres) {
		orig(aa);
		return;
	}
	ID3D11Texture2D_GetDesc((ID3D11Texture2D *)bbres, &bd);
	ID3D11Texture2D_GetDesc(tmp, &td);
	if (bd.Width != td.Width || bd.Height != td.Height || bd.Format != td.Format || bd.SampleDesc.Count != 1) {
		GFX_REL(bbres);
		if (!gfx_said_size++)
			logline("GFX the back buffer (%u x %u, format %u) and the FXAA pass's copy (%u x %u, format %u) differ: the game's own pass",
			        bd.Width, bd.Height, bd.Format, td.Width, td.Height, td.Format);
		orig(aa);
		return;
	}
	if (m != GFX_SMOOTH && gfx_g.cpy)
		gfx_free_targets(&gfx_g); /* SMAA's screen-size textures only while SMAA runs */
	/* the game's opening */
	{
		static const float one[4] = {1, 1, 1, 1};
		ID3D11Buffer *vb = NULL;
		UINT z = 0;
		ID3D11DeviceContext_RSSetState(cx, *(ID3D11RasterizerState **)(aa + 0x10));
		ID3D11DeviceContext_OMSetDepthStencilState(cx, *(ID3D11DepthStencilState **)(aa + 0x14), 0);
		ID3D11DeviceContext_OMSetBlendState(cx, *(ID3D11BlendState **)(aa + 0x0c), one, 0xffffffff);
		ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 1, &vb, &z, &z);
	}
	/* level 2 copies the back buffer into its own texture: the game's copy only for level 1 or a fallback */
	if (m != GFX_SMOOTH)
		ID3D11DeviceContext_CopyResource(cx, (ID3D11Resource *)tmp, bbres);
	ID3D11PixelShader *fx = *(ID3D11PixelShader **)(aa + 0x04);
	int drawn = gfx_frame(&gfx_g, cx, (ID3D11Texture2D *)bbres, tmp_srv, bb, td.Width, td.Height, m, game_aa ? fx : NULL);
	if (!drawn) {
		if (m == GFX_SMOOTH)
			ID3D11DeviceContext_CopyResource(cx, (ID3D11Resource *)tmp, bbres);
		if (game_aa) { /* the game's own FXAA draw */
			ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &bb, NULL);
			ID3D11DeviceContext_VSSetShader(cx, *(ID3D11VertexShader **)(aa + 0x08), NULL, 0);
			ID3D11DeviceContext_PSSetShader(cx, fx, NULL, 0);
			ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, &tmp_srv);
			ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
			ID3D11DeviceContext_Draw(cx, 4, 0);
		}
	}
	GFX_REL(bbres);
	/* the game's closing: what its own pass leaves bound, then d3dgl's state rebind */
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &bb, NULL);
	ID3D11DeviceContext_VSSetShader(cx, *(ID3D11VertexShader **)(aa + 0x08), NULL, 0);
	ID3D11DeviceContext_PSSetShader(cx, fx, NULL, 0);
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, &tmp_srv);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	((gfx_rebind_fn)GFX_D3(GFX_REBIND))();
	if (drawn && gfx_said_level != m) {
		gfx_said_level = m;
		if (m == GFX_SMOOTH && gfx_g.smaa_compile_ms)
			logline("GFX graphics %d (%s) drawn: %u x %u, the game's Anti-Aliasing %s; SMAA's shaders made in %lu ms", m,
			        gfx_names[m], td.Width, td.Height, game_aa ? "on" : "off", (unsigned long)gfx_g.smaa_compile_ms);
		else
			logline("GFX graphics %d (%s) drawn: %u x %u, the game's Anti-Aliasing %s", m, gfx_names[m], td.Width,
			        td.Height, game_aa ? "on" : "off");
	}
	if (gfx_g.failed && !gfx_said_fail++)
		logline("GFX graphics %d could not be set up (%s): the game's own picture until the next resolution change", m, gfx_g.why);
}

/* the slot, once a level other than 0 is wanted; 1 = it holds IRoN's pass */
static int gfx_hook(void)
{
	if (gfx_slot_on)
		return 1;
	if (!gfx_d3d || gfx_off)
		return 0;
	void *fn = (void *)gfx_aa_pass;
	if (!write_code(GFX_D3(GFX_AA_SLOT), (const unsigned char *)&fn, 4)) {
		logline("GFX could not change d3dgl.dll's FXAA pass slot (error %lu): the game's own picture", GetLastError());
		gfx_off = 1;
		return 0;
	}
	gfx_slot_on = 1;
	return 1;
}

/* d3dgl.dll's checks; 1 = the setting can work */
static int gfx_d3d_ok(unsigned char *b)
{
	unsigned char *f, *rb, *slot = 0;
	if (!build_is(b, GFX_D3D_TS, GFX_D3D_IMG))
		return 0;
	gfx_d3d = b;
	f = GFX_D3(GFX_AA_PASS), rb = GFX_D3(GFX_REBIND);
	if (safe_read(GFX_D3(GFX_AA_SLOT), &slot, 4) && slot == f && bytes_are(f, "558bec83ec2ca1") &&
	    *(unsigned char **)(f + 7) == GFX_D3(GFX_COOKIE) && bytes_are(f + 0x0b, "33c58945fc568bf1837e2400") &&
	    bytes_are(rb, "558bec83ec08a1") && *(unsigned char **)(rb + 7) == GFX_D3(GFX_COOKIE) &&
	    bytes_are(rb + 0x0b, "33c58945fc8b0d") && *(unsigned char **)(rb + 0x12) == GFX_D3(GFX_SYS))
		return 1;
	gfx_d3d = 0;
	return 0;
}

static void gfx_d3d_loaded(HMODULE m)
{
	if (gfx_d3d || gfx_off)
		return;
	if (!gfx_d3d_ok((unsigned char *)m)) {
		logline("GFX d3dgl.dll is not the build the Graphics setting was made for: the game's own picture");
		gfx_off = 1;
		return;
	}
	if (gfx_level && gfx_hook())
		logline("GFX graphics %d (%s): d3dgl.dll's FXAA pass slot patched", (int)gfx_level, gfx_names[gfx_level]);
}

/* from Options > Graphics; saved in ronfix.ini */
static void gfx_set_level(int n)
{
	char v[2];
	if (n < 0 || n > 2 || n == gfx_level)
		return;
	gfx_level = n;
	int on = !n || gfx_hook();
	v[0] = (char)('0' + n), v[1] = 0;
	if (gfx_ini[0])
		WritePrivateProfileStringA("display", "Graphics", v, gfx_ini);
	logline("GFX Options: graphics %d, %s (saved in ronfix.ini)%s", n, gfx_names[n],
	        on ? "" : ": d3dgl.dll is not the known build, so the picture stays the game's own");
}

/* 1 = the levels can be offered in Options (d3dgl's checks passed, or it is not loaded yet) */
static int gfx_available(void)
{
	return !gfx_off;
}

/* at the core's start-up: the setting; d3dgl's checks as it loads */
static void gfx_init(const char *ini)
{
	char v[16];
	lstrcpynA(gfx_ini, ini, MAX_PATH);
	GetPrivateProfileStringA("display", "Graphics", "0", v, sizeof v, ini);
	int n = gfx_parse(v);
	if (n < 0) {
		logline("GFX [display] Graphics=%s is not 0, 1 or 2: the game's own picture", v);
		n = 0;
	}
	gfx_level = n;
	gfx_g.sharp = 0.5f; /* as 0.12's Subtle preset */
	HMODULE d = GetModuleHandleA("d3dgl.dll");
	if (d)
		gfx_d3d_loaded(d); /* the slot can be patched at any time */
	else
		gfx_need_d3d = 1;
	if (n)
		logline("GFX [display] Graphics=%d: %s", n, gfx_names[n]);
}

#pragma clang attribute pop
