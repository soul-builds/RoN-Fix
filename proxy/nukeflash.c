/* ------------------------------------------------------------------ no white screen after a nuclear explosion
 * Included by netproxy.c after gfxfix.c. The user, 2026-12-26: the screen going white after a nuke makes it hard to play.
 *
 * Nuke::draw (0x92B370), once per drawn frame and per explosion, does two things that whiten the picture:
 *   - it raises the whole screen's exposure (the tone mapper's mExposureAdjustment) by up to 32, wherever the player is
 *     looking: the multiplier is the constant 32.0 at 0x92B4C6 (mulss xmm0, [0xB69664]);
 *   - NukeOut::draw_impact_flash (0x928990) draws a white disc of up to about 900 pixels radius over ground zero.
 * IRoN points that one instruction at a zero of its own (the constant itself is shared with other code) and takes the
 * two calls of the disc out (0x92B89E, 0x92B973; the callee takes its values in registers, nothing to clean up).
 * The mushroom cloud, the rings, the shaking camera and the short grey tint stay.
 *
 * Drawing on this PC only, nothing in the simulation: safe in any lobby. Applied at start-up only if every piece of
 * code is as expected. [display] NoNukeFlash=1 (0 = the game's own flash). */

#define NF_MUL 0x92B4C6u   /* mulss xmm0, dword ptr [32.0]; its address is at +4 */
#define NF_K32 0xB69664u   /* the 32.0 */
#define NF_STORE 0x92B4F6u /* movss [tone mapper + 0x0C], xmm1: where the product goes */
#define NF_FLASH 0x928990u /* NukeOut::draw_impact_flash */

static int nf_enabled = 1;
static const float nf_zero = 0.0f;
static const unsigned nf_calls[2] = {0x92B89E, 0x92B973};

static unsigned char *nf_at(unsigned va) { return exe_base + (va - 0x400000u); }

/* 1 = done, 0 = other code (nothing changed), -1 = could not write (everything put back) */
static int nf_install_at(void)
{
	static const unsigned char nops[5] = {0x0F, 0x1F, 0x44, 0x00, 0x00}; /* one 5-byte nop */
	unsigned char *m = nf_at(NF_MUL), was[2][5];
	if (!bytes_are(m, "f30f5905") || *(unsigned char **)(m + 4) != nf_at(NF_K32) || *(unsigned *)nf_at(NF_K32) != 0x42000000u ||
	    !bytes_are(nf_at(NF_STORE), "f30f11490cc6410401"))
		return 0;
	for (int i = 0; i < 2; i++) {
		unsigned char *c = nf_at(nf_calls[i]);
		if (c[0] != 0xE8 || c + 5 + *(int *)(c + 1) != nf_at(NF_FLASH))
			return 0;
		for (int k = 0; k < 5; k++)
			was[i][k] = c[k];
	}
	const float *zero = &nf_zero;
	int n = 0;
	while (n < 2 && write_code(nf_at(nf_calls[n]), nops, 5))
		n++;
	if (n == 2 && write_code(m + 4, (const unsigned char *)&zero, 4))
		return 1;
	while (n--)
		write_code(nf_at(nf_calls[n]), was[n], 5);
	return -1;
}

static void nf_install(void)
{
	if (!nf_enabled) {
		logline("nuke flash fix off ([display] NoNukeFlash=0): the game's own white flash");
		return;
	}
	int r = nf_install_at();
	if (r == 1)
		logline("nuke flash fix on: an explosion no longer whitens the screen ([display] NoNukeFlash=1)");
	else
		logline("nuke flash fix NOT possible: %s", r ? "the code could not be written" : "unexpected code in the game");
}
