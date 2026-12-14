/*
 * RiotFog - the game's fog, watched and changed
 *
 * Licence: MIT
 */
#ifndef RiotFogHeader
#define RiotFogHeader

/* Reads [Fog] (Distance, Ramp, Scale, Colour, Mode, Type) and [Debug] LogFog and FogOff from RiotFix.ini, and watches the
 * game's Direct3D 9 device for them. With none of them set it does nothing. LogFog writes to the log the fog states the
 * game sets and the writes it makes to the vertex shader constants c50 and c51; FogOff=1 keeps the game's fog off, as a
 * test. */
void RiotFogApply(void);

#endif
