/*
 * RiotLightTrace - the game's lights and pixel stage, measured
 *
 * Two measurements, both off by default, neither changes the picture.
 *
 * [Debug] LightDump = 1   writes to RiotFix.log what the game sends to the vertex shaders for its lights.
 *
 *   light_UploadShaderConsts (0x436500, read in Ghidra) sends each object's lights as vertex shader constants, from c8 up:
 *   a directional light is two writes of one register, a point light one write of two registers, a spot light (type 2) one
 *   write of three registers, and when the object has a spot light c30 is written as well. Measured in play (0.6.40a): the
 *   three registers of a spot are position (w = a size term), direction (w = a falloff term) and colour (w = 4096 for what
 *   looks like the flashlight); position and direction are in the space of the object being drawn, which is why one light
 *   shows up with four orientations (the level's pieces are turned in steps of 90 degrees). Every 60 frames the log gets
 *   the writes seen, by size, the writes of c30 and the last three-register block.
 *
 * [Debug] PixelDump = 1   writes, every 600 frames, how the draws are made: which vertex shader (version, how many texture
 *   coordinates it outputs) and which pixel shader (or none, and then how many fixed-function texture stages are on) each
 *   draw uses, and the same for the first draw after a write of c30, which is a draw lit by a spot light. It answers whether
 *   a per-pixel light can be added: the game has pixel shaders at all, which versions, and how many texture coordinates the
 *   vertex shaders leave free to carry a position and a normal. Also counts the draws that have a DOTPRODUCT3 stage on.
 *   Every window of 600 frames is separate, so switch the flashlight on and off between them.
 *
 *   It also looks for the shader of a projected light, the piece Ties That Bind ships as xvsLightMapProjection.vsh: a vertex shader
 *   that runs the position through a texture matrix (dp4 with c4, c5 and c6), so a texture is laid over the scene like the
 *   shadows are. A draw that uses one is written to the log with the device's whole state (blend, depth, stages, samplers,
 *   the constants c4-c6, c51, c55, c56 and c80), once for each different state, so that pass can be copied. A state that
 *   the game never set since the device was made shows as 0. The first line of the log also has the card's caps.
 *
 * Facts: Direct3D 9 slots are SetTextureStageState 67, DrawPrimitive 81, DrawIndexedPrimitive 82, CreateVertexShader 91,
 * SetVertexShader 92, SetVertexShaderConstantF 94, CreatePixelShader 106, SetPixelShader 107. Not a fact: that the
 * "first draw after c30" is always the object that has the spot light.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotLightTrace.h"
#include "RiotDevice.h"
#define COBJMACROS
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SlotSetLight = 51, SlotLightEnable = 53, SlotSetRenderState = 57, SlotSetTexture = 65, SlotSetSamplerState = 69, SlotSetTextureStageState = 67, SlotDrawPrimitive = 81, SlotDrawIndexedPrimitive = 82, SlotCreateVertexShader = 91,
    SlotSetVertexShader = 92, SlotSetVertexShaderConstantF = 94, SlotCreatePixelShader = 106, SlotSetPixelShader = 107,
    FirstLight = 8, LastLight = 29, SpotFactor = 30,
    MostBlockLines = 40, MostFactorLines = 20, MostSummaries = 300,
    ColourOperation = 1, OperationDisable = 1, OperationDotProduct3 = 24, StageCount = 8,
    MostShaders = 2048, HashSize = 4096, KeyCount = 1024, MostPixelLines = 60, MostPixelSummaries = 12, PixelWindow = 600, MostRows = 10, MostProjectionLines = 48, MostProjectionStates = 64,
    RenderStateLighting = 137, MostLightLines = 12, CatalogueBest = 8, CatalogueTotal = 40
};

typedef HRESULT (STDMETHODCALLTYPE *SetConstantFunctionType)(void *, UINT, const float *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *CreateShaderFunctionType)(void *, const DWORD *, void **);
typedef HRESULT (STDMETHODCALLTYPE *SetShaderFunctionType)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *SetStageStateFunctionType)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *SetRenderStateFunctionType)(void *, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *SetTextureFunctionType)(void *, DWORD, void *);
typedef HRESULT (STDMETHODCALLTYPE *SetLightFunctionType)(void *, DWORD, const void *);
typedef HRESULT (STDMETHODCALLTYPE *LightEnableFunctionType)(void *, DWORD, BOOL);
typedef HRESULT (STDMETHODCALLTYPE *SetSamplerStateFunctionType)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *DrawPrimitiveFunctionType)(void *, DWORD, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIndexedPrimitiveFunctionType)(void *, DWORD, INT, UINT, UINT, UINT, UINT);

static SetConstantFunctionType OriginalSetConstant;
static CreateShaderFunctionType OriginalCreateVertex, OriginalCreatePixel;
static SetShaderFunctionType OriginalSetVertex, OriginalSetPixel;
static SetStageStateFunctionType OriginalSetStageState;
static SetRenderStateFunctionType OriginalSetRenderState;
static SetTextureFunctionType OriginalSetTexture;
static SetLightFunctionType OriginalSetLight;
static LightEnableFunctionType OriginalLightEnable;
static SetSamplerStateFunctionType OriginalSetSamplerState;
static DrawPrimitiveFunctionType OriginalDrawPrimitive;
static DrawIndexedPrimitiveFunctionType OriginalDrawIndexedPrimitive;

static int LightLog, PixelLog;
static unsigned Frames, OneRegister, TwoRegisters, ThreeRegisters, FactorWrites, BlockLines, FactorLines, Summaries;
static float LastBlock[12], LastFactor[4];
static UINT LastBlockStart;
static int HaveBlock, HaveFactor;

/* ================================================================ Lights */
static HRESULT STDMETHODCALLTYPE WatchedSetConstant(void *Self, UINT Start, const float *Data, UINT Count);
static int SpotPending;
static int ShaderLog;   /* [Debug] ShaderDump: 1 = the bytecode of the vertex shaders of spot lights and of projected lights; 2 = also the busiest vertex shaders of every window */
static int ShaderDumps, ProjectionDumps, CatalogueDumps;
static float Constants[96][4];   /* what the game last wrote to c0..c95 */

static HRESULT STDMETHODCALLTYPE WatchedSetConstant(void *Self, UINT Start, const float *Data, UINT Count) {
    if (PixelLog && Data && Start < 96) memcpy(Constants[Start], Data, sizeof(float) * 4 * (Start + Count > 96 ? 96 - Start : Count));
    if (Data && Start >= FirstLight && Start + Count - 1 <= LastLight) {
        if (Count == 1) OneRegister++;
        else if (Count == 2) TwoRegisters++;
        else if (Count == 3) {
            ThreeRegisters++;
            if (LightLog && (!HaveBlock || memcmp(LastBlock, Data, sizeof LastBlock) != 0)) {
                if (BlockLines < MostBlockLines) {
                    BlockLines++;
                    Log("[lights] frame %u: three-register block at c%u: (%g, %g, %g, %g) (%g, %g, %g, %g) (%g, %g, %g, %g)",
                        Frames, Start, Data[0], Data[1], Data[2], Data[3], Data[4], Data[5], Data[6], Data[7],
                        Data[8], Data[9], Data[10], Data[11]);
                }
                memcpy(LastBlock, Data, sizeof LastBlock);
                LastBlockStart = Start;
                HaveBlock = 1;
            }
        }
    } else if (Data && Start == SpotFactor && Count >= 1) {
        FactorWrites++;
        SpotPending = 1;
        if (LightLog && (!HaveFactor || memcmp(LastFactor, Data, sizeof LastFactor) != 0) && FactorLines < MostFactorLines) {
            FactorLines++;
            Log("[lights] frame %u: c30 = (%g, %g, %g, %g)", Frames, Data[0], Data[1], Data[2], Data[3]);
        }
        memcpy(LastFactor, Data, sizeof LastFactor);
        HaveFactor = 1;
    }
    return OriginalSetConstant(Self, Start, Data, Count);
}

/* ================================================================ Shaders */
typedef struct { void *Pointer; DWORD Version; unsigned Dwords; int TextureOutputs; int Projection; DWORD *Code; int Dumped; unsigned Draws; } ShaderInfo;
static ShaderInfo VertexShaders[MostShaders], PixelShaders[MostShaders];
static short VertexHash[HashSize], PixelHash[HashSize];   /* index + 1, 0 = empty */
static int VertexCount, PixelCount, CurrentVertex = -1, CurrentPixel = -1;

static unsigned HashOf(const void *Pointer) { return (unsigned)(((size_t)Pointer >> 4) * 2654435761u) & (HashSize - 1); }

static int Find(const ShaderInfo *Table, const short *Hash, const void *Pointer) {
    for (unsigned H = HashOf(Pointer); Hash[H]; H = (H + 1) & (HashSize - 1))
        if (Table[Hash[H] - 1].Pointer == Pointer) return Hash[H] - 1;
    return -2;   /* a shader this module did not see being made */
}

static int Add(ShaderInfo *Table, short *Hash, int *Count, const ShaderInfo *Info) {
    if (*Count >= MostShaders) return -2;
    Table[*Count] = *Info;
    unsigned H = HashOf(Info->Pointer);
    while (Hash[H]) H = (H + 1) & (HashSize - 1);
    Hash[H] = (short)(*Count + 1);
    return (*Count)++;
}

/* Vertex shader 1.x: the number of argument tokens of each opcode (D3DSIO_*), the destination first. */
static int ArgumentsOf(DWORD Opcode) {
    switch (Opcode) {
    case 0: return 0;
    case 1: case 6: case 7: case 14: case 15: case 16: case 19: case 78: case 79: return 2;
    case 2: case 3: case 5: case 8: case 9: case 10: case 11: case 12: case 13: case 17:
    case 20: case 21: case 22: case 23: case 24: return 3;
    case 4: case 18: return 4;
    case 31: return 2;
    case 81: return 5;
    }
    return -1;
}

/* How many texture coordinate outputs (oT0..) a vertex shader writes: the highest one plus 1; -1 when the code is not
 * understood. A destination token's register type is bits 28..30 and 11..12, its number bits 0..10; type 6 is oT. */
static int TextureOutputs(const DWORD *Code, int *Projection) {
    *Projection = 0;
    int Matrix = 0;   /* how many of dp4 .., c4 / c5 / c6 have been met in order */
    if ((Code[0] & 0xFFFF0000u) != 0xFFFE0000u) return -1;
    const unsigned Major = (Code[0] >> 8) & 0xFF;
    int Highest = -1;
    const DWORD *T = Code + 1;
    for (int Step = 0; Step < 2048; Step++) {
        const DWORD Token = *T;
        const DWORD Opcode = Token & 0xFFFF;
        if (Opcode == 0xFFFF) return Highest + 1;
        if (Opcode == 0xFFFE) { T += 1 + ((Token >> 16) & 0x7FFF); continue; }
        const int Arguments = Major >= 2 ? (int)((Token >> 24) & 0xF) : ArgumentsOf(Opcode);
        if (Arguments < 0) return -1;
        if (Arguments >= 1 && Opcode != 31) {
            const DWORD Destination = T[1];
            if ((((Destination >> 28) & 7) | ((Destination >> 8) & 0x18)) == 6 && (int)(Destination & 0x7FF) > Highest)
                Highest = (int)(Destination & 0x7FF);
        }
        if (Opcode == 9 && Arguments == 3) {   /* dp4: is the matrix row c4, c5 or c6? */
            const DWORD Row = T[3];
            if ((((Row >> 28) & 7) | ((Row >> 8) & 0x18)) == 2 && (Row & 0x7FF) == (DWORD)(4 + Matrix) && Matrix < 3) Matrix++;
            if (Matrix == 3) *Projection = 1;
        }
        T += 1 + Arguments;
    }
    return -1;
}

static unsigned CodeLength(const DWORD *Code) {
    const DWORD *T = Code + 1;
    while ((size_t)(T - Code) < 8192) {
        if (*T == 0x0000FFFFu) break;
        if ((*T & 0xFFFF) == 0xFFFE) T += 1 + ((*T >> 16) & 0x7FFF); else T++;
    }
    return (unsigned)(T - Code) + 1;
}

static HRESULT STDMETHODCALLTYPE WatchedCreateVertex(void *Self, const DWORD *Code, void **Shader) {
    const HRESULT Result = OriginalCreateVertex(Self, Code, Shader);
    if (Result >= 0 && Code && Shader && *Shader) {
        ShaderInfo Info = { *Shader, Code[0], CodeLength(Code), 0, 0, NULL, 0, 0 };
        Info.TextureOutputs = TextureOutputs(Code, &Info.Projection);
        const int Index = Add(VertexShaders, VertexHash, &VertexCount, &Info);
        if (ShaderLog && Index >= 0 && Info.Dwords && Info.Dwords < 4096) {
            DWORD *const Copy = (DWORD *)malloc(Info.Dwords * sizeof(DWORD));
            if (Copy) { memcpy(Copy, Code, Info.Dwords * sizeof(DWORD)); VertexShaders[Index].Code = Copy; }
        }
    }
    return Result;
}

static HRESULT STDMETHODCALLTYPE WatchedCreatePixel(void *Self, const DWORD *Code, void **Shader) {
    const HRESULT Result = OriginalCreatePixel(Self, Code, Shader);
    if (Result >= 0 && Code && Shader && *Shader) {
        ShaderInfo Info = { *Shader, Code[0], CodeLength(Code), 0, 0, NULL, 0, 0 };
        const int Index = Add(PixelShaders, PixelHash, &PixelCount, &Info);
        if (Index >= 0 && Index < MostPixelLines)
            Log("[pixel] pixel shader #%d made: ps_%u_%u, %u dwords", Index, (unsigned)((Code[0] >> 8) & 0xFF),
                (unsigned)(Code[0] & 0xFF), Info.Dwords);
    }
    return Result;
}

static HRESULT STDMETHODCALLTYPE WatchedSetVertex(void *Self, void *Shader) {
    CurrentVertex = Shader ? Find(VertexShaders, VertexHash, Shader) : -1;
    return OriginalSetVertex(Self, Shader);
}

static HRESULT STDMETHODCALLTYPE WatchedSetPixel(void *Self, void *Shader) {
    CurrentPixel = Shader ? Find(PixelShaders, PixelHash, Shader) : -1;
    return OriginalSetPixel(Self, Shader);
}

/* ================================================================ Draws */
static DWORD Operation[StageCount] = { 4, 1, 1, 1, 1, 1, 1, 1 };   /* D3DTSS_COLOROP of each stage; the defaults of Direct3D */

typedef struct { int Used, Vertex, Pixel, Stages, Dot3; unsigned All, Spot; } DrawKey;
static DrawKey Keys[KeyCount];
static unsigned TotalDraws, SpotDraws, PixelShaderDraws, DotDraws, SpotDotDraws, DroppedKeys;
static unsigned SetLightCalls, LightEnableCalls, FixedLitDraws, FixedDraws, LightingWrites, SetLightLines;
static int LightingKnown;   /* a write of D3DRS_LIGHTING was seen; until then Direct3D's own default (on) holds */

static unsigned RenderState[256], StageState[StageCount][40], SamplerState[StageCount][16];
static void *Textures[StageCount];
static unsigned ProjectionDraws, ProjectedLightDraws, ProjectionLines, ProjectionStateCount, ProjectionSeen[MostProjectionStates];

static HRESULT STDMETHODCALLTYPE WatchedSetStageState(void *Self, DWORD Stage, DWORD Type, DWORD Value) {
    if (Type == ColourOperation && Stage < StageCount) Operation[Stage] = Value;
    if (Stage < StageCount && Type < 40) StageState[Stage][Type] = Value;
    return OriginalSetStageState(Self, Stage, Type, Value);
}

static HRESULT STDMETHODCALLTYPE WatchedSetRenderState(void *Self, DWORD State, DWORD Value) {
    if (State < 256) RenderState[State] = Value;
    if (State == RenderStateLighting) { LightingWrites++; LightingKnown = 1; }
    return OriginalSetRenderState(Self, State, Value);
}

/* The fixed-function lights. D3DLIGHT9: Type (1 point, 2 spot, 3 directional), Diffuse, Specular, Ambient (four floats each),
 * Position, Direction (three floats each), Range, Falloff, Attenuation0..2, Theta, Phi. */
static HRESULT STDMETHODCALLTYPE WatchedSetLight(void *Self, DWORD Index, const void *Light) {
    SetLightCalls++;
    if (Light && SetLightLines < MostLightLines) {
        const float *const F = (const float *)Light;
        SetLightLines++;
        Log("[pixel] SetLight(%lu) at frame %u: type %lu, diffuse (%g, %g, %g), position (%g, %g, %g), direction (%g, %g, %g), range %g, attenuation %g %g %g",
            (unsigned long)Index, Frames, (unsigned long)*(const DWORD *)Light, F[1], F[2], F[3], F[13], F[14], F[15], F[16], F[17], F[18],
            F[19], F[21], F[22], F[23]);
    }
    return OriginalSetLight(Self, Index, Light);
}

static HRESULT STDMETHODCALLTYPE WatchedLightEnable(void *Self, DWORD Index, BOOL Enable) {
    if (Enable) LightEnableCalls++;
    return OriginalLightEnable(Self, Index, Enable);
}

static HRESULT STDMETHODCALLTYPE WatchedSetSamplerState(void *Self, DWORD Sampler, DWORD Type, DWORD Value) {
    if (Sampler < StageCount && Type < 16) SamplerState[Sampler][Type] = Value;
    return OriginalSetSamplerState(Self, Sampler, Type, Value);
}

static HRESULT STDMETHODCALLTYPE WatchedSetTexture(void *Self, DWORD Stage, void *Texture) {
    if (Stage < StageCount) Textures[Stage] = Texture;
    return OriginalSetTexture(Self, Stage, Texture);
}

/* A draw with the vertex shader of a projected light: its state, once for each different state. Render states: ZENABLE 7,
 * ZWRITEENABLE 14, ALPHATESTENABLE 15, SRCBLEND 19, DESTBLEND 20, CULLMODE 22, ZFUNC 23, ALPHAREF 24, ALPHAFUNC 25,
 * ALPHABLENDENABLE 27, FOGENABLE 28, STENCILENABLE 52, COLORWRITEENABLE 168, BLENDOP 171. Stage states: COLOROP 1,
 * COLORARG1 2, COLORARG2 3, ALPHAOP 4, ALPHAARG1 5, ALPHAARG2 6, TEXCOORDINDEX 11, TEXTURETRANSFORMFLAGS 24. Sampler
 * states: ADDRESSU 1, ADDRESSV 2, MAGFILTER 5, MINFILTER 6, MIPFILTER 7. */
static void NoteProjectionDraw(const char *Kind) {
    ProjectionDraws++;
    if (ProjectionLines >= MostProjectionLines) return;
    static const int States[] = { 7, 14, 15, 19, 20, 22, 23, 24, 25, 27, 28, 52, 168, 171 };
    unsigned H = 2166136261u ^ (unsigned)CurrentVertex;
    for (size_t I = 0; I < sizeof States / sizeof States[0]; I++) H = (H ^ RenderState[States[I]]) * 16777619u;
    for (int Stage = 0; Stage < 3; Stage++) {
        for (int Type = 1; Type < 28; Type++) H = (H ^ StageState[Stage][Type]) * 16777619u;
        for (int Type = 1; Type < 8; Type++) H = (H ^ SamplerState[Stage][Type]) * 16777619u;
    }
    for (unsigned I = 0; I < ProjectionStateCount; I++) if (ProjectionSeen[I] == H) return;
    if (ProjectionStateCount < MostProjectionStates) ProjectionSeen[ProjectionStateCount++] = H;
    ProjectionLines++;
    Log("[pixel] %s draw %u (frame %u, vertex shader #%d): blend %u (source %u, destination %u, operation %u), alpha test %u (function %u, reference %u), depth %u (function %u, write %u), cull %u, fog %u, stencil %u, colour write 0x%X",
        Kind, ProjectionLines, Frames, CurrentVertex, RenderState[27], RenderState[19], RenderState[20], RenderState[171], RenderState[15],
        RenderState[25], RenderState[24], RenderState[7], RenderState[23], RenderState[14], RenderState[22], RenderState[28],
        RenderState[52], RenderState[168]);
    for (int Stage = 0; Stage < 3; Stage++)
        Log("[pixel]   stage %d: colour op %u (arguments %u, %u), alpha op %u (arguments %u, %u), texcoord index %u, transform flags %u; sampler address %u/%u, filters %u/%u, mip %u; texture %p",
            Stage, StageState[Stage][1], StageState[Stage][2], StageState[Stage][3], StageState[Stage][4], StageState[Stage][5],
            StageState[Stage][6], StageState[Stage][11], StageState[Stage][24], SamplerState[Stage][1], SamplerState[Stage][2],
            SamplerState[Stage][5], SamplerState[Stage][6], SamplerState[Stage][7], Textures[Stage]);
    static const int Registers[] = { 4, 5, 6, 51, 55, 56, 80 };
    for (size_t I = 0; I < sizeof Registers / sizeof Registers[0]; I++)
        Log("[pixel]   c%d = (%g, %g, %g, %g)", Registers[I], Constants[Registers[I]][0], Constants[Registers[I]][1],
            Constants[Registers[I]][2], Constants[Registers[I]][3]);
}

/* The bytecode of one vertex shader, eight dwords a line, so it can be turned back into text offline. */
static void DumpShader(int Index, const char *Why, int Catalogue) {
    ShaderInfo *const S = &VertexShaders[Index];
    const int Projected = S->Projection;
    if (S->Dumped || !S->Code || (!Catalogue && (Projected ? ProjectionDumps >= 1 : ShaderDumps >= 12))) return;
    S->Dumped = 1;
    if (Catalogue) CatalogueDumps++; else if (Projected) ProjectionDumps++; else ShaderDumps++;
    Log("[shader] vertex shader #%d (%s): vs_%u_%u, %u dwords", Index, Why, (unsigned)((S->Version >> 8) & 0xFF),
        (unsigned)(S->Version & 0xFF), S->Dwords);
    for (unsigned I = 0; I < S->Dwords; I += 8) {
        char Line[128];
        int N = snprintf(Line, sizeof Line, "[shader]  %04X:", I);
        for (unsigned J = I; J < I + 8 && J < S->Dwords; J++) N += snprintf(Line + N, sizeof Line - (size_t)N, " %08lX", (unsigned long)S->Code[J]);
        Log("%s", Line);
    }
}

static void CountDraw(void) {
    int Stages = 0, Dot3 = 0;
    while (Stages < StageCount && Operation[Stages] > OperationDisable) {
        if (Operation[Stages] == OperationDotProduct3) Dot3 = 1;
        Stages++;
    }
    const int Spot = SpotPending;
    SpotPending = 0;
    TotalDraws++;
    if (CurrentVertex >= 0) VertexShaders[CurrentVertex].Draws++;
    else if (CurrentVertex == -1) { FixedDraws++; if (!LightingKnown || RenderState[RenderStateLighting]) FixedLitDraws++; }
    if (CurrentVertex >= 0 && VertexShaders[CurrentVertex].Projection) { ProjectedLightDraws++; NoteProjectionDraw("projected-light"); }
    else if (Spot && CurrentVertex >= 0) NoteProjectionDraw("spot-light");
    if (ShaderLog && CurrentVertex >= 0) {
        if (VertexShaders[CurrentVertex].Projection) DumpShader(CurrentVertex, "runs the position through c4, c5 and c6", 0);
        else if (Spot) DumpShader(CurrentVertex, "first draw after a write of c30, lit by a spot light", 0);
    }
    if (CurrentPixel != -1) PixelShaderDraws++;
    if (Dot3 && CurrentPixel == -1) { DotDraws++; if (Spot) SpotDotDraws++; }
    if (Spot) SpotDraws++;
    unsigned H = ((unsigned)(CurrentVertex + 3) * 73856093u ^ (unsigned)(CurrentPixel + 3) * 19349663u ^
                  (unsigned)Stages * 83492791u ^ (unsigned)Dot3 * 5381u) & (KeyCount - 1);
    for (int Probe = 0; Probe < KeyCount; Probe++, H = (H + 1) & (KeyCount - 1)) {
        DrawKey *const Key = &Keys[H];
        if (!Key->Used) { Key->Used = 1; Key->Vertex = CurrentVertex; Key->Pixel = CurrentPixel; Key->Stages = Stages; Key->Dot3 = Dot3; }
        if (Key->Vertex == CurrentVertex && Key->Pixel == CurrentPixel && Key->Stages == Stages && Key->Dot3 == Dot3) {
            Key->All++;
            if (Spot) Key->Spot++;
            return;
        }
    }
    DroppedKeys++;
}

static HRESULT STDMETHODCALLTYPE WatchedDrawPrimitive(void *Self, DWORD Type, UINT Start, UINT Count) {
    CountDraw();
    return OriginalDrawPrimitive(Self, Type, Start, Count);
}

static HRESULT STDMETHODCALLTYPE WatchedDrawIndexedPrimitive(void *Self, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Count) {
    CountDraw();
    return OriginalDrawIndexedPrimitive(Self, Type, Base, Min, Vertices, Start, Count);
}

static void Describe(const DrawKey *Key, unsigned Number, char *Text, size_t Size) {
    char Vertex[96], Pixel[96];
    if (Key->Vertex == -1) snprintf(Vertex, sizeof Vertex, "none (fixed function)");
    else if (Key->Vertex == -2) snprintf(Vertex, sizeof Vertex, "not seen being made");
    else {
        const ShaderInfo *const S = &VertexShaders[Key->Vertex];
        snprintf(Vertex, sizeof Vertex, "#%d vs_%u_%u, %u dwords, %d texcoord output(s)%s", Key->Vertex,
                 (unsigned)((S->Version >> 8) & 0xFF), (unsigned)(S->Version & 0xFF), S->Dwords, S->TextureOutputs,
                 S->Projection ? ", PROJECTED LIGHT" : "");
    }
    if (Key->Pixel == -1) snprintf(Pixel, sizeof Pixel, "none");
    else if (Key->Pixel == -2) snprintf(Pixel, sizeof Pixel, "not seen being made");
    else {
        const ShaderInfo *const S = &PixelShaders[Key->Pixel];
        snprintf(Pixel, sizeof Pixel, "#%d ps_%u_%u, %u dwords", Key->Pixel, (unsigned)((S->Version >> 8) & 0xFF),
                 (unsigned)(S->Version & 0xFF), S->Dwords);
    }
    snprintf(Text, Size, "%u draws: vertex shader %s; pixel shader %s; %d stage(s) on%s", Number, Vertex, Pixel, Key->Stages,
             Key->Dot3 ? " (one is DOTPRODUCT3)" : "");
}

static void PrintTop(const char *Title, int Spot) {
    static unsigned Counts[KeyCount];
    for (int I = 0; I < KeyCount; I++) Counts[I] = Spot ? Keys[I].Spot : Keys[I].All;
    Log("[pixel]   %s", Title);
    for (int Row = 0; Row < MostRows; Row++) {
        int Best = -1;
        for (int I = 0; I < KeyCount; I++) if (Counts[I] && (Best < 0 || Counts[I] > Counts[Best])) Best = I;
        if (Best < 0) break;
        char Text[400];
        Describe(&Keys[Best], Counts[Best], Text, sizeof Text);
        Log("[pixel]     %s", Text);
        Counts[Best] = 0;
    }
}

static void PixelSummary(unsigned Window) {
    static int First = 1;
    if (First) {
        First = 0;
        int Histogram[10] = {0}, Projected = 0;
        for (int I = 0; I < VertexCount; I++) {
            Projected += VertexShaders[I].Projection;
            const int T = VertexShaders[I].TextureOutputs;
            Histogram[T < 0 ? 9 : (T > 8 ? 8 : T)]++;
        }
        Log("[pixel] %d vertex shaders seen (%d of them run the position through c4, c5 and c6, a projected light), by texture coordinate outputs: 0:%d 1:%d 2:%d 3:%d 4:%d 5:%d 6:%d 7:%d 8:%d not understood:%d; %d pixel shaders made",
            VertexCount, Projected, Histogram[0], Histogram[1], Histogram[2], Histogram[3], Histogram[4], Histogram[5], Histogram[6],
            Histogram[7], Histogram[8], Histogram[9], PixelCount);
    }
    Log("[pixel] frames %u to %u: %u draws, %u with a pixel shader, %u fixed-function with a DOTPRODUCT3 stage; %u draws after a write of c30 (%u of them with DOTPRODUCT3); %u draws with a projected-light vertex shader%s",
        Window - PixelWindow + 1, Window, TotalDraws, PixelShaderDraws, DotDraws, SpotDraws, SpotDotDraws, ProjectedLightDraws,
        DroppedKeys ? " (some combinations not counted)" : "");
    Log("[pixel]   fixed-function lighting: %u draws without a vertex shader, %u of them with D3DRS_LIGHTING on (%s); %u SetLight calls, %u LightEnable(TRUE) calls, %u writes of D3DRS_LIGHTING",
        FixedDraws, FixedLitDraws, LightingKnown ? "the game's own value" : "never written, so Direct3D's default", SetLightCalls, LightEnableCalls, LightingWrites);
    if (ShaderLog >= 2) {
        for (int Round = 0; Round < CatalogueBest && CatalogueDumps < CatalogueTotal; Round++) {
            int Best = -1;
            for (int I = 0; I < VertexCount; I++)
                if (!VertexShaders[I].Dumped && VertexShaders[I].Code && VertexShaders[I].Draws && (Best < 0 || VertexShaders[I].Draws > VertexShaders[Best].Draws)) Best = I;
            if (Best < 0) break;
            char Why[96];
            snprintf(Why, sizeof Why, "catalogue: %u draws in frames %u to %u", VertexShaders[Best].Draws, Window - PixelWindow + 1, Window);
            DumpShader(Best, Why, 1);
        }
        for (int I = 0; I < VertexCount; I++) VertexShaders[I].Draws = 0;
    }
    SetLightCalls = LightEnableCalls = FixedLitDraws = FixedDraws = LightingWrites = 0;
    if (TotalDraws) PrintTop("all draws, the most frequent combinations:", 0);
    if (SpotDraws) PrintTop("the first draw after a write of c30 (lit by a spot light):", 1);
    memset(Keys, 0, sizeof Keys);
    TotalDraws = SpotDraws = PixelShaderDraws = DotDraws = SpotDotDraws = DroppedKeys = ProjectionDraws = ProjectedLightDraws = 0;
}

/* ================================================================ Device */
static int Hook(DWORD *Vtable, int Slot, void *Ours, void **Original) {
    *Original = (void *)(size_t)Vtable[Slot];
    const DWORD Value = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &Value, 4);
}

static void DeviceCreated(void *Device, HWND Window) {
    (void)Window;
    DWORD *const Vtable = *(DWORD **)Device;
    if (OriginalSetConstant) return;
    int Ok = Hook(Vtable, SlotSetVertexShaderConstantF, (void *)WatchedSetConstant, (void **)&OriginalSetConstant);
    Log("[lights] the vertex shader constants of the lights are watched: %s", Ok ? "ok" : "FAILED");
    if (!Ok) { OriginalSetConstant = NULL; return; }
    if (!PixelLog) return;
    Ok = Hook(Vtable, SlotCreateVertexShader, (void *)WatchedCreateVertex, (void **)&OriginalCreateVertex) &&
         Hook(Vtable, SlotSetVertexShader, (void *)WatchedSetVertex, (void **)&OriginalSetVertex) &&
         Hook(Vtable, SlotCreatePixelShader, (void *)WatchedCreatePixel, (void **)&OriginalCreatePixel) &&
         Hook(Vtable, SlotSetPixelShader, (void *)WatchedSetPixel, (void **)&OriginalSetPixel) &&
         Hook(Vtable, SlotSetTextureStageState, (void *)WatchedSetStageState, (void **)&OriginalSetStageState) &&
         Hook(Vtable, SlotSetRenderState, (void *)WatchedSetRenderState, (void **)&OriginalSetRenderState) &&
         Hook(Vtable, SlotSetSamplerState, (void *)WatchedSetSamplerState, (void **)&OriginalSetSamplerState) &&
         Hook(Vtable, SlotSetTexture, (void *)WatchedSetTexture, (void **)&OriginalSetTexture) &&
         Hook(Vtable, SlotDrawPrimitive, (void *)WatchedDrawPrimitive, (void **)&OriginalDrawPrimitive) &&
         Hook(Vtable, SlotDrawIndexedPrimitive, (void *)WatchedDrawIndexedPrimitive, (void **)&OriginalDrawIndexedPrimitive);
    if (Ok) {
        const int LightOk = Hook(Vtable, SlotSetLight, (void *)WatchedSetLight, (void **)&OriginalSetLight) &&
                            Hook(Vtable, SlotLightEnable, (void *)WatchedLightEnable, (void **)&OriginalLightEnable);
        Log("[pixel] SetLight and LightEnable are watched: %s", LightOk ? "ok" : "FAILED");
    }
    Log("[pixel] shaders, texture stages, render states and draws are watched: %s", Ok ? "ok" : "FAILED (the vertex shaders may be counted wrongly)");
    D3DCAPS9 Caps;
    if (SUCCEEDED(IDirect3DDevice9_GetDeviceCaps((IDirect3DDevice9 *)Device, &Caps)))
        Log("[pixel] the card: pixel shader %u.%u, vertex shader %u.%u, %lu simultaneous textures, %lu blend stages, %lu vertex shader constants, ps 2.0 caps: %d temporaries and %d instruction slots, max texture %lux%lu",
            (unsigned)((Caps.PixelShaderVersion >> 8) & 0xFF), (unsigned)(Caps.PixelShaderVersion & 0xFF),
            (unsigned)((Caps.VertexShaderVersion >> 8) & 0xFF), (unsigned)(Caps.VertexShaderVersion & 0xFF),
            (unsigned long)Caps.MaxSimultaneousTextures, (unsigned long)Caps.MaxTextureBlendStages,
            (unsigned long)Caps.MaxVertexShaderConst, Caps.PS20Caps.NumTemps, Caps.PS20Caps.NumInstructionSlots,
            (unsigned long)Caps.MaxTextureWidth, (unsigned long)Caps.MaxTextureHeight);
    else Log("[pixel] the card's caps could not be read");
}

static void BeforePresent(void *Device) {
    (void)Device;
    Frames++;
    if (PixelLog && Frames % PixelWindow == 0 && Frames / PixelWindow <= MostPixelSummaries) PixelSummary(Frames);
    if (!LightLog || Frames % 60 != 0 || Summaries >= MostSummaries) return;
    Summaries++;
    Log("[lights] frames %u to %u: %u one-register, %u two-register and %u three-register writes in c%d..c%d, c30 written %u times%s",
        Frames - 59, Frames, OneRegister, TwoRegisters, ThreeRegisters, FirstLight, LastLight, FactorWrites,
        Summaries == MostSummaries ? " (last summary)" : "");
    if (HaveBlock)
        Log("[lights]   last three-register block (c%u): (%g, %g, %g, %g) (%g, %g, %g, %g) (%g, %g, %g, %g)", LastBlockStart,
            LastBlock[0], LastBlock[1], LastBlock[2], LastBlock[3], LastBlock[4], LastBlock[5], LastBlock[6], LastBlock[7],
            LastBlock[8], LastBlock[9], LastBlock[10], LastBlock[11]);
    OneRegister = TwoRegisters = ThreeRegisters = FactorWrites = 0;
    HaveBlock = 0;
}

void RiotLightTraceApply(void) {
    LightLog = IniInt("Debug", "LightDump", 0);
    PixelLog = IniInt("Debug", "PixelDump", 0);
    ShaderLog = IniInt("Debug", "ShaderDump", 0);
    if (ShaderLog) PixelLog = 1;   /* the draw counting that finds the shaders is the pixel one */
    if (!LightLog && !PixelLog) return;
    static const RiotDeviceHooks Hooks = { DeviceCreated, NULL, NULL, BeforePresent, NULL };
    if (!RiotDeviceWatch(&Hooks)) Log("[lights] the device could not be watched");
    else Log("[lights] [Debug] LightDump=%d PixelDump=%d: waiting for the device", LightLog, PixelLog);
}
