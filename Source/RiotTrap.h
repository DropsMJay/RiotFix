/*
 * RiotTrap - who writes the game's display size and flags (diagnostic)
 *
 * DRAFT (not compiled, not tried in play). Changes nothing the game sees: it only writes to the log.
 *
 * Licence: MIT
 */
#ifndef RiotTrapHeader
#define RiotTrapHeader

/* [Debug] WatchSize=1: every write to the game's display width and display flags is logged, with the address of the writing
 * instruction and the top of the stack (the page that holds it is made read-only and each write is stepped over).
 * The Suffering only. */
void RiotTrapApply(void);

#endif
