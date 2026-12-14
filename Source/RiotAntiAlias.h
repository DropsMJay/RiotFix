/*
 * RiotAntiAlias - multisample anti-aliasing for the game's device
 *
 * Licence: MIT
 */
#ifndef RiotAntiAliasHeader
#define RiotAntiAliasHeader

/* Reads [AdvancedVideo] MSAA from RiotFix.ini: 0 or absent = nothing is done, 2 to 16 = that many samples (the most the
 * adapter offers up to it), game = the Anti-Aliasing choice of the game's configuration window (The Suffering only). It puts
 * the multisample type in the presentation parameters of CreateDevice and Reset, and keeps the render targets that have no
 * multisampling working with it. */
void RiotAntiAliasApply(void);

#endif
