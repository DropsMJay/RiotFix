/*
 * RiotFiles - which files the game opens (diagnostic)
 *
 * DRAFT (not compiled, not tried in play). Changes nothing the game sees: it only writes what it watches to the log.
 *
 * Licence: MIT
 */
#ifndef RiotFilesHeader
#define RiotFilesHeader

/* [Debug] LogFiles=1: every file the game opens (and how it is read) is written to RiotFix.log. */
void RiotFilesApply(void);

#endif
