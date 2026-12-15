/* Unit tests for joinfix.c (CrossplayProxy's missing return after a failed Party join). Included by thunk_test.c after
 * ghostroom_tests.c: reuses the log capture and check(). A fake CrossplayProxy image holds the checked bytes at their
 * real offsets (from the installed CrossplayProxy.dll of 2024-06-20). The thunk is entered as CrossplayProxy enters it
 * (ebp = the function's frame, edi = the service object) and its two exits are caught by landings that return here. */

unsigned jf_t_ecx __asm__("jf_t_ecx");
int jf_t_exit __asm__("jf_t_exit");
void *jf_thunk_t __asm__("jf_thunk_t");
/* jf_t_run(ebp, edi): the thunk entered with that frame and service object, ecx = 0x5A5A5A5A */
__attribute__((naked, used)) static void jf_t_run(void *ebp, void *edi)
{
	__asm__ volatile(
		"pushl %ebp\n\t"
		"pushl %edi\n\t"
		"movl 12(%esp), %ebp\n\t"
		"movl 16(%esp), %edi\n\t"
		"movl $0x5A5A5A5A, %ecx\n\t"
		"call *jf_thunk_t\n\t"
		"popl %edi\n\t"
		"popl %ebp\n\t"
		"ret\n");
}
/* 0x10017ee6 (the success block, after the moved lea) and 0x10017fab (the function's end) */
__attribute__((naked, used)) static void jf_t_back(void) { __asm__ volatile("movl %ecx, jf_t_ecx\n\tmovl $1, jf_t_exit\n\tret\n"); }
__attribute__((naked, used)) static void jf_t_ret(void) { __asm__ volatile("movl %ecx, jf_t_ecx\n\tmovl $2, jf_t_exit\n\tret\n"); }

static void jf_put(unsigned char *p, const char *hex)
{
	for (; hex[0] && hex[1]; hex += 2, p++) {
		int hi = hex[0] <= '9' ? hex[0] - '0' : (hex[0] | 32) - 'a' + 10;
		int lo = hex[1] <= '9' ? hex[1] - '0' : (hex[1] | 32) - 'a' + 10;
		*p = (unsigned char)(hi << 4 | lo);
	}
}
/* the bytes of the installed CrossplayProxy.dll around the patch (llvm-objdump of CP 0x10017d30-0x10017fc8) */
static void jf_t_image(unsigned char *img)
{
	volatile unsigned char *v = img; /* volatile: a plain loop becomes memset, and there is no CRT */
	for (int i = 0x17d00; i < 0x18000; i++) v[i] = 0xCC;
	jf_put(img + 0x17d5f, "807d08008b45108b750c8945908b45148945e80f8568010000");
	jf_put(img + 0x17ea4, "83f90872378b9560ffffff8d0c4d020000008bc281f9001000007216");
	jf_put(img + 0x17ed6, "5152e8e9e5060083c4088d8f68030000e865c1feff0f57c0");
	jf_put(img + 0x17fab, "8b4df464890d00000000595f5e8b4df033cde8c6e406008be55dc21000");
}

static void test_joinfix(void)
{
	unsigned char *img = VirtualAlloc(0, 0x20000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	unsigned char *site = img + 0x17ee0;
	static unsigned char frame[64], svc[0x400];
	check(img != 0, "failed-join fix: test image allocated");
	if (!img) return;

	/* 1. the known code: "jmp jf_thunk; nop" over the 6-byte lea, the call after it untouched */
	jf_enabled = 1;
	jf_t_image(img);
	int r1 = jf_install_at(img);
	check(r1 == 1 && site[0] == 0xE9 && site + 5 + *(int *)(site + 1) == (unsigned char *)(void *)jf_thunk && site[5] == 0x90 &&
	          bytes_are(site + 6, "e865c1feff0f57c0") && jf_back == img + 0x17ee6 && jf_ret == img + 0x17fab,
	      "failed-join fix: the success block's first instruction (CP 0x10017ee0, 6 bytes) becomes jmp to the thunk + nop; "
	      "back at 0x10017ee6, the function's end at 0x10017fab");
	volatile unsigned char once[16];
	for (int i = 0; i < 16; i++) once[i] = site[i];
	int r2 = jf_install_at(img), same = 1;
	for (int i = 0; i < 16; i++) same &= site[i] == once[i];
	check(r2 == 2 && same, "failed-join fix: a second install finds it already there and writes nothing");

	/* 2. any other code in the checked places: nothing written */
	static const unsigned flip[] = {0x17d5f, 0x17d74, 0x17ea7, 0x17ed9, 0x17ee0, 0x17ee8, 0x17fb5, 0x17fc4};
	int refused = 1;
	for (unsigned k = 0; k < sizeof flip / sizeof flip[0]; k++) {
		jf_t_image(img);
		img[flip[k]] ^= 0x01;
		int r = jf_install_at(img);
		refused &= r == 0 && (flip[k] == 0x17ee0 ? site[0] == 0x8c : site[0] == 0x8d) && site[1] == 0x8f;
	}
	check(refused, "failed-join fix: one unexpected byte in the jump in, the failure branch's end, the site or the function's end -> "
	               "nothing written");
	jf_t_image(img);
	site[0] = 0xE9, *(int *)(site + 1) = 0x1234, site[5] = 0x90; /* someone else's jump at the site */
	int r_other = jf_install_at(img);
	check(r_other == 0 && *(int *)(site + 1) == 0x1234, "failed-join fix: another jump already at the site -> left alone");
	jf_t_image(img);
	jf_enabled = 0;
	int r3 = jf_install_at(img);
	jf_enabled = 1;
	check(r3 == -3 && site[0] == 0x8d, "failed-join fix: JoinFix=0 -> nothing written");

	/* 3. the thunk, as CrossplayProxy enters it at 0x10017ee0 */
	jf_back = (void *)jf_t_back, jf_ret = (void *)jf_t_ret, jf_thunk_t = (void *)jf_thunk;
	LONG before = jf_fails;
	frame[16 + 8] = 1; /* ebp = frame + 16: [ebp+8] = ok */
	jf_t_exit = 0, jf_t_ecx = 0;
	jf_t_run(frame + 16, svc);
	int ok_path = jf_t_exit == 1 && jf_t_ecx == (unsigned)(UINT_PTR)(svc + 0x368) && jf_fails == before;
	*(unsigned *)(frame + 16 + 8) = 0;
	jf_t_exit = 0, jf_t_ecx = 0;
	jf_t_run(frame + 16, svc);
	int fail_path = jf_t_exit == 2 && jf_t_ecx == 0x5A5A5A5Au && jf_fails == before + 1;
	*(unsigned *)(frame + 16 + 8) = 0x100; /* a bool: only the low byte counts, as in CrossplayProxy's own test at 0x10017d5f */
	jf_t_run(frame + 16, svc);
	int low_byte = jf_t_exit == 2 && jf_fails == before + 2;
	check(ok_path, "failed-join fix: joined (ok) -> the moved lea (ecx = service + 0x368), then on into the success block");
	check(fail_path && low_byte, "failed-join fix: failed (not ok) -> straight to the function's end, the success block skipped, counted");

	/* 4. one line per stopped fall-through, from the lobby tick */
	cap_clear();
	jf_logged = jf_fails - 1;
	jf_tick();
	jf_tick();
	char want[40];
	wsprintfA(want, "(failed-join fix, %ld this game run)", (long)jf_fails);
	check(count_of("LOBBY join failed: the room's network could not be joined") == 1 && count_of(want) == 1,
	      "failed-join fix: one LOBBY line per failed join, with the count");

	/* 5. start-up lines: no CrossplayProxy.dll in the test process; the switch off */
	cap_clear();
	jf_install();
	jf_enabled = 0;
	jf_install();
	jf_enabled = 1;
	check(count_of("failed-join fix NOT possible: CrossplayProxy.dll not loaded") == 1 && count_of("failed-join fix off ([lobby] JoinFix=0)") == 1,
	      "failed-join fix: start-up says why it is not on");

	jf_back = jf_ret = 0;
	VirtualFree(img, 0, MEM_RELEASE);
}
