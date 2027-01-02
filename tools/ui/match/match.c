/* ronfix-match.dll: the new look of the match screen, as a file of its own beside the game (ronfix\match). Three looks:
 *     0  the game's own            1  Faithful: new art and letters on today's places     2  Glass: the new layout (new art, other places, onglass.h). 1 is what one gets first
 * How: the game goes on drawing its interface itself, piece by piece (IFaceRenderManager::add_smooth: a rectangle of an art sheet to a place on the screen).
 * While a match is on the screen and a new look is chosen, a piece of a sheet we have a new version of is taken from ours. So every state, every place and every
 * click stay the game's; nothing of the match is read or written. The letters: every font of the game is a handle to an object of d3dgl.dll; ours are made
 * beside them and the handles changed. Look 2 also moves the game's own windows (places.h).
 * Changing 0 <-> 1 is only this choice and works from one picture to the next. Whatever is not as expected: nothing is changed at all.
 * Game: the Steam build of 2024-06-20 only. */
#include <windows.h>
#include <tlhelp32.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct { int id; short l, r, t, b; int k; } Tex; /* IFaceTex */
typedef struct { void *d; unsigned x[4]; } Str;          /* class String */
#define AT(a) ((void *)(UINT_PTR)((a) - 0x400000u + base))
#define U32(a) (*(unsigned *)AT(a))
static unsigned base;
static char dir[MAX_PATH]; /* where our files are, with the last \ */
static void(__cdecl *tell)(const char *);
static void say(const char *f, ...)
{
	static LONG lines;
	char t[600];
	va_list a;
	if (!tell || InterlockedIncrement(&lines) > 200) return;
	va_start(a, f), vsnprintf(t, sizeof t, f, a), va_end(a), tell(t);
}
static int only; /* a test's: 1 = only the letters, 2 = only the art */
static int look, broken;
static int warm; /* the sheets of what is on the screen are here: until then the whole picture stays the game's own, never half and half */ /* the player's choice; an error: the game's own from then on */

/* ---- hooks: the first bytes (whole instructions, none relative) move into a trampoline; only code that is byte for byte the known one is touched */
typedef struct { unsigned at; int n; void *to, **old; const char *name; int cmp; unsigned char was[12]; } Hook;
static int guests; /* only in the test host: its own probe sits on some of the same functions and is asked after us */
static int same(const Hook *h) { if (guests && *(unsigned char *)AT(h->at) == 0xE9) return 1; return !IsBadReadPtr(AT(h->at), 16) && !memcmp(AT(h->at), h->was, h->cmp); }
static unsigned char *ready_for(Hook *h) /* the trampoline, before anything is changed */
{
	unsigned char *p = AT(h->at), *t;
	if (*p == 0xE9) return *h->old = p + 5 + *(int *)(p + 1), p;
	if (!(t = VirtualAlloc(0, 64, MEM_COMMIT, PAGE_EXECUTE_READWRITE))) return 0;
	memcpy(t, p, h->n), t[h->n] = 0xE9, *(int *)(t + h->n + 1) = (int)(p + h->n - (t + h->n + 5)), *h->old = t;
	return t;
}
/* All hooks at one moment: the game's other threads stand still meanwhile, and none of them may be inside the bytes that change. 1 = done */
static int put_all(Hook *h, int n)
{
	HANDLE th[256], snap;
	THREADENTRY32 e = {sizeof e};
	int k = 0, free_ = 1;
	DWORD o;
	for (int i = 0; i < n; i++) if (!VirtualProtect(AT(h[i].at), 16, PAGE_EXECUTE_READWRITE, &o)) return 0;
	snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	if (snap == INVALID_HANDLE_VALUE) return 0;
	for (BOOL b = Thread32First(snap, &e); b && k < 256; b = Thread32Next(snap, &e))
		if (e.th32OwnerProcessID == GetCurrentProcessId() && e.th32ThreadID != GetCurrentThreadId() && (th[k] = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, e.th32ThreadID))) k++;
	CloseHandle(snap);
	for (int i = 0; i < k; i++) SuspendThread(th[i]);
	for (int i = 0; i < k; i++) {
		CONTEXT c = {.ContextFlags = CONTEXT_CONTROL};
		if (GetThreadContext(th[i], &c)) for (int j = 0; j < n; j++) if (c.Eip > (DWORD)(UINT_PTR)AT(h[j].at) && c.Eip < (DWORD)(UINT_PTR)AT(h[j].at) + h[j].n) free_ = 0;
	}
	if (free_) for (int i = 0; i < n; i++) {
		unsigned char *p = AT(h[i].at);
		*(int *)(p + 1) = (int)((unsigned char *)h[i].to - (p + 5)), *p = 0xE9;
	}
	for (int i = 0; i < k; i++) ResumeThread(th[i]), CloseHandle(th[i]);
	FlushInstructionCache(GetCurrentProcess(), 0, 0);
	return free_;
}

/* ---- the game's strings */
#undef THIS
#define THIS(at, ret, ...) ((ret(__fastcall *)(void *, int, ##__VA_ARGS__))AT(at))
static Str *str_w(Str *s, const wchar_t *t) { THIS(0xA1EDD0, void *, const wchar_t *)(s, 0, t); return s; }
static void str_free(Str *s) { THIS(0xA1CF40, void)(s, 0); }
static int text_of(const void *str, wchar_t *out, int max) /* class String, also a part of a longer one */
{
	const unsigned char *s = str;
	unsigned char *d = *(unsigned char **)s;
	int off = *(unsigned short *)(s + 6), n = *(unsigned short *)(s + 8);
	out[0] = 0;
	if (!d || !n) return 0;
	if (!(s[10] & 1)) d = *(unsigned char **)d;
	if (!d || IsBadReadPtr(d + 2 * off, 2 * n)) return 0;
	if (n >= max) n = max - 1;
	return memcpy(out, d + 2 * off, 2 * n), out[n] = 0, n;
}
static const wchar_t *leaf(const wchar_t *p) { const wchar_t *q = p; for (; *p; p++) if (*p == '\\' || *p == '/') q = p + 1; return q; }

/* ---- the match is on the screen: IFaceMain, the game's own window for it, is shown. The statistics after a match belong to it */
static int visible(unsigned w) { return w && !IsBadReadPtr((void *)w, 16) && (((unsigned *)w)[2] & 1); }
static int in_match(void) { return visible(U32(0xE37B9C)); }
/* and before it the loading screen (class LoadingWin, MiscAccess::loading): its bar, titles and pictures stand on the same sheets. Off until jobs/loading.py has passed in a copy */
static int loads = 1;
static int in_load(void) { return loads && visible(U32(0xE39A3C)); }
static int ours_now(void) { return in_match() || in_load(); }

/* ---- sheets: ours are twice as large in both directions (list.txt: "TEX_ID file.tga scale"), the same rectangles in the same places */
#define SHEETS 96
static struct { wchar_t name[64], from[64]; int scale; } sheet[SHEETS];
static int sheet_n;
static struct { unsigned char *packet; signed char mine; unsigned char scale; } map[256]; /* the game's sheet by its number -> ours */
static struct { int number; unsigned char *packet; } have[SHEETS];                        /* ours, once loaded */
static int loading;
#define PACKETS (*(unsigned char ***)AT(0xEBD1D4))
#define PACKETS_N (*(int *)AT(0xEBD1C8))
#define ORDER (*(unsigned char **)AT(0xEBD1F0))
#define ORDER_N (*(int *)AT(0xEBD1E4))
static void read_list(void)
{
	char p[MAX_PATH + 20], a[64], b[64];
	int k;
	snprintf(p, sizeof p, "%slist.txt", dir);
	FILE *f = fopen(p, "r");
	while (f && sheet_n < SHEETS && fscanf(f, "%63s %63s %d", a, b, &k) == 3)
		if (k >= 1 && k <= 8) MultiByteToWideChar(CP_ACP, 0, a, -1, sheet[sheet_n].from, 64), MultiByteToWideChar(CP_ACP, 0, b, -1, sheet[sheet_n].name, 64), sheet[sheet_n++].scale = k;
	if (f) fclose(f);
}
static int wanted_n;
static void forget_sheets(void) { wanted_n = 0, memset(map, 0, sizeof map), memset(have, 0, sizeof have); }
#define NAMES (*(unsigned char **)AT(0xEBD1DC)) /* a String for each: TEX_UNITS_0 ... */
static int id_of(int k, wchar_t *f) { return f[0] = 0, NAMES && k > 0 && k < PACKETS_N && text_of(NAMES + 20 * k, f, MAX_PATH); }
/* The game has a frame for each of sixteen styles of nations (iface_AS0_assets ...), we one wood with four mouldings. The file of TEX_CIV is always AS0 when it is loaded; IFaceMainBase::age_update
 * 0x810B10 later puts another picture into the same packet, by the nation's BUILD_CONTINENT and the age. So the nation is asked, not the file. (The table: reverse/match-screen.md) */
static wchar_t family; /* 0 plain, b beads, k key pattern, w cord; g = no wood at all: look 2 stands on glass (onglass.h) */
static int glassy; /* 1 = the glass is there: a sheet "name-g.tga" goes before "name.tga" */
static int is_frame(const wchar_t *n) { return n[0] == 'c' && n[1] == 'i' && n[2] == 'v' && (n[3] == '.' || n[4] == '.'); } /* civ.tga, civb.tga, civk.tga, civw.tga; not civic.tga */
static int style_now(int *nation) /* the style of buildings of the nation one plays or watches: 0 to 8 as in the files in the folder tribes, or -1 */
{
	unsigned char *all = *(unsigned char **)AT(0xC061E0), *me = *(unsigned char **)AT(0xC06210), *kinds = *(unsigned char **)AT(0xE7FA34);
	if (!all || !me || !kinds || IsBadReadPtr(me + 0x298, 4)) return -1;
	unsigned who = *(unsigned *)(me + 0x298);
	if (who > 8 || IsBadReadPtr(all + who * 0x6EEC + 0xC, 4)) return -1;
	*nation = *(int *)(all + who * 0x6EEC + 0xC);
	if (*nation < 0 || *nation > 63 || IsBadReadPtr(kinds + *nation * 0x5F0 + 100, 4)) return -1;
	int s = *(int *)(kinds + *nation * 0x5F0 + 100);
	return s < 0 || s > 8 ? -1 : s;
}
static const char *family_of(int style) /* Mediterranean and northern Europe, Asia, America, Turkish, Iroquois, the colonies, India */
{
	static const char *const F[] = {"b", "b", "w", "w", "k", "k", "b", "", ""};
	return style < 0 ? "" : F[style];
}
static int marked(const wchar_t *n, wchar_t c) { while (*n && *n != '.') n++; return n[-1] == c && n[-2] == '-'; } /* "name-g.tga": for the glass, "name-s.tga": for a match that leaves out ages */
static int brief; /* such a match: the game then has other pictures of the technologies (IFaceLibrary::init 0x809140, ifacemainbase 0x8108E0: into the same packet, so the match is asked, not the file) */
static int brief_now(void)
{
	unsigned char *m = *(unsigned char **)AT(0xC061E8);
	return !m || IsBadReadPtr(m + 0x34, 0x7F0) ? 0 : m[0x34] != 0 || m[0x36] != 7 ? 3 : m[0x822] & 2; /* first age, last age; a rule of the match that only the technologies in buildings follow */
}
static int fits(int i, const wchar_t *from) /* is our sheet i the one for the game's sheet now? */
{
	if (lstrcmpiW(sheet[i].from, from)) return 0;
	if (is_frame(sheet[i].name)) return sheet[i].name[3] == (family ? family : '.');
	const int second = brief & (sheet[i].name[0] == 'u' ? 3 : 1); /* upgrades.tga: the technologies in buildings */
	if (marked(sheet[i].name, 'g')) return glassy;
	for (int j = 0; j < sheet_n; j++) if (!lstrcmpiW(sheet[j].from, from) && ((glassy && marked(sheet[j].name, 'g')) || (second && marked(sheet[j].name, 's') && !marked(sheet[i].name, 's')))) return 0;
	return second || !marked(sheet[i].name, 's');
}
static int wanted[SHEETS]; /* never loaded while a picture is being drawn: the first need only puts it on this list (load_one) */
static int sheet_of(int k, int now) /* the number of our version of the game's sheet k, or -1 */
{
	unsigned char **pk = PACKETS;
	if (k <= 0 || k >= PACKETS_N || k > 255 || !pk || !pk[k]) return -1;
	if (map[k].packet == pk[k]) {
		int m = map[k].mine;
		return m < 0 ? -1 : have[m].number < PACKETS_N && PACKETS[have[m].number] == have[m].packet ? have[m].number : (forget_sheets(), -1);
	}
	if (!now) {
		for (int i = 0; i < wanted_n; i++) if (wanted[i] == k) return -1;
		if (wanted_n < SHEETS) wanted[wanted_n++] = k;
		return -1;
	}
	wchar_t f[MAX_PATH];
	int i;
	map[k].packet = pk[k], map[k].mine = -1;
	if (!id_of(k, f)) return -1;
	for (i = 0; i < sheet_n && !fits(i, f); i++);
	if (i == sheet_n) return -1;
	if (have[i].packet && have[i].number < PACKETS_N && PACKETS[have[i].number] == have[i].packet) return map[k].mine = (signed char)i, map[k].scale = (unsigned char)sheet[i].scale, have[i].number; /* a nation seen before */
	if (PACKETS_N > 200) return -1;
	static wchar_t ids[SHEETS][80], files[SHEETS][MAX_PATH]; /* they stay: the game's strings only point at them */
	wchar_t *id = ids[i], *file = files[i];
	Str si, sf, pf;
	int at = 0, n = PACKETS_N;
	while (at < ORDER_N && ORDER[at] != k) at++;
	wsprintfW(id, L"RONFIX_%d_%s", i, sheet[i].name), MultiByteToWideChar(CP_ACP, 0, dir, -1, file, MAX_PATH - 70), lstrcatW(file, sheet[i].name);
	if (GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES) return say("no file %ls", sheet[i].name), -1;
	str_w(&pf, L"PF_32");
	int fmt = THIS(0x51E600, int, Str *)(0, 0, &pf);
	str_free(&pf), str_w(&si, id), str_w(&sf, file);
	DWORD t0 = GetTickCount();
	loading = 1;
	unsigned char *tx = THIS(0x520500, unsigned char *, Str *, Str *, int, int, int, int, int)(AT(0xEBD1C0), 0, &si, &sf, 4, 4, fmt, at + 1, 0);
	loading = 0, str_free(&si), str_free(&sf);
	if (!tx) return say("the game could not read %ls", sheet[i].name), -1;
	for (int j = 0; j < PACKETS_N; j++)
		if (PACKETS[j] == tx - 0xC) {
			have[i].number = j, have[i].packet = tx - 0xC, map[k].mine = (signed char)i, map[k].scale = (unsigned char)sheet[i].scale;
			say("sheet %ls for number %d: number %d of %d, %lu ms", sheet[i].name, k, j, n, GetTickCount() - t0);
			return j;
		}
	return -1;
}

/* ---- the letters */
#define FONTS 64
static struct { void **handle; void *old, *mine; } font[FONTS];
static int font_n, fonts_mine, fonts_tried;
static void *font_drop(void *f) { void *g = (void *)U32(0xE335A0); return ((void *(__fastcall *)(void *, int, void *))(*(void ***)g)[0xCC / 4])(g, 0, f); }
static void fonts_set(int mine)
{
	if (mine == fonts_mine) return;
	for (int i = 0; i < font_n; i++) if (font[i].mine) *font[i].handle = mine ? font[i].mine : font[i].old;
	fonts_mine = mine;
}
static void own_fonts(void *g, unsigned char *all, int n); /* notes.h */
static void fonts_make(void) /* FontFamily::fonts: 0x34 bytes each: file, name, Font * at +0x28, size, style */
{
	unsigned char *all = *(unsigned char **)AT(0xED8160 + 0x18);
	int n = *(int *)AT(0xED8160 + 0xC), made = 0;
	unsigned char *first = all;
	void *g = (void *)U32(0xE335A0);
	if (fonts_tried || !all || !g) return;
	fonts_tried = 1;
	for (int i = 0; i < n && font_n < FONTS; i++, all += 0x34) {
		static wchar_t mines[FONTS][MAX_PATH + 40];
		wchar_t f[MAX_PATH], *mine = mines[font_n], w[MAX_PATH];
		int size = *(int *)(all + 0x2C), style = *(int *)(all + 0x30);
		void **h = *(void ***)(all + 0x28), *o;
		if (!h || !*h || !text_of(all, f, MAX_PATH)) continue;
		const wchar_t *l = leaf(f);
		int serif = !_wcsnicmp(l, L"georgia", 7), sans = !_wcsnicmp(l, L"arial", 5);
		if (!serif && !sans) continue;
		say("letters %ls %d style %x", l, size, style); /* a language with letters of its own keeps them */
		MultiByteToWideChar(CP_ACP, 0, dir, -1, w, MAX_PATH), wsprintfW(mine, L"%s%s", w, l); /* ours have the old files' names: georgiab.ttf */
		if (GetFileAttributesW(mine) == INVALID_FILE_ATTRIBUTES) continue;
		Str sf, sn;
		str_w(&sf, mine), str_w(&sn, L"IRoN Libertine");
		o = ((void *(__fastcall *)(void *, int, void *))(*(void ***)g)[0x90 / 4])(g, 0, h);
		int bad = !o || ((int(__fastcall *)(void *, int, Str *, Str *, int, int, int))(*(void ***)o)[3])(o, 0, &sf, &sn, size, size, style);
		str_free(&sf), str_free(&sn);
		if (bad) { say("letters %ls %d: not made", l, size); continue; }
		font[font_n].handle = h, font[font_n].old = *h, font[font_n++].mine = o, made++;
	}
	say("letters: %d of %d fonts have new ones", made, n);
	own_fonts(g, first, n);
}

static void switch_now(void);
#include "../../../proxy/look_glass.h"
#include "places.h"
#include "onglass.h"
#include "ground.h"
#include "notes.h"

/* ---- a piece of the interface: add_smooth(this ecx, x xmm2, y xmm3; tex, w, h, colour, type), the callee clears 20 bytes */
static void *__attribute__((used)) add_old;
static struct { int n; FILE *f; } dump;
static LARGE_INTEGER freq;
static LONGLONG spent;
static int pieces, changed;
static int lifts(int k) { const wchar_t *n = sheet[map[k].mine].name; return n[0] == 'u' || n[0] == 'o' || !wcsncmp(n, L"tech", 4) || !wcsncmp(n, L"mil", 3) || !wcsncmp(n, L"wond", 4) || !wcsncmp(n, L"civic", 5); }
/* A row that is lit (a cap reached: yellow, a good that lacks: red) is drawn as a plate in that colour, then its numbers in black. Our digits are solid pieces with the plate's dark behind them, so black
 * made boxes of them (big-2.png, 27 Dec 2026). For these the sheet has two more sets, on the yellow and on the red plate, 120 and 152 rows further down (common.py lit_digits), and they are drawn white. */
static unsigned plate_c; /* the colour of the last plate (type 3, IFaceRenderManager::draw_expander) */
static int lit_n;
static int lit_plate(unsigned p) /* 120 a yellow one, 152 a red one, 0 a plate as always */
{
	unsigned r = p >> 16 & 255, g = p >> 8 & 255, b = p & 255;
	if (b > r) r ^= b, b ^= r, r ^= b; /* class Color keeps red in the lowest byte, Direct3D in the third: right for both */
	return r > 200 && b < 90 ? g > 150 ? 120 : g < 90 ? 152 : 0 : 0;
}
static int lit_digit(int s, const Tex *t, unsigned c)
{
	if ((c & 0xFFFFFF) || _wcsnicmp(sheet[s].name, L"common", 6) || t->t < 136 || t->b > 170 || t->l < 391 || t->r > 501) return 0;
	return lit_plate(plate_c);
}
static void __attribute__((naked)) add_raw(void *self, float x, float y, const Tex *t, float w, float h, unsigned c, int type)
{
	__asm__("push ebp\n mov ebp, esp\n push dword ptr [ebp+36]\n push dword ptr [ebp+32]\n push dword ptr [ebp+28]\n push dword ptr [ebp+24]\n push dword ptr [ebp+20]\n"
	        "movss xmm2, [ebp+12]\n movss xmm3, [ebp+16]\n mov ecx, [ebp+8]\n call dword ptr [_add_old]\n mov esp, ebp\n pop ebp\n ret\n");
}
static int pieces; /* drawn with our art since the last question */
__declspec(dllexport) int __cdecl ronfix_match_drawn(void) { const int n = pieces; pieces = 0; return n; } /* for the core's line at a match's end */
static void __cdecl __attribute__((used)) add_new(void *self, float x, float y, const Tex *t, float w, float h, unsigned c, int type)
{
	Tex q;
	int k0 = t ? t->k : 0;
	if (dump.f) {
		wchar_t f[MAX_PATH] = L"-";
		if (t) id_of(t->k, f);
		fprintf(dump.f, "%.1f %.1f %.1f %.1f %d %d %d %d %08X %d %d %ls\n", x + ((int *)self)[0x465], y + ((int *)self)[0x466], w, h, t ? t->l : -1, t ? t->t : -1, t ? t->r - t->l : 0, t ? t->b - t->t : 0, c, type, *(int *)((char *)U32(0xE335A0) + 0x164), *f ? f : L"-");
	}
	if (chat_ground(t, c)) return;
	if (look && !broken && !loading && t && only != 1 && ours_now()) {
		LARGE_INTEGER a, b;
		QueryPerformanceCounter(&a);
		int m = sheet_of(t->k, 0);
		if (!warm) m = 0;
		if (type == 3) plate_c = c;
		pieces += m > 0;
		if (m > 0 && look == 2 && bar_piece(self, t, m, x)) return;
		if (m > 0) {
			int s = map[t->k].scale, lit = lit_digit(map[t->k].mine, t, c), dx = 0, dy = 0;
			if (lit) c = 0xFFFFFFFF, lit_n++;
			if (lit && glassy) lit = 0; /* on glass the digits have soft edges and need no ground: white is all */
			if (glassy && type == 3 && lit_plate(c) && t->l >= 188 && t->r <= 228 && t->t >= 1 && t->b <= 19) dx = 324 - 188, dy = 174 - 1; /* a lit plate is thicker than the clear one (frame.py lit_plate) */
			if (glassy && is_frame(sheet[map[t->k].mine].name) && on_pane(x + ((int *)self)[0x465] + 1, y + ((int *)self)[0x466] + 1)) dy += 512; /* on glass: the piece without a ground of its own */
			q.id = t->id, q.l = (short)((t->l + dx) * s), q.r = (short)((t->r + dx) * s), q.t = (short)((t->t + lit + dy) * s), q.b = (short)((t->b + lit + dy) * s), q.k = m;
			if (w == 0) w = (float)(t->r - t->l);
			if (h == 0) h = (float)(t->b - t->t);
			t = &q, changed++;
			if (t->k != k0 && (c == 0xFF404040 || c == 0xFF808080) && lifts(k0)) c = c == 0xFF404040 ? 0xFF727272 : 0xFFB0B0B0; /* what one cannot order now: dimmed, but still to be read on the dark plate */
		}
		QueryPerformanceCounter(&b), spent += b.QuadPart - a.QuadPart;
	}
	pieces++;
	add_raw(self, x, y, t, w, h, c, type);
}
static void __attribute__((naked)) add_stub(void)
{
	__asm__("push ebp\n mov ebp, esp\n push dword ptr [ebp+24]\n push dword ptr [ebp+20]\n push dword ptr [ebp+16]\n push dword ptr [ebp+12]\n push dword ptr [ebp+8]\n"
	        "sub esp, 8\n movss [esp], xmm2\n movss [esp+4], xmm3\n push ecx\n call _add_new\n mov esp, ebp\n pop ebp\n ret 20\n");
}
/* the game takes its sheets or fonts away (another screen size, another language): ours go first */
static void *sheets_close_old, *fonts_close_old, *flush_old;
static void __fastcall sheets_close(void *m) { forget_sheets(), ((void(__fastcall *)(void *))sheets_close_old)(m); }
static void __fastcall fonts_close(void *f)
{
	if (f == AT(0xED8160)) {
		fonts_set(0);
		for (int i = 0; i < font_n; i++) font_drop(font[i].mine);
		font_n = fonts_tried = 0;
	}
	((void(__fastcall *)(void *))fonts_close_old)(f);
}
/* the game keeps the pieces of a window that has not changed: all of them again (what Window::move does at its end) */
static void redraw_all(void);
static DWORD loop_at; /* while a window waits for an answer the loop stands still: then after the picture (flush_new) */
static void load_one(void) /* one sheet for each picture, from the game's loop before it draws (Camera::check_scroll) */
{
	loop_at = GetTickCount();
	if (!wanted_n || !look || broken || !ours_now()) return;
	DWORD t0 = GetTickCount();
	do sheet_of(wanted[--wanted_n], 1); while (wanted_n && !warm && GetTickCount() - t0 < 30);
	if (!wanted_n) warm = 1, redraw_all();
}
static void redraw_all(void);
static void nation_now(void) /* after a picture: another nation (the next match, somebody else watched) has another frame, loaded at once so that the old one never stands there */
{
	int nation = -1, style = style_now(&nation);
	const int g = look == 2 && glass_state > 0, s = brief_now();
	const wchar_t f = g ? 'g' : (unsigned char)*family_of(style);
	static int was = -2;
	if (style < 0 || (nation == was && f == family && g == glassy && s == brief)) return;
	was = nation, say("nation %d, style %d: frame civ%s%s", nation, style, g ? "g" : family_of(style), g ? ", on glass" : "");
	if (f == family && g == glassy && s == brief) return;
	if (s != brief) say("second sheets %d", s); /* jobs/ages.py */
	family = f, glassy = g, brief = s;
	wchar_t n[MAX_PATH];
	for (int k = 1; k < 256; k++) if (map[k].packet && map[k].mine >= 0 && id_of(k, n) && !fits(map[k].mine, n)) map[k].packet = 0, sheet_of(k, 1), redraw_all();
}
static void redraw_all(void) { THIS(0x450360, void, int, int)(AT(0xED7FFC), 0, 0, 1); }
/* once for every picture, after all pieces of it: IFaceRenderManager::flush_all */
static int frames;
static void __fastcall flush_new(void *m)
{
	int on = look && !broken && ours_now();
	((void(__fastcall *)(void *))flush_old)(m);
	frames++;
	if (dump.f && !--dump.n) fclose(dump.f), dump.f = 0;
	if (on && in_match()) nation_now();
	if (on && !fonts_tried) fonts_make();
	static int still; /* pictures without a wish: everything was here already */
	if (!on) warm = still = 0;
	else if (!warm && (wanted_n ? (still = 0) : ++still) > 3) warm = 1, redraw_all();
	fonts_set(on && warm && only != 2);
	static int seen;
	if (seen != (on ? look : 0)) seen = on ? look : 0, redraw_all();
	switch_now();
	if (wanted_n && (in_load() ? !warm : GetTickCount() - loop_at > 400)) load_one(); /* the loading screen has no such loop, and few pictures: all sheets right after the first */
}

/* the name of what is selected stands on a bar of the player's bare colour: the same colour, a little deeper, so that white letters stand on it */
static void *unit_colour_old;
static unsigned *__fastcall unit_colour(void *c, int edx, unsigned *out) /* class Color: ARGB first */
{
	(void)edx;
	unsigned *q = ((unsigned *(__fastcall *)(void *, int, unsigned *))unit_colour_old)(c, 0, out);
	if (look && !broken && __builtin_return_address(0) == AT(0x8205F9) && q == out && q[0] >> 24 == 0xFF) {
		unsigned r = q[0] >> 16 & 255, g = q[0] >> 8 & 255, b = q[0] & 255;
		q[0] = 0xFF000000 | (r * 86 / 100) << 16 | (g * 86 / 100) << 8 | b * 86 / 100;
	}
	return q;
}
/* ---- the switch: more buttons in the game menu (F10), under Options. The first one turns the new battle screen on or off, so the game's own is always one click away; the second one changes its style.
 * The user's rule (27 December 2026): who turns it on gets the faithful style, true to the game's own screen; glass is a choice beside it, never taken by itself. The menu stays open. */
#define SWITCH_ID 77 /* to 79: the game's own rows have 0 to about 10 */
#define SWITCHES 3
/* the size: the core's (proxy/uiscale.c ronfix_size). A click only chooses the next one; the interface is built anew, once, when the menu is closed. No row where the screen has room for one size only */
static int size_ask(int v)
{
	static int(__cdecl *f)(int), looked;
	if (!looked) { HMODULE m = GetModuleHandleA("ronfix-core.dll"); f = m ? (void *)GetProcAddress(m, "ronfix_size") : 0, looked = 1; }
	return f ? f(v) : 0;
}
static void chosen(void) { char t[] = "chosen 0"; t[7] += (char)look; if (tell) tell(t); } /* the core keeps it (matchload.c ml_say): not through say(), which falls silent after 200 lines */
static int size_due = 1; /* also at the start of a match: the look may have been chosen before it */
static void size_now(void) /* from the game's loop, between two pictures */
{
	if (!size_due || broken || !in_match() || U32(0xE33504) || visible(U32(0xE3A1AC)) || visible(0xEBFD80)) return; /* Window::modal_count, the game menu, the options */
	size_due = 0;
	if (!(size_ask(-1) >> 16)) return;
	if (placed) places_back(); /* the windows are made anew, in the game's own places */
	size_ask(-2), redraw_all();
}
static void *item_old, *click_old;
static int wanted_style = 1; /* 1 faithful, 2 glass: what the first button turns on. Only a click on the second one, or a start with glass chosen before, makes it 2 */
static void keep_style(void) { if (look) wanted_style = look; }
static const wchar_t *row_text(int k)
{
	static wchar_t s[40];
	if (k == 2) { int c = size_ask(-1) & 255; return c == 1 ? L"Size: fit my screen" : c <= 100 ? L"Size: original" : (swprintf(s, 40, c % 100 ? c % 50 ? L"Size: %d.%02d" : L"Size: %d.%d" : L"Size: %d", c / 100, c % 50 ? c % 100 : c % 100 / 10), s); }
	return k ? wanted_style == 2 ? L"Style: Glass" : L"Style: Faithful" : look ? L"New look: on" : L"New look: off";
}
static int __fastcall item_new(void *m, int edx, int id, void *text, void *help)
{
	(void)edx;
	int e = ((int(__fastcall *)(void *, int, int, void *, void *))item_old)(m, 0, id, text, help);
	if (id == 1 && !broken && m == (void *)U32(0xE3A1AC) && in_match()) for (int k = 0; k < SWITCHES; k++) {
		Str a, b;
		if (k == 1 && !GLASS_LOOK) continue; /* one style only: no row for it */
		if (k == 2 && (size_ask(-1) >> 8 & 255) <= 100) break;
		keep_style(), str_w(&a, row_text(k)), str_w(&b, L"OPTIONS");
		((int(__fastcall *)(void *, int, int, void *, void *))item_old)(m, 0, SWITCH_ID + k, &a, &b);
		str_free(&a), str_free(&b);
	}
	return e;
}
static void __fastcall click_new(void *m, int edx, int id)
{
	(void)edx;
	if (id < SWITCH_ID || id >= SWITCH_ID + SWITCHES || m != (void *)U32(0xE3A1AC)) { ((void(__fastcall *)(void *, int, int))click_old)(m, 0, id); return; }
	int n = *(int *)((char *)m + 0x4B0);
	unsigned char **b = *(unsigned char ***)((char *)m + 0x4BC);
	keep_style();
	if (id == SWITCH_ID + 2) { /* original, fit, 1.25 and up as far as the screen has room */
		int s = size_ask(-1), c = s & 255;
		size_ask(c == 100 ? 1 : c == 1 ? 125 : c + 25 <= (s >> 8 & 255) ? c + 25 : 100);
	} else if (id == SWITCH_ID) look = look ? 0 : wanted_style;
	else look = look ? 3 - look : wanted_style; /* while it is off: on, with the style the button names */
	keep_style(), chosen(), size_due = 1; /* told first: the size may be another one with the other look */
	for (int i = 0; i < n; i++) for (int k = 0; k < SWITCHES; k++) if (*(int *)(b[i] + 0xC) == SWITCH_ID + k) {
		Str a;
		THIS(0xA1EEB0, void *, void *)(b[i] + 0x2C4, 0, str_w(&a, row_text(k))), str_free(&a);
	}
	redraw_all();
}
/* ---- look 2: every command shows its key, as the player has set it, in its upper left corner */
static void *orders_old;
static void __fastcall orders_new(unsigned char *w)
{
	((void(__fastcall *)(void *))orders_old)(w);
	if (look != 2 || broken || !in_match() || !w[0x9C + 4]) return;
	unsigned char *opts = (void *)U32(0xC06204), *buf = w + 0x154, **kid = *(unsigned char ***)(w + 0x9C + 0x10), *list = opts ? *(unsigned char **)(opts + 0x10) : 0;
	int n = *(int *)(w + 0x9C + 4), have = opts ? *(int *)(opts + 4) : 0;
	void **f = ((void **(__fastcall *)(void *, int, int, int))AT(0x522810))(AT(0xED8160), 0, 12, -1);
	int *deep = (int *)((char *)(UINT_PTR)U32(0xE335A0) + 0x164);
	if (!list || !kid || !f || !*f || n > 400) return;
	*(void **)(buf + 0x7C) = f, *(int *)(buf + 0x80) = *(int *)(buf + 0x84) = 0;
	memcpy(buf + 0x90, AT(0xC8D26C), 12), memcpy(buf + 0xCC, AT(0xC8D260), 12), *(unsigned *)(buf + 0x90) = 0xFFF6E6C4;
	buf[0x108] = buf[0x10D] = 1;
	*deep += 12;
	for (int i = 0; i < n; i++) {
		unsigned char *b = kid[i];
		short *r = (short *)(b + 0x126); /* l, r, t, b in this window */
		int k = b ? *(int *)(b + 0x330) : -1;
		wchar_t t[8];
		Str a;
		if (!b || !(((unsigned *)b)[2] & 1) || k < 0 || k >= have || r[1] - r[0] < 24) continue;
		str_w(&a, L"");
		THIS(0x72C120, int, void *, int, int)(opts, 0, &a, ((int *)(list + 20 * k))[0], ((int *)(list + 20 * k))[1]);
		int len = text_of(&a, t, 8);
		static int told;
		if (len && told < 12) told++, say("key of option %d: '%ls'", ((int *)(list + 20 * k))[0], t);
		if (len > 0 && len <= 3) THIS(0x50F680, void, void *, int, int, int)(buf, 0, &a, r[0] + 3, r[2] + 1, len);
		str_free(&a);
	}
	*deep -= 12;
}
static Hook hooks[] = {
	{0x815A50, 5, orders_new, &orders_old, "IFaceOptions::on_redraw", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}},
	{0x59AD80, 5, item_new, &item_old, "MainMenuBase::add_item", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}},
	{0x59A970, 6, click_new, &click_old, "MainMenuBase::on_button_clicked", 6, {0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08}},
	{0x8C2DB0, 8, unit_colour, &unit_colour_old, "TeamColor::get_unit", 4, {0x55, 0x8B, 0xEC, 0xA1}},
	{0x51B700, 5, add_stub, &add_old, "IFaceRenderManager::add_smooth", 5, {0x55, 0x8B, 0xEC, 0x6A, 0xFF}},
	{0x51DA70, 7, sheets_close, &sheets_close_old, "IFaceRenderManager::close", 3, {0x56, 0x57, 0xB9}},
	{0x51FBE0, 9, flush_new, &flush_old, "IFaceRenderManager::flush_all", 5, {0x55, 0x8B, 0xEC, 0x8B, 0x0D}},
	{0x520D20, 5, fonts_close, &fonts_close_old, "FontFamily::close", 5, {0x55, 0x8B, 0xEC, 0x51, 0x53}},
	PLACES_HOOKS
	GLASS_HOOKS
	GROUND_HOOKS NOTES_HOOKS
};
static int begin(void)
{
	static int state; /* 0 not tried, 1 ready, 2 not possible */
	if (state) return state == 1;
	base = (unsigned)(UINT_PTR)GetModuleHandleA(0), state = 2;
	for (unsigned i = 0; i < sizeof hooks / sizeof *hooks; i++) if (!same(&hooks[i])) return say("%s is not the known code: the game's own interface", hooks[i].name), 0;
	read_list();
	if (!sheet_n) return say("no list of sheets: the game's own interface"), 0;
	QueryPerformanceFrequency(&freq);
	int n = sizeof hooks / sizeof *hooks, tries = 0;
	for (int i = 0; i < n; i++) if (!ready_for(&hooks[i])) return say("no memory: the game's own interface"), 0;
	while (!put_all(hooks, n)) if (++tries > 50) return say("the game never stood still: its own interface"), 0; else Sleep(20);
	return state = 1;
}
__declspec(dllexport) int __cdecl ronfix_match_start(void(__cdecl *log)(const char *), int what) /* 1 = ready; what = [interface] Match */
{
	if (log) tell = log;
#ifndef SHIP
	guests = GetEnvironmentVariableA("RH_CMD", 0, 0) > 0;
#endif
	if (!begin()) return 0;
	return look = what >= 0 && what <= 2 ? look_kind(what) : 0, 1;
}
__declspec(dllexport) int __cdecl ronfix_match_look(int what) { what = look_kind(what); if (what >= 0 && what <= 2) look = what, size_due = 1, wanted_style = what ? what : wanted_style; return look; } /* another look, also in a match; -1 asks */

#ifndef SHIP
/* ---- the test host's commands (tools/ui/bench.py: 'lib ronfix-match.dll') */
static char cmd[MAX_PATH];
static void(__cdecl *core_say)(const char *); /* the core that loaded us still has to hear what is chosen */
static void __cdecl note(const char *t)
{
	if (core_say) core_say(t);
	char p[MAX_PATH + 10];
	SYSTEMTIME s;
	snprintf(p, sizeof p, "%s.match", cmd);
	FILE *o = fopen(p, "a");
	if (o) GetLocalTime(&s), fprintf(o, "%02d:%02d:%02d.%03d %s\n", s.wHour, s.wMinute, s.wSecond, s.wMilliseconds, t), fclose(o);
}
__declspec(dllexport) void ui_command(const char *b)
{
	char w[24] = "";
	int x = 0;
	sscanf(b, "%23s %i", w, &x);
	if (!cmd[0]) GetEnvironmentVariableA("RH_CMD", cmd, sizeof cmd), guests = 1, core_say = tell, ronfix_match_start(note, 0);
	if (!strcmp(w, "look")) say("look %d", ronfix_match_look(x));
	else if (!strcmp(w, "pieces")) {
		char p[MAX_PATH + 10];
		snprintf(p, sizeof p, "%s.pieces", cmd), dump.n = 3, redraw_all();
		dump.f = fopen(p, "w");
	}
	else if (!strcmp(w, "state")) say("state: look %d whole %d placed %d lit %d glass %d drawn %d", look, warm, placed, lit_n, glass_state, glass.draws);
	else if (!strcmp(w, "loads")) loads = x, say("loads %d", x);
	else if (!strcmp(w, "notes")) notes_command(x); /* 0 the game's own, 1 ours, 2 what happened */
	else if (!strcmp(w, "ground")) { /* 0 the game's own, 1 smooth, 2 write both pictures */
		unsigned char *map = ground.bg ? ground.bg - 0x294 : 0;
		if (x == 2) ground_picture(map); else ground_off = !x, say("ground %d", x);
	}
	else if (!strcmp(w, "only")) only = x, redraw_all();
	else if (!strcmp(w, "panes")) {
		char u[PANES * 40] = "";
		for (int i = 0; i < pane_n; i++) sprintf(u + strlen(u), " %d,%d,%d,%d,%d", (int)pane[i].l, (int)pane[i].t, (int)pane[i].r, (int)pane[i].b, pane[i].kind);
		say("panes:%s.", u);
	}
	else if (!strcmp(w, "glass")) glass_state = x ? 0 : -1, redraw_all(); /* 0 = the wood, as on a chip that cannot do it */
	else if (!strcmp(w, "order")) {
		for (int i = 0; i < ORDER_N; i++) {
			wchar_t f[MAX_PATH] = L"-";
			unsigned char *p = PACKETS[ORDER[i]];
			char u[200] = "";
			id_of(ORDER[i], f);
			for (int j = 0; j < 10; j++) sprintf(u + strlen(u), "%d ", *(int *)(p + 0x45C + 4 * j));
			say("order %d: %d %ls first %02X uses %s", i, ORDER[i], f, p[0], u);
		}
	}
	else if (!strcmp(w, "times")) {
		if (frames) say("times: %d pictures, %.1f pieces each, %.1f new, %.4f ms each for the choice, %.4f for the glass", frames, (double)pieces / frames, (double)changed / frames, spent * 1000. / freq.QuadPart / frames, glass_ms / frames);
		frames = pieces = changed = 0, spent = 0, glass_ms = 0;
	}
	else places_command(w, b);
}
#endif
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *r)
{
	(void)r;
	if (why == DLL_PROCESS_ATTACH) {
		DisableThreadLibraryCalls(h), GetModuleFileNameA(h, dir, sizeof dir);
		char *q = strrchr(dir, '\\');
		if (q) q[1] = 0;
		char p[MAX_PATH + 40];
		snprintf(p, sizeof p, "%sronfix\\match", dir);
		if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES && strlen(dir) < sizeof dir - 16) strcat(dir, "ronfix\\match\\"); /* a release: the file beside the game's, its art in a folder of its own */
	}
	return TRUE;
}
