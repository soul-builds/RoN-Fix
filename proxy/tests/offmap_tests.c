/* offmap.c: ways that start off the map. Fix L (a read beside the map's tables where no memory is) and O1-O3 (a group's place) */

/* ---------------------------------------------------------------- O1-O3: a fake GroupData::get_loc on a fake group */
#define OT_WORD(g, o) (*(int *)((g) + (o)))
static unsigned char ot_group[0x40];
static int ot_lead_x, ot_lead_y, ot_goal_x, ot_goal_y, ot_none, ot_calls, ot_z;
static int ot_abs(int v) { return v < 0 ? -v : v; }
/* as decompiled (0x70E030), the distance simplified: the leader's place; the stored one when it is near; else, when that is near the
 * leader's goal, leader - goal + stored, unchecked */
static int THISCALL ot_get_loc(unsigned char *g, int *x, int *y, int *z)
{
	ot_calls++;
	if (ot_none)
		return 1;
	*x = ot_lead_x, *y = ot_lead_y;
	int sx = OT_WORD(g, 0x18), sy = OT_WORD(g, 0x1c);
	if (sx >= 0 && sy >= 0) {
		if (ot_abs(sx - ot_lead_x) + ot_abs(sy - ot_lead_y) < 0x181)
			*x = sx, *y = sy;
		else if (ot_abs(sx - ot_goal_x) + ot_abs(sy - ot_goal_y) < 0x181)
			*x = ot_lead_x - ot_goal_x + sx, *y = ot_lead_y - ot_goal_y + sy;
	}
	if (z)
		*z = ot_z = 7;
	return 0;
}
static int ot_place(int lx, int ly, int gx, int gy, int sx, int sy, int *x, int *y)
{
	ot_lead_x = lx, ot_lead_y = ly, ot_goal_x = gx, ot_goal_y = gy;
	OT_WORD(ot_group, 0x18) = sx, OT_WORD(ot_group, 0x1c) = sy;
	*x = *y = 12345;
	return om_group_place(ot_group, x, y, 0);
}

static void test_offmap_place(void)
{
	static int map[0x50];
	static const int *mapp;
	int x, y;
	map[0] = map[1] = 90; /* 360 x 360 tiles = 69120 fine units */
	mapp = map, rf_om_map = &mapp, rf_om_place = ot_get_loc, om_old_rules = 0, om_place_logged = 0, ot_none = 0;
	cap_clear();

	/* the recorded cases: 2026-12-14, 12-09 and 12-07 (leader, goal, the group's stored place) */
	int a = !ot_place(22403, 86, 25992, 840, 26006, 610, &x, &y) && x == 22403 && y == 86 && OT_WORD(ot_group, 0x18) == 26006 && OT_WORD(ot_group, 0x1c) == 610;
	a = a && count_of("rules: a group's way would have started off the map (22417,-144; map 69120x69120): it starts at its leader (22403,86)") == 1;
	int b = !ot_place(69119, 10924, 64488, 12024, 64644, 12193, &x, &y) && x == 69119 && y == 10924; /* right edge */
	int c = !ot_place(0, 69119, 840, 66312, 838, 66300, &x, &y) && x == 0 && y == 69119;            /* left edge */
	int d = !ot_place(30000, 69100, 31000, 60000, 31000, 60200, &x, &y) && x == 30000 && y == 69100; /* bottom edge */
	check(a && b && c && d, "off the map: a group's place outside an edge (the recorded cases, all four edges) becomes its leader's, the stored place kept");

	/* everything inside is the game's own, to the last unit; one call only */
	ot_calls = 0;
	int e = !ot_place(22403, 300, 25992, 840, 26006, 610, &x, &y) && x == 22417 && y == 70 && ot_calls == 1; /* shifted, still inside */
	e = e && !ot_place(5000, 5000, 9000, 9000, 5100, 5100, &x, &y) && x == 5100 && y == 5100;            /* the stored place itself */
	e = e && !ot_place(5000, 5000, 9000, 9000, -1, -1, &x, &y) && x == 5000 && y == 5000;                /* the leader */
	e = e && !ot_place(14, 230, 1014, 1240, 1000, 1010, &x, &y) && x == 0 && y == 0 && ot_calls == 4;    /* the first corner */
	e = e && !ot_place(69100, 69000, 60000, 60000, 60019, 60119, &x, &y) && x == 69119 && y == 69119 && ot_calls == 5; /* the last one */
	int f = !ot_place(69100, 69000, 60000, 60000, 60020, 60119, &x, &y) && x == 69100 && y == 69000 && ot_calls == 7; /* one further */
	check(e && f, "off the map: a place inside is never touched, the map's first and last unit included; one unit further is outside");

	/* nothing to go by, no map, an older match's recording: as the game */
	ot_none = 1;
	int g = ot_place(1, 1, 2, 2, 3, 3, &x, &y) == 1 && x == 12345 && y == 12345;
	ot_none = 0, mapp = 0;
	int h = !ot_place(22403, 86, 25992, 840, 26006, 610, &x, &y) && x == 22417 && y == -144;
	mapp = map, om_old_rules = 1;
	int i = !ot_place(22403, 86, 25992, 840, 26006, 610, &x, &y) && x == 22417 && y == -144;
	om_old_rules = 0;
	check(g && h && i, "off the map: a group without a leader, no map, or a recording of older rules: the game's own answer");

	/* a leader outside himself (never seen): the nearest place on the map */
	int j = !ot_place(-50, 70000, -50, 70000, -1, -1, &x, &y) && x == 0 && y == 69119;
	int z = 0;
	OT_WORD(ot_group, 0x18) = 26006, OT_WORD(ot_group, 0x1c) = 610, ot_lead_x = 22403, ot_lead_y = 86, ot_goal_x = 25992, ot_goal_y = 840;
	j = j && !om_group_place(ot_group, &x, &y, &z) && z == 7;
	for (int k = 0; k < 30; k++)
		ot_place(22403, 86, 25992, 840, 26006, 610, &x, &y);
	check(j && count_of("rules: a group's way") == 20 && count_of("(further ones not logged)") == 1,
	      "off the map: a leader outside is put on the edge; the height is passed on; at most 20 log lines");

	/* the three calls: exactly the game's CALL 0x70E030, replaced by a call, put back by the game's bytes */
	gs_exe = (unsigned char *)(UINT_PTR)0x10000000;
	gs_site_bytes();
	int k = GS_O3 == GS_O1 + 2 && GS_NSITES == GS_O3 + 1;
	for (int s = GS_O1; s <= GS_O3; s++) {
		unsigned char *at = gs_at(gs_sites[s].va);
		k &= GS_IS_CALL(s) && gs_sites[s].n == 5 && gs_offb[s][0] == 0xE8 && at + 5 + *(int *)(gs_offb[s] + 1) == gs_at(0x70E030) && gs_onb[s][0] == 0xE8 &&
		     at + 5 + *(int *)(gs_onb[s] + 1) == (unsigned char *)(void *)om_group_place;
	}
	check(k && (void *)rf_om_place == (void *)gs_at(0x70E030) && (void *)rf_om_map == (void *)gs_at(0xC061D0),
	      "off the map: the calls in move, patrol and guard go through IRoN, only over the game's own call");
	rf_om_place = 0, rf_om_map = 0, om_place_logged = 0;
}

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

static void test_offmap(void)
{
	unsigned char *save_gs = gs_exe;
	test_offmap_place();
	gs_exe = save_gs;
	test_offmap_net();
}
