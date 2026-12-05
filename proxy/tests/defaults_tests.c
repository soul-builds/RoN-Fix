/* Unit tests for cfg_migrate (netproxy.c): IRoN's new defaults reach an installed copy's older ronfix.ini once.
 * Included by thunk_test.c. Works on a scratch ini in %TEMP%. */

static int dt_is(const char *ini, const char *sec, const char *key, const char *want)
{
	char v[32];
	GetPrivateProfileStringA(sec, key, "\x01", v, sizeof v, ini);
	return want ? !lstrcmpA(v, want) : v[0] == 1; /* want 0 = the key is not there */
}

static void test_defaults(void)
{
	char ini[MAX_PATH];
	GetTempPathA(MAX_PATH, ini);
	lstrcatA(ini, "ronfix_defaults_test.ini");
	DeleteFileA(ini);

	/* 1. no ronfix.ini: nothing written, nothing made */
	int a1 = cfg_migrate(ini) == 0 && GetFileAttributesA(ini) == INVALID_FILE_ATTRIBUTES;

	/* 2. an ini as 1.2 shipped it, with two of the player's own values: only the keys still at the old "0" change */
	WritePrivateProfileStringA("ronfix", "Off", "0", ini);
	WritePrivateProfileStringA("netfix", "ShortDelay", "0", ini);
	WritePrivateProfileStringA("steam", "Mirror", "0", ini);
	WritePrivateProfileStringA("steam", "Mixed", "0", ini);
	WritePrivateProfileStringA("gamefix", "Switch", "0", ini);
	WritePrivateProfileStringA("gamefix", "Solo", "0", ini);
	WritePrivateProfileStringA("sound", "XAudio2", "0", ini);
	WritePrivateProfileStringA("display", "UIScale", "2", ini); /* the player's size */
	int n = cfg_migrate(ini);
	int a2 = n == 3 && dt_is(ini, "netfix", "ShortDelay", "1") && dt_is(ini, "steam", "Mixed", "1") &&
	         dt_is(ini, "gamefix", "Solo", "1") && dt_is(ini, "display", "UIScale", "2") && dt_is(ini, "sound", "MixRate", 0) &&
	         dt_is(ini, "steam", "Mirror", "0") && dt_is(ini, "gamefix", "Switch", "0") && dt_is(ini, "sound", "XAudio2", "0") &&
	         dt_is(ini, "ronfix", "Off", "0") && dt_is(ini, "ronfix", "Defaults", "1");

	/* 3. once only: a key the player turns off again afterwards stays off */
	WritePrivateProfileStringA("netfix", "ShortDelay", "0", ini);
	int a3 = cfg_migrate(ini) == 0 && dt_is(ini, "netfix", "ShortDelay", "0");

	/* 4. MixRate and UIScale at 0 (a test build's ini) get 48000 and 1 */
	DeleteFileA(ini);
	WritePrivateProfileStringA("sound", "MixRate", "0", ini);
	WritePrivateProfileStringA("display", "UIScale", "0", ini);
	int a4 = cfg_migrate(ini) == 2 && dt_is(ini, "sound", "MixRate", "48000") && dt_is(ini, "display", "UIScale", "1");
	DeleteFileA(ini);

	check(a1 && a2 && a3 && a4, "defaults: an older ronfix.ini gets the new defaults once where a key is still 0; "
	                            "the player's own values and other keys untouched; no ini: nothing made");
}
