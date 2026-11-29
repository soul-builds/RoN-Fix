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
