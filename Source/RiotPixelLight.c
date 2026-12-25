/*
 * RiotPixelLight - a pixel shader of RiotFix's own, for per-pixel lights
 *
 * Step 1 (0.6.41a), a test only: [Debug] PixelShaderTest = 1 makes one pixel shader of ours when the device is made and
 * writes to RiotFix.log whether Direct3D took it. Nothing is drawn with it. The shader is Tools/Shaders/SpotSelfTest.psh
 * (texture times vertex colour, what the game's fixed-function stage 0 does), assembled by Tools/AssemblePixelShader.py
 * into Source/RiotPixelShaderData.c, so no shader assembly is written by hand in the plugin and the game's own assembler
 * (which crashed) is not used. The measured facts behind it: the card of the first test reports pixel shader 3.0, and
 * every draw of the scene is fixed-function (RiotLightTrace, 0.6.40b to 0.6.40e).
 *
 * Step 2 (0.6.41b), a dry run: [Debug] SpotRewriteTest = 1 looks at every vertex shader the game makes and finds the block
 * that lights with a spot (the same 20 instructions in all 14 shaders dumped in 0.6.40d and 0.6.40e of both games, with
 * the block's first register K = 8, 10, 12 or 14): `add r5.xyz, v0.xyz, -cK.xyz`, `dp3 r5.w, c(K+1).xyz, r5.xyz`, and later
 * `mad r2.xyz, c(K+2).xyz, r6.z, r2.xyz`. It changes nothing: the log gets, for the first shaders, where the block is, how
 * many instructions the shader has, whether it writes texture coordinates beyond oT0 (the pixel shader would need oT1 and
 * oT2), and whether it would still fit the 128 instructions of vs_1_1 with two more. A summary follows at frames 600,
 * 1800 and 3600, with the shaders that read c30 (what a spot light needs) and were not matched.
 *
 * Step 3 (0.6.41c, 0.6.41e): [Debug] SpotRewrite = 1 rewrites the vertex shaders that have a spot block: the `mad` that adds the
 * spot's light to the vertex colour writes r11 (which nothing reads) in place of r2, so the flashlight no longer lights the
 * vertices (0.6.41c gave it a zero constant as multiplier, and Direct3D refused all of those: an instruction may read one
 * constant register only), and two instructions are added at the end, `mov oT1.xyz, v0` and `mov oT2.xyz, v3`, the
 * object-space position and normal, which a pixel shader will interpolate. Until that pixel shader is drawn with, the
 * flashlight is simply gone from the scene: it is a step, not the feature. SpotRewrite = 2 only adds the two outputs and
 * keeps the spot's light, which shows that they break nothing. Only the first spot block of a shader is changed. A shader
 * Direct3D refuses after the change is made again as the game wrote it (counted in the log). Only shaders that write no
 * texture coordinate beyond oT0 and have room for two more instructions in 128 are touched.
 *
 * Step 4 (0.6.42a): [Debug] SpotRewrite = 3 is mode 1 plus the pixel shader (Tools/Shaders/SpotLight.psh): a draw whose vertex shader was
 * rewritten is drawn with it, and the game's own pixel stage (none) is put back after it. The shader computes the flashlight's
 * cone per pixel, from the light's three registers (c[K], c[K+1], c[K+2], taken from what the game last wrote), the position and
 * normal that now arrive in oT1 and oT2, and the vertex colour, and does what the game's two fixed-function stages do
 * (texture * diffuse, then the second stage's gain). It is used only when the stages are as measured (stage 0 MODULATE of
 * texture and diffuse, stage 1 off or ADD of current with itself, stage 2 off, a texture on stage 0, no pixel shader of the game's);
 * a draw that is not drawn that way has no flashlight (the vertex shader no longer adds it) and is counted in the log.
 * One change from the game: the light is not allowed to be negative on surfaces that turn away from it (the game's shaders for
 * The Suffering let it be). If Direct3D refuses the shader, the mode falls back to 2 (nothing is removed).
 *
 * Licence: MIT
 */
#include <math.h>
#include "RiotCore.h"
#include "RiotPixelLight.h"
#include "RiotHitch.h"
#include "RiotLive.h"
#include "RiotFlashlightShadow.h"
#include "RiotLightWire.h"
#include "RiotPixelShaderData.h"
#include "RiotDevice.h"
#include "RiotTexture.h"
#define COBJMACROS
#include <d3d9.h>
#include <stdio.h>
#include "RiotLightShader.h"
#include "RiotVolumeFog.h"
#include <string.h>

/* ================================================================ Dry run: where the spot block is */
enum { SlotCreateVertexShader = 91, MostInstructions = 600, MostSpotLines = 24, VertexLimit = 128, FogReserve = 4 };   /* the radial fog rewrite (RiotVertexShader.c) needs 4 more slots */

typedef HRESULT (STDMETHODCALLTYPE *CreateVertexFunctionType)(void *, const DWORD *, void **);
static CreateVertexFunctionType OriginalCreateVertex;
static int SpotRewriteLog, SpotRewriteMode;
static unsigned Frames, ShadersSeen, NotUnderstood, WithBlock, WithTwoBlocks, ReadC30NoBlock, NoRoom, SlotCount[16], SpotLines, SummariesWritten, Rewritten, Refused, RewriteLines;

typedef struct { DWORD Opcode; const DWORD *Tokens; int Arguments; } Instruction;
typedef struct { int Blocks, Fits, HighestTexture, UsesR11, Slot, Cap, PlainTransform; unsigned Real, Length; const DWORD *End;   /* End: the first block's closing mad */
                 int Lights, Points, Gates, Spots, LightSlot[11]; unsigned LightMad[11], GateEnd[8]; char Order[12]; } Found;   /* a shader whose only lights are D, P and G ones (Order, at most 3 D first, then at most 8 P or G; Lights of them, Points of them not D), in the game's order: each one's first register and the destination token of its closing mad; Gates of them are G, GateEnd = the token just after the sge that makes each one's gate (0.6.48n) */

/* Operand tokens of a vs_1_1 instruction (destination and sources); -1 when the opcode is not one this reads. */
static int OperandsOf(DWORD Opcode) {
    switch (Opcode) {
    case 0: return 0;
    case 1: case 6: case 7: case 14: case 15: case 16: case 19: case 78: case 79: case 31: return 2;
    case 2: case 3: case 5: case 8: case 9: case 10: case 11: case 12: case 13: case 17: case 20: case 21: case 22: case 23: return 3;
    case 4: case 18: return 4;
    }
    return -1;
}

static unsigned RegisterType(DWORD Token) { return ((Token >> 28) & 7) | ((Token >> 8) & 0x18); }
static unsigned RegisterNumber(DWORD Token) { return Token & 0x7FF; }
static int IsRegister(DWORD Token, unsigned Type, unsigned Number) { return RegisterType(Token) == Type && RegisterNumber(Token) == Number; }

/* Splits a vs_1_1 shader into instructions; returns how many, or -1 when it is not understood. */
static int Split(const DWORD *Code, Instruction *Out, unsigned *Length) {
    if ((Code[0] & 0xFFFF0000u) != 0xFFFE0000u || ((Code[0] >> 8) & 0xFF) != 1) return -1;
    const DWORD *T = Code + 1;
    int Count = 0;
    for (;;) {
        const DWORD Opcode = *T & 0xFFFF;
        if (Opcode == 0xFFFF) { *Length = (unsigned)(T - Code) + 1; return Count; }
        if (Opcode == 0xFFFE) { T += 1 + ((*T >> 16) & 0x7FFF); continue; }
        const int Arguments = OperandsOf(Opcode);
        if (Arguments < 0 || Count >= MostInstructions) return -1;
        Out[Count].Opcode = Opcode; Out[Count].Tokens = T; Out[Count].Arguments = Arguments;
        Count++;
        T += 1 + Arguments;
    }
}

/* ================================================================ Which lights a vertex shader has (0.6.48e, a measurement)
 * Read from the bytecode of the shaders the game makes (0.6.48d's [shader] dumps, The Suffering): after the base (the vertex colour times (2,2,2,1), or the
 * ambient c80) come the lights, always in the order directional, point, spot, in consecutive registers from c8:
 *   directional (2 registers: direction, colour): dp3 r1.x, v3, cK / max r1.x, r1.x, c50.z / mad r2.xyz, c(K+1).xyz, r1.x, r2.xyz
 *   gated point (G): a point light that also multiplies its attenuation by sge(dot(c83.xyz * c(K+1).w, cK - v0), 0): 0.6.48f's dump of the shaders that read more than the three kinds
 *   point (2 registers: position with the range in w, colour): add r5.xyz, cK.xyz, -v0.xyz / dp3 r1.x, r5, r5 ... mad r2.xyz, c(K+1).xyz, r4.x, r2.xyz
 *   spot (3 registers): add r5.xyz, v0.xyz, -cK.xyz / dp3 r5.w, c(K+1).xyz, r5.xyz ... mad r2.xyz, c(K+2).xyz, r6.z, r2.xyz
 * and the end: min r2.xyz, r2.xyz, c82.xyz. This only counts what the patterns find, shader by shader, and says which shaders read c8..c29 for anything else. */
enum { MostCombos = 48, MostUnclassifiedLines = 12, MostStrayDumps = 8, StrayDumpInstructions = 80 };
static struct { char Key[12]; unsigned Shaders, First; } Combos[MostCombos];
static int ComboCount;
static unsigned BaseKinds[3], TailShaders, UnclassifiedShaders, NoLightShaders, CombosDropped, UnclassifiedLines, StrayDumps;   /* base: vertex colour, c80, something else */

static unsigned Modifier(DWORD Token) { return (Token >> 24) & 0xF; }
static unsigned Mask(DWORD Token) { return (Token >> 16) & 0xF; }
static int IsConstant(DWORD Token, unsigned *Number) { if (RegisterType(Token) != 2) return 0; *Number = RegisterNumber(Token); return 1; }
static int WritesTemporary(DWORD Token, unsigned Number, unsigned Written) { return IsRegister(Token, 0, Number) && Mask(Token) == Written; }

static void ClassifyLights(const DWORD *Code, unsigned CodeLength, const Instruction *List, int Count, unsigned Index, Found *F) {
    char Order[12] = "";
    unsigned Covered = 0, Read = 0, Length = 0, Base = 2, Tail = 0, Directionals = 0, Points = 0, LightMads[11] = { 0 }, Spots = 0, PlainLength = 0;
    char Plain[12] = "";   /* the D, P and G lights alone, in order (0.6.48o: a shader with one spot among them has them too) */
    int LightSlots[11] = { 0 };
    unsigned MadOffset = 0, GateAt = 0, GateEnds[8] = { 0 }, Gates = 0;
    for (int I = 0; I < Count; I++) {
        const Instruction *const N = &List[I];
        unsigned K = 0;
        for (int A = 1; A < N->Arguments; A++) if (IsConstant(N->Tokens[1 + A], &K) && K >= 8 && K <= 29) Read |= 1u << K;
        if (N->Opcode == 1 && IsRegister(N->Tokens[1], 0, 2) && IsRegister(N->Tokens[2], 2, 80)) Base = 1;
        if (N->Opcode == 5 && IsRegister(N->Tokens[1], 0, 2) && IsRegister(N->Tokens[2], 1, 10) && Base == 2) Base = 0;
        if (N->Opcode == 10 && IsRegister(N->Tokens[1], 0, 2) && IsRegister(N->Tokens[3], 2, 82)) Tail = 1;
        char Kind = 0;
        unsigned Registers = 0;
        MadOffset = 0; GateAt = 0;
        if (N->Opcode == 8 && I + 2 < Count && WritesTemporary(N->Tokens[1], 1, 1) && IsRegister(N->Tokens[2], 1, 3) && IsConstant(N->Tokens[3], &K) && !Modifier(N->Tokens[3])) {
            const Instruction *const Max = &List[I + 1], *const Mad = &List[I + 2];
            if (Max->Opcode == 11 && IsRegister(Max->Tokens[1], 0, 1) && Mad->Opcode == 4 && WritesTemporary(Mad->Tokens[1], 2, 7) &&
                IsRegister(Mad->Tokens[2], 2, K + 1) && IsRegister(Mad->Tokens[4], 0, 2)) {
                Kind = 'D'; Registers = 2; MadOffset = (unsigned)(Mad->Tokens - Code) + 1;
            }
        } else if (N->Opcode == 2 && I + 1 < Count && WritesTemporary(N->Tokens[1], 5, 7)) {
            const Instruction *const Dot = &List[I + 1];
            if (IsConstant(N->Tokens[2], &K) && !Modifier(N->Tokens[2]) && IsRegister(N->Tokens[3], 1, 0) && Modifier(N->Tokens[3]) == 1) {   /* point: cK - v0 */
                if (Dot->Opcode == 8 && WritesTemporary(Dot->Tokens[1], 1, 1) && IsRegister(Dot->Tokens[2], 0, 5) && IsRegister(Dot->Tokens[3], 0, 5)) {
                    int Gated = 0;   /* mov r6.xyz, c83.xyz / mul r6.xyz, r6.xyz, c(K+1).w / dp3 r6.w, r6.xyz, r5.xyz / sge r6.w, r6.w, c51.z: lit only on one side of a plane */
                    for (int J = I + 2; J < Count && J <= I + 24; J++) {
                        const Instruction *const M = &List[J];
                        if (M->Opcode == 1 && IsRegister(M->Tokens[1], 0, 6) && IsRegister(M->Tokens[2], 2, 83)) Gated = 1;
                        if (Gated && M->Opcode == 13 && WritesTemporary(M->Tokens[1], 6, 8)) GateAt = (unsigned)(M->Tokens - Code) + 1 + (unsigned)M->Arguments;   /* sge r6.w, r6.w, c51.z: the gate, 0 or 1 */
                        if (M->Opcode == 4 && WritesTemporary(M->Tokens[1], 2, 7) && IsRegister(M->Tokens[2], 2, K + 1) && IsRegister(M->Tokens[4], 0, 2)) { if (!Gated) Kind = 'P'; else if (GateAt && Gates < 8) Kind = 'G'; Registers = 2; MadOffset = (unsigned)(M->Tokens - Code) + 1; break; }
                    }
                }
            } else if (IsRegister(N->Tokens[2], 1, 0) && IsConstant(N->Tokens[3], &K) && Modifier(N->Tokens[3]) == 1) {   /* spot: v0 - cK */
                if (Dot->Opcode == 8 && WritesTemporary(Dot->Tokens[1], 5, 8) && IsRegister(Dot->Tokens[2], 2, K + 1) && IsRegister(Dot->Tokens[3], 0, 5))
                    for (int J = I + 2; J < Count; J++) {
                        const Instruction *const M = &List[J];
                        if (M->Opcode == 4 && WritesTemporary(M->Tokens[1], 2, 7) && IsRegister(M->Tokens[2], 2, K + 2) && IsRegister(M->Tokens[4], 0, 2)) { Kind = 'S'; Registers = 3; break; }
                    }
            }
        }
        if (!Kind) continue;
        if (Kind == 'S') Spots++;
        else {
            if (Kind == 'D') Directionals++; else Points++;
            if (Kind == 'G') GateEnds[Gates++] = GateAt;
            if (PlainLength < 11) { LightSlots[PlainLength] = (int)K; LightMads[PlainLength] = MadOffset; Plain[PlainLength++] = Kind; }
        }
        if (Length < sizeof Order - 1) Order[Length++] = Kind;
        for (unsigned R = 0; R < Registers; R++) if (K + R < 32) Covered |= 1u << (K + R);
    }
    Order[Length] = 0;
    BaseKinds[Base]++;
    TailShaders += Tail;
    if (!Read && !Length) NoLightShaders++;
    const unsigned Stray = Read & ~Covered;
    if (Stray) {
        UnclassifiedShaders++;
        if (StrayDumps < MostStrayDumps && Count <= StrayDumpInstructions) {   /* the short ones, so what they hold is easy to read; same format as [Debug] ShaderDump */
            StrayDumps++;
            Log("[shader] vertex shader #%u (reads c8..c29 outside the recognised light blocks): vs_1_1, %u dwords", Index, CodeLength);
            for (unsigned I = 0; I < CodeLength; I += 8) {
                char Line[128];
                int Used = snprintf(Line, sizeof Line, "[shader]  %04X:", I);
                for (unsigned J = I; J < I + 8 && J < CodeLength; J++) Used += snprintf(Line + Used, sizeof Line - (size_t)Used, " %08lX", (unsigned long)Code[J]);
                Log("%s", Line);
            }
        }
        if (UnclassifiedLines < MostUnclassifiedLines) {
            UnclassifiedLines++;
            unsigned First = 8;
            while (!(Stray & (1u << First))) First++;
            Log("[pixellight] shader #%u reads c8..c29 outside the light blocks it was recognised to have (%s): first c%u, mask %08X", Index, Length ? Order : "none", First, Stray);
        }
    }
    Plain[PlainLength] = 0;
    if (PlainLength && Spots <= 1 && !Stray && Directionals <= 3 && Points <= 8 && PlainLength == Directionals + Points && !strncmp(Plain, "DDD", Directionals) && !strchr(Plain + Directionals, 'D')) {
        F->Lights = (int)PlainLength; F->Points = (int)Points; F->Gates = (int)Gates; F->Spots = (int)Spots;
        for (unsigned G = 0; G < Gates; G++) F->GateEnd[G] = GateEnds[G];
        memcpy(F->Order, Plain, PlainLength + 1);
        for (unsigned L = 0; L < PlainLength; L++) { F->LightSlot[L] = LightSlots[L]; F->LightMad[L] = LightMads[L]; }
    }
    if (!Length) return;
    for (int C = 0; C < ComboCount; C++) if (!strcmp(Combos[C].Key, Order)) { Combos[C].Shaders++; return; }
    if (ComboCount >= MostCombos) { CombosDropped++; return; }
    strcpy(Combos[ComboCount].Key, Order);
    Combos[ComboCount].Shaders = 1;
    Combos[ComboCount].First = Index;
    ComboCount++;
}

static void LogLightCombinations(void) {
    Log("[pixellight]   light blocks recognised in the vertex shaders (order in the shader: D directional, P point, G point lit on one side of a plane only, S spot): base = vertex colour in %u, c80 in %u, other in %u; ends with min c82 in %u; none of c8..c29 read in %u; reading c8..c29 outside a recognised block in %u",
        BaseKinds[0], BaseKinds[1], BaseKinds[2], TailShaders, NoLightShaders, UnclassifiedShaders);
    static unsigned Done[MostCombos];
    memset(Done, 0, sizeof Done);
    for (int Row = 0; Row < ComboCount; Row++) {
        int Best = -1;
        for (int C = 0; C < ComboCount; C++) if (!Done[C] && (Best < 0 || Combos[C].Shaders > Combos[Best].Shaders)) Best = C;
        if (Best < 0) break;
        Done[Best] = 1;
        Log("[pixellight]     %s: %u shaders (the first is #%u)", Combos[Best].Key, Combos[Best].Shaders, Combos[Best].First);
    }
    if (CombosDropped) Log("[pixellight]     %u shaders with other combinations not listed", CombosDropped);
}

static void AnalyseShader(const DWORD *Code, Found *Result) {
    static Instruction List[MostInstructions];
    ShadersSeen++;
    memset(Result, 0, sizeof *Result);
    const int Count = Split(Code, List, &Result->Length);
    if (Count < 0) { NotUnderstood++; return; }
    ClassifyLights(Code, Result->Length, List, Count, ShadersSeen - 1, Result);
    int Blocks = 0, FirstSlot = -1, FirstStart = -1, FirstEnd = -1, ReadsC30 = 0, Real = 0, HighestTexture = -1;
    for (int I = 0; I < Count; I++) {
        const Instruction *const N = &List[I];
        if (N->Opcode != 31) Real++;
        if (N->Opcode == 31) continue;
        if (N->Opcode == 20 && IsRegister(N->Tokens[1], 0, 0) && IsRegister(N->Tokens[2], 1, 0) && IsRegister(N->Tokens[3], 2, 0)) Result->PlainTransform = 1;   /* m4x4 r0, v0, c0 */
        for (int A = 0; A < N->Arguments; A++) if (IsRegister(N->Tokens[1 + A], 0, 11)) Result->UsesR11 = 1;
        if (N->Arguments >= 1 && RegisterType(N->Tokens[1]) == 6 && (int)RegisterNumber(N->Tokens[1]) > HighestTexture)
            HighestTexture = (int)RegisterNumber(N->Tokens[1]);
        for (int A = 1; A < N->Arguments; A++) if (IsRegister(N->Tokens[1 + A], 2, 30)) ReadsC30 = 1;
        /* add r5.xyz, v0.xyz, -cK.xyz  then  dp3 r5.w, c(K+1).xyz, r5.xyz */
        if (N->Opcode != 2 || I + 1 >= Count || !IsRegister(N->Tokens[1], 0, 5) || ((N->Tokens[1] >> 16) & 0xF) != 7) continue;
        if (!IsRegister(N->Tokens[2], 1, 0) || RegisterType(N->Tokens[3]) != 2 || ((N->Tokens[3] >> 24) & 0xF) != 1) continue;
        const unsigned K = RegisterNumber(N->Tokens[3]);
        const Instruction *const D = &List[I + 1];
        if (D->Opcode != 8 || !IsRegister(D->Tokens[1], 0, 5) || ((D->Tokens[1] >> 16) & 0xF) != 8) continue;
        if (!IsRegister(D->Tokens[2], 2, K + 1) || !IsRegister(D->Tokens[3], 0, 5)) continue;
        int End = -1;   /* mad r2.xyz, c(K+2).xyz, r6.z, r2.xyz */
        for (int J = I + 2; J < Count; J++) {
            const Instruction *const M = &List[J];
            if (M->Opcode == 4 && IsRegister(M->Tokens[1], 0, 2) && ((M->Tokens[1] >> 16) & 0xF) == 7 && IsRegister(M->Tokens[2], 2, K + 2) &&
                IsRegister(M->Tokens[3], 0, 6) && ((M->Tokens[3] >> 16) & 0xFF) == 0xAA && IsRegister(M->Tokens[4], 0, 2)) { End = J; break; }
        }
        if (End < 0) continue;
        if (!Blocks) {
            FirstSlot = (int)K; FirstStart = I; FirstEnd = End; Result->End = List[End].Tokens; Result->Slot = (int)K;
            for (int J = I + 2; J < End; J++) {   /* min r6.z, r6.z, c30.z: the ceiling Ties That Bind puts on the light */
                const Instruction *const M = &List[J];
                if (M->Opcode == 10 && IsRegister(M->Tokens[1], 0, 6) && ((M->Tokens[1] >> 16) & 0xF) == 4 && IsRegister(M->Tokens[3], 2, 30)) Result->Cap = 1;
            }
        }
        Blocks++;
    }
    Result->HighestTexture = HighestTexture; Result->Real = (unsigned)Real; Result->Fits = Real + 2 <= VertexLimit;
    if (!Blocks) { if (ReadsC30) ReadC30NoBlock++; return; }
    WithBlock++;
    if (Blocks > 1) WithTwoBlocks++;
    if (FirstSlot >= 0 && FirstSlot < 16) SlotCount[FirstSlot]++;
    const int Fits = Real + 2 <= VertexLimit;
    if (!Fits) NoRoom++;
    Result->Blocks = Blocks; Result->Fits = Fits; Result->HighestTexture = HighestTexture; Result->Real = (unsigned)Real;
    if (SpotLines < MostSpotLines) {
        SpotLines++;
        Log("[pixellight] shader #%u has %d spot block(s): first at c%d, instructions %d to %d of %d; texture coordinate outputs up to oT%d; %s",
            ShadersSeen - 1, Blocks, FirstSlot, FirstStart, FirstEnd, Real, HighestTexture < 0 ? 0 : HighestTexture,
            Fits ? "room for oT1 and oT2 (2 more instructions fit in 128)" : "NO room for 2 more instructions");
    }
}

/* The shader with the spot block's light removed (mode 1) and the object-space position and normal sent to oT1 and oT2. */
static unsigned Rewrite(const DWORD *Code, const Found *F, DWORD *Out) {
    const unsigned Body = F->Length - 1;   /* everything before the end token */
    memcpy(Out, Code, Body * sizeof(DWORD));
    /* vs_1_1 lets an instruction read one constant register only, so the light's mad is not given c51.z (it already reads
     * c(K+2)): it writes r11, which nothing reads, and r2, the vertex colour, keeps what it had. */
    if (SpotRewriteMode == 1 || SpotRewriteMode == 3) Out[(F->End - Code) + 1] = (Out[(F->End - Code) + 1] & ~0x7FFu) | 11;
    static const DWORD Outputs[6] = { 0x00000001, 0xE0070001, 0x90E40000,    /* mov oT1.xyz, v0 */
                                      0x00000001, 0xE0070002, 0x90E40003 };  /* mov oT2.xyz, v3 */
    memcpy(Out + Body, Outputs, sizeof Outputs);
    Out[Body + 6] = 0x0000FFFF;
    return Body + 7;
}

/* A shader whose only lights are directional (0.6.48h): the light's mad writes r11 in place of r2 (as the spot's does), and the object-space normal goes
 * out in oT1 for the pixel shader. The game's own shader is kept; this one is a second shader, set in its place for the draws that can have the
 * pixel shader (the others keep the light in the vertex colour). */
/* Work (Body dwords, the shader without its end token) copied to Out with the gates of the G lights sent out after their sge; returns how many dwords were written. */
static unsigned PutGates(const DWORD *Work, unsigned Body, const Found *F, DWORD *Out) {
    unsigned N = 0, From = 0;
    for (int G = 0; G < F->Gates; G++) {
        const unsigned At = F->GateEnd[G];
        memcpy(Out + N, Work + From, (At - From) * sizeof(DWORD)); N += At - From; From = At;
        Out[N++] = 0x00000001;                                                                                            /* mov oT3.c, r6.w  or  mov oD1.c, r6.w */
        Out[N++] = G < 4 ? 0xE0000003u | ((1u << G) << 16) : 0xD0000001u | ((1u << (G - 4)) << 16);
        Out[N++] = 0x80FF0006;
    }
    memcpy(Out + N, Work + From, (Body - From) * sizeof(DWORD));
    return N + Body - From;
}

/* 0.6.48o: a shader with a spot and other lights (D, P, G): every light leaves r2 (the spot's mad and the others' write r11), the gates go out as above, the position in oT1 and the
 * normal in oT2 as the flashlight's pixel shader has them. The game's shader stays the one set for the draws this is not used on. */
static unsigned RewriteSpotLights(const DWORD *Code, const Found *F, DWORD *Out) {
    static DWORD Work[4096];
    const unsigned Body = F->Length - 1;
    memcpy(Work, Code, Body * sizeof(DWORD));
    Work[(F->End - Code) + 1] = (Work[(F->End - Code) + 1] & ~0x7FFu) | 11;
    for (int I = 0; I < F->Lights; I++) Work[F->LightMad[I]] = (Work[F->LightMad[I]] & ~0x7FFu) | 11;
    unsigned N = PutGates(Work, Body, F, Out);
    static const DWORD Outputs[6] = { 0x00000001, 0xE0070001, 0x90E40000, 0x00000001, 0xE0070002, 0x90E40003 };   /* mov oT1.xyz, v0 / mov oT2.xyz, v3 */
    memcpy(Out + N, Outputs, sizeof Outputs); N += 6;
    Out[N++] = 0x0000FFFF;
    return N;
}

static unsigned RewriteDirectional(const DWORD *Code, const Found *F, DWORD *Out) {
    static DWORD Work[4096];
    const unsigned Body = F->Length - 1;
    memcpy(Work, Code, Body * sizeof(DWORD));
    for (int I = 0; I < F->Lights; I++) Work[F->LightMad[I]] = (Work[F->LightMad[I]] & ~0x7FFu) | 11;
    /* 0.6.48n: the game's sge makes a G light's gate for each vertex (0 or 1) and the triangle blends it, so the light fades out over the triangle. Worked out for each
     * pixel it is a hard edge. So the gate goes out too, after its sge: gates 0 to 3 in oT3.xyzw, 4 to 7 in oD1.xyzw, and the pixel shader multiplies by them. */
    unsigned N = PutGates(Work, Body, F, Out);
    static const DWORD Normal[3] = { 0x00000001, 0xE0070001, 0x90E40003 };     /* mov oT1.xyz, v3 */
    static const DWORD Position[3] = { 0x00000001, 0xE0070002, 0x90E40000 };   /* mov oT2.xyz, v0: the point lights need where the pixel is */
    memcpy(Out + N, Normal, sizeof Normal); N += 3;
    if (F->Points) { memcpy(Out + N, Position, sizeof Position); N += 3; }
    Out[N++] = 0x0000FFFF;
    return N;
}

/* ================================================================ The pixel path */
enum { SlotCreateTexture = 23, SlotSetTexture = 65, SlotSetTextureStageState = 67, SlotDrawPrimitive = 81, SlotDrawIndexedPrimitive = 82, SlotSetVertexShader = 92,
       SlotSetVertexShaderConstantF = 94, SlotSetPixelShader = 107, SlotSetPixelShaderConstantF = 109, TableSize = 4096, Stages = 4,
       ConstantsKept = 96, MostFallbackLines = 8, ReasonCount = 8 };
typedef HRESULT (STDMETHODCALLTYPE *SetVertexConstantType)(void *, UINT, const float *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *SetPixelConstantType)(void *, UINT, const float *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *SetShaderType)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *SetStageType)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *SetTextureType)(void *, DWORD, void *);
typedef HRESULT (STDMETHODCALLTYPE *DrawType)(void *, DWORD, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIndexedType)(void *, DWORD, INT, UINT, UINT, UINT, UINT);

typedef struct { void *Shader; int Slot, Cap, PlainTransform, Rewritten; int Kind, Lights, Points, LightSlot[11]; void *Variant, *Pixel; int Plain; } SpotShader;   /* Rewritten 0: only kept so the shadow map can record its draws; Kind 0 spot, 1 directional only (Variant: the shader with the light left out), -1 neither */
static SpotShader SpotShaders[TableSize];
static float ReachScale = 1.0f, BrightnessScale = 1.0f;   /* 0.6.61l: [AdvancedVideo] fFlashlightLength and fFlashlightRadius, live in the window */
float RiotFlashlightReachScale(void) { return ReachScale; }
static const SpotShader *CurrentSpot;       /* the vertex shader the game has set, when it is one with a spot block we rewrote */
static const SpotShader *CurrentDirectional; /* ... or one whose only lights are directional (0.6.48h) */
static const SpotShader *CurrentProjection;  /* 0.6.51e: ... or a projected-light vertex shader of Ties That Bind (Kind 2): position through c4, c5 and c6 */
static int DirectionalMode;                 /* [AdvancedVideo] PerPixelLightning (was LightsPerPixel) */
static int LightDebug;                      /* [Debug] LightDebug: 0 as the game, 1 only the vertex colour (no lights), 2 only the lights (no vertex colour) */
static unsigned FactorDraws, PointDraws, LightPixelShaders, LightPixelRefused;
enum { MostLightPixels = 512 };
static struct { char Order[12]; void *Pixel; } LightPixels[MostLightPixels];
static int LightPixelCount;

/* The pixel shader for this list of lights, made the first time a vertex shader has it. NULL when it could not be made (the draws then keep the game's shader and its light). */
static void *LightPixelFor(void *Device, const char *Order) {
    for (int I = 0; I < LightPixelCount; I++) if (!strcmp(LightPixels[I].Order, Order)) return LightPixels[I].Pixel;
    if (LightPixelCount >= MostLightPixels) return NULL;
    static unsigned long Tokens[2048];
    const unsigned Length = RiotLightShaderBuild(Order, Tokens, 2048);
    void *Pixel = NULL;
    HRESULT Answer = 0x80004005;
    if (Length) {
        IDirect3DPixelShader9 *Made = NULL;
        Answer = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, (const DWORD *)Tokens, &Made);
        if (SUCCEEDED(Answer) && Made) Pixel = Made;
    }
    strcpy(LightPixels[LightPixelCount].Order, Order);
    LightPixels[LightPixelCount++].Pixel = Pixel;
    RiotHitchNotePixelShader();
    if (Pixel) LightPixelShaders++; else LightPixelRefused++;
    if (!Pixel || LightPixelCount <= 6) Log("[pixellight] the pixel shader for the lights %s (ps_2_x, %u dwords): %s (0x%08lX)", Order, Length, Pixel ? "taken" : "NOT MADE; its draws keep the vertex light", (unsigned long)Answer);
    return Pixel;
}
/* 0.6.48o: the flashlight's pixel shader (the one the game's filter choice made: plain, smooth or soft) with the lights of a vertex shader that has a spot among them put in:
 * after its `add r5, r5, v0` (the colour so far: the vertex colour and the spot) come the lights of Order, each added to r5 per pixel, and then the shader's own ceiling. Same
 * result as one ceiling over the sum (min(min(a, c) + d, c) = min(a + d, c) for d >= 0). The lights' constants start at c16 (the flashlight shader has c0 to c13, the cone c14 and c15). */
enum { SpotLightsBase = 16, MostSpotLightPixels = 512, MostSpotLightList = 7 };   /* c0 to c13 the flashlight's, c14 and c15 the cone's, the lights from c16: 16 + 2 * 7 + 1 = 31 of 32 */
static const unsigned long *SpotBaseCode;
static unsigned SpotBaseDwords;
static struct { char Order[12]; void *Pixel; } SpotLightPixels[MostSpotLightPixels];
static int SpotLightPixelCount;
static unsigned SpotLightShaders, SpotLightRefused, SpotLightDraws, SpotLightLines;

/* 0.6.48q [AdvancedVideo] FlashlightCone: the cone closes when a wall is near the flashlight. The depth map's centre texel (the map is seen along the flashlight's axis) holds the distance to the
 * first surface on the axis, over the reach. Two pieces go into the flashlight's pixel shader: after `mov r11, c1` the centre is read and turned into a width w = NearWidth + (1 - NearWidth) *
 * saturate((distance / reach - Near) / (Far - Near)), Near and Far being fractions of the reach (0.6.48t), and r8.z = w * w (r8.z is free); before `mul r4.x, r4.x, r3.w` the 1 / radial^2 of the cone is multiplied by r8.z, which is the tangent of the
 * cone's angle times w. c14 = (1 / (Far - Near), -Near / (Far - Near), NearWidth, 1 - NearWidth); where there is no map (c11.x = 0) the draw gets (0, 1, ..., ...), which is w = 1. */
static int ConeWall;
static float ConeNear, ConeFar, ConeMinWidth;
static unsigned long ConeCode[1024];
static unsigned ConeDwords;

static unsigned MakeCone(const unsigned long *Base, unsigned Dwords) {
    static const unsigned long After[3] = { 0x02000001, 0x800F000B, 0xA0E40001 };               /* mov r11, c1 */
    static const unsigned long Before[4] = { 0x03000005, 0x80010004, 0x80000004, 0x80FF0003 };   /* mul r4.x, r4.x, r3.w */
    static const char *const First = "mov r1.xy, c10.xx\ntexld r1, r1, s15\nmad r1.x, r1.x, c14.x, c14.y\nmax r1.x, r1.x, c6.y\nmin r1.x, r1.x, c4.w\nmad r1.x, r1.x, c14.w, c14.z\nmul r8.z, r1.x, r1.x\n";
    static const char *const Second = "mul r3.w, r3.w, r8.z\n";
    unsigned long A[64], B[16];
    unsigned NA = RiotLightShaderAssemble(First, A, 64), NB = RiotLightShaderAssemble(Second, B, 16), AtA = 0, AtB = 0, HitsA = 0, HitsB = 0;
    if (!NA || !NB) return 0;
    NA--; NB--;   /* the end tokens */
    for (unsigned T = 1; T + 4 <= Dwords; T++) {
        if (!memcmp(Base + T, After, sizeof After)) { AtA = T + 3; HitsA++; }
        if (!memcmp(Base + T, Before, sizeof Before)) { AtB = T; HitsB++; }
    }
    if (HitsA != 1 || HitsB != 1 || AtA > AtB || Dwords + NA + NB + 1 > sizeof ConeCode / sizeof ConeCode[0]) return 0;
    unsigned N = 0;
    ConeCode[N++] = 0xFFFF0201ul;
    memcpy(ConeCode + N, Base + 1, (AtA - 1) * sizeof(unsigned long)); N += AtA - 1;
    memcpy(ConeCode + N, A, NA * sizeof(unsigned long)); N += NA;
    memcpy(ConeCode + N, Base + AtA, (AtB - AtA) * sizeof(unsigned long)); N += AtB - AtA;
    memcpy(ConeCode + N, B, NB * sizeof(unsigned long)); N += NB;
    memcpy(ConeCode + N, Base + AtB, (Dwords - AtB) * sizeof(unsigned long)); N += Dwords - AtB;
    return N;
}

static void *SpotLightPixelFor(void *Device, const char *Order) {
    for (int I = 0; I < SpotLightPixelCount; I++) if (!strcmp(SpotLightPixels[I].Order, Order)) return SpotLightPixels[I].Pixel;
    if (SpotLightPixelCount >= MostSpotLightPixels || !SpotBaseCode || strlen(Order) > MostSpotLightList) {
        static int Said;
        if (!Said++) Log("[pixellight] the flashlight pixel shader for the lights %s was not made: %s", Order, SpotLightPixelCount >= MostSpotLightPixels ? "the table of lists is full" : !SpotBaseCode ? "no flashlight shader" : "too many lights");
        return NULL;
    }
    static unsigned long Fragment[1024], Spliced[4096];
    unsigned long Dcl[8];
    unsigned DclCount = 0;
    const unsigned Body = RiotLightShaderFragment(Order, SpotLightsBase, Dcl, &DclCount, Fragment, 1024);
    void *Pixel = NULL;
    HRESULT Answer = 0x80004005;
    unsigned Length = 0;
    if (Body) {
        static const unsigned long AddSpot[4] = { 0x03000002, 0x800F0005, 0x80E40005, 0x90E40000 };   /* add r5, r5, v0 */
        unsigned DclEnd = 1, At = 0, Hits = 0;
        while ((SpotBaseCode[DclEnd] & 0xFFFF) == 0x1F) DclEnd += 3;
        for (unsigned T = DclEnd; T + 4 <= SpotBaseDwords; T++) if (!memcmp(SpotBaseCode + T, AddSpot, sizeof AddSpot)) { At = T; Hits++; }
        if (Hits == 1 && SpotBaseDwords + DclCount + Body + 8 <= 4096) {
            Spliced[Length++] = 0xFFFF0201ul;   /* ps_2_x: the lights need more instructions than ps_2_0 has */
            memcpy(Spliced + Length, SpotBaseCode + 1, (DclEnd - 1) * sizeof(unsigned long)); Length += DclEnd - 1;
            memcpy(Spliced + Length, Dcl, DclCount * sizeof(unsigned long)); Length += DclCount;
            memcpy(Spliced + Length, SpotBaseCode + DclEnd, (At + 4 - DclEnd) * sizeof(unsigned long)); Length += At + 4 - DclEnd;
            memcpy(Spliced + Length, Fragment, Body * sizeof(unsigned long)); Length += Body;
            memcpy(Spliced + Length, SpotBaseCode + At + 4, (SpotBaseDwords - At - 4) * sizeof(unsigned long)); Length += SpotBaseDwords - At - 4;
            IDirect3DPixelShader9 *Made = NULL;
            Answer = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, (const DWORD *)Spliced, &Made);
            if (SUCCEEDED(Answer) && Made) Pixel = Made;
        }
    }
    strcpy(SpotLightPixels[SpotLightPixelCount].Order, Order);
    SpotLightPixels[SpotLightPixelCount++].Pixel = Pixel;
    if (!Pixel || SpotLightPixelCount <= 6) Log("[pixellight] the flashlight pixel shader with the lights %s (%u dwords): %s (0x%08lX)", Order, Length, Pixel ? "taken" : "NOT MADE; its draws keep the vertex light", (unsigned long)Answer);
    return Pixel;
}
static unsigned DirectionalShaders, DirectionalRefused, DirectionalLines, DirectionalDraws, DirectionalFallbacks, DirectionalReasons[ReasonCount];
static void *GamePixel, *OurPixel, *StageZeroTexture;
static float Constants[ConstantsKept][4];
static DWORD Stage[Stages][32];
static unsigned PixelDraws, Fallbacks, Reasons[ReasonCount], FallbackLines;
static SetVertexConstantType OriginalSetVertexConstant;
static SetPixelConstantType OriginalSetPixelConstant;
static SetShaderType OriginalSetVertexShader, OriginalSetPixelShader;
static SetStageType OriginalSetStage;
static SetTextureType OriginalSetTexture;
static DrawType OriginalDraw;
static DrawIndexedType OriginalDrawIndexed;

static const char *const ReasonName[ReasonCount] = { "the game has a pixel shader set", "no texture on stage 0", "stage 0 colour is not texture * diffuse",
    "stage 0 alpha is not one of the three handled", "stage 1 is not off or current + current", "stage 1 alpha is not off", "stage 2 is on",
    "texture coordinates are not plain" };

static void StageDefaults(void) {
    memset(Stage, 0, sizeof Stage);
    Stage[0][1] = 4; Stage[0][2] = 2; Stage[0][3] = 1; Stage[0][4] = 2; Stage[0][5] = 2; Stage[0][6] = 1;
    for (int I = 1; I < Stages; I++) { Stage[I][1] = 1; Stage[I][4] = 1; Stage[I][11] = (DWORD)I; }
    StageZeroTexture = NULL;
}

static SpotShader *NewEntry(void *Shader) {   /* the entry of this pointer when the game made a shader at the same address before, else a free one */
    unsigned H = (unsigned)(((size_t)Shader >> 4) * 2654435761u) & (TableSize - 1);
    for (int N = 0; N < TableSize; N++, H = (H + 1) & (TableSize - 1))
        if (!SpotShaders[H].Shader || SpotShaders[H].Shader == Shader) { memset(&SpotShaders[H], 0, sizeof SpotShaders[H]); SpotShaders[H].Shader = Shader; return &SpotShaders[H]; }
    return NULL;
}

static void AddSpotShader(void *Shader, int Slot, int Cap, int PlainTransform, int Rewritten) {
    SpotShader *const E = NewEntry(Shader);
    if (E) { E->Slot = Slot; E->Cap = Cap; E->PlainTransform = PlainTransform; E->Rewritten = Rewritten; }
}

static void AddDirectionalShader(void *Shader, void *Variant, void *Pixel, const Found *F) {
    SpotShader *const E = NewEntry(Shader);
    if (!E) return;
    E->Kind = 1; E->Variant = Variant; E->Pixel = Pixel; E->Lights = F->Lights; E->Points = F->Points; E->Plain = F->PlainTransform;   /* Plain: 0.6.70b, for the Fresnel test (PlainTransform stays 0 here: the glow code reads it) */
    for (int I = 0; I < F->Lights; I++) E->LightSlot[I] = F->LightSlot[I];
}

static void ForgetShader(void *Shader);   /* below FindSpotShader */

static const SpotShader *FindSpotShader(void *Shader) {
    unsigned H = (unsigned)(((size_t)Shader >> 4) * 2654435761u) & (TableSize - 1);
    for (int N = 0; N < TableSize && SpotShaders[H].Shader; N++, H = (H + 1) & (TableSize - 1))
        if (SpotShaders[H].Shader == Shader) return &SpotShaders[H];
    return NULL;
}

static void ForgetShader(void *Shader) {   /* a new shader at the address of an old one of ours: the old entry no longer says anything */
    SpotShader *const E = (SpotShader *)FindSpotShader(Shader);
    if (E) E->Kind = -1;
}

static void AddSpotLights(void *Shader, void *Variant, void *Pixel, const Found *F) {   /* 0.6.48o: the spot's entry also has the variant with the other lights per pixel */
    SpotShader *const E = (SpotShader *)FindSpotShader(Shader);
    if (!E) return;
    E->Variant = Variant; E->Pixel = Pixel; E->Lights = F->Lights; E->Points = F->Points;
    for (int I = 0; I < F->Lights; I++) E->LightSlot[I] = F->LightSlot[I];
}

static HRESULT STDMETHODCALLTYPE WatchedSetVertexConstant(void *Self, UINT Start, const float *Data, UINT Count) {
    if (RiotFlashlightShadowBusy()) return OriginalSetVertexConstant(Self, Start, Data, Count);
    if (Data && Start < ConstantsKept) memcpy(Constants[Start], Data, sizeof(float) * 4 * (Start + Count > ConstantsKept ? ConstantsKept - Start : Count));
    return OriginalSetVertexConstant(Self, Start, Data, Count);
}

static void *SurveyShader;   /* 0.6.51a: the vertex shader the game has set (NULL: the fixed pipeline) */

static HRESULT STDMETHODCALLTYPE WatchedSetVertexShader(void *Self, void *Shader) {
    if (RiotFlashlightShadowBusy()) return OriginalSetVertexShader(Self, Shader);
    SurveyShader = Shader;
    const SpotShader *const E = Shader ? FindSpotShader(Shader) : NULL;
    CurrentSpot = E && E->Kind == 0 ? E : NULL;
    CurrentDirectional = E && E->Kind == 1 ? E : NULL;
    CurrentProjection = E && E->Kind == 2 ? E : NULL;
    return OriginalSetVertexShader(Self, Shader);
}

static HRESULT STDMETHODCALLTYPE WatchedSetPixelShader(void *Self, void *Shader) {
    if (RiotFlashlightShadowBusy()) return OriginalSetPixelShader(Self, Shader);
    GamePixel = Shader;
    return OriginalSetPixelShader(Self, Shader);
}

static HRESULT STDMETHODCALLTYPE WatchedSetStage(void *Self, DWORD Index, DWORD Type, DWORD Value) {
    if (RiotFlashlightShadowBusy()) return OriginalSetStage(Self, Index, Type, Value);
    if (Index < Stages && Type < 32) Stage[Index][Type] = Value;
    return OriginalSetStage(Self, Index, Type, Value);
}

static HRESULT STDMETHODCALLTYPE WatchedSetTexture(void *Self, DWORD Index, void *Texture) {
    if (RiotFlashlightShadowBusy()) return OriginalSetTexture(Self, Index, Texture);
    if (Index == 0) StageZeroTexture = Texture;
    return OriginalSetTexture(Self, Index, Texture);
}


/* 0.6.70l: which Direct3D texture belongs to which package of the game. The texture reader (RiotTexture) knows the id of the texture it is reading; a texture that Direct3D makes while the
 * reader runs on the same thread is that one. [AdvancedVideo] sFresnelPackages lists the packages the rim light is drawn on (10 = NPCs in The Suffering; empty or "all" = every draw). */
enum { TextureMapSize = 32768 };
typedef struct { void *volatile Texture; volatile DWORD Id; } TextureMapEntry;
static TextureMapEntry TextureMap[TextureMapSize];
typedef HRESULT (STDMETHODCALLTYPE *CreateTextureType)(void *, UINT, UINT, UINT, DWORD, DWORD, DWORD, void **, void *);
static CreateTextureType OriginalCreateTexture;
static unsigned long long FresnelPackageMask;   /* bit n: package n; 0 = every package */
static char FresnelPackageText[64];
static volatile LONG TexturesInReader, TexturesOutside, TexturesLogged;
static unsigned FresnelByPackage[65], FresnelPackageRefused, FresnelPackageAllowed, FresnelPackageLines;   /* [64] = no package known for the stage-0 texture */

static void TextureMapSet(void *Texture, DWORD Id) {
    unsigned Slot = (unsigned)(((size_t)Texture >> 4) * 2654435761u) % TextureMapSize;
    for (unsigned Step = 0; Step < 64; Step++, Slot = (Slot + 1) % TextureMapSize) {
        if (TextureMap[Slot].Texture == Texture) { TextureMap[Slot].Id = Id; return; }
        if (!TextureMap[Slot].Texture) { TextureMap[Slot].Id = Id; TextureMap[Slot].Texture = Texture; return; }
    }
    TextureMap[Slot].Id = Id; TextureMap[Slot].Texture = Texture;   /* crowded: the last slot of the run is given up */
}

static DWORD TextureMapGet(void *Texture) {
    if (!Texture) return 0;
    unsigned Slot = (unsigned)(((size_t)Texture >> 4) * 2654435761u) % TextureMapSize;
    for (unsigned Step = 0; Step < 64; Step++, Slot = (Slot + 1) % TextureMapSize) {
        if (TextureMap[Slot].Texture == Texture) return TextureMap[Slot].Id;
        if (!TextureMap[Slot].Texture) return 0;
    }
    return 0;
}

/* 0.6.70w: the resource a texture was made from (package << 16 | resource), 0 when it is not known (made outside the game's reader, or the pixel path is off). The water reflection uses it. */
unsigned long RiotTextureIdOf(void *Texture) { return (unsigned long)TextureMapGet(Texture); }

static HRESULT STDMETHODCALLTYPE WatchedCreateTexture(void *Self, UINT Width, UINT Height, UINT Levels, DWORD Usage, DWORD Format, DWORD Pool, void **Texture, void *Shared) {
    const HRESULT Result = OriginalCreateTexture(Self, Width, Height, Levels, Usage, Format, Pool, Texture, Shared);
    if (FAILED(Result) || !Texture || !*Texture) return Result;
    const unsigned long Id = RiotTextureReadingId();
    if (Id) {
        InterlockedIncrement(&TexturesInReader);
        TextureMapSet(*Texture, (DWORD)Id);
        if (InterlockedIncrement(&TexturesLogged) <= 4) Log("[fresnel] texture %p (%ux%u, %u levels, format %lu, pool %lu) was made while the game's reader read %lu_%04lX", *Texture, Width, Height, Levels, (unsigned long)Format, (unsigned long)Pool, Id >> 16, Id & 0xFFFF);
    } else {
        InterlockedIncrement(&TexturesOutside);
        if (TextureMapGet(*Texture)) TextureMapSet(*Texture, 0);   /* the address is another texture's now */
    }
    return Result;
}

static unsigned long long ParsePackages(const char *Text) {
    unsigned long long Mask = 0;
    for (const char *P = Text; *P; ) {
        if (*P >= '0' && *P <= '9') {
            unsigned long Number = 0;
            while (*P >= '0' && *P <= '9') Number = Number * 10 + (unsigned long)(*P++ - '0');
            if (Number < 64) Mask |= 1ull << Number;
        } else P++;
    }
    return Mask;
}

/* Puts our pixel shader and its constants in when the draw is a flashlight draw the shader can reproduce; returns 1 then. */
/* [Debug] ShadowProbe = 1: for the first draws of some frames, writes the flashlight's position and a point one metre ahead of it in clip space
 * (the matrix c0 to c3 of the draw times the light's position given in the object's own space). The light is one and the same in the world, so
 * every draw of the frame must give the same clip-space vectors; if it does, the matrices are plain world x view x projection and a shadow pass
 * can be built in clip space with one constant matrix. A measurement, nothing is drawn differently. */
static int ShadowProbe;
static unsigned ProbeTotal, ProbeSame, ProbeDifferent, ProbeDifferentLines, ProbeClipSame;
static float ProbeFirst[3], ProbeFirstClip[3];
static void ProbeDraw(const SpotShader *E) {
    static unsigned Lines, Frame = ~0u;
    if (Frames % 300 != 5) return;
    {   /* every draw of the frame: is the light given in the same coordinates as in the first draw (object space = world space)? and does
         * the draw's matrix still put it at the same place on the screen (clip space)? */
        const float *const At = Constants[E->Slot];
        float Clip[4];
        for (int R = 0; R < 4; R++) Clip[R] = Constants[R][0] * At[0] + Constants[R][1] * At[1] + Constants[R][2] * At[2] + Constants[R][3];
        const float Ndc[3] = { Clip[0] / Clip[3], Clip[1] / Clip[3], Clip[2] / Clip[3] };
        if (!ProbeTotal) { ProbeFirst[0] = At[0]; ProbeFirst[1] = At[1]; ProbeFirst[2] = At[2]; ProbeFirstClip[0] = Ndc[0]; ProbeFirstClip[1] = Ndc[1]; ProbeFirstClip[2] = Ndc[2]; }
        ProbeTotal++;
        const float Gap = fabsf(At[0] - ProbeFirst[0]) + fabsf(At[1] - ProbeFirst[1]) + fabsf(At[2] - ProbeFirst[2]);
        const int ClipAgrees = fabsf(Ndc[0] - ProbeFirstClip[0]) + fabsf(Ndc[1] - ProbeFirstClip[1]) + fabsf(Ndc[2] - ProbeFirstClip[2]) < 0.002f;
        if (ClipAgrees) ProbeClipSame++;
        if (Gap < 1.0f) ProbeSame++;
        else {
            ProbeDifferent++;
            if (ProbeDifferentLines < 8) {
                ProbeDifferentLines++;
                Log("[shadowprobe]   draw %u has the light elsewhere: spot at c%d, object-space light (%.0f %.0f %.0f), light on screen ndc (%.4f %.4f %.4f, w %.1f) %s", ProbeTotal, E->Slot,
                    At[0], At[1], At[2], Ndc[0], Ndc[1], Ndc[2], Clip[3], ClipAgrees ? "(same as the first draw's)" : "(NOT the same as the first draw's)");
            }
        }
    }
    if (Lines >= 120) return;
    static unsigned InFrame;
    if (Frame != Frames) { Frame = Frames; InFrame = 0; }
    if (InFrame++ >= 20) return;
    Lines++;
    const float *const Pos = Constants[E->Slot], *const Dir = Constants[E->Slot + 1];
    float P[4] = { Pos[0], Pos[1], Pos[2], 1.0f }, Q[4] = { Pos[0] + Dir[0] * 4096.0f, Pos[1] + Dir[1] * 4096.0f, Pos[2] + Dir[2] * 4096.0f, 1.0f };
    float A[4], B[4];
    for (int R = 0; R < 4; R++) {
        A[R] = Constants[R][0] * P[0] + Constants[R][1] * P[1] + Constants[R][2] * P[2] + Constants[R][3];
        B[R] = Constants[R][0] * Q[0] + Constants[R][1] * Q[1] + Constants[R][2] * Q[2] + Constants[R][3];
    }
    Log("[shadowprobe] frame %u draw %u, spot at c%d: light clip (%.2f %.2f %.2f %.2f) ndc (%.4f %.4f %.4f); 1 m ahead clip (%.2f %.2f %.2f %.2f) ndc (%.4f %.4f %.4f); object-space light (%.0f %.0f %.0f) dir (%.4f %.4f %.4f)",
        Frames, InFrame, E->Slot, A[0], A[1], A[2], A[3], A[0] / A[3], A[1] / A[3], A[2] / A[3], B[0], B[1], B[2], B[3], B[0] / B[3], B[1] / B[3], B[2] / B[3],
        Pos[0], Pos[1], Pos[2], Dir[0], Dir[1], Dir[2]);
    Log("[shadowprobe]   c0..c3: %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f", Constants[0][0], Constants[0][1], Constants[0][2],
        Constants[0][3], Constants[1][0], Constants[1][1], Constants[1][2], Constants[1][3], Constants[2][0], Constants[2][1], Constants[2][2], Constants[2][3],
        Constants[3][0], Constants[3][1], Constants[3][2], Constants[3][3]);
}

/* The game's pixel stages as the pixel shaders reproduce them: the reason (an index of ReasonName) when they are not, else -1 and what the shader needs. */
static int CheckStages(float *Gain, float *UseTexture, float *UseDiffuse, int *UseFactor) {   /* UseFactor NULL: texture * texture factor alpha is not reproduced (the flashlight's shader does not) */
    int Reason = -1;
    *Gain = 1.0f; *UseTexture = 1.0f; *UseDiffuse = 1.0f;
    if (UseFactor) *UseFactor = 0;
    const DWORD *const S0 = Stage[0], *const S1 = Stage[1];
    if (GamePixel) Reason = 0;
    else if (!StageZeroTexture) Reason = 1;
    else if (S0[1] != 4 || S0[2] != 2 || (S0[3] != 0 && S0[3] != 1)) Reason = 2;   /* diffuse, or CURRENT, which is the diffuse in stage 0 (0.6.48n) */
    else if (S0[4] == 4 && S0[5] == 2 && (S0[6] == 0 || S0[6] == 1)) { *UseTexture = 1.0f; *UseDiffuse = 1.0f; }
    else if (S0[4] == 3 && (S0[6] == 0 || S0[6] == 1)) { *UseTexture = 0.0f; *UseDiffuse = 1.0f; }
    else if (S0[4] == 2 && S0[5] == 2) { *UseTexture = 1.0f; *UseDiffuse = 0.0f; }
    else if (UseFactor && S0[4] == 4 && S0[5] == 2 && S0[6] == 3) { *UseTexture = 1.0f; *UseDiffuse = 0.0f; *UseFactor = 1; }   /* alpha = texture * the texture factor's alpha (0.6.48m) */
    else Reason = 3;
    if (Reason < 0) {
        if (S1[1] == 7 && S1[2] == 1 && S1[3] == 1) { *Gain = 2.0f; if (S1[4] != 1) Reason = 5; }
        else if (S1[1] != 1) Reason = 4;
    }
    if (Reason < 0 && Stage[2][1] != 1) Reason = 6;
    if (Reason < 0 && (S0[11] != 0 || S0[24] != 0)) Reason = 7;
    return Reason;
}

/* Each distinct way the stages stopped a draw from getting the pixel shader (0.6.48l): who (0 the flashlight, 1 the other lights), why, and the stages' operations and arguments. */
enum { MostFallbackKinds = 24 };
static struct { int Who, Reason; DWORD Stage[10]; unsigned Count; } FallbackKinds[MostFallbackKinds];
static int FallbackKindCount;
static unsigned FallbackKindsDropped;

static void NoteFallback(int Who, int Reason) {
    DWORD Now[10];
    for (int I = 0; I < 6; I++) Now[I] = Stage[0][1 + I];                 /* stage 0: colour op and arguments, alpha op and arguments */
    for (int I = 0; I < 4; I++) Now[6 + I] = Stage[1][1 + I];             /* stage 1: the same four */
    for (int K = 0; K < FallbackKindCount; K++)
        if (FallbackKinds[K].Who == Who && FallbackKinds[K].Reason == Reason && !memcmp(FallbackKinds[K].Stage, Now, sizeof Now)) { FallbackKinds[K].Count++; return; }
    if (FallbackKindCount >= MostFallbackKinds) { FallbackKindsDropped++; return; }
    FallbackKinds[FallbackKindCount].Who = Who; FallbackKinds[FallbackKindCount].Reason = Reason;
    memcpy(FallbackKinds[FallbackKindCount].Stage, Now, sizeof Now);
    FallbackKinds[FallbackKindCount++].Count = 1;
}

static void LogFallbackKinds(void) {
    for (int Row = 0; Row < FallbackKindCount; Row++) {
        int Best = -1;
        static unsigned char Done[MostFallbackKinds];
        if (!Row) memset(Done, 0, sizeof Done);
        for (int K = 0; K < FallbackKindCount; K++) if (!Done[K] && (Best < 0 || FallbackKinds[K].Count > FallbackKinds[Best].Count)) Best = K;
        Done[Best] = 1;
        const DWORD *const T = FallbackKinds[Best].Stage;
        Log("[pixellight]     %u %s draws: %s; stage 0 colour %lu (%lu, %lu), alpha %lu (%lu, %lu); stage 1 colour %lu (%lu, %lu), alpha %lu", FallbackKinds[Best].Count,
            FallbackKinds[Best].Who ? "light" : "flashlight", ReasonName[FallbackKinds[Best].Reason], (unsigned long)T[0], (unsigned long)T[1], (unsigned long)T[2], (unsigned long)T[3],
            (unsigned long)T[4], (unsigned long)T[5], (unsigned long)T[6], (unsigned long)T[7], (unsigned long)T[8], (unsigned long)T[9]);
    }
    if (FallbackKindsDropped) Log("[pixellight]     (%u more draws of kinds not listed)", FallbackKindsDropped);
}

/* The shaders with only directional, point and one-sided point lights (0.6.48h to 0.6.48l): their variant (the lights left out of the vertex colour, the normal in oT1 and the position
 * in oT2) and our pixel shader (RiotLightShader.h has its constants) are put in for this draw when the stages are as the pixel shader reproduces them; the draw function puts the game's
 * shader back afterwards. 1 when it did. */
static int PrepareDirectional(void *Device) {
    const SpotShader *const E = CurrentDirectional;
    if (!E || !E->Variant || !E->Pixel) return 0;
    float Gain, UseTexture, UseDiffuse;
    int UseFactor;
    const int Reason = CheckStages(&Gain, &UseTexture, &UseDiffuse, &UseFactor);
    if (Reason >= 0) { NoteFallback(1, Reason); DirectionalFallbacks++; DirectionalReasons[Reason]++; return 0; }
    const int Lights = E->Lights, B = 2 * Lights;
    float Data[32][4] = {{ 0 }};
    if (LightDebug != 1)   /* 1: the vertex colour alone, the lights stay black */
        for (int I = 0; I < Lights; I++) {
            memcpy(Data[2 * I], Constants[E->LightSlot[I]], sizeof Data[0]);
            memcpy(Data[2 * I + 1], Constants[E->LightSlot[I] + 1], sizeof Data[0]);
        }
    else for (int I = 0; I < Lights; I++) memcpy(Data[2 * I], Constants[E->LightSlot[I]], sizeof Data[0]);
    const float Half = Constants[51][1] > 0.0f ? Constants[51][1] : 0.5f;
    const float Most = Constants[51][3] > 0.0f ? Constants[51][3] : 2.0f;   /* the most one point light gives */
    Data[B][0] = Half; Data[B][1] = Gain; Data[B][3] = 1.0f;
    for (int I = 0; I < 3; I++) Data[B + 1][I] = Constants[82][I] * Half;
    Data[B + 2][0] = UseTexture; Data[B + 2][1] = UseDiffuse; Data[B + 2][2] = 1.0f; Data[B + 2][3] = Most;
    if (UseFactor) {   /* the stages' alpha is texture * the texture factor's alpha: a constant of the draw */
        DWORD Factor = 0xFFFFFFFF;
        if (SUCCEEDED(IDirect3DDevice9_GetRenderState((IDirect3DDevice9 *)Device, D3DRS_TEXTUREFACTOR, &Factor))) Data[B + 2][2] = (float)(Factor >> 24) / 255.0f;
        FactorDraws++;
    }
    for (int I = 0; I < 3; I++) Data[B + 3][I] = Constants[83][I];
    Data[B + 4][0] = Data[B + 4][1] = Data[B + 4][2] = LightDebug == 2 ? 0.0f : 1.0f; Data[B + 4][3] = 1.0f;   /* 2: the lights alone, the vertex colour dropped */
    OriginalSetPixelConstant(Device, 0, &Data[0][0], (UINT)(B + 5));
    OriginalSetVertexShader(Device, E->Variant);
    OriginalSetPixelShader(Device, E->Pixel);
    DirectionalDraws++;
    if (E->Points) PointDraws++;
    return 1;
}

static int Prepare(void *Device) {
    const SpotShader *const E = CurrentSpot;
    if (!E || !E->Rewritten) return 0;
    float Gain, UseTexture, UseDiffuse;
    int Reason = CheckStages(&Gain, &UseTexture, &UseDiffuse, NULL);
    const DWORD *const S0 = Stage[0], *const S1 = Stage[1];
    if (Reason >= 0) {
        NoteFallback(0, Reason);
        Fallbacks++; Reasons[Reason]++;
        if (FallbackLines < MostFallbackLines) {
            FallbackLines++;
            Log("[pixellight] a flashlight draw is left to the fixed pipeline (no flashlight on it): %s; stage 0: colour %lu (%lu, %lu), alpha %lu (%lu, %lu), stage 1: colour %lu (%lu, %lu), alpha %lu",
                ReasonName[Reason], (unsigned long)S0[1], (unsigned long)S0[2], (unsigned long)S0[3], (unsigned long)S0[4], (unsigned long)S0[5],
                (unsigned long)S0[6], (unsigned long)S1[1], (unsigned long)S1[2], (unsigned long)S1[3], (unsigned long)S1[4]);
        }
        return 0;
    }
    float Data[32][4] = {{ 0 }};
    UINT Count = 14;
    memcpy(Data[0], Constants[E->Slot], sizeof Data[0]);
    memcpy(Data[1], Constants[E->Slot + 1], sizeof Data[1]);
    Data[0][3] *= BrightnessScale;                            /* 0.6.61l: the light's strength: the pool is where it is bright enough, so a stronger light is a wider one */
    Data[1][3] /= ReachScale * ReachScale;                    /* the fall-off is 1 / reach squared */
    if (E->PlainTransform) RiotLightWireNote((const float (*)[4])Constants, Data[0], Data[1]);   /* 0.6.67f: [Debug] iLightWireframe draws the light as the shader has it */
    memcpy(Data[2], Constants[E->Slot + 2], sizeof Data[2]);
    const float Half = Constants[51][1] > 0.0f ? Constants[51][1] : 0.5f;
    Data[3][0] = Constants[30][0]; Data[3][1] = Constants[30][1]; Data[3][3] = Half;
    Data[4][0] = E->Cap ? Constants[30][2] : 3.0e38f; Data[4][1] = Gain; Data[4][3] = 1.0f;
    for (int I = 0; I < 3; I++) Data[5][I] = Constants[82][I] * Half;
    Data[6][0] = 1.0e-10f;
    Data[7][0] = UseTexture; Data[7][1] = UseDiffuse;
    Data[6][2] = 1.0f; Data[6][3] = 1.0f; Data[7][2] = -1.0f; Data[7][3] = 1.0f;   /* 0.6.76a: the near map's numbers (k, 1, T, 1 / k): T < 0, the full map everywhere */
    if (RiotFlashlightShadowLookup(Device, &Constants[0][0], Constants[E->Slot], Constants[E->Slot + 1], Data[1][3], Data[8])) {
        float Near[4];
        if (RiotFlashlightShadowCascade(Device, 0, Near)) { Data[6][2] = Near[0]; Data[6][3] = Near[1]; Data[7][2] = Near[2]; Data[7][3] = Near[3]; }
    }
    if (ConeWall) {   /* 0.6.48q: c14 for the cone; without a map (c11.x = 0) the width stays 1 */
        if (Data[11][0] > 0.0f) { const float Span = ConeFar - ConeNear; Data[14][0] = 1.0f / Span; Data[14][1] = -ConeNear / Span; }   /* 0.6.48t: Near and Far are fractions of the reach, and the map holds distance / reach */
        else { Data[14][0] = 0.0f; Data[14][1] = 1.0f; }
        Data[14][2] = ConeMinWidth; Data[14][3] = 1.0f - ConeMinWidth;
        Count = 16;
    }
    int Combined = 0;
    if (E->Variant && E->Pixel) {   /* 0.6.48o: the other lights of this vertex shader are done per pixel too, in the flashlight's pixel shader */
        const int B = SpotLightsBase + 2 * E->Lights;
        for (int I = 0; I < E->Lights; I++) {
            memcpy(Data[SpotLightsBase + 2 * I], Constants[E->LightSlot[I]], sizeof Data[0]);
            if (LightDebug != 1) memcpy(Data[SpotLightsBase + 2 * I + 1], Constants[E->LightSlot[I] + 1], sizeof Data[0]);
        }
        Data[B][0] = Half; Data[B][1] = Constants[51][3] > 0.0f ? Constants[51][3] : 2.0f;
        Count = (UINT)B + 1; Combined = 1;
    }
    OriginalSetPixelConstant(Device, 0, &Data[0][0], Count);
    if (Combined) { OriginalSetVertexShader(Device, E->Variant); OriginalSetPixelShader(Device, E->Pixel); SpotLightDraws++; }
    else OriginalSetPixelShader(Device, OurPixel);
    PixelDraws++;
    if (ShadowProbe) ProbeDraw(E);
    return Combined ? 2 : 1;
}

/* 0.6.51a, [Debug] DrawSurvey = 1: for one frame in 300 (from frame 600 on) groups every draw of the frame by what it is made of, and writes the groups to the log. It was
 * written because the shadow map holds only characters in Ties That Bind: every flashlight draw the pixel path sees (about 18 a frame) goes into it, so whatever lights the ground
 * with the flashlight does not go through a vertex shader with a spot block. The groups say which way it goes (a vertex shader without a spot block, the fixed pipeline with a spot light,
 * a projected texture...). A measurement: nothing is drawn differently. */
static IDirect3DPixelShader9 *MaskPixel;   /* 0.6.51k: the mask's pixel shader with the flashlight's shadow (NULL: the game's mask is left as it is) */
static int MaskReceive, MaskView;   /* MaskView: [Debug] MaskShadowView, 0 normal, 1 the shadow alone, 2 the shadow upside down */
/* 0.6.67m: the window's page changes what the mask of the cone shows while playing. */
void RiotPixelLightMaskViewSet(int View) { MaskView = View < 0 || View > 2 ? 0 : View; Log("[pixellight] [window] the mask of the cone shows %s", MaskView == 0 ? "the game's picture" : MaskView == 1 ? "the shadow alone" : "the shadow upside down"); }
int RiotPixelLightMaskViewGet(int *Available) { if (Available) *Available = MaskReceive && MaskPixel != NULL; return MaskView; }
static unsigned MaskReceived, MaskNoMap;
static float ProjectionPose[8][4];   /* the last mask draw's matrix (0 to 3), the flashlight's apex in its object space (4) and direction (5, fall-off in w) */
static float SpotFalloff;   /* 0.6.51f: the fall-off of the last spot block recorded (the flashlight's reach on characters is 1 / sqrt of it; Ties That Bind: 0.00444445, 15 units) */
static unsigned PoseFrame, CutoutRecorded, CutoutNoPose, CutoutSpotPose;   /* 0.6.51y: the frame of the last mask draw pose; cut-out draws given to the map, and left out for want of a pose of this frame */
static unsigned ProjectionVariants, ProjectionShaders, ProjectionRecorded, ProjectionOther, ProjectionFlat;   /* 0.6.51e: shaders seen, mask draws given to the depth map, projected draws that were not a mask, poses that could not be solved */
static int DrawSurvey, SurveyOn, SurveyLogs;
typedef struct { unsigned Key, Draws, Primitives; } SurveyBucket;
enum { SurveyBuckets = 96 };
static SurveyBucket SurveyTable[SurveyBuckets];
static int SurveyUsed;
static unsigned SurveyLost, SurveyDraws;

static unsigned SurveyKind(void) { return !SurveyShader ? 3 : CurrentSpot ? 0 : CurrentDirectional ? 1 : 2; }

static DWORD SurveyState(IDirect3DDevice9 *D, D3DRENDERSTATETYPE State) {   /* 0 or 1, or 2 when the device would not say (a pure device does not) */
    DWORD Value = 0;
    if (FAILED(IDirect3DDevice9_GetRenderState(D, State, &Value))) return 2;
    return Value ? 1 : 0;
}

/* 0.6.51c: the textures the draws of each group have bound, counted. A texture shared by many draws of one group (the flashlight's cone drawn by a texture, for one) shows up with a high count. */
typedef struct { void *Texture; unsigned Group, Stage, Draws, Width, Height, Format, Usage; DWORD Address; } SurveyTextureEntry;
enum { SurveyTextures = 512, SurveyStages = 8 };
static SurveyTextureEntry SurveyTextureTable[SurveyTextures];
static int SurveyTexturesUsed;

static void SurveyTextureUse(IDirect3DDevice9 *D, unsigned Group) {
    for (DWORD Stage_ = 0; Stage_ < SurveyStages; Stage_++) {
        IDirect3DBaseTexture9 *Texture = NULL;
        if (FAILED(IDirect3DDevice9_GetTexture(D, Stage_, &Texture)) || !Texture) continue;
        int Found = -1;
        for (int I = 0; I < SurveyTexturesUsed; I++)
            if (SurveyTextureTable[I].Texture == (void *)Texture && SurveyTextureTable[I].Stage == Stage_ && SurveyTextureTable[I].Group == Group) { Found = I; break; }
        if (Found < 0 && SurveyTexturesUsed < SurveyTextures) {
            SurveyTextureEntry *const E = &SurveyTextureTable[SurveyTexturesUsed];
            D3DSURFACE_DESC Desc;
            memset(E, 0, sizeof *E);
            E->Texture = Texture; E->Group = Group; E->Stage = Stage_; E->Address = 0xFFFFFFFFu;
            if (IDirect3DBaseTexture9_GetType(Texture) == D3DRTYPE_TEXTURE && SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)Texture, 0, &Desc))) {
                E->Width = Desc.Width; E->Height = Desc.Height; E->Format = (unsigned)Desc.Format; E->Usage = Desc.Usage;
            }
            DWORD Address = 0;
            if (SUCCEEDED(IDirect3DDevice9_GetSamplerState(D, Stage_, D3DSAMP_ADDRESSU, &Address))) E->Address = Address;
            Found = SurveyTexturesUsed++;
        }
        if (Found >= 0) SurveyTextureTable[Found].Draws++;
        IDirect3DBaseTexture9_Release(Texture);
    }
}

static unsigned SurveyRaw(IDirect3DDevice9 *D, D3DRENDERSTATETYPE State) {   /* the state's value, or 15 + 16 * 0 when the device would not say */
    DWORD Value = 0;
    return SUCCEEDED(IDirect3DDevice9_GetRenderState(D, State, &Value)) ? (unsigned)Value : 15u;
}

static void SurveyDraw(void *Self, int Indexed, UINT Primitives) {
    IDirect3DDevice9 *const D = (IDirect3DDevice9 *)Self;
    const unsigned Kind = SurveyKind();
    unsigned Buffer = 0;   /* 0 none, 1 static, 2 dynamic */
    IDirect3DVertexBuffer9 *Vertices = NULL;
    UINT Offset = 0, Stride = 0;
    if (SUCCEEDED(IDirect3DDevice9_GetStreamSource(D, 0, &Vertices, &Offset, &Stride)) && Vertices) {
        D3DVERTEXBUFFER_DESC Desc;
        Buffer = SUCCEEDED(IDirect3DVertexBuffer9_GetDesc(Vertices, &Desc)) && (Desc.Usage & D3DUSAGE_DYNAMIC) ? 2 : 1;
        IDirect3DVertexBuffer9_Release(Vertices);
    }
    const unsigned Blend = SurveyState(D, D3DRS_ALPHABLENDENABLE);
    unsigned Coordinates = 0;   /* 1 a stage projects, 2 a stage transforms its coordinates, 4 a stage generates them */
    for (int I = 0; I < Stages; I++) {
        if (Stage[I][24] & 0x100) Coordinates |= 1;
        if (Stage[I][24] & 0xFF) Coordinates |= 2;
        if (Stage[I][11] >> 16) Coordinates |= 4;
    }
    unsigned Lighting = 0, Spots = 0;
    if (Kind == 3) {
        Lighting = SurveyState(D, D3DRS_LIGHTING);
        Spots = 15;
        BOOL Enabled = FALSE;
        if (SUCCEEDED(IDirect3DDevice9_GetLightEnable(D, 0, &Enabled))) {
            Spots = 0;
            for (DWORD I = 0; I < 8; I++) {
                D3DLIGHT9 Light;
                Enabled = FALSE;
                if (SUCCEEDED(IDirect3DDevice9_GetLightEnable(D, I, &Enabled)) && Enabled && SUCCEEDED(IDirect3DDevice9_GetLight(D, I, &Light)) && Light.Type == D3DLIGHT_SPOT) Spots++;
            }
        }
    }
    /* 0.6.51d: what the draw does to the frame buffer: the blend factors (when blending is on), which colour channels it writes and whether it writes depth. The projected-light draws of Ties That Bind
     * write the alpha channel only; the groups that read that alpha back would show up here with a destination-alpha factor. */
    const unsigned SourceFactor = Blend == 1 ? SurveyRaw(D, D3DRS_SRCBLEND) & 15 : 0, DestinationFactor = Blend == 1 ? SurveyRaw(D, D3DRS_DESTBLEND) & 15 : 0;
    const unsigned ColourWrite = SurveyRaw(D, D3DRS_COLORWRITEENABLE) & 15, DepthWrite = SurveyRaw(D, D3DRS_ZWRITEENABLE) == 1 ? 1 : 0;
    const unsigned Key = Kind | (unsigned)(Indexed ? 4 : 0) | Buffer << 3 | (unsigned)(GamePixel ? 32 : 0) | Blend << 6 | Coordinates << 8 | Lighting << 11 | Spots << 13 |
        SourceFactor << 17 | DestinationFactor << 21 | ColourWrite << 25 | DepthWrite << 29;
    SurveyDraws++;
    if (Kind < 3) SurveyTextureUse(D, Kind * 2 + (Blend ? 1 : 0) + 1);
    for (int I = 0; I < SurveyUsed; I++) if (SurveyTable[I].Key == Key) { SurveyTable[I].Draws++; SurveyTable[I].Primitives += Primitives; return; }
    if (SurveyUsed < SurveyBuckets) { SurveyTable[SurveyUsed].Key = Key; SurveyTable[SurveyUsed].Draws = 1; SurveyTable[SurveyUsed].Primitives = Primitives; SurveyUsed++; }
    else SurveyLost++;
}

static void SurveyWrite(unsigned Frame) {
    static const char *const KindName[4] = { "a vertex shader with a spot block", "a vertex shader with lights but no spot", "another vertex shader", "the fixed pipeline" };
    static const char *const BufferName[3] = { "no vertex buffer", "static vertex buffer", "dynamic vertex buffer" };
    static const char *const StateName[3] = { "off", "on", "not readable" };
    Log("[drawsurvey] frame %u: %u draws in %d groups%s", Frame, SurveyDraws, SurveyUsed, SurveyLost ? " (more groups than the table holds: some draws are not listed)" : "");
    for (int I = 0; I < SurveyUsed; I++) {
        const unsigned K = SurveyTable[I].Key;
        char Lights[64] = "";
        if ((K & 3) == 3) {
            const unsigned Spots = K >> 13 & 15;
            if (Spots == 15) snprintf(Lights, sizeof Lights, "; lighting %s, spot lights not readable", StateName[K >> 11 & 3]);
            else snprintf(Lights, sizeof Lights, "; lighting %s, %u spot light(s) enabled", StateName[K >> 11 & 3], Spots);
        }
        static const char *const FactorName[16] = { "-", "zero", "one", "source colour", "inverse source colour", "source alpha", "inverse source alpha", "destination alpha", "inverse destination alpha",
            "destination colour", "inverse destination colour", "?", "?", "?", "?", "not readable" };
        char Blending[96] = "";
        if ((K >> 6 & 3) == 1) snprintf(Blending, sizeof Blending, " (%s x source, %s x destination)", FactorName[K >> 17 & 15], FactorName[K >> 21 & 15]);
        Log("[drawsurvey]     %s, %s, %s, game pixel shader %s, blending %s%s, colour write 0x%X, depth write %s, texture coordinates: %s%s%s%s%s: %u draws, %u primitives", KindName[K & 3], K & 4 ? "indexed" : "not indexed",
            BufferName[K >> 3 & 3], K & 32 ? "set" : "none", StateName[K >> 6 & 3], Blending, K >> 25 & 15, K >> 29 & 1 ? "on" : "off", K >> 8 & 7 ? "" : "plain", K & 256 ? "projected " : "", K & 512 ? "transformed " : "", K & 1024 ? "generated" : "", Lights,
            SurveyTable[I].Draws, SurveyTable[I].Primitives);
    }
    static const char *const GroupName[7] = { "?", "spot block, no blending", "spot block, blending", "lights but no spot, no blending", "lights but no spot, blending", "other vertex shader, no blending", "other vertex shader, blending" };
    for (int I = 0; I < SurveyTexturesUsed; I++) {
        const SurveyTextureEntry *const E = &SurveyTextureTable[I];
        if (E->Draws >= 6) Log("[drawsurvey]     texture %p at stage %u of group %u (%s): %ux%u, format %u, usage 0x%x, address U %ld: %u draws", E->Texture, E->Stage, E->Group, GroupName[E->Group < 7 ? E->Group : 0],
            E->Width, E->Height, E->Format, E->Usage, (long)E->Address, E->Draws);
    }
    if (SurveyTexturesUsed >= SurveyTextures) Log("[drawsurvey]     (the texture table is full: later textures are not listed)");
}

/* 0.6.51b, [Debug] DrawSkip = 1: Ctrl+Shift+1 to 6 switch off, one group each, the draws of a vertex shader with a spot block (1, 2), with lights but no spot (3, 4) or another vertex shader (5, 6);
 * the first of each pair is for draws without blending, the second for draws with it. Pressed again, a key brings the group back. What disappears from the picture is what the group draws:
 * it tells which group puts the flashlight on the level. The log says each change. A measurement: nothing else changes. */
static int DrawSkip, SkipMask;
static int SkipKeyWas[6];

static int SkipThisDraw(void *Self) {
    const unsigned Kind = SurveyKind();
    if (Kind > 2) return 0;
    return SkipMask >> (Kind * 2 + (SurveyState((IDirect3DDevice9 *)Self, D3DRS_ALPHABLENDENABLE) ? 1 : 0)) & 1;
}

static void SkipKeys(unsigned Frame) {
    static const char *const Name[6] = { "spot block, no blending", "spot block, blending", "lights but no spot, no blending", "lights but no spot, blending", "other vertex shader, no blending", "other vertex shader, blending" };
    const int Held = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
    for (int I = 0; I < 6; I++) {
        const int Down = Held && (GetAsyncKeyState('1' + I) & 0x8000);
        if (Down && !SkipKeyWas[I]) {
            SkipMask ^= 1 << I;
            SYSTEMTIME Now;
            GetLocalTime(&Now);
            Log("[drawskip] %02u:%02u:%02u.%03u frame %u: group %d (%s) %s; draws left out now: mask %d", Now.wHour, Now.wMinute, Now.wSecond, Now.wMilliseconds, Frame, I + 1, Name[I], SkipMask >> I & 1 ? "LEFT OUT" : "drawn again", SkipMask);
        }
        SkipKeyWas[I] = Down;
    }
}

/* 0.6.51e: a draw of the cone's mask in Ties That Bind (a projected-light vertex shader, colour write alpha only) goes into the flashlight's depth map like a character does: it is a piece of the
 * world the flashlight reaches. The flashlight's pose in the draw's object space comes from the projection the game sets: rows c4, c5, c6 turn an object-space point into (x, y, depth) of the
 * light, so the light stands where all three are zero and looks along c6 (c55 is its opposite, unit length; c55.w is the fall-off, the cone's reach being 1 / sqrt of it). */
static int RecordProjected(void *Self, int Indexed, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Count) {
    IDirect3DDevice9 *const D = (IDirect3DDevice9 *)Self;
    if (SurveyRaw(D, D3DRS_COLORWRITEENABLE) != 8) { ProjectionOther++; return 0; }
    const double A[3] = { Constants[4][0], Constants[4][1], Constants[4][2] }, B[3] = { Constants[5][0], Constants[5][1], Constants[5][2] }, C[3] = { Constants[6][0], Constants[6][1], Constants[6][2] };
    const double Cb[3] = { B[1] * C[2] - B[2] * C[1], B[2] * C[0] - B[0] * C[2], B[0] * C[1] - B[1] * C[0] };   /* B x C */
    const double Det = A[0] * Cb[0] + A[1] * Cb[1] + A[2] * Cb[2];
    if (fabs(Det) < 1e-9) { ProjectionFlat++; return 0; }
    const double Ca[3] = { C[1] * A[2] - C[2] * A[1], C[2] * A[0] - C[0] * A[2], C[0] * A[1] - C[1] * A[0] };   /* C x A */
    const double Ab[3] = { A[1] * B[2] - A[2] * B[1], A[2] * B[0] - A[0] * B[2], A[0] * B[1] - A[1] * B[0] };   /* A x B */
    const double T[3] = { -Constants[4][3], -Constants[5][3], -Constants[6][3] };
    float (*const Pose)[4] = ProjectionPose;
    memcpy(Pose, Constants, sizeof(float) * 16);
    /* the position p with A.p = T0, B.p = T1, C.p = T2 is (T0 (B x C) + T1 (C x A) + T2 (A x B)) / det */
    for (int I = 0; I < 3; I++) Pose[4][I] = (float)((T[0] * Cb[I] + T[1] * Ca[I] + T[2] * Ab[I]) / Det);
    const double Length = sqrt(C[0] * C[0] + C[1] * C[1] + C[2] * C[2]);
    if (Length < 1e-9) { ProjectionFlat++; return 0; }
    for (int I = 0; I < 3; I++) Pose[5][I] = (float)(C[I] / Length);
    /* The mask fades out at 10 units (c55.w = 0.01) but the flashlight's own reach, from the spot block, is 15 (0.00444445): the map holds one depth range, so the world takes the characters'. */
    Pose[5][3] = SpotFalloff > 0.0f ? SpotFalloff : 0.00444445f;
    ProjectionRecorded++;
    PoseFrame = Frames;
    RiotFlashlightShadowForceOccluder();
    RiotFlashlightShadowRecord(Self, Indexed, Type, Base, Min, Vertices, Start, Count, (const float (*)[4])Pose, 4, 1);
    return 1;
}

/* 0.6.51i, [Debug] TraceVertices = N: every draw with N vertices (indexed) or N primitives is described once per distinct way of drawing (up to 40): which kind of vertex shader (spot block,
 * lights only, other, none), the shader's pointer, and what the draw does to the frame buffer. For finding the draw of a model that is missing from the flashlight's map (the player's weapon:
 * 694 vertices, 698 faces). A measurement: nothing changes. */
static int TraceVertices;
static void TraceDraw(void *Self, int Indexed, unsigned Vertices, UINT Primitives) {
    static unsigned long long Seen[40]; static int SeenCount; static unsigned Total;
    if (!TraceVertices || ((Indexed ? Vertices : 0) != (unsigned)TraceVertices && Primitives != (UINT)TraceVertices)) return;
    IDirect3DDevice9 *const D = (IDirect3DDevice9 *)Self;
    const unsigned Kind = SurveyKind(), Blend = SurveyState(D, D3DRS_ALPHABLENDENABLE);
    const unsigned SourceFactor = Blend == 1 ? SurveyRaw(D, D3DRS_SRCBLEND) & 15 : 0, DestinationFactor = Blend == 1 ? SurveyRaw(D, D3DRS_DESTBLEND) & 15 : 0;
    const unsigned ColourWrite = SurveyRaw(D, D3DRS_COLORWRITEENABLE) & 15, DepthWrite = SurveyRaw(D, D3DRS_ZWRITEENABLE) == 1 ? 1 : 0;
    Total++;
    const unsigned long long Key = ((unsigned long long)(uintptr_t)SurveyShader << 24) ^ (Kind | (unsigned)(Indexed ? 4 : 0) | Blend << 3 | SourceFactor << 6 | DestinationFactor << 10 | ColourWrite << 14 | (unsigned)DepthWrite << 18);
    for (int I = 0; I < SeenCount; I++) if (Seen[I] == Key) return;
    if (SeenCount >= 40) return;
    Seen[SeenCount++] = Key;
    static const char *const KindName[4] = { "spot block", "lights but no spot", "another vertex shader", "no vertex shader (fixed pipeline)" };
    Log("[trace] a draw with %u vertices / %u primitives (draw %u of this size): %s, shader %p, %s, blending %s (%u x source, %u x destination), colour write 0x%X, depth write %s", Vertices, (unsigned)Primitives, Total, KindName[Kind],
        (void *)SurveyShader, Indexed ? "indexed" : "not indexed", Blend == 1 ? "on" : "off", SourceFactor, DestinationFactor, ColourWrite, DepthWrite ? "on" : "off");
}


/* 0.6.51k, step 2: the mask draw reads the depth map the previous frame finished and multiplies its alpha by how much of the flashlight reaches the pixel (MaskShadow.psh). The projected-light
 * vertex shader is replaced, for the draw, by the one that also sends the object-space position and normal (oT1, oT2); the game's pixel stage 0 (texture * diffuse) is what the pixel shader does
 * itself. Draws without a map to read (the first frame, a camera cut) are left as the game made them. */
static int PrepareProjection(void *Device) {
    const SpotShader *const E = CurrentProjection;
    if (!MaskReceive || !MaskPixel || !E || !E->Variant || GamePixel) return 0;
    float Data[14][4] = {{ 0 }};
    Data[0][0] = 1.0f; Data[0][2] = 0.5f;
    for (int I = 0; I < 3; I++) Data[1][I] = ProjectionPose[5][I];
    Data[2][0] = MaskView == 0 ? 1.0f : 0.0f; Data[2][1] = MaskView == 1 ? 1.0f : 0.0f; Data[2][2] = MaskView == 2 ? 1.0f : 0.0f;
    Data[3][0] = 1.0f; Data[3][1] = 1.0f; Data[3][2] = -1.0f; Data[3][3] = 1.0f;   /* 0.6.76a: the near map's numbers, as in the flashlight's shader but in c3 */
    if (!RiotFlashlightShadowLookupMask(Device, &Constants[0][0], ProjectionPose[4], ProjectionPose[5], ProjectionPose[5][3], Data[8])) { MaskNoMap++; return 0; }
    { float Near[4]; if (RiotFlashlightShadowCascade(Device, 1, Near)) { Data[3][0] = Near[0]; Data[3][1] = Near[1]; Data[3][2] = Near[2]; Data[3][3] = Near[3]; } }
    OriginalSetPixelConstant(Device, 0, &Data[0][0], 14);
    OriginalSetVertexShader(Device, E->Variant);
    OriginalSetPixelShader(Device, MaskPixel);
    MaskReceived++;
    return 1;
}


/* 0.6.51x, with the F9 dump of [Debug] ShadowMapDumpKey: the blended draws of the vertex shaders that have no spot block (the chain-link fence is one of them: leaving out group 4 with DrawSkip made its mesh
 * disappear) are listed with what they are made of, so the fence can be told from the rest and its draws can be recorded into the map knowing what they ask of the device. The origin is worked out
 * from c0 to c3 as for the draws of the map; if those four are not this shader's matrix it is nonsense, which is part of what the list is for. A measurement: nothing changes. */
static void LightsDump(void *Self, int Indexed, unsigned Vertices, UINT Primitives) {
    static unsigned DumpFrame, Written;
    if (!RiotFlashlightShadowDumping()) return;
    const unsigned Kind = SurveyKind();
    IDirect3DDevice9 *const D = (IDirect3DDevice9 *)Self;
    if ((Kind != 1 && Kind != 2) || SurveyState(D, D3DRS_ALPHABLENDENABLE) != 1) return;
    if (DumpFrame != Frames) { DumpFrame = Frames; Written = 0; }
    if (Written >= 120) return;
    Written++;
    char Where[96], Texture[96];
    const double W = Constants[3][3];
    if (W > 0.0001) snprintf(Where, sizeof Where, "(%.3f, %.3f), %.2f deep", (Constants[0][3] / W + 1.0) / 2.0, (1.0 - Constants[1][3] / W) / 2.0, W);
    else snprintf(Where, sizeof Where, "behind the camera, or c0 to c3 is not the matrix");
    snprintf(Texture, sizeof Texture, "no texture in stage 0");
    IDirect3DBaseTexture9 *T = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetTexture(D, 0, &T)) && T) {
        D3DSURFACE_DESC Desc;
        if (IDirect3DBaseTexture9_GetType(T) == D3DRTYPE_TEXTURE && SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)T, 0, &Desc))) {
            const unsigned F = (unsigned)Desc.Format;
            if (F > 0xFFFFu) snprintf(Texture, sizeof Texture, "texture %c%c%c%c %ux%u", (char)(F & 255), (char)(F >> 8 & 255), (char)(F >> 16 & 255), (char)(F >> 24 & 255), (unsigned)Desc.Width, (unsigned)Desc.Height);
            else snprintf(Texture, sizeof Texture, "texture format %u %ux%u", F, (unsigned)Desc.Width, (unsigned)Desc.Height);
        } else snprintf(Texture, sizeof Texture, "texture of another kind in stage 0");
        IDirect3DBaseTexture9_Release(T);
    }
    Log("[shadowmap]   lights draw (frame %u, %s): %u vertices %u primitives, %s, blend %u x source %u x destination, depth write %u, depth test %u, alpha test %u (function %u, reference %u), colour write 0x%X, origin at %s; %s",
        Frames, Kind == 1 ? "lights only" : "other vertex shader", Vertices, (unsigned)Primitives, Indexed ? "indexed" : "not indexed", SurveyRaw(D, D3DRS_SRCBLEND), SurveyRaw(D, D3DRS_DESTBLEND), SurveyRaw(D, D3DRS_ZWRITEENABLE),
        SurveyRaw(D, D3DRS_ZENABLE), SurveyRaw(D, D3DRS_ALPHATESTENABLE), SurveyRaw(D, D3DRS_ALPHAFUNC), SurveyRaw(D, D3DRS_ALPHAREF), SurveyRaw(D, D3DRS_COLORWRITEENABLE) & 15u, Where, Texture);
}

/* 0.6.51y: a cut-out draw (blending source alpha x source + inverse source alpha x destination, depth write on, alpha test greater, all colour channels) of a vertex shader with neither a spot block nor a
 * projected light is a piece of the world the cone mask never covers: the chain-link fence, found with DrawSkip (group 4) and the F9 list of 0.6.51x (241 vertices, textures of 128x128 and 64x64,
 * alpha test greater than 200). It is given to the map with the pose of this frame last mask draw (or of the frame before, when this frame has none yet), and with the alpha of its own texture. */
static void RecordCutout(void *Self, int Indexed, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Count) {
    IDirect3DDevice9 *const D = (IDirect3DDevice9 *)Self;
    if (!Indexed || SurveyState(D, D3DRS_ALPHABLENDENABLE) != 1 || SurveyRaw(D, D3DRS_SRCBLEND) != D3DBLEND_SRCALPHA || SurveyRaw(D, D3DRS_DESTBLEND) != D3DBLEND_INVSRCALPHA) return;
    if (SurveyRaw(D, D3DRS_ZWRITEENABLE) != 1 || SurveyRaw(D, D3DRS_ALPHATESTENABLE) != 1 || SurveyRaw(D, D3DRS_ALPHAFUNC) != D3DCMP_GREATER || (SurveyRaw(D, D3DRS_COLORWRITEENABLE) & 15u) != 15u) return;
    float SpotPose[6][4];
    const float (*Pose)[4] = NULL;
    if (ProjectionRecorded && PoseFrame + 1 >= Frames) Pose = (const float (*)[4])ProjectionPose;   /* 0.6.52a: the pose of the frame before is good enough for a draw that comes ahead of this frame's first mask draw (17 to 22 per cent of the fence draws, measured while the camera turned) */
    else if (RiotFlashlightShadowSpotPose(SpotPose)) { Pose = (const float (*)[4])SpotPose; CutoutSpotPose++; }   /* 0.6.56r: no mask draw in this level (0 in the 0.6.56q logs): the flashlight's own spot draws give the pose */
    if (!Pose) { CutoutNoPose++; return; }
    CutoutRecorded++;
    RiotFlashlightShadowRecordCutout(Self, Indexed, Type, Base, Min, Vertices, Start, Count, (const float (*)[4])Constants, Pose);
}

/* 0.6.58a: the point lights a draw's vertex shader lights with (the last Points of its Lights), for the glow */
static void NoteGlow(void) {
    const SpotShader *const E = CurrentSpot && CurrentSpot->Points > 0 ? CurrentSpot : CurrentDirectional;
    /* 0.6.70al: a directional entry keeps PlainTransform at 0 (AddDirectionalShader), so this test refused every shader the game uses with the flashlight off, and the glow of the fire and the lamps
     * came only from the flashlight's own shaders: with the flashlight off no light was noted (the logs: glows drawn = about 4.3 per frame with a beam pass, none without). Its own field is Plain. */
    if (!E || !(E == CurrentSpot ? E->PlainTransform : E->Plain) || E->Points <= 0 || E->Points > E->Lights || E->Lights > 11) return;
    RiotVolumeFogNoteLights((const float (*)[4])Constants, E->LightSlot + (E->Lights - E->Points), E->Points);
}

/* 0.6.67q (measurement, nothing changes): why is the terrain not in the flashlight's depth map? The map records a draw only when its vertex shader has a spot block and starts with m4x4 r0, v0, c0. On the F9 frame
 * (ShadowMapDumpKey) the big draws (BigDrawPrimitives or more) are grouped by the engine's call site (found on the stack: the return address of the call to the engine's indexed-draw wrapper, The Suffering's
 * Suffering.exe, FUN_0049c7d0, whose 8 call sites are listed in Ghidra), the vertex layout, the kind of vertex shader and the blend state, and written to the log with what the map did with them. A group that is
 * big, many-primitived and not recorded is the terrain's candidate. The call site is 0 for a draw that does not come through the wrapper, or in another build of the executable. */
#define EngineIndexedWrapper 0x0049C7D0u
#define BigDrawPrimitives 100u
#define MostBigGroups 48
typedef struct { unsigned CallSite, Hash, Draws, Primitives, MostVertices, FirstVertices, FirstPrimitives, Type, ShaderBytes; int Kind, Blend, Indexed, Recorded; char Layout[320], Texture[96], Code[140]; } BigGroup;
static BigGroup BigGroups[MostBigGroups];
static unsigned BigCount, BigFrame, BigLeftOut;

static unsigned EngineCallSite(void) {
    const unsigned *const Stack = (const unsigned *)__builtin_frame_address(0);
    for (unsigned I = 1; I < 160; I++) {
        const unsigned After = Stack[I];
        if (After < 0x00401005u || After >= 0x00700000u) continue;
        const unsigned char *const Code = (const unsigned char *)(uintptr_t)After;
        if (IsBadReadPtr(Code - 5, 5)) continue;
        if (Code[-5] == 0xE8 && After + *(const unsigned *)(Code - 4) == EngineIndexedWrapper) return After - 5;
    }
    return 0;
}

static unsigned BigLayout(IDirect3DDevice9 *D, char *Out, size_t Size) {   /* the declaration's elements and the strides of the streams, with a hash of both */
    unsigned Hash = 2166136261u; int At = 0;
    Out[0] = 0;
    IDirect3DVertexDeclaration9 *Declaration = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetVertexDeclaration(D, &Declaration)) && Declaration) {
        D3DVERTEXELEMENT9 Element[MAXD3DDECLLENGTH + 1]; UINT N = 0;
        if (SUCCEEDED(IDirect3DVertexDeclaration9_GetDeclaration(Declaration, Element, &N)))
            for (UINT E = 0; E < N && Element[E].Stream != 0xFF; E++) {
                if (At < (int)Size - 48) At += snprintf(Out + At, Size - (size_t)At, "[s%u+%u type %u usage %u/%u]", (unsigned)Element[E].Stream, (unsigned)Element[E].Offset, (unsigned)Element[E].Type, (unsigned)Element[E].Usage, (unsigned)Element[E].UsageIndex);
                Hash = (Hash ^ (unsigned)(Element[E].Stream | Element[E].Offset << 8 | Element[E].Type << 20 | Element[E].Usage << 24)) * 16777619u;
                Hash = (Hash ^ (unsigned)Element[E].UsageIndex) * 16777619u;
            }
        IDirect3DVertexDeclaration9_Release(Declaration);
    }
    for (UINT S = 0; S < 7; S++) {
        IDirect3DVertexBuffer9 *V = NULL; UINT Offset = 0, Stride = 0;
        if (SUCCEEDED(IDirect3DDevice9_GetStreamSource(D, S, &V, &Offset, &Stride)) && V) {
            if (At < (int)Size - 24) At += snprintf(Out + At, Size - (size_t)At, " stride%u=%u", S, Stride);
            Hash = (Hash ^ (S << 16 | Stride)) * 16777619u;
            IDirect3DVertexBuffer9_Release(V);
        }
    }
    return Hash;
}

static void BigFlush(void) {   /* the F9 frame is over: its groups go to the log */
    if (!BigCount || BigFrame == Frames) return;
    static const char *const Names[] = { "no light shader", "spot, plain transform", "spot, other transform", "projection", "directional" };
    Log("[shadowmap] [big draws] frame %u: %u groups of %u primitives or more (%u more groups did not fit)", BigFrame, BigCount, BigDrawPrimitives, BigLeftOut);
    for (unsigned I = 0; I < BigCount; I++) {
        const BigGroup *const G = &BigGroups[I];
        Log("[shadowmap] [big draws]   call site %08X, %s, %s, layout %08X, %u draws, %u primitives, up to %u vertices, first %u vertices x %u primitives, type %u, blend %d, %s, vertex shader %u bytes: %s",
            G->CallSite, G->Recorded ? "RECORDED in the map" : "NOT recorded", Names[G->Kind], G->Hash, G->Draws, G->Primitives, G->MostVertices, G->FirstVertices, G->FirstPrimitives, G->Type, G->Blend, G->Indexed ? "indexed" : "not indexed", G->ShaderBytes, G->Code);
        Log("[shadowmap] [big draws]     %s; %s; layout %s", G->Texture, G->Indexed ? "indexed" : "not indexed", G->Layout);
    }
    BigCount = 0; BigLeftOut = 0;
}

static void BigNote(void *Self, int Indexed, DWORD Type, UINT Vertices, UINT Primitives) {
    if (!RiotFlashlightShadowDumping() || Primitives < BigDrawPrimitives) return;
    IDirect3DDevice9 *const D = (IDirect3DDevice9 *)Self;
    const int Recorded = RiotFlashlightShadowWanted() && CurrentSpot && CurrentSpot->PlainTransform;
    const int Kind = CurrentSpot ? (CurrentSpot->PlainTransform ? 1 : 2) : CurrentProjection ? 3 : CurrentDirectional ? 4 : 0;
    const int Blend = (int)SurveyState(D, D3DRS_ALPHABLENDENABLE);
    char Layout[320];
    const unsigned Hash = BigLayout(D, Layout, sizeof Layout), CallSite = Indexed ? EngineCallSite() : 0;
    if (!BigCount) BigFrame = Frames;
    BigGroup *G = NULL;
    for (unsigned I = 0; I < BigCount && !G; I++) if (BigGroups[I].CallSite == CallSite && BigGroups[I].Hash == Hash && BigGroups[I].Kind == Kind && BigGroups[I].Blend == Blend && BigGroups[I].Indexed == Indexed) G = &BigGroups[I];
    if (!G) {
        if (BigCount >= MostBigGroups) { BigLeftOut++; return; }
        G = &BigGroups[BigCount++];
        memset(G, 0, sizeof *G);
        G->CallSite = CallSite; G->Hash = Hash; G->Kind = Kind; G->Blend = Blend; G->Indexed = Indexed; G->Recorded = Recorded;
        G->FirstVertices = Vertices; G->FirstPrimitives = Primitives; G->Type = (unsigned)Type;
        snprintf(G->Layout, sizeof G->Layout, "%s", Layout);
        snprintf(G->Texture, sizeof G->Texture, "no texture in stage 0");
        IDirect3DBaseTexture9 *T = NULL;
        if (SUCCEEDED(IDirect3DDevice9_GetTexture(D, 0, &T)) && T) {
            D3DSURFACE_DESC Desc;
            if (IDirect3DBaseTexture9_GetType(T) == D3DRTYPE_TEXTURE && SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)T, 0, &Desc))) {
                const unsigned F = (unsigned)Desc.Format;
                if (F > 0xFFFFu) snprintf(G->Texture, sizeof G->Texture, "stage 0 texture %c%c%c%c %ux%u", (char)(F & 255), (char)(F >> 8 & 255), (char)(F >> 16 & 255), (char)(F >> 24 & 255), (unsigned)Desc.Width, (unsigned)Desc.Height);
                else snprintf(G->Texture, sizeof G->Texture, "stage 0 texture format %u %ux%u", F, (unsigned)Desc.Width, (unsigned)Desc.Height);
            } else snprintf(G->Texture, sizeof G->Texture, "stage 0 texture of another kind");
            IDirect3DBaseTexture9_Release(T);
        }
        snprintf(G->Code, sizeof G->Code, "no vertex shader");
        IDirect3DVertexShader9 *VS = NULL;
        if (SUCCEEDED(IDirect3DDevice9_GetVertexShader(D, &VS)) && VS) {
            UINT Bytes = 0;
            if (SUCCEEDED(IDirect3DVertexShader9_GetFunction(VS, NULL, &Bytes)) && Bytes) {
                DWORD Words[1024]; UINT Got = Bytes;
                G->ShaderBytes = Bytes;
                if (Bytes <= sizeof Words && SUCCEEDED(IDirect3DVertexShader9_GetFunction(VS, Words, &Got))) {
                    int At = snprintf(G->Code, sizeof G->Code, "first words");
                    for (unsigned W = 0; W < 8 && W * 4 < Got && At < (int)sizeof G->Code - 12; W++) At += snprintf(G->Code + At, sizeof G->Code - (size_t)At, " %08X", (unsigned)Words[W]);
                } else snprintf(G->Code, sizeof G->Code, "code not read");
            }
            IDirect3DVertexShader9_Release(VS);
        }
    }
    G->Draws++; G->Primitives += Primitives;
    if (Vertices > G->MostVertices) G->MostVertices = Vertices;
}


/* ================================================================ Fresnel (rim light), 0.6.70b to 0.6.70m
 * [AdvancedVideo] iFresnel = 1 draws, after each lit draw the pixel path knows (a vertex shader with the plain transform that has a spot block or only directional lights), the same triangles
 * once more, added to the scene, with shaders of our own (FresnelVertex.vsh, FresnelPixel.psh): the colour is sin^2 of the angle between the surface normal and the direction to the camera, to a power
 * (fFresnelPower), times a strength (fFresnelStrength) and the texture's own colour (0.6.70z: no colour options any more). The draws that get it are chosen by the package of their stage-0 texture (sFresnelPackages).
 * The camera in the object's own space is worked out from the draw's matrix (c0 to c3, the columns of world x view x projection): it is the point where the clip x, y and w are all zero.
 * Red, green and blue only are written (0.6.70c): the game's flashlight reads the destination alpha as its cone (the mask draws write alpha alone, the lit draws blend with it), so an overlay that added to alpha put out the flashlight.
 * The draw goes through its own small state block, which keeps the states it changes (the device is a pure one: they cannot be read), and the watchers are held while it is drawn. */
static int FresnelOn;
static float FresnelPower = 16.0f, FresnelStrength = 0.213f, FresnelLight = 1.0f, FresnelLightGain = 4.0f;   /* 0.6.70y: FresnelLight 0 adds the rim, 1 multiplies the lit picture by it (so the light shows in it), between is both */
static IDirect3DVertexShader9 *FresnelVertex;
static IDirect3DPixelShader9 *FresnelPixel;
static IDirect3DStateBlock9 *FresnelSaved;
static int FresnelGaveUp;
static float FresnelFirstDraw, FresnelLastDraw;   /* 0.6.70v, measurement: only the overlay draws numbered First to Last in each frame are made (0 = no limit on that side) */
static unsigned FresnelFrameSeen, FresnelIndex, FresnelRangeLogged, FresnelRangeFirst = 0xFFFFFFFFu, FresnelRangeLast = 0xFFFFFFFFu;
static unsigned FresnelNoNormal, FresnelNoTexcoord, FresnelOddNormal, FresnelSkipLines, FresnelBlendedDraws, FresnelTestedDraws, FresnelDraws, FresnelNoCamera, FresnelByKind[2], FresnelPassThrough, FresnelLines, FresnelNotWanted, FresnelFailLines, FresnelPresentLines, FresnelCaptureFailed;
static float FresnelFirstCamera[3];

static int FresnelCamera(const float (*C)[4], float Out[3]) {
    const double A[3][3] = { { C[0][0], C[0][1], C[0][2] }, { C[1][0], C[1][1], C[1][2] }, { C[3][0], C[3][1], C[3][2] } };   /* clip x, y and w are the dot products with c0, c1 and c3 */
    const double B[3] = { -(double)C[0][3], -(double)C[1][3], -(double)C[3][3] };
    double Scale = 1.0;
    for (int R = 0; R < 3; R++) Scale *= sqrt(A[R][0] * A[R][0] + A[R][1] * A[R][1] + A[R][2] * A[R][2]);
    const double Det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
    if (!(Scale > 0.0) || fabs(Det) < 1.0e-9 * Scale) return 0;
    for (int Column = 0; Column < 3; Column++) {
        double M[3][3];
        for (int R = 0; R < 3; R++) for (int K = 0; K < 3; K++) M[R][K] = K == Column ? B[R] : A[R][K];
        Out[Column] = (float)((M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0])) / Det);
    }
    return 1;
}

static int FresnelPrepare(IDirect3DDevice9 *D) {
    if (FresnelGaveUp) return 0;
    if (FresnelSaved) return 1;
    if (!FresnelVertex || !FresnelPixel) {
        const HRESULT V = IDirect3DDevice9_CreateVertexShader(D, (const DWORD *)RiotShaderFresnelVertex, &FresnelVertex);
        const HRESULT P = IDirect3DDevice9_CreatePixelShader(D, (const DWORD *)RiotShaderFresnelPixel, &FresnelPixel);
        Log("[fresnel] vertex shader (vs_1_1, %u dwords) answered 0x%08lX, pixel shader (ps_2_0, %u dwords) answered 0x%08lX", RiotShaderFresnelVertexDwords, (unsigned long)V, RiotShaderFresnelPixelDwords, (unsigned long)P);
        if (FAILED(V) || FAILED(P) || !FresnelVertex || !FresnelPixel) { FresnelGaveUp = 1; return 0; }
    }
    static const float Zero[4][4] = { { 0 } };
    RiotFlashlightShadowHold(1);
    RiotDeviceRepairTable(D, "the start of the state block");
    HRESULT Hr = IDirect3DDevice9_BeginStateBlock(D);
    if (SUCCEEDED(Hr)) {   /* what is set here is only recorded: it names the states Capture and Apply will take and put back */
        IDirect3DDevice9_SetRenderState(D, D3DRS_ZENABLE, 1);
        IDirect3DDevice9_SetRenderState(D, D3DRS_ZWRITEENABLE, 0);
        IDirect3DDevice9_SetRenderState(D, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        IDirect3DDevice9_SetRenderState(D, D3DRS_ALPHABLENDENABLE, 1);
        IDirect3DDevice9_SetRenderState(D, D3DRS_SRCBLEND, D3DBLEND_ONE);
        IDirect3DDevice9_SetRenderState(D, D3DRS_DESTBLEND, D3DBLEND_ONE);
        IDirect3DDevice9_SetRenderState(D, D3DRS_BLENDOP, D3DBLENDOP_ADD);
        IDirect3DDevice9_SetRenderState(D, D3DRS_ALPHATESTENABLE, 0);
        IDirect3DDevice9_SetRenderState(D, D3DRS_STENCILENABLE, 0);
        IDirect3DDevice9_SetRenderState(D, D3DRS_FOGENABLE, 0);
        IDirect3DDevice9_SetRenderState(D, D3DRS_COLORWRITEENABLE, 7);
        IDirect3DDevice9_SetVertexShader(D, FresnelVertex);
        IDirect3DDevice9_SetPixelShader(D, FresnelPixel);
        IDirect3DDevice9_SetPixelShaderConstantF(D, 0, &Zero[0][0], 4);
        Hr = IDirect3DDevice9_EndStateBlock(D, &FresnelSaved);
    }
    RiotFlashlightShadowHold(0);
    RiotDeviceRepairTable(D, "EndStateBlock");   /* 0.6.70k: a hooked table that was rewritten is put back, and the log says after which call */
    if (FAILED(Hr) || !FresnelSaved) { Log("[fresnel] the state block could not be made (0x%08lX): no Fresnel", (unsigned long)Hr); FresnelSaved = NULL; FresnelGaveUp = 1; return 0; }
    return 1;
}

/* After the game's draw and the pixel path's own clean-up: the same triangles again, with the rim light. */
static void FresnelDraw(void *Self, int Indexed, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Count, int Kind) {
    float Camera[3];
    if (!FresnelCamera((const float (*)[4])Constants, Camera)) {
        if (!FresnelNoCamera && FresnelFailLines < 8) { FresnelFailLines++; Log("[fresnel] 0.6.70d: no camera in the matrix (c0 %g %g %g %g, c1 %g %g %g %g, c3 %g %g %g %g), overlay draws so far %u", (double)Constants[0][0], (double)Constants[0][1], (double)Constants[0][2], (double)Constants[0][3], (double)Constants[1][0], (double)Constants[1][1], (double)Constants[1][2], (double)Constants[1][3], (double)Constants[3][0], (double)Constants[3][1], (double)Constants[3][2], (double)Constants[3][3], FresnelDraws); }
        FresnelNoCamera++; return;
    }
    IDirect3DDevice9 *const D = (IDirect3DDevice9 *)Self;
    if (Frames != FresnelFrameSeen) { FresnelFrameSeen = Frames; FresnelIndex = 0; }
    FresnelIndex++;
    const unsigned RangeFirst = FresnelFirstDraw > 0.5f ? (unsigned)(FresnelFirstDraw + 0.5f) : 0u, RangeLast = FresnelLastDraw > 0.5f ? (unsigned)(FresnelLastDraw + 0.5f) : 0u;
    if ((RangeFirst && FresnelIndex < RangeFirst) || (RangeLast && FresnelIndex > RangeLast)) return;
    /* 0.6.70u: the overlay's vertex shader reads a normal (v3) and a texture coordinate (v1) by usage. A draw whose vertex declaration has no float3 normal gets the zero vector for it, and then
       sin^2 is 1 on every pixel: a flat, full-strength rim over the whole triangle, which would be the translucent planes and shards seen on enemies (0.6.70s video). Such draws are left alone, and counted. */
    {
        IDirect3DVertexDeclaration9 *Declaration = NULL;
        int HasNormal = 0, HasUv = 0, OddNormal = 0;
        D3DVERTEXELEMENT9 Element[MAXD3DDECLLENGTH + 1]; UINT N = 0;
        if (SUCCEEDED(IDirect3DDevice9_GetVertexDeclaration(D, &Declaration)) && Declaration) {
            if (SUCCEEDED(IDirect3DVertexDeclaration9_GetDeclaration(Declaration, Element, &N)))
                for (UINT E = 0; E < N && Element[E].Stream != 0xFF; E++) {
                    if (Element[E].Usage == D3DDECLUSAGE_NORMAL && Element[E].UsageIndex == 0) { if (Element[E].Type == D3DDECLTYPE_FLOAT3) HasNormal = 1; else OddNormal = 1; }
                    if (Element[E].Usage == D3DDECLUSAGE_TEXCOORD && Element[E].UsageIndex == 0 && Element[E].Type == D3DDECLTYPE_FLOAT2) HasUv = 1;
                }
            IDirect3DVertexDeclaration9_Release(Declaration);
            if (!HasNormal || !HasUv) {
                if (!HasNormal) { if (OddNormal) FresnelOddNormal++; else FresnelNoNormal++; } else FresnelNoTexcoord++;
                if (FresnelSkipLines < 10) {
                    char Text[600]; int Len = 0;
                    for (UINT E = 0; E < N && Element[E].Stream != 0xFF && Len < 520; E++) Len += snprintf(Text + Len, sizeof Text - (size_t)Len, " [s%u +%u type %u usage %u/%u]", (unsigned)Element[E].Stream, (unsigned)Element[E].Offset, (unsigned)Element[E].Type, (unsigned)Element[E].Usage, (unsigned)Element[E].UsageIndex);
                    FresnelSkipLines++;
                    Log("[fresnel] 0.6.70u: a draw of the character package left without the rim (%s):%s; %u vertices, %u primitives", !HasNormal ? (OddNormal ? "its normal is not a float3" : "no normal in its vertex declaration") : "no float2 texture coordinate", Text, Vertices, Count);
                }
                return;
            }
        }
    }
    if (!FresnelPrepare(D)) return;
    { const HRESULT Hr = IDirect3DStateBlock9_Capture(FresnelSaved); if (FAILED(Hr)) { if (!FresnelCaptureFailed++ && FresnelFailLines < 8) { FresnelFailLines++; Log("[fresnel] 0.6.70d: Capture refused 0x%08lX, overlay draws so far %u", (unsigned long)Hr, FresnelDraws); } return; } }
    RiotDeviceRepairTable(D, "Capture");
    RiotFlashlightShadowHold(1);
    /* 0.6.70s: the game's own alpha handling is read before the states are changed. The overlay used to cover every pixel of a quad, so a billboard, a decal or a leaf card
       (alpha tested or blended, in a package-10 texture) got a rim over its whole area, the shards seen on enemies. Now the shader drops the pixels the game's alpha test drops, and scales the rim by the
       texture's alpha on a blended draw. */
    const unsigned GameBlend = SurveyRaw(D, D3DRS_ALPHABLENDENABLE), GameTest = SurveyRaw(D, D3DRS_ALPHATESTENABLE), GameFunc = SurveyRaw(D, D3DRS_ALPHAFUNC), GameRef = SurveyRaw(D, D3DRS_ALPHAREF) & 255u;
    float DropBelow = -1.0f;   /* no test: nothing is dropped */
    if (GameTest == 1u && GameFunc == D3DCMP_GREATER) DropBelow = ((float)GameRef + 0.5f) / 255.0f;
    else if (GameTest == 1u && GameFunc == D3DCMP_GREATEREQUAL) DropBelow = ((float)GameRef - 0.5f) / 255.0f;
    const float ByAlpha = GameBlend == 1u ? 1.0f : 0.0f;
    if (GameBlend == 1u) FresnelBlendedDraws++;
    if (DropBelow >= 0.0f) FresnelTestedDraws++;
    IDirect3DDevice9_SetRenderState(D, D3DRS_ZENABLE, 1);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ZWRITEENABLE, 0);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ALPHABLENDENABLE, 1);
    IDirect3DDevice9_SetRenderState(D, D3DRS_SRCBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_DESTBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ALPHATESTENABLE, 0);   /* the shader does the test itself (texkill): the pixel shader's alpha is not the texture's */
    IDirect3DDevice9_SetRenderState(D, D3DRS_STENCILENABLE, 0);
    IDirect3DDevice9_SetRenderState(D, D3DRS_FOGENABLE, 0);
    IDirect3DDevice9_SetRenderState(D, D3DRS_COLORWRITEENABLE, 7);
    IDirect3DDevice9_SetVertexShader(D, FresnelVertex);
    IDirect3DDevice9_SetPixelShader(D, FresnelPixel);
    /* 0.6.70y: two passes at most. The additive one (source ONE) with strength x (1 - FresnelLight), the one that lets the light in (source = what is already on the screen, so the rim is dest x rim: a lamp's colour
       tints it, a dark corner shows none) with strength x FresnelLight x FresnelLightGain. The gain is there because the lit picture is under 1: a plain multiply would be dimmer than the added rim. */
    const float AddStrength = FresnelStrength * (1.0f - FresnelLight), LitStrength = FresnelStrength * FresnelLight * FresnelLightGain;
    float Data[4][4] = { { Camera[0], Camera[1], Camera[2], 0.0f }, { FresnelPower * 0.5f, AddStrength, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 1.0f, 0.05f, ByAlpha, DropBelow } };
    if (RangeFirst || RangeLast) {   /* a range is set: its draws are described, up to 60 lines for each range */
        if (RangeFirst != FresnelRangeFirst || RangeLast != FresnelRangeLast) { FresnelRangeFirst = RangeFirst; FresnelRangeLast = RangeLast; FresnelRangeLogged = 0; }
        if (FresnelRangeLogged < 60) {
            const DWORD Id = TextureMapGet(StageZeroTexture);
            FresnelRangeLogged++;
            Log("[fresnel] range %u..%u: frame %u draw %u: texture %u_%04X, %s, %u vertices, %u primitives, type %lu, blend %u test %u (func %u ref %u), camera in object (%g, %g, %g)", RangeFirst, RangeLast, Frames, FresnelIndex, Id ? (unsigned)(Id >> 16) : 0u, Id ? (unsigned)(Id & 0xFFFFu) : 0u,
                Indexed ? "indexed" : "plain", Vertices, Count, (unsigned long)Type, GameBlend, GameTest, GameFunc, GameRef, (double)Camera[0], (double)Camera[1], (double)Camera[2]);
        }
    }
    for (int Pass = 0; Pass < 2; Pass++) {
        const float Strength = Pass == 0 ? AddStrength : LitStrength;
        if (!(Strength > 0.0f)) continue;
        Data[1][1] = Strength;
        IDirect3DDevice9_SetPixelShaderConstantF(D, 0, &Data[0][0], 4);
        IDirect3DDevice9_SetRenderState(D, D3DRS_SRCBLEND, Pass == 0 ? D3DBLEND_ONE : D3DBLEND_DESTCOLOR);
        RiotDeviceRepairTable(D, "the overlay's states");
        if (Indexed) IDirect3DDevice9_DrawIndexedPrimitive(D, (D3DPRIMITIVETYPE)Type, Base, Min, Vertices, Start, Count);
        else IDirect3DDevice9_DrawPrimitive(D, (D3DPRIMITIVETYPE)Type, Start, Count);
        RiotDeviceRepairTable(D, "the overlay's draw");
    }
    IDirect3DStateBlock9_Apply(FresnelSaved);
    RiotFlashlightShadowHold(0);
    RiotDeviceRepairTable(D, "Apply");
    if (!FresnelDraws) { memcpy(FresnelFirstCamera, Camera, sizeof Camera); Log("[fresnel] the first overlay draw: the camera in the object's space (%g, %g, %g), %s draw, %u vertices, %u primitives", (double)Camera[0], (double)Camera[1], (double)Camera[2], Indexed ? "indexed" : "plain", Vertices, Count); }
    FresnelDraws++; FresnelByKind[Kind]++;
}

static int FresnelWanted(void) { return FresnelOn && !FresnelGaveUp && ((CurrentSpot && CurrentSpot->PlainTransform) || (CurrentDirectional && CurrentDirectional->Plain)); }

/* 0.6.70l: the stage-0 texture of the draw decides, by the package of the resource it was made from. With no texture made inside the reader so far there is nothing to go by and every draw counts. */
/* 0.6.70aa: [AdvancedVideo] sFresnelTextures (textures that get the rim whatever their package) and sFresnelExcludeTextures (never), ids as package_resource like [Water]. */
#define FresnelMostIds 64
static unsigned long FresnelOnlyIds[FresnelMostIds], FresnelNeverIds[FresnelMostIds];
static unsigned FresnelOnlyCount, FresnelNeverCount;
static unsigned FresnelParseIds(const char *Text, unsigned long *Out) {
    unsigned Count = 0;
    for (const char *P = Text; *P && Count < FresnelMostIds; ) {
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
static int FresnelIdIn(const unsigned long *List, unsigned Count, unsigned long Id) { for (unsigned I = 0; I < Count; I++) if (List[I] == Id) return 1; return 0; }

static int FresnelPackageOk(void) {
    if (!FresnelPackageMask && !FresnelOnlyCount && !FresnelNeverCount) return 1;
    if (!TexturesInReader) return 1;
    const DWORD Id = TextureMapGet(StageZeroTexture);
    if (Id && FresnelNeverCount && FresnelIdIn(FresnelNeverIds, FresnelNeverCount, Id)) { FresnelPackageRefused++; return 0; }
    if (Id && FresnelOnlyCount && FresnelIdIn(FresnelOnlyIds, FresnelOnlyCount, Id)) { FresnelPackageAllowed++; return 1; }
    if (!FresnelPackageMask) return 1;
    const unsigned Package = Id ? (unsigned)(Id >> 16) : 64u;
    FresnelByPackage[Package < 64 ? Package : 64]++;
    if (Id && Package < 64 && (FresnelPackageMask >> Package & 1)) { FresnelPackageAllowed++; return 1; }
    FresnelPackageRefused++;
    return 0;
}


/* 0.6.70d: after the overlay has started, why a draw did not get one (the first few are logged). */
static void FresnelNoteNotWanted(void) {
    if (!FresnelOn || !FresnelDraws || FresnelWanted()) return;
    FresnelNotWanted++;
}

static HRESULT STDMETHODCALLTYPE WatchedDraw(void *Self, DWORD Type, UINT Start, UINT Count) {
    if (RiotFlashlightShadowBusy()) { FresnelPassThrough++; return OriginalDraw(Self, Type, Start, Count); }
    BigFlush();
    NoteGlow();
    if (SkipMask && SkipThisDraw(Self)) return S_OK;
    if (SurveyOn) SurveyDraw(Self, 0, Count);
    LightsDump(Self, 0, Count, Count);
    BigNote(Self, 0, Type, 0, Count);
    if (TraceVertices) TraceDraw(Self, 0, 0, Count);
    int Projected = 0;
    if (CurrentSpot && RiotFlashlightShadowWanted()) {
        if (CurrentSpot->PlainTransform) { SpotFalloff = Constants[CurrentSpot->Slot + 1][3] / (ReachScale * ReachScale); RiotFlashlightShadowNoteColour(Constants[CurrentSpot->Slot + 2]); RiotFlashlightShadowRecord(Self, 0, Type, 0, 0, 0, Start, Count, (const float (*)[4])Constants, CurrentSpot->Slot, CurrentSpot->Rewritten); }
        else RiotFlashlightShadowSkip();
    } else if (CurrentProjection && RiotFlashlightShadowWanted()) Projected = RecordProjected(Self, 0, Type, 0, 0, 0, Start, Count);
    const int Ours = Prepare(Self);
    const int Receives = !Ours && Projected && PrepareProjection(Self);
    const int Directional = !Ours && CurrentDirectional && PrepareDirectional(Self);
    const HRESULT Result = OriginalDraw(Self, Type, Start, Count);
    if (Ours) OriginalSetPixelShader(Self, NULL);
    if (Receives) { OriginalSetPixelShader(Self, NULL); OriginalSetVertexShader(Self, CurrentProjection->Shader); }
    if (Ours == 2) OriginalSetVertexShader(Self, CurrentSpot->Shader);
    if (Directional) { OriginalSetPixelShader(Self, NULL); OriginalSetVertexShader(Self, CurrentDirectional->Shader); }
    if (FresnelWanted() && FresnelPackageOk()) FresnelDraw(Self, 0, Type, 0, 0, 0, Start, Count, CurrentSpot ? 0 : 1);
    else FresnelNoteNotWanted();
    return Result;
}

static HRESULT STDMETHODCALLTYPE WatchedDrawIndexed(void *Self, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Count) {
    if (RiotFlashlightShadowBusy()) { FresnelPassThrough++; return OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Count); }
    BigFlush();
    NoteGlow();
    if (SkipMask && SkipThisDraw(Self)) return S_OK;
    if (SurveyOn) SurveyDraw(Self, 1, Count);
    LightsDump(Self, 1, Vertices, Count);
    BigNote(Self, 1, Type, Vertices, Count);
    if (TraceVertices) TraceDraw(Self, 1, Vertices, Count);
    if (RiotFlashlightShadowWanted()) RiotFlashlightShadowNoteConsumer(Self, Base, Start, Count);
    int Projected = 0;
    if (CurrentSpot && RiotFlashlightShadowWanted()) {
        if (CurrentSpot->PlainTransform) { SpotFalloff = Constants[CurrentSpot->Slot + 1][3] / (ReachScale * ReachScale); RiotFlashlightShadowNoteColour(Constants[CurrentSpot->Slot + 2]); RiotFlashlightShadowRecord(Self, 1, Type, Base, Min, Vertices, Start, Count, (const float (*)[4])Constants, CurrentSpot->Slot, CurrentSpot->Rewritten); }
        else RiotFlashlightShadowSkip();
    } else if (CurrentProjection && RiotFlashlightShadowWanted()) Projected = RecordProjected(Self, 1, Type, Base, Min, Vertices, Start, Count);
    if (!CurrentSpot && !CurrentProjection && RiotFlashlightShadowWanted()) RecordCutout(Self, 1, Type, Base, Min, Vertices, Start, Count);
    const int Ours = Prepare(Self);
    const int Receives = !Ours && Projected && PrepareProjection(Self);
    const int Directional = !Ours && CurrentDirectional && PrepareDirectional(Self);
    const HRESULT Result = OriginalDrawIndexed(Self, Type, Base, Min, Vertices, Start, Count);
    if (Ours) OriginalSetPixelShader(Self, NULL);
    if (Receives) { OriginalSetPixelShader(Self, NULL); OriginalSetVertexShader(Self, CurrentProjection->Shader); }
    if (Ours == 2) OriginalSetVertexShader(Self, CurrentSpot->Shader);
    if (Directional) { OriginalSetPixelShader(Self, NULL); OriginalSetVertexShader(Self, CurrentDirectional->Shader); }
    if (FresnelWanted() && FresnelPackageOk()) FresnelDraw(Self, 1, Type, Base, Min, Vertices, Start, Count, CurrentSpot ? 0 : 1);
    else FresnelNoteNotWanted();
    return Result;
}

static int HookSlot(DWORD *Vtable, int Slot, void *Ours, void **Original) {
    *Original = (void *)(size_t)Vtable[Slot];
    const DWORD Value = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &Value, 4);
}

/* When Direct3D refuses the shader: makes shaders of the first K instructions plus `mov oC0, r0` and logs the first K it refuses, which
 * is the instruction it does not accept (from the texld on, r0 is written, so a prefix is a complete shader). */
static void FindRefusedInstruction(void *Device, const DWORD *Code) {
    static DWORD Prefix[1024];
    unsigned T = 1, Index = 0, Texld = 0;
    while (Code[T] != 0x0000FFFF && Index < 700) {
        const DWORD Opcode = Code[T] & 0xFFFF;
        const unsigned Length = (Code[T] >> 24) & 0xF;
        const unsigned Start = T;
        T += 1 + Length;
        if (Opcode == 0x42) Texld = 1;
        if (!Texld) { Index++; continue; }
        memcpy(Prefix, Code, T * sizeof(DWORD));
        Prefix[T] = 0x02000001; Prefix[T + 1] = 0x800F0800; Prefix[T + 2] = 0x80E40000; Prefix[T + 3] = 0x0000FFFF;
        IDirect3DPixelShader9 *Shader = NULL;
        const HRESULT Result = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, Prefix, &Shader);
        if (Shader) IDirect3DPixelShader9_Release(Shader);
        if (FAILED(Result)) {
            Log("[pixellight] the first instruction Direct3D refuses is number %u of the shader (opcode 0x%02lX, %u operand tokens: %08lX %08lX %08lX %08lX %08lX)", Index,
                (unsigned long)Opcode, Length, (unsigned long)Code[Start + 1], (unsigned long)Code[Start + 2], (unsigned long)Code[Start + 3],
                (unsigned long)(Length > 2 ? Code[Start + 4] : 0), (unsigned long)(Length > 3 ? Code[Start + 5] : 0));
            return;
        }
        Index++;
    }
    Log("[pixellight] every prefix of the shader is accepted, so the refusal is in how the whole is put together (more than 4 levels, a limit of the shader as a whole)");
}

/* Makes the shader and puts the hooks in; 0 when it cannot be (the mode then falls back to 2). */
static int StartPixelPath(void *Device) {
    IDirect3DPixelShader9 *Shader = NULL;
    HRESULT Result = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, (const DWORD *)RiotShaderSpotLight, &Shader);
    Log("[pixellight] the flashlight pixel shader (ps_2_0, %u dwords): CreatePixelShader answered 0x%08lX%s", RiotShaderSpotLightDwords,
        (unsigned long)Result, SUCCEEDED(Result) ? " (taken)" : " (REFUSED)");
    if (FAILED(Result) || !Shader) { FindRefusedInstruction(Device, (const DWORD *)RiotShaderSpotLight); return 0; }
    /* The filtered shadow: the same shader with the one read of the depth map replaced by a grid of them (Tools/MakeSoftSpotLight.py),
     * which needs ps_2_x. Where the device refuses it the plain one stays. */
    SpotBaseCode = RiotShaderSpotLight; SpotBaseDwords = RiotShaderSpotLightDwords;
    ConeWall = IniInt("AdvancedVideo", "FlashlightCone", 0);
    ConeNear = IniFloat("AdvancedVideo", "FlashlightConeNear", 0.05f); ConeFar = IniFloat("AdvancedVideo", "FlashlightConeFar", 0.30f); ConeMinWidth = IniFloat("AdvancedVideo", "FlashlightConeNearWidth", 1.5f);
    if (ConeNear < 0.0f) ConeNear = 0.0f;
    if (ConeFar < ConeNear + 0.001f) ConeFar = ConeNear + 0.001f;   /* 0.6.48t: fractions of the flashlight's reach */
    if (ConeMinWidth < 0.05f) ConeMinWidth = 0.05f;
    if (ConeMinWidth > 4.0f) ConeMinWidth = 4.0f;   /* below 1 the cone closes near a wall, above 1 it opens */
    int Filter = RiotFlashlightShadowFilterWanted();
    int Near = RiotFlashlightShadowCascadeWanted() && RiotFlashlightShadowWanted();   /* 0.6.76a: the shaders that also read the near map; filters 1, 2 and 4 only */
    while (Filter) {
        const int UseNear = Near && Filter != 3;   /* 0.6.71: 3 is PCSS; a card that refuses it is tried with 2, the 4 x 4 filter; 0.6.75a: 4 is the rotated 16-tap disc, tried with 2 as well */
        IDirect3DPixelShader9 *Filtered = NULL;
        const DWORD *const Code = (const DWORD *)(UseNear ? (Filter == 4 ? RiotShaderSpotLightRotNear : Filter == 2 ? RiotShaderSpotLightSoftNear : RiotShaderSpotLightSmoothNear) :
                                                  Filter == 4 ? RiotShaderSpotLightRot : Filter == 3 ? RiotShaderSpotLightPcss : Filter == 2 ? RiotShaderSpotLightSoft : RiotShaderSpotLightSmooth);
        const unsigned Dwords = UseNear ? (Filter == 4 ? RiotShaderSpotLightRotNearDwords : Filter == 2 ? RiotShaderSpotLightSoftNearDwords : RiotShaderSpotLightSmoothNearDwords) :
                                Filter == 4 ? RiotShaderSpotLightRotDwords : Filter == 3 ? RiotShaderSpotLightPcssDwords : Filter == 2 ? RiotShaderSpotLightSoftDwords : RiotShaderSpotLightSmoothDwords;
        Result = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, Code, &Filtered);
        Log("[pixellight] [AdvancedVideo] FlashlightShadowFilter=%d: the flashlight pixel shader%s with the %s shadow (ps_2_x, %u dwords): CreatePixelShader answered 0x%08lX%s",
            Filter, UseNear ? " (with the near map)" : "", Filter == 4 ? "rotated disc (16 taps, turned per pixel)" : Filter == 3 ? "PCSS (soft, contact-hardening)" : Filter == 2 ? "soft, 4 x 4 texels" : "smooth, 2 x 2 texels", Dwords, (unsigned long)Result, SUCCEEDED(Result) && Filtered ? " (taken)" : Filter >= 3 ? " (REFUSED: the 4 x 4 shadow is tried)" : " (REFUSED: the plain shadow stays)");
        if (SUCCEEDED(Result) && Filtered) { IDirect3DPixelShader9_Release(Shader); Shader = Filtered; RiotFlashlightShadowFilterUsed(Filter); SpotBaseCode = Code; SpotBaseDwords = Dwords; RiotFlashlightShadowCascadeUsed(0, UseNear); break; }
        D3DCAPS9 Caps;
        if (SUCCEEDED(IDirect3DDevice9_GetDeviceCaps((IDirect3DDevice9 *)Device, &Caps)))
            Log("[pixellight] the device's pixel shader version %lu.%lu; ps_2_x limits: caps 0x%lX, %ld temporaries, %ld instruction slots, flow control %ld static / %ld dynamic",
                (unsigned long)D3DSHADER_VERSION_MAJOR(Caps.PixelShaderVersion), (unsigned long)D3DSHADER_VERSION_MINOR(Caps.PixelShaderVersion),
                (unsigned long)Caps.PS20Caps.Caps, (long)Caps.PS20Caps.NumTemps, (long)Caps.PS20Caps.NumInstructionSlots,
                (long)Caps.PS20Caps.StaticFlowControlDepth, (long)Caps.PS20Caps.DynamicFlowControlDepth);
        FindRefusedInstruction(Device, Code);
        if (UseNear) { Near = 0; Log("[pixellight] the shader with the near map was refused: the cascade is off, the full map alone is read"); continue; }   /* 0.6.76a: the same filter without it */
        if (Filter >= 3) { Filter = 2; continue; }
        break;
    }
    if (ConeWall) {   /* 0.6.48q */
        const unsigned Made = MakeCone(SpotBaseCode, SpotBaseDwords);
        IDirect3DPixelShader9 *Closed = NULL;
        const HRESULT Answer = Made ? IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, (const DWORD *)ConeCode, &Closed) : (HRESULT)0x80004005;
        if (SUCCEEDED(Answer) && Closed) { IDirect3DPixelShader9_Release(Shader); Shader = Closed; SpotBaseCode = ConeCode; SpotBaseDwords = Made; ConeDwords = Made; }
        else ConeWall = 0;
        Log("[pixellight] [AdvancedVideo] FlashlightCone=1: the cone has %.2f of its width between %.3f and %.3f of the reach from a wall (below 1 it closes, above 1 it opens) (ps_2_x, %u dwords): %s (0x%08lX)", ConeMinWidth, ConeNear, ConeFar, Made,
            ConeWall ? "taken" : "NOT MADE; the cone is the game's", (unsigned long)Answer);
    }
    MaskReceive = IniInt("AdvancedVideo", "FlashlightWorldShadow", 1);
    MaskView = IniInt("Debug", "MaskShadowView", 0);
    if (MaskReceive && MaskView) Log("[pixellight] [Debug] MaskShadowView=%d: the mask of the cone is %s", MaskView, MaskView == 1 ? "replaced by the shadow alone (the world is lit where the flashlight reaches, whatever the cone)" : "replaced by the shadow upside down (only what is in shadow is lit)");
    if (MaskReceive && RiotFlashlightShadowWanted()) {   /* 0.6.51k: the cone's mask (the world) reads the depth map; the filtered one where the flashlight's own shader is filtered */
        const int Soft = Filter && SpotBaseCode != RiotShaderSpotLight;
        const int Rot = Soft && Filter == 4;   /* 0.6.75a: the rotated disc, as the flashlight's own shader has it */
        const int Pcss = Soft && Filter == 3;   /* 0.6.71: the mask searches for blockers too, so it agrees with the flashlight's own pixels */
        const int Wide = Soft && Filter == 2;   /* 0.6.51z: the 4 x 4 block, as the flashlight's own shader has it */
        const DWORD *const Code = (const DWORD *)(Rot ? RiotShaderMaskShadowRot : Pcss ? RiotShaderMaskShadowPcss : Wide ? RiotShaderMaskShadowSoft4 : Soft ? RiotShaderMaskShadowSoft : RiotShaderMaskShadow);
        const unsigned Dwords = Rot ? RiotShaderMaskShadowRotDwords : Pcss ? RiotShaderMaskShadowPcssDwords : Wide ? RiotShaderMaskShadowSoft4Dwords : Soft ? RiotShaderMaskShadowSoftDwords : RiotShaderMaskShadowDwords;
        int MaskLevel = Rot ? 4 : Pcss ? 3 : Wide ? 2 : Soft ? 1 : 0;
        const int MaskNear = Near && (Rot || Wide || (Soft && !Pcss));   /* 0.6.76a */
        HRESULT Answer = (HRESULT)0x80004005;
        if (MaskNear) {
            const DWORD *const NearCode = (const DWORD *)(Rot ? RiotShaderMaskShadowRotNear : Wide ? RiotShaderMaskShadowSoft4Near : RiotShaderMaskShadowSoftNear);
            Answer = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, NearCode, &MaskPixel);
            Log("[pixellight] the mask of the flashlight's cone with the near map (%u dwords): CreatePixelShader answered 0x%08lX%s", Rot ? RiotShaderMaskShadowRotNearDwords : Wide ? RiotShaderMaskShadowSoft4NearDwords : RiotShaderMaskShadowSoftNearDwords, (unsigned long)Answer, SUCCEEDED(Answer) && MaskPixel ? " (taken)" : " (REFUSED: the mask reads the full map alone)");
            if (SUCCEEDED(Answer) && MaskPixel) RiotFlashlightShadowCascadeUsed(1, 1);
            else MaskPixel = NULL;
        }
        if (!MaskPixel) Answer = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, Code, &MaskPixel);
        if (FAILED(Answer) && (Pcss || Rot)) {   /* a card that refuses the PCSS (or rotated) mask keeps the 4 x 4 one (the constants follow MaskLevel, see RiotFlashlightShadowMaskFilterUsed) */
            Log("[pixellight] the mask's PCSS or rotated shadow (%u dwords) was refused (0x%08lX): the 4 x 4 one is used", Dwords, (unsigned long)Answer);
            Answer = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, (const DWORD *)RiotShaderMaskShadowSoft4, &MaskPixel);
            MaskLevel = 2;
        }
        if (FAILED(Answer) && MaskLevel == 2) {   /* a card that refuses the wide block keeps the 2 x 2 one */
            Log("[pixellight] the mask's 4 x 4 shadow was refused (0x%08lX): the 2 x 2 one is used", (unsigned long)Answer);
            Answer = IDirect3DDevice9_CreatePixelShader((IDirect3DDevice9 *)Device, (const DWORD *)RiotShaderMaskShadowSoft, &MaskPixel);
            MaskLevel = 1;
            Log("[pixellight] [AdvancedVideo] FlashlightWorldShadow=1: the mask of the flashlight's cone reads the shadow (2 x 2 texels, ps_2_x, %u dwords): CreatePixelShader answered 0x%08lX%s", RiotShaderMaskShadowSoftDwords, (unsigned long)Answer, SUCCEEDED(Answer) && MaskPixel ? " (taken)" : " (REFUSED: the mask stays the game's)");
        } else
        Log("[pixellight] [AdvancedVideo] FlashlightWorldShadow=1: the mask of the flashlight's cone reads the shadow (%s, %u dwords): CreatePixelShader answered 0x%08lX%s", MaskLevel == 4 ? "rotated disc, ps_2_x" : MaskLevel == 3 ? "PCSS, ps_2_x" : MaskLevel == 2 ? "4 x 4 texels, ps_2_x" : MaskLevel == 1 ? "2 x 2 texels, ps_2_x" : "one read, ps_2_0",
            Dwords, (unsigned long)Answer, SUCCEEDED(Answer) && MaskPixel ? " (taken)" : " (REFUSED: the mask stays the game's)");
        if (SUCCEEDED(Answer)) RiotFlashlightShadowMaskFilterUsed(MaskLevel);
        if (FAILED(Answer)) MaskPixel = NULL;
    }
    OurPixel = Shader;
    DWORD *const Vtable = *(DWORD **)Device;
    OriginalSetPixelConstant = (SetPixelConstantType)(size_t)Vtable[SlotSetPixelShaderConstantF];
    const int Ok = HookSlot(Vtable, SlotSetVertexShaderConstantF, (void *)WatchedSetVertexConstant, (void **)&OriginalSetVertexConstant) &&
                   HookSlot(Vtable, SlotSetVertexShader, (void *)WatchedSetVertexShader, (void **)&OriginalSetVertexShader) &&
                   HookSlot(Vtable, SlotSetPixelShader, (void *)WatchedSetPixelShader, (void **)&OriginalSetPixelShader) &&
                   HookSlot(Vtable, SlotSetTextureStageState, (void *)WatchedSetStage, (void **)&OriginalSetStage) &&
                   HookSlot(Vtable, SlotSetTexture, (void *)WatchedSetTexture, (void **)&OriginalSetTexture) &&
                   HookSlot(Vtable, SlotDrawPrimitive, (void *)WatchedDraw, (void **)&OriginalDraw) &&
                   HookSlot(Vtable, SlotDrawIndexedPrimitive, (void *)WatchedDrawIndexed, (void **)&OriginalDrawIndexed);
    Log("[pixellight] the pixel path watches constants, shaders, stages, textures and draws: %s", Ok ? "ok" : "FAILED");
    if (Ok && (FresnelPackageMask || FresnelOnlyCount || FresnelNeverCount)) {   /* 0.6.70l */
        const int Reads = RiotTextureWatchReads();
        const int Created = HookSlot(Vtable, SlotCreateTexture, (void *)WatchedCreateTexture, (void **)&OriginalCreateTexture);
        Log("[fresnel] [AdvancedVideo] sFresnelPackages=%s: the game's texture reader watched: %s, CreateTexture watched: %s", FresnelPackageText, Reads ? "ok" : "FAILED", Created ? "ok" : "FAILED");
        if (!Reads || !Created) FresnelPackageMask = 0;
    }
    StageDefaults();
    return Ok;
}

/* 0.6.51e: a vs_1_1 shader that runs the position (v0) through c4, c5 and c6 with three dp4 in a row, the projection of the flashlight's cone onto the world in Ties That Bind, and starts with
 * m4x4 r0, v0, c0 (a plain transform). The game writes the cone's mask with these: colour write alpha only, one draw for each piece of the world the flashlight reaches. */
static int ProjectionArguments(DWORD Opcode) {   /* destination and sources of a vs_1_1 instruction; -1 when unknown */
    switch (Opcode) {
    case 0: return 0;
    case 1: case 6: case 7: case 14: case 15: case 16: case 19: case 31: case 78: case 79: return 2;
    case 2: case 3: case 5: case 8: case 9: case 10: case 11: case 12: case 13: case 17: case 20: case 21: case 22: case 23: case 24: return 3;
    case 4: case 18: return 4;
    }
    return -1;
}


static int IsProjectionShader(const DWORD *Code) {
    if ((Code[0] & 0xFFFF0000u) != 0xFFFE0000u || ((Code[0] >> 8) & 0xFF) != 1) return 0;
    int Matrix = 0, Plain = 0, Seen = 0;
    const DWORD *T = Code + 1;
    for (int Step = 0; Step < 512; Step++) {
        const DWORD Opcode = *T & 0xFFFF;
        if (Opcode == 0xFFFF) break;
        if (Opcode == 0xFFFE) { T += 1 + ((*T >> 16) & 0x7FFF); continue; }
        const int Arguments = ProjectionArguments(Opcode);
        if (Arguments < 0) return 0;
        if (Opcode != 31 && !Seen) { Seen = 1; Plain = Opcode == 20 && RegisterType(T[2]) == 1 && (T[2] & 0x7FF) == 0 && RegisterType(T[3]) == 2 && (T[3] & 0x7FF) == 0; }
        if (Opcode == 9 && RegisterType(T[2]) == 1 && (T[2] & 0x7FF) == 0 && RegisterType(T[3]) == 2 && (T[3] & 0x7FF) == (DWORD)(4 + Matrix) && Matrix < 3) Matrix++;
        T += 1 + Arguments;
    }
    return Matrix == 3 && Plain;
}

/* 0.6.51k: the same shader with the object-space position and normal sent out in oT1 and oT2 (the mask writes oT0 only, and reads the normal from v3 itself), for the draws that read the shadow. */
static void AddProjectionShader(void *Self, const DWORD *Code, void *Shader) {
    SpotShader *const E = NewEntry(Shader);
    if (!E) return;
    E->Kind = 2; E->PlainTransform = 1; ProjectionShaders++;
    static DWORD Changed[1024];
    unsigned Length = 1, Real = 0;
    for (const DWORD *T = Code + 1; Length < 1000; ) {
        const DWORD Opcode = *T & 0xFFFF;
        if (Opcode == 0xFFFF) break;
        const unsigned Size = Opcode == 0xFFFE ? 1 + ((*T >> 16) & 0x7FFF) : 1 + (unsigned)ProjectionArguments(Opcode);
        if (Opcode != 0xFFFE) Real++;
        Length += Size; T += Size;
    }
    if (Real + 2 > VertexLimit || Length + 7 > 1024 || !OriginalCreateVertex) return;
    static const DWORD Outputs[6] = { 0x00000001, 0xE0070001, 0x90E40000, 0x00000001, 0xE0070002, 0x90E40003 };   /* mov oT1.xyz, v0 / mov oT2.xyz, v3 */
    memcpy(Changed, Code, Length * sizeof(DWORD));   /* everything before the end token (Length counts the version token) */
    memcpy(Changed + Length, Outputs, sizeof Outputs);
    Changed[Length + 6] = 0x0000FFFF;
    void *Second = NULL;
    const HRESULT Made = OriginalCreateVertex(Self, Changed, &Second);
    if (SUCCEEDED(Made) && Second) { E->Variant = Second; ProjectionVariants++; }
}

static HRESULT STDMETHODCALLTYPE WatchedCreateVertex(void *Self, const DWORD *Code, void **Shader) {
    Found F;
    RiotHitchNoteVertexShader();
    static DWORD Changed[4096];
    if (Code) AnalyseShader(Code, &F);
    if (Code && SpotRewriteMode && F.Blocks && F.Fits && F.Real + 2 + FogReserve <= VertexLimit && F.HighestTexture <= 0 && !F.UsesR11 && F.Length + 8 <= 4096) {
        Rewrite(Code, &F, Changed);
        const HRESULT Result = OriginalCreateVertex(Self, Changed, Shader);
        if (SUCCEEDED(Result)) {
            Rewritten++;
            if (SpotRewriteMode == 3 && Shader && *Shader) {
                AddSpotShader(*Shader, F.Slot, F.Cap, F.PlainTransform, 1);
                /* 0.6.48o: a spot with other lights among them (D, P, G): a second vertex shader that sends all of them out, and the flashlight's pixel shader with them in */
                if (DirectionalMode && F.Lights && F.Spots == 1 && F.Blocks == 1 && F.Lights <= MostSpotLightList && F.Real + 2 + (unsigned)F.Gates + FogReserve <= VertexLimit && F.Length + 8 + 3 * (unsigned)F.Gates <= 4096) {
                    static DWORD Variant[4096];
                    void *Second = NULL;
                    RewriteSpotLights(Code, &F, Variant);
                    const HRESULT Made = OriginalCreateVertex(Self, Variant, &Second);
                    void *const Pixel = SUCCEEDED(Made) && Second ? SpotLightPixelFor(Self, F.Order) : NULL;
                    if (Pixel) { SpotLightShaders++; AddSpotLights(*Shader, Second, Pixel, &F); }
                    else SpotLightRefused++;
                    if (!Pixel || SpotLightLines < 8) {   /* every one that was not made is logged (0.6.48p), the first few that were as well */
                        SpotLightLines++;
                        Log("[pixellight] shader #%u has a spot and the lights %s (first at c%d; %d gate(s), %u instructions, %u dwords): the variant with all of them out was %s (0x%08lX), the pixel shader %s", ShadersSeen - 1, F.Order,
                            F.LightSlot[0], F.Gates, F.Real, F.Length, SUCCEEDED(Made) && Second ? "made" : "REFUSED by Direct3D", (unsigned long)Made, Pixel ? "is ready" : "is not");
                    }
                }
            }
            if (RewriteLines < 8) { RewriteLines++; Log("[pixellight] shader #%u rewritten (mode %d): %u dwords became %u", ShadersSeen - 1, SpotRewriteMode, F.Length, F.Length + 7); }
            return Result;
        }
        Refused++;
        Log("[pixellight] shader #%u REFUSED by Direct3D after the change (0x%08lX): %u instructions, %u dwords, %d spot block(s); made again as the game wrote it",
            ShadersSeen - 1, (unsigned long)Result, F.Real, F.Length, F.Blocks);
    }
    if (Code && DirectionalMode && F.Lights && !F.Blocks && !F.Spots && F.Real + (F.Points ? 2 : 1) + (unsigned)F.Gates + FogReserve <= VertexLimit && F.HighestTexture <= 0 && !F.UsesR11 && F.Length + 7 + 3 * (unsigned)F.Gates <= 4096) {
        const HRESULT Game = OriginalCreateVertex(Self, Code, Shader);
        if (FAILED(Game) || !Shader || !*Shader) return Game;
        ForgetShader(*Shader);
        void *Variant = NULL;
        RewriteDirectional(Code, &F, Changed);
        const HRESULT Made = OriginalCreateVertex(Self, Changed, &Variant);
        void *const Pixel = SUCCEEDED(Made) && Variant ? LightPixelFor(Self, F.Order) : NULL;
        if (Pixel) { DirectionalShaders++; AddDirectionalShader(*Shader, Variant, Pixel, &F); }
        else DirectionalRefused++;
        if (DirectionalLines < 8) {
            DirectionalLines++;
            Log("[pixellight] shader #%u has only the lights %s, first at c%d: the variant without them was %s, the pixel shader %s", ShadersSeen - 1, F.Order, F.LightSlot[0],
                SUCCEEDED(Made) && Variant ? "made" : "REFUSED by Direct3D", Pixel ? "is ready" : "is not");
        }
        return Game;
    }
    const HRESULT Result = OriginalCreateVertex(Self, Code, Shader);
    if (SUCCEEDED(Result) && Shader && *Shader) ForgetShader(*Shader);
    if (SUCCEEDED(Result) && Code && Shader && *Shader && RiotFlashlightShadowWanted() && IsProjectionShader(Code)) AddProjectionShader(Self, Code, *Shader);
    /* A shader with a spot block that was left as the game made it (a second texture coordinate set, too long...): its draws are still lit by the flashlight
     * and still block it, so the shadow map wants them. */
    if (SUCCEEDED(Result) && Code && SpotRewriteMode == 3 && F.Blocks && RiotFlashlightShadowWanted() && Shader && *Shader) AddSpotShader(*Shader, F.Slot, F.Cap, F.PlainTransform, 0);
    return Result;
}

static void BeforePresent(void *Device) {
    if (FresnelOn && (FresnelPackageMask || FresnelOnlyCount || FresnelNeverCount) && Frames % 600 == 0 && FresnelPackageLines < 4) {   /* 0.6.70l */
        char Text[400]; size_t Used = 0;
        Text[0] = 0;
        for (unsigned Package = 0; Package <= 64 && Used + 24 < sizeof Text; Package++) if (FresnelByPackage[Package])
            Used += (size_t)snprintf(Text + Used, sizeof Text - Used, " %s%u:%u", Package == 64 ? "none" : "", Package == 64 ? 0u : Package, FresnelByPackage[Package]);
        FresnelPackageLines++;
        Log("[fresnel] frame %u, stage-0 textures of the lit draws by package (package:draws):%s; rim given to %u, refused %u; textures made inside the reader %ld, outside %ld",
            Frames, Text, FresnelPackageAllowed, FresnelPackageRefused, (long)TexturesInReader, (long)TexturesOutside);
    }
    if (ShadowProbe && ProbeTotal && Frames % 300 == 5) {
        Log("[shadowprobe] frame %u: %u flashlight draws with the pixel shader, %u with the light at the same object-space position as the first, %u elsewhere; the light lands at the same place on the screen in %u",
            Frames, ProbeTotal, ProbeSame, ProbeDifferent, ProbeClipSame);
        ProbeTotal = ProbeSame = ProbeDifferent = ProbeDifferentLines = ProbeClipSame = 0;
    }
    if (DrawSkip) SkipKeys(Frames);
    if (ProjectionShaders && Frames % 300 == 5 && Frames >= 600) Log("[shadowmap] frame %u: %u projected-light vertex shaders seen (%u with the position and normal out for the shadow); %u mask draws given to the depth map so far, %u projected draws that were not a mask, %u poses that could not be solved; mask draws that read the depth map %u, left as the game made them for want of a map %u",
        Frames, ProjectionShaders, ProjectionVariants, ProjectionRecorded, ProjectionOther, ProjectionFlat, MaskReceived, MaskNoMap);
    if (Frames % 300 == 5 && Frames >= 300) Log("[shadowmap] frame %u: cut-out draws of vertex shaders without a spot block or a mask given to the depth map so far: %u (%u of them with the pose of a spot draw, the rest with a mask draw's), left out for want of a pose: %u; mask draws given to the map so far: %u", Frames, CutoutRecorded, CutoutSpotPose, CutoutNoPose, ProjectionRecorded);
    RiotFlashlightShadowEndFrame(Device, Frames);
    if (SurveyOn) { SurveyWrite(Frames); SurveyOn = 0; SurveyUsed = 0; SurveyTexturesUsed = 0; SurveyLost = 0; SurveyDraws = 0; SurveyLogs++; }
    Frames++;
    SurveyOn = DrawSurvey && SurveyLogs < 10 && Frames >= 600 && Frames % 300 == 100;
    if ((Frames != 600 && Frames != 1800 && Frames != 3600) || SummariesWritten >= 3) return;
    SummariesWritten++;
    Log("[pixellight] frame %u: %u vertex shaders seen, %u not understood, %u with a spot block (%u with two or more), %u of those without room for 2 more instructions, %u read c30 and have no block",
        Frames, ShadersSeen, NotUnderstood, WithBlock, WithTwoBlocks, NoRoom, ReadC30NoBlock);
    if (SpotRewriteMode) Log("[pixellight]   rewritten (mode %d): %u shaders, %u refused by Direct3D", SpotRewriteMode, Rewritten, Refused);
    if (SpotRewriteMode == 3) {
        Log("[pixellight]   flashlight draws with the pixel shader: %u; left to the fixed pipeline: %u", PixelDraws, Fallbacks);
        for (int I = 0; I < ReasonCount; I++) if (Reasons[I]) Log("[pixellight]     %u: %s", Reasons[I], ReasonName[I]);
    }
    LogLightCombinations();
    if (DirectionalMode) {
        Log("[pixellight]   directional per pixel: %u vertex shaders have only directional lights (%u variants refused by Direct3D); %u draws with the pixel shader, %u left to the vertex light",
            DirectionalShaders, DirectionalRefused, DirectionalDraws, DirectionalFallbacks);
        Log("[pixellight]     (%u of the draws with the pixel shader have point lights)", PointDraws);
        for (int I = 0; I < ReasonCount; I++) if (DirectionalReasons[I]) Log("[pixellight]     %u: %s", DirectionalReasons[I], ReasonName[I]);
        Log("[pixellight]   spot with other lights per pixel: %u vertex shaders (%u not made); %u flashlight draws with them", SpotLightShaders, SpotLightRefused, SpotLightDraws);
        Log("[pixellight]   pixel shaders for lists of lights: %u made, %u not made; %u draws with alpha = texture * the texture factor's%s", LightPixelShaders, LightPixelRefused, FactorDraws,
            LightDebug == 1 ? "; [Debug] LightDebug=1: the lights are black (only the vertex colour)" : LightDebug == 2 ? "; [Debug] LightDebug=2: the vertex colour is dropped (only the lights)" : "");
    }
    LogFallbackKinds();
    if (FresnelOn) Log("[fresnel]   %u overlay draws so far (%u on draws with a spot block, %u on draws with only directional lights), %u skipped for want of a camera in the matrix; %u of them on blended draws (rim scaled by the texture's alpha), %u on alpha-tested draws (pixels dropped like the game's test); left without the rim: %u with no normal, %u with a normal that is not a float3, %u with no float2 texture coordinate%s", FresnelDraws, FresnelByKind[0], FresnelByKind[1], FresnelNoCamera, FresnelBlendedDraws, FresnelTestedDraws, FresnelNoNormal, FresnelOddNormal, FresnelNoTexcoord, FresnelGaveUp ? "; given up" : "");
    Log("[pixellight]   first register of the spot block: c8 %u, c10 %u, c12 %u, c14 %u, others %u", SlotCount[8], SlotCount[10], SlotCount[12], SlotCount[14],
        WithBlock - SlotCount[8] - SlotCount[10] - SlotCount[12] - SlotCount[14]);
}

static void BeforeReset(void *Device) {
    (void)Device;
    if (FresnelSaved) { IDirect3DStateBlock9_Release(FresnelSaved); FresnelSaved = NULL; }
    RiotFlashlightShadowRelease();   /* the depth map lives in the default pool */
}
static void AfterReset(void *Device, long Result) {
    (void)Device; (void)Result;
    if (OurPixel) StageDefaults();   /* a Reset puts every stage state back to its default; the game sets its own again */
}

static void DeviceCreated(void *Device, HWND Window) {
    (void)Window;
    RiotFlashlightShadowStart(Device);
    if (SpotRewriteMode == 3 && !OurPixel && !StartPixelPath(Device)) { SpotRewriteMode = 2; Log("[pixellight] SpotRewrite=3 falls back to 2: nothing is removed from the vertex shaders"); }
    if (SpotRewriteLog && !OriginalCreateVertex) {
        DWORD *const Vtable = *(DWORD **)Device;
        OriginalCreateVertex = (CreateVertexFunctionType)(size_t)Vtable[SlotCreateVertexShader];
        const DWORD Value = (DWORD)(size_t)WatchedCreateVertex;
        Log("[pixellight] CreateVertexShader watched for the spot block: %s", WriteCode((DWORD)(size_t)&Vtable[SlotCreateVertexShader], &Value, 4) ? "ok" : "FAILED");
    }
    if (!IniInt("Debug", "PixelShaderTest", 0)) return;
    IDirect3DDevice9 *const D3D = (IDirect3DDevice9 *)Device;
    IDirect3DPixelShader9 *Shader = NULL;
    const HRESULT Result = IDirect3DDevice9_CreatePixelShader(D3D, (const DWORD *)RiotShaderSpotSelfTest, &Shader);
    Log("[pixellight] test pixel shader (ps_2_0, %u dwords): CreatePixelShader answered 0x%08lX%s", RiotShaderSpotSelfTestDwords,
        (unsigned long)Result, SUCCEEDED(Result) ? " (taken)" : " (REFUSED)");
    if (Shader) IDirect3DPixelShader9_Release(Shader);
}

void RiotPixelLightApply(void) {
    SpotRewriteMode = IniInt("Debug", "SpotRewrite", 0);
    const int PerPixel = IniInt("AdvancedVideo", "PerPixelLightning", IniInt("AdvancedVideo", "LightsPerPixel", 0));   /* 0.6.67b: one key for the flashlight and the lights (FlashlightPerPixel is gone) */
    if (!SpotRewriteMode && PerPixel) SpotRewriteMode = 3;
    SpotRewriteLog = IniInt("Debug", "SpotRewriteTest", 0) || SpotRewriteMode;
    DirectionalMode = SpotRewriteMode == 3 && PerPixel;   /* 0.6.58e: renamed; the old name is still read. The pixel path is the flashlight's */
    LightDebug = DirectionalMode ? IniInt("Debug", "LightDebug", 0) : 0;
    ReachScale = IniFloat("AdvancedVideo", "FlashlightLength", 1.0f);
    BrightnessScale = IniFloat("AdvancedVideo", "FlashlightRadius", 1.0f);
    if (!(ReachScale >= 0.1f)) ReachScale = 0.1f;
    if (ReachScale > 8.0f) ReachScale = 8.0f;
    if (!(BrightnessScale >= 0.0f)) BrightnessScale = 0.0f;
    if (BrightnessScale > 16.0f) BrightnessScale = 16.0f;
    if (SpotRewriteMode == 3) {   /* only the flashlight drawn per pixel can be changed */
        RiotLiveRegister("Flashlight", "Length (x the game's)", "AdvancedVideo", "fFlashlightLength", &ReachScale, 0.25f, 4.0f, 1.0f);
        RiotLiveRegister("Flashlight", "Radius (x the game's)", "AdvancedVideo", "fFlashlightRadius", &BrightnessScale, 0.0f, 8.0f, 1.0f);
        if (ReachScale != 1.0f || BrightnessScale != 1.0f) Log("[pixellight] flashlight: length x%.2f, radius x%.2f ([AdvancedVideo] FlashlightLength, FlashlightRadius)", (double)ReachScale, (double)BrightnessScale);
    }
    FresnelOn = DirectionalMode ? IniInt("AdvancedVideo", "Fresnel", 0) : 0;   /* 0.6.70m: out of [Debug], the values that were found good are the defaults */
    IniText("AdvancedVideo", "FresnelPackages", "10", FresnelPackageText, sizeof FresnelPackageText);
    FresnelPackageMask = DirectionalMode ? ParsePackages(FresnelPackageText) : 0;
    { char Only[256] = "", Never[256] = ""; IniText("AdvancedVideo", "FresnelTextures", "", Only, sizeof Only); IniText("AdvancedVideo", "FresnelExcludeTextures", "", Never, sizeof Never);
      FresnelOnlyCount = DirectionalMode ? FresnelParseIds(Only, FresnelOnlyIds) : 0; FresnelNeverCount = DirectionalMode ? FresnelParseIds(Never, FresnelNeverIds) : 0;
      if (FresnelOn && (FresnelOnlyCount || FresnelNeverCount)) Log("[fresnel] [AdvancedVideo] sFresnelTextures: %u texture(s) get the rim whatever their package (%s); sFresnelExcludeTextures: %u texture(s) never get it (%s)", FresnelOnlyCount, Only, FresnelNeverCount, Never); }
    FresnelPower = IniFloat("AdvancedVideo", "FresnelPower", 16.0f);
    FresnelStrength = IniFloat("AdvancedVideo", "FresnelStrength", 0.213f);
    FresnelLight = IniFloat("AdvancedVideo", "FresnelLight", 1.0f);
    if (!(FresnelLight >= 0.0f)) FresnelLight = 0.0f;
    if (FresnelLight > 1.0f) FresnelLight = 1.0f;
    FresnelLightGain = IniFloat("AdvancedVideo", "FresnelLightGain", 4.0f);
    if (!(FresnelLightGain >= 0.0f)) FresnelLightGain = 0.0f;
    if (!(FresnelPower >= 0.5f)) FresnelPower = 0.5f;
    if (FresnelPower > 16.0f) FresnelPower = 16.0f;
    if (!(FresnelStrength >= 0.0f)) FresnelStrength = 0.0f;
    if (FresnelStrength > 8.0f) FresnelStrength = 8.0f;
    if (DirectionalMode) {   /* live, so the rim can be turned on and tuned in the window (the shaders are made at the first overlay draw) */
        RiotLiveRegisterSwitch("Fresnel", "Fresnel on characters", "AdvancedVideo", "iFresnel", &FresnelOn, 0);
        RiotLiveRegister("Fresnel", "Power (higher = thinner rim)", "AdvancedVideo", "fFresnelPower", &FresnelPower, 0.5f, 16.0f, 16.0f);
        RiotLiveRegister("Fresnel", "Strength", "AdvancedVideo", "fFresnelStrength", &FresnelStrength, 0.0f, 8.0f, 0.213f);
        RiotLiveRegister("Fresnel", "Light (0 = added, 1 = shows the light)", "AdvancedVideo", "fFresnelLight", &FresnelLight, 0.0f, 1.0f, 1.0f);
        RiotLiveRegister("Fresnel", "Light gain (the lit rim is dimmer)", "AdvancedVideo", "fFresnelLightGain", &FresnelLightGain, 0.0f, 16.0f, 4.0f);
        RiotLiveRegister("Fresnel", "Test: first overlay draw of each frame (0 = from the start)", "Debug", "fFresnelFirstDraw", &FresnelFirstDraw, 0.0f, 400.0f, 0.0f);
        RiotLiveRegister("Fresnel", "Test: last overlay draw of each frame (0 = to the end)", "Debug", "fFresnelLastDraw", &FresnelLastDraw, 0.0f, 400.0f, 0.0f);
    }
    if (FresnelOn) Log("[fresnel] [AdvancedVideo] iFresnel=1: the draws whose stage-0 texture is from package(s) %s get a rim of sin^2 of the angle between the normal and the view, to the power %g, times %g, in the texture's own colour", FresnelPackageText, (double)FresnelPower, (double)FresnelStrength);
    ShadowProbe = IniInt("Debug", "ShadowProbe", 0);
    DrawSurvey = IniInt("Debug", "DrawSurvey", 0);
    TraceVertices = IniInt("Debug", "TraceVertices", 0);
    DrawSkip = IniInt("Debug", "DrawSkip", 0);
    if (DrawSkip) Log("[drawskip] [Debug] DrawSkip=1: Ctrl+Shift+1 to 6 leave out the draws of one group each (spot block, lights but no spot, other vertex shader; without and with blending)");
    if (DrawSurvey) Log("[drawsurvey] [Debug] DrawSurvey=1: for one frame in 300 (from frame 600) the draws are grouped by what they are made of and written to the log");
    if (IniInt("Debug", "ShadowMap", 0) && SpotRewriteMode != 3) Log("[shadowmap] [Debug] ShadowMap=1 needs [AdvancedVideo] iPerPixelLightning=1: nothing will be drawn");
    if (!IniInt("Debug", "PixelShaderTest", 0) && !SpotRewriteLog) return;
    static const RiotDeviceHooks Hooks = { DeviceCreated, BeforeReset, AfterReset, BeforePresent, NULL };
    if (!RiotDeviceWatch(&Hooks)) Log("[pixellight] the device could not be watched");
    else Log("[pixellight] PerPixelLightning=%d [Debug] PixelShaderTest=%d SpotRewriteTest=%d SpotRewrite=%d (mode in use): waiting for the device", PerPixel, IniInt("Debug", "PixelShaderTest", 0), SpotRewriteLog, SpotRewriteMode);
}
