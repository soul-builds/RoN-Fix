/* A small FLAC decoder for the IRoN sound pack (2026-12-04): the pack carries the game's sounds as FLAC (about half
 * the size of WAV), and the game needs plain WAV files, so the setup turns each into a WAV as it installs the pack.
 * Covers what the FLAC format allows for 16-bit audio: fixed block size or variable, CONSTANT / VERBATIM / FIXED / LPC
 * subframes, wasted bits, Rice and Rice2 residuals with escape codes, and the four channel layouts (independent,
 * left/side, side/right, mid/side). Not checked here: the frame CRCs and the stream MD5; the pack's SHA-256 of every
 * WAV written is checked instead (packs.c). Written from the format's public description (RFC 9639). */

struct flac_bits {
	const unsigned char *p;
	size_t n, pos; /* pos in bits */
	int bad;
};

static unsigned flac_bit(struct flac_bits *b)
{
	if (b->pos >= b->n * 8) {
		b->bad = 1;
		return 0;
	}
	unsigned v = (b->p[b->pos >> 3] >> (7 - (b->pos & 7))) & 1;
	b->pos++;
	return v;
}
static unsigned flac_u(struct flac_bits *b, int k) /* k <= 32 */
{
	unsigned v = 0;
	while (k > 0 && (b->pos & 7) == 0 && k >= 8 && b->pos / 8 < b->n) {
		v = (v << 8) | b->p[b->pos >> 3];
		b->pos += 8;
		k -= 8;
	}
	while (k-- > 0)
		v = (v << 1) | flac_bit(b);
	return v;
}
static int flac_s(struct flac_bits *b, int k)
{
	if (!k)
		return 0;
	unsigned v = flac_u(b, k);
	if (k < 32 && (v >> (k - 1)))
		v |= ~0u << k;
	return (int)v;
}
static unsigned flac_unary(struct flac_bits *b)
{
	unsigned q = 0;
	while (!b->bad && !flac_bit(b))
		q++;
	return q;
}
/* the UTF-8-like frame / sample number: just skipped */
static void flac_utf8(struct flac_bits *b)
{
	unsigned c = flac_u(b, 8);
	int more = 0;
	while (more < 7 && (c & (0x80u >> more)))
		more++;
	if (more == 1 || more > 7) /* 10xxxxxx cannot start one */
		b->bad = 1;
	for (int i = 1; i < more && !b->bad; i++)
		if ((flac_u(b, 8) & 0xC0) != 0x80)
			b->bad = 1;
}

static int flac_residual(struct flac_bits *b, int *res, int block, int order)
{
	unsigned method = flac_u(b, 2);
	if (method > 1)
		return 0;
	int pbits = method ? 5 : 4, esc = method ? 31 : 15;
	unsigned porder = flac_u(b, 4);
	int parts = 1 << porder, per = block >> porder, k = 0;
	if ((per << porder) != block || per < order)
		return 0;
	for (int part = 0; part < parts && !b->bad; part++) {
		int cnt = part ? per : per - order;
		unsigned param = flac_u(b, pbits);
		if ((int)param == esc) {
			int raw = (int)flac_u(b, 5);
			for (int i = 0; i < cnt; i++)
				res[k++] = flac_s(b, raw);
		} else
			for (int i = 0; i < cnt && !b->bad; i++) {
				unsigned q = flac_unary(b);
				unsigned u = (q << param) | (param ? flac_u(b, (int)param) : 0);
				res[k++] = (int)(u >> 1) ^ -(int)(u & 1);
			}
	}
	return !b->bad && k == block - order;
}

/* one channel of one frame into s[0..block) */
static int flac_subframe(struct flac_bits *b, int *s, int *res, int block, int bps)
{
	if (flac_bit(b)) /* the zero bit */
		return 0;
	unsigned type = flac_u(b, 6);
	int wasted = 0;
	if (flac_bit(b))
		wasted = (int)flac_unary(b) + 1;
	bps -= wasted;
	if (bps <= 0 || bps > 32)
		return 0;
	if (type == 0) {
		int v = flac_s(b, bps);
		for (int i = 0; i < block; i++)
			s[i] = v;
	} else if (type == 1) {
		for (int i = 0; i < block; i++)
			s[i] = flac_s(b, bps);
	} else if (type >= 8 && type <= 12) {
		int order = (int)type - 8;
		if (order > block)
			return 0;
		for (int i = 0; i < order; i++)
			s[i] = flac_s(b, bps);
		if (!flac_residual(b, res, block, order))
			return 0;
		for (int i = order; i < block; i++) {
			long long p = 0;
			switch (order) {
			case 1: p = s[i - 1]; break;
			case 2: p = 2LL * s[i - 1] - s[i - 2]; break;
			case 3: p = 3LL * s[i - 1] - 3LL * s[i - 2] + s[i - 3]; break;
			case 4: p = 4LL * s[i - 1] - 6LL * s[i - 2] + 4LL * s[i - 3] - s[i - 4]; break;
			}
			s[i] = (int)(p + res[i - order]);
		}
	} else if (type >= 32) {
		int order = (int)type - 31, coef[32];
		if (order > block)
			return 0;
		for (int i = 0; i < order; i++)
			s[i] = flac_s(b, bps);
		int prec = (int)flac_u(b, 4) + 1;
		if (prec == 16)
			return 0;
		int shift = flac_s(b, 5);
		if (shift < 0)
			return 0;
		for (int i = 0; i < order; i++)
			coef[i] = flac_s(b, prec);
		if (!flac_residual(b, res, block, order))
			return 0;
		for (int i = order; i < block; i++) {
			long long p = 0;
			for (int j = 0; j < order; j++)
				p += (long long)coef[j] * s[i - 1 - j];
			s[i] = (int)((p >> shift) + res[i - order]);
		}
	} else
		return 0;
	if (wasted)
		for (int i = 0; i < block; i++)
			s[i] = (int)((unsigned)s[i] << wasted);
	return !b->bad;
}

/* the canonical 44-byte header of a PCM WAV (the pack's tool writes the same bytes) */
static void flac_wav_header(unsigned char *h, unsigned rate, unsigned ch, unsigned data)
{
	static const unsigned char t[44] = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0 };
	for (int i = 0; i < 44; i++)
		h[i] = t[i];
	unsigned v[8] = { 36 + data, 0, 0, 0, 0, 0, 0, data };
	unsigned align = ch * 2, bytes = rate * align;
	for (int i = 0; i < 4; i++) {
		h[4 + i] = (unsigned char)(v[0] >> (8 * i));
		h[24 + i] = (unsigned char)(rate >> (8 * i));
		h[28 + i] = (unsigned char)(bytes >> (8 * i));
		h[40 + i] = (unsigned char)(data >> (8 * i));
	}
	h[22] = (unsigned char)ch, h[23] = 0;
	h[32] = (unsigned char)align, h[33] = 0;
	h[34] = 16, h[35] = 0;
	h[36] = 'd', h[37] = 'a', h[38] = 't', h[39] = 'a';
}

/* FLAC (16-bit, 1 or 2 channels, total length in STREAMINFO) -> a WAV in memory (HeapAlloc). 0 = done. */
static int flac_to_wav(const unsigned char *in, size_t n, unsigned char **out, size_t *outn)
{
	*out = 0, *outn = 0;
	if (n < 42 || in[0] != 'f' || in[1] != 'L' || in[2] != 'a' || in[3] != 'C')
		return 1;
	size_t at = 4;
	unsigned rate = 0, ch = 0, bps = 0, maxblock = 0;
	unsigned long long total = 0;
	for (int last = 0; !last;) {
		if (at + 4 > n)
			return 1;
		last = in[at] >> 7;
		unsigned type = in[at] & 0x7F, len = ((unsigned)in[at + 1] << 16) | ((unsigned)in[at + 2] << 8) | in[at + 3];
		at += 4;
		if (at + len > n)
			return 1;
		if (type == 0 && len >= 34) {
			const unsigned char *s = in + at;
			maxblock = ((unsigned)s[2] << 8) | s[3];
			rate = ((unsigned)s[10] << 12) | ((unsigned)s[11] << 4) | (s[12] >> 4);
			ch = ((s[12] >> 1) & 7) + 1;
			bps = (((s[12] & 1) << 4) | (s[13] >> 4)) + 1;
			total = ((unsigned long long)(s[13] & 15) << 32) | ((unsigned long long)s[14] << 24) | ((unsigned)s[15] << 16) |
			        ((unsigned)s[16] << 8) | s[17];
		}
		at += len;
	}
	if (!rate || ch < 1 || ch > 2 || bps != 16 || !total || total > 0x7FFFFFFF / 4 || !maxblock || maxblock > 65535)
		return 2;
	size_t data = (size_t)total * ch * 2;
	unsigned char *w = (unsigned char *)HeapAlloc(GetProcessHeap(), 0, 44 + data);
	int *s0 = (int *)HeapAlloc(GetProcessHeap(), 0, (size_t)maxblock * 4 * 3);
	if (!w || !s0) {
		if (w)
			HeapFree(GetProcessHeap(), 0, w);
		if (s0)
			HeapFree(GetProcessHeap(), 0, s0);
		return 3;
	}
	flac_wav_header(w, rate, ch, (unsigned)data);
	int *s1 = s0 + maxblock, *res = s1 + maxblock;
	struct flac_bits b = { in, n, at * 8, 0 };
	unsigned long long done = 0;
	int err = 0;
	while (done < total && !err) {
		/* frame header */
		if ((b.pos & 7) || flac_u(&b, 14) != 0x3FFE || flac_bit(&b)) {
			err = 4;
			break;
		}
		flac_bit(&b); /* blocking strategy */
		unsigned bs = flac_u(&b, 4), rc = flac_u(&b, 4), ca = flac_u(&b, 4), sz = flac_u(&b, 3);
		flac_bit(&b);
		flac_utf8(&b);
		int block;
		if (bs == 1)
			block = 192;
		else if (bs >= 2 && bs <= 5)
			block = 576 << (bs - 2);
		else if (bs == 6)
			block = (int)flac_u(&b, 8) + 1;
		else if (bs == 7)
			block = (int)flac_u(&b, 16) + 1;
		else if (bs >= 8)
			block = 256 << (bs - 8);
		else {
			err = 5;
			break;
		}
		if (rc == 12)
			flac_u(&b, 8);
		else if (rc == 13 || rc == 14)
			flac_u(&b, 16);
		else if (rc == 15)
			err = 5;
		flac_u(&b, 8); /* CRC-8 */
		unsigned fch = ca < 8 ? ca + 1 : 2;
		if (err || b.bad || block > (int)maxblock || fch != ch || ca > 10 || (sz && sz != 4) ||
		    done + (unsigned)block > total) {
			err = 6;
			break;
		}
		int *sub[2] = { s0, s1 };
		for (unsigned c = 0; c < fch && !err; c++) {
			int extra = (ca == 8 && c == 1) || (ca == 9 && c == 0) || (ca == 10 && c == 1); /* the side channel */
			if (!flac_subframe(&b, sub[c], res, block, 16 + extra))
				err = 7;
		}
		if (err)
			break;
		for (int i = 0; i < block; i++) {
			int l = s0[i], r = ch == 2 ? s1[i] : 0;
			if (ca == 8)
				r = l - r;
			else if (ca == 9)
				l = l + r;
			else if (ca == 10) {
				int mid = (int)((unsigned)l << 1) | (r & 1);
				l = (mid + r) >> 1;
				r = (mid - r) >> 1;
			}
			unsigned char *o = w + 44 + ((size_t)done + (size_t)i) * ch * 2;
			o[0] = (unsigned char)l, o[1] = (unsigned char)(l >> 8);
			if (ch == 2)
				o[2] = (unsigned char)r, o[3] = (unsigned char)(r >> 8);
		}
		done += (unsigned)block;
		b.pos = (b.pos + 7) & ~(size_t)7; /* byte-aligned, then the CRC-16 */
		flac_u(&b, 16);
		if (b.bad)
			err = 8;
	}
	HeapFree(GetProcessHeap(), 0, s0);
	if (err) {
		HeapFree(GetProcessHeap(), 0, w);
		return err;
	}
	*out = w, *outn = 44 + data;
	return 0;
}
