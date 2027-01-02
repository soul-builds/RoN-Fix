/* Problem reports ("Report a problem"): are they out? 1 since IRoN 2.5.5 (the server takes them since 29 December 2026). 0 = nothing of it shows anywhere: no button and no question in
 * the game (reportmenu.c), no button and no window in the Start menu app, no question at Restore (setup/report.c). A player switches off
 * what is in the game with [report] Enabled=0 in ronfix.ini; the button in the Start menu app stays. */
#ifndef REPORT_SHIPPED
#define REPORT_SHIPPED 1
#endif
