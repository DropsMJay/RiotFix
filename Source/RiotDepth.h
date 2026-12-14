/*
 * RiotDepth - what the game's depth buffer is, and whether Direct3D could give it to us as a texture
 *
 * A measurement (0.6.54a, [Debug] iLogDepth) and, since 0.6.54b, a test ([Debug] iDepthTest) that swaps the depth buffer for an INTZ texture and shows it. Volumetric fog, soft particles, ambient occlusion and the
 * water's refraction all need the scene's depth as a texture, which Direct3D 9 only gives for the vendor formats
 * INTZ, DF24 and DF16 (and RAWZ). See the top of RiotDepth.c.
 *
 * Licence: MIT
 */
#ifndef RiotDepthHeader
#define RiotDepthHeader

/* Reads [Debug] iLogDepth and iDepthTest from RiotFix.ini; with either on it asks RiotDevice to call it back. */
void RiotDepthApply(void);

/* For a module that reads the depth: asks for the game's depth buffer to be an INTZ texture (call it before the game makes its device). Returns 1 when the device is watched. */
int RiotDepthRequire(void);

/* The IDirect3DTexture9 of that depth buffer, or NULL while there is none (not possible: anti-aliasing, a card without INTZ, or not made yet). Gone after a Reset: ask again every frame. */
void *RiotDepthTexture(void);

#endif
