/*
 * RiotVertexShader - the vertex shaders the game creates, measured
 *
 * Two jobs, both at IDirect3DDevice9::CreateVertexShader. [Debug] LogVertexShaders measures: it walks every shader and
 * counts, and changes nothing. [Fog] Type = radial (RiotFog asks for it here) rewrites: the fog line of the game's
 * vertex shaders is replaced by one that works from the distance to the camera. Radial and height fog
 * (Docs/Graphics.md) need that line changed, and the game's own text (xvsh\xvsHeaderFog.vsh) cannot be the place to do
 * it, because most shaders are not built from it at run time. What is known, from the decompile of Suffering.exe (PIH):
 *
 *   - The shaders come from two places. FUN_004371c0 reads xvsh\ShaderLibrary.bin (989 entries, with the bytecode
 *     already assembled; an entry above 0xA00 bytes is skipped) and hands each to CreateVertexShader. A key the library
 *     lacks is built from text by FUN_00435810 (the version line, the dcl lines, then xvsHeaderFog and the other pieces,
 *     joined by sprintf), assembled by FUN_004ea708 (D3DX) and created by FUN_00435ef0, from FUN_004373d0, which also
 *     calls SetVertexShader. On that path only types below 7 get a text at all.
 *   - Both reach IDirect3DDevice9::CreateVertexShader (slot 91, vtable offset 0x16C), which is where this module looks.
 *     That slot does not depend on the exe, so what is measured here holds for Ties That Bind too.
 *
 * Measured with it (0.6.36m, level 1a, 3000 frames): 996 shaders are made before the first frame and 28 more during play
 * (shaders built from text), all vs_1_1, and every one of the 1024 writes oFog with the same instruction,
 * mad oFog, -r0.z, c50.z, c50.w, the third instruction after the dcl lines. The largest uses all 128 slots, 43 use
 * more than 120, and no shader touches r9 to r11, c53 or c60 to c79.
 *
 * The rewrite. The matrix in c0..c3 (m4x4 r0, v0, c0) is world x view x projection, with the projection's x and y scales
 * (1.51084 and 3.12317 in play) in the lengths of its first two rows and, in 4 samples, z = w - 32 (the near plane;
 * the far plane is at infinity). So r0.w is the depth of the vertex and r0.x / x scale, r0.y / y scale its other two
 * coordinates in the camera's frame, and the distance is the square root of the sum of their squares. Five
 * instructions give it (c60 is (1 / x scale, 1 / y scale, 0, 1), set from outside; the zero turns r0.z, which is not
 * a camera coordinate, out of the sum):
 *
 *     mul r9, r0, c60        r9 = (x / x scale, y / y scale, 0, w)
 *     dp4 r9.x, r9, r9       the distance squared
 *     rsq r9.y, r9.x         one over the distance
 *     mul r9.x, r9.x, r9.y   the distance
 *     mad oFog, -r9.x, c50.z, c50.w
 *
 * in place of the one mad, so the fog of c50 (start, end, ramp: [Fog] Distance and Ramp) is the same, in the same units,
 * on the distance instead of the depth. r0 is not changed. 4 slots are added, so a shader of 125 slots or more (23 of
 * the 989 in the library) does not fit and keeps the depth fog; that is counted, and so is a shader that Direct3D refuses
 * with the radial instructions in it, which is created again as the game made it.
 *
 * Not known: whether a shader of Ties That Bind is the same (its xvsHeaderFog.vsh is not: it carries the commented-out
 * radial attempts), and how many draws the shaders that do not fit are used for.
 *
 * A vs_1_x shader has no length in its instruction tokens, so the number of operands comes from the opcode; the walk
 * stops at an opcode it does not know and says so. Only version 1.x is walked.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotVertexShader.h"
#include "RiotDevice.h"
#include <stdio.h>
#include <string.h>

enum {
    SlotCreateVertexShader = 91,
    MostTokens = 4096,            /* the longest shader that is walked: far above the 128 slots of vs_1_1 */
    MostLateLines = 40, MostOddLines = 8, MostVariants = 16, MostVersions = 4, MostFogTokens = 8,
    TempRegisters = 12, ConstantRegisters = 256, ConstantRoom = 96,   /* vs_1_1: 12 temporaries, 96 constants */
    RegisterTemp = 0, RegisterInput = 1, RegisterConstant = 2, RegisterAddress = 3, RegisterRasterOut = 4,
    RegisterAttributeOut = 5, RegisterTextureOut = 6, RasterFog = 1,
    TokenEnd = 0xFFFF, TokenComment = 0xFFFE, OpDcl = 0x1F, OpDef = 0x51, OpExpp = 0x4E, OpLogp = 0x4F,
    RelativeBit = 0x2000
};

typedef HRESULT (STDMETHODCALLTYPE *CreateVertexShaderFunctionType)(void *, const DWORD *, void **);
static CreateVertexShaderFunctionType OriginalCreateVertexShader;
static unsigned Frames;
static int Measuring, RadialWanted, RadialMode;   /* RadialMode: 0 linear, 1 exp, 2 exp2 */

/* ================================================================ The instruction set (vs_1_x)
 * Operands counts the destination and the sources. Rows is the number of constant registers a matrix instruction
 * reads and also the number of slots it takes; every other instruction takes one slot (nop none). */
typedef struct { const char *Name; int Operands; int Rows; } OpcodeInfo;
static const OpcodeInfo Opcodes[] = {
    { "nop", 0, 0 }, { "mov", 2, 0 }, { "add", 3, 0 }, { "sub", 3, 0 }, { "mad", 4, 0 }, { "mul", 3, 0 }, { "rcp", 2, 0 },
    { "rsq", 2, 0 }, { "dp3", 3, 0 }, { "dp4", 3, 0 }, { "min", 3, 0 }, { "max", 3, 0 }, { "slt", 3, 0 }, { "sge", 3, 0 },
    { "exp", 2, 0 }, { "log", 2, 0 }, { "lit", 2, 0 }, { "dst", 3, 0 }, { "lrp", 4, 0 }, { "frc", 2, 0 },
    { "m4x4", 3, 4 }, { "m4x3", 3, 3 }, { "m3x4", 3, 4 }, { "m3x3", 3, 3 }, { "m3x2", 3, 2 },
};
static const OpcodeInfo OpcodeExpp = { "expp", 2, 0 }, OpcodeLogp = { "logp", 2, 0 };

static const OpcodeInfo *FindOpcode(unsigned Code) {
    if (Code < sizeof Opcodes / sizeof *Opcodes) return &Opcodes[Code];
    if (Code == OpExpp) return &OpcodeExpp;
    if (Code == OpLogp) return &OpcodeLogp;
    return NULL;
}

/* How many tokens the instruction that starts with Token takes, itself included; 0 when the opcode is not known. */
static unsigned LengthOf(DWORD Token) {
    const unsigned Code = Token & 0xFFFF;
    if (Code == TokenEnd) return 1;
    if (Code == TokenComment) return 1 + ((Token >> 16) & 0x7FFF);
    if (Code == OpDcl) return 3;   /* the usage, then the register */
    if (Code == OpDef) return 6;   /* the register, then four floats */
    const OpcodeInfo *const Info = FindOpcode(Code);
    return Info ? 1 + (unsigned)Info->Operands : 0;
}

static unsigned TypeOf(DWORD Parameter) { return ((Parameter >> 28) & 7) | ((Parameter >> 8) & 0x18); }
static unsigned NumberOf(DWORD Parameter) { return Parameter & 0x7FF; }

/* ================================================================ Text of an instruction, for the log */
static void RegisterName(char *Out, size_t Room, DWORD Parameter) {
    const unsigned Number = NumberOf(Parameter);
    switch (TypeOf(Parameter)) {
    case RegisterTemp: snprintf(Out, Room, "r%u", Number); break;
    case RegisterInput: snprintf(Out, Room, "v%u", Number); break;
    case RegisterConstant:
        if (Parameter & RelativeBit) snprintf(Out, Room, "c[a0.x + %u]", Number);
        else snprintf(Out, Room, "c%u", Number);
        break;
    case RegisterAddress: snprintf(Out, Room, "a%u", Number); break;
    case RegisterRasterOut: snprintf(Out, Room, "%s", Number == 0 ? "oPos" : Number == 1 ? "oFog" : Number == 2 ? "oPts" : "oRast?"); break;
    case RegisterAttributeOut: snprintf(Out, Room, "oD%u", Number); break;
    case RegisterTextureOut: snprintf(Out, Room, "oT%u", Number); break;
    default: snprintf(Out, Room, "reg%u.%u", TypeOf(Parameter), Number); break;
    }
}

static void DestinationText(char *Out, size_t Room, DWORD Parameter) {
    char Name[24], Mask[8] = "";
    RegisterName(Name, sizeof Name, Parameter);
    const unsigned Bits = (Parameter >> 16) & 0xF;
    if (Bits != 0xF) {
        size_t Length = 0;
        Mask[Length++] = '.';
        for (int Index = 0; Index < 4; Index++) if (Bits & (1u << Index)) Mask[Length++] = "xyzw"[Index];
        Mask[Length] = 0;
    }
    snprintf(Out, Room, "%s%s", Name, Mask);
}

static void SourceText(char *Out, size_t Room, DWORD Parameter) {
    char Name[24], Swizzle[8] = "";
    RegisterName(Name, sizeof Name, Parameter);
    const unsigned Bits = (Parameter >> 16) & 0xFF, Modifier = (Parameter >> 24) & 0xF;
    if (Bits != 0xE4) {
        int Letters[4], Count = 4;
        for (int Index = 0; Index < 4; Index++) Letters[Index] = (int)((Bits >> (2 * Index)) & 3);
        while (Count > 1 && Letters[Count - 1] == Letters[Count - 2]) Count--;   /* the last letter stands for the rest */
        Swizzle[0] = '.';
        for (int Index = 0; Index < Count; Index++) Swizzle[1 + Index] = "xyzw"[Letters[Index]];
        Swizzle[1 + Count] = 0;
    }
    if (Modifier == 0) snprintf(Out, Room, "%s%s", Name, Swizzle);
    else if (Modifier == 1) snprintf(Out, Room, "-%s%s", Name, Swizzle);
    else snprintf(Out, Room, "{modifier %u}%s%s", Modifier, Name, Swizzle);
}

static void FloatText(char *Out, size_t Room, DWORD Bits) { float Value; memcpy(&Value, &Bits, sizeof Value); snprintf(Out, Room, "%g", Value); }

/* Tokens[0] is the instruction's own token and the rest are its operands, Length of them in all. */
static void InstructionText(char *Out, size_t Room, const DWORD *Tokens, unsigned Length) {
    static const char *const Usages[] = { "position", "blendweight", "blendindices", "normal", "psize", "texcoord", "tangent",
                                          "binormal", "tessfactor", "positiont", "color", "fog", "depth", "sample" };
    const unsigned Code = Tokens[0] & 0xFFFF;
    char Parts[5][48];
    if (Code == OpDcl && Length == 3) {
        const unsigned Usage = Tokens[1] & 0x1F;
        DestinationText(Parts[0], sizeof Parts[0], Tokens[2]);
        snprintf(Out, Room, "dcl_%s%lu %s", Usage < sizeof Usages / sizeof *Usages ? Usages[Usage] : "usage?",
                 (unsigned long)((Tokens[1] >> 16) & 0xF), Parts[0]);
        return;
    }
    if (Code == OpDef && Length == 6) {
        DestinationText(Parts[0], sizeof Parts[0], Tokens[1]);
        for (int Index = 0; Index < 4; Index++) FloatText(Parts[1 + Index], sizeof Parts[1 + Index], Tokens[2 + Index]);
        snprintf(Out, Room, "def %s, %s, %s, %s, %s", Parts[0], Parts[1], Parts[2], Parts[3], Parts[4]);
        return;
    }
    const OpcodeInfo *const Info = FindOpcode(Code);
    if (!Info || Length != 1 + (unsigned)Info->Operands || Info->Operands > 4) { snprintf(Out, Room, "opcode 0x%X", Code); return; }
    size_t Used = (size_t)snprintf(Out, Room, "%s", Info->Name);
    for (int Index = 0; Index < Info->Operands && Used < Room; Index++) {
        if (Index == 0) DestinationText(Parts[0], sizeof Parts[0], Tokens[1]);
        else SourceText(Parts[0], sizeof Parts[0], Tokens[1 + Index]);
        Used += (size_t)snprintf(Out + Used, Room - Used, "%s %s", Index ? "," : "", Parts[0]);
    }
}

/* ================================================================ What a shader is
 * Copy is the shader's tokens, copied out of the game's memory a page at a time (a shader that runs into memory that
 * cannot be read ends the walk, and does not end the game). */
static DWORD Copy[MostTokens];

static unsigned CopyShader(const DWORD *Function) {
    unsigned Index = 0;
    while (Index < MostTokens) {
        const DWORD *const At = Function + Index;
        if ((Index == 0 || ((size_t)At & 0xFFF) == 0) && IsBadReadPtr(At, 4)) return 0;
        Copy[Index] = *At;
        if (Index == 0) { Index = 1; continue; }   /* the version token */
        const unsigned Length = LengthOf(Copy[Index]);
        if (Length == 0) return 0;
        if (Index + Length > MostTokens) return 0;
        for (unsigned Next = 1; Next < Length; Next++) {
            const DWORD *const Operand = At + Next;
            if (((size_t)Operand & 0xFFF) == 0 && IsBadReadPtr(Operand, 4)) return 0;
            Copy[Index + Next] = *Operand;
        }
        if ((Copy[Index] & 0xFFFF) == TokenEnd) return Index + 1;
        Index += Length;
    }
    return 0;
}

typedef struct {
    unsigned Instructions, Slots;
    int FogIndex, FogCount;                    /* the first instruction that writes oFog, and how many do */
    DWORD FogTokens[MostFogTokens]; unsigned FogLength;
    unsigned TempMask;
    unsigned char ConstantRead[ConstantRegisters], ConstantDefined[ConstantRegisters];
    int Relative;                              /* reads a constant through a0 */
} Shader;

static void Analyse(const DWORD *Tokens, unsigned Count, Shader *Out) {
    memset(Out, 0, sizeof *Out);
    Out->FogIndex = -1;
    unsigned Index = 1;
    while (Index < Count) {
        const DWORD Token = Tokens[Index];
        const unsigned Code = Token & 0xFFFF, Length = LengthOf(Token);
        if (Length == 0 || Code == TokenEnd) break;
        if (Code == TokenComment || Code == OpDcl) { Index += Length; continue; }
        if (Code == OpDef) {
            const unsigned Register = NumberOf(Tokens[Index + 1]);
            if (TypeOf(Tokens[Index + 1]) == RegisterConstant && Register < ConstantRegisters) Out->ConstantDefined[Register] = 1;
            Index += Length;
            continue;
        }
        const OpcodeInfo *const Info = FindOpcode(Code);
        if (!Info) break;   /* LengthOf only gives a length for opcodes in the table, so this cannot happen */
        for (int Operand = 0; Operand < Info->Operands; Operand++) {
            const DWORD Parameter = Tokens[Index + 1 + (unsigned)Operand];
            const unsigned Type = TypeOf(Parameter), Number = NumberOf(Parameter);
            if (Type == RegisterTemp && Number < 32) Out->TempMask |= 1u << Number;
            if (Operand == 0) {
                if (Type == RegisterRasterOut && Number == RasterFog) {
                    if (Out->FogIndex < 0) {
                        Out->FogIndex = (int)Out->Instructions;
                        Out->FogLength = Length <= MostFogTokens ? Length : MostFogTokens;
                        memcpy(Out->FogTokens, Tokens + Index, Out->FogLength * sizeof(DWORD));
                    }
                    Out->FogCount++;
                }
            } else if (Type == RegisterConstant) {
                if (Parameter & RelativeBit) Out->Relative = 1;
                else {
                    /* A matrix operand (the last of m4x4 and the like) reads Rows registers from its own. */
                    const unsigned Rows = (Info->Rows && Operand == 2) ? (unsigned)Info->Rows : 1;
                    for (unsigned Row = 0; Row < Rows && Number + Row < ConstantRegisters; Row++) Out->ConstantRead[Number + Row] = 1;
                }
            }
        }
        Out->Instructions++;
        Out->Slots += Info->Rows ? (unsigned)Info->Rows : (Code == 0 ? 0u : 1u);
        Index += Length;
    }
}

static void LogListing(const char *Title, const DWORD *Tokens, unsigned Count) {
    Log("[vshader] %s (%u tokens):", Title, Count);
    unsigned Index = 1;
    while (Index < Count) {
        const unsigned Length = LengthOf(Tokens[Index]);
        if (Length == 0 || Index + Length > Count) break;
        if ((Tokens[Index] & 0xFFFF) == TokenEnd) break;
        if ((Tokens[Index] & 0xFFFF) != TokenComment) {
            char Text[160];
            InstructionText(Text, sizeof Text, Tokens + Index, Length);
            Log("[vshader]     %s", Text);
        }
        Index += Length;
    }
}

/* ================================================================ The radial fog line
 * Tokens of vs_1_x, as the parameters of the game's own fog line show them: a destination is 0x80000000, the register
 * type (low three bits at 28, the next two at 11), the number, and the write mask at 16; a source has the swizzle at 16
 * and the modifier at 24 (1 = negate). The game's line, as the log of 0.6.36m gave it, is 0x00000004 0xC00F0001 0x81AA0000
 * 0xA0AA0032 0xA0FF0032 and is built here from the same fields, so that the two can be compared. */
enum {
    OpMov = 1, OpMad = 4, OpMul = 5, OpRsq = 7, OpDp4 = 9,
    MaskX = 0x1, MaskY = 0x2, MaskAll = 0xF,
    SwizzleAll = 0xE4, SwizzleX = 0x00, SwizzleY = 0x55, SwizzleZ = 0xAA, SwizzleW = 0xFF, ModifierNegate = 1,
    FogConstant = 50, ScratchTemp = 9, SlotLimit = 128, SwizzleZ2 = 0xAA
};
#define DestinationToken(Type, Number, Mask) \
    (0x80000000u | (((unsigned)(Type) & 7u) << 28) | (((unsigned)(Type) & 0x18u) << 8) | (unsigned)(Number) | ((unsigned)(Mask) << 16))
#define SourceToken(Type, Number, Swizzle, Modifier) \
    (0x80000000u | (((unsigned)(Type) & 7u) << 28) | (((unsigned)(Type) & 0x18u) << 8) | (unsigned)(Number) | \
     ((unsigned)(Swizzle) << 16) | ((unsigned)(Modifier) << 24))

static const DWORD GameFogLine[] = {
    OpMad, DestinationToken(RegisterRasterOut, RasterFog, MaskAll), SourceToken(RegisterTemp, 0, SwizzleZ, ModifierNegate),
    SourceToken(RegisterConstant, FogConstant, SwizzleZ, 0), SourceToken(RegisterConstant, FogConstant, SwizzleW, 0),
};
/* The three lines of instructions that take the game's fog line's place. c60 is set by RiotFog so that the dot product
 * dp4 r9.x, r9, r9 comes out as the squared distance times a factor S (S = 1 for linear):
 *   linear: sqrt of it is the distance;                          oFog = c50.w - distance * c50.z (the game's own ramp)
 *   exp:    S = density * log2(e), so sqrt(..) = S * distance;   oFog = 2^-(S * distance)      = e^-(density * distance)
 *   exp2:   S = density * sqrt(log2(e)), so the dot product is (S * distance)^2; oFog = 2^-(that) = e^-(density * distance)^2
 * expp (partial precision 2^x, at least 10 bits, 1 slot; dest.z = 2^x in vs_1_1) is used, not exp (10 slots in vs_1_1). */
#define ScratchMulLine \
    OpMul, DestinationToken(RegisterTemp, ScratchTemp, MaskAll), SourceToken(RegisterTemp, 0, SwizzleAll, 0), \
        SourceToken(RegisterConstant, RiotRadialFogConstant, SwizzleAll, 0)
#define ScratchDotLine \
    OpDp4, DestinationToken(RegisterTemp, ScratchTemp, MaskX), SourceToken(RegisterTemp, ScratchTemp, SwizzleAll, 0), \
        SourceToken(RegisterTemp, ScratchTemp, SwizzleAll, 0)
#define ScratchRootLines \
    OpRsq, DestinationToken(RegisterTemp, ScratchTemp, MaskY), SourceToken(RegisterTemp, ScratchTemp, SwizzleX, 0), \
    OpMul, DestinationToken(RegisterTemp, ScratchTemp, MaskX), SourceToken(RegisterTemp, ScratchTemp, SwizzleX, 0), \
        SourceToken(RegisterTemp, ScratchTemp, SwizzleY, 0)
#define ScratchExpLines \
    OpExpp, DestinationToken(RegisterTemp, ScratchTemp, MaskAll), SourceToken(RegisterTemp, ScratchTemp, SwizzleX, ModifierNegate), \
    OpMov, DestinationToken(RegisterRasterOut, RasterFog, MaskAll), SourceToken(RegisterTemp, ScratchTemp, SwizzleZ2, 0)

static const DWORD LinearLines[] = {
    ScratchMulLine, ScratchDotLine, ScratchRootLines,
    OpMad, DestinationToken(RegisterRasterOut, RasterFog, MaskAll), SourceToken(RegisterTemp, ScratchTemp, SwizzleX, ModifierNegate),
        SourceToken(RegisterConstant, FogConstant, SwizzleZ, 0), SourceToken(RegisterConstant, FogConstant, SwizzleW, 0),
};
static const DWORD ExpLines[] = { ScratchMulLine, ScratchDotLine, ScratchRootLines, ScratchExpLines };
static const DWORD Exp2Lines[] = { ScratchMulLine, ScratchDotLine, ScratchExpLines };
static const struct { const DWORD *Lines; unsigned Length, Instructions; } RadialLines[3] = {
    { LinearLines, sizeof LinearLines / sizeof *LinearLines, 5 },
    { ExpLines, sizeof ExpLines / sizeof *ExpLines, 6 },
    { Exp2Lines, sizeof Exp2Lines / sizeof *Exp2Lines, 4 },
};
enum { GameFogLength = sizeof GameFogLine / sizeof *GameFogLine, LongestRadial = sizeof ExpLines / sizeof *ExpLines };

static struct { unsigned Rewritten, TooLong, Busy, NoLine, Refused; int Told; } Radial;
static DWORD Rewritten[MostTokens + LongestRadial];

/* Copy holds the shader (Count tokens), Facts what Analyse found in it. Returns where the rewritten one is, or NULL when
 * the shader is to be created as the game made it (and the reason is counted). */
static const DWORD *Radialise(unsigned Count, const Shader *Facts) {
    unsigned At = 1;
    int Found = 0;
    while (At < Count) {
        const unsigned Length = LengthOf(Copy[At]);
        if (Length == 0 || (Copy[At] & 0xFFFF) == TokenEnd) break;
        if (Length == GameFogLength && At + Length <= Count && memcmp(Copy + At, GameFogLine, sizeof GameFogLine) == 0) { Found = 1; break; }
        At += Length;
    }
    if (!Found) { Radial.NoLine++; return NULL; }
    const unsigned Extra = RadialLines[RadialMode].Instructions - 1;   /* each of the instructions is one slot */
    if (Facts->Slots + Extra > SlotLimit) { Radial.TooLong++; return NULL; }
    /* The instructions need r9 and c60 to be theirs, and a shader that reads constants through a0 might read c60. */
    if ((Facts->TempMask & (1u << ScratchTemp)) || Facts->ConstantRead[RiotRadialFogConstant] ||
        Facts->ConstantDefined[RiotRadialFogConstant] || Facts->Relative) { Radial.Busy++; return NULL; }
    memcpy(Rewritten, Copy, At * sizeof(DWORD));
    memcpy(Rewritten + At, RadialLines[RadialMode].Lines, RadialLines[RadialMode].Length * sizeof(DWORD));
    memcpy(Rewritten + At + RadialLines[RadialMode].Length, Copy + At + GameFogLength, (Count - At - GameFogLength) * sizeof(DWORD));
    return Rewritten;
}

/* ================================================================ What is counted */
typedef struct { DWORD Tokens[MostFogTokens]; unsigned Length, Count; char Text[112]; } FogVariant;
static struct {
    unsigned Calls, Late, Failed, NotWalked, WithFog, WithoutFog, FogTwice;
    unsigned MinTokens, MaxTokens, MostSlots, OverHundred, OverHundredTwenty, MostInstructions;
    unsigned FogAt[16];
    unsigned TempShaders[TempRegisters];
    unsigned ConstantShaders[ConstantRegisters], DefinedShaders[ConstantRegisters], RelativeShaders;
    struct { DWORD Token; unsigned Count; } Versions[MostVersions];
    int VersionCount;
    FogVariant Variants[MostVariants];
    int VariantCount;
    unsigned VariantsMissed;
} Stats;
static unsigned LateLines, OddLines;
static int ListedWithFog, ListedWithoutFog;
static DWORD Largest[MostTokens];
static unsigned LargestTokens, LargestSlots;

static void NoteVersion(DWORD Token) {
    for (int Index = 0; Index < Stats.VersionCount; Index++)
        if (Stats.Versions[Index].Token == Token) { Stats.Versions[Index].Count++; return; }
    if (Stats.VersionCount < MostVersions) { Stats.Versions[Stats.VersionCount].Token = Token; Stats.Versions[Stats.VersionCount++].Count = 1; }
}

static void NoteFog(const Shader *Found) {
    for (int Index = 0; Index < Stats.VariantCount; Index++) {
        FogVariant *const Variant = &Stats.Variants[Index];
        if (Variant->Length == Found->FogLength && memcmp(Variant->Tokens, Found->FogTokens, Found->FogLength * sizeof(DWORD)) == 0) {
            Variant->Count++;
            return;
        }
    }
    if (Stats.VariantCount >= MostVariants) { Stats.VariantsMissed++; return; }
    FogVariant *const Variant = &Stats.Variants[Stats.VariantCount++];
    memcpy(Variant->Tokens, Found->FogTokens, Found->FogLength * sizeof(DWORD));
    Variant->Length = Found->FogLength;
    Variant->Count = 1;
    InstructionText(Variant->Text, sizeof Variant->Text, Variant->Tokens, Variant->Length);
}

static void Note(const DWORD *Function, HRESULT Result) {
    Stats.Calls++;
    const int Late = Frames > 0;
    if (Late) Stats.Late++;
    if (Result < 0) Stats.Failed++;
    if (Stats.Calls == 1) Log("[vshader] the first vertex shader is made at frame %u", Frames);
    if (Result < 0 && Stats.Failed <= MostOddLines) Log("[vshader] frame %u: CreateVertexShader failed, 0x%lX", Frames, (unsigned long)Result);
    DWORD Version = 0;
    if (!IsBadReadPtr(Function, 4)) Version = *Function;
    NoteVersion(Version);
    const unsigned Count = (Version & 0xFFFF0000u) == 0xFFFE0000u && ((Version >> 8) & 0xFF) == 1 ? CopyShader(Function) : 0;
    if (Count == 0) {
        Stats.NotWalked++;
        if (OddLines++ < MostOddLines) Log("[vshader] frame %u: a shader that was not walked (version token 0x%08lX; only vs_1_x is, to its end)", Frames, (unsigned long)Version);
        return;
    }
    static Shader Found;
    Analyse(Copy, Count, &Found);
    if (Stats.MinTokens == 0 || Count < Stats.MinTokens) Stats.MinTokens = Count;
    if (Count > Stats.MaxTokens) Stats.MaxTokens = Count;
    if (Found.Slots > Stats.MostSlots) Stats.MostSlots = Found.Slots;
    if (Found.Instructions > Stats.MostInstructions) Stats.MostInstructions = Found.Instructions;
    if (Found.Slots > 100) Stats.OverHundred++;
    if (Found.Slots > 120) Stats.OverHundredTwenty++;
    if (Found.Slots > LargestSlots) { LargestSlots = Found.Slots; LargestTokens = Count; memcpy(Largest, Copy, Count * sizeof(DWORD)); }
    for (int Register = 0; Register < TempRegisters; Register++) if (Found.TempMask & (1u << Register)) Stats.TempShaders[Register]++;
    for (int Register = 0; Register < ConstantRegisters; Register++) {
        if (Found.ConstantRead[Register]) Stats.ConstantShaders[Register]++;
        if (Found.ConstantDefined[Register]) Stats.DefinedShaders[Register]++;
    }
    if (Found.Relative) Stats.RelativeShaders++;
    if (Found.FogIndex >= 0) {
        Stats.WithFog++;
        if (Found.FogCount > 1) Stats.FogTwice++;
        Stats.FogAt[Found.FogIndex < 15 ? Found.FogIndex : 15]++;
        NoteFog(&Found);
        if (!ListedWithFog) { ListedWithFog = 1; LogListing("the first shader that writes oFog", Copy, Count); }
    } else {
        Stats.WithoutFog++;
        if (!ListedWithoutFog) { ListedWithoutFog = 1; LogListing("the first shader that does not write oFog", Copy, Count); }
    }
    if (Late && LateLines < MostLateLines) {
        LateLines++;
        Log("[vshader] frame %u: a shader made after start-up (built from text during play?): %u tokens, %u instructions, %u slots, %s",
            Frames, Count, Found.Instructions, Found.Slots, Found.FogIndex >= 0 ? "oFog written" : "oFog not written");
        if (LateLines == MostLateLines) Log("[vshader] enough lines about late shaders; the rest are only counted");
    }
}

/* ================================================================ Summary */
static void LogRanges(const char *Label, char Prefix, const unsigned *Counts, unsigned Count, int Wanted) {
    char Line[400];
    size_t Used = 0;
    Line[0] = 0;
    for (unsigned Start = 0; Start < Count;) {
        if ((Counts[Start] != 0) != Wanted) { Start++; continue; }
        unsigned End = Start;
        while (End + 1 < Count && (Counts[End + 1] != 0) == Wanted) End++;
        char Piece[24];
        if (End == Start) snprintf(Piece, sizeof Piece, "%c%u", Prefix, Start);
        else snprintf(Piece, sizeof Piece, "%c%u-%c%u", Prefix, Start, Prefix, End);
        if (Used + strlen(Piece) + 3 >= sizeof Line) { snprintf(Line + Used, sizeof Line - Used, "..."); break; }
        Used += (size_t)snprintf(Line + Used, sizeof Line - Used, "%s%s", Used ? ", " : "", Piece);
        Start = End + 1;
    }
    Log("[vshader]   %s: %s", Label, Line[0] ? Line : "none");
}

static void Summary(const char *When) {
    Log("[vshader] summary %s (%u frames): %u call(s) of CreateVertexShader, %u before the first frame and %u after, %u failed, %u not walked",
        When, Frames, Stats.Calls, Stats.Calls - Stats.Late, Stats.Late, Stats.Failed, Stats.NotWalked);
    for (int Index = 0; Index < Stats.VersionCount; Index++)
        Log("[vshader]   version token 0x%08lX: %u shader(s)", (unsigned long)Stats.Versions[Index].Token, Stats.Versions[Index].Count);
    const unsigned Walked = Stats.WithFog + Stats.WithoutFog;
    if (Walked == 0) return;
    Log("[vshader]   %u write oFog (%u of them more than once), %u do not", Stats.WithFog, Stats.FogTwice, Stats.WithoutFog);
    for (int Index = 0; Index < Stats.VariantCount; Index++)
        Log("[vshader]   oFog written by \"%s\" in %u shader(s) (tokens: 0x%08lX 0x%08lX 0x%08lX 0x%08lX 0x%08lX)", Stats.Variants[Index].Text,
            Stats.Variants[Index].Count, (unsigned long)Stats.Variants[Index].Tokens[0], (unsigned long)Stats.Variants[Index].Tokens[1],
            (unsigned long)Stats.Variants[Index].Tokens[2], (unsigned long)Stats.Variants[Index].Tokens[3],
            (unsigned long)(Stats.Variants[Index].Length > 4 ? Stats.Variants[Index].Tokens[4] : 0));
    if (Stats.VariantsMissed) Log("[vshader]   %u shader(s) with another way of writing oFog did not fit the list of %d", Stats.VariantsMissed, MostVariants);
    char Line[160];
    size_t Used = 0;
    Line[0] = 0;
    for (int Index = 0; Index < 16; Index++)
        if (Stats.FogAt[Index]) Used += (size_t)snprintf(Line + Used, sizeof Line - Used, "%s#%d%s: %u", Used ? ", " : "", Index, Index == 15 ? " or later" : "", Stats.FogAt[Index]);
    Log("[vshader]   the instruction that writes oFog (counting from 0): %s", Line);
    Log("[vshader]   size: %u to %u tokens; at most %u instructions and %u slots (vs_1_1 allows 128); %u over 100 slots, %u over 120",
        Stats.MinTokens, Stats.MaxTokens, Stats.MostInstructions, Stats.MostSlots, Stats.OverHundred, Stats.OverHundredTwenty);
    Line[0] = 0; Used = 0;
    for (int Register = 0; Register < TempRegisters; Register++)
        Used += (size_t)snprintf(Line + Used, sizeof Line - Used, "%sr%d: %u", Used ? ", " : "", Register, Stats.TempShaders[Register]);
    Log("[vshader]   shaders that touch each temporary register: %s", Line);
    LogRanges("constants read by some shader", 'c', Stats.ConstantShaders, ConstantRegisters, 1);
    LogRanges("constants below c96 that no shader reads", 'c', Stats.ConstantShaders, ConstantRoom, 0);
    LogRanges("constants a shader defines itself", 'c', Stats.DefinedShaders, ConstantRegisters, 1);
    Log("[vshader]   %u shader(s) read a constant through a0", Stats.RelativeShaders);
    if (LargestTokens && strcmp(When, "after 120") == 0) {
        char Title[80];
        snprintf(Title, sizeof Title, "the largest shader so far, %u slots", LargestSlots);
        LogListing(Title, Largest, LargestTokens);
    }
}

/* ================================================================ Hooks */
static void TellReplacement(void) {
    if (Radial.Told) return;
    Radial.Told = 1;
    Log("[vshader] radial fog (%s): in each shader the game's fog line", RadialMode == 0 ? "linear" : RadialMode == 1 ? "exp" : "exp2");
    char Text[160];
    InstructionText(Text, sizeof Text, GameFogLine, GameFogLength);
    Log("[vshader]     %s", Text);
    Log("[vshader]   is replaced by:");
    for (unsigned At = 0; At < RadialLines[RadialMode].Length;) {
        const DWORD *const Line = RadialLines[RadialMode].Lines;
        const unsigned Length = LengthOf(Line[At]);
        if (Length == 0) break;
        InstructionText(Text, sizeof Text, Line + At, Length);
        Log("[vshader]     %s", Text);
        At += Length;
    }
}

static HRESULT STDMETHODCALLTYPE WatchedCreateVertexShader(void *Self, const DWORD *Function, void **Made) {
    if (!Function) return OriginalCreateVertexShader(Self, Function, Made);
    const DWORD *Used = Function;
    if (RadialWanted && !IsBadReadPtr(Function, 4)) {
        static Shader Facts;
        const DWORD Version = *Function;
        const unsigned Count = (Version & 0xFFFF0000u) == 0xFFFE0000u && ((Version >> 8) & 0xFF) == 1 ? CopyShader(Function) : 0;
        if (Count) {
            Analyse(Copy, Count, &Facts);
            const DWORD *const Changed = Radialise(Count, &Facts);
            if (Changed) Used = Changed;
        }
    }
    HRESULT Result = OriginalCreateVertexShader(Self, Used, Made);
    if (Used != Function) {
        if (Result >= 0) { Radial.Rewritten++; TellReplacement(); }
        else {
            /* Direct3D did not take the shader with the radial fog instructions in it: it is made as the game made it. */
            Radial.Refused++;
            if (Radial.Refused <= MostOddLines) Log("[vshader] frame %u: Direct3D refused a shader with the radial fog line (0x%lX); it is made as the game made it", Frames, (unsigned long)Result);
            Result = OriginalCreateVertexShader(Self, Function, Made);
        }
    }
    if (Measuring) Note(Function, Result);
    return Result;
}

static void RadialSummary(const char *When) {
    Log("[vshader] radial fog, %s (%u frames): %u shader(s) rewritten; left as the game made them: %u too long for %u more slots, %u using r9 or c%d, "
        "%u without the game's fog line, %u refused by Direct3D", When, Frames, Radial.Rewritten, Radial.TooLong, RadialLines[RadialMode].Instructions - 1, Radial.Busy,
        RiotRadialFogConstant, Radial.NoLine, Radial.Refused);
}

static void DeviceCreated(void *Device, HWND Window) {
    (void)Window;
    if (OriginalCreateVertexShader) return;
    DWORD *const Vtable = *(DWORD **)Device;
    OriginalCreateVertexShader = (CreateVertexShaderFunctionType)(size_t)Vtable[SlotCreateVertexShader];
    const DWORD Ours = (DWORD)(size_t)WatchedCreateVertexShader;
    if (!WriteCode((DWORD)(size_t)&Vtable[SlotCreateVertexShader], &Ours, 4)) {
        OriginalCreateVertexShader = NULL;
        Log("[vshader] CreateVertexShader could not be watched%s", RadialWanted ? "; the radial fog is off" : "");
        RadialWanted = 0;
        return;
    }
    Log("[vshader] CreateVertexShader watched (slot %d)%s%s", SlotCreateVertexShader, Measuring ? ", measuring" : "",
        RadialWanted ? ", rewriting the fog line (radial fog)" : "");
}

static void BeforePresent(void *Device) {
    (void)Device;
    Frames++;
    const char *When = Frames == 120 ? "after 120" : Frames == 600 ? "after 600" : Frames == 3000 ? "after 3000" : NULL;
    if (!When) return;
    if (Measuring) Summary(When);
    if (RadialWanted) RadialSummary(When);
}

void RiotVertexShaderRadialFog(int Mode) { RadialWanted = 1; RadialMode = Mode >= 0 && Mode <= 2 ? Mode : 0; }

void RiotVertexShaderApply(void) {
    Measuring = IniInt("Debug", "LogVertexShaders", 0);
    if (!Measuring && !RadialWanted) return;
    static const RiotDeviceHooks Hooks = { .Created = DeviceCreated, .BeforePresent = BeforePresent };
    if (!RiotDeviceWatch(&Hooks)) Log("[vshader] the device could not be watched; the vertex shaders are neither measured nor changed");
    else Log("[vshader] waiting for the device%s%s", Measuring ? " ([Debug] LogVertexShaders)" : "", RadialWanted ? " ([Fog] Type = radial)" : "");
}
