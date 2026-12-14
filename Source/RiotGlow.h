/*
 * RiotGlow - the game's glow: off, on the whole scene, or turned down
 *
 * Licence: MIT
 */
#ifndef RiotGlowHeader
#define RiotGlowHeader

/* Reads [AdvancedVideo] iGlow and fGlowIntensity, and [Debug] iLogGlow, from RiotFix.ini and watches the call that draws the
 * game's glow (The Suffering only for now). iGlow 1 and fGlowIntensity 1.0 are the game's own and install nothing, unless
 * iLogGlow asks for the measurement. See the top of RiotGlow.c for what was measured. */
void RiotGlowApply(void);

#endif
