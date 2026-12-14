/*
 * RiotAnisotropic - anisotropic texture filtering for the game's device (0.6.64a)
 *
 * Licence: MIT
 */
#ifndef RiotAnisotropicHeader
#define RiotAnisotropicHeader

/* Reads [AdvancedVideo] iAnisotropicFiltering from RiotFix.ini: 0 or absent = nothing is done, 2 to 16 = the degree asked for (the card's own most is the limit).
 * The game's textures that are drawn with linear filtering and have mip levels are drawn with anisotropic filtering instead. */
void RiotAnisotropicApply(void);

#endif
