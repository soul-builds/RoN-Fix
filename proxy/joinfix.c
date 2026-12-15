/* ------------------------------------------------------------------ failed join: no players left behind (core v30)
 * Included by netproxy.c after ghostroom.c. reverse/lobby-start-network.md, "Joining another player's ghost room"
 * (user's report 2026-12-09: unable to join, then grey in the next room until he rejoined).
 *
 * The bug is a missing return in CrossplayProxy.dll. HandlePFLobbyJoined::<lambda_1>(bool ok, const std::string &msg)
 * (CP 0x10017d30, called only from its thunk at 0x10024ed8) gets the result of joining the room's Party network:
 *   - ok: 0x10017d72 jumps to the success block at 0x10017ee0 (a LobbyDTO from CP's lobby model, the game's success
 *     callback = OnLobbyJoined(success), which adds every member to CrossplayNetLib's player list).
 *   - not ok: "Failed to join Party network " + msg, hr 0x8000ffff, the game's error callback (the game leaves the
 *     room's PlayFab lobby) ... and then BOTH ends of that branch (the jb at 0x10017ea7, the fall-through after the
 *     string free at 0x10017edd) run on into the success block. So the game also gets "joined", and the room's
 *     players are added to the list of a game that has already left the room.
 * Nothing removes them: the leave's completion is a no-op and CrossplayProxy reports a player as gone only when his
 * Party endpoint goes, which these never had. In the next room the game keeps waiting for a data connection with
 * them ("SetupWin::check_local_connected / Could not form data connection with X"), never sends ready, and this PC
 * stays grey until it leaves. One leftover in a full room would also overflow the 8-entry list (OnPlayerJoined has
 * no bound check before its INT3). Seen 4 times in the logs, always this fall-through (2026-12-09 x2, a core v25
 * run, another player's log).
 *
 * The fix adds the return. The success block's first instruction (0x10017ee0: lea ecx,[edi+0x368], 6 bytes; only
 * the three jumps above reach it) becomes "jmp jf_thunk; nop". jf_thunk tests ok itself ([ebp+8], the same byte the
 * function tested at 0x10017d5f; nothing in the function writes it): ok -> the lea, back at 0x10017ee6; not ok ->
 * the function's own end at 0x10017fab (SEH frame back, pops, cookie check, ret 0x10). By then the failure branch has
 * freed its two strings and set the unwind state to -1; the shared_ptr release at 0x10017f83 is skipped on purpose
 * (on the failure path [ebp-0x18] still holds the error callback, not a control block). A failed join then ends like
 * the game's other join failures (room full, missing network descriptor), which call only the error callback.
 *
 * Applied once at start-up when CrossplayProxy.dll is the known build and every checked byte is as expected (the jump
 * in, the end of the failure branch, the site, the function's end); otherwise nothing is written and the reason is
 * logged. [lobby] JoinFix=1 (0 = off). */

#define JF_TEST_RVA 0x17d5f  /* cmpb $0,8(%ebp) ... jne 0x10017ee0 */
#define JF_JB_RVA 0x17ea4    /* cmp ecx,8 ; jb 0x10017ee0 */
#define JF_TAIL_RVA 0x17ed6  /* push ecx ; push edx ; call delete ; add esp,8 ; [site] lea ecx,[edi+0x368] ; call */
#define JF_SITE_RVA 0x17ee0
#define JF_BACK_RVA 0x17ee6
#define JF_RET_RVA 0x17fab   /* the function's end */
#define JF_RET2_RVA 0x17fc2  /* mov esp,ebp ; pop ebp ; ret 0x10 */
static const char jf_test_bytes[] = "807d08008b45108b750c894590"; /* 0x17d5f: cmpb $0,8(%ebp); mov eax,[ebp+0x10]; ... */
static const char jf_jne_bytes[] = "0f8568010000";               /* 0x17d72: jne +0x168 = 0x10017ee0 */
static const char jf_jb_bytes[] = "83f9087237";                  /* 0x17ea4 */
static const char jf_tail_bytes[] = "5152e8e9e5060083c408";       /* 0x17ed6 */
static const char jf_site_off[] = "8d8f68030000e865c1feff";       /* 0x17ee0 lea ecx,[edi+0x368]; call 0x10004050 */
static const char jf_ret_bytes[] = "8b4df464890d00000000595f5e8b4df033cde8"; /* 0x17fab */
static const char jf_ret2_bytes[] = "8be55dc21000";               /* 0x17fc2 */

void *jf_back __asm__("jf_back");
void *jf_ret __asm__("jf_ret");
volatile LONG jf_fails __asm__("jf_fails");
static int jf_enabled = 1;
static LONG jf_logged;

/* entered from 0x10017ee0 with the function's frame (ebp) and registers as they are there */
__attribute__((naked, used)) static void jf_thunk(void)
{
	__asm__ volatile(
		"cmpb $0, 8(%ebp)\n\t"
		"je 1f\n\t"
		"leal 0x368(%edi), %ecx\n\t"
		"jmp *jf_back\n"
		"1:\n\t"
		"lock\n\t"
		"incl jf_fails\n\t"
		"jmp *jf_ret\n");
}

/* 1 = written now, 2 = already there, 0 = other code there (nothing written), -1 = could not write, -3 = off */
static int jf_install_at(unsigned char *cp)
{
	if (!jf_enabled)
		return -3;
	unsigned char *site = cp + JF_SITE_RVA;
	if (!bytes_are(cp + JF_TEST_RVA, jf_test_bytes) || !bytes_are(cp + JF_TEST_RVA + 0x13, jf_jne_bytes) ||
	    !bytes_are(cp + JF_JB_RVA, jf_jb_bytes) || !bytes_are(cp + JF_TAIL_RVA, jf_tail_bytes) ||
	    !bytes_are(cp + JF_RET_RVA, jf_ret_bytes) || !bytes_are(cp + JF_RET2_RVA, jf_ret2_bytes))
		return 0;
	jf_back = cp + JF_BACK_RVA;
	jf_ret = cp + JF_RET_RVA;
	if (site[0] == 0xE9 && site + 5 + *(int *)(site + 1) == (unsigned char *)(void *)jf_thunk && site[5] == 0x90 &&
	    bytes_are(site + 6, jf_site_off + 12))
		return 2;
	if (!bytes_are(site, jf_site_off))
		return 0;
	unsigned char b[6] = {0xE9, 0, 0, 0, 0, 0x90};
	*(int *)(b + 1) = (int)((unsigned char *)(void *)jf_thunk - (site + 5));
	return write_code(site, b, 6) ? 1 : -1;
}

static void jf_install(void)
{
	if (!jf_enabled) {
		logline("failed-join fix off ([lobby] JoinFix=0)");
		return;
	}
	unsigned char *cp = (unsigned char *)GetModuleHandleA("CrossplayProxy.dll");
	int r = !cp ? -2 : !build_is(cp, CP_TIMESTAMP, CP_IMAGESIZE) ? -4 : jf_install_at(cp);
	if (r > 0)
		logline("failed-join fix on: when the network of a room cannot be joined, the room's players are no longer added to this "
		        "PC's player list (no grey slot in the next room) ([lobby] JoinFix=1)");
	else
		logline("failed-join fix NOT possible: %s", r == -2 ? "CrossplayProxy.dll not loaded" : r == -4 ? "CrossplayProxy.dll is an unknown build"
		                                           : r == -1 ? "the code could not be written" : "unexpected code in CrossplayProxy.dll");
}

/* every lobby tick (main thread): one line per failed join the fix stopped */
static void jf_tick(void)
{
	LONG n = jf_fails;
	if (n == jf_logged)
		return;
	jf_logged = n;
	logline("LOBBY join failed: the room's network could not be joined; IRoN kept CrossplayProxy from adding the room's players "
	        "anyway (failed-join fix, %ld this game run)", (long)n);
}
