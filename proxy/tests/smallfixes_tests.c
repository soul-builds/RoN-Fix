/* Unit tests for smallfixes.c: three faults of the original game with orders. Included by thunk_test.c.
 * A stand-in image holds the game's code around the three places; the stubs are run in frames as the game has them there, with a few
 * instructions of the test's own behind each way out. In the game: tests/catalogue-2.6.toml, orders-*. */

static unsigned char *sft_exe;
static unsigned char *sft_at(unsigned va) { return sft_exe + (va - 0x400000u); }
/* things of the game: 0 a barracks, 1 a finished city, 2 one being built, 3 a unit, 4 a dead city, 5 a barracks not finished, 6 another city */
static unsigned char sft_things[7][0x80], *sft_list[7], sft_objects[0x100], *sft_objectsp = sft_objects;
static void *sft_table[0x40];
static int THISCALL sft_is_build(void *u) { return u != sft_things[3]; }
static void *THISCALL sft_build(void *u) { return u; }
static int THISCALL sft_finished(void *b) { return ((unsigned char *)b)[8] & 4; }
static struct { int calls, n, says; short o[128]; void *package; } sft_sent;
static int THISCALL sft_add(void *package, unsigned char *g)
{
	sft_sent.calls++, sft_sent.package = package, sft_sent.n = *(int *)(g + 0xC);
	for (volatile int i = 0; i < sft_sent.n && i < 128; i++)
		sft_sent.o[i] = ((short *)(g + 0x8CC))[i];
	return sft_sent.says;
}
/* the order for these: what is sent, "" = nothing; the group must be as it was */
static const char *sft_gather(const char *chosen, int says)
{
	static unsigned char g[0xB00];
	static char out_[140];
	int n = lstrlenA(chosen), k = 0;
	*(int *)(g + 0xC) = n, g[0x4A] = 2;
	for (int i = 0; i < n; i++)
		((short *)(g + 0x8CC))[i] = (short)(chosen[i] - '0');
	sft_sent.calls = sft_sent.n = 0, sft_sent.says = says;
	int r = sf_gather_group(sft_objects, g), same = *(int *)(g + 0xC) == n && r == (sft_sent.calls ? says : 0) && (!sft_sent.calls || sft_sent.package == sft_objects);
	for (int i = 0; i < n; i++)
		same &= ((short *)(g + 0x8CC))[i] == chosen[i] - '0';
	for (; k < sft_sent.n && k < 128; k++)
		out_[k] = (char)('0' + sft_sent.o[k]);
	out_[k] = 0;
	return same && sft_sent.calls <= 1 ? out_ : "the group is not as it was";
}

static void sft_image(void)
{
	jf_put(sft_at(0x94be33), "a2"), *(void **)sft_at(0x94be34) = sft_at(0xcae5fb);
	jf_put(sft_at(0x94be38), "890d"), *(void **)sft_at(0x94be3a) = sft_at(0xc06354);
	jf_put(sft_at(0x94bf1b), "8d56030fbf73108d04163d000200007fda");
	jf_put(sft_at(0x94bf06), "33c08b4df464890d000000005f5e5b8be55dc20400");
	jf_put(sft_at(0x70ac93), "c645f412e8d45d230085c0742c8b4508"), jf_put(sft_at(0x70aca8), "568945f5c745f902000000e8a80e240085c07410");
	jf_put(sft_at(0x70185b), "ff5020"), jf_put(sft_at(0x701884), "ff90ac000000f6400820"), jf_put(sft_at(0x7018ba), "8b514c"), jf_put(sft_at(0x94bb91), "0fb6484a");
	jf_put(sft_at(0x5f8b1d), "3983c00000000f84ab000000");
	jf_put(sft_at(0x5f8bd4), "c74734ffffffff8bcec74738ffffffffc7471001000000");
	jf_put(sft_at(0x5f82ac), "b8010000005f5e5b8be55dc20400");
	jf_put(sft_at(0x6179d0), "83b9dc00000000750333c0c3");
}
/* a byte changed at any of the places: refused, and the place as it was */
static int sft_refuses(const unsigned *flip, int n, unsigned site, int (*install)(void))
{
	int ok = 1;
	for (int i = 0; i < n; i++) {
		unsigned char was[8];
		sft_image();
		*sft_at(flip[i]) ^= 1;
		for (int k = 0; k < 8; k++)
			was[k] = sft_at(site)[k];
		ok &= install() == 0;
		for (int k = 0; k < 8; k++)
			ok &= was[k] == sft_at(site)[k];
	}
	sft_image();
	return ok;
}
static int sft_jumps(unsigned va, void *to) { return *sft_at(va) == 0xE9 && sft_at(va) + 5 + *(int *)(sft_at(va) + 1) == (unsigned char *)to; }

/* the game's frame of add_group: ebp, the saved fs:[0] at ebp-0C. eax and ecx as they come out */
void *sft_site __asm__("sft_site");
int sft_a __asm__("sft_a"), sft_c __asm__("sft_c"), sft_d __asm__("sft_d"), sft_way __asm__("sft_way"), sft_kept __asm__("sft_kept");
void *sft_esp __asm__("sft_esp"), *sft_ebp __asm__("sft_ebp");
int sft_frame[16] __asm__("sft_frame"), sft_ebx __asm__("sft_ebx"), sft_edi __asm__("sft_edi"), sft_esi __asm__("sft_esi");
/* the ways out: which one, and the registers there */
__attribute__((naked, used)) static void sft_out1(void)
{
	__asm__ volatile("movl $1, sft_way\n\tjmp sft_leave\n");
}
__attribute__((naked, used)) static void sft_out2(void)
{
	__asm__ volatile("movl $2, sft_way\n\tjmp sft_leave\n");
}
__attribute__((naked, used)) static void sft_go(void) __asm__("sft_go");
__attribute__((naked, used)) static void sft_go(void)
{
	__asm__ volatile(
		"pushl %ebx\n\tpushl %esi\n\tpushl %edi\n\tpushl %ebp\n\t"
		"movl %esp, sft_esp\n\t"
		"movl $0, sft_way\n\tmovl $0, sft_kept\n\t"
		"leal sft_frame+32, %ebp\n\t"
		"movl sft_ebx, %ebx\n\tmovl sft_esi, %esi\n\tmovl sft_edi, %edi\n\t"
		"movl $0x11111111, %eax\n\tmovl $0x22222222, %ecx\n\tmovl $5, %edx\n\t"
		"jmp *sft_site\n"
		"sft_leave:\n\t"
		"movl %eax, sft_a\n\tmovl %ecx, sft_c\n\tmovl %edx, sft_d\n\t"
		"leal sft_frame+32, %eax\n\t"
		"cmpl %eax, %ebp\n\tjne 1f\n\t"
		"cmpl sft_esp, %esp\n\tjne 1f\n\t"
		"cmpl sft_ebx, %ebx\n\tjne 1f\n\t"
		"cmpl sft_esi, %esi\n\tjne 1f\n\t"
		"cmpl sft_edi, %edi\n\tjne 1f\n\t"
		"movl $1, sft_kept\n"
		"1:\n\t"
		"movl sft_esp, %esp\n\t"
		"popl %ebp\n\tpopl %edi\n\tpopl %esi\n\tpopl %ebx\n\t"
		"ret\n");
}
static int sft_run(void *site, int way)
{
	sft_site = site;
	sft_go();
	return sft_way == way && sft_kept;
}

static void test_smallfixes(void)
{
	unsigned char *save = exe_base;
	sft_exe = VirtualAlloc(NULL, 0xB00000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	check(sft_exe != 0, "orders: test image allocated");
	if (!sft_exe)
		return;
	exe_base = sft_exe;

	/* where they go in */
	static const unsigned f1[] = { 0x94be33, 0x94be35, 0x94be39, 0x94be3b, 0x94bf20, 0x94bf26, 0x94bf2b, 0x94bf06, 0x94bf0a, 0x94bf19 };
	static const unsigned f2[] = { 0x70ac96, 0x70aca2, 0x70aca8, 0x70acad, 0x70acb3, 0x70acb5, 0x70acbb, 0x70185d, 0x70188d, 0x94bb94 };
	static const unsigned f3[] = { 0x5f8b1e, 0x5f8b25, 0x5f8bd4, 0x5f8bd6, 0x5f8bda, 0x5f8bdc, 0x5f82ac, 0x5f82b8, 0x6179d2, 0x6179d9 };
	check(sft_refuses(f1, 10, 0x94bf06, sf_install_lost), "group orders: other code at any place: nothing written");
	check(sft_refuses(f2, 10, 0x70acb0, sf_install_gather), "gather point: other code at any place: nothing written");
	check(sft_refuses(f3, 10, 0x5f8bd4, sf_install_noway), "no way: other code at any place: nothing written");
	check(sf_install_lost() == 1 && sft_jumps(0x94bf06, (void *)sf_lost_thunk) && *sft_at(0x94bf0b) == 0x64 && sf_lost_on == sft_at(0x94bf0b), "group orders: in place, the game goes on behind the 5 bytes");
	check(sf_install_gather() == 1 && *sft_at(0x70acb3) == 0xE8 && sft_at(0x70acb8) + *(int *)sft_at(0x70acb4) == (unsigned char *)(void *)sf_gather_group && *sft_at(0x70acb8) == 0x85 && sf_add_orig == sft_at(0x94bb60),
	      "gather point: in place, only the one call of the gather order goes to ours");
	check(sf_install_noway() == 1 && sft_jumps(0x5f8bd4, (void *)sf_noway_thunk) && *sft_at(0x5f8bdb) == 0x8b && sf_noway_on == sft_at(0x5f8bdb) && sf_noway_end == sft_at(0x5f82ac), "no way: in place, both ways on are the game's");
	check(sf_install_lost() == 0 && sf_install_noway() == 0 && sf_install_gather() != 1, "orders: never put in twice");

	/* what this version ships: without a word in the settings the rally point's fix stays out, the other two go in; with GatherPoint=1 all three */
	static char sini[MAX_PATH + 32];
	GetTempPathA(MAX_PATH, sini);
	lstrcatA(sini, "ronfix_small_test.ini");
	DeleteFileA(sini);
	sft_image();
	sf_init(sini);
	check(*sft_at(0x94bf06) == 0xE9 && *sft_at(0x5f8bd4) == 0xE9 && sft_at(0x70acb8) + *(int *)sft_at(0x70acb4) != (unsigned char *)(void *)sf_gather_group, "orders: as shipped the gather point is the game's own, the other two fixes are in");
	WritePrivateProfileStringA("match", "GatherPoint", "1", sini), WritePrivateProfileStringA("match", "GroupOrders", "0", sini), WritePrivateProfileStringA("match", "NoWayCrash", "0", sini);
	sft_image();
	sf_init(sini);
	check(*sft_at(0x94bf06) == 0x33 && *sft_at(0x5f8bd4) == 0xC7 && sft_at(0x70acb8) + *(int *)sft_at(0x70acb4) == (unsigned char *)(void *)sf_gather_group, "orders: each has its own switch");
	WritePrivateProfileStringA(0, 0, 0, sini), DeleteFileA(sini);

	/* 1. a group that was not sent */
	sf_told[0] = sf_told[1] = sf_told[2] = 0;
	sft_ebx = 0x1234567, sft_esi = 0x2345678, sft_edi = 0x3456789;
	sft_frame[5] = 0x55667788; /* ebp-0C: the exception list to be put back */
	*(int *)sft_at(0xc06354) = 5;
	sft_at(0xcae5fb)[0] = 120;
	sf_lost_on = (void *)sft_out1;
	cap_clear();
	check(sft_run((void *)sf_lost_thunk, 1) && sft_a == 0 && sft_c == 0x55667788, "group orders: the function still says no (0), its frame and registers are as the game's own way leaves them");
	check(*(int *)sft_at(0xc06354) == -1 && sft_at(0xcae5fb)[0] == 120, "group orders: nobody has been named: the next order cannot say \"the same as before\"");
	for (int i = 0; i < 9; i++)
		sft_run((void *)sf_lost_thunk, 1);
	check(count_of("ORDERS: an order of this player was not sent") == 5, "group orders: five lines in the log at most");

	/* 2. the rally point */
	static const unsigned char flags[7] = { 5, 0x25, 0x21, 1, 0x24, 1, 0x25 };
	sft_table[0x20 / 4] = (void *)sft_is_build, sft_table[0xAC / 4] = (void *)sft_build, sft_table[0x4C / 4] = (void *)sft_finished;
	for (int i = 0; i < 7; i++)
		*(void **)sft_things[i] = sft_table, sft_things[i][8] = flags[i], sft_list[i] = sft_things[i];
	*(void **)(sft_objects + 0x14 + 2 * 0x1C) = sft_list;
	sf_objects = &sft_objectsp, sf_add_orig = (void *)sft_add;
	cap_clear();
	check(!lstrcmpA(sft_gather("1", 1), "1") && !lstrcmpA(sft_gather("16", 1), "16") && !lstrcmpA(sft_gather("61", 0), "61") && !count_of("ORDERS"), "gather point: cities alone go as they are, whether they fit or not");
	check(!lstrcmpA(sft_gather("10", 1), "1") && !lstrcmpA(sft_gather("0163", 1), "16") && !lstrcmpA(sft_gather("6251403", 0), "61"),
	      "gather point: barracks, units, dead and unfinished ones are not named, the player's choice stays whole");
	check(count_of("goes to the 1 finished cities among the 2 chosen") == 1, "gather point: the log says it");
	check(!lstrcmpA(sft_gather("20", 1), "") && !sft_sent.calls, "gather point: no finished city: no order, it would do nothing on the other PCs");
	sft_list[6] = 0;
	check(!lstrcmpA(sft_gather("61", 1), "1"), "gather point: a number without a thing is passed over");
	static unsigned char big[0xB00];
	*(int *)(big + 0xC) = 129, sft_sent.calls = 0, sft_sent.says = 1;
	int over = sf_gather_group(sft_objects, big) == 1 && sft_sent.calls == 1 && sft_sent.n == 129;
	*(int *)(big + 0xC) = 0, sft_sent.calls = 0;
	check(over && sf_gather_group(sft_objects, big) == 1 && sft_sent.calls == 1 && sft_sent.n == 0, "gather point: more than an order can name, or none: the game's own way");

	/* 3. a unit without a way */
	static unsigned char unit[0x100], order[0x40];
	sft_ebx = (int)unit, sft_edi = (int)order;
	sf_noway_on = (void *)sft_out1, sf_noway_end = (void *)sft_out2;
	*(int *)(unit + 0xDC) = 0, *(int *)(order + 0x34) = 77;
	cap_clear();
	check(sft_run((void *)sf_noway_thunk, 2) && *(int *)(order + 0x34) == 77, "no way: no order left: the move ends, and the order given back is not written to");
	check(count_of("ORDERS: a unit found no way at all") == 1, "no way: the log says it");
	*(int *)(unit + 0xDC) = 0x700000;
	check(sft_run((void *)sf_noway_thunk, 1) && *(int *)(order + 0x34) == -1 && sft_a == 0x11111111 && sft_c == 0x22222222 && sft_d == 5, "no way: with an order the game's own instruction runs and nothing else changes");

	exe_base = save;
	VirtualFree(sft_exe, 0, MEM_RELEASE);
}
