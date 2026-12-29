/* offmap.c: ways that start off the map. Fix L (a read beside the map's tables where no memory is) */

/* ---------------------------------------------------------------- fix L: tables with nothing in front of or behind them */
static int ol_state(const unsigned char *p)
{
	MEMORY_BASIC_INFORMATION mi;
	return VirtualQuery(p, &mi, sizeof mi) ? (int)mi.State : 0;
}
static void test_offmap_net(void)
{
	unsigned char *save_base = exe_base, *self = (unsigned char *)GetModuleHandleA(NULL);
	static int map[0x50];
	static int *mapp;
	unsigned eip;

	/* what counts as beside a table */
	zero(map, sizeof map);
	map[0] = map[1] = 90, map[6] = map[7] = 360, map[0x4d] = 0x2000000, map[0x4e] = 0x3000000;
	unsigned sq = 0x2000000, sn = 90 * 90 * 0x1c, ti = 0x3000000, tn = 360 * 360 * 2;
	int in = !om_near_tables(map, sq) && !om_near_tables(map, sq + sn - 1) && !om_near_tables(map, ti) && !om_near_tables(map, ti + tn - 1);
	int beside = om_near_tables(map, sq - 1) && om_near_tables(map, sq - 61 * 0x1c) && om_near_tables(map, sq - 2 * 90 * 0x1c) && om_near_tables(map, sq + sn) &&
	             om_near_tables(map, sq + sn + 2 * 90 * 0x1c - 1) && om_near_tables(map, ti - 1) && om_near_tables(map, ti - 5 * 720) && om_near_tables(map, ti + tn) &&
	             om_near_tables(map, ti + tn + 8 * 720 - 1);
	int far_off = !om_near_tables(map, sq - 2 * 90 * 0x1c - 1) && !om_near_tables(map, sq + sn + 2 * 90 * 0x1c) && !om_near_tables(map, ti - 8 * 720 - 1) &&
	              !om_near_tables(map, ti + tn + 8 * 720) && !om_near_tables(map, 0) && !om_near_tables(map, 0xFFFFFFFFu);
	map[0] = 0;
	int none = !om_near_tables(map, sq - 1);
	map[0] = 90, map[0x4d] = 0, map[0x4e] = 0;
	none = none && !om_near_tables(map, 0xFFFFFFFFu) && !om_near_tables(map, 4);
	map[0x4e] = 0x3000000, map[6] = 0x100000;
	none = none && !om_near_tables(map, ti - 1);
	check(in && beside && far_off && none, "fix L: only the bytes just beside the two tables count, never the tables themselves, no map, or a map of absurd size");

	/* real memory: a table of squares right behind reserved pages, one of tiles right in front of them */
	unsigned char *m = VirtualAlloc(0, 0x40000, MEM_RESERVE, PAGE_NOACCESS);
	if (!m || !VirtualAlloc(m + 0x10000, 0x10000, MEM_COMMIT, PAGE_READWRITE)) {
		check(0, "fix L: memory for the test");
		return;
	}
	zero(map, sizeof map);
	map[0] = map[1] = 16, map[6] = map[7] = 64; /* 7168 bytes of squares, 8192 of tiles */
	map[0x4d] = (int)(UINT_PTR)(m + 0x10000), map[0x4e] = (int)(UINT_PTR)(m + 0x20000 - 8192);
	mapp = map;
	/* exe_base must be a real image for the size of the game's code, and the map's pointer lies in it: this test program's own image stands in */
	unsigned char *img = VirtualAlloc(0, 0x900000, MEM_RESERVE, PAGE_NOACCESS);
	const IMAGE_NT_HEADERS *me = (const IMAGE_NT_HEADERS *)(self + ((const IMAGE_DOS_HEADER *)self)->e_lfanew);
	if (!img || !VirtualAlloc(img, 0x1000, MEM_COMMIT, PAGE_READWRITE) || !VirtualAlloc(img + (RVA_MAP_PTR & ~0xFFF), 0x1000, MEM_COMMIT, PAGE_READWRITE) || !me) {
		check(0, "fix L: an image for the test");
		return;
	}
	IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)img;
	dos->e_lfanew = 0x80;
	((IMAGE_NT_HEADERS *)(img + 0x80))->OptionalHeader.SizeOfImage = 0x900000;
	*(int **)(img + RVA_MAP_PTR) = mapp;
	exe_base = img, eip = (unsigned)(UINT_PTR)img + 0x283E00;
	om_net_hits = 0;
	cap_clear();
	unsigned front = (unsigned)(UINT_PTR)(m + 0x10000), back = (unsigned)(UINT_PTR)(m + 0x20000);
	int no1 = !om_save(eip, 8, front - 4) && !om_save((unsigned)(UINT_PTR)(void *)om_save, 0, front - 4) && !om_save(eip, 0, front - 0x5000) && !om_save(eip, 0, 4);
	int no2 = ol_state(m + 0xF000) == MEM_RESERVE && !om_net_hits;
	check(no1 && no2, "fix L: not for running code there, for anybody else's code, or for a place elsewhere: nothing is changed, the crash stays the game's");
	int yes = om_save(eip, 0, front - 15 * 0x1c + 4) && ol_state(m + 0xF000) == MEM_COMMIT && ol_state(m + 0xE000) == MEM_RESERVE;
	int nought = 0;
	for (int i = 0; yes && i < 0x1000; i++)
		nought |= m[0xF000 + i];
	yes = yes && !nought && om_save(eip, 1, back) && ol_state(m + 0x20000) == MEM_COMMIT && ol_state(m + 0x21000) == MEM_RESERVE && !m[0x20000];
	check(yes && om_net_hits == 2 && count_of("fix L: the game reads beside its map tables where no memory is (code 00683e00; -416 bytes from the squares") == 1 &&
	          count_of("fix L: the game writes beside its map tables") == 1,
	      "fix L: where nothing is, one page of zeroes appears, and only there");
	/* memory that is there but closed is not opened: no access, a guard page */
	DWORD old;
	VirtualProtect(m + 0xF000, 0x1000, PAGE_NOACCESS, &old);
	int shut = !om_save(eip, 0, front - 4) && !om_save(eip, 0, front - 4);
	VirtualProtect(m + 0xF000, 0x1000, PAGE_READWRITE | PAGE_GUARD, &old);
	MEMORY_BASIC_INFORMATION mi;
	shut = shut && !om_save(eip, 0, front - 4) && VirtualQuery(m + 0xF000, &mi, sizeof mi) && (mi.Protect & PAGE_GUARD);
	check(shut && om_net_hits == 5 && count_of("the game crashes as it would without IRoN") == 3, "fix L: a page somebody protects stays protected (no endless repeat), a guard page stays a guard page");
	*(int **)(img + RVA_MAP_PTR) = 0;
	int nomap = !om_save(eip, 0, front - 4);
	exe_base = 0;
	nomap = nomap && !om_save(eip, 0, front - 4);
	exe_base = img, *(int **)(img + RVA_MAP_PTR) = mapp;
	check(nomap, "fix L: no map, no game: nothing");

	/* the handler itself, with a record as Windows hands it over; other faults go on to the others */
	EXCEPTION_RECORD r;
	EXCEPTION_POINTERS e = { &r, 0 };
	zero(&r, sizeof r);
	r.ExceptionCode = EXCEPTION_ACCESS_VIOLATION, r.NumberParameters = 2, r.ExceptionAddress = (void *)(UINT_PTR)eip;
	r.ExceptionInformation[0] = 0, r.ExceptionInformation[1] = back + 0x1000;
	map[0x4e] = (int)(back + 0x1000 - 8192);
	int h1 = om_fault(&e) == EXCEPTION_CONTINUE_EXECUTION && ol_state(m + 0x21000) == MEM_COMMIT;
	int h2 = om_fault(&e) == EXCEPTION_CONTINUE_EXECUTION; /* two threads at once: the page is there by now, the access works */
	VirtualProtect(m + 0x21000, 0x1000, PAGE_READONLY, &old);
	h2 = h2 && om_fault(&e) == EXCEPTION_CONTINUE_EXECUTION;
	r.ExceptionInformation[0] = 1; /* but no write to a page that may only be read: that would fault for ever */
	h2 = h2 && om_fault(&e) == EXCEPTION_CONTINUE_SEARCH;
	r.ExceptionInformation[0] = 0;
	VirtualProtect(m + 0x21000, 0x1000, PAGE_READWRITE, &old);
	r.ExceptionCode = 0xE06D7363, r.ExceptionInformation[1] = back + 0x2000;
	int h3 = om_fault(&e) == EXCEPTION_CONTINUE_SEARCH;
	r.ExceptionCode = EXCEPTION_ACCESS_VIOLATION, r.NumberParameters = 0;
	h3 = h3 && om_fault(&e) == EXCEPTION_CONTINUE_SEARCH;
	check(h1 && h2 && h3, "fix L: the handler answers an access violation beside the tables, also when another thread was quicker, never without end, and leaves every other fault alone");
	exe_base = save_base, om_net_hits = 0;
	VirtualFree(img, 0, MEM_RELEASE), VirtualFree(m, 0, MEM_RELEASE);
}

static void test_offmap(void) { test_offmap_net(); }
