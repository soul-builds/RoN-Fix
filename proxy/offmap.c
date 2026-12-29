/* offmap.c: ways that start off the map (2026-12-25; reverse/off-map.md; included by netproxy.c before gameswitch.c).
 *
 * What happens: a group that is already on its way gets a new order (move, patrol, guard). The game wants to know where
 * the group "is" and asks GroupData::get_loc 0x70E030. It takes the leader's place; when the group's stored place is far
 * from the leader (over 0x180, two tiles) but near the leader's goal, it takes
 *     leader's place - leader's goal + the group's stored place
 * and never looks at the edge of the map. With a leader within two tiles of an edge that is a place outside: measured
 * 86 - 840 + 610 = -144. Group::action_move_near 0x704990 starts PathFinder::find_wpath 0x688FC0 there, which looks at the
 * goal's square only. From then on the search reads the map's tables (squares: world +0x134, 0x1C bytes each; tiles: +0x138,
 * 2 bytes each) in front of their first or behind their last entry: what lies there differs from PC to PC. No unit ever
 * stands outside; nothing is written there. Two things can follow, for any player's order, in the original game too:
 *   - the memory there is not readable: that PC crashes;
 *   - on one PC the leftovers happen to be the goal's region, on another not: one sends the group off, the other hardly
 *     moves it, and the match is out of sync.
 *
 * Fix L, every match, this PC only: a read (or write) beside those tables that would crash finds a page of zeroes instead.
 * Nothing is done before the very moment the original game dies, so there is nothing to disagree about; what is readable is
 * read as it is, as on every PC without IRoN. Fixes E and J in netproxy.c answer the same 0 for the two readers they replace.
 *
 * O1-O3, IRoN's rules only (rules 5: every player has them): the three calls of get_loc in the simulation go through
 * om_group_place. When the answer is outside the map, the group is where its leader is: the game's own answer whenever the
 * stored place does not count, and always inside. Everything else stays as the game has it. */

#define OM_SQUARE 0x300 /* one square = 4 x 4 tiles, in the game's fine units */

/* ---------------------------------------------------------------- fix L: no crash beside the map's tables */
static int om_net_on, om_net_hits;

/* n bytes at a lie wholly or partly within `margin` bytes in front of or behind the table */
static int om_beside(unsigned a, unsigned table, unsigned size, unsigned margin)
{
	return table && size && table > margin && table + size + margin > table && a >= table - margin && a < table + size + margin &&
	       (a < table || a >= table + size);
}
/* a is beside one of the two tables of this map (int fields as in fix E's comment): within two rows of squares (a start two
 * tiles out, one square, and the wrapped column), within eight rows of tiles (the step cost looks three tiles further) */
static int om_near_tables(const int *map, unsigned a)
{
	unsigned w = (unsigned)map[0], h = (unsigned)map[1], tw = (unsigned)map[6], th = (unsigned)map[7];
	if (!w || !h || w > 1024 || h > 1024 || tw > 4096 || th > 4096)
		return 0;
	return om_beside(a, (unsigned)map[0x4d], w * h * 0x1cu, 2 * w * 0x1cu) || om_beside(a, (unsigned)map[0x4e], tw * th * 2, 8 * tw * 2);
}
/* the page of a, readable from now on and full of zeroes. Only where there is no memory yet (free or only reserved): a page
 * somebody protects, a guard page included, stays as it is. A page that is there and open by now (another thread was quicker) needs
 * nothing: the access works the second time. 0 = not possible, e.g. the rest of a 64 KB unit that Windows calls free and gives to nobody */
static int om_page(unsigned a, unsigned write)
{
	MEMORY_BASIC_INFORMATION mi;
	unsigned page = a & ~0xFFFu;
	if (page < 0x10000 || !VirtualQuery((void *)(UINT_PTR)page, &mi, sizeof mi))
		return 0;
	if (mi.State == MEM_RESERVE)
		return VirtualAlloc((void *)(UINT_PTR)page, 0x1000, MEM_COMMIT, PAGE_READWRITE) != 0;
	if (mi.State == MEM_FREE)
		return VirtualAlloc((void *)(UINT_PTR)(page & ~0xFFFFu), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != 0;
	return !(mi.Protect & PAGE_GUARD) && (mi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY |
	                                                    (write ? 0 : PAGE_READONLY | PAGE_EXECUTE_READ)));
}
/* 1 = the game's code at eip may go on with its access to a (write: 0 = it read, 1 = it wrote) */
static int om_save(unsigned eip, unsigned write, unsigned a)
{
	const IMAGE_NT_HEADERS *nt;
	const int *map = 0;
	int m[0x50];
	if (write > 1 || !exe_base)
		return 0;
	nt = (const IMAGE_NT_HEADERS *)(exe_base + ((const IMAGE_DOS_HEADER *)exe_base)->e_lfanew);
	if (eip - (unsigned)(UINT_PTR)exe_base >= nt->OptionalHeader.SizeOfImage) /* not the game's own code */
		return 0;
	if (!safe_read(exe_base + RVA_MAP_PTR, &map, 4) || !map || !safe_read(map, m, sizeof m) || !om_near_tables(m, a))
		return 0;
	int ok = om_page(a, write);
	if (++om_net_hits <= 20)
		logline("fix L: the game %s beside its map tables where no memory is (code %08x; %d bytes from the squares, %d from the tiles; map "
		        "%dx%d): %s%s", write ? "writes" : "reads", eip - (unsigned)(UINT_PTR)exe_base + 0x400000u,
		        (int)(a - (unsigned)m[0x4d]), (int)(a - (unsigned)m[0x4e]), m[6], m[7],
		        ok ? "zeroes there instead of a crash" : "Windows gives no memory there, the game crashes as it would without IRoN", om_net_hits == 20 ? " (further ones not logged)" : "");
	return ok;
}
static LONG CALLBACK om_fault(EXCEPTION_POINTERS *e)
{
	const EXCEPTION_RECORD *r = e->ExceptionRecord;
	if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2)
		return EXCEPTION_CONTINUE_SEARCH;
	return om_save((unsigned)(UINT_PTR)r->ExceptionAddress, (unsigned)r->ExceptionInformation[0], (unsigned)r->ExceptionInformation[1])
	           ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}
static int om_net_init(void)
{
	if (!om_net_on)
		om_net_on = AddVectoredExceptionHandler(1, om_fault) != 0;
	return om_net_on;
}

/* ---------------------------------------------------------------- O1-O3: a group is never off the map (rules 5) */
typedef int(THISCALL *om_place_fn)(unsigned char *group, int *x, int *y, int *z);
static om_place_fn rf_om_place;    /* 0x70E030 GroupData::get_loc: 0 = x and y are set, 1 = no leader */
static const int *const *rf_om_map; /* 0xC061D0: -> the map; +0 / +4 squares wide / high */
static int om_old_rules;           /* a recording of a match with IRoN's rules 3, 4 or 6 is playing: they had no O1-O3 */
static int om_place_logged;
#define OM_G_PLACE 0x18 /* the group's stored place, x; the game itself ignores the place when it is below 0 */

static int THISCALL om_group_place(unsigned char *group, int *x, int *y, int *z)
{
	int r = rf_om_place(group, x, y, z);
	const int *map = *rf_om_map;
	if (r || om_old_rules || !map || map[0] <= 0 || map[1] <= 0)
		return r;
	int w = map[0] * OM_SQUARE, h = map[1] * OM_SQUARE, x0 = *x, y0 = *y;
	if (x0 >= 0 && y0 >= 0 && x0 < w && y0 < h)
		return r;
	int kept = *(int *)(group + OM_G_PLACE);
	*(int *)(group + OM_G_PLACE) = -1;
	r = rf_om_place(group, x, y, z);
	*(int *)(group + OM_G_PLACE) = kept;
	if (r)
		return r;
	*x = *x < 0 ? 0 : *x >= w ? w - 1 : *x; /* never needed so far: a leader has never been seen outside */
	*y = *y < 0 ? 0 : *y >= h ? h - 1 : *y;
	if (om_place_logged < 20)
		logline("rules: a group's way would have started off the map (%d,%d; map %dx%d): it starts at its leader (%d,%d)%s", x0, y0, w, h, *x, *y,
		        ++om_place_logged == 20 ? " (further ones not logged)" : "");
	return r;
}
