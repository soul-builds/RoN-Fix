/* Unpacking deflate data (RFC 1951), no CRT: shared by the taunt pack (taunt_pack.h: the updater and the setup) and
 * the core (gameswitch.c: a recorded game is a gzip file). Every read and write is checked against the sizes given.
 * One thread at a time. */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

struct inf {
	const unsigned char *in;
	SIZE_T n, at;
	unsigned bits;
	int nbits, bad;
	unsigned char *out;
	SIZE_T cap, len;
};
static unsigned inf_bits(struct inf *s, int need) /* at most 16 */
{
	while (s->nbits < need) {
		if (s->at >= s->n) {
			s->bad = 1;
			return 0;
		}
		s->bits |= (unsigned)s->in[s->at++] << s->nbits;
		s->nbits += 8;
	}
	unsigned v = s->bits & ((1u << need) - 1);
	s->bits >>= need;
	s->nbits -= need;
	return v;
}
/* a canonical Huffman code: how many codes of each length, and the symbols in code order */
struct inf_code {
	unsigned short count[16], sym[288];
};
/* 0 = complete, > 0 = incomplete (some codes unused), < 0 = impossible */
static int inf_build(struct inf_code *h, const unsigned char *len, int n)
{
	unsigned short offs[16];
	int left = 1;
	for (int l = 0; l < 16; l++)
		h->count[l] = 0;
	for (int i = 0; i < n; i++)
		h->count[len[i]]++;
	if (h->count[0] == n)
		return 0; /* no codes: nothing can be read with it */
	for (int l = 1; l < 16; l++) {
		left = (left << 1) - h->count[l];
		if (left < 0)
			return left;
	}
	offs[1] = 0;
	for (int l = 1; l < 15; l++)
		offs[l + 1] = (unsigned short)(offs[l] + h->count[l]);
	for (int i = 0; i < n; i++)
		if (len[i])
			h->sym[offs[len[i]]++] = (unsigned short)i;
	return left;
}
static int inf_symbol(struct inf *s, const struct inf_code *h)
{
	int code = 0, first = 0, index = 0;
	for (int l = 1; l < 16; l++) {
		code |= (int)inf_bits(s, 1);
		if (s->bad)
			return -1;
		int count = h->count[l];
		if (code - count < first)
			return h->sym[index + (code - first)];
		index += count;
		first = (first + count) << 1;
		code <<= 1;
	}
	s->bad = 1;
	return -1;
}
static void inf_codes(struct inf *s, const struct inf_code *lit, const struct inf_code *dst)
{
	static const unsigned short lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
	static const unsigned char lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
	static const unsigned short dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
	static const unsigned char dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
	for (;;) {
		int v = inf_symbol(s, lit);
		if (v < 0 || v == 256)
			return;
		if (v < 256) {
			if (s->len >= s->cap) {
				s->bad = 1;
				return;
			}
			s->out[s->len++] = (unsigned char)v;
			continue;
		}
		v -= 257;
		if (v >= 29) {
			s->bad = 1;
			return;
		}
		SIZE_T l = lbase[v] + inf_bits(s, lext[v]);
		v = inf_symbol(s, dst);
		if (v < 0 || v >= 30) {
			s->bad = 1;
			return;
		}
		SIZE_T d = dbase[v] + inf_bits(s, dext[v]);
		if (s->bad || d > s->len || l > s->cap - s->len) {
			s->bad = 1;
			return;
		}
		for (SIZE_T i = 0; i < l; i++, s->len++)
			s->out[s->len] = s->out[s->len - d];
	}
}
/* 1 = the stream is whole and unpacks to exactly outn bytes */
static int inflate_all(const unsigned char *in, SIZE_T n, unsigned char *out, SIZE_T outn)
{
	struct inf s;
	static struct inf_code lit, dst; /* one thread at a time unpacks */
	unsigned char len[320];
	s.at = 0, s.len = 0, s.bits = 0, s.nbits = 0, s.bad = 0;
	s.in = in, s.n = n, s.out = out, s.cap = outn;
	for (int last = 0; !last && !s.bad;) {
		last = (int)inf_bits(&s, 1);
		unsigned type = inf_bits(&s, 2);
		if (s.bad || type == 3)
			return 0;
		if (type == 0) { /* stored: from the next whole byte */
			s.bits = 0, s.nbits = 0;
			if (s.n - s.at < 4)
				return 0;
			unsigned l = s.in[s.at] | (unsigned)s.in[s.at + 1] << 8, c = s.in[s.at + 2] | (unsigned)s.in[s.at + 3] << 8;
			s.at += 4;
			if (l != (~c & 0xFFFF) || l > s.n - s.at || l > s.cap - s.len)
				return 0;
			for (unsigned i = 0; i < l; i++)
				s.out[s.len + i] = s.in[s.at + i];
			s.at += l, s.len += l;
			continue;
		}
		if (type == 1) {
			for (int i = 0; i < 288; i++)
				len[i] = (unsigned char)(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
			inf_build(&lit, len, 288);
			for (int i = 0; i < 30; i++)
				len[i] = 5;
			inf_build(&dst, len, 30);
		} else {
			static const unsigned char order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			int nlen = (int)inf_bits(&s, 5) + 257, ndist = (int)inf_bits(&s, 5) + 1, ncode = (int)inf_bits(&s, 4) + 4, i = 0;
			if (s.bad || nlen > 286 || ndist > 30)
				return 0;
			for (i = 0; i < 19; i++)
				len[i] = 0;
			for (i = 0; i < ncode; i++)
				len[order[i]] = (unsigned char)inf_bits(&s, 3);
			if (s.bad || inf_build(&lit, len, 19) != 0)
				return 0;
			for (i = 0; i < nlen + ndist;) {
				int v = inf_symbol(&s, &lit), rep;
				unsigned char l = 0;
				if (v < 0)
					return 0;
				if (v < 16) {
					len[i++] = (unsigned char)v;
					continue;
				}
				if (v == 16) {
					if (!i)
						return 0;
					l = len[i - 1];
					rep = 3 + (int)inf_bits(&s, 2);
				} else
					rep = v == 17 ? 3 + (int)inf_bits(&s, 3) : 11 + (int)inf_bits(&s, 7);
				if (s.bad || i + rep > nlen + ndist)
					return 0;
				while (rep--)
					len[i++] = l;
			}
			if (!len[256]) /* no end of block */
				return 0;
			/* incomplete codes only in the one form zlib allows: a single code of one bit */
			int r = inf_build(&lit, len, nlen);
			if (r < 0 || (r > 0 && nlen - lit.count[0] != 1))
				return 0;
			r = inf_build(&dst, len + nlen, ndist);
			if (r < 0 || (r > 0 && ndist - dst.count[0] != 1))
				return 0;
		}
		inf_codes(&s, &lit, &dst);
	}
	return !s.bad && s.len == outn;
}

#pragma clang attribute pop
