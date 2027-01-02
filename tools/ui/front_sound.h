/* front_sound.h: the sounds of the new interface (the user, 2026-12-25: "Let's modernize those as well and use more contemporary audio for the various options buttons etc."). Two parts:
 * 1. The game's interface sounds get our files (tools/ui/sounds/make.py; 31 of them, in <game>\ronfix\ui-sounds with index.txt: "<name under sounds\><TAB><size of the game's own file>"). The game reads
 *    a sound's file at its first use (SoundRef::cache) and again after its state was set to 1 (that is all SoundRef::close does), so a file name exchanged in its table of sounds is enough, at any time
 *    and back again: with the game's own menus its own sounds are back. Volume, mixing and the player's settings stay the game's. A sound whose file on the disk has another size (a sound mod, another
 *    version) keeps its own.
 * 2. Every click on our pages is heard once. Most of them call a function of the game's that plays its sound itself; the rest (our own tabs, lists, looks) get one of the game's categories from here.
 *    To know which, SoundGlobal::play is counted (its first six bytes lead through on_play). */
enum { SND_TAB = 0xAD, SND_CHECK = 0xAE, SND_LIST = 0xB0, SND_BUTTON = 0x81 };
struct Swap { unsigned char *ref; wchar_t theirs[90], ours[110]; };
static Swap swaps[48];
static int nswaps = -1, plays, played[64]; /* how often the game played something, and the last of them (for the tests) */
static bool sounds_are; /* what the table holds now; own_sounds = the player's choice */
#ifdef FRONT_OFFLINE
static void sound(int) {}
static void sounds_now() {}
#else
static void *play_on;
static int __fastcall on_play(void *self, void *, int cat) { played[plays++ & 63] = cat; return ((int(__thiscall *)(void *, int))play_on)(self, cat); }
static void count_plays()
{
	static const unsigned char IS[] = {0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08};
	unsigned char *f = va(0x97F770), *t;
	DWORD was;
	if (play_on || memcmp(f, IS, 6) || !(t = (unsigned char *)VirtualAlloc(0, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE))) return;
	memcpy(t, f, 6), t[6] = 0xE9, *(int *)(t + 7) = (int)((f + 6) - (t + 11));
	if (!VirtualProtect(f, 6, PAGE_EXECUTE_READWRITE, &was)) return;
	play_on = t, f[0] = 0xE9, *(int *)(f + 1) = (int)((unsigned char *)on_play - (f + 5)), f[5] = 0x90;
	VirtualProtect(f, 6, was, &was), FlushInstructionCache(GetCurrentProcess(), f, 6);
}
static void sound(int cat) { if (play_on) ((int(__thiscall *)(void *, int))va(0x97F770))(0, cat); }
static long long size_of(const wchar_t *p) { WIN32_FILE_ATTRIBUTE_DATA d; return GetFileAttributesExW(p, GetFileExInfoStandard, &d) ? ((long long)d.nFileSizeHigh << 32) | d.nFileSizeLow : -1; }
static void find_sounds()
{
	wchar_t home[MAX_PATH], p[MAX_PATH + 130], name[80];
	char line[200], a[80];
	const int n = num(va(0xECAFF0), 4);
	unsigned char *refs = ptr(va(0xECAFF0), 0x10);
	long size;
	if (n <= 0 || n > 5000 || !refs) return; /* the game has not read its table yet */
	nswaps = 0, GetModuleFileNameW(0, home, MAX_PATH), wcsrchr(home, '\\')[1] = 0, swprintf(p, MAX_PATH + 130, L"%lsronfix\\ui-sounds\\index.txt", home);
	FILE *f = _wfopen(p, L"r");
	if (!f) return;
	while (fgets(line, sizeof line, f) && nswaps < N_OF(swaps)) {
		if (sscanf(line, "%79[^\t]\t%ld", a, &size) != 2) continue;
		MultiByteToWideChar(CP_UTF8, 0, a, -1, name, 80), swprintf(p, MAX_PATH + 130, L"%lssounds\\%ls", home, name);
		if (size_of(p) != size) continue;
		swprintf(p, MAX_PATH + 130, L"%lsronfix\\ui-sounds\\%ls", home, name);
		if (size_of(p) <= 44) continue;
		for (int i = 0; i < n && nswaps < N_OF(swaps); i++) { /* some files stand in the table more than once */
			Swap &s = swaps[nswaps];
			text_of(refs + 0x38 * i + 0x14, s.theirs, 90);
			const wchar_t *t = s.theirs + (wcsncmp(s.theirs, L".\\", 2) ? 0 : 2);
			if (_wcsnicmp(t, L"sounds\\", 7) || _wcsicmp(t + 7, name)) continue;
			s.ref = refs + 0x38 * i, swprintf(s.ours, 110, L".\\ronfix\\ui-sounds\\%ls", name), nswaps++;
		}
	}
	fclose(f), say("front: %d of the game's sounds have a new one", nswaps);
}
static void sounds_now() /* every picture: cheap while nothing changes */
{
	const bool want = active && !classic && !dead && own_sounds;
	if (want == sounds_are) return;
	if (nswaps < 0) find_sounds();
	if (nswaps < 0) return; /* later */
	sounds_are = want, count_plays();
	for (int i = 0; i < nswaps; i++) ((void *(__thiscall *)(void *, const wchar_t *))va(0xA1DB60))(swaps[i].ref + 0x14, want ? swaps[i].ours : swaps[i].theirs), *(int *)(swaps[i].ref + 0x28) = 1;
}
#endif
static void own_sound(const char *id) /* after a click that the game played nothing for */
{
	char w[20] = "";
	sscanf(id, "%19[^:]", w);
	const auto is = [&](const char *all) { char q[24]; sprintf(q, " %s ", w); return strstr(all, q) != 0; };
	if (!*w || is(" nothing hint chat say find ofind lfind title keys people field ")) return;
	sound(is(" tab kind opt open chatin pool ") ? SND_TAB : is(" tick want flip flipo fil ranked sounds slide every none ") ? SND_CHECK : is(" list olist menu man pick oset set54 who free region mine sort prof nick hk room folk maps file lsort ") ? SND_LIST : SND_BUTTON);
}
