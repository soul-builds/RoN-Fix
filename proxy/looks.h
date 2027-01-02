/* Which parts of the new look this IRoN offers. A part that is not good enough is left out here: 0, and nothing of it can be chosen or is
 * drawn, whatever stands in ronfix.ini. (The menus and the match screen are files of their own: without theirs they are not offered.) */
#define PART_BUILD 1 /* new buildings, those of the Ancient Age (gfxbuild.c) */
#define PART_UNITS 1 /* new figures, those of the Ancient Age (gfxunit.c) */

/* What was really drawn of the new look in this match, for the one line at its end (newlook.c, LOOKS match). Of the buildings and figures the most in one picture. */
struct looks_count { unsigned pics, land, build, build_own, unit, unit_own; };
static struct looks_count looks_now, looks_all;
static void looks_picture(void) /* the next picture of a match begins */
{
	looks_all.pics++, looks_all.land += looks_now.land;
#define LOOKS_MOST(x) looks_all.x = looks_now.x > looks_all.x ? looks_now.x : looks_all.x
	LOOKS_MOST(build), LOOKS_MOST(build_own), LOOKS_MOST(unit), LOOKS_MOST(unit_own);
	looks_now.land = looks_now.build = looks_now.build_own = looks_now.unit = looks_now.unit_own = 0;
}
