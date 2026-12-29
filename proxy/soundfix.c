/* ------------------------------------------------------------------ quit-crash fix, in memory (core v16)
 * Included by netproxy.c. Until 0.14 this fix shipped as a stand-in dssl.dll (sndproxy.c) with the game's own file
 * kept as dssl_orig.dll. Windows' Smart App Control kept refusing that unsigned stand-in on PCs where it is on,
 * sometimes only after first allowing it, and the game then showed a "Bad Image" error at every start. Now the
 * game loads its own dssl.dll, which Windows knows, and the core applies the same fix to it in memory.
 *
 * The crash (reverse/crash-dssl.md, 5 dumps): at shutdown, DSSLSys slot 2 (dssl 0x10004f30) frees the three
 * channel pools; releasing each 0x30-byte slot "unlinks" the sound object that last played on it by writing
 * through slot+0x24. Those sound objects were already freed, so the write hits dead memory and the game crashes on
 * exit. Fix: just before the real slot 2 runs, clear every slot's owner pointer, so the unlink write is skipped.
 * Here: slot 2 of DSSLSys::vftable (dssl .rdata, RVA 0x6414c) points to our wrapper. That table is shared by every
 * DSSLSys object, so objects made before the patch are covered too.
 *
 * Safety: only the dssl.dll build this was written against (PE timestamp + image size), and only if slot 2 holds
 * the expected function. Otherwise nothing is touched and the reason is logged.
 *
 * Moving existing installs back: at start-up, before the game loads dssl.dll, a stand-in dssl.dll next to the
 * game's own dssl_orig.dll is replaced by that original (the stand-in goes to ronfix\previous). */

#define SND_TIMESTAMP 0x667485aeu
#define SND_IMAGESIZE 0x121000u
#define SND_VT_RVA 0x6414c       /* DSSLSys::vftable */
#define SND_SHUTDOWN_RVA 0x4f30  /* its slot 2: the sound system shutdown */
#define SND_SLOT_SIZE 0x30
#define SND_SLOT_OWNER_OFF 0x24
static const DWORD snd_pool_rva[3] = { 0x10ae9c, 0x10aebc, 0x10aedc }; /* channel pools: count +0x04, array +0x10 */

typedef int(THISCALL *snd_shutdown_fn)(void *);
static snd_shutdown_fn snd_orig_shutdown;
static unsigned char *snd_base;
static int snd_state; /* 0 not decided yet, 1 fix active, -1 not applied (reason logged) */

static int THISCALL snd_w_shutdown(void *self)
{
	int cleared = 0, slots = 0;
	for (int p = 0; p < 3; p++) {
		unsigned char *pool = snd_base + snd_pool_rva[p], *arr = 0;
		int count = 0;
		if (!safe_read(pool + 0x04, &count, 4) || !safe_read(pool + 0x10, &arr, 4) || !arr || count <= 0 || count > 4096)
			continue;
		for (int i = 0; i < count; i++) {
			void **owner = (void **)(arr + i * SND_SLOT_SIZE + SND_SLOT_OWNER_OFF);
			slots++;
			if (*owner) {
				*owner = 0;
				cleared++;
			}
		}
	}
	logline("SOUND shutdown: cleared %d stale owner pointers in %d channel slots (quit-crash fix)", cleared, slots);
	return snd_orig_shutdown(self);
}

/* patch the loaded dssl.dll at base: 1 done, -1 not applicable */
static int snd_patch(unsigned char *base)
{
	void **vt, *slot2 = 0;
	DWORD old;
	if (!build_is(base, SND_TIMESTAMP, SND_IMAGESIZE)) {
		logline("SOUND dssl.dll is not the build the quit-crash fix was made for: fix off");
		return -1;
	}
	vt = (void **)(base + SND_VT_RVA);
	if (!safe_read(vt + 2, &slot2, 4) || slot2 != (void *)(base + SND_SHUTDOWN_RVA)) {
		logline("SOUND dssl.dll's sound system table is not as expected (slot 2 = %p): quit-crash fix off", slot2);
		return -1;
	}
	if (!VirtualProtect(vt + 2, 4, PAGE_READWRITE, &old)) {
		logline("SOUND could not unprotect dssl.dll's table (error %lu): quit-crash fix off", GetLastError());
		return -1;
	}
	snd_base = base;
	snd_orig_shutdown = (snd_shutdown_fn)slot2;
	vt[2] = (void *)snd_w_shutdown;
	VirtualProtect(vt + 2, 4, old, &old);
	logline("SOUND quit-crash fix active (the game's own dssl.dll, patched in memory)");
	return 1;
}

/* ------------------------------------------------------------------ XAudio2 instead of DirectSound (core v25)
 * The game ships two sound back-ends behind one interface (get_soundsys_object_ptr): dssl.dll (DirectSound, the one it
 * loads) and xasl.dll (XAudio2, unused on PC; its name is in Data/internal_strings.xml next to xasl_uwp.dll). It loads
 * every plug-in (network, sound, graphics) through one delay-load slot for LoadLibraryW, VA 0x00C8DC3C: the thunk
 * 0x0040139D until the first call, LoadLibraryW itself after. With [sound] XAudio2=1 the core puts snd_load_library in
 * that slot at start-up, before the game loads its sound DLL: a path ending in dssl.dll loads xasl.dll from the same
 * folder instead (dssl.dll as usual if that fails); every other load passes through unchanged. Tried 2026-11-30 with
 * tools/frida/sound_backend.py: xasl.dll comes up with Windows' own xaudio2_9.dll behind it, the game's sound system
 * object lives in xasl.dll, the main menu ran 9 hours and the game quit without a crash. Sound only, nothing in the
 * simulation. With XAudio2 in use the DirectSound quit-crash fix above has nothing to do. */
#define SND_LOADLIB_SLOT_RVA 0x88dc3c /* the exe's delay-load slot for LoadLibraryW */
#define SND_LOADLIB_THUNK_RVA 0x139d  /* what the slot holds until its first call */
typedef HMODULE(WINAPI *snd_loadlib_fn)(LPCWSTR);
static int snd_xaudio2;               /* [sound] XAudio2 */
static int snd_on_xa;                 /* xasl.dll was loaded in place of dssl.dll */
static int snd_xa_on;                 /* XAudio2 asked for and xasl.dll there: the loader redirects */
static snd_loadlib_fn snd_loadlib;    /* the real LoadLibraryW */

/* path ends in `want` (lower case; any case in the path) as a whole file name; *at = where that name starts */
static int snd_ends_name(const WCHAR *p, const WCHAR *want, int *at)
{
	int n = lstrlenW(p), w = lstrlenW(want);
	if (n < w || (n > w && p[n - w - 1] != L'\\' && p[n - w - 1] != L'/'))
		return 0;
	for (int i = 0; i < w; i++) {
		WCHAR c = p[n - w + i];
		if (c >= L'A' && c <= L'Z')
			c = (WCHAR)(c + 32);
		if (c != want[i])
			return 0;
	}
	*at = n - w;
	return 1;
}
static int snd_ends_dssl(const WCHAR *p, int *at) { return snd_ends_name(p, L"dssl.dll", at); }

/* ------------------------------------------------------------------ DirectSound mixing rate (core v27)
 * dssl.dll sets its sound up in C_dsslsys_init_directsound (0x10004780) with IDirectMusicPerformance8::InitAudio
 * (vtable +0xB0), called at 0x10004B5A with the arguments pushed from 0x10004B46: (ppDirectMusic, ppDirectSound, hWnd,
 * 8 = DMUS_APATH_DYNAMIC_STEREO, 2 pchannels, 0x30, pParams = NULL). With no DMUS_AUDIOPARAMS DirectMusic mixes at its
 * default 22,050 Hz (measured live 2026-12-03 with tools/frida/sound_rate.py: dwSampleRate 22050, 64 voices). With
 * [sound] MixRate=<Hz> that call goes through a 14-byte stub that puts IRoN's DMUS_AUDIOPARAMS in place of the NULL
 * (dwValidData = DMUS_AUDIOPARAMS_SAMPLERATE, fInitNow = TRUE: DirectMusic sets the synthesizer up at once and writes
 * back what it chose, logged at the next pulse). 48000 was accepted live (sound plays, the same menu sounds recorded
 * identically): the game's files are ~22 kHz, so this only helps the few 44.1 kHz files and upscaled sound files.
 * The call site (6 bytes, FF 91 B0 00 00 00) becomes E8 <stub> 90; the stub: mov dword [esp+0x20], &params;
 * jmp [ecx+0xB0] (ECX still holds the performance's vtable). InitAudio is stdcall: its ret 0x20 lands on the 90.
 * Applied the moment the game loads dssl.dll (snd_load_library), before it calls its sound system's set-up. */
#define SND_INITAUDIO_PUSH_RVA 0x4b46 /* push 0 (pParams) / push 0x30 / push 2 */
#define SND_INITAUDIO_CALL_RVA 0x4b5a /* call [ecx+0xB0] */
static const char snd_push_hex[] = "6a006a306a02", snd_call_hex[] = "ff91b0000000";
static unsigned snd_mixrate;          /* [sound] MixRate: 0 = DirectMusic's default (22,050 Hz) */
static int snd_mix_state;             /* 0 off, 1 patched (waiting for the result), 2 result logged, -1 not applied */
static DWORD snd_params[10];          /* DMUS_AUDIOPARAMS: dwSize, fInitNow, dwValidData, dwFeatures, dwVoices, dwSampleRate, CLSID */
static unsigned char *snd_mix_stub;

static int bytes_are(const unsigned char *p, const char *hex);

/* 1 = the call now passes IRoN's parameters, -1 = not applied (logged) */
static int snd_mix_patch(unsigned char *base)
{
	if (!build_is(base, SND_TIMESTAMP, SND_IMAGESIZE)) {
		logline("SOUND MixRate: dssl.dll is not the build this was made for: DirectMusic's default rate");
		return -1;
	}
	unsigned char *push = base + SND_INITAUDIO_PUSH_RVA, *call = base + SND_INITAUDIO_CALL_RVA;
	if (!bytes_are(push, snd_push_hex) || !bytes_are(call, snd_call_hex)) {
		logline("SOUND MixRate: dssl.dll's sound set-up is not as expected: DirectMusic's default rate");
		return -1;
	}
	if (!snd_mix_stub) { /* built once; read-only and executable from then on */
		unsigned char *s = VirtualAlloc(0, 16, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		if (!s) {
			logline("SOUND MixRate: no memory for the stub (error %lu): DirectMusic's default rate", GetLastError());
			return -1;
		}
		s[0] = 0xC7, s[1] = 0x44, s[2] = 0x24, s[3] = 0x20; /* mov dword [esp+0x20], imm32 */
		*(DWORD **)(s + 4) = snd_params;
		s[8] = 0xFF, s[9] = 0xA1;                          /* jmp dword [ecx+0xB0] */
		*(DWORD *)(s + 10) = 0xB0;
		DWORD old;
		VirtualProtect(s, 16, PAGE_EXECUTE_READ, &old);
		FlushInstructionCache(GetCurrentProcess(), s, 16);
		snd_mix_stub = s;
	}
	snd_params[0] = 40;              /* dwSize */
	snd_params[1] = 1;               /* fInitNow: set up now and write back what was chosen */
	snd_params[2] = 4;               /* dwValidData: DMUS_AUDIOPARAMS_SAMPLERATE */
	snd_params[3] = snd_params[4] = 0;
	snd_params[5] = snd_mixrate;     /* dwSampleRate */
	for (int i = 6; i < 10; i++)
		snd_params[i] = 0;
	unsigned char b[6] = {0xE8, 0, 0, 0, 0, 0x90};
	*(int *)(b + 1) = (int)(snd_mix_stub - (call + 5));
	if (!write_code(call, b, 6)) {
		logline("SOUND MixRate: could not change dssl.dll's code (error %lu): DirectMusic's default rate", GetLastError());
		return -1;
	}
	logline("SOUND MixRate on ([sound] MixRate=%u): DirectMusic is asked for %u Hz (without it: its default 22,050 Hz)",
	        snd_mixrate, snd_mixrate);
	return 1;
}

/* at the next pulse after the set-up: what DirectMusic chose (fInitNow makes it write the parameters back) */
static void snd_mix_tick(void)
{
	if (snd_mix_state != 1 || snd_params[2] == 4)
		return; /* not patched, or InitAudio has not run yet (it rewrites dwValidData) */
	snd_mix_state = 2;
	logline("SOUND DirectMusic mixes at %lu Hz (asked %u), %lu voices", (unsigned long)snd_params[5], snd_mixrate,
	        (unsigned long)snd_params[4]);
}

static HMODULE WINAPI snd_load_library(LPCWSTR path)
{
	int at;
	if (path && !snd_xa_on && snd_mixrate && !snd_mix_state && snd_ends_dssl(path, &at)) {
		HMODULE m = snd_loadlib(path);
		if (m)
			snd_mix_state = snd_mix_patch((unsigned char *)m);
		return m;
	}
	if (path && snd_xa_on && !snd_on_xa && snd_ends_dssl(path, &at) && at < MAX_PATH - 9) {
		WCHAR xa[MAX_PATH];
		lstrcpynW(xa, path, at + 1); /* the folder part (a copy loop here would become memcpy, which this DLL lacks) */
		lstrcpyW(xa + at, L"xasl.dll");
		HMODULE m = snd_loadlib(xa);
		if (m) {
			snd_on_xa = 1;
			logline("SOUND XAudio2: the game's sound runs on its own xasl.dll (XAudio2) instead of dssl.dll (DirectSound)");
			return m;
		}
		logline("SOUND XAudio2: xasl.dll could not be loaded (error %lu): the game's dssl.dll as usual", GetLastError());
	}
	HMODULE m = snd_loadlib(path);
	if (m && path && (uis_need_d3d || gfx_need_d3d || dl_need_d3d) && snd_ends_name(path, L"d3dgl.dll", &at)) {
		if (uis_need_d3d)
			uis_d3d_loaded(m); /* the interface size: before the game creates its window */
		if (gfx_need_d3d)
			gfx_d3d_loaded(m); /* [display] Graphics: d3dgl's checks */
		if (dl_need_d3d)
			dl_d3d_loaded(m); /* [display] DriverRestart */
	}
	return m;
}

/* at start-up, before the game loads its sound DLL: 1 = the slot now holds snd_load_library */
static int snd_switch_init(void)
{
	char xa[MAX_PATH];
	int use_xa = 0;
	if (snd_mixrate && (snd_mixrate < 11025 || snd_mixrate > 96000)) {
		logline("SOUND MixRate=%u is outside 11025..96000: DirectMusic's default rate", snd_mixrate);
		snd_mixrate = 0;
	}
	if (snd_xaudio2) {
		lstrcpyA(xa, dir), lstrcatA(xa, "xasl.dll");
		if (GetFileAttributesA(xa) == INVALID_FILE_ATTRIBUTES) {
			logline("SOUND XAudio2: there is no xasl.dll in the game folder: DirectSound as usual");
		} else {
			use_xa = 1;
			if (snd_mixrate) {
				logline("SOUND MixRate is for DirectSound (dssl.dll): with XAudio2 it has nothing to do");
				snd_mixrate = 0;
			}
		}
	}
	if (!use_xa && !snd_mixrate && !uis_need_d3d && !gfx_need_d3d && !dl_need_d3d)
		return 0;
	if ((use_xa || snd_mixrate) && (GetModuleHandleA("dssl.dll") || GetModuleHandleA("xasl.dll"))) {
		logline("SOUND %s: the game had loaded its sound DLL already: from the next start", use_xa ? "XAudio2" : "MixRate");
		return 0;
	}
	HMODULE k32 = GetModuleHandleA("kernel32.dll"), kb = GetModuleHandleA("kernelbase.dll");
	void *ll1 = k32 ? (void *)GetProcAddress(k32, "LoadLibraryW") : 0, *ll2 = kb ? (void *)GetProcAddress(kb, "LoadLibraryW") : 0;
	void **slot = (void **)(exe_base + SND_LOADLIB_SLOT_RVA), *cur = 0;
	if (!ll1 || !safe_read(slot, &cur, 4) || !(cur == exe_base + SND_LOADLIB_THUNK_RVA || cur == ll1 || (ll2 && cur == ll2))) {
		logline("SOUND XAudio2: the game's library loader is not what was expected (%p): DirectSound as usual", cur);
		return 0;
	}
	snd_loadlib = (snd_loadlib_fn)ll1;
	void *fn = (void *)snd_load_library;
	if (!write_code((unsigned char *)slot, (const unsigned char *)&fn, 4)) {
		logline("SOUND XAudio2: could not change the game's library loader (error %lu): DirectSound as usual", GetLastError());
		return 0;
	}
	snd_xa_on = use_xa;
	if (use_xa)
		logline("SOUND XAudio2 on ([sound] XAudio2=1): the game loads its own xasl.dll in place of dssl.dll");
	return 1;
}

/* every check_pulse until decided: the game loads dssl.dll at start-up, long before anyone quits */
static void snd_tick(void)
{
	snd_mix_tick();
	if (snd_state)
		return;
	if (snd_on_xa) {
		logline("SOUND the game's sound runs on XAudio2 (xasl.dll): the DirectSound quit-crash fix has nothing to do");
		snd_state = -1;
		return;
	}
	HMODULE m = GetModuleHandleA("dssl.dll");
	if (!m)
		return;
	if (GetModuleHandleA("dssl_orig.dll")) { /* an older RoN-Fix stand-in got loaded: it applies the fix itself */
		logline("SOUND the older RoN-Fix sound stand-in is in use (it applies the quit-crash fix itself)");
		snd_state = -1;
		return;
	}
	snd_state = snd_patch((unsigned char *)m);
}

/* PE timestamp + image size of a file on disk */
static int snd_file_build(const char *path, DWORD *stamp, DWORD *size)
{
	unsigned char h[0x400];
	DWORD got = 0;
	HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	ReadFile(f, h, sizeof h, &got, NULL);
	CloseHandle(f);
	DWORD pe = got >= 0x40 ? *(DWORD *)(h + 0x3c) : 0;
	if (pe < 0x40 || pe + 0x58 > got || h[pe] != 'P' || h[pe + 1] != 'E')
		return 0;
	*stamp = *(DWORD *)(h + pe + 8);
	*size = *(DWORD *)(h + pe + 0x50);
	return 1;
}

/* at start-up, before the game loads dssl.dll: stand-in dssl.dll + original dssl_orig.dll -> the original back */
static void snd_migrate(void)
{
	char cur[MAX_PATH], orig[MAX_PATH], keep[MAX_PATH];
	DWORD st = 0, sz = 0;
	if (GetModuleHandleA("dssl.dll"))
		return; /* loaded already: next start */
	lstrcpyA(cur, dir), lstrcatA(cur, "dssl.dll");
	lstrcpyA(orig, dir), lstrcatA(orig, "dssl_orig.dll");
	lstrcpyA(keep, dir), lstrcatA(keep, "ronfix\\previous\\dssl-standin.dll");
	if (GetFileAttributesA(orig) == INVALID_FILE_ATTRIBUTES)
		return; /* nothing to move back */
	if (!snd_file_build(orig, &st, &sz) || st != SND_TIMESTAMP || sz != SND_IMAGESIZE) {
		logline("SOUND dssl_orig.dll is not the game's dssl.dll build RoN-Fix knows: left as it is");
		return;
	}
	if (snd_file_build(cur, &st, &sz) && st == SND_TIMESTAMP && sz == SND_IMAGESIZE) {
		DeleteFileA(orig); /* the original is in place already; the spare copy is not needed */
		return;
	}
	char prev[MAX_PATH];
	lstrcpyA(prev, dir), lstrcatA(prev, "ronfix");
	CreateDirectoryA(prev, NULL);
	lstrcatA(prev, "\\previous");
	CreateDirectoryA(prev, NULL);
	if (GetFileAttributesA(cur) != INVALID_FILE_ATTRIBUTES && !MoveFileExA(cur, keep, MOVEFILE_REPLACE_EXISTING)) {
		logline("SOUND could not move the old sound stand-in aside (error %lu): it stays for now", GetLastError());
		return;
	}
	if (!MoveFileExA(orig, cur, MOVEFILE_REPLACE_EXISTING)) {
		DWORD e = GetLastError();
		MoveFileExA(keep, cur, MOVEFILE_REPLACE_EXISTING); /* put the stand-in back: the game needs a dssl.dll */
		logline("SOUND could not put the game's own dssl.dll back (error %lu): the old stand-in stays for now", e);
		return;
	}
	logline("SOUND the game's own dssl.dll is back (the old RoN-Fix stand-in is in ronfix\\previous); the quit-crash fix now runs in memory");
}

/* Windows' Smart App Control: 0 off, 1 on, 2 evaluation, -1 not readable (older Windows) */
static int sac_state(void)
{
	typedef LONG(WINAPI * reg_get_fn)(HKEY, const char *, const char *, DWORD, DWORD *, void *, DWORD *);
	HMODULE adv = GetModuleHandleA("advapi32.dll");
	reg_get_fn get = adv ? (reg_get_fn)GetProcAddress(adv, "RegGetValueA") : 0;
	DWORD v = 0, n = sizeof v;
	if (!get || get(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\CI\\Policy", "VerifiedAndReputablePolicyState",
	                0x00000010 /* RRF_RT_REG_DWORD */, NULL, &v, &n) != 0)
		return -1;
	return (int)v;
}

static void sac_log(void)
{
	int s = sac_state();
	logline("Windows Smart App Control: %s", s == 0 ? "off" : s == 1 ? "ON (it can refuse unsigned RoN-Fix files)"
	                                       : s == 2 ? "evaluation mode (it watches, does not refuse yet)"
	                                                : "not reported (older Windows)");
}
