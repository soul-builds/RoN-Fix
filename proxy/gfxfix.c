/* ------------------------------------------------------------------ graphics (core v33): [display] Graphics
 * Included by netproxy.c before uiscale.c, whose Options code shows the Graphics dropdown (under the game's own
 * Anti-Aliasing checkbox). Rendering on this PC only, nothing in the simulation: no lobby agreement needed, safe with
 * players without IRoN. Notes and measurements: reverse/better-graphics.md (prototype: tools/frida/better_graphics.py).
 *   0 the game's own picture, 1 sharper (CAS after the game's FXAA), 2 sharper + smooth edges (SMAA in place of the
 *   game's FXAA, then CAS). At 4K on the user's Intel Arc B390: +0.9 / +1.0 ms of GPU per frame, 60 fps kept.
 *   3 the enhanced landscape (gfxland.c) with level 2's passes over it.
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

#define GFX_D3D_TS 0x667485a4u
#define GFX_D3D_IMG 0x116000u
#define GFX_D3(x) (gfx_d3d + ((DWORD)(x) - 0x10000000u))
#define GFX_AA_PASS 0x100186d0u /* C_d3d11antialias_apply_fxaa_pass */
#define GFX_AA_SLOT 0x100e44acu /* its D3D11AntiAlias vtable slot */
#define GFX_TONE 0x10044a30u    /* C_tonemapper_apply_pass, called straight before the pass above in every frame (exe 0x8B3270) */
#define GFX_TONE_SLOT 0x100e4fc8u /* its D3D11ToneMapper vtable slot */
#define GFX_TONE_AT 0x10044aabu  /* ... in it, the calls of its two steps: */
#define GFX_TONE_A 0x10044b30u   /* how bright the scene is, in small */
#define GFX_TONE_B 0x10044ca0u   /* the scene in the screen's colours into tm+B8, what shines (for the bloom) into tm+B0 */
#define GFX_REBIND 0x1002e900u  /* C_d3d11glbuffer_bind_constant_state */
#define GFX_SYS 0x100fb3a0u     /* the D3D11GLSys pointer */
#define GFX_BUF_VT 0x100e5d8cu  /* D3D11GLBuffer::vftable */
#define GFX_COOKIE 0x100f50a8u  /* __security_cookie, read by both functions' first instructions */

typedef void(__attribute__((fastcall)) * gfx_pass_fn)(unsigned char *aa);
typedef void(__attribute__((fastcall)) * gfx_tone_fn)(void *tm, int edx, int bloom);
typedef void (*gfx_rebind_fn)(void);

static unsigned char *gfx_d3d;  /* d3dgl.dll once its checks passed */
static volatile int gfx_level;  /* 0 the game's own picture, 1 sharper, 2 sharper + smooth edges, 3 enhanced landscape */
static int gfx_need_d3d;        /* the game's LoadLibraryW hook reports d3dgl.dll (soundfix.c) */
static int gfx_slot_on;         /* the slot holds gfx_aa_pass */
static int gfx_tone_ok;         /* the tone mapper is as expected: its slot holds gfx_tone too */
static int gfx_drew;            /* gfx_aa_pass has drawn since the tone mapper ran: it follows it, as it should */
static int gfx_off;             /* d3dgl.dll is not as expected: the setting does nothing in this run */
static char gfx_ini[MAX_PATH];
static struct gfx gfx_g;
static float gfx_land_sharp = .25f; /* how much the finished picture is sharpened with the landscape on */
static int gfx_said_level = -1, gfx_said_fail, gfx_said_size, gfx_n_dev;
static const char *const gfx_names[4] = {"the game's own picture", "sharper", "sharper + smooth edges (SMAA)", "enhanced landscape"};

static int gfx_tone_parts;      /* ... and so are the steps it is made of */
static int gp_flip, gp_paced;   /* gfxflip.c: pictures are handed to the screen themselves; and Windows holds the game up when enough of them wait */
extern void gp_new_at(void), gp_full_a(void), gp_full_b(void), gp_full_c(void); /* gfxflip.c, in assembler */
static void gfx_set_level(int n);
static int gfx_available(void);
static void ga_tick(DWORD now); /* gfxfetch.c */
#ifdef LAND_DEV
static int gfx_dev_same;
#endif
#include "looks.h"
#include "gfxland.c"
#include "gfxunit.c"
#include "gfxfetch.c"

/* this DLL has no C library: no loop here may become a memcpy / memset / strlen call */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)
#include "gfxflip.c"

/* the level, from the ini's value: 0 to 3; -1 = not one of them */
static int gfx_parse(const char *v)
{
	return v[0] >= '0' && v[0] <= '3' && !v[1] ? v[0] - '0' : -1;
}

/* The game's last step draws the finished scene into the screen's picture; SMAA then needs it as a texture, and the copy costs more than
 * a millisecond at 3840 x 2160. So for that one call the screen's picture is SMAA's texture: its view and its texture in the renderer
 * object, put back at once (nothing keeps them: the step only draws, or copies, into them). Only when the pass above has drawn the picture
 * before, on this device and at this size: a picture that it would not finish is never taken from the screen.
 * Without bloom the step makes two pictures of the screen's size, one of them only for the bloom, and copies the other one: then its parts are
 * called here, with SMAA's texture as the one target, and there is nothing to copy. 1.0 ms less at 3840 x 2160. */
static void gfx_tone_once(unsigned char *tm, ID3D11DeviceContext *cx)
{
	static const float one[4] = {1, 1, 1, 1};
	void *toned = *(void **)(tm + 0xb8), *shine = *(void **)(tm + 0xb0);
	ID3D11DeviceContext_RSSetState(cx, *(ID3D11RasterizerState **)(tm + 0xc4));
	ID3D11DeviceContext_OMSetDepthStencilState(cx, *(ID3D11DepthStencilState **)(tm + 0xc8), 0);
	ID3D11DeviceContext_OMSetBlendState(cx, *(ID3D11BlendState **)(tm + 0xc0), one, 0xffffffff);
	((gfx_pass_fn)GFX_D3(GFX_TONE_A))(tm);
	*(void **)(tm + 0xb8) = gfx_g.cpy_rtv, *(void **)(tm + 0xb0) = NULL;
	((gfx_pass_fn)GFX_D3(GFX_TONE_B))(tm);
	*(void **)(tm + 0xb8) = toned, *(void **)(tm + 0xb0) = shine;
	((gfx_rebind_fn)GFX_D3(GFX_REBIND))();
}
#ifdef LAND_DEV
static void gfx_dev_compare(void *tm, unsigned char *sys, gfx_tone_fn orig) /* the same picture the game's way: how many points differ */
{
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	D3D11_TEXTURE2D_DESC d;
	ID3D11Texture2D *t[2] = {NULL, NULL};
	D3D11_MAPPED_SUBRESOURCE m[2];
	ID3D11Texture2D_GetDesc(gfx_g.cpy, &d);
	d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ, d.MiscFlags = 0;
	if (FAILED(ID3D11Device_CreateTexture2D(gfx_g.dev, &d, NULL, &t[0])) || FAILED(ID3D11Device_CreateTexture2D(gfx_g.dev, &d, NULL, &t[1])))
		return;
	ID3D11DeviceContext_CopyResource(cx, (ID3D11Resource *)t[0], (ID3D11Resource *)gfx_g.cpy);
	void *view = *(void **)(sys + 0xd24), *tex = *(void **)(sys + 0xcf8);
	*(void **)(sys + 0xd24) = gfx_g.cpy_rtv, *(void **)(sys + 0xcf8) = gfx_g.cpy;
	orig(tm, 0, 0);
	*(void **)(sys + 0xd24) = view, *(void **)(sys + 0xcf8) = tex;
	ID3D11DeviceContext_CopyResource(cx, (ID3D11Resource *)t[1], (ID3D11Resource *)gfx_g.cpy);
	if (SUCCEEDED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)t[0], 0, D3D11_MAP_READ, 0, &m[0])) && SUCCEEDED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)t[1], 0, D3D11_MAP_READ, 0, &m[1]))) {
		unsigned diff = 0, most = 0, lit = 0;
		for (UINT y = 0; y < d.Height; y++)
			for (UINT x = 0; x < d.Width; x++) {
				unsigned p = ((unsigned *)((char *)m[0].pData + y * m[0].RowPitch))[x], q = ((unsigned *)((char *)m[1].pData + y * m[1].RowPitch))[x];
				lit += (p & 0xffffff) != 0;
				if (p == q)
					continue;
				diff++;
				for (int k = 0; k < 32; k += 8) {
					int e = (int)(p >> k & 255) - (int)(q >> k & 255);
					e = e < 0 ? -e : e;
					most = (unsigned)e > most ? (unsigned)e : most;
				}
			}
		logline("LAND the colour step, ours against the game's: %u of %u points differ, most by %u (%u points not black)", diff, d.Width * d.Height, most, lit);
		ID3D11DeviceContext_Unmap(cx, (ID3D11Resource *)t[0], 0), ID3D11DeviceContext_Unmap(cx, (ID3D11Resource *)t[1], 0);
	}
	GFX_REL(t[0]);
	GFX_REL(t[1]);
}
#endif
static void __attribute__((fastcall)) gfx_tone(void *tm, int edx, int bloom)
{
	gfx_tone_fn orig = (gfx_tone_fn)GFX_D3(GFX_TONE);
	unsigned char *sys = 0;
	int m = gfx_level == GFX_LAND ? GFX_SMOOTH : gfx_level, follows = gfx_drew;
	gfx_drew = 0, gfx_g.in_cpy = 0;
	gp_whole = 1; /* every point of the screen is drawn anew */
	if (m != GFX_SMOOTH || !follows || gfx_g.failed || !gfx_g.cpy_rtv || !safe_read(GFX_D3(GFX_SYS), &sys, 4) || !sys ||
	    *(ID3D11Device **)(sys + 0x478) != gfx_g.dev || *(unsigned char **)(sys + 0xcf4) != GFX_D3(GFX_BUF_VT) ||
	    *(UINT *)(sys + 0x2f8) != gfx_g.w || *(UINT *)(sys + 0x2fc) != gfx_g.h || !*(void **)(sys + 0xd24) || !*(void **)(sys + 0xcf8)) {
		orig(tm, edx, bloom);
		return;
	}
	if (!(bloom & 0xff) && gfx_tone_parts) {
		gfx_tone_once(tm, *(ID3D11DeviceContext **)(sys + 0x47c));
#ifdef LAND_DEV
		if (gfx_dev_same)
			gfx_dev_same--, gfx_dev_compare(tm, sys, orig);
#endif
		gfx_g.in_cpy = 1;
		return;
	}
	void *view = *(void **)(sys + 0xd24), *tex = *(void **)(sys + 0xcf8);
	*(void **)(sys + 0xd24) = gfx_g.cpy_rtv, *(void **)(sys + 0xcf8) = gfx_g.cpy;
	orig(tm, edx, bloom);
	*(void **)(sys + 0xd24) = view, *(void **)(sys + 0xcf8) = tex;
	gfx_g.in_cpy = 1;
}
/* ... and if the picture is not finished after all: the scene goes where the game expects it */
static void gfx_put_back(void)
{
	unsigned char *sys = 0;
	if (!gfx_g.in_cpy)
		return;
	gfx_g.in_cpy = 0;
	if (gfx_g.cpy && safe_read(GFX_D3(GFX_SYS), &sys, 4) && sys && *(ID3D11Device **)(sys + 0x478) == gfx_g.dev) {
		ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
		ID3D11DeviceContext_OMSetRenderTargets(cx, 0, NULL, NULL);
		ID3D11DeviceContext_CopyResource(cx, *(ID3D11Resource **)(sys + 0xcf8), (ID3D11Resource *)gfx_g.cpy);
	}
}

static void gfx_aa_orig(unsigned char *aa)
{
	gfx_put_back();
	((gfx_pass_fn)GFX_D3(GFX_AA_PASS))(aa);
}

static void __attribute__((fastcall)) gfx_aa_pass(unsigned char *aa)
{
	int m = gfx_level == GFX_LAND ? GFX_SMOOTH : gfx_level;
	unsigned char *sys = 0;
	if (m != GFX_SMOOTH)
		gfx_put_back(); /* another level was chosen in between */
	if (m == GFX_OFF) {
		if (gfx_g.vs) { /* back at the game's own picture: IRoN's objects go */
			gfx_release(&gfx_g);
			gfx_g.dev = 0;
		}
		gfx_aa_orig(aa);
		return;
	}
	if (!safe_read(GFX_D3(GFX_SYS), &sys, 4) || !sys) {
		gfx_aa_orig(aa);
		return;
	}
	ID3D11Device *dev = *(ID3D11Device **)(sys + 0x478);
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	ID3D11Texture2D *tmp = *(ID3D11Texture2D **)(aa + 0x20);
	ID3D11ShaderResourceView *tmp_srv = *(ID3D11ShaderResourceView **)(aa + 0x1c);
	ID3D11RenderTargetView *bb = *(ID3D11RenderTargetView **)(sys + 0xd24);
	int game_aa = *(int *)(aa + 0x24);
	if (!dev || !cx || !tmp || !tmp_srv || !bb || *(unsigned char **)(sys + 0xcf4) != GFX_D3(GFX_BUF_VT)) {
		gfx_aa_orig(aa);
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
		gfx_aa_orig(aa);
		return;
	}
	ID3D11Resource *bbres = NULL;
	D3D11_TEXTURE2D_DESC bd, td;
	((ID3D11View *)bb)->lpVtbl->GetResource((ID3D11View *)bb, &bbres);
	if (!bbres) {
		gfx_aa_orig(aa);
		return;
	}
	ID3D11Texture2D_GetDesc((ID3D11Texture2D *)bbres, &bd);
	ID3D11Texture2D_GetDesc(tmp, &td);
	if (bd.Width != td.Width || bd.Height != td.Height || bd.Format != td.Format || bd.SampleDesc.Count != 1) {
		GFX_REL(bbres);
		if (!gfx_said_size++)
			logline("GFX the back buffer (%u x %u, format %u) and the FXAA pass's copy (%u x %u, format %u) differ: the game's own pass",
			        bd.Width, bd.Height, bd.Format, td.Width, td.Height, td.Format);
		gfx_aa_orig(aa);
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
	gfx_g.sharp = gfx_level == GFX_LAND ? gfx_land_sharp : .5f; /* .5: as 0.12's Subtle preset */
	int drawn = gfx_frame(&gfx_g, cx, (ID3D11Texture2D *)bbres, tmp_srv, bb, td.Width, td.Height, m, game_aa ? fx : NULL);
	gfx_g.only = NULL; /* of this picture only */
	gfx_drew = drawn && m == GFX_SMOOTH;
	if (!drawn) {
		gfx_put_back();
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
	gfx_g.in_cpy = 0;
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
	fn = (void *)gfx_tone;
	if (gfx_tone_ok && !write_code(GFX_D3(GFX_TONE_SLOT), (const unsigned char *)&fn, 4))
		gfx_tone_ok = 0; /* SMAA then copies the picture itself */
	return 1;
}

/* d3dgl.dll's checks; 1 = the setting can work */
static int gfx_d3d_ok(unsigned char *b)
{
	unsigned char *f, *rb, *slot = 0;
	if (!build_is(b, GFX_D3D_TS, GFX_D3D_IMG))
		return 0;
	gfx_d3d = b;
	f = GFX_D3(GFX_TONE);
	gfx_tone_ok = safe_read(GFX_D3(GFX_TONE_SLOT), &slot, 4) && slot == f && bytes_are(f, "558bec83e4f883ec18a1") && *(unsigned char **)(f + 10) == GFX_D3(GFX_COOKIE) &&
	              bytes_are(f + 14, "33c489442414a1") && *(unsigned char **)(f + 21) == GFX_D3(GFX_SYS);
	f = GFX_D3(GFX_TONE_A), rb = GFX_D3(GFX_TONE_B);
	gfx_tone_parts = gfx_tone_ok && bytes_are(GFX_D3(GFX_TONE_AT), "8bcfe87e0000008bcfe8e7010000807d08007410") && bytes_are(f, "558bec83ec1ca1") && *(unsigned char **)(f + 7) == GFX_D3(GFX_COOKIE) &&
	                 bytes_are(rb, "558bec83ec14a1") && *(unsigned char **)(rb + 7) == GFX_D3(GFX_COOKIE) && bytes_are(rb + 0x3f, "8b86b80000008945f48b86b00000008945f8");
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
	if (gfx_slot_on && gfx_level == GFX_LAND) /* only with the enhanced look: at 1 and 2 the picture goes the way it goes in 2.6 */
		gp_hook(); /* before d3dgl makes its device */
}

/* from Options > Graphics; saved in ronfix.ini */
static void gfx_set_level(int n)
{
	char v[2];
	if (n < 0 || n > GFX_LAND)
		return;
	v[0] = (char)('0' + n), v[1] = 0;
	if (n == GFX_LAND && gfx_level != GFX_LAND && !land_there()) { /* their files come first; the picture stays as it is until then */
		if (ga_possible()) {
			ga_wish();
			if (gfx_ini[0])
				WritePrivateProfileStringA("display", "Graphics", v, gfx_ini);
		}
		return;
	}
	if (ga.wish) {
		ga_drop();
		if (gfx_ini[0])
			WritePrivateProfileStringA("display", "Graphics", v, gfx_ini);
	}
	if (n == gfx_level)
		return;
	if ((n == GFX_LAND || gfx_level == GFX_LAND) && !land_wanted(n == GFX_LAND))
		return;
	gfx_level = n;
	int on = !n || gfx_hook();
	if (gfx_slot_on && gfx_level == GFX_LAND) /* only with the enhanced look: at 1 and 2 the picture goes the way it goes in 2.6 */
		gp_hook();
	if (gfx_ini[0])
		WritePrivateProfileStringA("display", "Graphics", v, gfx_ini);
	logline("GFX Options: graphics %d, %s (saved in ronfix.ini)%s", n, gfx_names[n],
	        on ? "" : ": d3dgl.dll is not the known build, so the picture stays the game's own");
}

/* the lines of the Options' dropdown: the levels, and after them the landscape with all that stands on it. Buildings and figures one by one: looks.c */
#define GFX_LINES (GFX_LAND + 1 + (PART_BUILD || PART_UNITS))
static int gfx_line(void) /* the one that stands there now */
{
	return ga.wish || gfx_level == GFX_LAND ? GFX_LAND + (build_want || unit_want) : gfx_level;
}
static void gfx_choose(int line)
{
	if (line < 0 || line >= GFX_LINES)
		return;
	if (line >= GFX_LAND)
		gfx_part(0, line > GFX_LAND && PART_BUILD), gfx_part(1, line > GFX_LAND && PART_UNITS);
	gfx_set_level(line > GFX_LAND ? GFX_LAND : line);
	ga_look();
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
	gp_want = GetPrivateProfileIntA("display", "Flip", 1, ini) != 0;
	if (n < 0) {
		logline("GFX [display] Graphics=%s is not 0, 1, 2 or 3: the game's own picture", v);
		n = 0;
	}
	land_path(ini);
	ga_take();
	if (n == GFX_LAND && !land_there() && ga_possible()) {
		ga_wish(); /* chosen in an earlier run, not all fetched yet, or this IRoN needs newer files */
		n = GFX_SMOOTH;
	} else if (n == GFX_LAND && (!land_there() || !land_wanted(1))) {
		logline("GFX the enhanced landscape is not possible (%s): sharper + smooth edges instead", land_why);
		n = GFX_SMOOTH;
	}
	gfx_level = n;
	HMODULE d = GetModuleHandleA("d3dgl.dll");
	if (d)
		gfx_d3d_loaded(d); /* the slot can be patched at any time */
	else
		gfx_need_d3d = 1;
	if (n)
		logline("GFX [display] Graphics=%d: %s%s", n, gfx_names[n], n < GFX_LAND ? "" : build_want ? unit_want ? ", with the new buildings and figures" : ", with the new buildings" : unit_want ? ", with the new figures" : "");
	ga_look();
}

#pragma clang attribute pop
