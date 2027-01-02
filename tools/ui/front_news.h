/* "Coming next" on the main menu (included by front_home.h): at most three quiet lines about what is being built. What they say is not in the program but in news.txt beside the pictures,
 * one line each:   release|title|one line|two or three sentences for the card on hover        (# = a remark)
 *   release 0          planned: no number stands in the file before the thing is finished
 *   above this one's   coming, too
 *   this one's         "New in this version"
 *   below this one's   not shown any more
 * This IRoN's own number is the first word of ronfix\version.txt. Without the file, or without a line that counts, there is no section and no gap.
 * The user approves every line before a player sees it: as long as the word DRAFT stands in the file's first line, buildfront.py leaves the lines out. */
struct News { bool here; wchar_t title[25], line[92] /* two lines on the narrowest screen */, more[300]; };
static News news[3];
static int nnews = -1; /* -1 = not read yet */
static int read_text(const wchar_t *file, wchar_t *o, int max) /* UTF-8, never more than fits */
{
	char b[4096];
	DWORD n = 0;
	HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
	if (f != INVALID_HANDLE_VALUE) ReadFile(f, b, sizeof b - 1, &n, 0) || (n = 0), CloseHandle(f);
	b[n] = 0;
	const int skip = !strncmp(b, "\xEF\xBB\xBF", 3) ? 3 : 0;
	if (!MultiByteToWideChar(CP_UTF8, 0, b + skip, -1, o, max)) o[0] = 0;
	return (int)wcslen(o);
}
static bool part_of(wchar_t *&p, wchar_t *o, int max) /* up to the next bar or the line's end; false = too long or empty */
{
	int n = 0;
	bool fits = true;
	while (*p && *p != '|' && *p != '\n') { if (*p >= 32) { if (n < max - 1) o[n++] = *p; else fits = false; } p++; }
	if (*p == '|') p++;
	return o[n] = 0, fits && n;
}
static void news_read()
{
	static wchar_t b[4096];
	wchar_t f[MAX_PATH + 20], num_[16];
	nnews = 0;
	wcscpy(f, ini);
	wchar_t *cut = wcsrchr(f, '\\');
	wcscpy(cut ? cut + 1 : f, L"ronfix\\version.txt");
	int mine = read_text(f, b, N_OF(b)) ? _wtoi(b) : 0;
	swprintf(f, MAX_PATH + 20, L"%lsnews.txt", folder);
#ifdef FRONT_OFFLINE
	if (const char *e = getenv("FRONT_RELEASE")) mine = atoi(e);
	if (const wchar_t *e = _wgetenv(L"FRONT_NEWS")) wcscpy(f, e);
#endif
	read_text(f, b, N_OF(b));
	for (wchar_t *p = b; *p && nnews < N_OF(news); ) {
		News &w = news[nnews];
		if (*p >= '0' && *p <= '9' && part_of(p, num_, N_OF(num_)) && part_of(p, w.title, N_OF(w.title)) && part_of(p, w.line, N_OF(w.line)) && part_of(p, w.more, N_OF(w.more))) {
			const int from = _wtoi(num_);
			w.here = from && from == mine;
			if (!from || from >= mine) nnews++;
		}
		while (*p && *p != '\n') p++;
		if (*p) p++;
	}
}
static void news_section() /* in the two columns of the menu: the thing on the left, what it is on the right */
{
	if (nnews < 0) news_read();
	if (!nnews) return;
	bool coming = false;
	for (int i = 0; i < nnews; i++) coming |= !news[i].here;
	const float x = left_(), x2 = x + (NARROW ? 176 : 198), w = sub_x() + sub_w() - x - 44;
	T(coming ? L"Coming next" : L"New", x, NEWS_, K->acc, CAP, 18), rule_off(x, NEWS_ + 13, w);
	for (int i = 0; i < nnews; i++) {
		const News &n = news[i];
		const float y = NEWS_ + 37 + i * 34;
		wchar_t t[160];
		char id[20];
		swprintf(t, 160, n.here ? L"New in this version. %ls" : L"%ls", n.line), sprintf(id, "hint:news%d", i);
		if (over(id)) fill(box(x - 12, y - 17, w + 24, 34), K->hov, 4);
		F(n.title, x, y, x2 - x - 16, K->ink, BOLD), F(t, x2, y, x + w - x2, n.here ? K->acc : K->soft), area(id, box(x - 12, y - 17, w + 24, 34));
	}
}
