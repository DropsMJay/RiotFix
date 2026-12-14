/*
 * RiotDrawCensus - how the game's draws are made, counted (0.6.55a, [Debug] iLogDraws). A measurement; it changes nothing.
 * Soft particles, volumetric fog and the rest need to know which draws are the particles and where in the frame they are.
 */
#ifndef RiotDrawCensusHeader
#define RiotDrawCensusHeader

/* Reads [Debug] iLogDraws from RiotFix.ini; on, it asks RiotDevice to call it back. */
void RiotDrawCensusApply(void);

#endif
