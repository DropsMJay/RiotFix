/*
 * RiotShadowSoft - soft shadows: a blur of the shadow texture
 *
 * The game's shadow is a flat two-colour silhouette drawn into a texture (measured with RiotShadowTrace in 0.6.37a: only
 * 0x000000 and 0x7E7E7E, no pixel in between) and the receivers subtract it from the scene. The edge is as hard as the
 * texture is small. This blurs the texture when the game has finished drawing it, with the fixed-function pipeline only.
 *
 * Licence: MIT
 */
#ifndef RiotShadowSoftHeader
#define RiotShadowSoftHeader

/* Reads [AdvancedVideo] SoftShadows and SoftTaps. Call it after RiotRenderingApply has read its own. */
void RiotShadowSoftApply(void);

/* 1 when [AdvancedVideo] SoftShadows is above 0, which is when RiotRendering has to watch the game's render-to-texture end. */
int RiotShadowSoftWanted(void);

/* Same contract as RiotShadowTraceBegin / RiotShadowTraceEnd: Texture is the game's texture object, Device the
 * IDirect3DDevice9. End is called while the shadow texture is still the device's render target, and leaves it so. */
void RiotShadowSoftBegin(void *Texture);
void RiotShadowSoftEnd(void *Device);

#endif
