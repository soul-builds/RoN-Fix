/* driverlost.c: Windows restarted the graphics driver, or took the graphics card away, while the game ran.
 * reverse/driver-restart.md. [display] DriverRestart=1.
 *
 * The game never makes a new Direct3D device, throws away Present's answer and, at the next call that reports a failure,
 * shows an error box and ends (or sits in it while the others wait). The picture cannot be brought back. The match can:
 * the game already runs a match without drawing while its window is in the background. So once the device is gone:
 *   - SGLSys::is_window_active says "no": Game::loop_render takes the game's own no-drawing path (turns, sound, network);
 *   - D3D11GLSys::begin_scene fails: the other drawing loops (menus, pop-ups) draw nothing either;
 *   - every Direct3D call of the renderer is still answered, in one place (driverlost_d3d.c): creations succeed with
 *     stand-ins, Map gives scratch memory, the rest does nothing, so the game's loading of pictures goes on as ever;
 *   - the renderer's error box (Error::report) stays shut;
 *   - the player is told, once. OK finishes the match recording through the game's own function and ends the game.
 * Drawing only, on this PC only: nothing of the simulation is read or written, so other players need nothing.
 * With the device alive every hook passes straight through. The hooks are set in d3dgl.dll, the known build, checked byte
 * for byte before the first write; anything else and nothing is changed. */

#define DL_TS 0x667485A4u
#define DL_IMG 0x116000u
#define DL_VT 0xE5084            /* D3D11GLSys::vftable */
#define DL_VT_ACTIVE 0x48        /* SGLSys::is_window_active */
#define DL_VT_BEGIN 0x11C        /* D3D11GLSys::begin_scene */
#define DL_ACTIVE 0xC530
#define DL_BEGIN 0x20C60
#define DL_REPORT 0xAEAF0        /* Error::report, thiscall, six arguments */
#define DL_SYS 0xFB3A0           /* D3D11GLSys *d3d_sys */
#define DL_SYS_DEVICE 0x478      /* ID3D11Device * */
#define DL_DEV_REASON 39         /* ID3D11Device::GetDeviceRemovedReason */
#define DL_NO_SCENE 7            /* what end_scene answers without a device; not 0x26, which makes the game call restore_device */
#define DL_RVA_REC_CLOSE 0x553990 /* exe: RecordGame::close(void) */
#define DL_RVA_REC 0xA8F7A8       /* exe: RecordGame record_game */

static int dl_on;                 /* [display] DriverRestart */
static int dl_need_d3d;           /* the game's LoadLibraryW hook reports d3dgl.dll (soundfix.c) */
static unsigned char *dl_d3d;     /* d3dgl.dll once patched */
static volatile LONG dl_told, dl_quit;

typedef long(__stdcall *dl_reason_fn)(void *);
typedef int(THISCALL *dl_this_fn)(void *);
typedef int(THISCALL *dl_report_fn)(void *, int, void *, int, void *, unsigned char *, int);
static dl_this_fn dl_active_orig, dl_begin_orig;
static dl_report_fn dl_report_orig;

#include "driverlost_d3d.c"

static DWORD WINAPI dl_tell_thread(void *unused)
{
	(void)unused;
	MessageBoxW(0,
	            L"Windows restarted the graphics driver, and the game cannot draw its picture any more.\n\n"
	            L"A match you are in goes on for the other players as long as this window is open.\n\n"
	            L"OK closes the game.",
	            L"IRoN", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST | MB_SYSTEMMODAL);
	InterlockedExchange(&dl_quit, 1); /* the game's own thread finishes the recording and ends */
	Sleep(5000);
	TerminateProcess(GetCurrentProcess(), 0); /* it never came by: end anyway */
	return 0;
}
static void dl_tell_default(void)
{
	HANDLE t = CreateThread(0, 0, dl_tell_thread, 0, 0, 0);
	if (t)
		CloseHandle(t);
}
static void (*dl_tell)(void) = dl_tell_default;

static void dl_end_default(void)
{
	unsigned char *f = exe_base ? exe_base + DL_RVA_REC_CLOSE : 0;
	if (exe_ok && f && bytes_are(f, "56518bf1e8")) {
		((dl_this_fn)f)(exe_base + DL_RVA_REC);
		logline("graphics driver restart: the match recording is closed, the game ends");
	}
	TerminateProcess(GetCurrentProcess(), 0);
}
static void (*dl_end)(void) = dl_end_default;

/* 1 = the renderer's device is gone */
static int dl_lost(void)
{
	unsigned char *sys, *dev;
	if (!dl_d3d)
		return 0;
	sys = *(unsigned char **)(dl_d3d + DL_SYS);
	dev = sys ? *(unsigned char **)(sys + DL_SYS_DEVICE) : 0;
	if (!dev)
		return 0;
	dl_watch(sys);
	if (dev == dl_dead)
		return 1;
	long hr = ((dl_reason_fn)(*(void ***)dev)[DL_DEV_REASON])(dev);
	if (hr == 0)
		return 0;
	static volatile LONG muting; /* the game may load pictures on a thread of its own */
	while (InterlockedExchange(&muting, 1))
		Sleep(0);
	dl_mute(sys); /* first: whoever sees the device as gone finds everything answering */
	dl_dead = dev;
	InterlockedExchange(&muting, 0);
	logline("graphics driver restart: the graphics device is gone (0x%08lx). The game goes on without drawing; no error box", (unsigned long)hr);
	if (!InterlockedExchange(&dl_told, 1))
		dl_tell();
	return 1;
}

static int THISCALL dl_active(void *self)
{
	if (dl_lost()) {
		if (dl_quit)
			dl_end();
		return 0;
	}
	return dl_active_orig(self);
}
static int THISCALL dl_begin(void *self)
{
	if (dl_lost()) {
		if (dl_quit)
			dl_end();
		return DL_NO_SCENE;
	}
	return dl_begin_orig(self);
}
static int THISCALL dl_report(void *self, int a, void *b, int c, void *d, unsigned char *ignore, int level)
{
	if (dl_lost())
		return 0; /* "go on": every caller then leaves out what needed the device */
	return dl_report_orig(self, a, b, c, d, ignore, level);
}
/* the first n bytes of f (no relative address in them) run in a small block of their own, then f + n */
static void *dl_trampoline(unsigned char *f, unsigned n)
{
	unsigned char *t = VirtualAlloc(0, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!t)
		return 0;
	for (unsigned i = 0; i < n; i++)
		t[i] = ((volatile unsigned char *)f)[i];
	t[n] = 0xE9;
	*(int *)(t + n + 1) = (int)((f + n) - (t + n + 5));
	FlushInstructionCache(GetCurrentProcess(), t, 32);
	return t;
}

/* 1 = patched; 0 = d3dgl is not as expected, nothing changed; -1 = a write failed */
static int dl_patch(unsigned char *b)
{
	if (!build_is(b, DL_TS, DL_IMG))
		return 0;
	unsigned char *active = b + DL_ACTIVE, *begin = b + DL_BEGIN, *report = b + DL_REPORT;
	void **s_active = (void **)(b + DL_VT + DL_VT_ACTIVE), **s_begin = (void **)(b + DL_VT + DL_VT_BEGIN);
	if (*s_active != active || *s_begin != begin || !bytes_are(begin, "558bec83ec14a1") || !bytes_are(report, "558bec6aff68") ||
	    active[0] != 0xA1 || active[5] != 0xC3)
		return 0;
	dl_active_orig = (dl_this_fn)active, dl_begin_orig = (dl_this_fn)begin;
	dl_report_orig = (dl_report_fn)dl_trampoline(report, 5);
	if (!dl_report_orig)
		return -1;
	dl_d3d = b;
	void *fa = (void *)dl_active, *fb = (void *)dl_begin;
	/* the window flag last: without it the others change nothing that matters */
	if (!write_code((unsigned char *)s_begin, (const unsigned char *)&fb, 4) || !write_jmp(report, (void *)dl_report, 5) ||
	    !write_code((unsigned char *)s_active, (const unsigned char *)&fa, 4))
		return -1;
	return 1;
}

static void dl_d3d_loaded(HMODULE m)
{
	if (!dl_on || dl_d3d)
		return;
	int r = dl_patch((unsigned char *)m);
	logline(r == 1   ? "graphics driver restart: covered, the match goes on without drawing ([display] DriverRestart=1)"
	        : r == 0 ? "graphics driver restart: NOT covered, d3dgl.dll is not the known build"
	                 : "graphics driver restart: NOT covered, d3dgl.dll could not be written");
}

/* at the core's start-up: the setting; d3dgl's checks as it loads */
static void dl_init(const char *ini)
{
	dl_on = (int)GetPrivateProfileIntA("display", "DriverRestart", 1, ini);
	if (!dl_on) {
		logline("graphics driver restart: off ([display] DriverRestart=0)");
		return;
	}
	HMODULE d = GetModuleHandleA("d3dgl.dll");
	if (d)
		dl_d3d_loaded(d);
	else
		dl_need_d3d = 1;
}
