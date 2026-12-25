/*
 * RiotRendering - shadows, level of detail and draw distance
 *
 * Licence: MIT
 */
#ifndef RiotRenderingHeader
#define RiotRenderingHeader



/* Reads the shadow, LOD and culling settings of [AdvancedVideo] from RiotFix.ini and applies them to CurrentGame. */
void RiotRenderingApply(void);

/* ---------------------------------------------------------------- Soft shadows (was RiotShadowSoft.h) */
/* Reads [AdvancedVideo] SoftShadows and SoftTaps. Call it after RiotRenderingApply has read its own. */
void RiotShadowSoftApply(void);

/* 1 when [AdvancedVideo] SoftShadows is above 0, which is when RiotRendering has to watch the game's render-to-texture end. */
int RiotShadowSoftWanted(void);

/* Same contract as RiotShadowTraceBegin / RiotShadowTraceEnd: Texture is the game's texture object, Device the
 * IDirect3DDevice9. End is called while the shadow texture is still the device's render target, and leaves it so. */
void RiotShadowSoftBegin(void *Texture);
void RiotShadowSoftEnd(void *Device);

/* ---------------------------------------------------------------- The game's shadows, measured (was RiotShadowTrace.h) */
/* Reads [Debug] ShadowDraws from RiotFix.ini. When it is 1 the draws made with the shadow receivers' vertex shader are
 * watched at the device and the states they are drawn with are written to the log. Call it after RiotVertexShaderApply. */
void RiotShadowTraceApply(void);

/* 1 when [Debug] ShadowDump is above 0, which is when RiotRendering has to watch the game's render-to-texture begin and
 * end and call the two functions below. */
int RiotShadowTraceDumpWanted(void);

/* The game begins to render into Texture (its own texture object, as RiotRendering's hook sees it) and is about to
 * leave it. End is called while the target is still the device's, so what the game drew can be read. Device is the
 * IDirect3DDevice9. Only the textures made for shadows (flags 0x480001) are looked at. */
void RiotShadowTraceBegin(void *Texture);
void RiotShadowTraceEnd(void *Device);
/* [Debug] ShadowDumpKey: called just before the soft-shadow blur, to write the texture as the game left it. */
void RiotShadowTraceBeforeBlur(void *Device);


#endif
