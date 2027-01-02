/* ------------------------------------------------------------------ graphics passes (core v33): [display] Graphics
 * The GPU side of IRoN's Graphics option, run in place of d3dgl's FXAA pass (gfxfix.c): after the scene, the tone
 * mapper and bloom, before the interface is drawn, so text and icons are never touched. Notes: reverse/better-graphics.md.
 *   GFX_SHARP:  contrast-adaptive sharpening after the game's own FXAA when its Anti-Aliasing is on. The algorithm is
 *               AMD FidelityFX CAS (ffx_cas.h, MIT licence, Copyright (c) Advanced Micro Devices, Inc.), its no-scaling
 *               path written out here in HLSL.
 *   GFX_SMOOTH: SMAA 1x (smaa_data.h: SMAA.hlsl and its lookup textures, github.com/iryoku/smaa, MIT-style licence) in
 *               place of the game's FXAA, then the same sharpening.
 *
 * Shared by the core (gfxfix.c) and the tools (tools/gfx/gfxtest.c offline, tools/gfx/gfxproto.c in-game prototype).
 * Nothing here knows the game: the caller hands over the scene, the target, the size and (when the game's own
 * Anti-Aliasing is on) the game's FXAA pixel shader. No C library (the core has none): HeapAlloc, wsprintfA, loops.
 * ps_4_0 / vs_4_0 profiles only: the game creates its device with feature levels 11_0, 10_1, 10_0, so the passes must
 * run on 10_0 hardware too. smaa_data.h comes from tools/gfx/make-smaa.py.
 *
 * FidelityFX CAS's licence:
 * Copyright (c) 2020 Advanced Micro Devices, Inc. All rights reserved.
 * Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
 * documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
 * persons to whom the Software is furnished to do so, subject to the following conditions:
 * The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
 * Software.
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
 * WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
 * OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE. */
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <windows.h>
#include <d3d11.h>
#include "smaa_data.h"

#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#ifndef D3DCOMPILE_OPTIMIZATION_LEVEL3
#define D3DCOMPILE_OPTIMIZATION_LEVEL3 (1 << 15)
#endif

typedef HRESULT (WINAPI *gfx_compile_fn)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR,
					 LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);

enum { GFX_OFF = 0, GFX_SHARP = 1, GFX_SMOOTH = 2, GFX_LAND = 3 };

/* registers no shader of the game uses (its files: b0..b6, t0..t2, t5, t6, s0, s1); t0 is the one the game's own
 * pass binds. The SMAA slots are saved and put back around the pass all the same. */
#define GFX_CB_SLOT 12
#define GFX_T_SMAA 8 /* t8 edges, t9 area, t10 search, t11 blend weights */
#define GFX_NT_SMAA 4
#define GFX_S_SMAA 14 /* s14 linear clamp, s15 point clamp */

#ifdef GFX_DEBUG_HOOKS
/* offline measurements only (gfxtest): called after each step of the SMAA chain (1 copy, 2 edges, 3 weights,
 * 4 and 5 blending and sharpening) */
static void (*gfx_dbg_mark)(ID3D11DeviceContext *, int);
#define GFX_MARK(n) do { if (gfx_dbg_mark) gfx_dbg_mark(cx, n); } while (0)
#else
#define GFX_MARK(n) do { } while (0)
#endif

struct gfx {
	ID3D11Device *dev;
	gfx_compile_fn compile;
	int failed; /* 1 = a shader or a resource could not be made: the caller runs the game's own pass */
	char why[200];
	UINT w, h; /* size of the targets below */
	/* the intermediate, between the game's FXAA and the sharpening */
	ID3D11Texture2D *mid;
	ID3D11ShaderResourceView *mid_srv;
	ID3D11RenderTargetView *mid_rtv;
	/* SMAA: the scene's copy (TYPELESS: UNORM view for the edges, sRGB view for the blending), edges, weights */
	ID3D11Texture2D *cpy, *edges, *blend;
	ID3D11ShaderResourceView *cpy_srv, *cpy_srv_srgb, *edges_srv, *blend_srv;
	ID3D11RenderTargetView *edges_rtv, *blend_rtv;
	ID3D11RenderTargetView *cpy_rtv; /* for whoever draws the scene straight into the copy (gfxfix.c gfx_tone) */
	int in_cpy;                      /* this picture's scene is in it already */
	/* where there are edges: only there the weights are worked out */
	ID3D11Texture2D *mask;
	ID3D11DepthStencilView *mask_dsv;
	ID3D11DepthStencilState *ds_set, *ds_only;
	ID3D11Texture2D *area, *search;
	ID3D11ShaderResourceView *area_srv, *search_srv;
	ID3D11SamplerState *lin, *pt;
	ID3D11VertexShader *vs, *vs_e, *vs_w, *vs_n;
	ID3D11PixelShader *ps_cas, *ps_e, *ps_w, *ps_n;
	ID3D11Buffer *cb;
	DWORD smaa_compile_ms;
	float sharp; /* CAS sharpness, 0..1; below 0 = no sharpening (the CAS pass copies: for comparisons) */
	/* the landscape (gfxland.c) draws ground and trees with soft edges and fine blades, which SMAA would take for edges and blur: its small
	 * picture of where units and buildings are, whose fourth size says whether one is near; NULL = everywhere */
	ID3D11ShaderResourceView *only;
	UINT only_by; /* the side of a tile of the picture, two by two points of that fourth size */
	float cb_sharp;
	UINT cb_w, cb_h;
	UINT cb_only;
};

static void gfx_zero(void *p, DWORD n)
{
	volatile unsigned char *q = p;
	for (DWORD i = 0; i < n; i++)
		q[i] = 0;
}

/* One full-screen triangle; the CAS shader reads with Load at the pixel's own position. The output signature
 * (SV_Position, TEXCOORD0) is the one the game's ps_fxaa expects, so the game's FXAA runs behind this VS too. */
static const char gfx_hlsl[] =
	"cbuffer IRoNGfx : register(b12) { float4 gfxRt; float4 gfxCas; };\n"
	"Texture2D gfxSrc : register(t0);\n"
	"struct VOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
	"VOut VS(uint id : SV_VertexID)\n"
	"{\n"
	"	VOut o;\n"
	"	float2 t = float2((id << 1) & 2, id & 2);\n"
	"	o.uv = t;\n"
	"	o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);\n"
	"	return o;\n"
	"}\n"
	"float3 gfxAt(int2 p) { return gfxSrc.Load(int3(clamp(p, int2(0, 0), int2(gfxRt.zw) - 1), 0)).rgb; }\n"
	/* CAS, the no-scaling path of AMD FidelityFX CAS (ffx_cas.h, MIT). 3x3 window a b c / d e f / g h k. */
	"float4 gfxSharp(int2 p)\n"
	"{\n"
	"	float3 a = gfxAt(p + int2(-1, -1)), b = gfxAt(p + int2(0, -1)), c = gfxAt(p + int2(1, -1));\n"
	"	float3 d = gfxAt(p + int2(-1, 0)), f = gfxAt(p + int2(1, 0));\n"
	"	float3 g = gfxAt(p + int2(-1, 1)), h = gfxAt(p + int2(0, 1)), k = gfxAt(p + int2(1, 1));\n"
	"	float4 E = gfxSrc.Load(int3(p, 0));\n"
	"	float3 e = E.rgb;\n"
	"	float3 mn = min(min(min(d, e), min(f, b)), h);\n"
	"	float3 mn2 = min(mn, min(min(a, c), min(g, k)));\n"
	"	mn += mn2;\n"
	"	float3 mx = max(max(max(d, e), max(f, b)), h);\n"
	"	float3 mx2 = max(mx, max(max(a, c), max(g, k)));\n"
	"	mx += mx2;\n"
	"	float3 amp = saturate(min(mn, 2.0 - mx) / max(mx, 1.0e-5));\n"
	"	amp = sqrt(amp);\n"
	"	float3 w = amp * gfxCas.x;\n"
	"	float3 o = saturate((((b + d) + (f + h)) * w + e) / (1.0 + 4.0 * w));\n"
	"	return float4(o, E.a);\n"
	"}\n"
	"float4 PS_CAS(VOut i) : SV_Target { return gfxSharp(int2(i.pos.xy)); }\n";

/* SMAA's own samplers and texture macros (SMAA_CUSTOM_SL), so every register is ours to choose */
static const char gfx_smaa_pre[] =
	"#define SMAA_CUSTOM_SL 1\n"
	"#define SMAA_RT_METRICS gfxRt\n"
	"SamplerState gfxLinear : register(s14);\n"
	"SamplerState gfxPoint : register(s15);\n"
	"Texture2D gfxEdges : register(t8);\n"
	"Texture2D gfxSrcLin : register(t8);\n" /* the last pass: the scene through its sRGB view */
	"Texture2D gfxArea : register(t9);\n"
	"Texture2D<float> gfxOnly : register(t9);\n" /* the edges: above 0 = something with hard edges is about here */
	"Texture2D gfxSearch : register(t10);\n"
	"Texture2D gfxBlend : register(t11);\n"
	"#define SMAATexture2D(tex) Texture2D tex\n"
	"#define SMAATexturePass2D(tex) tex\n"
	"#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(gfxLinear, coord, 0)\n"
	"#define SMAASampleLevelZeroPoint(tex, coord) tex.SampleLevel(gfxPoint, coord, 0)\n"
	"#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(gfxLinear, coord, 0, offset)\n"
	/* one mip level each: without the derivatives that Sample wants, so that a branch may go around it */
	"#define SMAASample(tex, coord) tex.SampleLevel(gfxLinear, coord, 0)\n"
	"#define SMAASamplePoint(tex, coord) tex.SampleLevel(gfxPoint, coord, 0)\n"
	"#define SMAASampleOffset(tex, coord, offset) tex.SampleLevel(gfxLinear, coord, 0, offset)\n"
	"#define SMAA_FLATTEN [flatten]\n"
	"#define SMAA_BRANCH [branch]\n"
	/* 0.12's ReShade preset: colour edges, threshold 0.10, 32 / 16 search steps, corner rounding 25 */
	"#define SMAA_THRESHOLD 0.1\n"
	"#define SMAA_MAX_SEARCH_STEPS 32\n"
	"#define SMAA_MAX_SEARCH_STEPS_DIAG 16\n"
	"#define SMAA_CORNER_ROUNDING 25\n";

/* the three passes behind the same full-screen triangle */
static const char gfx_smaa_main[] =
	"struct VE { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 o0 : TEXCOORD1; float4 o1 : TEXCOORD2;"
	" float4 o2 : TEXCOORD3; };\n"
	/* everything, or tiles: those without anything near them are folded up */
	"VE VS_E(uint id : SV_VertexID)\n"
	"{\n"
	"	VOut v; VE o; float4 f[3];\n"
	"	if (gfxCas.y < 0.5) {\n"
	"		v = VS(id);\n"
	"	} else {\n"
	"		uint n = id / 6, c = id % 6, across = uint(ceil(gfxRt.z / gfxCas.y));\n"
	"		int2 t = int2(n % across, n / across);\n"
	"		float any_ = 0;\n"
	"		int W, H, m;\n"
	"		gfxOnly.GetDimensions(3, W, H, m);\n"
	"		[unroll] for (int k = 0; k < 16; k++)\n"
	"			any_ += gfxOnly.Load(int3(clamp(t * 2 - 1 + int2(k % 4, k / 4), 0, int2(W, H) - 1), 3));\n"
	"		v.uv = min((t + float2(c == 1 || c > 3, c == 2 || c == 3 || c == 5)) * gfxCas.y, gfxRt.zw) / gfxRt.zw;\n"
	"		v.pos = any_ > 0 ? float4(v.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0) : float4(2.0, 2.0, 0.0, 1.0);\n"
	"	}\n"
	"	SMAAEdgeDetectionVS(v.uv, f);\n"
	"	o.pos = v.pos; o.uv = v.uv; o.o0 = f[0]; o.o1 = f[1]; o.o2 = f[2];\n"
	"	return o;\n"
	"}\n"
	"float4 PS_E(VE i) : SV_Target\n"
	"{\n"
	"	[branch] if (gfxCas.y > 0.5) {\n"
	"		[branch] if (gfxOnly.SampleLevel(gfxLinear, i.uv, 3) < 0.004) {\n"
	"			discard;\n"
	"			return 0;\n"
	"		}\n"
	"	}\n"
	"	float4 f[3] = { i.o0, i.o1, i.o2 };\n"
	"	return float4(SMAAColorEdgeDetectionPS(i.uv, f, gfxSrc), 0.0, 0.0);\n"
	"}\n"
	"struct VW { float4 pos : SV_Position; float2 uv : TEXCOORD0; float2 pix : TEXCOORD1; float4 o0 : TEXCOORD2;"
	" float4 o1 : TEXCOORD3; float4 o2 : TEXCOORD4; };\n"
	"VW VS_W(uint id : SV_VertexID)\n"
	"{\n"
	"	VOut v = VS(id); VW o; float4 f[3];\n"
	"	SMAABlendingWeightCalculationVS(v.uv, o.pix, f);\n"
	"	o.pos = v.pos; o.uv = v.uv; o.o0 = f[0]; o.o1 = f[1]; o.o2 = f[2];\n"
	"	return o;\n"
	"}\n"
	"float4 PS_W(VW i) : SV_Target\n"
	"{\n"
	"	float4 f[3] = { i.o0, i.o1, i.o2 };\n"
	"	return SMAABlendingWeightCalculationPS(i.uv, i.pix, f, gfxEdges, gfxArea, gfxSearch, float4(0.0, 0.0, 0.0, 0.0));\n"
	"}\n"
	"struct VN { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 o : TEXCOORD1; };\n"
	"VN VS_N(uint id : SV_VertexID)\n"
	"{\n"
	"	VOut v = VS(id); VN o;\n"
	"	SMAANeighborhoodBlendingVS(v.uv, o.o);\n"
	"	o.pos = v.pos; o.uv = v.uv;\n"
	"	return o;\n"
	"}\n"
	/* the smoothing and the sharpening in one go (two passes over a 3840 x 2160 picture cost 2.2 ms here, this 1.2): a pixel on an
	 * edge is blended, in linear light, and not sharpened; every other one is sharpened */
	"float4 PS_N(VN i) : SV_Target\n"
	"{\n"
	"	int3 p = int3(i.pos.xy, 0);\n"
	"	float4 a = float4(gfxBlend.Sample(gfxPoint, i.o.xy).a, gfxBlend.Sample(gfxPoint, i.o.zw).g, gfxBlend.Load(p).xz);\n"
	"	[branch] if (dot(a, 1.0) < 1.0e-5)\n"
	"		return gfxSharp(p.xy);\n"
	"	float3 c = SMAANeighborhoodBlendingPS(i.uv, i.o, gfxSrcLin, gfxBlend).rgb;\n"
	"	c = c <= 0.0031308 ? 12.92 * c : 1.055 * pow(abs(c), 1.0 / 2.4) - 0.055;\n"
	"	return float4(c, gfxSrc.Load(p).a);\n"
	"}\n";

static void gfx_fail(struct gfx *g, const char *what, HRESULT hr)
{
	if (!g->failed)
		wsprintfA(g->why, "%s (0x%08lX)", what, (unsigned long)hr);
	g->failed = 1;
}

/* Release through the vtable: the core includes windows.h without COBJMACROS, so IUnknown_Release is not there */
#define GFX_REL(p) do { if (p) { ((IUnknown *)(p))->lpVtbl->Release((IUnknown *)(p)); (p) = NULL; } } while (0)

static ID3DBlob *gfx_compile_one(struct gfx *g, const char *src, SIZE_T n, const char *entry, const char *profile)
{
	ID3DBlob *code = NULL, *err = NULL;
	HRESULT hr = g->compile(src, n, "ironfx", NULL, NULL, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
	if (FAILED(hr)) {
		char m[200], e[141];
		lstrcpynA(e, err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "no message", sizeof e);
		wsprintfA(m, "shader %s: %s", entry, e);
		gfx_fail(g, m, hr);
		GFX_REL(code);
	}
	GFX_REL(err);
	return code;
}

static int gfx_make_vs(struct gfx *g, const char *src, SIZE_T n, const char *entry, ID3D11VertexShader **out)
{
	ID3DBlob *b = gfx_compile_one(g, src, n, entry, "vs_4_0");
	HRESULT hr;
	if (!b)
		return 0;
	hr = ID3D11Device_CreateVertexShader(g->dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, out);
	GFX_REL(b);
	if (FAILED(hr)) { gfx_fail(g, "CreateVertexShader", hr); return 0; }
	return 1;
}

static int gfx_make_ps(struct gfx *g, const char *src, SIZE_T n, const char *entry, ID3D11PixelShader **out)
{
	ID3DBlob *b = gfx_compile_one(g, src, n, entry, "ps_4_0");
	HRESULT hr;
	if (!b)
		return 0;
	hr = ID3D11Device_CreatePixelShader(g->dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, out);
	GFX_REL(b);
	if (FAILED(hr)) { gfx_fail(g, "CreatePixelShader", hr); return 0; }
	return 1;
}

static int gfx_shaders(struct gfx *g)
{
	HRESULT hr;
	if (g->vs)
		return 1;
	if (!g->compile) { gfx_fail(g, "no D3DCompile", E_FAIL); return 0; }
	if (!gfx_make_vs(g, gfx_hlsl, sizeof gfx_hlsl - 1, "VS", &g->vs) ||
	    !gfx_make_ps(g, gfx_hlsl, sizeof gfx_hlsl - 1, "PS_CAS", &g->ps_cas))
		return 0;
	{
		D3D11_BUFFER_DESC bd;
		gfx_zero(&bd, sizeof bd);
		bd.ByteWidth = 32;
		bd.Usage = D3D11_USAGE_DEFAULT;
		bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		hr = ID3D11Device_CreateBuffer(g->dev, &bd, NULL, &g->cb);
		if (FAILED(hr)) { gfx_fail(g, "CreateBuffer", hr); return 0; }
	}
	return 1;
}

static int gfx_lut(struct gfx *g, const void *px, UINT w, UINT h, UINT pitch, DXGI_FORMAT f, ID3D11Texture2D **t,
		   ID3D11ShaderResourceView **srv)
{
	D3D11_TEXTURE2D_DESC td;
	D3D11_SUBRESOURCE_DATA sd;
	HRESULT hr;
	gfx_zero(&td, sizeof td);
	td.Width = w, td.Height = h, td.MipLevels = 1, td.ArraySize = 1, td.Format = f, td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_IMMUTABLE, td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	sd.pSysMem = px, sd.SysMemPitch = pitch, sd.SysMemSlicePitch = 0;
	hr = ID3D11Device_CreateTexture2D(g->dev, &td, &sd, t);
	if (SUCCEEDED(hr))
		hr = ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource *)*t, NULL, srv);
	if (FAILED(hr)) { gfx_fail(g, "SMAA lookup texture", hr); return 0; }
	return 1;
}

/* SMAA's shaders, lookup textures and samplers, made the first time the mode is used */
static int gfx_smaa_shaders(struct gfx *g)
{
	SIZE_T n1 = sizeof gfx_hlsl - 1, n2 = sizeof gfx_smaa_pre - 1, n3 = sizeof gfx_smaa_src - 1, n4 = sizeof gfx_smaa_main - 1;
	SIZE_T n = n1 + n2 + n3 + n4;
	volatile char *w;
	char *src;
	int ok;
	DWORD t0;
	if (g->ps_n)
		return 1;
	if (!gfx_shaders(g))
		return 0;
	if (!(src = HeapAlloc(GetProcessHeap(), 0, n))) { gfx_fail(g, "out of memory", E_OUTOFMEMORY); return 0; }
	w = src;
	for (SIZE_T i = 0; i < n1; i++) w[i] = gfx_hlsl[i];
	for (SIZE_T i = 0; i < n2; i++) w[n1 + i] = gfx_smaa_pre[i];
	for (SIZE_T i = 0; i < n3; i++) w[n1 + n2 + i] = gfx_smaa_src[i];
	for (SIZE_T i = 0; i < n4; i++) w[n1 + n2 + n3 + i] = gfx_smaa_main[i];
	t0 = GetTickCount();
	ok = gfx_make_vs(g, src, n, "VS_E", &g->vs_e) && gfx_make_ps(g, src, n, "PS_E", &g->ps_e) &&
	     gfx_make_vs(g, src, n, "VS_W", &g->vs_w) && gfx_make_ps(g, src, n, "PS_W", &g->ps_w) &&
	     gfx_make_vs(g, src, n, "VS_N", &g->vs_n) && gfx_make_ps(g, src, n, "PS_N", &g->ps_n);
	g->smaa_compile_ms = GetTickCount() - t0;
	HeapFree(GetProcessHeap(), 0, src);
	if (!ok)
		return 0;
	if (!gfx_lut(g, gfx_smaa_area, GFX_AREA_W, GFX_AREA_H, GFX_AREA_W * 2, DXGI_FORMAT_R8G8_UNORM, &g->area, &g->area_srv) ||
	    !gfx_lut(g, gfx_smaa_search, GFX_SEARCH_W, GFX_SEARCH_H, GFX_SEARCH_W, DXGI_FORMAT_R8_UNORM, &g->search, &g->search_srv))
		return 0;
	{
		D3D11_SAMPLER_DESC sd;
		HRESULT hr;
		gfx_zero(&sd, sizeof sd);
		sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
		sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
		sd.MaxLOD = 3.402823466e+38f;
		hr = ID3D11Device_CreateSamplerState(g->dev, &sd, &g->lin);
		sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
		if (SUCCEEDED(hr))
			hr = ID3D11Device_CreateSamplerState(g->dev, &sd, &g->pt);
		if (FAILED(hr)) { gfx_fail(g, "SMAA samplers", hr); return 0; }
	}
	{
		D3D11_DEPTH_STENCIL_DESC dd;
		HRESULT hr;
		gfx_zero(&dd, sizeof dd);
		dd.DepthFunc = D3D11_COMPARISON_ALWAYS, dd.StencilEnable = TRUE, dd.StencilReadMask = dd.StencilWriteMask = 0xff;
		dd.FrontFace.StencilFailOp = dd.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
		dd.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE, dd.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
		dd.BackFace = dd.FrontFace;
		hr = ID3D11Device_CreateDepthStencilState(g->dev, &dd, &g->ds_set);
		dd.StencilWriteMask = 0, dd.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP, dd.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
		dd.BackFace = dd.FrontFace;
		if (SUCCEEDED(hr))
			hr = ID3D11Device_CreateDepthStencilState(g->dev, &dd, &g->ds_only);
		if (FAILED(hr)) { gfx_fail(g, "SMAA mask", hr); return 0; }
	}
	return 1;
}

static void gfx_free_targets(struct gfx *g)
{
	GFX_REL(g->mid_rtv);
	GFX_REL(g->mid_srv);
	GFX_REL(g->mid);
	GFX_REL(g->cpy_rtv);
	GFX_REL(g->cpy_srv_srgb);
	GFX_REL(g->cpy_srv);
	GFX_REL(g->cpy);
	GFX_REL(g->edges_rtv);
	GFX_REL(g->edges_srv);
	GFX_REL(g->edges);
	GFX_REL(g->blend_rtv);
	GFX_REL(g->blend_srv);
	GFX_REL(g->blend);
	GFX_REL(g->mask_dsv);
	GFX_REL(g->mask);
	g->w = g->h = 0;
}

static void gfx_release(struct gfx *g)
{
	gfx_free_targets(g);
	GFX_REL(g->vs);
	GFX_REL(g->ps_cas);
	GFX_REL(g->cb);
	GFX_REL(g->vs_e);
	GFX_REL(g->ps_e);
	GFX_REL(g->vs_w);
	GFX_REL(g->ps_w);
	GFX_REL(g->vs_n);
	GFX_REL(g->ps_n);
	GFX_REL(g->area_srv);
	GFX_REL(g->area);
	GFX_REL(g->search_srv);
	GFX_REL(g->search);
	GFX_REL(g->lin);
	GFX_REL(g->pt);
	GFX_REL(g->ds_set);
	GFX_REL(g->ds_only);
	g->cb_w = g->cb_h = 0;
}

static HRESULT gfx_tex(struct gfx *g, UINT w, UINT h, DXGI_FORMAT f, UINT bind, ID3D11Texture2D **t)
{
	D3D11_TEXTURE2D_DESC td;
	gfx_zero(&td, sizeof td);
	td.Width = w, td.Height = h, td.MipLevels = 1, td.ArraySize = 1, td.Format = f, td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT, td.BindFlags = bind;
	return ID3D11Device_CreateTexture2D(g->dev, &td, NULL, t);
}

static HRESULT gfx_srv(struct gfx *g, ID3D11Texture2D *t, DXGI_FORMAT f, ID3D11ShaderResourceView **v)
{
	D3D11_SHADER_RESOURCE_VIEW_DESC d;
	gfx_zero(&d, sizeof d);
	d.Format = f, d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, d.Texture2D.MipLevels = 1;
	return ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource *)t, &d, v);
}

static HRESULT gfx_rtv(struct gfx *g, ID3D11Texture2D *t, DXGI_FORMAT f, ID3D11RenderTargetView **v)
{
	D3D11_RENDER_TARGET_VIEW_DESC d;
	gfx_zero(&d, sizeof d);
	d.Format = f, d.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
	return ID3D11Device_CreateRenderTargetView(g->dev, (ID3D11Resource *)t, &d, v);
}

/* the targets at the scene's size; SMAA's only when SMAA runs */
static int gfx_targets(struct gfx *g, UINT w, UINT h, int smaa)
{
	const UINT rs = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	HRESULT hr = S_OK;
	if (g->w != w || g->h != h)
		gfx_free_targets(g);
	g->w = w, g->h = h;
	if (!smaa && !g->mid) {
		hr = gfx_tex(g, w, h, DXGI_FORMAT_R8G8B8A8_TYPELESS, rs, &g->mid);
		if (SUCCEEDED(hr)) hr = gfx_srv(g, g->mid, DXGI_FORMAT_R8G8B8A8_UNORM, &g->mid_srv);
		if (SUCCEEDED(hr)) hr = gfx_rtv(g, g->mid, DXGI_FORMAT_R8G8B8A8_UNORM, &g->mid_rtv);
		if (FAILED(hr)) {
			gfx_free_targets(g);
			gfx_fail(g, "intermediate texture", hr);
			return 0;
		}
	}
	if (smaa && !g->cpy) {
		hr = gfx_tex(g, w, h, DXGI_FORMAT_R8G8B8A8_TYPELESS, rs, &g->cpy);
		if (SUCCEEDED(hr)) hr = gfx_rtv(g, g->cpy, DXGI_FORMAT_R8G8B8A8_UNORM, &g->cpy_rtv);
		if (SUCCEEDED(hr)) hr = gfx_srv(g, g->cpy, DXGI_FORMAT_R8G8B8A8_UNORM, &g->cpy_srv);
		if (SUCCEEDED(hr)) hr = gfx_srv(g, g->cpy, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, &g->cpy_srv_srgb);
		if (SUCCEEDED(hr)) hr = gfx_tex(g, w, h, DXGI_FORMAT_R8G8_UNORM, rs, &g->edges);
		if (SUCCEEDED(hr)) hr = gfx_srv(g, g->edges, DXGI_FORMAT_R8G8_UNORM, &g->edges_srv);
		if (SUCCEEDED(hr)) hr = gfx_rtv(g, g->edges, DXGI_FORMAT_R8G8_UNORM, &g->edges_rtv);
		if (SUCCEEDED(hr)) hr = gfx_tex(g, w, h, DXGI_FORMAT_R8G8B8A8_UNORM, rs, &g->blend);
		if (SUCCEEDED(hr)) hr = gfx_srv(g, g->blend, DXGI_FORMAT_R8G8B8A8_UNORM, &g->blend_srv);
		if (SUCCEEDED(hr)) hr = gfx_rtv(g, g->blend, DXGI_FORMAT_R8G8B8A8_UNORM, &g->blend_rtv);
		if (SUCCEEDED(hr)) hr = gfx_tex(g, w, h, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL, &g->mask);
		if (SUCCEEDED(hr)) hr = ID3D11Device_CreateDepthStencilView(g->dev, (ID3D11Resource *)g->mask, NULL, &g->mask_dsv);
		if (FAILED(hr)) {
			gfx_free_targets(g);
			gfx_fail(g, "SMAA textures", hr);
			return 0;
		}
	}
	return 1;
}

/* the constant buffer: 1/w, 1/h, w, h; the CAS peak -1 / lerp(8, 5, sharpness), 0 = the picture unchanged; the side of a tile when edges are smoothed only where `only` says, else 0 */
static void gfx_cb_values(float d[8], UINT w, UINT h, float s, UINT only)
{
	d[0] = 1.0f / (float)w, d[1] = 1.0f / (float)h, d[2] = (float)w, d[3] = (float)h;
	d[4] = s < 0 ? 0.0f : -1.0f / (8.0f + (5.0f - 8.0f) * (s > 1 ? 1 : s));
	d[5] = (float)only, d[6] = d[7] = 0;
}

static void gfx_cb(struct gfx *g, ID3D11DeviceContext *cx, UINT w, UINT h)
{
	float d[8];
	float s = g->sharp > 1 ? 1 : g->sharp;
	UINT only = g->only ? g->only_by : 0;
	if (g->cb_w == w && g->cb_h == h && g->cb_sharp == s && g->cb_only == only)
		return;
	gfx_cb_values(d, w, h, s, only);
	ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)g->cb, 0, NULL, d, 0, 0);
	g->cb_w = w, g->cb_h = h, g->cb_sharp = s, g->cb_only = only;
}

static void gfx_draw(ID3D11DeviceContext *cx, ID3D11RenderTargetView *rt, ID3D11ShaderResourceView *src,
		     ID3D11PixelShader *ps)
{
	ID3D11ShaderResourceView *none = NULL;
	/* the target first: binding a view of a texture that is still a render target would make D3D11 unbind it */
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, &none);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, NULL);
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, &src);
	ID3D11DeviceContext_PSSetShader(cx, ps, NULL, 0);
	ID3D11DeviceContext_Draw(cx, 3, 0);
}

/* one SMAA pass: t0 and t8..t11 cleared, the target set, then this pass's inputs */
static void gfx_draw_smaa(ID3D11DeviceContext *cx, ID3D11RenderTargetView *rt, ID3D11DepthStencilView *mask, ID3D11VertexShader *vs,
			  ID3D11PixelShader *ps, ID3D11ShaderResourceView *t0, ID3D11ShaderResourceView *t8,
			  ID3D11ShaderResourceView *t9, ID3D11ShaderResourceView *t10, ID3D11ShaderResourceView *t11, UINT n)
{
	ID3D11ShaderResourceView *none[GFX_NT_SMAA], *in[GFX_NT_SMAA];
	none[0] = none[1] = none[2] = none[3] = NULL;
	in[0] = t8, in[1] = t9, in[2] = t10, in[3] = t11;
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, none);
	ID3D11DeviceContext_PSSetShaderResources(cx, GFX_T_SMAA, GFX_NT_SMAA, none);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, mask);
	ID3D11DeviceContext_VSSetShader(cx, vs, NULL, 0);
	ID3D11DeviceContext_PSSetShader(cx, ps, NULL, 0);
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, &t0);
	ID3D11DeviceContext_PSSetShaderResources(cx, GFX_T_SMAA, GFX_NT_SMAA, in);
	ID3D11DeviceContext_Draw(cx, n, 0);
}

/*
 * One frame. dst: where the result goes (the back buffer's view). The scene comes as:
 *   scene_srv (GFX_SHARP): a view of a copy of the scene (w x h, RGBA8, not dst's texture);
 *   scene_tex (GFX_SMOOTH): any RGBA8 texture holding the scene, copied first, so it may be dst's own texture; not
 *   looked at while g->in_cpy says that the scene is in g->cpy already.
 * game_fxaa: the game's FXAA pixel shader when the game's own Anti-Aliasing is on, else NULL; GFX_SHARP runs it
 * first (it reads gScreenSize from the game's b0 and samples through the game's s0, as in the game's own pass);
 * GFX_SMOOTH never does (SMAA takes its place).
 * The caller sets the rasterizer, depth and blend states before and puts the game's state back afterwards; the SMAA
 * slots (t8..t11, s14, s15) are put back here. Returns 0 when nothing was drawn (the caller then runs the game's
 * own pass), before any draw.
 */
static int gfx_frame(struct gfx *g, ID3D11DeviceContext *cx, ID3D11Texture2D *scene_tex, ID3D11ShaderResourceView *scene_srv,
		     ID3D11RenderTargetView *dst, UINT w, UINT h, int mode, ID3D11PixelShader *game_fxaa)
{
	D3D11_VIEWPORT vp;
	int smaa = mode == GFX_SMOOTH;
	if (g->failed || mode == GFX_OFF || !w || !h || (smaa ? !scene_tex : !scene_srv))
		return 0;
	if (!(smaa ? gfx_smaa_shaders(g) : gfx_shaders(g)))
		return 0;
	if ((smaa || game_fxaa) && !gfx_targets(g, w, h, smaa))
		return 0;
	gfx_cb(g, cx, w, h);
	vp.TopLeftX = 0, vp.TopLeftY = 0, vp.Width = (float)w, vp.Height = (float)h, vp.MinDepth = 0, vp.MaxDepth = 1;
	ID3D11DeviceContext_RSSetViewports(cx, 1, &vp);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11DeviceContext_VSSetShader(cx, g->vs, NULL, 0);
	/* no geometry shader: d3dgl's state rebind after the pass clears its GS cache, so "none" is what it expects */
	ID3D11DeviceContext_GSSetShader(cx, NULL, NULL, 0);
	ID3D11DeviceContext_PSSetConstantBuffers(cx, GFX_CB_SLOT, 1, &g->cb);
	if (smaa) {
		static const float zero4[4] = { 0, 0, 0, 0 };
		ID3D11ShaderResourceView *keep_t[GFX_NT_SMAA];
		ID3D11SamplerState *keep_s[2], *smp[2];
		ID3D11DepthStencilState *keep_d = NULL;
		UINT keep_ref = 0;
		ID3D11DeviceContext_PSGetShaderResources(cx, GFX_T_SMAA, GFX_NT_SMAA, keep_t);
		ID3D11DeviceContext_PSGetSamplers(cx, GFX_S_SMAA, 2, keep_s);
		ID3D11DeviceContext_OMGetDepthStencilState(cx, &keep_d, &keep_ref);
		smp[0] = g->lin, smp[1] = g->pt;
		ID3D11DeviceContext_PSSetSamplers(cx, GFX_S_SMAA, 2, smp);
		ID3D11DeviceContext_VSSetConstantBuffers(cx, GFX_CB_SLOT, 1, &g->cb);
		GFX_MARK(0);
		if (!g->in_cpy)
			ID3D11DeviceContext_CopyResource(cx, (ID3D11Resource *)g->cpy, (ID3D11Resource *)scene_tex);
		GFX_MARK(1);
		ID3D11DeviceContext_ClearRenderTargetView(cx, g->edges_rtv, zero4);
		ID3D11DeviceContext_ClearRenderTargetView(cx, g->blend_rtv, zero4);
		ID3D11DeviceContext_ClearDepthStencilView(cx, g->mask_dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
		ID3D11DeviceContext_OMSetDepthStencilState(cx, g->ds_set, 1);
		ID3D11ShaderResourceView *keep_v = NULL;
		UINT tiles = 3;
		if (g->only) {
			tiles = ((w + g->only_by - 1) / g->only_by) * ((h + g->only_by - 1) / g->only_by) * 6;
			ID3D11DeviceContext_VSGetShaderResources(cx, GFX_T_SMAA + 1, 1, &keep_v);
			ID3D11DeviceContext_VSSetShaderResources(cx, GFX_T_SMAA + 1, 1, &g->only);
		}
		gfx_draw_smaa(cx, g->edges_rtv, g->mask_dsv, g->vs_e, g->ps_e, g->cpy_srv, NULL, g->only, NULL, NULL, tiles);
		if (g->only) {
			ID3D11DeviceContext_VSSetShaderResources(cx, GFX_T_SMAA + 1, 1, &keep_v);
			GFX_REL(keep_v);
		}
		GFX_MARK(2);
		ID3D11DeviceContext_OMSetDepthStencilState(cx, g->ds_only, 1);
		gfx_draw_smaa(cx, g->blend_rtv, g->mask_dsv, g->vs_w, g->ps_w, NULL, g->edges_srv, g->area_srv, g->search_srv, NULL, 3);
		GFX_MARK(3);
		ID3D11DeviceContext_OMSetDepthStencilState(cx, keep_d, keep_ref);
		GFX_REL(keep_d);
		gfx_draw_smaa(cx, dst, NULL, g->vs_n, g->ps_n, g->cpy_srv, g->cpy_srv_srgb, NULL, NULL, g->blend_srv, 3);
		GFX_MARK(4);
		GFX_MARK(5);
		ID3D11DeviceContext_PSSetShaderResources(cx, GFX_T_SMAA, GFX_NT_SMAA, keep_t);
		ID3D11DeviceContext_PSSetSamplers(cx, GFX_S_SMAA, 2, keep_s);
		for (int k = 0; k < GFX_NT_SMAA; k++)
			GFX_REL(keep_t[k]);
		GFX_REL(keep_s[0]);
		GFX_REL(keep_s[1]);
	} else if (game_fxaa) {
		gfx_draw(cx, g->mid_rtv, scene_srv, game_fxaa);
		gfx_draw(cx, dst, g->mid_srv, g->ps_cas);
	} else {
		gfx_draw(cx, dst, scene_srv, g->ps_cas);
	}
	{
		ID3D11ShaderResourceView *none = NULL;
		ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, &none);
	}
	return 1;
}

#pragma clang attribute pop
