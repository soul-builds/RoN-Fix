/* What the messages of a match say, which of them stand under the age bar, and in which order. Knows nothing of the game: msgtest.py runs it alone.
 *
 * The game marks its texts itself: {a name} stands in its second colour, [..] in the third, {*3..} in the fourth; a doubled sign is the sign itself. So the words stay the game's own, in every language. */
#define NOTE_N 240
enum { DANGER, EVENT, ANSWER }; /* also their order from the top */

static int note_plain(const wchar_t *s, wchar_t *o, int max) /* the words without the marks */
{
	int n = 0;
	for (; *s && n < max - 1; s++) {
		if (*s == '{' || *s == '[' || *s == '}' || *s == ']') {
			if (s[1] == *s) s++;
			else {
				if (*s == '{' && s[1] == '*' && s[2] >= '0' && s[2] <= '5') s += 2;
				continue;
			}
		}
		o[n++] = *s;
	}
	return o[n] = 0, n;
}
static int note_add(wchar_t *o, int n, int max, const wchar_t *s, int len) /* words into a marked text: a sign that would be a mark is doubled */
{
	for (; len-- > 0 && *s && n < max - 3; s++) {
		if (*s == '{' || *s == '[' || *s == '}' || *s == ']') o[n++] = *s;
		o[n++] = *s;
	}
	return o[n] = 0, n;
}
/* Is this text made from the game's pattern ("$NAME0 has completed a wonder: $WONDER1!")? Then out has it with the first part {..} and the second [..]. Returns the number of parts, -1 if not. */
static int note_match(const wchar_t *p, const wchar_t *plain, wchar_t *out, int max)
{
	int parts = 0, n = 0;
	out[0] = 0;
	if (!*p) return -1;
	while (*p) {
		if (*p == '$' && p[1] >= 'A' && p[1] <= 'Z') {
			const wchar_t *q = p + 1, *lit, *end;
			while (*q >= 'A' && *q <= 'Z') q++;
			if (*q < '0' || *q > '9') return -1;
			int who = *q == '0', len = 0;
			for (lit = p = q + 1; *p && !(*p == '$' && p[1] >= 'A' && p[1] <= 'Z'); p++) len++;
			if (!*p) { /* the last words must be the text's end */
				int all = (int)wcslen(plain);
				if (all <= len || wcscmp(plain + all - len, lit)) return -1;
				end = plain + all - len;
			} else {
				if (!len) return -1; /* two parts side by side: nobody knows where one ends */
				for (end = plain + 1; *end && wcsncmp(end, lit, len); end++);
				if (!*end) return -1;
			}
			if (end == plain) return -1;
			if (n < max - 4) out[n++] = who ? '{' : '[';
			n = note_add(out, n, max - 2, plain, (int)(end - plain));
			out[n++] = who ? '}' : ']', out[n] = 0;
			n = note_add(out, n, max, lit, len);
			plain = end + len, parts++;
		} else {
			if (*p != *plain) return -1;
			n = note_add(out, n, max, p, 1), p++, plain++;
		}
	}
	return *plain ? -1 : parts;
}
/* A line that begins with a marked name was written by a player: whatever it says, it is chat and never a danger */
static int note_written(const wchar_t *s) { return s[0] == '{' && s[1] != '{'; }
/* "{Name (Nation):} <Allies> words": to whom it goes gets the fourth colour. 0: not such a line, nothing written */
static int note_chat(const wchar_t *s, wchar_t *o, int max)
{
	const wchar_t *a = s, *b;
	while (*a && !(*a == '{' && a[1] != '{')) a += *a == '{' ? 2 : 1;
	if (!*a) return 0;
	for (; *a && !(*a == '}' && a[1] != '}'); a += *a == '}' ? 2 : 1);
	if (!*a) return 0;
	for (a++; *a == ' '; a++);
	if (*a != '<') return 0;
	for (b = a; *b && *b != '>' && b - a < 60; b++);
	if (*b != '>' || (int)wcslen(s) + 5 >= max) return 0;
	int n = (int)(a - s), m = (int)(b + 1 - a);
	memcpy(o, s, 2 * n), memcpy(o + n, L"{*3", 6), memcpy(o + n + 3, a, 2 * m), o[n + 3 + m] = '}', wcscpy(o + n + 4 + m, b + 1);
	return 1;
}
static int note_has_name(const wchar_t *s) { for (; *s; s++) if (*s == '{') { if (s[1] != '{') return 1; s++; } return 0; }
/* a player's colour, light enough to be read on the dark ground: towards white, so the colour itself stays */
static int note_light(unsigned c) { return ((c >> 16 & 255) * 299 + (c >> 8 & 255) * 587 + (c & 255) * 114) / 1000; }
static unsigned note_lift(unsigned c, int least)
{
	int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
	while (note_light(r << 16 | g << 8 | b) < least && (r & g & b) != 255) r += (262 - r) / 8, g += (262 - g) / 8, b += (262 - b) / 8; /* never past 255: that would run over into the next colour, and the loop would not end (pure green, 28 December) */
	return (c & 0xFF000000) | r << 16 | g << 8 | b;
}
static int note_grey(unsigned c) /* what is over and done: the game writes it in a light grey */
{
	int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
	return abs(r - g) < 12 && abs(g - b) < 12 && r < 235;
}
static unsigned note_fade(unsigned c, int a) { return (c & 0xFFFFFF) | ((c >> 24) * a / 255) << 24; }

/* ---- the lines under the age bar. Nothing may be lost when many come at once:
 * danger   at once, as fast as today; the newest first. One that has to make room, or stood there for less than four seconds, is in the chat again, where the game has it (note_covered)
 * events   one after the other: what finds no room waits, and those that stand there go sooner
 * answer   the newest only, as today */
typedef struct { int kind, shown, on, end; unsigned id; DWORD from, to, hold; unsigned who; int pic[5]; wchar_t plain[NOTE_N], text[NOTE_N * 2]; } Note; /* pic: sheet, left, top, right, bottom; sheet 0 = none. shown: for how many ms */
#define NOTES 16
#define DANGERS 3 /* never more rows than can be seen; the other twelve are for events and the answer */
static Note rows[NOTES];
static struct { const void *e; int born; unsigned row; int shown, on; } taken[64]; /* the game's messages behind the rows */
static int taken_n;
static unsigned note_id;
static int note_alive(const Note *n, DWORD now) { return n->to && (int)(n->to - now) > 0; }
static void note_clear(void) { memset(rows, 0, sizeof rows), memset(taken, 0, sizeof taken); }
static Note *note_put(int kind, const wchar_t *plain, const wchar_t *text, DWORD now, DWORD hold)
{
	Note *n = 0;
	int same = 0;
	for (int i = 0; i < NOTES; i++) if (note_alive(&rows[i], now) && !rows[i].end && !wcscmp(rows[i].plain, plain)) { /* the same words again: the line stays longer, never twice */
		n = &rows[i];
		if (kind < n->kind) n->kind = kind, n->from = now, n->to = now + hold;
		if (n->kind != EVENT && (int)(now + hold - n->to) > 0) n->to = now + hold;
		return n;
	}
	for (int i = 0; i < NOTES; i++) if (note_alive(&rows[i], now) && rows[i].kind == kind && kind != EVENT) { /* its own kind makes room: a new answer takes the old one's place, a danger that of the oldest */
		same++;
		if (!n || (int)(rows[i].from - n->from) < 0) n = &rows[i];
	}
	if (same < (kind == ANSWER ? 1 : DANGERS)) n = 0;
	for (int i = 0; i < NOTES && !n; i++) if (!note_alive(&rows[i], now)) n = &rows[i];
	if (!n) for (int i = 0; i < NOTES; i++) if (rows[i].kind == EVENT && (!n || rows[i].shown > n->shown || (rows[i].shown == n->shown && (int)(rows[i].from - n->from) < 0))) n = &rows[i]; /* full: the event that was seen longest */
	if (!n) n = &rows[0];
	memset(n, 0, sizeof *n);
	n->kind = kind, n->id = ++note_id, n->from = now, n->hold = hold, n->to = now + (kind == EVENT ? 60000 : hold);
	lstrcpynW(n->plain, plain, NOTE_N), lstrcpynW(n->text, text, NOTE_N * 2);
	return n;
}
static void note_take(const void *e, int born, const Note *n) { taken[taken_n].e = e, taken[taken_n].born = born, taken[taken_n].row = n->id, taken[taken_n].shown = taken[taken_n].on = 0, taken_n = (taken_n + 1) % 64; }
static int note_covered(const void *e, int born) /* does it stand under the age bar now, or did it long enough? Only then the chat leaves it out */
{
	for (int i = 0; i < 64; i++) if (e && taken[i].e == e && taken[i].born == born) return taken[i].on || taken[i].shown >= 4000;
	return 0;
}
static int note_before(const Note *a, const Note *b) /* danger: the newest first; events: who stands there stays, then who has waited longest */
{
	if (a->kind != b->kind) return a->kind < b->kind;
	if (a->kind == EVENT) return !a->shown != !b->shown ? a->shown > 0 : (int)(a->id - b->id) < 0;
	return (int)(a->id - b->id) > 0;
}
static int note_order(DWORD now, Note **o) /* once for every picture: never more than three lines: danger, events, the answer to an order */
{
	static DWORD last;
	Note *all[NOTES], *t;
	int c = 0, n = 0, danger = 0, event = 0, answer = 0, wait = 0, dt = (int)(now - last);
	if (dt < 0 || dt > 250) dt = 250; /* nothing was drawn meanwhile */
	last = now;
	for (int i = 0; i < NOTES; i++) if (rows[i].on = 0, note_alive(&rows[i], now)) all[c++] = &rows[i], event |= rows[i].kind == EVENT, answer |= rows[i].kind == ANSWER;
	for (int i = 1; i < c; i++) for (int j = i; j && note_before(all[j], all[j - 1]); j--) t = all[j], all[j] = all[j - 1], all[j - 1] = t;
	for (int i = 0; i < c && n < 3; i++) {
		if (all[i]->kind == DANGER && danger == 3 - event - answer) continue; /* an event and the answer to the player's own click always have a place */
		if (all[i]->kind == EVENT && n == 3 - answer) continue;
		danger += all[i]->kind == DANGER, all[i]->on = 1, o[n++] = all[i];
	}
	for (int i = 0; i < c; i++) wait += all[i]->kind == EVENT && !all[i]->on && !all[i]->end;
	for (int i = 0; i < c; i++) {
		if (all[i]->kind == EVENT && !all[i]->end) { /* its time runs only while it is seen */
			int all_ = wait > 4 ? 1500 : wait ? 2500 : (int)all[i]->hold, left = all_ - all[i]->shown;
			if (!all[i]->on) all[i]->to = now + 60000;
			else if (left > 500) all[i]->to = now + left;
			else all[i]->end = 1, all[i]->to = now + 500;
		}
		if (all[i]->on) all[i]->shown += all[i]->shown ? dt + !dt : 1; /* the first picture of a line begins its time */
	}
	for (int i = 0; i < 64; i++) if (taken[i].on = 0, taken[i].e) for (int k = 0; k < n; k++) if (o[k]->id == taken[i].row) taken[i].on = 1, taken[i].shown += dt;
	return n;
}
static int note_alpha(const Note *n, DWORD now) /* a danger is there at once; the others come softly; all go softly */
{
	int in = n->shown, out = (int)(n->to - now), a = n->kind == DANGER || in >= 160 ? 255 : in * 255 / 160, b = out < 500 ? out * 255 / 500 : 255;
	return a < 0 || b < 0 ? 0 : a < b ? a : b;
}
