/* Damaged, falling and ruined buildings (gfxbuild.c). Included by gfxfix_tests.c (in the core's tests) and by gfxbuild_alone.c (a program of its own).
 * Needs exe_base to be a stand-in of at least 0xb00000 bytes that can run code, check(), and the building's fake records from dt_building(). */
static int dt_health;
static int __attribute__((thiscall)) dt_level(void *o) { (void)o; return dt_health; }
static struct {
	unsigned char rd[0xa4], pk[0x34], sp[0x90], bd[0x30], chad[0x80], st68[0x168], st64[0x168], method[0x20], obj[0x80], gp[0x900], game[0x900];
	unsigned char *states[32], *vt[0x180 / 4], *list[2100];
	short rect[8];
	WCHAR name[40];
} DT;
static void dt_jump(unsigned char *at, void *to) { at[0] = 0xe9, *(int *)(at + 1) = (int)((unsigned char *)to - (at + 5)); }
static void dt_building(const char *name) /* player 1's building number 3, finished, seen now, at x 500, y 400, half a pixel per step */
{
	int n = 0;
	land_zero(&DT, sizeof DT);
	for (const char *p = "x\\"; *p; p++)
		DT.name[n++] = (WCHAR)*p;
	for (; *name; name++)
		DT.name[n++] = (WCHAR)*name;
	LP(DT.rd, 0x44) = DT.pk, LP(DT.rd, 0x98) = DT.bd, LP(DT.pk, 8) = DT.sp, LI(DT.pk, 0x10) = 100 /* a whole number: 0x91CA30 turns it into a float itself */;
	*(const WCHAR **)(DT.sp + 0x5c) = DT.name, *(unsigned short *)(DT.sp + 0x64) = (unsigned short)n, DT.sp[0x66] = 1;
	LI(DT.bd, 0xc) = 500, LI(DT.bd, 0x10) = 400, LF(DT.bd, 0x14) = 1, LF(DT.bd, 0x18) = 2, *(unsigned *)(DT.bd + 0x1c) = 0xff102030u;
	DT.states[0x68 / 4] = DT.st68, DT.states[0x64 / 4] = DT.st64, *(unsigned char ***)LX(0x00c11d3c) = DT.states;
	DT.st68[0x5c] = DT.st68[0x5d] = DT.st68[0x5e] = 255, LP(DT.method, 0xc) = DT.st68;
	DT.chad[8] = 1, *(short *)(DT.chad + 0xa) = 2003 /* the game counts its buildings from 2000 */, LF(DT.chad, 0x2c) = 192 * 10.5f, LF(DT.chad, 0x30) = 192 * 20.5f, LF(DT.chad, 0x34) = 40;
	dt_jump(LX(0x006534b0), (void *)dt_level), FlushInstructionCache(GetCurrentProcess(), LX(0x006534b0), 5);
	DT.vt[0x118 / 4] = LX(0x006534b0), LP(DT.obj, 0) = (unsigned char *)DT.vt, DT.obj[8] = 4, DT.obj[9] = 1, *(short *)(DT.obj + 0xa) = 2003;
	DT.list[2003] = DT.obj, *(unsigned char ***)(LX(0x00c0ab84) + 28) = DT.list;
	LP(LX(0x00c06214), 0) = DT.gp, LP(LX(0x00c061ec), 0) = DT.game, LI(DT.game, 0x550) = 3000;
	DT.rect[0] = 9, DT.rect[1] = 12, DT.rect[2] = 19, DT.rect[3] = 22, LI(LX(0x00eafef8), 0) = 1, *(short **)LX(0x00eaff04) = DT.rect;
	dt_health = 0, build_chad = DT.chad;
}
static void build_damage_cases(void)
{
	static struct build_pic save[4];
	static float see[BUILD_RUINS];
	float save_px = land_px;
	for (int i = 0; i < 4; i++)
		save[i] = BU.pic[i], BU.pic[i].hurt[0] = BU.pic[i].hurt[1] = BU.pic[i].hurt[2] = BUILD_NO;
	BU.pic[0].hurt[0] = 1, BU.pic[0].hurt[1] = 2, BU.pic[0].hurt[2] = 3;
	dt_building("tower_0m.tga");

	int a = build_now(DT.method, DT.rd);
	for (int l = 0; l <= 6; l++) {
		static const int want[7] = {0, 0, 1, 2, 2, 2, 2};
		dt_health = l, a &= build_level() == l && build_hurt(0, build_level()) == want[l];
	}
	dt_health = 0, a &= build_hurt(0, build_level()) == 0; /* repaired: nothing remembered */
	check(a, "damaged buildings: whole, light and heavy follow the game's own steps, and a repaired one is whole again at once");

	int b = build_hurt(1, 5) == 1;
	BU.pic[0].hurt[1] = BUILD_NO, b &= build_hurt(0, 5) == 1, BU.pic[0].hurt[1] = 2;
	BU.pic[0].hurt[0] = BUILD_NO, b &= build_hurt(0, 2) == 0 && build_hurt(0, 3) == 2, BU.pic[0].hurt[0] = 1;
	check(b, "damaged buildings: a picture that is missing leaves the next better one, in the end the whole one");

	dt_health = 5;
	int c = build_level() == 5;
	DT.obj[8] = 0, c &= build_level() == 0, DT.obj[8] = 4;                                  /* still being built */
	DT.obj[9] = 2, c &= build_level() == 0, DT.obj[9] = 1;                                  /* somebody else's */
	*(short *)(DT.obj + 0xa) = 2004, c &= build_level() == 0, *(short *)(DT.obj + 0xa) = 2003;    /* another one has its place */
	DT.list[2003] = NULL, c &= build_level() == 0, DT.list[2003] = DT.obj;
	DT.vt[0x118 / 4] = LX(0x00401000), c &= build_level() == 0, DT.vt[0x118 / 4] = LX(0x006534b0);
	DT.chad[8] = 200, c &= build_level() == 0, DT.chad[8] = 1;
	*(short *)(DT.chad + 0xa) = -1, c &= build_level() == 0 && !build_now(DT.method, DT.rd), *(short *)(DT.chad + 0xa) = 2003;
	dt_health = 9, c &= build_level() == 0, dt_health = 5;
	check(c, "damaged buildings: whatever is not surely this finished building counts as whole");

	int d = build_now(DT.method, DT.rd);
	DT.st68[0x5c] = 128, d &= !build_now(DT.method, DT.rd), DT.st68[0x5c] = 255;            /* only remembered */
	DT.bd[0x1f] = 128, d &= !build_now(DT.method, DT.rd), DT.bd[0x1f] = 255;                /* fading in */
	LP(DT.method, 0xc) = DT.st64, d &= !build_now(DT.method, DT.rd), LP(DT.method, 0xc) = DT.st68; /* pointed at */
	check(d, "damaged buildings: damage is shown only of what is finished and seen now, never of what is only remembered");

	struct land_inst e;
	D3D11_VIEWPORT v0 = {0, 0, 1000, 800, 0, 1};
	land_zero(&e, sizeof e), LF(DT.bd, 0x20) = 0;
	int f = build_place(&e, &BU.pic[0], DT.method, DT.rd, &v0, 0) == 1 && e.size[1] == 0;
	LF(DT.bd, 0x20) = 40, f &= build_place(&e, &BU.pic[0], DT.method, DT.rd, &v0, 0) == 1 && e.size[1] > .0999f && e.size[1] < .1001f; /* as near as before it sank, or the ground hides its walls */
	LF(DT.bd, 0x20) = 30, e.shade[3] = 77;
	f &= build_cut(&e, DT.rd) == 30 && e.bark == 500 + BUILD_LEFT && e.shade[3] == 77 /* the landscape's tinge stays */ && e.frame[3] == 400 - 30 + 25; /* 100 steps to the left of the middle, half a pixel each, half as steep */
	f &= build_dust(0) == 0 && build_dust(.3f) == 1 && build_dust(1) == 0 && build_dust(1.4f) == 0 && build_dust(.9f) > 0 && build_dust(.9f) < 1;
	check(f, "falling buildings: cut off along the edges of their place, and the dust comes and goes with them");

	land_px = .5f, build_forget();
	unsigned t0 = build_ms();
	build_note(0, 60, .5f, 0x00102030u), build_note(0, 70, .5f, 0x00102030u);
	int g = build_n_ruin == 1 && build_ruin[0].at[2] == 100 && build_ruin[0].unit == 1 && build_ruin[0].pic == 3 && build_ruin[0].tint == 0xff102030u;
	g &= build_ruins_now(t0, see) == 1 && see[0] == 1 && build_ruins_now(t0 + BUILD_RUIN_MS - BUILD_RUIN_FADE / 2, see) == 1 && see[0] > .49f && see[0] < .51f;
	g &= build_ruins_now(t0 + BUILD_RUIN_MS, see) == 0 && build_n_ruin == 0;
	build_note(0, 60, .5f, 0), g &= build_ruins_now(t0 - 1, see) == 0;                       /* the clock went back */
	build_note(0, 60, .5f, 0), DT.rect[0] = 11, g &= build_ruins_now(t0, see) == 0;          /* something new stands there */
	build_note(0, 60, .5f, 0), g &= build_n_ruin == 0, DT.rect[0] = 9;                       /* a farm: the game leaves no ruin */
	build_note(1, 60, .5f, 0), g &= build_n_ruin == 0;                                       /* no picture of its rubble */
	for (int i = 0; i < BUILD_RUINS + 5; i++)
		LF(DT.chad, 0x30) = 192 * 20.f + (float)i, build_note(0, 0, .5f, 0);
	g &= build_n_ruin == BUILD_RUINS && build_ruin[0].at[1] == 192 * 20.f + 5 && build_ruin[BUILD_RUINS - 1].at[1] == 192 * 20.f + BUILD_RUINS + 4;
	build_forget(), g &= build_n_ruin == 0;
	check(g, "ruins: ours lie only where the game has one, fade by its clock, and are forgotten when the clock goes back");

	/* the flames: the same for the same clock, each place in its own time, added to the picture, never cut off */
	static struct land_inst m[BUILD_PUFFS + 1], w[BUILD_PUFFS + 1];
	D3D11_VIEWPORT vp = {0, 0, 1000, 800, 0, 1};
	struct build_part q = {0, 1, PART_FIRE, 8, 4, 32, 62, 0x7c, {10, -60, 40, 60}, {1, .9f, .8f, 0}};
	int h = 1, seen = 0;
	e.tint = 0xff102030u, e.frame[3] = 77, e.shade[3] = 55;
	for (unsigned t = 0; t < 32 * 62; t += 31) {
		h &= build_moves(m, &q, &e, &vp, 500, 400, 1, 2003, t, 0) == 1 && build_moves(w, &q, &e, &vp, 500, 400, 1, 2003, t + 32 * 62 * 500, 0) == 1 && m[0].bark == w[0].bark;
		h &= m[0].frame[2] == -1 && m[0].frame[3] == 0 && m[0].shade[3] == 0 && m[0].shade[0] == 1;
		seen += t == 0 || m[0].bark != w[1].bark, w[1].bark = m[0].bark;
	}
	check(h && seen >= 32, "burning buildings: the flames follow the game's clock alone");

	for (int i = 0; i < 4; i++)
		BU.pic[i] = save[i];
	land_px = save_px, build_chad = NULL, LI(LX(0x00eafef8), 0) = 0, LP(LX(0x00c06214), 0) = LP(LX(0x00c061ec), 0) = NULL;
}
