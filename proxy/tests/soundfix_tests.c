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
	snd_loadlib = sw_t_loadlib, snd_on_xa = 0, sw_t_calls = 0, sw_t_xa_ok = 1;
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
	snd_state = 0, snd_on_xa = 0, snd_xaudio2 = 0, snd_loadlib = 0, sw_t_slot = 0;
}
