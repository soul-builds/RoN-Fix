/* ------------------------------------------------------------------ IRoN's own unit figures: [display] Units=1 (default 0)
 * Included by gfxfix.c after gfxland.c; needs the landscape (Graphics=3). This PC's picture only: it reads the game's state and writes
 * none of it. The game still loads its own models and animations; where a figure is one IRoN has a model for, the game's mesh is left
 * out and IRoN's is drawn, posed with the game's own skeleton at the game's own moment. Format and rules: reverse/unit-renderer.md.
 *
 *   GraphicPieces::draw_unit 0x8E7DA0   whose figure it is (chad + 8)
 *   RData::execute 0x919FE0             the mesh about to be drawn: gpiece at rd + 0x90, pose at rd + 0x48, place at rd + 0x50
 *   unit_frame / unit_draw              called by the landscape where the units begin and where they are all in the picture
 * A figure is taken only when its gpiece is of a listed kind AND its skeleton has every part IRoN's mesh is tied to. Anything else,
 * any missing file or failed step: the game draws as always. */

#include "gfxunit_shaders.h"

#define UNIT_MAX 1500   /* figures in one picture; more stay the game's */
#define UNIT_BONES 64   /* parts of a figure; the game's most is 53 (tools/units/survey.py) */
#define UNIT_KINDS 256  /* lines of the table */
#define UNIT_ROWS 65536 /* bones of all figures in one picture */
#define UNIT_ROW 48     /* bytes of one bone: three rows of four */
#define UNIT_BUDGET 6.0 /* ms of processor time a picture for them, over a minute: more and they are off for this run */
#define UNIT_SHADOW 2048 /* the figures' own shadow map */
#define UNIT_PIC 1024   /* the largest picture */

struct unit_mesh {
	int nv, ni, nb;
	int start[UNIT_BONES], num[UNIT_BONES];
	float inv[UNIT_BONES][12];
	float top; /* how high the figure stands, in the game's units */
	void *file; /* the whole .msh */
	ID3D11Buffer *vb, *ib;
	char path[MAX_PATH]; /* the file, to read and upload it once */
};
struct unit_inst { UINT bone, team; float foot[4]; }; /* foot: where it stands, and how wide its contact shade is */
struct unit_fig { struct unit_inst i; int kind; };
/* IRoN's own animation for one of the game's, known by that animation's number of key times and last one. IRA1 (tools/units/anim.py): whole
 * matrices. IRA2 (tools/units/motion/ira2.py): also known by its content (unit_anim_id), each part's turn and place in 14 bytes */
#define UNIT_CLIPS 40
#define UNIT_CLIP_ROOM (96 << 20) /* bytes of all clips together; the game is a 32 bit program */
struct unit_clip { int nb, frames, keys, last, loop; UINT id; const float *m; const short *s; };
/* one line of ronfix\units\units.txt (tools/units/pack.py): row of unitrules.xml, near mesh, far mesh, clips */
struct unit_kind {
	int kind, culture, age, female, crew, n_clips; /* kind: row of unitrules.xml */
	int rare, nation; /* one in so many of them, 0 = all; only this nation's, -1 = any (unit_lucky) */
	char name[48];
	struct unit_mesh mesh[2]; /* near, far */
	struct unit_clip clip[UNIT_CLIPS];
	ID3D11ShaderResourceView *skin[2], *relief[2], *mra[2];
	char tried[2];
};
static struct {
	int on, state, hooked; /* state: 0 card side not made yet, 1 ready, -1 given up */
	int collecting;
	struct unit_kind k[UNIT_KINDS];
	int n_kinds;
	ID3D11ShaderResourceView *plain, *none; /* for a figure without a picture; without relief or materials (alpha 0) */
	ID3D11DepthStencilView *shadow_to;
	ID3D11ShaderResourceView *shadow;
	ID3D11SamplerState *cmp;
	ID3D11VertexShader *vs_shadow, *vs_foot;
	ID3D11PixelShader *ps_foot;
	ID3D11InputLayout *lay_foot;
	ID3D11RasterizerState *rs_shadow;
	ID3D11BlendState *darken;
	ID3D11DepthStencilState *dss_foot;
	ID3D11SamplerState *smp;
	ID3D11VertexShader *vs;
	ID3D11PixelShader *ps;
	ID3D11InputLayout *lay;
	ID3D11Buffer *cb, *bones, *inst;
	ID3D11ShaderResourceView *bsrv;
	ID3D11RasterizerState *rs;
	ID3D11DepthStencilState *dss;
	int n_bones;
	struct unit_fig q[UNIT_MAX];
	int figures, who, unit;
	unsigned lot; /* the number the unit now drawn has drawn, 0: it is none on the map */
	double cpu, sum;
	int frames, logged;
	UINT seen_g[256]; /* gpiece, and the line of the table above it */
	signed char seen_ok[256];
	int n_seen, clips_logged;
	unsigned long long seen_clip[UNIT_KINDS];
	unsigned long long lost_clip[UNIT_KINDS];
	int clips_lost;
	DWORD clip_room;
} U;
static float unit_bone[UNIT_ROWS * 12];
static struct unit_inst unit_sorted[UNIT_MAX];

/* ---- the files: loose in ronfix\\units (with units.txt there: test copies), or all in one, ronfix\\units.iru (tools/units/one.py), as players get them.
   units.iru: "IRUN", UNIT_VERSION, number of files, size of the whole; for each file its name (63 small letters at most, 0-ended), place, size; then the files */
#define UNIT_MAGIC 0x4E555249u /* "IRUN" */
#define UNIT_VERSION 1
#define UNIT_NAMED 4096
struct unit_named { char name[64]; DWORD at, size; };
static char unit_dir[MAX_PATH], unit_file[MAX_PATH]; /* <game>\\ronfix\\units\\ and <game>\\ronfix\\units.iru */
static struct unit_named *unit_in;
static int unit_n_in;
static int unit_loose(void)
{
	char p[MAX_PATH + 16];
	lstrcpyA(p, unit_dir), lstrcatA(p, "units.txt");
	return unit_dir[0] && GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}
static int unit_get(HANDLE f, DWORD at, void *to, DWORD size)
{
	DWORD got = 0;
	return SetFilePointer(f, (LONG)at, NULL, FILE_BEGIN) == at && ReadFile(f, to, size, &got, NULL) && got == size;
}
/* the list of units.iru, read again at every opening: 0 = none, or not one of ours */
static int unit_list(void)
{
	DWORD h[4];
	if (unit_in)
		HeapFree(GetProcessHeap(), 0, unit_in);
	unit_in = NULL, unit_n_in = 0;
	HANDLE f = CreateFileA(unit_file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	DWORD size = GetFileSize(f, NULL);
	int ok = size > 16 && size < 0x7fffffff && unit_get(f, 0, h, 16) && h[0] == UNIT_MAGIC && h[1] == UNIT_VERSION && h[2] && h[2] <= UNIT_NAMED && h[3] == size &&
	         h[2] * sizeof *unit_in < size - 16;
	if (ok) {
		unit_in = HeapAlloc(GetProcessHeap(), 0, h[2] * sizeof *unit_in);
		ok = unit_in && unit_get(f, 16, unit_in, h[2] * sizeof *unit_in);
		for (DWORD i = 0; ok && i < h[2]; i++)
			ok = !unit_in[i].name[63] && unit_in[i].at >= 16 + h[2] * sizeof *unit_in && unit_in[i].at < size && unit_in[i].size <= size - unit_in[i].at;
	}
	CloseHandle(f);
	if (ok)
		unit_n_in = (int)h[2];
	else
		logline("GFX IRoN's units: %s is not one this IRoN can read", unit_file);
	return ok;
}
/* a file of the set, path as unit_path makes it: in memory of its own (HeapFree), NULL when it is not there or its size is out of bounds */
static unsigned char *unit_bytes(const char *path, DWORD least, DWORD most, DWORD *size)
{
	const char *name = path;
	DWORD at = 0;
	*size = 0;
	for (const char *q = path; *q; q++)
		if (*q == '\\')
			name = q + 1;
	int k = -1;
	for (int a = 0, z = unit_n_in; a < z && k < 0;) { /* they stand in the order of their names */
		int m = (a + z) / 2, i = 0;
		const unsigned char *x = (const unsigned char *)unit_in[m].name;
#define UNIT_SMALL(c) ((c) >= 'A' && (c) <= 'Z' ? (c) + 32 : (c))
		while (x[i] && x[i] == UNIT_SMALL((unsigned char)name[i]))
			i++;
		int way = UNIT_SMALL((unsigned char)name[i]) - x[i];
		if (!way)
			k = m;
		else if (way < 0)
			z = m;
		else
			a = m + 1;
	}
	if (unit_n_in && k < 0)
		return NULL;
	HANDLE f = CreateFileA(unit_n_in ? unit_file : path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return NULL;
	DWORD n = unit_n_in ? unit_in[k].size : GetFileSize(f, NULL);
	if (unit_n_in)
		at = unit_in[k].at;
	unsigned char *b = n >= least && n < most ? HeapAlloc(GetProcessHeap(), 0, n) : NULL;
	if (b && !unit_get(f, at, b, n))
		HeapFree(GetProcessHeap(), 0, b), b = NULL;
	CloseHandle(f);
	if (b)
		*size = n;
	return b;
}

/* RSC1 (tools/gfx/scene/msh.py) */
static int unit_read(struct unit_mesh *m, const char *path)
{
	DWORD size;
	unsigned char *b = unit_bytes(path, 16, 0x1000000, &size);
	int ok = b != NULL;
	if (ok) {
		const UINT *h = (const UINT *)b;
		ok = h[0] == 0x31435352u /* RSC1 */ && h[1] && h[1] < 200000 && h[2] && h[2] % 3 == 0 && h[2] < 600000 && h[3] && h[3] <= UNIT_BONES &&
		     size == 16 + h[3] * 56 + h[1] * 48 + h[2] * 4;
		if (ok) {
			m->nv = (int)h[1], m->ni = (int)h[2], m->nb = (int)h[3], m->file = b;
			for (int i = 0; i < m->nb; i++) {
				const unsigned char *r = b + 16 + i * 56;
				m->start[i] = *(const int *)r, m->num[i] = *(const int *)(r + 4);
				land_cpy(m->inv[i], r + 8, 48);
			}
			const unsigned char *v = b + 16 + m->nb * 56;
			const UINT *ix = (const UINT *)(v + m->nv * 48);
			for (int i = 0; ok && i < m->ni; i++)
				ok = ix[i] < (UINT)m->nv;
			m->top = 1;
			for (int i = 0; i < m->nv; i++) {
				float z = *(const float *)(v + i * 48 + 8);
				if (z > m->top && z < 1e5f)
					m->top = z;
			}
			for (int i = 0; ok && i < m->nv; i++)
				for (int k = 0; k < 4; k++)
					if (v[i * 48 + 36 + k] && v[i * 48 + 32 + k] >= m->nb)
						ok = 0;
		}
	}
	if (!ok && b)
		HeapFree(GetProcessHeap(), 0, b), m->file = NULL;
	return ok;
}

static int unit_read_clip(struct unit_clip *c, const char *path, int parts)
{
	DWORD size;
	unsigned char *b = unit_bytes(path, 28, 0x1000000, &size);
	int ok = b && U.clip_room + size <= UNIT_CLIP_ROOM;
	if (ok && *(const UINT *)b == 0x32415249u /* IRA2 */) {
		const UINT *h = (const UINT *)b;
		ok = h[1] == (UINT)parts && h[2] >= 2 && h[2] <= 4000 && h[3] >= 2 && h[4] && size == 28 + h[1] * h[2] * 14;
		if (ok)
			c->nb = (int)h[1], c->frames = (int)h[2], c->keys = (int)h[3], c->last = (int)h[4], c->loop = h[5] != 0, c->id = h[6], c->m = NULL, c->s = (const short *)(b + 28);
	} else if (ok) {
		const UINT *h = (const UINT *)b;
		ok = h[0] == 0x31415249u /* IRA1 */ && h[1] == (UINT)parts && h[2] >= 2 && h[2] <= 2000 && h[3] >= 2 && h[4] && size == 24 + h[1] * h[2] * 48;
		for (UINT i = 6; ok && i < size / 4; i++)
			ok = (((const UINT *)b)[i] & 0x7f800000u) != 0x7f800000u; /* a number */
		if (ok)
			c->nb = (int)h[1], c->frames = (int)h[2], c->keys = (int)h[3], c->last = (int)h[4], c->loop = h[5] != 0, c->id = 0, c->m = (const float *)(b + 24), c->s = NULL;
	}
	if (ok)
		U.clip_room += size;
	else if (b)
		HeapFree(GetProcessHeap(), 0, b);
	return ok;
}

/* a clip that several lines name is read once */
static int unit_clip_of(struct unit_clip *c, const char *path, int parts)
{
	static struct { UINT name; struct unit_clip c; } had[2048];
	static int n;
	UINT name = 2166136261u;
	for (const char *q = path; *q; q++)
		name = (name ^ (unsigned char)*q) * 16777619u;
	for (int i = 0; i < n; i++)
		if (had[i].name == name && had[i].c.nb == parts) {
			*c = had[i].c;
			return 1;
		}
	if (!unit_read_clip(c, path, parts))
		return 0;
	if (n < 2048)
		had[n].name = name, had[n++].c = *c;
	return 1;
}

static void unit_off(const char *why)
{
	U.state = -1, U.collecting = 0;
	logline("GFX IRoN's units %s: the game's own figures from now on", why);
}

/* a figure's picture: the mesh's name with .tga (reverse/unit-renderer.md), with mipmaps. NULL: none or not as agreed */
static ID3D11ShaderResourceView *unit_texture(ID3D11Device *d, ID3D11DeviceContext *cx, UINT w, const unsigned char *px)
{
	D3D11_TEXTURE2D_DESC td;
	ID3D11Texture2D *t = NULL;
	ID3D11ShaderResourceView *v = NULL;
	land_zero(&td, sizeof td);
	td.Width = td.Height = w, td.ArraySize = 1, td.Format = DXGI_FORMAT_B8G8R8A8_UNORM, td.SampleDesc.Count = 1;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	if (FAILED(ID3D11Device_CreateTexture2D(d, &td, NULL, &t)))
		return NULL;
	ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)t, 0, NULL, px, w * 4, 0);
	if (SUCCEEDED(ID3D11Device_CreateShaderResourceView(d, (ID3D11Resource *)t, NULL, &v)))
		ID3D11DeviceContext_GenerateMips(cx, v);
	ID3D11Texture2D_Release(t); /* the view holds it */
	return v;
}
static ID3D11ShaderResourceView *unit_tga(ID3D11Device *d, ID3D11DeviceContext *cx, unsigned char *b, DWORD size)
{
	UINT w = size >= 18 ? b[12] | b[13] << 8 : 0, h = size >= 18 ? b[14] | b[15] << 8 : 0;
	if (size < 18 || b[1] || b[2] != 2 || b[16] != 32 || w != h || (w != 256 && w != 512 && w != UNIT_PIC) || size < 18u + b[0] + w * h * 4)
		return NULL;
	unsigned char *px = b + 18 + b[0];
	if (!(b[17] & 0x20)) /* the file starts with the bottom row */
		for (UINT y = 0; y < h / 2; y++) {
			UINT *a = (UINT *)(px + y * w * 4), *z = (UINT *)(px + (h - 1 - y) * w * 4);
			for (UINT x = 0; x < w; x++) {
				UINT c = a[x];
				a[x] = z[x], z[x] = c;
			}
		}
	return unit_texture(d, cx, w, px);
}
/* block-compressed with its mipmaps: BC3, BC5 or BC7 (the colour is made linear in the shader, so the sRGB kinds are read as the plain ones) */
static ID3D11ShaderResourceView *unit_dds(ID3D11Device *d, const unsigned char *b, DWORD size)
{
	if (size < 148 || *(const UINT *)b != 0x20534444u || *(const UINT *)(b + 4) != 124)
		return NULL;
	UINT h = *(const UINT *)(b + 12), w = *(const UINT *)(b + 16), mips = *(const UINT *)(b + 28), cc = *(const UINT *)(b + 84), at = 128, kind = 0;
	if (cc == 0x30315844u) { /* DX10 */
		UINT f = *(const UINT *)(b + 128);
		kind = f == 77 || f == 78 ? DXGI_FORMAT_BC3_UNORM : f == 83 ? DXGI_FORMAT_BC5_UNORM : f == 98 || f == 99 ? DXGI_FORMAT_BC7_UNORM : 0;
		at = 148;
	} else if (cc == 0x35545844u) /* DXT5 */
		kind = DXGI_FORMAT_BC3_UNORM;
	if (!kind || w != h || (w != 256 && w != 512 && w != UNIT_PIC) || mips != (w == 256 ? 9u : w == 512 ? 10u : 11u))
		return NULL;
	D3D11_SUBRESOURCE_DATA sd[11];
	for (UINT i = 0; i < mips; i++) {
		UINT side = w >> i ? w >> i : 1, blocks = (side + 3) / 4, bytes = blocks * blocks * 16;
		if (at + bytes > size)
			return NULL;
		sd[i].pSysMem = b + at, sd[i].SysMemPitch = blocks * 16, sd[i].SysMemSlicePitch = 0;
		at += bytes;
	}
	D3D11_TEXTURE2D_DESC td;
	ID3D11Texture2D *t = NULL;
	ID3D11ShaderResourceView *v = NULL;
	land_zero(&td, sizeof td);
	td.Width = td.Height = w, td.MipLevels = mips, td.ArraySize = 1, td.Format = (DXGI_FORMAT)kind, td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_IMMUTABLE, td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(ID3D11Device_CreateTexture2D(d, &td, sd, &t)))
		return NULL;
	ID3D11Device_CreateShaderResourceView(d, (ID3D11Resource *)t, NULL, &v);
	ID3D11Texture2D_Release(t);
	return v;
}
/* a figure's picture without its .dds or .tga: the mesh's path without .msh, then what. spy~3-near and spy~6-near are one figure for two models of
 * the game: what stands between ~ and the next - is left out, both have the pictures spy-near */
static void unit_picture_name(char *path, const char *mesh, const char *what)
{
	int a = 0, z;
	lstrcpyA(path, mesh), path[lstrlenA(path) - 4] = 0;
	for (z = 0; path[z]; z++)
		if (path[z] == '\\')
			a = z;
	while (path[a] && path[a] != '~')
		a++;
	for (z = a; path[z] && path[z] != '-';)
		z++;
	if (path[a] && path[z] == '-')
		while ((path[a++] = path[z++]) != 0) {}
	lstrcatA(path, what);
}
/* one picture of a figure: what = "" colour, "-n" relief, "-m" materials; .dds before .tga. NULL: none */
static ID3D11ShaderResourceView *unit_picture(ID3D11Device *d, ID3D11DeviceContext *cx, const char *mesh, const char *what)
{
	char path[MAX_PATH + 8];
	int e = lstrlenA(mesh);
	if (e < 5 || e >= MAX_PATH)
		return NULL;
	for (int kind = 0; kind < 2; kind++) {
		unit_picture_name(path, mesh, what), lstrcatA(path, kind ? ".tga" : ".dds");
		DWORD size;
		unsigned char *b = unit_bytes(path, 18, 0x600000, &size);
		if (!b)
			continue;
		ID3D11ShaderResourceView *v = kind ? unit_tga(d, cx, b, size) : unit_dds(d, b, size);
		HeapFree(GetProcessHeap(), 0, b);
		if (v)
			return v;
		logline("GFX IRoN's units: %s is not a picture as agreed: that figure without", path);
	}
	return NULL;
}
/* the pictures of one kind at one level, read when the figure is first drawn */
static void unit_skin(ID3D11Device *d, ID3D11DeviceContext *cx, struct unit_kind *k, int level)
{
	if (k->tried[level])
		return;
	k->tried[level] = 1;
	for (int i = 0; i < U.n_kinds * 2; i++) { /* the same mesh's pictures, already read */
		struct unit_kind *o = &U.k[i / 2];
		if ((o != k || i % 2 != level) && o->tried[i % 2] && !lstrcmpiA(o->mesh[i % 2].path, k->mesh[level].path)) {
			k->skin[level] = o->skin[i % 2], k->relief[level] = o->relief[i % 2], k->mra[level] = o->mra[i % 2];
			return;
		}
	}
	k->skin[level] = unit_picture(d, cx, k->mesh[level].path, "");
	k->relief[level] = unit_picture(d, cx, k->mesh[level].path, "-n");
	k->mra[level] = unit_picture(d, cx, k->mesh[level].path, "-m");
	if (level && !k->skin[level] && !k->relief[level] && !k->mra[level]) { /* a far mesh without its own uses the near one's */
		unit_skin(d, cx, k, 0);
		k->skin[level] = k->skin[0], k->relief[level] = k->relief[0], k->mra[level] = k->mra[0];
	}
}
static int unit_make(ID3D11Device *d, ID3D11DeviceContext *cx)
{
	static const UINT white = 0x00ffffffu, nothing = 0x00808080u;
	D3D11_SAMPLER_DESC sd_;
	land_zero(&sd_, sizeof sd_);
	sd_.Filter = D3D11_FILTER_ANISOTROPIC, sd_.MaxAnisotropy = 4, sd_.MaxLOD = 16;
	sd_.AddressU = sd_.AddressV = sd_.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	for (int k = 0; k < U.n_kinds; k++) /* also after a new device */
		for (int l = 0; l < 2; l++)
			U.k[k].tried[l] = 0, U.k[k].skin[l] = U.k[k].relief[l] = U.k[k].mra[l] = NULL;
	U.plain = unit_texture(d, cx, 1, (const unsigned char *)&white);
	U.none = unit_texture(d, cx, 1, (const unsigned char *)&nothing);
	if (!U.plain || !U.none || FAILED(ID3D11Device_CreateSamplerState(d, &sd_, &U.smp)))
		return 0;
	static const D3D11_INPUT_ELEMENT_DESC el[] = {
	    {"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
	    {"N", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
	    {"C", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
	    {"C", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0},
	    {"B", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
	    {"W", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
	    {"T", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
	    {"I", 0, DXGI_FORMAT_R32_UINT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	    {"I", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 4, D3D11_INPUT_PER_INSTANCE_DATA, 1}};
	for (int k = 0; k < U.n_kinds; k++)
		for (int l = 0; l < 2; l++) {
			struct unit_mesh *m = &U.k[k].mesh[l];
			const unsigned char *v = (const unsigned char *)m->file + 16 + m->nb * 56;
			D3D11_BUFFER_DESC bd = {(UINT)m->nv * 48, D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
			D3D11_SUBRESOURCE_DATA sd = {v, 0, 0};
			int twin = -1;
			for (int i = 0; i < k * 2 + l && twin < 0; i++)
				if (U.k[i / 2].mesh[i % 2].file == m->file)
					twin = i;
			if (twin >= 0) {
				m->vb = U.k[twin / 2].mesh[twin % 2].vb, m->ib = U.k[twin / 2].mesh[twin % 2].ib;
				continue;
			}
			if (FAILED(ID3D11Device_CreateBuffer(d, &bd, &sd, &m->vb)))
				return 0;
			bd.ByteWidth = (UINT)m->ni * 4, bd.BindFlags = D3D11_BIND_INDEX_BUFFER, sd.pSysMem = v + m->nv * 48;
			if (FAILED(ID3D11Device_CreateBuffer(d, &bd, &sd, &m->ib)))
				return 0;
		}
	const unsigned char *code[5] = {unit_cs};
	for (int i = 1; i < 5; i++)
		code[i] = code[i - 1] + unit_cs_len[i - 1];
	static const D3D11_INPUT_ELEMENT_DESC at_foot[] = {{"F", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D11_INPUT_PER_INSTANCE_DATA, 1}};
	if (FAILED(ID3D11Device_CreateVertexShader(d, code[0], unit_cs_len[0], NULL, &U.vs)) ||
	    FAILED(ID3D11Device_CreatePixelShader(d, code[1], unit_cs_len[1], NULL, &U.ps)) ||
	    FAILED(ID3D11Device_CreateVertexShader(d, code[2], unit_cs_len[2], NULL, &U.vs_shadow)) ||
	    FAILED(ID3D11Device_CreateVertexShader(d, code[3], unit_cs_len[3], NULL, &U.vs_foot)) ||
	    FAILED(ID3D11Device_CreatePixelShader(d, code[4], unit_cs_len[4], NULL, &U.ps_foot)) ||
	    FAILED(ID3D11Device_CreateInputLayout(d, at_foot, 1, code[3], unit_cs_len[3], &U.lay_foot)) ||
	    FAILED(ID3D11Device_CreateInputLayout(d, el, sizeof el / sizeof el[0], code[0], unit_cs_len[0], &U.lay)))
		return 0;
	/* the figures' shadow map, and the states for it and for the contact shade */
	D3D11_TEXTURE2D_DESC st;
	D3D11_DEPTH_STENCIL_VIEW_DESC dv;
	D3D11_SHADER_RESOURCE_VIEW_DESC tv;
	D3D11_SAMPLER_DESC cd;
	D3D11_BLEND_DESC bl;
	ID3D11Texture2D *map = NULL;
	land_zero(&st, sizeof st), land_zero(&dv, sizeof dv), land_zero(&tv, sizeof tv), land_zero(&cd, sizeof cd), land_zero(&bl, sizeof bl);
	st.Width = st.Height = UNIT_SHADOW, st.MipLevels = st.ArraySize = 1, st.Format = DXGI_FORMAT_R32_TYPELESS, st.SampleDesc.Count = 1;
	st.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
	dv.Format = DXGI_FORMAT_D32_FLOAT, dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
	tv.Format = DXGI_FORMAT_R32_FLOAT, tv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, tv.Texture2D.MipLevels = 1;
	cd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, cd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
	cd.AddressU = cd.AddressV = cd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	bl.RenderTarget[0].BlendEnable = TRUE, bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ZERO, bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO, bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	bl.RenderTarget[0].BlendOp = bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD, bl.RenderTarget[0].RenderTargetWriteMask = 7;
	if (FAILED(ID3D11Device_CreateTexture2D(d, &st, NULL, &map)))
		return 0;
	int made = SUCCEEDED(ID3D11Device_CreateDepthStencilView(d, (ID3D11Resource *)map, &dv, &U.shadow_to)) &&
	           SUCCEEDED(ID3D11Device_CreateShaderResourceView(d, (ID3D11Resource *)map, &tv, &U.shadow));
	ID3D11Texture2D_Release(map);
	if (!made || FAILED(ID3D11Device_CreateSamplerState(d, &cd, &U.cmp)) || FAILED(ID3D11Device_CreateBlendState(d, &bl, &U.darken)))
		return 0;
	D3D11_BUFFER_DESC cbd = {11 * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
	D3D11_BUFFER_DESC ibd = {sizeof unit_sorted, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	D3D11_BUFFER_DESC bbd = {sizeof unit_bone, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
	D3D11_SHADER_RESOURCE_VIEW_DESC sv;
	D3D11_RASTERIZER_DESC rd;
	D3D11_DEPTH_STENCIL_DESC dd;
	land_zero(&sv, sizeof sv), land_zero(&rd, sizeof rd), land_zero(&dd, sizeof dd);
	sv.Format = DXGI_FORMAT_UNKNOWN, sv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER, sv.Buffer.NumElements = sizeof unit_bone / 16;
	rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE, rd.DepthClipEnable = TRUE, rd.MultisampleEnable = TRUE;
	dd.DepthEnable = TRUE, dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	if (FAILED(ID3D11Device_CreateDepthStencilState(d, &dd, &U.dss_foot)))
		return 0;
	D3D11_RASTERIZER_DESC sr = rd;
	sr.MultisampleEnable = FALSE, sr.SlopeScaledDepthBias = 1.5f;
	if (FAILED(ID3D11Device_CreateRasterizerState(d, &sr, &U.rs_shadow)))
		return 0;
	dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	return SUCCEEDED(ID3D11Device_CreateBuffer(d, &cbd, NULL, &U.cb)) && SUCCEEDED(ID3D11Device_CreateBuffer(d, &ibd, NULL, &U.inst)) &&
	       SUCCEEDED(ID3D11Device_CreateBuffer(d, &bbd, NULL, &U.bones)) &&
	       SUCCEEDED(ID3D11Device_CreateShaderResourceView(d, (ID3D11Resource *)U.bones, &sv, &U.bsrv)) &&
	       SUCCEEDED(ID3D11Device_CreateRasterizerState(d, &rd, &U.rs)) && SUCCEEDED(ID3D11Device_CreateDepthStencilState(d, &dd, &U.dss));
}

/* the units begin */
static void unit_frame(void)
{
	unsigned char *sys = land_sys();
	static ID3D11Device *dev;
	U.collecting = 0;
	if (!U.on || U.state < 0 || !sys || !land_began)
		return;
	ID3D11Device *d = *(ID3D11Device **)(sys + 0x478);
	if (U.state == 1 && d != dev)
		U.state = 0; /* a new device: what was made for the old one stays behind */
	if (U.state == 0) {
		if (!unit_make(d, *(ID3D11DeviceContext **)(sys + 0x47c))) {
			unit_off("could not be set up");
			return;
		}
		U.state = 1, dev = d;
	}
	U.n_bones = 0, U.figures = 0, U.cpu = 0, U.collecting = 1;
}

/* ---- the game's pose */
static void unit_mul(const float *a, const float *b, float *o) /* 3 rows of 4, the last row 0 0 0 1 */
{
	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 4; c++)
			o[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c] + (c == 3 ? a[r * 4 + 3] : 0);
}
static void unit_quat(const float *q, float *r)
{
	float x = -q[0], y = -q[1], z = -q[2], w = q[3];
	r[0] = 1 - 2 * (y * y + z * z), r[1] = 2 * (x * y - z * w), r[2] = 2 * (x * z + y * w);
	r[3] = 2 * (x * y + z * w), r[4] = 1 - 2 * (x * x + z * z), r[5] = 2 * (y * z - x * w);
	r[6] = 2 * (x * z - y * w), r[7] = 2 * (y * z + x * w), r[8] = 1 - 2 * (x * x + y * y);
}
static void unit_pose(unsigned char *rd)
{
	unsigned char *root = LP(LP(rd, 0x48), 8), *an = LP(rd, 0x54), *ud = LP(rd, 0x94), *obj = NULL, *fast = ud ? LP(ud, 0x28) : NULL;
	unsigned long t = 0;
	if (an)
		obj = ((unsigned char *(__attribute__((thiscall)) *)(void *))LX(0x00917170))(an), t = (unsigned long)LI(an, 0xc);
	if (fast)
		((void(__attribute__((thiscall)) *)(void *, void *, void *, unsigned long, int))(*(void ***)root)[6])(root, fast, obj, t, 0);
	else
		((void(__attribute__((thiscall)) *)(void *, void *, unsigned long))(*(void ***)root)[5])(root, obj, t);
	((void (*)(void))LX(0x00536db0))();
}
static void unit_walk(unsigned char *nd, const struct unit_mesh *m, const float *obj, float *out, unsigned long long *got, int depth)
{
	for (; nd && depth < 64; nd = LP(nd, 0x9c)) {
		int s = LI(nd, 0xa0), n = LI(nd, 0xa4); /* n = 0: a joint without corners of its own (many collar bones). The .msh names one only where its s is its alone */
		for (int i = 0; i < m->nb; i++)
			if (m->start[i] == s && m->num[i] == n) {
				float r[9], w[12], a[12];
				const float *q = (const float *)(nd + 0x64);
				unit_quat(q, r);
				for (int k = 0; k < 3; k++)
					w[k * 4] = r[k * 3], w[k * 4 + 1] = r[k * 3 + 1], w[k * 4 + 2] = r[k * 3 + 2], w[k * 4 + 3] = q[4 + k];
				unit_mul(w, m->inv[i], a);
				unit_mul(obj, a, out + i * 12);
				*got |= 1ull << i;
			}
		if (LP(nd, 0x98))
			unit_walk(LP(nd, 0x98), m, obj, out, got, depth + 1);
	}
}
/* A skirt has bones of its own that no part of the game has: start -2 to -5, num = the bone that stands in for it (tools/units/motion/skirt.py).
 * IRoN's clips hold their places; until one plays, the cloth goes with that thigh or shin. Gives the bits of those now in place */
static unsigned long long unit_standins(const struct unit_mesh *m, float *out, unsigned long long got)
{
	unsigned long long more = 0;
	for (int i = 0; i < m->nb; i++) {
		int from = m->num[i];
		if (m->start[i] == -6) /* a towel (motion/sunbath.py): only our clips show it */
			land_zero(out + i * 12, UNIT_ROW), more |= 1ull << i;
		if (m->start[i] <= -2 && m->start[i] >= -5 && from >= 0 && from < m->nb && from != i && (got & 1ull << from))
			land_cpy(out + i * 12, out + from * 12, UNIT_ROW), more |= 1ull << i;
	}
	return more;
}
/* What an animation of the game holds, as one number: every part's key times, turns (thousandths) and places (hundredths), as the game rounds them
 * when it loads the file (0x54B7xx). AnimObj: keys +0x10, 28 bytes each at +0x1c; times +0x2c, +0x38; first child +0x60, next one +0x64.
 * The same sum is made from the .bha by tools/units/motion/ira2.py. 0: not as expected */
static int unit_whole(float v)
{
	return (int)(v < 0 ? v - .5f : v + .5f);
}
static UINT unit_anim_sum(const unsigned char *a, UINT h, int depth, int *left)
{
	for (; a && h; a = LP(a, 0x64)) {
		int n = LI(a, 0x10);
		const float *k = (const float *)LP(a, 0x1c);
		const unsigned short *t = (const unsigned short *)LP(a, 0x38);
		if (depth > 40 || --*left < 0 || n < 0 || n > 4000 || LI(a, 0x2c) != n || (n && (!k || !t)))
			return 0;
		h = (h ^ (UINT)n) * 16777619u;
		for (int i = 0; i < n; i++, k += 7) {
			int v[8], sign = 0;
			for (int j = 0; j < 4; j++) {
				v[j] = unit_whole(k[j] * 1000);
				if (!sign && v[j])
					sign = v[j] < 0 ? -1 : 1;
			}
			for (int j = 0; j < 4; j++)
				v[j] *= sign; /* q and -q are the same turn */
			for (int j = 0; j < 3; j++)
				v[4 + j] = unit_whole(k[4 + j] * 100);
			v[7] = t[i];
			for (int j = 0; j < 8; j++)
				h = (h ^ (UINT)v[j]) * 16777619u;
		}
		if (LP(a, 0x60))
			h = unit_anim_sum(LP(a, 0x60), h, depth + 1, left);
		if (!depth)
			break;
	}
	return h;
}
static UINT unit_anim_id(const unsigned char *a)
{
	static struct { const void *a, *k; int n; UINT id; } known[1024];
	UINT at = ((UINT)(size_t)a >> 4) % 1024u;
	int n = LI(a, 0x10), left = 200;
	const void *k = LP(a, 0x1c);
	if (known[at].a != a || known[at].k != k || known[at].n != n)
		known[at].a = a, known[at].k = k, known[at].n = n, known[at].id = unit_anim_sum(a, 2166136261u, 0, &left);
	return known[at].id;
}
/* one part's place between two pictures of an IRA2 clip */
static void unit_between(const short *p, const short *q, float f, float *w)
{
	float a[4], n = 0, d = 0;
	for (int i = 0; i < 4; i++)
		d += (float)p[i] * (float)q[i];
	for (int i = 0; i < 4; i++)
		a[i] = (float)p[i] * (1 - f) + (d < 0 ? -(float)q[i] : (float)q[i]) * f, n += a[i] * a[i];
	n = n > 0 ? 2 / n : 0;
	float x = a[0], y = a[1], z = a[2], v = a[3];
	w[0] = 1 - n * (y * y + z * z), w[1] = n * (x * y - z * v), w[2] = n * (x * z + y * v);
	w[4] = n * (x * y + z * v), w[5] = 1 - n * (x * x + z * z), w[6] = n * (y * z - x * v);
	w[8] = n * (x * z - y * v), w[9] = n * (y * z + x * v), w[10] = 1 - n * (x * x + y * y);
	for (int i = 0; i < 3; i++)
		w[i * 4 + 3] = ((float)p[4 + i] + (float)(q[4 + i] - p[4 + i]) * f) * (1 / 64.f);
}
/* where one of IRoN's clips stands for the animation the figure is playing, its parts take the clip's places */
static void unit_clip_pose(unsigned char *rd, int k, const float *obj, float *out)
{
	unsigned char *an = LP(rd, 0x54);
	if (!an)
		return;
	const unsigned char *a = ((const unsigned char *(__attribute__((thiscall)) *)(void *))LX(0x00917170))(an);
	if (!a)
		return;
	int keys = LI(a, 0x2c);
	const unsigned short *times = (const unsigned short *)LP(a, 0x38);
	if (keys < 2 || keys > 4000 || !times)
		return;
	int last = times[keys - 1], t = LI(an, 0xc);
	UINT id = 0;
	for (int j = 0; j < U.k[k].n_clips; j++) {
		const struct unit_clip *c = &U.k[k].clip[j];
		if ((!c->m && !c->s) || c->keys != keys || c->last != last)
			continue;
		if (c->id && c->id != (id ? id : (id = unit_anim_id(a))))
			continue;
		if (t < 0)
			t = 0;
		t = c->loop ? t % last : t > last ? last : t;
		float at = (float)t * (float)(c->frames - 1) / (float)last;
		int i = (int)at;
		if (i > c->frames - 2)
			i = c->frames - 2;
		float f = at - (float)i;
		const float *p = c->m ? c->m + i * c->nb * 12 : NULL, *q = p ? p + c->nb * 12 : NULL;
		for (int b = 0; b < c->nb; b++) {
			float w[12], m[12];
			if (c->s)
				unit_between(c->s + (i * c->nb + b) * 7, c->s + ((i + 1) * c->nb + b) * 7, f, w);
			else for (int v = 0; v < 12; v++)
				w[v] = p[b * 12 + v] + (q[b * 12 + v] - p[b * 12 + v]) * f;
			unit_mul(w, U.k[k].mesh[0].inv[b], m);
			unit_mul(obj, m, out + b * 12);
		}
		if (U.clips_logged < 200 && !(U.seen_clip[k] & 1ull << j))
			U.seen_clip[k] |= 1ull << j, U.clips_logged++, logline("GFX IRoN's units: its own animation %d of %s plays", j, U.k[k].name);
		return;
	}
	if (U.k[k].n_clips && U.clips_lost < 40 && !(U.lost_clip[k] & 1ull << (last & 63)))
		U.lost_clip[k] |= 1ull << (last & 63), U.clips_lost++, logline("GFX IRoN's units: %s has no clip for the animation with %d keys to %d ms, sum %08x", U.k[k].name, keys, last, unit_anim_id(a));
}
/* the kind of a gpiece: -1 none of IRoN's */
/* each kind of figure the game draws, once, by the parts of its number: the nation styles are learned from a running game */
static void unit_note(int g)
{
	static unsigned char seen[65536 / 8];
	static int n;
	unsigned char *gp = *(unsigned char **)LX(0x00c06214);
	if (!gp || n >= 600 || (seen[g >> 3] & 1 << (g & 7)))
		return;
	seen[g >> 3] |= (unsigned char)(1 << (g & 7));
	int u = g - LI(gp, 0xd30), one = LI(gp, 0xd34), age = LI(gp, 0xd38), sex = LI(gp, 0xd3c), crew = LI(gp, 0xd40);
	if (one < 100 || age < one || sex < age || crew < sex || u < 0 || g >= LI(gp, 0xd48))
		return;
	n++;
	int c = u / crew, w = u % crew / sex, a = u % crew % sex / age, r = u % crew % sex % age;
	logline("GFX IRoN's units: seen row %d style %d age %d woman %d crew %d", r % one, r / one, a, w, c);
}
/* A rare look (two spies, tools/units4/people/spies.py): one unit in so many has it all its life. The number comes from what every player's game
 * has alike, the match's seed (Game + 0x10, as in oosfix.c), the owner and his unit's number: all with the new look see the same one, and nothing
 * is asked of the game's own random generator. */
static unsigned unit_mix(unsigned h)
{
	h = (h ^ h >> 16) * 0x85ebca6bu, h = (h ^ h >> 13) * 0xc2b2ae35u;
	return h ^ h >> 16;
}
static unsigned unit_lot(unsigned seed, int who, int unit)
{
	unsigned h = unit_mix(unit_mix(seed + 0x9e3779b9u) ^ (unsigned)(who * 65536 + unit));
	return h ? h : 1;
}
static int unit_lucky(unsigned lot, int rare)
{
	return rare == 1 || (lot && unit_mix(lot + (unsigned)rare) % (unsigned)rare == 0);
}
/* the owner's nation: Leader + 0xC (0x90D4E0 takes a nation's art style from there), 0x6EEC bytes each; -1: none */
static int unit_nation(int who)
{
	unsigned char *all = *(unsigned char **)LX(0x00c061e0);
	int n = who >= 0 && who < 8 && all ? LI(all, who * 0x6eec + 0xc) : -1;
	return n >= 0 && n < 24 ? n : -1;
}
/* a corpse is drawn without its unit's number: it keeps what was drawn from the same place in memory while it lived */
static unsigned unit_lot_of(const unsigned char *ch, int who, int unit)
{
	static struct { const unsigned char *ch; unsigned lot; } was[256];
	int i = (int)((UINT_PTR)ch >> 4 & 255);
	unsigned char *game = *(unsigned char **)(exe_base + RVA_PLAYERS_PTR);
	if (who < 0 || who > 8 || !game)
		return 0;
	if (unit < 0)
		return was[i].ch == ch ? was[i].lot : 0;
	was[i].ch = ch;
	return was[i].lot = unit_lot(*(unsigned *)(game + 0x10), who, unit);
}
/* once for each: which unit it is and what the choice was made from (tools/units/people/rare_run.py works it out again) */
static void unit_rare_note(const struct unit_kind *q)
{
	static unsigned told[48];
	static int n;
	unsigned char *game = *(unsigned char **)(exe_base + RVA_PLAYERS_PTR);
	if (U.unit < 0 || !game)
		return;
	for (int i = 0; i < n; i++)
		if (told[i] == U.lot)
			return;
	if (n < 48)
		told[n++] = U.lot, logline("GFX IRoN's units: unit %d of player %d has the rare look %s (seed %u)", U.unit, U.who, q->name, *(unsigned *)(game + 0x10));
}
static int unit_kind_of(int g)
{
	unsigned char *gp = *(unsigned char **)LX(0x00c06214);
	if (!gp)
		return -1;
	/* GraphicPieces::get_unit_gpiece: first_unit_piece + row + pieces * nation style + per_age * age + per_gender * woman + per_crew * crew */
	int u = g - LI(gp, 0xd30), one = LI(gp, 0xd34), age = LI(gp, 0xd38), sex = LI(gp, 0xd3c), crew = LI(gp, 0xd40);
	if (one < 100 || age < one || sex < age || crew < sex || u < 0 || g >= LI(gp, 0xd48))
		return -1;
	int usual = -1;
	for (int k = 0; k < U.n_kinds; k++) {
		const struct unit_kind *q = &U.k[k];
		if (u != q->kind + one * q->culture + age * q->age + sex * q->female + crew * q->crew)
			continue;
		if (!q->rare)
			usual = usual < 0 ? k : usual;
		else if (unit_lucky(U.lot, q->rare) && (q->nation < 0 || q->nation == unit_nation(U.who))) {
			unit_rare_note(q);
			return k; /* the rarer one's line stands first (pack.py) */
		}
	}
	return usual;
}
/* queues the figure; 1 = the game's mesh is not to be drawn */
static int unit_take(unsigned char *rd, int k)
{
	unsigned char *tp = LP(rd, 0x50);
	if (!tp || !LP(rd, 0x48) || !LP(LP(rd, 0x48), 8) || U.figures >= UNIT_MAX)
		return 0;
	const struct unit_mesh *m = &U.k[k].mesh[0];
	if (U.n_bones + m->nb > UNIT_ROWS)
		return 0;
	const float *t = (const float *)(tp + 8);
	float r[9], o[12], *out = unit_bone + U.n_bones * 12;
	unsigned long long got = 0;
	unit_pose(rd);
	unit_quat(t, r);
	for (int a = 0; a < 3; a++) { /* the game turns first and mirrors then */
		for (int c = 0; c < 3; c++)
			o[a * 4 + c] = r[a * 3 + c] * t[8 + a];
		o[a * 4 + 3] = t[4 + a];
	}
	unit_walk(LP(LP(rd, 0x48), 8), m, o, out, &got, 0);
	got |= unit_standins(m, out, got);
	if (got != (m->nb >= 64 ? ~0ull : (1ull << m->nb) - 1))
		return 0; /* another skeleton: the game's */
	unit_clip_pose(rd, k, o, out);
	unsigned char col[16] = {128, 128, 128, 255};
	int who = U.who >= 0 && U.who < 10 ? U.who : 0;
	((void(__attribute__((thiscall)) *)(void *, void *))LX(0x008c2db0))(LX(0x00e39ce0) + who * 100, col);
	struct unit_fig *f = &U.q[U.figures];
	struct unit_inst *i = &f->i;
	f->kind = k;
	i->bone = (UINT)U.n_bones;
	i->foot[0] = o[3], i->foot[1] = o[7], i->foot[2] = o[11], i->foot[3] = (t[8] < 0 ? -t[8] : t[8]) * m->top * .34f;
	i->team = col[0] | (UINT)col[1] << 8 | (UINT)col[2] << 16 | 0xff000000u;
	U.n_bones += m->nb;
	U.figures++;
	return 1;
}

/* ---- the hooks */
static void *unit_exec_orig, *unit_draw_orig;
static int __attribute__((fastcall)) unit_execute(unsigned char *rd, int edx, int path, void *map)
{
	(void)edx;
	if (U.collecting && path <= 1) {
		int g = *(unsigned short *)(rd + 0x90), k = unit_kind_of(g);
		unit_note(g);
		if (k >= 0) {
			if (path == 0) {
				double t0 = land_now();
				int took = unit_take(rd, k), j = 0;
				U.cpu += land_now() - t0;
				while (j < U.n_seen && U.seen_g[j] != ((UINT)g | (UINT)k << 16))
					j++;
				if (j < 256) {
					if (j == U.n_seen)
						U.n_seen++, U.seen_g[j] = (UINT)g | (UINT)k << 16,
						logline("GFX IRoN's units: gpiece %d is a %s, %s", g, U.k[k].name, took ? "drawn new" : "left to the game (another skeleton)");
					U.seen_ok[j] = (signed char)took;
				}
				if (took)
					return looks_now.unit++, 0;
				looks_now.unit_own++;
			} else /* the figure's second pass goes where its first went */
				for (int j = 0; j < U.n_seen; j++)
					if (U.seen_g[j] == ((UINT)g | (UINT)k << 16) && U.seen_ok[j])
						return 0;
		}
	}
	return ((int(__attribute__((thiscall)) *)(void *, int, void *))unit_exec_orig)(rd, path, map);
}
static int __attribute__((fastcall)) unit_draw_unit(void *gp, int edx, unsigned char *ch, unsigned char *rd, int c)
{
	(void)edx;
	U.who = (signed char)ch[8];
	U.unit = *(short *)(ch + 10);
	U.lot = unit_lot_of(ch, U.who, U.unit);
	return ((int(__attribute__((thiscall)) *)(void *, void *, void *, int))unit_draw_orig)(gp, ch, rd, c);
}
static int unit_hook(void)
{
	static const DWORD at[2] = {0x00919fe0, 0x008e7da0};
	static const char *const is[2] = {"558bec64a100000000", "538bdc83ec0883e4f8"};
	void *to[2] = {(void *)unit_execute, (void *)unit_draw_unit};
	void **orig[2] = {&unit_exec_orig, &unit_draw_orig};
	DWORD old;
	if (U.hooked)
		return U.hooked > 0;
	U.hooked = -1;
	if (!exe_ok || !bytes_are(LX(at[0]), is[0]) || !bytes_are(LX(at[1]), is[1]))
		return 0;
	unsigned char *b = VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!b)
		return 0;
	for (int i = 0; i < 2; i++) {
		unsigned char *t = b + i * 32, *f = LX(at[i]);
		for (int k = 0; k < 9; k++)
			((volatile unsigned char *)t)[k] = f[k];
		t[9] = 0xe9, *(int *)(t + 10) = (int)((f + 9) - (t + 14));
		*orig[i] = t;
	}
	if (!VirtualProtect(b, 4096, PAGE_EXECUTE_READ, &old))
		return 0;
	FlushInstructionCache(GetCurrentProcess(), b, 4096);
	for (int i = 0; i < 2; i++) {
		unsigned char j[9], *f = LX(at[i]);
		j[0] = 0xe9, *(int *)(j + 1) = (int)((unsigned char *)to[i] - (f + 5));
		for (int k = 5; k < 9; k++)
			((volatile unsigned char *)j)[k] = 0x90;
		if (!write_code(f, j, 9))
			return 0; /* what is hooked already only passes on: nothing is collected */
	}
	U.hooked = 1;
	return 1;
}

/* the next word of a line: 0 at its end */
static char *unit_word(char **p)
{
	char *s = *p;
	while (*s == ' ' || *s == '\t')
		s++;
	if (!*s || *s == '\r' || *s == '\n' || *s == '#')
		return NULL;
	char *w = s;
	while (*s && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n')
		s++;
	if (*s == ' ' || *s == '\t')
		*s++ = 0;
	else if (*s)
		*s = 0; /* the line's end */
	*p = s;
	return w;
}
static int unit_path(char *out, const char *dir, const char *file)
{
	if (lstrlenA(dir) + lstrlenA(file) >= MAX_PATH - 1)
		return 0;
	lstrcpyA(out, dir), lstrcatA(out, file);
	return 1;
}
static int unit_number(char **line, int most, int *out)
{
	char *w = unit_word(line);
	int n = 0;
	if (!w)
		return 0;
	for (; *w >= '0' && *w <= '9' && n <= most; w++)
		n = n * 10 + *w - '0';
	*out = n;
	return !*w && n <= most;
}
/* one line: row, nation style, age, woman, crew, near, far, clips. A rare look has a word before it: 1/50, or 1/500@5 for nation 5 alone. A line that does not fit is left out, its unit stays the game's */
static void unit_line(char *line, const char *dir)
{
	char path[MAX_PATH], *w;
	int row, culture, age, female, crew, rare = 0, nation = -1;
	while (*line == ' ' || *line == '\t')
		line++;
	if (line[0] == '1' && line[1] == '/') {
		char *q;
		w = unit_word(&line) + 2, q = w;
		while (*q && *q != '@')
			q++;
		if (*q)
			*q++ = 0, w = unit_number(&q, 23, &nation) ? w : NULL;
		if (!w || !unit_number(&w, 9999, &rare) || !rare)
			return;
	}
	if (U.n_kinds >= UNIT_KINDS || !unit_number(&line, 9999, &row) || !unit_number(&line, 15, &culture) || !unit_number(&line, 2, &age) ||
	    !unit_number(&line, 1, &female) || !unit_number(&line, 7, &crew))
		return;
	struct unit_kind *k = &U.k[U.n_kinds];
	land_zero(k, sizeof *k), k->kind = row, k->culture = culture, k->age = age, k->female = female, k->crew = crew, k->rare = rare, k->nation = nation;
	for (int l = 0; l < 2; l++) {
		w = unit_word(&line);
		int have = 0; /* a file that several lines name is read once */
		if (w && unit_path(path, dir, w))
			for (int i = 0; i < U.n_kinds * 2 && !have; i++)
				if (!lstrcmpiA(U.k[i / 2].mesh[i % 2].path, path))
					land_cpy(&k->mesh[l], &U.k[i / 2].mesh[i % 2], (int)sizeof k->mesh[l]), have = 1;
		if (!have && w && unit_path(path, dir, w) && unit_read(&k->mesh[l], path))
			lstrcpyA(k->mesh[l].path, path), have = 1;
		if (!have) {
			logline("GFX IRoN's units: row %d: %s is missing or not a figure: left to the game", row, w ? w : "a mesh");
			return;
		}
		if (!l)
			lstrcpynA(k->name, w, sizeof k->name);
	}
	struct unit_mesh *a = &k->mesh[0], *b = &k->mesh[1];
	int same = a->nb == b->nb;
	for (int i = 0; same && i < a->nb; i++)
		same = a->start[i] == b->start[i] && a->num[i] == b->num[i];
	if (!same) { /* both levels are posed by the first one's parts */
		logline("GFX IRoN's units: row %d: the near and far files do not fit together: left to the game", row);
		return;
	}
	while (k->n_clips < UNIT_CLIPS && (w = unit_word(&line))) { /* without a clip the figure moves as the game's does */
		if (unit_path(path, dir, w) && unit_clip_of(&k->clip[k->n_clips], path, a->nb))
			k->n_clips++;
		else
			logline("GFX IRoN's units: %s is missing or not a clip: the game's own motion there", w);
	}
	U.n_kinds++;
}
static void unit_stop(void) /* the landscape goes, or the player has the game's own figures again */
{
	U.on = U.collecting = 0;
}
static void unit_paths(const char *file) /* any file's path in the ronfix folder */
{
	int n = lstrlenA(file);
	unit_dir[0] = unit_file[0] = 0;
	while (n && file[n - 1] != '\\')
		n--;
	if (!n || n >= MAX_PATH - 64)
		return;
	lstrcpynA(unit_dir, file, n + 1), lstrcatA(unit_dir, "units\\");
	lstrcpynA(unit_file, file, n + 1), lstrcatA(unit_file, "units.iru");
}
static int unit_there_k;
static int unit_there(void) /* their files are here, loose or in one; asked again only while they are not */
{
	if (!unit_there_k && land_file[0])
		unit_paths(land_file), unit_there_k = unit_loose() || (unit_file[0] && GetFileAttributesA(unit_file) != INVALID_FILE_ATTRIBUTES);
	return unit_there_k;
}
/* [display] Units=1 (unit_want). Again after every change of the choice and after a download; the table is read once */
static void unit_config(const char *file) /* any file's path in the ronfix folder */
{
	char path[MAX_PATH + 16];
	static int loaded;
	U.on = 0;
	if (!unit_want)
		return;
	unit_paths(file);
	if (!loaded && unit_dir[0] && (unit_loose() || unit_list()) && unit_path(path, unit_dir, "units.txt")) {
		DWORD size = 0;
		char *text = (char *)unit_bytes(path, 1, 262144, &size), *own = text ? HeapAlloc(GetProcessHeap(), 0, size + 1) : NULL;
		if (own) {
			loaded = 1;
			land_cpy(own, text, (int)size), own[size] = 0;
			for (char *p = own; *p;) {
				char *end = p;
				while (*end && *end != '\n')
					end++;
				char *next = *end ? end + 1 : end;
				*end = 0;
				unit_line(p, unit_dir);
				p = next;
			}
			HeapFree(GetProcessHeap(), 0, own);
		}
		if (text)
			HeapFree(GetProcessHeap(), 0, text);
	}
	if (!U.n_kinds) {
		logline("GFX IRoN's units: no table units.txt with a usable line, loose in ronfix\\units or in ronfix\\units.iru: the game's own figures");
		return;
	}
	if (!unit_hook()) {
		logline("GFX IRoN's units: the game's code is not as expected: not used");
		return;
	}
	U.on = 1;
	logline("GFX IRoN's units on: %d kind(s)", U.n_kinds);
}

/* all units are in the picture: ours into it, into the same depth */
static void unit_draw(void)
{
	unsigned char *sys = land_sys();
	int any = 0;
	if (!U.collecting || !sys)
		return;
	U.collecting = 0;
	any = U.figures;
	if (!any)
		return;
	double t0 = land_now();
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	D3D11_MAPPED_SUBRESOURCE map;
	ID3D11RenderTargetView *rt = *(ID3D11RenderTargetView **)(sys + 0xd50 + 0x4e4);
	ID3D11DepthStencilView *ds = *(ID3D11DepthStencilView **)(sys + 0xd50 + 0x4c0);
	land_flush();
	land_save(cx);
	land_unbind(cx);
	/* the box of this picture's figures as the sun sees it: the shadow map covers just that */
	float cb[11][4];
	land_zero(cb, sizeof cb);
	const float *S = land_cb.sun;
	float side[3] = {-S[1], S[0], 0}, up[3], lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, tall = 1;
	float n = land_sqrt(side[0] * side[0] + side[1] * side[1]);
	side[0] /= n, side[1] /= n;
	up[0] = S[1] * side[2] - S[2] * side[1], up[1] = S[2] * side[0] - S[0] * side[2], up[2] = S[0] * side[1] - S[1] * side[0];
	for (int i = 0; i < U.figures; i++) {
		const float *p = U.q[i].i.foot;
		float c[3] = {land_dot(side, p), land_dot(up, p), land_dot(S, p)};
		for (int k = 0; k < 3; k++)
			lo[k] = c[k] < lo[k] ? c[k] : lo[k], hi[k] = c[k] > hi[k] ? c[k] : hi[k];
		tall = p[3] * 3 > tall ? p[3] * 3 : tall;
	}
	for (int k = 0; k < 3; k++)
		lo[k] -= tall * 1.6f, hi[k] += tall * 1.6f;
	float ex = hi[0] - lo[0], ey = hi[1] - lo[1], dz = hi[2] - lo[2];
	for (int k = 0; k < 3; k++)
		cb[7][k] = side[k] * 2 / ex, cb[8][k] = up[k] * 2 / ey, cb[9][k] = -S[k] / dz;
	cb[7][3] = -(lo[0] + hi[0]) / ex, cb[8][3] = -(lo[1] + hi[1]) / ey, cb[9][3] = hi[2] / dz;
	cb[10][0] = 1.f / UNIT_SHADOW, cb[10][1] = tall * .02f / dz, cb[10][2] = .55f;
	land_cpy(cb, land_cb.v0, 16), land_cpy(cb[1], land_cb.v1, 16), land_cpy(cb[2], land_cb.v2, 16), land_cpy(cb[3], land_cb.pr, 16);
	land_cpy(cb[4], land_cb.pc, 16), land_cpy(cb[5], land_cb.sun, 16), land_cpy(cb[6], land_cb.tone, 16);
	ID3D11DeviceContext_UpdateSubresource(cx, (ID3D11Resource *)U.cb, 0, NULL, cb, 0, 0);
	if (FAILED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)U.bones, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) {
		land_back(cx);
		unit_off("could not be drawn");
		return;
	}
	land_cpy(map.pData, unit_bone, U.n_bones * UNIT_ROW);
	ID3D11DeviceContext_Unmap(cx, (ID3D11Resource *)U.bones, 0);
	int near_ = land_px >= .45f ? 0 : 1; /* points per world unit: .33 at the game's closest step on a 2560 screen */
	ID3D11DeviceContext_IASetInputLayout(cx, U.lay);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11DeviceContext_VSSetShader(cx, U.vs, NULL, 0);
	ID3D11DeviceContext_GSSetShader(cx, NULL, NULL, 0);
	ID3D11DeviceContext_PSSetShader(cx, U.ps, NULL, 0);
	ID3D11DeviceContext_VSSetConstantBuffers(cx, 0, 1, &U.cb);
	ID3D11DeviceContext_PSSetConstantBuffers(cx, 0, 1, &U.cb);
	ID3D11DeviceContext_PSSetSamplers(cx, 0, 1, &U.smp);
	ID3D11DeviceContext_VSSetShaderResources(cx, 0, 1, &U.bsrv);
	/* the figures of one kind together, one call for each kind */
	int count[UNIT_KINDS], at[UNIT_KINDS], sum = 0;
	land_zero(count, sizeof count);
	for (int i = 0; i < U.figures; i++)
		count[U.q[i].kind]++;
	for (int k = 0; k < U.n_kinds; k++)
		at[k] = sum, sum += count[k];
	for (int i = 0; i < U.figures; i++)
		unit_sorted[at[U.q[i].kind]++] = U.q[i].i;
	if (FAILED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)U.inst, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) {
		land_back(cx);
		unit_off("could not be drawn");
		return;
	}
	land_cpy(map.pData, unit_sorted, U.figures * (int)sizeof(struct unit_inst));
	ID3D11DeviceContext_Unmap(cx, (ID3D11Resource *)U.inst, 0);
	/* first the figures as the sun sees them (their far meshes are enough for a shadow) */
	D3D11_VIEWPORT vp = {0, 0, UNIT_SHADOW, UNIT_SHADOW, 0, 1};
	ID3D11RenderTargetView *no_target = NULL;
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &no_target, U.shadow_to);
	ID3D11DeviceContext_ClearDepthStencilView(cx, U.shadow_to, D3D11_CLEAR_DEPTH, 1, 0);
	ID3D11DeviceContext_RSSetViewports(cx, 1, &vp);
	ID3D11DeviceContext_RSSetState(cx, U.rs_shadow);
	ID3D11DeviceContext_OMSetBlendState(cx, NULL, NULL, ~0u);
	ID3D11DeviceContext_OMSetDepthStencilState(cx, U.dss, 0);
	ID3D11DeviceContext_VSSetShader(cx, U.vs_shadow, NULL, 0);
	ID3D11DeviceContext_PSSetShader(cx, NULL, NULL, 0);
	for (int k = 0; k < U.n_kinds; k++) {
		const struct unit_mesh *m = &U.k[k].mesh[1];
		UINT st[2] = {48, sizeof(struct unit_inst)}, of[2] = {0, 0};
		if (!count[k])
			continue;
		ID3D11Buffer *vb[2] = {m->vb, U.inst};
		ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 2, vb, st, of);
		ID3D11DeviceContext_IASetIndexBuffer(cx, m->ib, DXGI_FORMAT_R32_UINT, 0);
		ID3D11DeviceContext_DrawIndexedInstanced(cx, (UINT)m->ni, (UINT)count[k], 0, 0, (UINT)(at[k] - count[k]));
	}
	ID3D11DeviceContext_OMSetRenderTargets(cx, 1, &rt, ds);
	ID3D11DeviceContext_RSSetViewports(cx, LV.nvp, LV.vp);
	ID3D11DeviceContext_RSSetState(cx, U.rs);
	/* then the contact shade on the ground, under all of them */
	{
		UINT st = sizeof(struct unit_inst), of = 0;
		ID3D11DeviceContext_IASetInputLayout(cx, U.lay_foot);
		ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 1, &U.inst, &st, &of);
		ID3D11DeviceContext_OMSetBlendState(cx, U.darken, NULL, ~0u);
		ID3D11DeviceContext_OMSetDepthStencilState(cx, U.dss_foot, 0);
		ID3D11DeviceContext_VSSetShader(cx, U.vs_foot, NULL, 0);
		ID3D11DeviceContext_PSSetShader(cx, U.ps_foot, NULL, 0);
		ID3D11DeviceContext_DrawInstanced(cx, 6, (UINT)U.figures, 0, 0);
	}
	/* and the figures */
	ID3D11DeviceContext_IASetInputLayout(cx, U.lay);
	ID3D11DeviceContext_OMSetBlendState(cx, NULL, NULL, ~0u);
	ID3D11DeviceContext_OMSetDepthStencilState(cx, U.dss, 0);
	ID3D11DeviceContext_VSSetShader(cx, U.vs, NULL, 0);
	ID3D11DeviceContext_PSSetShader(cx, U.ps, NULL, 0);
	ID3D11DeviceContext_PSSetShaderResources(cx, 4, 1, &U.shadow);
	ID3D11DeviceContext_PSSetSamplers(cx, 1, 1, &U.cmp);
	for (int k = 0; k < U.n_kinds; k++) {
		const struct unit_mesh *m = &U.k[k].mesh[near_];
		UINT st[2] = {48, sizeof(struct unit_inst)}, of[2] = {0, 0};
		if (!count[k])
			continue;
		ID3D11Buffer *vb[2] = {m->vb, U.inst};
		ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 2, vb, st, of);
		ID3D11DeviceContext_IASetIndexBuffer(cx, m->ib, DXGI_FORMAT_R32_UINT, 0);
		unit_skin(*(ID3D11Device **)(sys + 0x478), cx, &U.k[k], near_);
		struct unit_kind *q = &U.k[k];
		ID3D11ShaderResourceView *srv[3] = {q->skin[near_] ? q->skin[near_] : U.plain, q->relief[near_] ? q->relief[near_] : U.none,
		                                    q->mra[near_] ? q->mra[near_] : U.none};
		ID3D11DeviceContext_PSSetShaderResources(cx, 1, 3, srv);
		ID3D11DeviceContext_DrawIndexedInstanced(cx, (UINT)m->ni, (UINT)count[k], 0, 0, (UINT)(at[k] - count[k]));
	}
	land_back(cx);
	U.sum += U.cpu + land_now() - t0, U.frames++;
	if (!U.logged)
		U.logged = 1, logline("GFX IRoN's units drawn: %d figures, the %s level", any, near_ ? "far" : "near");
	if (U.frames >= 3600) {
		double ms = U.sum / U.frames;
		logline("GFX IRoN's units: %d.%02d ms of processor time a picture", (int)ms, (int)(ms * 100) % 100);
		if (ms > UNIT_BUDGET)
			unit_off("cost too much time");
		U.sum = 0, U.frames = 0;
	}
}
