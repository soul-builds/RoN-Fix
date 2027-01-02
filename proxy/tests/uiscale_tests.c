/* Unit tests for uiscale.c ([display] UIScale: the interface drawn larger). Included by thunk_test.c after
 * soundfix_tests.c: reuses zero(), the log capture and check(). The hook engine is tested on real code in an executable
 * buffer (arguments, return value, flags and SSE registers across a hook, a moved call); the patchers on fake d3dgl.dll /
 * exe images holding the real bytes at the real places; the handlers on a fake renderer object. */

static unsigned char *ut_code;   /* executable test code */
static unsigned char *ut_d3d;    /* fake d3dgl.dll image (executable: FILL jumps to a test function) */
static unsigned char *ut_exe;    /* fake exe image */
static unsigned char ut_sys[0x1000];

static void ut_put(unsigned char *at, const char *hex)
{
	for (; hex[0] && hex[1]; hex += 2)
		*at++ = (unsigned char)(uis_hexval(hex[0]) * 16 + uis_hexval(hex[1]));
}
static void ut_pe(unsigned char *img, DWORD stamp, DWORD size)
{
	*(LONG *)(img + 0x3c) = 0x80;
	*(DWORD *)(img + 0x80) = 0x4550;
	*(DWORD *)(img + 0x80 + 8) = stamp;
	*(DWORD *)(img + 0x80 + 24 + 56) = size;
}

/* ---------------------------------------------------------------- the hook engine on real code */
static int ut_e_a, ut_e_b, ut_e_k, ut_l_eax, ut_l_user, ut_mid_calls, ut_rel_calls;
static DWORD ut_enter_f1(struct uis_regs *r, DWORD *sp)
{
	ut_e_k = (int)r->ecx, ut_e_a = (int)sp[1], ut_e_b = (int)sp[2];
	sp[1] += 100; /* the function then sees a + 100 */
	return 7;
}
static void ut_leave_f1(struct uis_regs *r, DWORD user)
{
	ut_l_eax = (int)r->eax, ut_l_user = (int)user;
	r->eax += 1; /* the caller then gets the result + 1 */
}
static DWORD ut_enter_mid(struct uis_regs *r, DWORD *sp)
{
	(void)r, (void)sp;
	ut_mid_calls++;
	/* wreck xmm0 and the flags: the stub must put both back (cmp esp,esp: ZF=1, SF=OF=0, so jl would not jump) */
	__asm__ volatile("pxor %%xmm0, %%xmm0\n\tcmp %%esp, %%esp" ::: "xmm0", "cc");
	return 0;
}
static DWORD ut_enter_rel(struct uis_regs *r, DWORD *sp)
{
	(void)sp;
	ut_rel_calls++;
	r->eax += 1; /* mov ecx,eax (moved into the stub) then hands the helper x + 1 */
	return 0;
}
typedef int(THISCALL *ut_f1_fn)(int k, int a, int b);
typedef int (*ut_fx_fn)(int x);

static void test_uis_engine(void)
{
	ut_code = VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	/* f1, thiscall (ecx = k, a, b): (a + b) * k */
	unsigned char *f1 = ut_code;
	ut_put(f1, "558bec83ec10" "8b4508" "03450c" "0fafc1" "8be5" "5d" "c20800");
	/* f2, cdecl (x): xmm0 = x; cmp x,5; [mov eax,1; mov edx,2] <- hook; jl +5; mov eax,10; add eax,xmm0: x<5 -> 1+x, else 10+x */
	unsigned char *f2 = ut_code + 0x100;
	ut_put(f2, "8b4c2404" "660f6ec1" "83f905" "b801000000" "ba02000000" "7c05" "b80a000000" "660f7ec1" "01c8" "c3");
	/* f3, cdecl (x): ecx = x; [mov ecx,eax; call helper] <- hook; helper: eax = ecx + ecx */
	unsigned char *f3 = ut_code + 0x200, *helper = ut_code + 0x280;
	ut_put(f3, "8b442404" "8bc8" "e800000000" "c3");
	*(int *)(f3 + 7) = (int)(helper - (f3 + 11));
	ut_put(helper, "8d0409c3");
	FlushInstructionCache(GetCurrentProcess(), ut_code, 4096);

	int base1 = ((ut_f1_fn)f1)(3, 1, 2), base2a = ((ut_fx_fn)f2)(3), base2b = ((ut_fx_fn)f2)(7), base3 = ((ut_fx_fn)f3)(21);
	check(base1 == 9 && base2a == 4 && base2b == 17 && base3 == 42, "ui scale: the test functions work unhooked");

	static struct uis_hook h1 = {"t1", 0, ut_enter_f1, ut_leave_f1, 0}, h2 = {"t2", 1, ut_enter_mid, 0, 0},
	                       h3 = {"t3", 1, ut_enter_rel, 0, 0}, hx = {"tx", 0, 0, 0, 0};
	int a1 = uis_attach(&h1, f1, "558bec83ec10", 6, -1);
	int a2 = uis_attach(&h2, f2 + 11, "b801000000ba02000000", 10, -1);
	int a3 = uis_attach(&h3, f3 + 4, "8bc8e8", 7, 2);
	int ax = !uis_attach(&hx, f1 + 0x40, "558bec", 5, -1) && f1[0x40] == 0;
	check(a1 && a2 && a3 && ax && f1[0] == 0xE9 && f2[11] == 0xE9 && f3[4] == 0xE9,
	      "ui scale: hooks go in where the bytes are as expected, and only there");

	int r1 = ((ut_f1_fn)f1)(3, 1, 2);
	check(r1 == 310 && ut_e_k == 3 && ut_e_a == 1 && ut_e_b == 2 && ut_l_eax == 309 && ut_l_user == 7 && uis_lv_n == 0,
	      "ui scale: a function-start hook sees ecx and the arguments, can change them, and its after-handler gets the result");
	int sum = 0;
	for (int i = 0; i < 1000; i++)
		sum += ((ut_f1_fn)f1)(1, i, 0); /* a wrong stack would not survive 1000 calls */
	check(sum == 1000 * 101 + 999 * 1000 / 2 && uis_lv_n == 0, "ui scale: 1000 hooked calls keep the stack and the after-stack balanced");
	int m3 = ((ut_fx_fn)f2)(3), m7 = ((ut_fx_fn)f2)(7);
	check(m3 == 4 && m7 == 17 && ut_mid_calls == 2, "ui scale: a mid-function hook keeps the flags and xmm0 the code relies on");
	int r3 = ((ut_fx_fn)f3)(21);
	check(r3 == 44 && ut_rel_calls == 1, "ui scale: a call moved into the stub still reaches its target (rel32 re-aimed)");
}

/* ---------------------------------------------------------------- hooks while other threads run (the start-up crash of 2026-12-24)
 * Windows' own CreateFileW is hooked in this process while threads open files without a pause, as the game's and Windows' own
 * threads do at the start. A thread that jumps into the stub block while it may not be executed is caught, counted and sent on,
 * so the old code fails this test instead of ending the process. */
#define UT_RT_N 4
static volatile LONG ut_rt_stop, ut_rt_noexec, ut_rt_bad, ut_rt_torn;
static volatile LONG ut_rt_opens[UT_RT_N];
static WCHAR ut_rt_file[MAX_PATH];
static LONG CALLBACK ut_rt_fault(EXCEPTION_POINTERS *x)
{
	const EXCEPTION_RECORD *r = x->ExceptionRecord;
	if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->ExceptionInformation[0] != 8 ||
	    r->ExceptionInformation[1] - (DWORD)uis_blk >= UIS_BLK)
		return EXCEPTION_CONTINUE_SEARCH;
	InterlockedIncrement(&ut_rt_noexec);
	Sleep(0);
	return EXCEPTION_CONTINUE_EXECUTION; /* tried again, until the block may be executed */
}
static DWORD WINAPI ut_rt_open(void *k)
{
	for (int i = 0; !ut_rt_stop; i++) {
		/* mostly a name that fails before Windows looks at the disk: the function's start as often as possible */
		HANDLE f = CreateFileW(i & 63 ? L"" : ut_rt_file, GENERIC_READ, 7, NULL, OPEN_EXISTING, 0, NULL);
		if ((f == INVALID_HANDLE_VALUE) != !!(i & 63))
			InterlockedIncrement(&ut_rt_bad);
		if (f != INVALID_HANDLE_VALUE)
			CloseHandle(f);
		ut_rt_opens[(int)k]++;
	}
	return 0;
}
/* every thread has left the call it was in */
static void ut_rt_pass(void)
{
	for (int k = 0; k < UT_RT_N; k++)
		for (LONG n = ut_rt_opens[k]; ut_rt_opens[k] - n < 2;)
			Sleep(0);
}
static void ut_cf_off(unsigned char *cf, const unsigned char *was) /* was: the 5 bytes in front of the function and its first 5 */
{
	write_code(cf, was + 5, cf[0] == 0xE9 ? 5 : 2);
	ut_rt_pass();
	write_code(cf - 5, was, 5);
	uis_cf_on = 0;
}
static unsigned char *ut_rt_at;
static unsigned long long ut_rt_read(void)
{
	unsigned long long v;
	__asm__ volatile("movq (%1), %%xmm0\n\tmovq %%xmm0, %0" : "=m"(v) : "r"(ut_rt_at) : "xmm0", "memory");
	return v;
}
static DWORD WINAPI ut_rt_look(void *two)
{
	while (!ut_rt_stop) {
		unsigned long long v = ut_rt_read();
		if (v != ((unsigned long long *)two)[0] && v != ((unsigned long long *)two)[1])
			InterlockedIncrement(&ut_rt_torn);
	}
	return 0;
}
static void test_uis_threads(void)
{
	/* write_code: another thread sees the old bytes or the new ones (a jump, a pointer, 8 bytes; also not aligned) */
	static const struct { int at, n; } spot[5] = {{0x400, 5}, {0x40c, 4}, {0x413, 5}, {0x420, 8}, {0x432, 2}};
	static const unsigned char a[8] = {0x8b, 0xff, 0x55, 0x8b, 0xec, 0x83, 0xe4, 0xf8}, b[8] = {0xe9, 0x11, 0x22, 0x33, 0x44, 0x90, 0x90, 0x90};
	int torn = 0, right = 1;
	for (int i = 0; i < 5; i++) {
		unsigned long long two[2];
		unsigned char *p = ut_code + spot[i].at;
		DWORD id, t0;
		ut_put(p - 8, "a1a2a3a4a5a6a7a8" "8bff558bec83e4f8" "b1b2b3b4b5b6b7b8");
		ut_rt_at = p, two[0] = ut_rt_read(), two[1] = two[0];
		for (int k = 0; k < spot[i].n; k++)
			((volatile unsigned char *)&two[1])[k] = b[k];
		ut_rt_stop = 0, ut_rt_torn = 0;
		HANDLE t = CreateThread(NULL, 0, ut_rt_look, two, 0, &id);
		for (t0 = GetTickCount(); GetTickCount() - t0 < 60;)
			right &= write_code(p, b, spot[i].n) && ut_rt_read() == two[1] && write_code(p, a, spot[i].n) && ut_rt_read() == two[0];
		ut_rt_stop = 1;
		WaitForSingleObject(t, INFINITE), CloseHandle(t);
		torn += ut_rt_torn != 0;
		right &= bytes_are(p - 8, "a1a2a3a4a5a6a7a8" "8bff558bec83e4f8" "b1b2b3b4b5b6b7b8");
	}
	check(right && !torn, "hooks and threads: a patch goes in as one write: other threads never see half of it, the bytes beside it stay");
	/* longer than 8 bytes, at the end of a page: only what was asked for */
	static const unsigned char l[11] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
	unsigned char *two_pages = VirtualAlloc(0, 8192, MEM_RESERVE, PAGE_NOACCESS), *e;
	VirtualAlloc(two_pages, 4096, MEM_COMMIT, PAGE_EXECUTE_READ);
	e = two_pages + 4096;
	int l1 = write_code(e - 11, l, 11) && bytes_are(e - 12, "000102030405060708090a0b"), l2 = write_code(e - 4, a, 4) && bytes_are(e - 5, "078bff558b"),
	    l3 = write_code(e - 1, l, 1) && bytes_are(e - 5, "078bff5501");
	MEMORY_BASIC_INFORMATION mi;
	VirtualQuery(two_pages, &mi, sizeof mi);
	check(l1 && l2 && l3 && mi.Protect == PAGE_EXECUTE_READ, "hooks and threads: long patches and patches at a page's end; the page's protection is put back");
	VirtualFree(two_pages, 0, MEM_RELEASE);

	unsigned char *cf = uis_cf_place(), was[10], *f = ut_code + 0x500;
	int inside = cf != 0;
	check(inside, "hooks and threads: Windows' CreateFileW has the start the hook expects");
	if (!cf)
		return;
	for (int i = 0; i < 10; i++)
		((volatile unsigned char *)was)[i] = cf[i - 5];
	HANDLE t[UT_RT_N];
	DWORD id, t0;
	GetSystemDirectoryW(ut_rt_file, MAX_PATH - 20);
	lstrcatW(ut_rt_file, L"\\kernel32.dll");
	void *veh = AddVectoredExceptionHandler(1, ut_rt_fault);
	ut_rt_stop = 0, ut_rt_noexec = 0, ut_rt_bad = 0;
	for (int k = 0; k < UT_RT_N; k++)
		t[k] = CreateThread(NULL, 0, ut_rt_open, (void *)k, 0, &id);
	ut_rt_pass();
	int cf_mark = uis_used, on = uis_cf_attach(), mark = uis_used, n = 0, ok = 1;
	if (bytes_are(was, "cccccccccc") || bytes_are(was, "9090909090")) /* (else there is no room for it in this Windows) */
		check(on && bytes_are(cf, "ebf9558bec") && cf[-5] == 0xE9,
		      "hooks and threads: a thread behind CreateFileW's first instruction finds the rest of the function untouched");
	DWORD calls = uis_h_cf.calls;
	static struct uis_hook h = {"later", 0, 0, 0, 0};
	for (t0 = GetTickCount(); GetTickCount() - t0 < 400; n++) { /* what the rest of the start does: more hooks into the same block */
		uis_used = mark;
		ut_put(f, "558bec83ec10");
		ok &= uis_attach(&h, f, "558bec83ec10", 6, -1);
	}
	ut_rt_pass();
	char s[200];
	wsprintfA(s, "hooks and threads: %d hooks go in while %d threads open files through the CreateFileW hook: %d jumped into a block that could not be executed",
	          n, UT_RT_N, (int)ut_rt_noexec);
	check(on && ok && uis_h_cf.calls > calls && !ut_rt_noexec && !ut_rt_bad, s);
	if (!ut_rt_noexec) { /* the jump itself, again and again, with threads anywhere in the function's first instructions */
		for (n = 0, t0 = GetTickCount(); GetTickCount() - t0 < 600; n++) {
			ut_cf_off(cf, was);
			uis_used = cf_mark; /* the same stub at the same place: a thread still in it finds the same bytes */
			ok &= uis_cf_attach();
		}
		ut_rt_pass();
		wsprintfA(s, "hooks and threads: the CreateFileW hook goes in %d times while the threads run through the function", n);
		check(ok && !ut_rt_noexec && !ut_rt_bad, s);
	}
	ut_cf_off(cf, was);
	ut_rt_stop = 1;
	for (int k = 0; k < UT_RT_N; k++)
		WaitForSingleObject(t[k], INFINITE), CloseHandle(t[k]);
	RemoveVectoredExceptionHandler(veh);
	for (int i = 0; i < 10; i++)
		inside &= cf[i - 5] == was[i];
	check(inside, "hooks and threads: Windows' function is as it was after the test");
	uis_used = mark;
}

/* ---------------------------------------------------------------- scale rule, setting, arithmetic */
static void test_uis_rule(void)
{
	char t[16];
	int p = uis_parse("2") == 2.0f && uis_parse("1.5") == 1.5f && uis_parse("150") == 1.5f && uis_parse("1.25") == 1.25f &&
	        uis_parse(" 1.75x") == 1.75f && uis_parse("0") == 0 && uis_parse("") == 0 && uis_parse("abc") == 0 &&
	        uis_parse("0.5") == 0 && uis_parse("5") == 0 && uis_parse("1.5.2") == 0;
	check(p, "ui scale: [display] UIScale reads 2 / 1.5 / 150 (percent) / 1.25; 0, nonsense, below 1 or above 4 = off");
	uis_asked = 2;
	int e1 = uis_eff(3840, 2160) == 2 && uis_eff(2560, 1440) == 1 && uis_eff(1920, 1080) == 1 && uis_eff(5120, 2880) == 2;
	uis_asked = 1.5f;
	int e2 = uis_eff(3840, 2160) == 1.5f && uis_eff(2560, 1440) == 1 && uis_eff(2880, 1620) == 1.5f;
	uis_asked = 1.25f;
	int e3 = uis_eff(2560, 1440) == 1.25f && uis_eff(1920, 1080) == 1 && uis_eff(3840, 2160) == 1.25f;
	uis_asked = 1.3f;
	int e4 = uis_eff(3840, 2160) == 1.25f;
	uis_asked = 3;
	int e5 = uis_eff(3840, 2160) == 2 && uis_eff(5760, 3240) == 3;
	uis_asked = 0;
	int e6 = uis_eff(3840, 2160) == 1;
	uis_asked = 1, uis_grow = 1; /* the match screen's new layout */
	int e7 = uis_eff(3840, 2160) == 2 && uis_eff(5120, 2880) == 2 && uis_eff(3200, 1800) == 1.5f && uis_eff(2560, 1440) == 1 && uis_eff(1920, 1080) == 1 && uis_eff(3840, 1600) == 1 && uis_eff(0, 0) == 1;
	uis_asked = 1.25f; /* a size of the player's own goes first */
	int e8 = uis_eff(3840, 2160) == 1.25f;
	uis_asked = 1, uis_grow = 2; /* "Fit my screen" */
	int e9 = uis_eff(3840, 2160) == 2 && uis_eff(5120, 2880) == 2 && uis_eff(3200, 2000) == 1.5f && uis_eff(2560, 1440) == 1.25f && uis_eff(1920, 1080) == 1 && uis_eff(1366, 768) == 1;
	uis_asked = 0, uis_grow = 0;
	check(e7 && e8 && e9, "ui scale: with the match screen's new layout the interface follows a large screen by itself, unless a size was chosen");
	check(e1 && e2 && e3 && e4 && e5 && e6,
	      "ui scale: quarter steps while the layout stays >= 1920 x 1080, else a whole number that fits, else off");
	struct { float s; int w, h; } want[4] = {{2, 1920, 1080}, {1.5f, 2560, 1440}, {1.25f, 3072, 1728}, {1.75f, 2194, 1234}};
	int ok = 1;
	for (int i = 0; i < 4; i++) {
		zero(ut_sys, sizeof ut_sys);
		uis_set_scale(ut_sys, want[i].s, 3840, 2160);
		ok &= *(int *)(ut_sys + 0x360) == want[i].w && *(int *)(ut_sys + 0x364) == want[i].h && uis_rf(ut_sys + 0x350) == want[i].s &&
		      uis_rf(ut_sys + 0x35c) == 1.0f / want[i].s;
	}
	check(ok, "ui scale: the logical size as d3dgl computes it (4K: 2 -> 1920 x 1080, 1.5 -> 2560 x 1440, 1.75 -> 2194 x 1234)");
	uis_fmt(t, 1.5f);
	int f1 = !lstrcmpA(t, "1.5");
	uis_fmt(t, 2);
	int f2 = !lstrcmpA(t, "2");
	uis_fmt(t, 1.25f);
	check(f1 && f2 && !lstrcmpA(t, "1.25"), "ui scale: sizes in log lines read 1.5 / 2 / 1.25");
}

/* ---------------------------------------------------------------- P: the shader edit */
static const void *ut_c_src;
static SIZE_T ut_c_len;
static int ut_c_calls, ut_c_fail_edited;
static long WINAPI ut_compile(const void *src, SIZE_T len, const char *name, const void *d, void *i, const char *e, const char *t,
                              unsigned f1, unsigned f2, void **c, void **er)
{
	(void)name, (void)d, (void)i, (void)e, (void)t, (void)f1, (void)f2, (void)c, (void)er;
	ut_c_src = src, ut_c_len = len, ut_c_calls++;
	if (ut_c_fail_edited && uis_find(src, len, "ronfix_sample") >= 0)
		return (long)0x80004005;
	return 0;
}
static void test_uis_shader(void)
{
	static const char src[] = "float4 x;\r\nfloat4 a = TextureA.Sample(SamplerA, T0UV);\r\nfloat4 b = TextureB.Sample(SamplerB, T1UV);\r\n"
	                          "PS_OUTPUT PS( PS_INPUT IN )\r\n{ return 0; }\r\n";
	SIZE_T n = (SIZE_T)lstrlenA(src), ol = 0;
	char *o = uis_ps_edit(src, n, 1.5f, &ol);
	int e1 = o && (SIZE_T)lstrlenA(o) == ol && uis_find(o, ol, "ronfix_sample(TextureA, SamplerA, T0UV)") > 0 &&
	         uis_find(o, ol, "ronfix_sample(TextureB, SamplerB, T1UV)") > 0 && uis_find(o, ol, "TextureA.Sample(") < 0 &&
	         uis_find(o, ol, "float4 ronfix_sample(") < uis_find(o, ol, "PS_OUTPUT PS( PS_INPUT IN )") &&
	         uis_find(o, ol, "if (ronfix_step(dx.x)) { tc.x") > 0 && uis_find(o, ol, "abs(d - 0.666667f) < 0.02f") > 0 &&
	         uis_find(o, ol, "abs(d - 0.8f) < 0.024f") > 0 && uis_find(o, ol, "if (snapped && ronfix_key(c))") > 0 &&
	         uis_find(o, ol, "return c.a > 0.99f && c.r > 0.99f") > 0 &&
	         uis_find(o, ol, "{ return 0; }") > 0;
	/* the real order: the lookups inside PS(), after its header */
	static const char real[] = "Texture2D TextureA;\r\nPS_OUTPUT PS( PS_INPUT IN )\r\n{\r\n\tfloat4 b = TextureB.Sample(SamplerB, T1UV);\r\n"
	                           "\tfloat4 a = TextureA.Sample(SamplerA, T0UV);\r\n}\r\n";
	char *o3 = uis_ps_edit(real, (SIZE_T)lstrlenA(real), 2, &ol);
	int e3 = o3 && (SIZE_T)lstrlenA(o3) == ol && uis_find(o3, ol, "float4 ronfix_sample(") < uis_find(o3, ol, "PS_OUTPUT PS( PS_INPUT IN )") &&
	         uis_find(o3, ol, "float4 b = ronfix_sample(TextureB, SamplerB, T1UV);") > 0 &&
	         uis_find(o3, ol, "float4 a = ronfix_sample(TextureA, SamplerA, T0UV);") > 0 && uis_find(o3, ol, "abs(d - 0.5f) < 0.015f") > 0;
	check(e3, "ui scale P: the lookups inside PS() (the shipped shader's order) are wrapped too, the helper before PS()");
	static const char bad[] = "float4 a = TextureA.Sample(SamplerA, T0UV);\r\nPS_OUTPUT PS( PS_INPUT IN )\r\n";
	char *o2 = uis_ps_edit(bad, (SIZE_T)lstrlenA(bad), 1.5f, &ol);
	check(e1 && !o2, "ui scale P: both lookups wrapped and the helper (1/S for every size offered, 3 %) before PS(); a source without them is left alone");

	uis_compile_orig = ut_compile, uis_ps_n = 0, uis_ps_state = 0, ut_c_calls = 0, ut_c_fail_edited = 0;
	uis_session = 1.5f;
	cap_clear();
	uis_compile(src, n, "shaders\\ps_global.hlsl", 0, 0, "PS", "ps_4_0", 0, 0, 0, 0);
	const void *first = ut_c_src;
	int c1 = first != src && uis_find(first, ut_c_len, "ronfix_sample") > 0 && count_of("ps_global.hlsl edited in memory") == 1;
	uis_compile(src, n, "shaders\\ps_global.hlsl", 0, 0, "PS", "ps_4_0", 0, 0, 0, 0);
	int c2 = ut_c_src == first && uis_ps_n == 1;
	uis_compile(src, n, "shaders\\vs_global.hlsl", 0, 0, "VS", "vs_4_0", 0, 0, 0, 0);
	int c3 = ut_c_src == src;
	uis_session = 1;
	uis_compile(src, n, "shaders\\ps_global.hlsl", 0, 0, "PS", "ps_4_0", 0, 0, 0, 0);
	int c4 = ut_c_src == src;
	uis_asked = 1.5f; /* asked, but the screen too small for it now: compiled in anyway, for a bigger screen later */
	uis_compile(src, n, "shaders\\ps_global.hlsl", 0, 0, "PS", "ps_4_0", 0, 0, 0, 0);
	c4 = c4 && ut_c_src == first;
	uis_asked = 0;
	check(c1 && c2 && c3 && c4, "ui scale P: D3DCompile gets the edited ps_global.hlsl once made (cached); other shaders, or normal size not asked above: as they are");
	uis_session = 1.5f, uis_ps_n = 0, ut_c_fail_edited = 1, ut_c_calls = 0;
	cap_clear();
	long hr = uis_compile(src, n, "shaders\\ps_global.hlsl", 0, 0, "PS", "ps_4_0", 0, 0, 0, 0);
	check(hr == 0 && ut_c_calls == 2 && ut_c_src == src && count_of("did not compile") == 1,
	      "ui scale P: if the edited shader does not compile, the original is compiled instead");
	uis_session = 1, uis_ps_n = 0, uis_compile_orig = 0, ut_c_fail_edited = 0;
}

/* ---------------------------------------------------------------- d3dgl.dll: the patchers on a fake image */
static unsigned char *ut_fill_b;
static short ut_fill_rect[4];
static DWORD ut_fill_color;
static float ut_fill_depth;
static int ut_fill_calls;
static void THISCALL ut_fill(void *b, short *rect, DWORD *color, float depth)
{
	ut_fill_b = b, ut_fill_calls++, ut_fill_color = color[0], ut_fill_depth = depth;
	for (int i = 0; i < 4; i++)
		ut_fill_rect[i] = rect[i];
}
static long WINAPI ut_compile0(const void *src, SIZE_T len, const char *name, const void *d, void *i, const char *e, const char *t,
                               unsigned f1, unsigned f2, void **c, void **er)
{
	(void)src, (void)len, (void)name, (void)d, (void)i, (void)e, (void)t, (void)f1, (void)f2, (void)c, (void)er;
	return 0;
}
#define UT_D(x) (ut_d3d + ((DWORD)(x) - 0x10000000u))
#define UT_X(x) (ut_exe + ((DWORD)(x) - 0x400000u))
static void ut_make_d3d(void)
{
	if (!ut_d3d)
		ut_d3d = VirtualAlloc(0, UIS_D3D_IMG, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	zero(ut_d3d, UIS_D3D_IMG);
	ut_pe(ut_d3d, UIS_D3D_TS, UIS_D3D_IMG);
	ut_put(UT_D(0x1001e721), "8b45140f28ca6a00");
	ut_put(UT_D(0x1001b7d5), "8bcfe854070000");
	ut_put(UT_D(0x1001eba0), "558bec6aff68");
	ut_put(UT_D(0x1001b430), "558bec6aff68");
	ut_put(UT_D(0x10018e50), "558bec518b0d11223344");
	ut_put(UT_D(0x1001ff80), "558bec83ec10");
	ut_put(UT_D(0x100232c0), "558bec6aff68");
	ut_put(UT_D(0x1004b990), "558bec83e4f8");
	ut_put(UT_D(0x100327b0), "558bec6aff68");
	static const DWORD q[8] = {0x1002c44e, 0x1002c470, 0x1002c4a5, 0x1002c4b2, 0x1002c4da, 0x1002c505, 0x1002c528, 0x1002c53a};
	for (int i = 0; i < 8; i++)
		ut_put(UT_D(q[i]), i & 1 ? "f30f598954030000" : "f30f599150030000"); /* xmm1,[ecx+0x354] / xmm2,[ecx+0x350] */
	ut_put(UT_D(0x10044e03), "8b81f8020000992bc2d1f8668945f68b81fc020000992bc2d1f8668945fa8b01");
	ut_put(UT_D(0x10044b43), "c745f4000000028b0d00000000c745f8000000028b013d");
	*(void **)UT_D(0x10044b4c) = (void *)UT_D(0x100fb3a0);
	*(float *)UT_D(0x100e81e8) = 0.5f;
	ut_put(UT_D(0x10038362), "f30f5ed085f67e");
	static const DWORD subs[12] = {0x100384d5, 0x100384e9, 0x1003853c, 0x10038589, 0x10038ba3, 0x10038c27,
	                               0x10038c3f, 0x10038c8a, 0x10039179, 0x10039193, 0x10039226, 0x100392ce};
	for (int i = 0; i < 12; i++) {
		ut_put(UT_D(subs[i]), "f30f5c05");
		*(unsigned char **)(UT_D(subs[i]) + 4) = UT_D(0x100e81e8);
	}
	ut_put(UT_D(0x10038b1b), "f30f1005");
	*(unsigned char **)(UT_D(0x10038b1b) + 4) = UT_D(0x100e81e8);
	ut_put(UT_D(0x10026c10), "558bec6aff68");
	ut_put(UT_D(0x10026cfa), "8b45148d8f90000000");
	ut_put(UT_D(0x10029c2c), "8b9fbc000000");
	ut_put(UT_D(0x10029bd1), "8b5f54");
	ut_put(UT_D(0x10029c85), "8a55e0");
	ut_put(UT_D(0x10029c88), "8b4dc4");
	ut_put(UT_D(0x10028c2c), "f30f108e94010000");
	ut_put(UT_D(0x10029159), "f30f108e94010000");
	ut_put(UT_D(0x10028c5b), "f30f2cf8"), ut_put(UT_D(0x10028c6a), "f30f2cc0"), ut_put(UT_D(0x10028cac), "0f5bd2"), ut_put(UT_D(0x10028d03), "0f5bc9");
	ut_put(UT_D(0x10029178), "f30f2cc8"), ut_put(UT_D(0x1002918f), "f30f2cc8"), ut_put(UT_D(0x100291d3), "0f5bd2"), ut_put(UT_D(0x1002922a), "0f5bc9");
	*(void **)UT_D(0x100c4018) = (void *)ut_compile0;
	*(unsigned char **)UT_D(UIS_SYS) = ut_sys;
	UT_D(0x100323d0)[0] = 0xE9; /* FILL -> the test's fill */
	*(int *)(UT_D(0x100323d0) + 1) = (int)((unsigned char *)ut_fill - (UT_D(0x100323d0) + 5));
	FlushInstructionCache(GetCurrentProcess(), ut_d3d, UIS_D3D_IMG);
}
static int ut_jmp_into_block(unsigned char *p)
{
	unsigned char *to = p + 5 + *(int *)(p + 1);
	return p[0] == 0xE9 && to >= uis_blk && to < uis_blk + UIS_BLK;
}

static void test_uis_d3d(void)
{
	ut_make_d3d();
	uis_want = 1, uis_need_d3d = 1, uis_d3d_state = 0, uis_session = 1, uis_asked = 1.5f;
	cap_clear();
	uis_d3d_loaded((HMODULE)ut_d3d);
	int all = count_of("UISCALE d3dgl.dll patched: W A on; size guard 3/3, R on, T on, Q on, L on, V on, P on, G on") == 1;
	int sites = ut_jmp_into_block(UT_D(0x1001e721)) && ut_jmp_into_block(UT_D(0x1001b7d5)) && ut_jmp_into_block(UT_D(0x1001ff80)) &&
	            ut_jmp_into_block(UT_D(0x100232c0)) && ut_jmp_into_block(UT_D(0x1004b990)) && ut_jmp_into_block(UT_D(0x100327b0)) &&
	            ut_jmp_into_block(UT_D(0x10026c10)) && ut_jmp_into_block(UT_D(0x10038362)) && ut_jmp_into_block(UT_D(0x10028c2c)) &&
	            ut_jmp_into_block(UT_D(0x10029159)) && ut_jmp_into_block(UT_D(0x10018e50)) && UT_D(0x10018e50)[5] == 0x90;
	check(all && sites && uis_d3d_state == 1, "ui scale: every d3dgl part goes in on the known build (W A, size guard, R T Q L V P G)");
	int q = *(float **)(UT_D(0x1002c44e) + 4) == &uis_f.quad_x && *(float **)(UT_D(0x1002c470) + 4) == &uis_f.quad_y &&
	        UT_D(0x1002c44e)[3] == 0x15 && UT_D(0x1002c470)[3] == 0x0D;
	int v = *(float **)(UT_D(0x100384d5) + 4) == &uis_f.sprite_half && *(float **)(UT_D(0x10038b1b) + 4) == &uis_f.sprite_half;
	int g = bytes_are(UT_D(0x10029c85), "8a55d48b4b14") && bytes_are(UT_D(0x10028c5b), "660f7ec7") && bytes_are(UT_D(0x10028cac), "0f1f00") &&
	        bytes_are(UT_D(0x10029178), "660f7ec1") && bytes_are(UT_D(0x1002922a), "0f1f00");
	int p = *(void **)UT_D(0x100c4018) == (void *)uis_compile && uis_compile_orig == (uis_compile_fn)ut_compile0;
	check(bytes_are(UT_D(0x10044e03), "8b8160030000992bc2d1f8668945f68b8164030000992bc2d1f8668945fa8b01"),
	      "ui scale: U: the glow's two blur passes take half the logical size, nothing else in them changes");
	check(UT_D(0x10044b43)[0] == 0xa1 && *(DWORD **)UT_D(0x10044b44) == &uis_f.light && bytes_are(UT_D(0x10044b48), "8945f48945f88b0d") &&
	          *(void **)UT_D(0x10044b50) == (void *)UT_D(0x100fb3a0) && bytes_are(UT_D(0x10044b54), "0f1f008b013d"),
	      "ui scale: E: the brightness pass reads its size from IRoN, the same registers and places after it");
	{
		static const float ss[5] = {1, 1.25f, 1.5f, 1.75f, 2};
		static const DWORD want[5] = {512, 410, 342, 293, 256};
		float keep = uis_session;
		int ok = 1;
		for (int i = 0; i < 5; i++)
			uis_session = ss[i], uis_changed(), ok &= uis_f.light == want[i] << 16;
		uis_session = keep, uis_changed();
		check(ok, "ui scale: E: 512 / S, rounded up, at every size");
	}
	check(q && v && g && p, "ui scale: Q's and V's operands read IRoN's factors (same xmm register), G's edits and swaps, P's import slot");

	/* refusals: another build; W's bytes changed (nothing written, the setting off) */
	ut_make_d3d();
	ut_pe(ut_d3d, UIS_D3D_TS + 1, UIS_D3D_IMG);
	uis_want = 1, uis_need_d3d = 1, uis_d3d_state = 0;
	cap_clear();
	uis_d3d_loaded((HMODULE)ut_d3d);
	int r1 = uis_d3d_state == -1 && count_of("not the build") == 1 && UT_D(0x1001e721)[0] == 0x8b;
	ut_make_d3d();
	UT_D(0x1001b7d6)[0] = 0xce; /* A differs: W must not be written either */
	uis_want = 1, uis_need_d3d = 1, uis_d3d_state = 0;
	cap_clear();
	uis_d3d_loaded((HMODULE)ut_d3d);
	int r2 = uis_d3d_state == -1 && uis_want == 0 && UT_D(0x1001e721)[0] == 0x8b && count_of("not as expected: interface size off") == 1;
	check(r1 && r2, "ui scale: another d3dgl build, or W / A not as expected: nothing written, the interface size off");
	ut_make_d3d();
	ut_put(UT_D(0x100232c4), "00"); /* R's pop differs: push must stay unhooked too */
	ut_put(UT_D(0x1002c4a5), "f30f59895c030000"); /* one Q multiply differs: all eight stay */
	uis_want = 1, uis_need_d3d = 1, uis_d3d_state = 0;
	cap_clear();
	uis_d3d_loaded((HMODULE)ut_d3d);
	int r3 = count_of("G on, U on") == 1 && count_of("R OFF, T on, Q OFF") == 1 && UT_D(0x1001ff80)[0] == 0x55 && UT_D(0x1002c44e)[4] == 0x50;
	check(r3, "ui scale: a part whose bytes differ stays off alone (R both places, Q all eight), the others go in");

	/* the patched image again for the handlers */
	ut_make_d3d();
	uis_want = 1, uis_need_d3d = 1, uis_d3d_state = 0;
	uis_d3d_loaded((HMODULE)ut_d3d);
}

/* ---------------------------------------------------------------- the handlers on a fake renderer object */
static unsigned char ut_frame[0x40], ut_tgt[0x2000], ut_tgt2[0x2000];
static void *THISCALL ut_rtv_fn(void *t)
{
	(void)t;
	return (void *)0x7777;
}
static void *ut_vt_other[4] = {0, (void *)ut_rtv_fn, 0, 0};
static void test_uis_handlers(void)
{
	struct uis_regs r;
	DWORD sp[8];
	zero(ut_sys, sizeof ut_sys), zero(&r, sizeof r), zero(sp, sizeof sp);
	/* W: 3840 x 2160, asked 1.5 */
	uis_asked = 1.5f, uis_session = 1, uis_res_seen = 0;
	*(float *)(ut_sys + 0x350) = *(float *)(ut_sys + 0x354) = 1;
	r.ecx = (DWORD)ut_sys, r.edx = 2160, r.ebp = (DWORD)ut_frame;
	*(int *)(ut_frame + 0x14) = 3840;
	cap_clear();
	uis_w_enter(&r, sp);
	int w1 = uis_session == 1.5f && uis_rf(ut_sys + 0x350) == 1.5f && uis_rf(ut_sys + 0x358) == 1.0f / 1.5f &&
	         count_of("UISCALE window 3840 x 2160: interface scale 1.5") == 1;
	/* A: physical 3840 x 2160, d3dgl wrote 1.0 -> 1.5 and 2560 x 1440 */
	*(int *)(ut_sys + 0x2f8) = 3840, *(int *)(ut_sys + 0x2fc) = 2160;
	uis_set_fields(ut_sys, 1);
	cap_clear();
	uis_a_enter(&r, sp);
	int a1 = uis_session == 1.5f && *(int *)(ut_sys + 0x360) == 2560 && *(int *)(ut_sys + 0x364) == 1440 && uis_res_seen &&
	         count_of("laid out at 2560 x 1440") == 1;
	/* d3dgl's own small-screen scale: left alone */
	uis_set_fields(ut_sys, 0.5f);
	*(int *)(ut_sys + 0x360) = 1600;
	uis_a_enter(&r, sp);
	int a2 = uis_session == 1 && uis_rf(ut_sys + 0x350) == 0.5f && *(int *)(ut_sys + 0x360) == 1600 && uis_f.clip_x == 2.0f &&
	         uis_f.quad_x == 0.5f;
	check(w1 && a1 && a2, "ui scale W / A: 4K asked 1.5 -> fields 1.5, layout 2560 x 1440; d3dgl's own small-screen scale left alone");
	/* the size guard: a mode set rewrote the layout as the physical size */
	uis_set_fields(ut_sys, 1);
	uis_a_enter(&r, sp);
	uis_set_fields(ut_sys, 1);
	*(int *)(ut_sys + 0x360) = 3840, *(int *)(ut_sys + 0x364) = 2160;
	cap_clear();
	uis_guard_leave(&r, 0);
	int g1 = *(int *)(ut_sys + 0x360) == 2560 && uis_rf(ut_sys + 0x350) == 1.5f && count_of("size guard") == 1;
	uis_guard_leave(&r, 0); /* nothing to do now */
	check(g1 && count_of("size guard") == 1, "ui scale: the size guard puts the layout back after a mode set, and only when needed");
	/* the index of a screen size that is not in the screen's list (a saved window size of another screen) */
	static int list[5][12], ctx[0x300 / 4];
	int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN), keep_w = *(int *)(ut_sys + 0x2f8), keep_h = *(int *)(ut_sys + 0x2fc);
	DWORD msp[4] = {0x1234, 0, 0, 0};
	struct uis_regs mr;
	zero(&mr, sizeof mr);
	list[0][0] = 640, list[0][1] = 480, list[1][0] = sw, list[1][1] = sh, list[2][0] = 9000, list[2][1] = 9000, list[3][0] = 1600, list[3][1] = 901;
	ctx[0x2d8 / 4] = 5, ctx[0x2e4 / 4] = (int)list, mr.ecx = (DWORD)ctx; /* the fifth is 0 x 0 */
	int ok = 1;
	cap_clear();
	for (int i = 0; i < 5; i++)
		msp[1] = (DWORD)i, uis_mode_enter(&mr, msp), ok &= msp[1] == (DWORD)i;
	ok &= count_of("UISCALE start:") == 0;
	*(int *)(ut_sys + 0x2f8) = 3201, *(int *)(ut_sys + 0x2fc) = 2001;
	msp[1] = 0x65702022, uis_mode_enter(&mr, msp);
	int m1 = msp[1] == 1 && msp[0] == 0x1234 && count_of("UISCALE start:") == 1; /* the screen's own size */
	*(int *)(ut_sys + 0x2f8) = 1600, *(int *)(ut_sys + 0x2fc) = 901;
	msp[1] = (DWORD)-1, uis_mode_enter(&mr, msp);
	int m2 = msp[1] == 3; /* the size asked for */
	list[1][0] = 17, *(int *)(ut_sys + 0x2f8) = 3201;
	msp[1] = 5, uis_mode_enter(&mr, msp);
	int m3 = msp[1] == 2; /* the largest */
	ctx[0x2d8 / 4] = 0, msp[1] = 77, uis_mode_enter(&mr, msp);
	int m4 = msp[1] == 77;
	ctx[0x2d8 / 4] = 5, ctx[0x2e4 / 4] = 0, uis_mode_enter(&mr, msp);
	check(ok && m1 && m2 && m3 && m4 && msp[1] == 77, "start: a screen size outside the screen's list becomes the size asked for, else the screen's own, else the largest; "
	                                                  "every index inside the list, and a list that cannot be read, stay as they are");
	*(int *)(ut_sys + 0x2f8) = keep_w, *(int *)(ut_sys + 0x2fc) = keep_h;

	/* uis_changed: the native code's values; O's shadow follows the scale */
	unsigned char shadow_mem[4][3] = {{0x8d, 0x46, 1}, {0x8d, 0x47, 1}, {0x8d, 0x43, 1}, {0x8d, 0x41, 1}};
	for (int i = 0; i < 4; i++)
		uis_shadow_at[i] = shadow_mem[i];
	uis_shadow_on = 1, uis_session = 2;
	uis_changed();
	int c2 = uis_f.inv == 0.5f && uis_f.tol_lo == -15 && uis_f.tol_hi == 15 && uis_f.drag_div == 512 && uis_f.sprite_s == 2 &&
	         uis_f.sprite_half == 0.25f && uis_f.clip_x == 1 && uis_f.quad_y == 1 && shadow_mem[2][2] == 0;
	uis_session = 1.5f;
	uis_changed();
	int c15 = uis_f.drag_div == 384 && uis_f.tol_hi == 20 && shadow_mem[0][2] == 0;
	uis_session = 1;
	uis_set_fields(ut_sys, 1);
	uis_changed();
	int c1 = uis_f.inv == 1 && uis_f.tol_lo == -30 && uis_f.drag_div == 256 && uis_f.sprite_half == 0.5f && shadow_mem[3][2] == 1 &&
	         uis_f.clip_x == 1 && uis_f.quad_x == 1;
	for (int i = 0; i < 4; i++)
		uis_shadow_at[i] = 0;
	check(c2 && c15 && c1, "ui scale: 1/S, the box margin, drag thresholds, sprite values and the drag shadow follow the scale; at 1 the game's own");

	/* R: the scale per render target */
	unsigned char *bufvt = UIS_D3(0x100e5d8c), *scr = ut_sys + UIS_SCREEN_TARGET;
	*(unsigned char **)scr = bufvt, *(void **)(scr + 0x30) = (void *)0x5555;
	unsigned char *win = ut_tgt + 0x600, *own = ut_tgt2 + 0x600;
	*(unsigned char **)win = bufvt, *(void **)(win + 0x30) = (void *)0x5555; /* draws into the screen's image */
	*(unsigned char **)own = bufvt, *(void **)(own + 0x30) = (void *)0x6666;
	*(int *)(own - 0x4b4 + 0x14) = 512, *(int *)(own - 0x4b4 + 0x18) = 512;
	uis_session = 1.5f;
	float s_win = uis_scale_for(ut_sys, win), s_own = uis_scale_for(ut_sys, own), s_none = uis_scale_for(ut_sys, 0);
	*(int *)(own - 0x4b4 + 0x14) = 3840, *(int *)(own - 0x4b4 + 0x18) = 2160;
	float s_full = uis_scale_for(ut_sys, own);
	unsigned char other[16];
	*(void ***)other = ut_vt_other;
	float s_other = uis_scale_for(ut_sys, other);
	check(s_win == 1.5f && s_own == 1 && s_none == 1.5f && s_full == 1.5f && s_other == 1,
	      "ui scale R: S for the screen's image and images of the physical size, 1 for images the game sized");
	/* push / pop set the fields; T sets S for the flush and puts the fields back */
	sp[1] = (DWORD)own;
	*(int *)(own - 0x4b4 + 0x14) = 256;
	uis_push_enter(&r, sp);
	int rp = uis_rf(ut_sys + 0x350) == 1;
	*(int *)(ut_sys + 0x4ec) = 2, *(unsigned char **)(ut_sys + 0x484 + 4) = win, *(unsigned char **)(ut_sys + 0x484 + 8) = own;
	sp[1] = (DWORD)own;
	uis_pop_enter(&r, sp);
	int rq = uis_rf(ut_sys + 0x350) == 1.5f;
	uis_set_fields(ut_sys, 1);
	sp[1] = (DWORD)win; /* not the top: ignored */
	uis_pop_enter(&r, sp);
	int rn = uis_rf(ut_sys + 0x350) == 1;
	DWORD saved = uis_flush_enter(&r, sp);
	int t1 = uis_rf(ut_sys + 0x350) == 1.5f;
	uis_flush_leave(&r, saved);
	check(rp && rq && rn && t1 && uis_rf(ut_sys + 0x350) == 1, "ui scale R / T: push / pop set the target's scale (pop only for the top); the text flush runs at S, fields back after");

	/* G: font tex_size */
	sp[3] = 14, sp[4] = 14;
	uis_font_enter(&r, sp);
	int f1 = sp[4] == 21;
	sp[3] = 14, sp[4] = 28;
	uis_font_enter(&r, sp);
	int f2 = sp[4] == 28;
	sp[3] = 100, sp[4] = 100;
	uis_font_enter(&r, sp);
	int f3 = sp[4] == 100;
	uis_session = 1, sp[3] = 14, sp[4] = 14;
	uis_font_enter(&r, sp);
	check(f1 && f2 && f3 && sp[4] == 14, "ui scale G: tex_size = size x S (14 -> 21 at 1.5) only when the font asks size = tex_size, up to 120, and only while on");

	/* L: an axis-aligned line becomes a one-logical-pixel white fill at the line's depth; the original draws nothing */
	static unsigned char buf[64];
	*(unsigned char **)buf = UIS_D3(0x100e5c78);
	DWORD color = 0x808080;
	*(int *)(ut_sys + 0x164) = 10;
	uis_session = 2, ut_fill_calls = 0;
	r.ecx = (DWORD)buf;
	sp[1] = 30, sp[2] = 5, sp[3] = 10, sp[4] = 5, sp[5] = (DWORD)&color; /* right to left */
	uis_quad_enter(&r, sp);
	int l1 = ut_fill_calls == 1 && ut_fill_b == buf && ut_fill_rect[0] == 11 && ut_fill_rect[1] == 31 && ut_fill_rect[2] == 5 &&
	         ut_fill_rect[3] == 6 && ut_fill_color == 0xffffffffu && ut_fill_depth == (float)(0x1fff - 11) * 0.0001220703125f &&
	         (int)sp[1] == -30000 && (int)sp[4] == -30000;
	sp[1] = 7, sp[2] = 2, sp[3] = 7, sp[4] = 9;
	uis_quad_enter(&r, sp);
	int l2 = ut_fill_calls == 2 && ut_fill_rect[0] == 7 && ut_fill_rect[1] == 8 && ut_fill_rect[2] == 2 && ut_fill_rect[3] == 9;
	sp[1] = 1, sp[2] = 1, sp[3] = 9, sp[4] = 9; /* diagonal: stays a line */
	uis_quad_enter(&r, sp);
	int l3 = ut_fill_calls == 2 && sp[1] == 1;
	unsigned char *save_exe = exe_base;
	static unsigned char fake_exe_page[0x10];
	exe_base = fake_exe_page - (0x00ed8040 - 0x400000);
	*(unsigned char **)fake_exe_page = buf; /* the screen buffer: the drag box keeps its hairline */
	sp[1] = 1, sp[2] = 4, sp[3] = 9, sp[4] = 4;
	uis_quad_enter(&r, sp);
	int l4 = ut_fill_calls == 2;
	exe_base = save_exe;
	uis_session = 1, sp[1] = 1, sp[2] = 4, sp[3] = 9, sp[4] = 4;
	*(unsigned char **)fake_exe_page = 0;
	uis_quad_enter(&r, sp);
	check(l1 && l2 && l3 && l4 && ut_fill_calls == 2, "ui scale L: axis-aligned lines -> white one-pixel fills (end pixel excluded); diagonals, the screen buffer and scale 1 untouched");
	uis_session = 1;
}

/* ---------------------------------------------------------------- the exe's parts on a fake image */
static void ut_make_exe(void)
{
	if (!ut_exe)
		ut_exe = VirtualAlloc(0, 0xbb4000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); /* stand-ins jump from it */
	zero(ut_exe, 0xbb4000);
	static const struct { DWORD at; const char *hex; } b[] = {
	    {0x00521542, "8b80f8020000"}, {0x0059ceaa, "8b80f8020000"}, {0x0059de9c, "660f6e90f8020000"}, {0x0059f1ce, "660f6e90f8020000"},
	    {0x005a0e35, "8b8afc020000"}, {0x005a0e5d, "660f6e82f8020000"}, {0x0059c135, "81b8fc02000020030000"},
	    {0x00928c9f, "660f6e81f8020000"}, {0x00928cd2, "660f6e81f8020000"}, {0x00590d18, "8b8260030000"},
	    {0x009b4c7e, "8b8060030000"}, {0x0097f853, "660f6e8060030000"}, {0x008b363d, "f30f118ff8020000"},
	    {0x008b3651, "80bf2802000000"}, {0x008e7a32, "f30f598028090000"}, {0x008e721a, "8b823803000089410c"},
	    {0x00a50253, "f30f598158030000"}, {0x00a50271, "f30f598058030000"}, {0x00a50290, "f30f59825c030000"},
	    {0x00a502af, "f30f59815c030000"}, {0x0054492d, "f30f102d"}, {0x005449c5, "f30f1015"}, {0x007cf127, "8b81001d0000"},
	    {0x007cf143, "8b81f81c0000"}, {0x007cf14b, "8b81fc1c0000"}, {0x008b479c, "8d4601"}, {0x008b47a0, "8d4701"},
	    {0x008b47a4, "8d4301"}, {0x008b47a8, "8d4101"}};
	for (unsigned i = 0; i < sizeof b / sizeof b[0]; i++)
		ut_put(UT_X(b[i].at), b[i].hex);
	*(unsigned char **)(UT_X(0x0054492d) + 4) = UT_X(0x00b697b4), *(float *)UT_X(0x00b697b4) = -30;
	*(unsigned char **)(UT_X(0x005449c5) + 4) = UT_X(0x00b69660), *(float *)UT_X(0x00b69660) = 30;
}
static void test_uis_exe(void)
{
	unsigned char *save = exe_base;
	ut_make_exe();
	exe_base = ut_exe, uis_want = 1, uis_session = 1;
	cap_clear();
	uis_exe_patches();
	int log = count_of("UISCALE game exe patched: C Z on; B on, K on, D on, H on, M on, I/O on") == 1;
	int c = *(DWORD *)(UT_X(0x00521542) + 2) == 0x360 && *(DWORD *)(UT_X(0x005a0e35) + 2) == 0x364 &&
	        *(DWORD *)(UT_X(0x0059c135) + 2) == 0x364 && *(DWORD *)(UT_X(0x00928cd2) + 4) == 0x360;
	int z = *(DWORD *)(UT_X(0x00590d18) + 2) == 0x2f8 && *(DWORD *)(UT_X(0x0097f853) + 4) == 0x2f8;
	int k = ut_jmp_into_block(UT_X(0x008e7a32)) && UT_X(0x008e7a37)[0] == 0x90 && ut_jmp_into_block(UT_X(0x008e721a)) &&
	        UT_X(0x008e7222)[0] == 0x90 && ut_jmp_into_block(UT_X(0x008b363d)) && ut_jmp_into_block(UT_X(0x008b3651));
	int h = *(float **)(UT_X(0x00a50253) + 4) == &uis_f.clip_x && *(float **)(UT_X(0x00a502af) + 4) == &uis_f.clip_y &&
	        UT_X(0x00a50253)[3] == 0x05;
	int m = *(float **)(UT_X(0x0054492d) + 4) == &uis_f.tol_lo && *(float **)(UT_X(0x005449c5) + 4) == &uis_f.tol_hi;
	int io = ut_jmp_into_block(UT_X(0x007cf127)) && ut_jmp_into_block(UT_X(0x007cf14b)) && uis_shadow_at[1] == UT_X(0x008b47a0);
	uis_session = 2;
	uis_changed();
	int o = UT_X(0x008b479e)[0] == 0 && UT_X(0x008b47aa)[0] == 0;
	uis_session = 1;
	uis_changed();
	o = o && UT_X(0x008b479e)[0] == 1;
	check(log && c && z && k && h && m && io && o, "ui scale: the exe's parts go in on the known bytes (C Z B K D H M I O), O follows the scale");
	/* refusals: a layout read differs -> nothing, the setting off; M's constant differs -> M alone off */
	ut_make_exe();
	UT_X(0x0059ceab)[0] = 0x88;
	uis_want = 1;
	cap_clear();
	uis_exe_patches();
	int f1 = uis_want == 0 && *(DWORD *)(UT_X(0x00521542) + 2) == 0x2f8 && count_of("layout reads are not as expected") == 1;
	ut_make_exe();
	*(float *)UT_X(0x00b697b4) = -31;
	uis_want = 1;
	cap_clear();
	uis_exe_patches();
	int f2 = count_of("H on, M OFF, I/O on") == 1 && *(unsigned char **)(UT_X(0x0054492d) + 4) == UT_X(0x00b697b4);
	check(f1 && f2, "ui scale: exe layout reads not as expected -> none of it; M's constant not -30 -> M alone off");
	for (int i = 0; i < 4; i++)
		uis_shadow_at[i] = 0;
	exe_base = save;
	uis_want = 0, uis_session = 1;
}

/* ---------------------------------------------------------------- the loader and the setting */
static HMODULE WINAPI ut_loadlib(LPCWSTR p)
{
	(void)p;
	return (HMODULE)ut_d3d;
}
static void test_uis_setup(void)
{
	/* snd_load_library patches d3dgl.dll as it loads, only that one, only with the setting */
	ut_make_d3d();
	snd_loadlib = ut_loadlib, snd_xa_on = 0, snd_mixrate = 0, uis_d3d_state = 0, uis_want = 0, uis_need_d3d = 0;
	snd_load_library(L"C:\\Games\\RoN\\d3dgl.dll");
	int s0 = uis_d3d_state == 0 && UT_D(0x1001e721)[0] == 0x8b;
	uis_want = 1, uis_need_d3d = 1;
	snd_load_library(L"C:\\Games\\RoN\\xd3dgl.dll");
	int s1 = uis_d3d_state == 0;
	cap_clear();
	snd_load_library(L"C:\\Games\\RoN\\D3DGL.DLL");
	int s2 = uis_d3d_state == 1 && ut_jmp_into_block(UT_D(0x1001e721)) && count_of("UISCALE d3dgl.dll patched") == 1;
	snd_load_library(L"C:\\Games\\RoN\\d3dgl.dll");
	check(s0 && s1 && s2 && count_of("UISCALE d3dgl.dll patched") == 1, "ui scale: d3dgl.dll is patched as the game loads it, once, only with the setting");
	snd_loadlib = 0, uis_want = 0, uis_need_d3d = 0, uis_d3d_state = 0;

	/* uis_init: the setting from ronfix.ini */
	char ini[MAX_PATH];
	GetTempPathA(MAX_PATH, ini);
	lstrcatA(ini, "ronfix_uiscale_test.ini");
	unsigned char *save = exe_base;
	int save_ok = exe_ok;
	ut_make_exe();
	exe_base = ut_exe, exe_ok = 1;
	WritePrivateProfileStringA("display", "UIScale", "1.5", ini);
	cap_clear();
	uis_init(ini);
	int i1 = uis_want == 1 && uis_asked == 1.5f && count_of("[display] UIScale=1.5: interface size asked") == 1 &&
	         count_of("UISCALE game exe patched") == 1;
	uis_want = 0;
	WritePrivateProfileStringA("display", "UIScale", "0", ini);
	cap_clear();
	uis_init(ini);
	int i2 = uis_want == 0 && count_of("UISCALE") == 0;
	WritePrivateProfileStringA("display", "UIScale", "huge", ini);
	cap_clear();
	uis_init(ini);
	int i3 = uis_want == 0 && count_of("is not a size from 1 to 4") == 1;
	exe_ok = 0;
	WritePrivateProfileStringA("display", "UIScale", "2", ini);
	cap_clear();
	uis_init(ini);
	int i4 = uis_want == 0 && count_of("not the known build") == 1;
	WritePrivateProfileStringA("display", "UIScale", NULL, ini); /* no key: on by default (1, the dropdowns); on an
	                                                                 unknown exe that shows as the "not the known build" line */
	cap_clear();
	uis_init(ini);
	int i5 = uis_want == 0 && count_of("not the known build") == 1;
	check(i1 && i2 && i3 && i4 && i5, "ui scale: [display] UIScale=1.5 turns it on (exe parts at once); 0 is silent; nonsense or another exe: off, said; no key = on (1)");
	DeleteFileA(ini);
	for (int i = 0; i < 4; i++)
		uis_shadow_at[i] = 0;
	exe_base = save, exe_ok = save_ok;
	uis_want = 0, uis_need_d3d = 0, uis_cursor_px = 0, uis_asked = 0, uis_session = 1, uis_d3d = 0;
}


/* ---------------------------------------------------------------- X: the art pack */
static unsigned char ut_up_data[4 * 2 * 16]; /* the test texture: 4 x 2 at 2x */
static unsigned ut_up_pitch, ut_up_calls;
static void *ut_up_res;
static void WINAPI ut_update(void *ctx, void *res, unsigned sub, const void *box, const void *data, unsigned pitch, unsigned dp)
{
	(void)ctx, (void)sub, (void)box, (void)dp;
	ut_up_res = res, ut_up_pitch = pitch, ut_up_calls++;
	for (int i = 0; i < (int)sizeof ut_up_data; i++)
		ut_up_data[i] = ((const unsigned char *)data)[i];
}
static void *ut_ctx_vt[64];
static void *ut_ctx[2];
static int ut_orig_upload_calls;
static void THISCALL ut_orig_upload(void *t, int n, int mip)
{
	(void)t, (void)n, (void)mip;
	ut_orig_upload_calls++;
}
static DWORD ut_ct_desc[11];
static int ut_ct_calls;
static long WINAPI ut_ct2d(void *dev, const DWORD *d, const void *init, void **pp)
{
	(void)dev, (void)init, (void)pp;
	for (int i = 0; i < 11; i++)
		ut_ct_desc[i] = d[i];
	ut_ct_calls++;
	return 0;
}
static int ut_lstrlen_calls;
static int WINAPI ut_lstrlen(LPCSTR s)
{
	(void)s;
	ut_lstrlen_calls++;
	return 4242;
}
static int ut_lc_calls;
static HCURSOR WINAPI ut_lc(HINSTANCE h, LPCWSTR id)
{
	(void)h, (void)id;
	ut_lc_calls++;
	return (HCURSOR)0x777;
}
/* XPRESS Huffman as the pack has it (ntdll RtlCompressBuffer); 0 = failed */
static ULONG ut_xpress(const unsigned char *raw, ULONG n, unsigned char *out, ULONG cap)
{
	typedef LONG(WINAPI * ws_fn)(USHORT, PULONG, PULONG);
	typedef LONG(WINAPI * comp_fn)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, ULONG, PULONG, PVOID);
	HMODULE nt = GetModuleHandleA("ntdll.dll");
	ws_fn ws = (ws_fn)GetProcAddress(nt, "RtlGetCompressionWorkSpaceSize");
	comp_fn comp = (comp_fn)GetProcAddress(nt, "RtlCompressBuffer");
	ULONG a = 0, b = 0, fin = 0;
	if (!ws || !comp || ws(4 | 0x100, &a, &b))
		return 0;
	void *work = HeapAlloc(GetProcessHeap(), 0, a);
	LONG st = comp(4 | 0x100, (PUCHAR)raw, n, out, cap, 4096, &fin, work);
	HeapFree(GetProcessHeap(), 0, work);
	return st ? 0 : fin;
}
static void ut_write(const char *path, const void *data, DWORD n)
{
	HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	DWORD w;
	WriteFile(f, data, n, &w, NULL);
	CloseHandle(f);
}

static void test_uis_art(void)
{
	/* the index */
	static const char idx[] = "Iface_A 4 2 ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\r\n"
	                          "broken 4 2 abc\r\n"
	                          "Wrapper_B 16 8 0000000000000000000000000000000000000000000000000000000000000001\r\n";
	int n = uis_x_index(idx);
	check(n == 2 && !lstrcmpA(uis_x[0].stem, "iface_a") && uis_x[0].w == 4 && uis_x[0].h == 2 && uis_x[0].sha[0] == 0xba &&
	          uis_x[0].sha[31] == 0xad && !lstrcmpA(uis_x[1].stem, "wrapper_b") && uis_x[1].sha[31] == 1,
	      "ui scale X: the pack's index reads name / size / SHA-256 per line, names in lower case, broken lines skipped");
	unsigned char sha[32];
	int h1 = uis_sha256((const unsigned char *)"abc", 3, sha) && sha[0] == 0xba && sha[1] == 0x78 && sha[31] == 0xad;
	check(h1 && uis_x_by_sha(sha) == 0, "ui scale X: SHA-256 through bcrypt (\"abc\") and the sheet found by it");

	/* a sheet file in a scratch game folder: dir\ronfix\hires\iface_a.rgba.x */
	char saved_dir[MAX_PATH], base[MAX_PATH], p[MAX_PATH];
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH, base);
	lstrcatA(base, "ronfix_x_test\\");
	CreateDirectoryA(base, NULL);
	lstrcpyA(p, base), lstrcatA(p, "ronfix");
	CreateDirectoryA(p, NULL);
	lstrcatA(p, "\\hires");
	CreateDirectoryA(p, NULL);
	lstrcpyA(dir, base);
	static unsigned char raw[4 * 2 * 16], comp[2048], got[4 * 2 * 16];
	for (int i = 0; i < (int)sizeof raw; i++)
		raw[i] = (unsigned char)(i * 7 + 3);
	ULONG cn = ut_xpress(raw, sizeof raw, comp, sizeof comp);
	wsprintfA(p, "%sronfix\\hires\\iface_a.rgba.x", base);
	ut_write(p, comp, cn);
	int l1 = cn > 0 && uis_x_load(0, got);
	for (int i = 0; l1 && i < (int)sizeof raw; i++)
		l1 = got[i] == raw[i];
	int l2 = !uis_x_load(1, got); /* no file */
	check(l1 && l2, "ui scale X: a sheet's 2x pixels unpack from the pack (XPRESS Huffman, ntdll); a missing file says so");

	/* the smooth 2x */
	static unsigned char s1[2 * 1 * 4] = {200, 0, 0, 255, 0, 0, 200, 255}, d1[4 * 2 * 4];
	uis_smooth2x(s1, d1, 2, 1);
	int m1 = d1[0] == 200 && d1[2] == 0 && d1[3] == 255 && d1[4] == 150 && d1[6] == 50 && d1[8 + 2] == 150 && d1[12 + 2] == 200;
	static unsigned char s2[2 * 1 * 4] = {10, 20, 30, 0, 0, 0, 200, 128}, d2[4 * 2 * 4];
	uis_smooth2x(s2, d2, 2, 1);
	int m2 = d2[0] == 10 && d2[1] == 20 && d2[3] == 0 && d2[12 + 2] == 200 && d2[12 + 3] == 128 && d2[8 + 2] == 200 && d2[8 + 3] == 96;
	check(m1 && m2, "ui scale X: the smooth 2x: 3/4 + 1/4 between neighbours, opaque stays opaque, transparent keeps its colour, alpha blended");

	/* imports: the test DLL's own slot for lstrlenA */
	unsigned char *me = (unsigned char *)GetModuleHandleA("thunk_test.dll");
	void **slot = me ? uis_iat(me, "kernel32.dll", "lstrlenA") : 0;
	void *orig = 0;
	int i1 = slot && *slot == (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "lstrlenA");
	int i2 = uis_iat_hook(me, "KERNEL32.DLL", "lstrlenA", (void *)ut_lstrlen, &orig) && lstrlenA("x") == 4242 && ut_lstrlen_calls == 1;
	write_code((unsigned char *)slot, (const unsigned char *)&orig, 4);
	int i3 = lstrlenA("xy") == 2 && !uis_iat(me, "kernel32.dll", "NoSuchFunction") && !uis_iat(me, "nosuch.dll", "lstrlenA");
	check(i1 && i2 && i3, "ui scale: an import's slot found by DLL and name (any case), hooked and put back");

	/* CreateTexture2D: only the pending sheet's texture is made at 2x, once */
	uis_ct2d_orig = ut_ct2d, uis_xp.tid = GetCurrentThreadId(), uis_xp.k = 0, uis_xp.made = 0;
	DWORD desc[11] = {4, 2, 1, 1, 28, 1, 0, 0, 8, 0, 0};
	uis_ct2d(0, desc, 0, 0);
	int c1 = ut_ct_desc[0] == 8 && ut_ct_desc[1] == 4 && ut_ct_desc[4] == 28 && ut_ct_desc[8] == 8 && uis_xp.made == 1 && desc[0] == 4;
	uis_ct2d(0, desc, 0, 0);
	int c2 = ut_ct_desc[0] == 4;
	uis_xp.made = 0, desc[4] = 87;
	uis_ct2d(0, desc, 0, 0);
	int c3 = ut_ct_desc[0] == 4 && !uis_xp.made;
	desc[4] = 28;
	uis_ct2d(0, desc, (void *)1, 0); /* with initial data: left alone */
	int c4 = ut_ct_desc[0] == 4 && !uis_xp.made;
	check(c1 && c2 && c3 && c4, "ui scale X: CreateTexture2D makes the pending sheet's texture at 2W x 2H, once; other formats or initial data as asked");

	/* the set-up hook: a texture named art\Iface_A.tga of the index's size and format is marked */
	ut_make_d3d();
	uis_d3d = ut_d3d;
	static unsigned char tex[0x200];
	static WCHAR nm[] = L"art\\Iface_A.tga";
	static unsigned char so[16];
	zero(tex, sizeof tex), zero(so, sizeof so);
	*(WCHAR **)so = nm, *(unsigned short *)(so + 6) = 0, *(unsigned short *)(so + 8) = 15, so[10] = 1;
	struct uis_regs r;
	DWORD sp[8] = {0, 4, 2, 0x10, 0, 0, 1, (DWORD)so};
	zero(&r, sizeof r);
	r.ecx = (DWORD)tex;
	uis_xt_n = 0, uis_session = 1.5f, uis_xp.tid = 0;
	DWORD u = uis_xinit_enter(&r, sp);
	int s1ok = u == (DWORD)tex && uis_xp.tid && uis_xp.k == 0;
	uis_xp.made = 1;
	*(void **)(tex + 4) = (void *)0x4444;
	uis_xinit_leave(&r, u);
	int s2ok = uis_xt_n == 1 && uis_xt[0].t == tex && uis_xt[0].gpu == (void *)0x4444 && !uis_xp.tid;
	sp[3] = 0x1c; /* another format */
	int s3ok = !uis_xinit_enter(&r, sp) && uis_xt_n == 0; /* set up again: forgotten, and not this sheet now */
	sp[3] = 0x10, uis_session = 1;
	int s4ok = !uis_xinit_enter(&r, sp);
	check(s1ok && s2ok && s3ok && s4ok, "ui scale X: the set-up marks a sheet of the pack (name, size, format, one mip) while the scale is on; a re-set-up forgets it");

	/* the upload: the 2x sheet when the CPU copy is it; zeros for an empty copy; smoothed otherwise; stale -> the game */
	uis_session = 1.5f;
	uis_xt_n = 0, uis_xp.tid = GetCurrentThreadId(), uis_xp.k = 0, uis_xp.made = 1;
	uis_xinit_leave(&r, (DWORD)tex);
	*(int *)(tex + 0x2c) = 4, *(int *)(tex + 0x30) = 2, *(int *)(tex + 0x24) = 0x10;
	static unsigned char cpu[4 * 2 * 4];
	*(unsigned char **)(tex + 0x124) = cpu;
	ut_ctx_vt[48] = (void *)ut_update, ut_ctx[0] = ut_ctx_vt;
	*(void **)(ut_sys + 0x47c) = ut_ctx;
	uis_upload_orig = ut_orig_upload;
	sha[0] = 0; /* make the index's sheet 0 the CPU copy's hash */
	for (int i = 0; i < (int)sizeof cpu; i++)
		cpu[i] = (unsigned char)(i + 1);
	uis_sha256(cpu, sizeof cpu, uis_x[0].sha);
	ut_up_calls = 0;
	uis_upload(tex, 1, 0);
	int u1 = ut_up_calls == 1 && ut_up_res == (void *)0x4444 && ut_up_pitch == 32 && ut_up_data[0] == raw[0] && ut_up_data[127] == raw[127] &&
	         ut_orig_upload_calls == 0;
	for (int i = 0; i < (int)sizeof cpu; i++)
		cpu[i] = 0;
	uis_upload(tex, 1, 0);
	int u2 = ut_up_calls == 2 && ut_up_data[0] == 0 && ut_up_data[127] == 0;
	for (int i = 0; i < (int)sizeof cpu; i++)
		cpu[i] = 255;
	uis_upload(tex, 1, 0);
	int u3 = ut_up_calls == 3 && ut_up_data[0] == 255 && ut_up_data[3] == 255 && uis_x_doubled >= 1;
	uis_upload(tex, 1, 1); /* another mip: nothing */
	int u4 = ut_up_calls == 3 && ut_orig_upload_calls == 0;
	*(int *)(tex + 0x2c) = 8; /* no longer the texture X made: the game's own upload, X forgets it */
	uis_upload(tex, 1, 0);
	int u5 = ut_orig_upload_calls == 1 && uis_xt_n == 0 && ut_up_calls == 3;
	static unsigned char other[0x200];
	uis_upload(other, 1, 0); /* never marked */
	check(u1 && u2 && u3 && u4 && u5 && ut_orig_upload_calls == 2,
	      "ui scale X: uploads send the pack's 2x sheet, zeros, or a smooth 2x (pitch 2W x 4); other mips none; stale or unknown textures the game's own");
	wsprintfA(p, "%sronfix\\hires\\iface_a.rgba.x", base);
	DeleteFileA(p);
	wsprintfA(p, "%sronfix\\hires", base);
	RemoveDirectoryA(p);
	wsprintfA(p, "%sronfix", base);
	RemoveDirectoryA(p);
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);
	uis_x_n = 0, uis_xt_n = 0, uis_xp.tid = 0, uis_session = 1, uis_ct2d_orig = 0, uis_upload_orig = 0;

	/* C2: the setting, the fallbacks, the cache flush */
	uis_asked = 1.5f;
	int k1 = uis_cursor_setting("") == 48 && uis_cursor_setting("0") == 0 && uis_cursor_setting("0.75") == 24 &&
	         uis_cursor_setting("1") == 32 && uis_cursor_setting("2") == 64 && uis_cursor_setting("1.3") == -1 &&
	         uis_cursor_setting("abc") == -1;
	uis_asked = 2.5f;
	int k2 = uis_cursor_setting("") == 64;
	uis_asked = 0;
	int k3 = uis_cursor_setting("") == 0 && uis_cursor_setting("1.25") == 40;
	check(k1 && k2 && k3, "ui scale C2: [display] Cursor 0.75 .. 2 -> 24 .. 64 px; empty follows the interface size (at most 2); 0 untouched");
	uis_lc_orig = ut_lc, ut_lc_calls = 0;
	unsigned char *save_exe = exe_base;
	exe_base = (unsigned char *)0x7f0000;
	uis_cursor_px = 0;
	HCURSOR a1 = uis_load_cursor((HINSTANCE)exe_base, (LPCWSTR)186);
	uis_cursor_px = 48;
	HCURSOR a2 = uis_load_cursor((HINSTANCE)0x1234, (LPCWSTR)186);   /* another module's cursor */
	HCURSOR a3 = uis_load_cursor((HINSTANCE)exe_base, L"named");     /* a name, not an id */
	HCURSOR a4 = uis_load_cursor((HINSTANCE)exe_base, (LPCWSTR)186); /* no pack file: the game's own */
	check(a1 == (HCURSOR)0x777 && a2 == a1 && a3 == a1 && a4 == a1 && ut_lc_calls == 4,
	      "ui scale C2: untouched with no size, for other modules, named cursors, or when the pack has no such file");
	exe_base = save_exe, uis_cursor_px = 0, uis_lc_orig = 0;
	DWORD *cache = (DWORD *)UIS_D3(0x100fb3a8);
	cache[0] = cache[499] = 0x55;
	uis_cur_cache_ok = 0;
	uis_cur_flush();
	int f1 = cache[0] == 0x55;
	uis_cur_cache_ok = 1;
	uis_cur_flush();
	check(f1 && cache[0] == 0 && cache[499] == 0, "ui scale C2: d3dgl's cursor cache is emptied on a size change, only when it was recognised");
	uis_cur_cache_ok = 0;

	/* the install: d3dgl's lazy LoadCursorW pointer (still the resolver thunk, or LoadCursorW) gets the wrapper */
	void *real = (void *)GetProcAddress(GetModuleHandleA("user32.dll"), "LoadCursorW");
	void **lslot = (void **)UT_D(0x100f8a1c);
	UT_D(0x10001378)[0] = 0x68;
	*lslot = UT_D(0x10001378);
	*(DWORD *)(UT_D(0x100251b0) + 0x20) = (DWORD)UT_D(0x100fb3a8); /* N_set_cursor_image addresses the cache */
	int n1 = uis_cur_install() && *lslot == (void *)uis_load_cursor && uis_lc_orig == (uis_lc_fn)real && uis_cur_cache_ok;
	*lslot = real, uis_cur_cache_ok = 0;
	int n2 = uis_cur_install() && *lslot == (void *)uis_load_cursor;
	*lslot = (void *)0x1234;
	int n3 = !uis_cur_install() && *lslot == (void *)0x1234;
	check(n1 && n2 && n3, "ui scale C2: the wrapper goes into d3dgl's LoadCursorW pointer (resolver thunk or LoadCursorW), not over anything else");
	uis_cur_cache_ok = 0, uis_lc_orig = 0;
}

/* ---------------------------------------------------------------- OPT: the Options dropdowns */
static unsigned char ut_combo[2][0x600], ut_rows[0x200], ut_entries[2][8][0x40];
static unsigned char *ut_entry_ptrs[2][8];
static int ut_add_v[16], ut_add_n, ut_clear_n;
static WCHAR ut_add_text[16][24];
static void __attribute__((fastcall)) ut_clear(void *c)
{
	ut_clear_n++;
	*(int *)((unsigned char *)c + 0x274) = 0;
}
static int THISCALL ut_add(void *c, void *g, int v, DWORD a, DWORD b, DWORD d, DWORD e, DWORD f, DWORD h, DWORD i, DWORD j)
{
	(void)a, (void)b, (void)d, (void)e, (void)f, (void)h, (void)i, (void)j;
	unsigned char *cb = c;
	int n = *(int *)(cb + 0x274), which = cb == ut_combo[1];
	if (n < 8) {
		unsigned char *ent = ut_entries[which][n];
		zero(ent, 0x40);
		*(int *)(ent + 0x18) = v;
		ut_entry_ptrs[which][n] = ent;
		*(unsigned char ***)(cb + 0x280) = ut_entry_ptrs[which];
		*(int *)(cb + 0x274) = n + 1;
	}
	if (ut_add_n < 16) {
		ut_add_v[ut_add_n] = v;
		lstrcpynW(ut_add_text[ut_add_n], *(WCHAR **)g, 24);
		ut_add_n++;
	}
	return 0;
}
static unsigned char *THISCALL ut_find_ctl(void *pane, void *g, int a, int b)
{
	(void)pane, (void)a, (void)b;
	const WCHAR *t = *(WCHAR **)g;
	return !lstrcmpW(t, L"ronfix_uiscale") ? ut_combo[0] : !lstrcmpW(t, L"ronfix_cursor") ? ut_combo[1] : 0;
}
static void *ut_pane_vt[0x80];
static void *ut_pane[4];

static int ut_built;
static int ut_mode, ut_listed; /* the screen's number in the game's list; how often the list was filled */
static void __cdecl ut_rebuilt(void) { ut_built += *(int *)UT_X(0x00cbe478) == ut_mode ? 1 : 100, uis_session = uis_due(); } /* the game's own way to build its interface anew, at the size with that number */
static void *__attribute__((thiscall)) ut_list(void *o, int *at, int all) { return ut_listed += o == ut_sys && at && !all, (void *)0; }
static int __attribute__((thiscall)) ut_find(void *o, int w, int h) { return o == ut_sys && ut_listed && w == *(int *)(ut_sys + 0x2f8) && h == *(int *)(ut_sys + 0x2fc) ? ut_mode : -1; }
static void ut_jump(unsigned char *at, void *to) { at[0] = 0xE9, *(int *)(at + 1) = (int)((unsigned char *)to - (at + 5)), FlushInstructionCache(GetCurrentProcess(), at, 5); }
static void test_uis_options(void)
{
	/* the layout copy and the help copy */
	static const char lay[] = "<A>\r\n\t\t\t<POSITIONING x=\"1\">\r\n\t\t\t\t<CHECKBOX name=\"show_units_behind\"/>\r\n\t\t\t</POSITIONING>\r\n<B/>";
	DWORD on = 0;
	char *o = uis_insert_after(lay, (DWORD)lstrlenA(lay), "name=\"show_units_behind\"", "</POSITIONING>", uis_layout_ins, "ronfix_uiscale", &on);
	int l1 = o && (DWORD)lstrlenA(o) == on && uis_find(o, on, "</POSITIONING>\r\n\t\t\t<POSITIONING x=\"530\"") > 0 &&
	         uis_find(o, on, "name=\"ronfix_cursor\" id=\"7302\"") > 0 && uis_find(o, on, "</POSITIONING>\r\n<B/>") > 0;
	int l2 = !uis_insert_after(o, on, "name=\"show_units_behind\"", "</POSITIONING>", uis_layout_ins, "ronfix_uiscale", &on);
	int l3 = !uis_insert_after("<A/>", 4, "name=\"show_units_behind\"", "</POSITIONING>", uis_layout_ins, "ronfix_uiscale", &on);
	check(l1 && l2 && l3, "ui scale Options: the layout copy gets both dropdowns after the tab's last row; not twice; not without the anchor");

	/* which files go where */
	char saved_dir[MAX_PATH], base[MAX_PATH], p[MAX_PATH];
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH, base);
	lstrcatA(base, "ronfix_opt_test\\");
	CreateDirectoryA(base, NULL);
	wsprintfA(p, "%sData", base);
	CreateDirectoryA(p, NULL);
	wsprintfA(p, "%sData\\optionswin.xml", base);
	ut_write(p, lay, (DWORD)lstrlenA(lay));
	/* as the shipped help.xml: a FULLSCREEN entry among the checkboxes first, then the dropdowns' */
	static const char help[] = "<OPTIONSWIN>\r\n\t\t<CHECKBOX>\r\n\t\t\t<ENTRY name=\"FULLSCREEN\">\r\n\t\t\t\t<STRING>c</STRING>\r\n\t\t\t</ENTRY>\r\n"
	                           "\t\t</CHECKBOX>\r\n\t\t<COMBOBOX>\r\n\t\t\t<ENTRY name=\"FULLSCREEN\">\r\n\t\t\t\t<STRING>x</STRING>\r\n\t\t\t</ENTRY>\r\n\t\t</COMBOBOX>";
	wsprintfA(p, "%sData\\help.xml", base);
	ut_write(p, help, (DWORD)lstrlenA(help));
	lstrcpyA(dir, base);
	uis_opt_xml[0] = uis_help_xml[0] = 0;
	int f1 = uis_opt_files() && uis_opt_xml[0] && uis_help_xml[0];
	DWORD n = 0;
	wsprintfA(p, "%sronfix\\help-ronfix.xml", base);
	char *h = (char *)uis_read_file(p, &n);
	int f2 = h && uis_find(h, n, "</ENTRY>\r\n\t\t\t<ENTRY name=\"RONFIX_UISCALE\">") > uis_find(h, n, "<COMBOBOX>") &&
	         uis_find(h, n, "<COMBOBOX>") > 0 && uis_find(h, n, "RONFIX_CURSOR") > 0 && uis_find(h, n, "</ENTRY>\r\n\t\t</COMBOBOX>") > 0;
	if (h)
		HeapFree(GetProcessHeap(), 0, h);
	check(f1 && f2, "ui scale Options: the layout and help copies are written next to IRoN; the help lines go into the dropdown section, not among the checkboxes");
	WCHAR a1[] = L"C:\\G\\Data\\optionswin.xml", a2[] = L"Data\\help.xml", a3[] = L"C:\\G\\DATA\\STRING_LOOKUP.XML", a4[] = L"C:\\G\\Data\\help.xml.9",
	      a5[] = L"C:\\G\\xdata\\help.xml";
	int d1 = uis_is_data_file(a1, L"optionswin.xml") && uis_is_data_file(a2, L"help.xml") && uis_is_data_file(a3, L"string_lookup.xml") &&
	         !uis_is_data_file(a4, L"help.xml") && !uis_is_data_file(a5, L"help.xml");
	struct uis_regs r;
	DWORD sp[8];
	zero(&r, sizeof r);
	sp[1] = (DWORD)a1, sp[2] = GENERIC_READ;
	uis_createfile_enter(&r, sp);
	int c1 = sp[1] == (DWORD)uis_opt_xml;
	sp[1] = (DWORD)a2, sp[2] = GENERIC_READ;
	uis_createfile_enter(&r, sp);
	int c2 = sp[1] == (DWORD)uis_help_xml;
	sp[1] = (DWORD)a2, sp[2] = GENERIC_WRITE;
	uis_createfile_enter(&r, sp);
	int c3 = sp[1] == (DWORD)uis_sink_help;
	sp[1] = (DWORD)a3, sp[2] = GENERIC_WRITE;
	uis_createfile_enter(&r, sp);
	int c4 = sp[1] == (DWORD)uis_sink_str;
	sp[1] = (DWORD)a3, sp[2] = GENERIC_READ;
	uis_createfile_enter(&r, sp);
	int c5 = sp[1] == (DWORD)a3;
	sp[1] = (DWORD)a4, sp[2] = GENERIC_READ | GENERIC_WRITE;
	uis_createfile_enter(&r, sp);
	sp[1] = 0;
	uis_createfile_enter(&r, sp); /* a NULL name: nothing */
	check(d1 && c1 && c2 && c3 && c4 && c5,
	      "ui scale Options: the game reads the layout and help copies; its writes of help.xml / string_lookup.xml go to IRoN's folder; anything else as asked");
	static const char *rm[] = {"ronfix\\optionswin-ronfix.xml", "ronfix\\help-ronfix.xml", "ronfix", "Data\\optionswin.xml", "Data\\help.xml", "Data"};
	for (int i = 0; i < 6; i++) {
		wsprintfA(p, "%s%s", base, rm[i]);
		if (i == 2 || i == 5)
			RemoveDirectoryA(p);
		else
			DeleteFileA(p);
	}
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);
	uis_opt_xml[0] = uis_help_xml[0] = uis_sink_help[0] = uis_sink_str[0] = 0;

	/* filling, a click, reading back, the rebuild check and call: on a fake exe with the game's list functions stood in */
	unsigned char *save = exe_base;
	ut_make_exe();
	exe_base = ut_exe;
	UT_X(0x00526cd0)[0] = 0xE9, *(int *)(UT_X(0x00526cd0) + 1) = (int)((unsigned char *)ut_clear - (UT_X(0x00526cd0) + 5));
	UT_X(0x00526fa0)[0] = 0xE9, *(int *)(UT_X(0x00526fa0) + 1) = (int)((unsigned char *)ut_add - (UT_X(0x00526fa0) + 5));
	FlushInstructionCache(GetCurrentProcess(), ut_exe, 0xbb4000);
	zero(ut_combo, sizeof ut_combo);
	ut_pane_vt[0x68 / 4] = (void *)ut_find_ctl, ut_pane[0] = ut_pane_vt;
	ut_make_d3d();
	uis_d3d = ut_d3d;
	*(int *)(ut_sys + 0x2f8) = 2560, *(int *)(ut_sys + 0x2fc) = 1440; /* fits 1.25 only */
	uis_asked = uis_own = 1.25f, uis_what = uis_grow = 0, uis_msize = -1;
	uis_session = 1.25f, uis_cursor_px = 24, ut_add_n = 0, ut_clear_n = 0;
	uis_opt_setup_leave(&r, (DWORD)ut_pane);
	int g1 = uis_opt_combo[0] == ut_combo[0] && uis_opt_combo[1] == ut_combo[1] && ut_clear_n == 2 && ut_add_n == 11 &&
	         ut_add_v[0] == 100 && ut_add_v[4] == 200 && ut_add_v[5] == 75 && !lstrcmpW(ut_add_text[2], L"Interface: 1.5x") &&
	         !lstrcmpW(ut_add_text[5], L"Cursor: small") && *(int *)(ut_combo[0] + 0x568) == 125 && *(int *)(ut_combo[1] + 0x568) == 75;
	int g2 = !(*(DWORD *)(ut_entry_ptrs[0][1] + 0x38) & 4) && (*(DWORD *)(ut_entry_ptrs[0][2] + 0x38) & 4) &&
	         (*(DWORD *)(ut_entry_ptrs[0][4] + 0x38) & 4);
	check(g1 && g2, "ui scale Options: both dropdowns filled (5 sizes, 6 cursor sizes) with the current ones; sizes that do not fit greyed");
	/* a click on row 2 of the interface dropdown: stored by IRoN, the parent pointer back */
	*(unsigned char **)(ut_combo[0] + 0x74) = (unsigned char *)0x5150;
	*(int *)(ut_combo[0] + 0x524) = 2, *(int *)(ut_combo[0] + 0x504) = 5;
	*(unsigned char **)(ut_combo[0] + 0x510) = ut_rows;
	*(int *)(ut_rows + 0x34 + 2 * 0x40) = 150;
	r.ecx = (DWORD)ut_combo[0];
	DWORD u = uis_commit_enter(&r, sp);
	int k1 = u == 1 && *(unsigned char **)(ut_combo[0] + 0x74) == 0;
	uis_commit_leave(&r, u);
	int k2 = *(unsigned char **)(ut_combo[0] + 0x74) == (unsigned char *)0x5150 && *(int *)(ut_combo[0] + 0x568) == 150;
	static unsigned char other[0x600];
	r.ecx = (DWORD)other;
	int k3 = uis_commit_enter(&r, sp) == 0;
	check(k1 && k2 && k3, "ui scale Options: a click stores the row's value with the parent pointer hidden for the call, then put back; other lists untouched");
	/* OK: interface 1.5 (was 1.25), cursor 2x (was small): saved; the rebuild asked for */
	char ini[MAX_PATH];
	GetTempPathA(MAX_PATH, ini);
	lstrcatA(ini, "ronfix_opt_test.ini");
	lstrcpyA(uis_ini, ini);
	uis_asked = 1.25f;
	*(int *)(ut_combo[1] + 0x568) = 200;
	r.ecx = (DWORD)ut_pane;
	cap_clear();
	uis_opt_ok_enter(&r, sp);
	char v1[16], v2[16];
	GetPrivateProfileStringA("display", "UIScale", "", v1, sizeof v1, ini);
	GetPrivateProfileStringA("display", "Cursor", "", v2, sizeof v2, ini);
	int o1 = uis_opt_rescale == 1 && uis_asked == 1.5f && uis_cursor_px == 64 && !lstrcmpA(v1, "1.5") && !lstrcmpA(v2, "2") &&
	         count_of("UISCALE Options: interface size 1.5, cursor 2x") == 1;
	/* the check: the game wants no rebuild of its own -> IRoN sets the byte; the call: DL and the byte cleared */
	*(int *)UT_X(0x00cbe478) = 3, *(int *)UT_X(0x00cbe474) = 3, *UT_X(0x00cae5fa) = 0;
	uis_opt_check_enter(&r, sp);
	int o2 = *UT_X(0x00cae5fa) == 1 && uis_opt_weset == 1 && uis_opt_rescale == 0;
	r.edx = 0x12345601;
	uis_opt_call_enter(&r, sp);
	int o3 = r.edx == 0x12345600 && *UT_X(0x00cae5fa) == 0 && uis_opt_weset == 0;
	r.edx = 0x12345601;
	uis_opt_call_enter(&r, sp); /* not ours: the game's own confirmation stays */
	int o4 = r.edx == 0x12345601;
	r.ecx = (DWORD)ut_pane;
	cap_clear();
	uis_opt_ok_enter(&r, sp); /* nothing changed: no rebuild, nothing logged */
	*UT_X(0x00cae5fa) = 1;
	uis_opt_rescale = 1;
	uis_opt_check_enter(&r, sp); /* the game rebuilds anyway (its own change): IRoN stays out */
	int o5 = uis_opt_weset == 0 && count_of("UISCALE Options") == 0;
	*(int *)(ut_combo[0] + 0x568) = 100; /* back to normal */
	r.ecx = (DWORD)ut_pane;
	uis_opt_ok_enter(&r, sp);
	GetPrivateProfileStringA("display", "UIScale", "", v1, sizeof v1, ini);
	int o6 = uis_opt_rescale == 1 && uis_asked == 1.0f && !lstrcmpA(v1, "1");
	/* grown by itself to 2: the tab shows 2, a plain OK keeps it so, and "normal" is a choice that stays */
	*(int *)(ut_sys + 0x2f8) = 3840, *(int *)(ut_sys + 0x2fc) = 2160;
	uis_own = 1, uis_by_look(2), uis_session = 2, ut_add_n = 0;
	WritePrivateProfileStringA("interface", "MatchSize", NULL, ini);
	uis_opt_setup_leave(&r, (DWORD)ut_pane);
	r.ecx = (DWORD)ut_pane;
	uis_opt_ok_enter(&r, sp);
	int w1 = *(int *)(ut_combo[0] + 0x568) == UIS_FIT && ut_add_n == 12 && ut_add_v[5] == UIS_FIT && uis_grow == 1 && uis_opt_rescale == 0 && GetPrivateProfileIntA("interface", "MatchSize", 7, ini) == 7;
	*(int *)(ut_combo[0] + 0x568) = 100;
	r.ecx = (DWORD)ut_pane;
	uis_opt_ok_enter(&r, sp);
	int w2 = uis_grow == 0 && uis_opt_rescale == 1 && uis_asked == 1.0f && uis_msize == 100 && GetPrivateProfileIntA("interface", "MatchSize", 7, ini) == 100;
	/* the same choice for the game menu and the page "New look": kept for the new match screen, the original look keeps its own size */
	static void *vt[0x80 / 4];
	void *vt_was = *(void **)ut_sys;
	ut_jump(UT_X(0x0082dab0), ut_rebuilt), ut_jump(UT_D(0x1001d3e0), ut_list), ut_jump(UT_D(0x100241f0), ut_find);
	vt[0x74 / 4] = UT_D(0x1001d3e0), vt[0x7c / 4] = UT_D(0x100241f0), *(void **)ut_sys = vt, *(void **)UT_X(0x00e335a0) = ut_sys;
	uis_want = 1, uis_session = 1, ut_built = 0, ut_mode = 17, uis_later = 0, *(int *)UT_X(0x00cbe478) = 0; /* Options has not been open in this run of the game */
	int z1 = ronfix_size(-1) == (100 | 200 << 8) && ronfix_size(-2) == (100 | 200 << 8) && ut_built == 0; /* nothing is due: nothing is built */
	int z2 = ronfix_size(150) == (150 | 200 << 8 | 1 << 16) && ut_built == 0 && uis_opt_shown[0] == 150 && ronfix_size(-2) == (150 | 200 << 8) && ut_built == 1 && uis_session == 1.5f;
	int z3 = ronfix_size(1) == (1 | 200 << 8 | 1 << 16) && uis_opt_shown[0] == UIS_FIT && GetPrivateProfileIntA("interface", "MatchSize", 7, ini) == 1 && (ronfix_size(-2) & 255) == 1 && uis_session == 2;
	uis_by_look(1);
	int z4 = uis_grow == 2 && ronfix_size(-1) >> 16 == 0; /* the size is the same for both new looks */
	uis_by_look(0);
	int z5 = (ronfix_size(-1) & 255) == 100 && ronfix_size(-1) >> 16 == 1 && ronfix_size(1) && uis_grow == 0 && (ronfix_size(-2) & 255) == 100 && uis_session == 1 && GetPrivateProfileIntA("display", "UIScale", 7, ini) == 1;
	int z6 = (ronfix_size(125) & 255) == 125 && uis_own == 1.25f && uis_msize == UIS_FIT && (ronfix_size(130) & 255) == 125; /* the original look's own size; no step: nothing */
	uis_msize = -1, uis_own = 1, uis_by_look(1);
	int z7 = uis_grow == 0 && (ronfix_size(-1) & 255) == 100;
	uis_by_look(2);
	int z8 = uis_grow == 1 && (ronfix_size(-1) & 255) == 1;
	int built = ut_built;
	ut_mode = -1, uis_session = 1, cap_clear(); /* a window whose size is not in the game's list: nothing is built, asked once, kept for the next start */
	int z9 = ronfix_size(-1) >> 16 == 1 && ronfix_size(-2) >> 16 == 0 && ronfix_size(-2) >> 16 == 0 && ut_built == built && uis_session == 1 && count_of("comes with the next start of the game") == 1;
	uis_want = 0, uis_later = 0, *(void **)ut_sys = vt_was;
	check(z9 && ut_built < 100 && ut_listed, "ui scale: a new size in the middle of a match keeps the screen's own size, also when Options has never been open, or waits for the next start");
	check(z1 && z2 && z3 && z4 && z5 && z6 && z7 && z8 && !ronfix_size(150),
	      "ui scale: the new match screen has a size of its own, chosen in one place and seen in all, built once when due; the original look keeps its size");
	uis_by_look(0), *(int *)(ut_sys + 0x2f8) = 2560, *(int *)(ut_sys + 0x2fc) = 1440;
	check(w1 && w2, "ui scale Options: a size the interface took by itself can be changed back to normal, and that is kept");
	uis_opt_rescale = 0, uis_grow = 0;
	/* a screen too small for the asked size: the tab shows "normal"; a plain OK keeps the asked 1.5 */
	uis_asked = uis_own = 1.5f, uis_session = 1;
	uis_opt_setup_leave(&r, (DWORD)ut_pane);
	r.ecx = (DWORD)ut_pane;
	uis_opt_ok_enter(&r, sp);
	int o7 = *(int *)(ut_combo[0] + 0x568) == 100 && uis_asked == 1.5f && uis_opt_rescale == 0;
	check(o1 && o2 && o3 && o4 && o5 && o6 && o7,
	      "ui scale Options: OK reads both, saves them in ronfix.ini, rebuilds (no confirmation) only for a new interface size; the shown size alone changes nothing");
	DeleteFileA(ini);
	uis_ini[0] = 0, uis_opt_rescale = 0, uis_opt_weset = 0, uis_opt_combo[0] = uis_opt_combo[1] = 0;
	int s1 = !uis_seh_at(0x0082e750, 0x00a99697);
	ut_put(UT_X(0x0082e750), "558bec6aff68");
	*(unsigned char **)(UT_X(0x0082e750) + 6) = UT_X(0x00a99697);
	ut_put(UT_X(0x0082e750) + 10, "64a1");
	int s2 = uis_seh_at(0x0082e750, 0x00a99697) && !uis_seh_at(0x0082e750, 0x00a99698);
	check(s1 && s2, "ui scale Options: the game's functions are recognised by their prologue and relocated exception handler");
	exe_base = save, uis_session = 1, uis_cursor_px = 0, uis_asked = uis_own = 0;
}

static void test_uiscale(void)
{
	test_uis_engine();
	test_uis_threads();
	test_uis_rule();
	test_uis_shader();
	test_uis_d3d();
	test_uis_handlers();
	test_uis_exe();
	test_uis_art();
	test_uis_options();
	test_uis_setup();
}
