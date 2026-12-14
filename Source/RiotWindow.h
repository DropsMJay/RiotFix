/*
 * RiotWindow - the game's window: borders, title, cursor and what happens when it loses the focus
 *
 * Licence: MIT
 */
#ifndef RiotWindowHeader
#define RiotWindowHeader

#include "RiotCore.h"

/* Reads the window settings of [Video] and [General] from RiotFix.ini and applies the fixes to CurrentGame. */
void RiotWindowApply(void);

#endif
