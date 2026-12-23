/* Unit tests for replayseek.c (seeking in a recorded game). Included by thunk_test.c after gameswitch_tests.c (gr_file
 * writes recordings) and lobbyrow_tests.c (the fake game strings). A fake exe image with the fields the seek reads, and
 * fakes of the game's functions that count and note what they were called with. */

static unsigned char *rt_exe, rt_rec[0xC00], rt_tc_stat[0x200], rt_cam[0x400], rt_con[0x300], rt_misc[0x300], rt_sys[0x500];
static unsigned char *rt_at(unsigned va) { return rt_exe + (va - 0x400000u); }
static int rt_frames, rt_stalls, rt_over_at, rt_cks, rt_bad, rt_pauses, rt_speed_ms, rt_zoomed, rt_lookx, rt_looky, rt_dirtied, rt_toggles, rt_steps;
static void rt_key(int vk, int down) { rt_at(0xE333C0)[vk] = (unsigned char)(down ? 0x81 : 0x01); } /* the game's table: bit 7 = down, bit 0 = toggled */
static int __cdecl rt_ck(void) { rt_cks++; return 77; }
/* the turn's work: the checksum before the packages, as in a playback, then the pacing gate */
static int __cdecl rt_dispatch(void)
{
	rs_checksum(), rs_checksum();
	if (rt_at(0xE863E0)[0] & 1 || *(int *)rt_at(0xE86420) > 0)
		return 0; /* paused, or the last frame was too short ago */
	if (rt_stalls > 0) {
		rt_stalls--;
		return 0;
	}
	*(int *)rt_at(0xE86420) = 1000;
	return 1;
}
static void THISCALL rt_frame(void *rec)
{
	if (rec != (void *)rt_rec || !rs_busy || *(int *)(rt_tc_stat + 0x12C) != *(int *)(rt_rec + 0x550) + 1)
		rt_bad++;
	(*(int *)(rt_rec + 0x550))++, rt_frames++;
	if (rt_over_at && *(int *)(rt_rec + 0x550) >= rt_over_at)
		rt_rec[0x820] &= 0xEB; /* the end of the file: the game leaves the playback */
}
static void THISCALL rt_toggle(void *bits, int bit)
{
	rt_toggles++;
	((unsigned char *)bits)[0xC + bit / 8] ^= (unsigned char)(1 << (bit & 7));
}
static void THISCALL rt_pause(void *tc) { rt_pauses++, ((unsigned char *)tc)[0x10] ^= 1; }
static void THISCALL rt_speed(void *tc, int ms) { (void)tc, rt_speed_ms = ms; }
static void __attribute__((fastcall)) rt_zoom(int i) { rt_zoomed = i; }
static void THISCALL rt_look(void *cam, int x, int y) { (void)cam, rt_lookx = x, rt_looky = y; }
static void THISCALL rt_dirty(void *cam) { (void)cam, rt_dirtied++; }
static int THISCALL rt_step(void *rec) { rt_steps++; return *(int *)((unsigned char *)rec + 0x558); }
static void *THISCALL rt_assign(void *dst, const void *src) { return lw_assign(dst, (void *)src); }

/* a playback of `file` at frame f */
static void rt_play(const WCHAR *file, int f)
{
	lw_set(rt_at(0xE8F7D4), file);
	rt_rec[0x820] = 0x14, *(int *)(rt_rec + 0x558) = 1, *(int *)(rt_rec + 0x550) = f, *(int *)(rt_rec + 0x9EC) = -1;
}
static int rt_now(void) { return *(int *)(rt_rec + 0x550); }
/* the steps of the game's loop until the seek is over; the number of them */
static int rt_run(int most)
{
	int n = 0;
	while (n < most && rs_target >= 0 && !rs_back)
		rs_step(rt_rec), n++;
	return n;
}
/* the state machine's "play a recording": the session runs until +0x558 is 0, then the game clears up */
static int rt_loads, rt_leave, rt_seen_18, rt_next = 0xD;
static const WCHAR *rt_file;
static void THISCALL rt_load(void *rec)
{
	WCHAR t[MAX_PATH];
	(void)rec;
	rt_loads++;
	if (rt_loads > 1) { /* our reload: the game opens what +0x18 names, notes it in +0x2C and clears +0x18 */
		if (!lr_read(rt_at(0xE8F7C0), t, MAX_PATH) || !rs_same(t, rt_file) || *(int *)(rt_rec + 0x9EC) != rt_next)
			rt_bad++;
		lw_set(rt_at(0xE8F7C0), L"");
	}
	rt_play(rt_file, 0);
	lw_set(rt_at(0xE8F7C0), L"C:\\x\\Playback - new.rcx"); /* what the session writes */
	rt_tc_stat[0] = 0;
	*(int *)rt_at(0xE86404) = 2, rt_at(0xE863E0)[0] = 0;
	*(int *)(rt_con + 0x298) = 0, *(int *)(rt_con + 0x2A0) = 0;
	(*(int *)(rt_rec + 0x550))++;
	if (rt_loads == 1)
		*(int *)(rt_rec + 0x550) = 900, rs_step(rt_rec), rs_go(rt_rec, 300); /* the player goes back to 0:20 */
	else
		rs_step(rt_rec);
	for (int i = 0; i < 1000 && *(int *)(rt_rec + 0x558) && (rs_target >= 0 || !rt_leave); i++) {
		rs_step(rt_rec);
		if (rs_target < 0)
			break;
	}
	if (rt_loads == 1) { /* the end of a session: +0x18 still names the new recording, and must not be ours */
		lr_read(rt_at(0xE8F7C0), t, MAX_PATH);
		rt_seen_18 = rs_same(t, L"C:\\x\\Playback - new.rcx");
	}
	lw_set(rt_at(0xE8F7C0), L""), lw_set(rt_at(0xE8F7D4), L"");
	rt_rec[0x820] = 0, *(int *)(rt_rec + 0x558) = 0, *(int *)(rt_rec + 0x9EC) = -1;
}
/* the panel */
static unsigned char rt_win[0x200], rt_frame_obj[8];
static void *rt_fvt[0xD0 / 4];
static short rt_wh[2] = { RS_W, RS_H };
static int rt_boxes, rt_texts, rt_clicks, rt_downs, rt_drags, rt_drawn, rt_fill;
static char rt_said[64];
static void THISCALL rt_rect(void *o, short *r) { (void)o, r[0] = 0, r[1] = rt_wh[0], r[2] = 0, r[3] = rt_wh[1]; }
static void THISCALL rt_render(void *w) { (void)w, rt_drawn++; }
static void THISCALL rt_click(void *w, void *n) { (void)w, (void)n, rt_clicks++; }
static int THISCALL rt_drag(void *w, int x, int y) { (void)w, (void)x, (void)y, rt_drags++; return 2; }
static void THISCALL rt_mdown(void *w, int a, int x, int y, int o) { (void)w, (void)a, (void)x, (void)y, (void)o, rt_downs++; }
static void __stdcall rt_quad(void *t, const short *r, DWORD c, int l)
{
	if (t || l != 5 || r[1] <= r[0] || r[3] <= r[2] || r[0] < 0 || r[1] > RS_W || r[3] > RS_H)
		rt_bad++;
	if (c == 0xFF50B0D8)
		rt_fill = r[1] - r[0];
	rt_boxes++;
}
static int THISCALL rt_text(void *font, const void *text, const short *r, unsigned len)
{
	WCHAR t[64];
	if (font != (void *)(rt_win + 0x154) || r[1] > RS_W || r[0] <= RS_X1 || !lr_read(text, t, 64) || (unsigned)lr_wlen(t) != len)
		rt_bad++;
	WideCharToMultiByte(CP_ACP, 0, t, -1, rt_said, sizeof rt_said, NULL, NULL);
	rt_texts++;
	return 0;
}

static __attribute__((noinline)) void test_replayseek(void)
{
	unsigned char *save_base = exe_base;
	static WCHAR file[MAX_PATH], file2[MAX_PATH], bad[MAX_PATH];
	WCHAR tmp[MAX_PATH];
	GetTempPathW(MAX_PATH, tmp);
	lstrcpyW(file, tmp), lstrcatW(file, L"ronfix seek a.rcx");
	lstrcpyW(file2, tmp), lstrcatW(file2, L"ronfix seek b.rcx");
	lstrcpyW(bad, tmp), lstrcatW(bad, L"ronfix seek c.rcx");
	rt_file = file;
	rt_exe = VirtualAlloc(NULL, 0xB00000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	if (!rt_exe) {
		check(0, "seek: no memory for the test");
		return;
	}
	exe_base = rt_exe;
	lr_assign_orig = (void *)lw_assign, ls_ctor = lw_ctor, ls_free = lw_free, ls_thread = GetCurrentThreadId();
	*(void **)rt_at(0xC061EC) = rt_rec, *(void **)rt_at(0xEBF7FC) = rt_tc_stat, *(void **)rt_at(0xC06200) = rt_cam;
	*(void **)rt_at(0xC06210) = rt_con, *(void **)rt_at(0xC0620C) = rt_misc, *(void **)rt_at(0xE335A0) = rt_sys;
	rs_dispatch = rt_dispatch, rs_frame = rt_frame, rs_toggle = rt_toggle, rs_pause = rt_pause, rs_speed = rt_speed, rs_zoom = rt_zoom;
	rs_look = rt_look, rs_dirty = rt_dirty, rs_assign = rt_assign, rs_step_orig = (void *)rt_step, rs_load_orig = (void *)rt_load;
	rs_ck_orig = (void *)rt_ck, rs_keys_on = 1;
	static const int ms[5] = { 200, 125, 67, 50, 1 };
	for (int i = 0; i < 5; i++)
		((int *)rt_at(0xAFC4A4))[i] = ms[i];
	*(int *)rt_at(0xE86404) = 2;

	/* 1. how long a recording is */
	gr_file(file, 2, 6, 200, 0, 1); /* packages at 1, 7, 13 ... 1195 */
	gr_file(file2, 3, 8, 100, 0, 0); /* never finished: not packed */
	gr_file(bad, 2, 6, 200, 0, 2);
	DWORD n = 0;
	unsigned char *d = gs_rec_read(file, &n);
	int e1 = d ? rs_chain_end(d, n) : -1, cut = 0;
	if (d) {
		cut = rs_chain_end(d, n - 7); /* the last package cut off: a game that never finished it */
		d[n - 5]++;                   /* its bytes changed: still the same chain */
		e1 = e1 == 1195 && rs_chain_end(d, n) == 1195;
		int k = 0;
		for (DWORD i = 0x400; i + 18 < n; i += 18 + *(unsigned short *)(d + i + 16))
			if (++k == 5) {
				*(unsigned short *)(d + i + 16) = 9000; /* a hole after 4 packages: no chain from the start */
				break;
			}
		HeapFree(GetProcessHeap(), 0, d);
	}
	d = gs_rec_read(file2, &n);
	int e2 = d ? rs_chain_end(d, n) : -1;
	if (d)
		HeapFree(GetProcessHeap(), 0, d);
	static unsigned char none[0x800];
	check(e1 == 1 && cut == 1195 && e2 == 793 && !rs_chain_end(none, sizeof none) && !rs_chain_end(none, 10),
	      "seek: a recording's last frame, packed, unfinished or cut off; none where there is no chain");

	/* 2. times and places */
	char a[48];
	rs_end = 10000;
	int p1 = rs_x_to_frame(RS_X0 - 50) == 1 && rs_x_to_frame(RS_X1 + 50) == 10000 - RS_TAIL && rs_frame_to_x(0) == RS_X0 && rs_frame_to_x(10000) == RS_X1 &&
	         rs_frame_to_x(99999) == RS_X1;
	for (int x = RS_X0; x <= RS_X1; x++)
		if (rs_frame_to_x(rs_x_to_frame(x)) - x > 1 || rs_frame_to_x(rs_x_to_frame(x)) - x < -1)
			p1 = 0;
	int p2 = rs_clamp(-5) == 1 && rs_clamp(5000) == 5000 && rs_clamp(9999) == 10000 - RS_TAIL;
	rs_end = 20;
	p2 = p2 && rs_clamp(500) == 20;
	rs_end = 0;
	p2 = p2 && rs_clamp(500) == 500 && rs_frame_to_x(400) == RS_X0;
	rs_target = rs_preview = -1;
	rs_label(a, 754 * 15);
	int p3 = !lstrcmpA(a, "12:34");
	rs_end = 2072 * 15;
	rs_label(a, 754 * 15 + 14);
	p3 = p3 && !lstrcmpA(a, "12:34 / 34:32");
	rs_target = 1200 * 15, rs_label(a, 0);
	p3 = p3 && !lstrcmpA(a, "> 20:00 / 34:32");
	rs_preview = 65 * 15, rs_label(a, 0);
	p3 = p3 && !lstrcmpA(a, "> 1:05 / 34:32");
	rs_target = rs_preview = -1;
	check(p1 && p2 && p3, "seek: frames, places on the bar and the times shown; never past the end, never before the first frame");

	/* 3. the keys: Ctrl with an arrow, once per press */
	int k1 = rs_key_steps(0, 0, 0, 1) == 0, k2 = rs_key_steps(1, 0, 0, 1) == 0 /* held since before */, k3 = rs_key_steps(1, 0, 0, 0) == 0,
	    k4 = rs_key_steps(1, 0, 0, 1) == 1, k5 = rs_key_steps(1, 0, 0, 1) == 0, k6 = rs_key_steps(1, 1, 1, 0) == -5, k7 = rs_key_steps(0, 0, 0, 0) == 0;
	check(k1 && k2 && k3 && k4 && k5 && k6 && k7, "seek: Ctrl+arrow is one step, with Shift five, once per press; an arrow alone is the game's");

	/* 4. forward: every frame, the gate opened each time, no checksum in between, the game's own step after */
	rs_known[0] = rs_path[0] = 0, rs_open = 0, rs_end = 0, rs_in = 1;
	rt_play(file, 100);
	rs_step(rt_rec);
	int f0 = rs_end == 1195 && rs_target < 0 && rt_now() == 100 && !rt_frames;
	rs_go(rt_rec, 700);
	rt_stalls = 2;
	int steps0 = rt_steps, runs = rt_run(200);
	check(f0 && rt_now() == 700 && rt_frames == 600 && !rt_cks && !rs_busy && !rt_bad && rt_steps - steps0 == runs && rs_target < 0 && rs_checksum() == 77,
	      "seek forward: exactly the frames up to the target, with the game's step in between; the checksum is left out in them only");
	/* while paused: goes on for the seek, paused again at once */
	rt_at(0xE863E0)[0] = 1;
	rs_go(rt_rec, 900);
	runs = rt_run(200);
	int paused = rt_at(0xE863E0)[0] == 1 && rt_now() == 900 && !rt_pauses;
	rt_at(0xE863E0)[0] = 0;
	/* past the end: stops short of it. A target where we are: nothing */
	rs_go(rt_rec, 99999), rt_run(200);
	int stop = rt_now() == 1195 - RS_TAIL;
	rs_go(rt_rec, rt_now() - 5);
	stop = stop && rs_target < 0;
	/* the game makes no frames any more: given up, not hung */
	rt_play(file, 200), rt_stalls = 1000000;
	rs_go(rt_rec, 400);
	int hung = rt_run(50) <= 2 && rs_target < 0 && rt_now() == 200;
	rt_stalls = 0;
	/* the recording ends under way */
	rs_go(rt_rec, 400), rt_over_at = 300, rt_run(50), rt_over_at = 0;
	int over = rt_now() == 300 && rs_target < 0;
	check(paused && stop && hung && over && !rt_bad, "seek forward: paused stays paused, stops before the end, gives up when the game stops or the recording is over");
	/* not in a live match, nor before the first frame */
	rs_forget();
	rt_play(file, 0), rs_target = 400;
	rs_step(rt_rec);
	int live = rt_now() == 0;
	rt_play(file, 200), rt_rec[0x820] = 4; /* the same record in a match */
	rs_target = 400, rt_frames = 0;
	rs_step(rt_rec), rs_step(rt_rec);
	check(live && !rt_frames && rt_now() == 200, "seek: nothing happens in a match, or before a playback's first frame");
	rs_forget();

	/* 5. back: the session ends, the same recording is loaded again, and the view comes back */
	rs_in = 0, rs_open = 0;
	*(float *)(rt_cam + 0x304) = 5000, *(float *)(rt_cam + 0x308) = 7000, *(int *)(rt_cam + 0x294) = 4;
	rt_loads = 0, rt_leave = 1, rt_bad = 0, rt_pauses = 0;
	rt_rec[0x820] = 0, *(int *)(rt_rec + 0x9EC) = -1;
	rs_load(rt_rec);
	WCHAR t[MAX_PATH];
	int b1 = rt_loads == 1 && rt_seen_18 && *(int *)(rt_rec + 0x9EC) == 0xD && lr_read(rt_at(0xE8F7C0), t, MAX_PATH) && rs_same(t, file) && rs_restore && rs_target == 300;
	check(b1, "seek back: the recording's name goes to the game only after the session is over and its own field is empty");
	*(int *)rt_at(0xE86404) = 2;
	rs_view.speed = 4, rs_view.nation = 1, rs_view.slot = 1, rs_view.fog = 2, rs_view.lock = 1, rs_view.paused = 1;
	rt_frames = 0;
	rs_load(rt_rec);
	int b2 = rt_loads == 2 && !rt_bad && rt_frames == 299 && *(int *)(rt_con + 0x298) == 1 && *(int *)(rt_con + 0x2A0) == 1 && rt_zoomed == 4 && rt_lookx == 5000 &&
	         rt_looky == 7000 && *(int *)rt_at(0xE86404) == 4 && rt_speed_ms == 1 && rt_toggles == 2 && rt_dirtied == 1 && rt_misc[0x22A] == 1 && rt_pauses == 1;
	int b3 = rs_target < 0 && !rs_restore && !rs_back && *(int *)(rt_rec + 0x9EC) == -1; /* and then the player left: the menu */
	check(b2 && b3, "seek back: the new playback runs to the target with the camera, player, fog, speed and pause of before; leaving it is not a seek");
	/* anything not as it should be after the session: the game is left alone */
	int alone = 1;
	for (int i = 0; i < 4; i++) {
		static WCHAR gone[] = L"C:\\no such folder\\gone.rcx";
		rt_loads = 0, rs_forget();
		if (i == 3)
			rt_file = gone;
		*(int *)rt_at(0xE335C4) = i == 1; /* the game is closing */
		static int THISCALL (*const step)(unsigned char *) = rs_step;
		(void)step;
		rs_known[0] = 0;
		rs_load_orig = (void *)rt_load;
		if (i == 0) { /* the player leaves by himself */
			rt_loads = 1; /* no jump back in this one */
			lw_set(rt_at(0xE8F7C0), file), *(int *)(rt_rec + 0x9EC) = 0xD;
		}
		rs_load(rt_rec);
		lr_read(rt_at(0xE8F7C0), t, MAX_PATH);
		int expect = i == 2; /* the only one that goes on */
		if (expect ? !(rs_same(t, file) && *(int *)(rt_rec + 0x9EC) == 0xD) : t[0] || *(int *)(rt_rec + 0x9EC) == 0xD)
			alone = 0;
		lw_set(rt_at(0xE8F7C0), L"");
	}
	rt_file = file, *(int *)rt_at(0xE335C4) = 0, rs_forget();
	check(alone, "seek back: the player leaving, the game closing or a recording that is gone load nothing");

	/* "View Playback" at the end of a match: loaded again on the spot, as often as asked, and the menu's state is not touched */
	rs_load_orig2 = (void *)rt_load, rs_load_orig = 0, rs_known[0] = 0, rs_in = 0;
	rt_loads = 0, rt_leave = 1, rt_bad = 0, rt_next = 7;
	rt_rec[0x820] = 0, rt_rec[0x822] = 0, *(int *)(rt_rec + 0x9EC) = 7;
	lw_set(rt_at(0xE8F7C0), file);
	rs_view_again(rt_rec);
	int again1 = rt_loads == 2 && !rt_bad && *(int *)(rt_rec + 0x9EC) == -1 && !rs_in && !rs_back && !rs_restore && rs_target < 0 && rt_now() >= 300;
	/* a battle of Conquer the World: played once, the game's way */
	rt_loads = 0, rt_rec[0x820] = 0, rt_rec[0x822] = 2, *(int *)(rt_rec + 0x9EC) = -1, lw_set(rt_at(0xE8F7C0), file);
	rs_view_again(rt_rec);
	int again2 = rt_loads == 1 && !rs_in && !rs_back && *(int *)(rt_rec + 0x9EC) == -1;
	rt_rec[0x822] = 0, rt_next = 0xD, rs_load_orig = (void *)rt_load, rs_forget();
	check(again1 && again2, "seek back: also after View Playback at the end of a match, there and then; not in a battle of Conquer the World");

	/* 6. the recording being played is never deleted */
	unsigned char *mgr = rt_at(0xE8F7A8);
	lw_set(mgr + 0x18, L"C:\\x\\Playback - new.rcx"), lw_set(mgr + 0x2C, file), rs_path[0] = 0;
	int s1 = !rs_spare(mgr);
	lw_set(mgr + 0x18, file);
	int s2 = rs_spare(mgr);
	lw_set(mgr + 0x2C, L""), s2 = s2 && !rs_spare(mgr);
	lr_wcpy(rs_path, file, MAX_PATH);
	s2 = s2 && rs_spare(mgr);
	lw_set(mgr + 0x18, L""), s1 = s1 && !rs_spare(mgr) && !rs_spare(0);
	check(s1 && s2, "seek: the game may finish the recording it writes, never the one it plays");

	/* 7. the panel */
	for (int i = 0; i < (int)(sizeof rt_fvt / sizeof *rt_fvt); i++)
		rt_fvt[i] = 0;
	rs_known[0] = 0, rs_open = 0, rs_path[0] = 0, rt_bad = 0;
	rt_play(file, 598);
	rs_step(rt_rec);
	static void *rt_fvt2[0xD0 / 4];
	rt_fvt2[0xCC / 4] = (void *)rt_rect;
	*(void ***)rt_frame_obj = rt_fvt2, *(void **)(rt_win + 0x184) = rt_frame_obj;
	rs_render_orig = (void *)rt_render, rs_click_orig = (void *)rt_click, rs_drag_orig = (void *)rt_drag, rs_down_orig = (void *)rt_mdown;
	rs_quad = rt_quad, rs_text_right = rt_text;
	*(int *)(rt_sys + 0x164) = 40;
	rs_render(rt_win);
	int v1 = rt_drawn == 1 && rt_boxes == 3 && rt_texts == 1 && !lstrcmpA(rt_said, "0:39 / 1:19") && rt_fill == (RS_X1 - RS_X0) / 2 && *(int *)(rt_sys + 0x164) == 42;
	rt_wh[1] = 19; /* minimised */
	rs_render(rt_win);
	v1 = v1 && rt_drawn == 2 && rt_boxes == 3 && rs_dragtest(rt_win, 50, 55) == 2;
	rt_wh[1] = RS_H, rt_wh[0] = 176; /* the game's own layout */
	rs_render(rt_win);
	v1 = v1 && rt_boxes == 3;
	rt_wh[0] = RS_W;
	check(v1 && !rt_bad, "seek: the bar and the time are drawn in our panel only, not minimised and not in the game's own layout");
	/* the bar: held, dragged with the mouse, let go */
	int m0 = rs_dragtest(rt_win, 50, 55) == 0 && rs_dragtest(rt_win, 50, 30) == 2 && rs_dragtest(rt_win, 200, 55) == 2;
	*(int *)rt_at(0xEE0BA0) = 3050; /* the click on the screen: the panel is at 3000 */
	rs_mousedown(rt_win, 1, 50, 30, 0), rs_mousedown(rt_win, 1, 50, 55, 1);
	m0 = m0 && rt_downs == 2 && !rs_dragging;
	rs_mousedown(rt_win, 1, 50, 55, 0);
	*(int *)(rt_sys + 0x460) = 3000 + RS_X1 - 10;
	rs_step(rt_rec); /* the table does not show the button yet: still held */
	m0 = m0 && rs_dragging;
	rt_key(VK_LBUTTON, 1);
	rs_step(rt_rec);
	int m1 = rt_downs == 2 && rs_dragging && rs_target < 0 && rs_preview == rs_x_to_frame(RS_X1 - 10);
	rs_render(rt_win);
	m1 = m1 && rt_said[0] == '>';
	rt_key(VK_LBUTTON, 0);
	rs_step(rt_rec);
	m1 = m1 && !rs_dragging && rs_preview < 0;
	rt_run(100);
	m1 = m1 && rt_now() == rs_x_to_frame(RS_X1 - 10);
	/* a click too short to show in the table: it jumps too, a moment later */
	*(int *)(rt_sys + 0x460) = 3000 + RS_X1;
	rs_mousedown(rt_win, 1, RS_X1, 55, 0), rs_step(rt_rec);
	m1 = m1 && rs_dragging;
	rs_preview_at = GetTickCount() - RS_CLICK_MS;
	rs_step(rt_rec), rt_run(100);
	m1 = m1 && !rs_dragging && rt_now() == 1195 - RS_TAIL;
	check(m0 && m1, "seek: the bar is dragged without moving the panel, and the jump comes when the button is let go; the rest of the panel is the game's");
	/* the two buttons: several clicks are one jump; the others are the game's alone */
	static unsigned char name[0x14];
	rt_play(file, 100), rs_step_s = 10, rt_clicks = 0;
	lw_set(name, L"pause"), rs_click(rt_win, name);
	int c1 = rs_preview < 0;
	lw_set(name, L"seek_forward"), rs_click(rt_win, name), rs_click(rt_win, name), rs_click(rt_win, name);
	lw_set(name, L"seek_back"), rs_click(rt_win, name);
	c1 = c1 && rt_clicks == 5 && rs_preview == 100 + 2 * 150;
	rs_step(rt_rec);
	c1 = c1 && rs_target < 0; /* another click may come */
	rs_preview_at = GetTickCount() - RS_NUDGE_MS;
	rs_step(rt_rec), rt_run(100);
	c1 = c1 && rt_now() == 400 && rs_preview < 0;
	rt_rec[0x820] = 4, rs_click(rt_win, name);
	c1 = c1 && rs_preview < 0;
	/* the keys, from the game's own table; an arrow without Ctrl is the game's, and so are all keys with Keys=0 */
	rt_play(file, 100), rs_step(rt_rec);
	rt_key(VK_RIGHT, 1), rs_step(rt_rec);
	int c2 = rs_preview < 0;
	rt_key(VK_RIGHT, 0), rt_key(VK_CONTROL, 1), rs_step(rt_rec);
	rt_key(VK_RIGHT, 1), rs_step(rt_rec), rs_step(rt_rec);
	c2 = c2 && rs_preview == 250;
	rt_key(VK_RIGHT, 0), rt_key(VK_SHIFT, 1), rs_step(rt_rec), rt_key(VK_RIGHT, 1), rs_step(rt_rec);
	c2 = c2 && rs_preview == 1000;
	rs_forget(), rs_keys_on = 0;
	rt_key(VK_RIGHT, 0), rs_step(rt_rec), rt_key(VK_RIGHT, 1), rs_step(rt_rec);
	c2 = c2 && rs_preview < 0;
	rt_key(VK_RIGHT, 0), rt_key(VK_SHIFT, 0), rt_key(VK_CONTROL, 0);
	check(c2, "seek: Ctrl+Right and Ctrl+Shift+Right as the game's own key table shows them, each press once; none with Keys=0");
	rs_step_s = 30;
	check(c1, "seek: the two buttons step back and forward, several clicks make one jump; the other buttons and a match are untouched");

	/* 8. the layout and the help */
	static const char xml[] = "<REPLAYWIN>\r\n    <PLAYBACK name=\"replaywin\" right_inverse=\"0\" top=\"24\" width=\"-176\" height=\"65\">\r\n"
	                          "      <IFACERECT name=\"minimized\" left=\"0\" top=\"0\" width=\"176\" height=\"19\"/>\r\n"
	                          "      <IFACERECT name=\"not_minimized\" left=\"0\" top=\"0\" width=\"176\" height=\"65\"/>\r\n"
	                          "        <BUTTON name=\"pause\" disabled=\"0\"/>\r\n        <BUTTON name=\"player_view\" disabled=\"0\"/>\r\n    </PLAYBACK>\r\n"
	                          "    <OBSERVER name=\"replaywin\" right_inverse=\"0\" top=\"24\" width=\"-176\" height=\"65\">\r\n"
	                          "        <BUTTON name=\"pause\" disabled=\"0\"/>\r\n    </OBSERVER>\r\n";
	DWORD on = 0, on2 = 0;
	char *o = rs_xml_make(xml, sizeof xml - 1, &on);
	int x1 = o != 0;
	if (o) {
		int obs = uis_find(o, on, "<OBSERVER "), sb = uis_find(o, on, "seek_back"), pa = uis_find(o, on, "name=\"pause\""), sf = uis_find(o, on, "seek_forward"),
		    pv = uis_find(o, on, "name=\"player_view\"");
		x1 = uis_find(o, on, "width=\"-232\" height=\"79\"") > 0 && uis_find(o, on, "name=\"minimized\" left=\"0\" top=\"0\" width=\"232\" height=\"19\"") > 0 &&
		     uis_find(o, on, "name=\"not_minimized\" left=\"0\" top=\"0\" width=\"232\" height=\"79\"") > 0 && sb > 0 && sb < pa && pa < sf && sf < pv && pv < obs &&
		     uis_find(o + obs, on - (DWORD)obs, "width=\"-176\" height=\"65\"") > 0 && uis_find(o + obs, on - (DWORD)obs, "seek_") < 0;
		x1 = x1 && !rs_xml_make(o, on, &on2); /* done once only */
		HeapFree(GetProcessHeap(), 0, o);
	}
	static char other[sizeof xml];
	for (int i = 0; i < (int)sizeof xml; i++)
		((volatile char *)other)[i] = xml[i];
	int w = uis_find(other, sizeof xml - 1, "width=\"176\"");
	other[w + 7] = '2'; /* a game with another panel */
	x1 = x1 && !rs_xml_make(other, sizeof xml - 1, &on2) && !rs_xml_make(xml, 40, &on2);
	static const char help[] = "<OBSERVERWIN><ENTRY name=\"SEEK_BACK\">\r\n<STRING>o</STRING></ENTRY></OBSERVERWIN>\r\n<REPLAYWIN>\r\n<ENTRY name=\"SEEK_BACK\">\r\n"
	                           "\t<STRING>one text</STRING>\r\n</ENTRY>\r\n<ENTRY name=\"SEEK_FORWARD\">\r\n\t<STRING>another</STRING>\r\n</ENTRY>\r\n</REPLAYWIN>";
	o = rs_help_make(help, sizeof help - 1, &on);
	int x2 = o && uis_find(o, on, "<STRING>o</STRING>") > 0 && uis_find(o, on, "one text") < 0 && uis_find(o, on, "another") < 0 &&
	         uis_find(o, on, "\t<STRING>IRoN: 30 seconds back in the replay") > 0 && uis_find(o, on, "\t<STRING>IRoN: 30 seconds forward in the replay") > 0 &&
	         uis_find(o, on, "as far).</STRING>\r\n</ENTRY>\r\n</REPLAYWIN>") > 0;
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	check(x1 && x2, "seek: the two buttons and the wider panel go into the playback panel only, once, and only where the layout is the known one");

	/* the copy is handed over for the playback's panel only */
	DWORD sp[4] = {0, (DWORD)L"C:\\g\\Data\\interface.xml", GENERIC_READ, 0};
	lstrcpyW(rs_xml, L"copy.xml"), rs_cf_next = 0;
	rt_rec[0x820] = 4;
	int r1 = !rs_cf(sp) && sp[1] != (DWORD)rs_xml;
	rt_rec[0x820] = 0x14, sp[2] = GENERIC_WRITE;
	r1 = r1 && !rs_cf(sp);
	sp[2] = GENERIC_READ;
	r1 = r1 && rs_cf(sp) && sp[1] == (DWORD)rs_xml;
	sp[1] = (DWORD)L"C:\\g\\Data\\rules.xml";
	r1 = r1 && !rs_cf(sp);
	/* another exe: off */
	gs_rec_known = 1;
	r1 = r1 && !rs_code();
	gs_rec_known = 0;
	check(r1, "seek: the layout copy is for a playback only; unknown code switches it all off");

	DeleteFileW(file), DeleteFileW(file2), DeleteFileW(bad);
	VirtualFree(rt_exe, 0, MEM_RELEASE);
	exe_base = save_base, rs_xml[0] = 0, rs_end = 0, rs_open = 0, rs_in = 0, rs_path[0] = 0, rs_keys_on = 1;
	rs_forget();
	lr_assign_orig = 0, ls_ctor = 0, ls_free = 0, ls_thread = 0;
}
