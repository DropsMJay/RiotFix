/* The flashlight's depth map (The Suffering): what the flashlight sees, drawn into a texture each frame. Step 1 of its shadows. */
#ifndef RiotFlashlightShadowHeader
#define RiotFlashlightShadowHeader

/* Reads [Debug] ShadowMap and keeps the device. Call once the device exists. */
void RiotFlashlightShadowStart(void *Device);

/* 1 when [Debug] ShadowMap is on. */
int RiotFlashlightShadowWanted(void);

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
/* [AdvancedVideo] FlashlightShadowFilter: 0 = one read of the map (SpotLight.psh), 1 = 2 x 2 texels (smooth), 2 = 4 x 4 texels (soft). RiotPixelLight asks, makes that shader, and says which it got. */
int RiotFlashlightShadowFilterWanted(void);
void RiotFlashlightShadowFilterUsed(int Filter);

void RiotFlashlightShadowEndFrame(void *Device, unsigned Frame);

/* Before the device is reset: gives back what lives in the default pool. */
void RiotFlashlightShadowRelease(void);

#endif
