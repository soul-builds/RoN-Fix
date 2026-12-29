/* Problem reports ("Report a problem"): are they out? 0 = the server does not take them yet, so nothing of it shows anywhere: no button and no question in
 * the game (reportmenu.c), no button and no window in the Start menu app, no question at Restore (setup/report.c). A test version switches it on with
 * [report] Enabled=1 in ronfix.ini. 1, with Enabled=1 in release/ronfix.ini, once the server is up (reverse/problem-reports.md, section 2). */
#ifndef REPORT_SHIPPED
#define REPORT_SHIPPED 0
#endif
