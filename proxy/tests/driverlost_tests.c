/* Tests for driverlost.c and driverlost_d3d.c ([display] DriverRestart): a fake d3dgl.dll image with the real bytes at the
 * real places, and a fake Direct3D device, context and swap chain whose GetDeviceRemovedReason answers what a restarted
 * driver makes it answer. No real driver is restarted. Included by thunk_test.c after gfxfix_tests.c: reuses zero(),
 * check(), ut_pe(), ut_put(). */

#include <d3d11.h>
#include <stddef.h>

#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)
#define dt_check(name, cond) check((cond), name)

static unsigned char *dt_d3d, dt_sys[0x600];
static long dt_reason, dt_hr;
static int dt_active_n, dt_begin_n, dt_report_n, dt_told_n, dt_end_n, dt_create_n, dt_map_n, dt_addref_n, dt_release_n;
static void *dt_dev_vt[43], *dt_ctx_vt[DL_CTX_SLOTS], *dt_sc_vt[18];
static void **dt_device = dt_dev_vt, **dt_context = dt_ctx_vt, **dt_chain = dt_sc_vt; /* an object: its first word is the table */

static long __stdcall dt_get_reason(void *dev)
{
	(void)dev;
	return dt_reason;
}
static unsigned long __stdcall dt_addref(void *s)
{
	(void)s;
	return ++dt_addref_n;
}
static unsigned long __stdcall dt_release(void *s)
{
	(void)s;
	return ++dt_release_n;
}
/* the card's CreateTexture2D: fails as dt_hr says */
static long __stdcall dt_create(void *s, void *desc, void *data, void **out)
{
	(void)s, (void)desc, (void)data;
	++dt_create_n;
	if (out)
		*out = dt_hr < 0 ? 0 : (void *)0x1234;
	return dt_hr;
}
static long __stdcall dt_map(void *s, void *res, unsigned sub, unsigned type, unsigned flags, dl_mapped *m)
{
	(void)s, (void)res, (void)sub, (void)type, (void)flags, (void)m;
	++dt_map_n;
	return dt_hr;
}
static long __stdcall dt_swap_desc(void *s, unsigned *d)
{
	(void)s;
	d[0] = 800, d[1] = 600, d[4] = 28;
	return 0;
}
static int THISCALL dt_active(void *s)
{
	(void)s;
	return ++dt_active_n, 1;
}
static int THISCALL dt_begin(void *s)
{
	(void)s;
	return ++dt_begin_n, 0;
}
static int THISCALL dt_report(void *s, int a, void *b, int c, void *d, unsigned char *ignore, int level)
{
	(void)s, (void)b, (void)d, (void)ignore;
	return ++dt_report_n, a * 100 + c * 10 + level;
}
static void dt_tell(void)
{
	dt_told_n++;
}
static void dt_end(void)
{
	dt_end_n++;
}

/* bytes a stdcall function takes off the stack when called with zeros */
static __attribute__((noinline)) unsigned dt_popped(void *fn)
{
	unsigned r;
	__asm__ __volatile__("movl %%esp, %%esi\n\t"
	                     "subl $64, %%esp\n\t"
	                     "movl %%esp, %%edi\n\t"
	                     "xorl %%eax, %%eax\n\t"
	                     "movl $16, %%ecx\n\t"
	                     "cld\n\t"
	                     "rep stosl\n\t"
	                     "movl %%esp, %%edi\n\t"
	                     "call *%%edx\n\t"
	                     "movl %%esp, %%eax\n\t"
	                     "subl %%edi, %%eax\n\t"
	                     "movl %%esi, %%esp"
	                     : "=a"(r), "+d"(fn)
	                     :
	                     : "ecx", "esi", "edi", "memory", "cc");
	return r;
}

#define DT_SLOT(m) (offsetof(ID3D11DeviceContextVtbl, m) / sizeof(void *))
#define DT_ARGS(m, n) (dl_argc[DT_SLOT(m)] - '0' == (n))

static void dt_make(void)
{
	if (!dt_d3d)
		dt_d3d = VirtualAlloc(0, DL_IMG, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	zero(dt_d3d, DL_IMG);
	ut_pe(dt_d3d, DL_TS, DL_IMG);
	ut_put(dt_d3d + DL_ACTIVE, "a1000000" "00c3");
	ut_put(dt_d3d + DL_BEGIN, "558bec83ec14a1");
	ut_put(dt_d3d + DL_REPORT, "558bec6aff68");
	*(void **)(dt_d3d + DL_VT + DL_VT_ACTIVE) = dt_d3d + DL_ACTIVE;
	*(void **)(dt_d3d + DL_VT + DL_VT_BEGIN) = dt_d3d + DL_BEGIN;
}

/* two threads in dl_watch at the same moment, on tables that are read-only as Direct3D's are (an outside review, 2026-12-29) */
static volatile LONG dw_go, dw_in;
static unsigned long __stdcall dw_thread(void *sys)
{
	for (LONG round = 1; round <= 60; round++) {
		while (dw_go < round)
			;
		dl_watch(sys);
		InterlockedIncrement(&dw_in);
	}
	return 0;
}
static void test_driverlost_threads(void)
{
	int n = DL_DEV_SLOTS > DL_CTX_SLOTS ? DL_DEV_SLOTS : DL_CTX_SLOTS, bad = 0, open = 0;
	void **dev_vt = VirtualAlloc(0, n * 4, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE), **ctx_vt = VirtualAlloc(0, n * 4, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	void **dev = dev_vt, **ctx = ctx_vt;
	DWORD old;
	zero(dt_sys, sizeof dt_sys);
	*(void **)(dt_sys + DL_SYS_DEVICE) = &dev, *(void **)(dt_sys + DL_SYS_CONTEXT) = &ctx;
	dw_go = dw_in = 0;
	HANDLE t = CreateThread(0, 0, dw_thread, dt_sys, 0, 0);
	for (LONG round = 1; t && round <= 60; round++) {
		VirtualProtect(dev_vt, n * 4, PAGE_READWRITE, &old), VirtualProtect(ctx_vt, n * 4, PAGE_READWRITE, &old);
		for (int i = 0; i < n; i++)
			dev_vt[i] = (void *)dt_create, ctx_vt[i] = (void *)dt_map;
		VirtualProtect(dev_vt, n * 4, PAGE_READONLY, &old), VirtualProtect(ctx_vt, n * 4, PAGE_READONLY, &old);
		dl_dev = dl_ctx = 0, dl_morig = 0;
		zero(dl_dorig, sizeof dl_dorig);
		dw_go = round; /* the other one starts now, and so does this one */
		dl_watch(dt_sys);
		while (dw_in < round)
			Sleep(0);
		for (int i = 3; i < DL_DEV_SLOTS; i++)
			bad += dl_creates[i] ? dev_vt[i] != dl_creates[i] || dl_dorig[i] != (void *)dt_create : dev_vt[i] != (void *)dt_create;
		bad += ctx_vt[DL_CTX_MAP] != (void *)dl_map || dl_morig != (void *)dt_map || dl_busy;
		MEMORY_BASIC_INFORMATION mi;
		open += VirtualQuery(dev_vt, &mi, sizeof mi) && mi.Protect != PAGE_READONLY;
		open += VirtualQuery(ctx_vt, &mi, sizeof mi) && mi.Protect != PAGE_READONLY;
	}
	if (t)
		WaitForSingleObject(t, INFINITE), CloseHandle(t);
	dt_check("driver restart: two threads at the first frame: the originals are the card's, never IRoN's own", t && !bad);
	dt_check("driver restart: two threads at the first frame: the tables are read-only again", t && !open);
	dl_dev = dl_ctx = 0, dl_morig = 0;
	VirtualFree(dev_vt, 0, MEM_RELEASE), VirtualFree(ctx_vt, 0, MEM_RELEASE);
}

static void test_driverlost(void)
{
	dt_check("driver restart: the slots are where d3d11.h puts them",
	      offsetof(ID3D11DeviceVtbl, GetDeviceRemovedReason) == DL_DEV_REASON * sizeof(void *) &&
	      offsetof(ID3D11DeviceVtbl, CreateTexture2D) == 5 * sizeof(void *) && offsetof(ID3D11DeviceVtbl, OpenSharedResource) == 28 * sizeof(void *) &&
	      DT_SLOT(Map) == DL_CTX_MAP && DT_SLOT(GetData) == 29 && DT_SLOT(GetType) == 112 && DT_SLOT(FinishCommandList) == DL_CTX_SLOTS - 1 &&
	      sizeof(ID3D11DeviceContextVtbl) == DL_CTX_SLOTS * sizeof(void *));
	dt_check("driver restart: and take as many arguments",
	      DT_ARGS(DrawIndexed, 4) && DT_ARGS(Draw, 3) && DT_ARGS(Unmap, 3) && DT_ARGS(UpdateSubresource, 7) && DT_ARGS(CopySubresourceRegion, 9) &&
	      DT_ARGS(ClearDepthStencilView, 5) && DT_ARGS(ClearRenderTargetView, 3) && DT_ARGS(OMSetRenderTargets, 4) && DT_ARGS(ClearState, 1) &&
	      DT_ARGS(IASetVertexBuffers, 6) && DT_ARGS(GenerateMips, 2));
	dt_check("driver restart: the descriptions are as long as d3d11.h says",
	      dl_desc_size[DL_BUF] == sizeof(D3D11_BUFFER_DESC) && dl_desc_size[DL_TEX1] == sizeof(D3D11_TEXTURE1D_DESC) &&
	      dl_desc_size[DL_TEX2] == sizeof(D3D11_TEXTURE2D_DESC) && dl_desc_size[DL_TEX3] == sizeof(D3D11_TEXTURE3D_DESC) &&
	      dl_desc_size[DL_SRV] == sizeof(D3D11_SHADER_RESOURCE_VIEW_DESC) && dl_desc_size[DL_UAV] == sizeof(D3D11_UNORDERED_ACCESS_VIEW_DESC) &&
	      dl_desc_size[DL_RTV] == sizeof(D3D11_RENDER_TARGET_VIEW_DESC) && dl_desc_size[DL_DSV] == sizeof(D3D11_DEPTH_STENCIL_VIEW_DESC) &&
	      dl_desc_size[DL_BLEND] == sizeof(D3D11_BLEND_DESC) && dl_desc_size[DL_DSS] == sizeof(D3D11_DEPTH_STENCIL_DESC) &&
	      dl_desc_size[DL_RASTER] == sizeof(D3D11_RASTERIZER_DESC) && dl_desc_size[DL_SAMPLER] == sizeof(D3D11_SAMPLER_DESC) &&
	      dl_desc_size[DL_QUERY] == sizeof(D3D11_QUERY_DESC));

	dt_make();
	dt_d3d[DL_REPORT + 3] ^= 1;
	dt_check("driver restart: other code in d3dgl is left alone", dl_patch(dt_d3d) == 0 && !dl_d3d &&
	      *(void **)(dt_d3d + DL_VT + DL_VT_ACTIVE) == dt_d3d + DL_ACTIVE);

	dt_make();
	dt_check("driver restart: the known d3dgl is patched", dl_patch(dt_d3d) == 1 && dl_d3d == dt_d3d);
	unsigned char *t = (unsigned char *)dl_report_orig;
	dt_check("driver restart: the error box's first bytes live on in a block that jumps back",
	      bytes_are(t, "558bec6affe9") && t + 10 + *(int *)(t + 6) == dt_d3d + DL_REPORT + 5);

	dl_active_orig = dt_active, dl_begin_orig = dt_begin, dl_report_orig = dt_report;
	dl_tell = dt_tell, dl_end = dt_end, dl_dead = 0, dl_told = 0, dl_quit = 0, dt_reason = 0, dt_hr = 0;
	dl_dev = dl_ctx = dl_sc = 0;
	for (int i = 0; i < 43; i++)
		dt_dev_vt[i] = (void *)dt_create;
	for (int i = 0; i < DL_CTX_SLOTS; i++)
		dt_ctx_vt[i] = (void *)dt_map;
	dt_dev_vt[1] = (void *)dt_addref, dt_dev_vt[2] = (void *)dt_release, dt_dev_vt[DL_DEV_REASON] = (void *)dt_get_reason;
	for (int i = 0; i < 18; i++)
		dt_sc_vt[i] = (void *)dt_create;
	dt_sc_vt[12] = (void *)dt_swap_desc;
	zero(dt_sys, sizeof dt_sys);
	*(void **)(dt_sys + DL_SYS_DEVICE) = &dt_device;
	*(void **)(dt_sys + DL_SYS_CONTEXT) = &dt_context;
	*(void **)(dt_sys + DL_SYS_SWAPCHAIN) = &dt_chain;
	*(void **)(dt_d3d + DL_SYS) = dt_sys;

	dl_this_fn active = *(dl_this_fn *)(dt_d3d + DL_VT + DL_VT_ACTIVE), begin = *(dl_this_fn *)(dt_d3d + DL_VT + DL_VT_BEGIN);
	dl_report_fn report = (dl_report_fn)(dt_d3d + DL_REPORT); /* through the written jump, as the game calls it */
	ID3D11Device *dev = (ID3D11Device *)&dt_device;
	ID3D11DeviceContext *ctx = (ID3D11DeviceContext *)&dt_context;
	D3D11_TEXTURE2D_DESC td = {0};
	td.Width = 100, td.Height = 40, td.MipLevels = 3, td.ArraySize = 1, td.Format = DXGI_FORMAT_B5G6R5_UNORM;
	ID3D11Texture2D *tex = 0;
	D3D11_MAPPED_SUBRESOURCE m = {0};

	dt_check("driver restart: a healthy device: the window is as the game says, the scene begins", active(0) == 1 && begin(0) == 0 && dt_active_n == 1 && dt_begin_n == 1);
	dt_check("driver restart: a healthy device: only Create* and Map are watched",
	      dt_dev_vt[5] == (void *)dl_c5 && dt_dev_vt[3] == (void *)dl_c3 && dt_dev_vt[29] == (void *)dt_create &&
	      dt_ctx_vt[DL_CTX_MAP] == (void *)dl_map && dt_ctx_vt[13] == (void *)dt_map && dt_sc_vt[13] == (void *)dt_create);
	dt_check("driver restart: a healthy device: the card creates and maps",
	      dev->lpVtbl->CreateTexture2D(dev, &td, 0, &tex) == 0 && tex == (void *)0x1234 && dt_create_n == 1 &&
	      ctx->lpVtbl->Map(ctx, 0, 0, D3D11_MAP_WRITE, 0, &m) == 0 && dt_map_n == 1);
	dt_hr = (long)0x8007000E;
	dt_check("driver restart: a healthy device: a failure that is not the loss stays one",
	      dev->lpVtbl->CreateTexture2D(dev, &td, 0, &tex) == dt_hr && !tex && ctx->lpVtbl->Map(ctx, 0, 0, D3D11_MAP_WRITE, 0, &m) == dt_hr && !dt_told_n);
	dt_check("driver restart: a healthy device: the error box as ever", report(0, 1, 0, 2, 0, 0, 3) == 123 && dt_report_n == 1);

	/* F45: Direct3D keeps the context's table in the object and rewrites entries (multithread protection off and on) */
	dt_ctx_vt[DL_CTX_MAP] = (void *)dt_map;
	/* the loss, first seen by a creation: it is this very call that has to succeed */
	dt_reason = dt_hr = (long)0x887A0005; /* DXGI_ERROR_DEVICE_REMOVED */
	tex = 0;
	dt_check("driver restart: the first call that meets the loss succeeds with a stand-in",
	      dev->lpVtbl->CreateTexture2D(dev, &td, 0, &tex) == 0 && tex && tex != (void *)0x1234);
	dt_check("driver restart: gone: Map is ours again though Direct3D had put its own back", dt_ctx_vt[DL_CTX_MAP] == (void *)dl_map);
	dt_check("driver restart: gone: the player is told once", dt_told_n == 1);
	dt_check("driver restart: gone: the window counts as in the background, no scene, no restore",
	      active(0) == 0 && dt_active_n == 1 && begin(0) == DL_NO_SCENE && dt_begin_n == 1 && DL_NO_SCENE != 0x26);
	dt_check("driver restart: gone: the error box stays shut and says go on", report(0, 1, 0, 2, 0, 0, 3) == 0 && dt_report_n == 1);
	if (!tex) {
		dt_check("driver restart: gone: no stand-in to go on with", 0);
		return;
	}
	D3D11_TEXTURE2D_DESC back = {0};
	D3D11_RESOURCE_DIMENSION dim = 0;
	tex->lpVtbl->GetDesc(tex, &back);
	tex->lpVtbl->GetType(tex, &dim);
	dt_check("driver restart: gone: the stand-in knows what it was asked to be",
	      back.Width == 100 && back.Height == 40 && back.Format == td.Format && dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D);
	int maps = dt_map_n;
	dt_check("driver restart: gone: Map gives memory with the format's row pitch, without the card",
	      ctx->lpVtbl->Map(ctx, (ID3D11Resource *)tex, 0, D3D11_MAP_WRITE, 0, &m) == 0 && m.pData && m.RowPitch == 200 && m.DepthPitch == 8000 && dt_map_n == maps);
	if (m.pData)
		((unsigned char *)m.pData)[7999] = 1;
	dt_check("driver restart: gone: and a smaller level's", ctx->lpVtbl->Map(ctx, (ID3D11Resource *)tex, 1, D3D11_MAP_WRITE, 0, &m) == 0 && m.RowPitch == 100 && m.DepthPitch == 2000);

	ID3D11ShaderResourceView *view = 0;
	D3D11_SHADER_RESOURCE_VIEW_DESC vd = {0};
	ID3D11Resource *res = 0;
	dt_check("driver restart: gone: a view of the stand-in", dev->lpVtbl->CreateShaderResourceView(dev, (ID3D11Resource *)tex, &vd, &view) == 0 && view);
	if (view) {
		view->lpVtbl->GetResource(view, &res);
		dt_check("driver restart: gone: that names its texture", res == (ID3D11Resource *)tex);
		if (res)
			res->lpVtbl->Release(res);
		dt_check("driver restart: gone: released, both are freed", view->lpVtbl->Release(view) == 0 && tex->lpVtbl->Release(tex) == 0);
	}
	D3D11_BUFFER_DESC bd = {0};
	ID3D11Buffer *buf = 0;
	bd.ByteWidth = 4096;
	dt_check("driver restart: gone: a buffer and its memory", dev->lpVtbl->CreateBuffer(dev, &bd, 0, &buf) == 0 && buf &&
	      ctx->lpVtbl->Map(ctx, (ID3D11Resource *)buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m) == 0 && m.pData && m.RowPitch == 4096);
	if (buf)
		buf->lpVtbl->Release(buf);
	ID3D11SamplerState *sampler = 0;
	D3D11_SAMPLER_DESC smp = {0};
	ID3D11VertexShader *vs = 0;
	dt_check("driver restart: gone: states and shaders", dev->lpVtbl->CreateSamplerState(dev, &smp, &sampler) == 0 && sampler &&
	      dev->lpVtbl->CreateVertexShader(dev, "x", 1, 0, &vs) == 0 && vs && sampler->lpVtbl->Release(sampler) == 0 && vs->lpVtbl->Release(vs) == 0);

	int bad = 0;
	for (int i = 7; i < DL_CTX_SLOTS; i++) {
		if (i == DL_CTX_MAP || i == 112)
			continue;
		if (dt_ctx_vt[i] == (void *)dt_map)
			bad = i;
		else if (i != 56 && dt_popped(dt_ctx_vt[i]) != (unsigned)(dl_argc[i] - '0') * 4)
			bad = i;
	}
	dt_check("driver restart: gone: every other method of the context is answered, each taking its own arguments", !bad);
	dt_check("driver restart: gone: nothing reaches the card", dt_map_n == maps && dt_ctx_vt[112] == (void *)dt_map);
	ID3D11Buffer *bound = (ID3D11Buffer *)0x55;
	ctx->lpVtbl->VSGetConstantBuffers(ctx, 0, 1, &bound);
	ID3D11RasterizerState *rs = (ID3D11RasterizerState *)0x55;
	ctx->lpVtbl->RSGetState(ctx, &rs);
	dt_check("driver restart: gone: asked what is bound, it says nothing", !bound && !rs && ctx->lpVtbl->GetResourceMinLOD(ctx, 0) == 0);

	ID3D11Texture2D *bb = 0;
	long(__stdcall * getbuffer)(void *, unsigned, const void *, void **) = (void *)dt_sc_vt[9];
	long(__stdcall * resize)(void *, int, int, int, int, int) = (void *)dt_sc_vt[13];
	int creates = dt_create_n;
	long(__stdcall * present)(void *, int, int) = (void *)dt_sc_vt[8];
	dt_check("driver restart: gone: a picture shown goes nowhere", present(&dt_chain, 1, 0) == 0 && dt_create_n == creates);
	dt_check("driver restart: gone: the swap chain resizes and hands out a stand-in of its size",
	      resize(&dt_chain, 2, 800, 600, 28, 0) == 0 && getbuffer(&dt_chain, 0, 0, (void **)&bb) == 0 && bb && dt_create_n == creates);
	if (bb) {
		bb->lpVtbl->GetDesc(bb, &back);
		dt_check("driver restart: gone: of the right size", back.Width == 800 && back.Height == 600);
		bb->lpVtbl->Release(bb);
	}
	dt_check("driver restart: gone: told only once, and the game runs until OK", active(0) == 0 && dt_told_n == 1 && !dt_end_n);
	dl_quit = 1; /* OK pressed */
	active(0);
	dt_check("driver restart: after OK the game's own thread ends it", dt_end_n == 1);

	dl_d3d = 0, dl_dead = 0, dl_told = 0, dl_quit = 0, dl_on = 0, dl_need_d3d = 0, dl_dev = dl_ctx = dl_sc = 0;
	dl_tell = dl_tell_default, dl_end = dl_end_default;
	test_driverlost_threads();
}

#undef DT_ARGS
#undef DT_SLOT
#undef dt_check
#pragma clang attribute pop
