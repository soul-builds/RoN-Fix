/* Load: saved games, scenarios and recordings. The game has one window for all of them (class LoadWin, one object at 0xEBE4E0): a list of names in a folder. Here the same list with the day of every file,
 * the newest first, and a word to look for. Clicks go to the game's own list and buttons; saving (in a match) stays the game's window.
 * +0x4B8 the title, +0x4CC the folder, +0x4F4 the endings it takes, +0x508 the name of the row that leads one folder up, +0x4AC it saves, +0x51C it waits for an answer; a row: +0 0 = a folder, +8 its name */
static unsigned char *load_list() { return kid(load_win, L"files", false); }
struct File { unsigned char *e; ULONGLONG at, size; unsigned name; int next; bool dir, up; };
static File files[4096];
static int nfiles, file_order[4096], nshown_files, load_sort, load_down, load_named;
static wchar_t load_seek[40], load_dir[600];
static float scroll_files, files_high;
static unsigned load_sig;
static unsigned char *load_button(const wchar_t *n) { return kid(load_win, n, false); }
static void press_load(const wchar_t *n) { unsigned char *b = load_button(n); if (usable(b)) (*(void(__thiscall **)(void *, void *))(*(unsigned char **)load_win + 0x2AC))(load_win, b + 0x10); } /* LoadWin::on_button_clicked */
static unsigned low_hash(const wchar_t *s, size_t n) { unsigned h = 7; for (size_t i = 0; i < n; i++) h = h * 31 + (unsigned)(ULONG_PTR)CharLowerW((LPWSTR)(ULONG_PTR)s[i]); return h; }
static void learn_files() /* the rows of the game's list, and what the disk knows of them: once per folder */
{
	unsigned char *l = load_list(), **e = l ? (unsigned char **)ptr(l, 0xBF8) : 0;
	const int n = e ? num(l, 0xBEC) : 0;
	static short head_[1024];
	static wchar_t b[MAX_PATH + 40], up[80];
	text_of(load_win + 0x4CC, b, MAX_PATH);
	unsigned s = low_hash(b, wcslen(b)) * 31 + n;
	for (int i = 0; i < n; i += 1 + n / 32) s = s * 31 + (unsigned)(ULONG_PTR)e[i];
	if (n) s = s * 31 + (unsigned)(ULONG_PTR)e[n - 1];
	if (s == load_sig) return;
	if (wcscmp(b, load_dir)) lstrcpynW(load_dir, b, 600), scroll_files = 0, load_seek[0] = 0, load_sort = load_down = 0;
	load_sig = s, nfiles = 0, memset(head_, -1, sizeof head_), text_of(load_win + 0x508, up, 80);
	load_named = wcsstr(load_dir, L"cenario") != 0; /* scenarios are looked for by name, one's own games by day */
	for (int i = 0; i < n && nfiles < N_OF(files); i++) {
		if (!e[i]) continue;
		File &f = files[nfiles];
		text_of(e[i] + 8, b, MAX_PATH), f = {e[i], 0, 0, low_hash(b, wcslen(b)), -1, !num(e[i], 0), false}, f.up = f.dir && !wcscmp(b, up);
		if (!f.dir) f.next = head_[f.name & 1023], head_[f.name & 1023] = (short)nfiles;
		nfiles++;
	}
	const size_t k = wcslen(load_dir);
	swprintf(b, MAX_PATH + 40, L"%ls%ls*", load_dir, k && load_dir[k - 1] != '\\' ? L"\\" : L"");
	WIN32_FIND_DATAW d;
	const HANDLE h = FindFirstFileW(b, &d);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		const wchar_t *dot = wcsrchr(d.cFileName, '.');
		if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !dot) continue;
		const unsigned q = low_hash(d.cFileName, dot - d.cFileName);
		for (int i = head_[q & 1023]; i >= 0; i = files[i].next) if (files[i].name == q) {
			const ULONGLONG at = (ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
			if (at > files[i].at) files[i].at = at, files[i].size = (ULONGLONG)d.nFileSizeHigh << 32 | d.nFileSizeLow; /* two of one name: the newer */
		}
	} while (FindNextFileW(h, &d));
	FindClose(h);
}
static void file_name(const File &f, wchar_t *o, int max) { text_of(f.e + 8, o, max); }
static bool file_before(int a, int b) /* folders first, the way up before them all */
{
	const File &p = files[a], &q = files[b];
	if (p.up != q.up) return p.up;
	if (p.dir != q.dir) return p.dir;
	const bool by_day = load_sort == 2 || (!load_sort && !load_named);
	if (!p.dir && by_day && p.at != q.at) return (p.at > q.at) != (load_sort == 2 && load_down);
	static wchar_t s[MAX_PATH], t[MAX_PATH];
	file_name(p, s, MAX_PATH), file_name(q, t, MAX_PATH);
	const int c = CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, s, -1, t, -1) - 2;
	return c ? (c < 0) != (load_sort == 1 && load_down) : a < b;
}
static void files_in_order()
{
	static unsigned was;
	unsigned s = load_sig * 31 + load_sort * 7 + load_down + 1;
	for (const wchar_t *p = load_seek; *p; p++) s = s * 31 + *p;
	if (s == was) return;
	was = s, nshown_files = 0;
	wchar_t b[MAX_PATH];
	for (int i = 0; i < nfiles; i++) { file_name(files[i], b, MAX_PATH); if (!*load_seek || has_words(b, load_seek)) file_order[nshown_files++] = i; }
	for (int gap = nshown_files / 2; gap > 0; gap /= 2) for (int i = gap; i < nshown_files; i++) { const int v = file_order[i]; int j = i; for (; j >= gap && file_before(v, file_order[j - gap]); j -= gap) file_order[j] = file_order[j - gap]; file_order[j] = v; }
}
static void open_file(const File &f) { unsigned char *l = load_list(); if (l) ((void(__thiscall *)(void *, void *, int, int, void *))va(0x83D900))(load_win, l + 0x10, 0, 0, f.e); } /* LoadWin::on_listbox_double_clicked: takes the row's name, then does what its button does */
static File *chosen_file() { unsigned char *l = load_list(), *on = l ? ptr(l, 0x278) : 0; for (int i = 0; on && i < nfiles; i++) if (files[i].e == on) return &files[i]; return 0; }
static void choose_file(const File &f) { unsigned char *l = load_list(); if (l && ptr(l, 0x278) == f.e) *(void **)(l + 0x278) = 0; /* the first row of a folder just opened is marked, but the window has not taken its name yet */ if (l) ((void(__thiscall *)(void *, void *))va(0x5342A0))(l, f.e); } /* ListBox2::set_selected: the window then takes its name */
static void day_of(ULONGLONG at, wchar_t *o, int max, bool long_)
{
	static const wchar_t *const M[] = {L"January", L"February", L"March", L"April", L"May", L"June", L"July", L"August", L"September", L"October", L"November", L"December"};
	FILETIME f = {(DWORD)at, (DWORD)(at >> 32)}, l;
	SYSTEMTIME s, now_;
	o[0] = 0;
	if (!at || !FileTimeToLocalFileTime(&f, &l) || !FileTimeToSystemTime(&l, &s)) return;
	GetLocalTime(&now_);
	FILETIME n;
	SystemTimeToFileTime(&now_, &n);
	const ULONGLONG day = 864000000000ull, a = ((ULONGLONG)l.dwHighDateTime << 32 | l.dwLowDateTime) / day, b = ((ULONGLONG)n.dwHighDateTime << 32 | n.dwLowDateTime) / day;
	if (a == b) swprintf(o, max, L"Today, %d:%02d", s.wHour, s.wMinute);
	else if (a + 1 == b) swprintf(o, max, L"Yesterday, %d:%02d", s.wHour, s.wMinute);
	else if (long_ || s.wYear != now_.wYear) swprintf(o, max, long_ ? L"%d %ls %d, %d:%02d" : L"%d %ls %d", s.wDay, M[s.wMonth - 1], s.wYear, s.wHour, s.wMinute);
	else swprintf(o, max, L"%d %ls, %d:%02d", s.wDay, M[s.wMonth - 1], s.wHour, s.wMinute);
}
static int file_rows() { return (int)((FOOT - ROW(1) + 20) / 40); }
static void load_page()
{
	const wchar_t *const HEADS[] = {L"Name", L"Last changed"};
	wchar_t b[MAX_PATH], t[80];
	char id[40];
	learn_files(), files_in_order();
	text_of(load_win + 0x4B8, b, 80), ground(L"twilight"), ground_draw(), title(*b ? b : L"Load");
	int all = 0, here_ = 0;
	for (int i = 0; i < nfiles; i++) all += !files[i].dir;
	for (int i = 0; i < nshown_files; i++) here_ += !files[file_order[i]].dir;
	const float fw = NARROW ? 232 : 272, dx = B1 - 220;
	typed("lfind", load_seek, L"Part of a name", box(E1 - fw, 37, fw, 40), !pop && !*focus);
	if (here_ < all) swprintf(t, 80, L"%d of %d", here_, all); else swprintf(t, 80, L"%d", all);
	static wchar_t last_[MAX_PATH]; /* the folder's own name, also of "...\Saves\" */
	lstrcpynW(last_, load_dir, MAX_PATH);
	for (wchar_t *p = last_; *p; p++) if (*p == '/') *p = '\\';
	if (const size_t n = wcslen(last_)) if (last_[n - 1] == '\\') last_[n - 1] = 0;
	const wchar_t *name = wcsrchr(last_, '\\');
	name = name ? name + 1 : last_;
	head(A0, B1, TOP, *name ? cut(name, 420, BOLD) : L"Files", t);
	for (int i = 0; i < 2; i++) {
		const float x = i ? dx : A0, w = width(HEADS[i], BOLD);
		const bool on = load_sort == i + 1 || (!load_sort && i == !load_named);
		sprintf(id, "lsort:%d", i + 1), touch(id, box(x - 8, ROW(0) - 16, w + 32, 32)), T(HEADS[i], x, ROW(0), on ? K->ink : K->dim, on ? BOLD : REG);
		if (on) sign((i ? !load_down : load_down) ? "M0 6L5 0L10 6Z" : "M0 0L5 6L10 0Z", x + w + 8, ROW(0) - 3, K->acc, 0, true);
	}
	const int fit = file_rows();
	const float top = ROW(1) - 20, end = top + fit * 40;
	files_high = fmaxf(0, (nshown_files - fit) * 40.f), scroll_files = fminf(roundf(scroll_files / 40) * 40, files_high);
	const File *on = chosen_file();
	for (int k = (int)(scroll_files / 40), i = 0; k < nshown_files && i < fit; k++, i++) {
		const File &f = files[file_order[k]];
		const float y = ROW(1.f + i);
		const bool is = &f == on;
		const Rect r = box(A0 - 12, y - 18, B1 - A0 + 24, 36);
		if (is) band(r);
		sprintf(id, "file:%d", (int)(&f - files)), touch(id, r), file_name(f, b, MAX_PATH);
		F(b, A0, y, dx - A0 - 20, K->ink, is ? BOLD : REG);
		if (f.dir) T(f.up ? L"One folder up" : L"Folder", dx, y, K->dim); else day_of(f.at, t, 80, false), F(t, dx, y, B1 - dx, is ? K->ink : K->soft, is ? BOLD : REG);
	}
	if (files_high > 0) bar_at(B1 + 8, top, end, scroll_files, nshown_files * 40.f);
	if (!all || !nshown_files) { const float y = ROW(1.f + nshown_files) + (nshown_files ? 20 : 0); T(*load_seek ? L"No name fits." : L"Nothing is here yet.", A0, y, K->dim); if (*load_seek) link("lclear", L"Show all", A0, y + 40); }
	/* the chosen one */
	unsigned char *go = load_button(L"load"), *del = load_button(L"delete");
	const float w = C1 - C0;
	head(C0, C1, TOP, on && on->dir ? L"Folder" : L"Chosen");
	float y = ROW(0);
	if (on) {
		file_name(*on, b, MAX_PATH), y = TB(b, C0, y, w, K->ink, BOLD, 22, 32, 4) + 20;
		if (on->up) TB(L"Leads one folder up.", C0, y, w, K->dim);
		else if (on->dir) TB(L"Open it to see what lies in it.", C0, y, w, K->dim);
		else {
			const float lw = 130;
			if (on->at) day_of(on->at, t, 80, true), T(HEADS[1], C0, y, K->soft), F(t, C0 + lw, y, w - lw, K->ink), y += 34;
			if (on->size) { const double kb = on->size / 1024.0; kb < 1000 ? swprintf(t, 80, L"%.0f KB", ceil(kb)) : swprintf(t, 80, L"%.1f MB", kb / 1024); T(L"Size", C0, y, K->soft), T(t, C0 + lw, y, K->ink), y += 34; }
		}
	} else TB(L"Choose a row. Two clicks open it at once.", C0, y, w, K->dim);
	if (go) text_of(go + 0x2C4, t, 80); else wcscpy(t, L"Load");
	const float mw = fminf(260, w * .6f);
	main_button("load", on && on->dir ? L"Open" : t, box(C1 - mw, FOOT - 64, mw, 64), on && go);
	if (del) text_of(del + 0x2C4, t, 80), button("del", t, box(C1 - mw - 130, FOOT - 64, 114, 64), on && !on->dir && usable(del));
	sheet(A0, B1, end), sheet(C0, C1, y), sheet(C1 - mw - 130, C1, FOOT, FOOT - 50);
}
static void step_file(int d)
{
	const File *f = chosen_file();
	int at = -1;
	files_in_order();
	for (int i = 0; i < nshown_files; i++) if (&files[file_order[i]] == f) at = i;
	if (!nshown_files) return;
	at = at < 0 ? 0 : at + d < 0 ? 0 : at + d >= nshown_files ? nshown_files - 1 : at + d, choose_file(files[file_order[at]]);
	const float y = at * 40.f, see_ = file_rows() * 40.f;
	if (y < scroll_files) scroll_files = y; else if (y + 40 > scroll_files + see_) scroll_files = y + 40 - see_;
}
static void load_act(const char *w, int a)
{
	if (!strcmp(w, "back")) press_load(L"quit");
	else if (!strcmp(w, "file") && a >= 0 && a < nfiles) choose_file(files[a]);
	else if (!strcmp(w, "load")) { if (const File *f = chosen_file()) open_file(*f); }
	else if (!strcmp(w, "del")) { const File *f = chosen_file(); if (f && !f->dir) press_load(L"delete"); } /* the game asks once more */
	else if (!strcmp(w, "lclear")) load_seek[0] = 0;
	else if (!strcmp(w, "lsort")) {
		const int now_ = load_sort ? load_sort : load_named ? 1 : 2;
		if (now_ == a) load_down = load_sort ? !load_down : 1; else load_down = 0;
		load_sort = a, scroll_files = 0;
	}
}
static bool load_twice(const char *id) { if (strncmp(id, "file:", 5)) return false; const int a = atoi(id + 5); if (a >= 0 && a < nfiles && chosen_file() == &files[a]) open_file(files[a]); return true; }
static bool load_key(WPARAM w)
{
	if (w == VK_ESCAPE) { if (*focus) focus[0] = 0; else if (*load_seek) load_seek[0] = 0; else press_load(L"quit"); return true; }
	if (*focus) return false;
	if (w == VK_RETURN) return load_act("load", 0), true;
	if (w == VK_DELETE) return load_act("del", 0), true;
	if (w == VK_UP || w == VK_DOWN) return step_file(w == VK_UP ? -1 : 1), true;
	if (w == VK_PRIOR || w == VK_NEXT) return step_file((w == VK_PRIOR ? -1 : 1) * (file_rows() - 1)), true;
	return w == VK_SPACE || w == VK_LEFT || w == VK_RIGHT;
}
static void load_char(WPARAM w) { if (*focus && w <= 32) return; focus[0] = 0, write_into(load_seek, N_OF(load_seek), w), scroll_files = 0; }
static unsigned load_state()
{
	learn_files();
	unsigned char *l = load_list(), *go = load_button(L"load"), *del = load_button(L"delete");
	return ((load_sig * 31 + (l ? num(l, 0x278) : 0)) * 31 + usable(go) + 2 * usable(del)) * 31 + (unsigned)(ULONG_PTR)pop + pop_sig();
}
