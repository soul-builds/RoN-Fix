/* The new buildings' damage as a program of its own (tools/gfx/buildings/test_damage.py builds and runs it): the cases of gfxbuild_cases.h, and pictures
 * drawn by gfxbuild.c itself with the finished shaders on Windows' software renderer (WARP). No game, no part of the core.
 *
 *   alone.exe                                                     the cases
 *   alone.exe PACK.irb WIDTH HEIGHT GROUND.rgb OUT.rgb ITEM ...   a picture. ITEM: name:x:y:scale:level:ms
 *                                                                 level 0 to 6 as the game counts; f40: falling, 40 steps deep; r5000: rubble, 5000 ms after the fall */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
static unsigned char *exe_base, *gfx_d3d;
static int exe_ok, gfx_level, gp_paced, fails, count;
#define GFX_LAND 3
#define GFX_SYS 0x100fb3a0u
#define GFX_D3(x) (gfx_d3d + ((DWORD)(x) - 0x10000000u))
#include "../looks.h"
#include "gfxbuild_alone.h"
static void check(int ok, const char *what) { count++, fails += !ok, printf("%s %s\n", ok ? "ok  " : "FAIL", what); }
#include "gfxbuild_cases.h"

static int al_drew_own;
static int __attribute__((thiscall)) al_own(void *m, void *rd) { (void)m, (void)rd; return al_drew_own++, 0; }
static unsigned char *al_file(const char *name, UINT size)
{
	FILE *f = fopen(name, "rb");
	unsigned char *b = malloc(size);
	if (!f || fread(b, 1, size, f) != size)
		printf("cannot read %s\n", name), exit(2);
	fclose(f);
	return b;
}
static float al_pow(float x, float y) { return (float)__builtin_powf(x, y); }
static int al_picture(int n, char **a)
{
	ID3D11Device *dev = NULL;
	ID3D11DeviceContext *cx = NULL;
	ID3D11Texture2D *t = NULL, *r = NULL;
	ID3D11RenderTargetView *rt = NULL;
	UINT w = (UINT)atoi(a[2]), h = (UINT)atoi(a[3]);
	static unsigned char sys[0x1400];
	D3D_FEATURE_LEVEL want = D3D_FEATURE_LEVEL_11_0;
	if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &want, 1, D3D11_SDK_VERSION, &dev, NULL, &cx)))
		return printf("no software renderer\n"), 2;
	unsigned char *ground = al_file(a[4], w * h * 3);
	float *p = malloc(w * h * 16);
	for (UINT i = 0; i < w * h; i++) { /* as the scene is before the game's tone mapper: what PSbuild does to a picture's colours */
		for (int c = 0; c < 3; c++)
			p[i * 4 + c] = al_pow((float)ground[i * 3 + c] / 255, 1.9f) * 5;
		p[i * 4 + 3] = 1;
	}
	D3D11_TEXTURE2D_DESC d = {w, h, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
	D3D11_SUBRESOURCE_DATA s = {p, w * 16, 0};
	ID3D11Device_CreateTexture2D(dev, &d, &s, &t);
	ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)t, NULL, &rt);
	d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ID3D11Device_CreateTexture2D(dev, &d, NULL, &r);
	L.dev = dev, L.cb = land_buf(sizeof land_cb, D3D11_BIND_CONSTANT_BUFFER, 0, NULL);
	if (!t || !rt || !r || !L.cb || !land_states() || !land_shaders(land_cs_len, land_cs))
		return printf("Direct3D objects failed\n"), 2;
	*(ID3D11DeviceContext **)(sys + 0x47c) = cx, *(ID3D11Device **)(sys + 0x478) = dev, *(unsigned char **)GFX_D3(GFX_SYS) = sys;
	D3D11_VIEWPORT vp = {0, 0, (float)w, (float)h, 0, 1};
	ID3D11DeviceContext_RSSetViewports(cx, 1, &vp), ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, NULL);
	/* a view for the rubble: world x to the right, y up, two steps of the picture per world unit at scale 1 */
	land_cb.v0[0] = land_cb.v1[1] = land_cb.v2[2] = 1, land_cb.pr[0] = 2.f / (float)w, land_cb.pr[1] = 2.f / (float)h, land_cb.pr[2] = -1e-5f, land_cb.pr[3] = .5f;
	land_cb.pc[0] = 1, land_cb.pc[1] = (float)w, land_cb.pc[2] = (float)h, land_px = 1;
	ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)L.cb, 0, NULL, &land_cb, 0, 0);
	L.ok = 1, gfx_level = GFX_LAND, build_want = 1, exe_ok = 1, BU.hooked = 1, build_exec_orig = (void *)al_own;
	lstrcpynA(build_file, a[1], MAX_PATH);
	if (!build_open())
		return printf("the pack was refused\n"), 2;
	for (int i = 6; i < n; i++) {
		char *q = strtok(a[i], ":"), *f[5];
		for (int k = 0; k < 5; k++)
			if (!(f[k] = strtok(NULL, ":")))
				return printf("an item is not complete\n"), 2;
		dt_building(q), DT.chad[8] = (unsigned char)(1 + i % 7), DT.obj[9] = DT.chad[8], *(unsigned char ***)(LX(0x00c0ab84) + 28 * DT.chad[8]) = DT.list;
		float x = (float)atof(f[0]), y = (float)atof(f[1]), k = (float)atof(f[2]);
		int ms = atoi(f[4]), hole = f[3][0] == 'f' ? atoi(f[3] + 1) : f[3][0] == 'r' ? 1000 : 0;
		LI(DT.bd, 0xc) = (int)x, LI(DT.bd, 0x10) = (int)(y + (float)hole * k), LF(DT.bd, 0x14) = k * 64, LF(DT.bd, 0x18) = 64, LF(DT.bd, 0x20) = (float)hole * k, *(unsigned *)(DT.bd + 0x1c) = 0xff000066u;
		LI(DT.pk, 0x10) = 150, LF(DT.chad, 0x2c) = x - (float)w / 2, LF(DT.chad, 0x30) = (float)h / 2 - y, LF(DT.chad, 0x34) = 0;
		LI(DT.game, 0x550) = 3 * ms / 200, LI(DT.game, 0x84c) = ms - LI(DT.game, 0x550) * 200 / 3;
		DT.rect[0] = DT.rect[2] = -99, DT.rect[1] = DT.rect[3] = 99, dt_health = hole ? 0 : atoi(f[3]);
		if (hole)
			*(short *)(DT.chad + 0xa) = -1;
		ID3D11DeviceContext_OMSetRenderTargets(cx, 0, NULL, NULL); /* until all its pictures are on the card */
		for (int wait = 0; wait < 60; wait++)
			land_seen_t = land_now(), BU.sent = 0, build_exec(DT.method, 0, DT.rd), Sleep(2);
		build_ruins(), BU.sent = 0, Sleep(20), build_ruins();
		ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, NULL);
		if (f[3][0] == 'r')
			LI(DT.game, 0x550) += atoi(f[3] + 1) * 3 / 200;
		if (hole)
			BU.sent = 0, build_ruins();
		if (f[3][0] != 'r') {
			int was = al_drew_own;
			land_seen_t = land_now(), build_exec(DT.method, 0, DT.rd);
			if (al_drew_own != was)
				return printf("%s: left to the game\n", q), 1;
		}
		build_forget();
	}
	D3D11_MAPPED_SUBRESOURCE m;
	ID3D11DeviceContext_CopyResource(cx, (ID3D11Resource *)r, (ID3D11Resource *)t);
	if (FAILED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)r, 0, D3D11_MAP_READ, 0, &m)))
		return 2;
	for (UINT j = 0; j < h; j++)
		for (UINT i = 0; i < w * 3; i++) {
			float v = al_pow(((float *)((char *)m.pData + j * m.RowPitch))[i / 3 * 4 + i % 3] / 5, 1 / 1.9f);
			ground[(j * w) * 3 + i] = (unsigned char)(v < 0 ? 0 : v > 1 ? 255 : (int)(v * 255 + .5f));
		}
	FILE *f = fopen(a[5], "wb");
	fwrite(ground, 1, w * h * 3, f), fclose(f);
	return 0;
}
int main(int n, char **a)
{
	exe_base = VirtualAlloc(0, 0xb00000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE), gfx_d3d = VirtualAlloc(0, 0x116000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (n > 6)
		return al_picture(n, a);
	build_damage_cases();
	printf("%d cases, %d failed\n", count, fails);
	return fails != 0;
}
