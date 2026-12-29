/* Unit tests for gameswitch.c (the gameplay pack per match). Included by thunk_test.c after lobbytag_tests.c: it
 * reuses turndelay_tests.c's fake lobby (members with their ronfix_ver values), the fake lobby window pointer and the
 * log capture. The exe is a buffer laid out like the game's image from 0x582000 to 0xCC3000, so every patch site, hook
 * site, the settings pointer and the damage grid sit at their real addresses; the game's rules reload is two fakes
 * that "read" the XML files through the redirect and "build" the grid; the two stubs are entered as the game enters
 * them. The data files are small files in a scratch folder under %TEMP%. None of this runs the game. */

#define GS_T_LO 0x582000u
#define GS_T_HI 0xCC3000u
#define GS_T_CODE_END 0xA28000u /* up to here the image is code: must come back byte for byte */
static unsigned char gs_img[GS_T_HI - GS_T_LO];
static unsigned char gs_t_rec[0x40]; /* the game-settings record */
static unsigned char *gs_t_exe(void) { return gs_img - (GS_T_LO - 0x400000u); }
static unsigned char *gs_t(unsigned va) { return gs_img + (va - GS_T_LO); }

static void gs_t_put(unsigned va, const char *hex)
{
	volatile unsigned char *p = gs_t(va);
	for (; hex[0] && hex[1]; hex += 2, p++) {
		int hi = hex[0] <= '9' ? hex[0] - '0' : hex[0] - 'a' + 10, lo = hex[1] <= '9' ? hex[1] - '0' : hex[1] - 'a' + 10;
		*p = (unsigned char)(hi << 4 | lo);
	}
}
static void gs_t_abs(unsigned va, unsigned target) { *(unsigned *)gs_t(va) = (unsigned)(UINT_PTR)(gs_t_exe() + (target - 0x400000u)); }
/* the image as the game has it: the 8 fix sites, the two set-up calls, the XML loader's entry, the two reload functions */
static void gs_t_fill(void)
{
	volatile unsigned char *z = gs_img;
	for (unsigned i = 0; i < sizeof gs_img; i++)
		z[i] = 0xcc;
	for (int i = 0; i < GS_NSITES; i++) {
		gs_t_put(gs_sites[i].va, gs_sites[i].off);
		if (gs_sites[i].ctx)
			gs_t_put(gs_sites[i].ctx_va, gs_sites[i].ctx);
	}
	gs_t_abs(gs_sites[GS_M4].va, 0xCBE338); /* M4's operand is an address: relocated like the game's */
	gs_t_put(0x584637, "6683b84405000000756ce8caf549008bf085f6");
	gs_t_put(0x5846AD, "6800000105b9"), gs_t_abs(0x5846B3, 0xEB4FD0), gs_t_put(0x5846B7, "e854d52300");
	gs_t_put(GS_VA_XML, "558bec6aff68"), gs_t_abs(GS_VA_XML + 6, 0xAB0243), gs_t_put(GS_VA_XML + 10, "64a10000000050");
	gs_t_put(GS_VA_UNLOAD, "a1"), gs_t_abs(GS_VA_UNLOAD + 1, 0xC061EC), gs_t_put(GS_VA_UNLOAD + 5, "8b15");
	gs_t_abs(GS_VA_UNLOAD + 7, 0xCAB394), gs_t_put(GS_VA_UNLOAD + 11, "56be01000000");
	gs_t_put(GS_VA_LOAD, "558bec64a1000000006aff68");
	gs_t_put(GS_VA_RESTORE, "558bec6aff68"), gs_t_abs(GS_VA_RESTORE + 6, 0xA83530);
	*(unsigned char **)gs_t(GS_VA_SETTINGS) = gs_t_rec;
	*gs_t(GS_VA_STRTAG) = 0x5a;
}
static unsigned gs_t_code_hash(void)
{
	const unsigned char *p = gs_t(GS_T_LO);
	unsigned h = 2166136261u;
	for (unsigned i = 0; i < GS_T_CODE_END - GS_T_LO; i++)
		h = (h ^ p[i]) * 16777619u;
	return h;
}
static void gs_t_grid(unsigned char b)
{
	volatile unsigned char *g = gs_t(GS_VA_GRID);
	for (int i = 0; i < GS_GRID_BYTES; i++)
		g[i] = b;
}
static unsigned gs_t_grid_of(unsigned char b)
{
	unsigned h = 2166136261u;
	for (int i = 0; i < GS_GRID_BYTES; i++)
		h = (h ^ b) * 16777619u;
	return h;
}

/* ---------------------------------------------------------------- game strings, as the XML loader gets them */
static unsigned short gs_t_w[40];
static const unsigned short *gs_t_wp;
static struct gs_str gs_t_s;
static struct gs_str *gs_t_str(const char *text, int start, int ptrform)
{
	int n = 0;
	for (; text[n]; n++)
		gs_t_w[n] = (unsigned char)text[n];
	gs_t_w[n] = 0;
	gs_t_wp = gs_t_w;
	gs_t_s.p = ptrform ? (const unsigned short *)(const void *)&gs_t_wp : gs_t_w;
	gs_t_s.cap = (unsigned short)n, gs_t_s.start = (unsigned short)start, gs_t_s.len = (unsigned short)(n - start);
	gs_t_s.flags = ptrform ? 0 : 1, gs_t_s.tag = 0x5a, gs_t_s.z0 = gs_t_s.z1 = 0;
	return &gs_t_s;
}
/* which of the 13 pack files the loader would open for that name; -1 = the name is left alone */
static int gs_t_maps(const char *text, int start, int ptrform)
{
	void *slot = gs_t_str(text, start, ptrform), *was = slot;
	gs_xml_name(&slot);
	return slot == was ? -1 : (int)((struct gs_str *)slot - gs_names);
}

/* ---------------------------------------------------------------- the game's rules reload, faked */
static int gs_t_unloads, gs_t_loads, gs_t_order, gs_t_flagsum, gs_t_rec_first, gs_t_redirect_seen, gs_t_from_pack;
static unsigned gs_t_f_seen;
static int gs_t_break_grid, gs_t_skip_file = -1;
static int gs_t_rec_is(int a, int b, int c, int d) { return gs_t_rec[0x2A] == a && gs_t_rec[0x34] == b && gs_t_rec[0x35] == c && gs_t_rec[0x36] == d; }
static void __fastcall gs_t_unload(int flag)
{
	gs_t_unloads++, gs_t_order = gs_t_order * 10 + 1, gs_t_flagsum += flag;
	gs_t_rec_first = gs_t_rec_is(0, 0, 0, 7);
}
static void __fastcall gs_t_load(int flag)
{
	gs_t_loads++, gs_t_order = gs_t_order * 10 + 2, gs_t_flagsum += flag;
	gs_t_rec_first &= gs_t_rec_is(0, 0, 0, 7);
	gs_t_redirect_seen = gs_redirect;
	gs_t_f_seen = *(unsigned *)gs_t(0x582B6B); /* fix F's operand while the damage grid is built */
	gs_t_from_pack = 0;
	for (int i = 0; i < GS_NFILES; i++) /* the loader is asked for every rules file by its bare name */
		if (i != gs_t_skip_file)
			gs_t_from_pack += gs_t_maps(gs_files[i], 0, i & 1) == i;
	gs_t_maps("techrules.xml", 0, 0);
	/* the pack's grid, the rules' grid (the game's own files with fix F), or the original's */
	gs_t_grid(gs_t_break_grid && gs_redirect ? 0x33 : gs_t_f_seen != 0x4894 ? 0x11 : gs_t_from_pack ? 0x22 : 0x44);
}

/* the game's own numbers put back from its file (0x5890B0): the damage grid of the start */
static int gs_t_restores;
static unsigned char gs_t_record[0xA00];
static int gs_t_restore(void)
{
	gs_t_restores++, gs_t_order = gs_t_order * 10 + 3;
	gs_t_grid(0x11);
	return 0;
}
static void gs_t_stale(int on) /* a match has ended since (the game sets it, 0x594AA0) */
{
	*(unsigned char **)gs_t(GS_VA_RECORD) = gs_t_record;
	*(int *)(gs_t_record + GS_STALE) = on;
}

/* ---------------------------------------------------------------- the stubs, entered as the game enters them */
void *gs_t_stub;
int gs_t_reg[7], gs_t_esp0, gs_t_esp1, gs_t_esp_t, gs_t_ret, gs_t_tcalls, gs_t_after[3];
extern char gs_t_target[] __asm__("gs_t_target");
/* the game's `call 0xA23C10` with known register values; gs_t_target stands for 0xA23C10 */
__attribute__((naked, used)) static void gs_run_setup(void)
{
	__asm__ volatile(
		"pushl %ebx\n\t"
		"pushl %esi\n\t"
		"pushl %edi\n\t"
		"pushl %ebp\n\t"
		"movl $0x11111111, %eax\n\t"
		"movl $0x22222222, %ecx\n\t"
		"movl $0x33333333, %edx\n\t"
		"movl $0x44444444, %ebx\n\t"
		"movl $0x55555555, %esi\n\t"
		"movl $0x66666666, %edi\n\t"
		"movl $0x77777777, %ebp\n\t"
		"movl %esp, _gs_t_esp0\n\t"
		"call *_gs_t_stub\n\t"
		"movl %esp, _gs_t_esp1\n\t"
		"movl %eax, _gs_t_ret\n\t"
		"movl %ebx, _gs_t_after\n\t"
		"movl %esi, _gs_t_after+4\n\t"
		"movl %edi, _gs_t_after+8\n\t"
		"popl %ebp\n\t"
		"popl %edi\n\t"
		"popl %esi\n\t"
		"popl %ebx\n\t"
		"ret\n"
		".globl gs_t_target\n"
		"gs_t_target:\n\t"
		"movl %eax, _gs_t_reg\n\t"
		"movl %ecx, _gs_t_reg+4\n\t"
		"movl %edx, _gs_t_reg+8\n\t"
		"movl %ebx, _gs_t_reg+12\n\t"
		"movl %esi, _gs_t_reg+16\n\t"
		"movl %edi, _gs_t_reg+20\n\t"
		"movl %ebp, _gs_t_reg+24\n\t"
		"movl %esp, _gs_t_esp_t\n\t"
		"incl _gs_t_tcalls\n\t"
		"movl $0xABCD, %eax\n\t"
		"ret\n");
}
static int gs_t_setup(void *stub) /* 1 = the game's call arrived at its target exactly as it was made */
{
	gs_t_stub = stub, gs_t_tcalls = 0;
	gs_run_setup();
	return gs_t_tcalls == 1 && gs_t_reg[0] == 0x11111111 && gs_t_reg[1] == 0x22222222 && gs_t_reg[2] == 0x33333333 && gs_t_reg[3] == 0x44444444 &&
	       gs_t_reg[4] == 0x55555555 && gs_t_reg[5] == 0x66666666 && gs_t_reg[6] == 0x77777777 && gs_t_esp_t == gs_t_esp0 - 4 && gs_t_esp1 == gs_t_esp0 &&
	       gs_t_ret == 0xABCD && gs_t_after[0] == 0x44444444 && gs_t_after[1] == 0x55555555 && gs_t_after[2] == 0x66666666;
}

void *gs_t_xml;
int gs_t_x[6], gs_t_xafter[4];
extern char gs_t_xml_back[] __asm__("gs_t_xml_back");
/* a caller of the XML loader: this in ECX, three arguments on the stack, the loader takes them off (ret 12).
 * gs_t_xml_back stands for 0xA279E5, the loader's sixth byte. */
__attribute__((naked, used)) static int gs_run_xml(void *self, void *res, void *name, void *third)
{
	__asm__ volatile(
		"pushl %ebp\n\t"
		"movl %esp, %ebp\n\t"
		"pushl %ebx\n\t"
		"pushl %esi\n\t"
		"pushl %edi\n\t"
		"movl 8(%ebp), %ecx\n\t"
		"movl $0x44444444, %ebx\n\t"
		"movl $0x55555555, %esi\n\t"
		"movl $0x66666666, %edi\n\t"
		"pushl 20(%ebp)\n\t"
		"pushl 16(%ebp)\n\t"
		"pushl 12(%ebp)\n\t"
		"call *_gs_t_xml\n\t"
		"movl %ebx, _gs_t_xafter\n\t"
		"movl %esi, _gs_t_xafter+4\n\t"
		"movl %edi, _gs_t_xafter+8\n\t"
		"leal -12(%ebp), %edx\n\t"
		"subl %esp, %edx\n\t"
		"movl %edx, _gs_t_xafter+12\n\t" /* 0 = the three arguments are off the stack and nothing else moved */
		"popl %edi\n\t"
		"popl %esi\n\t"
		"popl %ebx\n\t"
		"popl %ebp\n\t"
		"ret\n"
		".globl gs_t_xml_back\n"
		"gs_t_xml_back:\n\t"
		"movl %ecx, _gs_t_x\n\t"
		"movl 8(%ebp), %eax\n\t"
		"movl %eax, _gs_t_x+4\n\t"
		"movl 12(%ebp), %eax\n\t"
		"movl %eax, _gs_t_x+8\n\t"
		"movl 16(%ebp), %eax\n\t"
		"movl %eax, _gs_t_x+12\n\t"
		"movl (%esp), %eax\n\t"
		"movl %eax, _gs_t_x+16\n\t"      /* the loader's own push -1 */
		"leal 4(%esp), %eax\n\t"
		"subl %ebp, %eax\n\t"
		"movl %eax, _gs_t_x+20\n\t"      /* 0 = ebp is the frame the loader's push ebp / mov ebp, esp makes */
		"addl $4, %esp\n\t"
		"popl %ebp\n\t"
		"movl $0x1234, %eax\n\t"
		"ret $12\n");
}

/* ---------------------------------------------------------------- the data files, in a scratch folder */
static char gs_t_dir[MAX_PATH];
static const char *const gs_t_dirs[5] = { "", "Data\\", "ronfix\\", "ronfix\\gameplay1\\", GS_DIR };
static void gs_t_path(char *out, const char *sub, const char *file)
{
	lstrcpyA(out, gs_t_dir);
	lstrcatA(out, sub);
	lstrcatA(out, file);
}
/* writes the 13 files and returns their fingerprint, computed here from what was written */
static unsigned gs_t_files(const char *sub, const char *tag, unsigned *two)
{
	unsigned h = 2166136261u;
	for (int i = 0; i < GS_NFILES; i++) {
		char p[MAX_PATH], text[80];
		DWORD w;
		int n = wsprintfA(text, "<%s file=\"%s\"/>\r\n", tag, gs_files[i]);
		gs_t_path(p, sub, gs_files[i]);
		HANDLE f = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
		if (f != INVALID_HANDLE_VALUE) {
			WriteFile(f, text, (DWORD)n, &w, NULL);
			CloseHandle(f);
		}
		for (int k = 0; k < n; k++)
			h = (h ^ (unsigned char)text[k]) * 16777619u;
		if (i == 1)
			*two = h;
	}
	return h;
}
static void gs_t_cleanup(void)
{
	char p[MAX_PATH];
	for (int d = 1; d <= 4; d += 3)
		for (int i = 0; i < GS_NFILES; i++) {
			gs_t_path(p, gs_t_dirs[d], gs_files[i]);
			DeleteFileA(p);
		}
	for (int d = 4; d >= 0; d--) {
		gs_t_path(p, gs_t_dirs[d], "");
		RemoveDirectoryA(p);
	}
}

static unsigned char gs_t_peer[2][0x40]; /* network player objects: flags at PEER_FLAGS (4 = this PC) */
static void gs_t_lobby(const char *a, const char *b) /* A = this PC, B = a friend; what each says in ronfix_ver */
{
	td_lobby_ab("1", "1");
	td_lob[0].ver = a, td_lob[1].ver = b;
}
static void gs_t_ready(void) /* this PC takes part again (after a test made it step back) */
{
	gs_ready = 1, gs_loaded = 0, gs_redirect = 0;
	gs_tag();
}

static void test_gameswitch(void)
{
	char why[128], p[MAX_PATH];
	unsigned all = 0, two = 0, want_orig, want_pack, two_orig = 0, two_pack = 0;
	int bad = -1;
	exe_base = (unsigned char *)&lf_setup_ptr - RVA_SETUPWIN_PTR;
	lf_setup_ptr = (void *)0x1234;
	td_get_members = td_fake_members, td_get_member_prop = td_fake_member_prop, td_get_owner = td_fake_owner;
	lf_game_lobby = 0, td_lobby = (void *)0x9000;
	lt_enabled = 1;
	zero(seen, sizeof seen);
	gamefix_version = 0;
	gs_rules_on = gs_rules_ready = 0; /* this test is the pack's; test_gamerules covers the rules */

	/* 1. what this PC says about itself, and what it accepts from others */
	lt_set_release(19, "0.19");
	gs_ready = 1, gs_tag();
	int v1 = !lstrcmpA(lt_val, "19:0.19:g1");
	gs_tag();
	int v2 = !lstrcmpA(lt_val, "19:0.19:g1");
	gs_ready = 0, gs_tag();
	int v3 = !lstrcmpA(lt_val, "19:0.19");
	lt_set_release(19, "");
	gs_ready = 1, gs_tag();
	int v4 = !lstrcmpA(lt_val, "19::g1") && lt_parse(lt_val, why, 16) == 19 && gs_parse(lt_val) == 1;
	lt_val[0] = 0, gs_tag();
	check(v1 && v2 && v3 && v4 && !lt_val[0],
	      "switch: our lobby value gets a third part g1 while this PC takes part, loses it when not, and nothing is said without a release number");
	check(gs_parse("19:0.19:g1") == 1 && gs_parse("20:0.20:g2") == 2 && gs_parse("19:0.19:g1:later") == 1 && gs_parse("19:0.19:g12") == 12,
	      "switch: a member's value names the pack it has ready; a later release may add a fourth part");
	check(!gs_parse("19:0.19") && !gs_parse("19") && !gs_parse("") && !gs_parse("19:0.19:") && !gs_parse("19:0.19:g") && !gs_parse("19:0.19:g0") &&
	          !gs_parse("19:0.19:g1x") && !gs_parse("19:0.19:x1") && !gs_parse("19:0.19:g123") && !gs_parse("banana:x:g1") && !gs_parse("19:<b>:g1"),
	      "switch: no third part, junk in it, or a value that is no release at all means no pack");
	gs_ready = 0;

	/* 2. the fingerprint of the 13 data files */
	GetTempPathA(MAX_PATH - 80, gs_t_dir);
	wsprintfA(gs_t_dir + lstrlenA(gs_t_dir), "ronfix-gs-test-%lu\\", GetCurrentProcessId());
	for (int d = 0; d < 5; d++) {
		gs_t_path(p, gs_t_dirs[d], "");
		CreateDirectoryA(p, NULL);
	}
	want_orig = gs_t_files("Data\\", "original", &two_orig);
	want_pack = gs_t_files(GS_DIR, "pack", &two_pack);
	gs_t_path(p, GS_DIR, "");
	int f1 = gs_fingerprint(p, &all, &two) && all == want_pack && two == two_pack && want_pack != want_orig;
	gs_t_path(p, "Data\\", "");
	int f2 = gs_fingerprint(p, &all, &two) && all == want_orig && two == two_orig;
	check(f1 && f2, "switch: the fingerprint is FNV-1a 32 over the 13 files in a fixed order, balance.xml and unitrules.xml first");
	gs_t_path(p, "Data\\", "help.xml");
	DeleteFileA(p);
	gs_t_path(p, "Data\\", "");
	check(!gs_fingerprint(p, &all, &two), "switch: a missing file means no fingerprint");
	gs_t_files("Data\\", "original", &two_orig);
	gs_want_orig = want_orig, gs_want_pack = want_pack;

	/* 3. only a PC where everything is as expected takes part; any other PC changes nothing in the game */
	gs_t_fill();
	unsigned h0 = gs_t_code_hash();
	lt_set_release(19, "0.19");
	gs_switch = 0;
	gs_init(gs_t_exe(), gs_t_dir);
	check(!gs_ready && gs_t_code_hash() == h0 && !lstrcmpA(lt_val, "19:0.19"), "switch: with Switch=0 nothing is written and nothing is announced");
	gs_switch = 1, gamefix_version = 1;
	gs_init(gs_t_exe(), gs_t_dir);
	int c1 = !gs_ready && gs_t_code_hash() == h0 && has_ci(gs_not, "classic gameplay pack");
	gamefix_version = -1;
	gs_init(gs_t_exe(), gs_t_dir);
	check(c1 && !gs_ready && gs_t_code_hash() == h0, "switch: the classic pack ([gamefix] Version=1, also when its files went missing) wins: nothing written");
	gamefix_version = 0;
	int refused = 0;
	for (int i = 0; i < GS_NSITES; i++) { /* one byte off at each of the 8 fix sites in turn */
		*gs_t(gs_sites[i].va + gs_sites[i].n - 1) ^= 0x40;
		gs_init(gs_t_exe(), gs_t_dir);
		*gs_t(gs_sites[i].va + gs_sites[i].n - 1) ^= 0x40;
		refused += !gs_ready && gs_t_code_hash() == h0 && has_ci(gs_not, "unexpected code at a fix site");
	}
	*gs_t(0x6DC73C) ^= 1; /* G3: the instruction before the site */
	gs_init(gs_t_exe(), gs_t_dir);
	*gs_t(0x6DC73C) ^= 1;
	check(refused == GS_NSITES && !gs_ready && gs_t_code_hash() == h0,
	      "switch: an unexpected byte at any of the 8 fix sites, or in the code around one -> this PC does not take part, nothing written");
	static const unsigned odd_at[7] = { 0x584642, 0x5846B4, 0x5846B8, GS_VA_XML + 3, GS_VA_UNLOAD + 12, GS_VA_LOAD + 4, GS_VA_RESTORE + 5 };
	refused = 0;
	for (int i = 0; i < 7; i++) {
		*gs_t(odd_at[i]) ^= 0x10;
		gs_init(gs_t_exe(), gs_t_dir);
		*gs_t(odd_at[i]) ^= 0x10;
		refused += !gs_ready && gs_t_code_hash() == h0 && has_ci(gs_not, "unexpected code in");
	}
	check(refused == 7, "switch: unexpected code at a set-up call, in the XML loader's entry or in a reload function -> does not take part, nothing written");
	gs_want_orig ^= 1;
	gs_init(gs_t_exe(), gs_t_dir);
	int d1 = !gs_ready && gs_t_code_hash() == h0 && has_ci(gs_not, "not the original ones");
	gs_want_orig ^= 1, gs_want_pack ^= 1;
	gs_init(gs_t_exe(), gs_t_dir);
	int d2 = !gs_ready && gs_t_code_hash() == h0 && has_ci(gs_not, "are not pack 1");
	gs_want_pack ^= 1;
	gs_t_path(p, GS_DIR, "soundtypes.xml");
	DeleteFileA(p);
	gs_init(gs_t_exe(), gs_t_dir);
	int d3 = !gs_ready && gs_t_code_hash() == h0 && has_ci(gs_not, "are not (all) in ronfix");
	gs_t_files(GS_DIR, "pack", &two_pack);
	check(d1 && d2 && d3 && !lstrcmpA(lt_val, "19:0.19"),
	      "switch: other data files in Data, other files in ronfix\\gameplay1, or one of the 13 missing there -> does not take part, nothing written");
	gs_init(gs_t_exe(), gs_t_dir);
	unsigned char *xa = gs_t(GS_VA_XML), *sa = gs_t(GS_VA_SETUP_A), *sb = gs_t(GS_VA_SETUP_B);
	check(gs_ready && !lstrcmpA(lt_val, "19:0.19:g1") && gs_sites_state(&bad) == 0 && !gs_loaded && !gs_redirect,
	      "switch: everything as expected -> this PC takes part and says g1; the rules and the 8 fix sites stay the original");
	check(xa[0] == 0xE9 && xa + 5 + *(int *)(xa + 1) == (unsigned char *)(void *)gs_xml_stub && gs_xml_back == xa + 5 && xa[5] == 0x68 &&
	          sa[0] == 0xE8 && sa + 5 + *(int *)(sa + 1) == (unsigned char *)(void *)gs_setup_a && gs_setup_a_orig == gs_t_exe() + (0xA23C10 - 0x400000) &&
	          sb[0] == 0xE8 && sb + 5 + *(int *)(sb + 1) == (unsigned char *)(void *)gs_setup_b && gs_setup_b_orig == gs_t_exe() + (0x7C1C10 - 0x400000) &&
	          gs_fn_unload == (gs_reload_fn)(void *)gs_t(GS_VA_UNLOAD) && gs_fn_load == (gs_reload_fn)(void *)gs_t(GS_VA_LOAD),
	      "switch: the three hooks: both set-up calls go through the stubs to their own targets, the XML loader's first five bytes are the jump");
	unsigned h1 = gs_t_code_hash(); /* the image with the hooks in: what it must be again after every switch back */

	/* 4. the code fixes: written for the pack, the game's own bytes restored after */
	int w1 = gs_write_sites(1) && gs_sites_state(&bad) == 1;
	unsigned char *g2 = gs_t(0x738F52), *g3 = gs_t(0x6DC743), *g4 = gs_t(0x737398), *g7 = gs_t(0x5AD603), *hh = gs_t(0x627DBF);
	check(w1 && *(unsigned *)gs_t(0x582B6B) == 0x4894 && *gs_t(0x582B6A) == 0x05 && *gs_t(0x609ABC) == 0xEB && *gs_t(0x624A9E) == 0xBC &&
	          *gs_t(0x624A9D) == 0x05 && *gs_t(0x624A9F) == 0x16,
	      "switch: pack code: fix F's operand 0x4894, G1 jmp, G5 notice 0x16BC, nothing beside them touched");
	check(*(unsigned *)gs_t(0x60984E) == (unsigned)(UINT_PTR)(gs_t_exe() + (0xCBE340 - 0x400000u)) && *gs_t(0x60984D) == 0x05 && *gs_t(0x609852) == 0xcc,
	      "switch: pack code: M4's operand is the relocated address of the radius-4 count, the instruction around it untouched");
	check(g2[0] == 0xE9 && g2 + 5 + *(int *)(g2 + 1) == (unsigned char *)(void *)g2_thunk && g2[5] == 0x90 && g2[6] == 0x90 && g2[7] == 0xcc &&
	          g3[0] == 0xE9 && g3 + 5 + *(int *)(g3 + 1) == (unsigned char *)(void *)g3_thunk && g3[5] == 0x90 && g3[8] == 0x90 && g3[9] == 0xcc &&
	          g4[0] == 0xE9 && g4 + 5 + *(int *)(g4 + 1) == (unsigned char *)(void *)g4_thunk && g4[5] == 0xcc &&
	          g7[0] == 0xE9 && g7 + 5 + *(int *)(g7 + 1) == (unsigned char *)(void *)g7_thunk && g7[5] == 0xcc &&
	          hh[0] == 0xE9 && hh + 5 + *(int *)(hh + 1) == (unsigned char *)(void *)h1_thunk && hh[5] == 0x90 && hh[9] == 0x90 && hh[10] == 0xcc,
	      "switch: pack code: G2, G3, G4, G7 and H1 are jumps to their thunks, padded with NOPs to the end of the replaced instructions");
	check(rf_g2_back == gs_t(0x738F59) && rf_g3_wgloop == gs_t(0x6DC74C) && rf_g4_orig == gs_t(0x6DC490) && rf_g7_back == gs_t(0x5AD608) &&
	          rf_h1_back == gs_t(0x627DC9) && rf_h1_players == gs_t(0xE3A390),
	      "switch: the thunks return into the game at the addresses the classic pack uses");
	*gs_t(0x737398) = 0xE8;
	int mixed = gs_sites_state(&bad) == -1;
	check(gs_write_sites(0) && gs_sites_state(&bad) == 0 && gs_t_code_hash() == h1 && mixed,
	      "switch: restoring gives the image back byte for byte; a half-written state is recognised as neither");

	/* 5. the file name the XML loader gets */
	gs_redirect = 0;
	int m0 = gs_t_maps("unitrules.xml", 0, 0) == -1;
	gs_redirect = 1;
	void *slot = gs_t_str("unitrules.xml", 0, 0);
	gs_xml_name(&slot);
	const struct gs_str *r = slot;
	static const unsigned short wantw[] = L"ronfix\\gameplay1\\Data\\unitrules.xml";
	check(m0 && r == &gs_names[1] && r->len == 35 && r->cap == 35 && r->start == 0 && r->flags == 1 && r->tag == 0x5a && !r->z0 && !r->z1 &&
	          bytes_eq(r->p, wantw, sizeof wantw) && sizeof(struct gs_str) == 0x14,
	      "switch: while the pack is wanted, unitrules.xml becomes a game string naming ronfix\\gameplay1\\Data\\unitrules.xml; not otherwise");
	int all13 = 1;
	for (int i = 0; i < GS_NFILES; i++)
		all13 &= gs_t_maps(gs_files[i], 0, 0) == i;
	check(all13 && gs_t_maps("TYPENAMES.XML", 0, 0) == 11 && gs_t_maps("Balance.xml", 0, 1) == 0 && gs_t_maps("xx:rules.xml", 3, 1) == 9 &&
	          gs_t_maps("12345help.xml", 5, 0) == 5,
	      "switch: all 13 names map, in any letter case, for both forms of a game string and with a start offset");
	check(gs_t_maps("techrules.xml", 0, 0) == -1 && gs_t_maps("data\\unitrules.xml", 0, 0) == -1 && gs_t_maps("unitrules.xmlx", 0, 0) == -1 &&
	          gs_t_maps("unitrules.xm", 0, 0) == -1 && gs_t_maps("", 0, 0) == -1 && gs_t_maps("anim_graphics.xml", 0, 0) == -1 &&
	          gs_t_maps("a_file_name_that_is_far_too_long.xml", 0, 0) == -1,
	      "switch: files the pack does not carry, names with a folder, and near misses are left alone");

	/* 6. the XML loader's entry stub, entered as the game's callers enter the loader */
	gs_t_xml = (void *)gs_xml_stub, gs_xml_back = gs_t_xml_back;
	struct gs_str *nm = gs_t_str("rules.xml", 0, 0);
	int ret = gs_run_xml((void *)0xC0FFEE, (void *)0x1001, nm, (void *)0x3003);
	check(ret == 0x1234 && gs_t_x[0] == 0xC0FFEE && gs_t_x[1] == 0x1001 && gs_t_x[2] == (int)(UINT_PTR)&gs_names[9] && gs_t_x[3] == 0x3003 &&
	          gs_t_x[4] == -1 && gs_t_x[5] == 0 && gs_t_xafter[0] == 0x44444444 && gs_t_xafter[1] == 0x55555555 && gs_t_xafter[2] == 0x66666666 &&
	          gs_t_xafter[3] == 0,
	      "switch: XML stub: only the file name argument changes; this, the other arguments, registers and stack reach the loader as sent");
	gs_redirect = 0;
	nm = gs_t_str("rules.xml", 0, 0);
	ret = gs_run_xml((void *)0xC0FFEE, (void *)0x1001, nm, (void *)0x3003);
	check(ret == 0x1234 && gs_t_x[2] == (int)(UINT_PTR)nm && gs_t_x[0] == 0xC0FFEE && gs_t_x[4] == -1 && gs_t_xafter[3] == 0,
	      "switch: XML stub: with the original rules wanted the call passes through unchanged");
	gs_xml_back = gs_t(GS_VA_XML) + 5;

	/* 7. the decision, from data every client sees */
	static const char G1[] = "19:0.19:g1";
	gs_t_lobby(G1, G1);
	check(gs_decide((void *)0x9000, why, sizeof why) == 1, "switch: every lobby member says g1 -> the pack");
	gs_t_lobby(G1, "19:0.19");
	check(!gs_decide((void *)0x9000, why, sizeof why) && !lstrcmpA(why, "BBBB2222BBBB2222 has no gameplay pack 1 ready (or has not said so yet)"),
	      "switch: one player with IRoN but without the pack -> the original game, and who");
	gs_t_lobby(G1, 0);
	int n1 = !gs_decide((void *)0x9000, why, sizeof why);
	gs_t_lobby(G1, "20:0.20:g2");
	int n2 = !gs_decide((void *)0x9000, why, sizeof why);
	gs_t_lobby(0, G1);
	check(n1 && n2 && !gs_decide((void *)0x9000, why, sizeof why),
	      "switch: a player without IRoN, with another pack, or the host without it -> the original game (there is no host switch)");
	gs_t_lobby(G1, G1);
	lf_strcpy(slots[3].a, "CCCC3333CCCC3333", 48);
	int s1 = !gs_decide((void *)0x9000, why, sizeof why) && !lstrcmpA(why, "slot 3 (CCCC3333CCCC3333) is not a lobby member with gameplay pack 1");
	gs_t_lobby(G1, G1);
	lf_strcpy(slots[4].b, "76561198000000009", 48);
	check(s1 && !gs_decide((void *)0x9000, why, sizeof why), "switch: a human in a slot who is not a lobby member with the pack -> the original game");
	gs_t_lobby(G1, G1);
	int o1 = !gs_decide(0, why, sizeof why) && !lstrcmpA(why, "game lobby not known yet");
	slots_valid = 0;
	int o2 = !gs_decide((void *)0x9000, why, sizeof why);
	gs_t_lobby(G1, G1);
	td_nlob = 1;
	zero(&slots[1], sizeof slots[1]);
	int o3 = gs_decide((void *)0x9000, why, sizeof why) == 1;
	gs_ready = 0, lf_strcpy(gs_not, "for a test", sizeof gs_not);
	check(o1 && o2 && o3 && !gs_decide((void *)0x9000, why, sizeof why) && !lstrcmpA(why, "for a test"),
	      "switch: no lobby or slot table yet -> original; alone with AI players -> the pack; a PC that does not take part -> original, with its reason");
	gs_t_ready();

	/* 8. in the lobby window: decided at once, withdrawn when someone without it joins, frozen in the countdown */
	DWORD t = GetTickCount() - 20000;
	gs_fn_unload = gs_t_unload, gs_fn_load = gs_t_load, gs_fn_restore = gs_t_restore;
	gs_setup_a_orig = gs_t_target, gs_setup_b_orig = gs_t_target;
	gs_grid_want[0] = gs_t_grid_of(0x11), gs_grid_want[1] = gs_t_grid_of(0x22);
	gs_t_grid(0x11);
	gs_t_rec[0x2A] = 5, gs_t_rec[0x34] = 1, gs_t_rec[0x35] = 2, gs_t_rec[0x36] = 0; /* as in the menu, not as at the first load */
	gs_t_peer[0][PEER_FLAGS] = 4, gs_t_peer[1][PEER_FLAGS] = 0;
	seen[0].ptr = gs_t_peer[0], seen[1].ptr = gs_t_peer[1];
	gs_t_lobby(G1, G1);
	cap_clear();
	gs_tick(1, 0, 1, t);
	gs_tick(1, 0, 0, t + 300);
	check(gs_decided == 1 && count_of("GAMEPLAY pack 1 ON for this lobby") == 1 && gs_sites_state(&bad) == 0 && !gs_loaded && !gs_t_loads,
	      "switch: agreed in the lobby -> logged; nothing is loaded or patched in the lobby");
	unsigned reads = td_reads;
	gs_tick(1, 0, 0, t + 350);
	gs_tick(1, 0, 0, t + 600);
	check(td_reads > reads && count_of("GAMEPLAY pack 1 ON for this lobby") == 1, "switch: read again every 250 ms, an unchanged decision is not logged again");
	td_lob[1].ver = "19:0.19";
	gs_tick(1, 0, 0, t + 900);
	int off1 = gs_decided == 0 && count_of("GAMEPLAY pack off for this lobby: BBBB2222BBBB2222 has no gameplay pack 1 ready") == 1;
	td_lob[1].ver = G1;
	gs_tick(1, 0, 0, t + 1200);
	check(off1 && gs_decided == 1 && count_of("GAMEPLAY pack 1 ON for this lobby") == 2, "switch: a player without it joins -> original, and who; he leaves -> the pack again");
	td_lob[1].ver = "19:0.19"; /* core v25: changed 100 ms after the last read, as the countdown starts */
	slots[0].v[10] = 2;
	gs_tick(1, 0, 0, t + 1300);
	int edge = gs_frozen && gs_decided == 0 && count_of("GAMEPLAY start countdown: the original game for this match (final)") == 1;
	slots[0].v[10] = 1; /* the host cancels it */
	td_lob[1].ver = G1;
	gs_tick(1, 0, 0, t + 1400);
	check(edge && !gs_frozen && !gs_pending, "switch: a change just before the countdown counts: decided again at the tick the countdown shows, then final");
	slots[0].v[10] = 2; /* the host starts the countdown */
	gs_tick(1, 0, 0, t + 1500);
	td_lob[1].ver = 0;
	reads = td_reads;
	gs_tick(1, 0, 0, t + 1800);
	check(gs_frozen && gs_pending && gs_decided == 1 && td_reads == reads && count_of("GAMEPLAY start countdown: the gameplay pack for this match (final)") == 1,
	      "switch: countdown -> the decision is final and logged; no more reads, a late change moves nothing");
	td_lob[1].ver = G1;

	/* 9. session set-up of that match: the stub loads the pack, exactly once, and the game's call goes on untouched */
	gs_t_unloads = gs_t_loads = gs_t_order = gs_t_flagsum = 0;
	int reg = gs_t_setup((void *)gs_setup_a);
	check(reg, "switch: set-up stub: the game's call reaches its target with every register and the stack as the game left them, and returns its result");
	check(gs_loaded == 1 && gs_t_order == 12 && gs_t_flagsum == 0 && gs_t_rec_first && gs_t_rec_is(5, 1, 2, 0),
	      "switch: the reload is the game's unload then load, both with flag 0, with the settings bytes 0,0,0,7 during it and put back after");
	check(gs_t_f_seen == 0x4894 && gs_t_redirect_seen == 1 && gs_t_from_pack == GS_NFILES && gs_sites_state(&bad) == 1 && gs_redirect == 1 &&
	          gs_grid_seen == gs_grid_want[1] && count_of("GAMEPLAY pack 1 loaded for this session") == 1,
	      "switch: the code fixes are in before the rules load, all 13 files come from the pack, the damage grid is the pack's: logged");
	gs_tick(0, 1, 0, t + 2100); /* the lobby window closes: the match loads */
	gs_tick(0, 0, 0, t + 30000);
	check(count_of("GAMEPLAY note") == 0 && !gs_await, "switch: a match whose set-up was seen leaves no warning behind");
	int again = gs_t_loads;
	reg = gs_t_setup((void *)gs_setup_a); /* a second set-up from the same lobby window is not that match */
	check(reg && gs_loaded == 0 && gs_t_loads == again + 1 && gs_redirect == 0 && gs_sites_state(&bad) == 0 && gs_t_code_hash() == h1 &&
	          gs_grid_seen == gs_grid_want[0] && gs_t_rec_is(5, 1, 2, 0) && count_of("other players are connected, but no start countdown was seen") == 1 &&
	          count_of("GAMEPLAY original rules loaded again") == 1,
	      "switch: a set-up with other players but no countdown -> the original: redirect off, the image byte for byte as before, the grid the original's");

	/* 10. the next lobby does not agree: the match starts with the original rules, nothing is reloaded */
	slots[0].v[10] = 0;
	gs_tick(1, 0, 1, t + 40000);
	td_lob[1].ver = "19:0.19";
	gs_tick(1, 0, 0, t + 40300);
	slots[0].v[10] = 5;
	gs_tick(1, 0, 0, t + 40600);
	again = gs_t_loads;
	cap_clear();
	gs_pending_at = GetTickCount();
	reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == 0 && gs_t_loads == again && count_of("GAMEPLAY session set-up: the original game, already loaded (multiplayer: BBBB2222BBBB2222 has no") == 1,
	      "switch: a lobby that did not agree -> the original game stays loaded, no reload, and the log says why");
	slots[0].v[10] = 0;

	/* 11. a cancelled countdown switched nothing; a lobby that closes in its countdown without a set-up is noted */
	gs_tick(1, 0, 1, t + 50000);
	td_lob[1].ver = G1;
	gs_tick(1, 0, 0, t + 50300);
	slots[0].v[10] = 3;
	gs_tick(1, 0, 0, t + 50600);
	int pend = gs_pending;
	slots[0].v[10] = 1; /* the host cancels */
	gs_tick(1, 0, 0, t + 50900);
	check(pend && !gs_pending && !gs_frozen && gs_loaded == 0 && gs_t_loads == again, "switch: a cancelled countdown: nothing was switched, nothing is pending");
	slots[0].v[10] = 4;
	gs_tick(1, 0, 0, t + 51200);
	cap_clear();
	gs_tick(0, 1, 0, t + 51500);
	gs_tick(0, 0, 0, t + 60000);
	gs_tick(0, 0, 0, t + 51500 + 90000); /* a slow load is not "no set-up" (core v26; 20 s before) */
	int early = count_of("GAMEPLAY note");
	gs_tick(0, 0, 0, t + 51500 + GS_PENDING_MS + 100);
	check(count_of("GAMEPLAY for this match: gameplay pack 1") == 1 && !early && count_of("GAMEPLAY note: a lobby closed during its start countdown and no session set-up followed") == 1,
	      "switch: lobby closed in its countdown: the match's mode is logged; if no set-up follows within 10 minutes, that is logged once");
	gs_pending_at = GetTickCount() - 40000, gs_pending = 1;
	zero(seen, sizeof seen); /* back in the menu, alone */
	gs_solo = 0;
	reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == 0 && gs_t_loads == again, "switch: a countdown seen long ago does not count for a later single-player session");
	/* a room with nobody else in it: the match's set-up follows, so ten minutes into it there is nothing to note
	 * (two players' logs, 2026-12-24: the note came in the middle of their matches) */
	gs_pending = 1, gs_pending_at = GetTickCount();
	gs_tick(0, 1, 0, t + 700000);
	int armed = gs_await;
	reg = gs_t_setup((void *)gs_setup_a);
	cap_clear();
	gs_tick(0, 0, 0, t + 700000 + GS_PENDING_MS + 100);
	check(armed && reg && !gs_await && count_of("GAMEPLAY note") == 0, "switch: a match from a room without other players leaves no warning behind either");
	/* core v26: a slow load (2026-12-01: the set-up came 39 s after the countdown, one player 38 s behind at the first
	 * sync point) still uses the lobby's decision while other players are connected */
	seen[0].ptr = gs_t_peer[0], seen[1].ptr = gs_t_peer[1]; /* this PC and one other player */
	gs_gen++, gs_decided = GS_M_PACK, gs_pending = 1, gs_pending_at = GetTickCount() - 40000;
	cap_clear();
	reg = gs_t_setup((void *)gs_setup_a);
	int slow = reg && gs_loaded == GS_M_PACK && count_of("multiplayer: every player in the lobby has the pack ready") == 1;
	gs_pending = 1, gs_pending_at = GetTickCount() - 40000; /* the same lobby window's decision is not used twice */
	cap_clear();
	reg = gs_t_setup((void *)gs_setup_a);
	int once = reg && gs_loaded == GS_M_ORIG && count_of("other players are connected, but no start countdown was seen") == 1;
	check(slow && once, "switch: a load longer than 30 s still uses the lobby's decision (core v26), once per lobby window");
	zero(seen, sizeof seen);
	again = gs_t_loads;
	slots[0].v[10] = 0;

	/* 12. alone: [gamefix] Solo decides; the saved-game path goes through the same switch */
	cap_clear();
	gs_solo = 1;
	reg = gs_t_setup((void *)gs_setup_a);
	int solo_on = reg && gs_loaded == 1 && gs_sites_state(&bad) == 1 && count_of("no other player: [gamefix] Solo=1") == 1;
	again = gs_t_loads;
	reg = gs_t_setup((void *)gs_setup_b);
	int same = reg && gs_loaded == 1 && gs_t_loads == again + 1;
	gs_solo = 0;
	reg = gs_t_setup((void *)gs_setup_b);
	check(solo_on && same && reg && gs_loaded == 0 && gs_t_loads == again + 2 && gs_t_code_hash() == h1,
	      "switch: alone with Solo=1 -> the pack; the same mode again -> loaded again (the game has put its own numbers back since); with Solo=0 the saved-game path loads the original back");

	/* 13. never play on in a half-switched state */
	gs_solo = 1, gs_t_break_grid = 1;
	cap_clear();
	again = gs_t_loads;
	reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == 0 && !gs_ready && gs_t_loads == again + 2 && gs_redirect == 0 && gs_t_code_hash() == h1 && !lstrcmpA(lt_val, "19:0.19") &&
	          count_of("GAMEPLAY switch FAILED: pack 1 did not load as expected (13 of 13 data files") == 1 && count_of("The original rules are loaded again") == 1,
	      "switch: the damage grid is not the pack's after loading -> original loaded again, this PC stops announcing the pack, logged");
	gs_t_break_grid = 0;
	again = gs_t_loads;
	reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == 0 && gs_t_loads == again, "switch: after a failed switch this PC no longer switches in this game start");
	gs_t_ready();
	gs_t_skip_file = 3; /* buildingrules.xml never comes through the loader */
	cap_clear();
	reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == 0 && !gs_ready && gs_t_code_hash() == h1 && count_of("(12 of 13 data files read from the pack, mask 1ff7") == 1,
	      "switch: one of the 13 files was not read from the pack -> the same way back, and the log names which");
	gs_t_skip_file = -1;
	gs_t_ready();
	*gs_t(0x737398) = 0xE9; /* someone else changed a fix site since start-up */
	cap_clear();
	again = gs_t_loads;
	reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == 0 && !gs_ready && gs_t_loads == again && *gs_t(0x737398) == 0xE9 && *gs_t(0x609ABC) == 0x74 &&
	          count_of("GAMEPLAY switch REFUSED: unexpected code at a fix site (G4 nomad attrition)") == 1,
	      "switch: unexpected code at a fix site when the pack is to be loaded -> refused, nothing written, nothing reloaded");
	gs_t_ready();
	gs_tick(1, 0, 1, t + 80000);
	check(!gs_ready && !lstrcmpA(lt_val, "19:0.19"), "switch: the fix sites are looked at again when a lobby opens: odd code there -> this PC steps back");
	*gs_t(0x737398) = 0xE8;
	check(gs_t_code_hash() == h1, "switch: after all of this the image is still the one the hooks left");

	/* 14. with Switch=0 the lobby tick does nothing at all */
	gs_t_ready();
	gs_switch = 0;
	cap_clear();
	reads = td_reads;
	gs_tick(1, 0, 1, t + 90000);
	gs_tick(1, 0, 0, t + 90300);
	check(td_reads == reads && count_of("GAMEPLAY") == 0, "switch: Switch=0: no reads, no lines");

	gs_t_cleanup();
	gs_switch = gs_solo = gs_ready = 0, gs_loaded = 0, gs_redirect = 0, gs_decided = -1, gs_frozen = 0, gs_pending = 0, gs_await = 0;
	gs_want_orig = GS_ORIG_HASH, gs_want_pack = GS_PACK_HASH, gs_grid_want[0] = GS_GRID_ORIG, gs_grid_want[1] = GS_GRID_PACK;
	lt_val[0] = 0, lf_game_lobby = 0, td_lobby = 0;
	for (int i = 0; i < 4; i++)
		td_lob[i].ver = 0;
	zero(seen, sizeof seen);
	zero(slots, sizeof slots);
	slots_valid = 0;
}

/* ---------------------------------------------------------------- M1-M4: one collector per resource */
/* the game's lookup, faked: a tile's resource is tile x + 10 * tile y when x < 8, else none; the kind is 25 */
static int sm_t_lookups;
static int __stdcall sm_t_lookup(int x, int y, int owner, int want_index, int any)
{
	(void)owner, (void)any;
	sm_t_lookups++;
	if (x < 0 || x >= 8)
		return -1;
	return want_index ? x + 10 * y : 25;
}
static int sm_t_cells[4096];       /* world coordinate / 64 -> cell: identity */
static const int *sm_t_cells_ptr = sm_t_cells;
static signed char sm_t_dx[8] = { 0, 2, -2, 0, 0, 1, 3, -4 }, sm_t_dy[8] = { 0, 0, 0, 2, -2, 1, 3, 4 };
static int sm_t_rings[65];
static unsigned char sm_t_mapobj[0x40];
static unsigned char *sm_t_map = sm_t_mapobj;
static unsigned char sm_t_unit[0xa0];
static unsigned char sm_t_frame[0x40];
int sm_t_path __asm__("sm_t_path");
int sm_t_edx __asm__("sm_t_edx");
int sm_t_esi __asm__("sm_t_esi");
/* sm_count_thunk entered as the game enters it: ebp = a frame whose [ebp-0x20] is the other collector, esi = the
 * distance, eax = the threshold, edx = the count; it leaves by a jump to one of the two landings, which return here */
__attribute__((naked, used)) static int sm_t_run(void *ebp, int esi, int eax, int edx)
{
	__asm__ volatile(
		"pushl %ebp\n\t"
		"pushl %esi\n\t"
		"pushl %ebx\n\t"
		"pushl %edi\n\t"
		"movl 20(%esp), %ebp\n\t"
		"movl 24(%esp), %esi\n\t"
		"movl 28(%esp), %eax\n\t"
		"movl 32(%esp), %edx\n\t"
		"call *sm_count_thunk_t\n\t"
		"movl %edx, sm_t_edx\n\t"
		"movl %esi, sm_t_esi\n\t"
		"popl %edi\n\t"
		"popl %ebx\n\t"
		"popl %esi\n\t"
		"popl %ebp\n\t"
		"movl sm_t_path, %eax\n\t"
		"ret\n");
}
__attribute__((naked, used)) static void sm_t_counted(void) { __asm__ volatile("movl $1, sm_t_path\n\tret\n"); }
__attribute__((naked, used)) static void sm_t_skipped(void) { __asm__ volatile("movl $2, sm_t_path\n\tret\n"); }
void *sm_count_thunk_t __asm__("sm_count_thunk_t");

static void test_slotfix(void)
{
	char why[8];
	(void)why;
	rf_sm_lookup = sm_t_lookup;
	for (int i = 0; i < 4096; i++)
		sm_t_cells[i] = i;
	rf_sm_cells_ptr = (const int *)(void *)&sm_t_cells_ptr;
	rf_sm_dx = sm_t_dx, rf_sm_dy = sm_t_dy;
	sm_t_rings[64] = 8, rf_sm_rings = sm_t_rings;
	*(int *)(sm_t_mapobj + 0x18) = 200, *(int *)(sm_t_mapobj + 0x1c) = 200;
	rf_sm_map = (unsigned char *const *)(void *)&sm_t_map;

	/* the lookup: the game's answer unchanged, and the resource's index kept */
	sm_good = -1, sm_t_lookups = 0;
	int k = sm_lookup(3, 2, 1, 0, 0);
	int l1 = k == 25 && sm_good == 23 && sm_t_lookups == 2;
	k = sm_lookup(9, 2, 1, 0, 0);
	int l2 = k == -1 && sm_good == -1;
	sm_good = 23;
	k = sm_lookup(4, 4, 1, 1, 0);
	check(l1 && l2 && k == 44 && sm_good == 23, "slots: the game's lookup answers as before and notes which resource it found; other uses note nothing");

	/* the other collector: its own resource from its ring index and position */
	sm_good = 23;
	*(unsigned *)(sm_t_unit + 0x10) = (10u * 64) ^ 0x63637u, *(unsigned *)(sm_t_unit + 0x14) = (8u * 64) ^ 0x63637u, sm_t_unit[9] = 1;
	*(short *)(sm_t_unit + 0x94) = 1; /* +2, 0 -> cell (12, 8) -> tile (3, 2) -> resource 23 */
	int s1 = sm_same_good(sm_t_unit) == 1;
	*(short *)(sm_t_unit + 0x94) = 2; /* -2, 0 -> cell (8, 8) -> tile (2, 2) -> 22 */
	int s2 = sm_same_good(sm_t_unit) == 0;
	*(short *)(sm_t_unit + 0x94) = -1;
	int s3 = sm_same_good(sm_t_unit) == 0;
	*(short *)(sm_t_unit + 0x94) = 8;
	int s4 = sm_same_good(sm_t_unit) == 0;
	*(unsigned *)(sm_t_unit + 0x10) = (2u * 64) ^ 0x63637u, *(short *)(sm_t_unit + 0x94) = 7; /* -4 -> cell -2: off the map */
	int s5 = sm_same_good(sm_t_unit) == 0;
	sm_good = -1, *(unsigned *)(sm_t_unit + 0x10) = (10u * 64) ^ 0x63637u, *(short *)(sm_t_unit + 0x94) = 1;
	int s6 = sm_same_good(sm_t_unit) == 0;
	check(s1 && s2 && s3 && s4 && s5 && s6,
	      "slots: another collector counts when its ring index leads to the same resource; another resource, no ring, a bad ring or off the map: no");

	/* the count, entered as the game enters it */
	sm_count_thunk_t = (void *)sm_count_thunk;
	rf_sm_count = (void *)sm_t_counted, rf_sm_skip = (void *)sm_t_skipped;
	sm_t_rings[2] = 3;                                  /* the game's own cells: ring indexes 0..2 */
	*(unsigned char **)(sm_t_frame + 0x20) = sm_t_unit; /* ebp = frame + 0x40: [ebp-0x20] */
	int *ring = (int *)(void *)(sm_t_frame + 0x34);     /* [ebp-0xC]: the ring index of the cell being walked */
	*ring = 1;
	sm_good = 23, *(short *)(sm_t_unit + 0x94) = 1;
	int c1 = sm_t_run(sm_t_frame + 0x40, 1000, 1536, 4) == 1 && sm_t_edx == 5 && sm_t_esi == 1000;
	int c2 = sm_t_run(sm_t_frame + 0x40, 1536, 1536, 4) == 1 && sm_t_edx == 5 && sm_t_esi == 1536; /* the live case: same resource at the limit */
	int c3 = sm_t_run(sm_t_frame + 0x40, 1700, 1536, 4) == 1 && sm_t_edx == 5;
	*(short *)(sm_t_unit + 0x94) = 2;
	int c4 = sm_t_run(sm_t_frame + 0x40, 1536, 1536, 4) == 2 && sm_t_edx == 4 && sm_t_esi == 1536;
	check(c1 && c2 && c3 && c4,
	      "slots: under the summed reach counted as before; at or beyond it counted only for the same resource (the live 8-tile case); else not, registers kept");
	/* M4: the cells beyond the game's own (ring index 3 and up) count only the same resource */
	*ring = 2;
	int o1 = sm_t_run(sm_t_frame + 0x40, 1000, 1536, 4) == 1 && sm_t_edx == 5;  /* the last of the game's cells: the distance rule */
	*ring = 3;
	int o2 = sm_t_run(sm_t_frame + 0x40, 1000, 1536, 4) == 2 && sm_t_edx == 4 && sm_t_esi == 1000; /* another resource, near: not counted */
	*(short *)(sm_t_unit + 0x94) = 1;
	*ring = 5;
	int o3 = sm_t_run(sm_t_frame + 0x40, 2500, 1536, 4) == 1 && sm_t_edx == 5 && sm_t_esi == 2500; /* the live 3-cell case */
	sm_good = -1;
	int o4 = sm_t_run(sm_t_frame + 0x40, 1000, 1536, 4) == 2 && sm_t_edx == 4;
	check(o1 && o2 && o3 && o4,
	      "slots: in the cells M4 adds, a collector of the same resource counts at any distance; another resource does not, even within the summed reach");
	*ring = 0, sm_t_rings[2] = 0;
	sm_good = -1;
}

/* ---------------------------------------------------------------- R1-R3: random nations and spawn order (core v25) */
/* the game's own C_random_int_in_range, for comparison: the same step, the LOW 16 bits */
static int rt_low(unsigned *s, int lo, int hi)
{
	*s = *s * 0x19660Du + 0x3C6EF35Fu;
	return lo + (int)(((*s & 0xFFFF) * (unsigned)(hi - lo)) >> 16);
}
/* distinct random-vs-random 1v1 nation pairs (of 24 x 23) over many seeds, rolled the way the game rolls them */
static int rt_pairs(int hi_bits)
{
	static unsigned char seen_pair[24][24];
	unsigned x = 12345;
	int n = 0;
	zero(seen_pair, sizeof seen_pair);
	for (int g = 0; g < 20000; g++) {
		x = x * 1103515245u + 12345u; /* a seed per game */
		unsigned s = x ^ (x >> 13);
		int a = -1, b = -1;
		for (int k = 0; k < 2; k++)
			for (int tries = 0; tries < 1000; tries++) {
				int v = (hi_bits ? c_rand_hi(&s, 0, 0xFFFF) : rt_low(&s, 0, 0xFFFF)) % 24;
				if (k == 0) {
					a = v;
					break;
				}
				if (v != a) {
					b = v;
					break;
				}
			}
		if (b >= 0 && !seen_pair[a][b]) {
			seen_pair[a][b] = 1;
			n++;
		}
	}
	return n;
}
/* R4: C_game_setup_init's player order list, replayed: draw (0, 0xFFFF) & 7 until all 8 player numbers are taken; the
 * circular order (who sits between whom) as a number 0..5039 (the others' order after player 0, ranked) */
static unsigned char rt_seen_circle[5040];
static int rt_circle_rank(const int *order)
{
	int at = 0, rest[7], n = 0, rank = 0;
	while (order[at] != 0)
		at++;
	for (int k = 1; k < 8; k++)
		rest[n++] = order[(at + k) % 8];
	for (int i = 0; i < 7; i++) { /* Lehmer code of the 7 others */
		int smaller = 0;
		for (int j = i + 1; j < 7; j++)
			smaller += rest[j] < rest[i];
		rank = rank * (7 - i) + smaller;
	}
	return rank;
}
static int rt_orders(int hi_bits, int games, int *top)
{
	static unsigned short count[5040];
	int distinct = 0;
	zero(rt_seen_circle, sizeof rt_seen_circle), zero(count, sizeof count);
	*top = 0;
	for (int gm = 0; gm < games; gm++) {
		unsigned s = (unsigned)gm * 2654435761u + 12345u, taken = 0;
		int order[8], n = 0;
		while (n < 8) {
			int v = (hi_bits ? c_rand_hi(&s, 0, 0xFFFF) : rt_low(&s, 0, 0xFFFF)) & 0x80000007;
			if (!(taken & 1u << v)) {
				taken |= 1u << v;
				order[n++] = v;
			}
		}
		int r = rt_circle_rank(order);
		if (!rt_seen_circle[r])
			rt_seen_circle[r] = 1, distinct++;
		if (++count[r] > *top)
			*top = count[r];
	}
	return distinct;
}
static unsigned char r3_t_frame[0x1400];
static unsigned r3_t_obj[2];
static unsigned *r3_t_global;
unsigned r3_t_esi __asm__("r3_t_esi");
void *r3_seed_thunk_t __asm__("r3_seed_thunk_t");
/* r3_seed_thunk entered as the game enters it (ebp = its frame), leaving by its jump to the landing, which returns here */
__attribute__((naked, used)) static void r3_t_run(void *ebp)
{
	__asm__ volatile(
		"pushl %ebp\n\t"
		"pushl %esi\n\t"
		"movl 12(%esp), %ebp\n\t"
		"call *r3_seed_thunk_t\n\t"
		"popl %esi\n\t"
		"popl %ebp\n\t"
		"ret\n");
}
__attribute__((naked, used)) static void r3_t_landing(void) { __asm__ volatile("movl %esi, r3_t_esi\n\tret\n"); }

static void test_rngfix(void)
{
	/* the replacement: the game's step, the high bits; equal bounds, swapped bounds */
	int same = 1, inrange = 1;
	unsigned s = 1, g = 1;
	for (int i = 0; i < 5000; i++) {
		unsigned before = s;
		int v = c_rand_hi(&s, 0, 0xFFFF);
		rt_low(&g, 0, 0xFFFF);
		unsigned want = before * 0x19660Du + 0x3C6EF35Fu;
		same &= s == want && g == s && v == (int)(((want >> 16) * 0xFFFFu) >> 16);
		int w = c_rand_hi(&s, 10, 3);
		g = s;
		inrange &= w >= 3 && w <= 10;
	}
	unsigned k = 77;
	int eq = c_rand_hi(&k, 5, 5) == 5 && k == 77;
	check(same && inrange && eq, "rng: the replacement advances the game's generator exactly as the game does and answers from the high 16 bits");
	int low = rt_pairs(0), high = rt_pairs(1);
	char pm[200];
	wsprintfA(pm, "rng: random-vs-random 1v1 rolled the game's way meets only a few of the 552 nation pairs (%d); with the high bits nearly all (%d)",
	          low, high);
	check(low < 120 && high > 540, pm);
	int top_low = 0, top_high = 0;
	int circles_low = rt_orders(0, 5000, &top_low), circles_high = rt_orders(1, 5000, &top_high);
	wsprintfA(pm, "rng: R4, who starts next to whom: the player order drawn the game's way makes %d circle(s) of 5040, one in %d of 5000 games; "
	              "with the high bits %d circles, none more than %d times",
	          circles_low, top_low, circles_high, top_high);
	check(circles_low <= 2 && top_low >= 4990 && circles_high > 2500 && top_high <= 8, pm);

	/* R3: the Twister's seed is the shared generator's state, read and not advanced; the game's own seed without one */
	rf_r3_back = (void *)r3_t_landing, r3_seed_thunk_t = (void *)r3_seed_thunk;
	r3_t_global = r3_t_obj, r3_t_obj[0] = 0xDEADBEEFu;
	rf_rng_global = (void *)&r3_t_global;
	r3_t_esi = 0, *(unsigned *)(r3_t_frame + 0xc) = 0;
	r3_t_run(r3_t_frame + 0x13f0); /* ebp - 0x13E4 = frame + 0xC */
	int r1 = r3_t_esi == 0xDEADBEEFu && *(unsigned *)(r3_t_frame + 0xc) == 0xDEADBEEFu && r3_t_obj[0] == 0xDEADBEEFu;
	r3_t_global = 0;
	r3_t_run(r3_t_frame + 0x13f0);
	int r2 = r3_t_esi == 0x1571 && *(unsigned *)(r3_t_frame + 0xc) == 0x1571;
	check(r1 && r2, "rng: the slot shuffle's seed is the shared generator's state (not advanced), or the game's own 5489 without a generator");

	/* the sites: R1/R2/R4 calls to the replacement, R3 a jump padded with NOPs to the end of the two instructions */
	gs_site_bytes();
	int calls = gs_sites[GS_R4].va == 0x5ACDC2 && gs_sites[GS_R4 - 1].va == 0x68AB5F && gs_sites[GS_R4 + 1].va == 0x58C2A1;
	for (int i = GS_R1A; i <= GS_R4; i++) {
		unsigned char *at = gs_at(gs_sites[i].va);
		calls &= gs_onb[i][0] == 0xE8 && at + 5 + *(int *)(gs_onb[i] + 1) == (unsigned char *)(void *)c_rand_hi && gs_sites[i].n == 5 &&
		         gs_offb[i][0] == 0xE8 && at + 5 + *(int *)(gs_offb[i] + 1) == gs_at(0xA39D70);
	}
	unsigned char *r3 = gs_at(gs_sites[GS_R3].va);
	int jump = gs_onb[GS_R3][0] == 0xE9 && r3 + 5 + *(int *)(gs_onb[GS_R3] + 1) == (unsigned char *)(void *)r3_seed_thunk &&
	           gs_onb[GS_R3][5] == 0x90 && gs_onb[GS_R3][14] == 0x90 && gs_offb[GS_R3][0] == 0xBE && gs_offb[GS_R3][14] == 0x00 &&
	           rf_r3_back == gs_at(0x58C2B0) && rf_rng_global == gs_at(0xC06184);
	check(calls && jump, "rng: the eleven rolls (R1, R2, R4) call the replacement instead of the game's 0xA39D70, the shuffle seed jumps to its thunk");
	rf_rng_global = 0, rf_r3_back = 0;
}

/* IRoN's gameplay fixes without the pack (core v24): the same switch with the game's own data files */
static void test_gamerules(void)
{
	char why[128], p[MAX_PATH];
	unsigned two = 0;
	int bad = -1;
	exe_base = (unsigned char *)&lf_setup_ptr - RVA_SETUPWIN_PTR;
	lf_setup_ptr = (void *)0x1234;
	td_get_members = td_fake_members, td_get_member_prop = td_fake_member_prop, td_get_owner = td_fake_owner;
	lf_game_lobby = 0, td_lobby = (void *)0x9000;
	lt_enabled = 1;
	zero(seen, sizeof seen);
	gamefix_version = 0, gs_switch = 0, gs_solo = 0;

	/* 1. what this PC says, and what older cores make of it */
	lt_set_release(24, "1.2");
	gs_ready = 0, gs_rules_ready = 1, gs_tag();
	int t1 = !lstrcmpA(lt_val, "24:1.2::r5");
	gs_ready = 1, gs_tag();
	int t2 = !lstrcmpA(lt_val, "24:1.2:g1:r5");
	gs_ready = gs_rules_ready = 0, gs_tag();
	int t3 = !lstrcmpA(lt_val, "24:1.2");
	lt_set_release(24, "");
	gs_rules_ready = 1, gs_tag();
	int t4 = !lstrcmpA(lt_val, "24:::r5") && gs_rparse(lt_val) == 5;
	lt_set_release(24, "1.2");
	gs_tag();
	check(t1 && t2 && t3 && t4, "rules: our lobby value gets a fourth part r2 (with an empty third part without the pack), and loses it when not ready");
	check(gs_rparse("24:1.2::r1") == 1 && gs_rparse("24:1.2:g1:r1") == 1 && gs_rparse("25:1.3::r2:later") == 2 && gs_rparse("24:1.2::r12") == 12 &&
	          !gs_rparse("24:1.2") && !gs_rparse("24:1.2:g1") && !gs_rparse("24:1.2:r1") && !gs_rparse("24:1.2::r") && !gs_rparse("24:1.2::r0") &&
	          !gs_rparse("24:1.2::rx") && !gs_rparse("24:1.2::r123") && !gs_rparse("x:1.2::r1"),
	      "rules: a member's fourth part names the rules it plays; anything else means none");
	char nm[16];
	check(gs_parse("24:1.2::r1") == 0 && lt_parse("24:1.2::r1", nm, sizeof nm) == 24 && !lstrcmpA(nm, "1.2") && gs_parse("24:1.2:g1:r1") == 1,
	      "rules: older cores read our value as before: release and name, and no pack unless the third part says g1");
	gs_rules_ready = 0, gs_tag();

	/* 2. start-up: no pack needed, only the game's own data and code */
	GetTempPathA(MAX_PATH - 80, gs_t_dir);
	wsprintfA(gs_t_dir + lstrlenA(gs_t_dir), "ronfix-gr-test-%lu\\", GetCurrentProcessId());
	for (int d = 0; d < 5; d++) {
		gs_t_path(p, gs_t_dirs[d], "");
		CreateDirectoryA(p, NULL);
	}
	gs_want_orig = gs_t_files("Data\\", "original", &two);
	gs_t_path(p, "Data\\", "");
	int rf = gs_rfingerprint(p, &gs_want_rdata);
	gs_t_fill();
	unsigned h0 = gs_t_code_hash();
	gs_rules_on = 0;
	gs_init(gs_t_exe(), gs_t_dir);
	int r0 = !gs_rules_ready && !gs_ready && gs_t_code_hash() == h0 && !lstrcmpA(lt_val, "24:1.2") && has_ci(gs_rnot, "rules=0");
	gs_rules_on = 1;
	gs_want_rdata ^= 1;
	gs_init(gs_t_exe(), gs_t_dir);
	int r1 = rf && !gs_rules_ready && gs_t_code_hash() == h0 && has_ci(gs_rnot, "rules files are not the original ones");
	gs_want_rdata ^= 1;
	*gs_t(gs_sites[GS_G4].va) ^= 0x40;
	gs_init(gs_t_exe(), gs_t_dir);
	*gs_t(gs_sites[GS_G4].va) ^= 0x40;
	int r2 = !gs_rules_ready && gs_t_code_hash() == h0 && has_ci(gs_rnot, "unexpected code at a fix site");
	check(r0 && r1 && r2, "rules: Rules=0, other data files, or an unexpected byte at a fix site -> this PC does not play them, nothing written");
	gs_want_orig ^= 1; /* the other seven of the 13 (tooltips, interface, sound, graphics) do not matter to the rules */
	gs_init(gs_t_exe(), gs_t_dir);
	int seven = gs_rules_ready;
	gs_want_orig ^= 1;
	gs_t_fill(); /* start-up runs once per game start: give the next one the game's own image again */
	check(seven, "rules: the other seven data files (help.xml and the like) may differ: the rules only need the six the simulation is built from");
	gs_init(gs_t_exe(), gs_t_dir);
	unsigned char *sa = gs_t(GS_VA_SETUP_A);
	check(gs_rules_ready && !gs_ready && !lstrcmpA(lt_val, "24:1.2::r5") && gs_sites_state(&bad) == 0 && gs_loaded == GS_M_ORIG &&
	          sa + 5 + *(int *)(sa + 1) == (unsigned char *)(void *)gs_setup_a && has_ci(gs_not, "switch=0"),
	      "rules: no pack, Switch=0, everything else as expected -> this PC plays the rules (r5); the hooks are in, the fix sites stay original");
	unsigned h1 = gs_t_code_hash();

	/* 3. the decision */
	static const char R1[] = "25:1.3.1::r5", GR[] = "25:1.3.1:g1:r5";
	gs_t_lobby(R1, "24:1.2::r1"); /* a 1.2 player plays rules 1: never mixed with rules 2 */
	int d0 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG && !lstrcmpA(why, "BBBB2222BBBB2222 has no IRoN gameplay fixes 5 (or has not said so yet)");
	gs_t_lobby(R1, R1);
	int d1 = d0 && gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES;
	gs_t_lobby(R1, "33:2.5.3::r4:m3"); /* nor rules 5 with IRoN 2.4 to 2.5.3 */
	d1 = d1 && gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG;
	gs_t_lobby(R1, "23:1.1");
	int d2 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG && !lstrcmpA(why, "BBBB2222BBBB2222 has no IRoN gameplay fixes 5 (or has not said so yet)");
	gs_t_lobby(R1, 0);
	int d3 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG;
	gs_t_lobby(GR, GR);
	int d4 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES; /* this PC has no pack ready */
	gs_ready = 1;
	int d5 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_PACK;
	gs_t_lobby(GR, R1);
	int d6 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES && has_ci(why, "has no gameplay pack 1");
	gs_ready = 0;
	gs_t_lobby(R1, R1);
	lf_strcpy(slots[3].a, "CCCC3333CCCC3333", 48);
	int d7 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG && !lstrcmpA(why, "slot 3 (CCCC3333CCCC3333) is not a lobby member with IRoN gameplay fixes 5");
	gs_t_lobby(R1, R1);
	gs_t_lobby(R1, R1);
	/* an open slot keeps the platform id of the player who sat there in the room before (live 2026-12-23): nobody */
	lf_strcpy(slots[3].b, "76561190000000001", 48), slots[3].v[4] = 4;
	int d8 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES;
	slots[3].v[4] = 0; /* a person whose PlayFab id is not there yet: not known to have them */
	d8 = d8 && gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG && has_ci(why, "slot 3 (76561190000000001)");
	slots[3].b[0] = 0;
	check(d8, "rules: an open slot with the id of a player from the room before is empty; a person without a PlayFab id yet is not");
	gs_t_lobby(R1, R1);
	check(d1 && d2 && d3 && d4 && d5 && d6 && d7,
	      "rules: everyone r2 -> the rules; one player without them (a 1.2 player's r1 included), or a human slot outside the lobby -> the original, and who; everyone with the pack -> the pack");

	/* 3b. IRoN's own maps (newmaps.c): said after the rules, agreed on by everyone or not at all, never with the original rules */
	static const char M1[] = "25:2.3::r5:m5"; /* what this IRoN says (NM_VERSION 5) */
	nm_ready = 1, gs_tag();
	int m0 = !lstrcmpA(lt_val, "24:1.2::r5:m5");
	nm_ready = 0, gs_tag();
	m0 = m0 && !lstrcmpA(lt_val, "24:1.2::r5");
	int m1 = gs_mparse(M1) == NM_VERSION && gs_rparse(M1) == 5 && gs_mparse("25:2.3:g1:r5:m1:later") == 1 && !gs_mparse(R1) && !gs_mparse("25:2.3::r5:") &&
	         !gs_mparse("25:2.3::r5:mx") && !gs_mparse("25:2.3::m1") && !gs_mparse("25:2.3");
	check(m0 && m1, "newmaps: this PC says \":m5\" after its rules; a player's value read, older ones have none");
	nm_ready = 1;
	gs_t_lobby(M1, M1);
	int e1 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES && nm_everyone;
	gs_t_lobby(M1, R1); /* a 2.2 player: the fixes for all, the maps for nobody */
	int e2 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES && !nm_everyone;
	gs_t_lobby(M1, "26:2.4::r5:m1"); /* a test version of 2.4 with the first twelve maps only */
	int e3 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES && !nm_everyone;
	gs_t_lobby(M1, "29:2.5::r5:m3"); /* 2.5: thirteen maps, two of them no longer offered */
	e3 = e3 && gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES && !nm_everyone;
	gs_t_lobby(M1, M1);
	lf_strcpy(slots[3].a, "CCCC3333CCCC3333", 48);
	int e4 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG && !nm_everyone;
	gs_t_lobby(M1, "25:2.3::r1:m5");
	int e5 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG && !nm_everyone;
	nm_ready = 0;
	gs_t_lobby(M1, M1);
	int e6 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES && !nm_everyone;
	check(e1 && e2 && e3 && e4 && e5 && e6, "newmaps: agreed on only when every player has the same maps and the fixes");
	gs_t_lobby(R1, R1);

	/* 3c. [match] DropTurn=1 (dropturn.c): other rules, 8, which are never mixed with these */
	static const char R8[] = "25:1.3.1::r8";
	dt_ready = 1, gs_tag();
	int q0 = !lstrcmpA(lt_val, "24:1.2::r8");
	gs_t_lobby(R8, R1);
	int q1 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG && !lstrcmpA(why, "BBBB2222BBBB2222 has no IRoN gameplay fixes 8 (or has not said so yet)");
	gs_t_lobby(R8, R8);
	int q2 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_RULES;
	dt_ready = 0, gs_tag();
	int q3 = !lstrcmpA(lt_val, "24:1.2::r5") && gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG;
	gs_t_lobby(R1, R8);
	int q4 = gs_decide((void *)0x9000, why, sizeof why) == GS_M_ORIG;
	check(q0 && q1 && q2 && q3 && q4, "drop turn: a PC with it says rules 8; a room where one player has it and another has not plays the original game");
	gs_t_lobby(R1, R1);

	/* 4. in the lobby, and the match's set-up */
	DWORD t = GetTickCount() - 20000;
	gs_fn_unload = gs_t_unload, gs_fn_load = gs_t_load, gs_fn_restore = gs_t_restore;
	gs_setup_a_orig = gs_t_target, gs_setup_b_orig = gs_t_target;
	gs_grid_want[0] = gs_t_grid_of(0x11), gs_grid_want[1] = gs_t_grid_of(0x22), gs_grid_want[2] = gs_t_grid_of(0x44);
	gs_t_grid(0x11);
	gs_t_rec[0x2A] = 5, gs_t_rec[0x34] = 1, gs_t_rec[0x35] = 2, gs_t_rec[0x36] = 0;
	gs_t_peer[0][PEER_FLAGS] = 4, gs_t_peer[1][PEER_FLAGS] = 0;
	seen[0].ptr = gs_t_peer[0], seen[1].ptr = gs_t_peer[1];
	gs_t_unloads = gs_t_loads = gs_t_order = 0;
	cap_clear();
	gs_tick(1, 0, 1, t);
	gs_tick(1, 0, 0, t + 300);
	int l1 = gs_decided == GS_M_RULES && count_of("GAMEPLAY IRoN gameplay fixes 5 ON for this lobby") == 1 && gs_loaded == GS_M_ORIG && !gs_t_loads;
	slots[0].v[10] = 2;
	gs_tick(1, 0, 0, t + 600);
	check(l1 && gs_frozen && count_of("GAMEPLAY start countdown: the IRoN gameplay fixes for this match (final)") == 1,
	      "rules: agreed in the lobby -> logged, nothing loaded yet; at the countdown final");
	gs_t_unloads = gs_t_loads = gs_t_order = 0;
	int reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == GS_M_RULES && gs_t_order == 12 && gs_t_f_seen == 0x4894 && gs_t_redirect_seen == 0 && gs_t_from_pack == 0 &&
	          gs_sites_state(&bad) == 1 && gs_grid_seen == gs_grid_want[2] && gs_t_rec_is(5, 1, 2, 0) &&
	          count_of("GAMEPLAY IRoN gameplay fixes 5 loaded for this session") == 1,
	      "rules: the match's set-up writes the code fixes, reloads the game's own files (no redirect) and checks the rules' damage grid");
	gs_tick(0, 1, 0, t + 900);
	slots[0].v[10] = 0;

	/* 5. alone afterwards: Solo=0 -> the original again; Solo=1 -> the rules; the pack and the rules switch without restoring the code */
	zero(seen, sizeof seen);
	int again = gs_t_loads;
	reg = gs_t_setup((void *)gs_setup_b);
	int s0 = reg && gs_loaded == GS_M_ORIG && gs_t_loads == again + 1 && gs_sites_state(&bad) == 0 && gs_t_code_hash() == h1;
	gs_solo = 1;
	reg = gs_t_setup((void *)gs_setup_a);
	int s1 = reg && gs_loaded == GS_M_RULES && gs_sites_state(&bad) == 1;
	/* 5b. a second match (2026-12-23: two PCs out of sync at frame 3, one had played before and one had not) */
	again = gs_t_loads, gs_t_restores = 0;
	gs_t_grid(0x11), gs_t_stale(0); /* a room was opened since: the game has put its own numbers back */
	reg = gs_t_setup((void *)gs_setup_a);
	int a1 = reg && gs_loaded == GS_M_RULES && gs_t_loads == again + 1 && !gs_t_restores && gs_grid_hash() == gs_grid_want[2];
	gs_t_stale(1), gs_t_order = 0; /* no room since: the game would do it after this set-up */
	reg = gs_t_setup((void *)gs_setup_a);
	int a2 = reg && gs_loaded == GS_M_RULES && gs_t_loads == again + 2 && gs_t_restores == 1 && gs_t_order == 312 &&
	         !*(int *)(gs_t_record + GS_STALE) && gs_grid_hash() == gs_grid_want[2];
	/* 5c. who plays by the drop's turn: only a match that was agreed on in a lobby, with the rules, on a PC that has it */
	const char *w5 = "";
	int k5 = gs_decided, g5[5];
	for (int i = 0; i < 5; i++) {
		static const struct { int ready, pending, decided; } c5[5] = {{1, 1, GS_M_RULES}, {1, 0, GS_M_RULES}, {1, 1, GS_M_ORIG}, {0, 1, GS_M_RULES}, {1, 1, GS_M_PACK}};
		seen[0].ptr = gs_t_peer[0], seen[1].ptr = gs_t_peer[1];
		dt_ready = c5[i].ready, gs_pending = c5[i].pending, gs_pending_at = GetTickCount(), gs_decided = c5[i].decided, gs_used_gen = gs_gen - 1;
		gs_needed(&w5);
		g5[i] = dt_match;
	}
	check(g5[0] == 1 && !g5[1] && !g5[2] && !g5[3] && !g5[4], "drop turn: only in a match whose room agreed on the rules, never alone or with the original game");
	dt_ready = dt_match = 0, gs_pending = 0, gs_decided = k5;
	zero(seen, sizeof seen);
	check(a1 && a2, "rules: loaded again for every match, whatever the game put back since; what it still means to put back comes first, not after");
	gs_solo = 0, gs_t_stale(1), gs_t_restores = 0;
	reg = gs_t_setup((void *)gs_setup_a);
	int a3 = reg && gs_loaded == GS_M_ORIG && gs_t_loads == again + 3 && !gs_t_restores && *(int *)(gs_t_record + GS_STALE);
	reg = gs_t_setup((void *)gs_setup_a);
	check(a3 && reg && gs_loaded == GS_M_ORIG && gs_t_loads == again + 3 && *(int *)(gs_t_record + GS_STALE),
	      "rules: the original game again: the game puts its numbers back itself, when it does it anyway");
	gs_t_stale(0), gs_solo = 1;
	gs_t_setup((void *)gs_setup_a);
	check(s0 && s1, "rules: alone with Solo=0 -> the original back, byte for byte; with Solo=1 -> the rules");
	gs_solo = 0;
	gs_t_setup((void *)gs_setup_a);

	/* 6. the rules' grid is not what it must be -> back to the original, and this PC stops saying r2 */
	gs_grid_want[2] = gs_t_grid_of(0x55);
	gs_solo = 1;
	cap_clear();
	again = gs_t_loads;
	reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == GS_M_ORIG && !gs_rules_ready && gs_t_loads == again + 2 && gs_t_code_hash() == h1 && !lstrcmpA(lt_val, "24:1.2") &&
	          count_of("GAMEPLAY switch FAILED: IRoN gameplay fixes 5 did not load as expected") == 1 && count_of("The original rules are loaded again") == 1,
	      "rules: the damage grid after loading is not the rules' -> the original loaded again, this PC stops announcing them, logged");
	gs_grid_want[2] = 0;
	gs_rules_ready = 1, gs_tag();
	again = gs_t_loads;
	reg = gs_t_setup((void *)gs_setup_a);
	check(reg && gs_loaded == GS_M_ORIG && !gs_rules_ready && gs_t_loads == again + 2,
	      "rules: with the rules' grid not known (0) the rules never count as loaded: they fail safe");

	gs_t_cleanup();
	gs_switch = gs_solo = gs_ready = gs_rules_ready = 0, gs_rules_on = 1, gs_loaded = 0, gs_redirect = 0, gs_decided = -1, gs_frozen = 0;
	gs_pending = 0, gs_await = 0;
	gs_want_orig = GS_ORIG_HASH, gs_want_pack = GS_PACK_HASH, gs_want_rdata = GS_RULES_DATA;
	gs_grid_want[0] = GS_GRID_ORIG, gs_grid_want[1] = GS_GRID_PACK, gs_grid_want[2] = GS_GRID_RULES;
	lt_val[0] = 0, lf_game_lobby = 0, td_lobby = 0;
	for (int i = 0; i < 4; i++)
		td_lob[i].ver = 0;
	zero(seen, sizeof seen);
	zero(slots, sizeof slots);
	slots_valid = 0;
}

/* the exe's address space for a playback: the game record, the file manager, the frame lengths, the code looked at */
static unsigned char *gr_exe; /* 0x400000 .. */
static unsigned char gr_record[0x900];
static unsigned char *gr_at(unsigned va) { return gr_exe + (va - 0x400000u); }
static void gr_hex(unsigned va, const char *h)
{
	for (unsigned char *p = gr_at(va); *h; h += 2)
		*p++ = (unsigned char)(uis_hexval(h[0]) * 16 + uis_hexval(h[1]));
}
/* what the game does before a session set-up. file: the recording played (0 = none), flags: the record's +0x820 */
static void gr_play(const WCHAR *file, int flags)
{
	zero(gr_at(0xE8F7D4), 12);
	if (file)
		lw_set(gr_at(0xE8F7D4), file);
	*(unsigned short *)(gr_record + 0x544) = 0; /* empty in every playback: v32 looked here */
	gr_record[0x820] = (unsigned char)flags;
}
/* a recording: players sending every `turn` frames, `turns` times; odd: that many turns of 2 frames in between;
 * how: 0 = as the game leaves one it never finished (not packed), 1 = gzip, 2 = gzip, damaged */
static unsigned gr_first = 1; /* the frame of the first turn */
static void gr_file(const WCHAR *path, int players, int turn, int turns, int odd, int how)
{
	static unsigned char d[0x18000];
	static volatile unsigned char z[0x18100]; /* volatile: no call to memcpy, which the test DLL does not have */
	DWORD n = 0x400, w;
	unsigned at = gr_first;
	zero(d, sizeof d);
	d[0] = 0x16, d[1] = 0x42;
	*(unsigned *)(d + 0x380) = 5, *(unsigned *)(d + 0x388) = 1, *(unsigned short *)(d + 0x390) = 3; /* looks like a package, is none */
	*(unsigned *)(d + 0x395) = 9999999;
	for (int t = 0; t < turns; t++) {
		for (int i = 0; i < players; i++) {
			*(unsigned *)(d + n) = at, *(unsigned *)(d + n + 4) = (unsigned)i, *(unsigned *)(d + n + 8) = !(t == turns - 1 && i == 1);
			*(unsigned *)(d + n + 12) = (unsigned)t, *(unsigned short *)(d + n + 16) = (unsigned short)(i + 2);
			n += 18 + (DWORD)i + 2;
		}
		at += t < odd ? 2 : (unsigned)turn;
	}
	HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (!how)
		WriteFile(f, d, n, &w, NULL);
	else { /* one stored block after another */
		DWORD o = 10;
		zero((void *)z, 10);
		z[0] = 0x1F, z[1] = 0x8B, z[2] = 8, z[9] = 11;
		for (DWORD at2 = 0; at2 < n;) {
			DWORD l = n - at2 > 60000 ? 60000 : n - at2;
			z[o] = at2 + l == n, *(unsigned short *)(z + o + 1) = (unsigned short)l, *(unsigned short *)(z + o + 3) = (unsigned short)~l;
			for (DWORD i = 0; i < l; i++)
				z[o + 5 + i] = d[at2 + i];
			o += 5 + l, at2 += l;
		}
		*(unsigned *)(z + o) = 0, *(unsigned *)(z + o + 4) = how == 2 ? n + 1 : n;
		WriteFile(f, (void *)z, o + 8, &w, NULL);
	}
	CloseHandle(f);
}

/* recordings play back with the rules and the turns their match ran with: the rules noted when the game writes one and
 * looked up when it is played back, the turns read from the recording; without a note the original game, unless the
 * turns show that everybody had IRoN */
static __attribute__((noinline)) void test_gamerec(void)
{
	static char saved_dir[MAX_PATH], base[MAX_PATH], p[MAX_PATH];
	unsigned char *save_exe = gs_exe, *save_code = td_code;
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH, base);
	lstrcatA(base, "ronfix_rec_test\\");
	CreateDirectoryA(base, NULL);
	wsprintfA(p, "%sronfix", base);
	CreateDirectoryA(p, NULL);
	lstrcpyA(dir, base);
	wsprintfA(gs_rec_index, "%sronfix\\recordings.txt", base);
	DeleteFileA(gs_rec_index);
	gs_rec_on = 1, gs_rec_next = 0, gs_rec_last[0] = 0;

	/* 1. the game writes recordings: each noted once, with the rules then loaded */
	static WCHAR r1[] = L"C:\\Users\\x\\Documents\\My Games\\Rise of Nations\\Recorded Games\\Multi\\Playback - 2026-12-14 20.00.00 (Sunday).rcx";
	static WCHAR r2[] = L"C:\\Users\\x\\Documents\\My Games\\Rise of Nations\\Recorded Games\\Multi\\Playback - 2026-12-14 21.00.00 (Sunday).RCX";
	static WCHAR other[] = L"C:\\Users\\x\\Documents\\My Games\\Rise of Nations\\Saved Games\\game.sav";
	DWORD sp[8];
	gs_loaded = GS_M_RULES;
	sp[1] = (DWORD)r1, sp[2] = GENERIC_WRITE;
	gs_rec_cf(sp), gs_rec_cf(sp);
	sp[2] = GENERIC_READ;
	gs_rec_cf(sp); /* a read notes nothing */
	gs_loaded = GS_M_ORIG;
	sp[1] = (DWORD)r2, sp[2] = GENERIC_WRITE;
	gs_rec_cf(sp);
	sp[1] = (DWORD)other;
	gs_rec_cf(sp);
	DWORD n = 0;
	char *t = (char *)uis_read_file(gs_rec_index, &n);
	int w1 = t && !lstrcmpA(t, "rules 5\tplayback - 2026-12-14 20.00.00 (sunday).rcx\r\noriginal\tplayback - 2026-12-14 21.00.00 (sunday).rcx\r\n");
	if (t)
		HeapFree(GetProcessHeap(), 0, t);
	/* a note from another IRoN's fixes, and a recording noted twice (the last note counts) */
	static const char more[] = "rules 2\told one.rcx\r\nrules 3\t2.3's.rcx\r\nrules 4\t2.5's.rcx\r\nrules 4 m3\t2.5's map.rcx\r\nrules 6\ttest.rcx\r\nrules 9\tlater.rcx\r\npack 1\tplayback - 2026-12-14 21.00.00 (sunday).rcx\r\noriginal\tplayback - 2026-12-14 21.00.00 (sunday).rcx\r\n";
	HANDLE f = CreateFileA(gs_rec_index, FILE_APPEND_DATA, 0, NULL, OPEN_ALWAYS, 0, NULL);
	DWORD w;
	WriteFile(f, more, sizeof more - 1, &w, NULL), CloseHandle(f);
	WCHAR b1[MAX_PATH], b2[MAX_PATH];
	gs_rec_base(r1, b1, MAX_PATH), gs_rec_base(r2, b2, MAX_PATH);
	/* a match with the drop's turn (rules 8): noted so; played back by a PC with it and by one without, always with O1-O3, as those noted 5 are */
	static WCHAR r7[] = L"C:\\x\\Playback - seven.rcx";
	int d6 = 1;
	dt_ready = 1, gs_loaded = GS_M_RULES;
	sp[1] = (DWORD)r7, sp[2] = GENERIC_WRITE;
	gs_rec_cf(sp);
	t = (char *)uis_read_file(gs_rec_index, &n);
	d6 = t && has(t, "rules 8\tplayback - seven.rcx\r\n");
	if (t)
		HeapFree(GetProcessHeap(), 0, t);
	for (int i = 0; i < 2; i++, dt_ready = 0)
		d6 = d6 && gs_rec_mode(L"playback - seven.rcx") == GS_M_RULES && gs_rec_fixes >= GS_RULES && gs_rec_mode(b1) == GS_M_RULES && gs_rec_mode(L"2.3's.rcx") == GS_M_RULES &&
		     gs_rec_mode(L"old one.rcx") == -2;
	check(d6, "drop turn: its recordings are noted with rules 8 and play back with the fixes on any PC that has them; those noted 3 and 4 still do");
	int m1 = gs_rec_mode(b1) == GS_M_RULES && gs_rec_mode(b2) == GS_M_ORIG && gs_rec_mode(L"old one.rcx") == -2 && gs_rec_mode(L"2.3's.rcx") == GS_M_RULES && gs_rec_mode(L"unknown.rcx") == -1;
	/* 3 and 4 are the same fixes without O1-O3 (offmap.c): the number is kept, so that their playback goes without them */
	int m2 = gs_rec_mode(L"2.3's.rcx") == GS_M_RULES && gs_rec_fixes == 3 && gs_rec_mode(L"2.5's.rcx") == GS_M_RULES && gs_rec_fixes == 4 &&
	         gs_rec_mode(L"2.5's map.rcx") == GS_M_RULES && gs_rec_fixes == 4 && gs_rec_maps == 3 && gs_rec_mode(L"test.rcx") == GS_M_RULES && gs_rec_fixes == 6 && gs_rec_mode(L"later.rcx") == -2 &&
	         gs_rec_mode(b1) == GS_M_RULES && gs_rec_fixes == GS_RULES;
	check(m2, "recordings: one of IRoN 2.3 to 2.5.3 is told apart from one with today's rules, one of a later IRoN from both");

	check(w1 && m1, "recordings: the rules of the match noted when the game writes its recording, once; another IRoN's fixes and no note told apart");

	/* a match on one of IRoN's own maps: a second note when the map is made, never for an earlier recording */
	static WCHAR r3[] = L"C:\\x\\Playback - map.rcx", r4[] = L"C:\\x\\Playback - other map.rcx";
	WCHAR b3[MAX_PATH], b4[MAX_PATH];
	gs_rec_base(r3, b3, MAX_PATH), gs_rec_base(r4, b4, MAX_PATH);
	gs_loaded = GS_M_RULES;
	sp[1] = (DWORD)r3, sp[2] = GENERIC_WRITE;
	gs_rec_cf(sp);
	int g1 = gs_rec_mode(b3) == GS_M_RULES && gs_rec_maps == 0;
	gs_rec_map(), gs_rec_map();
	int g2 = gs_rec_mode(b3) == GS_M_RULES && gs_rec_maps == NM_VERSION;
	DWORD l3 = 0, l4 = 0;
	char *x3 = (char *)uis_read_file(gs_rec_index, &l3);
	gs_rec_new = 0; /* a new session set-up, in which nothing is recorded: a playback */
	gs_rec_map();
	char *x4 = (char *)uis_read_file(gs_rec_index, &l4);
	int g3 = x3 && x4 && l3 == l4 && has(x4, "rules 5 m5\tplayback - map.rcx\r\n");
	if (x3)
		HeapFree(GetProcessHeap(), 0, x3);
	if (x4)
		HeapFree(GetProcessHeap(), 0, x4);
	f = CreateFileA(gs_rec_index, FILE_APPEND_DATA, 0, NULL, OPEN_ALWAYS, 0, NULL);
	WriteFile(f, "rules 5 m99\tplayback - other map.rcx\r\n", 39, &w, NULL), CloseHandle(f);
	int g4 = gs_rec_mode(b4) == GS_M_RULES && gs_rec_maps == 99 && gs_rec_mode(b1) == GS_M_RULES && gs_rec_maps == 0;
	check(g1 && g2 && g3 && g4, "recordings: a match on one of IRoN's own maps is noted with their version, once, and never an earlier recording");

	/* 2. the code that opens a recording, checked before its fields are used */
	gr_exe = VirtualAlloc(NULL, 0xAA0000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	if (!gr_exe) {
		check(0, "recordings: no memory for the test");
		return;
	}
	gs_exe = gr_exe;
	int c0 = gs_rec_code();
	gr_hex(0x586ECC, "b9"), *(void **)gr_at(0x586ECD) = gr_at(0xE8F7A8);
	gr_hex(0x586EDB, "e830c83c0085c0"), gr_hex(0x586F70, "808e2008000010"), gr_hex(0x953717, "8d7718"), gr_hex(0x95373B, "568d4f2ce8");
	int c1 = gs_rec_code();
	*(void **)gr_at(0x586ECD) = gr_at(0xE8F7A4);
	int c2 = gs_rec_code();
	*(void **)gr_at(0x586ECD) = gr_at(0xE8F7A8);
	check(!c0 && c1 && !c2, "recordings: only the exact code that loads a recording counts, else none is recognised");

	/* 3. a session set-up in a playback: a noted recording gets its rules, an unknown one the original game */
	static const unsigned speeds[5] = { 200, 125, 67, 50, 1 };
	for (int i = 0; i < 5; i++)
		((unsigned *)gr_at(GS_VA_FRAME_MS))[i] = speeds[i];
	*(unsigned char **)gr_at(GS_VA_RECORD) = gr_record;
	zero(gr_record, sizeof gr_record);
	gr_record[0x29] = 2; /* normal speed */
	zero(seen, sizeof seen);
	gs_rec_known = 1, gs_rules_on = 1, gs_rules_ready = 1, gs_ready = 0, gs_solo = 1, gs_pending = 0;
	const char *why = "";
	gr_play(r1, 0x14);
	int s1 = gs_needed(&why) == GS_M_RULES && has(why, "noted as played with the IRoN");
	gr_play(r2, 0x14);
	int o1 = !om_old_rules, s2 = gs_needed(&why) == GS_M_ORIG && has(why, "noted as played with the original") && !om_old_rules;
	gr_play(L"C:\\elsewhere\\2.5's.rcx", 0x14);
	int o2 = gs_needed(&why) == GS_M_RULES && om_old_rules && has(why, "of an older version");
	gr_play(L"C:\\elsewhere\\2.3's.rcx", 0x14);
	o2 = o2 && gs_needed(&why) == GS_M_RULES && om_old_rules;
	gr_play(L"C:\\elsewhere\\test.rcx", 0x14);
	o2 = o2 && gs_needed(&why) == GS_M_RULES && om_old_rules;
	gr_play(L"C:\\elsewhere\\playback - seven.rcx", 0x14);
	o2 = o2 && gs_needed(&why) == GS_M_RULES && !om_old_rules;
	gr_play(L"C:\\elsewhere\\later.rcx", 0x14);
	o2 = o2 && gs_needed(&why) == GS_M_ORIG && !om_old_rules;
	gr_play(L"C:\\elsewhere\\2.5's.rcx", 0x14);
	o2 = o2 && gs_needed(&why) == GS_M_RULES && om_old_rules;
	gr_play(0, 0); /* a new game after it */
	int o3 = gs_needed(&why) == GS_M_RULES && !om_old_rules;
	check(o1 && o2 && o3, "recordings: a match of IRoN 2.3 to 2.5.3 plays back without O1-O3, which it did not have; everything after it has them again");
	gr_play(L"C:\\elsewhere\\from a friend.rcx", 0x14);
	int s3 = gs_needed(&why) == GS_M_ORIG && has(why, "no note of");
	gr_play(0, 0x10); /* playing, but the name cannot be read */
	int s4 = gs_needed(&why) == GS_M_ORIG && has(why, "no note of");
	gr_play(r1, 0); /* a campaign battle's recording: the game takes the playback bit out again */
	int s5 = gs_needed(&why) == GS_M_RULES && has(why, "noted as played with the IRoN");
	gs_rules_ready = 0;
	gr_play(r1, 0x14);
	int s6 = gs_needed(&why) == GS_M_ORIG; /* noted with the fixes, but this PC cannot load them now */
	gs_rules_ready = 1, gs_rec_on = 0;
	gr_play(r2, 0x14);
	int s7 = gs_needed(&why) == GS_M_ORIG && has(why, "noted as played with the original"); /* the notes also count when none can be written */
	gs_rec_on = 1;
	dt_ready = dt_match = 1;
	gr_play(r1, 0x14);
	check(gs_needed(&why) == GS_M_RULES && !dt_match, "drop turn: not in a playback: the recording holds the drop at the turn it had");
	dt_ready = 0;
	check(s1 && s2 && s3 && s4 && s5 && s6 && s7,
	      "recordings: played back with the rules of their match; without a note (another PC's, older) as the original game, never by [gamefix] Solo");
	int s_ready = nm_ready;
	nm_ready = 1;
	gr_play(r1, 0x14);
	int k1 = gs_needed(&why) == GS_M_RULES && !nm_may; /* noted without a map of IRoN's, whatever the seed says */
	gr_play(r3, 0x14);
	int k2 = gs_needed(&why) == GS_M_RULES && nm_may;
	cap_clear();
	gr_play(r4, 0x14);
	int k3 = gs_needed(&why) == GS_M_RULES && !nm_may && count_of("this PC makes other ones") == 1;
	gr_play(L"C:\\elsewhere\\from a friend.rcx", 0x14);
	int k4 = gs_needed(&why) == GS_M_ORIG && nm_may;
	nm_ready = s_ready;
	check(k1 && k2 && k3 && k4, "recordings: only one noted with this version of IRoN's maps is played back on such a map");
	gr_play(0, 0);
	int n1 = gs_needed(&why) == GS_M_RULES && has(why, "Solo=1");
	lw_set(gr_record + 0x53C, other); /* a saved game played alone: the fixes, as before */
	int n2 = gs_needed(&why) == GS_M_RULES && has(why, "Solo=1");
	zero(gr_record + 0x53C, 12);
	gs_solo = 0;
	gr_play(r1, 0x14);
	int n3 = gs_needed(&why) == GS_M_RULES;
	gs_solo = 1;
	check(n1 && n2 && n3, "recordings: a new game alone and a saved game keep the rule for a game alone; a recording does not follow it");

	/* 4. the turns: IRoN's short delay shows in the recording and is played back with it */
	static WCHAR rp[MAX_PATH];
	static char ra[MAX_PATH];
	wsprintfA(ra, "%sfrom a friend.rcx", base);
	MultiByteToWideChar(CP_ACP, 0, ra, -1, rp, MAX_PATH);
	td_fill_code(0);
	td_min = 200, td_max = 300, td_active = 0, td_play = 0;
	td_init(td_exe());
	gr_play(rp, 0x14);
#define gr_turns(p, t, k, o, h) (gr_file(rp, p, t, k, o, h), gs_needed(&why))
	int t1 = gr_turns(2, 3, 200, 0, 1) == GS_M_RULES && td_is_short() && td_play && has(why, "every player had IRoN");
	int t2 = gr_turns(2, 6, 200, 0, 1) == GS_M_ORIG && td_is_own() && !td_active;
	int t3 = gr_turns(8, 5, 90, 0, 0) == GS_M_RULES && td_is_short(); /* an unfinished, unpacked one */
	int t4 = gr_turns(8, 9, 90, 0, 0) == GS_M_ORIG && td_is_own();
	check(t1 && t2 && t3 && t4, "recordings: a match with the short command delay is recognised by its turns: played back with it and, without a note, with IRoN's fixes; "
	                            "any other with the game's own turns, also right after a short one");
	int t5 = gr_turns(6, 7, 90, 0, 1) == GS_M_RULES; /* 6 players: 480 ms = 8 frames at least in the original game */
	int t6 = gr_turns(6, 8, 90, 0, 1) == GS_M_ORIG;
	int t7 = gr_turns(3, 6, 200, 16, 1) == GS_M_ORIG && td_is_own(); /* the odd short turns of an original match */
	int t8 = gr_turns(2, 3, 2, 0, 1) == GS_M_RULES;                  /* over after two turns */
	int t9 = gr_turns(2, 3, 200, 0, 2) == GS_M_ORIG && td_is_own();  /* damaged */
	gr_record[0x29] = 3; /* fast: 50 ms a frame */
	int t10 = gr_turns(2, 8, 200, 0, 1) == GS_M_ORIG && gr_turns(2, 4, 200, 0, 1) == GS_M_RULES;
	gr_record[0x29] = 4, gr_first = 199; /* the fastest: 1 ms a frame */
	int t11 = gr_turns(2, 200, 200, 0, 1) == GS_M_RULES && td_is_short();
	gr_first = 399;
	int t12 = gr_turns(2, 400, 200, 0, 1) == GS_M_ORIG && td_is_own();
	gr_first = 1;
	check(t11 && t12, "recordings: turns of 200 and 400 frames at the fastest speed are told apart too");
	gr_record[0x29] = 2;
	check(t5 && t6 && t7 && t8 && t9 && t10, "recordings: the line between the short delay and the game's own turns depends on players and game speed; "
	                                         "a few odd turns or a damaged file change nothing");
	gr_play(rp, 0x10); /* single-player: its turns mean nothing */
	int u1 = gr_turns(2, 3, 200, 0, 1) == GS_M_ORIG && td_is_own();
	gr_play(rp, 0x14);
	int u2 = gs_needed(&why) == GS_M_RULES && td_is_short();
	gr_play(0, 0);
	int u3 = gs_needed(&why) == GS_M_RULES && td_is_own() && !td_play; /* a new game after it */
	td_write_floor(1), td_active = 1;                                  /* a lobby decided on the short delay */
	int u4 = (gs_needed(&why), td_is_short());
	gr_file(rp, 2, 6, 200, 0, 1), gr_play(rp, 0x14); /* that match over, an old recording opened from the menu */
	int u5 = gs_needed(&why) == GS_M_ORIG && td_is_own() && !td_active;
	check(u1 && u2 && u3 && u4 && u5, "recordings: the short turns end with the playback, a lobby's own decision is left alone, and the last match's short turns "
	                                  "do not reach a recording");
	td_active = 0, td_play = 0, td_capable = 0;
	td_init(save_code ? save_code : td_exe());
	td_capable = 0;
	DeleteFileW(rp);

	gs_exe = save_exe, gs_rec_known = 0, gs_rec_on = 0, gs_rules_ready = gs_rules_on = 0, gs_solo = 0, gs_loaded = GS_M_ORIG;
	VirtualFree(gr_exe, 0, MEM_RELEASE);
	DeleteFileA(gs_rec_index);
	wsprintfA(p, "%sronfix", base);
	RemoveDirectoryA(p);
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);
}
