/*
 * RiotWaterPlanar - the water's reflection by drawing the scene again, mirrored (0.6.62q)
 *
 * [Water] iReflection = 4. Screen-space reflection (RiotWaterReflection.c) can only show what is on the screen. This module shows the scene itself, mirrored about the water's plane:
 *   - right after each opaque indexed draw of the game whose vertex shader starts with "m4x4 r0, v0, c0" (a plain transform; skinned meshes are left out), the same draw is made again into a render
 *     target of ours with c0..c3 replaced by the matrix of the mirrored scene (the camera-space point P becomes P - 2 (n.P + h) n, the projection is kept), the culling reversed and a clip plane that
 *     keeps only what is above the water. It is made at once because the game's buffers are dynamic: replaying at the end of the frame read data of later draws (0.6.62s: shattered polygons).
 *     The plane is the one the last water draw gave (RiotDrawCensus.c works it out from the water's matrix rows), so the first frame of a water room has no reflection and a moving camera has one frame of error;
 *   - the water is then drawn once more, added, with a pixel shader that reads that target at the pixel's own place on the screen, times a Fresnel term and a strength.
 * It only runs while water was drawn in one of the last frames.
 *
 * Licence: MIT
 */
#ifndef RiotWaterPlanarHeader
#define RiotWaterPlanarHeader

#include "RiotWaterReflection.h"

/* Called once by RiotWaterReflectionApply when the mode is 4. */
void RiotWaterPlanarApply(void);

/* Every vertex shader the game makes (and RiotFix makes): tells which ones start with a plain transform. */
void RiotWaterPlanarNoteVertexShader(void *Shader, const unsigned long *Code);

/* 1 while a plane is known (water was drawn in one of the last 45 frames): the draws are mirrored while it is. */
int RiotWaterPlanarRecording(void);

/* An opaque indexed draw the game has just made (the state is still the draw's own). Constants is c0..c63 as set; Cull the game's D3DRS_CULLMODE (0xFFFFFFFF when it never set it), Surface the render target the game last set
 * (NULL when it never did). The draw is made again mirrored into the target of ours when it qualifies and a plane is known. */
void RiotWaterPlanarMirror(void *Device, unsigned long Type, int Base, unsigned Min, unsigned Vertices, unsigned Start, unsigned Primitives, void *VertexShader, const float Constants[][4], unsigned long Cull, void *Surface);

/* Right after the game's own draw of a water surface (the caller has already made sure it is one). */
void RiotWaterPlanarDraw(void *Device, const RiotReflectionDraw *Water);

#endif
