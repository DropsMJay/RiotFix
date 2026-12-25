/*
 * RiotPixelLight - a pixel shader of RiotFix's own, for per-pixel lights
 *
 * Header of the module in RiotPixelLight.c.
 *
 * Licence: MIT
 */
#ifndef RiotPixelLightHeader
#define RiotPixelLightHeader

void RiotPixelLightApply(void);

/* 0.6.61l: [AdvancedVideo] fFlashlightLength, how many times farther than the game's the flashlight reaches (1 = the game's). The flashlight's depth map takes it too. */
float RiotFlashlightReachScale(void);

/* 0.6.70w: the id (package << 16 | resource) of the resource a texture was made from, 0 when unknown. Needs [AdvancedVideo] iPerPixelLightning=1 (the texture reader is watched with it). */
unsigned long RiotTextureIdOf(void *Texture);

#endif
