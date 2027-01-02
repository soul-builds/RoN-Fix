/* ------------------------------------------------------------------ interface size (core v27): [display] UIScale
 * Included by netproxy.c before soundfix.c. The game's interface drawn S times larger while the 3D world keeps the full
 * resolution: a port of the prototype tools/frida/ui_scale.py (notes: reverse/ui-scale.md, reverse/ui-scale-audit.md,
 * the port log reverse/ui-scale-port.md). Rendering and input only, nothing in the simulation: no lobby agreement.
 *
 * The renderer (d3dgl.dll) already has an interface scale, built for screens below 1024 x 720: a scale in its screen
 * object (sys +0x350/+0x354, inverse +0x358/+0x35C), a logical screen size (+0x360/+0x364) the game lays its interface
 * out in, every viewport and screen-space vertex multiplied by the scale and every mouse path divided by it. It only
 * chooses 1.0 for big screens. This sets S instead and corrects the places where that path was never used at a big
 * screen (letters per part as in the prototype):
 *   W window creation, A resolution apply (+ size guard on d3dgl's three logical-size writers), R render targets,
 *   T queued-text flush, Q buffer fills, L hairlines, V building pictures in d3dgl, P texel-centre lookups in
 *   ps_global.hlsl, G sharp text, U the glow (Bloom) at its right size, E the brightness measured on the whole picture;
 *   in the exe: C nine layout reads logical, Z three world reads physical, B billboard factors, K city pictures,
 *   D sprite doobers, H window clip rects, M box-select margin, I click / drag thresholds, O drag-box shadow.
 * S takes quarter steps from 1.25 while the logical screen stays >= 1920 x 1080, else a whole number (else 1 = off): a
 * 4K screen gets 1.25 .. 2, a 1440p one 1.25, a 1080p one nothing. Every part checks its bytes and switches itself off
 * alone, with a log line; at S = 1 every patched place does what the game does by itself.
 *
 * d3dgl.dll is patched the moment the game loads it (the exe's LoadLibraryW slot, shared with the sound switches:
 * snd_load_library calls uis_d3d_loaded), before the game creates its window; the exe parts at the core's start-up. */

/* this DLL has no C library: no loop here may become a memcpy / memset / strlen call */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#define UIS_D3D_TS 0x667485a4u
#define UIS_D3D_IMG 0x116000u
#define UIS_D3(x) (uis_d3d + ((DWORD)(x) - 0x10000000u))
#define UIS_EX(x) (exe_base + ((DWORD)(x) - 0x400000u))
#define UIS_SYS 0x100fb3a0u /* D3D11GLSys* */

static unsigned char *uis_d3d; /* d3dgl.dll once patched */
static float uis_asked;        /* [display] UIScale (0 = off) */
static float uis_own;          /* what the file says; uis_asked is what counts now (uis_by_look) */
static int uis_what;           /* the new match screen that is on: 0 none, 1 Faithful, 2 Glass */
static int uis_grow;           /* as large as the screen allows: 1 = Glass, and nobody chose a size (from 1.5); 2 = "Fit my screen" was chosen (from 1.25) */
static int uis_want;           /* the setting is on and the exe is the known build */
static int uis_need_d3d;       /* d3dgl.dll gets patched as it loads (interface size or a cursor size) */
static float uis_session = 1;  /* the scale chosen for the screen now (1 = off) */
static int uis_res_seen;       /* hook A ran: the size guard is active from then on */
static int uis_guard_fixes, uis_n_window, uis_n_res, uis_n_fonts, uis_n_lines;

/* values the patched native code reads (their addresses are written into the patched instructions) */
static struct {
	float inv;          /* K, D: 1/S */
	float clip_x, clip_y; /* H: 1.0 while on, else d3dgl's inverse */
	float tol_lo, tol_hi; /* M: -30/S, 30/S */
	float quad_x, quad_y; /* Q: 1.0 while on, else d3dgl's scale */
	float sprite_s, sprite_half; /* V: S, 0.5/S */
	float k1024;          /* G: 1024.0 */
	DWORD light;          /* E: 0 and 512 / S as two shorts */
	int drag_div;         /* I: round(S x 256) */
} uis_f = {1, 1, 1, -30, 30, 1, 1, 1, 0.5f, 1024, 0x02000000, 256};
static unsigned char *uis_shadow_at[4]; /* O: the four lea reg,[reg+1] */
static int uis_shadow_on = 1;

static unsigned char *uis_sys(void)
{
	unsigned char *s0 = 0;
	if (!uis_d3d || !safe_read(UIS_D3(UIS_SYS), &s0, 4))
		return 0;
	return s0;
}
static float uis_rf(const unsigned char *p) { return *(const float *)p; }

/* S as asked: quarter steps from 1.25 while the logical screen stays >= 1920 x 1080; else lowered to a whole number
 * (1 = off), so below 3840 x 2160 the game runs as without IRoN unless 1.25 fits (1440p) */
static float uis_eff(int w, int h)
{
	if ((uis_asked <= 1 && !uis_grow) || w <= 0 || h <= 0)
		return 1;
	float fit = (float)w / 1920.0f, fy = (float)h / 1080.0f;
	if (fy < fit)
		fit = fy;
	if (uis_grow == 2) {
		float f = (float)(int)((fit + 1e-6f) * 4.0f) / 4.0f;
		return f >= 2 ? 2 : f >= 1.25f ? f : 1;
	}
	if (uis_grow && uis_asked <= 1) /* 4K: 2, 3200 x 1800: 1.5; 1440p stays: its dots are as large as today's players know them */
		return fit >= 2 ? 2 : fit >= 1.75f ? 1.75f : fit >= 1.5f ? 1.5f : 1;
	float q = (float)(int)(uis_asked * 4.0f) / 4.0f;
	if (q >= 1.25f && q <= fit + 1e-6f)
		return q;
	float m = uis_asked < fit ? uis_asked : fit;
	int s = (int)m;
	return s >= 2 ? (float)s : 1.0f;
}

/* the four scale fields (as the exe's Conquest map sets them around its target), d3dgl's float arithmetic */
static void uis_set_fields(unsigned char *s0, float s)
{
	volatile float inv = 1.0f / s;
	*(float *)(s0 + 0x350) = s, *(float *)(s0 + 0x354) = s;
	*(float *)(s0 + 0x358) = inv, *(float *)(s0 + 0x35c) = inv;
}
static void uis_set_scale(unsigned char *s0, float s, int pw, int ph)
{
	volatile float inv = 1.0f / s, lw, lh;
	uis_set_fields(s0, s);
	lw = (float)pw * inv; /* rounded to float, then truncated: as d3dgl's SSE code */
	lh = (float)ph * inv;
	*(int *)(s0 + 0x360) = (int)lw, *(int *)(s0 + 0x364) = (int)lh;
}

/* "1.5" / "2" / "150" -> 1.5 / 2 / 1.5; 0 or nonsense = off */
static float uis_parse(const char *t)
{
	int ip = 0, fp = 0, fd = 1, dot = 0, any = 0;
	for (; *t; t++) {
		if (*t >= '0' && *t <= '9') {
			any = 1;
			if (dot) {
				if (fd < 1000)
					fp = fp * 10 + (*t - '0'), fd *= 10;
			} else if (ip < 100000)
				ip = ip * 10 + (*t - '0');
		} else if (*t == '.' && !dot)
			dot = 1;
		else if (*t != ' ' && *t != '\t' && *t != 'x' && *t != 'X')
			return 0;
	}
	if (!any)
		return 0;
	float v = (float)ip + (float)fp / (float)fd;
	if (!dot && ip >= 100)
		v = (float)ip / 100.0f; /* percent */
	return v >= 1.0f && v <= 4.0f ? v : 0;
}

/* "1.5" for logs (no float formatting in wsprintf) */
static void uis_fmt(char *out, float v)
{
	int c = (int)(v * 100.0f + 0.5f);
	if (c % 100 == 0)
		wsprintfA(out, "%d", c / 100);
	else if (c % 10 == 0)
		wsprintfA(out, "%d.%d", c / 100, (c / 10) % 10);
	else
		wsprintfA(out, "%d.%02d", c / 100, c % 100);
}

/* ------------------------------------------------------------------ code block for stubs
 * Executable also while a stub is added: any thread may be in the CreateFileW stub at any moment (one start in 34 of a test copy
 * died there, 2026-12-24, when the block was only readable and writable meanwhile). */
#define UIS_BLK 0x10000
static unsigned char *uis_blk;
static int uis_used, uis_blk_bad;
static int uis_open(void)
{
	DWORD o;
	if (!uis_blk)
		uis_blk = VirtualAlloc(0, UIS_BLK, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	return uis_blk && VirtualProtect(uis_blk, UIS_BLK, PAGE_EXECUTE_READWRITE, &o);
}
static void uis_close(void)
{
	DWORD o;
	VirtualProtect(uis_blk, UIS_BLK, PAGE_EXECUTE_READ, &o);
	FlushInstructionCache(GetCurrentProcess(), uis_blk, UIS_BLK);
}
static unsigned char *uis_here(void) { return uis_blk + uis_used; }
static void uis_b(unsigned char c)
{
	if (uis_used < UIS_BLK - 16)
		uis_blk[uis_used++] = c;
	else
		uis_blk_bad = 1;
}
static void uis_d(DWORD v)
{
	for (int i = 0; i < 4; i++)
		uis_b((unsigned char)(v >> (8 * i)));
}
static void uis_rel(unsigned char op, const void *to) /* E8 / E9 rel32 */
{
	uis_b(op);
	uis_d((DWORD)((const unsigned char *)to - (uis_here() + 4)));
}
static int uis_hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static void uis_hex(const char *h)
{
	for (; h[0] && h[1]; h += 2)
		uis_b((unsigned char)(uis_hexval(h[0]) * 16 + uis_hexval(h[1])));
}
/* a jmp rel32 at p, then nops up to n bytes */
static int uis_jmp_at(unsigned char *p, const void *to, int n)
{
	unsigned char b[16];
	if (n < 5 || n > 16)
		return 0;
	b[0] = 0xE9;
	*(int *)(b + 1) = (int)((const unsigned char *)to - (p + 5));
	for (int i = 5; i < n; i++)
		b[i] = 0x90;
	return write_code(p, b, n);
}
static int uis_put32(unsigned char *p, DWORD v) { return write_code(p, (const unsigned char *)&v, 4); }

/* ------------------------------------------------------------------ hooks: a C handler before (and after) a place
 * The stub (in the code block): [pushfd] pushad; save xmm0-7; handler(hook, regs); restore; popad; [popfd]; the
 * original n bytes (an E8/E9 rel32 among them re-aimed); jmp back. pushfd only at mid-function places. The handler
 * gets the saved registers (pushad order) and the stack pointer the place had (args at sp[1..] at a function's start).
 * With an after-handler the return address is swapped for a shared thunk (main thread only), which calls it with the
 * registers as the function returned (eax / xmm0 kept) and returns where the call came from. */
struct uis_regs { DWORD edi, esi, ebp, esp, ebx, edx, ecx, eax; };
struct uis_hook;
typedef DWORD (*uis_enter_fn)(struct uis_regs *r, DWORD *sp);
typedef void (*uis_leave_fn)(struct uis_regs *r, DWORD user);
struct uis_hook { const char *name; int mid; uis_enter_fn enter; uis_leave_fn leave; DWORD calls; };
static struct { struct uis_hook *h; DWORD ret, user; } uis_lv[48];
static int uis_lv_n;
static DWORD uis_lv_tid;
static unsigned char *uis_leave_thunk;

static void __attribute__((cdecl, used)) uis_enter_dispatch(struct uis_hook *h, struct uis_regs *r)
{
	DWORD *sp = (DWORD *)(r->esp + (h->mid ? 4 : 0));
	DWORD user = 0;
	h->calls++;
	if (h->enter)
		user = h->enter(r, sp);
	if (h->leave && !h->mid) {
		DWORD tid = GetCurrentThreadId();
		if (!uis_lv_tid)
			uis_lv_tid = tid;
		if (tid == uis_lv_tid && uis_lv_n < 48) {
			uis_lv[uis_lv_n].h = h, uis_lv[uis_lv_n].ret = sp[0], uis_lv[uis_lv_n].user = user;
			uis_lv_n++;
			sp[0] = (DWORD)uis_leave_thunk;
		}
	}
}
static void __attribute__((cdecl, used)) uis_leave_dispatch(struct uis_regs *r)
{
	int i = --uis_lv_n;
	uis_lv[i].h->leave(r, uis_lv[i].user);
	*(DWORD *)r->esp = uis_lv[i].ret; /* the slot the thunk reserved: its ret goes there */
}

static void uis_save_xmm(void)
{
	uis_hex("81EC80000000"); /* sub esp,0x80 */
	for (int i = 0; i < 8; i++)
		uis_b(0xF3), uis_b(0x0F), uis_b(0x7F), uis_b((unsigned char)(0x44 | (i << 3))), uis_b(0x24), uis_b((unsigned char)(i * 16));
}
static void uis_load_xmm(void)
{
	for (int i = 0; i < 8; i++)
		uis_b(0xF3), uis_b(0x0F), uis_b(0x6F), uis_b((unsigned char)(0x44 | (i << 3))), uis_b(0x24), uis_b((unsigned char)(i * 16));
	uis_hex("81C480000000"); /* add esp,0x80 */
}

static int uis_thunk(void)
{
	if (uis_leave_thunk)
		return 1;
	if (!uis_open())
		return 0;
	uis_leave_thunk = uis_here();
	uis_hex("83EC04"); /* sub esp,4: the slot for the return address */
	uis_b(0x60);       /* pushad */
	uis_save_xmm();
	uis_hex("8D842480000000"); /* lea eax,[esp+0x80] = the pushad area */
	uis_b(0x50);
	uis_rel(0xE8, (void *)uis_leave_dispatch);
	uis_hex("83C404");
	uis_load_xmm();
	uis_b(0x61); /* popad */
	uis_b(0xC3); /* ret: to the slot */
	uis_close();
	return !uis_blk_bad;
}

/* the stub of a hook at p, complete, its first n bytes moved into it; 0 = none */
static unsigned char *uis_stub(struct uis_hook *h, unsigned char *p, int n, int rel_at)
{
	if (h->leave && !uis_thunk())
		return 0;
	if (!uis_open())
		return 0;
	unsigned char *stub = uis_here();
	if (h->mid)
		uis_b(0x9C); /* pushfd */
	uis_b(0x60);         /* pushad */
	uis_save_xmm();
	uis_hex("8D842480000000"); /* lea eax,[esp+0x80] */
	uis_b(0x50);               /* push eax: regs */
	uis_b(0x68), uis_d((DWORD)h); /* push hook */
	uis_rel(0xE8, (void *)uis_enter_dispatch);
	uis_hex("83C408");
	uis_load_xmm();
	uis_b(0x61); /* popad */
	if (h->mid)
		uis_b(0x9D); /* popfd */
	for (int i = 0; i < n; i++) {
		if (i == rel_at) {
			int rel = *(int *)(p + i + 1);
			uis_rel(p[i], p + i + 5 + rel);
			i += 4;
		} else
			uis_b(p[i]);
	}
	uis_rel(0xE9, p + n);
	uis_close();
	return uis_blk_bad ? 0 : stub;
}
/* hook at p: the first n bytes are `expect` (hex, at least n bytes) and are moved to the stub; rel_at = offset of an
 * E8/E9 rel32 among them (-1 none). 1 = hooked */
static int uis_attach(struct uis_hook *h, unsigned char *p, const char *expect, int n, int rel_at)
{
	unsigned char *stub = bytes_are(p, expect) && n >= 5 && n <= 15 ? uis_stub(h, p, n, rel_at) : 0;
	return stub && uis_jmp_at(p, stub, n);
}

/* ------------------------------------------------------------------ the scale changed: everything native code reads */
static void uis_changed(void)
{
	unsigned char *s0 = uis_sys();
	float s = uis_session > 1 ? uis_session : 1;
	uis_f.inv = 1.0f / s;
	uis_f.clip_x = uis_f.clip_y = 1, uis_f.quad_x = uis_f.quad_y = 1;
	if (uis_session <= 1 && s0) { /* the game's own values (d3dgl's small-screen scale included) */
		uis_f.clip_x = uis_rf(s0 + 0x358), uis_f.clip_y = uis_rf(s0 + 0x35c);
		uis_f.quad_x = uis_rf(s0 + 0x350), uis_f.quad_y = uis_rf(s0 + 0x354);
	}
	uis_f.tol_lo = -30.0f / s, uis_f.tol_hi = 30.0f / s;
	uis_f.sprite_s = s, uis_f.sprite_half = 0.5f / s;
	uis_f.drag_div = (int)(s * 256.0f + 0.5f);
	int l = (int)(512.0f / s);
	uis_f.light = (DWORD)((float)l * s < 512.0f ? l + 1 : l) << 16; /* rounded up: the whole small picture is filled */
	int want = s > 1 ? 0 : 1;
	if (uis_shadow_at[0] && want != uis_shadow_on) {
		unsigned char b = (unsigned char)want;
		for (int i = 0; i < 4; i++)
			write_code(uis_shadow_at[i] + 2, &b, 1);
		uis_shadow_on = want;
	}
}

/* ------------------------------------------------------------------ W, A, size guard */
static DWORD uis_w_enter(struct uis_regs *r, DWORD *sp)
{
	(void)sp;
	unsigned char *s0 = (unsigned char *)r->ecx;
	int pw = *(int *)(r->ebp + 0x14), ph = (int)r->edx;
	float sx = uis_rf(s0 + 0x350), sy = uis_rf(s0 + 0x354), s = 1;
	char t[16];
	uis_n_window++;
	if (sx == 1 && sy == 1) {
		s = uis_eff(pw, ph);
		if (s > 1)
			uis_set_fields(s0, s); /* d3dgl derives 1/S and the logical size next */
		uis_session = s;
		uis_changed();
	}
	uis_fmt(t, s);
	logline("UISCALE window %d x %d: interface scale %s%s", pw, ph, t, sx == 1 && sy == 1 ? "" : " (d3dgl's own small-screen scale: left alone)");
	return 0;
}
static DWORD uis_a_enter(struct uis_regs *r, DWORD *sp)
{
	(void)r, (void)sp;
	unsigned char *s0 = uis_sys();
	if (!s0)
		return 0;
	int pw = *(int *)(s0 + 0x2f8), ph = *(int *)(s0 + 0x2fc);
	float sx = uis_rf(s0 + 0x350), sy = uis_rf(s0 + 0x354), s = 1;
	char t[16];
	uis_res_seen = 1;
	uis_n_res++;
	if (sx == 1 && sy == 1) {
		s = uis_eff(pw, ph);
		if (s > 1)
			uis_set_scale(s0, s, pw, ph);
	}
	uis_session = (sx == 1 && sy == 1) ? s : 1; /* d3dgl's own small-screen scale: leave it alone */
	uis_changed();
	uis_fmt(t, s);
	if (uis_n_res <= 20)
		logline("UISCALE screen %d x %d: interface scale %s, laid out at %d x %d", pw, ph, t, *(int *)(s0 + 0x360),
		        *(int *)(s0 + 0x364));
	return 0;
}
/* after a d3dgl writer of the logical size returned (a mode set for the mode in use rewrites it as the physical size
 * without reaching A): the size and fields put back the way A sets them */
static void uis_guard_leave(struct uis_regs *r, DWORD user)
{
	(void)r, (void)user;
	if (!uis_res_seen)
		return;
	unsigned char *s0 = uis_sys();
	if (!s0)
		return;
	int pw = *(int *)(s0 + 0x2f8), ph = *(int *)(s0 + 0x2fc);
	if (pw <= 0 || ph <= 0)
		return;
	float want = uis_eff(pw, ph);
	if (want > 1) {
		volatile float inv = 1.0f / want, lw = (float)pw * inv;
		if (*(int *)(s0 + 0x360) == (int)lw && uis_rf(s0 + 0x350) == want && uis_session == want)
			return;
		uis_set_scale(s0, want, pw, ph);
	} else {
		if (uis_session <= 1)
			return;
		uis_set_scale(s0, 1, pw, ph);
	}
	uis_session = want > 1 ? want : 1;
	uis_changed();
	if (++uis_guard_fixes <= 20)
		logline("UISCALE size guard: the logical size set again (%d x %d)", *(int *)(s0 + 0x360), *(int *)(s0 + 0x364));
}

/* C_d3d11gl_apply_screen_resolution 0x1001B430 (this, index, force): the index into the list of the sizes this screen offers
 * (this +0x2D8 their number, +0x2E4 the list: 0x30 bytes each, width, height first) is taken without a look at the number.
 * With a saved window size the screen does not offer (the player had another screen, or another resolution of Windows) the
 * game passes the index of a record it never filled: garbage, a screen of 0 x 0, and the game ends while it starts
 * (the user's PC, 2026-12-22 22:12:36: 3200 x 2000 saved, 3840 x 2160 there; the original game does the same). An index
 * outside the list becomes the entry of the size asked for, else the screen's own size, else the largest. */
static DWORD uis_mode_enter(struct uis_regs *r, DWORD *sp)
{
	unsigned char *ctx = (unsigned char *)r->ecx, *s0 = uis_sys(), *list = 0;
	int n = 0, at = (int)sp[1], best = -1, score = 0, w, h, pw = 0, ph = 0, sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
	if (!ctx || !safe_read(ctx + 0x2d8, &n, 4) || (at >= 0 && at < n) || n <= 0 || n > 4096 || !safe_read(ctx + 0x2e4, &list, 4) || !list)
		return 0;
	if (s0)
		safe_read(s0 + 0x2f8, &pw, 4), safe_read(s0 + 0x2fc, &ph, 4);
	for (int i = 0; i < n; i++) {
		if (!safe_read(list + i * 0x30, &w, 4) || !safe_read(list + i * 0x30 + 4, &h, 4) || w <= 0 || h <= 0 || w > 32768 || h > 32768)
			continue;
		int sc = w == pw && h == ph ? 0x7fffffff : w == sw && h == sh ? 0x7ffffffe : w * h; /* 32768 x 32768 is below both */
		if (best < 0 || sc > score)
			best = i, score = sc;
	}
	if (best < 0)
		return 0;
	safe_read(list + best * 0x30, &w, 4), safe_read(list + best * 0x30 + 4, &h, 4);
	logline("UISCALE start: the game asked for a screen size that is not in this screen's list (entry %d of %d; saved window size %d x %d): %d x %d taken", at, n, pw, ph, w, h);
	sp[1] = (DWORD)best;
	return 0;
}

/* ------------------------------------------------------------------ R: render targets, T: queued text */
#define UIS_SCREEN_TARGET 0xcf4 /* sys +0x840 (screen buffer) +0x4B4 (its target interface) */
static void *uis_rtv(unsigned char *t)
{
	void **vt = *(void ***)t;
	if ((unsigned char *)vt == UIS_D3(0x100e5d8c))
		return *(void **)(t + 0x30);
	typedef void *(THISCALL * rtv_fn)(void *);
	return ((rtv_fn)vt[1])(t);
}
/* S for the screen's own image and images of the physical size (d3dgl's HDR target), 1 for images the game sized */
static float uis_scale_for(unsigned char *s0, unsigned char *t)
{
	if (!t)
		return uis_session;
	int on_screen = uis_rtv(t) == uis_rtv(s0 + UIS_SCREEN_TARGET), full = 0;
	if (*(unsigned char **)t == UIS_D3(0x100e5d8c)) {
		unsigned char *b = t - 0x4b4;
		full = *(int *)(b + 0x14) == *(int *)(s0 + 0x2f8) && *(int *)(b + 0x18) == *(int *)(s0 + 0x2fc);
	}
	return on_screen || full ? uis_session : 1;
}
static DWORD uis_push_enter(struct uis_regs *r, DWORD *sp)
{
	(void)r;
	if (uis_session == 1)
		return 0;
	unsigned char *s0 = uis_sys();
	if (s0)
		uis_set_fields(s0, uis_scale_for(s0, (unsigned char *)sp[1]));
	return 0;
}
static DWORD uis_pop_enter(struct uis_regs *r, DWORD *sp)
{
	(void)r;
	if (uis_session == 1)
		return 0;
	unsigned char *s0 = uis_sys();
	if (!s0)
		return 0;
	int n = *(int *)(s0 + 0x4ec);
	if (n <= 0 || *(DWORD *)(s0 + 0x484 + n * 4) != sp[1])
		return 0; /* not the top: d3dgl ignores it too */
	unsigned char *below = n >= 2 ? *(unsigned char **)(s0 + 0x484 + (n - 1) * 4) : 0;
	uis_set_fields(s0, uis_scale_for(s0, below));
	return 0;
}
union uis_fd { float f; DWORD d; };
static DWORD uis_flush_enter(struct uis_regs *r, DWORD *sp)
{
	(void)r, (void)sp;
	unsigned char *s0 = uis_sys();
	union uis_fd u;
	if (!s0)
		return 0;
	u.f = uis_rf(s0 + 0x350); /* the fields as they were: put back after the flush */
	if (uis_session > 1)
		uis_set_fields(s0, uis_session);
	return u.d;
}
static void uis_flush_leave(struct uis_regs *r, DWORD saved)
{
	(void)r;
	unsigned char *s0 = uis_sys();
	union uis_fd u;
	u.d = saved;
	if (s0 && uis_session > 1 && u.f > 0)
		uis_set_fields(s0, u.f);
}

/* ------------------------------------------------------------------ L: hairlines as one-logical-pixel fills */
static DWORD uis_quad_enter(struct uis_regs *r, DWORD *sp)
{
	if (uis_session <= 1)
		return 0;
	unsigned char *b = (unsigned char *)r->ecx;
	if (*(unsigned char **)b != UIS_D3(0x100e5c78))
		return 0;
	unsigned char *screen = 0;
	if (safe_read(UIS_EX(0x00ed8040), &screen, 4) && screen == b)
		return 0; /* world overlays into the screen buffer (the drag box) keep the 4K hairline */
	int x0 = (int)sp[1], y0 = (int)sp[2], x1 = (int)sp[3], y1 = (int)sp[4];
	int l, rr, t, bt;
	if (y0 == y1 && x0 != x1) {
		t = y0, bt = y0 + 1;
		if (x0 < x1)
			l = x0, rr = x1;
		else
			l = x1 + 1, rr = x0 + 1;
	} else if (x0 == x1 && y0 != y1) {
		l = x0, rr = x0 + 1;
		if (y0 < y1)
			t = y0, bt = y1;
		else
			t = y1 + 1, bt = y0 + 1;
	} else
		return 0;
	DWORD color;
	if (!safe_read((void *)sp[5], &color, 4))
		return 0;
	static short rect[4];
	static DWORD white[4];
	rect[0] = (short)l, rect[1] = (short)rr, rect[2] = (short)t, rect[3] = (short)bt;
	/* the line path's render state never uses the colour: the original draws every line white */
	white[0] = 0xffffffffu, white[1] = white[2] = white[3] = 0;
	unsigned char *s0 = uis_sys();
	if (!s0)
		return 0;
	volatile float layer = (float)(0x1fff - (*(int *)(s0 + 0x164) + 1));
	volatile float depth = layer * 0.0001220703125f;
	typedef void(THISCALL * fill_fn)(void *, short *, DWORD *, float);
	((fill_fn)UIS_D3(0x100323d0))(b, rect, white, depth);
	sp[1] = sp[2] = sp[3] = sp[4] = (DWORD)-30000; /* the original then draws outside every buffer: nothing */
	uis_n_lines++;
	return 0;
}

/* ------------------------------------------------------------------ G: font tex_size = size x S */
static DWORD uis_font_enter(struct uis_regs *r, DWORD *sp)
{
	(void)r;
	int size = (int)sp[3], tex = (int)sp[4];
	uis_n_fonts++;
	if (uis_session > 1 && tex == size && size > 0 && (float)size * uis_session <= 120.0f)
		sp[4] = (DWORD)(int)((float)size * uis_session + 0.5f);
	return 0;
}

/* ------------------------------------------------------------------ P: texel-centre lookups in ps_global.hlsl */
typedef long(WINAPI *uis_compile_fn)(const void *, SIZE_T, const char *, const void *, void *, const char *, const char *,
                                     unsigned, unsigned, void **, void **);
static uis_compile_fn uis_compile_orig;
static struct { const void *src; SIZE_T len; float s; char *out; SIZE_T out_len; } uis_ps[8];
static int uis_ps_n, uis_ps_state; /* 1 edited at least once, -1 markers missing */

static int uis_find(const char *s, SIZE_T n, const char *pat)
{
	SIZE_T m = 0;
	while (pat[m])
		m++;
	for (SIZE_T i = 0; i + m <= n; i++) {
		SIZE_T k = 0;
		while (k < m && s[i + k] == pat[k])
			k++;
		if (k == m)
			return (int)i;
	}
	return -1;
}
/* the source with the two lookups wrapped and the helper before PS(); 0 = markers missing. The helper snaps a lookup to
 * the texel centre where a pixel steps exactly one texel or 1/S of one for every size IRoN offers (1.25 .. 2, 3, 4), so
 * the shader needs no recompile when the size changes during a game (2026-12-03: d3dgl compiles each variant once and
 * keeps it; the first version baked one S in, which then stayed until the next start). `s` is not used any more. */
static char *uis_ps_edit(const char *src, SIZE_T len, float s, SIZE_T *out_len)
{
	(void)s;
	static const char *a = "TextureA.Sample(SamplerA, T0UV)", *b = "TextureB.Sample(SamplerB, T1UV)",
	                  *at = "PS_OUTPUT PS( PS_INPUT IN )";
	int ia = uis_find(src, len, a), ib = uis_find(src, len, b), iat = uis_find(src, len, at);
	int na = lstrlenA(a), nb = lstrlenA(b);
	/* any order (the lookups sit inside PS(), after its header); the three places must not overlap */
	if (ia < 0 || ib < 0 || iat < 0 || (ia < ib + nb && ib < ia + na) || (iat > ia && iat < ia + na) || (iat > ib && iat < ib + nb))
		return 0;
	static const char helper[] =
	    "// IRoN interface scale: texel-centre lookups where a pixel steps exactly one texel or 1/S of one\r\n"
	    "// (S = 1.25, 1.5, 1.75, 2, 3, 4: every size IRoN offers), each within 3 %.\r\n"
	    "bool ronfix_step(float d)\r\n{\r\n\td = abs(d);\r\n"
	    "\treturn abs(d - 1.0f) < 0.03f || abs(d - 0.8f) < 0.024f || abs(d - 0.666667f) < 0.02f || abs(d - 0.571429f) < 0.017143f ||\r\n"
	    "\t       abs(d - 0.5f) < 0.015f || abs(d - 0.333333f) < 0.01f || abs(d - 0.25f) < 0.0075f;\r\n}\r\n"
	    "// the sheets' key colour (255, 0, 255), opaque: padding between pieces, never shown as art (transparent padding\r\n"
	    "// shows nothing and stays as it is)\r\n"
	    "bool ronfix_key(float4 c) { return c.a > 0.99f && c.r > 0.99f && c.g < 0.01f && c.b > 0.99f; }\r\n"
	    "float4 ronfix_sample(Texture2D t, SamplerState s, float2 uv)\r\n{\r\n\tuint w, h;\r\n\tt.GetDimensions(w, h);\r\n"
	    "\tfloat2 sz = float2(w, h);\r\n\tfloat2 tc = uv * sz;\r\n\tfloat2 gx = ddx(uv), gy = ddy(uv);\r\n"
	    "\tfloat2 dx = ddx(tc), dy = ddy(tc);\r\n\tbool snapped = false;\r\n"
	    "\tif (abs(dx.y) < 0.001f && abs(dy.x) < 0.001f) {\r\n"
	    "\t\tif (ronfix_step(dx.x)) { tc.x = floor(tc.x) + 0.5f; snapped = true; }\r\n"
	    "\t\tif (ronfix_step(dy.y)) { tc.y = floor(tc.y) + 0.5f; snapped = true; }\r\n"
	    "\t}\r\n\tfloat4 c = t.SampleGrad(s, tc / sz, gx, gy);\r\n"
	    "\t// a snapped lookup at the edge of a piece drawn a little larger than its art lands on the padding: the\r\n"
	    "\t// nearest texel beside it that is not padding instead\r\n"
	    "\tif (snapped && ronfix_key(c)) {\r\n"
	    "\t\tfloat4 n = t.SampleGrad(s, (tc - float2(1.0f, 0.0f)) / sz, gx, gy);\r\n\t\tif (!ronfix_key(n)) return n;\r\n"
	    "\t\tn = t.SampleGrad(s, (tc + float2(1.0f, 0.0f)) / sz, gx, gy);\r\n\t\tif (!ronfix_key(n)) return n;\r\n"
	    "\t\tn = t.SampleGrad(s, (tc - float2(0.0f, 1.0f)) / sz, gx, gy);\r\n\t\tif (!ronfix_key(n)) return n;\r\n"
	    "\t\tn = t.SampleGrad(s, (tc + float2(0.0f, 1.0f)) / sz, gx, gy);\r\n\t\tif (!ronfix_key(n)) return n;\r\n"
	    "\t}\r\n\treturn c;\r\n}\r\n";
	static const char *ra = "ronfix_sample(TextureA, SamplerA, T0UV)", *rb = "ronfix_sample(TextureB, SamplerB, T1UV)";
	SIZE_T la = 0, lb = 0, lra = 0, lrb = 0, lh = 0;
	while (a[la]) la++;
	while (b[lb]) lb++;
	while (ra[lra]) lra++;
	while (rb[lrb]) lrb++;
	while (helper[lh]) lh++;
	SIZE_T n = len - la - lb + lra + lrb + lh;
	char *o = HeapAlloc(GetProcessHeap(), 0, n + 1);
	if (!o)
		return 0;
	volatile char *w = o; /* volatile: no memcpy (this DLL has none) */
	SIZE_T k = 0;
	for (SIZE_T i = 0; i < len;) {
		if ((int)i == ia) {
			for (SIZE_T j = 0; j < lra; j++) w[k++] = ra[j];
			i += la;
		} else if ((int)i == ib) {
			for (SIZE_T j = 0; j < lrb; j++) w[k++] = rb[j];
			i += lb;
		} else {
			if ((int)i == iat)
				for (SIZE_T j = 0; j < lh; j++) w[k++] = helper[j];
			w[k++] = src[i++];
		}
	}
	w[k] = 0;
	*out_len = k;
	return o;
}
static long WINAPI uis_compile(const void *src, SIZE_T len, const char *name, const void *defs, void *inc, const char *entry,
                               const char *target, unsigned f1, unsigned f2, void **code, void **errs)
{
	/* while a size above normal is in effect or asked for (a start at a screen too small for it compiles it in too,
	 * so a later bigger screen has it); at the normal size the game's own shader */
	if ((uis_session > 1 || uis_asked > 1 || uis_grow) && name && src) {
		int n = lstrlenA(name);
		if (n >= 14 && !lstrcmpiA(name + n - 14, "ps_global.hlsl")) {
			int i;
			for (i = 0; i < uis_ps_n; i++)
				if (uis_ps[i].src == src && uis_ps[i].len == len)
					break;
			if (i == uis_ps_n && uis_ps_n < 8) {
				SIZE_T ol = 0;
				char *o = uis_ps_edit((const char *)src, len, uis_session, &ol);
				uis_ps[i].src = src, uis_ps[i].len = len, uis_ps[i].s = uis_session, uis_ps[i].out = o, uis_ps[i].out_len = ol;
				uis_ps_n++;
				if (o && uis_ps_state != 1)
					logline("UISCALE P: ps_global.hlsl edited in memory (%lu bytes): texel-centre lookups", (unsigned long)ol);
				if (!o && uis_ps_state != -1)
					logline("UISCALE P: ps_global.hlsl is not as expected: compiled as it is");
				uis_ps_state = o ? 1 : -1;
			}
			if (i < uis_ps_n && uis_ps[i].out) {
				long hr = uis_compile_orig(uis_ps[i].out, uis_ps[i].out_len, name, defs, inc, entry, target, f1, f2, code, errs);
				if (hr >= 0)
					return hr;
				logline("UISCALE P: the edited ps_global.hlsl did not compile (0x%08lx): the original", (unsigned long)hr);
				uis_ps[i].out = 0;
			}
		}
	}
	return uis_compile_orig(src, len, name, defs, inc, entry, target, f1, f2, code, errs);
}

/* ------------------------------------------------------------------ imports: a module's slot for an imported function */
static void **uis_iat(unsigned char *mod, const char *dll, const char *fn)
{
	IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)mod;
	IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(mod + dos->e_lfanew);
	IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	if (!dd.VirtualAddress)
		return 0;
	for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(mod + dd.VirtualAddress); d->Name; d++) {
		if (lstrcmpiA((const char *)(mod + d->Name), dll) || !d->OriginalFirstThunk)
			continue;
		IMAGE_THUNK_DATA32 *names = (IMAGE_THUNK_DATA32 *)(mod + d->OriginalFirstThunk);
		void **slots = (void **)(mod + d->FirstThunk);
		for (int i = 0; names[i].u1.AddressOfData; i++) {
			if (names[i].u1.Ordinal & IMAGE_ORDINAL_FLAG32)
				continue;
			IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(mod + names[i].u1.AddressOfData);
			if (!lstrcmpA((const char *)ibn->Name, fn))
				return &slots[i];
		}
	}
	return 0;
}
/* the slot now calls fn; *orig = what it called */
static int uis_iat_hook(unsigned char *mod, const char *dll, const char *name, void *fn, void **orig)
{
	void **slot = uis_iat(mod, dll, name);
	if (!slot || !*slot)
		return 0;
	*orig = *slot;
	return write_code((unsigned char *)slot, (const unsigned char *)&fn, 4);
}
/* a detour: p jumps to fn; the returned trampoline runs the first n bytes (position-independent) and jumps back */
static void *uis_detour(unsigned char *p, const char *expect, int n, void *fn)
{
	if (!bytes_are(p, expect) || !uis_open())
		return 0;
	unsigned char *tr = uis_here();
	for (int i = 0; i < n; i++)
		uis_b(p[i]);
	uis_rel(0xE9, p + n);
	uis_close();
	if (uis_blk_bad || !uis_jmp_at(p, fn, n))
		return 0;
	return tr;
}

/* ------------------------------------------------------------------ X: the interface art at 2x from the art pack
 * The pack (tools/build-art-pack.py, unzipped into the game folder): ronfix\hires\index.txt (name, 1x w, 1x h, SHA-256
 * of the 1x RGBA pixels per line) and <name>.rgba.x (the 2x RGBA pixels, XPRESS Huffman: ntdll RtlDecompressBufferEx).
 * A d3dgl texture is set up by C_texture_init_mip_chain 0x100523D0 (ecx texture; w, h, format, ?, flags, mips, name)
 * and filled from its CPU copy (+0x124) by C_update_texture_mip_level 0x10052E40 (ecx texture; n, mip). For a sheet
 * of the pack (name, 1x size, format 0x10 = R8G8B8A8, one mip) the ID3D11Texture2D made during the set-up is created
 * at 2W x 2H (d3dgl's own +0x2C / +0x30 stay W x H: rects and texture coordinates unchanged), and each upload of mip 0
 * sends the 2x pixels when the CPU copy is the sheet (SHA-256 as in the index; another sheet of the same size: that
 * one), zeros for an empty copy, else a smooth 2x of the copy (a texture tinted at run time). A texture made at 2x is
 * never left to the game's 1x upload. Only while the scale is on at the set-up. */
#define UIS_X_MAX 512
static struct { char stem[48]; int w, h; unsigned char sha[32]; } uis_x[UIS_X_MAX];
static int uis_x_n;
static struct { unsigned char *t; int k, w, h; void *gpu; } uis_xt[UIS_X_MAX];
static int uis_xt_n;
static struct { DWORD tid; int k, made; } uis_xp;
static int uis_x_made, uis_x_sent, uis_x_swapped, uis_x_doubled, uis_x_stale, uis_x_failed;
typedef void(THISCALL *uis_upload_fn)(void *, int, int);
static uis_upload_fn uis_upload_orig;
typedef long(WINAPI *uis_ct2d_fn)(void *, const DWORD *, const void *, void **);
static uis_ct2d_fn uis_ct2d_orig;
typedef long(WINAPI *uis_cd_fn)(void *, int, HMODULE, unsigned, const void *, unsigned, unsigned, void **, void *, void **);
static uis_cd_fn uis_cd_orig;

static int uis_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static void uis_hexsha(const char *h, unsigned char *out)
{
	for (int i = 0; i < 32; i++)
		out[i] = (unsigned char)(uis_hexval(h[2 * i]) * 16 + uis_hexval(h[2 * i + 1]));
}
/* reads a whole file into a heap buffer; 0 = none */
static unsigned char *uis_read_file(const char *path, DWORD *size)
{
	HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	DWORD n = GetFileSize(f, NULL), got = 0;
	unsigned char *b = n != INVALID_FILE_SIZE && n < 0x4000000 ? HeapAlloc(GetProcessHeap(), 0, n + 1) : 0;
	if (b && (!ReadFile(f, b, n, &got, NULL) || got != n))
		HeapFree(GetProcessHeap(), 0, b), b = 0;
	CloseHandle(f);
	if (b)
		b[n] = 0, *size = n;
	return b;
}
/* index.txt -> uis_x; the number of sheets */
static int uis_x_index(const char *text)
{
	uis_x_n = 0;
	for (const char *p = text; *p && uis_x_n < UIS_X_MAX;) {
		const char *s = p;
		int n = 0;
		while (*p && *p != ' ' && *p != '\r' && *p != '\n')
			p++, n++;
		int w = 0, h = 0, ok = n > 0 && n < 48 && *p == ' ';
		if (ok) {
			p++;
			while (*p >= '0' && *p <= '9')
				w = w * 10 + (*p++ - '0');
			ok = *p == ' ';
		}
		if (ok) {
			p++;
			while (*p >= '0' && *p <= '9')
				h = h * 10 + (*p++ - '0');
			ok = *p == ' ' && w > 0 && h > 0 && w <= 4096 && h <= 4096;
		}
		if (ok) {
			p++;
			for (int i = 0; i < 64; i++)
				ok &= uis_hexval(p[i]) >= 0;
		}
		if (ok) {
			for (int i = 0; i < n; i++)
				uis_x[uis_x_n].stem[i] = (char)uis_lower(s[i]);
			uis_x[uis_x_n].stem[n] = 0;
			uis_x[uis_x_n].w = w, uis_x[uis_x_n].h = h;
			uis_hexsha(p, uis_x[uis_x_n].sha);
			uis_x_n++;
			p += 64;
		}
		while (*p && *p != '\n')
			p++;
		if (*p)
			p++;
	}
	return uis_x_n;
}
static int uis_x_by_sha(const unsigned char *sha)
{
	for (int k = 0; k < uis_x_n; k++) {
		int i = 0;
		while (i < 32 && uis_x[k].sha[i] == sha[i])
			i++;
		if (i == 32)
			return k;
	}
	return -1;
}
static int uis_sha256(const unsigned char *data, DWORD n, unsigned char *out)
{
	static BCRYPT_ALG_HANDLE alg;
	typedef NTSTATUS(WINAPI * hash_fn)(BCRYPT_ALG_HANDLE, PUCHAR, ULONG, PUCHAR, ULONG, PUCHAR, ULONG);
	static hash_fn hash;
	if (!alg) {
		HMODULE b = GetModuleHandleA("bcrypt.dll");
		hash = b ? (hash_fn)GetProcAddress(b, "BCryptHash") : 0;
		if (!hash || BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0)
			return 0;
	}
	return hash(alg, NULL, 0, (PUCHAR)data, n, out, 32) >= 0;
}
/* the 2x pixels of sheet k into out (w*h*16 bytes): 1 = done */
static int uis_x_load(int k, unsigned char *out)
{
	typedef LONG(WINAPI * ws_fn)(USHORT, PULONG, PULONG);
	typedef LONG(WINAPI * dec_fn)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, PULONG, PVOID);
	static ws_fn ws;
	static dec_fn dec;
	static void *work;
	if (!dec) {
		HMODULE nt = GetModuleHandleA("ntdll.dll");
		ws = nt ? (ws_fn)GetProcAddress(nt, "RtlGetCompressionWorkSpaceSize") : 0;
		dec = nt ? (dec_fn)GetProcAddress(nt, "RtlDecompressBufferEx") : 0;
		ULONG a = 0, b = 0;
		if (!ws || !dec || ws(4, &a, &b) != 0 || !(work = HeapAlloc(GetProcessHeap(), 0, b ? b : 1))) {
			dec = 0;
			return 0;
		}
	}
	char path[MAX_PATH + 64];
	DWORD n = 0;
	wsprintfA(path, "%sronfix\\hires\\%s.rgba.x", dir, uis_x[k].stem);
	unsigned char *in = uis_read_file(path, &n);
	if (!in)
		return 0;
	ULONG want = (ULONG)uis_x[k].w * (ULONG)uis_x[k].h * 16, got = 0;
	LONG st = dec(4 /* COMPRESSION_FORMAT_XPRESS_HUFF */, out, want, in, n, &got, work);
	HeapFree(GetProcessHeap(), 0, in);
	return st == 0 && got == want;
}
/* a smooth 2x: each 2x pixel what the 1x bilinear filter gives at its centre (weights 3/4, 1/4), colours weighted by
 * alpha; opaque at 1x stays opaque; outside the 1x outline the original pixel (the sheets' rules) */
static void uis_smooth2x(const unsigned char *s, unsigned char *d, int w, int h)
{
	for (int Y = 0; Y < 2 * h; Y++)
		for (int X = 0; X < 2 * w; X++) {
			int y0 = Y >> 1, x0 = X >> 1, y1 = (Y & 1) ? y0 + 1 : y0 - 1, x1 = (X & 1) ? x0 + 1 : x0 - 1;
			if (y1 < 0) y1 = 0;
			if (y1 >= h) y1 = h - 1;
			if (x1 < 0) x1 = 0;
			if (x1 >= w) x1 = w - 1;
			int ys[2] = {y0, y1}, xs[2] = {x0, x1}, wgt[2] = {3, 1}, acc[3] = {0, 0, 0}, aw = 0;
			const unsigned char *o = s + (y0 * w + x0) * 4;
			unsigned char *q = d + (Y * 2 * w + X) * 4;
			for (int i = 0; i < 2; i++)
				for (int j = 0; j < 2; j++) {
					const unsigned char *t = s + (ys[i] * w + xs[j]) * 4;
					int k = wgt[i] * wgt[j];
					aw += k * t[3];
					for (int c = 0; c < 3; c++)
						acc[c] += k * t[3] * t[c];
				}
			if (o[3] <= 1) {
				q[0] = o[0], q[1] = o[1], q[2] = o[2], q[3] = 0;
				continue;
			}
			for (int c = 0; c < 3; c++)
				q[c] = aw ? (unsigned char)((acc[c] + aw / 2) / aw) : o[c];
			q[3] = o[3] == 255 ? 255 : (unsigned char)((aw + 8) / 16);
		}
}
static int uis_xt_find(const unsigned char *t)
{
	for (int i = 0; i < uis_xt_n; i++)
		if (uis_xt[i].t == t)
			return i;
	return -1;
}
static void uis_xt_forget(const unsigned char *t)
{
	int i = uis_xt_find(t);
	if (i >= 0)
		uis_xt[i] = uis_xt[--uis_xt_n];
}
static long WINAPI uis_ct2d(void *dev, const DWORD *d, const void *init, void **pp)
{
	if (uis_xp.tid && !uis_xp.made && uis_xp.tid == GetCurrentThreadId() && d && !init && (int)d[0] == uis_x[uis_xp.k].w &&
	    (int)d[1] == uis_x[uis_xp.k].h && d[2] <= 1 && d[4] == 28 /* DXGI_FORMAT_R8G8B8A8_UNORM */) {
		DWORD nd[11];
		for (int i = 0; i < 11; i++)
			nd[i] = d[i];
		nd[0] *= 2, nd[1] *= 2;
		uis_xp.made = 1;
		return uis_ct2d_orig(dev, nd, init, pp);
	}
	return uis_ct2d_orig(dev, d, init, pp);
}
static long WINAPI uis_create_device(void *ad, int type, HMODULE sw, unsigned fl, const void *lv, unsigned nlv, unsigned sdk,
                                     void **dev, void *got, void **ctx)
{
	long hr = uis_cd_orig(ad, type, sw, fl, lv, nlv, sdk, dev, got, ctx);
	if (hr >= 0 && dev && *dev && !uis_ct2d_orig) {
		void **vt = *(void ***)*dev, *fn = (void *)uis_ct2d;
		uis_ct2d_orig = (uis_ct2d_fn)vt[5]; /* ID3D11Device::CreateTexture2D */
		if (!write_code((unsigned char *)&vt[5], (const unsigned char *)&fn, 4))
			uis_ct2d_orig = 0;
	}
	return hr;
}
/* the game string object at o: [0] ptr, +6 start, +8 length, +10 flags (bit 0: the text is right there) */
static int uis_wstr(const unsigned char *o, WCHAR *out, int max)
{
	unsigned short len = 0, ofs = 0;
	unsigned char fl = 0;
	const unsigned char *first = 0, *base = 0;
	out[0] = 0;
	if (!o || !safe_read(o + 8, &len, 2) || !safe_read(o + 6, &ofs, 2) || !safe_read(o + 10, &fl, 1) || !safe_read(o, &first, 4) ||
	    !first || !len)
		return 0;
	if (fl & 1)
		base = first;
	else if (!safe_read(first, &base, 4) || !base)
		return 0;
	if (len >= max)
		len = (unsigned short)(max - 1);
	if (!safe_read(base + ofs * 2, out, len * 2))
		return 0;
	out[len] = 0;
	return len;
}
static DWORD uis_xinit_enter(struct uis_regs *r, DWORD *sp)
{
	unsigned char *t = (unsigned char *)r->ecx;
	uis_xt_forget(t); /* set up again: the game reuses texture objects */
	if (uis_session <= 1 || !uis_x_n)
		return 0;
	WCHAR name[200];
	int n = uis_wstr((const unsigned char *)sp[7], name, 200), s = n;
	while (s > 0 && name[s - 1] != L'\\' && name[s - 1] != L'/')
		s--;
	if (n - s < 5 || n - s > 52 || uis_lower(name[n - 4]) != '.' || uis_lower(name[n - 3]) != 't' || uis_lower(name[n - 2]) != 'g' ||
	    uis_lower(name[n - 1]) != 'a')
		return 0;
	char stem[48];
	int m = n - 4 - s;
	for (int i = 0; i < m; i++)
		stem[i] = (char)uis_lower(name[s + i] < 128 ? name[s + i] : '?');
	stem[m] = 0;
	for (int k = 0; k < uis_x_n; k++)
		if (!lstrcmpA(uis_x[k].stem, stem)) {
			if ((int)sp[1] != uis_x[k].w || (int)sp[2] != uis_x[k].h || sp[3] != 0x10 || (int)sp[6] > 1)
				return 0;
			uis_xp.tid = GetCurrentThreadId(), uis_xp.k = k, uis_xp.made = 0;
			return (DWORD)t;
		}
	return 0;
}
static void uis_xinit_leave(struct uis_regs *r, DWORD user)
{
	(void)r;
	if (!user)
		return;
	if (uis_xp.made && uis_xt_n < UIS_X_MAX) {
		unsigned char *t = (unsigned char *)user;
		uis_xt[uis_xt_n].t = t, uis_xt[uis_xt_n].k = uis_xp.k;
		uis_xt[uis_xt_n].w = uis_x[uis_xp.k].w, uis_xt[uis_xt_n].h = uis_x[uis_xp.k].h;
		uis_xt[uis_xt_n].gpu = *(void **)(t + 4);
		uis_xt_n++;
		uis_x_made++;
	}
	uis_xp.tid = 0;
}
static void THISCALL uis_upload(unsigned char *t, int n, int mip)
{
	int i = uis_xt_find(t);
	if (i < 0) {
		uis_upload_orig(t, n, mip);
		return;
	}
	int w = uis_xt[i].w, h = uis_xt[i].h;
	if (*(int *)(t + 0x2c) != w || *(int *)(t + 0x30) != h || *(int *)(t + 0x24) != 0x10 ||
	    (uis_xt[i].gpu && *(void **)(t + 4) != uis_xt[i].gpu)) {
		uis_xt_forget(t); /* no longer the texture X made */
		uis_x_stale++;
		uis_upload_orig(t, n, mip);
		return;
	}
	if (mip != 0)
		return; /* one mip only (checked at the set-up) */
	void *tex = *(void **)(t + 4);
	unsigned char *buf = *(unsigned char **)(t + 0x124), sha[32];
	unsigned char *s0 = uis_sys();
	if (!tex || !buf || !s0)
		return;
	DWORD bytes = (DWORD)w * (DWORD)h * 4;
	unsigned char *data = HeapAlloc(GetProcessHeap(), 0, bytes * 4);
	if (!data)
		return;
	int k = uis_sha256(buf, bytes, sha) ? uis_x_by_sha(sha) : -1, done = 0;
	if (k >= 0 && uis_x[k].w == w && uis_x[k].h == h && uis_x_load(k, data)) {
		done = 1;
		uis_x_sent++;
		if (k != uis_xt[i].k)
			uis_x_swapped++;
		if (uis_x_sent == 1)
			logline("UISCALE X: the first interface sheet went up at 2x (%s)", uis_x[k].stem);
	} else if (k >= 0)
		uis_x_failed++;
	if (!done) {
		DWORD z = 0;
		while (z < bytes && !buf[z])
			z++;
		if (z == bytes) { /* an empty copy: an empty 2x texture */
			for (DWORD j = 0; j < bytes * 4; j++)
				data[j] = 0;
		} else {
			uis_smooth2x(buf, data, w, h);
			if (++uis_x_doubled <= 10)
				logline("UISCALE X: %s at 2x from the game's own pixels (smoothed: no sheet of the pack has them)",
				        uis_x[uis_xt[i].k].stem);
		}
	}
	void *ctx = *(void **)(s0 + 0x47c);
	typedef void(WINAPI * upd_fn)(void *, void *, unsigned, const void *, const void *, unsigned, unsigned);
	if (ctx)
		((upd_fn)(*(void ***)ctx)[48])(ctx, tex, 0, NULL, data, (unsigned)w * 8, 0); /* UpdateSubresource */
	HeapFree(GetProcessHeap(), 0, data);
}
static struct uis_hook uis_h_xinit = {"X set-up", 0, uis_xinit_enter, uis_xinit_leave, 0};
/* 1 = X on */
static int uis_x_install(void)
{
	char path[MAX_PATH + 32];
	DWORD n = 0;
	wsprintfA(path, "%sronfix\\hires\\index.txt", dir);
	unsigned char *t = uis_read_file(path, &n);
	if (!t)
		return 0;
	uis_x_index((const char *)t);
	HeapFree(GetProcessHeap(), 0, t);
	if (!uis_x_n || !bytes_are(UIS_D3(0x100523d0), "558bec6aff68") || !bytes_are(UIS_D3(0x10052e40), "558bec83ec20"))
		return 0;
	void *cd = 0;
	if (!uis_iat_hook(uis_d3d, "d3d11.dll", "D3D11CreateDevice", (void *)uis_create_device, &cd))
		return 0;
	uis_cd_orig = (uis_cd_fn)cd;
	uis_upload_orig = (uis_upload_fn)uis_detour(UIS_D3(0x10052e40), "558bec83ec20", 6, (void *)uis_upload);
	if (!uis_upload_orig || !uis_attach(&uis_h_xinit, UIS_D3(0x100523d0), "558bec6aff68", 5, -1))
		return 0;
	return 1;
}

/* ------------------------------------------------------------------ C2: cursors at an exact size
 * d3dgl shows the game's cursors as Windows cursors: LoadCursorW(the exe, id) (N_set_cursor_image 0x100251B0, which
 * keeps one handle per id at 0x100FB3A8, 500 ids). LoadCursorW gives the 32 px pictures the size of Windows' pointer
 * setting (48 on the user's PC), so every size is loaded at its exact pixel size instead: 32 = the exe's own picture
 * (LoadImageW at 32 x 32), 24 / 40 / 48 / 56 / 64 = the pack's ronfix\hires\cursors\<id>@<px>.cur (64: <id>.cur).
 * [display] Cursor = the size x 32 (0.75 .. 2); without it the interface scale (at most 2); 0 or neither = untouched.
 * A size the pack does not have: the game's own cursor, as without IRoN. */
static int uis_cursor_px;    /* 0 = untouched */
static int uis_cur_cache_ok; /* d3dgl's handle cache found: a new size shows at once */
static unsigned uis_cur_swapped;
typedef HCURSOR(WINAPI *uis_lc_fn)(HINSTANCE, LPCWSTR);
static uis_lc_fn uis_lc_orig;
static HCURSOR WINAPI uis_load_cursor(HINSTANCE h, LPCWSTR id)
{
	if (uis_cursor_px > 0 && h && h == (HINSTANCE)exe_base && (ULONG_PTR)id < 0x10000) {
		HANDLE c = 0;
		if (uis_cursor_px == 32)
			c = LoadImageW(h, id, IMAGE_CURSOR, 32, 32, 0);
		else {
			WCHAR path[MAX_PATH + 64];
			char p8[MAX_PATH + 64];
			if (uis_cursor_px == 64)
				wsprintfA(p8, "%sronfix\\hires\\cursors\\%u.cur", dir, (unsigned)(ULONG_PTR)id);
			else
				wsprintfA(p8, "%sronfix\\hires\\cursors\\%u@%d.cur", dir, (unsigned)(ULONG_PTR)id, uis_cursor_px);
			MultiByteToWideChar(CP_ACP, 0, p8, -1, path, MAX_PATH + 64);
			c = LoadImageW(NULL, path, IMAGE_CURSOR, 0, 0, LR_LOADFROMFILE);
		}
		if (c) {
			uis_cur_swapped++;
			return (HCURSOR)c;
		}
	}
	return uis_lc_orig(h, id);
}
/* the cursor size changed: d3dgl's cached handles go, so the next cursor shown is loaded at the new size */
static void uis_cur_flush(void)
{
	if (!uis_cur_cache_ok)
		return;
	DWORD *c = (DWORD *)UIS_D3(0x100fb3a8);
	for (int i = 0; i < 500; i++)
		c[i] = 0;
}
/* d3dgl reaches LoadCursorW through its own lazily resolved pointer at 0x100F8A1C, which holds the resolver thunk
 * C_call_load_cursor 0x10001378 until the first call and LoadCursorW after it: IRoN's wrapper goes into that pointer */
static int uis_cur_install(void)
{
	HMODULE u = GetModuleHandleA("user32.dll");
	void *real = u ? (void *)GetProcAddress(u, "LoadCursorW") : 0, **slot = (void **)UIS_D3(0x100f8a1c), *cur = 0, *fn = (void *)uis_load_cursor;
	if (!real || !safe_read(slot, &cur, 4) || (cur != (void *)UIS_D3(0x10001378) && cur != real) ||
	    !bytes_are(UIS_D3(0x10001378), "68"))
		return 0;
	uis_lc_orig = (uis_lc_fn)real;
	if (!write_code((unsigned char *)slot, (const unsigned char *)&fn, 4))
		return 0;
	DWORD want = (DWORD)UIS_D3(0x100fb3a8);
	const unsigned char *f = UIS_D3(0x100251b0);
	for (int i = 0; i + 4 <= 0x60 && !uis_cur_cache_ok; i++)
		uis_cur_cache_ok = *(const DWORD *)(f + i) == want;
	return 1;
}

/* ------------------------------------------------------------------ OPT: both sizes in the game's own Options
 * The Graphics tab is laid out by Data\optionswin.xml: the game is handed a copy (ronfix\optionswin-ronfix.xml, written
 * at start-up) with two dropdowns in the tab's free right column, and a copy of Data\help.xml with their help lines
 * (else the game writes "text needed" entries into its own help.xml). Both through a hook on Windows' CreateFileW
 * (kernelbase, the hot-patch prologue checked): reads of those two files get the copies; writes of help.xml /
 * string_lookup.xml go to ronfix\game-wrote-*.xml, so the game folder stays as it is. After the tab's set-up
 * (0x0082E750) both are found by name (window vtable +0x68), cleared (0x00526CD0) and filled (0x00526FA0) with values
 * in percent, the current one at +0x568; interface sizes that do not fit the screen are greyed (entry +0x38 bit 2). A
 * click stores the row's value itself (N_commit_selection 0x00527BB0 with the parent pointer +0x74 hidden: the parent
 * would apply it to its own control of that id). Read on "Change to Resolution" (0x0082E8A0) and on the Options' OK
 * (C_read_graphics_options_from_ui 0x0082F320): a new interface size makes the game rebuild its interface by its own
 * call (the byte 0xCAE5FA set at the check 0x0082FCD4; at the call 0x0082FCEF DL cleared, so no "keep this
 * resolution?", and the byte cleared again); the mode set inside the rebuild ends in d3dgl 0x1001B430, whose size guard
 * sets the new scale. A new cursor size empties d3dgl's cursor cache. Both are saved in ronfix.ini ([display]).
 * Core v33: a third dropdown, the Graphics level (gfxfix.c), in the tab's middle column under the game's own
 * Anti-Aliasing checkbox (the right column ends where the Notifications box starts); it applies at once. */
static char uis_ini[MAX_PATH];
static WCHAR uis_opt_xml[MAX_PATH], uis_help_xml[MAX_PATH], uis_sink_help[MAX_PATH], uis_sink_str[MAX_PATH];
static int uis_opt_on, uis_opt_rescale, uis_opt_weset, uis_opt_filled, uis_opt_swapped, uis_help_reads, uis_help_sunk;
static unsigned char *uis_opt_combo[3]; /* the interface / cursor / graphics dropdowns of the tab now open */
static int uis_opt_shown[3];            /* the values they were filled with: only a value the player changed counts */
static const int uis_ui_steps[5] = {100, 125, 150, 175, 200}, uis_cur_steps[6] = {75, 100, 125, 150, 175, 200};
static const WCHAR *const uis_ui_text[5] = {L"Interface: normal", L"Interface: 1.25x", L"Interface: 1.5x", L"Interface: 1.75x",
                                            L"Interface: 2x"};
#define UIS_FIT 99 /* "Fit my screen" in the list */
static const WCHAR *const uis_cur_text[6] = {L"Cursor: small", L"Cursor: normal", L"Cursor: 1.25x", L"Cursor: 1.5x",
                                             L"Cursor: 1.75x", L"Cursor: 2x"};
/* the Graphics lines 0..4 (gfx_choose) as the values 1000..1004 (apart from the sizes' percent values) */
#define UIS_GFX_V 1000
static const WCHAR *const uis_gfx_text[5] = {L"Graphics: normal", L"Graphics: sharper", L"Graphics: sharper + SMAA", L"Graphics: enhanced", L"Enhanced + buildings, units"};
static unsigned char uis_gs[20][0x14]; /* game strings: [0..4] interface, [5..10] cursor, [11] / [12] / [16] the names,
                                        * [13..15], [17] and [18] graphics, [19] "fit my screen" */

/* a game string (0x14 bytes) holding its text inline (flag bit 0), as the core builds them */
static unsigned char *uis_gstr(int k, const WCHAR *text)
{
	unsigned char *g = uis_gs[k];
	unsigned short n = (unsigned short)lstrlenW(text);
	*(const WCHAR **)g = text;
	*(unsigned short *)(g + 4) = n, *(unsigned short *)(g + 6) = 0, *(unsigned short *)(g + 8) = n;
	g[10] = 1, g[11] = *UIS_EX(0x00cc2311);
	*(DWORD *)(g + 12) = 0, *(DWORD *)(g + 16) = 0;
	return g;
}
/* `src` with `ins` put in right after the first `end` that follows `anchor`; 0 = an anchor missing or `already` there.
 * `anchor` may be a chain "a|b|c": each part searched after the one before (help.xml has a FULLSCREEN entry among
 * the Options' checkboxes before the one among its dropdowns, 2026-12-03) */
static char *uis_insert_after(const char *src, DWORD n, const char *anchor, const char *end, const char *ins, const char *already, DWORD *out_n)
{
	if (uis_find(src, n, already) >= 0)
		return 0;
	int a = 0;
	char part[64];
	for (const char *p = anchor; *p;) {
		int k = 0;
		while (*p && *p != '|' && k < 63)
			part[k++] = *p++;
		part[k] = 0;
		if (*p == '|')
			p++;
		int f = uis_find(src + a, n - (DWORD)a, part);
		if (f < 0)
			return 0;
		a += f;
	}
	int e = uis_find(src + a, n - (DWORD)a, end);
	if (e < 0)
		return 0;
	DWORD at = (DWORD)(a + e + lstrlenA(end)), li = (DWORD)lstrlenA(ins);
	char *o = HeapAlloc(GetProcessHeap(), 0, n + li + 1);
	if (!o)
		return 0;
	volatile char *w = o;
	DWORD k = 0;
	for (DWORD i = 0; i < at; i++) w[k++] = src[i];
	for (DWORD i = 0; i < li; i++) w[k++] = ins[i];
	for (DWORD i = at; i < n; i++) w[k++] = src[i];
	w[k] = 0;
	*out_n = k;
	return o;
}
static int uis_write_file(const char *path, const char *data, DWORD n)
{
	HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD w = 0;
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int ok = WriteFile(f, data, n, &w, NULL) && w == n;
	CloseHandle(f);
	return ok;
}
static const char uis_layout_ins[] = "\r\n\t\t\t<POSITIONING x=\"530\" y=\"88\" inc_y=\"24\">"
                                     "\r\n\t\t\t\t<COMBOBOX name=\"ronfix_uiscale\" id=\"7301\" width=\"220\" height=\"22\"/>"
                                     "\r\n\t\t\t\t<COMBOBOX name=\"ronfix_cursor\" id=\"7302\" width=\"220\" height=\"22\"/>"
                                     "\r\n\t\t\t</POSITIONING>"
                                     "\r\n\t\t\t<POSITIONING x=\"300\" y=\"112\" inc_y=\"24\">"
                                     "\r\n\t\t\t\t<COMBOBOX name=\"ronfix_graphics\" id=\"7303\" width=\"220\" height=\"22\"/>"
                                     "\r\n\t\t\t</POSITIONING>";
static const char uis_help_ins[] = "\r\n\t\t\t<ENTRY name=\"RONFIX_UISCALE\">\r\n\t\t\t\t<STRING>IRoN: draws the menus, panels and "
                                   "text larger on big screens while the 3D view stays sharp. Sizes that do not fit this screen "
                                   "are greyed out.</STRING>\r\n\t\t\t</ENTRY>\r\n\t\t\t<ENTRY name=\"RONFIX_CURSOR\">\r\n\t\t\t\t"
                                   "<STRING>IRoN: the size of the mouse pointer.</STRING>\r\n\t\t\t</ENTRY>\r\n\t\t\t"
                                   "<ENTRY name=\"RONFIX_GRAPHICS\">\r\n\t\t\t\t<STRING>IRoN: a sharper picture of the 3D world (buildings, "
                                   "units, the land). SMAA also smooths edges, in place of the game's own Anti-Aliasing. "
                                   "Enhanced adds new trees, ground, light and shadows, and a closer camera on the mouse wheel; it needs a "
                                   "good graphics card. The last line has new buildings and units of the Ancient Age as well. Menus and text stay as they are.</STRING>\r\n\t\t\t</ENTRY>";
/* presets.c's name box in the lobby (an EDITBOX: the game looks its help up by name, SETUPWIN/EDITBOX/<name>, and
 * without an entry shows "Text needed ..."; live 2026-12-20). Put in the same help copy, whether presets are on or not
 * (an entry for a control that is not there is never read). */
static const char uis_help_setup_ins[] = "\r\n\t\t\t<ENTRY name=\"RONFIX_PRESET_NAME\">\r\n\t\t\t\t<STRING>IRoN: the name for a new preset of "
                                         "these options. Type it, then choose Save in the Preset list above.</STRING>\r\n\t\t\t</ENTRY>";
/* the two copies the game is handed; 1 = the layout copy is there (the help copy is optional) */
static int uis_opt_files(void)
{
	char p[MAX_PATH + 64], q[MAX_PATH + 64];
	DWORD n = 0, on = 0;
	wsprintfA(p, "%sData\\optionswin.xml", dir);
	char *src = (char *)uis_read_file(p, &n), *o = 0;
	if (src)
		o = uis_insert_after(src, n, "name=\"show_units_behind\"", "</POSITIONING>", uis_layout_ins, "ronfix_uiscale", &on);
	wsprintfA(q, "%sronfix", dir);
	CreateDirectoryA(q, NULL);
	wsprintfA(q, "%sronfix\\optionswin-ronfix.xml", dir);
	int ok = o && uis_write_file(q, o, on);
	if (ok)
		MultiByteToWideChar(CP_ACP, 0, q, -1, uis_opt_xml, MAX_PATH);
	if (src)
		HeapFree(GetProcessHeap(), 0, src);
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	wsprintfA(p, "%sData\\help.xml", dir);
	src = (char *)uis_read_file(p, &n), o = 0;
	if (src)
		o = uis_insert_after(src, n, "<OPTIONSWIN>|<COMBOBOX>|<ENTRY name=\"FULLSCREEN\">", "</ENTRY>", uis_help_ins, "RONFIX_UISCALE", &on);
	DWORD on2 = 0;
	char *o2 = o ? uis_insert_after(o, on, "<SETUPWIN>|<EDITBOX>|<ENTRY name=\"CHAT_SEND\">", "</ENTRY>", uis_help_setup_ins, "RONFIX_PRESET_NAME", &on2) : 0;
	if (o2) {
		HeapFree(GetProcessHeap(), 0, o);
		o = o2, on = on2;
	}
	wsprintfA(q, "%sronfix\\help-ronfix.xml", dir);
	if (o && uis_write_file(q, o, on))
		MultiByteToWideChar(CP_ACP, 0, q, -1, uis_help_xml, MAX_PATH);
	if (src)
		HeapFree(GetProcessHeap(), 0, src);
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	wsprintfA(q, "%sronfix\\game-wrote-help.xml", dir);
	MultiByteToWideChar(CP_ACP, 0, q, -1, uis_sink_help, MAX_PATH);
	wsprintfA(q, "%sronfix\\game-wrote-string_lookup.xml", dir);
	MultiByteToWideChar(CP_ACP, 0, q, -1, uis_sink_str, MAX_PATH);
	return ok;
}
/* path ends in "data\<name>" (any case) after a separator or at its start */
static int uis_is_data_file(const WCHAR *p, const WCHAR *name)
{
	int n = lstrlenW(p), m = lstrlenW(name);
	if (n < m + 5)
		return 0;
	const WCHAR *t = p + n - m - 5;
	if (t > p && t[-1] != L'\\' && t[-1] != L'/')
		return 0;
	static const WCHAR data[] = L"data";
	for (int i = 0; i < 4; i++)
		if ((t[i] | 32) != data[i])
			return 0;
	if (t[4] != L'\\' && t[4] != L'/')
		return 0;
	for (int i = 0; i < m; i++) {
		WCHAR c = t[5 + i];
		if (c >= L'A' && c <= L'Z')
			c = (WCHAR)(c + 32);
		if (c != name[i])
			return 0;
	}
	return 1;
}
/* another user of the CreateFileW hook (the sound pack, soundpack.c): may point sp[1] elsewhere; 1 = done */
static int (*uis_cf_more)(DWORD *sp);
static DWORD uis_createfile_enter(struct uis_regs *r, DWORD *sp)
{
	(void)r;
	const WCHAR *p = (const WCHAR *)sp[1];
	if (!p || IsBadReadPtr(p, 2))
		return 0;
	if (uis_cf_more && uis_cf_more(sp))
		return 0;
	int write = (sp[2] & GENERIC_WRITE) != 0;
	if (uis_opt_xml[0] && !write && uis_is_data_file(p, L"optionswin.xml")) {
		sp[1] = (DWORD)uis_opt_xml;
		uis_opt_swapped++;
	} else if (uis_is_data_file(p, L"help.xml")) {
		if (write)
			sp[1] = (DWORD)uis_sink_help, uis_help_sunk++;
		else if (uis_help_xml[0])
			sp[1] = (DWORD)uis_help_xml, uis_help_reads++;
	} else if (write && uis_is_data_file(p, L"string_lookup.xml"))
		sp[1] = (DWORD)uis_sink_str;
	return 0;
}

typedef unsigned char *(THISCALL *uis_find_fn)(void *, void *, int, int);
static unsigned char *uis_opt_find(unsigned char *pane, int which)
{
	void **vt = 0;
	if (!pane || !safe_read(pane, &vt, 4) || !vt)
		return 0;
	unsigned char *g = which == 2 ? uis_gstr(16, L"ronfix_graphics") : which ? uis_gstr(12, L"ronfix_cursor") :
	                   uis_gstr(11, L"ronfix_uiscale");
	return ((uis_find_fn)vt[0x68 / 4])(pane, g, -1, 0);
}
static int uis_is_gfx(int v) /* a value of the Graphics dropdown: a click is taken and read at OK by this one rule */
{
	return v >= UIS_GFX_V && v < UIS_GFX_V + GFX_LINES;
}
static int uis_nearest(const int *steps, int n, int x)
{
	int b = 100;
	for (int i = 0; i < n; i++)
		if ((steps[i] > x ? steps[i] - x : x - steps[i]) < (b > x ? b - x : x - b))
			b = steps[i];
	return b;
}
static float uis_fit(void)
{
	unsigned char *s0 = uis_sys();
	if (!s0)
		return 2;
	float fx = (float)*(int *)(s0 + 0x2f8) / 1920.0f, fy = (float)*(int *)(s0 + 0x2fc) / 1080.0f;
	return fx < fy ? fx : fy;
}
/* ---- one size for the player, kept in two places: the game's own screen has [display] UIScale, as in every IRoN; the new match screen has [interface] MatchSize, so that the way back to the original look
 * brings its size back, too. -1 (nobody chose): Faithful as UIScale says, Glass as large as the screen allows. 1: "Fit my screen". 100 to 200: a step. The player sees one setting, in Options, on the
 * page "New look" and in the game menu (F10); each shows and changes the one that counts now. */
static int uis_msize = -1;
static void uis_by_look(int what)
{
	uis_what = what;
	if (uis_own < 1)
		return;
	uis_asked = uis_own, uis_grow = 0;
	if (what && uis_msize == UIS_FIT)
		uis_asked = 1, uis_grow = 2;
	else if (what && uis_msize >= 100)
		uis_asked = (float)uis_msize / 100.0f;
	else if (what == 2 && uis_own == 1)
		uis_grow = 1;
}
static float uis_due(void) /* the size there should be on this screen */
{
	unsigned char *s0 = uis_sys();
	int w = s0 ? *(int *)(s0 + 0x2f8) : 0, h = s0 ? *(int *)(s0 + 0x2fc) : 0;
	return w > 0 && h > 0 ? uis_eff(w, h) : uis_session > 1 ? uis_session : 1;
}
static int uis_choice(void) /* the line of the list; at a screen too small for the asked size, "normal" */
{
	float s = uis_due();
	return uis_grow == 2 || (uis_grow && s > 1) ? UIS_FIT : uis_nearest(uis_ui_steps, 5, (int)(s * 100.0f + 0.5f));
}
static void uis_size_set(int v)
{
	char t[8];
	if (uis_what) {
		uis_msize = v;
		wsprintfA(t, "%d", v == UIS_FIT ? 1 : v);
		if (uis_ini[0])
			WritePrivateProfileStringA("interface", "MatchSize", t, uis_ini);
	} else if (v >= 100)
		uis_own = (float)v / 100.0f;
	uis_by_look(uis_what);
}
static void uis_opt_fill(unsigned char *combo, int cursor, int cur, float fit)
{
	typedef void(__attribute__((fastcall)) * clear_fn)(void *);
	typedef int(THISCALL * add_fn)(void *, void *, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
	((clear_fn)UIS_EX(0x00526cd0))(combo);
	const DWORD *col = (const DWORD *)UIS_EX(0x00ebea04);
	int n = cursor || uis_what ? 6 : 5; /* "fit my screen" is the last line, for the new match screen only */
	for (int i = 0; i < n; i++) {
		unsigned char *g = cursor ? uis_gstr(5 + i, uis_cur_text[i]) : i == 5 ? uis_gstr(19, L"Interface: fit my screen") : uis_gstr(i, uis_ui_text[i]);
		((add_fn)UIS_EX(0x00526fa0))(combo, g, cursor ? uis_cur_steps[i] : i == 5 ? UIS_FIT : uis_ui_steps[i], col[0], col[1], col[2], col[0], col[1],
		                             col[2], 0, 0);
	}
	int have = *(int *)(combo + 0x274);
	unsigned char **arr = *(unsigned char ***)(combo + 0x280);
	for (int i = 0; !cursor && arr && i < have && i < 5; i++)
		if (uis_ui_steps[i] > 100 && (float)uis_ui_steps[i] / 100.0f > fit + 1e-6f)
			*(DWORD *)(arr[i] + 0x38) |= 4; /* greyed, as the resolution list greys modes */
	*(int *)(combo + 0x568) = cur;
}
/* the Graphics dropdown: its levels (only "normal" when d3dgl.dll is not the known build, "enhanced" only with its files or where they can be fetched: gfxfetch.c) */
static void uis_opt_fill_gfx(unsigned char *combo, int cur)
{
	typedef void(__attribute__((fastcall)) * clear_fn)(void *);
	typedef int(THISCALL * add_fn)(void *, void *, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
	((clear_fn)UIS_EX(0x00526cd0))(combo);
	const DWORD *col = (const DWORD *)UIS_EX(0x00ebea04);
	int n = !gfx_available() ? 1 : land_there() || ga_possible() ? GFX_LAND + 1 + (PART_BUILD || PART_UNITS) : 3;
	for (int i = 0; i < n; i++)
		((add_fn)UIS_EX(0x00526fa0))(combo, uis_gstr(i < 3 ? 13 + i : 14 + i, i >= GFX_LAND ? ga_label(i - GFX_LAND) : uis_gfx_text[i]), UIS_GFX_V + i, col[0], col[1], col[2], col[0],
		                             col[1], col[2], 0, 0);
	*(int *)(combo + 0x568) = n > 1 ? cur : UIS_GFX_V;
}
static DWORD uis_opt_setup_enter(struct uis_regs *r, DWORD *sp)
{
	(void)sp;
	return r->ecx;
}
static void uis_opt_setup_leave(struct uis_regs *r, DWORD pane)
{
	(void)r;
	unsigned char *ui = uis_opt_find((unsigned char *)pane, 0), *cu = uis_opt_find((unsigned char *)pane, 1),
	              *gx = uis_opt_find((unsigned char *)pane, 2);
	uis_opt_combo[0] = ui, uis_opt_combo[1] = cu, uis_opt_combo[2] = gx;
	/* the size in effect is shown (at a screen too small for the asked one, "normal"); a plain OK must not turn that
	 * into the setting (2026-12-03: at 1920 x 1080 an OK saved the asked 1.25 as 1) */
	uis_opt_shown[0] = uis_choice();
	uis_opt_shown[1] = uis_nearest(uis_cur_steps, 6, uis_cursor_px ? uis_cursor_px * 100 / 32 : 100);
	if (ui)
		uis_opt_fill(ui, 0, uis_opt_shown[0], uis_fit());
	if (cu)
		uis_opt_fill(cu, 1, uis_opt_shown[1], 99);
	uis_opt_shown[2] = UIS_GFX_V + gfx_line();
	if (gx)
		uis_opt_fill_gfx(gx, uis_opt_shown[2]);
	if (++uis_opt_filled <= 3)
		logline("UISCALE Options: the Graphics tab's size dropdowns %s / %s, graphics %s (layout copy read %d, help copy read %d, "
		        "help writes kept out %d; cursors loaded at size %u)", ui ? "filled" : "NOT FOUND", cu ? "filled" : "NOT FOUND",
		        gx ? "filled" : "NOT FOUND", uis_opt_swapped, uis_help_reads, uis_help_sunk, uis_cur_swapped);
}
static void uis_opt_save(void)
{
	char v[16];
	if (!uis_ini[0])
		return;
	uis_fmt(v, uis_own >= 1 ? uis_own : 1);
	WritePrivateProfileStringA("display", "UIScale", v, uis_ini);
	if (uis_cursor_px)
		uis_fmt(v, (float)uis_cursor_px / 32.0f);
	WritePrivateProfileStringA("display", "Cursor", uis_cursor_px ? v : "0", uis_ini);
}
/* the two dropdowns read back: 1 = the interface size changed */
static int uis_opt_read(unsigned char *pane)
{
	unsigned char *ui = uis_opt_find(pane, 0), *cu = uis_opt_find(pane, 1), *gx = uis_opt_find(pane, 2);
	int changed = 0, rescale = 0;
	int now = uis_grow ? uis_opt_shown[0] : uis_asked >= 1 ? (int)(uis_asked * 100.0f + 0.5f) : 100; /* grown by itself: "normal" is a choice, too */
	if (gx) { /* the Graphics level: at once, saved by gfxfix.c */
		int v = *(int *)(gx + 0x568);
		if (uis_is_gfx(v) && v != uis_opt_shown[2]) {
			uis_opt_shown[2] = v;
			gfx_choose(v - UIS_GFX_V);
		}
	}
	char a[16], b[16];
	if (ui) {
		int v = *(int *)(ui + 0x568);
		for (int i = 0; i < 6; i++)
			if (v == (i < 5 ? uis_ui_steps[i] : uis_what ? UIS_FIT : -1) && v != uis_opt_shown[0] && v != now) {
				uis_size_set(v);
				uis_opt_shown[0] = v; /* a second read (Change to Resolution, then OK) sees it as done */
				rescale = changed = 1;
			}
	}
	if (cu) {
		int v = *(int *)(cu + 0x568), px = (32 * v + 50) / 100;
		for (int i = 0; i < 6; i++)
			if (v == uis_cur_steps[i] && v != uis_opt_shown[1] && px != uis_cursor_px) {
				uis_cursor_px = px;
				uis_opt_shown[1] = v;
				uis_cur_flush();
				changed = 1;
			}
	}
	if (changed) {
		uis_opt_save();
		uis_fmt(a, uis_asked), uis_fmt(b, (float)uis_cursor_px / 32.0f);
		logline("UISCALE Options: interface size %s, cursor %sx (saved in ronfix.ini)", a, b);
	}
	return rescale;
}
static DWORD uis_opt_apply_enter(struct uis_regs *r, DWORD *sp)
{
	(void)sp;
	uis_opt_read((unsigned char *)r->ecx); /* "Change to Resolution": the mode re-apply sets the new size (hook A) */
	return 0;
}
static DWORD uis_opt_ok_enter(struct uis_regs *r, DWORD *sp)
{
	(void)sp;
	uis_opt_rescale = r->ecx ? uis_opt_read((unsigned char *)r->ecx) : 0;
	return 0;
}
static DWORD uis_opt_check_enter(struct uis_regs *r, DWORD *sp)
{
	(void)r, (void)sp;
	if (!uis_opt_rescale)
		return 0;
	uis_opt_rescale = 0;
	int game_wants = *(int *)UIS_EX(0x00cbe478) != *(int *)UIS_EX(0x00cbe474) || *UIS_EX(0x00cae5fa);
	if (!game_wants) {
		unsigned char one = 1;
		write_code(UIS_EX(0x00cae5fa), &one, 1);
		uis_opt_weset = 1;
	}
	return 0;
}
static DWORD uis_opt_call_enter(struct uis_regs *r, DWORD *sp)
{
	(void)sp;
	if (!uis_opt_weset)
		return 0;
	uis_opt_weset = 0;
	r->edx &= 0xffffff00u; /* DL = 0: no "keep this new resolution?" */
	unsigned char zero = 0;
	write_code(UIS_EX(0x00cae5fa), &zero, 1);
	return 0;
}
static unsigned char *uis_commit_c, *uis_commit_parent;
static int uis_commit_v;
static DWORD uis_commit_enter(struct uis_regs *r, DWORD *sp)
{
	(void)sp;
	unsigned char *c = (unsigned char *)r->ecx;
	if (!c || (c != uis_opt_combo[0] && c != uis_opt_combo[1] && c != uis_opt_combo[2]))
		return 0;
	DWORD tid = GetCurrentThreadId();
	if ((uis_lv_tid && tid != uis_lv_tid) || uis_lv_n >= 48)
		return 0; /* the after-handler could not run: leave the parent alone */
	uis_commit_c = c, uis_commit_parent = *(unsigned char **)(c + 0x74), uis_commit_v = -1;
	*(unsigned char **)(c + 0x74) = 0; /* hidden: the parent neither asked nor told */
	int i = *(int *)(c + 0x524), rows = *(int *)(c + 0x504);
	if (i >= 0 && i < rows) {
		int v = *(int *)(*(unsigned char **)(c + 0x510) + 0x34 + i * 0x40);
		for (int k = 0; k < 6; k++)
			if (v == uis_cur_steps[k] || (k < 5 && v == uis_ui_steps[k]) || (uis_what && v == UIS_FIT) || uis_is_gfx(v))
				uis_commit_v = v;
	}
	return 1;
}
static void uis_commit_leave(struct uis_regs *r, DWORD user)
{
	(void)r;
	if (!user || !uis_commit_c)
		return;
	*(unsigned char **)(uis_commit_c + 0x74) = uis_commit_parent;
	if (uis_commit_v >= 0)
		*(int *)(uis_commit_c + 0x568) = uis_commit_v;
	uis_commit_c = 0;
}
/* the SEH prologue: push ebp / mov ebp,esp / push -1 / push <handler> / mov eax,fs:[0] (the handler relocated) */
static int uis_seh_at(DWORD va, DWORD handler)
{
	unsigned char *p = UIS_EX(va);
	return bytes_are(p, "558bec6aff68") && *(unsigned char **)(p + 6) == UIS_EX(handler) && p[10] == 0x64 && p[11] == 0xa1;
}
static struct uis_hook uis_h_cf = {"CreateFileW", 0, uis_createfile_enter, 0, 0},
                       uis_h_osetup = {"OPT set-up", 0, uis_opt_setup_enter, uis_opt_setup_leave, 0},
                       uis_h_oapply = {"OPT apply", 0, uis_opt_apply_enter, 0, 0}, uis_h_ook = {"OPT ok", 0, uis_opt_ok_enter, 0, 0},
                       uis_h_ocheck = {"OPT check", 1, uis_opt_check_enter, 0, 0}, uis_h_ocall = {"OPT call", 1, uis_opt_call_enter, 0, 0},
                       uis_h_commit = {"OPT commit", 0, uis_commit_enter, uis_commit_leave, 0};
/* kernelbase's CreateFileW, hot-patch prologue checked; the hook goes in once, for the Options copies and the sound pack */
static int uis_cf_on;
static unsigned char *uis_cf_place(void)
{
	HMODULE kb = GetModuleHandleA("kernelbase.dll");
	unsigned char *cf = kb ? (unsigned char *)GetProcAddress(kb, "CreateFileW") : 0;
	return cf && bytes_are(cf, "8bff558bec") ? cf : 0;
}
static int uis_cf_attach(void)
{
	unsigned char *cf = uis_cf_on ? 0 : uis_cf_place();
	if (uis_cf_on || !cf)
		return uis_cf_on;
	/* Another thread may stand between the three instructions of the first five bytes, and would go on in the middle of a jump
	 * written over them. Windows leaves room for exactly this: the jump goes into the five filler bytes in front of the function,
	 * then a short jump to it takes the place of the first instruction (mov edi,edi, two bytes) alone. */
	if (bytes_are(cf - 5, "cccccccccc") || bytes_are(cf - 5, "9090909090")) {
		unsigned char *stub = uis_stub(&uis_h_cf, cf, 2, -1);
		uis_cf_on = stub && uis_jmp_at(cf - 5, stub, 5) && write_code(cf, (const unsigned char *)"\xeb\xf9", 2);
	} else
		uis_cf_on = uis_attach(&uis_h_cf, cf, "8bff558bec", 5, -1);
	return uis_cf_on;
}
/* at start-up (exe parts): 1 = the dropdowns are in */
static int uis_opt_install(void)
{
	unsigned char *ck = UIS_EX(0x0082fcd4), *cl = UIS_EX(0x0082fcef);
	if (!uis_seh_at(0x0082e750, 0x00a99697) || !uis_seh_at(0x0082e8a0, 0x00a99719) || !uis_seh_at(0x00526fa0, 0x00a7d928) ||
	    !uis_seh_at(0x00526cd0, 0x00a7d900) || !uis_seh_at(0x0082f320, 0x00a997d5) || !bytes_are(UIS_EX(0x00527bb0), "568bf18b8e24050000") ||
	    ck[0] != 0xa1 || *(unsigned char **)(ck + 1) != UIS_EX(0x00cbe478) || ck[5] != 0x3b || ck[6] != 0x05 ||
	    *(unsigned char **)(ck + 7) != UIS_EX(0x00cbe474) || ck[11] != 0x75 || ck[13] != 0x80 || ck[14] != 0x3d ||
	    *(unsigned char **)(ck + 15) != UIS_EX(0x00cae5fa) || !bytes_are(cl - 4, "b2018bcbe8") || cl + 5 + *(int *)(cl + 1) != UIS_EX(0x0082dab0))
		return 0;
	if ((!uis_cf_on && !uis_cf_place()) || !uis_opt_files())
		return 0;
	return uis_cf_attach() && uis_attach(&uis_h_osetup, UIS_EX(0x0082e750), "558bec6aff", 5, -1) &&
	       uis_attach(&uis_h_oapply, UIS_EX(0x0082e8a0), "558bec6aff", 5, -1) && uis_attach(&uis_h_ook, UIS_EX(0x0082f320), "558bec6aff", 5, -1) &&
	       uis_attach(&uis_h_ocheck, ck, "a1", 5, -1) && uis_attach(&uis_h_ocall, cl, "e8", 5, 0) &&
	       uis_attach(&uis_h_commit, UIS_EX(0x00527bb0), "568bf18b8e24050000", 9, -1);
}

/* ------------------------------------------------------------------ d3dgl.dll as the game loads it */
static struct uis_hook uis_h_w = {"W window", 1, uis_w_enter, 0, 0}, uis_h_a = {"A resolution", 1, uis_a_enter, 0, 0},
                       uis_h_g1 = {"size guard 1", 0, 0, uis_guard_leave, 0}, uis_h_g2 = {"size guard 2", 0, uis_mode_enter, uis_guard_leave, 0},
                       uis_h_g3 = {"size guard 3", 0, 0, uis_guard_leave, 0}, uis_h_push = {"R push", 0, uis_push_enter, 0, 0},
                       uis_h_pop = {"R pop", 0, uis_pop_enter, 0, 0}, uis_h_flush = {"T flush", 0, uis_flush_enter, uis_flush_leave, 0},
                       uis_h_quad = {"L lines", 0, uis_quad_enter, 0, 0}, uis_h_font = {"G fonts", 0, uis_font_enter, 0, 0};
static int uis_d3d_state; /* 0 not seen, 1 patched, -1 not applicable */

/* Q: the eight multiplies of C_setup_quad_vertices_and_state read IRoN's factors */
static int uis_patch_q(void)
{
	static const DWORD at[8] = {0x1002c44e, 0x1002c470, 0x1002c4a5, 0x1002c4b2, 0x1002c4da, 0x1002c505, 0x1002c528, 0x1002c53a};
	for (int i = 0; i < 8; i++) {
		unsigned char *b = UIS_D3(at[i]);
		if (b[0] != 0xf3 || b[1] != 0x0f || b[2] != 0x59 || (b[3] & 0xc7) != 0x81 || (b[4] != 0x50 && b[4] != 0x54) ||
		    b[5] != 0x03 || b[6] || b[7])
			return 0;
	}
	for (int i = 0; i < 8; i++) {
		unsigned char *b = UIS_D3(at[i]), c[8];
		float *f = b[4] == 0x50 ? &uis_f.quad_x : &uis_f.quad_y;
		c[0] = 0xf3, c[1] = 0x0f, c[2] = 0x59, c[3] = (unsigned char)((b[3] & 0x38) | 0x05);
		*(float **)(c + 4) = f;
		write_code(b, c, 8);
	}
	return 1;
}

/* U: the glow (the game's Bloom option, C_blur_two_pass_setup 0x10044DE0) is blurred in two passes over half the screen, and the picture
 * is then put together from exactly that half. The passes asked for half the physical size, which the viewport function multiplies
 * by S: with Bloom on, the glow came out S x S times too large, outlines of the cities' bright ground where no city was (found by a player at
 * 1.25, 2026-12-24). Half the logical size instead; the same number at S = 1 */
static int uis_patch_u(void)
{
	unsigned char *w = UIS_D3(0x10044e03), *h = UIS_D3(0x10044e12);
	if (!bytes_are(w, "8b81f8020000992bc2d1f8668945f6") || !bytes_are(h, "8b81fc020000992bc2d1f8668945fa"))
		return 0;
	return uis_put32(w + 2, 0x360) && uis_put32(h + 2, 0x364);
}

/* E: the game measures how bright the picture is in a small one of 512 x 512 (D3D11ToneMapper::do_luminance 0x10044B30) and draws everything
 * lighter or darker by it. The viewport function multiplied those 512 by S as well, so only the top left of the screen was measured (at 2: a
 * quarter of it): with bright land there, everything was drawn darker than at the normal size (2026-12-25). 512 / S instead, for x and y:
 * mov eax,[light]; mov [ebp-0Ch],eax; mov [ebp-8],eax; mov ecx,[d3d_sys]; a nop (eax is written again right after) */
static int uis_patch_e(void)
{
	unsigned char *p = UIS_D3(0x10044b43), c[20] = {0xa1, 0, 0, 0, 0, 0x89, 0x45, 0xf4, 0x89, 0x45, 0xf8, 0x8b, 0x0d, 0, 0, 0, 0, 0x0f, 0x1f, 0x00};
	if (!bytes_are(p, "c745f4000000028b0d") || *(void **)(p + 9) != (void *)UIS_D3(UIS_SYS) || !bytes_are(p + 13, "c745f8000000028b013d"))
		return 0;
	*(DWORD **)(c + 1) = &uis_f.light;
	*(void **)(c + 13) = (void *)UIS_D3(UIS_SYS);
	return write_code(p, c, 20);
}

/* V: the sprite copy chosen at the physical zoom; minify test and half-pixel offsets at 0.5 / S */
static int uis_patch_v(void)
{
	static const DWORD subs[12] = {0x100384d5, 0x100384e9, 0x1003853c, 0x10038589, 0x10038ba3, 0x10038c27,
	                               0x10038c3f, 0x10038c8a, 0x10039179, 0x10039193, 0x10039226, 0x100392ce};
	unsigned char *half = UIS_D3(0x100e81e8), *sel = UIS_D3(0x10038362), *minify = UIS_D3(0x10038b1b);
	if (uis_rf(half) != 0.5f || !bytes_are(sel, "f30f5ed085f67e"))
		return 0;
	for (int i = 0; i <= 12; i++) {
		unsigned char *b = i < 12 ? UIS_D3(subs[i]) : minify;
		unsigned char op = i < 12 ? 0x5c : 0x10;
		if (b[0] != 0xf3 || b[1] != 0x0f || b[2] != op || (b[3] & 0xc7) != 0x05 || *(unsigned char **)(b + 4) != half)
			return 0;
	}
	if (!uis_open())
		return 0;
	unsigned char *stub = uis_here();
	uis_hex("f30f5ed0");                    /* divss xmm2,xmm0 */
	uis_hex("f30f5915"), uis_d((DWORD)&uis_f.sprite_s); /* mulss xmm2,[S] */
	uis_hex("85f6");                        /* test esi,esi */
	uis_rel(0xE9, sel + 6);                 /* back to the jle */
	uis_close();
	if (uis_blk_bad || !uis_jmp_at(sel, stub, 6))
		return 0;
	for (int i = 0; i <= 12; i++)
		uis_put32((i < 12 ? UIS_D3(subs[i]) : minify) + 4, (DWORD)&uis_f.sprite_half);
	return 1;
}

/* G: glyph pictures from the tex_size face; emitters divide by the font's own ratio, untruncated */
static int uis_patch_g(void)
{
	static const DWORD fs[2] = {0x10028c2c, 0x10029159}, back[2] = {0x10028c34, 0x10029161};
	static const DWORD sw_at[2][4] = {{0x10028c5b, 0x10028c6a, 0x10028cac, 0x10028d03}, {0x10029178, 0x1002918f, 0x100291d3, 0x1002922a}};
	static const char *sw_from[2][4] = {{"f30f2cf8", "f30f2cc0", "0f5bd2", "0f5bc9"}, {"f30f2cc8", "f30f2cc8", "0f5bd2", "0f5bc9"}};
	static const char *sw_to[2][4] = {{"660f7ec7", "660f7ec0", "0f1f00", "0f1f00"}, {"660f7ec1", "660f7ec1", "0f1f00", "0f1f00"}};
	if (!bytes_are(UIS_D3(0x10026c10), "558bec6aff68") || !bytes_are(UIS_D3(0x10026cfa), "8b45148d8f90000000") ||
	    !bytes_are(UIS_D3(0x10029c2c), "8b9fbc000000") || !bytes_are(UIS_D3(0x10029bd1), "8b5f54") ||
	    !bytes_are(UIS_D3(0x10029c85), "8a55e0") || !bytes_are(UIS_D3(0x10029c88), "8b4dc4"))
		return 0;
	for (int e = 0; e < 2; e++) {
		if (!bytes_are(UIS_D3(fs[e]), "f30f108e94010000"))
			return 0;
		for (int k = 0; k < 4; k++)
			if (!bytes_are(UIS_D3(sw_at[e][k]), sw_from[e][k]))
				return 0;
	}
	unsigned char *stub[2];
	if (!uis_open())
		return 0;
	for (int e = 0; e < 2; e++) {
		stub[e] = uis_here();
		uis_hex("f30f108e94010000"); /* movss xmm1,[esi+194h]: the font scale */
		uis_hex("505152");           /* push eax / ecx / edx */
		uis_hex("8b86bc000000");     /* mov eax,[esi+0BCh]  tex_size holder */
		uis_hex("8b4014");           /* mov eax,[eax+14h]   its cell height */
		uis_hex("8b4e54");           /* mov ecx,[esi+54h]   size holder */
		uis_hex("8b4914");           /* mov ecx,[ecx+14h]   its cell height */
		uis_hex("85c97e2a");         /* test ecx,ecx; jle done */
		uis_hex("69c000040000" "99f7f9"); /* eax = tex x 1024 / size */
		uis_hex("0580000000" "2500ffffff"); /* to the nearest quarter */
		uis_hex("3dcd0400007c10");   /* cmp eax,1229 (1.2); jl done */
		uis_hex("f30f2ac0");         /* cvtsi2ss xmm0,eax */
		uis_hex("f30f5ec8");         /* divss xmm1,xmm0 */
		uis_hex("f30f590d"), uis_d((DWORD)&uis_f.k1024); /* mulss xmm1,[1024.0] */
		uis_hex("5a5958");           /* done: pop edx / ecx / eax */
		uis_rel(0xE9, UIS_D3(back[e]));
	}
	uis_close();
	if (uis_blk_bad)
		return 0;
	write_code(UIS_D3(0x10029c85), (const unsigned char *)"\x8a\x55\xd4", 3); /* mov dl,[ebp-2Ch]: tex face's ink width */
	write_code(UIS_D3(0x10029c88), (const unsigned char *)"\x8b\x4b\x14", 3); /* mov ecx,[ebx+14h]: its cell height */
	for (int e = 0; e < 2; e++) {
		for (int k = 0; k < 4; k++) {
			unsigned char c[4];
			int n = 0;
			for (const char *h = sw_to[e][k]; h[0] && h[1]; h += 2)
				c[n++] = (unsigned char)(uis_hexval(h[0]) * 16 + uis_hexval(h[1]));
			write_code(UIS_D3(sw_at[e][k]), c, n);
		}
		uis_jmp_at(UIS_D3(fs[e]), stub[e], 8);
	}
	return 1;
}

static void uis_d3d_parts(void)
{
	/* W and A first, both checked before either is written: without them nothing else may run */
	if (!bytes_are(UIS_D3(0x1001e721), "8b45140f28ca6a00") || !bytes_are(UIS_D3(0x1001b7d5), "8bcfe854070000") ||
	    !uis_attach(&uis_h_w, UIS_D3(0x1001e721), "8b45140f28ca6a00", 8, -1) ||
	    !uis_attach(&uis_h_a, UIS_D3(0x1001b7d5), "8bcfe854070000", 7, 2)) {
		logline("UISCALE d3dgl.dll's window / resolution code is not as expected: interface size off");
		uis_d3d_state = -1;
		uis_want = 0;
		return;
	}
	uis_d3d_state = 1;
	int g = uis_attach(&uis_h_g1, UIS_D3(0x1001eba0), "558bec6aff68", 5, -1) +
	        uis_attach(&uis_h_g2, UIS_D3(0x1001b430), "558bec6aff68", 5, -1) +
	        uis_attach(&uis_h_g3, UIS_D3(0x10018e50), "558bec518b0d", 10, -1);
	int r = bytes_are(UIS_D3(0x1001ff80), "558bec83ec10") && bytes_are(UIS_D3(0x100232c0), "558bec6aff68") &&
	        uis_attach(&uis_h_push, UIS_D3(0x1001ff80), "558bec83ec10", 6, -1) && uis_attach(&uis_h_pop, UIS_D3(0x100232c0), "558bec6aff68", 5, -1);
	int t = uis_attach(&uis_h_flush, UIS_D3(0x1004b990), "558bec83e4f8", 6, -1);
	int q = uis_patch_q();
	int l = uis_attach(&uis_h_quad, UIS_D3(0x100327b0), "558bec6aff68", 5, -1);
	int v = uis_patch_v();
	int u = uis_patch_u(), e = uis_patch_e();
	int p = 0;
	void **iat = (void **)UIS_D3(0x100c4018), *cur = 0;
	if (safe_read(iat, &cur, 4) && cur) {
		uis_compile_orig = (uis_compile_fn)cur;
		void *fn = (void *)uis_compile;
		p = write_code((unsigned char *)iat, (const unsigned char *)&fn, 4);
	}
	int gl = uis_patch_g() && uis_attach(&uis_h_font, UIS_D3(0x10026c10), "558bec6aff68", 5, -1);
	int x = uis_x_install();
	logline("UISCALE d3dgl.dll patched: W A on; size guard %d/3, R %s, T %s, Q %s, L %s, V %s, P %s, G %s, U %s, E %s", g, r ? "on" : "OFF",
	        t ? "on" : "OFF", q ? "on" : "OFF", l ? "on" : "OFF", v ? "on" : "OFF", p ? "on" : "OFF", gl ? "on" : "OFF", u ? "on" : "OFF", e ? "on" : "OFF");
	if (x)
		logline("UISCALE X: the art pack's %d sheets are used at 2x", uis_x_n);
	else
		logline("UISCALE X: %s: the game's own art, drawn larger", uis_x_n ? "the art pack could not be hooked in" :
		                                                                 "no art pack (ronfix\\hires\\index.txt)");
}

static void uis_d3d_loaded(HMODULE m)
{
	if (!uis_need_d3d || uis_d3d_state)
		return;
	unsigned char *base = (unsigned char *)m;
	if (!build_is(base, UIS_D3D_TS, UIS_D3D_IMG)) {
		logline("UISCALE d3dgl.dll is not the build the interface size was made for: off");
		uis_d3d_state = -1;
		return;
	}
	uis_d3d = base;
	int c = uis_cur_install();
	char t[16];
	uis_fmt(t, (float)uis_cursor_px / 32.0f);
	if (!c)
		logline("UISCALE cursors: d3dgl.dll's LoadCursorW pointer is not as expected: cursor size off");
	else if (uis_cursor_px)
		logline("UISCALE cursors at %d px (%sx the game's 32)%s", uis_cursor_px, t,
		        uis_cur_cache_ok ? "" : "; d3dgl's cursor cache not found: a new size from the next start");
	if (!uis_want) {
		uis_d3d_state = 1;
		return;
	}
	uis_d3d_parts();
}

/* ------------------------------------------------------------------ the exe's parts, at the core's start-up */
static struct uis_hook uis_h_bb1 = {"B store", 1, 0, 0, 0}, uis_h_bb2 = {"B after", 1, 0, 0, 0};
static int uis_bb_fresh, uis_n_bb;
static DWORD uis_bb_store(struct uis_regs *r, DWORD *sp)
{
	(void)r, (void)sp;
	uis_bb_fresh = 1;
	return 0;
}
static DWORD uis_bb_after(struct uis_regs *r, DWORD *sp)
{
	(void)sp;
	if (!uis_bb_fresh)
		return 0;
	uis_bb_fresh = 0;
	if (uis_session <= 1)
		return 0;
	unsigned char *o = (unsigned char *)r->edi;
	volatile float x = uis_rf(o + 0x2f8) / uis_session, y = uis_rf(o + 0x2fc) / uis_session;
	*(float *)(o + 0x2f8) = x, *(float *)(o + 0x2fc) = y;
	uis_n_bb++;
	return 0;
}

static void uis_exe_patches(void)
{
	static const struct { DWORD at; const char *hex; int d; } reads[9] = {
	    {0x00521542, "8b80f8020000", 2},     {0x0059ceaa, "8b80f8020000", 2},     {0x0059de9c, "660f6e90f8020000", 4},
	    {0x0059f1ce, "660f6e90f8020000", 4}, {0x005a0e35, "8b8afc020000", 2},     {0x005a0e5d, "660f6e82f8020000", 4},
	    {0x0059c135, "81b8fc02000020030000", 2}, {0x00928c9f, "660f6e81f8020000", 4}, {0x00928cd2, "660f6e81f8020000", 4}};
	static const struct { DWORD at; const char *hex; int d; } zoom[3] = {
	    {0x00590d18, "8b8260030000", 2}, {0x009b4c7e, "8b8060030000", 2}, {0x0097f853, "660f6e8060030000", 4}};
	int ok = 1;
	for (int i = 0; i < 9; i++)
		ok &= bytes_are(UIS_EX(reads[i].at), reads[i].hex);
	for (int i = 0; i < 3; i++)
		ok &= bytes_are(UIS_EX(zoom[i].at), zoom[i].hex);
	if (!ok) {
		logline("UISCALE the game's layout reads are not as expected: interface size off");
		uis_want = 0;
		return;
	}
	for (int i = 0; i < 9; i++) { /* C: physical -> logical */
		unsigned char *p = UIS_EX(reads[i].at) + reads[i].d;
		uis_put32(p, *(DWORD *)p == 0x2f8 ? 0x360 : 0x364);
	}
	for (int i = 0; i < 3; i++) /* Z: logical -> physical width */
		uis_put32(UIS_EX(zoom[i].at) + zoom[i].d, 0x2f8);

	/* B: billboard factors divided by S once per computation */
	uis_h_bb1.enter = uis_bb_store, uis_h_bb2.enter = uis_bb_after;
	int b = bytes_are(UIS_EX(0x008b363d), "f30f118ff8020000") && bytes_are(UIS_EX(0x008b3651), "80bf2802000000") &&
	        uis_attach(&uis_h_bb1, UIS_EX(0x008b363d), "f30f118ff8020000", 8, -1) &&
	        uis_attach(&uis_h_bb2, UIS_EX(0x008b3651), "80bf2802000000", 7, -1);

	/* K: city pictures x 1/S;  D: sprite doobers x 1/S */
	int k = 0, d = 0;
	if (bytes_are(UIS_EX(0x008e7a32), "f30f598028090000") && uis_open()) {
		unsigned char *st = uis_here();
		uis_hex("f30f598028090000");                          /* mulss xmm0,[eax+0x928] */
		uis_hex("f30f5905"), uis_d((DWORD)&uis_f.inv);         /* mulss xmm0,[1/S] */
		uis_rel(0xE9, UIS_EX(0x008e7a3a));
		uis_close();
		k = !uis_blk_bad && uis_jmp_at(UIS_EX(0x008e7a32), st, 8);
	}
	if (bytes_are(UIS_EX(0x008e721a), "8b823803000089410c") && uis_open()) {
		unsigned char *st = uis_here();
		uis_hex("d98238030000");                              /* fld dword [edx+0x338] */
		uis_hex("d80d"), uis_d((DWORD)&uis_f.inv);             /* fmul dword [1/S] */
		uis_hex("d9590c");                                    /* fstp dword [ecx+0xc] */
		uis_rel(0xE9, UIS_EX(0x008e7223));
		uis_close();
		d = !uis_blk_bad && uis_jmp_at(UIS_EX(0x008e721a), st, 9);
	}

	/* H: window clip rects: mulss [reg+0x358/0x35C] -> mulss [IRoN's factor] */
	static const struct { DWORD at; const char *hex; int y; } clip[4] = {
	    {0x00a50253, "f30f598158030000", 0}, {0x00a50271, "f30f598058030000", 0},
	    {0x00a50290, "f30f59825c030000", 1}, {0x00a502af, "f30f59815c030000", 1}};
	int h = 1;
	for (int i = 0; i < 4; i++)
		h &= bytes_are(UIS_EX(clip[i].at), clip[i].hex);
	if (h)
		for (int i = 0; i < 4; i++) {
			unsigned char c[8] = {0xf3, 0x0f, 0x59, 0x05};
			*(float **)(c + 4) = clip[i].y ? &uis_f.clip_y : &uis_f.clip_x;
			write_code(UIS_EX(clip[i].at), c, 8);
		}

	/* M: the box select's 30-pixel margin in logical pixels */
	int m = bytes_are(UIS_EX(0x0054492d), "f30f102d") && bytes_are(UIS_EX(0x005449c5), "f30f1015") &&
	        *(unsigned char **)(UIS_EX(0x0054492d) + 4) == UIS_EX(0x00b697b4) && uis_rf(UIS_EX(0x00b697b4)) == -30.0f &&
	        *(unsigned char **)(UIS_EX(0x005449c5) + 4) == UIS_EX(0x00b69660) && uis_rf(UIS_EX(0x00b69660)) == 30.0f;
	if (m) {
		uis_put32(UIS_EX(0x0054492d) + 4, (DWORD)&uis_f.tol_lo);
		uis_put32(UIS_EX(0x005449c5) + 4, (DWORD)&uis_f.tol_hi);
	}

	/* I: click / drag thresholds divided by S;  O: the drag box's shadow offset */
	static const struct { DWORD at; const char *hex; } drag[3] = {
	    {0x007cf127, "8b81001d0000"}, {0x007cf143, "8b81f81c0000"}, {0x007cf14b, "8b81fc1c0000"}};
	static const struct { DWORD at; const char *hex; } shadow[4] = {
	    {0x008b479c, "8d4601"}, {0x008b47a0, "8d4701"}, {0x008b47a4, "8d4301"}, {0x008b47a8, "8d4101"}};
	int io = 1;
	for (int i = 0; i < 3; i++)
		io &= bytes_are(UIS_EX(drag[i].at), drag[i].hex);
	for (int i = 0; i < 4; i++)
		io &= bytes_are(UIS_EX(shadow[i].at), shadow[i].hex);
	if (io && uis_open()) {
		unsigned char *st[3];
		for (int i = 0; i < 3; i++) {
			st[i] = uis_here();
			uis_hex(drag[i].hex);  /* mov eax,[ecx+disp32]: the original */
			uis_hex("c1e008");     /* shl eax,8 */
			uis_hex("5152");       /* push ecx / edx */
			uis_hex("8b0d"), uis_d((DWORD)&uis_f.drag_div); /* mov ecx,[round(S x 256)] */
			uis_hex("8bd1d1ea03c2"); /* mov edx,ecx; shr edx,1; add eax,edx (round) */
			uis_hex("99f7f9");     /* cdq; idiv ecx */
			uis_hex("5a59");       /* pop edx / ecx */
			uis_rel(0xE9, UIS_EX(drag[i].at) + 6);
		}
		uis_close();
		if (uis_blk_bad)
			io = 0;
		for (int i = 0; io && i < 3; i++)
			io = uis_jmp_at(UIS_EX(drag[i].at), st[i], 6);
		for (int i = 0; io && i < 4; i++)
			uis_shadow_at[i] = UIS_EX(shadow[i].at);
	} else
		io = 0;
	uis_changed();
	int o = uis_opt_install();
	logline("UISCALE game exe patched: C Z on; B %s, K %s, D %s, H %s, M %s, I/O %s, Options dropdowns %s", b ? "on" : "OFF",
	        k ? "on" : "OFF", d ? "on" : "OFF", h ? "on" : "OFF", m ? "on" : "OFF", io ? "on" : "OFF", o ? "on" : "OFF");
}

/* at the core's start-up: the setting; the exe's parts now, d3dgl's when it loads */
/* [display] Cursor: 0.75 / 1 / 1.25 / 1.5 / 1.75 / 2 -> 24 .. 64 px; "0" = untouched; empty = follow the interface size */
static int uis_cursor_setting(const char *v)
{
	if (!v[0])
		return uis_asked > 1 ? (uis_asked >= 2 ? 64 : (int)(32.0f * uis_asked + 0.5f)) : 0;
	if (v[0] == '0' && !v[1])
		return 0;
	float c = v[0] == '0' && v[1] == '.' ? 0 : uis_parse(v);
	if (v[0] == '0' && v[1] == '.' && v[2] == '7' && v[3] == '5' && !v[4])
		c = 0.75f;
	int px = (int)(32.0f * c + 0.5f);
	return px == 24 || px == 32 || px == 40 || px == 48 || px == 56 || px == 64 ? px : -1;
}
/* The game builds its interface anew at the screen size with the number OptionsWinGraphics::current_resolution. That number is only right once its page Options > Graphics has been open: before, it is 0, the first
 * of the list, and the whole screen went down to 1024 x 768 (2026-12-29). So the same as that page does at 0x0082D7D2: fill the list, ask it for the size in use. 0 = not on the list (a window of another size). */
static int uis_mode(void)
{
	unsigned char *s0 = uis_sys(), *g = 0, *vt = 0, *f[3] = {0, 0, 0};
	int start = 0;
	if (!s0 || !safe_read(UIS_EX(0x00e335a0), &g, 4) || g != s0 || !safe_read(s0, &vt, 4) || !safe_read(vt + 0x74, f, 12) || f[0] != UIS_D3(0x1001d3e0) || f[2] != UIS_D3(0x100241f0))
		return 0;
	((void *(__attribute__((thiscall)) *)(void *, int *, int))(void *)f[0])(s0, &start, 0);
	int i = ((int(__attribute__((thiscall)) *)(void *, int, int))(void *)f[2])(s0, *(int *)(s0 + 0x2f8), *(int *)(s0 + 0x2fc));
	if (i < 0)
		return 0;
	*(int *)UIS_EX(0x00cbe478) = i;
	return 1;
}
static int uis_later; /* this screen size is not on the game's list: a new size of the interface waits for the next start of the game */
/* the size, for the new match screen's game menu and the page "New look" (both on the game's main thread). -1 asks; 1 = fit, 100 to 200 = a step: chosen, kept and in effect with the next -2, which
 * lets the game build its interface anew if that is due (its own way after Options, 0x0082DAB0 without a page: about two seconds, the match goes on after it). No page of the game may be open then.
 * Returns the line the list stands on (1 or 100 to 200) and, << 8, the largest step this screen has room for, 1 << 16: a new size waits for the next -2; 0 = no sizes here. */
int __cdecl ronfix_size(int v)
{
	if (!uis_want || uis_own < 1)
		return 0;
	if (v == 1 || (v >= 100 && uis_nearest(uis_ui_steps, 5, v) == v))
		uis_size_set(v == 1 ? UIS_FIT : v), uis_opt_save(), logline("UISCALE size %d chosen for %s", v, uis_what ? "the new match screen" : "the game's own");
	uis_opt_shown[0] = uis_choice(); /* Options, if it is open, has nothing to put back */
	if (v == -2 && !uis_later && uis_sys() && uis_due() != uis_session && !uis_mode())
		uis_later = 1, logline("UISCALE this window's size is not in the game's list: the new size of the interface comes with the next start of the game");
	if (v == -2 && !uis_later && uis_sys() && uis_due() != uis_session) {
		DWORD t = GetTickCount();
		float was = uis_session;
		void *f = UIS_EX(0x0082dab0);
		int page = 0, ask = 0;
		__asm__ volatile("pushl $0\n\tcall *%%eax\n\taddl $4, %%esp" : "+a"(f), "+c"(page), "+d"(ask) : : "memory", "cc", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7");
		char a[16], b[16];
		uis_fmt(a, was), uis_fmt(b, uis_session);
		logline("UISCALE the interface was built anew: %s -> %s in %lu ms", a, b, GetTickCount() - t);
	}
	int c = uis_choice(), most = 100, fit = (int)(uis_fit() * 100.0f + 0.01f);
	for (int i = 0; i < 5; i++)
		if (uis_ui_steps[i] <= fit)
			most = uis_ui_steps[i];
	return (c == UIS_FIT ? 1 : c) | most << 8 | (!uis_later && uis_sys() && uis_due() != uis_session) << 16;
}
static void uis_init(const char *ini)
{
	char v[32], t[16];
	lstrcpynA(uis_ini, ini, MAX_PATH);
	/* default 1 (user's decision, 2026-12-03: every IRoN feature on): the normal size, the dropdowns in Options */
	GetPrivateProfileStringA("display", "UIScale", "1", v, sizeof v, ini);
	uis_asked = uis_parse(v); /* 1 = the normal size with the Options dropdowns there; 0 = all of it off */
	if (uis_asked < 1 && v[0] && !(v[0] == '0' && !v[1]))
		logline("UISCALE [display] UIScale=%s is not a size from 1 to 4: off", v);
	if (uis_asked < 1)
		uis_asked = 0;
	uis_own = uis_asked;
	int size = GetPrivateProfileIntA("interface", "MatchSize", -1, ini), what = look_kind(GetPrivateProfileIntA("interface", "Match", 0, ini));
	uis_msize = size == 1 ? UIS_FIT : size >= 100 && uis_nearest(uis_ui_steps, 5, size) == size ? size : -1;
	uis_by_look(what >= 0 && what <= 2 && GetPrivateProfileIntA("interface", "MatchLoad", 1, ini) == 1 && ml_there() ? what : 0);
	GetPrivateProfileStringA("display", "Cursor", "", v, sizeof v, ini);
	uis_cursor_px = uis_cursor_setting(v);
	if (uis_cursor_px < 0) {
		logline("UISCALE [display] Cursor=%s is not 0.75, 1, 1.25, 1.5, 1.75 or 2: cursors untouched", v);
		uis_cursor_px = 0;
	}
	if (!uis_asked && !uis_cursor_px)
		return;
	if (!exe_ok) {
		logline("UISCALE the game exe is not the known build: interface size and cursor size off");
		uis_asked = uis_own = 0, uis_cursor_px = 0, uis_grow = 0;
		return;
	}
	if (GetModuleHandleA("d3dgl.dll")) {
		logline("UISCALE the game had loaded d3dgl.dll already: interface size from the next start");
		uis_asked = uis_own = 0, uis_cursor_px = 0, uis_grow = 0;
		return;
	}
	uis_need_d3d = 1;
	if (!uis_asked)
		return;
	uis_want = 1;
	uis_fmt(t, uis_asked);
	if (uis_grow)
		logline("UISCALE the new match screen is on: the interface as large as the screen allows ([interface] MatchSize)");
	else if (uis_asked > 1)
		logline("UISCALE [display] UIScale=%s: interface size asked (it applies when the screen is big enough)", t);
	else
		logline("UISCALE [display] UIScale=1: the normal size, with the interface and cursor sizes in Options > Graphics");
	uis_exe_patches();
}

#pragma clang attribute pop
