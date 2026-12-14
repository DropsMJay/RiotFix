/*
 * RiotLightTrace - the game's lights and pixel stage, measured
 *
 * A measurement only, off by default; it does not change the picture. See RiotLightTrace.c.
 *
 * Licence: MIT
 */
#ifndef RiotLightTraceHeader
#define RiotLightTraceHeader

/* Reads [Debug] LightDump and PixelDump from RiotFix.ini. LightDump = 1: the vertex shader constants the game writes for
 * its lights (c8 to c29, and c30) are watched at the device and summarised in the log once every 60 frames.
 * PixelDump = 1: the shaders, texture stages and draws are counted and summarised every 600 frames. Call it after
 * RiotFogApply and RiotVertexShaderApply, so that the hooks it puts on the device are the outer ones. */
void RiotLightTraceApply(void);

#endif
