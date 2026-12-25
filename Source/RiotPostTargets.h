/*
 * RiotPostTargets - the two full-screen targets the end of the frame needs (Ties That Bind, 0.6.78d, a measurement and a test)
 *
 * Licence: MIT
 */
#ifndef RiotPostTargetsHeader
#define RiotPostTargetsHeader

/* Reads [Debug] iLogPostTargets and [Debug] iForcePostTargets from RiotFix.ini (Ties That Bind only; both default 0 = nothing is done).
 *   iLogPostTargets   1 = writes [post] lines: the game's flag DAT_00639EE8, the renderer object and its two post-process targets (+0x118 and +0x11C) at
 *                     the first frames and whenever one of them changes. It changes nothing.
 *   iForcePostTargets 1 = when the flag is 1 and the renderer has no target at +0x118, calls the game's own FUN_004A2150 once (it makes the two targets);
 *                     2 = the same, writing 1 into the flag first when it is 0. */
void RiotPostTargetsApply(void);

#endif
