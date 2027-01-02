/* Real glass for the match screen: the ground under a group of the interface is the land behind it, blurred, darkened and with a thin light edge.
 * Drawn into the finished picture of the land just before the game draws its interface (IFaceRenderManager::flush_all), so every piece lies on it, soft edges too.
 * One pane: its surroundings are copied, made a quarter as large, blurred there in two passes, then one draw writes shadow, ground and edge. All in the recipe of the draft the user chose
 * on 27 December 2026 (newui.py, style "glass"). Knows nothing of the game: the caller gives the device, the picture and the panes. Every state it changes is put back exactly, because
 * d3dgl.dll remembers what it has set and would not set it again. Anything that fails: returns 0 before the first draw, and the caller draws its solid ground.
 * Profiles 4_0: the game's device may be a Direct3D 10.0 one. Test without the game: glasstest.c. */
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <d3d11.h>
typedef struct { float l, t, r, b, round; int kind; } Pane; /* in pixels of the picture; kind 0 a rectangle with soft corners (a circle when they are half its width), 1 a diamond */
#define PANES 12
#define G_REL(p) do { if (p) ((IUnknown *)(p))->lpVtbl->Release((IUnknown *)(p)), (p) = 0; } while (0)
static struct Glass {
	ID3D11Device *dev;
	int failed, draws;
	const char *why;
	ID3D11VertexShader *vs;
	ID3D11PixelShader *small, *blur, *shadow, *pane;
	ID3D11SamplerState *lin;
	ID3D11RasterizerState *rs;
	ID3D11BlendState *bs, *over;
	ID3D11DepthStencilState *ds;
	ID3D11Buffer *cb;
	struct { ID3D11Texture2D *t[3]; ID3D11ShaderResourceView *s[3]; ID3D11RenderTargetView *r[3]; UINT w, h; DXGI_FORMAT f; } on[PANES]; /* the surroundings; a quarter; a quarter */
} glass;
#ifdef GLASS_TEST /* glasstest.exe makes glass_code.h from it and checks that both are the same */
static const char glass_code[] =
	"cbuffer C : register(b12) { float4 from; /* where the copy begins in the picture, one over its texture's size */ float4 used; /* the part of the texture in use, less half a pixel; the blur's step */\n"
	" float4 box; float4 how; /* soft corners, kind, size of the interface */ }\n"
	"Texture2D a : register(t0); SamplerState s : register(s0);\n"
	"float4 VS(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0, 1); }\n"
	"float3 at(float2 p) { return a.SampleLevel(s, min(p, used.xy) * from.zw, 0).rgb; }\n"
	"float4 SMALL(float4 p : SV_Position) : SV_Target { float2 q = p.xy * 4; return float4((at(q + float2(-1, -1)) + at(q + float2(1, -1)) + at(q + float2(-1, 1)) + at(q + float2(1, 1))) / 4, 1); }\n"
	"float4 BLUR(float4 p : SV_Position) : SV_Target { float3 c = 0; float n = 0; [unroll] for (int i = -6; i <= 6; i++) { float w = exp(-i * i / 8.0); c += at(max(p.xy + used.zw * i, .5)) * w; n += w; } return float4(c / n, 1); }\n"
	/* how far from the edge, inside negative */
	"float far(float2 p) { float2 h = (box.zw - box.xy) / 2, q = abs(p - (box.xy + box.zw) / 2); if (how.y > .5) return (q.x / h.x + q.y / h.y - 1) * h.x * h.y / length(h);\n"
	" q = q - h + how.x; return length(max(q, 0)) + min(max(q.x, q.y), 0) - how.x; }\n"
	"float4 PANE(float4 p : SV_Position) : SV_Target {\n"
	" float2 q = p.xy - from.xy; float z = how.z, d = far(p.xy), in_ = saturate(.5 - d);\n"
	" float2 u = (p.xy - box.xy) / (box.zw - box.xy);\n"
	" float3 g = a.SampleLevel(s, min(q / 4, used.xy) * from.zw, 0).rgb; float l = dot(g, 1 / 3.0); g = l + (g - l) * 1.35; g = min(g, .6667 + .25 * (g - .6667));\n"
	" g = lerp(g, float3(15, 20, 27) / 255, .64 + .06 * u.y) + saturate(1 - u.y * 3.2) * float3(20, 22, 24) / 255 * (.5 + .5 * cos((u.x - .3) * 2.6));\n"
	/* the edge: light from above, one pixel of the interface wide */
	" float2 n = float2(far(p.xy + float2(1, 0)) - far(p.xy - float2(1, 0)), far(p.xy + float2(0, 1)) - far(p.xy - float2(0, 1))); float up = -(n.y + .35 * n.x) / (length(n) + 1e-3);\n"
	" float e = saturate(.5 + d + z) * (.46 * saturate(up) + .13 * saturate(-up) + .24 * (1 - abs(clamp(up, -1, 1)))); g = lerp(g, float3(232, 240, 250) / 255, e);\n"
	" return float4(saturate(g) * in_, in_); }\n"
	"float4 SHADOW(float4 p : SV_Position) : SV_Target { return float4(0, 0, 0, .42 * (1 - smoothstep(-13 * how.z, 13 * how.z, far(p.xy - float2(0, 3 * how.z))))); }\n";
#endif
#ifndef GLASS_WRITE
#include "glass_code.h"
static int glass_no(const char *why) { return glass.failed = 1, glass.why = why, 0; }
static void glass_drop(int i)
{
	for (int k = 0; k < 3; k++) { G_REL(glass.on[i].r[k]); G_REL(glass.on[i].s[k]); G_REL(glass.on[i].t[k]); }
	glass.on[i].w = 0;
}
static void glass_close(void) /* another device, or not wanted any more */
{
	for (int i = 0; i < PANES; i++) glass_drop(i);
	G_REL(glass.vs); G_REL(glass.small); G_REL(glass.blur); G_REL(glass.shadow); G_REL(glass.pane); G_REL(glass.lin); G_REL(glass.rs); G_REL(glass.bs); G_REL(glass.over); G_REL(glass.ds); G_REL(glass.cb);
	glass.dev = 0, glass.failed = 0;
}
static int glass_open(ID3D11Device *dev)
{
	if (glass.dev == dev) return !glass.failed;
	glass_close(), glass.dev = dev;
#define CODE(n) dev, g_##n, sizeof g_##n, 0
	if (FAILED(dev->lpVtbl->CreateVertexShader(CODE(VS), &glass.vs)) || FAILED(dev->lpVtbl->CreatePixelShader(CODE(SMALL), &glass.small)) || FAILED(dev->lpVtbl->CreatePixelShader(CODE(BLUR), &glass.blur)) ||
	    FAILED(dev->lpVtbl->CreatePixelShader(CODE(SHADOW), &glass.shadow)) || FAILED(dev->lpVtbl->CreatePixelShader(CODE(PANE), &glass.pane))) return glass_no("its shaders");
	D3D11_SAMPLER_DESC s = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
	D3D11_RASTERIZER_DESC r = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
	D3D11_DEPTH_STENCIL_DESC d = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_ALWAYS};
	D3D11_BLEND_DESC b = {0};
	D3D11_BUFFER_DESC u = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
	d.FrontFace.StencilFailOp = d.FrontFace.StencilDepthFailOp = d.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP, d.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS, d.BackFace = d.FrontFace;
	for (int i = 0; i < 8; i++) b.RenderTarget[i] = (D3D11_RENDER_TARGET_BLEND_DESC){FALSE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 15};
	D3D11_BLEND_DESC o = b;
	for (int i = 0; i < 8; i++) o.RenderTarget[i].BlendEnable = TRUE, o.RenderTarget[i].DestBlend = o.RenderTarget[i].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
	if (FAILED(ID3D11Device_CreateSamplerState(dev, &s, &glass.lin)) || FAILED(ID3D11Device_CreateRasterizerState(dev, &r, &glass.rs)) || FAILED(ID3D11Device_CreateDepthStencilState(dev, &d, &glass.ds)) ||
	    FAILED(ID3D11Device_CreateBlendState(dev, &b, &glass.bs)) || FAILED(ID3D11Device_CreateBlendState(dev, &o, &glass.over)) || FAILED(ID3D11Device_CreateBuffer(dev, &u, 0, &glass.cb))) return glass_no("its states");
	return 1;
}
static int glass_room(int i, UINT w, UINT h, DXGI_FORMAT f) /* textures in steps of 128, so a selection that grows does not make new ones each time */
{
	w = (w + 127) & ~127u, h = (h + 127) & ~127u;
	if (glass.on[i].w == w && glass.on[i].h == h && glass.on[i].f == f) return 1;
	glass_drop(i);
	for (int k = 0; k < 3; k++) {
		D3D11_TEXTURE2D_DESC t = {.Width = k ? w / 4 : w, .Height = k ? h / 4 : h, .MipLevels = 1, .ArraySize = 1, .Format = f, .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | (k ? D3D11_BIND_RENDER_TARGET : 0)};
		if (FAILED(ID3D11Device_CreateTexture2D(glass.dev, &t, 0, &glass.on[i].t[k])) || FAILED(ID3D11Device_CreateShaderResourceView(glass.dev, (ID3D11Resource *)glass.on[i].t[k], 0, &glass.on[i].s[k])) ||
		    (k && FAILED(ID3D11Device_CreateRenderTargetView(glass.dev, (ID3D11Resource *)glass.on[i].t[k], 0, &glass.on[i].r[k])))) return glass_drop(i), glass_no("its textures");
	}
	return glass.on[i].w = w, glass.on[i].h = h, glass.on[i].f = f, 1;
}
static void glass_draw(ID3D11DeviceContext *cx, ID3D11RenderTargetView *to, ID3D11PixelShader *ps, ID3D11ShaderResourceView *a, float x, float y, float w, float h, const float c[16])
{
	ID3D11ShaderResourceView *none = 0;
	D3D11_VIEWPORT v = {x, y, w, h, 0, 1};
	ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)glass.cb, 0, 0, c, 0, 0);
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, &none), ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &to, 0), ID3D11DeviceContext_PSSetShaderResources(cx, 0, 1, &a);
	ID3D11DeviceContext_RSSetViewports(cx, 1, &v), ID3D11DeviceContext_PSSetShader(cx, ps, 0, 0), ID3D11DeviceContext_Draw(cx, 3, 0);
}
/* everything the passes change, taken before and given back after */
typedef struct {
	ID3D11RenderTargetView *rt[8]; ID3D11DepthStencilView *dv; ID3D11RasterizerState *rs; ID3D11BlendState *bs; ID3D11DepthStencilState *ds; ID3D11VertexShader *vs; ID3D11PixelShader *ps; ID3D11GeometryShader *gs;
	ID3D11HullShader *hs; ID3D11DomainShader *hd; ID3D11InputLayout *il; ID3D11ShaderResourceView *sr[2]; ID3D11SamplerState *sm; ID3D11Buffer *cb; D3D11_PRIMITIVE_TOPOLOGY top; D3D11_VIEWPORT vp[16]; UINT nv, ref, mask; float f[4];
} Kept;
static void glass_keep(ID3D11DeviceContext *cx, Kept *k)
{
	memset(k, 0, sizeof *k), k->nv = 16;
	ID3D11DeviceContext_OMGetRenderTargets(cx, 8, k->rt, &k->dv), ID3D11DeviceContext_RSGetState(cx, &k->rs), ID3D11DeviceContext_RSGetViewports(cx, &k->nv, k->vp);
	ID3D11DeviceContext_OMGetBlendState(cx, &k->bs, k->f, &k->mask), ID3D11DeviceContext_OMGetDepthStencilState(cx, &k->ds, &k->ref);
	ID3D11DeviceContext_VSGetShader(cx, &k->vs, 0, 0), ID3D11DeviceContext_PSGetShader(cx, &k->ps, 0, 0), ID3D11DeviceContext_GSGetShader(cx, &k->gs, 0, 0);
	ID3D11DeviceContext_HSGetShader(cx, &k->hs, 0, 0), ID3D11DeviceContext_DSGetShader(cx, &k->hd, 0, 0);
	ID3D11DeviceContext_IAGetInputLayout(cx, &k->il), ID3D11DeviceContext_IAGetPrimitiveTopology(cx, &k->top);
	ID3D11DeviceContext_PSGetShaderResources(cx, 0, 2, k->sr), ID3D11DeviceContext_PSGetSamplers(cx, 0, 1, &k->sm), ID3D11DeviceContext_PSGetConstantBuffers(cx, 12, 1, &k->cb);
}
static void glass_give_back(ID3D11DeviceContext *cx, Kept *k)
{
	ID3D11ShaderResourceView *none[2] = {0, 0};
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 2, none);
	ID3D11DeviceContext_OMSetRenderTargets(cx, 8, k->rt, k->dv), ID3D11DeviceContext_RSSetState(cx, k->rs), ID3D11DeviceContext_RSSetViewports(cx, k->nv, k->vp);
	ID3D11DeviceContext_OMSetBlendState(cx, k->bs, k->f, k->mask), ID3D11DeviceContext_OMSetDepthStencilState(cx, k->ds, k->ref);
	ID3D11DeviceContext_VSSetShader(cx, k->vs, 0, 0), ID3D11DeviceContext_PSSetShader(cx, k->ps, 0, 0), ID3D11DeviceContext_GSSetShader(cx, k->gs, 0, 0);
	ID3D11DeviceContext_HSSetShader(cx, k->hs, 0, 0), ID3D11DeviceContext_DSSetShader(cx, k->hd, 0, 0);
	ID3D11DeviceContext_IASetInputLayout(cx, k->il), ID3D11DeviceContext_IASetPrimitiveTopology(cx, k->top);
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 2, k->sr), ID3D11DeviceContext_PSSetSamplers(cx, 0, 1, &k->sm), ID3D11DeviceContext_PSSetConstantBuffers(cx, 12, 1, &k->cb);
	for (int i = 0; i < 8; i++) G_REL(k->rt[i]);
	G_REL(k->dv); G_REL(k->rs); G_REL(k->bs); G_REL(k->ds); G_REL(k->vs); G_REL(k->ps); G_REL(k->gs); G_REL(k->hs); G_REL(k->hd); G_REL(k->il); G_REL(k->sr[0]); G_REL(k->sr[1]); G_REL(k->sm); G_REL(k->cb);
}
static float glass_low(float a, float b) { return a < b ? a : b; }
/* n panes in the picture `to`, size = how large the interface is drawn (1 at 1080 rows). 1 = drawn */
static int glass_panes(ID3D11Device *dev, ID3D11DeviceContext *cx, ID3D11RenderTargetView *to, const Pane *p, int n, float size)
{
	struct { UINT x, y, w, h; } c[PANES];
	D3D11_TEXTURE2D_DESC d;
	D3D11_RENDER_TARGET_VIEW_DESC v;
	ID3D11Resource *res = 0;
	Kept k;
	if (!dev || !cx || !to || n < 1 || n > PANES || !glass_open(dev)) return 0;
	ID3D11RenderTargetView_GetResource(to, &res), ID3D11RenderTargetView_GetDesc(to, &v);
	if (!res) return glass_no("no picture");
	ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &d);
	int ok = v.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D && d.SampleDesc.Count == 1 && v.Format == d.Format && (d.Format == DXGI_FORMAT_R8G8B8A8_UNORM || d.Format == DXGI_FORMAT_B8G8R8A8_UNORM || d.Format == DXGI_FORMAT_B8G8R8X8_UNORM || d.Format == DXGI_FORMAT_R10G10B10A2_UNORM);
	if (!ok) glass_no("a picture of another kind");
	const float reach = 34 * size; /* how far blur and shadow reach */
	for (int i = 0; ok && i < n; i++) {
		float l = p[i].l - reach, t = p[i].t - reach, r = glass_low(p[i].r + reach, (float)d.Width), b = glass_low(p[i].b + reach, (float)d.Height);
		if (l < 0) l = 0;
		if (t < 0) t = 0;
		if (r - l < 8 || b - t < 8 || p[i].r - p[i].l < 2 || p[i].b - p[i].t < 2) { c[i].w = 0; continue; }
		c[i].x = (UINT)l, c[i].y = (UINT)t, c[i].w = (UINT)r - c[i].x, c[i].h = (UINT)b - c[i].y, ok = glass_room(i, c[i].w, c[i].h, d.Format);
	}
	if (!ok) { G_REL(res); return 0; }
	glass_keep(cx, &k);
	static const float one[4] = {1, 1, 1, 1};
	ID3D11DeviceContext_RSSetState(cx, glass.rs), ID3D11DeviceContext_OMSetBlendState(cx, glass.bs, one, 0xFFFFFFFF), ID3D11DeviceContext_OMSetDepthStencilState(cx, glass.ds, 0);
	ID3D11DeviceContext_IASetInputLayout(cx, 0), ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11DeviceContext_VSSetShader(cx, glass.vs, 0, 0), ID3D11DeviceContext_GSSetShader(cx, 0, 0, 0), ID3D11DeviceContext_HSSetShader(cx, 0, 0, 0), ID3D11DeviceContext_DSSetShader(cx, 0, 0, 0);
	ID3D11DeviceContext_PSSetSamplers(cx, 0, 1, &glass.lin), ID3D11DeviceContext_PSSetConstantBuffers(cx, 12, 1, &glass.cb);
	/* all of the land first: a pane beside another one never shows that one blurred */
	for (int i = 0; i < n; i++) if (c[i].w) {
		D3D11_BOX b = {c[i].x, c[i].y, 0, c[i].x + c[i].w, c[i].y + c[i].h, 1};
		ID3D11DeviceContext_CopySubresourceRegion(cx, (ID3D11Resource *)glass.on[i].t[0], 0, 0, 0, 0, res, 0, &b);
	}
	for (int i = 0; i < n; i++) if (c[i].w) {
		float w = (float)c[i].w, h = (float)c[i].h, W = (float)glass.on[i].w, H = (float)glass.on[i].h, qw = (float)((c[i].w + 3) / 4), qh = (float)((c[i].h + 3) / 4), step = 9 * size / 4 / 2;
		float k0[16] = {0, 0, 1 / W, 1 / H, w - .5f, h - .5f}, k1[16] = {0, 0, 4 / W, 4 / H, w / 4 - .5f, h / 4 - .5f, step, 0}, k2[16] = {0, 0, 4 / W, 4 / H, w / 4 - .5f, h / 4 - .5f, 0, step};
		glass_draw(cx, glass.on[i].r[1], glass.small, glass.on[i].s[0], 0, 0, qw, qh, k0);
		glass_draw(cx, glass.on[i].r[2], glass.blur, glass.on[i].s[1], 0, 0, qw, qh, k1);
		glass_draw(cx, glass.on[i].r[1], glass.blur, glass.on[i].s[2], 0, 0, qw, qh, k2);
	}
	/* on the picture: every shadow first, then every pane, so none of them darkens another one */
	ID3D11DeviceContext_OMSetBlendState(cx, glass.over, one, 0xFFFFFFFF);
	for (int go = 0; go < 2; go++) for (int i = 0; i < n; i++) if (c[i].w) {
		float W = (float)glass.on[i].w, H = (float)glass.on[i].h, w = (float)c[i].w, h = (float)c[i].h, x = (float)c[i].x, y = (float)c[i].y;
		float k3[16] = {x, y, 4 / W, 4 / H, w / 4 - .5f, h / 4 - .5f, 0, 0, p[i].l, p[i].t, p[i].r, p[i].b, p[i].round, (float)p[i].kind, size, 0};
		if (go) { /* no more than the pane itself */
			float r = glass_low(x + w, p[i].r + 2), b = glass_low(y + h, p[i].b + 2);
			if (x < p[i].l - 2) x = (float)(int)(p[i].l - 2);
			if (y < p[i].t - 2) y = (float)(int)(p[i].t - 2);
			w = (float)(int)(r - x), h = (float)(int)(b - y);
		}
		glass_draw(cx, to, go ? glass.pane : glass.shadow, glass.on[i].s[1], x, y, w, h, k3);
	}
	glass_give_back(cx, &k);
	G_REL(res);
	return glass.draws++, 1;
}
#endif
