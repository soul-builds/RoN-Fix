/*
 * gfxbuild.c: new pictures for the game's buildings, with the enhanced landscape only ([display] Buildings=1). Included by gfxland.c.
 *
 * A building of the game is one finished picture (SpriteMethod), painted over what is there in the order from the back to the front, and an invisible
 * rough shape that says how near it is. Only the picture is replaced, at the very moment the game would draw its own:
 *
 *   build_piece  around GraphicPieces::draw_build 0x8E7610: which building is being drawn, and where it stands
 *   build_exec   in place of SpriteMethod::execute 0x91CA30: ours if there is one and it is on the card, or the game's own
 *
 * The order, the invisible shape, clicking, selection, fog and the player's colour stay the game's. Nothing is remembered from one picture to the next except
 * the pictures themselves, so nothing of ours can be left standing when a building is gone.
 *
 * ronfix\build.irb (tools/gfx/buildings/pack.py) holds the pictures, by the names of the game's files without folder and ending: "village_0ma",
 * "village_0ma_snow". One that is missing there stays the game's own. Each is read by a thread of its own when its building is first seen; until then
 * the game's own is drawn. At most one goes to the card per frame.
 *
 * The file can also give a building moving parts (struct build_part): a loop of frames (flag, searchlight), a light, smoke. They are drawn right after its
 * picture, only while it is finished and seen now, and follow from (which building, the game's drawing clock) alone: a paused game stands still, and nothing
 * is kept that could outlive a match, a load or a jump in a recording. The smoke's course is the Age 5 session's (tools/gfx/buildings/age5/motion.h).
 *
 * Damage (reverse/building-damage.md): a picture can name three others of the same building: lightly hurt, badly hurt, its rubble. Which one is drawn follows
 * the steps at which the game itself lets the building burn, asked of the building at every drawing, and only while it is finished and seen now: nothing more
 * is told than the game's own fires tell. When it falls, the badly hurt one sinks into the ground in place of the game's own picture. Its rubble is the only
 * thing noted here: it stays while the game has a ruin of its own at that place, is drawn only while that place is in sight, and fades by the game's clock.
 * A missing picture is no fault: then the whole one stays.
 */
#define BUILD_MAGIC 0x42524C49u /* "ILRB" */
#define BUILD_VERSION 3u
#define BUILD_PICS 2048
#define BUILD_ROOM 4096                   /* pictures, frames and puffs before the card's buffer begins anew */
#define BUILD_PARTS 4096
#define BUILD_NO 0xffffffffu
#define BUILD_FALLS 7                     /* what comes after the game's seven steps of damage (0 to 6) in a part's levels */
#define BUILD_RUINS 64
#define BUILD_RUIN_MS 90000u              /* how long our rubble lies there, by the game's clock */
#define BUILD_RUIN_FADE 30000u
#define BUILD_PUFFS 32                    /* of one chimney at a time */
#define BUILD_IDS 65536                   /* numbers to mark, 4096 for each player: the game counts a player's units from 0 and the buildings from 2000 */
#define BUILD_LEFT 16384                  /* added to a place's x on the screen, which can be left of it */
#define BUILD_CROWD 1200                  /* moving things in one picture before there is only half the smoke */
#define BUILD_MOST (160u << 20)           /* bytes of pictures on the card before the ones not seen for a while go */
#define BUILD_STATES LX(0x00c11d3c)

struct build_tex { UINT fmt, w, h, mips, off, size; };
/* box: left, top (down is positive), width and height, counted from the building's anchor in points at the game's closest zoom step. gain, lift: how the player's
   colour goes on: picture * (colour * gain + lift). flags: 1 = no depth test (as the game does it). hurt: the numbers of its pictures lightly hurt, badly hurt
   and in ruins, or BUILD_NO */
enum { HURT_LIGHT, HURT_HEAVY, HURT_RUBBLE };
struct build_pic { unsigned name; float box[4], gain, lift; UINT flags, hurt[3]; struct build_tex tex[2]; };
/* a moving part of pic, drawn with the pictures in from (a pic of its own, whose name no file of the game has), `cols` x `rows` of them of the same size.
   PART_LOOP   box as above; `frames` of `ms` each, over and over, every building at another point of it
   PART_LIGHT  box; colour a[0..2], added to what is there, breathing between a[3] and 1
   PART_SMOKE  box: the chimney's mouth x, y, a puff's radius there and at the end; a: how far the wind takes it, how far it rises, its shade there and at the end;
               one puff every `ms`, each lives `frames` ms
   PART_FIRE   as PART_LOOP, but added to what is there; a[0..2]: its colour
   levels: at which steps of damage it is there (bit 0: whole ... bit 6: no hits left), bit 7: while the building falls */
enum { PART_LOOP = 1, PART_LIGHT, PART_SMOKE, PART_FIRE };
struct build_part { UINT pic, from, kind, cols, rows, frames, ms, levels; float box[4], a[4]; };
struct build_head { UINT magic, version, size, n_pic, pic_size, pic_off, n_part, part_off; };

enum { BP_NONE, BP_ASKED, BP_READ, BP_CARD, BP_BAD };
static struct {
	struct build_pic pic[BUILD_PICS];
	struct build_part part[BUILD_PARTS];
	unsigned short first[BUILD_PICS], last[BUILD_PICS]; /* a picture's parts lie between these */
	struct { volatile LONG state; unsigned char *mem; ID3D11ShaderResourceView *on[2]; double seen; } at[BUILD_PICS];
	int n, n_part, moving, half;      /* moving: parts drawn in this frame; half: too many of them, less smoke */
	int tried;                        /* tried: 0 the file has not been looked at, 1 it is there, -1 not */
	HANDLE file, wake, thread;
	ID3D11Buffer *vb;
	UINT vb_at, bytes;
	int hooked, sent;                 /* sent: one has gone to the card in this frame */
	int drew, own;                    /* in this frame: drawn new, left to the game */
	int hid, wood, bare;              /* in this frame: buildings with trees in front, those trees; how many the building pointed at has */
	int said, told;
	/* this match: buildings drawn new and those we have no picture of, each counted once; the most drawn new in one picture; when the log hears of it next */
	int met[2], most, next;
	unsigned char mark[2][BUILD_IDS / 8];
} BU;
static int build_want;
static char build_file[MAX_PATH];
static const unsigned char *build_chad;       /* the building the game is drawing */
/* rubble of buildings this player saw fall. unit: world units per step of our pictures */
static struct { float at[3], unit; int pic; unsigned since, tint; } build_ruin[BUILD_RUINS];
static int build_n_ruin;

static unsigned build_word(const WCHAR *s, int n) /* of the file's name alone, small letters */
{
	unsigned h = 2166136261u;
	for (int i = n; i-- > 0;)
		if (s[i] == '\\' || s[i] == '/') {
			s += i + 1, n -= i + 1;
			break;
		}
	for (int i = n; i-- > 0;)
		if (s[i] == '.') {
			n = i;
			break;
		}
	for (int i = 0; i < n; i++)
		h = (h ^ (unsigned)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i])) * 16777619u;
	return h;
}
static int build_tex_ok(const struct build_tex *t, UINT fmt, UINT size)
{
	UINT need = 0;
	if (t->fmt != fmt || t->w < 4 || t->h < 4 || (t->w | t->h) & 3 || t->w > 4096 || t->h > 4096 || !t->mips || t->mips > 12 || (t->w > t->h ? t->w : t->h) >> (t->mips - 1) < 1)
		return 0;
	for (UINT m = 0; m < t->mips; m++) {
		UINT w = t->w >> m, h = t->h >> m;
		need += (((w ? w : 1) + 3) >> 2) * (((h ? h : 1) + 3) >> 2) * 16;
	}
	return t->size == need && t->off <= size && need <= size - t->off;
}
static int build_read(UINT at, void *to, UINT n)
{
	DWORD got = 0;
	return SetFilePointer(BU.file, (LONG)at, NULL, FILE_BEGIN) == at && ReadFile(BU.file, to, n, &got, NULL) && got == n;
}
static DWORD WINAPI build_reader(void *none)
{
	(void)none;
	for (;;) {
		WaitForSingleObject(BU.wake, INFINITE);
		for (int i = 0; i < BU.n; i++) {
			if (BU.at[i].state != BP_ASKED)
				continue;
			const struct build_tex *t = BU.pic[i].tex;
			unsigned char *m = VirtualAlloc(NULL, t[0].size + t[1].size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
			int ok = m && build_read(t[0].off, m, t[0].size) && build_read(t[1].off, m + t[0].size, t[1].size);
			if (!ok && m)
				VirtualFree(m, 0, MEM_RELEASE), m = NULL;
			BU.at[i].mem = m;
			InterlockedExchange(&BU.at[i].state, ok ? BP_READ : BP_BAD);
		}
	}
	return 0;
}
/* the list of the file, once: 1 = it is there and fits this version */
static int build_open(void)
{
	struct build_head h;
	const char *why = NULL;
	if (BU.tried)
		return BU.tried > 0;
	BU.tried = -1;
	BU.file = CreateFileA(build_file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (BU.file == INVALID_HANDLE_VALUE) {
		BU.file = NULL;
		return 0; /* most players have none: nothing to say */
	}
	UINT size = GetFileSize(BU.file, NULL);
	if (size < sizeof h || size > 0x7fffffff || !build_read(0, &h, sizeof h) || h.magic != BUILD_MAGIC || h.version != BUILD_VERSION || h.size != size || h.pic_size != sizeof(struct build_pic) ||
	    !h.n_pic || h.n_pic > BUILD_PICS || h.pic_off > size || h.n_pic * sizeof(struct build_pic) > size - h.pic_off || !build_read(h.pic_off, BU.pic, h.n_pic * sizeof(struct build_pic)))
		why = "is not the file this version of IRoN needs";
	for (UINT i = 0; !why && i < h.n_pic; i++) {
		const struct build_pic *p = &BU.pic[i];
		if (!(p->box[2] > 0 && p->box[2] < 4096 && p->box[3] > 0 && p->box[3] < 4096 && p->box[0] > -4096 && p->box[0] < 4096 && p->box[1] > -4096 && p->box[1] < 4096) || !p->name ||
		    (p->hurt[0] != BUILD_NO && p->hurt[0] >= h.n_pic) || (p->hurt[1] != BUILD_NO && p->hurt[1] >= h.n_pic) || (p->hurt[2] != BUILD_NO && p->hurt[2] >= h.n_pic) ||
		    !build_tex_ok(&p->tex[0], DXGI_FORMAT_BC7_UNORM, size) || !build_tex_ok(&p->tex[1], DXGI_FORMAT_BC5_UNORM, size))
			why = "holds a picture that cannot be right";
	}
	if (!why && (h.n_part > BUILD_PARTS || h.part_off > size || h.n_part * sizeof(struct build_part) > size - h.part_off ||
	             (h.n_part && !build_read(h.part_off, BU.part, h.n_part * sizeof(struct build_part)))))
		why = "is not the file this version of IRoN needs";
	for (UINT i = 0; !why && i < h.n_part; i++) {
		const struct build_part *q = &BU.part[i];
		int ok = q->pic < h.n_pic && q->from < h.n_pic && q->kind >= PART_LOOP && q->kind <= PART_FIRE && q->levels && q->levels < 256 && q->cols && q->rows && q->cols < 256 && q->rows < 256;
		for (int k = 0; k < 4; k++)
			ok = ok && q->box[k] > -4096 && q->box[k] < 4096 && q->a[k] > -4096 && q->a[k] < 4096;
		ok = ok && q->box[2] > 0 && q->box[3] > 0 && ((q->kind != PART_LOOP && q->kind != PART_FIRE) || (q->frames && q->frames <= q->cols * q->rows && q->ms && q->ms <= 60000)) &&
		     (q->kind != PART_SMOKE || (q->ms >= 50 && q->ms <= 60000 && q->frames >= q->ms && q->frames / q->ms < BUILD_PUFFS));
		if (!ok)
			why = "holds a moving part that cannot be right";
		else {
			if (!BU.last[q->pic])
				BU.first[q->pic] = (unsigned short)i;
			BU.last[q->pic] = (unsigned short)(i + 1);
		}
	}
	if (!why) {
		BU.n = (int)h.n_pic, BU.n_part = (int)h.n_part;
		BU.wake = CreateEventA(NULL, FALSE, FALSE, NULL);
		BU.thread = BU.wake ? CreateThread(NULL, 65536, build_reader, NULL, 0, NULL) : NULL;
		if (BU.thread) {
			SetThreadPriority(BU.thread, THREAD_PRIORITY_BELOW_NORMAL);
			BU.tried = 1;
			logline("GFX buildings: %d new pictures", BU.n);
			return 1;
		}
		why = "could not be used: no thread to read it";
	}
	logline("GFX buildings: ronfix\\build.irb %s: the game's own buildings", why);
	CloseHandle(BU.file), BU.file = NULL, BU.n = BU.n_part = 0;
	return 0;
}
static void build_drop(int i)
{
	if (BU.at[i].state != BP_CARD)
		return;
	GFX_REL(BU.at[i].on[0]); GFX_REL(BU.at[i].on[1]);
	BU.bytes -= BU.pic[i].tex[0].size + BU.pic[i].tex[1].size;
	BU.at[i].state = BP_NONE;
}
static void build_release(void) /* the device goes */
{
	for (int i = 0; i < BU.n; i++)
		build_drop(i);
	GFX_REL(BU.vb);
	BU.vb_at = 0;
}
static ID3D11ShaderResourceView *build_texture(const struct build_tex *t, const unsigned char *b)
{
	D3D11_TEXTURE2D_DESC d = {t->w, t->h, t->mips, 1, (DXGI_FORMAT)t->fmt, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
	D3D11_SUBRESOURCE_DATA s[12];
	ID3D11Texture2D *x = NULL;
	ID3D11ShaderResourceView *v = NULL;
	for (UINT m = 0; m < t->mips; m++) {
		UINT w = t->w >> m, h = t->h >> m;
		w = ((w ? w : 1) + 3) >> 2, h = ((h ? h : 1) + 3) >> 2;
		s[m].pSysMem = b, s[m].SysMemPitch = w * 16, s[m].SysMemSlicePitch = 0, b += w * h * 16;
	}
	if (SUCCEEDED(ID3D11Device_CreateTexture2D(L.dev, &d, s, &x)))
		ID3D11Device_CreateShaderResourceView(L.dev, (ID3D11Resource *)x, NULL, &v);
	GFX_REL(x);
	return v;
}
/* 1: it is on the card. Otherwise it is on its way there */
static int build_ready(int i)
{
	LONG s = BU.at[i].state;
	BU.at[i].seen = land_now();
	if (s == BP_CARD)
		return 1;
	if (s == BP_NONE) {
		InterlockedExchange(&BU.at[i].state, BP_ASKED);
		SetEvent(BU.wake);
	}
	if (s != BP_READ || BU.sent)
		return 0;
	const struct build_tex *t = BU.pic[i].tex;
	BU.sent = 1;
	BU.at[i].on[0] = build_texture(&t[0], BU.at[i].mem), BU.at[i].on[1] = build_texture(&t[1], BU.at[i].mem + t[0].size);
	VirtualFree(BU.at[i].mem, 0, MEM_RELEASE), BU.at[i].mem = NULL;
	if (!BU.at[i].on[0] || !BU.at[i].on[1]) {
		GFX_REL(BU.at[i].on[0]); GFX_REL(BU.at[i].on[1]);
		BU.at[i].state = BP_BAD;
		logline("GFX buildings: Direct3D could not make picture %d: that building stays the game's own", i);
		return 0;
	}
	BU.bytes += t[0].size + t[1].size;
	BU.at[i].state = BP_CARD;
	return 1;
}
/* kind 0: the building the game is drawing is drawn new; 1: we have no picture of it */
static void build_count(int kind)
{
	int n = *(const short *)(build_chad + 0xa), id = build_chad[8] * 4096 + n;
	if (n < 0 || n >= 4096 || id >= BUILD_IDS || BU.mark[kind][id >> 3] & 1 << (id & 7))
		return; /* below 0: only shown under the mouse */
	BU.mark[kind][id >> 3] |= (unsigned char)(1 << (id & 7)), BU.met[kind]++;
}
/* another match: what the one before had is said and forgotten */
static void build_match(void)
{
	if (BU.met[0] + BU.met[1])
		logline("GFX buildings: the match before: %d buildings drawn new (at most %d at once), %d without a new picture", BU.met[0], BU.most, BU.met[1]);
	BU.met[0] = BU.met[1] = BU.most = BU.next = BU.said = BU.told = 0;
	land_zero(BU.mark, sizeof BU.mark);
}
/* once per frame, before the game draws units and buildings */
static void build_frame(void)
{
	BU.most = BU.drew > BU.most ? BU.drew : BU.most;
	if (BU.met[0] + BU.met[1] >= (BU.next ? BU.next : 8)) { /* 8, 16, 32 ... */
		BU.next = 2 * (BU.met[0] + BU.met[1]);
		logline("GFX buildings: this match so far: %d buildings drawn new (at most %d at once), %d without a new picture", BU.met[0], BU.most, BU.met[1]);
	}
	if (BU.drew && !BU.said++)
		logline("GFX buildings: drawn new, %d in the first picture", BU.drew);
	if (BU.drew + BU.own && BU.told < 600 && ++BU.told == 600) /* once, for a player's report */
		logline("GFX buildings: in view %d drawn new, %d the game's own; %u MB of pictures; %d trees in front of %d of them", BU.drew, BU.own, BU.bytes >> 20, BU.wood, BU.hid);
	BU.half = BU.moving > (BU.half ? BUILD_CROWD / 3 : BUILD_CROWD);
	BU.sent = BU.drew = BU.own = BU.moving = BU.hid = BU.wood = BU.bare = 0;
	if (BU.bytes > BUILD_MOST) { /* the one not seen for the longest time */
		int k = -1;
		for (int i = 0; i < BU.n; i++)
			if (BU.at[i].state == BP_CARD && (k < 0 || BU.at[i].seen < BU.at[k].seen))
				k = i;
		if (k >= 0 && land_now() - BU.at[k].seen > 5000)
			build_drop(k);
	}
}

static unsigned build_ms(void) /* the game's clock, as its own drawing has it */
{
	const unsigned char *game = LP(LX(0x00c061ec), 0);
	return game ? (unsigned)LI(game, 0x550) * 200u / 3 + (unsigned)LI(game, 0x84c) : 0;
}
/* The game's own step of damage of the building it is drawing, 0 (whole) to 6: ObjectData::health_level, which Wall::inc_time asks for the fires. It only
   reads. Anything that is not as expected: 0. Only to be asked for one that is finished and seen now */
static int build_level(void)
{
	int who = build_chad[8], id = *(const short *)(build_chad + 0xa);
	if (who > 15 || id < 0 || id >= 4096) /* the buildings are counted from 2000 */
		return 0;
	unsigned char **list = *(unsigned char ***)(LX(0x00c0ab84) + who * 28), *o = list ? list[id] : NULL;
	if (!o || o[9] != who || *(short *)(o + 0xa) != id || !(o[8] & 4)) /* & 4: finished */
		return 0;
	unsigned char *f = LP(LP(o, 0), 0x118);
	if (f != LX(0x006534b0))
		return 0;
	int l = ((int(__attribute__((thiscall)) *)(void *))(void *)f)(o);
	return l < 0 || l > 6 ? 0 : l;
}
/* which picture shows building i at a step of damage; whole: the one that is always right */
static int build_hurt(int i, int level)
{
	const UINT *h = BU.pic[i].hurt;
	UINT k = level < 2 ? BUILD_NO : level > 2 && h[HURT_HEAVY] != BUILD_NO ? h[HURT_HEAVY] : h[HURT_LIGHT];
	return k == BUILD_NO ? i : (int)k;
}
static void build_forget(void) { build_n_ruin = 0; } /* another match, a saved game, a jump back */
/* is there still a ruin of the game's own? Doober's list of what lies where buildings stood: their places in tiles, left right, top bottom */
static int build_ruin_there(const float *at)
{
	int n = LI(LX(0x00eafef8), 0), x = (int)at[0] / 192, y = (int)at[1] / 192;
	const short *r = (const short *)LP(LX(0x00eaff04), 0);
	for (int i = 0; r && i < n && i < 20000; i++, r += 4)
		if (x >= r[0] && x < r[1] && y >= r[2] && y < r[3])
			return 1;
	return 0;
}
/* building i is falling: its rubble shows as it sinks. drop: how deep it is, in world units; s: pixels per step of the picture */
static void build_note(int i, float drop, float s, unsigned tint)
{
	const float *p = (const float *)(build_chad + 0x2c);
	if (BU.pic[i].hurt[HURT_RUBBLE] == BUILD_NO || !(land_px > 0) || !build_ruin_there(p))
		return;
	for (int k = 0; k < build_n_ruin; k++)
		if (build_ruin[k].at[0] == p[0] && build_ruin[k].at[1] == p[1])
			return;
	int k = build_n_ruin < BUILD_RUINS ? build_n_ruin++ : 0; /* full: the oldest goes */
	if (!k && build_n_ruin == BUILD_RUINS) {
		for (int j = 1; j < BUILD_RUINS; j++)
			build_ruin[j - 1] = build_ruin[j];
		k = BUILD_RUINS - 1;
	}
	build_ruin[k].at[0] = p[0], build_ruin[k].at[1] = p[1], build_ruin[k].at[2] = p[2] + drop, build_ruin[k].unit = s / land_px;
	build_ruin[k].pic = (int)BU.pic[i].hurt[HURT_RUBBLE], build_ruin[k].since = build_ms(), build_ruin[k].tint = tint | 0xff000000u;
}
/* what is left of the ruins now; see[k]: how much of number k is to be seen (0: out of sight, but still there) */
static int build_ruins_now(unsigned now, float *see)
{
	int n = 0;
	for (int k = 0; k < build_n_ruin; k++) {
		unsigned age = now - build_ruin[k].since; /* huge when the clock went back */
		if (age >= BUILD_RUIN_MS || !build_ruin_there(build_ruin[k].at))
			continue;
		build_ruin[n] = build_ruin[k];
		see[n++] = land_light(build_ruin[k].at) < .9f ? 0 : BUILD_RUIN_MS - age >= BUILD_RUIN_FADE ? 1 : (float)(BUILD_RUIN_MS - age) / BUILD_RUIN_FADE;
	}
	return build_n_ruin = n;
}

/* which of ours the game's picture is; -1: none */
static int build_which(const unsigned char *rd)
{
	const unsigned char *pk = LP(rd, 0x44), *bd = LP(rd, 0x98), *sp = pk ? LP(pk, 8) : NULL, *s;
	const WCHAR *w;
	if (!sp || !bd || !(LF(bd, 0x14) > 0) || !(LF(bd, 0x18) > 0))
		return -1;
	s = sp + 0x5c, w = (const WCHAR *)LP(s, 0);
	if (w && !(s[10] & 1))
		w = *(const WCHAR *const *)w;
	int n = *(const unsigned short *)(s + 8);
	if (!w || !n || n > 260)
		return -1;
	unsigned h = build_word(w + *(const unsigned short *)(s + 6), n);
	for (int i = 0; i < BU.n; i++)
		if (BU.pic[i].name == h)
			return i;
	return -1;
}

/* what is changed on the card for one building, and put back */
static struct {
	ID3D11RasterizerState *rs;
	ID3D11BlendState *bs;
	float bf[4];
	UINT bm, sr, st, of;
	ID3D11DepthStencilState *dss;
	ID3D11InputLayout *il;
	ID3D11Buffer *vb, *vcb, *pcb;
	D3D11_PRIMITIVE_TOPOLOGY tp;
	ID3D11VertexShader *vs;
	ID3D11PixelShader *ps;
	ID3D11GeometryShader *gs;
	ID3D11ShaderResourceView *r[2];
	ID3D11SamplerState *ss;
} BS;
static void build_save(ID3D11DeviceContext *cx)
{
	land_zero(&BS, sizeof BS);
	ID3D11DeviceContext_RSGetState(cx, &BS.rs);
	ID3D11DeviceContext_OMGetBlendState(cx, &BS.bs, BS.bf, &BS.bm);
	ID3D11DeviceContext_OMGetDepthStencilState(cx, &BS.dss, &BS.sr);
	ID3D11DeviceContext_IAGetInputLayout(cx, &BS.il);
	ID3D11DeviceContext_IAGetVertexBuffers(cx, 0, 1, &BS.vb, &BS.st, &BS.of);
	ID3D11DeviceContext_IAGetPrimitiveTopology(cx, &BS.tp);
	ID3D11DeviceContext_VSGetShader(cx, &BS.vs, NULL, NULL);
	ID3D11DeviceContext_PSGetShader(cx, &BS.ps, NULL, NULL);
	ID3D11DeviceContext_GSGetShader(cx, &BS.gs, NULL, NULL);
	ID3D11DeviceContext_VSGetConstantBuffers(cx, 0, 1, &BS.vcb);
	ID3D11DeviceContext_PSGetConstantBuffers(cx, 0, 1, &BS.pcb);
	ID3D11DeviceContext_PSGetShaderResources(cx, 4, 2, BS.r);
	ID3D11DeviceContext_PSGetSamplers(cx, 2, 1, &BS.ss);
}
static void build_back(ID3D11DeviceContext *cx)
{
	ID3D11DeviceContext_RSSetState(cx, BS.rs);
	ID3D11DeviceContext_OMSetBlendState(cx, BS.bs, BS.bf, BS.bm);
	ID3D11DeviceContext_OMSetDepthStencilState(cx, BS.dss, BS.sr);
	ID3D11DeviceContext_IASetInputLayout(cx, BS.il);
	ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 1, &BS.vb, &BS.st, &BS.of);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, BS.tp);
	ID3D11DeviceContext_VSSetShader(cx, BS.vs, NULL, 0);
	ID3D11DeviceContext_PSSetShader(cx, BS.ps, NULL, 0);
	ID3D11DeviceContext_GSSetShader(cx, BS.gs, NULL, 0);
	ID3D11DeviceContext_VSSetConstantBuffers(cx, 0, 1, &BS.vcb);
	ID3D11DeviceContext_PSSetConstantBuffers(cx, 0, 1, &BS.pcb);
	ID3D11DeviceContext_PSSetShaderResources(cx, 4, 2, BS.r);
	ID3D11DeviceContext_PSSetSamplers(cx, 2, 1, &BS.ss);
	GFX_REL(BS.rs); GFX_REL(BS.bs); GFX_REL(BS.dss); GFX_REL(BS.il); GFX_REL(BS.vb); GFX_REL(BS.vs); GFX_REL(BS.ps); GFX_REL(BS.gs);
	GFX_REL(BS.vcb); GFX_REL(BS.pcb); GFX_REL(BS.r[0]); GFX_REL(BS.r[1]); GFX_REL(BS.ss);
}
/* what the game adds to every one of its pictures when it loads them, before the player's colour and the lifting: the landscape's own tint (LIGHTING tint_red, _green, _blue
   in its Data\\tilesets.xml; 38, 29, 0 in a desert, 18, 18, 0 on green land, bluish in the snow). GraphicPieces +0xF54, set from the landscape's record +0x604 at 0x87B101; white there:
   none. As one number, red + 256 green + 65536 blue */
static float build_tinge(void)
{
	const unsigned char *gp = LP(LX(0x00c06214), 0), *t = gp + 0xf54;
	if (!gp || t[0] > 96 || t[1] > 96 || t[2] > 96) /* the game's own go up to 38 */
		return 0;
	return (float)(t[0] | t[1] << 8 | t[2] << 16);
}
/* what the shader gets for one building: where in clip space, how near, which colours. method: the game's own record of how it would draw */
static int build_place(struct land_inst *e, const struct build_pic *p, const unsigned char *method, const unsigned char *rd, const D3D11_VIEWPORT *vp, int deep)
{
	const unsigned char *bd = LP(rd, 0x98), *states = LP(BUILD_STATES, 0);
	float s = LF(bd, 0x14) / LF(bd, 0x18), x = (float)LI(bd, 0xc), y = (float)LI(bd, 0x10), box[4];
	if (!states || !(vp->Width > 0) || !(vp->Height > 0))
		return 0;
	box[0] = x + p->box[0] * s, box[1] = y + p->box[1] * s, box[2] = box[0] + p->box[2] * s, box[3] = box[1] + p->box[3] * s;
	if (box[2] < vp->TopLeftX || box[3] < vp->TopLeftY || box[0] > vp->TopLeftX + vp->Width || box[1] > vp->TopLeftY + vp->Height)
		return -1; /* nothing of it in the picture */
	for (int k = 0; k < 4; k++)
		e->at[k] = k & 1 ? 1 - (box[k] - vp->TopLeftY) / vp->Height * 2 : (box[k] - vp->TopLeftX) / vp->Width * 2 - 1;
	/* the depth of the place it stands on; how much nearer the ground is per step down the picture. deep 0: over everything, as the game does it */
	float sunk = LF(bd, 0x20) > 1 ? LF(bd, 0x20) : 0; /* a falling one is drawn lower, but it still stands where it stood */
	e->size[0] = 0, e->size[1] = 1 - (y - sunk - vp->TopLeftY) / vp->Height * 2, e->size[2] = 0, e->size[3] = 0;
	if (deep) {
		float per = land_cb.pr[2] / land_cb.pc[0];
		e->size[0] = ((land_dot(land_cb.v2, (const float *)(build_chad + 0x2c)) + land_cb.v2[3]) * land_cb.pr[2] + land_cb.pr[3]) / land_cb.pc[0];
		e->size[2] = land_cb.pc[0] / land_cb.pr[1] * 1.732f * per, e->size[3] = per;
	}
	e->frame[0] = p->gain, e->frame[1] = p->lift;
	e->frame[2] = LP(method, 0xc) == LP(states, 0x64) ? 1.f : 0.f; /* the game's way to show one that is pointed at: all of it in one colour, without shadow */
	e->frame[3] = 0;
	const unsigned char *grey = LP(states, 0x68) + 0x5c; /* white, or grey for one that is only remembered */
	for (int c = 0; c < 3; c++)
		e->shade[c] = (float)grey[c] / 255;
	e->shade[3] = build_tinge();
	e->tint = *(const unsigned *)(bd + 0x1c), e->bark = 0;
	return 1;
}
static unsigned build_hash(unsigned x)
{
	x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
	return x ^ (x >> 16);
}
static float build_unit(unsigned x) { return (float)(build_hash(x) >> 8) / 16777216.f; }
static float build_wave(float t) /* a sine, near enough; t: whole turns */
{
	t -= (float)(int)t;
	float h = t < .5f ? t * 2 : t * 2 - 1, y = 4 * h * (1 - h);
	return t < .5f ? y : -y;
}
/* the moving parts of one kind for one building -> how many of e were filled. base: its picture as placed; s: pixels per unit; x, y: its anchor in the picture */
static int build_moves(struct land_inst *e, const struct build_part *q, const struct land_inst *base, const D3D11_VIEWPORT *vp, float x, float y, float s, unsigned who, unsigned ms, int half)
{
	int n = 0, first = 0, last = 0;
	if (q->kind == PART_SMOKE) {
		if (q->box[3] * s < 2)
			return 0;
		last = (int)(q->frames / q->ms);
	} else if ((q->box[2] > q->box[3] ? q->box[2] : q->box[3]) * s < 4)
		return 0; /* too small to be seen moving */
	unsigned seed = build_hash(who * 16 + (unsigned)(q - BU.part) % 16 + 1), len = q->kind == PART_LOOP || q->kind == PART_FIRE ? q->frames * q->ms : q->kind == PART_SMOKE ? q->ms * 24 : 24000;
	unsigned t = ms % len + seed % len;
	for (int back = last; back >= first; back--) {
		float b[4] = {q->box[0], q->box[1], q->box[0] + q->box[2], q->box[1] + q->box[3]}, shade = 1, see = 1;
		unsigned cell = 0;
		if (q->kind == PART_LOOP || q->kind == PART_FIRE)
			cell = t % len / q->ms;
		else if (q->kind == PART_LIGHT) {
			float w = .5f + .32f * build_wave((float)(t % len) / 3000) + .18f * build_wave((float)(t % len) / 375);
			see = q->a[3] + (1 - q->a[3]) * (w < 0 ? 0 : w > 1 ? 1 : w);
		} else { /* one puff: up fast while it is hot, then over with the wind, wider and thinner */
			unsigned k = (ms + seed % len) / q->ms;
			if ((unsigned)back > k)
				continue;
			k -= (unsigned)back;
			unsigned age = (ms + seed % len) - k * q->ms, h = seed ^ k % 24 * 2654435761u;
			if (age >= q->frames || (half && k & 1))
				continue;
			float a = (float)age / (float)q->frames, up = 1 - (1 - a) * (1 - a);
			float r = q->box[2] + (q->box[3] - q->box[2]) * a * (.8f + .4f * build_unit(h + 2));
			float cx = q->box[0] + q->a[0] * a * a + (build_unit(h) - .5f) * 9 * a + 5 * build_wave((float)(k % 24) / 24) * a;
			float cy = q->box[1] - q->a[1] * up + (build_unit(h + 1) - .5f) * 8 * a;
			b[0] = cx - r, b[1] = cy - r, b[2] = cx + r, b[3] = cy + r;
			see = (a < .08f ? a / .08f : 1) * (1 - a) * (half ? .8f : .62f), shade = q->a[2] + (q->a[3] - q->a[2]) * a + .08f * build_unit(h + 3);
			cell = build_hash(h + 4) % (q->cols * q->rows);
		}
		struct land_inst *o = &e[n++];
		*o = *base, o->frame[3] = 0; /* never cut off */
		for (int k = 0; k < 4; k++)
			o->at[k] = k & 1 ? 1 - (y + b[k] * s - vp->TopLeftY) / vp->Height * 2 : (x + b[k] * s - vp->TopLeftX) / vp->Width * 2 - 1;
		o->shade[0] *= shade, o->shade[1] *= shade, o->shade[2] *= shade;
		if (q->kind != PART_LOOP)
			o->shade[3] = 0; /* smoke and light are not the game's pictures */
		if (q->kind == PART_LIGHT)
			o->frame[2] = -1, o->shade[0] = q->a[0] * see, o->shade[1] = q->a[1] * see, o->shade[2] = q->a[2] * see;
		else if (q->kind == PART_FIRE)
			o->frame[2] = -1, o->shade[0] = q->a[0], o->shade[1] = q->a[1], o->shade[2] = q->a[2];
		else
			o->tint = (base->tint & 0xffffff) | (unsigned)(see * 255 + .5f) << 24;
		o->bark = cell % q->cols | cell / q->cols << 8 | q->cols << 16 | q->rows << 24;
	}
	return n;
}
/* e -> the card's buffer; where they begin there, -1: no room to be had */
static int build_put(ID3D11DeviceContext *cx, const struct land_inst *e, int n)
{
	D3D11_MAPPED_SUBRESOURCE m;
	if (BU.vb_at + n > BUILD_ROOM)
		BU.vb_at = 0;
	if (FAILED(ID3D11DeviceContext_Map(cx, (ID3D11Resource *)BU.vb, 0, BU.vb_at ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &m)))
		return -1;
	for (int i = 0; i < n; i++)
		((struct land_inst *)m.pData)[BU.vb_at + i] = e[i];
	ID3D11DeviceContext_Unmap(cx, (ID3D11Resource *)BU.vb, 0);
	BU.vb_at += n;
	return (int)BU.vb_at - n;
}
/* drawn in the game's full light: neither pointed at nor only remembered */
static int build_white(const unsigned char *method)
{
	const unsigned char *states = LP(BUILD_STATES, 0), *grey = states ? LP(states, 0x68) + 0x5c : NULL;
	return grey && LP(method, 0xc) != LP(states, 0x64) && grey[0] + grey[1] + grey[2] > 739;
}
/* finished and seen now: not the picture under the mouse before it is built, not one the player only remembers, none half see-through */
static int build_now(const unsigned char *method, const unsigned char *rd)
{
	return build_chad && *(const short *)(build_chad + 0xa) >= 0 && LP(rd, 0x98)[0x1f] == 255 && build_white(method);
}
/* our own way to draw, until build_back */
static void build_state(ID3D11DeviceContext *cx, int deep)
{
	UINT st = sizeof(struct land_inst), zero = 0;
	build_save(cx);
	ID3D11DeviceContext_RSSetState(cx, L.r_none);
	ID3D11DeviceContext_OMSetBlendState(cx, L.b_over, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, deep ? L.d_look : L.d_off, 0);
	ID3D11DeviceContext_IASetInputLayout(cx, L.lay_tree), ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 1, &BU.vb, &st, &zero);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VBUILD], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PBUILD - LS_PTREE], NULL, 0), ID3D11DeviceContext_GSSetShader(cx, NULL, NULL, 0);
	ID3D11DeviceContext_VSSetConstantBuffers(cx, 0, 1, &L.cb), ID3D11DeviceContext_PSSetConstantBuffers(cx, 0, 1, &L.cb);
	ID3D11DeviceContext_PSSetSamplers(cx, 2, 1, &L.s_clamp);
}
static void build_one(ID3D11DeviceContext *cx, int pic, int n, int at)
{
	ID3D11DeviceContext_PSSetShaderResources(cx, 4, 2, BU.at[pic].on);
	ID3D11DeviceContext_DrawInstanced(cx, 4, (UINT)n, 0, (UINT)at);
}
/* the cut of a falling building, as SpriteMethod::execute has it: a V along the front edges of its place, for the shader in pixels */
static float build_cut(struct land_inst *e, const unsigned char *rd)
{
	const unsigned char *bd = LP(rd, 0x98), *pk = LP(rd, 0x44);
	float cut = LF(bd, 0x20), s = LF(bd, 0x14) / LF(bd, 0x18);
	int x = LI(bd, 0xc) + BUILD_LEFT;
	e->bark = x < 0 ? 0 : x > 0xffff ? 0xffff : (unsigned)x; /* in the place of a moving part's cell; shade[3] is the landscape's tinge */
	e->frame[3] = (float)LI(bd, 0x10) - cut + (float)LI(pk, 0x10) * s * .5f;
	if (e->frame[3] == 0)
		e->frame[3] = .5f; /* 0 means: whole */
	return cut;
}
/* how much of the dust is to be seen: it comes at once and is gone when the building is. gone: how much of it is in the ground */
static float build_dust(float gone)
{
	float a = gone * 9, b = (1 - gone) * 2.5f;
	a = a < b ? a : b;
	return a < 0 ? 0 : a > 1 ? 1 : a;
}
/* i: the building's picture; show: the one drawn; level: which of its parts are there, below 0: none */
static int build_draw(int i, int show, int level, const unsigned char *method, const unsigned char *rd)
{
	unsigned char *sys = land_sys();
	ID3D11DeviceContext *cx = sys ? *(ID3D11DeviceContext **)(sys + 0x47c) : NULL;
	D3D11_VIEWPORT vp[2];
	struct land_inst e;
	UINT n = 2;
	if (!cx || *(ID3D11Device **)(sys + 0x478) != L.dev)
		return 0;
	if (!BU.vb && !(BU.vb = land_buf(BUILD_ROOM * sizeof e, D3D11_BIND_VERTEX_BUFFER, 1, NULL)))
		return 0;
	land_flush();
	ID3D11DeviceContext_RSGetViewports(cx, &n, vp);
	int deep = build_chad && land_began && !(BU.pic[show].flags & 1);
	int in = n ? build_place(&e, &BU.pic[show], method, rd, &vp[0], deep) : 0;
	if (in <= 0)
		return in < 0;
	const unsigned char *bd = LP(rd, 0x98);
	float s = LF(bd, 0x14) / LF(bd, 0x18), dust = 1, cut = 0;
	unsigned who = build_chad[8] * 4096u + (unsigned)*(const short *)(build_chad + 0xa);
	if (level == BUILD_FALLS) { /* it has no number any more */
		cut = build_cut(&e, rd), dust = build_dust(cut / (-BU.pic[i].box[1] * s + 1));
		who = (unsigned)LF(build_chad, 0x2c) * 31u + (unsigned)LF(build_chad, 0x30);
	}
	int at = build_put(cx, &e, 1);
	if (at < 0)
		return 0;
	build_state(cx, deep);
	build_one(cx, show, 1, at);
	for (int k = BU.first[i]; level >= 0 && k < BU.last[i]; k++) {
		static struct land_inst many[BUILD_PUFFS + 1];
		const struct build_part *q = &BU.part[k];
		if (q->pic != (UINT)i || !(q->levels >> level & 1) || !build_ready((int)q->from))
			continue;
		int c = build_moves(many, q, &e, &vp[0], (float)LI(bd, 0xc), (float)LI(bd, 0x10) - cut, s, who, build_ms(), BU.half);
		for (int j = 0; j < c && level == BUILD_FALLS; j++) /* dust is the colour of earth */
			many[j].shade[1] *= .90f, many[j].shade[2] *= .74f, many[j].tint = (many[j].tint & 0xffffff) | (unsigned)((float)(many[j].tint >> 24) * dust) << 24;
		if (c <= 0 || (at = build_put(cx, many, c)) < 0)
			continue;
		build_one(cx, (int)q->from, c, at);
		BU.moving += c;
	}
	build_back(cx);
	return 1;
}
/* the rubble, on the finished ground before trees, units and buildings */
static int build_ruin_place(struct land_inst *e, int k, float see)
{
	const struct build_pic *p = &BU.pic[build_ruin[k].pic];
	const float *at = build_ruin[k].at;
	float s = build_ruin[k].unit * land_px * 2, x = (land_dot(land_cb.v0, at) + land_cb.v0[3]) * land_cb.pr[0] / land_cb.pc[0], y = (land_dot(land_cb.v1, at) + land_cb.v1[3]) * land_cb.pr[1] / land_cb.pc[0];
	float w = s / land_cb.pc[1], h = s / land_cb.pc[2], per = land_cb.pr[2] / land_cb.pc[0];
	land_zero(e, sizeof *e);
	e->at[0] = x + p->box[0] * w, e->at[1] = y - p->box[1] * h, e->at[2] = e->at[0] + p->box[2] * w, e->at[3] = e->at[1] - p->box[3] * h;
	if (e->at[2] < -1 || e->at[0] > 1 || e->at[1] < -1 || e->at[3] > 1)
		return 0;
	e->size[0] = ((land_dot(land_cb.v2, at) + land_cb.v2[3]) * land_cb.pr[2] + land_cb.pr[3]) / land_cb.pc[0], e->size[1] = y;
	e->size[2] = land_cb.pc[0] / land_cb.pr[1] * 1.732f * per, e->size[3] = per;
	e->frame[0] = p->gain, e->frame[1] = p->lift, e->shade[0] = e->shade[1] = e->shade[2] = 1;
	e->tint = (build_ruin[k].tint & 0xffffff) | (unsigned)(see * 255 + .5f) << 24;
	return 1;
}
static void build_ruins(void)
{
	static float see[BUILD_RUINS];
	unsigned char *sys = land_sys();
	ID3D11DeviceContext *cx = sys ? *(ID3D11DeviceContext **)(sys + 0x47c) : NULL;
	struct land_inst e;
	int n = build_n_ruin && cx && BU.vb && BU.hooked == 1 && build_want ? build_ruins_now(build_ms(), see) : 0, on = 0;
	for (int k = 0; k < n; k++) {
		int at;
		if (see[k] <= 0 || !build_ruin_place(&e, k, see[k]) || !build_ready(build_ruin[k].pic) || (at = build_put(cx, &e, 1)) < 0)
			continue;
		if (!on++)
			build_state(cx, 1);
		build_one(cx, build_ruin[k].pic, 1, at);
	}
	if (on)
		build_back(cx);
}

/* ---- the trees in front of a building. The game paints a building over everything that is there already, and in our landscape the trees are: without this they stood behind every
   building, also those in front of it (the user, 26 December 2026). Hiding the building by the depth picture would hide it behind sloping ground too; so the trees whose foot stands on
   the near side of its plot are drawn a second time, right after it. For the game's own buildings as well as for ours. */
#define BUILD_WOOD 96
/* mid: the middle of its plot, half: half its side -> is what stands at `at` in front of it? */
static int build_front(const float *at, const float *mid, float half)
{
	float a = (at[0] - mid[0]) * (land_cb.v2[0] > 0 ? -1.f : 1.f), b = (at[1] - mid[1]) * (land_cb.v2[1] > 0 ? -1.f : 1.f); /* how much nearer to us than its middle, along the two sides */
	return (a >= half * .8f || b >= half * .8f) && a + b > 0;
}
/* -> how many trees stand in front of it and over it in the picture; which, the farthest first */
static int build_wood(short *which, const float *mid, float half)
{
	static float far_[BUILD_WOOD];
	float u = land_dot(land_cb.v0, mid), v = land_dot(land_cb.v1, mid), side = half * 1.5f + 40, low = v - half * .75f - 60, high = v + half * .75f + (half > 200 ? half * 2 : 400);
	int n = 0, r = (int)((half + 1400) / 1024) + 1, cx = (int)mid[0] >> 10, cy = (int)mid[1] >> 10;
	for (int sx = cx - r; sx <= cx + r; sx++)
		for (int sy = cy - r; sy <= cy + r; sy++)
			for (int i = land_cell[(sx & 63) * 64 + (sy & 63)]; i >= 0 && i < land_n; i = land_near_by[i]) {
				const float *f = land_pics[land_tr[i].pic].frame, *at = land_tr[i].at;
				if (!build_front(at, mid, half))
					continue;
				float x = land_dot(land_cb.v0, at) + f[0] * land_tr[i].s, y = land_dot(land_cb.v1, at) + f[1] * land_tr[i].sz;
				if (x > u + side || x + f[2] * land_tr[i].s < u - side || y > high || y + f[2] * land_tr[i].sz < low)
					continue;
				float z = land_dot(land_cb.v2, at);
				int k = n < BUILD_WOOD ? n++ : BUILD_WOOD - 1; /* more than there is room for: the nearest are left out, they reach up to it least */
				if (k == BUILD_WOOD - 1 && n == BUILD_WOOD && which[k] >= 0 && far_[k] >= z)
					continue;
				for (; k > 0 && far_[k - 1] < z; k--)
					far_[k] = far_[k - 1], which[k] = which[k - 1];
				far_[k] = z, which[k] = (short)i;
			}
	return n;
}
/* is it the building under the mouse? The game finds out which before every picture (Console, 0x7CEF20) and keeps it in its MouseOver: kind +4 (bit 4 = something of a player's),
   whose +0x4C, which +0x58. Asked as its own MouseOver::is_over_object 0x7D2E10 does */
static int build_pointed(void)
{
	const unsigned char *m = LP(LX(0x00c06230), 0);
	return m && (m[4] & 4) && LI(m, 0x58) == *(const short *)(build_chad + 0xa) && LI(m, 0x4c) == build_chad[8];
}
static short build_bare[BUILD_WOOD]; /* the trees in front of the building pointed at, in this picture: a neighbour drawn after it must not bring them back */
static void build_trees(const unsigned char *method, const unsigned char *rd)
{
	static struct land_inst e[BUILD_WOOD];
	static short which[BUILD_WOOD];
	unsigned char *sys = land_sys();
	ID3D11DeviceContext *cx = sys ? *(ID3D11DeviceContext **)(sys + 0x47c) : NULL;
	const unsigned char *bd = LP(rd, 0x98), *states = LP(BUILD_STATES, 0);
	if (!cx || !bd || !states || *(ID3D11Device **)(sys + 0x478) != L.dev || !land_n || !land_began || !land_own_trees())
		return;
	if (*(const short *)(build_chad + 0xa) < 0 || LP(method, 0xc) == LP(states, 0x64)) /* one still to be placed: the player wants to see all of it */
		return;
	int wide = LI(bd, 0x2c); /* in tiles; the game draws at the plot's corner */
	if (wide < 0 || wide > 16)
		return;
	const float *p = (const float *)(build_chad + 0x2c);
	float half = (float)(wide ? wide : 1) * 96, mid[3] = {p[0] + (float)wide * 96, p[1] + (float)wide * 96, p[2]};
	((volatile short *)which)[BUILD_WOOD - 1] = -1;
	int n = build_wood(which, mid, half), at, left = 0;
	if (build_pointed()) { /* the player wants to see all of it */
		for (int k = 0; k < n; k++)
			((volatile short *)build_bare)[k] = which[k];
		BU.bare = n;
		return;
	}
	for (int k = 0; k < n && BU.bare; k++) {
		int j = 0;
		while (j < BU.bare && build_bare[j] != which[k])
			j++;
		if (j == BU.bare)
			which[left++] = which[k];
	}
	n = BU.bare ? left : n;
	if (!n || (!BU.vb && !(BU.vb = land_buf(BUILD_ROOM * sizeof e[0], D3D11_BIND_VERTEX_BUFFER, 1, NULL))))
		return;
	for (int k = 0; k < n; k++)
		land_fill(&e[k], which[k]);
	land_flush(); /* the building itself first */
	if ((at = build_put(cx, e, n)) < 0)
		return;
	UINT st = sizeof e[0], zero = 0;
	ID3D11ShaderResourceView *was[10] = {0}, *now[10] = {0};
	build_save(cx);
	ID3D11DeviceContext_PSGetShaderResources(cx, 0, 10, was);
	now[0] = L.map, now[5] = L.tex[LX_LEAF], now[6] = L.tex[LX_BARK], now[9] = L.tex[LX_NEAR];
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 10, now), ID3D11DeviceContext_PSSetSamplers(cx, 2, 1, &L.s_clamp);
	ID3D11DeviceContext_RSSetState(cx, L.r_none);
	ID3D11DeviceContext_OMSetBlendState(cx, L.b_tree, NULL, ~0u), ID3D11DeviceContext_OMSetDepthStencilState(cx, L.d_look, 0); /* as near as it is there already, or nearer */
	ID3D11DeviceContext_IASetInputLayout(cx, L.lay_tree), ID3D11DeviceContext_IASetVertexBuffers(cx, 0, 1, &BU.vb, &st, &zero);
	ID3D11DeviceContext_IASetPrimitiveTopology(cx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ID3D11DeviceContext_VSSetShader(cx, L.vs[LS_VTREE], NULL, 0), ID3D11DeviceContext_PSSetShader(cx, L.ps[LS_PTREE - LS_PTREE], NULL, 0), ID3D11DeviceContext_GSSetShader(cx, NULL, NULL, 0);
	ID3D11DeviceContext_VSSetConstantBuffers(cx, 0, 1, &L.cb), ID3D11DeviceContext_PSSetConstantBuffers(cx, 0, 1, &L.cb);
	ID3D11DeviceContext_DrawInstanced(cx, 4, (UINT)n, 0, (UINT)at);
	ID3D11DeviceContext_PSSetShaderResources(cx, 0, 10, was);
	for (int k = 0; k < 10; k++)
		GFX_REL(was[k]);
	build_back(cx);
	BU.hid++, BU.wood += n;
}

/* ---- the hooks */
static int(__attribute__((thiscall)) *build_piece_orig)(void *, void *, void *);
static int(__attribute__((thiscall)) *build_exec_orig)(void *, void *);
static int __attribute__((fastcall)) build_piece(void *gp, int edx, void *chad, void *rd)
{
	const unsigned char *was = build_chad;
	(void)edx;
	build_chad = chad;
	int r = build_piece_orig(gp, chad, rd);
	build_chad = was;
	return r;
}
static int __attribute__((fastcall)) build_exec(void *method, int edx, void *rd)
{
	(void)edx;
	/* the last: another scene (Conquer the World's map), or a picture our pass had no part in */
	if (build_chad && rd && land_on() && land_easy < LAND_OFF && land_now() - land_seen_t < 1000) {
		int i = build_want && BU.n ? build_which(rd) : -1, level = -1, show = i;
		if (i >= 0 && LF(LP(rd, 0x98), 0x20) > 1) { /* it falls, and is cut off below */
			const unsigned char *bd = LP(rd, 0x98), *gp = LP(LX(0x00c06214), 0);
			level = BUILD_FALLS, show = build_hurt(i, 5);
			if (gp && build_white(method))
				build_note(i, (float)LI(gp, 0x858), LF(bd, 0x14) / LF(bd, 0x18), *(const unsigned *)(bd + 0x1c));
		} else if (i >= 0 && build_now(method, rd))
			level = build_level(), show = build_hurt(i, level);
		if (show != i && !build_ready(show))
			show = i; /* not on the card yet: the whole one until then */
		if (i >= 0 && build_ready(show) && build_draw(i, show, level, method, rd)) {
			BU.drew++, build_count(0), looks_now.build++;
			build_trees(method, rd);
			return 0;
		}
		if (i < 0 && BU.n)
			build_count(1);
		BU.own++, looks_now.build_own++;
		int r = build_exec_orig(method, rd);
		build_trees(method, rd);
		return r;
	}
	return build_exec_orig(method, rd);
}
/* both or none; once, with the landscape's. Without them only the buildings stay the game's own */
static void build_hook(void)
{
	static const struct { DWORD at; const char *is; int n; } h[2] = {{0x008e7610, "538bdc83ec08", 6}, {0x0091ca30, "558bec6aff68", 5}};
	void *to[2] = {(void *)build_piece, (void *)build_exec}, **orig[2] = {(void **)&build_piece_orig, (void **)&build_exec_orig};
	DWORD old;
	if (BU.hooked || !exe_ok)
		return;
	if (build_want)
		build_open(); /* without new pictures the trees in front of the game's own buildings are still ours to put right */
	BU.hooked = -1;
	for (int i = 0; i < 2; i++)
		if (!bytes_are(LX(h[i].at), h[i].is)) {
			logline("GFX buildings: the game's code at 0x%lX is not as expected: the game's own buildings", (unsigned long)h[i].at);
			return;
		}
	unsigned char *b = VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!b)
		return;
	for (int i = 0; i < 2; i++) {
		unsigned char *t = b + i * 32, *f = LX(h[i].at);
		for (int k = 0; k < h[i].n; k++)
			((volatile unsigned char *)t)[k] = f[k];
		t[h[i].n] = 0xe9, *(int *)(t + h[i].n + 1) = (int)((f + h[i].n) - (t + h[i].n + 5));
		*orig[i] = t;
	}
	if (!VirtualProtect(b, 4096, PAGE_EXECUTE_READ, &old))
		return;
	FlushInstructionCache(GetCurrentProcess(), b, 4096);
	for (int i = 0; i < 2; i++) {
		unsigned char j[8] = {0xe9}, *f = LX(h[i].at);
		*(int *)(j + 1) = (int)((unsigned char *)to[i] - (f + 5));
		for (int k = 5; k < h[i].n; k++)
			((volatile unsigned char *)j)[k] = 0x90;
		if (!write_code(f, j, h[i].n)) {
			logline("GFX buildings: the game's code could not be changed (error %lu)", GetLastError());
			return; /* the first alone only notes which building it is */
		}
	}
	BU.hooked = 1;
}
