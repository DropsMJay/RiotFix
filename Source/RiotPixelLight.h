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

#endif
