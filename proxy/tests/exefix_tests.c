/* Unit tests for fix I in netproxy.c (the group order about a building that crashed on 2026-11-28). Included by
 * thunk_test.c after lobby_tests.c (log capture, zero). A fake per-player row array with one object table, fake
 * objects (a building with and without its type data, another kind without it), and the game function replaced by
 * a fake that records its calls. The call-site patching runs on a scratch buffer laid out like the exe's code. */

static unsigned char fi_rows[8 * OBJ_ROW_STRIDE];
static unsigned char *fi_rows_ptr;   /* exe_base + RVA_OBJ_ROWS_PTR = &fi_rows_ptr */
static void *fi_table[8];            /* player 2's object table */
static void *fi_vt_build[OBJ_VT_TYPE_QUERY / 4 + 1], *fi_vt_other[OBJ_VT_TYPE_QUERY / 4 + 1];
static unsigned char fi_obj_ok[0x40], fi_obj_nodata[0x40], fi_obj_other_nodata[0x40];
static unsigned char fi_group[0x50];
static int fi_calls, fi_last_id, fi_last_arg;
static void *fi_last_group;
static void THISCALL fi_fake_orders(void *group, int id, int arg)
{
	fi_calls++, fi_last_group = group, fi_last_id = id, fi_last_arg = arg;
}
static void fi_put_call(unsigned char *base, unsigned rva, unsigned rva_target)
{
	unsigned char *p = base + rva;
	p[0] = 0xE8;
	*(int *)(p + 1) = (int)((base + rva_target) - (p + 5));
}
static int fi_calls_to(unsigned char *base, unsigned rva, const void *fn)
{
	unsigned char *p = base + rva;
	return p[0] == 0xE8 && p + 5 + *(int *)(p + 1) == (const unsigned char *)fn;
}

static void test_exefix(void)
{
	unsigned char *save_base = exe_base;
	unsigned owner;

	/* 1. which targets the original would crash on */
	exe_base = (unsigned char *)&fi_rows_ptr - RVA_OBJ_ROWS_PTR;
	fi_rows_ptr = fi_rows;
	zero(fi_rows, sizeof fi_rows);
	*(void **)(fi_rows + 2 * OBJ_ROW_STRIDE + OBJ_ROW_TABLE_OFF) = fi_table;
	fi_vt_build[OBJ_VT_TYPE_QUERY / 4] = exe_base + RVA_BUILD_TYPE_QUERY;
	fi_vt_other[OBJ_VT_TYPE_QUERY / 4] = (void *)0x12345678;
	*(void **)fi_obj_ok = fi_vt_build, *(void **)(fi_obj_ok + OBJ_TYPE_DATA_OFF) = (void *)0x5678;
	*(void **)fi_obj_nodata = fi_vt_build, *(void **)(fi_obj_nodata + OBJ_TYPE_DATA_OFF) = 0;
	*(void **)fi_obj_other_nodata = fi_vt_other, *(void **)(fi_obj_other_nodata + OBJ_TYPE_DATA_OFF) = 0;
	zero(fi_table, sizeof fi_table);
	fi_table[0] = fi_obj_ok, fi_table[1] = fi_obj_nodata, fi_table[2] = 0, fi_table[3] = fi_obj_other_nodata;
	zero(fi_group, sizeof fi_group);
	fi_group[GROUP_OWNER_OFF] = 2;
	int ok = fi_broken_target(fi_group, 0, &owner);
	int nodata = fi_broken_target(fi_group, 1, &owner);
	unsigned nodata_owner = owner;
	int empty = fi_broken_target(fi_group, 2, &owner);
	int other = fi_broken_target(fi_group, 3, &owner);
	int negative = fi_broken_target(fi_group, -1, &owner);
	check(ok == 0 && nodata == 2 && nodata_owner == 2 && empty == 1 && other == 0 && negative == 0,
	      "fix I: only an empty object slot or a building without its type data counts as broken");
	fi_group[GROUP_OWNER_OFF] = 8;
	int bad_owner = fi_broken_target(fi_group, 1, &owner);
	fi_group[GROUP_OWNER_OFF] = 5;
	int no_table = fi_broken_target(fi_group, 1, &owner);
	fi_group[GROUP_OWNER_OFF] = 2;
	fi_rows_ptr = 0;
	int no_rows = fi_broken_target(fi_group, 1, &owner);
	fi_rows_ptr = fi_rows;
	check(bad_owner == 0 && no_table == 0 && no_rows == 0,
	      "fix I: an owner past 7, a player without an object table or no row array: left to the original");

	/* 2. the redirected call: broken targets skipped with one log line each, everything else passed on unchanged */
	group_orders_orig = (void *)fi_fake_orders;
	group_orders_skipped = 0, fi_calls = 0;
	cap_clear();
	c_group_building_orders(fi_group, 0, 1);
	int passed = fi_calls == 1 && fi_last_group == fi_group && fi_last_id == 0 && fi_last_arg == 1;
	c_group_building_orders(fi_group, 1, 1);
	c_group_building_orders(fi_group, 2, 1);
	int skipped = fi_calls == 1;
	c_group_building_orders(fi_group, 3, 7);
	check(passed && skipped && fi_calls == 2 && fi_last_id == 3 && fi_last_arg == 7 &&
	          count_of("fix I: a group order about player 2's object 1 found a building without its type data: order skipped") == 1 &&
	          count_of("fix I: a group order about player 2's object 2 found an empty object slot: order skipped") == 1,
	      "fix I: broken targets are skipped and logged, other calls reach the game's function with the same arguments");
	cap_clear();
	for (int i = 0; i < 30; i++)
		c_group_building_orders(fi_group, 1, 1);
	check(count_of("fix I: ") == 18 && count_of("(further ones not logged)") == 1 && fi_calls == 2 && group_orders_skipped == 32,
	      "fix I: at most 20 log lines per start, every broken target still skipped");

	/* 3. the call sites: redirected only where the bytes are exactly CALL FUN_00700b90, and only once */
	unsigned char *mem = VirtualAlloc(0, 0x2a0000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (mem) {
		exe_base = mem - 0x300000;
		group_orders_orig = 0;
		fi_put_call(exe_base, rva_group_building_calls[0], RVA_GROUP_BUILDING_ORDERS);
		fi_put_call(exe_base, rva_group_building_calls[1], RVA_GROUP_BUILDING_ORDERS);
		fi_put_call(exe_base, rva_group_building_calls[2], RVA_GROUP_BUILDING_ORDERS + 0x10); /* not the expected call */
		int first = fi_apply();
		int site0 = fi_calls_to(exe_base, rva_group_building_calls[0], (const void *)c_group_building_orders);
		int site1 = fi_calls_to(exe_base, rva_group_building_calls[1], (const void *)c_group_building_orders);
		int site2_left = fi_calls_to(exe_base, rva_group_building_calls[2], exe_base + RVA_GROUP_BUILDING_ORDERS + 0x10);
		int orig_ok = group_orders_orig == exe_base + RVA_GROUP_BUILDING_ORDERS;
		fi_put_call(exe_base, rva_group_building_calls[2], RVA_GROUP_BUILDING_ORDERS);
		int second = fi_apply();
		check(first == 2 && site0 && site1 && site2_left && orig_ok && second == 1 &&
		          fi_calls_to(exe_base, rva_group_building_calls[2], (const void *)c_group_building_orders),
		      "fix I: each call is redirected only when it is exactly the expected call, and never twice");
		VirtualFree(mem, 0, MEM_RELEASE);
	} else
		check(0, "fix I: scratch buffer for the call sites");

	exe_base = save_base;
	group_orders_orig = 0, group_orders_skipped = 0;
	fi_rows_ptr = 0;
}

/* ---------------------------------------------------------------- fixes J and K (core v25) */
/* fix J: a fake map (+0x18 width, +0x1c height, +0x138 the cells) whose cell array sits inside a bigger block, so the
 * game's own arithmetic can be replayed for every index inside the array, the wrapped rows included */
#define TJ_W 8
#define TJ_H 6
static unsigned short tj_block[3 * TJ_W * TJ_H];
static unsigned char tj_map[0x140];
static unsigned char *tj_map_ptr;
static int tj_ref(int x1, int y1, int x2, int y2) /* the original, for indexes inside the array */
{
	if (x1 == x2 && y1 == y2)
		return 0;
	const unsigned short *cells = tj_block + TJ_W * TJ_H;
	unsigned f1 = cells[(unsigned)TJ_W * (unsigned)y1 + (unsigned)x1] & 0x30;
	unsigned f2 = (unsigned char)cells[(unsigned)TJ_W * (unsigned)y2 + (unsigned)x2] & 0x30;
	return (f1 == 0x20) == (f2 == 0x20) ? 0 : (f1 != 0x20) + 1;
}
static int tj_in(int x, int y) { return (unsigned)TJ_W * (unsigned)y + (unsigned)x < (unsigned)(TJ_W * TJ_H); }
static int tj_clamp(int v, int n) { return v < 0 ? 0 : v >= n ? n - 1 : v; }

static void test_exefix_jk(void)
{
	unsigned char *save_base = exe_base;

	/* J 1. the replacement against the game's own arithmetic */
	for (int i = 0; i < 3 * TJ_W * TJ_H; i++)
		tj_block[i] = (unsigned short)(0xcc00 | ((i * 7 + (i >> 3)) % 3 == 0 ? 0x20 : (i % 5 == 0 ? 0x10 : 0x30)) | (i & 0x0f));
	zero(tj_map, sizeof tj_map);
	*(int *)(tj_map + 0x18) = TJ_W, *(int *)(tj_map + 0x1c) = TJ_H;
	*(unsigned short **)(tj_map + 0x138) = tj_block + TJ_W * TJ_H;
	tj_map_ptr = tj_map;
	exe_base = (unsigned char *)&tj_map_ptr - RVA_MAP_PTR;
	tile_transition_logged = 0;
	gs_loaded = GS_M_ORIG;
	cap_clear();
	/* J 0. a pair inside the array alone: answered at once, never through the off-array branch (no log, fe_last kept) */
	{
		int n0 = 0, bad0 = 0;
		fe_last = 99;
		for (int x1 = -3; x1 < TJ_W + 3; x1++)
			for (int y1 = -3; y1 < TJ_H + 3; y1++)
				for (int x2 = -3; x2 < TJ_W + 3; x2++)
					for (int y2 = -3; y2 < TJ_H + 3; y2++)
						if (tj_in(x1, y1) && tj_in(x2, y2))
							n0++, bad0 += c_tile_transition(x1, y1, x2, y2) != tj_ref(x1, y1, x2, y2);
		check(n0 == 84 * 84 && bad0 == 0 && fe_last == 99 && count_of("fix J") == 0,
		      "fix J: a pair of indexes inside the cell array is answered straight from the array (no off-array branch, no log)");
		tile_transition_logged = 0;
		cap_clear();
	}
	int inside = 0, outside = 0, inside_bad = 0, outside_bad = 0, outside_other = 0, kinds[3] = {0, 0, 0};
	for (int x1 = -3; x1 < TJ_W + 3; x1++)
		for (int y1 = -3; y1 < TJ_H + 3; y1++)
			for (int x2 = -3; x2 < TJ_W + 3; x2++)
				for (int y2 = -3; y2 < TJ_H + 3; y2++) {
					int mine = c_tile_transition(x1, y1, x2, y2);
					if (mine >= 0 && mine <= 2)
						kinds[mine]++;
					if (tj_in(x1, y1) && tj_in(x2, y2)) {
						inside++;
						inside_bad += mine != tj_ref(x1, y1, x2, y2);
					} else {
						/* every index of this range lies inside tj_block, so the game's reads are readable here */
						outside++;
						outside_bad += mine != tj_ref(x1, y1, x2, y2);
						int cx1 = tj_in(x1, y1) ? x1 : tj_clamp(x1, TJ_W), cy1 = tj_in(x1, y1) ? y1 : tj_clamp(y1, TJ_H);
						int cx2 = tj_in(x2, y2) ? x2 : tj_clamp(x2, TJ_W), cy2 = tj_in(x2, y2) ? y2 : tj_clamp(y2, TJ_H);
						outside_other += tj_ref(x1, y1, x2, y2) != tj_ref(cx1, cy1, cx2, cy2);
					}
				}
	check(inside == 84 * 84 && inside_bad == 0 && kinds[0] && kinds[1] && kinds[2], /* 84 points of the range land inside the array */
	      "fix J: for every index inside the cell array (rows wrapped by an off-map x included) the same answer as the game's own code");
	check(outside > 1000 && outside_bad == 0 && outside_other > 100,
	      "fix J (core v31): outside the array, with the original rules, the game's own answer from the same (readable) bytes, "
	      "also where the nearest map cell would answer otherwise");
	check(count_of("fix J: a path check off the map") == 20 && count_of("(further ones not logged)") == 1 &&
	          count_of("the game's own answer from its own reads outside the cell array, as on every PC without IRoN") == 20,
	      "fix J: at most 20 log lines per start, each saying the game's own reads were used");

	/* under IRoN's rules (every player has IRoN): the nearest map cell, as cores v25-v30 */
	for (int mode = GS_M_PACK; mode <= GS_M_RULES; mode++) {
		gs_loaded = mode;
		tile_transition_logged = 0;
		cap_clear();
		int r_outside = 0, r_bad = 0;
		for (int x1 = -3; x1 < TJ_W + 3; x1++)
			for (int y1 = -3; y1 < TJ_H + 3; y1++)
				for (int x2 = -3; x2 < TJ_W + 3; x2++)
					for (int y2 = -3; y2 < TJ_H + 3; y2++) {
						int mine = c_tile_transition(x1, y1, x2, y2);
						if (tj_in(x1, y1) && tj_in(x2, y2)) {
							r_bad += mine != tj_ref(x1, y1, x2, y2);
							continue;
						}
						r_outside++;
						int cx1 = tj_in(x1, y1) ? x1 : tj_clamp(x1, TJ_W), cy1 = tj_in(x1, y1) ? y1 : tj_clamp(y1, TJ_H);
						int cx2 = tj_in(x2, y2) ? x2 : tj_clamp(x2, TJ_W), cy2 = tj_in(x2, y2) ? y2 : tj_clamp(y2, TJ_H);
						r_bad += mine != tj_ref(cx1, cy1, cx2, cy2) && !(x1 == x2 && y1 == y2 && mine == 0);
					}
		check(r_outside > 1000 && r_bad == 0 && count_of("IRoN's rules in this match (every player has IRoN), so the nearest map cell") == 20,
		      mode == GS_M_RULES ? "fix J: under IRoN's rules an index outside the array reads the nearest map cell (as every IRoN up to v30)"
		                         : "fix J: with the gameplay pack loaded, likewise the nearest map cell");
	}
	gs_loaded = GS_M_ORIG;

	/* J 1b. where one of the game's reads would fault: guard pages around a cell array of exactly one page */
	{
		unsigned char *g = VirtualAlloc(0, 3 * 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		DWORD old;
		if (g) {
			unsigned short *before = (unsigned short *)g, *cells = (unsigned short *)(g + 4096); /* 64 x 32 cells */
			for (int i = 0; i < 2048; i++)
				before[i] = (unsigned short)(i % 3 ? 0x20 : 0x10), cells[i] = (unsigned short)(i % 4 == 1 ? 0x20 : 0x30);
			VirtualProtect(g + 2 * 4096, 4096, PAGE_NOACCESS, &old);
			*(int *)(tj_map + 0x18) = 64, *(int *)(tj_map + 0x1c) = 32;
			*(unsigned short **)(tj_map + 0x138) = cells;
			tile_transition_logged = 0;
			cap_clear();
			/* (3,-1) is cell -61: in the readable page before (before[1987], 0x20), while its nearest map cell (3,0) is
			 * 0x30, so the game's bytes and the nearest cell give different answers below; (5,32) is cell 2053: in the
			 * no-access page after */
			unsigned short pre = before[2048 - 61], e3 = cells[3], c25 = cells[5 * 64 + 2], c531 = cells[31 * 64 + 5];
			int distinct = tj_answer(pre, (unsigned char)c25) != tj_answer(e3, (unsigned char)c25) &&
			               tj_answer(e3, (unsigned char)c531) != tj_answer(pre, (unsigned char)c531) &&
			               tj_answer(c531, (unsigned char)e3) != tj_answer(c531, (unsigned char)pre);
			int before_ok = c_tile_transition(3, -1, 2, 5) == tj_answer(pre, (unsigned char)c25) && fe_last == 1;
			int after_fault = c_tile_transition(2, 5, 5, 32) == tj_answer(c25, (unsigned char)c531) && fe_last == 2;
			/* one read readable, the other would fault: both outside indexes the nearest cell (never mixed), both orders */
			int unit = c_tile_transition(3, -1, 5, 32) == tj_answer(e3, (unsigned char)c531) && fe_last == 2;
			int unit2 = c_tile_transition(5, 32, 3, -1) == tj_answer(c531, (unsigned char)e3) && fe_last == 2;
			VirtualProtect(g, 4096, PAGE_NOACCESS, &old);
			int noacc = c_tile_transition(3, -1, 2, 5) == tj_answer(e3, (unsigned char)c25) && fe_last == 2;
			VirtualProtect(g, 4096, PAGE_READWRITE | PAGE_GUARD, &old);
			int guard = c_tile_transition(3, -1, 2, 5) == tj_answer(e3, (unsigned char)c25) && fe_last == 2;
			MEMORY_BASIC_INFORMATION mi;
			int still_guard = VirtualQuery(g, &mi, sizeof mi) && (mi.Protect & PAGE_GUARD);
			check(distinct && before_ok && after_fault && unit && unit2 && noacc && guard && still_guard &&
			          count_of("the game's own read would fail here, so the nearest map cell instead") == 5,
			      "fix J: where one of the game's reads would fault (no-access, guard page untouched), the nearest map cell for "
			      "each index outside the array; otherwise the game's own bytes");
			VirtualFree(g, 0, MEM_RELEASE);
		} else
			check(0, "fix J: guard pages");
		*(int *)(tj_map + 0x18) = TJ_W, *(int *)(tj_map + 0x1c) = TJ_H;
		*(unsigned short **)(tj_map + 0x138) = tj_block + TJ_W * TJ_H;
	}
	tj_map_ptr = 0;
	int no_map = c_tile_transition(1, 1, 2, 2) == 0;
	tj_map_ptr = tj_map;
	*(int *)(tj_map + 0x18) = 0;
	int no_width = c_tile_transition(1, 1, 2, 2) == 0;
	*(int *)(tj_map + 0x18) = TJ_W;
	check(no_map && no_width, "fix J: no map (or an empty one): 0, nothing read");

	/* J 2. + K. the patch sites, on a scratch buffer laid out like the exe from 0x5b0000 to 0x610000 */
	unsigned char *mem = VirtualAlloc(0, 0x60000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (mem) {
		exe_base = mem - 0x1b0000;
		unsigned char *tj = exe_base + RVA_TILE_TRANSITION, *k = exe_base + RVA_CONN_STATUS_EMPTY;
		for (unsigned i = 0; i < sizeof tile_transition_head; i++)
			tj[i] = tile_transition_head[i];
		tj[10] = 0x8b;
		int j_on = patch_jmp(RVA_TILE_TRANSITION, tile_transition_head, sizeof tile_transition_head, (void *)c_tile_transition) &&
		           tj[0] == 0xE9 && tj + 5 + *(int *)(tj + 1) == (unsigned char *)(void *)c_tile_transition && tj[10] == 0x8b;
		int j_again = !patch_jmp(RVA_TILE_TRANSITION, tile_transition_head, sizeof tile_transition_head, (void *)c_tile_transition);
		check(j_on && j_again, "fix J: the game's function becomes a jump to the replacement only over exactly its known first bytes");

		static const char *off = conn_status_off;
		for (int i = 0; off[2 * i]; i++) {
			int hi = off[2 * i] <= '9' ? off[2 * i] - '0' : off[2 * i] - 'a' + 10, lo = off[2 * i + 1] <= '9' ? off[2 * i + 1] - '0' : off[2 * i + 1] - 'a' + 10;
			k[i] = (unsigned char)(hi << 4 | lo);
		}
		k[0x1d] = 0x50;
		int first = fk_apply(), byte_ok = k[5] == 0x13 && k[4] == 0x74 && k[6] == 0x0f && k[0x11] == 0x33 && k[0x1d] == 0x50;
		int second = fk_apply();
		k[5] = 0x0b, k[0x13] ^= 1; /* other code around the jump */
		int other = fk_apply(), untouched = k[5] == 0x0b;
		check(first == 1 && byte_ok && second == 2 && other == 0 && untouched,
		      "fix K: one byte (the jump to the empty-name case goes to the length-0 path), only over exactly the known code, never twice");
		VirtualFree(mem, 0, MEM_RELEASE);
	} else
		check(0, "fix J/K: scratch buffer for the patch sites");

	exe_base = save_base;
	tj_map_ptr = 0, tile_transition_logged = 0;
}

/* ---------------------------------------------------------------- fix E (core v31: the game's own reads off the map) */
/* A fake map of 16 x 16 cells (4 x 4 tiles) laid out like N_init_map_grid's: +0x00 tile width, +0x08 tile count,
 * +0x18 / +0x1c cell width / height, +0x20 cell count, +0x134 the 0x1c-byte tile records, +0x138 the 2-byte cells. The
 * records and cells sit inside bigger blocks, so the game's own arithmetic can be replayed off the map. */
#define FE_RW 14 /* one record = 0x1c bytes = 14 words */
static unsigned short fe_recs[(8 + 16 + 8) * FE_RW];
static unsigned short fe_cells[3 * 256];
static int fe_map[0x60];
/* the game's N_get_tile_data_value as decompiled (0x6b52e0), int arithmetic wrapping at 32 bits, no checks */
static int fe_ref(const int *map, int x, int y)
{
	unsigned short *t = (unsigned short *)(map[0x4d] + ((y >> 2) * map[0] + (x >> 2)) * 0x1c);
	if ((*t & 0x100) != 0 && (*(unsigned char *)(map[0x4e] + (map[6] * y + x) * 2) & 0x30) == 0x20)
		return (short)t[3];
	return (short)t[2];
}
static int THISCALL fe_t_orig(int *map, int *px, int *py) { return fe_ref(map, *px, *py); }
static void fe_setup(unsigned short *recs, unsigned short *cells)
{
	zero(fe_map, sizeof fe_map);
	fe_map[0] = 4, fe_map[1] = 4, fe_map[2] = 16, fe_map[6] = 16, fe_map[7] = 16, fe_map[8] = 256;
	fe_map[0x4d] = (int)(UINT_PTR)recs, fe_map[0x4e] = (int)(UINT_PTR)cells;
}
static int fe_at(int x, int y) { return c_tile_data_value_impl(fe_map, &x, &y); }

static void test_exefix_e(void)
{
	for (int r = 0; r < 32; r++) { /* records: flag 0x100 on every other one, +4 and +6 distinct per record */
		unsigned short *t = fe_recs + r * FE_RW;
		t[0] = (unsigned short)(r % 2 ? 0x0100 | r : r), t[2] = (unsigned short)(1000 + r), t[3] = (unsigned short)(2000 + r);
	}
	for (int i = 0; i < 3 * 256; i++)
		fe_cells[i] = (unsigned short)(i % 3 == 0 ? 0x20 : i % 3 == 1 ? 0x30 : 0x10);
	fe_setup(fe_recs + 8 * FE_RW, fe_cells + 256);
	gs_loaded = GS_M_ORIG;
	tile_clamp_logged = 0;
	cap_clear();

	/* E1. in the map: the game's own answer, nothing logged */
	int in_bad = 0, in_n = 0;
	for (int y = 0; y < 16; y++)
		for (int x = 0; x < 16; x++)
			in_n++, in_bad += fe_at(x, y) != fe_ref(fe_map, x, y);
	check(in_n == 256 && in_bad == 0 && count_of("fix E") == 0, "fix E: every point in the map gets the game's own answer, nothing logged");

	/* E2. off the map, every read inside the bigger blocks (readable): the game's own answer, also where the edge
	 * cell would answer otherwise (the 2026-12-11 split) */
	int off_n = 0, off_bad = 0, off_other = 0, how_bad = 0;
	for (int y = -4; y < 20; y++)
		for (int x = -4; x < 20; x++) {
			if (x >= 0 && y >= 0 && x < 16 && y < 16)
				continue;
			int edge = fe_ref(fe_map, x < 0 ? 0 : x > 15 ? 15 : x, y < 0 ? 0 : y > 15 ? 15 : y);
			int mine = fe_at(x, y);
			off_n++, off_bad += mine != fe_ref(fe_map, x, y), off_other += fe_ref(fe_map, x, y) != edge, how_bad += fe_last != 1;
		}
	check(off_n == 24 * 24 - 256 && off_bad == 0 && how_bad == 0 && off_other > 50,
	      "fix E (core v31): off the map with the original rules, where the game's reads succeed, the game's own answer "
	      "(rows wrapped into the arrays and the record before them included), not the edge cell");
	check(count_of("fix E: path point off the map") == 20 && count_of("(further ones not logged)") == 1 &&
	          count_of("as on every PC without IRoN; the edge cell would give") == 20,
	      "fix E: at most 20 log lines per start, each with the game's answer and the edge cell's for comparison");
	tile_clamp_logged = 0;
	cap_clear();
	int m22 = fe_at(-2, 2); /* the out-of-sync of 2026-12-11: tile record -1, in front of the array */
	check(m22 == fe_ref(fe_map, -2, 2) && m22 == 1000 + 7 &&
	          count_of("fix E: path point off the map (-2,2; map 16x16): the game's own answer 1007 from its own reads (tile record -1 "
	                   "OUTSIDE its array, cell 30 in its array)") == 1,
	      "fix E: (-2,2) reads tile record -1 in front of the array like the game (heap bytes there, readable), logged as such");

	/* E3. under IRoN's rules (every player has IRoN): the edge cell, as cores v5-v30 */
	int rules_bad = 0;
	for (int mode = GS_M_PACK; mode <= GS_M_RULES; mode++) {
		gs_loaded = mode;
		for (int y = -4; y < 20; y++)
			for (int x = -4; x < 20; x++) {
				if (x >= 0 && y >= 0 && x < 16 && y < 16)
					continue;
				rules_bad += fe_at(x, y) != fe_ref(fe_map, x < 0 ? 0 : x > 15 ? 15 : x, y < 0 ? 0 : y > 15 ? 15 : y) || fe_last != 3;
			}
	}
	gs_loaded = GS_M_ORIG;
	check(rules_bad == 0 && count_of("IRoN's rules in this match (every player has IRoN), so the edge cell as in every IRoN") >= 1,
	      "fix E: under IRoN's rules or the gameplay pack every off-map point gets the edge cell (old and new IRoN agree)");

	/* E4-E6. the record in front of the array would fault: no-access page, guard page (left untouched), only reserved */
	unsigned char *g = VirtualAlloc(0, 3 * 4096, MEM_RESERVE, PAGE_NOACCESS);
	if (g && VirtualAlloc(g + 4096, 2 * 4096, MEM_COMMIT, PAGE_READWRITE)) {
		unsigned short *recs = (unsigned short *)(g + 4096);
		for (int i = 0; i < 16 * FE_RW; i++)
			recs[i] = fe_recs[8 * FE_RW + i];
		fe_setup(recs, fe_cells + 256);
		tile_clamp_logged = 0;
		cap_clear();
		int edge = fe_ref(fe_map, 0, 2);
		int reserved = fe_at(-2, 2) == edge && fe_last == 2;
		VirtualAlloc(g, 4096, MEM_COMMIT, PAGE_NOACCESS);
		int noaccess = fe_at(-2, 2) == edge && fe_last == 2;
		DWORD old;
		VirtualProtect(g, 4096, PAGE_READWRITE | PAGE_GUARD, &old);
		int guard = fe_at(-1, 2) == edge && fe_last == 2;
		MEMORY_BASIC_INFORMATION mi;
		int still_guard = VirtualQuery(g, &mi, sizeof mi) && (mi.Protect & PAGE_GUARD);
		check(reserved && noaccess && guard && still_guard &&
		          count_of("the game's own read would fail here (tile record -1 OUTSIDE its array, NOT readable; cell 30 not read), so "
		                   "the edge cell instead") == 2,
		      "fix E: where the game's read of the record would fault (reserved only, no access, guard page left untouched), "
		      "no crash and the edge cell");

		/* E10. the SelfTest ([exefix] SelfTest=1) on this map, whose records -1 and lower would fault (page g is a guard
		 * page): it compares with the original only where all its reads are readable, else with the edge cell */
		tile_orig = fe_t_orig;
		cap_clear();
		int sx = 5, sy = 6;
		int st = c_tile_data_value_selftest(fe_map, &sx, &sy) == fe_ref(fe_map, 5, 6);
		check(st && count_of("fix E selftest off-map") == 8 && count_of("DIFFERENT") == 0 && count_of("MISMATCH") == 0 &&
		          count_of("(a read would fault: edge), original at the edge cell") == 3 &&
		          count_of("(the game's own reads), original at the same point") == 5,
		      "fix E: the SelfTest runs its 8 off-map points (3 where a read would fault) and the in-map lookup with no difference");
		tile_orig = 0;

		/* E7. a record straddling two pages: its flag word readable, its value word not */
		VirtualProtect(g, 4096, PAGE_READWRITE, &old);
		VirtualProtect(g + 4096, 4096, PAGE_NOACCESS, &old);
		unsigned short *recs2 = (unsigned short *)(g + 4096 - 4 - 16 * 0x1c); /* record 16 starts 4 bytes before page 1 */
		for (int i = 0; i < 16 * FE_RW; i++)
			recs2[i] = fe_recs[8 * FE_RW + i];
		recs2[16 * FE_RW] = 0; /* record 16's flag word: no 0x100, so the game reads +4, which lies on the no-access page */
		fe_setup(recs2, fe_cells + 256);
		cap_clear();
		int straddle = fe_at(3, 16) == fe_ref(fe_map, 3, 15) && fe_last == 2; /* (3,16): tile record 16, one past the end */
		check(straddle, "fix E: a record whose flag word is readable but whose value word is not: the edge cell, no crash");

		/* E7b. a record whose first 8 bytes (all the game reads) are readable and the rest is not: the game's answer */
		unsigned short *recs3 = (unsigned short *)(g + 4096 - 8 - 16 * 0x1c); /* record 16 starts 8 bytes before page 1 */
		for (int i = 0; i < 16 * FE_RW; i++)
			recs3[i] = fe_recs[8 * FE_RW + i];
		recs3[16 * FE_RW] = 0, recs3[16 * FE_RW + 2] = 1234, recs3[16 * FE_RW + 3] = 2345;
		fe_setup(recs3, fe_cells + 256);
		int only_plus4 = fe_at(3, 16) == 1234 && fe_last == 1; /* no 0x100: +0 and +4 */
		recs3[16 * FE_RW] = 0x0100;
		int only_plus6 = fe_at(1, 16) == 2345 && fe_last == 1; /* 0x100 and cell 257 (0x20): +0, the cell, +6 */
		check(only_plus4 && only_plus6,
		      "fix E: only the bytes the game reads are checked (+0, the cell, +4 or +6): a record cut off after +8 gives the game's answer");
		VirtualFree(g, 0, MEM_RELEASE);
	} else
		check(0, "fix E: guard pages");

	/* E8. the cell byte would fault: read only when the record's flag has 0x100, as the game does */
	unsigned char *c = VirtualAlloc(0, 2 * 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (c) {
		DWORD old;
		unsigned short *cells = (unsigned short *)(c + 4096 - 512); /* 256 cells ending at the page's end */
		for (int i = 0; i < 256; i++)
			cells[i] = fe_cells[256 + i];
		VirtualProtect(c + 4096, 4096, PAGE_NOACCESS, &old);
		fe_setup(fe_recs + 8 * FE_RW, cells);
		unsigned short *r16 = fe_recs + (8 + 16) * FE_RW; /* tile record 16, in the readable block after the array */
		unsigned short keep = r16[0];
		cap_clear();
		r16[0] = 0x0100;
		int cell_faults = fe_at(3, 16) == fe_ref(fe_map, 3, 15) && fe_last == 2; /* cell 259: on the no-access page */
		r16[0] = 0;
		int cell_unread = fe_at(3, 16) == (short)r16[2] && fe_last == 1;
		r16[0] = keep;
		check(cell_faults && cell_unread && count_of("cell 259 NOT readable") == 1,
		      "fix E: the cell byte is read only when the game reads it: faulting there gives the edge cell, not needed gives "
		      "the game's answer");
		VirtualFree(c, 0, MEM_RELEASE);
	} else
		check(0, "fix E: cell guard page");

	/* E9. addresses that wrap at 4 GB or sit in the first 64 KB are never read */
	unsigned short v;
	check(!fe_read(0xFFFFFFFFu, &v, 2) && !fe_read(0xFFFFFFFEu, &v, 2) && !fe_read(0x8000u, &v, 2) && fe_read((unsigned)(UINT_PTR)fe_recs, &v, 2),
	      "fix E: reads at the top of 4 GB or below 64 KB are refused; a normal one is made");
	check(!fe_addr_ok(0xFFFFFFFFu, 2) && !fe_addr_ok(0xFFFFFFFEu, 2) && fe_addr_ok(0xFFFFFFFEu, 1) && fe_addr_ok(0xFFFFFFF0u, 2) &&
	          !fe_addr_ok(0xFFFFu, 1) && fe_addr_ok(0x10000u, 1) && !fe_addr_ok(0x10000u, 0),
	      "fix E: fe_read's own address check refuses a read that wraps past 4 GB or starts below 64 KB, before VirtualQuery");

	/* E11. the patch site: the game's function becomes a jump only over exactly its known first bytes, never twice */
	unsigned char *save_base = exe_base, *mem = VirtualAlloc(0, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (mem) {
		exe_base = mem - 0x2b0000;
		unsigned char *p = exe_base + RVA_TILE_DATA_VALUE;
		for (unsigned i = 0; i < sizeof tile_value_head; i++)
			p[i] = tile_value_head[i];
		int on = patch_jmp(RVA_TILE_DATA_VALUE, tile_value_head, sizeof tile_value_head, (void *)c_tile_data_value_impl) &&
		         p[0] == 0xE9 && p + 5 + *(int *)(p + 1) == (unsigned char *)(void *)c_tile_data_value_impl;
		int again = !patch_jmp(RVA_TILE_DATA_VALUE, tile_value_head, sizeof tile_value_head, (void *)c_tile_data_value_impl);
		check(on && again, "fix E: the game's function becomes a jump to the replacement only over exactly its known first bytes");
		exe_base = save_base;
		VirtualFree(mem, 0, MEM_RELEASE);
	} else
		check(0, "fix E: scratch buffer for the patch site");
	tile_clamp_logged = 0, fe_last = 0, gs_loaded = GS_M_ORIG;
}
