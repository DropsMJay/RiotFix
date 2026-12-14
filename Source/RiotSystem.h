/*
 * RiotSystem - small fixes around Windows: debug output, registry flushes, DirectPlay check, free disk space
 *
 * Licence: MIT
 */
#ifndef RiotSystemHeader
#define RiotSystemHeader



/* Reads [General] from RiotFix.ini and applies the fixes. Must run from DllMain (the DirectPlay check runs in the
   executable's static constructors). */
void RiotSystemApply(void);
/* Logs what the fixes did during the session (called when the game closes). */
void RiotSystemReport(void);

/* ---------------------------------------------------------------- Threads, locks and frame timing (was RiotTiming.h) */
/* Reads [Video] MaxFrameRate and [General] FixLoadingDeadlock from RiotFix.ini and applies the fixes to CurrentGame. */
void RiotTimingApply(void);

/* Functions run once per frame, before the game's frame function (registered before RiotTimingApply runs). */
typedef void (*RiotFrameCallback)(void);
void RiotTimingOnFrame(RiotFrameCallback Callback);

#endif
