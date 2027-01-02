/* ------------------------------------------------------------------ who is in a room, seen from outside (core v35)
 * Included at the end of netproxy.c, after lobbyrow.c. The user (2026-12-23): "When outside in the lobby, there used to be
 * a feature, which when you hovered over a room name it would show you the list of players in it including ai if any."
 *
 * The game still has the box for it: GameSpyPlayerPop (0xEB4710), a help box that draws a list of plain lines when its
 * array of strings (+0x318) has any, else one player's record. Nothing fills the array any more, because since the change
 * to PlayFab a PC outside a room knows only the host's name and how many people are inside: the slots are lobby data,
 * which PlayFab shows to members alone.
 *
 * 1. The host's IRoN says who is inside: one more search property (string_key30) in the game's own posts, only when it
 *    changed, never a post of its own: "1|<end of the host's id>|hName|hName|c3" (h a person, c a computer player, its level).
 *    A game without IRoN never sees it: CrossplayProxy sorts the keys by their number (0x1000B6B0) and stops at the end
 *    mark EOP, which stands right behind the game's own keys (0x1000EE10). PlayFab allows 30 properties, 256 characters
 *    each and 1024 bytes together, of which the game's own take over 800: names are cut to fit into the rest. The host's id
 *    in front: a room that changed hands keeps the old host's list, which then no longer counts.
 * 2. Every PC with IRoN keeps what the room searches return, and when the mouse rests on a room's row, the game's own box
 *    opens beside it. Rooms of hosts without IRoN: the host, how many are inside, and why there are no names.
 *
 * The rows: the list's drawing asks the window (GameSpyGroup vtable +0x1A0, 0x96D4B0: list, rect, entry) for each row; the
 * rects are noted there and compared with the mouse in the window's own tick (+0xB8, 0x96EBF0). A row's entry -> its room:
 * entry +0x44 is the key of the window's map at +0x92C, whose value is the lobby's id. The box closes itself when the
 * mouse leaves the row (0x7B9E40). All on the game's main thread, on the exact build with the expected code at every
 * place. [lobby] RoomPlayers=1 (0 = neither say it nor show it). */

#define RL_KEY "string_key30"
#define RL_ROOMS 128
#define RL_VALUE 256
#define RL_MAX_VALUE 240  /* bytes of ours */
#define RL_MAX_TOTAL 1010 /* bytes of all search values together (PlayFab: 1024; the game's own take 810 to 870) */
#define RL_LINES 12
#define RL_LINE 64
#define RL_REST_MS 250    /* the mouse rests on a row this long */

static int rl_enabled = 1; /* [lobby] RoomPlayers */

/* ---- 1. the host's part */
struct rl_slot { int type, level; char id[40]; };
static struct rl_slot rl_slots[8];
static void *rl_lobby;          /* the room these slots belong to */
static int rl_game;             /* it is a game room (string_key4), not the browser's chat */
static unsigned short rl_len[64]; /* bytes of each search value the room holds: string_key1-30, number_key1-30; a post changes only the keys it names */
static char rl_said[RL_VALUE];  /* what that room says now */
static DWORD rl_said_at;
static int rl_fails, rl_mute;    /* posts with ours that failed; 1 = not said any more */
static const char *rl_keys[32], *rl_vals[32];
static unsigned rl_lu[10];      /* PFLobbyDataUpdate */

static int rl_num(const char *s)
{
	int v = 0;
	for (; *s >= '0' && *s <= '9' && v < 100000; s++)
		v = v * 10 + *s - '0';
	return v;
}
/* one "name_N:value" of the lobby's data */
static void rl_pair(const char *k, int kn, const char *v, int vn)
{
	static const char *const names[] = { "slot_type_", "diff_", "player_id" };
	for (int f = 0; f < 3; f++) {
		int n = lstrlenA(names[f]);
		if (kn != n + 1 || k[n] < '0' || k[n] > '7')
			continue;
		int same = 1;
		for (int i = 0; i < n; i++)
			same &= k[i] == names[f][i];
		if (!same)
			continue;
		struct rl_slot *s = &rl_slots[k[n] - '0'];
		char val[40];
		if (vn > 39)
			vn = 39;
		for (int i = 0; i < vn; i++)
			val[i] = ((volatile const char *)v)[i]; /* no C library here: no memcpy */
		val[vn] = 0;
		if (f == 0)
			s->type = vn ? rl_num(val) : -1;
		else if (f == 1)
			s->level = rl_num(val);
		else
			lstrcpyA(s->id, val);
	}
}
/* the game packs its keys into the lobby data "1", "2", ...: "key:value;key:value;" */
static void rl_parse(const char *p)
{
	UINT_PTR ok = 0;
	const char *k = p, *v = 0;
	for (int i = 0; p && i < 4096 && scan_ok(p + i, 1, &ok); i++) {
		char c = p[i];
		if (c == ':' && !v)
			v = p + i + 1;
		if (c == ';' || !c) {
			if (v)
				rl_pair(k, (int)(v - 1 - k), v, (int)(p + i - v));
			k = p + i + 1, v = 0;
		}
		if (!c)
			break;
	}
}
/* copies a name without what separates our fields, at most n bytes, never half a UTF-8 character */
static int rl_name(char *out, const char *name, int n)
{
	int i = 0;
	for (; name[i] && i < n; i++)
		out[i] = name[i] == '|' || (unsigned char)name[i] < 32 ? '?' : name[i];
	if (name[i])
		while (i > 0 && ((unsigned char)name[i] & 0xc0) == 0x80)
			i--;
	out[i] = 0;
	return i;
}
/* the name of a member: PlayFab's member data, else the game's network list */
static void rl_name_of(void *lobby, const char *id, char *out, int outlen)
{
	struct { const char *id, *type; } key = { id, "title_player_account" };
	const char *v = 0;
	out[0] = 0;
	if (td_api() && td_get_member_prop(lobby, &key, "name", &v) >= 0 && v)
		read_cstr(v, out, outlen);
	for (int k = 0; k < 8 && !out[0]; k++)
		if (seen[k].ptr && !lstrcmpA(seen[k].id, id))
			lstrcpynA(out, seen[k].name, outlen);
	if (!out[0])
		lstrcpynA(out, "Player", outlen);
}
/* the end of an entity id tells one host of a room from the next */
static const char *rl_tail(const char *id)
{
	int n = lstrlenA(id);
	return n > 6 ? id + n - 6 : id;
}
/* our value in at most `room` bytes: long names are cut until all fit; 0 = nobody known yet, or no space */
static int rl_write(char *out, void *lobby, const char *host, int room)
{
	for (int cap = 24; cap >= 3; cap--) {
		int n = wsprintfA(out, "1|%s", rl_tail(host)), who = 0;
		for (int s = 0; s < 8; s++) {
			char name[64];
			const struct rl_slot *r = &rl_slots[s];
			if (r->type == 0 && r->id[0]) {
				rl_name_of(lobby, r->id, name, sizeof name);
				out[n++] = '|', out[n++] = 'h';
				n += rl_name(out + n, name, cap), who++;
			} else if (r->type >= 1 && r->type <= 3)
				n += wsprintfA(out + n, "|c%d", r->level & 15), who++;
		}
		if (!who)
			return 0;
		if (n <= room)
			return n;
	}
	return 0;
}
static void rl_new_lobby(void *lobby)
{
	rl_lobby = lobby, rl_game = 0, rl_said[0] = 0;
	for (int i = 0; i < 64; i++)
		((volatile unsigned short *)rl_len)[i] = 0;
	for (int i = 0; i < 8; i++)
		rl_slots[i].type = -1, rl_slots[i].level = 0, rl_slots[i].id[0] = 0;
}
/* a room of ours begins or ends: a new one may lie at the same address */
static void rl_forget(void) { rl_lobby = 0; }
/* the room's data as the game posts it (only the host posts any): the slots noted, our property added when it changed */
static int rl_rewrite(void *lobby, const void *user, const void **lu)
{
	static char value[RL_VALUE + 64];
	char host[40], ty[40], k[24], v[24];
	unsigned ns;
	int has = 0, theirs = 0;
	if (!rl_enabled || rl_mute || !*lu || !safe_read(*lu, rl_lu, sizeof rl_lu))
		return 0;
	if (lobby != rl_lobby)
		rl_new_lobby(lobby);
	const char *const *sk = (const char *const *)rl_lu[5], *const *sv = (const char *const *)rl_lu[6];
	if ((ns = rl_lu[4]) > 28)
		return 0;
	for (unsigned i = 0; i < ns; i++) {
		const char *kp = 0, *vp = 0;
		UINT_PTR ok = 0;
		if (!safe_read(sk + i, &kp, 4) || !safe_read(sv + i, &vp, 4))
			return 0;
		rl_keys[i] = kp, rl_vals[i] = vp;
		read_cstr(kp, k, sizeof k), read_cstr(vp, v, sizeof v);
		has |= !lstrcmpA(k, RL_KEY);
		if (!lstrcmpA(k, "string_key4"))
			rl_game = !lstrcmpA(v, "Game");
		int c = 0, nr = k[0] == 's' && k[10] ? rl_num(k + 10) : k[0] == 'n' && k[10] ? 32 + rl_num(k + 10) : 0;
		while (vp && c < 1024 && scan_ok(vp + c, 1, &ok) && vp[c])
			c++;
		rl_len[nr > 0 && nr < 64 ? nr : 0] = (unsigned short)c;
	}
	for (int i = 0; i < 64; i++)
		theirs += rl_len[i];
	const char *const *lk = (const char *const *)rl_lu[8], *const *lv = (const char *const *)rl_lu[9];
	for (unsigned i = 0; i < rl_lu[7] && i < 32; i++) {
		const char *kp = 0, *vp = 0;
		if (safe_read(lk + i, &kp, 4) && safe_read(lv + i, &vp, 4))
			rl_parse(vp);
	}
	if (!rl_game || has || !theirs)
		return 0;
	key_strings(user, host, ty);
	int room = RL_MAX_TOTAL - theirs;
	if (!rl_write(value, lobby, host, room < RL_MAX_VALUE ? room : RL_MAX_VALUE)) {
		if (!rl_said[0] || (int)lstrlenA(rl_said) <= room)
			return 0;
		lstrcpyA(value, "0"); /* the game's values have grown and need the space ours takes */
	}
	if (!lstrcmpA(value, rl_said))
		return 0;
	lstrcpyA(rl_said, value);
	rl_said_at = GetTickCount();
	rl_keys[ns] = RL_KEY, rl_vals[ns] = rl_said;
	rl_lu[4] = ns + 1, rl_lu[5] = (unsigned)rl_keys, rl_lu[6] = (unsigned)rl_vals;
	*lu = rl_lu;
	return 1;
}
/* a post failed: ours goes out again with the next one; when it was ours twice, perhaps because of it, never again */
static void rl_failed(int ours)
{
	if (!rl_enabled || !rl_said[0] || (!ours && GetTickCount() - rl_said_at > 5000))
		return;
	rl_said[0] = 0;
	if (++rl_fails < 2)
		return;
	rl_mute = 1;
	logline("ROOM PLAYERS: two posts with this room's players failed: not said any more until the game restarts");
}

/* ---- 2. what the searches return */
struct rl_room {
	char id[64], host_id[40], host[48], value[RL_VALUE];
	int people, max, iron; /* iron: for IRoN players only (ironroom.c) */
	DWORD at;
};
static struct rl_room rl_rooms[RL_ROOMS];
static struct rl_room *rl_find(const char *id)
{
	for (int i = 0; id[0] && i < RL_ROOMS; i++)
		if (!lstrcmpA(rl_rooms[i].id, id))
			return &rl_rooms[i];
	return 0;
}
/* a field of "a;b;c" */
static void rl_field(const char *s, int nr, char *out, int outlen)
{
	int n = 0;
	for (; *s && nr; s++)
		nr -= *s == ';';
	for (; *s && *s != ';' && n < outlen - 1; s++)
		out[n++] = *s;
	out[n] = 0;
}
/* FindLobbiesCompleted: result +4, count +0x14, results +0x18; each 0x2C: id, connection string, owner, most people, people
 * now, the search properties' count, keys and values, ... */
static void rl_found(const unsigned char *sc, DWORD now)
{
	unsigned c[7], r[11];
	if (!rl_enabled || !safe_read(sc, c, sizeof c) || (long)c[1] < 0 || !c[6])
		return;
	for (unsigned i = 0; i < c[5] && i < 200; i++) {
		char id[64], k[24], owner[200], ty[40];
		if (!safe_read((const unsigned char *)c[6] + 0x2c * i, r, sizeof r))
			return;
		read_cstr((const char *)r[0], id, sizeof id);
		if (!id[0])
			continue;
		struct rl_room *m = rl_find(id);
		for (int j = 0; !m && j < RL_ROOMS; j++)
			if (!rl_rooms[j].id[0])
				m = &rl_rooms[j];
		if (!m) {
			m = &rl_rooms[0];
			for (int j = 1; j < RL_ROOMS; j++)
				if (now - rl_rooms[j].at > now - m->at)
					m = &rl_rooms[j];
		}
		lstrcpyA(m->id, id);
		m->at = now, m->max = (int)r[3], m->people = (int)r[4], m->host[0] = m->value[0] = 0, m->iron = 0;
		key_strings((const void *)r[2], m->host_id, ty);
		for (unsigned p = 0; p < r[5] && p < 32; p++) {
			const char *kp = 0, *vp = 0;
			if (!safe_read((const char *const *)r[6] + p, &kp, 4) || !safe_read((const char *const *)r[7] + p, &vp, 4))
				break;
			read_cstr(kp, k, sizeof k);
			if (!lstrcmpA(k, "string_key6")) {
				read_cstr(vp, owner, sizeof owner);
				m->iron = !lstrcmpA(owner, IR_MARK);
			} else if (!lstrcmpA(k, "string_key7")) { /* the host: id;name;platform;his id there */
				read_cstr(vp, owner, sizeof owner);
				rl_field(owner, 1, m->host, sizeof m->host);
			} else if (!lstrcmpA(k, RL_KEY)) {
				UINT_PTR ok = 0;
				int n = 0;
				for (; vp && n < RL_VALUE - 1 && scan_ok(vp + n, 1, &ok) && vp[n]; n++)
					m->value[n] = (unsigned char)vp[n] < 32 ? '?' : vp[n];
				m->value[n] = 0;
			}
		}
	}
}
/* the people in the room as its present host says them, "|hName|c3...", or 0 */
static const char *rl_people(const struct rl_room *m)
{
	const char *p = m->value, *h = rl_tail(m->host_id);
	if (p[0] != '1' || p[1] != '|')
		return 0;
	for (p += 2; *h && *p == *h; p++, h++)
		;
	return !*h && *p == '|' ? p : 0;
}
/* for IRoN's own list of rooms (exported): "0" the host has no IRoN, "1" he has, "2" a room for IRoN players only; then the people
 * as above. Returns 0 when this room is in no search so far. On the game's main thread, like the rest */
int __cdecl ronfix_room(const char *id, char *out, int max)
{
	const struct rl_room *m = id && rl_enabled ? rl_find(id) : 0;
	const char *p;
	int n = 0;
	if (!m || !out || max < 2)
		return 0;
	p = rl_people(m);
	out[n++] = m->iron ? '2' : p ? '1' : '0';
	for (; p && *p && n < max - 1; p++)
		out[n++] = *p;
	out[n] = 0;
	return 1;
}
/* the lines of the box for a room; 0 = nothing to say */
static int rl_lines(const struct rl_room *m, char out[RL_LINES][RL_LINE])
{
	static const char *const levels[] = { "Easiest", "Easy", "Moderate", "Tough", "Tougher", "Toughest" };
	const char *p = rl_people(m);
	int n = 0;
	if (m->iron)
		lstrcpyA(out++[0], "(for " LT_PRODUCT " players only)");
	if (p) {
		while (*p == '|' && n < 8) {
			char kind = p[1], *o = out[n];
			int i = 0;
			if (!kind)
				break;
			for (p += 2; *p && *p != '|'; p++)
				if (i < RL_LINE - 1)
					o[i++] = *p;
			o[i] = 0;
			if (kind == 'c') {
				unsigned lv = (unsigned)rl_num(o);
				wsprintfA(o, lv < 6 ? "Computer (%s)" : "Computer", lv < 6 ? levels[lv] : "");
			} else if (kind != 'h' || !i)
				continue;
			n++;
		}
		if (n)
			return n + m->iron;
	}
	if (m->host[0])
		wsprintfA(out[n++], "Host: %s", m->host);
	if (m->people > 0)
		wsprintfA(out[n++], m->people == 1 ? "%d person in the room" : "%d people in the room", m->people);
	if (n)
		lstrcpyA(out[n++], "(names only when the host has " LT_PRODUCT ")");
	return n + m->iron;
}

/* ---- 3. the box */
#define RL_VA_POP 0xeb4710u
#define RL_VA_SLOT_ROW 0xb31e08u  /* GameSpyGroup vtable +0x1A0 */
#define RL_VA_SLOT_TICK 0xb31d20u /* ... +0xB8 */
typedef int(THISCALL *rl_row_fn)(unsigned char *win, unsigned char *list, const short *rect, unsigned char *entry);
typedef void(THISCALL *rl_tick_fn)(unsigned char *win);
typedef int(THISCALL *rl_grow_fn)(void *arr, int by);
typedef void *(THISCALL *rl_assign_fn)(void *dst, const void *src);
static rl_row_fn rl_row_orig;
static rl_tick_fn rl_tick_orig;
static rl_assign_fn rl_assign;
static lr_layout_fn rl_open;  /* 0x7B94F0 */
static lr_reset_fn rl_close;  /* 0x7B97C0 */
static lr_screen_fn rl_screen; /* 0xA53FE0 */
static unsigned char *rl_pop;
static void **rl_arr_vt;      /* the vtable of its array of strings (0xB22A30) */
static void *const *rl_sys;   /* 0x00E335A0: -> the renderer's system object, the mouse at +0x460 / +0x464 */
static struct { short rect[4]; unsigned char *entry; } rl_seen_rows[64]; /* the rows as drawn last, by their top */
static int rl_nrows;
static unsigned char *rl_over; /* the entry the mouse is on */
static DWORD rl_over_at;
static int rl_shown;           /* it was looked up; 2 = the box was opened for it */
static short rl_rect[4];       /* the row the box is open for */

static int THISCALL rl_row_hook(unsigned char *win, unsigned char *list, const short *rect, unsigned char *entry)
{
	int ret = rl_row_orig(win, list, rect, entry);
	unsigned char *rooms = 0;
	short r[4];
	if (list && entry && safe_read(win + 0x868, &rooms, 4) && rooms == list && safe_read(rect, r, 8)) {
		int i = 0;
		while (i < rl_nrows && rl_seen_rows[i].rect[2] != r[2])
			i++;
		if (i < 64) {
			for (int k = 0; k < 4; k++)
				rl_seen_rows[i].rect[k] = r[k];
			rl_seen_rows[i].entry = entry;
			if (i == rl_nrows)
				rl_nrows++;
		}
	}
	return ret;
}
/* is that entry still in the list? (its array at +0xBF8, how many at +0xBEC) */
static int rl_listed(const unsigned char *list, const unsigned char *entry)
{
	unsigned char **a = 0, *e;
	int n = 0;
	if (!safe_read(list + 0xbec, &n, 4) || !safe_read(list + 0xbf8, &a, 4) || !a || n < 0 || n > 4096)
		return 0;
	for (int i = 0; i < n; i++)
		if (safe_read(a + i, &e, 4) && e == entry)
			return 1;
	return 0;
}
/* the lobby id of a row: the window's std::map<int, std::wstring> at +0x92C (node: left, parent, right, colour, end mark
 * at +0xD, key +0x10, the text at +0x14: 16 bytes or a pointer, length +0x10, room +0x14) */
static int rl_room_of(const unsigned char *win, const unsigned char *entry, char *out, int outlen)
{
	unsigned key = 0;
	unsigned char *head = 0, *node = 0;
	out[0] = 0;
	if (!safe_read(entry + 0x44, &key, 4) || !safe_read(win + 0x92c, &head, 4) || !head || !safe_read(head + 4, &node, 4))
		return 0;
	for (int depth = 0; node && node != head && depth < 64; depth++) {
		unsigned n[11]; /* 0x2C bytes */
		if (!safe_read(node, n, sizeof n) || (n[3] >> 8 & 0xff))
			return 0;
		if (n[4] == key) {
			if (n[9] == 0 || n[9] > 200)
				return 0;
			read_wide(n[10] >= 8 ? (const unsigned short *)n[5] : (const unsigned short *)(node + 0x14), (int)n[9] < 46 ? (int)n[9] : 46, out, outlen);
			return out[0] != 0;
		}
		node = (unsigned char *)(n[4] < key ? n[2] : n[0]);
	}
	return 0;
}
/* the box with these lines beside the mouse, below the row; it closes itself when the mouse leaves the row */
static int rl_show(const short *row, int mx, char (*lines)[RL_LINE], int n)
{
	unsigned char *arr = rl_pop + 0x318, *data = 0;
	void **vt = 0;
	int room = 0;
	if (!safe_read(arr, &vt, 4) || vt != rl_arr_vt || !safe_read(arr + 8, &room, 4))
		return 0;
	for (int k = 0; room < n && k < 6; k++) {
		((rl_grow_fn)vt[0])(arr, -1);
		room = *(int *)(arr + 8);
	}
	if (room < n || !(data = *(unsigned char **)(arr + 0x10)))
		return 0;
	for (int i = 0; i < n; i++) {
		unsigned char ref[LS_REF_SIZE];
		WCHAR w[RL_LINE];
		if (!MultiByteToWideChar(CP_UTF8, 0, lines[i], -1, w, RL_LINE))
			w[RL_LINE - 1] = 0;
		w[RL_LINE - 1] = 0;
		ls_ctor(ref, w, 0);
		rl_assign(data + LS_REF_SIZE * i, ref);
		ls_free(ref);
	}
	*(int *)(arr + 4) = n;
	short at[4] = { (short)mx, (short)(mx + 1), row[2], row[3] };
	rl_open(rl_pop, at, 0, 0);
	for (int k = 0; k < 4; k++)
		((volatile short *)(rl_pop + 0x308))[k] = rl_rect[k] = row[k]; /* where the mouse may be (0x7B9E40) */
	return 1;
}
static void rl_hide(void)
{
	if (rl_shown == 2)
		rl_close(rl_pop);
	rl_shown = 0, rl_over = 0;
}
static void rl_hover(unsigned char *win)
{
	static char lines[RL_LINES][RL_LINE];
	unsigned char *list = 0, *render = 0, *sys = 0, *over = 0;
	void **vt = 0;
	DWORD wf = 0, lf = 0;
	int mouse[2];
	short box[4] = { 0, 0, 0, 0 }, r[4] = { 0, 0, 0, 0 };
	if (!safe_read(win + 0x868, &list, 4) || !list || !safe_read(win + 8, &wf, 4) || !safe_read(list + 8, &lf, 4) || !(wf & lf & 1) ||
	    !safe_read(rl_sys, &sys, 4) || !sys || !safe_read(sys + 0x460, mouse, 8) || !safe_read(list + 0x184, &render, 4) || !render ||
	    !safe_read(render, &vt, 4) || !vt) {
		rl_hide();
		return;
	}
	((lr_rect_fn)vt[0xcc / 4])(render, box); /* the list in its window, then on the screen: x from, to, y from, to */
	rl_screen(list, box);
	if (mouse[0] >= box[0] && mouse[0] < box[1] && mouse[1] >= box[2] && mouse[1] < box[3])
		for (int i = 0; i < rl_nrows; i++) {
			const short *q = rl_seen_rows[i].rect;
			for (int k = 0; k < 4; k++)
				r[k] = (short)(q[k] + box[k < 2 ? 0 : 2]);
			if (mouse[0] >= r[0] && mouse[0] < r[1] && mouse[1] >= r[2] && mouse[1] < r[3] && r[3] <= box[3] + 1) {
				over = rl_listed(list, rl_seen_rows[i].entry) ? rl_seen_rows[i].entry : 0;
				break;
			}
		}
	DWORD now = GetTickCount();
	if (over != rl_over) {
		/* the mouse on another row: the box closed itself. The mouse where it was: the list was filled anew under it */
		int same = rl_shown == 2 && mouse[0] >= rl_rect[0] && mouse[0] < rl_rect[1] && mouse[1] >= rl_rect[2] && mouse[1] < rl_rect[3];
		if (same && !over)
			rl_close(rl_pop);
		rl_over = over, rl_over_at = same ? now - RL_REST_MS : now, rl_shown = 0;
	}
	if (!over || rl_shown || now - rl_over_at < RL_REST_MS)
		return;
	char id[64];
	const struct rl_room *m = rl_room_of(win, over, id, sizeof id) ? rl_find(id) : 0;
	int n = m ? rl_lines(m, lines) : 0;
	rl_shown = 1; /* once for each visit, also when there is nothing to say */
	if (n && rl_show(r, mouse[0], lines, n))
		rl_shown = 2;
}
static void THISCALL rl_tick_hook(unsigned char *win)
{
	rl_tick_orig(win);
	if (rl_enabled)
		rl_hover(win);
}
static int rl_install(void)
{
	unsigned char **row = (unsigned char **)LF_EX(RL_VA_SLOT_ROW), **tick = (unsigned char **)LF_EX(RL_VA_SLOT_TICK);
	if (*row != LF_EX(0x96d4b0) || !lf_seh_at(0x96d4b0, 0xaa7db7) || *tick != LF_EX(0x96ebf0) ||
	    !bytes_are(LF_EX(0x96ebf0), "558bec64a1000000006aff68") || !lf_seh_at(0x4221c0, 0xa57858) || !lf_seh_at(0x971270, 0xaa8048) ||
	    !bytes_are(LF_EX(0x971160), "558bec51568bf18b861c03000085c0") || !bytes_are(LF_EX(0x7b94f0), "558bec83e4f88b450883ec0c538bd9") ||
	    !bytes_are(LF_EX(0xa53fe0), "558bec83ec0c894df4837d0800") || LF_EX(0x7b97c0)[0] != 0xa1 || !bytes_are(LF_EX(0x7b97c5), "568bf185c0") ||
	    !bytes_are(LF_EX(0x7b9e40), "558bec83ec1c568bf1") || *(unsigned char **)LF_EX(0xb22a30) != LF_EX(0x4221c0))
		return 0;
	rl_pop = LF_EX(RL_VA_POP), rl_arr_vt = (void **)LF_EX(0xb22a30), rl_sys = (void *const *)LF_EX(0xe335a0);
	rl_assign = (rl_assign_fn)(exe_base + RVA_WSTR_ASSIGN);
	rl_open = (lr_layout_fn)LF_EX(0x7b94f0), rl_close = (lr_reset_fn)LF_EX(0x7b97c0), rl_screen = (lr_screen_fn)LF_EX(0xa53fe0);
	rl_row_orig = (rl_row_fn)*row, rl_tick_orig = (rl_tick_fn)*tick;
	void *h1 = (void *)rl_row_hook, *h2 = (void *)rl_tick_hook;
	return write_code((unsigned char *)row, (const unsigned char *)&h1, 4) && write_code((unsigned char *)tick, (const unsigned char *)&h2, 4);
}
/* at start-up (exe build checked, after ls_init and lr_init) */
static void rl_init(void)
{
	if (!rl_enabled)
		logline("ROOM PLAYERS: off ([lobby] RoomPlayers=0)");
	else if (!ls_ctor || !ls_free || !rl_install())
		logline("ROOM PLAYERS: said to others for rooms hosted here, not shown (the game's room list is not what was expected)");
	else
		logline("ROOM PLAYERS: the mouse on a room shows who is in it; a room hosted here says it to others ([lobby] RoomPlayers=1)");
}
