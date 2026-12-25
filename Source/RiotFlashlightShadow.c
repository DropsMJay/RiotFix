/* The flashlight's depth map (The Suffering), step 1 of its shadows ([Debug] ShadowMap = 1, needs PerPixelLightning = 1; 2 = the same draws as the camera sees them, to check the recording alone; 3 and 4 = like 1 and 2 but each draw goes into the map at once instead of at the end of the frame).
 *
 * What it rests on (measured with [Debug] ShadowProbe, 0.6.43a to 0.6.43c): in a frame, every draw lit by the flashlight puts the light at the same
 * place on the screen, whatever its own object space. So for one reference draw R, whose matrix C_R (c0 to c3: clip = C_R * (position, 1)) is known, the
 * world is recovered from any clip position with inverse(C_R), up to R's object space, and the flashlight's own frame (its position and direction in
 * R's object space, taken from the constants R has) gives the flashlight's view and projection L. For another draw D with matrix C_D, the position in
 * the flashlight's clip space is  L * inverse(C_R) * C_D * (position, 1) : one matrix, built here with the CPU, uploaded as c0 to c3 of a vertex
 * shader of ours (Tools/Shaders/DepthVertex.vsh) that does what the game's own shaders do first (m4x4 r0, v0, c0).
 * The pixel shader writes the distance along the flashlight divided by its reach into an R32F texture; a depth buffer of ours keeps the nearest.
 * Only draws whose vertex shader starts with that plain transform are recorded; skinned ones (characters) are counted and left out.
 * Debug view: the map is drawn in the top left corner of the screen (white = near the flashlight, black = nothing drawn).
 */
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "RiotCore.h"
#include "RiotFlashlightShadow.h"
#include "RiotPixelLight.h"
#include "RiotLive.h"
#include "RiotPixelShaderData.h"
#include <d3d9.h>

#define LookupSampler 15
#define NearSampler 14   /* 0.6.76a */
enum { MostDraws = 400, MostLogLines = 40 };
static float NearCut = 1.0f;   /* 0.6.67s: [Debug] fShadowMapNear, metres: what is closer to the light than this is not in the map (0 = the plane's own Far / 60; 0.6.67t: default 1) */
static int ViewSize = 320;   /* 0.6.67m: the side in pixels of the map shown in the corner (the window's page changes it) */
static int MapSize = 1024;                /* 0.6.61r: [AdvancedVideo] iDynamicShadowsResolution (0.6.67b, was iFlashlightShadowSize), the side of the flashlight's depth map in texels, 256 to 2048; read once at start-up (was fixed at 1024) */
static float HalfAngle = 40.0f;           /* 0.6.61r: [AdvancedVideo] fFlashlightShadowAngle, the half angle in degrees the map covers (live; was fixed at 40) */

typedef struct RecordedTag {
    IDirect3DVertexBuffer9 *Vertices;
    IDirect3DIndexBuffer9 *Indices;
    IDirect3DVertexDeclaration9 *Declaration;
    UINT Offset, Stride, MinIndex, NumVertices, Start, Count;
    INT Base;
    DWORD Type;
    int Indexed, Forced;            /* Forced: an occluder even though the game blends it (the cone's mask, 0.6.51f) */
    int Cutout;                     /* 0.6.56u: a cut-out draw (the fence) given a pose from elsewhere: it does not tell the world's pose, the camera or the cone's apex */
    double Matrix[4][4];            /* c0 to c3 of the draw, row by row */
    double Light[3], Direction[3], Falloff;   /* the flashlight in this draw's object space */
} Recorded;

/* Direct3D 9 sets the x87 unit of the thread that creates the device to single precision (24-bit mantissa) unless the device is made with D3DCREATE_FPU_PRESERVE, which the game does not
 * ask for. The matrices here hold world coordinates around a million, so the inverse of a camera matrix and its product with the matrix itself came out with errors of up to 2000 units
 * (0.6.45l: "the transform to world differs from the identity by at most 2.05e+03" for a draw whose matrix was bit for bit the camera's) and the lookup read the map at the wrong place in some
 * frames. Everything in this file that works in doubles runs with the precision raised to 53 bits and put back after. */
static int FpuLogged;
static unsigned FpuRaise(void) {
    const unsigned Old = _controlfp(0, 0) & _MCW_PC;
    if (!FpuLogged) { FpuLogged = 1; Log("[shadowmap] x87 precision control when the first flashlight draw arrived: %s", Old == _PC_24 ? "24 bits (single)" : Old == _PC_53 ? "53 bits (double)" : "64 bits (extended)"); }
    _controlfp(_PC_53, _MCW_PC);
    return Old;
}
static void FpuRestore(unsigned Old) { _controlfp(Old, _MCW_PC); }

static void ReplayInline(const Recorded *R);
static void ReadSkipSizes(void);
static void ReadSkipDraws(void);
static void ReadSkipShapes(void);
static int AlphaCut = 1;   /* [Debug] ShadowMapAlphaCut (0.6.51p) */
static int BlendedRef = 0, BlendedLetIn;   /* [AdvancedVideo] FlashlightShadowBlendedRef (0.6.56v as [Debug] ShadowMapBlendedRef; 0.6.56y: moved, default 2): 0 = a blended draw is never an occluder; N = one whose alpha test is "greater" with a reference of N or more, and whose texture is held, is drawn with its alpha */
static float AimLimit = 15.0f, LightRange = 5.0f;   /* 0.6.67p: [Debug] fShadowMapLightRange, metres */   /* 0.6.67o: [Debug] fShadowMapAimLimit, see ReplayInlineWork */
static unsigned AimRejected[2], AimRejectedLookups;
static float SpotPose[6][4];   /* 0.6.56r: the last spot draw seen for the flashlight's own camera: matrix (0 to 3), apex (4), direction with the fall-off in w (5), in that draw's object space */
static unsigned SpotPoseFrame;
static int SpotPoseHave;
static void ReplayInlineWork(const Recorded *R);
static int Wanted, Mode, Busy, Failed;
static IDirect3DDevice9 *Device;
static Recorded Draws[MostDraws];
static unsigned DrawCount, Skipped, Overflow, LeftAlone, LogLines, FramesShown, DynamicVertices, DynamicIndices, Inlined, InlinedLeftAlone;
static int InlineCleared, ForceNext;
/* Two maps: this frame's draws go into MapTexture[Cur] while the pixel shaders read the other, the one the previous frame finished (Complete once there is one). */
static IDirect3DTexture9 *MapTexture[2];
static IDirect3DSurface9 *MapSurface[2], *DepthSurface;
/* 0.6.76a, the near cascade ([AdvancedVideo] iFlashlightShadowCascade): a second pair of maps seen through a narrower angle (the same apex, the clip x and y times NearScale), drawn with the
 * same draws; the pixel shaders read it (sampler 14) where a pixel falls inside it and the full one (sampler 15) elsewhere. CascadeUsed: the shader of the flashlight (0) and of the mask (1)
 * that RiotPixelLight really runs knows the near map. */
static IDirect3DTexture9 *NearTexture[2];
static IDirect3DSurface9 *NearSurface[2], *NearDepth;
static int Cascade, CascadeUsed[2];
static float NearAngle = 15.0f, NearLimit = 0.92f;   /* NearLimit: up to this share of the near map's width it is read (0.6.76b: live) */
static float BlendedRefLive;   /* 0.6.76b: BlendedRef as the window's slider holds it */
/* How many times finer the near map is: the full map's tan(half angle) over the near one's, at least 1.25 (a near map as wide as the full one is no use) and at most 8. */
static double NearScaleNow(void) {
    const double Rad = 3.14159265358979 / 180.0;
    double K = tan((double)HalfAngle * Rad) / tan((double)NearAngle * Rad);
    if (!(K >= 1.25)) K = 1.25;
    if (K > 8.0) K = 8.0;
    return K;
}
static int Cur, Complete, Lookup, ShowCorner;
static int ProbeWanted;   /* 0.6.61m: [Debug] iShadowProbe. The probe reads the vertices of some draws every 300 frames and cost a hitch of about 30 ms each time, in play */
static float LookupBias = 100.0f;
static unsigned Blended, LookupDraws, OffCamera, OffLookups, NoUp, UpNear, UpMid, UpFar, DrawLogsLeft, FramesLogged;
static unsigned PreviousPoseDraws, NoCameraDraws, MaskDraws, OffMask;   /* 0.6.51g: the cone's mask draws of a frame, and those kept out for another camera */
static int FilterUsed, MaskFilterUsed;   /* 0 to 4: the shader the flashlight really runs, and the one the cone's mask runs (3 = PCSS, 0.6.71; 4 = rotated 16-tap disc, 0.6.75a) */
static float PcssLightSize = 0.08f, PcssSearch = 12.0f;   /* 0.6.71: [AdvancedVideo] fFlashlightPcssLightSize (metres) and fFlashlightPcssSearch (texels, half the width of the blocker search) */
static float LookupSlope = 1.0f;
static float GrazingCosine = 0.2f;   /* 0.6.61p: [AdvancedVideo] fShadowGrazing, the smallest cosine the slope term uses (c11.w); it was always 0.2 */
static float SlopePercent = 100.0f;   /* 0.6.61n: [AdvancedVideo] iShadowSlope as the window sets it; LookupSlope is the same as a fraction */
static float FilterSpread = 1.0f;   /* 0.6.51z: texels between the taps of the soft (4 x 4) shadow filter, 1 = as before */   /* texels of depth slope allowed, see SpotLight.psh */
static IDirect3DVertexShader9 *DepthVertex, *DepthVertexCut;
static IDirect3DPixelShader9 *DepthPixel, *ViewPixel, *DepthPixelCut;   /* the Cut pair (0.6.51p) also reads the object's texture and drops the pixels the game's alpha test drops */
static IDirect3DStateBlock9 *Block;

int RiotFlashlightShadowWanted(void) { return Wanted; }
float RiotFlashlightShadowHalfAngle(void) { return HalfAngle; }   /* 0.6.67f: the half angle in degrees the depth map covers, for the light wireframe */
int RiotFlashlightShadowFilterWanted(void) {
    const int Filter = IniInt("AdvancedVideo", "FlashlightShadowFilter", 1);   /* 0.6.56y: 1 (2 x 2 texels weighted) by default, was 2 (4 x 4) */
    return Filter < 0 ? 0 : Filter > 4 ? 4 : Filter;
}
void RiotFlashlightShadowFilterUsed(int Filter) { FilterUsed = Filter; }
void RiotFlashlightShadowMaskFilterUsed(int Filter) { MaskFilterUsed = Filter; }
int RiotFlashlightShadowCascadeWanted(void) { return Cascade; }   /* 0.6.76a */
void RiotFlashlightShadowCascadeUsed(int Class, int On) { if (Class == 0 || Class == 1) CascadeUsed[Class] = On; }
static int Held;
int RiotFlashlightShadowBusy(void) { return Busy || Held; }
void RiotFlashlightShadowHold(int On) { Held = On; }   /* another module is drawing on the device (the bloom): the watchers leave the states alone */

void RiotFlashlightShadowStart(void *D3D) {
    Device = (IDirect3DDevice9 *)D3D;
    Mode = IniInt("Debug", "ShadowMap", 0);
    Lookup = IniInt("AdvancedVideo", "FlashlightDynamicShadow", 0);
    LookupBias = (float)IniInt("AdvancedVideo", "ShadowBias", 400);
    SlopePercent = (float)IniInt("AdvancedVideo", "ShadowSlope", 100);
    GrazingCosine = IniFloat("AdvancedVideo", "ShadowGrazing", 0.2f);
    MapSize = IniInt("AdvancedVideo", "DynamicShadowsResolution", 1024);   /* 0.6.67b: one key for the characters' shadow textures and this map (was FlashlightShadowSize) */
    if (MapSize < 256) MapSize = 256;
    if (MapSize > 2048) MapSize = 2048;
    NearCut = IniFloat("Debug", "ShadowMapNear", 1.0f);
    if (!(NearCut >= 0.0f)) NearCut = 0.0f;
    if (NearCut > 0.0f) Log("[shadowmap] [Debug] ShadowMapNear=%.2f: what is closer than this many metres to the light is not in the depth map (a fence or a wall the character backs against)", (double)NearCut);
    AimLimit = IniFloat("Debug", "ShadowMapAimLimit", 15.0f);
    if (!(AimLimit >= 0.0f)) AimLimit = 0.0f;
    if (AimLimit > 0.0f) Log("[shadowmap] [Debug] ShadowMapAimLimit=%.1f: a draw whose light is aimed more than this many degrees off the camera's view is another light (a lamp or a searchlight), not the flashlight: it stays out of the map and reads no shadow from it (0 = every light counts)", (double)AimLimit);
    LightRange = IniFloat("Debug", "ShadowMapLightRange", 5.0f);
    if (!(LightRange >= 0.0f)) LightRange = 0.0f;
    if (LightRange > 0.0f) Log("[shadowmap] [Debug] ShadowMapLightRange=%.1f: a draw whose light is farther than this many metres from the camera is another light (a lamp, a searchlight), not the flashlight: left out of the map like ShadowMapAimLimit does (0 = any distance)", (double)LightRange);
    HalfAngle = IniFloat("AdvancedVideo", "FlashlightShadowAngle", 40.0f);
    if (!(HalfAngle >= 15.0f)) HalfAngle = 15.0f;
    if (HalfAngle > 80.0f) HalfAngle = 80.0f;
    Log("[shadowmap] flashlight depth map %dx%d, half angle %.1f degrees (iDynamicShadowsResolution, fFlashlightShadowAngle)", MapSize, MapSize, (double)HalfAngle);
    Cascade = IniInt("AdvancedVideo", "FlashlightShadowCascade", 0) != 0;   /* 0.6.76a */
    NearAngle = IniFloat("AdvancedVideo", "FlashlightShadowNearAngle", 15.0f);
    if (!(NearAngle >= 5.0f)) NearAngle = 5.0f;
    if (NearAngle > 80.0f) NearAngle = 80.0f;
    NearLimit = IniFloat("AdvancedVideo", "FlashlightShadowNearLimit", 0.92f);
    if (!(NearLimit >= 0.5f)) NearLimit = 0.5f;
    if (NearLimit > 1.0f) NearLimit = 1.0f;
    if (Cascade) Log("[shadowmap] [AdvancedVideo] FlashlightShadowCascade=1: a second depth map of %dx%d seen through a half angle of %.1f degrees (fFlashlightShadowNearAngle), %.2f times finer, read where a pixel falls inside it (filters 1, 2 and 4)", MapSize, MapSize, (double)NearAngle, NearScaleNow());
    if (!(GrazingCosine >= 0.01f)) GrazingCosine = 0.01f;
    if (GrazingCosine > 0.5f) GrazingCosine = 0.5f;
    LookupSlope = SlopePercent / 100.0f;
    FilterSpread = IniFloat("AdvancedVideo", "FlashlightShadowSpread", 2.0f);
    if (FilterSpread < 1.0f) FilterSpread = 1.0f;
    if (FilterSpread > 8.0f) FilterSpread = 8.0f;
    Log("[shadowmap] [AdvancedVideo] FlashlightShadowSpread=%.2f: texels between the taps of the soft (4 x 4) filter (FlashlightShadowFilter=2), or the radius of the rotated disc (FlashlightShadowFilter=4)", FilterSpread);
    PcssLightSize = IniFloat("AdvancedVideo", "FlashlightPcssLightSize", 0.08f);
    PcssSearch = IniFloat("AdvancedVideo", "FlashlightPcssSearch", 12.0f);
    if (!(PcssLightSize >= 0.0f)) PcssLightSize = 0.0f;
    if (PcssLightSize > 1.0f) PcssLightSize = 1.0f;
    if (!(PcssSearch >= 3.0f)) PcssSearch = 3.0f;
    if (PcssSearch > 48.0f) PcssSearch = 48.0f;
    if (RiotFlashlightShadowFilterWanted() == 3) Log("[shadowmap] [AdvancedVideo] FlashlightShadowFilter=3 (PCSS): light size %.3f m, blocker search %.1f texels each way (the widest penumbra is twice that)", (double)PcssLightSize, (double)PcssSearch);
    ShowCorner = Mode > 0;
    ProbeWanted = IniInt("Debug", "ShadowProbe", 0);
    ReadSkipSizes();
    ReadSkipDraws();
    ReadSkipShapes();
    AlphaCut = IniInt("Debug", "ShadowMapAlphaCut", 1) != 0;
    Log("[shadowmap] [Debug] ShadowMapAlphaCut=%d: the depth pass %s the game's alpha test on the object's texture", AlphaCut, AlphaCut ? "copies" : "does not copy");
    BlendedRef = IniInt("AdvancedVideo", "FlashlightShadowBlendedRef", 2);
    if (BlendedRef < 0) BlendedRef = 0;
    if (BlendedRef > 255) BlendedRef = 255;
    BlendedRefLive = (float)BlendedRef;
    if (Lookup) RiotLiveRegister("Flashlight", "Flashlight shadow: alpha-test reference from which a blended draw casts (0 = none)", "AdvancedVideo", "iFlashlightShadowBlendedRef", &BlendedRefLive, 0.0f, 255.0f, BlendedRefLive);   /* 0.6.76b */
    Log("[shadowmap] [AdvancedVideo] FlashlightShadowBlendedRef=%d: %s", BlendedRef, BlendedRef ? "a blended draw whose alpha test is greater with this reference or more, and whose texture the depth pass holds, is drawn into the map with its alpha (leaves, chain-link); the others stay out" : "every blended draw stays out of the map");
    if (Lookup) RiotLiveRegister("Flashlight", "Flashlight shadow map half angle (degrees it covers)", "AdvancedVideo", "fFlashlightShadowAngle", &HalfAngle, 15.0f, 80.0f, HalfAngle);   /* 0.6.61r */
    if (Lookup && Cascade) RiotLiveRegister("Flashlight", "Flashlight shadow near map half angle (degrees; the finer second map)", "AdvancedVideo", "fFlashlightShadowNearAngle", &NearAngle, 5.0f, 80.0f, NearAngle);   /* 0.6.76a */
    if (Lookup) RiotLiveRegister("Flashlight", "Flashlight shadow grazing limit (smallest cosine)", "AdvancedVideo", "fShadowGrazing", &GrazingCosine, 0.01f, 0.5f, GrazingCosine);   /* 0.6.61p */
    if (Lookup) RiotLiveRegister("Flashlight", "Flashlight shadow slope (% of a texel per unit of slope)", "AdvancedVideo", "iShadowSlope", &SlopePercent, 0.0f, 500.0f, SlopePercent);   /* 0.6.61n */
    if (Lookup) RiotLiveRegister("Flashlight", "Flashlight shadow filter spread (texels; filters 2 and 4)", "AdvancedVideo", "fFlashlightShadowSpread", &FilterSpread, 1.0f, 8.0f, FilterSpread);
    if (Lookup && Cascade) {   /* 0.6.76b */
        RiotLiveRegisterSwitch("Flashlight", "Flashlight near map on (the second, finer depth map)", "AdvancedVideo", "iFlashlightShadowCascade", &Cascade, Cascade);
        RiotLiveRegister("Flashlight", "Flashlight near map: share of its width that is read", "AdvancedVideo", "fFlashlightShadowNearLimit", &NearLimit, 0.5f, 1.0f, NearLimit);
    }
    if (Lookup) {   /* 0.6.71: PCSS; 0.6.76b: the sliders are there whatever the filter, they act when it is 3 */
        RiotLiveRegister("Flashlight", "PCSS light size (metres): bigger = softer penumbra", "AdvancedVideo", "fFlashlightPcssLightSize", &PcssLightSize, 0.0f, 1.0f, PcssLightSize);
        RiotLiveRegister("Flashlight", "PCSS search and widest penumbra (texels)", "AdvancedVideo", "fFlashlightPcssSearch", &PcssSearch, 3.0f, 48.0f, PcssSearch);
    }
    if (Lookup) RiotLiveRegister("Flashlight", "Flashlight shadow depth threshold (game units)", "AdvancedVideo", "iShadowBias", &LookupBias, 0.0f, 4096.0f, LookupBias);   /* 0.6.61l: raise it if a farther reach makes the surfaces shade themselves in stripes */
    if (Lookup) {
        if (Mode == 0) Mode = 3;
        if (Mode != 3) { Log("[shadowmap] [AdvancedVideo] FlashlightDynamicShadow=1 needs [Debug] ShadowMap=0 or 3 (the flashlight's view drawn at once): the lookup is off"); Lookup = 0; }
        else Log("[shadowmap] [AdvancedVideo] FlashlightDynamicShadow=1: the flashlight pixel shader looks up last frame's depth map (bias %.0f units plus %.0f%% of a texel per unit of slope)%s", LookupBias, LookupSlope * 100.0f, ShowCorner ? ", map shown in the corner" : "");
    }
    Wanted = Mode > 0;
    DrawLogsLeft = 24; FramesLogged = 1;
    if (Mode == 1) Log("[shadowmap] [Debug] ShadowMap=1: the flashlight's depth map (%dx%d, R32F) is drawn every frame and shown in the top left corner", MapSize, MapSize);
    if (Mode == 3) Log("[shadowmap] [Debug] ShadowMap=3: each flashlight draw is drawn into the depth map at once, as the flashlight sees it (no end-of-frame replay), shown in the top left corner");
    if (Mode == 7) Log("[shadowmap] [Debug] ShadowMap=7: only the game's state is read and put back by hand around each flashlight draw, nothing drawn");
    if (Mode == 5) Log("[shadowmap] [Debug] ShadowMap=5: like 4 but the draw call itself is left out (to tell what spoils the game's picture)");
    if (Mode == 6) Log("[shadowmap] [Debug] ShadowMap=6: only the state block's Capture and Apply around each flashlight draw, nothing drawn or set");
    if (Mode == 4) Log("[shadowmap] [Debug] ShadowMap=4: each flashlight draw is drawn into the map at once, as the CAMERA sees it, shown in the top left corner");
    if (Mode == 2) Log("[shadowmap] [Debug] ShadowMap=2: the recorded draws are replayed as the CAMERA sees them (no flashlight frame), shown in the top left corner");
}

static void Forget(void) {
    for (unsigned I = 0; I < DrawCount; I++) {
        if (Draws[I].Vertices) IDirect3DVertexBuffer9_Release(Draws[I].Vertices);
        if (Draws[I].Indices) IDirect3DIndexBuffer9_Release(Draws[I].Indices);
        if (Draws[I].Declaration) IDirect3DVertexDeclaration9_Release(Draws[I].Declaration);
    }
    memset(Draws, 0, sizeof(Recorded) * DrawCount);
    DrawCount = 0; Skipped = 0; Overflow = 0; LeftAlone = 0; DynamicVertices = 0; DynamicIndices = 0;
}

void RiotFlashlightShadowSkip(void) { Skipped++; }
static int CutoutNext;
void RiotFlashlightShadowForceOccluder(void) { ForceNext = 1; }

static void LearnApexBack(const struct RecordedTag *R);
static void MoveToApex(double Light[3], const double Direction[3]);

/* 0.6.51u (measurement): the mask draws have a stride of 12 in stream 0 (position only), so the texture coordinates the game's own draw reads are somewhere else. Logs the vertex declaration and the first four streams. */
static void LogLayout(IDirect3DDevice9 *Self, const char *What, unsigned Count) {
    IDirect3DVertexDeclaration9 *Declaration = NULL;
    char Line[512]; int At = 0;
    Line[0] = 0;
    if (SUCCEEDED(IDirect3DDevice9_GetVertexDeclaration(Self, &Declaration)) && Declaration) {
        D3DVERTEXELEMENT9 Element[MAXD3DDECLLENGTH + 1]; UINT N = 0;
        if (SUCCEEDED(IDirect3DVertexDeclaration9_GetDeclaration(Declaration, Element, &N)))
            for (UINT E = 0; E < N && Element[E].Stream != 0xFF && At < 380; E++)
                At += snprintf(Line + At, sizeof Line - (size_t)At, " [s%u +%u type %u usage %u/%u]", Element[E].Stream, Element[E].Offset, Element[E].Type, Element[E].Usage, Element[E].UsageIndex);
        IDirect3DVertexDeclaration9_Release(Declaration);
    } else snprintf(Line, sizeof Line, " (no declaration: FVF 0x%lX)", 0UL);
    char Streams[160]; int S2 = 0;
    for (UINT S = 0; S < 4; S++) {
        IDirect3DVertexBuffer9 *V = NULL; UINT Offset = 0, Stride = 0;
        if (SUCCEEDED(IDirect3DDevice9_GetStreamSource(Self, S, &V, &Offset, &Stride)) && V) { S2 += snprintf(Streams + S2, sizeof Streams - (size_t)S2, " s%u=%p/+%u/stride %u", S, (void *)V, Offset, Stride); IDirect3DVertexBuffer9_Release(V); }
    }
    if (!S2) Streams[0] = 0;
    Log("[layout] %s (%u primitives):%s;%s", What, Count, Line, Streams);
}
void RiotFlashlightShadowRecord(void *D3D, int Indexed, unsigned long Type, int Base, unsigned MinIndex, unsigned Vertices, unsigned Start, unsigned Count,
                                const float Constants[][4], int Slot, int Rewritten) {
    IDirect3DDevice9 *const Self = (IDirect3DDevice9 *)D3D;
    if (Busy || Failed) return;
    if (DrawCount >= MostDraws) { Overflow++; return; }
    Recorded *const R = &Draws[DrawCount];
    memset(R, 0, sizeof *R);
    if (FAILED(IDirect3DDevice9_GetStreamSource(Self, 0, &R->Vertices, &R->Offset, &R->Stride)) || !R->Vertices) { R->Vertices = NULL; return; }
    if (Indexed && (FAILED(IDirect3DDevice9_GetIndices(Self, &R->Indices)) || !R->Indices)) { IDirect3DVertexBuffer9_Release(R->Vertices); memset(R, 0, sizeof *R); return; }
    if (FAILED(IDirect3DDevice9_GetVertexDeclaration(Self, &R->Declaration)) || !R->Declaration) {
        IDirect3DVertexBuffer9_Release(R->Vertices); if (R->Indices) IDirect3DIndexBuffer9_Release(R->Indices); memset(R, 0, sizeof *R); return;
    }
    { static unsigned Logged; if (ForceNext && Logged < 8) { Logged++; LogLayout(Self, "mask draw", Count); } }
    R->Forced = ForceNext; ForceNext = 0;
    R->Cutout = CutoutNext; CutoutNext = 0;
    R->Indexed = Indexed; R->Type = (DWORD)Type; R->Base = Base; R->MinIndex = MinIndex; R->NumVertices = Vertices; R->Start = Start; R->Count = Count;
    for (int Row = 0; Row < 4; Row++) for (int Column = 0; Column < 4; Column++) R->Matrix[Row][Column] = Constants[Row][Column];
    for (int I = 0; I < 3; I++) { R->Light[I] = Constants[Slot][I]; R->Direction[I] = Constants[Slot + 1][I]; }
    R->Falloff = Constants[Slot + 1][3] / (RiotFlashlightReachScale() * RiotFlashlightReachScale());   /* 0.6.61l: the depth map reaches as far as the light */
    if (!R->Forced) { LearnApexBack(R); MoveToApex(R->Light, R->Direction); }   /* 0.6.51h: a spot block's light sits behind the cone's apex, see below */
    if (!Rewritten) LeftAlone++;
    {
        D3DVERTEXBUFFER_DESC VertexDesc; D3DINDEXBUFFER_DESC IndexDesc;
        if (SUCCEEDED(IDirect3DVertexBuffer9_GetDesc(R->Vertices, &VertexDesc)) && (VertexDesc.Usage & D3DUSAGE_DYNAMIC)) DynamicVertices++;
        if (R->Indices && SUCCEEDED(IDirect3DIndexBuffer9_GetDesc(R->Indices, &IndexDesc)) && (IndexDesc.Usage & D3DUSAGE_DYNAMIC)) DynamicIndices++;
    }
    if (Mode >= 3) {   /* drawn at once; the slot is not kept */
        ReplayInline(R);
        if (!Rewritten) InlinedLeftAlone++;
        IDirect3DVertexBuffer9_Release(R->Vertices);
        if (R->Indices) IDirect3DIndexBuffer9_Release(R->Indices);
        IDirect3DVertexDeclaration9_Release(R->Declaration);
        memset(R, 0, sizeof *R);
        return;
    }
    DrawCount++;
}

/* ================================================================ Small matrix helpers (row by row, doubles) */
typedef double Matrix[4][4];

static void Multiply(Matrix Out, Matrix A, Matrix B) {
    Matrix T;
    for (int I = 0; I < 4; I++) for (int J = 0; J < 4; J++) { double S = 0; for (int K = 0; K < 4; K++) S += A[I][K] * B[K][J]; T[I][J] = S; }
    memcpy(Out, T, sizeof T);
}

/* Gauss-Jordan with partial pivoting; 0 when the matrix cannot be inverted. */
static int Invert(Matrix Out, Matrix In) {
    double A[4][8];
    for (int I = 0; I < 4; I++) for (int J = 0; J < 8; J++) A[I][J] = J < 4 ? In[I][J] : (J - 4 == I ? 1.0 : 0.0);
    for (int C = 0; C < 4; C++) {
        int Best = C;
        for (int R = C + 1; R < 4; R++) if (fabs(A[R][C]) > fabs(A[Best][C])) Best = R;
        if (fabs(A[Best][C]) < 1e-18) return 0;
        if (Best != C) for (int J = 0; J < 8; J++) { double T = A[C][J]; A[C][J] = A[Best][J]; A[Best][J] = T; }
        const double Pivot = A[C][C];
        for (int J = 0; J < 8; J++) A[C][J] /= Pivot;
        for (int R = 0; R < 4; R++) if (R != C) { const double F = A[R][C]; for (int J = 0; J < 8; J++) A[R][J] -= F * A[C][J]; }
    }
    for (int I = 0; I < 4; I++) for (int J = 0; J < 4; J++) Out[I][J] = A[I][J + 4];
    return 1;
}

static double Dot(const double *A, const double *B) { return A[0] * B[0] + A[1] * B[1] + A[2] * B[2]; }
static void Cross(double *Out, const double *A, const double *B) { Out[0] = A[1] * B[2] - A[2] * B[1]; Out[1] = A[2] * B[0] - A[0] * B[2]; Out[2] = A[0] * B[1] - A[1] * B[0]; }
static void Normalise(double *V) { const double L = sqrt(Dot(V, V)); if (L > 0) { V[0] /= L; V[1] /= L; V[2] /= L; } }

/* The screen's up in the object space of a draw: the direction in which only clip y grows, inverse(c0 to c3) * (0, 1, 0, 0). For every draw made with the game's camera it is
 * the same physical direction, whatever the axes of the model are (a head and a weapon are separate models, each with an axis of its own: 0.6.45a took the model's y for up
 * and drew them into the map rolled around the flashlight's axis). 0 when the matrix cannot be inverted. */
static int CameraUp(const double Rows[4][4], double Up[3]) {
    Matrix Source, Inverse;
    memcpy(Source, Rows, sizeof Source);
    if (!Invert(Inverse, Source)) return 0;
    for (int I = 0; I < 3; I++) Up[I] = Inverse[I][1];
    if (!(Dot(Up, Up) > 0)) return 0;
    Normalise(Up);
    return 1;
}

/* Where the flashlight lands on the screen with this draw's matrix. Not every spot block in a draw is the flashlight (a ceiling lamp has one too): the lamp's draws land
 * elsewhere on the screen and carry another light and direction. 0.6.45b took the first draw of the frame as the reference and, in 2 of 11 logged frames, that draw was a lamp's:
 * 56 and 98 draws were then kept out as "another camera" and the map was nearly empty. The reference is now the place most draws of the PREVIOUS frame agreed on (the flashlight
 * moves little on the screen from one frame to the next); only the very first frame takes the first draw. */
enum { MostClusters = 6 };
/* 0.6.51h: two classes keep a reference each: 0 = spot blocks (characters), 1 = the cone's mask draws (the world). In the 0.6.51g log the two classes
 * land the flashlight at places that differ by up to 3 screen units (mask: always near the player; spot: (0.13 0.34), (0.53 0.90), (0.73 2.97)...), so one shared reference
 * kept out whichever class was not the reference: 8 to 35 of 39 mask draws in some frames, all spot draws in others. */
static int RefReady[2], ClusterCount[2];
static unsigned Relocked;
static double RefNdc[2][2];
static struct { double X, Y; unsigned Count; } Clusters[2][MostClusters];

static int ScreenPlace(const double M[4][4], const double Light[3], double *X, double *Y) {
    double Clip[4];
    for (int R = 0; R < 4; R++) Clip[R] = M[R][0] * Light[0] + M[R][1] * Light[1] + M[R][2] * Light[2] + M[R][3];
    if (fabs(Clip[3]) < 1e-9) return 0;
    *X = Clip[0] / Clip[3]; *Y = Clip[1] / Clip[3];
    return 1;
}

static void TallyScreen(int K, const double M[4][4], const double Light[3]) {
    double X, Y;
    if (!ScreenPlace(M, Light, &X, &Y)) return;
    for (int I = 0; I < ClusterCount[K]; I++)
        if (fabs(X - Clusters[K][I].X) < 0.02 && fabs(Y - Clusters[K][I].Y) < 0.02) { Clusters[K][I].Count++; return; }
    if (ClusterCount[K] < MostClusters) { Clusters[K][ClusterCount[K]].X = X; Clusters[K][ClusterCount[K]].Y = Y; Clusters[K][ClusterCount[K]].Count = 1; ClusterCount[K]++; }
}

/* End of a frame: the place most draws agreed on becomes the reference of the next frame. */
static void ChooseReference(void) {
    for (int K = 0; K < 2; K++) {
        unsigned Best = 0, BestCount = 0;
        for (int I = 0; I < ClusterCount[K]; I++) if (Clusters[K][I].Count > BestCount) { BestCount = Clusters[K][I].Count; Best = (unsigned)I; }
        if (BestCount) { RefReady[K] = 1; RefNdc[K][0] = Clusters[K][Best].X; RefNdc[K][1] = Clusters[K][Best].Y; }
        ClusterCount[K] = 0;
    }
}

/* If this frame's draws clearly agree somewhere else than the reference (a camera cut, the flashlight turned on after a lamp's draw...), the reference follows them. */
static void RelockReference(int K) {
    if (!RefReady[K]) return;
    unsigned Near = 0, Lead = 0; int LeadIndex = -1;
    for (int I = 0; I < ClusterCount[K]; I++) {
        if (fabs(Clusters[K][I].X - RefNdc[K][0]) < 0.05 && fabs(Clusters[K][I].Y - RefNdc[K][1]) < 0.05) Near += Clusters[K][I].Count;
        if (Clusters[K][I].Count > Lead) { Lead = Clusters[K][I].Count; LeadIndex = I; }
    }
    if (LeadIndex >= 0 && Lead > Near + 3 && !(fabs(Clusters[K][LeadIndex].X - RefNdc[K][0]) < 0.05 && fabs(Clusters[K][LeadIndex].Y - RefNdc[K][1]) < 0.05)) {
        RefNdc[K][0] = Clusters[K][LeadIndex].X; RefNdc[K][1] = Clusters[K][LeadIndex].Y; Relocked++;
    }
}

/* The flashlight's pose in the object space most draws of a frame share (the world's: its draws use world coordinates). The map a frame builds holds that pose; the next frame's pixel
 * shaders read the map with the NEW pose, so every move of the flashlight between two frames shifts what they sample (the "lag" of 0.6.45a to c, shown as stripes at a grazing angle).
 * A draw that is in the world's object space again (its light within 2 m of last frame's and pointing nearly the same way) reads the map with last frame's pose instead. */
typedef struct { double Light[3], Direction[3], Up[3], Falloff; unsigned Count; int HaveUp, Forced; } Pose;   /* Forced: the pose of a mask draw (the world) */
enum { MostPoses = 8 };
static Pose Poses[MostPoses], World;
static int PoseCount, WorldReady;
static unsigned MotionFrames; static double MotionSum, MotionAngleSum, MotionMax, MotionAngleMax;

static void TallyPose(const Recorded *R, const double *Up) {
    for (int I = 0; I < PoseCount; I++) {
        const double *L = Poses[I].Light, *D = Poses[I].Direction;
        if (Poses[I].Forced == R->Forced && fabs(L[0] - R->Light[0]) + fabs(L[1] - R->Light[1]) + fabs(L[2] - R->Light[2]) < 2.0 && fabs(D[0] - R->Direction[0]) + fabs(D[1] - R->Direction[1]) + fabs(D[2] - R->Direction[2]) < 1e-3) { Poses[I].Count++; return; }
    }
    if (PoseCount >= MostPoses) return;
    Pose *const P = &Poses[PoseCount++];
    memset(P, 0, sizeof *P);
    for (int I = 0; I < 3; I++) { P->Light[I] = R->Light[I]; P->Direction[I] = R->Direction[I]; }
    P->Count = 1; P->HaveUp = Up != NULL; P->Falloff = R->Falloff; P->Forced = R->Forced;
    if (Up) for (int I = 0; I < 3; I++) P->Up[I] = Up[I];
}

static void ChoosePose(void) {
    int Best = -1; unsigned BestCount = 0;
    /* 0.6.51k: the world is the mask draws' (static pieces); the characters' own spaces move, so a character's pose is the world only where there is no mask (The Suffering) */
    int AnyMask = 0;
    for (int I = 0; I < PoseCount; I++) if (Poses[I].Forced) AnyMask = 1;
    for (int I = 0; I < PoseCount; I++) if ((!AnyMask || Poses[I].Forced) && Poses[I].Count > BestCount) { BestCount = Poses[I].Count; Best = I; }
    PoseCount = 0;
    if (Best < 0) return;
    if (WorldReady) {   /* how far the flashlight moved between two frames, in the world's own units */
        double Move[3], A[3], B[3];
        for (int I = 0; I < 3; I++) { Move[I] = Poses[Best].Light[I] - World.Light[I]; A[I] = Poses[Best].Direction[I]; B[I] = World.Direction[I]; }
        const double Distance = sqrt(Dot(Move, Move));
        if (Distance < 8192.0) {
            Normalise(A); Normalise(B);
            double Cosine = Dot(A, B); if (Cosine > 1.0) Cosine = 1.0; if (Cosine < -1.0) Cosine = -1.0;
            const double Angle = acos(Cosine) * 180.0 / 3.14159265358979;
            MotionFrames++; MotionSum += Distance; MotionAngleSum += Angle;
            if (Distance > MotionMax) MotionMax = Distance;
            if (Angle > MotionAngleMax) MotionAngleMax = Angle;
        }
    }
    World = Poses[Best]; WorldReady = 1;
}

/* The camera of the current frame (view * projection, c0 to c3 of a draw in the world's object space). A draw in the world's object space is one whose flashlight pose is last frame's
 * most common one, moved a little (within 2 m, direction within 25 degrees). With it every draw's own matrix gives its object-to-world transform, inverse(camera) * c0..c3, and last
 * frame's flashlight matrix (made in world coordinates) times that is the matrix that reads last frame's map at this draw's pixels (0.6.45e: props, which have object spaces of
 * their own, got the compensation of 0.6.45d only for the quarter of the draws that sit in the world's). Moving things (characters, doors) are not compensated for their own motion. */
static int CamReady;
static Matrix CamInverse;

/* 0.6.51k: only a draw of the same kind as the world's pose and, in Ties That Bind (the unit is a metre there, 4096 to the metre in The Suffering), within a unit of it: another piece of the
 * world is in another object space (translated), and the camera taken from it would not belong to the pose. */
static int ApexLearned;   /* defined with the apex helpers below */
static int OtherLight(const double M[4][4], const double Light[3], const double Direction[3]);
static double UnitsMetre(void) { return CurrentGame == GameTTB ? 1.0 : 4096.0; }   /* 0.6.67n: for the page's metres; The Suffering's world is 4096 units to the metre, Ties That Bind's is a metre */
static double PoseTolerance(void) { return ApexLearned ? 1.0 : 2.0 * 4096.0; }

static void NoteCamera(int Class, const double M[4][4], const double Light[3], const double Direction[3]) {
    if (CamReady || !WorldReady || Class != World.Forced) return;
    double Move[3] = { Light[0] - World.Light[0], Light[1] - World.Light[1], Light[2] - World.Light[2] }, A[3] = { Direction[0], Direction[1], Direction[2] }, B[3] = { World.Direction[0], World.Direction[1], World.Direction[2] };
    Normalise(A); Normalise(B);
    if (sqrt(Dot(Move, Move)) >= PoseTolerance() || Dot(A, B) <= 0.9) return;
    Matrix Source;
    memcpy(Source, M, sizeof Source);
    if (Invert(CamInverse, Source)) CamReady = 1;
}

/* 0.6.51h: the cone's apex (where the mask's three projection rows are all zero) is a physical point; so is the spot block's light. With one camera every draw's c0 to c3 maps its
 * object space to the same clip space, so the apex in clip space (a homogeneous 4-vector) is the same for every draw, and inverse(c0 to c3 of a spot draw) times it is the apex in
 * that draw's object space. The 0.6.51h log, for the flashlight's spot draws: the directions agree to 0.00 degrees and the apex lies 3.54 to 3.57 units AHEAD of the spot block's
 * light, all of it along the beam (the spot block's light is pulled back; the cone, whose edges converge at the apex, is what the lit area follows). The map and the lookups use the apex,
 * so the world (mask draws) and the characters (spot draws) are seen from one point. The distance is learned from the draws (it is the game's, not a number of ours) and is only applied
 * once a mask draw has been seen lately, so a game without the mask (The Suffering) is left alone. */
static double MaskClip[4], MaskDirClip[4], ApexBack;
static int MaskKnown;
static unsigned FrameCount, MaskFrame;

/* 0.6.51i (measurement): what a frame gave to the map, by kind and size, so a model that is missing (a weapon in a hand) can be told by its vertex count. */
static struct { int Class; unsigned Vertices, Primitives, Count, Out; } Sizes[64];
static int SizeCount;
static void NoteSize(int Class, unsigned Vertices, unsigned Primitives, int Out) {
    for (int I = 0; I < SizeCount; I++) if (Sizes[I].Class == Class && Sizes[I].Vertices == Vertices && Sizes[I].Primitives == Primitives) { Sizes[I].Count++; Sizes[I].Out += Out; return; }
    if (SizeCount < 64) { Sizes[SizeCount].Class = Class; Sizes[SizeCount].Vertices = Vertices; Sizes[SizeCount].Primitives = Primitives; Sizes[SizeCount].Count = 1; Sizes[SizeCount].Out = (unsigned)Out; SizeCount++; }
}

/* 0.6.51m (measurement): [Debug] ShadowMapSkipVertices=23,28 leaves the draws with those vertex counts out of the depth map, to tell which draw casts a shadow nothing in the scene explains. */
enum { MostSkipSizes = 16 };
static unsigned SkipSizes[MostSkipSizes];
static int SkipSizeCount;
static unsigned SkippedBySize;
static int SkipBySize(unsigned Vertices) {
    for (int I = 0; I < SkipSizeCount; I++) if (SkipSizes[I] == Vertices) return 1;
    return 0;
}
static void ReadSkipSizes(void) {
    char Text[128];
    IniText("Debug", "ShadowMapSkipVertices", "", Text, sizeof Text);
    SkipSizeCount = 0;
    for (const char *At = Text; *At && SkipSizeCount < MostSkipSizes;) {
        while (*At == ' ' || *At == ',') At++;
        if (*At < '0' || *At > '9') break;
        unsigned Value = 0;
        while (*At >= '0' && *At <= '9') Value = Value * 10 + (unsigned)(*At++ - '0');
        SkipSizes[SkipSizeCount++] = Value;
    }
    if (SkipSizeCount) {
        char List[128]; size_t Used = 0;
        List[0] = 0;
        for (int I = 0; I < SkipSizeCount && Used + 12 < sizeof List; I++) Used += (size_t)snprintf(List + Used, sizeof List - Used, "%s%u", I ? ", " : "", SkipSizes[I]);
        Log("[shadowmap] [Debug] ShadowMapSkipVertices=%s: draws with these vertex counts are left out of the depth map", List);
    }
}

/* 0.6.51o (measurement): what the game does when it draws the object itself under the flashlight (the pass after the mask: blend destination alpha x source + one x destination).
 * Kept by geometry (vertex buffer, index buffer, base, start, count), the same numbers the mask draw of that object has, so the dump can say which texture an occluder wears and whether the
 * game alpha-tests it. Nothing here changes a draw. */
typedef struct { const void *Vertices, *Indices; INT Base; UINT Start, Count; DWORD Kind, Format, Width, Height, Levels, AlphaTest, AlphaFunc, AlphaRef, SourceBlend, DestBlend; unsigned Used, LastFrame; IDirect3DBaseTexture9 *Texture; DWORD Sampler[5]; IDirect3DVertexBuffer9 *Uv; UINT UvOffset, UvStride; } Consumer;   /* Uv: the buffer of stream 2, where the game keeps TEXCOORD0 (0.6.51v, from the declaration tables of SufferingTTB.rfl: s0 position, s1 normal, s2 texcoord, s3 colour) */   /* Texture is held (managed textures only) so the depth pass can read its alpha */
enum { ConsumerSlots = 4096 };
static Consumer Consumers[ConsumerSlots];
static unsigned ConsumerDraws, ConsumerAlphaTest, ConsumerNoTexture;
/* 0.6.70ae: Kind 0 is the game's lit pass of a geometry (blend destination alpha x source + one x destination), Kind 1 its cut-out pass (blend source alpha x source + inverse source alpha x destination, alpha test).
 * A wall with a painted sign or a blood decal is drawn twice with the same geometry, and the two passes wear different textures; they were one record (the last pass won), so the opaque wall was cut with the decal's
 * alpha (the 0.6.70ad dump: draws 25 to 28, opaque, cut with a DXT5 texture, and draws 38 to 41, the same 49 vertices x 92 primitives, blended). */
static unsigned ConsumerHash(const void *V, const void *I, INT Base, UINT Start, UINT Count, DWORD Kind) {
    unsigned H = (unsigned)(size_t)V * 2654435761u; H ^= (unsigned)(size_t)I * 40503u; H ^= (unsigned)Base * 97u + Start * 31u + Count * 7919u + Kind * 15731u;
    return (H ^ (H >> 15)) % ConsumerSlots;
}
static Consumer *ConsumerFind(const void *V, const void *I, INT Base, UINT Start, UINT Count, DWORD Kind, int Make) {
    unsigned At = ConsumerHash(V, I, Base, Start, Count, Kind);
    for (int Probe = 0; Probe < 16; Probe++, At = (At + 1) % ConsumerSlots) {
        Consumer *const C = &Consumers[At];
        if (C->Used && C->Kind == Kind && C->Vertices == V && C->Indices == I && C->Base == Base && C->Start == Start && C->Count == Count) return C;
        if (!C->Used) { if (!Make) return NULL; C->Used = 1; C->Kind = Kind; C->Vertices = V; C->Indices = I; C->Base = Base; C->Start = Start; C->Count = Count; return C; }
    }
    return NULL;
}
static void FormatName(DWORD Format, char *Out, size_t Room) {
    if (Format > 0xFFFF) snprintf(Out, Room, "%c%c%c%c", (char)(Format & 255), (char)((Format >> 8) & 255), (char)((Format >> 16) & 255), (char)((Format >> 24) & 255));
    else snprintf(Out, Room, "format %lu", (unsigned long)Format);
}
void RiotFlashlightShadowNoteConsumer(void *D3D, INT Base, UINT Start, UINT Count) {
    IDirect3DDevice9 *const Self = (IDirect3DDevice9 *)D3D;
    DWORD Blend = 0, Source = 0, Dest = 0;
    if (Busy || Failed) return;
    IDirect3DDevice9_GetRenderState(Self, D3DRS_ALPHABLENDENABLE, &Blend);
    if (!Blend) return;
    IDirect3DDevice9_GetRenderState(Self, D3DRS_SRCBLEND, &Source);
    IDirect3DDevice9_GetRenderState(Self, D3DRS_DESTBLEND, &Dest);
    /* 0.6.51y: the cut-out draws that no mask goes with (blending source alpha x source + inverse source alpha x destination, alpha test greater) are their own consumer.
       0.6.56x: depth write no longer has to be on. The chain-link fence of The Suffering (texture DXT5 128x128) is drawn with this blend and alpha test greater, reference 2, depth write OFF (dump of frame 1401, draws 152 and 153), so it never had a consumer. */
    DWORD TestOn = 0;
    IDirect3DDevice9_GetRenderState(Self, D3DRS_ALPHATESTENABLE, &TestOn);
    const int Under = Source == D3DBLEND_DESTALPHA && Dest == D3DBLEND_ONE;
    const int CutOut = Source == D3DBLEND_SRCALPHA && Dest == D3DBLEND_INVSRCALPHA && TestOn;
    if (!Under && !CutOut) return;
    IDirect3DVertexBuffer9 *V = NULL; IDirect3DIndexBuffer9 *I = NULL; UINT Offset = 0, Stride = 0;
    if (FAILED(IDirect3DDevice9_GetStreamSource(Self, 0, &V, &Offset, &Stride)) || !V) return;
    IDirect3DDevice9_GetIndices(Self, &I);
    Consumer *const C = ConsumerFind(V, I, Base, Start, Count, CutOut ? 1 : 0, 1);
    IDirect3DVertexBuffer9_Release(V);
    if (I) IDirect3DIndexBuffer9_Release(I);
    if (!C) return;
    { static unsigned Logged; if (Logged < 16) { Logged++; LogLayout(Self, "the game's own draw under the flashlight", Count); } }
    ConsumerDraws++;
    C->SourceBlend = Source; C->DestBlend = Dest;
    IDirect3DDevice9_GetRenderState(Self, D3DRS_ALPHATESTENABLE, &C->AlphaTest);
    IDirect3DDevice9_GetRenderState(Self, D3DRS_ALPHAFUNC, &C->AlphaFunc);
    IDirect3DDevice9_GetRenderState(Self, D3DRS_ALPHAREF, &C->AlphaRef);
    if (C->AlphaTest) ConsumerAlphaTest++;
    IDirect3DBaseTexture9 *T = NULL;
    C->Format = 0; C->Width = C->Height = C->Levels = 0; C->LastFrame = FrameCount;
    if (SUCCEEDED(IDirect3DDevice9_GetTexture(Self, 0, &T)) && T) {
        int Keep = 0;
        if (IDirect3DBaseTexture9_GetType(T) == D3DRTYPE_TEXTURE) {
            D3DSURFACE_DESC Desc;
            if (SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)T, 0, &Desc))) { C->Format = (DWORD)Desc.Format; C->Width = Desc.Width; C->Height = Desc.Height; Keep = 1; }
            C->Levels = IDirect3DBaseTexture9_GetLevelCount(T);
        }
        if (Keep) {   /* held until the device is reset: BeforeReset calls RiotFlashlightShadowRelease, which lets go of every one (0.6.51w: any pool) */
            if (C->Texture != T) { IDirect3DBaseTexture9_AddRef(T); if (C->Texture) IDirect3DBaseTexture9_Release(C->Texture); C->Texture = T; }
            static const D3DSAMPLERSTATETYPE Kinds[5] = { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER, D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV };
            for (int K = 0; K < 5; K++) IDirect3DDevice9_GetSamplerState(Self, 0, Kinds[K], &C->Sampler[K]);
        } else if (C->Texture) { IDirect3DBaseTexture9_Release(C->Texture); C->Texture = NULL; }
        IDirect3DBaseTexture9_Release(T);
    } else { ConsumerNoTexture++; if (C->Texture) { IDirect3DBaseTexture9_Release(C->Texture); C->Texture = NULL; } }
    /* 0.6.51v: the coordinate comes from stream 2 (float2 at +0), as every declaration table of the game has it; anything else is left alone. Only a managed buffer is held (a default-pool one would stop a device reset). */
    {
        IDirect3DVertexDeclaration9 *Declaration = NULL;
        int Found = 0;
        if (SUCCEEDED(IDirect3DDevice9_GetVertexDeclaration(Self, &Declaration)) && Declaration) {
            D3DVERTEXELEMENT9 Element[MAXD3DDECLLENGTH + 1]; UINT N = 0;
            if (SUCCEEDED(IDirect3DVertexDeclaration9_GetDeclaration(Declaration, Element, &N)))
                for (UINT E = 0; E < N && Element[E].Stream != 0xFF; E++)
                    if (Element[E].Usage == D3DDECLUSAGE_TEXCOORD && Element[E].UsageIndex == 0 && Element[E].Stream == 2 && Element[E].Offset == 0 && Element[E].Type == D3DDECLTYPE_FLOAT2) Found = 1;
            IDirect3DVertexDeclaration9_Release(Declaration);
        }
        IDirect3DVertexBuffer9 *Uv = NULL; UINT UvOffset = 0, UvStride = 0;
        int Keep = 0;
        if (Found && SUCCEEDED(IDirect3DDevice9_GetStreamSource(Self, 2, &Uv, &UvOffset, &UvStride)) && Uv) {
            D3DVERTEXBUFFER_DESC Desc;
            Keep = SUCCEEDED(IDirect3DVertexBuffer9_GetDesc(Uv, &Desc)) && UvStride >= 8;   /* any pool: released before a reset, see above */
        }
        if (Keep) {
            if (C->Uv != Uv) { IDirect3DVertexBuffer9_AddRef(Uv); if (C->Uv) IDirect3DVertexBuffer9_Release(C->Uv); C->Uv = Uv; }
            C->UvOffset = UvOffset; C->UvStride = UvStride;
        } else if (C->Uv) { IDirect3DVertexBuffer9_Release(C->Uv); C->Uv = NULL; }
        if (Uv) IDirect3DVertexBuffer9_Release(Uv);
    }
}
static void ConsumerReleaseAll(void) {
    for (int I = 0; I < ConsumerSlots; I++) { if (Consumers[I].Texture) IDirect3DBaseTexture9_Release(Consumers[I].Texture); if (Consumers[I].Uv) IDirect3DVertexBuffer9_Release(Consumers[I].Uv); memset(&Consumers[I], 0, sizeof Consumers[I]); }
}
/* Draws the game stopped making (another level) would keep their textures alive for ever: after 900 frames unseen a slot lets go. */
static void ConsumerPurge(void) {
    for (int I = 0; I < ConsumerSlots; I++)
        if (Consumers[I].Used && FrameCount - Consumers[I].LastFrame > 900) { if (Consumers[I].Texture) IDirect3DBaseTexture9_Release(Consumers[I].Texture); if (Consumers[I].Uv) IDirect3DVertexBuffer9_Release(Consumers[I].Uv); memset(&Consumers[I], 0, sizeof Consumers[I]); }
}

/* 0.6.51p: the depth pass of an object with the game's alpha test. The game tests alpha > reference (function 5, reference 2 in every draw of the log) on the object's own texture; the mask draw does not,
 * so a chain-link fence went into the map as a whole panel. With the texture the game drew the object with (kept by ConsumerNoted), the replay reads its alpha too and drops what the game drops. */
static unsigned CutDraws, CutNoTexture, CutWhy[4];   /* why a draw was not cut: no consumer found, no texture held, no alpha test greater, no coordinate buffer */
static IDirect3DVertexDeclaration9 *CutDeclaration;   /* position in stream 0 and the coordinate in stream 2, as the game lays them out */
static const void *CutUv;   /* the consumer whose stream 2 the replay of a cut draw binds (0.6.51v) */
typedef struct { IDirect3DBaseTexture9 *Texture; IDirect3DVertexBuffer9 *Uv; UINT UvOffset, UvStride; DWORD Sampler[5]; } StageZero;
static const D3DSAMPLERSTATETYPE StageZeroKinds[5] = { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER, D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV };
/* The consumer the game drew this geometry with, when the alpha test can be copied (function greater, a texture we hold); NULL otherwise. */
/* 0.6.70ae: an opaque draw (the game has no blending on) is cut only with its own lit pass's texture (Kind 0); a blended one (the fence, the cone's mask) with its cut-out pass's (Kind 1), or the lit pass's when it has none. */
static const Consumer *CutFind(const Recorded *R, int Blended) {
    const Consumer *C = NULL;
    if (Blended) C = ConsumerFind(R->Vertices, R->Indices, R->Base, R->Start, R->Count, 1, 0);
    if (!C) C = ConsumerFind(R->Vertices, R->Indices, R->Base, R->Start, R->Count, 0, 0);
    return C;
}
static const Consumer *CutWear(const Recorded *R, int Blended) {
    if (!AlphaCut || !DepthVertexCut || !DepthPixelCut || !R->Indexed) return NULL;
    const Consumer *const C = CutFind(R, Blended);
    if (!C) { CutNoTexture++; CutWhy[0]++; return NULL; }
    if (!C->Texture) { CutNoTexture++; CutWhy[1]++; return NULL; }
    if (!C->AlphaTest || C->AlphaFunc != D3DCMP_GREATER) { CutNoTexture++; CutWhy[2]++; return NULL; }
    if (!C->Uv || !CutDeclaration) { CutNoTexture++; CutWhy[3]++; return NULL; }
    return C;
}
static void CutBegin(const Consumer *C, StageZero *Old) {
    memset(Old, 0, sizeof *Old);
    IDirect3DDevice9_GetTexture(Device, 0, &Old->Texture);
    IDirect3DDevice9_GetStreamSource(Device, 2, &Old->Uv, &Old->UvOffset, &Old->UvStride);
    CutUv = C;
    for (int K = 0; K < 5; K++) IDirect3DDevice9_GetSamplerState(Device, 0, StageZeroKinds[K], &Old->Sampler[K]);
    IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)C->Texture);
    for (int K = 0; K < 5; K++) IDirect3DDevice9_SetSamplerState(Device, 0, StageZeroKinds[K], C->Sampler[K]);
    const float Reference[4] = { -((float)C->AlphaRef + 0.5f) / 255.0f, 0, 0, 0 };   /* minus: the shader adds it (0.6.51t) */
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, Reference, 1);
    static const float Ones[4] = { 1, 1, 1, 1 };
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, Ones, 1);   /* "nothing" for the variants that do not use texkill */
    IDirect3DDevice9_SetVertexShader(Device, DepthVertexCut);
    IDirect3DDevice9_SetPixelShader(Device, DepthPixelCut);
    CutDraws++;
}
static void CutEnd(StageZero *Old) {
    CutUv = NULL;
    IDirect3DDevice9_SetStreamSource(Device, 2, Old->Uv, Old->UvOffset, Old->UvStride);
    if (Old->Uv) IDirect3DVertexBuffer9_Release(Old->Uv);
    IDirect3DDevice9_SetVertexShader(Device, DepthVertex);
    IDirect3DDevice9_SetPixelShader(Device, DepthPixel);
    for (int K = 0; K < 5; K++) IDirect3DDevice9_SetSamplerState(Device, 0, StageZeroKinds[K], Old->Sampler[K]);
    IDirect3DDevice9_SetTexture(Device, 0, Old->Texture);
    if (Old->Texture) IDirect3DBaseTexture9_Release(Old->Texture);
}

/* 0.6.51n (measurement): [Debug] ShadowMapSkipDraws=3,17 leaves out the draws that came 3rd and 17th (counting from 0) in the frame, and the key in [Debug] ShadowMapDumpKey (default 120, F9) lists every draw of the next frame with
 * its place on the screen, so the draw that makes a shadow nothing explains can be found by where its object sits. Both are only for standing still in one place (the order of the draws holds while the view does). */
enum { MostSkipDraws = 16, MostDump = 512 };   /* 0.6.56v: was 128, which cut a 178-draw frame short */
static unsigned SkipDraws[MostSkipDraws];
static int SkipDrawCount, DumpKey = 120, DumpCount, DumpThisFrame, DumpKeyWas;
static unsigned DumpsDone;
static struct { unsigned Index, Vertices, Primitives; int Class; char Fate; double X, Y, W; int HaveConsumer, Cut; Consumer Seen; char Live[160]; } DumpList[MostDump];
static char LiveState[160];   /* 0.6.56w: the game's own blend, depth write and alpha test and the texture in its stage 0 at the moment of a draw, for the F9 dump */
/* [Debug] ShadowMapSkipShapes=1971x2,256x473: draws with that vertex count and that primitive count (what the 'what the map was given' line shows as 1971 ... (2p)), which does not move with the view like an index does. */
enum { MostSkipShapes = 64 };
static unsigned SkipShapeVertices[MostSkipShapes], SkipShapePrimitives[MostSkipShapes];
static int SkipShapeCount;
static int SkipByShape(unsigned Vertices, unsigned Primitives) {
    for (int I = 0; I < SkipShapeCount; I++) if (SkipShapeVertices[I] == Vertices && SkipShapePrimitives[I] == Primitives) return 1;
    return 0;
}
static void ReadSkipShapes(void) {
    char Text[640];
    IniText("Debug", "ShadowMapSkipShapes", "", Text, sizeof Text);
    SkipShapeCount = 0;
    for (const char *At = Text; *At && SkipShapeCount < MostSkipShapes;) {
        while (*At == ' ' || *At == ',') At++;
        if (*At < '0' || *At > '9') break;
        unsigned V = 0, P = 0;
        while (*At >= '0' && *At <= '9') V = V * 10 + (unsigned)(*At++ - '0');
        if (*At != 'x' && *At != 'X') break;
        At++;
        while (*At >= '0' && *At <= '9') P = P * 10 + (unsigned)(*At++ - '0');
        SkipShapeVertices[SkipShapeCount] = V; SkipShapePrimitives[SkipShapeCount] = P; SkipShapeCount++;
    }
    if (SkipShapeCount) Log("[shadowmap] [Debug] ShadowMapSkipShapes=%s: draws with these vertex and primitive counts are left out of the depth map", Text);
}

/* 0.6.67m: solo (only one shape is drawn into the map, to see where it lands), the pose of the light seen from the camera, and the log of what the page shows. */
static int SoloOn, SoloClass;
static unsigned SoloVertices, SoloPrimitives;
typedef struct { int Have; unsigned Frame; double Matrix[4][4], Light[3], Direction[3], Falloff; } PoseNote;
static PoseNote PoseSeen[2];
static void NotePose(int Class, const Recorded *R) {
    PoseNote *const P = &PoseSeen[Class];
    for (int Row = 0; Row < 4; Row++) for (int Column = 0; Column < 4; Column++) P->Matrix[Row][Column] = R->Matrix[Row][Column];
    for (int I = 0; I < 3; I++) { P->Light[I] = R->Light[I]; P->Direction[I] = R->Direction[I]; }
    P->Falloff = R->Falloff; P->Frame = FrameCount; P->Have = 1;
}

/* 0.6.67n: the lights behind the draws. Every "spot" draw carries the light the game lit that object with; those are not all the flashlight (the searchlights on the towers, lamps). A light is told by where it
 * is in the camera's own axes (the same for every draw of a frame): draws whose light is within LightSame units of each other and of the same kind are one light. Each light has its fates counted. */
static int LightInCamera(const double M[4][4], const double Light[3], const double Direction[3], double Out[3], double *Angle);
enum { MostLights = 64 };
#define LightSame 700.0
typedef struct { int Class; double Place[3], Angle; unsigned Draws, Fate[5]; } LightRow;
static LightRow LightBuild[MostLights], LightShown[MostLights];
static int LightBuildCount, LightShownCount;
static int SoloLightOn, SoloLightClass;
static double SoloLightPlace[3];
static int SameLight(int ClassA, const double A[3], int ClassB, const double B[3]) {
    return ClassA == ClassB && fabs(A[0] - B[0]) < LightSame && fabs(A[1] - B[1]) < LightSame && fabs(A[2] - B[2]) < LightSame;
}
static void NoteLight(const Recorded *R, int Slot) {
    double Place[3], Angle;
    if (!LightInCamera(R->Matrix, R->Light, R->Direction, Place, &Angle)) return;
    const int Class = R->Forced ? 1 : 0;
    LightRow *Row = NULL;
    for (int I = 0; I < LightBuildCount; I++) if (SameLight(LightBuild[I].Class, LightBuild[I].Place, Class, Place)) { Row = &LightBuild[I]; break; }
    if (!Row) {
        if (LightBuildCount >= MostLights) return;
        Row = &LightBuild[LightBuildCount++];
        memset(Row, 0, sizeof *Row);
        Row->Class = Class; Row->Angle = Angle;
        for (int I = 0; I < 3; I++) Row->Place[I] = Place[I];
    }
    Row->Draws++; Row->Fate[Slot]++;
}
static int SoloLightLeaves(const Recorded *R) {   /* 1 when solo light is on and this draw's light is another */
    if (!SoloLightOn) return 0;
    double Place[3];
    if (!LightInCamera(R->Matrix, R->Light, R->Direction, Place, NULL)) return 1;
    return !SameLight(R->Forced ? 1 : 0, Place, SoloLightClass, SoloLightPlace);
}
static int LightOrder(const void *A, const void *B) {
    const LightRow *const X = (const LightRow *)A, *const Y = (const LightRow *)B;
    const unsigned InX = X->Fate[0] + X->Fate[1], InY = Y->Fate[0] + Y->Fate[1];
    if (InX != InY) return InX > InY ? -1 : 1;
    return X->Draws != Y->Draws ? (X->Draws > Y->Draws ? -1 : 1) : 0;
}

/* 0.6.67l: the window's page "Flashlight shadow". While the page is open (RiotFlashlightShadowShapesWatch is called by it every frame) each draw the map is given is counted by its shape
 * (kind, vertices, primitives) with what became of it (d drawn, a admitted with its alpha, o another camera, b blended and left out, s left out by a skip), how near the nearest one is and
 * how many have their origin behind the camera. The last frame that had any is kept for the page, which can leave a shape out of the map at once (the same table ShadowMapSkipShapes fills)
 * and writes the line to keep it in RiotFix.ini. Nothing is counted while the page is shut. */
enum { MostShapes = 192 };
typedef struct { int Class; unsigned Vertices, Primitives, Draws, Fate[5]; double Nearest; unsigned Behind; } ShapeRow;
static ShapeRow ShapeBuild[MostShapes], ShapeShown[MostShapes];
static int ShapeBuildCount, ShapeShownCount, ShapeWatch, ShapeFreeze;
static unsigned ShapeShownFrame;
static void NoteShape(const Recorded *R, char Fate) {
    if (ShapeWatch <= 0) return;
    const int Class = R->Forced ? 1 : 0;
    ShapeRow *Row = NULL;
    for (int I = 0; I < ShapeBuildCount; I++) if (ShapeBuild[I].Class == Class && ShapeBuild[I].Vertices == R->NumVertices && ShapeBuild[I].Primitives == R->Count) { Row = &ShapeBuild[I]; break; }
    if (!Row) {
        if (ShapeBuildCount >= MostShapes) return;
        Row = &ShapeBuild[ShapeBuildCount++];
        memset(Row, 0, sizeof *Row);
        Row->Class = Class; Row->Vertices = R->NumVertices; Row->Primitives = R->Count;
    }
    Row->Draws++;
    const int Slot = Fate == 'd' ? 0 : Fate == 'a' ? 1 : Fate == 'o' ? 2 : Fate == 'b' ? 3 : 4;
    Row->Fate[Slot]++;
    NoteLight(R, Slot);
    const double W = R->Matrix[3][3];
    if (W > 0.0001) { if (Row->Nearest <= 0.0 || W < Row->Nearest) Row->Nearest = W; }
    else Row->Behind++;
}
static int ShapeOrder(const void *A, const void *B) {
    const ShapeRow *const X = (const ShapeRow *)A, *const Y = (const ShapeRow *)B;
    if ((X->Behind > 0) != (Y->Behind > 0)) return X->Behind > 0 ? -1 : 1;
    if (X->Nearest != Y->Nearest) return X->Nearest < Y->Nearest ? -1 : 1;
    return X->Vertices != Y->Vertices ? (X->Vertices < Y->Vertices ? -1 : 1) : (X->Primitives < Y->Primitives ? -1 : X->Primitives > Y->Primitives);
}
static void ShapeEndFrame(unsigned Frame) {
    if (ShapeWatch > 0) {
        if (!ShapeFreeze && ShapeBuildCount > 0) {
            memcpy(ShapeShown, ShapeBuild, sizeof(ShapeRow) * (size_t)ShapeBuildCount);
            ShapeShownCount = ShapeBuildCount; ShapeShownFrame = Frame;
            qsort(ShapeShown, (size_t)ShapeShownCount, sizeof(ShapeRow), ShapeOrder);
            memcpy(LightShown, LightBuild, sizeof(LightRow) * (size_t)LightBuildCount);
            LightShownCount = LightBuildCount;
            qsort(LightShown, (size_t)LightShownCount, sizeof(LightRow), LightOrder);
        }
        ShapeWatch--;
    }
    ShapeBuildCount = 0;
    LightBuildCount = 0;
}
void RiotFlashlightShadowShapesWatch(void) { ShapeWatch = 3; }
void RiotFlashlightShadowShapeFreeze(int On) { ShapeFreeze = On != 0; }
int RiotFlashlightShadowShapeList(RiotShadowShape *Out, int Room, unsigned *Frame) {
    int N = ShapeShownCount < Room ? ShapeShownCount : Room;
    if (Frame) *Frame = ShapeShownFrame;
    for (int I = 0; I < N; I++) {
        Out[I].Class = ShapeShown[I].Class; Out[I].Vertices = ShapeShown[I].Vertices; Out[I].Primitives = ShapeShown[I].Primitives;
        Out[I].Draws = ShapeShown[I].Draws; Out[I].Nearest = ShapeShown[I].Nearest; Out[I].Behind = ShapeShown[I].Behind;
        for (int F = 0; F < 5; F++) Out[I].Fate[F] = ShapeShown[I].Fate[F];
        Out[I].LeftOut = SkipByShape(ShapeShown[I].Vertices, ShapeShown[I].Primitives);
    }
    return N;
}
void RiotFlashlightShadowShapeLeaveOut(unsigned Vertices, unsigned Primitives, int Out) {
    Log("[shadowmap] [window] %s %ux%u %s the map", "shape", Vertices, Primitives, Out ? "left out of" : "put back into");
    for (int I = 0; I < SkipShapeCount; I++) {
        if (SkipShapeVertices[I] != Vertices || SkipShapePrimitives[I] != Primitives) continue;
        if (!Out) {
            for (int J = I; J + 1 < SkipShapeCount; J++) { SkipShapeVertices[J] = SkipShapeVertices[J + 1]; SkipShapePrimitives[J] = SkipShapePrimitives[J + 1]; }
            SkipShapeCount--;
        }
        return;
    }
    if (Out && SkipShapeCount < MostSkipShapes) { SkipShapeVertices[SkipShapeCount] = Vertices; SkipShapePrimitives[SkipShapeCount] = Primitives; SkipShapeCount++; }
}
void RiotFlashlightShadowShapesFromIni(void) { ReadSkipShapes(); }
int RiotFlashlightShadowShapeLine(char *Out, size_t Size) {
    size_t Used = (size_t)snprintf(Out, Size, "sShadowMapSkipShapes=");
    for (int I = 0; I < SkipShapeCount && Used + 24 < Size; I++)
        Used += (size_t)snprintf(Out + Used, Size - Used, "%s%ux%u", I ? "," : "", SkipShapeVertices[I], SkipShapePrimitives[I]);
    return SkipShapeCount;
}
/* 0.6.67m: the camera's place in a draw's object space is the point where the clip x, y and w of the draw's matrix are all zero (three equations, solved here by Cramer's rule); the view's forward,
 * right and up are the gradients of w, x and y. 0 when the matrix has no such point. */
static int CameraFrame(const double M[4][4], double Camera[3], double Forward[3], double Right[3], double Up[3]) {
    const int Row[3] = { 0, 1, 3 };
    double A[3][3], B[3];
    for (int I = 0; I < 3; I++) { for (int J = 0; J < 3; J++) A[I][J] = M[Row[I]][J]; B[I] = -M[Row[I]][3]; }
    const double Det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
    if (fabs(Det) < 1e-30) return 0;
    for (int K = 0; K < 3; K++) {
        double T[3][3];
        for (int I = 0; I < 3; I++) for (int J = 0; J < 3; J++) T[I][J] = J == K ? B[I] : A[I][J];
        Camera[K] = (T[0][0] * (T[1][1] * T[2][2] - T[1][2] * T[2][1]) - T[0][1] * (T[1][0] * T[2][2] - T[1][2] * T[2][0]) + T[0][2] * (T[1][0] * T[2][1] - T[1][1] * T[2][0])) / Det;
    }
    for (int I = 0; I < 3; I++) { Forward[I] = M[3][I]; Right[I] = M[0][I]; Up[I] = M[1][I]; }
    Normalise(Forward); Normalise(Right); Normalise(Up);
    return 1;
}
/* Where a draw's light is in the camera's own axes (ahead, to the right, up) and how far its aim is from the view's forward: the same for every draw of one frame, whatever the draw's object space. */
static int LightInCamera(const double M[4][4], const double Light[3], const double Direction[3], double Out[3], double *Angle) {
    double Camera[3], Forward[3], Right[3], Up[3];
    if (!CameraFrame(M, Camera, Forward, Right, Up)) return 0;
    const double Rel[3] = { Light[0] - Camera[0], Light[1] - Camera[1], Light[2] - Camera[2] };
    Out[0] = Dot(Rel, Forward); Out[1] = Dot(Rel, Right); Out[2] = Dot(Rel, Up);
    if (Angle) { double D[3] = { Direction[0], Direction[1], Direction[2] }; Normalise(D); *Angle = acos(fmax(-1.0, fmin(1.0, Dot(D, Forward)))) * 180.0 / 3.14159265358979; }
    return 1;
}
/* 0.6.67o/p: a light that cannot be the flashlight: aimed more than AimLimit degrees off the camera's view, or (0.6.67p) farther than LightRange metres from the camera. Seen in the light table: the flashlight is
 * within 2.2 m of the camera in every frame (1.1 m behind it in first person), a lamp pointing nearly the same way (7.7 degrees off) was 12.7 m to its right and won the reference by 43 draws to 39. */
static int OtherLight(const double M[4][4], const double Light[3], const double Direction[3]) {
    if (AimLimit <= 0.0f && LightRange <= 0.0f) return 0;
    double Place[3], Angle;
    if (!LightInCamera(M, Light, Direction, Place, &Angle)) return 0;
    if (AimLimit > 0.0f && Angle > (double)AimLimit) return 1;
    if (LightRange > 0.0f && sqrt(Place[0] * Place[0] + Place[1] * Place[1] + Place[2] * Place[2]) > (double)LightRange * UnitsMetre()) return 1;
    return 0;
}
/* 0.6.67m: where the light is, seen from the camera of the last on-screen draw of each kind (0 spot, 1 mask). The camera's place in the draw's object space is the point where the clip x, y and w
 * of the matrix are all zero (three equations, solved here); the view's forward, right and up are the gradients of w, x and y. The units are the game's (4096 to the metre in The Suffering). */
int RiotFlashlightShadowPoseInfo(int Class, RiotShadowPose *Out) {
    memset(Out, 0, sizeof *Out);
    if (Class < 0 || Class > 1 || !PoseSeen[Class].Have) return 0;
    const PoseNote *const P = &PoseSeen[Class];
    const double (*M)[4] = P->Matrix;
    double Camera[3], Forward[3], Right[3], Up[3];
    if (!CameraFrame(M, Camera, Forward, Right, Up)) return 0;
    double Light[3] = { P->Light[0], P->Light[1], P->Light[2] }, Direction[3] = { P->Direction[0], P->Direction[1], P->Direction[2] };
    Normalise(Direction);
    for (int Moved = 0; Moved < 2; Moved++) {
        if (Moved) { MoveToApex(Light, Direction); }
        double Rel[3] = { Light[0] - Camera[0], Light[1] - Camera[1], Light[2] - Camera[2] };
        double *const Along = Moved ? &Out->MovedAlong : &Out->Along, *const Side = Moved ? &Out->MovedSide : &Out->Side, *const Height = Moved ? &Out->MovedUp : &Out->Up;
        *Along = Dot(Rel, Forward); *Side = Dot(Rel, Right); *Height = Dot(Rel, Up);
        if (!Moved) Out->Distance = sqrt(Dot(Rel, Rel));
    }
    Out->Angle = acos(fmax(-1.0, fmin(1.0, Dot(Direction, Forward)))) * 180.0 / 3.14159265358979;
    Out->LightW = M[3][0] * P->Light[0] + M[3][1] * P->Light[1] + M[3][2] * P->Light[2] + M[3][3];
    Out->Falloff = P->Falloff; Out->Frame = P->Frame; Out->UnitsPerMetre = UnitsMetre(); Out->ApexMoved = ApexLearned && FrameCount - MaskFrame <= 120;
    Out->Have = 1;
    return 1;
}
/* 0.6.67n: the lights of the last frame the page saw, and solo for one of them. */
int RiotFlashlightShadowLightList(RiotShadowLight *Out, int Room) {
    const int N = LightShownCount < Room ? LightShownCount : Room;
    for (int I = 0; I < N; I++) {
        const LightRow *const L = &LightShown[I];
        Out[I].Class = L->Class; Out[I].Along = L->Place[0]; Out[I].Side = L->Place[1]; Out[I].Up = L->Place[2];
        Out[I].Distance = sqrt(L->Place[0] * L->Place[0] + L->Place[1] * L->Place[1] + L->Place[2] * L->Place[2]); Out[I].Angle = L->Angle; Out[I].Draws = L->Draws;
        for (int F = 0; F < 5; F++) Out[I].Fate[F] = L->Fate[F];
        Out[I].Solo = SoloLightOn && SameLight(L->Class, L->Place, SoloLightClass, SoloLightPlace);
    }
    return N;
}
void RiotFlashlightShadowSoloLight(int On, int Class, double Along, double Side, double Up) {
    SoloLightOn = On != 0; SoloLightClass = Class ? 1 : 0; SoloLightPlace[0] = Along; SoloLightPlace[1] = Side; SoloLightPlace[2] = Up;
    if (On) Log("[shadowmap] [window] solo light on: only the %s draws lit by the light at %.0f ahead, %.0f right, %.0f up of the camera go into the map", Class ? "mask" : "spot", Along, Side, Up);
    else Log("[shadowmap] [window] solo light off");
}
double RiotFlashlightShadowUnitsPerMetre(void) { return UnitsMetre(); }
void RiotFlashlightShadowSolo(int On, int Class, unsigned Vertices, unsigned Primitives) {
    SoloOn = On != 0; SoloClass = Class ? 1 : 0; SoloVertices = Vertices; SoloPrimitives = Primitives;
    Log("[shadowmap] [window] solo %s", On ? (Class ? "on: only the mask shape is drawn into the map" : "on: only one spot shape is drawn into the map") : "off");
    if (On) Log("[shadowmap] [window]   solo shape: %s %ux%u", Class ? "mask" : "spot", Vertices, Primitives);
}
int RiotFlashlightShadowSoloGet(int *Class, unsigned *Vertices, unsigned *Primitives) {
    if (Class) *Class = SoloClass;
    if (Vertices) *Vertices = SoloVertices;
    if (Primitives) *Primitives = SoloPrimitives;
    return SoloOn;
}
void RiotFlashlightShadowNear(float Metres) { NearCut = Metres < 0.0f ? 0.0f : Metres > 3.0f ? 3.0f : Metres; }
float RiotFlashlightShadowNearGet(void) { return NearCut; }
void RiotFlashlightShadowViewSize(int Pixels) { ViewSize = Pixels < 128 ? 128 : Pixels > 1000 ? 1000 : Pixels; }
int RiotFlashlightShadowViewSizeGet(void) { return ViewSize; }
/* The page's "Write to the log": the pose of both lights, the solo, the skip line and the table of shapes as the page shows it. */
void RiotFlashlightShadowWriteLog(const char *Why) {
    char Line[1024];
    RiotFlashlightShadowShapeLine(Line, sizeof Line);
    Log("[shadowmap] [window] %s: frame %u, %d shapes shown; %s; solo %s", Why, ShapeShownFrame, ShapeShownCount, Line, SoloOn ? "on" : "off");
    Log("[shadowmap] [window]   aim limit %.1f degrees, light range %.1f m: draws of other lights left out so far: spot %u, mask %u; lookups of other lights left lit: %u", (double)AimLimit, (double)LightRange, AimRejected[0], AimRejected[1], AimRejectedLookups);
    for (int Class = 0; Class < 2; Class++) {
        RiotShadowPose Pose;
        if (!RiotFlashlightShadowPoseInfo(Class, &Pose)) { Log("[shadowmap] [window]   %s light: no draw seen yet", Class ? "mask" : "spot"); continue; }
        Log("[shadowmap] [window]   %s light (frame %u), seen from the camera: %.0f ahead, %.0f to the right, %.0f up (%.2f m away; the cone's apex moved by the learned back-off: %.0f ahead, %.0f right, %.0f up%s), light depth w %.0f, aim %.1f degrees from the view's forward, fall-off %g",
            Class ? "mask" : "spot", Pose.Frame, Pose.Along, Pose.Side, Pose.Up, Pose.Distance / Pose.UnitsPerMetre, Pose.MovedAlong, Pose.MovedSide, Pose.MovedUp, Pose.ApexMoved ? "" : " (not moved now)", Pose.LightW, Pose.Angle, Pose.Falloff);
    }
    for (int I = 0; I < LightShownCount; I++) {
        const LightRow *const L = &LightShown[I];
        Log("[shadowmap] [window]   light %d (%s): %.0f ahead, %.0f right, %.0f up of the camera (%.2f m), aimed %.1f degrees off the view; %u draws (d %u, a %u, o %u, b %u, s %u)%s", I, L->Class ? "mask" : "spot", L->Place[0], L->Place[1], L->Place[2],
            sqrt(L->Place[0] * L->Place[0] + L->Place[1] * L->Place[1] + L->Place[2] * L->Place[2]) / UnitsMetre(), L->Angle, L->Draws, L->Fate[0], L->Fate[1], L->Fate[2], L->Fate[3], L->Fate[4], SoloLightOn && SameLight(L->Class, L->Place, SoloLightClass, SoloLightPlace) ? " [SOLO]" : "");
    }
    for (int I = 0; I < ShapeShownCount; I++) {
        const ShapeRow *const R = &ShapeShown[I];
        Log("[shadowmap] [window]   %s %ux%u: %u draws (d %u, a %u, o %u, b %u, s %u), nearest origin %.0f%s%s", R->Class ? "mask" : "spot", R->Vertices, R->Primitives, R->Draws, R->Fate[0], R->Fate[1], R->Fate[2], R->Fate[3], R->Fate[4], R->Nearest,
            R->Behind ? ", behind the camera: " : "", R->Behind ? "yes" : "");
    }
}
static int SkipByIndex(unsigned Index) {
    for (int I = 0; I < SkipDrawCount; I++) if (SkipDraws[I] == Index) return 1;
    return 0;
}
static void ReadSkipDraws(void) {
    char Text[128];
    IniText("Debug", "ShadowMapSkipDraws", "", Text, sizeof Text);
    SkipDrawCount = 0;
    for (const char *At = Text; *At && SkipDrawCount < MostSkipDraws;) {
        while (*At == ' ' || *At == ',') At++;
        if (*At < '0' || *At > '9') break;
        unsigned Value = 0;
        while (*At >= '0' && *At <= '9') Value = Value * 10 + (unsigned)(*At++ - '0');
        SkipDraws[SkipDrawCount++] = Value;
    }
    if (SkipDrawCount) Log("[shadowmap] [Debug] ShadowMapSkipDraws=%s: those draws (counting from 0 in the frame) are left out of the depth map", Text);
    DumpKey = IniInt("Debug", "ShadowMapDumpKey", 120);
    if (DumpKey > 0) Log("[shadowmap] [Debug] ShadowMapDumpKey=%d: pressing it lists every draw of the next frame (index, kind, vertices, primitives, what became of it, where its object's origin is on the screen)", DumpKey);
}
int RiotFlashlightShadowDumping(void) { return DumpThisFrame; }

/* 0.6.51y: a cut-out draw of a vertex shader with no spot block and no mask (the fence). Its own matrix is Own (c0 to c3); Mask is the pose of the last mask draw of this frame (its matrix in rows 0 to 3, the
 * flashlight apex in its object space in row 4, the direction in row 5 with the fall-off in w). Both matrices take an object space to the same clip space, so the apex in this draw space is
 * inverse(Own) * Mask * apex, and the direction is the same for a point one unit along it. The draw is then recorded as a mask draw is: the apex is already where the map is made from. */
void RiotFlashlightShadowRecordCutout(void *D3D, int Indexed, unsigned long Type, int Base, unsigned MinIndex, unsigned Vertices, unsigned Start, unsigned Count, const float Own[][4], const float Mask[][4]) {
    Matrix A, B, AInverse;
    for (int R = 0; R < 4; R++) for (int C = 0; C < 4; C++) { A[R][C] = Own[R][C]; B[R][C] = Mask[R][C]; }
    if (!Invert(AInverse, A)) return;
    double Mine[2][3];   /* the apex, and the point one unit along the direction from it, in this draw object space */
    for (int K = 0; K < 2; K++) {
        const double P[4] = { Mask[4][0] + (K ? Mask[5][0] : 0.0), Mask[4][1] + (K ? Mask[5][1] : 0.0), Mask[4][2] + (K ? Mask[5][2] : 0.0), 1.0 };
        double Clip[4], Back[4];
        for (int R = 0; R < 4; R++) Clip[R] = B[R][0] * P[0] + B[R][1] * P[1] + B[R][2] * P[2] + B[R][3] * P[3];
        for (int R = 0; R < 4; R++) Back[R] = AInverse[R][0] * Clip[0] + AInverse[R][1] * Clip[1] + AInverse[R][2] * Clip[2] + AInverse[R][3] * Clip[3];
        if (fabs(Back[3]) < 1e-12) return;
        for (int I = 0; I < 3; I++) Mine[K][I] = Back[I] / Back[3];
    }
    double Direction[3] = { Mine[1][0] - Mine[0][0], Mine[1][1] - Mine[0][1], Mine[1][2] - Mine[0][2] };
    if (Dot(Direction, Direction) < 1e-18) return;
    Normalise(Direction);
    float Block[6][4];
    memcpy(Block, Own, sizeof(float) * 16);
    for (int I = 0; I < 3; I++) { Block[4][I] = (float)Mine[0][I]; Block[5][I] = (float)Direction[I]; }
    Block[4][3] = 0.0f; Block[5][3] = Mask[5][3];
    RiotFlashlightShadowForceOccluder();
    CutoutNext = 1;
    RiotFlashlightShadowRecord(D3D, Indexed, Type, Base, MinIndex, Vertices, Start, Count, (const float (*)[4])Block, 4, 1);
    CutoutNext = 0; ForceNext = 0;   /* if the record returned early the flags must not reach the next draw */
}

/* 0.6.56r: the pose of the flashlight as the last spot draw of this frame or of the frame before gave it, in the same layout as a mask draw's pose, for the cut-out draws when the level has no mask draws
 * (the 0.6.56q logs read "cone mask draws 0" in every frame, and the fence needs a pose to be recorded at all). 1 when there is one. */
int RiotFlashlightShadowSpotPose(float Pose[6][4]) {
    if (!SpotPoseHave || SpotPoseFrame + 1 < FrameCount) return 0;
    memcpy(Pose, SpotPose, sizeof SpotPose);
    return 1;
}

static void NoteDump(const Recorded *R, unsigned Index, char Fate, int Cut) {
    if (DumpCount >= MostDump) return;
    DumpList[DumpCount].Index = Index; DumpList[DumpCount].Vertices = R->NumVertices; DumpList[DumpCount].Primitives = R->Count;
    DumpList[DumpCount].Class = R->Forced; DumpList[DumpCount].Fate = Fate;
    memcpy(DumpList[DumpCount].Live, LiveState, sizeof LiveState);
    DumpList[DumpCount].X = R->Matrix[0][3]; DumpList[DumpCount].Y = R->Matrix[1][3]; DumpList[DumpCount].W = R->Matrix[3][3];
    const Consumer *const C = CutFind(R, 1);
    DumpList[DumpCount].HaveConsumer = C != NULL; DumpList[DumpCount].Cut = Cut;
    if (C) DumpList[DumpCount].Seen = *C;
    DumpCount++;
}
static void PrintDump(unsigned Frame) {
    Log("[shadowmap] dump of frame %u: %d draws (fate: d = drawn into the map, o = another camera, b = blended and left out, a = blended but admitted with its alpha (FlashlightShadowBlendedRef), s = left out by the Skip keys); the origin is given as the fraction of the screen from the left and from the top, then its depth in front of the camera; then the texture and alpha test the game used when it drew the object itself (0.6.51o)", Frame, DumpCount);
    for (int I = 0; I < DumpCount; I++) {
        const double W = DumpList[I].W;
        char Where[96], Wear[200];
        if (W > 0.0001) snprintf(Where, sizeof Where, "origin at (%.3f, %.3f), %.2f deep", (DumpList[I].X / W + 1.0) / 2.0, (1.0 - DumpList[I].Y / W) / 2.0, W);
        else snprintf(Where, sizeof Where, "origin behind the camera");
        if (DumpList[I].HaveConsumer) {
            char Name[16];
            const Consumer *const C = &DumpList[I].Seen;
            FormatName(C->Format, Name, sizeof Name);
            snprintf(Wear, sizeof Wear, "texture %s %ux%u, %u level(s), alpha test %s (function %lu, reference %lu)", Name, (unsigned)C->Width, (unsigned)C->Height, (unsigned)C->Levels, C->AlphaTest ? "ON" : "off", (unsigned long)C->AlphaFunc, (unsigned long)C->AlphaRef);
        } else snprintf(Wear, sizeof Wear, "the game's own draw of it was not seen");
        Log("[shadowmap]   draw %u: %s %u vertices %u primitives %c%s, %s; %s; at the draw: %s", DumpList[I].Index, DumpList[I].Class ? "mask" : "spot", DumpList[I].Vertices, DumpList[I].Primitives, DumpList[I].Fate, DumpList[I].Cut ? " (drawn with the texture's alpha)" : "", Where, Wear, DumpList[I].Live);
    }
    DumpCount = 0;
}

static void NoteMaskApex(const Recorded *R) {
    for (int I = 0; I < 4; I++) {
        MaskClip[I] = R->Matrix[I][0] * R->Light[0] + R->Matrix[I][1] * R->Light[1] + R->Matrix[I][2] * R->Light[2] + R->Matrix[I][3];
        MaskDirClip[I] = R->Matrix[I][0] * R->Direction[0] + R->Matrix[I][1] * R->Direction[1] + R->Matrix[I][2] * R->Direction[2];
    }
    MaskKnown = 1; MaskFrame = FrameCount;
}

/* The cone's apex in the space of a draw, and how it sits against the draw's own light: distance, the part along the beam, the part across it, the angle between the directions. */
static int MeasureApex(const Recorded *R, double Apex[3], double *Total, double *Along, double *Across, double *Angle) {
    if (!MaskKnown) return 0;
    Matrix Source, Inverse;
    memcpy(Source, R->Matrix, sizeof Source);
    if (!Invert(Inverse, Source)) return 0;
    double P[4], D[4];
    for (int I = 0; I < 4; I++) {
        P[I] = Inverse[I][0] * MaskClip[0] + Inverse[I][1] * MaskClip[1] + Inverse[I][2] * MaskClip[2] + Inverse[I][3] * MaskClip[3];
        D[I] = Inverse[I][0] * MaskDirClip[0] + Inverse[I][1] * MaskDirClip[1] + Inverse[I][2] * MaskDirClip[2] + Inverse[I][3] * MaskDirClip[3];
    }
    if (fabs(P[3]) < 1e-12) return 0;
    for (int I = 0; I < 3; I++) Apex[I] = P[I] / P[3];
    double Delta[3] = { Apex[0] - R->Light[0], Apex[1] - R->Light[1], Apex[2] - R->Light[2] }, Forward[3] = { R->Direction[0], R->Direction[1], R->Direction[2] }, Mask[3] = { D[0], D[1], D[2] };
    Normalise(Forward); Normalise(Mask);
    *Total = sqrt(Dot(Delta, Delta)); *Along = Dot(Delta, Forward);
    const double Square = *Total * *Total - *Along * *Along;
    *Across = Square > 0.0 ? sqrt(Square) : 0.0;
    double Cosine = Dot(Forward, Mask); if (Cosine > 1.0) Cosine = 1.0; if (Cosine < -1.0) Cosine = -1.0;
    *Angle = acos(Cosine) * 180.0 / 3.14159265358979;
    return 1;
}

static void LearnApexBack(const Recorded *R) {
    double Apex[3], Total, Along, Across, Angle;
    if (MaskFrame != FrameCount || !MeasureApex(R, Apex, &Total, &Along, &Across, &Angle)) return;   /* only against this frame's mask: the camera moves between frames */
    if (Angle > 2.0 || Across > 0.3 || Along < 1.0 || Along > 8.0) return;   /* another light (a lamp, a character's own), not the flashlight */
    ApexBack = ApexLearned ? 0.8 * ApexBack + 0.2 * Along : Along;
    ApexLearned = 1;
}

static void MoveToApex(double Light[3], const double Direction[3]) {
    if (!ApexLearned || FrameCount - MaskFrame > 120) return;
    double Forward[3] = { Direction[0], Direction[1], Direction[2] };
    Normalise(Forward);
    for (int I = 0; I < 3; I++) Light[I] += ApexBack * Forward[I];
}

static void DescribeMaskApex(const Recorded *R, char *Out, size_t Size) {
    double Apex[3], Total, Along, Across, Angle;
    Out[0] = 0;
    if (R->Forced || !MeasureApex(R, Apex, &Total, &Along, &Across, &Angle)) return;
    snprintf(Out, Size, "; the cone's apex in this space (%.1f %.1f %.1f), %.2f from the light used (%.2f along the beam, %.2f across), directions %.2f degrees apart, spot light moved %.2f toward it", Apex[0], Apex[1], Apex[2], Total, Along, Across, Angle, ApexLearned ? ApexBack : 0.0);
}

static int SameScreen(int K, const double M[4][4], const double Light[3], int SetReference) {
    double X, Y;
    if (!ScreenPlace(M, Light, &X, &Y)) return 0;
    if (!RefReady[K]) { if (SetReference) { RefReady[K] = 1; RefNdc[K][0] = X; RefNdc[K][1] = Y; } return 1; }
    return fabs(X - RefNdc[K][0]) < 0.05 && fabs(Y - RefNdc[K][1]) < 0.05;
}

/* The flashlight's view and projection in the object space of the draw whose light this is: x and y with a 40 degree half angle, w = the distance along the
 * flashlight, z = the same stretched so that z / w goes from 0 at the near plane to 1 at the far plane. Up is the hint for "up" (the camera's, see CameraUp; NULL = the model's y). */
static void LightBasis(const double Direction[3], const double *UpHint, double F[3], double Right[3], double Up[3]) {
    double Hint[3] = { 0, 1, 0 };
    if (UpHint) for (int I = 0; I < 3; I++) Hint[I] = UpHint[I];
    for (int I = 0; I < 3; I++) F[I] = Direction[I];
    Normalise(F);
    if (fabs(Dot(F, Hint)) > 0.99) { Hint[0] = 1; Hint[1] = 0; Hint[2] = 0; }
    Cross(Right, Hint, F); Normalise(Right);
    Cross(Up, F, Right);
}

static void BuildLight(Matrix L, const double Light[3], const double Direction[3], double Falloff, const double *UpHint, double *FarOut) {
    double F[3], Right[3], Up[3];
    LightBasis(Direction, UpHint, F, Right, Up);
    const double Far = Falloff > 0 ? 1.0 / sqrt(Falloff) : 24576.0, Scale = 1.0 / tan((double)HalfAngle * 3.14159265358979 / 180.0);
    double Near = Far / 60.0;
    if (NearCut > 0.0f) { const double Wanted = (double)NearCut * UnitsMetre(); if (Wanted > Near) Near = Wanted; if (Near > Far * 0.5) Near = Far * 0.5; }   /* 0.6.67s */
    const double A = Far / (Far - Near);
    memset(L, 0, sizeof(Matrix));
    /* The first row is negated: the game's space is mirrored against a left-handed Right = Up x Forward (measured on the corner view of mode 3, which came out left to right). */
    for (int I = 0; I < 3; I++) { L[0][I] = -Scale * Right[I]; L[1][I] = Scale * Up[I]; L[2][I] = A * F[I]; L[3][I] = F[I]; }
    L[0][3] = Scale * Dot(Right, Light); L[1][3] = -Scale * Dot(Up, Light);
    L[2][3] = -A * Dot(F, Light) - A * Near; L[3][3] = -Dot(F, Light);
    *FarOut = Far;
}

static void LightMatrix(Matrix L, const Recorded *R, const double *UpHint, double *FarOut) { BuildLight(L, R->Light, R->Direction, R->Falloff, UpHint, FarOut); }

/* ================================================================ Resources */
static void ReleaseResources(void) {
    if (Block) { IDirect3DStateBlock9_Release(Block); Block = NULL; }
    for (int I = 0; I < 2; I++) if (MapSurface[I]) { IDirect3DSurface9_Release(MapSurface[I]); MapSurface[I] = NULL; }
    if (DepthSurface) { IDirect3DSurface9_Release(DepthSurface); DepthSurface = NULL; }
    for (int I = 0; I < 2; I++) if (MapTexture[I]) { IDirect3DTexture9_Release(MapTexture[I]); MapTexture[I] = NULL; }
    for (int I = 0; I < 2; I++) if (NearSurface[I]) { IDirect3DSurface9_Release(NearSurface[I]); NearSurface[I] = NULL; }
    if (NearDepth) { IDirect3DSurface9_Release(NearDepth); NearDepth = NULL; }
    for (int I = 0; I < 2; I++) if (NearTexture[I]) { IDirect3DTexture9_Release(NearTexture[I]); NearTexture[I] = NULL; }
    Complete = 0; Cur = 0;
}

void RiotFlashlightShadowRelease(void) {
    Forget();
    ConsumerReleaseAll();
    ReleaseResources();
}

static int CreateResources(void) {
    if (MapTexture[0] && MapTexture[1] && Block) return 1;
    ReleaseResources();
    HRESULT Result = S_OK;
    for (int I = 0; I < 2; I++) {
        Result = IDirect3DDevice9_CreateTexture(Device, MapSize, MapSize, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &MapTexture[I], NULL);
        if (FAILED(Result)) { Log("[shadowmap] the R32F render target was refused: 0x%08lX", (unsigned long)Result); return 0; }
        IDirect3DTexture9_GetSurfaceLevel(MapTexture[I], 0, &MapSurface[I]);
    }
    static const D3DFORMAT Formats[] = { D3DFMT_D24X8, D3DFMT_D24S8, D3DFMT_D16 };
    for (unsigned I = 0; I < 3 && !DepthSurface; I++)
        if (SUCCEEDED(IDirect3DDevice9_CreateDepthStencilSurface(Device, MapSize, MapSize, Formats[I], D3DMULTISAMPLE_NONE, 0, TRUE, &DepthSurface, NULL)))
            Log("[shadowmap] depth buffer format %d", (int)Formats[I]);
    if (!DepthSurface) { Log("[shadowmap] no depth buffer could be made"); return 0; }
    if (Cascade) {   /* 0.6.76a: not fatal; without them the cascade is off and the full map alone is read */
        D3DSURFACE_DESC Desc;
        int Made = 1;
        if (FAILED(IDirect3DSurface9_GetDesc(DepthSurface, &Desc))) Made = 0;
        for (int I = 0; I < 2 && Made; I++) {
            if (FAILED(IDirect3DDevice9_CreateTexture(Device, MapSize, MapSize, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &NearTexture[I], NULL))) Made = 0;
            else IDirect3DTexture9_GetSurfaceLevel(NearTexture[I], 0, &NearSurface[I]);
        }
        if (Made && FAILED(IDirect3DDevice9_CreateDepthStencilSurface(Device, MapSize, MapSize, Desc.Format, D3DMULTISAMPLE_NONE, 0, TRUE, &NearDepth, NULL))) Made = 0;
        if (!Made) {
            for (int I = 0; I < 2; I++) { if (NearSurface[I]) { IDirect3DSurface9_Release(NearSurface[I]); NearSurface[I] = NULL; } if (NearTexture[I]) { IDirect3DTexture9_Release(NearTexture[I]); NearTexture[I] = NULL; } }
            if (NearDepth) { IDirect3DSurface9_Release(NearDepth); NearDepth = NULL; }
            Cascade = 0;
            Log("[shadowmap] the near map could not be made (a render target or a depth buffer was refused): the cascade is off");
        } else Log("[shadowmap] the near map (R32F %dx%d, two of them) and its depth buffer were made", MapSize, MapSize);
    }
    if (!DepthVertex) {
        Result = IDirect3DDevice9_CreateVertexShader(Device, (const DWORD *)RiotShaderDepthVertex, &DepthVertex);
        Log("[shadowmap] vertex shader of the depth pass (vs_1_1, %u dwords): 0x%08lX", RiotShaderDepthVertexDwords, (unsigned long)Result);
        if (FAILED(Result)) return 0;
    }
    if (!DepthPixel) {
        Result = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderDepthPixel, &DepthPixel);
        Log("[shadowmap] pixel shader of the depth pass (ps_2_0, %u dwords): 0x%08lX", RiotShaderDepthPixelDwords, (unsigned long)Result);
        if (FAILED(Result)) return 0;
    }
    if (!DepthVertexCut) {   /* not fatal: without the pair the depth pass keeps ignoring textures */
        Result = IDirect3DDevice9_CreateVertexShader(Device, (const DWORD *)RiotShaderDepthVertexCut, &DepthVertexCut);
        Log("[shadowmap] vertex shader of the depth pass with texture coordinates (%u dwords): 0x%08lX", RiotShaderDepthVertexCutDwords, (unsigned long)Result);
        if (FAILED(Result)) DepthVertexCut = NULL;
    }
    if (!CutDeclaration) {
        static const D3DVERTEXELEMENT9 Elements[] = { { 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 }, { 2, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 }, D3DDECL_END() };
        Result = IDirect3DDevice9_CreateVertexDeclaration(Device, Elements, &CutDeclaration);
        Log("[shadowmap] vertex declaration of the depth pass with texture coordinates (position in stream 0, texcoord in stream 2): 0x%08lX", (unsigned long)Result);
        if (FAILED(Result)) CutDeclaration = NULL;
    }
    if (!DepthPixelCut) {   /* the first form the driver accepts. 0.6.51q: all four forms (two interpolators) were refused with 0x8876086C, so 0.6.51r has one interpolator and, if all fail again, three control shaders to say which part is refused */
        static const struct { const unsigned long *Code; const unsigned *Dwords; const char *Name; } Forms[] = {
            { RiotShaderDepthPixelCut, &RiotShaderDepthPixelCutDwords, "texkill r2" },
            { RiotShaderDepthPixelCutXyz, &RiotShaderDepthPixelCutXyzDwords, "texkill r2.xyz" },
            { RiotShaderDepthPixelCutDepthX, &RiotShaderDepthPixelCutDepthXDwords, "oDepth.x with the colour and depth of nothing" },
            { RiotShaderDepthPixelCutDepthW, &RiotShaderDepthPixelCutDepthWDwords, "oDepth with the colour and depth of nothing" } };
        for (unsigned F = 0; F < sizeof Forms / sizeof Forms[0] && !DepthPixelCut; F++) {
            Result = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)Forms[F].Code, &DepthPixelCut);
            Log("[shadowmap] pixel shader of the depth pass with the alpha test, form \"%s\" (ps_2_0, %u dwords): 0x%08lX%s", Forms[F].Name, *Forms[F].Dwords, (unsigned long)Result, SUCCEEDED(Result) ? ", used" : "");
            if (FAILED(Result)) DepthPixelCut = NULL;
        }
        if (!DepthPixelCut) {   /* measurement: which part does the driver refuse? Created only to be logged and released. */
            static const struct { const unsigned long *Code; const unsigned *Dwords; const char *Name; } Controls[] = {
                { RiotShaderDiagTexldSub, &RiotShaderDiagTexldSubDwords, "control: texture read plus sub r2, r1.w, c1.x (refused in 0.6.51r)" },
                { RiotShaderDiagAdd, &RiotShaderDiagAddDwords, "control: texture read plus add r2, r1.w, c1.x" },
                { RiotShaderDiagMovKill, &RiotShaderDiagMovKillDwords, "control: texture read plus mov r2, r1.w and texkill r2" },
                { RiotShaderDiagSubTemp, &RiotShaderDiagSubTempDwords, "control: texture read plus sub r2, r1.w, r1.x (no constant)" } };
            for (unsigned F = 0; F < sizeof Controls / sizeof Controls[0]; F++) {
                IDirect3DPixelShader9 *Probe = NULL;
                Result = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)Controls[F].Code, &Probe);
                Log("[shadowmap] pixel shader of the depth pass, %s (ps_2_0, %u dwords): 0x%08lX", Controls[F].Name, *Controls[F].Dwords, (unsigned long)Result);
                if (Probe) IDirect3DPixelShader9_Release(Probe);
            }
        }
    }
    if (!ViewPixel) {
        Result = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderDepthView, &ViewPixel);
        Log("[shadowmap] pixel shader of the view (ps_2_0, %u dwords): 0x%08lX", RiotShaderDepthViewDwords, (unsigned long)Result);
        if (FAILED(Result)) return 0;
    }
    Result = IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Block);
    if (FAILED(Result)) { Log("[shadowmap] the state block could not be made: 0x%08lX", (unsigned long)Result); return 0; }
    return 1;
}


/* What each step of a replay answered, so a refusal cannot pass unseen (0.6.44d ignored every answer): the first refusal of a step is logged, the counts go in the frame's line. */
enum { StepGetTarget, StepGetDepth, StepGetViewport, StepSetTarget, StepSetDepth, StepSetViewport, StepClear, StepSetStates, StepSetConstants, StepSetDeclaration,
       StepSetStream, StepSetIndices, StepDraw, StepCapture, StepApply, StepRestoreTarget, StepRestoreDepth, StepRestoreViewport,
       StepGetRenderState, StepGetVertexShader, StepGetPixelShader, StepGetVertexConstants, StepGetPixelConstants, StepGetIndices, StepRestoreState, StepView, Steps };
static const char *const StepNames[Steps] = { "GetRenderTarget", "GetDepthStencilSurface", "GetViewport", "SetRenderTarget(map)", "SetDepthStencilSurface(map)", "SetViewport(map)",
    "Clear", "SetRenderState/SetShader", "SetVertexShaderConstantF", "SetVertexDeclaration", "SetStreamSource", "SetIndices", "Draw", "StateBlock Capture", "StateBlock Apply",
    "SetRenderTarget(game)", "SetDepthStencilSurface(game)", "SetViewport(game)",
    "GetRenderState", "GetVertexShader", "GetPixelShader", "GetVertexShaderConstantF", "GetPixelShaderConstantF", "GetIndices", "putting the game's state back", "DrawPrimitiveUP(view)" };
static unsigned StepFailures[Steps], Aborted, LastFrame;
static HRESULT StepFirst[Steps];

static HRESULT Note(int Step, HRESULT Result) {
    if (FAILED(Result)) {
        if (!StepFailures[Step]) { StepFirst[Step] = Result; Log("[shadowmap] %s refused: 0x%08lX (after frame %u)", StepNames[Step], (unsigned long)Result, LastFrame); }
        StepFailures[Step]++;
    }
    return Result;
}

static void Refusals(char *Out, size_t Size) {
    size_t Used = 0;
    Out[0] = 0;
    for (int I = 0; I < Steps && Used + 64 < Size; I++)
        if (StepFailures[I]) Used += (size_t)snprintf(Out + Used, Size - Used, "%s %ux (0x%08lX); ", StepNames[I], StepFailures[I], (unsigned long)StepFirst[I]);
    if (!Used) snprintf(Out, Size, "none");
}

/* The render states the replay changes, and what it changes them to. */
static const DWORD TouchedStates[] = { D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ZFUNC, D3DRS_CULLMODE, D3DRS_ALPHABLENDENABLE, D3DRS_ALPHATESTENABLE, D3DRS_STENCILENABLE,
                                       D3DRS_SCISSORTESTENABLE, D3DRS_FOGENABLE, D3DRS_COLORWRITEENABLE, D3DRS_SRGBWRITEENABLE };
static const DWORD ReplayValues[] = { TRUE, TRUE, D3DCMP_LESSEQUAL, D3DCULL_NONE, FALSE, FALSE, FALSE, FALSE, FALSE, 0xF, FALSE };
enum { StatesTouched = sizeof TouchedStates / sizeof TouchedStates[0] };

static HRESULT SetReplayStates(double Far) {
    HRESULT First = D3D_OK, Each;
#define Try(Call) do { Each = (Call); if (FAILED(Each) && SUCCEEDED(First)) First = Each; } while (0)
    for (int I = 0; I < StatesTouched; I++) Try(IDirect3DDevice9_SetRenderState(Device, TouchedStates[I], ReplayValues[I]));
    Try(IDirect3DDevice9_SetVertexShader(Device, DepthVertex));
    Try(IDirect3DDevice9_SetPixelShader(Device, DepthPixel));
    const float Reach[4] = { (float)(1.0 / Far), 0, 0, 0 };
    Try(IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, Reach, 1));
#undef Try
    return First;
}

/* What the replay changes and must put back (0.6.44e: a state block's Capture and Apply around each draw spoiled the game's picture even with nothing drawn, ShadowMap=6). */
typedef struct {
    DWORD States[StatesTouched];
    IDirect3DVertexShader9 *VertexShader;
    IDirect3DPixelShader9 *PixelShader;
    IDirect3DIndexBuffer9 *Indices;
    float VertexConstants[16], PixelConstant[12];
} Saved;

static HRESULT SaveState(Saved *S) {
    HRESULT First = D3D_OK, Each;
    memset(S, 0, sizeof *S);
#define Keep(Call) do { Each = (Call); if (FAILED(Each) && SUCCEEDED(First)) First = Each; } while (0)
    for (int I = 0; I < StatesTouched; I++) Keep(Note(StepGetRenderState, IDirect3DDevice9_GetRenderState(Device, TouchedStates[I], &S->States[I])));
    Keep(Note(StepGetVertexShader, IDirect3DDevice9_GetVertexShader(Device, &S->VertexShader)));
    Keep(Note(StepGetPixelShader, IDirect3DDevice9_GetPixelShader(Device, &S->PixelShader)));
    Keep(Note(StepGetVertexConstants, IDirect3DDevice9_GetVertexShaderConstantF(Device, 0, S->VertexConstants, 4)));
    Keep(Note(StepGetPixelConstants, IDirect3DDevice9_GetPixelShaderConstantF(Device, 0, S->PixelConstant, 3)));
    Keep(Note(StepGetIndices, IDirect3DDevice9_GetIndices(Device, &S->Indices)));
#undef Keep
    return First;
}

static void ReleaseSaved(Saved *S) {
    if (S->VertexShader) IDirect3DVertexShader9_Release(S->VertexShader);
    if (S->PixelShader) IDirect3DPixelShader9_Release(S->PixelShader);
    if (S->Indices) IDirect3DIndexBuffer9_Release(S->Indices);
    memset(S, 0, sizeof *S);
}

/* The draw's own buffers and declaration were the game's current ones when it was recorded, so they are what goes back. */
static void RestoreState(const Saved *S, const Recorded *R) {
    HRESULT First = D3D_OK, Each;
#define Keep(Call) do { Each = (Call); if (FAILED(Each) && SUCCEEDED(First)) First = Each; } while (0)
    for (int I = 0; I < StatesTouched; I++) Keep(IDirect3DDevice9_SetRenderState(Device, TouchedStates[I], S->States[I]));
    Keep(IDirect3DDevice9_SetVertexShader(Device, S->VertexShader));
    Keep(IDirect3DDevice9_SetPixelShader(Device, S->PixelShader));
    Keep(IDirect3DDevice9_SetVertexShaderConstantF(Device, 0, S->VertexConstants, 4));
    Keep(IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, S->PixelConstant, 3));
    Keep(IDirect3DDevice9_SetIndices(Device, S->Indices));
    Keep(IDirect3DDevice9_SetVertexDeclaration(Device, R->Declaration));
    Keep(IDirect3DDevice9_SetStreamSource(Device, 0, R->Vertices, R->Offset, R->Stride));
#undef Keep
    Note(StepRestoreState, First);
}

/* Draws one recorded draw with the given object -> clip matrix (only sets everything up when Draw is 0). Returns the first refusal. */
static HRESULT DrawRecorded(const Recorded *D, Matrix Full, int Draw) {
    float Rows[16];
    HRESULT First = D3D_OK, Each;
    for (int R = 0; R < 4; R++) for (int C = 0; C < 4; C++) Rows[R * 4 + C] = (float)Full[R][C];
    Each = Note(StepSetConstants, IDirect3DDevice9_SetVertexShaderConstantF(Device, 0, Rows, 4)); if (FAILED(Each)) First = Each;
    const Consumer *const Cutting = (const Consumer *)CutUv;
    Each = Note(StepSetDeclaration, IDirect3DDevice9_SetVertexDeclaration(Device, Cutting ? CutDeclaration : D->Declaration)); if (FAILED(Each) && SUCCEEDED(First)) First = Each;
    if (Cutting) { Each = Note(StepSetStream, IDirect3DDevice9_SetStreamSource(Device, 2, Cutting->Uv, Cutting->UvOffset, Cutting->UvStride)); if (FAILED(Each) && SUCCEEDED(First)) First = Each; }
    Each = Note(StepSetStream, IDirect3DDevice9_SetStreamSource(Device, 0, D->Vertices, D->Offset, D->Stride)); if (FAILED(Each) && SUCCEEDED(First)) First = Each;
    if (D->Indexed) { Each = Note(StepSetIndices, IDirect3DDevice9_SetIndices(Device, D->Indices)); if (FAILED(Each) && SUCCEEDED(First)) First = Each; }
    if (Draw && SUCCEEDED(First)) {
        Each = Note(StepDraw, D->Indexed ? IDirect3DDevice9_DrawIndexedPrimitive(Device, (D3DPRIMITIVETYPE)D->Type, D->Base, D->MinIndex, D->NumVertices, D->Start, D->Count)
                                          : IDirect3DDevice9_DrawPrimitive(Device, (D3DPRIMITIVETYPE)D->Type, D->Start, D->Count));
        if (FAILED(Each)) First = Each;
    }
    return First;
}

/* 0.6.45h: the frame number as 16 white or black squares (most significant bit left) under the corner view, so a frame of a video can be found in the log. */
static void DrawStamp(unsigned Frame) {
    enum { Cell = 16, Bits = 16 };
    const LONG X0 = 16, Y0 = 16 + ViewSize + 8;
    D3DRECT Back = { X0 - 2, Y0 - 2, X0 + Cell * Bits + 2, Y0 + Cell + 2 }, One[Bits];
    DWORD Count = 0;
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_Clear(Device, 1, &Back, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0);
    for (int I = 0; I < Bits; I++)
        if (Frame & (1u << (Bits - 1 - I))) { One[Count].x1 = X0 + I * Cell + 1; One[Count].y1 = Y0 + 1; One[Count].x2 = X0 + (I + 1) * Cell - 1; One[Count].y2 = Y0 + Cell - 1; Count++; }
    if (Count) IDirect3DDevice9_Clear(Device, Count, One, D3DCLEAR_TARGET, 0xFFFFFFFF, 1.0f, 0);
}

static void DrawCornerView(void) {
    const float Left = 16.0f, Top = 16.0f, Size = (float)ViewSize;
    const float Quad[4][6] = { { Left, Top, 0, 1, 0, 0 }, { Left + Size, Top, 0, 1, 1, 0 }, { Left, Top + Size, 0, 1, 0, 1 }, { Left + Size, Top + Size, 0, 1, 1, 1 } };
    const float One[4] = { 1, 0.9999f, 0, 0 }, Empty[4] = { 0.0f, 0.1f, 0.35f, 1.0f };
    /* The inline modes put the game's states back before this runs, so the quad must not rely on what the replay left set: fog, blending, colour mask,
     * scissor and the viewport are the game's own here (the end-of-frame replay had set them, which is why the square worked in modes 1 and 2). */
    for (int I = 0; I < StatesTouched; I++) IDirect3DDevice9_SetRenderState(Device, TouchedStates[I], ReplayValues[I]);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_STENCILENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_FOGENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DSurface9 *Target = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Target)) && Target) {
        D3DSURFACE_DESC Desc;
        if (SUCCEEDED(IDirect3DSurface9_GetDesc(Target, &Desc))) {
            const D3DVIEWPORT9 Full = { 0, 0, Desc.Width, Desc.Height, 0.0f, 1.0f };
            IDirect3DDevice9_SetViewport(Device, &Full);
        }
        IDirect3DSurface9_Release(Target);
    }
    IDirect3DDevice9_SetVertexShader(Device, NULL);
    IDirect3DDevice9_SetFVF(Device, D3DFVF_XYZRHW | D3DFVF_TEX1);
    IDirect3DDevice9_SetPixelShader(Device, ViewPixel);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, One, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, Empty, 1);
    IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)MapTexture[Cur]);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    Note(StepView, IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Quad, sizeof Quad[0]));
}


/* 0.6.56t (measurement): in a sampled frame, every cut-out/mask draw has its vertices read and counted against the flashlight's clip volume (Full) and the camera's (R->Matrix); a summary line
 * at the end of the frame says how many of the draws that are on the camera's screen are inside the flashlight's volume. The first few on screen are described one by one, and so are the first spot draws.
 * The position is a float3 at offset 0 of stream 0 (the layout log shows it). */
static int ProbeOn;
static unsigned ProbeLeft[2], ProbeCut, ProbeCutOnScreen, ProbeCutOnScreenSeen, ProbeCutOnScreenAll;
static void ProbeDraw(const Recorded *R, Matrix Full, double Far) {
    if (!ProbeOn || R->Stride < 12 || !R->NumVertices) return;
    const int Kind = R->Forced ? 1 : 0;
    void *Data = NULL;
    const UINT At = R->Offset + (UINT)(R->Base + (int)R->MinIndex) * R->Stride;
    if (FAILED(IDirect3DVertexBuffer9_Lock(R->Vertices, At, R->NumVertices * R->Stride, &Data, D3DLOCK_READONLY)) || !Data) return;
    unsigned InFull = 0, InOwn = 0, Behind = 0;
    double WMin = 1e300, WMax = -1e300, Centre[3] = { 0, 0, 0 };
    for (unsigned V = 0; V < R->NumVertices; V++) {
        const float *P = (const float *)((const char *)Data + (size_t)V * R->Stride);
        for (int I = 0; I < 3; I++) Centre[I] += P[I];
        for (int K = 0; K < 2; K++) {
            const double (*M)[4] = K ? Full : R->Matrix;
            double C[4];
            for (int Row = 0; Row < 4; Row++) C[Row] = M[Row][0] * P[0] + M[Row][1] * P[1] + M[Row][2] * P[2] + M[Row][3];
            const int In = C[3] > 0 && fabs(C[0]) <= C[3] && fabs(C[1]) <= C[3] && C[2] >= 0 && C[2] <= C[3];
            if (K) { InFull += In; if (C[3] <= 0) Behind++; if (C[3] < WMin) WMin = C[3]; if (C[3] > WMax) WMax = C[3]; } else InOwn += In;
        }
    }
    IDirect3DVertexBuffer9_Unlock(R->Vertices);
    if (Kind) {
        ProbeCut++;
        if (InOwn) { ProbeCutOnScreen++; if (InFull) ProbeCutOnScreenSeen++; if (InFull == R->NumVertices) ProbeCutOnScreenAll++; }
    }
    if (ProbeLeft[Kind] == 0 || (Kind && !InOwn)) return;
    ProbeLeft[Kind]--;
    for (int I = 0; I < 3; I++) Centre[I] /= R->NumVertices;
    double To[3] = { Centre[0] - R->Light[0], Centre[1] - R->Light[1], Centre[2] - R->Light[2] }, Dir[3] = { R->Direction[0], R->Direction[1], R->Direction[2] };
    const double Distance = sqrt(Dot(To, To));
    Normalise(Dir);
    double Cosine = Distance > 0 ? Dot(To, Dir) / Distance : 0;
    if (Cosine > 1) Cosine = 1;
    if (Cosine < -1) Cosine = -1;
    Log("[probe] frame %u: %s draw %ux%u: vertices inside the flashlight's clip volume %u of %u (behind it %u), inside the camera's %u; flashlight depth of the vertices %.1f to %.1f, far plane %.1f; "
        "centre of the draw is %.1f from the light, %.1f degrees off the beam (the cone's half angle is 40); light (%.1f %.1f %.1f) dir (%.4f %.4f %.4f)",
        FrameCount, Kind ? "cut-out/mask" : "spot", R->NumVertices, R->Count, InFull, R->NumVertices, Behind, InOwn, WMin, WMax, Far, Distance, acos(Cosine) * 180.0 / 3.14159265358979,
        R->Light[0], R->Light[1], R->Light[2], R->Direction[0], R->Direction[1], R->Direction[2]);
}
static void ProbeEndOfFrame(unsigned Shown) {
    if (ProbeOn) {
        Log("[probe] frame %u summary: %u cut-out/mask draws read; %u of them have vertices on the camera's screen; of those %u have a vertex inside the flashlight's clip volume and %u have all of theirs inside",
            FrameCount, ProbeCut, ProbeCutOnScreen, ProbeCutOnScreenSeen, ProbeCutOnScreenAll);
        ProbeOn = 0;
    }
    if (ProbeWanted && (Shown <= 3 || Shown % 300 == 0)) { ProbeOn = 1; ProbeLeft[0] = ProbeLeft[1] = 4; ProbeCut = ProbeCutOnScreen = ProbeCutOnScreenSeen = ProbeCutOnScreenAll = 0; }
}

/* ShadowMap 3 to 7: the draw goes into the map the moment the game makes it, so a dynamic buffer still holds what the game drew from.
 * 3 = the flashlight's view, 4 = the camera's, 5 = like 4 but the draw call itself is left out, 6 = only a state block's Capture and Apply (nothing drawn or set),
 * 7 = only reading the game's state and putting it back (nothing drawn). 3 to 5 and 7 put the state back by hand; 6 is the state block, kept to show that it spoils the picture. */
/* 0.6.56v: a blended draw is not an occluder (light shafts, glass, smoke), except one the game cuts out with a hard alpha test of its own texture: the chain-link fence and the branches are drawn that way, with a material set to blend "alpha", and
 * the rule above kept them out of the map. Needs the consumer (the game's own draw of the same geometry, so the texture is held) and a reference of [AdvancedVideo] FlashlightShadowBlendedRef or more. */
static int BlendedAdmitted(const Recorded *R) {
    if (!BlendedRef) return 0;
    const Consumer *const C = CutWear(R, 1);
    return C != NULL && (int)C->AlphaRef >= BlendedRef;
}
/* 0.6.67r: the terrain is drawn by the engine's layer loop (FUN_004994f0): a base layer and distance-faded layers over it, all with the blend states on. The log of 0.6.67q showed the base layer's draws (72 vertices x 144
 * primitives, texture 128x128 DXT1, depth write on, alpha test off) all left out as blended, which is why the ground was not in the map. A blended draw that writes depth and has no alpha test is a surface for the map. */
static int OpaqueBlendedAdmitted(const Saved *G) {
    int ZWrite = 0, Test = 1;
    for (int I = 0; I < StatesTouched; I++) {
        if (TouchedStates[I] == D3DRS_ZWRITEENABLE) ZWrite = G->States[I] != 0;
        if (TouchedStates[I] == D3DRS_ALPHATESTENABLE) Test = G->States[I] != 0;
    }
    return ZWrite && !Test;
}
/* 0.6.67w: an additive blend (destination = one: flames, glows, sparks) adds light and never blocks it. The campfire's Fire model (3_0319, 28 vertices x 14 primitives) was let into the map by the two rules above and cast striped shadows.
 * Destination blend is not among TouchedStates, so the live value is still the game's own. */
static int AdditiveBlend(void) {
    DWORD Dest = 0;
    IDirect3DDevice9_GetRenderState(Device, D3DRS_DESTBLEND, &Dest);
    return Dest == D3DBLEND_ONE;
}
static void ReplayInlineWork(const Recorded *R) {
    if (!CreateResources()) { Failed = 1; Log("[shadowmap] given up: the resources could not be made"); return; }
    Busy = 1;
    if (Mode == 6) {
        Note(StepCapture, IDirect3DStateBlock9_Capture(Block));
        Note(StepApply, IDirect3DStateBlock9_Apply(Block));
        Busy = 0; Inlined++;
        return;
    }
    Matrix Full;
    double Far = 1.0, CameraUpOfDraw[3] = { 0, 1, 0 };
    int HaveUp = 0, OnCamera = 1;
    if (Mode != 7) {
        HaveUp = CameraUp(R->Matrix, CameraUpOfDraw);
        const int Class = R->Forced ? 1 : 0;
        int AimOk = 1;   /* 0.6.67o: the flashlight is aimed along the camera's view; a lamp or a searchlight is not (the page's light table showed a tower's light, 17 m away and 83 degrees off, win the reference) */
        if (OtherLight(R->Matrix, R->Light, R->Direction)) { AimOk = 0; AimRejected[Class]++; }   /* 0.6.67p: or is farther from the camera than the flashlight can be */
        if (AimOk) {
            TallyScreen(Class, R->Matrix, R->Light);
            RelockReference(Class);
            OnCamera = SameScreen(Class, R->Matrix, R->Light, 1);
        } else OnCamera = 0;
        if (OnCamera && !R->Cutout) { TallyPose(R, HaveUp ? CameraUpOfDraw : NULL); NoteCamera(Class, R->Matrix, R->Light, R->Direction); }   /* 0.6.56u: not for the fence pieces, see Recorded */
        if (OnCamera && R->Forced && !R->Cutout) NoteMaskApex(R);
        if (OnCamera && !R->Cutout && ShapeWatch > 0) NotePose(R->Forced ? 1 : 0, R);
        if (OnCamera && !R->Forced) {   /* 0.6.56r */
            for (int Row = 0; Row < 4; Row++) for (int Column = 0; Column < 4; Column++) SpotPose[Row][Column] = (float)R->Matrix[Row][Column];
            for (int I = 0; I < 3; I++) { SpotPose[4][I] = (float)R->Light[I]; SpotPose[5][I] = (float)R->Direction[I]; }
            SpotPose[4][3] = 0.0f; SpotPose[5][3] = (float)R->Falloff;
            SpotPoseFrame = FrameCount; SpotPoseHave = 1;
        }
        if (!HaveUp) NoUp++;
        else {   /* how far the model's own y is from the camera's up: the roll error 0.6.45a made for such a draw */
            const double Y = fabs(CameraUpOfDraw[1]);
            if (Y > 0.966) UpNear++; else if (Y > 0.707) UpMid++; else UpFar++;
        }
        if (DrawLogsLeft) {
            DrawLogsLeft--;
            double LightX = 0, LightY = 0;
            char Apex[200];
            ScreenPlace(R->Matrix, R->Light, &LightX, &LightY);
            DescribeMaskApex(R, Apex, sizeof Apex);
            Log("[shadowmap]   %s draw: object-space light (%.0f %.0f %.0f) dir (%.4f %.4f %.4f) falloff %g, on the screen at (%.3f %.3f), reference (%.3f %.3f); camera up in object space (%.4f %.4f %.4f)%s%s; stride %u, %u vertices, %s",
                R->Forced ? "mask" : "spot", R->Light[0], R->Light[1], R->Light[2], R->Direction[0], R->Direction[1], R->Direction[2], R->Falloff, LightX, LightY, RefNdc[Class][0], RefNdc[Class][1], CameraUpOfDraw[0], CameraUpOfDraw[1], CameraUpOfDraw[2],
                HaveUp ? "" : " (matrix not invertible: the model's y is used)", Apex, R->Stride, R->NumVertices, OnCamera ? "same camera as the first draw" : "ANOTHER CAMERA, kept out");
        }
    }
    if (Mode != 7) {
        LightMatrix(Full, R, HaveUp ? CameraUpOfDraw : NULL, &Far);   /* the flashlight's view in this draw's object space, rolled like the camera so every draw agrees */
        if (Mode >= 4) memcpy(Full, R->Matrix, sizeof Full);
    }
    IDirect3DSurface9 *OldTarget = NULL, *OldDepth = NULL;
    D3DVIEWPORT9 OldViewport, Whole = { 0, 0, MapSize, MapSize, 0.0f, 1.0f };
    Saved Game;
    memset(&OldViewport, 0, sizeof OldViewport);
    /* What the game has set is read first; if any of it cannot be read nothing is changed, because it could not be put back. */
    const HRESULT GotTarget = Note(StepGetTarget, IDirect3DDevice9_GetRenderTarget(Device, 0, &OldTarget));
    const HRESULT GotDepth = Note(StepGetDepth, IDirect3DDevice9_GetDepthStencilSurface(Device, &OldDepth));
    const HRESULT GotViewport = Note(StepGetViewport, IDirect3DDevice9_GetViewport(Device, &OldViewport));
    const HRESULT GotState = SaveState(&Game);
    if (FAILED(GotTarget) || FAILED(GotDepth) || FAILED(GotViewport) || FAILED(GotState) || !OldTarget || !OldDepth) {
        if (OldTarget) IDirect3DSurface9_Release(OldTarget);
        if (OldDepth) IDirect3DSurface9_Release(OldDepth);
        ReleaseSaved(&Game);
        Aborted++;
        Busy = 0;
        return;
    }
    if (DumpThisFrame) {   /* 0.6.56w: what the game had set for this draw, read before the replay changes it */
        DWORD Blend = 0, Source = 0, Dest = 0, ZWrite = 0, Test = 0, Func = 0, Ref = 0;
        IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHABLENDENABLE, &Blend); IDirect3DDevice9_GetRenderState(Device, D3DRS_SRCBLEND, &Source); IDirect3DDevice9_GetRenderState(Device, D3DRS_DESTBLEND, &Dest);
        IDirect3DDevice9_GetRenderState(Device, D3DRS_ZWRITEENABLE, &ZWrite); IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHATESTENABLE, &Test); IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHAFUNC, &Func); IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHAREF, &Ref);
        char Name[16] = "none"; unsigned Width = 0, Height = 0;
        IDirect3DBaseTexture9 *Held = NULL;
        if (SUCCEEDED(IDirect3DDevice9_GetTexture(Device, 0, &Held)) && Held) {
            D3DSURFACE_DESC Desc;
            if (IDirect3DBaseTexture9_GetType(Held) == D3DRTYPE_TEXTURE && SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)Held, 0, &Desc))) { FormatName(Desc.Format, Name, sizeof Name); Width = Desc.Width; Height = Desc.Height; }
            else snprintf(Name, sizeof Name, "other");
            IDirect3DBaseTexture9_Release(Held);
        }
        snprintf(LiveState, sizeof LiveState, "blend %lu src %lu dst %lu, depth write %lu, alpha test %lu func %lu ref %lu, stage 0 %s %ux%u", (unsigned long)Blend, (unsigned long)Source, (unsigned long)Dest, (unsigned long)ZWrite, (unsigned long)Test, (unsigned long)Func, (unsigned long)Ref, Name, Width, Height);
    }
    if (Mode != 7) {
        Note(StepSetTarget, IDirect3DDevice9_SetRenderTarget(Device, 0, MapSurface[Cur]));
        Note(StepSetDepth, IDirect3DDevice9_SetDepthStencilSurface(Device, DepthSurface));
        Note(StepSetViewport, IDirect3DDevice9_SetViewport(Device, &Whole));
        Note(StepSetStates, SetReplayStates(Far));   /* before the Clear, which obeys the scissor test */
        const int NearOn = Cascade && NearTexture[0] && NearTexture[1] && NearDepth && (CascadeUsed[0] || CascadeUsed[1]);   /* 0.6.76a */
        if (!InlineCleared) {
            Note(StepClear, IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFFFFFF, 1.0f, 0)); InlineCleared = 1;
            if (NearOn) {   /* the near map is cleared with the full one: a frame in which nothing is drawn leaves both lit */
                Note(StepSetTarget, IDirect3DDevice9_SetRenderTarget(Device, 0, NearSurface[Cur]));
                Note(StepSetDepth, IDirect3DDevice9_SetDepthStencilSurface(Device, NearDepth));
                Note(StepClear, IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFFFFFF, 1.0f, 0));
                Note(StepSetTarget, IDirect3DDevice9_SetRenderTarget(Device, 0, MapSurface[Cur]));
                Note(StepSetDepth, IDirect3DDevice9_SetDepthStencilSurface(Device, DepthSurface));
            }
        }
        int Skip = 0;   /* a blended draw (light shafts, glass, smoke) lets the light through: it is not an occluder */
        for (int I = 0; I < StatesTouched; I++) if (TouchedStates[I] == D3DRS_ALPHABLENDENABLE && Game.States[I]) Skip = 1;
        NoteSize(R->Forced ? 1 : 0, R->NumVertices, R->Count, !OnCamera);
        if (R->Forced) MaskDraws++;
        char Fate = 'd';
        int Cut = 0;
        if (!OnCamera) { OffCamera++; if (R->Forced) OffMask++; Fate = 'o'; }
        else if (Skip && !R->Forced && (AdditiveBlend() || (!BlendedAdmitted(R) && !OpaqueBlendedAdmitted(&Game)))) { Blended++; Fate = 'b'; }
        else if (SkipBySize(R->NumVertices) || SkipByIndex(Inlined) || SkipByShape(R->NumVertices, R->Count)) { SkippedBySize++; Fate = 's'; }
        else if (SoloOn && !((R->Forced ? 1 : 0) == SoloClass && R->NumVertices == SoloVertices && R->Count == SoloPrimitives)) { SkippedBySize++; Fate = 's'; }   /* 0.6.67m: solo */
        else if (SoloLightLeaves(R)) { SkippedBySize++; Fate = 's'; }   /* 0.6.67n: solo light */
        else {
            const Consumer *const Wear = CutWear(R, Skip);
            StageZero Old;
            if (Wear) CutBegin(Wear, &Old);
            ProbeDraw(R, Full, Far);
            DrawRecorded(R, Full, Mode != 5);
            if (NearOn) {   /* 0.6.76a: the same draw into the near map: the clip x and y times k, the same depth */
                Matrix FullNear;
                const double K = NearScaleNow();
                memcpy(FullNear, Full, sizeof FullNear);
                for (int C = 0; C < 4; C++) { FullNear[0][C] *= K; FullNear[1][C] *= K; }
                Note(StepSetTarget, IDirect3DDevice9_SetRenderTarget(Device, 0, NearSurface[Cur]));
                Note(StepSetDepth, IDirect3DDevice9_SetDepthStencilSurface(Device, NearDepth));
                DrawRecorded(R, FullNear, Mode != 5);
                Note(StepSetTarget, IDirect3DDevice9_SetRenderTarget(Device, 0, MapSurface[Cur]));
                Note(StepSetDepth, IDirect3DDevice9_SetDepthStencilSurface(Device, DepthSurface));
            }
            if (Wear) CutEnd(&Old);
            Cut = Wear != NULL;
            if (Skip && !R->Forced) { BlendedLetIn++; Fate = 'a'; }   /* 0.6.56v */
        }
        NoteShape(R, Fate);
        if (DumpThisFrame) NoteDump(R, Inlined, Fate, Cut);
        Note(StepRestoreTarget, IDirect3DDevice9_SetRenderTarget(Device, 0, OldTarget));
        Note(StepRestoreDepth, IDirect3DDevice9_SetDepthStencilSurface(Device, OldDepth));
        Note(StepRestoreViewport, IDirect3DDevice9_SetViewport(Device, &OldViewport));
    }
    RestoreState(&Game, R);
    ReleaseSaved(&Game);
    IDirect3DSurface9_Release(OldTarget);
    IDirect3DSurface9_Release(OldDepth);
    Busy = 0;
    Inlined++;
}

static void ReplayInline(const Recorded *R) { const unsigned Old = FpuRaise(); ReplayInlineWork(R); FpuRestore(Old); }

/* ================================================================ The lookup */
/* For the flashlight pixel shader (SpotLight.psh): binds the map the previous frame finished at sampler 15 and gives the constants c8 to c11 the shader needs, for a draw whose
 * flashlight is at Light with direction Direction (both in the draw's own object space). 0 when there is no map yet (the shader then gets constants that leave everything lit). */
static int LookupWork(int Class, void *D3D, const float *Rows, const float Light[3], const float Direction[3], float Falloff, float *Out) {
    memset(Out, 0, sizeof(float) * 24);   /* Out is six vectors, c8 to c13 */
    /* c13 = (1 / map size, 1 / the spread of the soft filter (0.6.51z; 1 otherwise), map size, 1 / the square of the sum of the filter's weights) */
    const int Used = Class == 1 ? MaskFilterUsed : FilterUsed;
    /* 0.6.71, PCSS (Used 3): c10.w = the search step (the search is 3 steps wide, so half of it is 1.5 steps) and the widest spread, c13.y = K (set below, once the reach is known; 0 gives the narrowest), c13.w = 1 / 9 */
    Out[20] = 1.0f / (float)MapSize; Out[21] = Used == 2 ? 1.0f / FilterSpread : Used == 3 ? 0.0f : Used == 4 ? FilterSpread : 1.0f; Out[22] = (float)MapSize; Out[23] = Used == 4 ? 1.0f / 16.0f : Used >= 2 ? 1.0f / 9.0f : 1.0f;   /* 0.6.75a: filter 4 takes the disc's radius in texels (c13.y) and 1 / 16 */
    if (Used == 3) { Out[11] = PcssSearch / 1.5f; if (Out[11] < 1.0f) Out[11] = 1.0f; }
    Out[8] = 0.5f; Out[9] = -0.5f; Out[10] = 1.0f; Out[15] = GrazingCosine;   /* c11.w stays above zero: the shader divides by it */
    if (!Lookup || !Complete || Failed || !MapTexture[Cur ^ 1] || !D3D) return 0;
    IDirect3DDevice9 *const Self = (IDirect3DDevice9 *)D3D;
    Matrix M;
    for (int R = 0; R < 4; R++) for (int C = 0; C < 4; C++) M[R][C] = Rows[R * 4 + C];
    double Where[3] = { Light[0], Light[1], Light[2] };
    const double Dir[3] = { Direction[0], Direction[1], Direction[2] };
    if (Class == 0) MoveToApex(Where, Dir);   /* the same point the map was drawn from (a mask draw's light is the apex already) */
    if (OtherLight(M, Where, Dir)) { AimRejectedLookups++; return 0; }   /* 0.6.67o: another light than the flashlight (see ReplayInlineWork): lit, nothing known about it */
    if (!SameScreen(Class, M, Where, 0)) { OffLookups++; return 0; }   /* another camera: lit, nothing known about it */
    double Hint[3];
    const int HaveUp = CameraUp(M, Hint);
    NoteCamera(Class, M, Where, Dir);
    Matrix Q, Previous, ToWorld;
    double Far;
    if (WorldReady && CamReady) {   /* last frame's flashlight matrix, in world coordinates, times this draw's object-to-world transform */
        BuildLight(Previous, World.Light, World.Direction, World.Falloff, World.HaveUp ? World.Up : NULL, &Far);
        Multiply(ToWorld, CamInverse, M);
        Multiply(Q, Previous, ToWorld);
        PreviousPoseDraws++;
    } else {   /* no camera known yet this frame: the current pose in this draw's own object space (lags by the flashlight's motion) */
        BuildLight(Q, Where, Dir, Falloff, HaveUp ? Hint : NULL, &Far);
        NoCameraDraws++;
    }
    const double Scale = 1.0 / tan((double)HalfAngle * 3.14159265358979 / 180.0);
    for (int I = 0; I < 4; I++) { Out[I] = (float)Q[0][I]; Out[4 + I] = (float)Q[1][I]; Out[16 + I] = (float)Q[3][I]; }   /* c8 = x row, c9 = y row, c12 = the depth row */
    /* c11 = (1 / reach, base bias / reach, slope per texel, smallest cosine): the depth one map texel spans on a surface seen at an angle is texel * depth * tan(angle). */
    /* 0.6.51k: the bias is a number of the units The Suffering's world is made of (4096 to the metre). In Ties That Bind the unit is a metre (the cone reaches 15 of them), so the same number was 4096 times
     * too big there (100 was 100 metres: a surface was never in shadow). A mask draw having been seen tells which game this is. */
    const double BiasScale = ApexLearned ? 1.0 / 4096.0 : 1.0;
    if (Used == 3) Out[21] = (float)((double)PcssLightSize * UnitsMetre() * (double)MapSize * Scale / (6.0 * Far));   /* the light's size in texels at the map's edge at one reach, over 3: see MakeSoftSpotLight.py */
    Out[12] = (float)(1.0 / Far); Out[13] = (float)(LookupBias * BiasScale / Far); Out[14] = (float)(SlopePercent / 100.0 * 2.0 / Scale / MapSize);
    IDirect3DDevice9_SetTexture(Self, LookupSampler, (IDirect3DBaseTexture9 *)MapTexture[Cur ^ 1]);
    IDirect3DDevice9_SetSamplerState(Self, LookupSampler, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(Self, LookupSampler, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(Self, LookupSampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(Self, LookupSampler, D3DSAMP_ADDRESSU, D3DTADDRESS_BORDER);
    IDirect3DDevice9_SetSamplerState(Self, LookupSampler, D3DSAMP_ADDRESSV, D3DTADDRESS_BORDER);
    IDirect3DDevice9_SetSamplerState(Self, LookupSampler, D3DSAMP_BORDERCOLOR, 0xFFFFFFFF);
    LookupDraws++;
    return 1;
}

/* 0.6.76a: after a lookup that found a map, for a draw whose shader knows the near map: binds the near map the previous frame finished at sampler 14 and gives (k, 1, T, 1 / k): the
 * scale of the position inside the near map, the scale outside it, the largest |x| or |y| of the full map's clip square the near map is used up to (92 % of what it covers, so the
 * filter's taps stay inside it), and the inverse of k. 0 (Out = (1, 1, -1, 1): the full map everywhere) when there is no near map. */
int RiotFlashlightShadowCascade(void *D3D, int Class, float Out[4]) {
    Out[0] = 1.0f; Out[1] = 1.0f; Out[2] = -1.0f; Out[3] = 1.0f;
    if (!Cascade || !CascadeUsed[Class == 1 ? 1 : 0] || !Complete || Failed || !NearTexture[Cur ^ 1] || !D3D) return 0;
    IDirect3DDevice9 *const Self = (IDirect3DDevice9 *)D3D;
    const double K = NearScaleNow();
    Out[0] = (float)K; Out[2] = (float)((double)NearLimit / K); Out[3] = (float)(1.0 / K);
    IDirect3DDevice9_SetTexture(Self, NearSampler, (IDirect3DBaseTexture9 *)NearTexture[Cur ^ 1]);
    IDirect3DDevice9_SetSamplerState(Self, NearSampler, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(Self, NearSampler, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(Self, NearSampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(Self, NearSampler, D3DSAMP_ADDRESSU, D3DTADDRESS_BORDER);
    IDirect3DDevice9_SetSamplerState(Self, NearSampler, D3DSAMP_ADDRESSV, D3DTADDRESS_BORDER);
    IDirect3DDevice9_SetSamplerState(Self, NearSampler, D3DSAMP_BORDERCOLOR, 0xFFFFFFFF);
    return 1;
}

int RiotFlashlightShadowLookup(void *D3D, const float *Rows, const float Light[3], const float Direction[3], float Falloff, float *Out) {
    const unsigned Old = FpuRaise();
    const int Result = LookupWork(0, D3D, Rows, Light, Direction, Falloff, Out);
    FpuRestore(Old);
    return Result;
}

/* The same for a draw of the cone's mask (0.6.51k): its own reference on the screen, and the world's pose and camera. */
int RiotFlashlightShadowLookupMask(void *D3D, const float *Rows, const float Light[3], const float Direction[3], float Falloff, float *Out) {
    const unsigned Old = FpuRaise();
    const int Result = LookupWork(1, D3D, Rows, Light, Direction, Falloff, Out);
    FpuRestore(Old);
    return Result;
}

/* 0.6.57a: the beam pass asks for last frame's map and the matrix that takes the camera's clip coordinates of a point to it (see the header). It is what LookupWork builds for a draw whose
   object-to-world transform is the identity: Previous * inverse(camera). */
static float FlashlightColour[3]; static int FlashlightColourKnown;
void RiotFlashlightShadowNoteColour(const float Colour[4]) {   /* 0.6.57c: the colour the game gives the flashlight, for the beam; a colour that is not finite or has no light in it is not taken */
    if (!(Colour[0] >= 0.0f && Colour[1] >= 0.0f && Colour[2] >= 0.0f) || !(Colour[0] < 1.0e6f && Colour[1] < 1.0e6f && Colour[2] < 1.0e6f) || !(Colour[0] + Colour[1] + Colour[2] > 1.0e-4f)) return;
    for (int I = 0; I < 3; I++) FlashlightColour[I] = Colour[I];
    FlashlightColourKnown = 1;
}
int RiotFlashlightShadowBeam(RiotFlashlightBeamView *Out) {
    if (!Lookup || !Complete || Failed || !MapTexture[Cur ^ 1] || !WorldReady || !CamReady) return 0;
    const unsigned Old = FpuRaise();
    Matrix Previous, Q;
    double Far;
    BuildLight(Previous, World.Light, World.Direction, World.Falloff, World.HaveUp ? World.Up : NULL, &Far);
    Multiply(Q, Previous, CamInverse);
    for (int C = 0; C < 4; C++) { Out->Rows[0][C] = (float)Q[0][C]; Out->Rows[1][C] = (float)Q[1][C]; Out->Rows[2][C] = (float)Q[3][C]; }
    Out->Far = (float)Far;
    Out->Bias = (float)(LookupBias * (ApexLearned ? 1.0 / 4096.0 : 1.0));
    Out->Map = MapTexture[Cur ^ 1];
    for (int I = 0; I < 3; I++) Out->Colour[I] = FlashlightColour[I];
    Out->ColourKnown = FlashlightColourKnown;
    FpuRestore(Old);
    return 1;
}

/* ================================================================ The frame */
static void EndFrameWork(void *D3D, unsigned Frame) {
    (void)D3D;
    if (!Wanted || Failed || !Device) { Forget(); return; }
    LastFrame = Frame;
    BlendedRef = (int)(BlendedRefLive + 0.5f);   /* 0.6.76b: live */
    if (BlendedRef < 0) BlendedRef = 0;
    if (BlendedRef > 255) BlendedRef = 255;
    if (Mode >= 3) {   /* the draws are already in the map */
        if (!InlineCleared) { Forget(); return; }
        if (ShowCorner) {
            if (!CreateResources()) { Forget(); return; }   /* 0.6.70ak: a Reset releases the state block (and the map); the first frame after it got here with Block NULL and crashed in Capture */
            Busy = 1;
            Note(StepCapture, IDirect3DStateBlock9_Capture(Block));
            DrawCornerView();
            DrawStamp(Frame);
            Note(StepApply, IDirect3DStateBlock9_Apply(Block));
            Busy = 0;
        }
        Complete = 1; Cur ^= 1;   /* the map just finished is the one the next frame's pixel shaders read */
        IDirect3DDevice9_SetTexture(Device, NearSampler, NULL);
        IDirect3DDevice9_SetTexture(Device, LookupSampler, NULL);   /* 0.6.45i: sampler 15 still held the texture that is now this frame's render target */
        FramesShown++;
        if (LogLines < MostLogLines && (FramesShown <= 3 || FramesShown % 300 == 0)) {
            char Refused[512];
            LogLines++;
            Refusals(Refused, sizeof Refused);
            Log("[shadowmap] (mode %d) frame %u: %u draws drawn at once (%u of them from shaders the pixel path leaves alone; %u skinned left out); dynamic buffers among them: %u vertex, %u index; "
                "%u left undone because the game's targets could not be read; %u blended draws kept out of the map; %u draws made with another camera kept out; %u pixel draws looked the map up (%u more lit for another camera); "
                "camera up against the model's y: %u within 15 degrees, %u within 45, %u beyond, %u not invertible; the flashlight moved between frames (world draws, %u frames): %.0f units and %.2f degrees on average, at most %.0f and %.2f; "
                "%u draws read the map with last frame's flashlight matrix, %u with the current one (the frame's camera not known yet); the reference followed the draws %u times; cone mask draws %u, %u of them for another camera; refusals so far: %s", Mode, Frame, Inlined, InlinedLeftAlone, Skipped, DynamicVertices, DynamicIndices, Aborted, Blended,
                OffCamera, LookupDraws, OffLookups, UpNear, UpMid, UpFar, NoUp, MotionFrames, MotionFrames ? MotionSum / MotionFrames : 0.0, MotionFrames ? MotionAngleSum / MotionFrames : 0.0, MotionMax, MotionAngleMax,
                PreviousPoseDraws, NoCameraDraws, Relocked, MaskDraws, OffMask, Refused);
            if (BlendedRef) Log("[shadowmap] frame %u: %u blended draws let into the map with their alpha (FlashlightShadowBlendedRef=%d), %u kept out; of the blended draws seen, %u had no consumer, %u no texture held, %u no alpha test greater, %u no coordinate buffer", Frame, BlendedLetIn, BlendedRef, Blended, CutWhy[0], CutWhy[1], CutWhy[2], CutWhy[3]);   /* 0.6.56v */
        }
        if (LogLines <= MostLogLines && (FramesShown <= 3 || FramesShown % 300 == 0)) {
            char Text[1400]; size_t Used = 0;
            Text[0] = 0;
            for (int I = 0; I < SizeCount && Used + 48 < sizeof Text; I++) Used += (size_t)snprintf(Text + Used, sizeof Text - Used, " %s %ux%u(%up)%s", Sizes[I].Class ? "mask" : "spot", Sizes[I].Count, Sizes[I].Vertices, Sizes[I].Primitives, Sizes[I].Out ? "(out)" : "");
            Log("[shadowmap] frame %u, what the map was given (kind, draws x vertices (primitives p); (out) = some kept out for another camera; %u draws left out by the ShadowMapSkip keys so far):%s", Frame, SkippedBySize, Text);
        }
        if (LogLines <= MostLogLines && (FramesShown <= 3 || FramesShown % 300 == 0))
            Log("[shadowmap] frame %u, the game's own draws under the flashlight (blend destination alpha x source + one x destination) since the last such line: %u, with alpha test on: %u, without a texture in stage 0: %u; the depth pass read the texture's alpha in %u draws and had no texture, alpha test or coordinates to use in %u (no consumer seen for the draw %u, no texture held %u, no alpha test greater %u, no coordinate buffer %u)", Frame, ConsumerDraws, ConsumerAlphaTest, ConsumerNoTexture, CutDraws, CutNoTexture, CutWhy[0], CutWhy[1], CutWhy[2], CutWhy[3]);
        if (FramesShown <= 3 || FramesShown % 300 == 0) { ConsumerDraws = 0; ConsumerAlphaTest = 0; ConsumerNoTexture = 0; CutDraws = 0; CutNoTexture = 0; memset(CutWhy, 0, sizeof CutWhy); }
        ProbeEndOfFrame(FramesShown);   /* 0.6.56t: the summary of the probed frame, and arms the next one */
        if (FramesShown % 300 == 150) ConsumerPurge();
        SizeCount = 0;
        ShapeEndFrame(Frame);
        if (DumpThisFrame) { PrintDump(Frame); DumpThisFrame = 0; }
        if (DumpKey > 0) {   /* the key is read once a frame; its press lists the next frame's draws */
            const int Down = (GetAsyncKeyState(DumpKey) & 0x8000) != 0;
            if (Down && !DumpKeyWas && DumpsDone < 8) { DumpThisFrame = 1; DumpsDone++; DumpCount = 0; }
            DumpKeyWas = Down;
        }
        Inlined = 0; InlinedLeftAlone = 0; InlineCleared = 0; Blended = 0; BlendedLetIn = 0; LookupDraws = 0; PreviousPoseDraws = 0; NoCameraDraws = 0; OffCamera = 0; MaskDraws = 0; OffMask = 0; OffLookups = 0; NoUp = 0; UpNear = 0; UpMid = 0; UpFar = 0;
        ChooseReference(); ChoosePose(); CamReady = 0; FrameCount++;
        DrawLogsLeft = 0;
        if (FramesLogged < 12 && (FramesShown < 3 || FramesShown % 300 == 299)) { DrawLogsLeft = 24; FramesLogged++; }   /* the next frame's draws are listed */
        Forget();
        return;
    }
    if (!DrawCount) { Forget(); return; }
    if (!CreateResources()) { Failed = 1; Log("[shadowmap] given up: the resources could not be made"); Forget(); return; }

    /* The reference is the draw whose view most draws share (the weapon in the hand may be drawn with another projection) */
    unsigned Best = 0, BestAgree = 0;
    for (unsigned I = 0; I < DrawCount; I++) {
        double Own[4];
        for (int R = 0; R < 4; R++) Own[R] = Draws[I].Matrix[R][0] * Draws[I].Light[0] + Draws[I].Matrix[R][1] * Draws[I].Light[1] + Draws[I].Matrix[R][2] * Draws[I].Light[2] + Draws[I].Matrix[R][3];
        unsigned Agree = 0;
        for (unsigned J = 0; J < DrawCount; J++) {
            double Other[4];
            for (int R = 0; R < 4; R++) Other[R] = Draws[J].Matrix[R][0] * Draws[J].Light[0] + Draws[J].Matrix[R][1] * Draws[J].Light[1] + Draws[J].Matrix[R][2] * Draws[J].Light[2] + Draws[J].Matrix[R][3];
            if (fabs(Other[0] / Other[3] - Own[0] / Own[3]) + fabs(Other[1] / Other[3] - Own[1] / Own[3]) + fabs(Other[2] / Other[3] - Own[2] / Own[3]) <= 0.002) Agree++;
        }
        if (Agree > BestAgree) { BestAgree = Agree; Best = I; }
    }
    const Recorded *const Reference = &Draws[Best];
    Matrix L, Inverse, K;
    double Far;
    LightMatrix(L, Reference, NULL, &Far);
    if (!Invert(Inverse, (double (*)[4])Reference->Matrix)) {
        if (LogLines++ < MostLogLines) Log("[shadowmap] frame %u: the matrix of the first draw cannot be inverted, the frame is skipped", Frame);
        Forget(); return;
    }
    Multiply(K, L, Inverse);
    double ReferenceClip[4];
    for (int R = 0; R < 4; R++) ReferenceClip[R] = Reference->Matrix[R][0] * Reference->Light[0] + Reference->Matrix[R][1] * Reference->Light[1] + Reference->Matrix[R][2] * Reference->Light[2] + Reference->Matrix[R][3];

    IDirect3DSurface9 *OldTarget = NULL, *OldDepth = NULL;
    D3DVIEWPORT9 OldViewport;
    if (!CreateResources()) { Forget(); return; }   /* 0.6.70ak: as above, after a Reset the state block is gone until it is made again */
    Busy = 1;
    Note(StepCapture, IDirect3DStateBlock9_Capture(Block));
    Note(StepGetViewport, IDirect3DDevice9_GetViewport(Device, &OldViewport));
    Note(StepGetTarget, IDirect3DDevice9_GetRenderTarget(Device, 0, &OldTarget));
    Note(StepGetDepth, IDirect3DDevice9_GetDepthStencilSurface(Device, &OldDepth));

    HRESULT First = D3D_OK;
    unsigned Replayed = 0, Disagreed = 0;
    D3DVIEWPORT9 Whole = { 0, 0, MapSize, MapSize, 0.0f, 1.0f };
    Note(StepSetTarget, IDirect3DDevice9_SetRenderTarget(Device, 0, MapSurface[Cur]));
    Note(StepSetDepth, IDirect3DDevice9_SetDepthStencilSurface(Device, DepthSurface));
    Note(StepSetViewport, IDirect3DDevice9_SetViewport(Device, &Whole));
    Note(StepSetStates, SetReplayStates(Far));
    Note(StepClear, IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFFFFFF, 1.0f, 0));
    for (unsigned I = 0; I < DrawCount; I++) {
        const Recorded *const D = &Draws[I];
        double Clip[4];
        for (int R = 0; R < 4; R++) Clip[R] = D->Matrix[R][0] * D->Light[0] + D->Matrix[R][1] * D->Light[1] + D->Matrix[R][2] * D->Light[2] + D->Matrix[R][3];
        if (fabs(Clip[0] / Clip[3] - ReferenceClip[0] / ReferenceClip[3]) + fabs(Clip[1] / Clip[3] - ReferenceClip[1] / ReferenceClip[3]) +
            fabs(Clip[2] / Clip[3] - ReferenceClip[2] / ReferenceClip[3]) > 0.002) { Disagreed++; continue; }   /* another view (the weapon in the hand?) */
        Matrix Full;
        if (Mode == 2) memcpy(Full, D->Matrix, sizeof Full);   /* the draw's own matrix: what the camera sees */
        else Multiply(Full, K, (double (*)[4])D->Matrix);
        const HRESULT Result = DrawRecorded(D, Full, 1);
        if (FAILED(Result) && SUCCEEDED(First)) First = Result;
        Replayed++;
    }

    /* Back to the game's targets, then the corner view */
    Note(StepRestoreTarget, IDirect3DDevice9_SetRenderTarget(Device, 0, OldTarget));
    Note(StepRestoreDepth, IDirect3DDevice9_SetDepthStencilSurface(Device, OldDepth));
    Note(StepRestoreViewport, IDirect3DDevice9_SetViewport(Device, &OldViewport));
    DrawCornerView();
    Note(StepApply, IDirect3DStateBlock9_Apply(Block));
    if (OldTarget) IDirect3DSurface9_Release(OldTarget);
    if (OldDepth) IDirect3DSurface9_Release(OldDepth);
    Busy = 0;

    FramesShown++;
    if (LogLines < MostLogLines && (FramesShown <= 3 || FramesShown % 300 == 0)) {
        char Refused[512];
        LogLines++;
        Refusals(Refused, sizeof Refused);
        Log("[shadowmap] (mode %d) frame %u: %u draws recorded (%u of them from shaders the pixel path leaves alone; %u more did not fit, %u skinned left out), %u replayed, %u in another view; dynamic buffers: %u vertex, %u index; first failure 0x%08lX; refusals so far: %s; "
            "light at (%.0f %.0f %.0f), direction (%.3f %.3f %.3f), reach %.0f", Mode, Frame, DrawCount, LeftAlone, Overflow, Skipped, Replayed, Disagreed, DynamicVertices, DynamicIndices, (unsigned long)First, Refused,
            Reference->Light[0], Reference->Light[1], Reference->Light[2], Reference->Direction[0], Reference->Direction[1], Reference->Direction[2], Far);
    }
    Forget();
}

void RiotFlashlightShadowEndFrame(void *D3D, unsigned Frame) {
    const unsigned Old = FpuRaise();
    EndFrameWork(D3D, Frame);
    FpuRestore(Old);
}
