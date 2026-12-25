/* The glyphs IRoN adds to its copies of the game's fonts, written by tools/make-logo.py glyph: on-curve points only,
 * y up, cap height 1000, x from 0; outer contours clockwise. proxy/fontmark.c scales them to each font.
 *   U+E001: a Greek helmet, the mark behind names
 *   U+E002: ping bars, 1 of 3
 *   U+E003: ping bars, 2 of 3
 *   U+E004: ping bars, 3 of 3
 */
#define FM_NGLYPH 4
static const unsigned short fm_g_char[FM_NGLYPH] = {57345, 57346, 57347, 57348};
static const unsigned short fm_g_c0[FM_NGLYPH] = {0, 2, 5, 8};
static const unsigned short fm_g_nc[FM_NGLYPH] = {2, 3, 3, 3};
static const unsigned short fm_g_p0[FM_NGLYPH] = {0, 45, 57, 69};
static const unsigned short fm_g_np[FM_NGLYPH] = {45, 12, 12, 12};
static const short fm_g_w[FM_NGLYPH] = {933, 930, 930, 930};
static const unsigned short fm_g_ends[11] = {23, 44, 3, 7, 11, 3, 7, 11, 3, 7, 11}; /* last point of each contour, within its glyph */
static const short fm_g_xy[162] = {
	771, 668, 706, 749, 625, 806, 535, 833, 441, 829, 353, 794, 275, 731, 216, 645, 178, 542, 165, 430, 178, 318, 19, 273,
	0, 408, 10, 545, 48, 675, 113, 791, 200, 886, 304, 955, 420, 993, 540, 998, 658, 971, 767, 912, 860, 825, 933, 715,
	260, 430, 269, 508, 296, 580, 339, 642, 395, 690, 460, 720, 530, 730, 600, 720, 665, 690, 721, 642, 763, 580, 790, 508,
	800, 430, 810, 215, 715, 265, 710, 420, 510, 445, 610, 330, 620, 0, 460, 115, 295, 50, 0, 0, 0, 420, 230, 420,
	230, 0, 350, 0, 350, 130, 580, 130, 580, 0, 700, 0, 700, 130, 930, 130, 930, 0, 0, 0, 0, 420, 230, 420,
	230, 0, 350, 0, 350, 710, 580, 710, 580, 0, 700, 0, 700, 130, 930, 130, 930, 0, 0, 0, 0, 420, 230, 420,
	230, 0, 350, 0, 350, 710, 580, 710, 580, 0, 700, 0, 700, 1000, 930, 1000, 930, 0,
};
