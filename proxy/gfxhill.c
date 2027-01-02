/* ------------------------------------------------------------------ the mountains of the landscape ([display] Graphics=3)
 * Included by gfxland.c. The game has sixteen forms of mountains, never turned, seen from one direction only: IRoN has a finished picture of each
 * (tools/gfx/land/hills.c: rock, ledges, boulders at the foot; its light, how high every point of it is), coloured here as the landscape wants it.
 * Only what is seen changes: where a mountain is and where one can walk stays the game's, and so do its fog, its bushes and what it draws later.
 *
 *   land_hills_draw   in place of TerrainOut::render_mountains(0) 0x8551F0 in Scene::render: the colours into the game's picture, and into L.rock where
 *                     they are and where they throw a shadow. TerrainOut::render_weathering(4, 4) 0x852F70, the snow the game lays on its own
 *                     mountains, is left out then.
 *   land_hills_depth  before the units: how near the rock is, so that units and trees behind it are hidden by it
 *
 * The land under a mountain is not flat. The picture is laid over the game's own surface in squares of 160 units, each corner moved up as far as the land
 * is there: base = the land's height (which has the mountain in it) less the form's. */

static const float hill_right[3] = {.70710678f, -.70710678f, 0}, hill_up[3] = {-.35355339f, -.35355339f, .8660254f}, hill_near[3] = {.61237244f, .61237244f, .5f};

static unsigned char *hill_data(void)
{
	unsigned char *m = *(unsigned char **)LX(0x00c061cc);
	return m ? m + 4 + LI(LP(m, 4), 8) : NULL;
}
/* the game's forms are the sixteen the pictures were made for? */
static int hill_forms(const unsigned char *d)
{
	int n = LI(d, 0x50);
	unsigned char **r = (unsigned char **)LP(d, 0x5c);
	if (n < LAND_FORMS || !r)
		return 0;
	for (int k = 0; k < LAND_FORMS; k++) {
		const unsigned char *q = r[k] ? r[k] + 4 + LI(LP(r[k], 4), 0xc) : NULL;
		const struct land_hill *w = &land_hill[k];
		int c = q ? LI(q, 0x108) : 0;
		const float *p = q ? (const float *)LP(q, 0x114) : NULL;
		float lo[2] = {1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}, sum = 0;
		if (!p || c != w->points || c > 8192)
			return 0;
		for (int i = 0; i < c; i++, p += 3) {
			sum += p[2];
			for (int a = 0; a < 3; a++)
				hi[a] = p[a] > hi[a] ? p[a] : hi[a];
			for (int a = 0; a < 2; a++)
				lo[a] = p[a] < lo[a] ? p[a] : lo[a];
		}
		for (int a = 0; a < 3; a++)
			if (hi[a] - w->hi[a] > 2 || w->hi[a] - hi[a] > 2)
				return 0;
		if (sum > w->sum * 1.0005f + 1 || sum < w->sum * .9995f - 1)
			return 0;
		int nx = (int)((hi[0] - lo[0]) / 192 + .5f) + 3, ny = (int)((hi[1] - lo[1]) / 192 + .5f) + 3;
		if (nx > 80 || ny > 80)
			return 0;
		if (hill_form[k].h)
			HeapFree(GetProcessHeap(), 0, hill_form[k].h);
		hill_form[k].nx = nx, hill_form[k].ny = ny, hill_form[k].x0 = lo[0] - 192, hill_form[k].y0 = lo[1] - 192;
		hill_form[k].h = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)(nx * ny * 4));
		if (!hill_form[k].h)
			return 0;
		p = (const float *)LP(q, 0x114);
		for (int i = 0; i < c; i++, p += 3)
			hill_form[k].h[(int)((p[1] - hill_form[k].y0) / 192 + .5f) * nx + (int)((p[0] - hill_form[k].x0) / 192 + .5f)] = p[2];
	}
	return 1;
}
static float hill_grid(const float *h, int nx, int ny, float x, float y) /* between four points; at the edge the last ones */
{
	x = x < 0 ? 0 : x > (float)nx - 1.001f ? (float)nx - 1.001f : x, y = y < 0 ? 0 : y > (float)ny - 1.001f ? (float)ny - 1.001f : y;
	int i = (int)x, j = (int)y;
	const float *p = h + j * nx + i;
	x -= (float)i, y -= (float)j;
	return (p[0] * (1 - x) + p[1] * x) * (1 - y) + (p[nx] * (1 - x) + p[nx + 1] * x) * y;
}
static int hill_sum(int i) /* the land around this mountain: changed? */
{
	int k = HL.type[i], x0 = (int)(HL.at[i][0] + hill_form[k].x0) / 192 - 4, y0 = (int)(HL.at[i][1] + hill_form[k].y0) / 192 - 4, s = 0;
	for (int y = y0 < 0 ? 0 : y0; y < y0 + hill_form[k].ny + 8 && y < land_hr; y++)
		for (int x = x0 < 0 ? 0 : x0; x < x0 + hill_form[k].nx + 8 && x < land_hc; x++)
			s = s * 31 + *(const int *)(land_hgt + y * land_hc + x);
	return s;
}
/* the game's own mountain is still there behind: where the land rises towards the back it looks out above the picture. How far, in the picture's column u; top: where the picture ends there */
static float hill_over(int i, float u, float *top)
{
	const struct land_hill *w = &land_hill[HL.type[i]];
	float own = -1e9f, base = 0, all = -1e9f;
	int k = HL.type[i];
	for (float v = w->v0; v > w->v0 - (float)w->ny * w->px * HILL_CELL; v -= 32) {
		float x = hill_right[0] * u - 1.41421356f * v, y = hill_right[1] * u - 1.41421356f * v;
		float f = hill_grid(hill_form[k].h, hill_form[k].nx, hill_form[k].ny, (x - hill_form[k].x0) / 192, (y - hill_form[k].y0) / 192);
		if (f < 30)
			continue;
		float z = hill_grid(land_hgt, land_hc, land_hr, (HL.at[i][0] + x) / 192, (HL.at[i][1] + y) / 192);
		if (v + hill_up[2] * f > own)
			own = v + hill_up[2] * f, base = z - f;
		if (v + hill_up[2] * z > all)
			all = v + hill_up[2] * z;
	}
	*top = own;
	return own > -1e8f ? (all - own) / hill_up[2] - base : 0;
}
static void hill_points(int i, struct hill_v *o)
{
	static float t[65 * 65];
	int k = HL.type[i];
	const struct land_hill *w = &land_hill[k];
	const float *at = HL.at[i], sq = w->px * HILL_CELL;
	for (int a = 0; a <= w->nx; a++) {
		float ridge = 0, top, over = hill_over(i, w->u0 + (float)a * sq, &top);
		int since = 99; /* squares above the last one with a piece of the mountain in it */
		for (int b = w->ny; b >= 0; b--) { /* upwards */
			/* the point (u, v) of the picture: from high above down along the look until the game's form is met */
			float u = w->u0 + (float)a * sq, v = w->v0 - (float)b * sq, g[2], s;
			g[0] = hill_right[0] * u - 1.41421356f * v, g[1] = hill_right[1] * u - 1.41421356f * v; /* on flat land: up . g = v */
			for (s = 3000; s > 0; s -= 48)
				if (hill_grid(hill_form[k].h, hill_form[k].nx, hill_form[k].ny, (g[0] + hill_near[0] * s - hill_form[k].x0) / 192, (g[1] + hill_near[1] * s - hill_form[k].y0) / 192) >= s * .5f)
					break;
			s = s < 0 ? 0 : s;
			float x = g[0] + hill_near[0] * s, y = g[1] + hill_near[1] * s;
			float base = hill_grid(land_hgt, land_hc, land_hr, (at[0] + x) / 192, (at[1] + y) / 192) - hill_grid(hill_form[k].h, hill_form[k].nx, hill_form[k].ny, (x - hill_form[k].x0) / 192, (y - hill_form[k].y0) / 192);
			/* above a ridge the land far behind it is seen, but what the picture has there still belongs to the ridge */
			if (s > 0)
				ridge = base, since = 0;
			else if (++since < 6)
				base = ridge + (base - ridge) * (float)(since < 2 ? 0 : since - 2) * .25f;
			if (over > 0) {
				float k0 = top - 260 - 3 * over, m = (v - k0) / (top - 30 - k0);
				m = m < 0 ? 0 : m > 1 ? 1 : m, base += over * m * m * (3 - 2 * m);
			}
			t[b * 65 + a] = s;
			struct hill_v *e = o + b * (w->nx + 1) + a;
			e->at[0] = at[0] + g[0], e->at[1] = at[1] + g[1], e->at[2] = base;
			e->uv[0] = (float)(w->x + a * HILL_CELL), e->uv[1] = (float)(w->y + b * HILL_CELL);
		}
	}
	for (int b = 0; b <= w->ny; b++) /* the nearest of those around: on a ridge what is seen lies far in front of what is beside it */
		for (int a = 0; a <= w->nx; a++, o++) {
			float m = 0;
			for (int c = 0; c < 15; c++) {
				int p = a + c % 3 - 1, q = b + c / 3 - 1;
				if (p >= 0 && q >= 0 && p <= w->nx && q <= w->ny && t[q * 65 + p] > m)
					m = t[q * 65 + p];
			}
			o->t = m;
		}
}
/* square c of the picture, 64 in a row, has something in it */
static int hill_square(int k, int c) { return (c & 63) < land_hill[k].nx && (c >> 6) < land_hill[k].ny && (land_hill[k].cell[c >> 3] >> (c & 7) & 1); }
/* No mountains of IRoN's: what the last map had is forgotten. Without this a map with no mountains at all showed those of the match before, and nobody
 * could mine them or was stopped by them (the user on Scarcity after a desert map, 2026-12-25). */
static int hill_none(void)
{
	if (HL.n)
		logline("GFX landscape: no mountains here (the last map had %d)", HL.n);
	HL.of = NULL, HL.n = HL.ok = HL.shown = HL.not_ours = 0, land_cb.hill[0] = 0;
	return 0;
}
/* another match: whatever is known about its mountains is asked for again (land_match) */
static void hill_forget(void) { HL.of = NULL, HL.ok = HL.not_ours = 0; }
/* The one rule: a mountain is drawn only where the game has one right now. Asked again before every picture. */
static int hill_true(void)
{
	const unsigned char *d = hill_data();
	if (!HL.ok || !d || HL.of != d || HL.n < 1 || LI(d, 0xc0) != HL.n || !LP(d, 0xcc) || !LP(d, 0xb0))
		return 0;
	const int *ty = (const int *)LP(d, 0xcc);
	const float *at = (const float *)LP(d, 0xb0);
	for (int i = 0; i < HL.n; i++)
		if (HL.type[i] != ty[i] || HL.at[i][0] != at[3 * i] || HL.at[i][1] != at[3 * i + 1])
			return 0;
	return 1;
}
/* when a map is new, or the land has changed under a mountain */
static int land_hills(ID3D11DeviceContext *cx, int land_new)
{
	const unsigned char *d = hill_data();
	if (!d || !L.tex[LX_HILL0])
		return hill_none();
	int n = LI(d, 0xc0), other = 0;
	const int *ty = (const int *)LP(d, 0xcc);
	const float *at = (const float *)LP(d, 0xb0);
	if (n < 1 || n > LAND_HILLS || !ty || !at)
		return hill_none();
	if (HL.of == d && HL.n == n && HL.not_ours)
		return 0; /* looked at once is enough */
	if (HL.of != d || HL.n != n || !L.hill_vb)
		other = 1;
	for (int i = 0; i < n && !other; i++)
		other = HL.type[i] != ty[i] || HL.at[i][0] != at[3 * i] || HL.at[i][1] != at[3 * i + 1];
	if (!other && !land_new)
		return HL.ok;
	if (other) {
		double t0 = land_now();
		int nv = 0, ni = 0;
		HL.of = d, HL.n = n, HL.ok = 0, HL.not_ours = 1;
		GFX_REL(L.hill_vb); GFX_REL(L.hill_ib);
		if (!hill_forms(d)) {
			logline("GFX landscape: the game's mountains are not those IRoN has pictures of: they stay as they are");
			return 0;
		}
		for (int i = 0; i < n; i++) {
			if (ty[i] < 0 || ty[i] >= LAND_FORMS)
				return 0;
			HL.type[i] = ty[i], HL.at[i][0] = at[3 * i], HL.at[i][1] = at[3 * i + 1], HL.at[i][2] = 0, HL.first[i] = nv;
			nv += (land_hill[ty[i]].nx + 1) * (land_hill[ty[i]].ny + 1);
		}
		HL.not_ours = 0;
		for (int k = 0; k < LAND_FORMS; k++)
			for (int c = 0; c < 4096; c++)
				ni += hill_square(k, c) ? 6 : 0;
		unsigned short *x = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)(ni * 2 + 2)), *e = x;
		struct hill_v *v = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)nv * sizeof *v);
		if (x && v) {
			for (int k = 0; k < LAND_FORMS; k++) {
				int wide = land_hill[k].nx + 1;
				HL.idx[k] = (int)(e - x);
				for (int c = 0; c < 4096; c++)
					if (hill_square(k, c)) {
						int a = (c >> 6) * wide + (c & 63);
						e[0] = (unsigned short)a, e[1] = e[4] = (unsigned short)(a + 1), e[2] = e[3] = (unsigned short)(a + wide), e[5] = (unsigned short)(a + wide + 1), e += 6;
					}
				HL.n_idx[k] = (int)(e - x) - HL.idx[k];
			}
			for (int i = 0; i < n; i++)
				hill_points(i, v + HL.first[i]), HL.sum[i] = hill_sum(i);
			L.hill_ib = land_buf((UINT)ni * 2, D3D11_BIND_INDEX_BUFFER, 0, x), L.hill_vb = land_buf((UINT)nv * sizeof *v, D3D11_BIND_VERTEX_BUFFER, 0, v);
			HL.ok = L.hill_ib && L.hill_vb;
			HL.not_ours = !HL.ok; /* not tried again with every picture */
		}
		if (x)
			HeapFree(GetProcessHeap(), 0, x);
		if (v)
			HeapFree(GetProcessHeap(), 0, v);
		logline("GFX landscape: %d mountains%s, %d ms", n, HL.ok ? "" : ": no memory, the game's own", (int)(land_now() - t0));
		return HL.ok;
	}
	for (int i = 0; i < n && HL.ok; i++) { /* only those whose land has changed */
		static struct hill_v v[65 * 65];
		int s = hill_sum(i), k = HL.type[i];
		if (s == HL.sum[i])
			continue;
		HL.sum[i] = s, hill_points(i, v);
		D3D11_BOX b = {(UINT)HL.first[i] * sizeof *v, 0, 0, 0, 1, 1};
		b.right = b.left + (UINT)((land_hill[k].nx + 1) * (land_hill[k].ny + 1)) * sizeof *v;
		ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)L.hill_vb, 0, &b, v, 0, 0);
	}
	return HL.ok;
}
/* those in the picture, the farthest first */
static int hill_seen(void)
{
	float far_[LAND_HILLS];
	HL.shown = 0;
	for (int i = 0; i < HL.n; i++) {
		const struct land_hill *w = &land_hill[HL.type[i]];
		float sq = w->px * HILL_CELL, x = land_dot(land_cb.v0, HL.at[i]) + land_cb.v0[3], y = land_dot(land_cb.v1, HL.at[i]) + land_cb.v1[3], z = land_dot(land_cb.v2, HL.at[i]);
		float hx = land_cb.pc[0] / land_cb.pr[0], hy = land_cb.pc[0] / land_cb.pr[1];
		if (x + w->u0 > hx || x + w->u0 + (float)w->nx * sq < -hx || y + w->v0 - (float)w->ny * sq > hy || y + w->v0 + 900 < -hy) /* 900: the land is higher there */
			continue;
		int k = HL.shown++;
		for (; k > 0 && far_[HL.order[k - 1]] < z; k--)
			HL.order[k] = HL.order[k - 1];
		HL.order[k] = i, far_[i] = z;
	}
	return HL.shown;
}
static void hill_draw(ID3D11DeviceContext *cx, int ps)
{
	UINT st = sizeof(struct hill_v), of = 0;
	ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 1, &L.hill_vb, &st, &of);
	ID3D11DeviceContext_IASetIndexBuffer(cx, L.hill_ib, DXGI_FORMAT_R16_UINT, 0);
	ID3D11DeviceContext_IASetInputLayout(cx, L.lay_hill);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11DeviceContext_RSSetState(cx, L.r_none);
	ID3D11DeviceContext_PSSetShaderResources(cx, 4, 3, &L.tex[LX_HILL0]), ID3D11DeviceContext_VSSetShaderResources(cx, 4, 1, &L.tex[LX_HILL0]);
	ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VHILL], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[ps - LS_PTREE], NULL, 0);
	for (int i = 0; i < HL.shown; i++) {
		int k = HL.order[i];
		ID3D11DeviceContext_DrawIndexed(cx, (UINT)HL.n_idx[HL.type[k]], (UINT)HL.idx[HL.type[k]], HL.first[k]);
	}
}
static int land_hill_draw = 1;
int land_skip;
void __cdecl land_hills_draw(const DWORD *arg) /* arg: the caller's return address, then the argument */
{
	unsigned char *sys = land_sys();
	land_skip = 0;
	if (arg[0] != (DWORD)LX(0x008b3848) || arg[1] || gfx_level != GFX_LAND || !sys || !land_hill_draw)
		return;
	land_begun = 0; /* a new picture, even if the last one ended early */
	if (!land_begin(sys))
		return;
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	ID3D11RenderTargetView *two[2] = {*(ID3D11RenderTargetView **)(sys + 0xd50 + 0x4e4), L.rock_rt};
	ID3D11DepthStencilView *ds = *(ID3D11DepthStencilView **)(sys + 0xd50 + 0x4c0);
	land_cb.hill[0] = 0;
	if (hill_true()) {
		land_skip = land_hills_here = 1;
		if (hill_seen()) {
			static const float none[4];
			land_cb.hill[0] = 1;
			land_flush();
			land_save(cx);
#ifdef LAND_DEV
			static int said;
			if (LV.rt[0] != two[0] || LV.ds != ds) {
				if (!said++)
					logline("LAND the mountains' target is another one: %p %p, %p %p", LV.rt[0], two[0], LV.ds, ds);
			}
#endif
			ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)L.cb, 0, NULL, &land_cb, 0, 0);
			land_unbind(cx);
			ID3D11DeviceContext_ClearRenderTargetView(cx, L.rock_rt, none);
			ID3D11DeviceContext_OMSetRenderTargets(cx, 2, two, ds);
			land_bind(cx, sys, 0, NULL);
			land_view(cx, land_cb.pc[1], land_cb.pc[2]);
			ID3D11DeviceContext_OMSetBlendState(cx, L.b_hill, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_look, 0);
			hill_draw(cx, LS_PHILL);
			land_back(cx);
		}
	}
	land_mark(cx, LT_HILL);
}
void __cdecl land_snowcaps(const DWORD *arg)
{
	land_skip = land_hills_here && arg[0] == (DWORD)LX(0x008b3858) && arg[1] == 4 && arg[2] == 4;
}
