/* Unit tests for soundfix.c (quit-crash fix in memory on the game's own dssl.dll, moving old installs back to it).
 * Included by thunk_test.c after ghostroom_tests.c: reuses zero(), the log capture and check(). The "dssl.dll" is a
 * fake image in memory with the real build's header values, table and channel pools at the real offsets. */

static unsigned char snd_img[SND_IMAGESIZE]; /* the fake dssl.dll image */
static unsigned char snd_slots[3][4 * SND_SLOT_SIZE];
static int snd_fake_calls;
static void *snd_fake_self;
static int THISCALL snd_fake_shutdown(void *self)
{
	snd_fake_calls++;
	snd_fake_self = self;
	return 7;
}

static void snd_make_image(DWORD stamp)
{
	zero(snd_img, sizeof snd_img);
	*(LONG *)(snd_img + 0x3c) = 0x80;                     /* e_lfanew */
	*(DWORD *)(snd_img + 0x80) = 0x4550;                  /* "PE\0\0" */
	*(DWORD *)(snd_img + 0x80 + 8) = stamp;               /* FileHeader.TimeDateStamp */
	*(DWORD *)(snd_img + 0x80 + 24 + 56) = SND_IMAGESIZE; /* OptionalHeader.SizeOfImage */
	*(void **)(snd_img + SND_VT_RVA + 8) = snd_img + SND_SHUTDOWN_RVA;
	for (int p = 0; p < 3; p++) {
		zero(snd_slots[p], sizeof snd_slots[p]);
		*(int *)(snd_img + snd_pool_rva[p] + 4) = 4;
		*(void **)(snd_img + snd_pool_rva[p] + 0x10) = snd_slots[p];
		for (int i = 0; i < 3; i++) /* 3 of 4 slots point at a (freed) sound object */
			*(void **)(snd_slots[p] + i * SND_SLOT_SIZE + SND_SLOT_OWNER_OFF) = (void *)(0x5000 + p * 16 + i);
	}
}

/* a file with just enough PE header for snd_file_build */
static void snd_write_pe(const char *path, DWORD stamp)
{
	static unsigned char h[0x400];
	DWORD w;
	zero(h, sizeof h);
	h[0] = 'M', h[1] = 'Z';
	*(DWORD *)(h + 0x3c) = 0x80;
	h[0x80] = 'P', h[0x81] = 'E';
	*(DWORD *)(h + 0x80 + 8) = stamp;
	*(DWORD *)(h + 0x80 + 0x50) = SND_IMAGESIZE;
	HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	WriteFile(f, h, sizeof h, &w, NULL);
	CloseHandle(f);
}
static int snd_file_is(const char *path, DWORD stamp)
{
	DWORD st = 0, sz = 0;
	return snd_file_build(path, &st, &sz) && st == stamp;
}

static void test_soundfix(void)
{
	char saved_dir[MAX_PATH], base[MAX_PATH], cur[MAX_PATH], orig[MAX_PATH], keep[MAX_PATH];

	/* 1. the game's own dssl.dll: slot 2 of the sound system's table now runs the fix, then the real shutdown */
	snd_make_image(SND_TIMESTAMP);
	cap_clear();
	int r = snd_patch(snd_img);
	void **vt = (void **)(snd_img + SND_VT_RVA);
	check(r == 1 && vt[2] == (void *)snd_w_shutdown && snd_orig_shutdown == (snd_shutdown_fn)(snd_img + SND_SHUTDOWN_RVA) &&
	          count_of("SOUND quit-crash fix active") == 1,
	      "sound: the game's own dssl.dll gets the quit-crash fix in memory (table slot 2)");
	snd_orig_shutdown = snd_fake_shutdown; /* the fake image has no code to run */
	snd_fake_calls = 0;
	int ret = ((snd_shutdown_fn)vt[2])((void *)0x1234);
	int left = 0;
	for (int p = 0; p < 3; p++)
		for (int i = 0; i < 4; i++)
			left += *(void **)(snd_slots[p] + i * SND_SLOT_SIZE + SND_SLOT_OWNER_OFF) != 0;
	check(left == 0 && snd_fake_calls == 1 && snd_fake_self == (void *)0x1234 && ret == 7 &&
	          count_of("cleared 9 stale owner pointers in 12 channel slots") == 1,
	      "sound: at shutdown the stale owner pointers are cleared, then the real shutdown runs");

	/* 2. another build, or an unexpected table: nothing is touched */
	snd_make_image(0x12345678);
	cap_clear();
	r = snd_patch(snd_img);
	int other = r == -1 && vt[2] == (void *)(snd_img + SND_SHUTDOWN_RVA) && count_of("not the build") == 1;
	snd_make_image(SND_TIMESTAMP);
	vt[2] = (void *)0x10009999;
	r = snd_patch(snd_img);
	check(other && r == -1 && vt[2] == (void *)0x10009999 && count_of("not as expected") == 1,
	      "sound: another dssl.dll build or an unexpected table is left alone (logged)");

	/* 3. old installs: stand-in dssl.dll + the game's own dssl_orig.dll -> the original back, the stand-in kept aside */
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH - 40, base);
	lstrcatA(base, "ronfix-snd-test\\");
	CreateDirectoryA(base, NULL);
	lstrcpyA(dir, base);
	lstrcpyA(cur, base), lstrcatA(cur, "dssl.dll");
	lstrcpyA(orig, base), lstrcatA(orig, "dssl_orig.dll");
	lstrcpyA(keep, base), lstrcatA(keep, "ronfix\\previous\\dssl-standin.dll");
	snd_write_pe(cur, 0x6a6f0001); /* the stand-in */
	snd_write_pe(orig, SND_TIMESTAMP);
	cap_clear();
	snd_migrate();
	check(snd_file_is(cur, SND_TIMESTAMP) && GetFileAttributesA(orig) == INVALID_FILE_ATTRIBUTES && snd_file_is(keep, 0x6a6f0001) &&
	          count_of("the game's own dssl.dll is back") == 1,
	      "sound: an old install gets the game's own dssl.dll back, the stand-in goes to ronfix\\previous");
	snd_migrate();
	check(snd_file_is(cur, SND_TIMESTAMP), "sound: nothing more to do on the next start");

	/* both are the original (a player put it back by hand): the spare copy goes */
	snd_write_pe(orig, SND_TIMESTAMP);
	snd_migrate();
	int spare = GetFileAttributesA(orig) == INVALID_FILE_ATTRIBUTES && snd_file_is(cur, SND_TIMESTAMP);
	/* dssl_orig.dll of an unknown build: left alone */
	snd_write_pe(cur, 0x6a6f0001);
	snd_write_pe(orig, 0x11111111);
	cap_clear();
	snd_migrate();
	check(spare && snd_file_is(cur, 0x6a6f0001) && snd_file_is(orig, 0x11111111) && count_of("left as it is") == 1,
	      "sound: a spare original copy is removed; an unknown dssl_orig.dll is left alone");
	DeleteFileA(cur), DeleteFileA(orig), DeleteFileA(keep);
	lstrcpyA(keep, base), lstrcatA(keep, "ronfix\\previous");
	RemoveDirectoryA(keep);
	lstrcpyA(keep, base), lstrcatA(keep, "ronfix");
	RemoveDirectoryA(keep);
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);

	/* 4. Smart App Control's state is read and logged */
	cap_clear();
	int s = sac_state();
	sac_log();
	check(s >= -1 && s <= 2 && count_of("Windows Smart App Control: ") == 1, "sound: Smart App Control's state is logged");
	snd_state = 0, snd_base = 0, snd_orig_shutdown = 0;
}

/* ---------------------------------------------------------------- XAudio2 instead of DirectSound (core v25) */
static WCHAR sw_t_asked[4][MAX_PATH];
static int sw_t_calls, sw_t_xa_ok;
static HMODULE WINAPI sw_t_loadlib(LPCWSTR p)
{
	if (sw_t_calls < 4)
		lstrcpynW(sw_t_asked[sw_t_calls], p, MAX_PATH);
	sw_t_calls++;
	int n = lstrlenW(p);
	if (n >= 8 && !lstrcmpiW(p + n - 8, L"xasl.dll"))
		return sw_t_xa_ok ? (HMODULE)0x1000 : 0;
	return (HMODULE)0x2000;
}
static void *sw_t_slot;

static void test_soundswitch(void)
{
	int at = -1, a1 = snd_ends_dssl(L".\\dssl.dll", &at) && at == 2;
	int a2 = snd_ends_dssl(L"C:\\Games\\RoN\\DSSL.DLL", &at) && at == 13;
	int a3 = snd_ends_dssl(L"dssl.dll", &at) && at == 0;
	int a4 = !snd_ends_dssl(L".\\xdssl.dll", &at) && !snd_ends_dssl(L".\\d3dgl.dll", &at) && !snd_ends_dssl(L"dssl.dllx", &at) &&
	         !snd_ends_dssl(L"ssl.dll", &at);
	check(a1 && a2 && a3 && a4, "sound switch: only a file named dssl.dll (any case, any folder) is the sound DLL");

	/* the redirect */
	snd_loadlib = sw_t_loadlib, snd_on_xa = 0, sw_t_calls = 0, sw_t_xa_ok = 1, snd_xa_on = 1;
	cap_clear();
	HMODULE m1 = snd_load_library(L".\\dssl.dll");
	int r1 = m1 == (HMODULE)0x1000 && sw_t_calls == 1 && !lstrcmpW(sw_t_asked[0], L".\\xasl.dll") && snd_on_xa == 1 &&
	         count_of("SOUND XAudio2: the game's sound runs on its own xasl.dll") == 1;
	sw_t_calls = 0;
	HMODULE m2 = snd_load_library(L".\\d3dgl.dll"), m3 = snd_load_library(L".\\dssl.dll");
	int r2 = m2 == (HMODULE)0x2000 && m3 == (HMODULE)0x2000 && sw_t_calls == 2 && !lstrcmpW(sw_t_asked[0], L".\\d3dgl.dll") &&
	         !lstrcmpW(sw_t_asked[1], L".\\dssl.dll");
	check(r1 && r2, "sound switch: the sound DLL's load takes xasl.dll from the same folder, once; every other load passes through unchanged");
	snd_on_xa = 0, sw_t_calls = 0, sw_t_xa_ok = 0;
	cap_clear();
	HMODULE m4 = snd_load_library(L"C:\\G\\dssl.dll");
	check(m4 == (HMODULE)0x2000 && sw_t_calls == 2 && !lstrcmpW(sw_t_asked[0], L"C:\\G\\xasl.dll") && !lstrcmpW(sw_t_asked[1], L"C:\\G\\dssl.dll") &&
	          !snd_on_xa && count_of("xasl.dll could not be loaded") == 1,
	      "sound switch: when xasl.dll does not load, the game gets its dssl.dll as usual");

	/* the slot: written only over the known thunk (or LoadLibraryW itself), only with the setting and an xasl.dll there */
	unsigned char *save_base = exe_base;
	char saved_dir[MAX_PATH], base[MAX_PATH], xa[MAX_PATH];
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH, base);
	lstrcatA(base, "ronfix_sndswitch_test\\");
	CreateDirectoryA(base, NULL);
	lstrcpyA(dir, base);
	lstrcpyA(xa, base), lstrcatA(xa, "xasl.dll");
	DeleteFileA(xa);
	exe_base = (unsigned char *)&sw_t_slot - SND_LOADLIB_SLOT_RVA;
	sw_t_slot = exe_base + SND_LOADLIB_THUNK_RVA;
	snd_xaudio2 = 0;
	int s0 = snd_switch_init() == 0 && sw_t_slot == exe_base + SND_LOADLIB_THUNK_RVA;
	snd_xaudio2 = 1;
	cap_clear();
	int s1 = snd_switch_init() == 0 && sw_t_slot == exe_base + SND_LOADLIB_THUNK_RVA && count_of("there is no xasl.dll") == 1;
	HANDLE f = CreateFileA(xa, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	sw_t_slot = (void *)0x7700;
	cap_clear();
	int s2 = snd_switch_init() == 0 && sw_t_slot == (void *)0x7700 && count_of("not what was expected") == 1;
	sw_t_slot = exe_base + SND_LOADLIB_THUNK_RVA;
	cap_clear();
	int s3 = snd_switch_init() == 1 && sw_t_slot == (void *)snd_load_library &&
	         snd_loadlib == (snd_loadlib_fn)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryW") &&
	         count_of("SOUND XAudio2 on") == 1;
	sw_t_slot = (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryW");
	int s4 = snd_switch_init() == 1 && sw_t_slot == (void *)snd_load_library;
	check(s0 && s1 && s2 && s3 && s4,
	      "sound switch: the loader slot changes only with [sound] XAudio2=1, an xasl.dll in the game folder and the known thunk or LoadLibraryW in it");
	DeleteFileA(xa);
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);
	exe_base = save_base;

	/* the quit-crash fix stands down once XAudio2 is in use */
	snd_state = 0, snd_on_xa = 1;
	cap_clear();
	snd_tick();
	check(snd_state == -1 && count_of("the DirectSound quit-crash fix has nothing to do") == 1,
	      "sound switch: with XAudio2 in use the DirectSound quit-crash fix stands down, said once");
	snd_state = 0, snd_on_xa = 0, snd_xaudio2 = 0, snd_xa_on = 0, snd_loadlib = 0, sw_t_slot = 0;
}

/* ---------------------------------------------------------------- DirectSound mixing rate (core v27) */
static void *mr_t_perf, *mr_t_dm, *mr_t_ds;
static HWND mr_t_hwnd;
static DWORD mr_t_path, mr_t_pch, mr_t_flags;
static DWORD *mr_t_params;
static int mr_t_calls;
/* stands in for IDirectMusicPerformance8::InitAudio (stdcall, this first): records what it got, writes back like
 * DirectMusic does with fInitNow (every field valid, the rate it chose) */
static long WINAPI mr_t_initaudio(void *perf, void *dm, void *ds, HWND w, DWORD path, DWORD pch, DWORD flags, DWORD *params)
{
	mr_t_calls++;
	mr_t_perf = perf, mr_t_dm = dm, mr_t_ds = ds, mr_t_hwnd = w, mr_t_path = path, mr_t_pch = pch, mr_t_flags = flags;
	mr_t_params = params;
	if (params && params[1]) {
		params[2] = 15, params[3] = 48, params[4] = 64;
		if (params[5] > 48000)
			params[5] = 48000;
	}
	return 0x1234;
}
static void *mr_t_vtable[48];
typedef long(THISCALL *mr_t_stub_fn)(void *vt, void *perf, void *dm, void *ds, HWND w, DWORD path, DWORD pch, DWORD flags, DWORD *params);
static HMODULE WINAPI mr_t_loadlib(LPCWSTR p)
{
	if (sw_t_calls < 4)
		lstrcpynW(sw_t_asked[sw_t_calls], p, MAX_PATH);
	sw_t_calls++;
	return (HMODULE)snd_img;
}

static void mr_t_put(const char *hex, unsigned char *at)
{
	for (int i = 0; hex[i] && hex[i + 1]; i += 2) {
		int hi = hex[i] <= '9' ? hex[i] - '0' : hex[i] - 'a' + 10, lo = hex[i + 1] <= '9' ? hex[i + 1] - '0' : hex[i + 1] - 'a' + 10;
		at[i / 2] = (unsigned char)(hi * 16 + lo);
	}
}

static void test_mixrate(void)
{
	/* 1. the call site: only on the known build with the known bytes */
	snd_make_image(SND_TIMESTAMP);
	mr_t_put(snd_push_hex, snd_img + SND_INITAUDIO_PUSH_RVA);
	mr_t_put(snd_call_hex, snd_img + SND_INITAUDIO_CALL_RVA);
	snd_mixrate = 48000;
	cap_clear();
	int p1 = snd_mix_patch(snd_img);
	unsigned char *call = snd_img + SND_INITAUDIO_CALL_RVA;
	int to_stub = call[0] == 0xE8 && call + 5 + *(int *)(call + 1) == snd_mix_stub && call[5] == 0x90;
	unsigned char *s = snd_mix_stub;
	int stub_ok = s && s[0] == 0xC7 && s[1] == 0x44 && s[2] == 0x24 && s[3] == 0x20 && *(DWORD **)(s + 4) == snd_params &&
	              s[8] == 0xFF && s[9] == 0xA1 && *(DWORD *)(s + 10) == 0xB0;
	int par_ok = snd_params[0] == 40 && snd_params[1] == 1 && snd_params[2] == 4 && snd_params[5] == 48000;
	check(p1 == 1 && to_stub && stub_ok && par_ok && count_of("SOUND MixRate on ([sound] MixRate=48000)") == 1,
	      "mix rate: the InitAudio call goes through the stub, which passes IRoN's DMUS_AUDIOPARAMS (48000 Hz, set up now)");

	/* 2. the stub itself: the method gets every argument unchanged except pParams, its stdcall return keeps the stack */
	for (int i = 0; i < 48; i++)
		mr_t_vtable[i] = 0;
	mr_t_vtable[0xB0 / 4] = (void *)mr_t_initaudio;
	mr_t_calls = 0;
	long r = ((mr_t_stub_fn)snd_mix_stub)(mr_t_vtable, (void *)0x5100, (void *)0x5104, (void *)0x5118, (HWND)0x77, 8, 2, 0x30, NULL);
	int st_ok = r == 0x1234 && mr_t_calls == 1 && mr_t_perf == (void *)0x5100 && mr_t_dm == (void *)0x5104 &&
	            mr_t_ds == (void *)0x5118 && mr_t_hwnd == (HWND)0x77 && mr_t_path == 8 && mr_t_pch == 2 && mr_t_flags == 0x30 &&
	            mr_t_params == snd_params;
	long r2 = ((mr_t_stub_fn)snd_mix_stub)(mr_t_vtable, (void *)0x5100, 0, 0, 0, 8, 2, 0x30, NULL); /* twice: stack still right */
	check(st_ok && r2 == 0x1234 && mr_t_calls == 2, "mix rate: the stub hands InitAudio every argument as pushed, with IRoN's parameters for the NULL");

	/* 3. what DirectMusic chose is logged once, at the pulse after the set-up */
	snd_params[2] = 4, snd_params[5] = 48000, snd_mix_state = 1;
	cap_clear();
	snd_mix_tick(); /* InitAudio has not run: nothing */
	int t0 = count_of("SOUND DirectMusic mixes at") == 0 && snd_mix_state == 1;
	snd_params[2] = 15, snd_params[4] = 64;
	snd_mix_tick();
	snd_mix_tick();
	check(t0 && snd_mix_state == 2 && count_of("SOUND DirectMusic mixes at 48000 Hz (asked 48000), 64 voices") == 1,
	      "mix rate: DirectMusic's answer is logged once, after its set-up ran");

	/* 4. refusals: another build, other bytes */
	snd_make_image(SND_TIMESTAMP + 1);
	mr_t_put(snd_push_hex, snd_img + SND_INITAUDIO_PUSH_RVA);
	mr_t_put(snd_call_hex, snd_img + SND_INITAUDIO_CALL_RVA);
	cap_clear();
	int f1 = snd_mix_patch(snd_img) == -1 && snd_img[SND_INITAUDIO_CALL_RVA] == 0xFF && count_of("not the build") == 1;
	snd_make_image(SND_TIMESTAMP);
	mr_t_put("6a016a306a02", snd_img + SND_INITAUDIO_PUSH_RVA); /* pParams is not NULL */
	mr_t_put(snd_call_hex, snd_img + SND_INITAUDIO_CALL_RVA);
	cap_clear();
	int f2 = snd_mix_patch(snd_img) == -1 && snd_img[SND_INITAUDIO_CALL_RVA] == 0xFF && count_of("not as expected") == 1;
	check(f1 && f2, "mix rate: another dssl.dll build or other code at the call: nothing written, the default rate");

	/* 5. the loader: dssl.dll gets the patch as it loads (once), other DLLs pass through; XAudio2 takes precedence */
	snd_make_image(SND_TIMESTAMP);
	mr_t_put(snd_push_hex, snd_img + SND_INITAUDIO_PUSH_RVA);
	mr_t_put(snd_call_hex, snd_img + SND_INITAUDIO_CALL_RVA);
	snd_loadlib = mr_t_loadlib, snd_xaudio2 = 0, snd_xa_on = 0, snd_on_xa = 0, snd_mix_state = 0, sw_t_calls = 0;
	cap_clear();
	HMODULE m0 = snd_load_library(L".\\d3dgl.dll");
	int l0 = m0 == (HMODULE)snd_img && snd_mix_state == 0 && snd_img[SND_INITAUDIO_CALL_RVA] == 0xFF;
	HMODULE m1 = snd_load_library(L".\\dssl.dll");
	int l1 = m1 == (HMODULE)snd_img && snd_mix_state == 1 && snd_img[SND_INITAUDIO_CALL_RVA] == 0xE8 && sw_t_calls == 2 &&
	         !lstrcmpW(sw_t_asked[1], L".\\dssl.dll");
	snd_img[SND_INITAUDIO_CALL_RVA] = 0xFF; /* a second load of the same name must not patch again */
	snd_load_library(L".\\dssl.dll");
	int l2 = snd_img[SND_INITAUDIO_CALL_RVA] == 0xFF && count_of("SOUND MixRate on") == 1;
	check(l0 && l1 && l2, "mix rate: the patch lands as dssl.dll loads, once; other DLLs pass through untouched");

	/* 6. the slot: MixRate alone installs it (no xasl.dll needed); out of range or together with XAudio2 it is off */
	unsigned char *save_base = exe_base;
	char saved_dir[MAX_PATH], base[MAX_PATH], xa[MAX_PATH];
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH, base);
	lstrcatA(base, "ronfix_mixrate_test\\");
	CreateDirectoryA(base, NULL);
	lstrcpyA(dir, base);
	lstrcpyA(xa, base), lstrcatA(xa, "xasl.dll");
	DeleteFileA(xa);
	exe_base = (unsigned char *)&sw_t_slot - SND_LOADLIB_SLOT_RVA;
	sw_t_slot = exe_base + SND_LOADLIB_THUNK_RVA;
	snd_xaudio2 = 0, snd_mixrate = 48000;
	cap_clear();
	int i1 = snd_switch_init() == 1 && sw_t_slot == (void *)snd_load_library && snd_mixrate == 48000 && !snd_xa_on;
	sw_t_slot = exe_base + SND_LOADLIB_THUNK_RVA;
	snd_mixrate = 200000;
	cap_clear();
	int i2 = snd_switch_init() == 0 && snd_mixrate == 0 && sw_t_slot == exe_base + SND_LOADLIB_THUNK_RVA &&
	         count_of("outside 11025..96000") == 1;
	HANDLE f = CreateFileA(xa, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	snd_xaudio2 = 1, snd_mixrate = 48000;
	cap_clear();
	int i3 = snd_switch_init() == 1 && snd_mixrate == 0 && snd_xa_on == 1 && count_of("with XAudio2 it has nothing to do") == 1;
	check(i1 && i2 && i3, "mix rate: the loader slot is set for MixRate alone; a rate out of range, or XAudio2 on, leaves it off");
	DeleteFileA(xa);
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);
	exe_base = save_base;
	snd_xaudio2 = 0, snd_xa_on = 0, snd_mixrate = 0, snd_mix_state = 0, snd_on_xa = 0, snd_loadlib = 0, sw_t_slot = 0, snd_state = 0;
}
