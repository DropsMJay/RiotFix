/*
 * RiotVertexShader - the vertex shaders the game creates: measured, and the fog line of them rewritten
 *
 * Licence: MIT
 */
#ifndef RiotVertexShaderHeader
#define RiotVertexShaderHeader

/* The vertex shader constant the rewritten fog line reads its two projection factors from: S * (1 / x scale, 1 / y scale,
 * 0, 1) of the projection (S as in RiotVertexShader.c: 1 for linear). Measured in the 1024 shaders of 0.6.36m's log: no shader of the game reads c60 (c52 is read,
 * c53 and c60 to c79 are not). Whoever asks for the radial fog keeps this register up to date (RiotFog does). */
#define RiotRadialFogConstant 60

/* Reads [Debug] LogVertexShaders from RiotFix.ini. When it is on, every vertex shader the game hands to
 * IDirect3DDevice9::CreateVertexShader is walked and counted (how many, when, what they write to the fog output, which
 * registers they use), and a summary goes to the log after 120, 600 and 3000 frames. Changes nothing by itself. */
void RiotVertexShaderApply(void);

/* Asks for the game's fog to be computed from the distance to the camera instead of the depth. Mode: 0 linear (the game's
 * own ramp), 1 exp, 2 exp2. Call it before RiotVertexShaderApply. From then on every vertex shader the game creates that
 * has the game's fog line (mad oFog, -r0.z, c50.z, c50.w) is created with 5 (linear), 6 (exp) or 4 (exp2) instructions in
 * its place, which need 4, 5 or 3 more of the shader's 128 slots, r9, and RiotRadialFogConstant. A shader that does not
 * fit, or that Direct3D refuses, is created as the game made it, so it keeps the depth fog. The log says how many of each.
 * What c60 must hold for each mode is written above the instructions in RiotVertexShader.c; RiotFog keeps it. */
void RiotVertexShaderRadialFog(int Mode);

#endif
