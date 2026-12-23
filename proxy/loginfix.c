/* ------------------------------------------------------------------ a late login error no longer crashes the game
 * Included by netproxy.c after joinfix.c. How it was found and measured: reverse/login-crash.md (2026-12-21).
 *
 * Opening the Multiplayer menu without a login runs C_crossplay_connect_wait_loop (0x59E2F0): a window, and a function
 * called again and again that starts the login once (0x45A3B0). The login's error callback gets a plain pointer to a text
 * on that function's own stack (the capture at 0x45A465), and the function returns at the first error or once the service is
 * connected. The callback lives on: Steam's ticket object ([0xED9B64]) keeps the callbacks of the last request, and its
 * handler (0xA2C120) runs them for EVERY ticket message Steam sends, asked for or not. Such an extra message logs in a second
 * time with the old callbacks, and if that login fails, the error text is written through the dead pointer: a crash
 * (VCRUNTIME140's memcpy, called from 0x4205A3 / 0x45BE06 / 0x45B11E), or 58 bytes written over something else.
 *
 * What IRoN does, two things:
 *   - The callback gets a number instead of the pointer. IRoN knows which wait the number belongs to and passes the text on
 *     only while that wait is still running; the last use of a number is its wait's end.
 *   - A ticket message nobody asked for is ignored while the game is logged in or logging in: all it could do is log in a
 *     second time, and take the login down if that fails. Without a login it goes on as before (it may get the game online).
 *
 * Applied at start-up only if every piece of code is as expected, otherwise nothing is changed and the reason is logged.
 * [lobby] LoginFix=1 (0 = off). Only this PC's own game; nothing is sent. */

#define LG_TABLE 0xB3ED00u /* the callback's class; its slot +8 is the call */
#define LG_CALL 0x45B110u  /* the call: this+4 = the captured pointer */

static int lg_enabled = 1;
static unsigned char *lg_at(unsigned va) { return exe_base + (va - 0x400000u); }
static void *lg_wait_orig, *lg_start_orig;
static void(THISCALL *lg_error_orig)(void *impl, void *text);
static void(THISCALL *lg_ticket_orig)(void *auth, const int *msg);
static int (*lg_state)(void); /* the online service: 0 no login, 1 logging in, 2 connected */
static void *lg_text;         /* the text of the wait that is running and has started a login; 0 = none */
static unsigned lg_number;    /* that login's number: odd, never an address the game could mean */
static int lg_waiting;

static int lg_service_state(void)
{
	void **svc = (*(void **(__cdecl **)(void))lg_at(0xAC503C))(); /* Crossplay::Service() */
	return svc ? ((int(THISCALL *)(void *))(*(void ***)svc)[0x1C / 4])(svc) : 0;
}
/* the wait (call at 0x59E172): whatever it started, its text is gone when it returns */
static void THISCALL lg_wait(void *menu)
{
	void *text = lg_text;
	unsigned number = lg_number;
	lg_text = 0, lg_waiting++;
	((void(THISCALL *)(void *))lg_wait_orig)(menu);
	lg_waiting--;
	lg_text = text, lg_number = number;
}
/* the wait starts a login (call at 0x45A4B1) with its two callbacks, each a std::function (its object is named at +0x24) */
static void __stdcall lg_start(void *ok, unsigned char *error)
{
	static unsigned last;
	void **impl = *(void ***)(error + 0x24);
	if (lg_waiting && impl && impl[0] == (void *)lg_at(LG_TABLE)) {
		lg_text = impl[1];
		lg_number = last = (last + 2) | 1;
		impl[1] = (void *)(UINT_PTR)lg_number;
	}
	((void(__stdcall *)(void *, void *))lg_start_orig)(ok, error);
}
/* the error callback (slot +8): copies of it carry the number */
static void THISCALL lg_error(void **impl, void *text)
{
	if (lg_text && (unsigned)(UINT_PTR)impl[1] == lg_number) {
		void *real[2] = {impl[0], lg_text};
		lg_error_orig(real, text);
		return;
	}
	logline("LOGIN a login failed after the game had stopped waiting for it: the late error is dropped (the game would have written it "
	        "into memory that is in use for something else, a crash)");
}
/* Steam's ticket message (the jump at 0x4F6F37); auth+0x3C = a request is under way */
static void THISCALL lg_ticket(unsigned char *auth, const int *msg)
{
	if (!auth[0x3C] && lg_state() != 0) {
		logline("LOGIN Steam sent a login ticket nobody had asked for: ignored, the game is logged in or logging in already");
		return;
	}
	lg_ticket_orig(auth, msg);
}

static int lg_code(void)
{
	static const struct { unsigned va; const char *hex; } b[] = {
		{ 0x59E2F0, "558bec6aff68" }, { 0x59E172, "e879010000" }, { 0x59E860, "558bec6aff68" },
		{ 0x45A438, "8b4610" }, { 0x45A45E, "c745c8" }, { 0x45A465, "8945cc" }, { 0x45A4AA, "8bc1508d45a050e8" },
		{ LG_CALL, "558bec8b550883c104e8820c00005dc20400" }, { 0x4F6F30, "558bec83c1e05de9" }, { 0xA2C120, "558bec8b4508c6413c0083780401" },
	};
	for (unsigned i = 0; i < sizeof b / sizeof *b; i++)
		if (!readable(lg_at(b[i].va), 20) || !bytes_are(lg_at(b[i].va), b[i].hex))
			return 0;
	unsigned char *j = lg_at(0x4F6F37), *c = lg_at(0x45A4B1);
	return *(void **)lg_at(0x45A461) == (void *)lg_at(LG_TABLE) && *(void **)lg_at(LG_TABLE + 8) == (void *)lg_at(LG_CALL) &&
	       j + 5 + *(int *)(j + 1) == lg_at(0xA2C120) && c + 5 + *(int *)(c + 1) == lg_at(0x59E860);
}
/* 1 = done, 0 = other code (nothing changed), -1 = could not write */
static int lg_install_at(void)
{
	if (!lg_code())
		return 0;
	unsigned char *j = lg_at(0x4F6F37);
	int to = (int)((unsigned char *)(void *)lg_ticket - (j + 5));
	void *ours = (void *)lg_error, *was = (void *)lg_at(LG_CALL);
	lg_error_orig = (void *)lg_at(LG_CALL), lg_ticket_orig = (void *)lg_at(0xA2C120);
	if (!write_code(j + 1, (const unsigned char *)&to, 4) || !write_code(lg_at(LG_TABLE + 8), (const unsigned char *)&ours, 4))
		return -1;
	if (patch_call(0x19E172, 0x19E2F0, (void *)lg_wait, &lg_wait_orig) && patch_call(0x5A4B1, 0x19E860, (void *)lg_start, &lg_start_orig))
		return 1;
	write_code(lg_at(LG_TABLE + 8), (const unsigned char *)&was, 4); /* without the numbers every error would be dropped */
	return -1;
}
static void lg_install(void)
{
	if (!lg_enabled) {
		logline("late-login fix off ([lobby] LoginFix=0)");
		return;
	}
	lg_state = lg_service_state;
	int r = lg_install_at();
	if (r == 1)
		logline("late-login fix on: a login error that comes when the game no longer waits for it is dropped instead of crashing the "
		        "game ([lobby] LoginFix=1)");
	else
		logline("late-login fix NOT possible: %s", r ? "the code could not be written" : "unexpected code in the game");
}
