/* The flashlight's depth map (The Suffering): what the flashlight sees, drawn into a texture each frame. Step 1 of its shadows. */
#ifndef RiotFlashlightShadowHeader
#define RiotFlashlightShadowHeader

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Reads [Debug] ShadowMap and keeps the device. Call once the device exists. */
void RiotFlashlightShadowStart(void *Device);

/* 1 when [Debug] ShadowMap is on. */
int RiotFlashlightShadowWanted(void);
float RiotFlashlightShadowHalfAngle(void);   /* 0.6.67f: fFlashlightShadowAngle as it is now, in degrees */

/* 1 while this module is drawing: the watchers of the device must not take what it sets for the game's. */
int RiotFlashlightShadowBusy(void);
void RiotFlashlightShadowHold(int On);
int RiotFlashlightShadowDumping(void);   /* 0.6.51x: the frame being drawn is the one the F9 dump lists */
void RiotFlashlightShadowRecordCutout(void *D3D, int Indexed, unsigned long Type, int Base, unsigned MinIndex, unsigned Vertices, unsigned Start, unsigned Count, const float Own[][4], const float Mask[][4]);   /* 0.6.51y: the fence */

int RiotFlashlightShadowSpotPose(float Pose[6][4]);   /* 0.6.56r: the flashlight's pose from the last on-camera spot draw (this frame or the one before); 0 when there is none */

/* Records one flashlight draw the game is about to make: the buffers it uses, its arguments and the constants it has set (Constants[0..3] is the matrix,
 * Constants[Slot] to Constants[Slot + 2] the flashlight). Rewritten is 0 for a shader the flashlight pixel path leaves alone. Indexed is 0 for DrawPrimitive (then Start is the first vertex). */
void RiotFlashlightShadowRecord(void *Device, int Indexed, unsigned long Type, int Base, unsigned MinIndex, unsigned Vertices, unsigned Start, unsigned Count,
                                const float Constants[][4], int Slot, int Rewritten);

/* The next draw recorded is an occluder even when the game has blending on for it (0.6.51f: the cone's mask in Ties That Bind is drawn with blending, and it is the world). Call it just before RiotFlashlightShadowRecord. */
void RiotFlashlightShadowForceOccluder(void);
void RiotFlashlightShadowNoteConsumer(void *Device, int Base, unsigned Start, unsigned Count);   /* 0.6.51o: a draw of the object itself under the flashlight (measurement only) */

/* A flashlight draw whose vertex shader is not a plain transform (a skinned one): counted, not recorded. */
void RiotFlashlightShadowSkip(void);

/* For the flashlight pixel shader: binds last frame's depth map at sampler 15 and fills Out (24 floats, the shader's c8 to c13) from the flashlight given in the draw's object space.
 * Rows = c0 to c3 of the draw (16 floats): the lookup takes the camera's up from them, so every draw uses the same orientation whatever its model's axes.
 * Returns 0 when [AdvancedVideo] FlashlightDynamicShadow is off or no map is finished yet; Out then leaves everything lit. */
int RiotFlashlightShadowLookup(void *Device, const float *Rows, const float Light[3], const float Direction[3], float Falloff, float *Out);
int RiotFlashlightShadowLookupMask(void *Device, const float *Rows, const float Light[3], const float Direction[3], float Falloff, float *Out);   /* 0.6.51k: for a draw of the cone's mask */

/* 0.6.57a: what the beam pass (RiotVolumeFog.c) needs to ask the flashlight's depth map about a point of the air. Map is last frame's depth map (an IDirect3DTexture9, R32F, depth / Far).
 * Rows are the map's x, y and depth rows (the ones SpotLight.psh calls c8, c9 and c12) applied to the CAMERA'S clip coordinates (x, y, z, w) of the point, not to an object's: last frame's
 * flashlight matrix times the inverse of this frame's camera. u = 0.5 + 0.5 x / depth, v = 0.5 - 0.5 y / depth, and the point is lit when depth / Far - Bias / Far is not more than the map's.
 * Returns 0 while there is no map yet or no camera or pose is known for this frame. */
typedef struct { void *Map; float Rows[3][4]; float Far, Bias; float Colour[3]; int ColourKnown; } RiotFlashlightBeamView;   /* Colour: the spot block's colour (c(slot + 2)) of the last flashlight draw, as the game sets it (0.6.57c) */
void RiotFlashlightShadowNoteColour(const float Colour[4]);   /* 0.6.57c: called with the spot block's colour wherever a spot draw is recorded */
int RiotFlashlightShadowBeam(RiotFlashlightBeamView *Out);

/* Before Present: draws the recorded draws into the depth map, shows the map in a corner of the screen and forgets the record. */
/* [AdvancedVideo] FlashlightShadowFilter: 0 = one read of the map (SpotLight.psh), 1 = 2 x 2 texels (smooth), 2 = 4 x 4 texels (soft), 3 = PCSS (4 x 4 with a spread that follows the blocker's distance; 0.6.71). RiotPixelLight asks, makes that shader, and says which it got. */
int RiotFlashlightShadowFilterWanted(void);
void RiotFlashlightShadowFilterUsed(int Filter);
void RiotFlashlightShadowMaskFilterUsed(int Filter);   /* 0.6.71: the filter the cone's mask really runs, which decides the constants its draws get */

/* 0.6.76a, the near cascade ([AdvancedVideo] iFlashlightShadowCascade): a second depth map seen through a narrower angle, drawn with the same draws and read by the shaders with "Near" in their name
 * (sampler 14). CascadeWanted: the key is on and the maps could be made. CascadeUsed: the flashlight's shader (Class 0) or the mask's (Class 1) that really runs knows the near map. Cascade: after a lookup
 * that found a map, binds the near map and gives the four numbers the Near shaders read (c6.z, c6.w, c7.z, c7.w in the flashlight's; c3 in the mask's); 0 when the full map alone is read. */
int RiotFlashlightShadowCascadeWanted(void);
void RiotFlashlightShadowCascadeUsed(int Class, int On);
int RiotFlashlightShadowCascade(void *Device, int Class, float Out[4]);

void RiotFlashlightShadowEndFrame(void *Device, unsigned Frame);

/* Before the device is reset: gives back what lives in the default pool. */
void RiotFlashlightShadowRelease(void);

/* 0.6.67l: the window's page "Flashlight shadow" (RiotGuiBridge.cpp). The page calls Watch every frame it is on screen; only then are the draws the map is given counted by shape. List fills
 * Out, nearest first (those with their origin behind the camera before the others), from the last frame that had draws, and says which frame that was. Fate: d drawn into the map, a admitted
 * with its alpha, o another camera, b blended and left out, s left out by a skip. LeaveOut adds or removes a shape from the same table [Debug] ShadowMapSkipShapes fills (at once, no restart);
 * FromIni reads that table from the file again; Line writes the line to put in RiotFix.ini to keep it. */
typedef struct { int Class, LeftOut; unsigned Vertices, Primitives, Draws, Fate[5]; double Nearest; unsigned Behind; } RiotShadowShape;
void RiotFlashlightShadowShapesWatch(void);
void RiotFlashlightShadowShapeFreeze(int On);
int RiotFlashlightShadowShapeList(RiotShadowShape *Out, int Room, unsigned *Frame);
void RiotFlashlightShadowShapeLeaveOut(unsigned Vertices, unsigned Primitives, int Out);
void RiotFlashlightShadowShapesFromIni(void);
int RiotFlashlightShadowShapeLine(char *Out, size_t Size);

/* 0.6.67m: where the light is seen from the camera of the last on-screen draw (Class 0 spot, 1 mask): in game units ahead of the camera, to its right and up, and the same for the cone's apex
 * moved by the learned back-off (what the lookup uses); the light's depth w, its aim in degrees from the view's forward, the fall-off. */
typedef struct { int Have, ApexMoved; unsigned Frame; double Along, Side, Up, MovedAlong, MovedSide, MovedUp, Distance, LightW, Angle, Falloff, UnitsPerMetre; } RiotShadowPose;
int RiotFlashlightShadowPoseInfo(int Class, RiotShadowPose *Out);
/* Solo: only the given shape is drawn into the map (On 0 = every shape again). */
void RiotFlashlightShadowSolo(int On, int Class, unsigned Vertices, unsigned Primitives);
int RiotFlashlightShadowSoloGet(int *Class, unsigned *Vertices, unsigned *Primitives);
/* 0.6.67n: the lights behind the draws of the last frame the page saw (each told by its place in the camera's own axes) and solo for one of them. */
typedef struct { int Class, Solo; double Along, Side, Up, Distance, Angle; unsigned Draws, Fate[5]; } RiotShadowLight;
int RiotFlashlightShadowLightList(RiotShadowLight *Out, int Room);
void RiotFlashlightShadowSoloLight(int On, int Class, double Along, double Side, double Up);
double RiotFlashlightShadowUnitsPerMetre(void);
/* The side in pixels of the map shown in the corner (128 to 1000). */
void RiotFlashlightShadowNear(float Metres);
float RiotFlashlightShadowNearGet(void);
void RiotFlashlightShadowViewSize(int Pixels);
int RiotFlashlightShadowViewSizeGet(void);
/* Writes the page's table, the poses, the solo and the skip line to the log. */
void RiotFlashlightShadowWriteLog(const char *Why);
/* RiotPixelLight.c: what the mask of the cone shows (0 normal, 1 the shadow alone, 2 the shadow upside down); needs FlashlightWorldShadow=1, Available says whether it is on. */
void RiotPixelLightMaskViewSet(int View);
int RiotPixelLightMaskViewGet(int *Available);

#ifdef __cplusplus
}
#endif

#endif
