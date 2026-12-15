/*
 * RiotVolumeFog - a fog worked out per pixel from the scene's depth, thicker low and far (0.6.56a)
 *
 * Licence: MIT
 */
#ifndef RiotVolumeFogHeader
#define RiotVolumeFogHeader

/* Reads [Fog] iVolumetric (0 off, 1 on, 2 shows only the fog), fVolumetricVisibility, fVolumetricFalloff, fVolumetricBase, sVolumetricColour and, when it is on, asks
 * for the INTZ depth texture and for a pass before the bloom. Call it after RiotBloomApply and before the game makes its device. */
void RiotVolumeFogApply(void);

/* 0.6.58a: a draw with point lights calls it with the vertex shader constants as the game set them (c0 to c3 are the clip matrix), the first register of each of Count point lights (position and
 * strength in it, the colour in the next one) so that the pass can draw their glow. A no-op unless [AdvancedVideo] fVolumetricLightning is on. */
void RiotVolumeFogNoteLights(const float (*Constants)[4], const int *Slots, int Count);

#endif
