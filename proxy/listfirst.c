/* The list of online rooms at once instead of after six seconds (core v36, 2026-12-24). Included by netproxy.c after autosend.c.
 *
 * CrossplayProxy sends searches for rooms and joins of the lobby's chat through one queue (its object at CP +0xC4430) with a pause of six seconds
 * after each: the timer's callback (CP 0x10023020) takes the front, does it, and notes "not before now + pause". Opening the online screen joins the
 * chat (GameSpyGroup::pre_modal, the call at 0x0097014E) and asks for the rooms a moment later, so the list always waits out the chat's pause.
 * Here that one pause is left out: the call in the exe says that the next request is the chat of a screen just opened, and the callback's
 * multiplication (pause in seconds x 1e9, the call at CP 0x100230CA) then answers 0, once. The order stays the game's: the chat, then the rooms, and
 * six seconds after those. At most once in LQ_APART, so a minute never has more than two requests above the game's own number.
 * (The first try asked for the rooms before the chat. Whoever hosted within six seconds then left a chat not joined yet, with an empty lobby
 * handle: tools/rooms/hasty.py found it the same evening.) [lobby] ListFirst=1; 0 = the game's pause. */

#define LQ_QUEUE 0xc4430     /* [1] cells, [2] their number, [3] first, [4] how many wait, [6] [7] the pause in seconds, [8] [9] not before */
#define LQ_READ 0x230bd      /* push 0; push 1000000000; push [edi+1c]; push [edi+18]; call _allmul; add eax,[esi]; adc edx,[esi+4]; cmp [edi+10],0; mov [edi+20],eax; mov [edi+24],edx */
#define LQ_SET 0x13695       /* mov dword [queue + 18], 6 */
#define LQ_APART 30000

typedef void(THISCALL *lq_this_fn)(void *);
static lq_this_fn lq_join;
static volatile unsigned *lq_queue;
static volatile int lq_skip; /* the next pause is left out */
static DWORD lq_last;
static int lq_logged;

/* in place of the C runtime's 64-bit product: the four halves on the stack, taken off by the callee, the product in edx:eax */
static unsigned long long __stdcall lq_pause(unsigned lo, unsigned hi, unsigned by, unsigned by_hi)
{
	if (lq_skip) {
		lq_skip = 0;
		return 0;
	}
	return (unsigned long long)lo * by + ((unsigned long long)(lo * by_hi + hi * by) << 32);
}
static void THISCALL lq_open(void *group)
{
	DWORD now = GetTickCount();
	int quick = lq_queue && lq_queue[6] == 6 && !lq_queue[7] && !lq_queue[4] && (!lq_last || now - lq_last >= LQ_APART);
	if (quick)
		lq_skip = 1;
	lq_join(group);
	if (quick && !lq_queue[4]) /* it had nothing to join */
		quick = lq_skip = 0;
	if (quick) {
		lq_last = now ? now : 1;
		if (lq_logged++ < 5)
			logline("LOBBY the list of rooms follows the chat without the pause");
	}
}

/* 1 = in place, 0 = other code there (nothing written), -1 = could not write */
static int lq_install_at(unsigned char *cp)
{
	unsigned char *call = LF_EX(0x0097014e), *read = cp + LQ_READ, *mul = read + 13;
	int rel;
	if (!bytes_are(call, "e8edb8ffff") || !bytes_are(read, "6a006800ca9a3bff771cff7718e801400600") || !bytes_are(read + 18, "0306135604837f10008947208957247440") ||
	    !bytes_are(cp + LQ_SET, "c705") || *(int *)(cp + LQ_SET + 2) != (int)(cp + LQ_QUEUE + 0x18) || *(int *)(cp + LQ_SET + 6) != 6)
		return 0;
	lq_join = (lq_this_fn)LF_EX(0x0096ba40);
	lq_queue = (volatile unsigned *)(cp + LQ_QUEUE);
	rel = (int)((unsigned char *)lq_pause - (mul + 5)); /* first the product, which without lq_skip is the same as before */
	if (!write_code(mul + 1, (const unsigned char *)&rel, 4))
		return -1;
	rel = (int)((unsigned char *)lq_open - (call + 5));
	return write_code(call + 1, (const unsigned char *)&rel, 4) ? 1 : -1;
}
static void lq_install(const char *ini)
{
	unsigned char *cp = (unsigned char *)GetModuleHandleA("CrossplayProxy.dll");
	if (!exe_ok || (int)GetPrivateProfileIntA("lobby", "ListFirst", 1, ini) != 1)
		return;
	int r = !cp ? -2 : !build_is(cp, CP_TIMESTAMP, CP_IMAGESIZE) ? -4 : lq_install_at(cp);
	logline(r > 0 ? "LOBBY the list of rooms comes at once when the online screen opens ([lobby] ListFirst=1)"
	              : "LOBBY the list of rooms comes after six seconds, as in the game: the online part is not as expected (%d)", r);
}
