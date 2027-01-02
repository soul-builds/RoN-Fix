/* The parts of the new look, each with its own switch: for "New look" in the new menus' options and for "turn it all on" (tools/ui/front_looks.h).
 * Exported; on the game's main thread only. A value of -1 asks, others set; both return
 *   bits 0..7    how it stands: 0 = as the game has it, 1 = new (the match screen: 1 Faithful, 2 Glass)
 *   LOOK_HERE    can be chosen on this PC          LOOK_COMING  its files are on their way, bits 16..23 say how much of 100
 *   LOOK_LESS    this PC gets less of it           LOOK_NOT     too slow for it, or not possible: nothing of it is drawn
 *   bits 24..31  the line the game's own Graphics list stands on, for whoever has that page open
 * The game's pictures from before (Graphics 0 to 2) are kept as [display] GraphicsWas and come back when the landscape goes. */
enum { LOOK_MATCH = 1, LOOK_LAND, LOOK_BUILD, LOOK_UNITS };
#define LOOK_HERE 0x100
#define LOOK_COMING 0x200
#define LOOK_LESS 0x400
#define LOOK_NOT 0x800

static int look_percent(void) { return ga.busy && ga.t.all > 0 ? MulDiv(ga.t.done, 100, ga.t.all) & 0xff : 0; }
static int look_match(int value)
{
	value = look_kind(value);
	HMODULE m = GetModuleHandleW(L"ronfix-match.dll");
	int(__cdecl *look)(int) = m ? (void *)GetProcAddress(m, "ronfix_match_look") : 0;
	int now = ml_file[0] && ml_what >= 0 && ml_what <= 2 ? ml_what : 0;
	if (value >= 0 && value <= 2 && ml_file[0]) {
		char v[4] = {(char)('0' + value), 0};
		if (value && !look && ml_there() && !ml_loaded) { /* off until now: its file was not even loaded. We are on the game's main thread */
			ml_what = value;
			if (ml_bring() && (m = GetModuleHandleW(L"ronfix-match.dll")) != 0)
				look = (void *)GetProcAddress(m, "ronfix_match_look");
		} else if (value && !ml_there())
			ga.next = 0, ga.asked = 0; /* its art is fetched now (nl_lack) */
		if (value != now)
			logline("MATCHLOOK: %d chosen in the menus", value);
		now = ml_what = value;
		if (look)
			look(value);
		uis_by_look(value);
		uis_opt_shown[0] = uis_choice();
		WritePrivateProfileStringA("interface", "Match", v, ml_ini);
	}
	return now | (ml_file[0] ? LOOK_HERE : 0) | (now && !ml_there() ? LOOK_COMING | look_percent() << 16 : 0);
}
static void look_land(int on)
{
	if (on == (ga.wish || gfx_level == GFX_LAND))
		return;
	if (on) {
		char v[2] = {(char)('0' + gfx_level), 0};
		if (gfx_ini[0])
			WritePrivateProfileStringA("display", "GraphicsWas", v, gfx_ini);
		gfx_set_level(GFX_LAND);
	} else {
		int was = gfx_ini[0] ? (int)GetPrivateProfileIntA("display", "GraphicsWas", 0, gfx_ini) : 0;
		gfx_set_level(was > 0 && was < GFX_LAND ? was : 0);
	}
}
int __cdecl ronfix_look(int part, int value)
{
	if (part == LOOK_MATCH)
		return look_match(value) | gfx_line() << 24;
	if (part < LOOK_LAND || part > LOOK_UNITS)
		return 0;
	int can = gfx_available() && (land_there() || ga_possible()) && (part == LOOK_LAND || (part == LOOK_BUILD ? PART_BUILD : PART_UNITS));
	if (value == 0 || (value == 1 && can)) {
		if (part != LOOK_LAND)
			gfx_part(part == LOOK_UNITS, value);
		if (part == LOOK_LAND || value) /* buildings and figures stand on the new land only */
			look_land(value);
		ga_look();
		uis_opt_shown[2] = UIS_GFX_V + gfx_line(); /* Options, if it is open, has nothing to put back */
	}
	int land = ga.wish || gfx_level == GFX_LAND, on = land && (part == LOOK_LAND || (part == LOOK_BUILD ? build_want : unit_want)), r = (on ? 1 : 0) | (can ? LOOK_HERE : 0);
	if (on && (ga.wish || (part == LOOK_BUILD && ga_missing()) || (part == LOOK_UNITS && !unit_there())))
		r |= LOOK_COMING | look_percent() << 16;
	else if (on)
		r |= L.failed || land_easy == LAND_OFF ? LOOK_NOT : land_easy ? LOOK_LESS : 0;
	return r | gfx_line() << 24;
}
