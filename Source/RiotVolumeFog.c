/*
 * RiotVolumeFog - a fog worked out per pixel from the scene's depth, thicker low and far (0.6.56a)
 *
 * [Fog] iVolumetric = 1 mixes a fog colour into the finished scene by how much air each pixel's view ray crosses. The game's own fog (a linear one in its vertex
 * shaders, see RiotFog.c) is not touched; this one comes on top, as a pass over the scene right where the game draws its bloom (RiotBloom.c: the scene is finished, the
 * interface is not drawn yet), reading the scene's depth as an INTZ texture (RiotDepth.c). iVolumetric = 2 shows only how much fog there is, white for all.
 *
 * What the pass needs, and where each piece comes from:
 *   - The depth of a pixel in the units of the game's matrices: w = B / (d - A) for the depth value d the depth buffer holds, with z' = A w + B in the matrices
 *     (measured in the game, 0.6.56i log: A = 1 and B = -32, so z' = w - 32: a near plane of 32 and no far plane; the A = 1.01695 that 0.6.54c reported was RiotFix's own
 *     flashlight shadow camera, RiotFlashlightShadow.c line 727, not the game's). A and B come from c2 and c3 of the matrix the game writes to c0..c3 for every
 *     draw (world x view x projection): z row = A x (w row), and B is what is left in the fourth column.
 *   - The view ray of a pixel: (ndc x / sx, ndc y / sy, 1) with sx, sy the lengths of the first two rows over the length of the w row (rows 0 and 1 are
 *     sx and sy times the sideways and up directions, row 3 the forward direction, each times the object's scale).
 *   - The height: the world's up as a vector in view space. For a draw whose model matrix keeps up (the level's pieces are turned in steps of 90 degrees only,
 *     RiotFlashlightShadow.c measured that), the object's y axis seen from the camera is the world's up: (c0.y / sx, c1.y / sy, c3.y) / scale. The most common one
 *     among the draws of the frame is taken. DEDUCTION, not measured: that it is the world's up; the log says how many draws agreed.
 *   - There is no world position, so the height is relative to the eye: the fog layer has its base [Fog] fVolumetricBase under the eye and thins out above it.
 *
 * The optical depth is distance x density x 2^(-falloff x height of the middle of the ray above the base), a one-step approximation of the integral along the
 * ray, and the fog is 1 - e^(-optical depth). Pixels the depth buffer holds as the far plane (the sky) are left alone.
 *
 * Units: [Fog] numbers are in the editor's distance units, 2048 of the game's, like [Fog] Distance (RiotFog.c).
 *
 * 0.6.57a: the same pass also draws the flashlight's beam ([AdvancedVideo] fVolumetricLightning since 0.6.58b, 0 = off): the view ray of each pixel is walked in 16 steps to the scene's depth, each step is
 * looked up in the flashlight's depth map (RiotFlashlightShadow.c, the map and matrix of its pixel shader), and what the flashlight reaches inside its cone is added to the scene. Tools/MakeBeam.py
 * writes the shader. It works with the fog off ([Fog] iVolumetric 0) too. 0.6.57c: the beam is drawn into a target of half the size and added through a 3 x 3 tent filter (Tools/Shaders/BeamBlur.psh),
 * which takes away the pattern of the dither, and its colour is the flashlight's own (the spot block's colour) unless the .ini gives one.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotLive.h"
#include "RiotDiagnostics.h"
#include "RiotVolumeFog.h"
#include "RiotAmbientOcclusion.h"
#include "RiotBloom.h"
#include "RiotDepth.h"
#include "RiotDevice.h"
#include "RiotFlashlightShadow.h"
#include "RiotPixelShaderData.h"
#define COBJMACROS
#include <d3d9.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

enum { SlotDraw = 81, SlotDrawIndexed = 82, SlotDrawUP = 83, SlotDrawIndexedUP = 84, RenderStateAlphaBlend = 27, RenderStateFogEnable = 28, SlotSetRenderState = 57, SlotSetVertexShaderConstantF = 94, RenderStateFogColour = 34, MostProjections = 24, MostUps = 12, 
       MostFailures = 3, MostLines = 6, EnoughDraws = 20, FewDraws = 3 };
static unsigned FewDrawsUsed;   /* 0.6.58k: frames whose camera came from the few-draws rule */

typedef HRESULT (STDMETHODCALLTYPE *SetConstantsFunctionType)(void *, UINT, const float *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *SetStateFunctionType)(void *, DWORD, DWORD);
static SetConstantsFunctionType OriginalConstants;
static SetStateFunctionType OriginalState;
typedef HRESULT (STDMETHODCALLTYPE *DrawFunctionType)(void *, DWORD, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIndexedFunctionType)(void *, DWORD, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawUPFunctionType)(void *, DWORD, UINT, const void *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIndexedUPFunctionType)(void *, DWORD, UINT, UINT, UINT, const void *, DWORD, const void *, UINT);
static DrawFunctionType OriginalDraw;
static DrawIndexedFunctionType OriginalDrawIndexed;
static DrawUPFunctionType OriginalDrawUP;
static DrawIndexedUPFunctionType OriginalDrawIndexedUP;
static DWORD FogOn, BlendOn, CurrentFog;   /* the render states as the game set them (a pure device cannot be asked) */

static int Mode;   /* 0 off, 1 on, 2 the fog alone */
static float BeamIntensity;   /* 0.6.57a: [AdvancedVideo] VolumetricLightning, 0 = no beam */
static DWORD BeamColour = 0xE0E8FF;
static int BeamColourSet;   /* 0.6.57c: FlashlightVolumetricFogColour in the .ini; without it the beam takes the flashlight's own colour from the game */
/* 0.6.57b: the sum of the shader is about 0.7 for a ray that runs down the whole beam (the log of 0.6.57a, intensity 1, gave a white disc through the game's bloom); the ini's 1.0 is now a tenth of that. */
static const float BeamScale = 0.1f;
static IDirect3DPixelShader9 *BeamShader, *BlurShader;
static unsigned BeamSteps, BeamPasses, BeamNoView, BeamWindowPasses, BeamWindowNoView;
static int BeamGivenUp;
/* 0.6.58a: stage 2, the glow of the scene's point lights (P and G of the game's shaders), unshadowed: [AdvancedVideo] fVolumetricLightning (0.6.58b: the same key as the beam's) and fVolumetricLightningRadius. The draws that carry point lights
 * hand them to RiotVolumeFogNoteLights; the pass draws each one's scattering into the same half-size target as the beam. */
enum { MostGlow = 48, MostGlowDrawn = 24 };
typedef struct { float P[3], Strength, Colour[3], Sx, Sy; } GlowLight;   /* P in the view space of the projection of the draw that carried it */
static GlowLight GlowList[MostGlow];
static unsigned GlowCount, GlowFrame, GlowNoted, GlowDrawn, GlowWindowDrawn, GlowLines;
static float GlowIntensity, GlowRadius = 1.0f;
static float BeamMultiplier = 1.0f, GlowMultiplier = 1.0f;   /* 0.6.61h: [AdvancedVideo] fVolumetricLightningBeam and fVolumetricLightningEmissive: the beam's and the glow's share of VolumetricLightning, each 1 by default */
static const float GlowScale = 0.15f;
static IDirect3DPixelShader9 *GlowShader;
static int GlowGivenUp;
static float Visibility = 8.0f, Falloff = 1.5f, Base = 0.5f;
static DWORD WantedColour;
static int ColourSet;
static DWORD GameColour = 0;   /* the fog colour most of the frame's opaque, fogged triangles were drawn with (0.6.56k); black counts, and none at all means black */
static DWORD ColourSeen[8];
static unsigned ColourCount[8];
static unsigned Frame, Passes, Failures, Lines, Skipped, ColourChanges;
static int GivenUp, Logged;
static void *GameDevice;

/* ---------------------------------------------------------------- The camera, from the matrices of the frame */

typedef struct { int Key[3]; float Sum[3]; unsigned Count; } Direction;
typedef struct { float A, B, Sx, Sy; unsigned Count; Direction Ups[MostUps]; unsigned UpCount; } Projection;
static Projection Projections[MostProjections];
static unsigned ProjectionCount;
static unsigned WritesSeen, WritesPlain;

static float Absolute(float Value) { return Value < 0.0f ? -Value : Value; }
static int Near(float One, float Other, float Share) { return Absolute(One - Other) <= Share * (Absolute(One) > Absolute(Other) ? Absolute(One) : Absolute(Other)); }

/* 0.6.58a: Constants are the vertex shader constants as the game last set them (c0 to c3 = the clip matrix), Slots the first register of Count point lights (position and strength, then colour). */
void RiotVolumeFogNoteLights(const float (*Constants)[4], const int *Slots, int Count) {
    if (!(GlowIntensity > 0.0f) || GlowGivenUp) return;
    if (GlowFrame != Frame) { GlowFrame = Frame; GlowCount = 0; }
    const float *const X = Constants[0], *const Y = Constants[1], *const W = Constants[3];
    const float Scale = sqrtf(W[0] * W[0] + W[1] * W[1] + W[2] * W[2]);
    if (Scale < 1e-3f) return;
    const float Sx = sqrtf(X[0] * X[0] + X[1] * X[1] + X[2] * X[2]) / Scale, Sy = sqrtf(Y[0] * Y[0] + Y[1] * Y[1] + Y[2] * Y[2]) / Scale;
    if (Sx < 1e-3f || Sy < 1e-3f) return;
    for (int I = 0; I < Count; I++) {
        const float *const S = Constants[Slots[I]], *const C = Constants[Slots[I] + 1];
        if (!(S[3] > 0.0f && S[3] < 1.0e12f) || !(C[0] >= 0.0f && C[1] >= 0.0f && C[2] >= 0.0f) || !(C[0] + C[1] + C[2] > 0.01f) || !(C[0] < 1.0e4f && C[1] < 1.0e4f && C[2] < 1.0e4f)) continue;
        float Clip[3];
        for (int R = 0, Row[3] = { 0, 1, 3 }; R < 3; R++) Clip[R] = Constants[Row[R]][0] * S[0] + Constants[Row[R]][1] * S[1] + Constants[Row[R]][2] * S[2] + Constants[Row[R]][3];
        if (!(Clip[2] > 1.0f)) continue;   /* behind the camera */
        GlowLight Light = { { Clip[0] / Sx, Clip[1] / Sy, Clip[2] }, S[3], { C[0], C[1], C[2] }, Sx, Sy };
        GlowNoted++;
        int Known = 0;
        for (unsigned K = 0; K < GlowCount && !Known; K++) {
            const GlowLight *const G = &GlowList[K];
            const float Dx = G->P[0] - Light.P[0], Dy = G->P[1] - Light.P[1], Dz = G->P[2] - Light.P[2];
            if (Near(G->Sx, Sx, 2e-3f) && Near(G->Sy, Sy, 2e-3f) && Dx * Dx + Dy * Dy + Dz * Dz < 64.0f * 64.0f && Near(G->Strength, S[3], 0.02f)) Known = 1;
        }
        if (!Known && GlowCount < MostGlow) GlowList[GlowCount++] = Light;
    }
}

static void NoteMatrix(const float *Data) {
    WritesSeen++;
    if (RiotFlashlightShadowBusy()) return;   /* RiotFix's own draws into the shadow map have cameras of their own */
    const float *const X = Data, *const Y = Data + 4, *const Z = Data + 8, *const W = Data + 12;
    const float Scale = sqrtf(W[0] * W[0] + W[1] * W[1] + W[2] * W[2]);
    if (Scale < 1e-3f) return;
    int Best = 0;
    for (int K = 1; K < 3; K++) if (Absolute(W[K]) > Absolute(W[Best])) Best = K;
    const float A = Z[Best] / W[Best];
    for (int K = 0; K < 3; K++) if (Absolute(Z[K] - A * W[K]) > 1e-3f * (1.0f + Absolute(Z[K]))) return;   /* not a projection: z row is not A x w row */
    if (Absolute(A) < 1e-5f) return;
    const float B = Z[3] - A * W[3];   /* not divided by the scale: the 0.6.56h log had B = -32 for the draws of the camera whatever their scale */
    const float Sx = sqrtf(X[0] * X[0] + X[1] * X[1] + X[2] * X[2]) / Scale, Sy = sqrtf(Y[0] * Y[0] + Y[1] * Y[1] + Y[2] * Y[2]) / Scale;
    if (Sx < 1e-3f || Sy < 1e-3f || !(B < 0.0f)) return;
    WritesPlain++;
    Projection *P = NULL;
    for (unsigned I = 0; I < ProjectionCount; I++)
        if (Near(Projections[I].A, A, 1e-4f) && Near(Projections[I].B, B, 2e-3f) && Near(Projections[I].Sx, Sx, 2e-3f) && Near(Projections[I].Sy, Sy, 2e-3f)) { P = &Projections[I]; break; }
    if (!P) {
        if (ProjectionCount >= MostProjections) return;
        P = &Projections[ProjectionCount++];
        memset(P, 0, sizeof *P);
        P->A = A; P->B = B; P->Sx = Sx; P->Sy = Sy;
    }
    P->Count++;
    /* The object's y axis in view space: column 1 of the matrix, undone by sx and sy; its length is the object's scale if the matrix is a rotation times a scale. */
    float Up[3] = { X[1] / Sx, Y[1] / Sy, W[1] };
    const float Length = sqrtf(Up[0] * Up[0] + Up[1] * Up[1] + Up[2] * Up[2]);
    if (Length < 1e-3f || Absolute(Length - Scale) > 0.05f * Scale) return;
    for (int K = 0; K < 3; K++) Up[K] /= Length;
    const int Key[3] = { (int)floorf(Up[0] * 20.0f + 0.5f), (int)floorf(Up[1] * 20.0f + 0.5f), (int)floorf(Up[2] * 20.0f + 0.5f) };
    Direction *D = NULL;
    for (unsigned I = 0; I < P->UpCount; I++) if (memcmp(P->Ups[I].Key, Key, sizeof Key) == 0) { D = &P->Ups[I]; break; }
    if (!D) {
        if (P->UpCount >= MostUps) return;
        D = &P->Ups[P->UpCount++];
        memset(D, 0, sizeof *D);
        memcpy(D->Key, Key, sizeof Key);
    }
    D->Count++;
    for (int K = 0; K < 3; K++) D->Sum[K] += Up[K];
}

static HRESULT STDMETHODCALLTYPE WatchedConstants(void *Self, UINT Start, const float *Data, UINT Count) {
    if (Data && Start == 0 && Count >= 4) NoteMatrix(Data);
    return OriginalConstants(Self, Start, Data, Count);
}

/* 0.6.56k: the colour of the game's fog is what the world's own draws are made with: opaque (no blending) draws with the fog on, by triangles. The additive draws set black
   (so that fog does not brighten them) and blended ones set other greys; counting every set of the colour, as 0.6.56j did, took 808080 in a place the game's own world is black. */
static unsigned SeenDraws, SeenNoFog, SeenBlended, SeenReplay;   /* 0.6.70ah: of this frame's draws, how many had no fog, were blended, were our own replay: why a frame can have no fogged triangle */
static void NoteDraw(UINT Primitives) {
    SeenDraws++;
    if (!FogOn) { SeenNoFog++; return; }
    if (BlendOn) { SeenBlended++; return; }
    if (RiotFlashlightShadowBusy()) { SeenReplay++; return; }
    const DWORD Colour = CurrentFog & 0xFFFFFF;
    unsigned I = 0;
    while (I < 8 && ColourCount[I] && ColourSeen[I] != Colour) I++;
    if (I < 8) { ColourSeen[I] = Colour; ColourCount[I] += Primitives; }
}
static HRESULT STDMETHODCALLTYPE WatchedDraw(void *Self, DWORD Type, UINT Start, UINT Primitives) { NoteDraw(Primitives); return OriginalDraw(Self, Type, Start, Primitives); }
static HRESULT STDMETHODCALLTYPE WatchedDrawIndexed(void *Self, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Primitives) {
    NoteDraw(Primitives);
    return OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Primitives);
}
static HRESULT STDMETHODCALLTYPE WatchedDrawUP(void *Self, DWORD Type, UINT Primitives, const void *Data, UINT Stride) { NoteDraw(Primitives); return OriginalDrawUP(Self, Type, Primitives, Data, Stride); }
static HRESULT STDMETHODCALLTYPE WatchedDrawIndexedUP(void *Self, DWORD Type, UINT Min, UINT Vertices, UINT Primitives, const void *Indices, DWORD Format, const void *Data, UINT Stride) {
    NoteDraw(Primitives);
    return OriginalDrawIndexedUP(Self, Type, Min, Vertices, Primitives, Indices, Format, Data, Stride);
}

static HRESULT STDMETHODCALLTYPE WatchedState(void *Self, DWORD State, DWORD Value) {
    if (State == RenderStateFogColour) CurrentFog = Value;
    else if (State == RenderStateFogEnable) FogOn = Value;
    else if (State == RenderStateAlphaBlend) BlendOn = Value;
    return OriginalState(Self, State, Value);
}

typedef struct { float A, B, Sx, Sy, Up[3]; unsigned Draws, UpDraws; } Camera;

/* The projection most draws of this frame use, and the up most of them agree on. */
static int WorkOutCamera(Camera *Out) {
    /* 0.6.58k: looking down at the floor leaves few draws on the screen (the 0.6.58j log: 17 of the 20 needed), and the pass stopped. Once a camera has been worked out, the projection that matches it is
     * taken with as few as FewDraws draws; its up is then the commonest of this frame's, or the last known one when none of its draws gave a usable up. */
    static Camera Last;
    static int HaveLast;
    const Projection *Best = NULL;
    int Fallback = 0;
    for (unsigned I = 0; I < ProjectionCount; I++) if (Projections[I].Count >= EnoughDraws && (!Best || Projections[I].Count > Best->Count)) Best = &Projections[I];
    if (!Best && HaveLast) {
        for (unsigned I = 0; I < ProjectionCount; I++) {
            const Projection *const P = &Projections[I];
            if (P->Count >= FewDraws && Near(P->A, Last.A, 1e-4f) && Near(P->B, Last.B, 2e-3f) && Near(P->Sx, Last.Sx, 2e-3f) && Near(P->Sy, Last.Sy, 2e-3f) && (!Best || P->Count > Best->Count)) Best = P;
        }
        Fallback = Best != NULL;
    }
    if (!Best) return 0;
    const Direction *Up = NULL;
    for (unsigned I = 0; I < Best->UpCount; I++) if (!Up || Best->Ups[I].Count > Up->Count) Up = &Best->Ups[I];
    const float Length = Up ? sqrtf(Up->Sum[0] * Up->Sum[0] + Up->Sum[1] * Up->Sum[1] + Up->Sum[2] * Up->Sum[2]) : 0.0f;
    Out->A = Best->A; Out->B = Best->B; Out->Sx = Best->Sx; Out->Sy = Best->Sy;
    if (Length >= 1e-3f) {
        for (int K = 0; K < 3; K++) Out->Up[K] = Up->Sum[K] / Length;
        Out->Draws = Best->Count; Out->UpDraws = Up->Count;
    } else if (Fallback) {
        memcpy(Out->Up, Last.Up, sizeof Out->Up);
        Out->Draws = Best->Count; Out->UpDraws = 0;
    } else return 0;
    if (!Fallback) { Last = *Out; HaveLast = 1; }
    else { FewDrawsUsed++; Last.Up[0] = Out->Up[0]; Last.Up[1] = Out->Up[1]; Last.Up[2] = Out->Up[2]; }
    return 1;
}

/* ---------------------------------------------------------------- The pass */

static IDirect3DPixelShader9 *FogShader, *ViewShader;
static IDirect3DTexture9 *Copy;
static IDirect3DSurface9 *CopySurface;
static unsigned CopyWidth, CopyHeight;
static D3DFORMAT CopyFormat;
static IDirect3DStateBlock9 *Saved;
/* 0.6.57c: the beam is drawn at half the scene's size (a quarter of the pixels) and filtered back up, which takes the pattern of its dither away */
static IDirect3DTexture9 *BeamTexture;
static IDirect3DSurface9 *BeamSurface;
static unsigned BeamWidth, BeamHeight;
static D3DFORMAT BeamFormat;

typedef struct { float X, Y, Z, Rhw, U, V; } Vertex;
enum { VertexFormat = D3DFVF_XYZRHW | D3DFVF_TEX1 };

static void ReleaseCopy(void) {
    if (CopySurface) IDirect3DSurface9_Release(CopySurface);
    if (Copy) IDirect3DTexture9_Release(Copy);
    CopySurface = NULL; Copy = NULL; CopyWidth = CopyHeight = 0;
}

static void ReleaseBeam(void) {
    if (BeamSurface) IDirect3DSurface9_Release(BeamSurface);
    if (BeamTexture) IDirect3DTexture9_Release(BeamTexture);
    BeamSurface = NULL; BeamTexture = NULL; BeamWidth = BeamHeight = 0;
}

static void ReleaseAll(void) {
    ReleaseCopy();
    ReleaseBeam();
    RiotAmbientOcclusionRelease();
    if (Saved) { IDirect3DStateBlock9_Release(Saved); Saved = NULL; }
}

static void BeforeReset(void *Device) { (void)Device; ReleaseAll(); }
static void DeviceMade(void *Device, HWND Window) { (void)Window; GameDevice = Device; }

static void Fail(const char *Step, HRESULT Hr) {
    Log("[volumefog] the pass failed at %s (0x%08lX)", Step, (unsigned long)Hr);
    if (++Failures >= MostFailures) { GivenUp = 1; Log("[volumefog] three failures in a row: the pass is off for this session"); }
}

/* Direct3D refused the shaders in 0.6.56a to 0.6.56c (0x8876086C); the probes showed it: sub, and any instruction reading two constants. Kept as a diagnosis. */
static void ProbeShaders(IDirect3DDevice9 *Device) {
    static const struct { const char *Name; const unsigned long *Code; } Probes[] = {
        { "empty", RiotShaderProbeEmpty }, { "two samplers", RiotShaderProbeTwoSamplers }, { "sub", RiotShaderProbeSub }, { "negated source", RiotShaderProbeNegate },
        { "mad (xy, two swizzles of one constant)", RiotShaderProbeMad }, { "dp3", RiotShaderProbeDp3 }, { "rcp", RiotShaderProbeRcp }, { "cmp", RiotShaderProbeCmp },
        { "mad (t0 and temporaries)", RiotShaderProbeMadOne }, { "cmp (temporaries)", RiotShaderProbeCmpOne }, { "pow", RiotShaderProbePow }, { "exp", RiotShaderProbeExp }, { "rsq", RiotShaderProbeRsq }, { "lrp", RiotShaderProbeLrp } };
    for (unsigned I = 0; I < sizeof Probes / sizeof Probes[0]; I++) {
        IDirect3DPixelShader9 *Shader = NULL;
        const HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)Probes[I].Code, &Shader);
        Log("[volumefog] probe %s: %s (0x%08lX)", Probes[I].Name, SUCCEEDED(Hr) ? "ok" : "REFUSED", (unsigned long)Hr);
        if (Shader) IDirect3DPixelShader9_Release(Shader);
    }
}

/* Finds the instruction Direct3D refuses: the shader is made again with only its first N instructions followed by "mov oC0, r0", for growing N (from the
   first texld on, so that r0 is written); the first N that is refused names the instruction. 0.6.56d was still refused although the probes' two suspects
   were gone, so the shader's own instructions are tried one by one instead of guessing from probes. */
static void ScanShader(IDirect3DDevice9 *Device, const unsigned long *Code, unsigned Dwords, const char *Name) {
    DWORD Buffer[512];
    if (Dwords + 4 > 512) return;
    unsigned Position = 1, Index = 0;
    int SeenTexture = 0;
    while (Position < Dwords && Code[Position] != 0x0000FFFF) {
        const unsigned Length = (Code[Position] >> 24) & 0xF;
        const unsigned long Opcode = Code[Position] & 0xFFFF;
        const unsigned Next = Position + 1 + Length;
        if (Next > Dwords) break;
        Index++;
        if (Opcode == 0x42) SeenTexture = 1;
        if (SeenTexture && Opcode != 0x1F) {
            memcpy(Buffer, Code, Next * sizeof(DWORD));
            Buffer[Next] = 0x02000001; Buffer[Next + 1] = 0x800F0800; Buffer[Next + 2] = 0x80E40000; Buffer[Next + 3] = 0x0000FFFF;
            IDirect3DPixelShader9 *Shader = NULL;
            const HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, Buffer, &Shader);
            if (Shader) IDirect3DPixelShader9_Release(Shader);
            if (FAILED(Hr)) {
                char Words[160] = "";
                for (unsigned I = Position; I < Next && strlen(Words) < 120; I++) snprintf(Words + strlen(Words), sizeof Words - strlen(Words), " %08lX", (unsigned long)Code[I]);
                Log("[volumefog] %s: the shader up to instruction %u (opcode 0x%02lX, at word %u, words:%s) is refused (0x%08lX): that instruction, or its mix with the ones before, is the problem",
                    Name, Index, Opcode, Position, Words, (unsigned long)Hr);
                return;
            }
        }
        Position = Next;
    }
    Log("[volumefog] %s: every prefix of the shader is accepted; the refusal is at the end (the output) or in the whole", Name);
}

/* Makes one shader; Old (may be NULL) is a second choice if Direct3D refuses it. */
static HRESULT MakeShader(IDirect3DDevice9 *Device, const unsigned long *Plain, const unsigned long *Old, IDirect3DPixelShader9 **Out, const char *Name) {
    HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)Plain, Out);
    if (SUCCEEDED(Hr)) { Log("[volumefog] shader %s made", Name); return Hr; }
    Log("[volumefog] shader %s refused (0x%08lX); trying the older version", Name, (unsigned long)Hr);
    const HRESULT HrOld = Old ? IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)Old, Out) : Hr;
    if (SUCCEEDED(HrOld)) { Log("[volumefog] shader %s: the older version was made", Name); return HrOld; }
    Log("[volumefog] shader %s: the older version is refused too (0x%08lX)", Name, (unsigned long)HrOld);
    static int Scanned;
    if (!Scanned) {
        Scanned = 1;
        ProbeShaders(Device);
        ScanShader(Device, Plain, Plain == RiotShaderVolumeFog ? RiotShaderVolumeFogDwords : RiotShaderVolumeFogViewDwords, Name);
    }
    return Hr;
}

static DWORD Pack(DWORD Colour, int Shift) { return (Colour >> Shift) & 0xFF; }

static unsigned MostDraws(void) {
    unsigned Most = 0;
    for (unsigned I = 0; I < ProjectionCount; I++) if (Projections[I].Count > Most) Most = Projections[I].Count;
    return Most;
}

static unsigned WindowSkips[4], WindowStart, WindowLines;   /* no depth texture, no projection at all, projections but none with enough draws, wrong target */

static void Pass(void *DevicePointer) {
    Frame++;
    if (Frame % 600 == 0 && WindowLines < 12) {
        WindowLines++;
        Log("[volumefog] passes %u of the last %u calls (%u in all, %u of them with the camera of a few draws): without a depth texture %u, without any projection seen %u, with projections but none of %u draws %u, with another target %u", Passes - WindowStart, 600u, Passes, FewDrawsUsed, WindowSkips[0], WindowSkips[1], (unsigned)EnoughDraws, WindowSkips[2], WindowSkips[3]);
        WindowStart = Passes; memset(WindowSkips, 0, sizeof WindowSkips);
        if (BeamIntensity > 0.0f || GlowIntensity > 0.0f) {
            Log("[glow] %u light glows drawn in the last 600 calls (%u lights seen in draws)", GlowDrawn - GlowWindowDrawn, GlowNoted); GlowWindowDrawn = GlowDrawn;
            Log("[beam] last %u calls: %u beam passes, %u without the flashlight's map, pose or camera (%u steps, intensity %g)", 600u, BeamPasses - BeamWindowPasses, BeamNoView - BeamWindowNoView, BeamSteps, (double)BeamIntensity);
            BeamWindowPasses = BeamPasses; BeamWindowNoView = BeamNoView;
        }
    }
    {   /* the colour of most of the frame's opaque fogged triangles so far; none: black */
        unsigned Best = 0, Total = 0;
        for (unsigned I = 0; I < 8; I++) { Total += ColourCount[I]; if (ColourCount[I] > ColourCount[Best]) Best = I; }
        DWORD Chosen = ColourCount[Best] ? ColourSeen[Best] : 0;
        /* 0.6.70ah: a frame with no opaque fogged triangle at all (the 0.6.70ag log: the yard of The Suffering with the flashlight off, the colour went from 1D1E21 to black within one frame of
         * the key and back with it, and the fog turned from a grey-green haze into a darkening) says nothing about the colour of the level's fog: it keeps the last colour a frame with triangles had. */
        static DWORD Held; static int HaveHeld; static unsigned HeldFrames, HeldLines;
        if (Total) { Held = Chosen; HaveHeld = 1; }
        else if (HaveHeld) {
            Chosen = Held; HeldFrames++;
            if (HeldLines < 12 && (HeldFrames == 1 || HeldFrames % 300 == 0)) {
                HeldLines++;
                Log("[volumefog] no opaque fogged triangle in this frame, the colour %06lX of the last frame that had some is kept (%u such frame(s) so far); this frame's draws: %u in all, %u with the fog off, %u blended, %u of the flashlight's replay; the game's last fog colour %06lX, fog %s",
                    (unsigned long)Held, HeldFrames, SeenDraws, SeenNoFog, SeenBlended, SeenReplay, (unsigned long)(CurrentFog & 0xFFFFFF), FogOn ? "on" : "off");
            }
        }
        if (Chosen != GameColour || Frame == 1) {
            if (ColourChanges < 40) {
                ColourChanges++;
                char Words[200] = "";
                for (unsigned I = 0; I < 8 && ColourCount[I]; I++) snprintf(Words + strlen(Words), sizeof Words - strlen(Words), " %06lX x %u", (unsigned long)ColourSeen[I], ColourCount[I]);
                Log("[volumefog] the game's fog colour is now %06lX (was %06lX): opaque fogged triangles of this frame so far (%u):%s", (unsigned long)Chosen, (unsigned long)GameColour, Total, Total ? Words : " none, so black");
            }
            GameColour = Chosen;
        }
    }
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)DevicePointer;
    if (GivenUp || !Device) return;
    IDirect3DTexture9 *const Depth = (IDirect3DTexture9 *)RiotDepthTexture();
    Camera Cam;
    if (!Depth || !WorkOutCamera(&Cam)) {
        Skipped++;
        WindowSkips[!Depth ? 0 : ProjectionCount == 0 ? 1 : 2]++;
        if (!Logged && Frame > 600 && Skipped > 300) { Logged = 1; Log("[volumefog] 300 frames without a pass so far: %s (matrices seen %u, plain %u; this frame: %u projections, the commonest with %u draws, %u needed)", Depth ? "no camera could be worked out" : "no INTZ depth texture", WritesSeen, WritesPlain, ProjectionCount, MostDraws(), (unsigned)EnoughDraws); }
        return;
    }
    IDirect3DSurface9 *Scene = NULL;
    D3DSURFACE_DESC Desc;
    if (FAILED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Scene)) || !Scene) return;
    IDirect3DSurface9_GetDesc(Scene, &Desc);
    D3DSURFACE_DESC DepthDesc;
    IDirect3DTexture9_GetLevelDesc(Depth, 0, &DepthDesc);
    if (Desc.MultiSampleType != D3DMULTISAMPLE_NONE || Desc.Width != DepthDesc.Width || Desc.Height != DepthDesc.Height || (Desc.Format != D3DFMT_A8R8G8B8 && Desc.Format != D3DFMT_X8R8G8B8)) {
        Skipped++;
        WindowSkips[3]++;
        if (Lines < MostLines) { Lines++; Log("[volumefog] the render target (%ux%u, format %lu, multisample %lu) is not the depth's size (%ux%u) or not a plain 32-bit colour; no pass this frame", Desc.Width, Desc.Height, (unsigned long)Desc.Format, (unsigned long)Desc.MultiSampleType, DepthDesc.Width, DepthDesc.Height); }
        IDirect3DSurface9_Release(Scene);
        return;
    }
    HRESULT Hr = D3D_OK;
    const char *Step = "making the shaders";
    if (Mode >= 1 && !FogShader) Hr = MakeShader(Device, RiotShaderVolumeFog, NULL, &FogShader, "fog");
    if (Mode >= 1 && SUCCEEDED(Hr) && !ViewShader) Hr = MakeShader(Device, RiotShaderVolumeFogView, NULL, &ViewShader, "view");
    if (GlowIntensity > 0.0f && !GlowShader && !GlowGivenUp) {
        const HRESULT HrGlow = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderGlowPoint, &GlowShader);
        if (FAILED(HrGlow)) { GlowGivenUp = 1; GlowShader = NULL; Log("[glow] the shader (%u dwords) is refused (0x%08lX): no glow this session", RiotShaderGlowPointDwords, (unsigned long)HrGlow); }
        else Log("[glow] shader made (%u dwords)", RiotShaderGlowPointDwords);
    }
    if ((BeamIntensity > 0.0f || GlowIntensity > 0.0f) && !BeamShader && !BeamGivenUp) {   /* 0.6.57a: 16 steps; where Direct3D refuses that many instructions, 8 */
        HRESULT HrBeam = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderBeamFlashlight, &BeamShader);
        BeamSteps = 16;
        if (FAILED(HrBeam)) {
            Log("[beam] the 16-step shader (%u dwords) is refused (0x%08lX); trying the 8-step one", RiotShaderBeamFlashlightDwords, (unsigned long)HrBeam);
            HrBeam = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderBeamFlashlightShort, &BeamShader);
            BeamSteps = 8;
        }
        if (FAILED(HrBeam)) { BeamGivenUp = 1; BeamShader = NULL; Log("[beam] the 8-step shader is refused too (0x%08lX): no beam this session", (unsigned long)HrBeam); }
        else Log("[beam] shader made: %u steps", BeamSteps);
        if (!BeamGivenUp && !BlurShader) {
            HrBeam = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderBeamBlur, &BlurShader);
            if (FAILED(HrBeam)) {   /* 0.6.57d: the 3 x 3 filter is refused (0.6.57c's was, 0x8876086C): one bilinear read instead */
                Log("[beam] the filter shader (%u dwords) is refused (0x%08lX); trying the plain copy (no filter but the sampler's bilinear one)", RiotShaderBeamBlurDwords, (unsigned long)HrBeam);
                BlurShader = NULL;
                HrBeam = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderBeamCopy, &BlurShader);
                if (SUCCEEDED(HrBeam)) Log("[beam] plain copy shader made (the dither's pattern is only smoothed by the bilinear filter)");
            } else Log("[beam] filter shader made");
            if (FAILED(HrBeam)) { BeamGivenUp = 1; BlurShader = NULL; Log("[beam] the copy shader is refused too (0x%08lX): no beam this session", (unsigned long)HrBeam); }
        }
    }
    if (SUCCEEDED(Hr) && Mode >= 1 && (!Copy || CopyWidth != Desc.Width || CopyHeight != Desc.Height || CopyFormat != Desc.Format)) {
        ReleaseCopy();
        Step = "making the copy of the scene";
        Hr = IDirect3DDevice9_CreateTexture(Device, Desc.Width, Desc.Height, 1, D3DUSAGE_RENDERTARGET, Desc.Format, D3DPOOL_DEFAULT, &Copy, NULL);
        if (SUCCEEDED(Hr)) Hr = IDirect3DTexture9_GetSurfaceLevel(Copy, 0, &CopySurface);
        if (SUCCEEDED(Hr)) { CopyWidth = Desc.Width; CopyHeight = Desc.Height; CopyFormat = Desc.Format; }
        else ReleaseCopy();
    }
    if (SUCCEEDED(Hr)) {
        Step = "capturing the states";
        Hr = Saved ? IDirect3DStateBlock9_Capture(Saved) : IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Saved);
    }
    if (FAILED(Hr)) { Fail(Step, Hr); IDirect3DSurface9_Release(Scene); return; }

    IDirect3DSurface9 *OurDepth = NULL;
    IDirect3DDevice9_GetDepthStencilSurface(Device, &OurDepth);
    {   /* 0.6.66d: which depth buffer and which target the scene was drawn with when the effects run (the Ties That Bind AO came out white: the INTZ may not be the depth the scene used). Written when the pair changes, 12 times at most. */
        static void *LastDepth, *LastScene, *LastBack; static unsigned Written;
        IDirect3DSurface9 *IntzSurface = NULL, *Back = NULL;
        if (Depth) IDirect3DTexture9_GetSurfaceLevel(Depth, 0, &IntzSurface);
        IDirect3DDevice9_GetBackBuffer(Device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &Back);
        if (Written < 12 && (LastDepth != (void *)OurDepth || LastScene != (void *)Scene || LastBack != (void *)Back)) {
            D3DSURFACE_DESC DepthDesc = { 0 };
            if (OurDepth) IDirect3DSurface9_GetDesc(OurDepth, &DepthDesc);
            Log("[depth] at the effects' pass: the scene is drawn into %p (%ux%u, format %u; the back buffer is %p), the device's depth surface is %p (%ux%u, format %u), our INTZ texture's surface is %p: %s",
                (void *)Scene, Desc.Width, Desc.Height, (unsigned)Desc.Format, (void *)Back, (void *)OurDepth, DepthDesc.Width, DepthDesc.Height, (unsigned)DepthDesc.Format, (void *)IntzSurface,
                OurDepth && OurDepth == IntzSurface ? "the scene was drawn with our depth" : "NOT the depth the scene was drawn with: the texture holds no scene depth");
            LastDepth = OurDepth; LastScene = Scene; LastBack = Back; Written++;
        }
        if (IntzSurface) IDirect3DSurface9_Release(IntzSurface);
        if (Back) IDirect3DSurface9_Release(Back);
    }
    RiotFlashlightShadowHold(1);
    Step = "copying the scene";
    Hr = Mode >= 1 ? IDirect3DDevice9_StretchRect(Device, Scene, NULL, CopySurface, NULL, D3DTEXF_NONE) : D3D_OK;
    if (SUCCEEDED(Hr)) {
        IDirect3DDevice9_SetDepthStencilSurface(Device, NULL);   /* the depth texture is read below, so it cannot also be the depth buffer */
        IDirect3DDevice9_SetVertexShader(Device, NULL);
        IDirect3DDevice9_SetFVF(Device, VertexFormat);
        static const D3DRENDERSTATETYPE Off[] = { D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_STENCILENABLE, D3DRS_ALPHATESTENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_LIGHTING, D3DRS_FOGENABLE, D3DRS_SCISSORTESTENABLE,
                                                   D3DRS_SPECULARENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_SEPARATEALPHABLENDENABLE };
        for (unsigned I = 0; I < sizeof Off / sizeof Off[0]; I++) IDirect3DDevice9_SetRenderState(Device, Off[I], FALSE);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0xF);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_CLIPPLANEENABLE, 0);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_FILLMODE, D3DFILL_SOLID);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_WRAP0, 0);
        for (DWORD Stage = 0; Stage < 2; Stage++) {
            IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_MINFILTER, D3DTEXF_POINT);
            IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
            IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
            IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
            IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_SRGBTEXTURE, FALSE);
        }
        const float Right = (float)Desc.Width - 0.5f, Bottom = (float)Desc.Height - 0.5f;
        const Vertex Corners[4] = { { -0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f }, { Right, -0.5f, 0.0f, 1.0f, 1.0f, 0.0f },
                                    { -0.5f, Bottom, 0.0f, 1.0f, 0.0f, 1.0f }, { Right, Bottom, 0.0f, 1.0f, 1.0f, 1.0f } };
        if (Mode >= 1) {
        IDirect3DDevice9_SetPixelShader(Device, Mode == 2 ? ViewShader : FogShader);
        IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Copy);
        IDirect3DDevice9_SetTexture(Device, 1, (IDirect3DBaseTexture9 *)Depth);
        const DWORD Colour = ColourSet ? WantedColour : GameColour;
        const float Metre = RiotUnitsPerEditor();
        const float C0[4] = { Cam.A, Cam.B, 0.999999f, 1.0f };
        const float C1[4] = { 2.0f / Cam.Sx, -2.0f / Cam.Sy, -1.0f / Cam.Sx, 1.0f / Cam.Sy };
        const float C2[4] = { Cam.Up[0], Cam.Up[1], Cam.Up[2], 0.0f };
        const float C3[4] = { 1.0f / (Visibility * Metre), 1.4426950f / (Falloff * Metre), Base * Metre, 0.5f };
        const float C4[4] = { Pack(Colour, 16) / 255.0f, Pack(Colour, 8) / 255.0f, Pack(Colour, 0) / 255.0f, 1.0f };
        const float C5[4] = { 1.4426950f, 0.0f, 0.0f, 0.0f };
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, C0, 1);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, C1, 1);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, C2, 1);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, C3, 1);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 4, C4, 1);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 5, C5, 1);
        Step = "drawing the fog";
        Hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Corners, sizeof(Vertex));
        }
        /* 0.6.58d: the ambient occlusion multiplies the scene (the fog included) before the beam and the glow are added on top of it */
        if (SUCCEEDED(Hr) && RiotAmbientOcclusionOn()) {
            Step = "drawing the ambient occlusion";
            Hr = RiotAmbientOcclusionDraw(Device, Depth, Scene, Desc.Width, Desc.Height, Cam.A, Cam.B, Cam.Sx, Cam.Sy);
        }
        /* 0.6.57a: the flashlight's beam, added to the scene (what the fog just did included). 0.6.57c: drawn into a target of half the size, then filtered and added. */
        RiotFlashlightBeamView View;
        memset(&View, 0, sizeof View);   /* 0.6.57g: RiotFlashlightShadowBeam leaves it untouched when it has no map, pose or camera */
        int HaveView = 0;
        if (SUCCEEDED(Hr) && (BeamIntensity > 0.0f || (GlowIntensity > 0.0f && !GlowGivenUp)) && BeamShader && BlurShader && !BeamGivenUp) {
            const unsigned HalfWidth = (Desc.Width + 1) / 2, HalfHeight = (Desc.Height + 1) / 2;
            if (BeamIntensity > 0.0f && !(HaveView = RiotFlashlightShadowBeam(&View))) BeamNoView++;
            /* 0.6.58a: the lights of this frame's draws that were seen with the camera's own projection, the most important ones first */
            const GlowLight *Chosen[MostGlowDrawn];
            unsigned ChosenCount = 0;
            if (GlowIntensity > 0.0f && !GlowGivenUp && GlowShader && GlowFrame + 1 == Frame) {
                unsigned Taken[MostGlow] = { 0 };
                for (unsigned N = 0; N < MostGlowDrawn; N++) {
                    int Best = -1; float BestScore = 0.0f;
                    for (unsigned K = 0; K < GlowCount; K++) {
                        const GlowLight *const G = &GlowList[K];
                        if (Taken[K] || !Near(G->Sx, Cam.Sx, 2e-3f) || !Near(G->Sy, Cam.Sy, 2e-3f)) continue;
                        const float Score = G->Strength / (G->P[2] * G->P[2]);
                        if (Best < 0 || Score > BestScore) { Best = (int)K; BestScore = Score; }
                    }
                    if (Best < 0) break;
                    Taken[Best] = 1;
                    Chosen[ChosenCount++] = &GlowList[Best];
                }
            }
            GlowCount = 0;
            if (!BeamTexture || BeamWidth != HalfWidth || BeamHeight != HalfHeight) {
                ReleaseBeam();
                static const D3DFORMAT Formats[2] = { D3DFMT_A16B16G16R16F, D3DFMT_A8R8G8B8 };   /* the beam's values are small: half-float where the card can, else 8 bits */
                HRESULT HrTarget = D3DERR_INVALIDCALL;
                for (int F = 0; F < 2 && FAILED(HrTarget); F++) {
                    HrTarget = IDirect3DDevice9_CreateTexture(Device, HalfWidth, HalfHeight, 1, D3DUSAGE_RENDERTARGET, Formats[F], D3DPOOL_DEFAULT, &BeamTexture, NULL);
                    if (SUCCEEDED(HrTarget)) BeamFormat = Formats[F];
                }
                if (SUCCEEDED(HrTarget)) HrTarget = IDirect3DTexture9_GetSurfaceLevel(BeamTexture, 0, &BeamSurface);
                if (FAILED(HrTarget)) { ReleaseBeam(); BeamGivenUp = 1; Log("[beam] the half-size target (%ux%u) could not be made (0x%08lX): no beam this session", HalfWidth, HalfHeight, (unsigned long)HrTarget); }
                else { BeamWidth = HalfWidth; BeamHeight = HalfHeight; Log("[beam] half-size target %ux%u, format %s", HalfWidth, HalfHeight, BeamFormat == D3DFMT_A16B16G16R16F ? "16-bit float" : "8-bit (no float target: the beam may show steps)"); }
            }
            if (BeamSurface && !BeamGivenUp && ((HaveView && View.Far > 0.0f) || ChosenCount)) {
                const int BeamOn = HaveView && View.Far > 0.0f;
                const float Far = BeamOn ? View.Far : 1.0f, WStart = -Cam.B / Cam.A, WReach = Far;
                float Tint[3] = { Pack(BeamColour, 16) / 255.0f, Pack(BeamColour, 8) / 255.0f, Pack(BeamColour, 0) / 255.0f };
                if (!BeamColourSet && View.ColourKnown) {   /* the flashlight's own colour, as bright as its brightest channel: how bright the beam is stays the .ini's */
                    float Brightest = View.Colour[0];
                    if (View.Colour[1] > Brightest) Brightest = View.Colour[1];
                    if (View.Colour[2] > Brightest) Brightest = View.Colour[2];
                    for (int K = 0; K < 3; K++) Tint[K] = View.Colour[K] / Brightest;
                }
                const float B0[4] = { Cam.A, Cam.B, 0.0f, 1.0f };
                const float B1[4] = { 2.0f / Cam.Sx, -2.0f / Cam.Sy, -1.0f / Cam.Sx, 1.0f / Cam.Sy };
                const float B5[4] = { Cam.B * View.Rows[0][2], Cam.B * View.Rows[1][2], Cam.B * View.Rows[2][2], 0.0f };
                const float B6[4] = { 0.5f, -0.5f, 1.0f / Far, 1.0f };
                const float B7[4] = { 1.0f, View.Bias / Far, 0.0f, 1.0f / 256.0f };
                const float B8[4] = { (float)HalfWidth * 0.7548776662f, (float)HalfHeight * 0.5698402910f, 0.0f, 0.0f };
                const float B9[4] = { Cam.A + Cam.B / WReach, WStart, 1.0f / (float)BeamSteps, 0.0f };
                const float B10[4] = { BeamIntensity * BeamMultiplier * BeamScale / Far, 0.0f, 0.0f, 0.0f };   /* 0.6.57b: 1.0 in the ini is BeamScale of the shader's sum */
                const float B11[4] = { Tint[0], Tint[1], Tint[2], 1.0f };
                const float B12[4] = { 2.0f, -2.0f, -1.0f, 1.0f };
                const float HalfRight = (float)HalfWidth - 0.5f, HalfBottom = (float)HalfHeight - 0.5f;
                const Vertex Small[4] = { { -0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f }, { HalfRight, -0.5f, 0.0f, 1.0f, 1.0f, 0.0f },
                                          { -0.5f, HalfBottom, 0.0f, 1.0f, 0.0f, 1.0f }, { HalfRight, HalfBottom, 0.0f, 1.0f, 1.0f, 1.0f } };
                /* 1: the beam into the half-size target (blending is off; the target starts black) */
                Step = "drawing the beam";
                RiotCrashStep = "beam: SetRenderTarget(half-size target)";
                Hr = IDirect3DDevice9_SetRenderTarget(Device, 0, BeamSurface);
                if (SUCCEEDED(Hr)) {
                    RiotCrashStep = "beam: Clear";
                    IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0);
                    if (BeamOn) {
                    RiotCrashStep = "beam: SetPixelShader(beam)";
                    IDirect3DDevice9_SetPixelShader(Device, BeamShader);
                    RiotCrashStep = "beam: SetTexture(0, depth)";
                    IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Depth);
                    /* 0.6.57f: 0.6.57e crashed inside this SetTexture, the same way twice. What stage 1 held, and the map's address, go to the log whenever they change; the map is asked its size first. */
                    static void *LastMap; static void *LastHeld;
                    int MapOk = 1;
                    IDirect3DBaseTexture9 *Held = NULL;
                    static char StepText[160];
                    snprintf(StepText, sizeof StepText, "beam: GetTexture(1) (map %p)", View.Map);
                    RiotCrashStep = StepText;
                    IDirect3DDevice9_GetTexture(Device, 1, &Held);
                    static unsigned MapLines; if ((View.Map != LastMap || (void *)Held != LastHeld) && MapLines < 4) { MapLines++; Log("[beam] flashlight map at %p (was %p); stage 1 holds %p (was %p); pass %u", View.Map, LastMap, (void *)Held, LastHeld, BeamPasses + 1); LastMap = View.Map; LastHeld = (void *)Held; }
                    if (Held) IDirect3DBaseTexture9_Release(Held);
                    snprintf(StepText, sizeof StepText, "beam: GetLevelDesc of the map %p", View.Map);
                    D3DSURFACE_DESC MapDesc;
                    const HRESULT HrMap = IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)View.Map, 0, &MapDesc);
                    if (FAILED(HrMap) || MapDesc.Format != D3DFMT_R32F) { Log("[beam] the flashlight's map %p is not usable (0x%08lX, format %lu): no beam this frame", View.Map, (unsigned long)HrMap, (unsigned long)MapDesc.Format); MapOk = 0; }
                    snprintf(StepText, sizeof StepText, "beam: SetTexture(1, none) before the map %p", View.Map);
                    IDirect3DDevice9_SetTexture(Device, 1, NULL);
                    snprintf(StepText, sizeof StepText, "beam: SetTexture(1, flashlight map %p)", View.Map);
                    if (MapOk) IDirect3DDevice9_SetTexture(Device, 1, (IDirect3DBaseTexture9 *)View.Map);
                    RiotCrashStep = "beam: samplers and constants";
                    IDirect3DDevice9_SetSamplerState(Device, 1, D3DSAMP_ADDRESSU, D3DTADDRESS_BORDER);   /* outside the map: lit (white), as in SpotLight.psh */
                    IDirect3DDevice9_SetSamplerState(Device, 1, D3DSAMP_ADDRESSV, D3DTADDRESS_BORDER);
                    IDirect3DDevice9_SetSamplerState(Device, 1, D3DSAMP_BORDERCOLOR, 0xFFFFFFFF);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, B0, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, B1, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, View.Rows[0], 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, View.Rows[1], 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 4, View.Rows[2], 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 5, B5, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 6, B6, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 7, B7, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 8, B8, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 9, B9, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 10, B10, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 11, B11, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 12, B12, 1);
                    RiotCrashStep = "beam: draw into the half-size target";
                    Hr = MapOk ? IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Small, sizeof(Vertex)) : S_OK;   /* no usable map: the target stays black, so nothing is added this frame, and it is not a failure */
                    }
                    if (ChosenCount) {   /* 0.6.58a: the glow of the point lights, added into the same target (blending on from here; the beam was drawn with it off) */
                        RiotCrashStep = "glow: states";
                        IDirect3DDevice9_SetPixelShader(Device, GlowShader);
                        IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Depth);
                        IDirect3DDevice9_SetTexture(Device, 1, NULL);
                        IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, TRUE);
                        IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_ONE);
                        IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_ONE);
                        IDirect3DDevice9_SetRenderState(Device, D3DRS_BLENDOP, D3DBLENDOP_ADD);
                        IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0x7);
                        IDirect3DDevice9_SetRenderState(Device, D3DRS_SCISSORTESTENABLE, TRUE);
                        IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, B0, 1);
                        IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, B1, 1);
                        for (unsigned N = 0; N < ChosenCount; N++) {
                            const GlowLight *const G = Chosen[N];
                            const float E = sqrtf(G->Strength * 0.5f) * GlowRadius, Reach = 8.0f * E;
                            const float Wcap = G->P[2] + 12.0f * E;
                            const float Centre[2] = { (Cam.Sx * G->P[0] / G->P[2] * 0.5f + 0.5f) * (float)HalfWidth, (0.5f - Cam.Sy * G->P[1] / G->P[2] * 0.5f) * (float)HalfHeight };
                            const float Half[2] = { Reach * Cam.Sx / G->P[2] * 0.5f * (float)HalfWidth, Reach * Cam.Sy / G->P[2] * 0.5f * (float)HalfHeight };
                            RECT Box = { 0, 0, (LONG)HalfWidth, (LONG)HalfHeight };
                            if (G->P[2] > Reach) {
                                Box.left = (LONG)floorf(Centre[0] - Half[0]); Box.right = (LONG)ceilf(Centre[0] + Half[0]);
                                Box.top = (LONG)floorf(Centre[1] - Half[1]); Box.bottom = (LONG)ceilf(Centre[1] + Half[1]);
                                if (Box.left < 0) Box.left = 0;
                                if (Box.top < 0) Box.top = 0;
                                if (Box.right > (LONG)HalfWidth) Box.right = (LONG)HalfWidth;
                                if (Box.bottom > (LONG)HalfHeight) Box.bottom = (LONG)HalfHeight;
                            }
                            if (Box.right <= Box.left || Box.bottom <= Box.top) continue;
                            const float G2[4] = { G->P[0], G->P[1], G->P[2], 0.0f };
                            const float G3[4] = { E * E, 0.5f, 0.0f, Cam.A + Cam.B / Wcap };
                            const float Gain = BeamIntensity * GlowMultiplier * GlowScale;   /* 0.6.61h: BeamIntensity, the number the window changes; GlowIntensity only says the glow was on at start-up */
                            const float G4[4] = { G->Colour[0] * Gain, G->Colour[1] * Gain, G->Colour[2] * Gain, 0.0f };
                            IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, G2, 1);
                            IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, G3, 1);
                            IDirect3DDevice9_SetPixelShaderConstantF(Device, 4, G4, 1);
                            IDirect3DDevice9_SetScissorRect(Device, &Box);
                            RiotCrashStep = "glow: draw of one light";
                            IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Small, sizeof(Vertex));
                            GlowDrawn++;
                            if (GlowLines < 12 && (BeamPasses == 0 || BeamPasses == 599) && N < 4) { GlowLines++; Log("[glow] light %u of %u: view (%.0f %.0f %.0f), strength %g, colour %.3f %.3f %.3f, core radius %.0f, box %ld,%ld to %ld,%ld", N + 1, ChosenCount, (double)G->P[0], (double)G->P[1], (double)G->P[2], (double)G->Strength, (double)G->Colour[0], (double)G->Colour[1], (double)G->Colour[2], (double)E, (long)Box.left, (long)Box.top, (long)Box.right, (long)Box.bottom); }
                        }
                        IDirect3DDevice9_SetRenderState(Device, D3DRS_SCISSORTESTENABLE, FALSE);
                    }
                }
                /* 2: back on the scene, the target filtered and added (the beam is colour only: the scene's alpha is left alone) */
                RiotCrashStep = "beam: SetRenderTarget(scene) after the beam";
                IDirect3DDevice9_SetRenderTarget(Device, 0, Scene);
                if (SUCCEEDED(Hr)) {
                    const float Dx = 1.0f / (float)HalfWidth, Dy = 1.0f / (float)HalfHeight;
                    const float K0[4] = { Dx, 0.0f, 0.0f, 0.0f }, K1[4] = { -Dx, 0.0f, 0.0f, 0.0f }, K2[4] = { 0.0f, Dy, 0.0f, 0.0f }, K3[4] = { 0.0f, -Dy, 0.0f, 0.0f };
                    const float K4[4] = { Dx, Dy, 0.0f, 0.0f }, K5[4] = { -Dx, Dy, 0.0f, 0.0f }, K6[4] = { Dx, -Dy, 0.0f, 0.0f }, K7[4] = { -Dx, -Dy, 0.0f, 0.0f };
                    const float K8[4] = { 1.0f / 16.0f, 2.0f / 16.0f, 4.0f / 16.0f, 0.0f }, K9[4] = { 1.0f, 1.0f, 1.0f, 1.0f }, K10[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                    Step = "adding the beam";
                    RiotCrashStep = "beam: SetPixelShader(filter)";
                    IDirect3DDevice9_SetPixelShader(Device, BlurShader);
                    RiotCrashStep = "beam: SetTexture(0, half-size beam)";
                    IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)BeamTexture);
                    RiotCrashStep = "beam: SetTexture(1, none)";
                    IDirect3DDevice9_SetTexture(Device, 1, NULL);
                    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
                    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
                    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, TRUE);
                    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_ONE);
                    IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_ONE);
                    IDirect3DDevice9_SetRenderState(Device, D3DRS_BLENDOP, D3DBLENDOP_ADD);
                    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0x7);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, K0, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, K1, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, K2, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, K3, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 4, K4, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 5, K5, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 6, K6, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 7, K7, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 8, K8, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 9, K9, 1);
                    IDirect3DDevice9_SetPixelShaderConstantF(Device, 10, K10, 1);
                    RiotCrashStep = "beam: draw of the filtered beam into the scene";
                    Hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Corners, sizeof(Vertex));
                }
                if (SUCCEEDED(Hr)) {
                    BeamPasses++;
                    if (BeamPasses == 1 || BeamPasses == 600)
                        Log("[beam] pass %u: reach %g, near %g (view units), bias %g, intensity %g, colour %s %.3f %.3f %.3f (%s), %u steps; the flashlight's colour as the game sets it (%g %g %g)%s", BeamPasses, (double)Far, (double)WStart,
                            (double)View.Bias, (double)BeamIntensity, BeamColourSet ? "from the .ini" : View.ColourKnown ? "the game's" : "the default (no flashlight colour seen)", (double)Tint[0], (double)Tint[1], (double)Tint[2],
                            BeamFormat == D3DFMT_A16B16G16R16F ? "float target" : "8-bit target", BeamSteps, (double)View.Colour[0], (double)View.Colour[1], (double)View.Colour[2], View.ColourKnown ? "" : " [none seen]");
                }
            }
        }
    }
    RiotCrashStep = "pass end: textures off";
    IDirect3DDevice9_SetTexture(Device, 0, NULL);
    IDirect3DDevice9_SetTexture(Device, 1, NULL);
    RiotCrashStep = "pass end: SetRenderTarget(scene)";
    IDirect3DDevice9_SetRenderTarget(Device, 0, Scene);
    RiotCrashStep = "pass end: state block Apply";
    IDirect3DStateBlock9_Apply(Saved);
    RiotCrashStep = "pass end: SetDepthStencilSurface";
    IDirect3DDevice9_SetDepthStencilSurface(Device, OurDepth);   /* a state block does not hold it */
    if (OurDepth) IDirect3DSurface9_Release(OurDepth);
    RiotCrashStep = NULL;
    RiotFlashlightShadowHold(0);
    IDirect3DSurface9_Release(Scene);
    if (FAILED(Hr)) { Fail(Step, Hr); return; }
    Failures = 0;
    Passes++;
    if (Passes == 1 || Passes == 600) {
        for (unsigned I = 0; I < ProjectionCount; I++)
            Log("[volumefog]   projection %u of %u seen so far this frame: A %g, B %g, sx %g, sy %g, %u draws, %u directions of y", I + 1, ProjectionCount, (double)Projections[I].A, (double)Projections[I].B,
                (double)Projections[I].Sx, (double)Projections[I].Sy, Projections[I].Count, Projections[I].UpCount);
    }
    if (Passes == 1 || Passes == 600 || Passes == 3000) {
        Log("[volumefog] pass %u (frame %u): scene %ux%u; A %g, B %g, near %g, far %g (view units); sx %g, sy %g; up in view space (%.3f %.3f %.3f), %u of %u draws agree; "
            "fog colour %06lX%s, visibility %g, falloff %g, base %g (editor units)", Passes, Frame, Desc.Width, Desc.Height, (double)Cam.A, (double)Cam.B, (double)(-Cam.B / Cam.A),
            Absolute(Cam.A - 1.0f) < 1e-6f ? 0.0 : (double)(Cam.A * (-Cam.B / Cam.A) / (Cam.A - 1.0f)), (double)Cam.Sx, (double)Cam.Sy, (double)Cam.Up[0], (double)Cam.Up[1], (double)Cam.Up[2],
            Cam.UpDraws, Cam.Draws, (unsigned long)(ColourSet ? WantedColour : GameColour), ColourSet ? " (from the .ini)" : " (the game's)", (double)Visibility, (double)Falloff, (double)Base);
    }
}

/* The next frame's matrices start from nothing. */
static void BeforePresent(void *Device) {
    (void)Device;
    ProjectionCount = 0;
    memset(ColourCount, 0, sizeof ColourCount);
    SeenDraws = SeenNoFog = SeenBlended = SeenReplay = 0;
}

static int Hook(DWORD *Vtable, int Slot, void *Ours, void *Original) {
    *(DWORD *)Original = Vtable[Slot];
    const DWORD New = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &New, 4);
}

static void Created(void *Device, HWND Window) {
    DeviceMade(Device, Window);
    if (!Device || OriginalConstants) return;
    DWORD *const Vtable = *(DWORD **)Device;
    if (!Hook(Vtable, SlotSetVertexShaderConstantF, (void *)WatchedConstants, &OriginalConstants) || !Hook(Vtable, SlotSetRenderState, (void *)WatchedState, &OriginalState) ||
        !Hook(Vtable, SlotDraw, (void *)WatchedDraw, &OriginalDraw) || !Hook(Vtable, SlotDrawIndexed, (void *)WatchedDrawIndexed, &OriginalDrawIndexed) ||
        !Hook(Vtable, SlotDrawUP, (void *)WatchedDrawUP, &OriginalDrawUP) || !Hook(Vtable, SlotDrawIndexedUP, (void *)WatchedDrawIndexedUP, &OriginalDrawIndexedUP)) {
        Log("[volumefog] the device's SetVertexShaderConstantF, SetRenderState or draw calls could not be watched; the fog is off");
        GivenUp = 1;
    }
}

void RiotVolumeFogApply(void) {
    if (CurrentGame == GameUnknown) return;
    Mode = IniInt("Fog", "Volumetric", 0);
    RiotAmbientOcclusionApply();   /* 0.6.58d: the same pass draws it */
    /* 0.6.58b: one key for the flashlight's beam and the glow of the other lights (0.6.57a to 0.6.58a had fFlashlightVolumetricFog and fLightGlow). "VolumetricLighting" is read too, for the spelling. */
    BeamIntensity = IniFloat("AdvancedVideo", "VolumetricLightning", -1.0f);
    if (BeamIntensity < 0.0f) BeamIntensity = IniFloat("AdvancedVideo", "VolumetricLighting", 0.0f);
    if (!(BeamIntensity > 0.0f) || CurrentGame == GameUnknown) BeamIntensity = 0.0f;
    if (BeamIntensity > 50.0f) BeamIntensity = 50.0f;
    { char Colour[16]; IniText("AdvancedVideo", "FlashlightVolumetricFogColour", "", Colour, sizeof Colour); if (Colour[0]) { BeamColour = (DWORD)strtoul(Colour, NULL, 16) & 0xFFFFFF; BeamColourSet = 1; } }
    GlowIntensity = BeamIntensity;
    GlowRadius = IniFloat("AdvancedVideo", "VolumetricLightningRadius", 1.0f);
    if (!(GlowRadius >= 0.1f)) GlowRadius = 0.1f;
    if (GlowRadius > 10.0f) GlowRadius = 10.0f;
    BeamMultiplier = IniFloat("AdvancedVideo", "VolumetricLightningBeam", 1.0f);   /* 0.6.61h */
    if (!(BeamMultiplier >= 0.0f)) BeamMultiplier = 0.0f;
    if (BeamMultiplier > 4.0f) BeamMultiplier = 4.0f;
    GlowMultiplier = IniFloat("AdvancedVideo", "VolumetricLightningEmissive", 1.0f);
    if (!(GlowMultiplier >= 0.0f)) GlowMultiplier = 0.0f;
    if (GlowMultiplier > 4.0f) GlowMultiplier = 4.0f;
    if (GlowIntensity > 0.0f) {   /* 0.6.61a: live in the window; 0.6.61h: the intensity and the beam's and the glow's shares as well */
        RiotLiveRegister("Volumetric lightning", "Intensity (beam and glow)", "AdvancedVideo", "fVolumetricLightning", &BeamIntensity, 0.0f, 10.0f, 0.0f);
        RiotLiveRegister("Volumetric lightning", "Beam share (x intensity)", "AdvancedVideo", "fVolumetricLightningBeam", &BeamMultiplier, 0.0f, 4.0f, 1.0f);
        RiotLiveRegister("Volumetric lightning", "Emissive share (x intensity)", "AdvancedVideo", "fVolumetricLightningEmissive", &GlowMultiplier, 0.0f, 4.0f, 1.0f);
        RiotLiveRegister("Volumetric lightning", "Glow radius", "AdvancedVideo", "fVolumetricLightningRadius", &GlowRadius, 0.1f, 10.0f, 1.0f);
    }
    if (GlowIntensity > 0.0f) Log("[glow] [AdvancedVideo] VolumetricLightning=%g, VolumetricLightningRadius=%g: the scene's point lights (P and G of the game's shaders) glow in the air, unshadowed, added to the beam's half-size picture; needs the vertex-shader light path (RiotPixelLight)", (double)GlowIntensity, (double)GlowRadius);
    if (Mode < 1 && BeamIntensity <= 0.0f && GlowIntensity <= 0.0f && !RiotAmbientOcclusionOn()) return;
    if (Mode > 2) Mode = 2;
    if (BeamIntensity > 0.0f) Log("[beam] [AdvancedVideo] VolumetricLightning=%g, colour %s: the flashlight's beam is drawn at half size, filtered and added to the scene before the interface; needs iFlashlightDynamicShadow=1 (its depth map), and works with [Fog] iVolumetric 0 too", (double)BeamIntensity, BeamColourSet ? "from the .ini" : "the flashlight's own (from the game)");
    if (Mode < 1) { static const RiotDeviceHooks BeamHooks = { .Created = Created, .BeforeReset = BeforeReset, .BeforePresent = BeforePresent }; RiotDeviceWatch(&BeamHooks); if (RiotDepthRequire() && RiotBloomScenePass(Pass)) Log("[volumefog] the pass is in place (no fog)"); else Log("[volumefog] NOT in place (the depth texture or the bloom's call could not be had)"); return; }
    Visibility = IniFloat("Fog", "VolumetricVisibility", 40.0f);
    Falloff = IniFloat("Fog", "VolumetricFalloff", 0.05f);
    Base = IniFloat("Fog", "VolumetricBase", 1.5f);
    if (!(Visibility >= 0.5f)) { Log("[volumefog] fVolumetricVisibility %g is under 0.5; 0.5 is used", (double)Visibility); Visibility = 0.5f; }
    if (!(Falloff >= 0.05f)) { Log("[volumefog] fVolumetricFalloff %g is under 0.05; 0.05 is used", (double)Falloff); Falloff = 0.05f; }
    RiotLiveRegister("Volumetric fog", "Visibility (editor units; smaller = thicker)", "Fog", "fVolumetricVisibility", &Visibility, 0.5f, 64.0f, 40.0f);   /* 0.6.62i: live; the pass reads all three at every frame */
    RiotLiveRegister("Volumetric fog", "Falloff (height over which it thins; smaller = a layer on the floor)", "Fog", "fVolumetricFalloff", &Falloff, 0.05f, 16.0f, 0.05f);
    RiotLiveRegister("Volumetric fog", "Base (under the eye, editor units)", "Fog", "fVolumetricBase", &Base, -4.0f, 12.0f, 1.5f);
    char Text[16];
    IniText("Fog", "VolumetricColour", "", Text, sizeof Text);
    if (Text[0]) { WantedColour = (DWORD)strtoul(Text, NULL, 16) & 0xFFFFFF; ColourSet = 1; }
    static const RiotDeviceHooks Hooks = { .Created = Created, .BeforeReset = BeforeReset, .BeforePresent = BeforePresent };
    const int Watched = RiotDeviceWatch(&Hooks), Depth = RiotDepthRequire(), Placed = RiotBloomScenePass(Pass);
    Log("Depth fog ([Fog] iVolumetric %d%s): visibility %g, falloff %g, base %g (editor units), colour %s: %s", Mode, Mode == 2 ? ", only the fog is shown" : "", (double)Visibility, (double)Falloff, (double)Base,
        ColourSet ? Text : "the game's fog colour", Watched && Depth && Placed ? "ok" : "NOT in place (the device, the depth texture or the bloom's call could not be had)");
}
