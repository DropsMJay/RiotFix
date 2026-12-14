/*
 * RiotWaterReflection - reflections on the water's surface (0.6.62l)
 *
 * The water is a flat square drawn after the opaque scene (RiotDrawCensus.c finds it: indexed, blended over, no depth write, flat and wide). For each such draw RiotDrawCensus hands over the
 * draw's matrix rows, the plane's normal in view space and the camera's height above the plane; this module replays the same geometry with a pixel shader of ours that walks the mirrored view
 * ray through the scene's depth (INTZ) and adds the scene's colour (a copy taken before the water) where the ray hits. See Tools/MakeWaterReflection.py.
 *
 * Licence: MIT
 */
#ifndef RiotWaterReflectionHeader
#define RiotWaterReflectionHeader

typedef struct {
    float Clip[16];            /* c0 to c3 of the water draw: the matrix rows */
    float Normal[3];           /* the plane's normal in view space (x right, y up, z forward), pointing up */
    float Height;              /* how far the camera is above the plane, in the game's units */
    unsigned long Type;        /* the draw's arguments */
    int Base;
    unsigned Min, Vertices, Start, Primitives;
} RiotReflectionDraw;

/* Reads [Water] iReflection (0 off, 1 on, 2 shows vis / found / Fresnel as red / green / blue, 3 shows where the rays hit, 4 planar: RiotWaterPlanar.c) and the sliders; with it on, asks for the depth texture and for the device to be watched. Returns the mode (0 = off). */
int RiotWaterReflectionApply(void);

/* The projection a clip matrix (c0..c3 of a draw) was made with: z = A w + B (B < 0), the lens scales Sx and Sy. 0 when the matrix is not one of the game's. */
int RiotWaterProjection(const float *M, float *A, float *B, float *Sx, float *Sy);
float RiotWaterReflectionStrength(void);   /* the live sliders, shared with the planar mode */
float RiotWaterReflectionBase(void);
float RiotWaterReflectionRipple(void);        /* the planar mode's ripple: how far the waves move the reading point, in editor units (0 = still) */
float RiotWaterReflectionRippleSpeed(void);

/* 1 when the mode is not 0. */
int RiotWaterReflectionWanted(void);

/* Call right after the game's own draw of a water surface. The caller must have the device's watchers ignore what this sets (RiotFlashlightShadowHold is used). */
void RiotWaterReflectionDraw(void *Device, const RiotReflectionDraw *Draw);

#endif
