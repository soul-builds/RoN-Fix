/* ------------------------------------------------------------------ seeking in a recorded game: [replay] Seek
 * Included by netproxy.c after gameswitch.c (the recording's reader), lobbyline.c (the game's strings) and uiscale.c (the
 * file hook). User, 2026-12-16: a slider or something with which to skip to different times of a replay. How it was found
 * and measured: reverse/replay-seek.md.
 *
 * What the player gets while a recording plays: two buttons in the game's playback panel, one step back / forward (the
 * game's own, left out of its layout: the art, the names, the click sound and the help texts are all there), a time bar
 * under the buttons (click or drag; "12:34 / 34:32"), and Ctrl+Left / Ctrl+Right (with Shift: five steps).
 *
 * Forward: the game's own frame code, frame after frame without drawing in between, for 100 ms at a time; then the
 * game's normal step draws once. Nothing is left out of the simulation. What is skipped in those frames is the checksum
 * over the whole game state that a playback makes before every command package: in a playback only the debug log gets
 * it, and it is more than half of the time (2.3 times faster without; the checks after a seek all matched).
 * Back: a simulation cannot run backwards, so the game is made to load the recording again (3 to 5 s), by its own state
 * machine, and then runs forward. The camera, the player looked at, fog, speed and pause are put back.
 *
 * THE ONE DANGER, learned the hard way (2026-12-18: a recording was lost): the file manager's +0x18 names the file the
 * game WRITES while a session runs, and at the end of a playback the game deletes the file named there. So the
 * recording's name goes in there only after the session has returned, when it is empty (rs_load), the moment the game's
 * own menu does it; and whatever happens, c_finish_recording (netproxy.c) asks rs_spare first, which never lets the
 * game delete or overwrite the recording that is being played.
 *
 * Only in a playback (the game record's +0x820 bit 0x10, and a .rcx named by the file manager), on the exact exe build,
 * with every piece of code used here checked at start-up; otherwise the game's own panel stays as it is. */

#define RS_W 232 /* the panel: 176 x 65 in the game's layout */
#define RS_H 79
#define RS_X0 8 /* the time bar, in the panel's own pixels */
#define RS_X1 146
#define RS_Y0 53
#define RS_Y1 61
#define RS_FPS 15       /* frames per second of game time, at every speed */
#define RS_TAIL 45      /* a seek stops this many frames before the end: at the end the game leaves the playback */
#define RS_CHUNK_MS 100 /* frames without drawing, at a time */
#define RS_NUDGE_MS 400 /* several clicks or key presses in a row make one jump */
#define RS_CLICK_MS 200 /* a click on the bar too short to be seen as held down */
#define RS_NEAR 15      /* a target less than a second back is where we are */

static int rs_on = 1, rs_keys_on = 1, rs_step_s = 30; /* [replay] Seek, Keys, Step */
static int rs_ready;                                  /* the seek itself: code as expected, calls redirected */
static int rs_panel;                                  /* the buttons and the bar too */
static WCHAR rs_xml[MAX_PATH];                        /* the layout copy with the two buttons; empty = none */
static int (*rs_cf_next)(DWORD *sp);

static unsigned char *rs_at(unsigned va) { return exe_base + (va - 0x400000u); }
static int rs_abs(unsigned va, unsigned target) { return *(unsigned char **)rs_at(va) == rs_at(target); }

/* the game's functions (rs_init looks them up; the tests put their own here) */
static int(__cdecl *rs_dispatch)(void);                     /* 0x957DD0: the turn's work and the pacing gate; 1 = a frame is due */
static void(THISCALL *rs_frame)(void *rec);                 /* 0x591EF0: one frame of the simulation */
static void *(THISCALL *rs_assign)(void *dst, const void *src); /* 0xA1EEB0: game string = game string */
static void(THISCALL *rs_toggle)(void *bits, int bit);      /* 0x4503B0 */
static void(THISCALL *rs_pause)(void *tc);                  /* 0x956B40: pause on / off, as the pause button */
static void(THISCALL *rs_speed)(void *tc, int ms);          /* 0x9563D0: milliseconds per frame */
static void(__attribute__((fastcall)) *rs_zoom)(int index); /* 0x8448E0 */
static void(THISCALL *rs_look)(void *cam, int x, int y);    /* 0x844A60 */
static void(THISCALL *rs_dirty)(void *cam);                 /* 0x844B80 */
static void(__stdcall *rs_quad)(void *tex, const short *rect, DWORD abgr, int layer); /* 0x51F3D0; tex 0 = plain colour */
static int(THISCALL *rs_text_right)(void *font, const void *text, const short *rect, unsigned len); /* 0x50FA40 */
static void *rs_step_orig, *rs_load_orig, *rs_load_orig2, *rs_ck_orig, *rs_ck_orig2;
static void *rs_render_orig, *rs_click_orig, *rs_drag_orig, *rs_down_orig;

/* the recording being played */
static int rs_in;                /* inside one of the game's two calls of "play a recording" that we stand in for */
static int rs_open;              /* this playback has been looked at */
static WCHAR rs_path[MAX_PATH];  /* its file */
static WCHAR rs_known[MAX_PATH]; /* the file rs_end was read from */
static int rs_end;               /* its last frame; 0 = not known: no bar */
/* the seek */
static int rs_target = -1;  /* the frame asked for; -1 = none */
static int rs_preview = -1; /* shown, not started yet: the bar is dragged, or more clicks may come */
static DWORD rs_preview_at; /* when the last click or key press was */
static int rs_dragging, rs_held, rs_drag_dx;
static int rs_back;         /* 1 = the session has been ended by us: load the recording again */
static int rs_restore;      /* the view waits to be put back */
static int rs_busy;         /* inside the frames that are not drawn */
static int rs_from, rs_did; /* for the log line */
static DWORD rs_t0;
static struct {
	float x, y;
	int zoom, nation, slot, lock, fog, speed, paused;
} rs_view;

/* ---------------------------------------------------------------- small pieces */
static unsigned char *rs_ptr(unsigned va)
{
	unsigned char *p = 0;
	return safe_read(rs_at(va), &p, 4) ? p : 0;
}
static int rs_playing(const unsigned char *rec) { return (rec[0x820] & 0x10) != 0; }
static int rs_now(const unsigned char *rec) { return *(const int *)(rec + 0x550); }
/* a frame a seek may go to */
static int rs_clamp(int f)
{
	int top = rs_end > RS_TAIL ? rs_end - RS_TAIL : rs_end;
	if (rs_end > 0 && f > top)
		f = top;
	return f < 1 ? 1 : f;
}
static int rs_x_to_frame(int x)
{
	if (x < RS_X0) x = RS_X0;
	if (x > RS_X1) x = RS_X1;
	return rs_clamp(MulDiv(x - RS_X0, rs_end, RS_X1 - RS_X0));
}
static int rs_frame_to_x(int f)
{
	if (rs_end <= 0 || f <= 0)
		return RS_X0;
	return f >= rs_end ? RS_X1 : RS_X0 + MulDiv(f, RS_X1 - RS_X0, rs_end);
}
static void rs_mmss(char *out, int f)
{
	int s = f > 0 ? f / RS_FPS : 0;
	wsprintfA(out, "%d:%02d", s / 60, s % 60);
}
/* "12:34 / 34:32"; while a seek is chosen or running the time it goes to, "> 20:00 / 34:32" */
static void rs_label(char *out, int now)
{
	char a[16], b[16];
	int to = rs_preview >= 0 ? rs_preview : rs_target;
	rs_mmss(a, to >= 0 ? to : now), rs_mmss(b, rs_end);
	wsprintfA(out, rs_end > 0 ? "%s%s / %s" : "%s%s", to >= 0 ? "> " : "", a, b);
}
static int rs_same(const WCHAR *a, const WCHAR *b)
{
	const volatile WCHAR *p = a;
	int i = 0;
	while (p[i] && p[i] == b[i])
		i++;
	return p[i] == b[i];
}

/* The last frame a recording has commands for: the end of the chain of command packages at the end of the file (as
 * gs_rec_turn reads it; reverse/replay-format.md). The chain has to reach the end of the file, except in one the game never
 * finished (cut off anywhere), where 64 packages in a row are proof enough. A single-player recording has a package only
 * where the player did something, so the pauses may be long. 0 = no chain. */
static int rs_chain_end(const unsigned char *d, DWORD n)
{
	for (DWORD s = 0x300; s + 18 <= n; s++) {
		if (d[s + 9] || d[s + 10] || d[s + 11] || d[s + 8] > 1 || *(const unsigned *)(d + s + 4) > 7 || *(const unsigned short *)(d + s + 16) >= 500 ||
		    *(const unsigned *)(d + s) > 100000 || !*(const unsigned *)(d + s))
			continue;
		unsigned last = 0;
		int count = 0;
		DWORD r = s;
		while (r + 18 <= n) {
			unsigned at = *(const unsigned *)(d + r), size = *(const unsigned short *)(d + r + 16);
			if (*(const unsigned *)(d + r + 4) > 7 || size > 8000 || *(const unsigned *)(d + r + 8) > 1 || at < last || at > 2000000)
				break;
			last = at, count++;
			r += 18 + size;
		}
		if (r == n ? count >= 3 : count >= 64)
			return (int)last;
	}
	return 0;
}

/* ---------------------------------------------------------------- the view, over a reload */
static void rs_view_save(const unsigned char *rec)
{
	unsigned char *cam = rs_ptr(0xC06200), *con = rs_ptr(0xC06210), *tc = rs_at(0xE863D0);
	rs_view.zoom = -1, rs_view.x = rs_view.y = 0;
	if (cam && readable(cam, 0x340))
		rs_view.x = *(float *)(cam + 0x304), rs_view.y = *(float *)(cam + 0x308), rs_view.zoom = *(int *)(cam + 0x294);
	rs_view.nation = rs_view.slot = -1;
	if (con && readable(con, 0x2A4))
		rs_view.nation = *(int *)(con + 0x298), rs_view.slot = *(int *)(con + 0x2A0);
	rs_view.lock = *rs_at(0xE8F81C) & 1;
	rs_view.fog = rec[0x820] & 2;
	rs_view.speed = *(int *)(tc + 0x34);
	rs_view.paused = tc[0x10] & 1;
}
/* what the panel's buttons and the mouse would do; the pause waits for the end of the seek */
static void rs_view_put(unsigned char *rec)
{
	unsigned char *cam = rs_ptr(0xC06200), *con = rs_ptr(0xC06210), *misc = rs_ptr(0xC0620C), *tc = rs_at(0xE863D0);
	if (con && rs_view.nation >= 0 && rs_view.nation < 8 && rs_view.slot >= 0 && rs_view.slot < 8 && readable(con, 0x2A4))
		*(int *)(con + 0x298) = rs_view.nation, *(int *)(con + 0x2A0) = rs_view.slot;
	if (cam && readable(cam, 0x340)) {
		if ((*rs_at(0xE8F81C) & 1) != rs_view.lock)
			rs_toggle(rs_at(0xE8F810), 0), *(int *)(cam + 0x2A0) = 0;
		if ((rec[0x820] & 2) != rs_view.fog && misc)
			rs_toggle(rec + 0x814, 1), misc[0x22A] = 1, rs_dirty(cam);
		if (rs_view.zoom >= 0 && rs_view.zoom <= 6)
			rs_zoom(rs_view.zoom);
		if (rs_view.x > 0 && rs_view.y > 0)
			rs_look(cam, (int)rs_view.x, (int)rs_view.y);
	}
	if (rs_view.speed >= 0 && rs_view.speed <= 4 && *(int *)(tc + 0x34) != rs_view.speed) {
		*(int *)(tc + 0x34) = rs_view.speed;
		rs_speed(tc, *(int *)rs_at(0xAFC4A4 + 4u * (unsigned)rs_view.speed));
	}
}

/* ---------------------------------------------------------------- the seek */
static void rs_forget(void)
{
	rs_target = rs_preview = -1, rs_dragging = rs_back = rs_restore = rs_view.paused = 0;
}
/* the end of a seek: the log line, and the pause as it was */
static void rs_done(unsigned char *rec, const char *how)
{
	char a[16], b[16];
	unsigned char *tc = rs_at(0xE863D0);
	rs_mmss(a, rs_from), rs_mmss(b, rs_now(rec));
	logline("REPLAY seek %s -> %s%s: %d frames in %lu ms", a, b, how, rs_did, GetTickCount() - rs_t0);
	rs_target = -1;
	if (rs_view.paused && !(tc[0x10] & 1))
		rs_pause(tc);
	rs_view.paused = 0;
}
/* a jump is asked for (the bar let go, the clicks over) */
static void rs_go(unsigned char *rec, int target)
{
	int now = rs_now(rec);
	target = rs_clamp(target);
	rs_preview = -1;
	if (target <= now && now - target < RS_NEAR) {
		if (rs_target >= 0)
			rs_done(rec, " (stopped here)");
		return;
	}
	if (rs_target < 0)
		rs_from = now, rs_did = 0, rs_t0 = GetTickCount();
	rs_target = target;
}
/* one more step back or forward: from where the last one goes, shown at once, started when no other follows */
static void rs_nudge(const unsigned char *rec, int steps)
{
	int base = rs_preview >= 0 ? rs_preview : rs_target >= 0 ? rs_target : rs_now(rec);
	rs_preview = rs_clamp(base + steps * rs_step_s * RS_FPS);
	rs_preview_at = GetTickCount();
}
/* Ctrl+Left / Ctrl+Right, with Shift five steps. The game does not scroll the map while Ctrl is held (0x8440F0). Edges
 * only: a key held down is one press. */
static int rs_key_steps(int ctrl, int shift, int left, int right)
{
	static int l0, r0;
	int s = ctrl ? (right && !r0) - (left && !l0) : 0;
	l0 = left, r0 = right;
	return shift ? s * 5 : s;
}
/* a key or mouse button, from the table the game itself fills for every picture it draws, also while paused (0xA4DC00):
 * what was pressed in the game's own window, nothing else. IRoN reads no keyboard of its own. */
static int rs_down(int vk) { return rs_at(0xE333C0)[vk & 255] >> 7; }
/* the mouse in the game's interface pixels: the position its renderer reads once per picture (reverse/ui-scale.md 1) */
static int rs_mouse_x(int *x)
{
	unsigned char *sys = rs_ptr(0xE335A0);
	return sys && safe_read(sys + 0x460, x, 4);
}
static void rs_input(unsigned char *rec)
{
	int x;
	if (rs_dragging) {
		if (rs_mouse_x(&x))
			rs_preview = rs_x_to_frame(x - rs_drag_dx);
		/* the click comes before the game's table shows it: "up" counts once the button was seen down, or a moment later */
		if (rs_down(VK_LBUTTON))
			rs_held = 1;
		else if (rs_held || GetTickCount() - rs_preview_at >= RS_CLICK_MS) {
			rs_dragging = 0;
			rs_go(rec, rs_preview);
		}
		return;
	}
	if (rs_keys_on) {
		int s = rs_key_steps(rs_down(VK_CONTROL), rs_down(VK_SHIFT), rs_down(VK_LEFT), rs_down(VK_RIGHT));
		if (s)
			rs_nudge(rec, s);
	}
	if (rs_preview >= 0 && GetTickCount() - rs_preview_at >= RS_NUDGE_MS)
		rs_go(rec, rs_preview);
}
/* frames without drawing, for ms milliseconds or up to the target: the block 0x591686..0x5916FC of the game's step, with
 * the pacing gate's time of the last frame moved far back so that it lets every frame through. 0 = the game makes none. */
static int rs_chunk(unsigned char *rec, int ms)
{
	unsigned char *tc = rs_at(0xE863D0), *stat = rs_ptr(0xEBF7FC);
	DWORD t0 = GetTickCount();
	int paused = tc[0x10] & 1, stall = 0, n = 0;
	if (!stat)
		return 0;
	tc[0x10] &= 0xFE;
	rs_busy = 1;
	while (rs_now(rec) < rs_target && GetTickCount() - t0 < (DWORD)ms && stall < 5) {
		*(int *)(tc + 0x50) = -0x7FFFFFFF;
		if (!rs_dispatch()) {
			stall++;
			continue;
		}
		*(int *)(stat + 0x12C) = rs_now(rec) + 1;
		rs_frame(rec);
		*(int *)(rec + 0x858) = rs_now(rec), *(int *)(rec + 0x84C) = 0, *(int *)(rec + 0x854) = 0;
		n++;
		if (!rs_playing(rec) || !*(int *)(rec + 0x558))
			break; /* the recording is over */
	}
	rs_busy = 0;
	tc[0x10] |= (unsigned char)paused;
	rs_did += n;
	return stall < 5;
}
/* a playback's first step: which recording, and how long it is */
static void rs_look_at(void)
{
	WCHAR p[MAX_PATH], base[MAX_PATH];
	rs_open = 1;
	if (!lr_read(rs_at(0xE8F7D4), p, MAX_PATH) || !gs_rec_base(p, base, MAX_PATH))
		p[0] = 0;
	if (!p[0] || !rs_same(p, rs_path))
		rs_forget(); /* another recording than the one we asked for */
	lr_wcpy(rs_path, p, MAX_PATH);
	if (p[0] && rs_same(p, rs_known))
		return;
	DWORD n = 0;
	char t[16];
	unsigned char *d = p[0] ? gs_rec_read(p, &n) : 0;
	rs_end = d ? rs_chain_end(d, n) : 0;
	if (d)
		HeapFree(GetProcessHeap(), 0, d);
	lr_wcpy(rs_known, p, MAX_PATH);
	rs_mmss(t, rs_end);
	logline(rs_end > 0 ? "REPLAY seek: this recording ends at %s (frame %d)" : "REPLAY seek: this recording's end is not known: steps only, no time bar", t, rs_end);
}
/* once per step of a playback, before the game's own */
static void rs_run(unsigned char *rec)
{
	if (!rs_open)
		rs_look_at();
	if (!rs_path[0] || !*(int *)(rec + 0x558) || rs_now(rec) < 1)
		return;
	if (rs_restore)
		rs_restore = 0, rs_view_put(rec);
	rs_input(rec);
	if (rs_target < 0)
		return;
	if (rs_target < rs_now(rec)) { /* back: this session ends, rs_load has the recording loaded again */
		if (!rs_in) {
			rs_done(rec, " (going back is not possible here)");
			return;
		}
		int paused = rs_view.paused; /* a second jump back before the first one is through */
		rs_view_save(rec);
		rs_view.paused |= paused;
		rs_back = 1;
		*(int *)(rec + 0x9EC) = 0xD;
		*(int *)(rec + 0x558) = 0;
		return;
	}
	if (*(int *)rs_at(0xCAB394) || *(int *)rs_at(0xEE0FEC) || (rec[0x820] & 0x40))
		return; /* the game makes no frame now either */
	int ok = rs_target > rs_now(rec) ? rs_chunk(rec, RS_CHUNK_MS) : 1;
	if (!rs_playing(rec) || !*(int *)(rec + 0x558))
		rs_done(rec, " (the recording is over)");
	else if (rs_now(rec) >= rs_target)
		rs_done(rec, "");
	else if (!ok)
		rs_done(rec, " (stopped: the game makes no frames)");
}

/* ---------------------------------------------------------------- the calls redirected */
/* the session loop's step (call at 0x585902) */
static int THISCALL rs_step(unsigned char *rec)
{
	if (rs_playing(rec))
		rs_run(rec);
	return ((int(THISCALL *)(void *))rs_step_orig)(rec);
}
/* the full-state checksum in wait_for_turn_commands (calls at 0x93F103, 0x93FB63): the game's own, except in the frames
 * of a seek */
static int __cdecl rs_checksum(void) { return rs_busy ? 0 : ((int(__cdecl *)(void))rs_ck_orig)(); }
/* After a session we ended to go back: the same recording is put where the game's own menu puts one, if everything is as
 * it is after a playback. 0 = it is not: nothing done. */
static int rs_name_again(void)
{
	unsigned char ref[LS_REF_SIZE], *r = rs_ptr(0xC061EC);
	WCHAR there[MAX_PATH];
	if (!r || rs_playing(r) || *(int *)(r + 0x558) || *(int *)rs_at(0xE335C4) /* the game is closing */ || !rs_path[0] ||
	    !lr_read(rs_at(0xE8F7C0), there, MAX_PATH) || there[0] || GetFileAttributesW(rs_path) == INVALID_FILE_ATTRIBUTES) {
		logline("REPLAY seek back: the game is not where it should be after a playback: left alone (its menu comes)");
		rs_forget();
		return 0;
	}
	ls_ctor(ref, rs_path, 0);
	rs_assign(rs_at(0xE8F7C0), ref);
	ls_free(ref);
	rs_restore = 1;
	return 1;
}
/* The state machine plays a recording (call at 0x596347, from the game's menus): returns when that playback is over. If we
 * ended it, "play a recording" is the next state again. */
static void THISCALL rs_load(unsigned char *rec)
{
	rs_in++, rs_open = 0;
	((void(THISCALL *)(void *))rs_load_orig)(rec);
	rs_in--, rs_open = 0;
	if (!rs_back) {
		rs_forget(); /* the player left, or it did not load */
		return;
	}
	rs_back = 0;
	if (rs_name_again())
		*(int *)(rs_ptr(0xC061EC) + 0x9EC) = 0xD;
}
/* "View Playback" in the window at the end of a match or of a playback (call at 0x585AE9): the game plays the recording from
 * inside the session function that is just ending, not from the state machine. If we ended it, it is loaded again right
 * here, and the state machine's next state stays what it was. A battle of Conquer the World is played from a saved
 * campaign there: the game's own, forward only. */
static void THISCALL rs_view_again(unsigned char *rec)
{
	int next = *(int *)(rec + 0x9EC), in = rs_in, go = 1;
	if (rec[0x822] & 2) {
		rs_in = 0, rs_open = 0;
		((void(THISCALL *)(void *))rs_load_orig2)(rec);
		rs_in = in, rs_open = 0;
		rs_forget();
		return;
	}
	rs_in++;
	while (go) {
		rs_open = 0;
		((void(THISCALL *)(void *))rs_load_orig2)(rec);
		rs_open = 0;
		go = rs_back;
		rs_back = 0;
		if (!go)
			rs_forget();
		else {
			go = rs_name_again();
			*(int *)(rec + 0x9EC) = next;
		}
	}
	rs_in--;
}
/* fix D's hook asks before the game finishes a recording (deletes the file named by +0x18, or writes the new one over it):
 * 1 = that is the recording being played, or the one we had loaded: hands off */
static int rs_spare(const unsigned char *mgr)
{
	WCHAR w[MAX_PATH], p[MAX_PATH];
	if (!mgr || !lr_read(mgr + 0x18, w, MAX_PATH) || !w[0])
		return 0;
	if (!(rs_path[0] && rs_same(w, rs_path)) && !(lr_read(mgr + 0x2C, p, MAX_PATH) && p[0] && rs_same(w, p)))
		return 0;
	logline("REPLAY the game was about to remove the recording being played: not done");
	return 1;
}

/* ---------------------------------------------------------------- the panel (ReplayWin, vtable 0xB375DC) */
static int rs_rect(unsigned char *win, short r[4])
{
	unsigned char *o = *(unsigned char **)(win + 0x184);
	if (!o)
		return 0;
	((void(THISCALL *)(void *, short *))(*(void ***)o)[0xCC / 4])(o, r);
	return 1;
}
/* the bar is there: a playback whose end is known, our layout, not minimised */
static int rs_bar_on(unsigned char *win)
{
	unsigned char *rec = rs_ptr(0xC061EC);
	short r[4] = {0, 0, 0, 0};
	return rs_end > 0 && rs_open && rec && rs_playing(rec) && rs_rect(win, r) && r[1] - r[0] >= RS_W && r[3] - r[2] >= RS_H;
}
static void rs_box(int x0, int x1, int y0, int y1, DWORD abgr)
{
	short r[4] = {(short)x0, (short)x1, (short)y0, (short)y1};
	if (x1 > x0)
		rs_quad(0, r, abgr, 5);
}
/* the panel is drawn (slot 0xB8); then the bar and the time */
static void THISCALL rs_render(unsigned char *win)
{
	((void(THISCALL *)(void *))rs_render_orig)(win);
	unsigned char *rec = rs_ptr(0xC061EC), *sys = rs_ptr(0xE335A0);
	if (!rs_bar_on(win) || !sys || !ls_ctor || !ls_free)
		return;
	int now = rs_now(rec), to = rs_preview >= 0 ? rs_preview : rs_target;
	*(int *)(sys + 0x164) += 2; /* in front of the panel's own pieces, as the game's code counts */
	rs_box(RS_X0 - 1, RS_X1 + 1, RS_Y0 - 1, RS_Y1 + 1, 0xFF101010);
	rs_box(RS_X0, RS_X1, RS_Y0, RS_Y1, 0xFF484848);
	rs_box(RS_X0, rs_frame_to_x(now), RS_Y0, RS_Y1, 0xFF50B0D8);
	if (to >= 0) {
		int t = rs_frame_to_x(to);
		rs_box(t - 1, t + 1, RS_Y0 - 2, RS_Y1 + 2, 0xFFFFFFFF);
	}
	char a[48];
	WCHAR w[48];
	unsigned char ref[LS_REF_SIZE];
	short r[4] = {RS_X1 + 4, RS_W - 8, RS_Y0 - 2, RS_Y1 + 3};
	rs_label(a, now);
	int n = MultiByteToWideChar(CP_ACP, 0, a, -1, w, 48) - 1;
	if (n <= 0)
		return;
	ls_ctor(ref, w, 0);
	rs_text_right(win + 0x154, ref, r, (unsigned)n);
	ls_free(ref);
}
static int rs_on_bar(int x, int y) { return x >= RS_X0 - 2 && x < RS_X1 + 2 && y >= RS_Y0 - 3 && y < RS_Y1 + 3; }
/* may the panel be dragged from here (slot 0x3E8)? Not from the bar */
static int THISCALL rs_dragtest(unsigned char *win, int x, int y)
{
	if (rs_on_bar(x, y) && rs_bar_on(win))
		return 0;
	return ((int(THISCALL *)(void *, int, int))rs_drag_orig)(win, x, y);
}
/* the mouse button goes down on the panel (slot 0x3F4): on the bar it takes hold of the time. 0xEE0BA0 = the same click's
 * x on the screen (the game notes it before it makes it the window's own, 0xA4EDE0). */
static void THISCALL rs_mousedown(unsigned char *win, int a, int x, int y, int outer)
{
	if (!outer && rs_on_bar(x, y) && rs_bar_on(win)) {
		rs_dragging = 1, rs_drag_dx = *(int *)rs_at(0xEE0BA0) - x;
		rs_preview = rs_x_to_frame(x), rs_preview_at = GetTickCount(), rs_held = 0;
		return;
	}
	((void(THISCALL *)(void *, int, int, int, int))rs_down_orig)(win, a, x, y, outer);
}
/* a button of the panel was clicked (slot 0x2AC), by name; the game plays its click for these two and does nothing else */
static void THISCALL rs_click(unsigned char *win, void *name)
{
	WCHAR w[32];
	unsigned char *rec = rs_ptr(0xC061EC);
	int s = lr_read(name, w, 32) ? rs_same(w, L"seek_forward") - rs_same(w, L"seek_back") : 0;
	if (s && rec && rs_playing(rec) && rs_open && rs_path[0])
		rs_nudge(rec, s);
	((void(THISCALL *)(void *, void *))rs_click_orig)(win, name);
}

/* ---------------------------------------------------------------- the layout and the help */
struct rs_edit { const char *find, *put; };
/* src with each `find` (there exactly once in from..to) replaced; 0 = one of them missing or there twice */
static char *rs_edits(const char *src, DWORD n, int from, int to, const struct rs_edit *e, int count, DWORD *out_n)
{
	int at[8], len[8];
	DWORD size = n;
	if (count > 8 || from < 0 || to <= from || (DWORD)to > n)
		return 0;
	for (int i = 0; i < count; i++) {
		int p = uis_find(src + from, (SIZE_T)(to - from), e[i].find);
		len[i] = lstrlenA(e[i].find);
		if (p < 0 || uis_find(src + from + p + 1, (SIZE_T)(to - from - p - 1), e[i].find) >= 0)
			return 0;
		at[i] = from + p, size += (DWORD)lstrlenA(e[i].put);
	}
	char *o = HeapAlloc(GetProcessHeap(), 0, size + 1);
	if (!o)
		return 0;
	volatile char *w = o;
	DWORD k = 0;
	for (DWORD i = 0; i < n;) {
		int hit = -1;
		for (int j = 0; j < count; j++)
			if ((DWORD)at[j] == i)
				hit = j;
		if (hit < 0) {
			w[k++] = src[i++];
			continue;
		}
		for (const char *c = e[hit].put; *c; c++)
			w[k++] = *c;
		i += (DWORD)len[hit];
	}
	w[k] = 0;
	*out_n = k;
	return o;
}
#define RS_BUTTON(name, x) "<BUTTON name=\"" name "\" disabled=\"0\" width=\"27\" height=\"27\">\r\n          <IFACETEX name=\"tex\" " \
                           "texture=\"TEX_REPLAYWIN\" left=\"" x "\" top=\"0\" width=\"27\" height=\"27\"/>\r\n        </BUTTON>\r\n        "
/* Data\interface.xml: the PLAYBACK panel wider and higher, with the two buttons its art sheet has (at x 0 and 115) */
static char *rs_xml_make(const char *src, DWORD n, DWORD *out_n)
{
	static const struct rs_edit e[5] = {
		{ "name=\"replaywin\" right_inverse=\"0\" top=\"24\" width=\"-176\" height=\"65\"", "name=\"replaywin\" right_inverse=\"0\" top=\"24\" width=\"-232\" height=\"79\"" },
		{ "name=\"minimized\" left=\"0\" top=\"0\" width=\"176\"", "name=\"minimized\" left=\"0\" top=\"0\" width=\"232\"" },
		{ "name=\"not_minimized\" left=\"0\" top=\"0\" width=\"176\" height=\"65\"", "name=\"not_minimized\" left=\"0\" top=\"0\" width=\"232\" height=\"79\"" },
		{ "<BUTTON name=\"pause\"", RS_BUTTON("seek_back", "0") "<BUTTON name=\"pause\"" },
		{ "<BUTTON name=\"player_view\"", RS_BUTTON("seek_forward", "115") "<BUTTON name=\"player_view\"" },
	};
	int a = uis_find(src, n, "<PLAYBACK "), b = a < 0 ? -1 : uis_find(src + a, n - (DWORD)a, "</PLAYBACK>");
	if (b < 0 || uis_find(src + a, (SIZE_T)b, "seek_back") >= 0)
		return 0;
	return rs_edits(src, n, a, a + b, e, 5, out_n);
}
/* the help texts of the two buttons say what they do here (the game's speak of an index): <ENTRY name=".."><STRING>..</STRING> */
static char *rs_help_make(const char *src, DWORD n, DWORD *out_n)
{
	static const char *const names[2] = { "<ENTRY name=\"SEEK_BACK\">", "<ENTRY name=\"SEEK_FORWARD\">" };
	static char put[2][240], find[2][320];
	struct rs_edit e[2];
	int a = uis_find(src, n, "<REPLAYWIN>"), b = a < 0 ? -1 : uis_find(src + a, n - (DWORD)a, "</REPLAYWIN>");
	if (b < 0)
		return 0;
	for (int i = 0; i < 2; i++) {
		int p = uis_find(src + a, (SIZE_T)b, names[i]), q = p < 0 ? -1 : uis_find(src + a + p, (SIZE_T)(b - p), "</STRING>");
		if (q < 0 || q > 300)
			return 0;
		volatile char *f = find[i], *w = put[i];
		for (int k = 0; k < q; k++)
			f[k] = src[a + p + k];
		f[q] = 0;
		int s = uis_find(find[i], (SIZE_T)q, "<STRING>");
		if (s < 0 || s > 60)
			return 0;
		for (int k = 0; k < s + 8; k++) /* the same up to <STRING>, then our text */
			w[k] = find[i][k];
		wsprintfA(put[i] + s + 8, "IRoN: %d seconds %s in the replay (Ctrl+%s; with Shift, five times as far).", rs_step_s, i ? "forward" : "back", i ? "Right" : "Left");
		e[i].find = find[i], e[i].put = put[i];
	}
	return rs_edits(src, n, a, a + b, e, 2, out_n);
}
static int rs_cf(DWORD *sp)
{
	unsigned char *rec;
	if (rs_xml[0] && !(sp[2] & GENERIC_WRITE) && uis_is_data_file((const WCHAR *)sp[1], L"interface.xml") && (rec = rs_ptr(0xC061EC)) != 0 && rs_playing(rec)) {
		sp[1] = (DWORD)rs_xml;
		return 1;
	}
	return rs_cf_next ? rs_cf_next(sp) : 0;
}
static int rs_files(void)
{
	char p[MAX_PATH + 64], q[MAX_PATH + 64];
	DWORD n = 0, on = 0;
	rs_xml[0] = 0;
	wsprintfA(p, "%sData\\interface.xml", dir);
	char *src = (char *)uis_read_file(p, &n), *o = src ? rs_xml_make(src, n, &on) : 0;
	wsprintfA(q, "%sronfix", dir);
	CreateDirectoryA(q, NULL);
	wsprintfA(q, "%sronfix\\interface-ronfix.xml", dir);
	int ok = o && uis_write_file(q, o, on);
	if (ok)
		MultiByteToWideChar(CP_ACP, 0, q, -1, rs_xml, MAX_PATH);
	if (src)
		HeapFree(GetProcessHeap(), 0, src);
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	if (ok && uis_help_xml[0]) { /* the help copy the game is handed already (uiscale.c) */
		wsprintfA(q, "%sronfix\\help-ronfix.xml", dir);
		src = (char *)uis_read_file(q, &n), o = src ? rs_help_make(src, n, &on) : 0;
		if (o)
			uis_write_file(q, o, on), HeapFree(GetProcessHeap(), 0, o);
		if (src)
			HeapFree(GetProcessHeap(), 0, src);
	}
	return ok;
}

/* ---------------------------------------------------------------- start-up */
/* the code this was read from: opcodes, and the addresses inside them */
static const struct { unsigned va; const char *hex; } rs_bytes[] = {
	{ 0x591570, "558bec6aff68" }, { 0x591686, "e845673c0085c0746d8b15" }, { 0x59169A, "8b8a500500004189882c010000" },
	{ 0x5916BC, "8bcee82d0800008b0d" }, { 0x5916C9, "8b8650050000898658080000" }, { 0x957DD0, "558bec51568b35" },
	{ 0x591EF0, "558bec6aff68" }, { 0x936560, "558bec6aff68" }, { 0x956010, "568bf18a4610a8017424a802" }, { 0x956B40, "558beca1" },
	{ 0x956B4B, "f6802008000010740b6affe8" }, { 0x9563D0, "558bec538bd98b4d0856578b53383bca" }, { 0x8448E0, "8bd18b0d" },
	{ 0x8448E8, "85d278353b9194020000" }, { 0x844A60, "558bec660f6e5508568bf1" }, { 0x844B80, "568bf1c7868c02000001000000" },
	{ 0x4503B0, "558bec8b4508ba01000000568bf18bc8" }, { 0xA1EEB0, "558bec56578b7d088bf13bf7" }, { 0x586EA0, "558bec64a1000000006aff68" },
	{ 0x596341, "8b0d" }, { 0x952B40, "558bec6aff68" }, { 0xA4DC00, "558bec68" },
};
static int rs_code(void)
{
	for (unsigned i = 0; i < sizeof rs_bytes / sizeof *rs_bytes; i++)
		if (!readable(rs_at(rs_bytes[i].va), 24) || !bytes_are(rs_at(rs_bytes[i].va), rs_bytes[i].hex))
			return 0;
	/* the frame block: [0xC061EC]+0x550, [0xEBF7FC]+0x12C; TurnControl, the camera, the record the state machine passes on */
	if (!rs_abs(0x591691, 0xC061EC) || !rs_abs(0x591696, 0xEBF7FC) || !rs_abs(0x957DD7, 0xC06180) || !rs_abs(0x8448E4, 0xC06200) ||
	    !rs_abs(0x596343, 0xC061EC) || !rs_abs(0xA4DC04, 0xE333C0) /* the game's key table */ || !gs_rec_known)
		return 0;
	unsigned char *tc = rs_ptr(0xC06180); /* the game's pointer to its TurnControl */
	return !tc || tc == rs_at(0xE863D0);
}
static int rs_slot(unsigned slot, void *ours, void **orig)
{
	void **p = (void **)rs_at(0xB375DC + slot);
	*orig = *p;
	return write_code((unsigned char *)p, (const unsigned char *)&ours, 4);
}
/* the panel: its four methods as expected (all looked at before one is changed), the drawing calls, the layout copy */
static int rs_panel_install(void)
{
	static const struct { unsigned slot, fn; const char *hex; } m[4] = {
		{ 0xB8, 0x7BA6C0, "558bec6aff68" }, { 0x2AC, 0x7BAEB0, "558beca1" }, { 0x3E8, 0xA54F30, "558bec51894dfc8b45fc0fbe8847010000" },
		{ 0x3F4, 0xA54E20, "558bec83ec08894dfc8b4dfc" },
	};
	for (int i = 0; i < 4; i++)
		if (*(unsigned char **)rs_at(0xB375DC + m[i].slot) != rs_at(m[i].fn) || !bytes_are(rs_at(m[i].fn), m[i].hex))
			return 0;
	if (!bytes_are(rs_at(0x51F3D0), "558bec51568b750c85f6745a") || !bytes_are(rs_at(0x50FA40), "558bec83ec088b4508535657"))
		return 0;
	rs_quad = (void *)rs_at(0x51F3D0), rs_text_right = (void *)rs_at(0x50FA40);
	if (!rs_files() || !uis_cf_attach())
		return 0;
	rs_cf_next = uis_cf_more;
	uis_cf_more = rs_cf;
	return rs_slot(0xB8, (void *)rs_render, &rs_render_orig) && rs_slot(0x2AC, (void *)rs_click, &rs_click_orig) &&
	       rs_slot(0x3E8, (void *)rs_dragtest, &rs_drag_orig) && rs_slot(0x3F4, (void *)rs_mousedown, &rs_down_orig);
}
static void rs_init(const char *ini)
{
	rs_on = GetPrivateProfileIntA("replay", "Seek", 1, ini) == 1;
	rs_keys_on = GetPrivateProfileIntA("replay", "Keys", 1, ini) == 1;
	rs_step_s = (int)GetPrivateProfileIntA("replay", "Step", 30, ini);
	if (rs_step_s < 5 || rs_step_s > 600)
		rs_step_s = 30;
	if (!rs_on) {
		logline("REPLAY seek: off ([replay] Seek=0)");
		return;
	}
	if (!ls_ctor || !ls_free || !rs_code()) {
		logline("REPLAY seek: off (the game's playback code is not what was expected)");
		return;
	}
	rs_dispatch = (void *)rs_at(0x957DD0), rs_frame = (void *)rs_at(0x591EF0), rs_assign = (void *)rs_at(0xA1EEB0);
	rs_toggle = (void *)rs_at(0x4503B0), rs_pause = (void *)rs_at(0x956B40), rs_speed = (void *)rs_at(0x9563D0);
	rs_zoom = (void *)rs_at(0x8448E0), rs_look = (void *)rs_at(0x844A60), rs_dirty = (void *)rs_at(0x844B80);
	/* those that only pass on what they get come first; the step, which starts anything, last */
	if (!patch_call(0x53F103, 0x536560, (void *)rs_checksum, &rs_ck_orig) || !patch_call(0x53FB63, 0x536560, (void *)rs_checksum, &rs_ck_orig2) ||
	    !patch_call(0x196347, 0x186EA0, (void *)rs_load, &rs_load_orig) ||
	    !patch_call(0x185AE9, 0x186EA0, (void *)rs_view_again, &rs_load_orig2) || !patch_call(0x185902, 0x191570, (void *)rs_step, &rs_step_orig)) {
		logline("REPLAY seek: off (unexpected code at one of its calls)");
		return;
	}
	rs_ready = 1;
	rs_panel = rs_panel_install();
	logline("REPLAY seek: on in recorded games: %s%s, steps of %d s ([replay])", rs_panel ? "two buttons and a time bar in the playback panel" : "no buttons or time bar (the panel's code, its layout or Windows' CreateFileW is not as expected)",
	        rs_keys_on ? ", Ctrl+Left / Ctrl+Right" : "", rs_step_s);
}
