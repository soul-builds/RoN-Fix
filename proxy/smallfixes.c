/* ------------------------------------------------------------------ three faults of the original game with orders, one with loading (core v36)
 * Included by netproxy.c. How each was found and what stays open: reverse/small-fixes.md.
 * None of them needs the other players to have IRoN, so none is part of the gameplay fixes' number.
 *
 * 1. The units that obey are not the ones that are chosen (IRON-37; [match] GroupOrders=1). An order names its units once; the next order to the same
 *    units only says "the same as before". CommandPackage::add_group 0x94BB60 writes down which units it named BEFORE it looks whether they still fit into
 *    this turn's package (512 bytes, about 250 units). When they do not fit, the order is lost, and the next click on the same units says "the same as
 *    before" although nobody has heard of them: the units of the order before obey. Now a group that was not sent is not written down, and the next click
 *    names its units in full. The order that did not fit stays lost, as in the game. Only what this PC sends changes, and any game can send it.
 *
 * 2. A rally point that only one PC takes away (IRON-38; [match] GatherPoint=1). "Gather" to chosen cities (Group::action_city_gather 0x701780) runs on every PC
 *    and does something with the finished cities of the group only. But when no city has a building of the wanted kind, the PC of the player who gave the
 *    order also takes the rally point from the LAST building of the group (0x701ADB), whatever it is: a barracks chosen with the city has its rally point on
 *    every PC but one, and the match goes out of sync. Now the order names only the finished cities, as if the player had chosen just these: the last one is
 *    a city then, whose rally point every PC has taken already. The other buildings have no part in the order anyway. Because the order itself is
 *    harmless, its recording is too, on every PC, with IRoN or without. Only orders of this PC's player change, to one he could give by clicking.
 *
 * 3. The crash when a unit finds no way (IRON-39; [match] NoWayCrash=0: off). A search that fails altogether ends the unit's order. Unit::do_move 0x5F7B30 goes
 *    on with it (0x5F8BD4), and Unit::find_path reads the unit's present order: none, a read of address 0, on every PC at once. With no order left the
 *    unit's move now ends there, by the way out the function has for that. Off since 29 December 2026: find_path has ways out before that read (the unit's own place is blocked: it is set down on a free
 *    one and the game goes on), and there this PC would do something else than a PC without IRoN.
 *
 * 4. A crash while a match loads ([match] NoLoadCrash=1). The graphics of units and buildings are loaded from two lists, a step at a time. When a step
 *    is done, GraphicPieces::process_load_over_time_builds 0x90C8E0 and _units 0x90C9E0 move the other n-1 entries of 4 bytes one place down, but
 *    copy 4n-1 bytes instead of 4n-4. The 3 bytes too many land in the entry that is dropped at once, so nobody ever sees them, but they are
 *    read from behind the list, and when a full list ends where the memory does, the game crashes. Now it is 4n-4. Only graphics: nothing that
 *    another PC could notice. */

#define SF_LOST 0x0094bf06u  /* add_group's one way out without a group: "xor eax, eax; mov ecx, [ebp-0C]" */
#define SF_WHO 0x00c06354u   /* CommandPackage::last_who_sent, -1 = nobody yet */
#define SF_GATHER 0x0070acb3u /* GroupOut::issue_city_gather: its call of CommandPackage::add_group */
#define SF_ADD_GROUP 0x0094bb60u
#define SF_NOWAY 0x005f8bd4u
#define SF_NOWAY_END 0x005f82acu
#define SF_LOAD_BUILDS 0x0090c9abu /* the move, from "mov ecx, [the list]" to "one entry less" */
#define SF_LOAD_UNITS 0x0090ca96u

/* named in the stubs */
void *sf_lost_on __asm__("sf_lost_on");
void *sf_noway_on __asm__("sf_noway_on"), *sf_noway_end __asm__("sf_noway_end");
void sf_group_lost(void) __asm__("sf_group_lost");
void sf_no_way(void) __asm__("sf_no_way");
static int *sf_who;
static unsigned char **sf_objects;
static int sf_told[3];    /* the log says each five times at most */

static int sf_say(int k)
{
	return sf_told[k] < 5 && ++sf_told[k];
}

__attribute__((used)) void sf_group_lost(void)
{
	*sf_who = -1;
	if (sf_say(0))
		logline("ORDERS: an order of this player was not sent (too many units ordered at once, or none left): the next one names its units again");
}
__attribute__((naked, used)) static void sf_lost_thunk(void)
{
	__asm__ volatile(
		"call sf_group_lost\n\t"
		"xorl %eax, %eax\n\t"
		"movl -0xC(%ebp), %ecx\n\t"
		"jmp *sf_lost_on\n");
}

/* what action_city_gather does something with (0x70184F to 0x7018D4): alive, a building, a city, finished */
static int sf_is_city(int who, int o)
{
	unsigned char *u = (*(unsigned char ***)(*sf_objects + 0x14 + who * 0x1C))[o], *b;
	if (!u || !(u[8] & 1) || !(*(int(THISCALL **)(void *))(*(unsigned char **)u + 0x20))(u))
		return 0;
	b = (*(unsigned char *(THISCALL **)(void *))(*(unsigned char **)u + 0xAC))(u);
	return (b[8] & 0x20) && (*(int(THISCALL **)(void *))(*(unsigned char **)b + 0x4C))(b);
}
typedef int(THISCALL *sf_add_fn)(void *package, unsigned char *group);
static void *sf_add_orig;
/* group: a GroupOut; how many at +0C, whose at +4A, their numbers from +8CC. It is the player's own choice, so it gets them all back */
static int THISCALL sf_gather_group(void *package, unsigned char *group)
{
	short *o = (short *)(group + 0x8CC);
	volatile short was[128]; /* volatile: plain loops become calls to memcpy, which the core does not have */
	int n = *(int *)(group + 0xC), k = 0, r = 0;
	if (n < 1 || n > 128 || group[0x4A] > 7)
		return ((sf_add_fn)sf_add_orig)(package, group);
	for (int i = 0; i < n; i++) {
		was[i] = o[i];
		if (sf_is_city(group[0x4A], o[i]))
			o[k++] = o[i];
	}
	if (k) {
		*(int *)(group + 0xC) = k;
		r = ((sf_add_fn)sf_add_orig)(package, group);
		*(int *)(group + 0xC) = n;
	}
	for (int i = 0; i < n; i++)
		o[i] = was[i];
	if (k < n && sf_say(1))
		logline(k ? "ORDERS: a gather order goes to the %d finished cities among the %d chosen" : "ORDERS: a gather order without a finished city is not sent (%d of %d)", k, n);
	return r;
}

__attribute__((used)) void sf_no_way(void)
{
	if (sf_say(2))
		logline("ORDERS: a unit found no way at all and has no other order: it stops (the game alone crashes here)");
}
__attribute__((naked, used)) static void sf_noway_thunk(void) /* ebx = the unit, edi = its order, esi = its way; all kept */
{
	__asm__ volatile(
		"cmpl $0, 0xDC(%ebx)\n\t"
		"je 1f\n\t"
		"movl $-1, 0x34(%edi)\n\t"
		"jmp *sf_noway_on\n"
		"1:\n\t"
		"call sf_no_way\n\t"
		"jmp *sf_noway_end\n");
}

/* each: 1 = in place, 0 = other code there (nothing written), -1 = could not write */
static int sf_install_lost(void)
{
	/* where it writes down the player, the look at the room left, and the way out */
	if (!bytes_are(LF_EX(0x0094be33), "a2") || *(unsigned char **)LF_EX(0x0094be34) != LF_EX(0x00cae5fb) || !bytes_are(LF_EX(0x0094be38), "890d") ||
	    *(unsigned char **)LF_EX(0x0094be3a) != LF_EX(SF_WHO) || !bytes_are(LF_EX(0x0094bf1b), "8d56030fbf73108d04163d000200007fda") ||
	    !bytes_are(LF_EX(SF_LOST), "33c08b4df464890d000000005f5e5b8be55dc20400"))
		return 0;
	sf_who = (int *)LF_EX(SF_WHO), sf_lost_on = LF_EX(SF_LOST + 5);
	return write_jmp(LF_EX(SF_LOST), (void *)sf_lost_thunk, 5) ? 1 : -1;
}
static int sf_install_gather(void)
{
	/* the order as it is built around the call, and what the order looks at when it is carried out */
	if (!bytes_are(LF_EX(0x0070ac93), "c645f412e8d45d230085c0742c8b4508") || !bytes_are(LF_EX(0x0070aca8), "568945f5c745f902000000e8a80e240085c07410") ||
	    !bytes_are(LF_EX(0x0070185b), "ff5020") || !bytes_are(LF_EX(0x00701884), "ff90ac000000f6400820") || !bytes_are(LF_EX(0x007018ba), "8b514c") ||
	    !bytes_are(LF_EX(0x0094bb91), "0fb6484a"))
		return 0;
	sf_objects = (unsigned char **)LF_EX(0x00c0618c);
	return patch_call(SF_GATHER - 0x400000u, SF_ADD_GROUP - 0x400000u, (void *)sf_gather_group, &sf_add_orig) ? 1 : -1;
}
static int sf_install_noway(void)
{
	/* the look for an empty way, the place itself, the way out, and Unit::update_order's "no order" */
	if (!bytes_are(LF_EX(0x005f8b1d), "3983c00000000f84ab000000") || !bytes_are(LF_EX(SF_NOWAY), "c74734ffffffff8bcec74738ffffffffc7471001000000") ||
	    !bytes_are(LF_EX(SF_NOWAY_END), "b8010000005f5e5b8be55dc20400") || !bytes_are(LF_EX(0x006179d0), "83b9dc00000000750333c0c3"))
		return 0;
	sf_noway_on = LF_EX(SF_NOWAY + 7), sf_noway_end = LF_EX(SF_NOWAY_END);
	return write_jmp(LF_EX(SF_NOWAY), (void *)sf_noway_thunk, 7) ? 1 : -1;
}
static int sf_install_load(void)
{
	static const unsigned char to = 0xFC; /* lea eax, [eax*4-1] becomes [eax*4-4] */
	if (!bytes_are(LF_EX(SF_LOAD_BUILDS), "8b8ecc0000008d0485ffffffff508d41045051e8e916c5ff83c40c8bc3ff8ec0000000") ||
	    !bytes_are(LF_EX(SF_LOAD_UNITS), "8b8e940000008d0485ffffffff508d41045051e8fe15c5ff83c40c8bc3ff8e88000000"))
		return 0;
	return write_code(LF_EX(SF_LOAD_BUILDS + 9), &to, 1) && write_code(LF_EX(SF_LOAD_UNITS + 9), &to, 1) ? 1 : -1;
}

/* at start-up (exe build checked) */
static void sf_init(const char *inipath)
{
	static const struct { const char *tag, *key; int def, (*install)(void); const char *what; } f[] = {
		{ "ORDERS", "GroupOrders", 1, sf_install_lost, "after an order that did not fit into the turn the next one names its units again" },
		{ "ORDERS", "GatherPoint", 1, sf_install_gather, "a gather order names only the finished cities, so it takes no rally point on this PC alone" },
		{ "ORDERS", "NoWayCrash", 0, sf_install_noway, "a unit that finds no way at all stops instead of crashing the game" },
		{ "LOADING", "NoLoadCrash", 1, sf_install_load, "the lists of graphics to load are read to their end and no further" },
	};
	for (int i = 0; i < 4; i++) {
		int on = (int)GetPrivateProfileIntA("match", f[i].key, f[i].def, inipath) == 1, r = on ? f[i].install() : 0;
		logline(!on ? "%s: off: %s ([match] %s=0)" : r > 0 ? "%s: %s ([match] %s=1)" : "%s: NOT possible, the game's code is not as expected: %s ([match] %s)", f[i].tag, f[i].what, f[i].key);
	}
}
