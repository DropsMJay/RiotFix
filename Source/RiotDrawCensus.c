/*
 * RiotDrawCensus - how the game's draws are made, counted (0.6.55a)
 *
 * [Debug] iLogDraws = 1 groups every draw the game makes by its way of being drawn: the kind of call (DrawPrimitive, DrawIndexedPrimitive and the two UP
 * ones, which the game uses for 2D), the render target, alpha blending with its source and destination factors and blend operation, the depth test and depth
 * write, the alpha test, whether a vertex shader and a pixel shader are set and whether stage 0 has a texture. Every window of 600 frames the log gets the groups
 * with blending first (a particle, a halo or a glass pane is blended and does not write depth), busiest first, each with how many draws and primitives it had in
 * the window, in how many frames, and the first and the last position it had among the frame's draws, next to how many draws the frames have. That tells which draws are
 * the particles and where in the frame they come (before or after the 2D draws of the HUD). Switch between a scene with smoke, steam or fire and one without
 * between the windows.
 *
 * The device is a pure one (behaviour 0x54), so nothing can be asked of it: the states are the ones the game was seen setting (SetRenderState is watched),
 * and a state the game never set since the device was made is shown as -1 (the Direct3D default applies). Slots: SetRenderTarget 37, SetFVF 89, SetRenderState 57,
 * SetTexture 65, DrawPrimitive 81, DrawIndexedPrimitive 82, DrawPrimitiveUP 83, DrawIndexedPrimitiveUP 84, SetVertexShader 92, SetPixelShader 107.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotDrawCensus.h"
#include "RiotPixelLight.h"
#include "RiotDevice.h"
#include "RiotFlashlightShadow.h"
#include "RiotWaterReflection.h"
#include "RiotWaterPlanar.h"
#define COBJMACROS
#include <d3d9.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

enum {
    SlotSetRenderTarget = 37, SlotSetVertexDeclaration = 87, SlotSetTextureStageState = 67, SlotSetVertexShaderConstantF = 94, SlotSetFVF = 89, SlotSetStreamSource = 100, SlotSetRenderState = 57, SlotSetTexture = 65, SlotDrawPrimitive = 81, SlotDrawIndexedPrimitive = 82, SlotDrawPrimitiveUP = 83,
    SlotDrawIndexedPrimitiveUP = 84, SlotCreateVertexShader = 91, SlotSetVertexShader = 92, SlotSetPixelShader = 107,
    Window = 600, MostWindows = 6, MostGroups = 160, MostLines = 28, MostTargets = 8, StateCount = 256
};
typedef HRESULT (STDMETHODCALLTYPE *TargetFunctionType)(void *, DWORD, void *);
typedef HRESULT (STDMETHODCALLTYPE *StateFunctionType)(void *, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *TextureFunctionType)(void *, DWORD, void *);
typedef HRESULT (STDMETHODCALLTYPE *DeclarationFunctionType)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *StageFunctionType)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *ConstantsFunctionType)(void *, UINT, const float *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *FvfFunctionType)(void *, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *StreamFunctionType)(void *, UINT, void *, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *ShaderFunctionType)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *CreateVertexFunctionType)(void *, const DWORD *, void **);
typedef HRESULT (STDMETHODCALLTYPE *DrawFunctionType)(void *, DWORD, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIndexedFunctionType)(void *, DWORD, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawUPFunctionType)(void *, DWORD, UINT, const void *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIndexedUPFunctionType)(void *, DWORD, UINT, UINT, UINT, const void *, DWORD, const void *, UINT);

static DeclarationFunctionType OriginalDeclaration;
static StageFunctionType OriginalStage;
static ConstantsFunctionType OriginalConstants;
static FvfFunctionType OriginalFvf;
static StreamFunctionType OriginalStream;
static TargetFunctionType OriginalTarget;
static StateFunctionType OriginalState;
static TextureFunctionType OriginalTexture;
static ShaderFunctionType OriginalVertex, OriginalPixel;
static CreateVertexFunctionType OriginalCreateVertex;
static DrawFunctionType OriginalDraw;
static DrawIndexedFunctionType OriginalDrawIndexed;
static DrawUPFunctionType OriginalDrawUP;
static DrawIndexedUPFunctionType OriginalDrawIndexedUP;

static DWORD States[StateCount];
static void *VertexShader, *PixelShader, *Texture0, *Targets[MostTargets];
static UINT TargetWidth[MostTargets], TargetHeight[MostTargets], TargetFormat[MostTargets];
static DWORD CurrentFvf = 0xFFFFFFFFu, StreamStride;
static void *StreamBuffer0;               /* stream 0 (the positions) as the game set it, for the water dump */
static UINT StreamOffset0;
static void *Declaration;                 /* the last IDirect3DVertexDeclaration9 the game set (NULL: it set an FVF since) */
static DWORD Stages[2][32];                /* texture stage state of stages 0 and 1 as the game set them (-1 = never) */
static float Constants[64][4];             /* c0..c63 as the game last wrote them */
static unsigned SpriteDumps, DeclarationsDumped;
static void *DumpedDeclaration[8];
static unsigned TargetCount, CurrentTarget, FrameNumber, WindowFrames, Windows, DrawsInFrame, DrawsInWindow, FramesSeen;
static int Armed, Tint, Dump;

typedef struct { DWORD Key[14]; unsigned Draws, Primitives, Frames, FirstSeen, LastSeen, LastFrame, Position, Count; } Group;
static Group Groups[MostGroups];
static unsigned GroupCount, GroupsLost;
enum { KindDraw, KindIndexed, KindUP, KindIndexedUP };

static DWORD State(DWORD Index) { return States[Index & (StateCount - 1)]; }

static void Count(int Kind, DWORD Primitives, DWORD Type, DWORD Stride) {
    if (RiotFlashlightShadowBusy()) return;   /* RiotFix's own draws into the flashlight's shadow map */
    DrawsInFrame++;
    DrawsInWindow++;
    DWORD Key[14] = { (DWORD)Kind, Type, CurrentTarget, State(D3DRS_ALPHABLENDENABLE), State(D3DRS_SRCBLEND), State(D3DRS_DESTBLEND), State(D3DRS_BLENDOP),
        State(D3DRS_ZENABLE) | (State(D3DRS_ZWRITEENABLE) << 4) | (State(D3DRS_ZFUNC) << 8), State(D3DRS_ALPHATESTENABLE), VertexShader != NULL, PixelShader != NULL, Texture0 != NULL, CurrentFvf, Stride };
    Group *G = NULL;
    for (unsigned I = 0; I < GroupCount; I++) if (memcmp(Groups[I].Key, Key, sizeof Key) == 0) { G = &Groups[I]; break; }
    if (!G) {
        if (GroupCount >= MostGroups) { GroupsLost++; return; }
        G = &Groups[GroupCount++];
        memset(G, 0, sizeof *G);
        memcpy(G->Key, Key, sizeof Key);
        G->FirstSeen = DrawsInFrame;
    }
    G->Draws++;
    G->Primitives += Primitives;
    if (G->LastFrame != FrameNumber + 1) { G->LastFrame = FrameNumber + 1; G->Frames++; }
    if (DrawsInFrame < G->FirstSeen) G->FirstSeen = DrawsInFrame;
    if (DrawsInFrame > G->LastSeen) G->LastSeen = DrawsInFrame;
}

static void *CurrentSurface;   /* 0.6.62r: the surface the game last set as render target 0 (NULL until it does) */
static HRESULT STDMETHODCALLTYPE WatchedTarget(void *Self, DWORD Index, void *Surface) {
    if (Index == 0 && RiotFlashlightShadowBusy()) return OriginalTarget(Self, Index, Surface);   /* our own passes must not take slots of the table, nor be taken for the game's target */
    if (Index == 0) {
        CurrentSurface = Surface;
        unsigned I = 0;
        while (I < TargetCount && Targets[I] != Surface) I++;
        if (I == TargetCount && TargetCount < MostTargets) {
            D3DSURFACE_DESC Desc;
            Targets[TargetCount] = Surface;
            if (Surface && SUCCEEDED(IDirect3DSurface9_GetDesc((IDirect3DSurface9 *)Surface, &Desc))) { TargetWidth[TargetCount] = Desc.Width; TargetHeight[TargetCount] = Desc.Height; TargetFormat[TargetCount] = (UINT)Desc.Format; }
            TargetCount++;
        }
        CurrentTarget = I;
    }
    return OriginalTarget(Self, Index, Surface);
}
static HRESULT STDMETHODCALLTYPE WatchedDeclaration(void *Self, void *Decl) { if (!RiotFlashlightShadowBusy()) Declaration = Decl; return OriginalDeclaration(Self, Decl); }
static HRESULT STDMETHODCALLTYPE WatchedStage(void *Self, DWORD Stage, DWORD Type, DWORD Value) { if (Stage < 2 && Type < 32 && !RiotFlashlightShadowBusy()) Stages[Stage][Type] = Value; return OriginalStage(Self, Stage, Type, Value); }
static HRESULT STDMETHODCALLTYPE WatchedConstants(void *Self, UINT Start, const float *Data, UINT Count) {
    if (Data && Start < 64 && !RiotFlashlightShadowBusy()) memcpy(Constants[Start], Data, sizeof(float) * 4 * (Start + Count > 64 ? 64 - Start : Count));
    return OriginalConstants(Self, Start, Data, Count);
}
static HRESULT STDMETHODCALLTYPE WatchedFvf(void *Self, DWORD Fvf) { if (!RiotFlashlightShadowBusy()) { Declaration = NULL; CurrentFvf = Fvf; } return OriginalFvf(Self, Fvf); }
static HRESULT STDMETHODCALLTYPE WatchedStream(void *Self, UINT Stream, void *Buffer, UINT Offset, UINT Stride) { if (Stream == 0 && !RiotFlashlightShadowBusy()) { StreamStride = Stride; StreamBuffer0 = Buffer; StreamOffset0 = Offset; } return OriginalStream(Self, Stream, Buffer, Offset, Stride); }
static HRESULT STDMETHODCALLTYPE WatchedState(void *Self, DWORD Index, DWORD Value) { if (!RiotFlashlightShadowBusy()) States[Index & (StateCount - 1)] = Value; return OriginalState(Self, Index, Value); }
static HRESULT STDMETHODCALLTYPE WatchedTexture(void *Self, DWORD Stage, void *Texture) { if (Stage == 0 && !RiotFlashlightShadowBusy()) Texture0 = Texture; return OriginalTexture(Self, Stage, Texture); }
static HRESULT STDMETHODCALLTYPE WatchedVertex(void *Self, void *Shader) { if (!RiotFlashlightShadowBusy()) VertexShader = Shader; return OriginalVertex(Self, Shader); }
/* 0.6.62q: the planar water reflection needs to know which vertex shaders start with a plain transform */
static HRESULT STDMETHODCALLTYPE WatchedCreateVertex(void *Self, const DWORD *Code, void **Shader) {
    const HRESULT Result = OriginalCreateVertex(Self, Code, Shader);
    if (SUCCEEDED(Result) && Code && Shader && *Shader) RiotWaterPlanarNoteVertexShader(*Shader, (const unsigned long *)Code);
    return Result;
}
static HRESULT STDMETHODCALLTYPE WatchedPixel(void *Self, void *Shader) { if (!RiotFlashlightShadowBusy()) PixelShader = Shader; return OriginalPixel(Self, Shader); }
/* 0.6.60a (measurement): [Debug] iLogDraws = 4 turns the census off and puts a key ([Debug] iWaterDumpKey, default 121, F10) in its place: pressing it lists every indexed or plain draw of
 * the next frame, to find the water. For each draw: its place among the frame's draws, vertices and primitives, the blend and depth states, the shaders, the texture in stage 0 (format and size), the
 * vertex stride, where the draw's object origin is on the screen, and the extent of the positions of its stream 0 in the draw's own space (the first three floats of each vertex, which is an
 * assumption: the extent is printed as n/a when they are not sane numbers). A draw whose vertical extent is tiny against its horizontal one is marked FLAT, and a flat draw is what a water surface is.
 * It changes nothing. No texture name is needed: 7_0344 to 7_0349 are all water, 128x128 or 256x256, DXT1 or DXT5.
 *
 * 0.6.62k: [Debug] iLogDraws = 5 is the same dump and also tints the water candidates, so that a screenshot says whether they are the water. A candidate is an indexed draw of a stream
 * with a stride of 12 that is blended, does not write depth, is flat in its own space (vertical extent under 2% of the horizontal one), is at least 4096 units wide and whose object
 * origin is nearer than 100000 units (the sky planes of the log of 0.6.62j are 950000 away). It is drawn with the pixel stage replaced by a constant colour (the texture factor), the
 * game's own blend and alpha test kept: red where the draw blends over what is under it (source alpha x inverse source alpha), blue where it is added (x one), green for any other blend;
 * so the base layer shows red and the layers added over it blue, and magenta where both are. Then the pixel shader and the texture stages are put back as the game had them.
 * The dump of a FLAT draw also gets its plane in the camera's space, worked out from c0..c3 alone (the clip rows: the third and fourth are the depth, the first two over the lens
 * scales are x and y, and the scales are the lengths of the rows over the length of the depth row): the unit normal (x right, y up, z forward), the pitch it implies, and how far
 * the camera is from the plane. A horizontal plane has the same normal as the camera's own up, so the planes of the water and the floor must all give one normal. */
enum { MostWater = 900 };
typedef struct {
    unsigned Index, Target; int Kind; DWORD Type; UINT Primitives, Vertices;
    DWORD Blend, Source, Dest, Z, ZWrite, ZFunc, AlphaTest, TextureFormat, Stride, Fvf; void *Vs, *Ps;
    UINT TextureWidth, TextureHeight; int HaveTexture, HaveBounds; float Low[3], High[3], X, Y, W, Clip[16];
    void *Buffer, *TexturePointer; UINT BufferOffset, BufferCount; INT BufferFirst;   /* 0.6.70am: which mesh and which texture this draw is, the same in every frame */
} WaterDraw;
static WaterDraw WaterList[MostWater];
static unsigned WaterCount, WaterFrameDraws, WaterDumps;
static int WaterOnly, Dumping, WaterKey = 121, WaterKeyWas;

static void NameFormat(DWORD Format, char *Out, size_t Room) {
    if (Format == 0x31545844u) snprintf(Out, Room, "DXT1");
    else if (Format == 0x32545844u) snprintf(Out, Room, "DXT2");
    else if (Format == 0x33545844u) snprintf(Out, Room, "DXT3");
    else if (Format == 0x34545844u) snprintf(Out, Room, "DXT4");
    else if (Format == 0x35545844u) snprintf(Out, Room, "DXT5");
    else snprintf(Out, Room, "format %u", (unsigned)Format);
}
static UINT VertexCountOf(DWORD Type, UINT Primitives) {
    switch (Type) {
        case D3DPT_TRIANGLELIST: return Primitives * 3;
        case D3DPT_TRIANGLESTRIP: case D3DPT_TRIANGLEFAN: return Primitives + 2;
        case D3DPT_LINELIST: return Primitives * 2;
        case D3DPT_POINTLIST: return Primitives;
        default: return 0;
    }
}
/* First: the vertex to start at in stream 0 (already with the base vertex index), Count: how many to read. */
static void NoteWater(int Kind, DWORD Type, UINT Primitives, UINT Vertices, INT First, UINT Count) {
    if (RiotFlashlightShadowBusy() || WaterCount >= MostWater) return;
    WaterDraw *const D = &WaterList[WaterCount++];
    memset(D, 0, sizeof *D);
    D->Index = WaterFrameDraws++; D->Kind = Kind; D->Type = Type; D->Primitives = Primitives; D->Vertices = Vertices; D->Target = CurrentTarget;
    D->Blend = State(D3DRS_ALPHABLENDENABLE); D->Source = State(D3DRS_SRCBLEND); D->Dest = State(D3DRS_DESTBLEND);
    D->Z = State(D3DRS_ZENABLE); D->ZWrite = State(D3DRS_ZWRITEENABLE); D->ZFunc = State(D3DRS_ZFUNC); D->AlphaTest = State(D3DRS_ALPHATESTENABLE);
    D->Vs = VertexShader; D->Ps = PixelShader; D->Stride = StreamStride; D->Fvf = CurrentFvf;
    D->Buffer = StreamBuffer0; D->BufferOffset = StreamOffset0; D->BufferFirst = First; D->BufferCount = Count; D->TexturePointer = Texture0;
    D->X = Constants[0][3]; D->Y = Constants[1][3]; D->W = Constants[3][3];
    memcpy(D->Clip, Constants, sizeof D->Clip);   /* c0..c3 */
    if (Texture0 && IDirect3DBaseTexture9_GetType((IDirect3DBaseTexture9 *)Texture0) == D3DRTYPE_TEXTURE) {
        D3DSURFACE_DESC Desc;
        if (SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)Texture0, 0, &Desc))) { D->HaveTexture = 1; D->TextureFormat = (DWORD)Desc.Format; D->TextureWidth = Desc.Width; D->TextureHeight = Desc.Height; }
    }
    if (StreamBuffer0 && StreamStride >= 12 && Count > 0 && Count <= 200000 && First >= 0) {
        void *Data = NULL;
        if (SUCCEEDED(IDirect3DVertexBuffer9_Lock((IDirect3DVertexBuffer9 *)StreamBuffer0, StreamOffset0 + (UINT)First * StreamStride, Count * StreamStride, &Data, D3DLOCK_READONLY)) && Data) {
            int Sane = 1;
            for (int A = 0; A < 3; A++) { D->Low[A] = 1e30f; D->High[A] = -1e30f; }
            for (UINT V = 0; V < Count && Sane; V++) {
                const float *const P = (const float *)((const BYTE *)Data + (size_t)V * StreamStride);
                for (int A = 0; A < 3; A++) {
                    if (!(fabsf(P[A]) < 1e9f)) { Sane = 0; break; }   /* also false for NaN */
                    if (P[A] < D->Low[A]) D->Low[A] = P[A];
                    if (P[A] > D->High[A]) D->High[A] = P[A];
                }
            }
            D->HaveBounds = Sane;
            IDirect3DVertexBuffer9_Unlock((IDirect3DVertexBuffer9 *)StreamBuffer0);
        }
    }
}
/* The plane y = Low[1] of a FLAT draw in the camera's space (x right, y up, z forward), from the clip rows c0..c3 of the draw. Returns 0 when the rows do not make sense. */
static int PlaneOf(const WaterDraw *D, double Normal[3], double *Distance) {
    const float *const R0 = D->Clip, *const R1 = D->Clip + 4, *const R3 = D->Clip + 12;
    const double L0 = sqrt((double)R0[0] * R0[0] + (double)R0[1] * R0[1] + (double)R0[2] * R0[2]);
    const double L1 = sqrt((double)R1[0] * R1[0] + (double)R1[1] * R1[1] + (double)R1[2] * R1[2]);
    const double L3 = sqrt((double)R3[0] * R3[0] + (double)R3[1] * R3[1] + (double)R3[2] * R3[2]);
    if (!(L3 > 1e-6) || !(L0 > 1e-6) || !(L1 > 1e-6)) return 0;
    const double Sx = L0 / L3, Sy = L1 / L3;
    double V[3] = { (double)R0[1] / Sx, (double)R1[1] / Sy, (double)R3[1] };   /* the object's y axis (scaled) in the camera's space */
    const double Length = sqrt(V[0] * V[0] + V[1] * V[1] + V[2] * V[2]);
    if (!(Length > 1e-9)) return 0;
    for (int K = 0; K < 3; K++) V[K] /= Length;
    const double Y0 = (double)D->Low[1], Xm = ((double)D->Low[0] + D->High[0]) * 0.5, Zm = ((double)D->Low[2] + D->High[2]) * 0.5;   /* a point of the plane: the middle of the draw */
    const double Px = ((double)R0[0] * Xm + (double)R0[1] * Y0 + (double)R0[2] * Zm + R0[3]) / Sx;
    const double Py = ((double)R1[0] * Xm + (double)R1[1] * Y0 + (double)R1[2] * Zm + R1[3]) / Sy;
    const double Pz = (double)R3[0] * Xm + (double)R3[1] * Y0 + (double)R3[2] * Zm + R3[3];
    double Along = V[0] * Px + V[1] * Py + V[2] * Pz;   /* the plane is n . p = Along; the camera is at the origin */
    if (V[1] < 0.0) { for (int K = 0; K < 3; K++) V[K] = -V[K]; Along = -Along; }   /* the normal that points up */
    for (int K = 0; K < 3; K++) Normal[K] = V[K];
    *Distance = -Along;   /* how far the camera is above the plane, along the normal (negative: below it) */
    return 1;
}

static void PrintWater(unsigned Frame) {
    unsigned Flat = 0;
    Log("[water] dump %u of frame %u: %u draws (Draw and DrawIndexed only; the 2D ones the game makes itself are left out). Per draw: its place in the frame, the kind of call, the vertices and primitives, the render target (the order the game set them in), blend on/src/dst, depth test | write << 4 | function << 8, alpha test, vertex shader and pixel shader, the texture of stage 0, the vertex stride, the draw's object origin on the screen (fraction from the left and the top) and its depth, then the extent of the stream 0 positions in the object's own space (x, y, z). FLAT: the vertical extent is under 2%% of the horizontal one.",
        WaterDumps, Frame, WaterCount);
    for (unsigned I = 0; I < WaterCount; I++) {
        const WaterDraw *const D = &WaterList[I];
        char Texture[48] = "none", Where[64] = "behind the camera", Extent[120] = "extent n/a", Plane[160] = "";
        const char *Tag = "";
        if (D->HaveTexture) { char Name[16]; NameFormat(D->TextureFormat, Name, sizeof Name); snprintf(Texture, sizeof Texture, "%s %ux%u", Name, (unsigned)D->TextureWidth, (unsigned)D->TextureHeight); }
        if (D->W > 0.0001f) snprintf(Where, sizeof Where, "(%.3f, %.3f), %.2f deep", ((double)D->X / D->W + 1.0) / 2.0, (1.0 - (double)D->Y / D->W) / 2.0, (double)D->W);
        if (D->HaveBounds) {
            const double Ex = (double)(D->High[0] - D->Low[0]), Ey = (double)(D->High[1] - D->Low[1]), Ez = (double)(D->High[2] - D->Low[2]);
            const double Wide = Ex > Ez ? Ex : Ez;
            snprintf(Extent, sizeof Extent, "extent %.2f x %.2f x %.2f, y from %.2f to %.2f", Ex, Ey, Ez, (double)D->Low[1], (double)D->High[1]);
            if (Wide > 1.0 && Ey < Wide * 0.02) {
                Tag = " FLAT"; Flat++;
                double Normal[3], Distance;
                if (PlaneOf(D, Normal, &Distance)) {
                    snprintf(Plane, sizeof Plane, " | plane normal (%.3f %.3f %.3f), pitch %.1f deg, camera %.1f units above it", Normal[0], Normal[1], Normal[2], asin(-Normal[2] > 1.0 ? 1.0 : -Normal[2] < -1.0 ? -1.0 : -Normal[2]) * 57.29578, Distance);
                } else snprintf(Plane, sizeof Plane, " | plane n/a");
            }
        }
        Log("[water]   draw %u: %s %u vertices %u primitives | target %u | blend %d src %d dst %d | z %d write %d func %d | atest %d | vs %p ps %p | tex %s | stride %u | origin %s | %s%s%s | mesh %p+%u first %d count %u | texture %p",
            D->Index, D->Kind ? "indexed" : "plain", (unsigned)D->Vertices, (unsigned)D->Primitives, D->Target, (int)D->Blend, (int)D->Source, (int)D->Dest,
            (int)(D->Z & 15), (int)(D->ZWrite & 15), (int)(D->ZFunc & 15), (int)D->AlphaTest, D->Vs, D->Ps, Texture, (unsigned)D->Stride, Where, Extent, Tag, Plane,
            D->Buffer, (unsigned)D->BufferOffset, (int)D->BufferFirst, (unsigned)D->BufferCount, D->TexturePointer);
    }
    Log("[water] %u of the %u draws are FLAT", Flat, WaterCount);
    WaterCount = 0;
}

/* iLogDraws = 5: the water candidates (see the top of this part). Their bounds are read once for each place in a vertex buffer and kept, so the lock does not happen at every draw. */
typedef struct { void *Buffer; UINT Offset; INT First; UINT Count; int Verdict; float Low[3], High[3]; } CandidateEntry;   /* Verdict: 1 flat and wide, 2 not */
static CandidateEntry CandidateCache[512];
static int WaterTint, Reflecting, Measuring, Planar;
static float LastLow[3], LastHigh[3];   /* the bounds of the draw FlatAndWide said yes to */
/* 0.6.64b: a water surface lies at y = 0 of its own object (the dumps of 0.6.64a: the water of one room, 0.00; the layers on the floor of another room, 200000 and 181566, which are not water). [Water] fReflectionMaxObjectY is the farthest from 0 the draw's y may be; 0 = no limit. */
static float MaxObjectY = 1000.0f;
static float MinSide = 8192.0f;
static unsigned NotAtZero, TooSmall;   /* TooSmall: left out because the short side is under fReflectionMinSide (0.6.64e) */
static unsigned TintedWater[3];
/* 0.6.70w: water by material. [Water] sReflectionTextures lists the textures that ARE water (ids as in SurrealEd, package_resource, e.g. 61_00c3): when it has entries, a flat blended draw whose stage-0 texture is known and not listed gets no reflection, and a listed one gets it whatever its size or height.
   A texture whose id is not known (the texture reader is only watched with iPerPixelLightning=1) is judged by the size and height rules as before. */
enum { MostIds = 64 };
static unsigned long OnlyIds[MostIds];
static unsigned OnlyCount, NotListedById, ListedById, ListedSeen;
static unsigned ParseIdList(const char *Text, unsigned long *Out) {
    unsigned Count = 0;
    for (const char *P = Text; *P && Count < MostIds; ) {
        if (*P >= '0' && *P <= '9') {
            unsigned long Package = 0, Resource = 0; int Ok = 0;
            while (*P >= '0' && *P <= '9') Package = Package * 10 + (unsigned long)(*P++ - '0');
            if (*P == '_') {
                P++;
                while ((*P >= '0' && *P <= '9') || (*P >= 'a' && *P <= 'f') || (*P >= 'A' && *P <= 'F')) { Resource = Resource * 16 + (unsigned long)(*P <= '9' ? *P - '0' : (*P | 32) - 'a' + 10); P++; Ok = 1; }
            }
            if (Ok && Package < 0x10000 && Resource < 0x10000) Out[Count++] = (Package << 16) | Resource;
        } else P++;
    }
    return Count;
}
static int IdIn(const unsigned long *List, unsigned Count, unsigned long Id) { for (unsigned I = 0; I < Count; I++) if (List[I] == Id) return 1; return 0; }
static int FlatAndWide(INT First, UINT Count) {
    if (!StreamBuffer0 || StreamStride != 12 || Count < 4 || Count > 20000 || First < 0) return 0;
    CandidateEntry *const E = &CandidateCache[(((unsigned)((size_t)StreamBuffer0 >> 4) * 31u) + (unsigned)First * 7u + Count) & 511];
    if (E->Verdict && E->Buffer == StreamBuffer0 && E->Offset == StreamOffset0 && E->First == First && E->Count == Count) { memcpy(LastLow, E->Low, sizeof LastLow); memcpy(LastHigh, E->High, sizeof LastHigh); return E->Verdict == 1; }
    int Verdict = 2;
    float KeepLow[3] = { 0, 0, 0 }, KeepHigh[3] = { 0, 0, 0 };
    void *Data = NULL;
    if (SUCCEEDED(IDirect3DVertexBuffer9_Lock((IDirect3DVertexBuffer9 *)StreamBuffer0, StreamOffset0 + (UINT)First * StreamStride, Count * StreamStride, &Data, D3DLOCK_READONLY)) && Data) {
        float Low[3] = { 1e30f, 1e30f, 1e30f }, High[3] = { -1e30f, -1e30f, -1e30f };
        int Sane = 1;
        for (UINT V = 0; V < Count && Sane; V++) {
            const float *const P = (const float *)((const BYTE *)Data + (size_t)V * StreamStride);
            for (int A = 0; A < 3; A++) {
                if (!(fabsf(P[A]) < 1e9f)) { Sane = 0; break; }
                if (P[A] < Low[A]) Low[A] = P[A];
                if (P[A] > High[A]) High[A] = P[A];
            }
        }
        IDirect3DVertexBuffer9_Unlock((IDirect3DVertexBuffer9 *)StreamBuffer0);
        if (Sane) {
            const float Ex = High[0] - Low[0], Ey = High[1] - Low[1], Ez = High[2] - Low[2], Wide = Ex > Ez ? Ex : Ez;
            if (Wide >= 2.0f * RiotUnitsPerEditor() && Ey < Wide * 0.02f) { Verdict = 1; memcpy(KeepLow, Low, sizeof KeepLow); memcpy(KeepHigh, High, sizeof KeepHigh); }
        }
    }
    E->Buffer = StreamBuffer0; E->Offset = StreamOffset0; E->First = First; E->Count = Count; E->Verdict = Verdict;
    memcpy(E->Low, KeepLow, sizeof E->Low); memcpy(E->High, KeepHigh, sizeof E->High);
    memcpy(LastLow, KeepLow, sizeof LastLow); memcpy(LastHigh, KeepHigh, sizeof LastHigh);
    return Verdict == 1;
}
/* The stage states the tint changes, with what the stage has when the game never set them. */
static void PutStagesBack(void *Self) {
    static const struct { DWORD Stage, Type, Default; } List[] = {
        { 0, D3DTSS_COLOROP, D3DTOP_MODULATE }, { 0, D3DTSS_COLORARG1, D3DTA_TEXTURE }, { 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1 }, { 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE },
        { 1, D3DTSS_COLOROP, D3DTOP_DISABLE }, { 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE } };
    for (unsigned I = 0; I < sizeof List / sizeof List[0]; I++) {
        const DWORD Value = Stages[List[I].Stage][List[I].Type];
        OriginalStage(Self, List[I].Stage, List[I].Type, Value == 0xFFFFFFFFu ? List[I].Default : Value);
    }
}
static HRESULT TintedWaterDraw(void *Self, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Primitives) {
    const DWORD Dest = State(D3DRS_DESTBLEND);
    const DWORD Colour = Dest == D3DBLEND_INVSRCALPHA ? 0xFFFF0000u : Dest == D3DBLEND_ONE ? 0xFF0000FFu : 0xFF00FF00u;
    TintedWater[Dest == D3DBLEND_INVSRCALPHA ? 0 : Dest == D3DBLEND_ONE ? 1 : 2]++;
    OriginalState(Self, D3DRS_TEXTUREFACTOR, Colour);
    OriginalPixel(Self, NULL);
    OriginalStage(Self, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    OriginalStage(Self, 0, D3DTSS_COLORARG1, D3DTA_TFACTOR);
    OriginalStage(Self, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    OriginalStage(Self, 0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
    OriginalStage(Self, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    OriginalStage(Self, 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    const HRESULT Result = OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Primitives);
    OriginalPixel(Self, PixelShader);
    PutStagesBack(Self);
    OriginalState(Self, D3DRS_TEXTUREFACTOR, State(D3DRS_TEXTUREFACTOR));
    return Result;
}

static HRESULT STDMETHODCALLTYPE WatchedDraw(void *Self, DWORD Type, UINT Start, UINT Primitives) {
    if (Armed) Count(KindDraw, Primitives, Type, StreamStride);
    if (Dumping) { const UINT N = VertexCountOf(Type, Primitives); NoteWater(0, Type, Primitives, N, (INT)Start, N); }
    return OriginalDraw(Self, Type, Start, Primitives);
}
/* 0.6.66g (measurement): what the reflection is given. Each kind of draw that passes the water rule (texture format and size, the draw's extent in its own space, the alpha test, the blend's source,
 * its y) is written once, when it is first seen, and counted; the counts are written again every 3000 frames. A street decal that looks like a mirror, or a floor that is not water, shows up here with
 * its texture and size, which is what a rule against it needs (no F10 needed). */
enum { MostReflectedKinds = 48 };
static struct { unsigned long Id; DWORD Format; UINT Width, Height; int Ex, Ez; int AlphaTest, Source; float Y; unsigned Draws, Vertices, Primitives, FirstFrame; } ReflectedKinds[MostReflectedKinds];
static unsigned ReflectedKindCount, ReflectedOver;
static void NoteReflected(UINT Vertices, UINT Primitives) {
    DWORD Format = 0; UINT W = 0, H = 0;
    if (Texture0 && IDirect3DBaseTexture9_GetType((IDirect3DBaseTexture9 *)Texture0) == D3DRTYPE_TEXTURE) {
        D3DSURFACE_DESC Desc;
        if (SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)Texture0, 0, &Desc))) { Format = (DWORD)Desc.Format; W = Desc.Width; H = Desc.Height; }
    }
    const unsigned long Id = RiotTextureIdOf(Texture0);
    const int Ex = (int)((LastHigh[0] - LastLow[0]) * 10.0f), Ez = (int)((LastHigh[2] - LastLow[2]) * 10.0f), At = State(D3DRS_ALPHATESTENABLE), Src = State(D3DRS_SRCBLEND);
    for (unsigned K = 0; K < ReflectedKindCount; K++) {
        if (ReflectedKinds[K].Id == Id && ReflectedKinds[K].Format == Format && ReflectedKinds[K].Width == W && ReflectedKinds[K].Height == H && ReflectedKinds[K].Ex == Ex && ReflectedKinds[K].Ez == Ez &&
            ReflectedKinds[K].AlphaTest == At && ReflectedKinds[K].Source == Src) { ReflectedKinds[K].Draws++; return; }
    }
    if (ReflectedKindCount >= MostReflectedKinds) { ReflectedOver++; return; }
    ReflectedKinds[ReflectedKindCount].Id = Id; ReflectedKinds[ReflectedKindCount].Format = Format; ReflectedKinds[ReflectedKindCount].Width = W; ReflectedKinds[ReflectedKindCount].Height = H;
    ReflectedKinds[ReflectedKindCount].Ex = Ex; ReflectedKinds[ReflectedKindCount].Ez = Ez; ReflectedKinds[ReflectedKindCount].AlphaTest = At; ReflectedKinds[ReflectedKindCount].Source = Src;
    ReflectedKinds[ReflectedKindCount].Y = LastLow[1]; ReflectedKinds[ReflectedKindCount].Draws = 1; ReflectedKinds[ReflectedKindCount].Vertices = Vertices;
    ReflectedKinds[ReflectedKindCount].Primitives = Primitives; ReflectedKinds[ReflectedKindCount].FirstFrame = FrameNumber;
    char Name[24]; NameFormat(Format, Name, sizeof Name);
    Log("[water] a kind of draw given a reflection (frame %u): texture %u_%04lX %s %ux%u, extent %.1f x %.1f units in its object, y %.2f, %u vertices, %u primitives, alpha test %d, blend source %d",
        FrameNumber, (unsigned)(Id >> 16), Id & 0xFFFFul, Name, W, H, (double)Ex / 10.0, (double)Ez / 10.0, (double)LastLow[1], Vertices, Primitives, At, Src);
    ReflectedKindCount++;
}
static HRESULT STDMETHODCALLTYPE WatchedDrawIndexedInner(void *Self, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Primitives);
static HRESULT STDMETHODCALLTYPE WatchedDrawIndexed(void *Self, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Primitives) {
    const HRESULT Result = WatchedDrawIndexedInner(Self, Type, Base, Min, Vertices, Start, Primitives);
    /* 0.6.62t: the planar water reflection draws every opaque draw again, mirrored, at once (the game's buffers are dynamic, see RiotWaterPlanar.h) */
    if (Planar && RiotWaterPlanarRecording() && !RiotFlashlightShadowBusy() && State(D3DRS_ALPHABLENDENABLE) != 1 && State(D3DRS_ZWRITEENABLE) != 0)
        RiotWaterPlanarMirror(Self, Type, Base, Min, Vertices, Start, Primitives, VertexShader, (const float (*)[4])Constants, State(D3DRS_CULLMODE), CurrentSurface);
    return Result;
}
static HRESULT STDMETHODCALLTYPE WatchedDrawIndexedInner(void *Self, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Primitives) {
    if (Armed && !RiotFlashlightShadowBusy()) Count(KindIndexed, Primitives, Type, StreamStride);
    if (Dumping) NoteWater(1, Type, Primitives, Vertices, Base + (INT)Min, Vertices);
    if (WaterTint && State(D3DRS_ALPHABLENDENABLE) == 1 && State(D3DRS_ZWRITEENABLE) == 0 && Constants[3][3] > 0.0f && Constants[3][3] < 100000.0f &&
        !RiotFlashlightShadowBusy() && FlatAndWide(Base + (INT)Min, Vertices))
        return TintedWaterDraw(Self, Type, Base, Min, Vertices, Start, Primitives);
    if (!Reflecting || RiotFlashlightShadowBusy() || State(D3DRS_ALPHABLENDENABLE) != 1 || State(D3DRS_ZWRITEENABLE) != 0 || State(D3DRS_DESTBLEND) != D3DBLEND_INVSRCALPHA ||
        !(Constants[3][3] > 0.0f && Constants[3][3] < 100000.0f) || !FlatAndWide(Base + (INT)Min, Vertices))
        return OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Primitives);
    /* 0.6.64e: the blood decal of the dump of frame 777 (DXT5 256x256, y 0.00 to 4.10 in its object, the alpha test on) is flat, blended and in the floor's plane like the water, and so is the water's first layer (DXT5 64x64, y 0.00, the alpha test ON too: the
     * rule of 0.6.64d, "alpha test on = decal", was wrong and took the reflection off the water). What the dumps show: every first layer of water measured is at least 16384 units on both sides (16384, 16384, 32768 in two rooms), the decal's short
     * side is 1587, 936 and 1404. So the short side of the draw has to be at least [Water] fReflectionMinSide (default 8192, 4 metres). */
    const unsigned long TextureId = RiotTextureIdOf(Texture0);
    const int Listed = TextureId && OnlyCount && IdIn(OnlyIds, OnlyCount, TextureId);
    if (TextureId && OnlyCount && !Listed) { NotListedById++; return OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Primitives); }
    if (Listed) ListedSeen++;
    else {   /* no list says what this is: the size, texture shape and height rules decide */
        if (MinSide > 0.0f) {
            const float Ex = LastHigh[0] - LastLow[0], Ez = LastHigh[2] - LastLow[2];
            if ((Ex < Ez ? Ex : Ez) < MinSide) { TooSmall++; return OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Primitives); }
        }
        if (MaxObjectY > 0.0f && fabsf(LastLow[1]) > MaxObjectY) {   /* flat, wide and blended over, but not at y = 0 of its object: a layer on a floor, not water */
            NotAtZero++;
            return OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Primitives);
        }
    }
    NoteReflected(Vertices, Primitives);
    const HRESULT Result = OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Primitives);
    /* 0.6.62l: a water surface (flat and wide, blended over, no depth write; the game's first layer of it): the reflection is added on top of it */
    WaterDraw Water;
    memset(&Water, 0, sizeof Water);
    memcpy(Water.Clip, Constants, sizeof Water.Clip);
    memcpy(Water.Low, LastLow, sizeof Water.Low); memcpy(Water.High, LastHigh, sizeof Water.High);
    double Normal[3], Distance;
    if (PlaneOf(&Water, Normal, &Distance)) {
        RiotReflectionDraw Draw;
        memcpy(Draw.Clip, Water.Clip, sizeof Draw.Clip);
        for (int K = 0; K < 3; K++) Draw.Normal[K] = (float)Normal[K];
        Draw.Height = (float)Distance;
        Draw.Type = Type; Draw.Base = Base; Draw.Min = Min; Draw.Vertices = Vertices; Draw.Start = Start; Draw.Primitives = Primitives;
        RiotWaterReflectionDraw(Self, &Draw);
    }
    return Result;
}
/* iLogDraws = 2 (0.6.55c): the particle candidates of the log of 0.6.55b are tinted, so that a screenshot says whether they are the particles. They are sprites the game
   transforms itself (FVF 0x1C4: x, y, z, rhw, diffuse, specular, u, v; a fan of 2 triangles) drawn into the scene target (1920 x 1080 format 21) with the depth test on and
   the depth write off: added (SRCALPHA x ONE) in red, and blended (SRCALPHA x INVSRCALPHA) in green. Only the diffuse colour of the 4 vertices is changed. */
static unsigned TintedAdded, TintedBlended;
/* iLogDraws = 3 (0.6.56b): what the sprites are made of, written for the first few of them: the vertex declaration (or FVF), the four vertices, the shaders, the
   texture stages and the states the draw goes through, and the constants the vertex shader reads. It is what a soft particle redraw has to copy. */
static void DumpSprite(const BYTE *Data, DWORD Dest) {
    static const char *const Operations[] = { "?", "DISABLE", "SELECTARG1", "SELECTARG2", "MODULATE", "MODULATE2X", "MODULATE4X", "ADD", "ADDSIGNED", "ADDSIGNED2X", "SUBTRACT", "ADDSMOOTH", "BLENDDIFFUSEALPHA", "BLENDTEXTUREALPHA", "BLENDFACTORALPHA" };
    if (SpriteDumps >= 10) return;
    SpriteDumps++;
    Log("[sprite] draw %u (frame %u, %s): vertex shader %p, pixel shader %p, texture 0 %p, %s; stride %u", SpriteDumps, FrameNumber, Dest == D3DBLEND_ONE ? "added" : "blended", VertexShader, PixelShader, Texture0,
        Declaration ? "a vertex declaration" : "an FVF", (unsigned)StreamStride);
    if (!Declaration) Log("[sprite]   FVF 0x%X", (unsigned)CurrentFvf);
    else {
        unsigned Known = 0;
        for (unsigned I = 0; I < DeclarationsDumped && I < 8; I++) if (DumpedDeclaration[I] == Declaration) Known = 1;
        if (!Known && DeclarationsDumped < 8) {
            DumpedDeclaration[DeclarationsDumped++] = Declaration;
            D3DVERTEXELEMENT9 Elements[32];
            UINT Number = 32;
            if (SUCCEEDED(IDirect3DVertexDeclaration9_GetDeclaration((IDirect3DVertexDeclaration9 *)Declaration, Elements, &Number)))
                for (UINT I = 0; I + 1 < Number && Elements[I].Stream != 0xFF; I++)
                    Log("[sprite]   declaration %p element %u: stream %u offset %u type %u method %u usage %u index %u", Declaration, I, Elements[I].Stream, Elements[I].Offset, Elements[I].Type, Elements[I].Method, Elements[I].Usage, Elements[I].UsageIndex);
        }
    }
    for (int V = 0; V < 4; V++) {
        const float *F = (const float *)(Data + V * 32);
        const DWORD *D = (const DWORD *)(Data + V * 32);
        Log("[sprite]   vertex %d: (%g, %g, %g, %g) colour %08X, %08X, uv (%g, %g)", V, (double)F[0], (double)F[1], (double)F[2], (double)F[3], (unsigned)D[4], (unsigned)D[5], (double)F[6], (double)F[7]);
    }
    for (int Stage = 0; Stage < 2; Stage++)
        Log("[sprite]   stage %d: colour op %s args %d, %d; alpha op %s args %d, %d; texcoord index %d, transform flags %d", Stage,
            (int)Stages[Stage][1] >= 0 && Stages[Stage][1] < 15 ? Operations[Stages[Stage][1]] : "-1", (int)Stages[Stage][2], (int)Stages[Stage][3],
            (int)Stages[Stage][4] >= 0 && Stages[Stage][4] < 15 ? Operations[Stages[Stage][4]] : "-1", (int)Stages[Stage][5], (int)Stages[Stage][6], (int)Stages[Stage][11], (int)Stages[Stage][24]);
    Log("[sprite]   states: fog %d colour %08X, alpha test %d ref %d func %d, texture factor %08X, cull %d, blend %d src %d dest %d op %d, z %d write %d func %d",
        (int)State(D3DRS_FOGENABLE), (unsigned)State(D3DRS_FOGCOLOR), (int)State(D3DRS_ALPHATESTENABLE), (int)State(D3DRS_ALPHAREF), (int)State(D3DRS_ALPHAFUNC), (unsigned)State(D3DRS_TEXTUREFACTOR), (int)State(D3DRS_CULLMODE),
        (int)State(D3DRS_ALPHABLENDENABLE), (int)State(D3DRS_SRCBLEND), (int)State(D3DRS_DESTBLEND), (int)State(D3DRS_BLENDOP), (int)State(D3DRS_ZENABLE), (int)State(D3DRS_ZWRITEENABLE), (int)State(D3DRS_ZFUNC));
    for (int C = 0; C < 4; C++) Log("[sprite]   c%d = (%g, %g, %g, %g)", C, (double)Constants[C][0], (double)Constants[C][1], (double)Constants[C][2], (double)Constants[C][3]);
    Log("[sprite]   c50 = (%g, %g, %g, %g)", (double)Constants[50][0], (double)Constants[50][1], (double)Constants[50][2], (double)Constants[50][3]);
}

static HRESULT STDMETHODCALLTYPE WatchedDrawUP(void *Self, DWORD Type, UINT Primitives, const void *Data, UINT Stride) {
    if (Armed) Count(KindUP, Primitives, Type, Stride);
    if (Dump && Armed && Data && Type == D3DPT_TRIANGLEFAN && Primitives == 2 && Stride == 32 && CurrentTarget < MostTargets && TargetFormat[CurrentTarget] == D3DFMT_A8R8G8B8 &&
        TargetWidth[CurrentTarget] >= 1000 && State(D3DRS_ALPHABLENDENABLE) == 1 && State(D3DRS_SRCBLEND) == D3DBLEND_SRCALPHA && State(D3DRS_ZENABLE) == 1 && State(D3DRS_ZWRITEENABLE) == 0 &&
        !RiotFlashlightShadowBusy() && (State(D3DRS_DESTBLEND) == D3DBLEND_ONE || State(D3DRS_DESTBLEND) == D3DBLEND_INVSRCALPHA))
        DumpSprite((const BYTE *)Data, State(D3DRS_DESTBLEND));
    if (Tint && Data && Type == D3DPT_TRIANGLEFAN && Primitives == 2 && Stride == 32 && CurrentFvf == 0x1C4 && CurrentTarget < MostTargets && TargetFormat[CurrentTarget] == D3DFMT_A8R8G8B8 &&
        TargetWidth[CurrentTarget] >= 1000 && State(D3DRS_ALPHABLENDENABLE) == 1 && State(D3DRS_SRCBLEND) == D3DBLEND_SRCALPHA && State(D3DRS_ZENABLE) == 1 && State(D3DRS_ZWRITEENABLE) == 0 &&
        !RiotFlashlightShadowBusy()) {
        const DWORD Dest = State(D3DRS_DESTBLEND);
        if (Dest == D3DBLEND_ONE || Dest == D3DBLEND_INVSRCALPHA) {
            BYTE Copy[4 * 32];
            memcpy(Copy, Data, sizeof Copy);
            for (int V = 0; V < 4; V++) *(DWORD *)(Copy + V * 32 + 16) = Dest == D3DBLEND_ONE ? 0xFFFF0000u : 0xFF00FF00u;
            if (Dest == D3DBLEND_ONE) TintedAdded++; else TintedBlended++;
            return OriginalDrawUP(Self, Type, Primitives, Copy, Stride);
        }
    }
    return OriginalDrawUP(Self, Type, Primitives, Data, Stride);
}
static HRESULT STDMETHODCALLTYPE WatchedDrawIndexedUP(void *Self, DWORD Type, UINT Min, UINT Vertices, UINT Primitives, const void *Indices, DWORD Format, const void *Data, UINT Stride) {
    if (Armed) Count(KindIndexedUP, Primitives, Type, Stride);
    return OriginalDrawIndexedUP(Self, Type, Min, Vertices, Primitives, Indices, Format, Data, Stride);
}

static int Hook(DWORD *Vtable, int Slot, void *Ours, void *Original) {
    *(DWORD *)Original = Vtable[Slot];
    const DWORD New = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &New, 4);
}

static void Report(void) {
    static const char *const Kinds[] = { "Draw", "DrawIndexed", "DrawUP", "DrawIndexedUP" };
    Log("[draws] window %u (%u frames, %u draws, %.1f per frame): %u group(s)%s. Per group: kind, primitive type, target (the order the game set them in, with its size and Direct3D format), vertex format and stride, blend on/src/dest/op, depth test | write << 4 | func << 8, alpha test, vertex shader, pixel shader, texture 0 (-1 = never set)",
        Windows + 1, WindowFrames, DrawsInWindow, WindowFrames ? (double)DrawsInWindow / WindowFrames : 0.0, GroupCount, GroupsLost ? " (more than fit; the rest is not counted)" : "");
    if (Tint) Log("[draws] tinted so far: %u added sprites (red), %u blended sprites (green)", TintedAdded, TintedBlended);
    unsigned Lines = 0;
    for (int Blended = 1; Blended >= 0; Blended--) {
        Log("[draws]   %s", Blended ? "blended groups (alpha blending on):" : "other groups:");
        for (;;) {
            Group *Best = NULL;
            for (unsigned I = 0; I < GroupCount; I++) {
                Group *G = &Groups[I];
                if (G->Count || ((G->Key[3] == 1) != (Blended == 1))) continue;
                if (!Best || G->Draws > Best->Draws) Best = G;
            }
            if (!Best || Lines >= MostLines * 2) break;
            Best->Count = 1;
            Lines++;
            const DWORD *K = Best->Key;
            Log("[draws]     %-13s type %u target %u (%ux%u format %u) | fvf 0x%X stride %u | blend %d src %d dst %d op %d | z %d write %d func %d | atest %d | vs %u ps %u tex %u | %u draws, %u primitives, in %u frames, positions %u..%u",
                Kinds[K[0] & 3], (unsigned)K[1], (unsigned)K[2], K[2] < MostTargets ? TargetWidth[K[2]] : 0, K[2] < MostTargets ? TargetHeight[K[2]] : 0, K[2] < MostTargets ? TargetFormat[K[2]] : 0,
                (unsigned)K[12], (unsigned)K[13], (int)K[3], (int)K[4], (int)K[5], (int)K[6], (int)(K[7] & 15), (int)((K[7] >> 4) & 15), (int)((K[7] >> 8) & 15), (int)K[8],
                (unsigned)K[9], (unsigned)K[10], (unsigned)K[11], Best->Draws, Best->Primitives, Best->Frames, Best->FirstSeen, Best->LastSeen);
        }
        if (Blended) Lines = 0;
    }
}

static void BeforePresent(void *Device) {
    (void)Device;
    FrameNumber++;
    if (Reflecting && OnlyCount && FrameNumber % 600 == 0) Log("[water] frame %u: by material, %u draws of listed textures reflected, %u left without a reflection because their texture is not in sReflectionTextures", FrameNumber, ListedSeen, NotListedById);
    if (Reflecting && TooSmall && FrameNumber % 600 == 0) { Log("[water] frame %u: %u flat blended draws so far were left without a reflection because their short side is under %g units (decals such as blood; [Water] fReflectionMinSide)", FrameNumber, TooSmall, (double)MinSide); TooSmall = 0; }
    if (Reflecting && NotAtZero && FrameNumber % 600 == 0) { Log("[water] frame %u: %u flat blended draws so far were left without a reflection because their y in their own object is farther than %g from 0 ([Water] fReflectionMaxObjectY)", FrameNumber, NotAtZero, (double)MaxObjectY); NotAtZero = 0; }
    if (Reflecting && ReflectedKindCount && FrameNumber % 3000 == 0) {
        for (unsigned K = 0; K < ReflectedKindCount; K++) { char Name[24]; NameFormat(ReflectedKinds[K].Format, Name, sizeof Name);
            Log("[water] reflected so far, kind %u: %s %ux%u, extent %.1f x %.1f, y %.2f: %u draws (first seen in frame %u)", K, Name, ReflectedKinds[K].Width, ReflectedKinds[K].Height,
                (double)ReflectedKinds[K].Ex / 10.0, (double)ReflectedKinds[K].Ez / 10.0, (double)ReflectedKinds[K].Y, ReflectedKinds[K].Draws, ReflectedKinds[K].FirstFrame); }
        if (ReflectedOver) Log("[water] %u draws of kinds past the first %d are not listed", ReflectedOver, MostReflectedKinds);
    }
    if (WaterTint && FrameNumber % 600 == 0) Log("[water] tinted so far: %u draws blended over (red), %u added (blue), %u other (green)", TintedWater[0], TintedWater[1], TintedWater[2]);
    if (WaterOnly) {
        if (Dumping) { PrintWater(FrameNumber); Dumping = 0; }
        const int Down = WaterKey > 0 && (GetAsyncKeyState(WaterKey) & 0x8000) != 0;
        if (Down && !WaterKeyWas && WaterDumps < 8) { Log("[water] key %d pressed: the next frame is listed", WaterKey); WaterDumps++; WaterCount = 0; WaterFrameDraws = 0; Dumping = 1; }
        WaterKeyWas = Down;
        return;
    }
    if (!Measuring) return;
    if (FrameNumber < 60) { DrawsInFrame = 0; return; }   /* the first frames are loading screens */
    Armed = 1;
    WindowFrames++;
    DrawsInFrame = 0;
    if (WindowFrames >= Window) {
        if (Windows < MostWindows) Report();
        Windows++;
        WindowFrames = DrawsInWindow = 0;
        GroupCount = GroupsLost = 0;
        memset(Groups, 0, sizeof Groups);
    }
}

static void DeviceMade(void *Device, HWND Window_) {
    (void)Window_;
    if (!Device || OriginalDraw) return;
    memset(States, 0xFF, sizeof States);
    memset(Stages, 0xFF, sizeof Stages);
    DWORD *const Vtable = *(DWORD **)Device;
    const int Ok = Hook(Vtable, SlotSetRenderTarget, (void *)WatchedTarget, &OriginalTarget) && Hook(Vtable, SlotSetVertexDeclaration, (void *)WatchedDeclaration, &OriginalDeclaration) && Hook(Vtable, SlotSetTextureStageState, (void *)WatchedStage, &OriginalStage) &&
        Hook(Vtable, SlotSetVertexShaderConstantF, (void *)WatchedConstants, &OriginalConstants) && Hook(Vtable, SlotSetFVF, (void *)WatchedFvf, &OriginalFvf) && Hook(Vtable, SlotSetStreamSource, (void *)WatchedStream, &OriginalStream) && Hook(Vtable, SlotSetRenderState, (void *)WatchedState, &OriginalState) &&
        Hook(Vtable, SlotSetTexture, (void *)WatchedTexture, &OriginalTexture) && Hook(Vtable, SlotSetVertexShader, (void *)WatchedVertex, &OriginalVertex) &&
        Hook(Vtable, SlotSetPixelShader, (void *)WatchedPixel, &OriginalPixel) && Hook(Vtable, SlotDrawPrimitive, (void *)WatchedDraw, &OriginalDraw) &&
        Hook(Vtable, SlotDrawIndexedPrimitive, (void *)WatchedDrawIndexed, &OriginalDrawIndexed) && Hook(Vtable, SlotDrawPrimitiveUP, (void *)WatchedDrawUP, &OriginalDrawUP) &&
        Hook(Vtable, SlotDrawIndexedPrimitiveUP, (void *)WatchedDrawIndexedUP, &OriginalDrawIndexedUP);
    Log("[draws] the device's calls watched: %s", Ok ? "ok" : "NOT all of them could be (the numbers are not to be trusted)");
    if (Planar) Log("[draws] CreateVertexShader watched for the planar water reflection: %s", Hook(Vtable, SlotCreateVertexShader, (void *)WatchedCreateVertex, &OriginalCreateVertex) ? "ok" : "FAILED");
}

void RiotDrawCensusApply(void) {
    if (CurrentGame == GameUnknown) return;
    const int Mode = IniInt("Debug", "LogDraws", 0);
    Reflecting = RiotWaterReflectionApply() != 0;
    Planar = Reflecting && IniInt("Water", "Reflection", 0) == 4;
    if (Reflecting) {
        MaxObjectY = IniFloat("Water", "ReflectionMaxObjectY", 1000.0f);
        if (!(MaxObjectY >= 0.0f)) { Log("[water] fReflectionMaxObjectY %g is under 0; 0 (no limit) is used", (double)MaxObjectY); MaxObjectY = 0.0f; }
        MinSide = IniFloat("Water", "ReflectionMinSide", 8192.0f);
        if (!(MinSide >= 0.0f)) { Log("[water] fReflectionMinSide %g is under 0; 0 (no limit) is used", (double)MinSide); MinSide = 0.0f; }
        {   /* 0.6.70w: water by material */
            char Only[512];
            IniText("Water", "ReflectionTextures", "", Only, sizeof Only);
            OnlyCount = ParseIdList(Only, OnlyIds);
            if (OnlyCount) {
                Log("[water] by material ([Water] sReflectionTextures %u id(s)): a listed texture is water whatever its size or height, an unlisted one is not; a texture whose id is unknown (iPerPixelLightning=0) goes by the rules below", OnlyCount);
                for (unsigned I = 0; I < OnlyCount; I++) Log("[water]   water: %lu_%04lX", OnlyIds[I] >> 16, OnlyIds[I] & 0xFFFFul);
            }
        }
        Log("[water] the reflection is given to flat blended draws whose y in their own object is within %g of 0 (0 = every one) ([Water] fReflectionMaxObjectY) and whose short side is at least %g units (0 = any) ([Water] fReflectionMinSide)", (double)MaxObjectY, (double)MinSide);
    }
    Measuring = Mode != 0;
    if (!Mode && !Reflecting) return;
    if (!Mode) { static const RiotDeviceHooks OnlyReflecting = { .Created = DeviceMade, .BeforePresent = BeforePresent }; Log("Draw hooks for the water reflection: %s", RiotDeviceWatch(&OnlyReflecting) ? "ok" : "the device could not be watched"); return; }
    WaterOnly = Mode == 4 || Mode == 5;
    WaterTint = Mode == 5;
    Tint = Mode == 2;
    Dump = Mode == 3;
    if (WaterOnly) { WaterKey = IniInt("Debug", "WaterDumpKey", 121); Log("Water dump ([Debug] iLogDraws %d): key %d lists every draw of the next frame (texture, states, shaders, flat or not, the plane of the flat ones); the census is off%s", Mode, WaterKey, WaterTint ? "; the water candidates are tinted (red = blended over, blue = added, green = other)" : ""); }
    static const RiotDeviceHooks Hooks = { .Created = DeviceMade, .BeforePresent = BeforePresent };
    Log("Draw census ([Debug] iLogDraws %d%s): %s", Mode, Tint ? ", with the particle candidates tinted: sprites added = red, sprites blended = green" : Dump ? ", the first sprites dumped (vertices, declaration, states)" : "", RiotDeviceWatch(&Hooks) ? "ok" : "the device could not be watched");
}
