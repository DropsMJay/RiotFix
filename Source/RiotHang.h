/*
 * RiotHang - finds out what the game was doing while it did not draw
 *
 * 0.6.70af, test. A watchdog thread counts the game's Present calls. When none arrives for [Debug] iHangSeconds seconds (default 3, 0 = off) it writes
 * "[hang]" lines to RiotFix.log: for every thread of the process, where it is stopped (module + offset), where it was started, how much processor time it
 * used since the last dump (busy or waiting), and the return addresses found on its stack, so a deadlock (two threads each waiting for what the other holds),
 * a long file read and a busy loop can be told apart. It repeats while the game stays stuck, says when the frames come back and how long it took.
 * 0.6.70ai: in The Suffering it also writes "[loader]" lines each time the resource loader drops a request (error code, request, resource, caller).
 * It only looks: a thread is stopped for the time of reading its registers and 2 KB of its stack, and nothing is changed.
 *
 * Licence: MIT
 */
#ifndef RiotHangHeader
#define RiotHangHeader

/* Reads [Debug] iHangSeconds and starts the watchdog. Call it before the game creates its device. */
void RiotHangApply(void);

#endif
