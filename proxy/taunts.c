/* [sound] Taunts: a taunt pack the player has himself (2026-12-14, user's request). IRoN ships and hosts no sounds: its
 * setup (setup/taunts.c) takes a .zip the player already has, such as the community's Rise of Babel, and puts each clip
 * numbered 101 to 999 into <game>\ronfix\taunts\<number>.wav, with taunts.txt: one line per clip, "<number><TAB><text>",
 * UTF-8. The game's list of taunts is the <TAUNTS> part of Data\sound.xml (or sound.xml.7 / .10 / .12 / .16 in the
 * game's other languages). Here that list is read at start-up and written again as ronfix\sound-ronfix.xml<suffix>
 * with the pack's taunts in it (they take the place of the game's 101-200, which repeat its 1-100); through the
 * CreateFileW hook (uiscale.c) the game reads that copy. The game's own file is never changed.
 *
 * Why no lobby agreement is needed: only the number of a taunt travels, and each PC plays its own file for it. The
 * orders some taunts give to computer players (the "id" of an entry: 0x009809D0) are looked up by the SENDER's game and
 * travel in the same turn command (C_chat_parse_channel_prefix 0x006D2C50), so all PCs apply the same one whatever their
 * lists say. The pack's entries have no id: they order nothing. In a match the text travels too (the sender's), so it
 * is kept to TNT_TEXT characters, about what the game's own longest taunt has.
 * A sound is loaded when it is first played (flag 0x20 in 0x00980DF0), so a long list costs nothing at start-up.
 * Included by netproxy.c after soundpack.c. */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#define TNT_LO 101 /* 1-100 stay the game's own */
#define TNT_HI 999 /* a number typed in the chat has three digits at most */
#define TNT_TEXT 100
#define TNT_FILES 5
static const WCHAR *const tnt_suffix[TNT_FILES] = {L"", L".7", L".10", L".12", L".16"}; /* the exe's table 0x00B1CA54 */
static WCHAR tnt_xml[TNT_FILES][MAX_PATH + 40]; /* the copy for each of them; empty = none */
static const char *tnt_text[TNT_HI + 1];        /* the text of each taunt in the list, UTF-8, not ended */
static unsigned short tnt_len[TNT_HI + 1];
static WCHAR tnt_game[MAX_PATH]; /* <game>\, lower case */
static int tnt_game_len, tnt_n;
static int (*tnt_next)(DWORD *sp); /* the hook's user before us (the sound pack) */
static volatile LONG tnt_said, tnt_other;

/* taunts.txt: the numbers in range, each once (the first line of a number counts); the count */
static int tnt_parse(const char *t, DWORD n)
{
	int found = 0;
	for (int k = 0; k <= TNT_HI; k++)
		tnt_text[k] = 0, tnt_len[k] = 0;
	for (DWORD i = 0; i < n;) {
		DWORD e = i, s;
		while (e < n && t[e] != '\n')
			e++;
		unsigned num = 0;
		for (s = i; s < e && s < i + 4 && t[s] >= '0' && t[s] <= '9'; s++)
			num = num * 10 + (unsigned)(t[s] - '0');
		if (s > i && s < e && t[s] == '\t' && num >= TNT_LO && num <= TNT_HI && !tnt_text[num]) {
			DWORD l = e - s - 1;
			if (l && t[e - 1] == '\r')
				l--;
			tnt_text[num] = t + s + 1;
			tnt_len[num] = (unsigned short)(l > TNT_TEXT * 4 ? TNT_TEXT * 4 : l);
			found++;
		}
		i = e + 1;
	}
	return found;
}

static DWORD tnt_puts(char *o, DWORD k, const char *s)
{
	while (*s)
		o[k++] = *s++;
	return k;
}
/* one entry as the game writes them; what is not plain ASCII as &#<code>;, so the file's encoding does not matter */
static DWORD tnt_entry(char *o, DWORD k, int num)
{
	WCHAR w[TNT_TEXT * 4 + 1];
	char b[160];
	int n = tnt_len[num] ? MultiByteToWideChar(CP_UTF8, 0, tnt_text[num], tnt_len[num], w, TNT_TEXT * 4) : 0;
	wsprintfA(b, "\r\n    <TAUNT index=\"%d\" file=\".\\ronfix\\taunts\\%d.wav\" id=\"\" volume=\"255\">\r\n      <STRING>", num, num);
	k = tnt_puts(o, k, b);
	for (int i = 0; i < n && i < TNT_TEXT; i++) {
		WCHAR c = w[i];
		if (c == L'&')
			k = tnt_puts(o, k, "&amp;");
		else if (c == L'<')
			k = tnt_puts(o, k, "&lt;");
		else if (c == L'>')
			k = tnt_puts(o, k, "&gt;");
		else if (c < 32)
			o[k++] = ' ';
		else if (c < 127)
			o[k++] = (char)c;
		else if (c < 0xA0 || (c >= 0xD800 && c < 0xE000) || c >= 0xFFFE)
			o[k++] = '?'; /* not a character the game's font could have, or not one XML allows */
		else {
			wsprintfA(b, "&#%u;", (unsigned)c);
			k = tnt_puts(o, k, b);
		}
	}
	return tnt_puts(o, k, "</STRING>\r\n    </TAUNT>");
}
/* the game's list with the pack's entries: its own ones of the same numbers left out, the pack's at the end of
 * <TAUNTS>; everything else byte for byte. 0 = the file is not built as expected */
static char *tnt_merge(const char *src, DWORD n, DWORD *on)
{
	int a = uis_find(src, n, "<TAUNTS>");
	int z = a < 0 ? -1 : uis_find(src + a, n - (DWORD)a, "</TAUNTS>");
	if (z < 0)
		return 0;
	DWORD from = (DWORD)a + 8, to = (DWORD)(a + z), k = 0;
	/* an entry: under 160 bytes around it and at most 8 ("&#65533;") per character of its text */
	char *o = (char *)HeapAlloc(GetProcessHeap(), 0, n + (DWORD)tnt_n * (200 + TNT_TEXT * 8) + 64);
	if (!o)
		return 0;
	for (DWORD i = 0; i < from; i++)
		o[k++] = src[i];
	DWORD floor = k;
	for (DWORD i = from; i < to;) {
		int s = uis_find(src + i, to - i, "<TAUNT ");
		if (s < 0) {
			while (i < to)
				o[k++] = src[i++];
			break;
		}
		int e = uis_find(src + i + s, to - i - (DWORD)s, "</TAUNT>");
		int x = uis_find(src + i + s, to - i - (DWORD)s, " index=\"");
		int g = uis_find(src + i + s, to - i - (DWORD)s, ">");
		if (e < 0 || x < 0 || x > g) {
			HeapFree(GetProcessHeap(), 0, o);
			return 0;
		}
		unsigned num = 0;
		const char *d = src + i + s + x + 8;
		for (int j = 0; j < 4 && d[j] >= '0' && d[j] <= '9'; j++)
			num = num * 10 + (unsigned)(d[j] - '0');
		DWORD end = i + (DWORD)(s + e) + 8;
		if (num >= TNT_LO && num <= TNT_HI && tnt_text[num]) { /* the pack has it: what stood before it, not itself */
			for (DWORD q = i + (DWORD)s; i < q;)
				o[k++] = src[i++];
			while (k > floor && (o[k - 1] == ' ' || o[k - 1] == '\t' || o[k - 1] == '\r' || o[k - 1] == '\n'))
				k--;
		} else
			while (i < end)
				o[k++] = src[i++];
		i = end;
	}
	while (k > floor && (o[k - 1] == ' ' || o[k - 1] == '\t' || o[k - 1] == '\r' || o[k - 1] == '\n'))
		k--;
	for (int num = TNT_LO; num <= TNT_HI; num++)
		if (tnt_text[num])
			k = tnt_entry(o, k, num);
	k = tnt_puts(o, k, "\r\n  ");
	for (DWORD i = to; i < n; i++)
		o[k++] = src[i];
	*on = k;
	return o;
}

/* which of the game's sound lists a path names (0-4), -1 = none; *other = a sound list, but not the game's (a mod's) */
static int tnt_which(const WCHAR *p, int *other)
{
	static const WCHAR name[] = L"data\\sound.xml";
	const WCHAR *q = p;
	int i = 0, rel = 1;
	*other = 0;
	while (q[0] == L'.' && (q[1] == L'\\' || q[1] == L'/'))
		q += 2;
	if (q[0] && q[1] == L':') {
		for (rel = 0; i < tnt_game_len; i++)
			if (spk_low(q[i]) != tnt_game[i])
				break;
		rel = i == tnt_game_len;
		if (rel)
			q += i;
	}
	if (rel) {
		for (i = 0; name[i]; i++)
			if (spk_low(q[i]) != name[i])
				break;
		if (!name[i])
			for (int k = 0; k < TNT_FILES; k++)
				if (!spk_cmp(q + i, tnt_suffix[k]))
					return k;
	}
	int n = 0; /* ends in \data\sound.xml somewhere else: for the log */
	while (p[n])
		n++;
	for (i = 13; i >= 0 && n > 13 && spk_low(p[n - 14 + i]) == name[i]; i--)
		;
	*other = n > 14 && i < 0 && (p[n - 15] == L'\\' || p[n - 15] == L'/');
	return -1;
}
/* the hook's part: a read of the game's sound list gets the copy with the pack's taunts */
static int tnt_redirect(DWORD *sp)
{
	int other = 0, k = (sp[2] & (GENERIC_WRITE | GENERIC_ALL)) ? -1 : tnt_which((const WCHAR *)sp[1], &other);
	if (k >= 0 && tnt_xml[k][0]) {
		sp[1] = (DWORD)tnt_xml[k];
		if (!InterlockedExchange(&tnt_said, 1))
			logline("TAUNTS: the game read its sound list with the pack's taunts in it");
		return 1;
	}
	if (other && !InterlockedExchange(&tnt_other, 1))
		logline("TAUNTS: the game reads another sound list (a mod's): the taunt pack is not in that one");
	return tnt_next ? tnt_next(sp) : 0;
}

/* at the core's start-up, before the game reads its sound list; 1 = the pack is in */
static int tnt_init(const char *ini)
{
	char p[MAX_PATH + 64];
	DWORD n = 0;
	if (!GetPrivateProfileIntA("sound", "Taunts", 1, ini))
		return 0;
	wsprintfA(p, "%sronfix\\taunts\\taunts.txt", dir);
	char *list = (char *)uis_read_file(p, &n);
	if (!list)
		return 0; /* no pack: nothing to say */
	int listed = tnt_parse(list, n), missing = 0, files = 0;
	for (int k = TNT_LO; k <= TNT_HI; k++)
		if (tnt_text[k]) {
			wsprintfA(p, "%sronfix\\taunts\\%d.wav", dir, k);
			if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES)
				tnt_text[k] = 0, missing++;
		}
	tnt_n = listed - missing;
	WCHAR gw[MAX_PATH];
	MultiByteToWideChar(CP_ACP, 0, dir, -1, gw, MAX_PATH);
	for (tnt_game_len = 0; gw[tnt_game_len] && tnt_game_len < MAX_PATH - 1; tnt_game_len++)
		tnt_game[tnt_game_len] = spk_low(gw[tnt_game_len]);
	tnt_game[tnt_game_len] = 0;
	for (int k = 0; k < TNT_FILES; k++) {
		DWORD sn = 0, on = 0;
		tnt_xml[k][0] = 0;
		wsprintfA(p, "%sData\\sound.xml%ls", dir, tnt_suffix[k]);
		char *src = tnt_n ? (char *)uis_read_file(p, &sn) : 0, *o = src ? tnt_merge(src, sn, &on) : 0;
		wsprintfA(p, "%sronfix\\sound-ronfix.xml%ls", dir, tnt_suffix[k]);
		if (o && uis_write_file(p, o, on)) {
			MultiByteToWideChar(CP_ACP, 0, p, -1, tnt_xml[k], MAX_PATH + 40);
			files++;
		}
		if (o)
			HeapFree(GetProcessHeap(), 0, o);
		if (src)
			HeapFree(GetProcessHeap(), 0, src);
	}
	for (int k = 0; k <= TNT_HI; k++) /* they point into the list, which goes now */
		tnt_text[k] = 0;
	HeapFree(GetProcessHeap(), 0, list);
	if (!files) {
		logline("TAUNTS: the pack is not used (%d listed, %d without their sound file%s)", listed, missing,
		        tnt_n ? "; the game's Data\\sound.xml is not built as expected, or the copy could not be written" : "");
		return 0;
	}
	if (!uis_cf_attach()) {
		for (int k = 0; k < TNT_FILES; k++)
			tnt_xml[k][0] = 0;
		logline("TAUNTS: OFF (Windows' CreateFileW is not as expected)");
		return 0;
	}
	tnt_next = uis_cf_more;
	uis_cf_more = tnt_redirect;
	logline("TAUNTS: %d taunts from ronfix\\taunts added to the game's own 1 to 100, on this PC only (%d listed without their "
	        "sound file; [sound] Taunts=1)", tnt_n, missing);
	return 1;
}

#pragma clang attribute pop
