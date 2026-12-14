/*
 * RiotShadowTrace - the game's shadows, measured
 *
 * Two measurements, both off by default and neither changes the picture. See RiotShadowTrace.c for what each is for.
 *
 * Licence: MIT
 */
#ifndef RiotShadowTraceHeader
#define RiotShadowTraceHeader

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

#endif
