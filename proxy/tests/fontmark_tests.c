/* Unit tests for fontmark.c (IRoN's mark added to copies of the game's fonts). Included by thunk_test.c after
 * lobbyrow_tests.c. The font: the game's own Georgia when the Steam install is on this PC; without the game (CI) the first
 * of Windows' fonts that fm_patch takes (Arial: a metric for every glyph; Windows' Georgia has fewer, so it is refused);
 * with none, the refusal and its safe outcome are tested. The
 * CreateFileW hook itself is not put into this process (uis_cf_on is set as if it were). */

/* the glyph id a font's Unicode cmap gives a character (the table FreeType picks: (3,1) or (0,3)) */
static unsigned fmt_gid(const unsigned char *d, DWORD n, unsigned ch)
{
	struct fm_font f;
	if (!fm_parse(&f, d, n))
		return 0;
	const struct fm_table *c = fm_find(&f, FM_TAG('c', 'm', 'a', 'p'));
	static unsigned short map[0x10000];
	volatile unsigned short *m = map; /* a plain loop becomes a call to memset, which this DLL does not have */
	for (int i = 0; i < 0x10000; i++)
		m[i] = 0;
	unsigned nt = fm_u16(c->data + 2);
	for (unsigned i = 0; i < nt; i++)
		if (fm_u16(c->data + 4 + 8 * i) == 3 && fm_u16(c->data + 6 + 8 * i) == 1) {
			DWORD so = fm_u32(c->data + 8 + 8 * i);
			fm_cmap_read(c->data + so, c->len - so, map);
		}
	return map[ch];
}
/* 1 = a font fm_patch takes (the game's own where the game is installed, else one of Windows'), 2 = only fonts it
 * refuses, 0 = no font at all */
static int fmt_find_font(char *p)
{
	static const char *const tries[] = {"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Rise of Nations\\Data\\Fonts\\georgia.ttf",
	                                    "C:\\Windows\\Fonts\\georgia.ttf", "C:\\Windows\\Fonts\\arial.ttf", "C:\\Windows\\Fonts\\times.ttf",
	                                    "C:\\Windows\\Fonts\\verdana.ttf", "C:\\Windows\\Fonts\\tahoma.ttf", "C:\\Windows\\Fonts\\cour.ttf"};
	int found = 0;
	for (int i = 0; i < 7 && found != 1; i++) {
		DWORD n = 0, on = 0;
		unsigned char *d = uis_read_file(tries[i], &n), *o = d ? fm_patch(d, n, &on) : 0;
		if (o)
			lstrcpyA(p, tries[i]), found = 1;
		else if (d && !found)
			lstrcpyA(p, tries[i]), found = 2;
		if (o)
			HeapFree(GetProcessHeap(), 0, o);
		if (d)
			HeapFree(GetProcessHeap(), 0, d);
	}
	return found;
}

static __attribute__((noinline)) void test_fontmark(void)
{
	static char font[MAX_PATH], saved_dir[MAX_PATH], base[MAX_PATH], p[MAX_PATH], ini[MAX_PATH];
	int kind = fmt_find_font(font);
	if (!kind) {
		check(1, "font mark: no TrueType font on this PC to test with (skipped)");
		return;
	}
	DWORD n = 0, on = 0;
	unsigned char *src = uis_read_file(font, &n), *o = src ? fm_patch(src, n, &on) : 0;
	struct fm_font sf, of;
	int parsed = o && fm_parse(&sf, src, n) && fm_parse(&of, o, on);
	unsigned ng = parsed ? fm_u16(fm_find(&sf, FM_TAG('m', 'a', 'x', 'p'))->data + 4) : 0;
	int ok1 = parsed && fm_u16(fm_find(&of, FM_TAG('m', 'a', 'x', 'p'))->data + 4) == ng + FM_NGLYPH &&
	          fm_u16(fm_find(&of, FM_TAG('h', 'h', 'e', 'a'))->data + 34) == ng + FM_NGLYPH &&
	          fm_find(&of, FM_TAG('h', 'm', 't', 'x'))->len == 4 * (ng + FM_NGLYPH) && fm_find(&of, FM_TAG('l', 'o', 'c', 'a'))->len == 4 * (ng + 1 + FM_NGLYPH) &&
	          fm_u32(fm_find(&of, FM_TAG('p', 'o', 's', 't'))->data) == 0x00030000 && fm_find(&of, FM_TAG('I', 'R', 'o', 'N'));
	/* every character keeps its glyph; FM_CHAR is the new last one */
	int same = parsed;
	static const unsigned chars[] = {'A', 'g', '0', '[', 0xE9, 0xDF, 0x2019, 0x20AC};
	for (int i = 0; same && i < 8; i++)
		same = fmt_gid(src, n, chars[i]) == fmt_gid(o, on, chars[i]) && fmt_gid(o, on, chars[i]);
	int added = parsed && fmt_gid(o, on, FM_CHAR) == ng && fmt_gid(o, on, FM_CHAR + 3) == ng + 3 && !fmt_gid(src, n, FM_CHAR);
	/* the new glyph's data: as many contours as the mark has, inside its box; the font's checksums add up */
	const struct fm_table *lo = parsed ? fm_find(&of, FM_TAG('l', 'o', 'c', 'a')) : 0, *gl = parsed ? fm_find(&of, FM_TAG('g', 'l', 'y', 'f')) : 0;
	DWORD gat = lo ? fm_u32(lo->data + 4 * ng) : 0, gend = lo ? fm_u32(lo->data + 4 * (ng + 1)) : 0;
	int glyph = lo && gend > gat && gend <= gl->len && (short)fm_u16(gl->data + gat) == fm_g_nc[0] &&
	            (short)fm_u16(gl->data + gat + 4) >= 0 && (short)fm_u16(gl->data + gat + 8) > (short)fm_u16(gl->data + gat + 4);
	int sums = o && fm_checksum(o, on) == 0xB1B0AFBAu;
	if (kind == 1)
		check(ok1 && same && added && glyph && sums,
		      "font mark: the copy has IRoN's glyphs more (maxp, hhea, hmtx, loca, glyf), every character keeps its glyph, the mark at U+E001, the ping bars after it, "
		      "post without glyph names, the file's checksum adds up");
	else
		check(src && !o, "font mark: no font of the game's shape on this PC (no game installed here): Windows' own is refused, no copy made "
		                 "(the copy itself is tested where the game is installed)");

	/* the game's folder in %TEMP%: all eight fonts (copies of one) -> the mark is used; the copies are kept next time */
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH, base);
	lstrcatA(base, "ronfix_fm_test\\");
	CreateDirectoryA(base, NULL);
	lstrcpyA(dir, base);
	wsprintfA(ini, "%sronfix.ini", base);
	wsprintfA(p, "%sData", base);
	CreateDirectoryA(p, NULL);
	wsprintfA(p, "%sData\\Fonts", base);
	CreateDirectoryA(p, NULL);
	for (int k = 0; k < FM_FONTS; k++) {
		wsprintfA(p, "%sronfix\\fonts\\%s.ttf", base, fm_name[k]); /* what an interrupted run left */
		DeleteFileA(p);
		wsprintfA(p, "%sData\\Fonts\\%s.ttf", base, fm_name[k]);
		uis_write_file(p, (const char *)src, n);
	}
	uis_cf_on = 1, uis_cf_more = 0, lr_mark = 0, lr_names = 1, fm_said = 0;
	cap_clear();
	if (kind == 2) { /* fonts it cannot mark: no mark at all, nothing redirected, the text instead */
		int r0 = fm_init(ini) == 0 && !lr_mark && !uis_cf_more && fm_ready == 0 && count_of("LOBBY mark: not used (0 of 8") == 1;
		for (int k = 0; k < FM_FONTS; k++) {
			wsprintfA(p, "%sronfix\\fonts\\%s.ttf", base, fm_name[k]);
			r0 = r0 && GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES;
		}
		check(r0, "font mark: with fonts it cannot mark, no copy, no mark, nothing redirected: the text in front of the names");
		goto done;
	}
	int r1 = fm_init(ini) == 1 && fm_ready == FM_FONTS && lr_mark == 1 && uis_cf_more == fm_redirect &&
	         count_of("LOBBY mark: IRON in front of the names of IRoN players, drawn with the game's fonts (8 copies made, 0 kept") == 1;
	uis_cf_more = 0, lr_mark = 0;
	cap_clear();
	int r2 = fm_init(ini) == 1 && count_of("(0 copies made, 8 kept") == 1;

	/* the hook: reads of the game's fonts get the copy, by full path or relative, any case; writes and other files do not */
	static struct uis_regs regs;
	DWORD sp[8];
	static WCHAR gw[MAX_PATH], full[MAX_PATH];
	MultiByteToWideChar(CP_ACP, 0, base, -1, gw, MAX_PATH);
	wsprintfW(full, L"%lsDATA\\fonts\\GeorgiaB.TTF", gw);
	zero(&regs, sizeof regs);
	const WCHAR *in[] = {L"Data\\Fonts\\arial.ttf", full, L".\\data/fonts/georgiaz.ttf", L"Data\\Fonts\\cour.ttf", L"Data\\Fonts\\arial.ttf.bak",
	                     L"mods\\x\\Data\\Fonts\\arial.ttf", L"Data\\help.xml"};
	int want[] = {0, 5, 7, -1, -1, -1, -1}, hook_ok = 1;
	cap_clear();
	for (int i = 0; i < 7; i++) {
		sp[1] = (DWORD)in[i], sp[2] = GENERIC_READ;
		uis_createfile_enter(&regs, sp);
		if (want[i] < 0 ? sp[1] != (DWORD)in[i] : lstrcmpW((const WCHAR *)sp[1], fm_copy[want[i]]))
			hook_ok = 0;
	}
	sp[1] = (DWORD)in[0], sp[2] = GENERIC_READ | GENERIC_WRITE;
	uis_createfile_enter(&regs, sp);
	hook_ok = hook_ok && sp[1] == (DWORD)in[0] && count_of("LOBBY mark: the game reads its fonts with IRoN's mark in them (first: arial.ttf)") == 1;

	/* one font missing (or not a font): no mark at all (a box would stand in front of names in that font), the text instead */
	uis_cf_more = 0, lr_mark = 0;
	wsprintfA(p, "%sData\\Fonts\\ariali.ttf", base);
	uis_write_file(p, "not a font", 10);
	cap_clear();
	int r3 = fm_init(ini) == 0 && !lr_mark && !uis_cf_more && fm_ready == 0 && count_of("LOBBY mark: not used (7 of 8") == 1;
	/* [lobby] NameMark=0 or NameTags=0: off */
	WritePrivateProfileStringA("lobby", "NameMark", "0", ini);
	int r4 = fm_init(ini) == 0 && !lr_mark;
	check(r1 && r2 && hook_ok && r3 && r4,
	      "font mark: all eight fonts copied with the mark and the game's reads of them redirected; unchanged copies kept; one font "
	      "missing, NameMark=0: no mark, the text in front of the names");

done:

	uis_cf_more = 0, uis_cf_on = 0, lr_mark = 0, fm_ready = 0, fm_next = 0;
	for (int k = 0; k < FM_FONTS; k++) {
		fm_copy[k][0] = 0;
		wsprintfA(p, "%sData\\Fonts\\%s.ttf", base, fm_name[k]);
		DeleteFileA(p);
		wsprintfA(p, "%sronfix\\fonts\\%s.ttf", base, fm_name[k]);
		DeleteFileA(p);
	}
	static const char *const rm[] = {"ronfix\\fonts", "ronfix", "Data\\Fonts", "Data", "ronfix.ini"};
	for (int i = 0; i < 5; i++) {
		wsprintfA(p, "%s%s", base, rm[i]);
		if (!DeleteFileA(p))
			RemoveDirectoryA(p);
	}
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	if (src)
		HeapFree(GetProcessHeap(), 0, src);
}

/* the mark in a match: which calls of the game's name function get it, whose records, and the name as drawn. The game's
 * memory is stood in for by a scratch block as exe_base; the strings and network players are lobbyrow_tests.c's fakes */
static __attribute__((noinline)) void test_fontmark_match(void)
{
	unsigned char *save_base = exe_base, *mem = VirtualAlloc(0, 0x900000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!mem) {
		check(0, "font mark in a match: no scratch memory");
		return;
	}
	static unsigned char frame[16], out[0x14];
	static struct lt_member saved[LT_MEMBERS];
	static char saved_self[sizeof lt_self], saved_val[sizeof lt_val];
	fm_cpy((unsigned char *)saved, (const unsigned char *)ltm, sizeof saved);
	lf_strcpy(saved_self, lt_self, sizeof saved_self), lf_strcpy(saved_val, lt_val, sizeof saved_val);
	exe_base = mem;
	unsigned char *tbl = mem + 0x850000, *rec = tbl + 0x44 + 2 * 0x8C, *rec_other = tbl + 0x44 + 5 * 0x8C;
	*(unsigned char **)FM_VA(0x00C061E8) = tbl, *(unsigned char **)FM_VA(0x00C061EC) = tbl;
	*(unsigned char **)(rec + 0x7C) = lw_peer[1], *(unsigned char **)(rec_other + 0x7C) = lw_peer[2];

	/* 1. at the countdown: this PC and the members known to have IRoN (not the old RoN-Fix, not those without) */
	for (int i = 0; i < LT_MEMBERS; i++)
		ltm[i].id[0] = 0;
	lf_strcpy(lt_self, "AAAA1111AAAA1111", sizeof lt_self), lf_strcpy(lt_val, "24:2.2", sizeof lt_val);
	static const char *const ids[3] = {"BBBB2222BBBB2222", "CCCC3333CCCC3333", "DDDD4444DDDD4444"};
	static const int states[3] = {24, LT_NONE, LT_OLD};
	for (int i = 0; i < 3; i++)
		lf_strcpy(ltm[i].id, ids[i], 40), ltm[i].here = 1, ltm[i].state = states[i];
	fm_countdown();
	int c1 = fm_nids == 2 && !lstrcmpA(fm_ids[0], "AAAA1111AAAA1111") && !lstrcmpA(fm_ids[1], "BBBB2222BBBB2222");

	/* 2. the sites: a direct call that only draws, one through 0x006DAA70 that only draws, the chat line that is sent */
	DWORD ebp = (DWORD)frame;
	*(DWORD *)(frame + 4) = (DWORD)FM_VA(0x0064ABCD + 5);
	int s1 = fm_site((DWORD)FM_VA(0x006D3393 + 5), 0) == 0x006D3393 && fm_site((DWORD)FM_VA(FM_VIA_RET), ebp) == 0x0064ABCD;
	*(DWORD *)(frame + 4) = (DWORD)FM_VA(0x006D3013 + 5);
	int s2 = !fm_site((DWORD)FM_VA(FM_VIA_RET), ebp) && !fm_site((DWORD)FM_VA(0x009E589E + 5), 0) && !fm_site((DWORD)FM_VA(0x0099F1E9 + 5), 0);

	/* 3. the name as drawn: the mark in front of an IRoN player's, once; nothing for another player's, a moved table or a
	 * record outside it */
	struct uis_regs r;
	DWORD sp[4];
	zero(&r, sizeof r);
	lr_assign_orig = (void *)lw_assign, ls_ctor = lw_ctor, ls_free = lw_free, ls_thread = GetCurrentThreadId(), fm_match_on = 1;
	lw_set(out, L"Bravo");
	sp[0] = (DWORD)FM_VA(0x006D3393 + 5), sp[1] = (DWORD)out, r.ecx = (DWORD)rec;
	DWORD u = fm_name_enter(&r, sp);
	fm_name_leave(&r, u);
	WCHAR t[LR_TEXT];
	int n1 = u == (DWORD)out && lr_read(out, t, LR_TEXT) && lr_weq(t, L"\xe001 Bravo");
	fm_name_leave(&r, fm_name_enter(&r, sp)); /* drawn again from the same string: not twice */
	int n2 = lr_read(out, t, LR_TEXT) && lr_weq(t, L"\xe001 Bravo");
	r.ecx = (DWORD)rec_other;
	int n3 = !fm_name_enter(&r, sp);
	r.ecx = (DWORD)(rec + 4);
	int n4 = !fm_name_enter(&r, sp);
	r.ecx = (DWORD)rec, *(unsigned char **)FM_VA(0x00C061EC) = tbl + 0x100;
	int n5 = !fm_name_enter(&r, sp);
	*(unsigned char **)FM_VA(0x00C061EC) = tbl;
	sp[0] = (DWORD)FM_VA(0x006D3013 + 5); /* not a listed site */
	int n6 = !fm_name_enter(&r, sp);
	sp[0] = (DWORD)FM_VA(0x006D3393 + 5), fm_match_on = 0;
	int n7 = !fm_name_enter(&r, sp);
	check(c1 && s1 && s2 && n1 && n2 && n3 && n4 && n5 && n6 && n7,
	      "font mark in a match: who has IRoN noted at the countdown; the mark in front of their names only where the game just "
	      "draws them (never in a chat line that is sent, a file, the scenario script), once; nobody else's, never on a doubtful table");

	fm_match_on = 0, fm_nids = 0, exe_base = save_base;
	fm_cpy((unsigned char *)ltm, (const unsigned char *)saved, sizeof saved);
	lf_strcpy(lt_self, saved_self, sizeof lt_self), lf_strcpy(lt_val, saved_val, sizeof lt_val);
	VirtualFree(mem, 0, MEM_RELEASE);
}
