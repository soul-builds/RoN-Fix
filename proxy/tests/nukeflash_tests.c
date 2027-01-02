/* Unit tests for nukeflash.c (no white screen after a nuclear explosion). Included by thunk_test.c after joinfix_tests.c
 * (jf_put). A fake exe image holds the checked bytes of the installed riseofnations.exe at their places. */

static unsigned char *nft_exe;
static unsigned char *nft_at(unsigned va) { return nft_exe + (va - 0x400000u); }

static void nft_call(unsigned va, unsigned to)
{
	*nft_at(va) = 0xE8;
	*(int *)nft_at(va + 1) = (int)(to - va - 5);
}

static void nft_image(void)
{
	jf_put(nft_at(0x92B4C6), "f30f5905");
	*(unsigned char **)nft_at(0x92B4CA) = nft_at(0xB69664);
	*(unsigned *)nft_at(0xB69664) = 0x42000000u;
	jf_put(nft_at(0x92B4F6), "f30f11490cc6410401");
	nft_call(0x92B89E, 0x928990);
	nft_call(0x92B973, 0x928990);
}

static int nft_untouched(void)
{
	return nft_at(0x92B89E)[0] == 0xE8 && nft_at(0x92B973)[0] == 0xE8;
}

static void test_nukeflash(void)
{
	unsigned char *save = exe_base;
	nft_exe = VirtualAlloc(NULL, 0x800000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	check(nft_exe != 0, "nuke flash fix: test image allocated");
	if (!nft_exe)
		return;
	exe_base = nft_exe;

	static const unsigned flip[] = {0x92B4C6, 0x92B4CA, 0xB69667, 0x92B4FA, 0x92B89E, 0x92B89F, 0x92B973, 0x92B977};
	int refused = 1;
	for (unsigned i = 0; i < sizeof flip / sizeof *flip; i++) {
		nft_image();
		nft_at(flip[i])[0] ^= 0x41;
		unsigned char a = *nft_at(0x92B89E), b = *nft_at(0x92B973);
		if (nf_install_at() != 0 || *nft_at(0x92B89E) != a || *nft_at(0x92B973) != b)
			refused = 0;
		nft_at(flip[i])[0] ^= 0x41;
	}
	check(refused, "nuke flash fix: one changed byte in any checked place and nothing is written");

	nft_image();
	check(nft_untouched() && nf_install_at() == 1, "nuke flash fix: the known code is patched");
	const float *f = *(const float **)nft_at(0x92B4CA);
	check(f == &nf_zero && *f == 0.0f, "nuke flash fix: the exposure is multiplied by zero");
	check(*(unsigned *)nft_at(0xB69664) == 0x42000000u, "nuke flash fix: the game's shared constant is left alone");
	check(!memcmp(nft_at(0x92B89E), "\x0F\x1F\x44\x00\x00", 5) && !memcmp(nft_at(0x92B973), "\x0F\x1F\x44\x00\x00", 5),
	      "nuke flash fix: both draws of the white disc are gone");
	check(nf_install_at() == 0, "nuke flash fix: a second time finds other code and writes nothing");

	exe_base = save;
	VirtualFree(nft_exe, 0, MEM_RELEASE);
}
