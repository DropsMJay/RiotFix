/*
 * RiotFog - the game's fog, watched and changed
 *
 * The game's fog is a linear fog computed in its vertex shaders: the line `mad oFog, -r0.z, c50.z, c50.w` of
 * xvsHeaderFog.vsh, with c50 = (start, end, 1 / (end - start), end / (end - start)) written as a vertex shader
 * constant. So the device's SetRenderState and SetVertexShaderConstantF are watched, and only for fog; both wrappers
 * call the original and return its result, so the game is unchanged unless the ini asks for a change:
 *
 *   [Fog] Distance, Ramp, Scale - the numbers of c50 replaced (Scale multiplies the game's own end).
 *   [Fog] Colour               - the fog colour, also for the scene's render target clear.
 *   [Fog] Mode = exp / exp2    - the device's table fog in place of the shader's linear fog (planar only).
 *   [Fog] Type = radial        - the distance to the camera instead of the depth; the vertex shaders are rewritten in
 *                                RiotVertexShader.c and this module keeps the constant they read (c60).
 *   [Debug] FogOff = 1         - FOGENABLE stays 0, as a test of whether the fog the game sets can be seen at all.
 *   [Debug] LogFog = 1         - the fog states and constants the game sets are written to the log.
 *
 * Fog numbers (measured, 0.6.35 logs, levels sharing the Sky Properties 7_000f of the editor: p2 = 45, p3 = 0.6): the game
 * writes c50 with end = 92160 = 45 x 2048 and start = 36864, whose float bits (0x470FFFFF) are those of end - 0.6 * end
 * and not of 0.4 * end. So start = end - p3 * end: p3 is the length of the ramp as a share of the end distance. The
 * factor 2048 rests on one value of p2 so far (in Ties That Bind the ends seen were 25 and 35, and the factor is not
 * confirmed there); the log says what a level gives, to be compared with the editor.
 *
 * Fact (checked against the Direct3D 9 header the project builds with): SetRenderState is slot 57 of IDirect3DDevice9
 * and SetVertexShaderConstantF is slot 94. Not a fact: that the game makes only one device, or sets these only through
 * these two calls.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotFog.h"
#include "RiotDevice.h"
#include "RiotVertexShader.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

enum {
    SlotSetRenderState = 57, SlotSetVertexShaderConstantF = 94, SlotDrawPrimitive = 81, SlotDrawIndexedPrimitive = 82,
    SourceBlend = 19, DestinationBlend = 20, AlphaBlendEnable = 27,
    FogEnable = 28, FogColour = 34, FogTableMode = 35, FogStart = 36, FogEnd = 37, FogDensity = 38,
    RangeFogEnable = 48, FogVertexMode = 140,
    MostConstantLines = 60, ConstantFirst = 50, ConstantLast = 51
};

typedef HRESULT (STDMETHODCALLTYPE *SetRenderStateFunctionType)(void *, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *SetVertexShaderConstantFFunctionType)(void *, UINT, const float *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawPrimitiveFunctionType)(void *, DWORD, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIndexedPrimitiveFunctionType)(void *, DWORD, INT, UINT, UINT, UINT, UINT);
static DrawPrimitiveFunctionType OriginalDrawPrimitive;
static DrawIndexedPrimitiveFunctionType OriginalDrawIndexedPrimitive;
static DWORD Requested[256];   /* the last value the game asked for, per render state */
static DWORD AppliedColour;    /* the fog colour the device holds, as far as this module has seen it set */
static int AppliedKnown;
static SetRenderStateFunctionType OriginalSetRenderState;
static SetVertexShaderConstantFFunctionType OriginalSetVertexShaderConstantF;

/* Each state has a budget of lines of its own: the first build shared one, and the game switches FOGENABLE off and on
   twice a frame, which used up the lot before the start, the end and the density were ever logged. */
typedef struct { DWORD State; const char *Name; int IsFloat; int Budget; DWORD Last; int Seen; unsigned Sets; } FogState;
static FogState States[] = {
    { .State = FogEnable, .Name = "FOGENABLE", .IsFloat = 0, .Budget = 8 },
    { .State = FogColour, .Name = "FOGCOLOR", .IsFloat = 0, .Budget = 30 },
    { .State = FogTableMode, .Name = "FOGTABLEMODE", .IsFloat = 0, .Budget = 30 },
    { .State = FogStart, .Name = "FOGSTART", .IsFloat = 1, .Budget = 30 },
    { .State = FogEnd, .Name = "FOGEND", .IsFloat = 1, .Budget = 30 },
    { .State = FogDensity, .Name = "FOGDENSITY", .IsFloat = 1, .Budget = 30 },
    { .State = RangeFogEnable, .Name = "RANGEFOGENABLE", .IsFloat = 0, .Budget = 30 },
    { .State = FogVertexMode, .Name = "FOGVERTEXMODE", .IsFloat = 0, .Budget = 30 },
};
static int ConstantLines, FogOff, Logging, ChangedLines;
/* [Fog] Distance, Ramp and Colour: the game's own fog, with the numbers replaced. A flag says whether each is set. */
static int DistanceSet, RampSet, ColourSet, ScaleSet;
static float DistanceWanted, RampWanted, ScaleWanted = 1.0f;
static DWORD ColourWanted;
#define UnitsPerDistance RiotUnitsPerEditor()
static float LastConstants[ConstantLast - ConstantFirst + 1][4];
static int ConstantSeen[ConstantLast - ConstantFirst + 1];
static unsigned ConstantWrites, Frames, FogLastFrame;
static int FogLastSeen;
/* The level's fog is live while its constant was written in this frame or the one before (menus never write it). */
static int FogLive(void) { return FogLastSeen && Frames - FogLastFrame <= 2; }
static float OwnStart, OwnEnd;   /* the last start and end this module wrote into c50 */
static int OwnFogKnown;

static float AsFloat(DWORD Bits) { float Out; memcpy(&Out, &Bits, sizeof Out); return Out; }
static DWORD AsBits(float Value) { DWORD Out; memcpy(&Out, &Value, sizeof Out); return Out; }

/* [Fog] Mode = exp or exp2: the device's own table fog (FOGTABLEMODE) in place of the shader's linear fog. With a fog
   table on, the hardware ignores what the vertex shader writes as fog, so the game's shaders stay as they are. Measured
   in play (0.6.36k, level 1a): both modes change the picture, so the table is in use, and its depth is in world units,
   like c50 (a density of 1.978 / end for exp2, 3.912 / end for exp, i.e. fog 98 per cent at the shader's end, gave the
   fog the end asks for). The linear table was tried too and left out: it reads FOGSTART and FOGEND, and in that run the
   game wrote values like -2.5e9 and 2.3e8 into them from frame 991 on, which the exponential modes never read.
   1 = exp, 2 = exp2 (D3DFOG_EXP, D3DFOG_EXP2). */
static int TableMode, TableDensitySet, TableFrameSet;
static float TableDensity;
static unsigned TableFrame;
static DWORD TableLogged = 0xFFFFFFFFu;

/* [Fog] Type = radial: the fog is computed on the distance to the camera instead of the depth, by the vertex shaders' fog
   line rewritten in RiotVertexShader.c, which reads S * (1 / x scale, 1 / y scale, 0, 1) of the projection from the
   constant RiotRadialFogConstant. This module keeps that constant. The scales are not asked of the game: they are the
   lengths of the first two rows of the matrix in c0..c3 (world x view x projection; the log of 0.6.36m gave 1.51084 and
   3.12317 for two draws with different cameras), taken only from a draw whose fourth row has length 1 (that row is the
   camera's forward direction times the world's scale, so the world is not scaled and the lengths are the projection's).
   S is 1 for the game's linear ramp; for exp it is density * log2(e) and for exp2 density * sqrt(log2(e)), so that the
   shader's 2^-x is e^-(density * distance) or e^-(density * distance)^2. The density is [Fog] Density, or the one that
   leaves 2 per cent of the scene at the end of the shader's fog (the same as the table fog's default); that end is the
   game's c50, as changed by Distance and Ramp. Until a draw with a projection is seen the constant has no x and y parts,
   which makes the distance the depth for a moment. */
static int RadialWanted, RadialMode, RadialKnown, RadialSentKnown, RadialDirty;
static float RadialConstants[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
static float RadialScaleX, RadialScaleY, RadialEnd;
static unsigned RadialSentFrame;

static HRESULT STDMETHODCALLTYPE WatchedSetRenderState(void *Self, DWORD State, DWORD Value) {
    if (State < 256) Requested[State] = Value;
    if ((State >= FogEnable && State <= FogDensity) || State == RangeFogEnable || State == FogVertexMode) {
        for (size_t Index = 0; Index < sizeof States / sizeof *States; Index++) {
            FogState *const Fog = &States[Index];
            if (Fog->State != State) continue;
            Fog->Sets++;
            if (Logging && (!Fog->Seen || Fog->Last != Value) && Fog->Budget > 0) {
                if (Fog->IsFloat) Log("[fog] frame %u: %s = %g (0x%08lX)", Frames, Fog->Name, AsFloat(Value), (unsigned long)Value);
                else Log("[fog] frame %u: %s = 0x%lX (%lu)", Frames, Fog->Name, (unsigned long)Value, (unsigned long)Value);
                if (--Fog->Budget == 0) Log("[fog] %s: enough lines written; the rest are only counted", Fog->Name);
            }
            Fog->Seen = 1; Fog->Last = Value;
            break;
        }
    }
    /* The test of [Debug] FogOff: whatever the game asks, the fog stays off, so a picture taken in the same place with
       and without it shows whether the fog the game sets is visible at all. */
    if (FogOff && State == FogEnable) Value = 0;
    if (State == FogColour) { AppliedColour = Value; AppliedKnown = 1; }
    return OriginalSetRenderState(Self, State, Value);
}

/* The game writes c50 as (start, end, 1 / (end - start), end / (end - start)) - measured, 0.6.35b log: (36864, 92160,
 * 1.80845e-05, 1.66667) - which is the linear fog xvsHeaderFog.vsh computes: oFog = z * -c50.z + c50.w. Replacing the
 * four numbers changes the fog without touching any shader. A write is only taken for fog when its own z agrees with
 * 1 / (end - start), because c50 is also read by a lighting shader (xvsLightDir.vsh uses c50.z as a floor).
 *
 * Measured (0.6.35c log): from the frame the level is up the game also writes 128 registers from c0 once a frame, and
 * its c50 in them already holds the replaced numbers, followed by its own one-register write of the original ones.
 * Why is not known; that the game reads the device's constants back and restores them is a hypothesis. The first
 * version replaced only writes of up to 64 registers, which leaves that block alone; it now takes any length. */
static int LooksLikeFog(const float *Value) {
    const float Span = Value[1] - Value[0];
    if (Span <= 0.0f) return 0;
    const float Expected = 1.0f / Span, Difference = Value[2] - Expected;
    return (Difference < 0 ? -Difference : Difference) <= Expected * 0.001f;
}

/* What the game's own numbers say in the editor's terms, once per distinct pair, so each level can be compared with
   its Sky Properties (p2 = distance, p3 = ramp). */
static void SayGamesFog(const float *Value) {
    static float LastEnd, LastStart;
    static int Said;
    if ((Said && LastEnd == Value[1] && LastStart == Value[0]) || Said >= 12) return;
    Said++; LastEnd = Value[1]; LastStart = Value[0];
    Log("[fog] the game's fog here: end %g = %g x %g, start %g, ramp %g of the end (editor: p2 %g, p3 %g)", Value[1],
        Value[1] / UnitsPerDistance, (double)UnitsPerDistance, Value[0], (Value[1] - Value[0]) / Value[1],
        Value[1] / UnitsPerDistance, (Value[1] - Value[0]) / Value[1]);
}

static void ApplyTableFog(void *Device, float End) {
    /* Density when the ini gives none: fog 98 per cent at the end of the shader's fog. exp: e^(-d * k) = 0.02 gives
       k = 3.912 / end; exp2: e^(-(d * k)^2) = 0.02 gives k = 1.978 / end. */
    const float Density = TableDensitySet ? TableDensity : (TableMode == 1 ? 3.912f : 1.978f) / End;
    OriginalSetRenderState(Device, FogTableMode, (DWORD)TableMode);
    OriginalSetRenderState(Device, FogDensity, AsBits(Density));
    const DWORD Key = (DWORD)TableMode ^ AsBits(Density);
    if (Key != TableLogged) {
        TableLogged = Key;
        Log("[fog] table fog: %s, density %g (end of the shader's fog %g)", TableMode == 1 ? "exp" : "exp2", Density, End);
    }
}

static float Length3(const float *Row) { return (float)sqrt((double)Row[0] * Row[0] + (double)Row[1] * Row[1] + (double)Row[2] * Row[2]); }
static int Differs(float A, float B) { const float Gap = A < B ? B - A : A - B; return Gap > A * 1.0e-4f; }

/* Works c60 out from the projection's scales, the end of the fog and the mode (the comment above says what S is). */
static void RadialRecompute(void) {
    static int Lines;
    float Factor = 1.0f;
    if (RadialMode) {
        const double Log2E = 1.4426950408889634;
        const float Density = TableDensitySet ? TableDensity : (RadialMode == 1 ? 3.912f : 1.978f) / (RadialEnd > 0.0f ? RadialEnd : 1.0e30f);
        Factor = (float)(RadialMode == 1 ? Density * Log2E : Density * sqrt(Log2E));
        if (RadialEnd <= 0.0f && !TableDensitySet) Factor = 0.0f;   /* the end of the fog is not known yet: no fog until it is */
    }
    RadialConstants[0] = RadialKnown ? Factor / RadialScaleX : 0.0f;
    RadialConstants[1] = RadialKnown ? Factor / RadialScaleY : 0.0f;
    RadialConstants[2] = 0.0f; RadialConstants[3] = Factor;
    RadialDirty = 1;
    if (Lines < 8) {
        Lines++;
        Log("[fog] frame %u: radial fog (%s): scales %g (x) and %g (y), end of the fog %g; c%d = (%g, %g, 0, %g)", Frames,
            RadialMode == 0 ? "linear" : RadialMode == 1 ? "exp" : "exp2", RadialScaleX, RadialScaleY, RadialEnd,
            RiotRadialFogConstant, RadialConstants[0], RadialConstants[1], RadialConstants[3]);
    }
}

/* Sends c60 when it changed or when it has not been sent this frame (a device reset would clear it; the game's own
   writes of a long block that holds it are patched in the watcher below). */
static void SendRadial(void *Self, int Force) {
    if (!Force && !RadialDirty && RadialSentKnown && RadialSentFrame == Frames) return;
    OriginalSetVertexShaderConstantF(Self, RiotRadialFogConstant, RadialConstants, 1);
    RadialSentKnown = 1; RadialSentFrame = Frames; RadialDirty = 0;
}

/* Called with every write of c0..c3. */
static void NoteProjection(void *Self, const float *Data) {
    const float Forward = Length3(Data + 12);
    if (Forward > 0.999f && Forward < 1.001f) {
        const float X = Length3(Data), Y = Length3(Data + 4);
        if (X > 0.01f && Y > 0.01f && (!RadialKnown || Differs(X, RadialScaleX) || Differs(Y, RadialScaleY))) {
            RadialScaleX = X; RadialScaleY = Y; RadialKnown = 1;
            RadialRecompute();
        }
    }
    SendRadial(Self, 0);
}

static HRESULT STDMETHODCALLTYPE WatchedSetVertexShaderConstantF(void *Self, UINT Start, const float *Data, UINT Count) {
    float Own[256 * 4];   /* a vertex shader has 256 float constants, so no write can be longer */
    const float *Pass = Data;
    if (RadialWanted && Data && Start == 0 && Count >= 4) NoteProjection(Self, Data);
    if (Data && Start <= ConstantLast && Start + Count > ConstantFirst) {
        for (UINT Register = Start; Register < Start + Count; Register++) {
            if (Register < ConstantFirst || Register > ConstantLast) continue;
            const int Slot = (int)(Register - ConstantFirst);
            const float *const Value = Data + (Register - Start) * 4;
            ConstantWrites++;
            if (Logging && (!ConstantSeen[Slot] || memcmp(LastConstants[Slot], Value, sizeof LastConstants[Slot]) != 0) &&
                ConstantLines < MostConstantLines) {
                Log("[fog] frame %u: vertex shader constant c%u = (%g, %g, %g, %g), written with %u register(s) from c%u",
                    Frames, Register, Value[0], Value[1], Value[2], Value[3], Count, Start);
                if (++ConstantLines == MostConstantLines) Log("[fog] constants: enough lines written; the rest are only counted");
            }
            ConstantSeen[Slot] = 1;
            memcpy(LastConstants[Slot], Value, sizeof LastConstants[Slot]);
            if (Register == ConstantFirst && LooksLikeFog(Value)) { FogLastSeen = 1; FogLastFrame = Frames; }
            /* The game also writes back the block it read, with our values in it; that is not the game's fog. */
            if (Register == ConstantFirst && (Logging || DistanceSet || RampSet || ScaleSet) && LooksLikeFog(Value) &&
                !(OwnFogKnown && Value[0] == OwnStart && Value[1] == OwnEnd)) SayGamesFog(Value);
            if (Register == ConstantFirst && (DistanceSet || RampSet || ScaleSet) && Count <= 256 && LooksLikeFog(Value)) {
                if (Pass == Data) memcpy(Own, Data, (size_t)Count * 4 * sizeof(float));
                float *const Fog = Own + (Register - Start) * 4;
                /* The game also writes back the block it read, with our end in it: that one is not scaled again. */
                const int Ours = OwnFogKnown && Value[0] == OwnStart && Value[1] == OwnEnd;
                const float NewEnd = DistanceSet ? DistanceWanted * UnitsPerDistance * ScaleWanted : Ours ? Fog[1] : Fog[1] * ScaleWanted;
                const float Ramp = RampSet ? RampWanted : (Fog[1] - Fog[0]) / Fog[1];
                const float NewStart = NewEnd - Ramp * NewEnd;
                if (NewEnd > NewStart) {
                    Fog[0] = NewStart; Fog[1] = NewEnd; OwnStart = NewStart; OwnEnd = NewEnd; OwnFogKnown = 1;
                    Fog[2] = 1.0f / (NewEnd - NewStart); Fog[3] = NewEnd / (NewEnd - NewStart);
                    Pass = Own;
                    if (ChangedLines < 3) {
                        Log("[fog] c50 replaced: start %g -> %g, end %g -> %g", Value[0], NewStart, Value[1], NewEnd);
                        ChangedLines++;
                    }
                }
            }
            if (RadialMode && Register == ConstantFirst && LooksLikeFog(Value)) {
                const float End = (Pass == Own ? Own + (Register - Start) * 4 : Value)[1];
                if (End != RadialEnd) { RadialEnd = End; RadialRecompute(); }
            }
            if (Register == ConstantFirst && TableMode && LooksLikeFog(Value) && (!TableFrameSet || TableFrame != Frames)) {
                const float *const Used = Pass == Own ? Own + (Register - Start) * 4 : Value;
                ApplyTableFog(Self, Used[1]);
                TableFrame = Frames; TableFrameSet = 1;
            }
        }
    }
    /* A write that covers the radial constant (the game also writes a block of 128 registers from c0) keeps ours in it. */
    if (RadialWanted && Data && Count <= 256 && Start <= RiotRadialFogConstant && Start + Count > RiotRadialFogConstant) {
        if (Pass == Data) memcpy(Own, Data, (size_t)Count * 4 * sizeof(float));
        memcpy(Own + (RiotRadialFogConstant - Start) * 4, RadialConstants, sizeof RadialConstants);
        Pass = Own;
    }
    if (RadialWanted && RadialDirty) SendRadial(Self, 1);
    return OriginalSetVertexShaderConstantF(Self, Start, Pass, Count);
}

/* The game forces the fog colour for blend modes 2 to 6 (table at 0x5ba100: black, black, black, white, grey; the
   level-editor project's notes, and every draw of the 0.6.36a log fits it): additive SRCALPHA * ONE (modes 2 and 4),
   ZERO * SRCALPHA (mode 5) and DESTCOLOR * SRCCOLOR (mode 6). Every other draw - opaque, SRCALPHA * INVSRCALPHA,
   ONE * SRCALPHA - uses the level's colour, which is what [Fog] Colour replaces. */
static int ForcedFogColour(void) {
    if (!Requested[AlphaBlendEnable]) return 0;
    const DWORD Source = Requested[SourceBlend], Destination = Requested[DestinationBlend];
    return (Source == 5 && Destination == 2) || (Source == 1 && Destination == 5) || (Source == 9 && Destination == 3);
}

static void FixFogColour(void *Self) {
    DWORD Wanted = Requested[FogColour];
    if (!ForcedFogColour() && (Wanted & 0xFFFFFF) == 0) Wanted = 0xFF000000u | ColourWanted;
    if (AppliedKnown && AppliedColour == Wanted) return;
    OriginalSetRenderState(Self, FogColour, Wanted);
    AppliedColour = Wanted; AppliedKnown = 1;
}

/* Both draw calls only make sure the fog colour is the one asked for (see FixFogColour). */
static HRESULT STDMETHODCALLTYPE WatchedDrawPrimitive(void *Self, DWORD Type, UINT Start, UINT Count) {
    if (ColourSet) FixFogColour(Self);
    return OriginalDrawPrimitive(Self, Type, Start, Count);
}

static HRESULT STDMETHODCALLTYPE WatchedDrawIndexedPrimitive(void *Self, DWORD Type, INT Base, UINT Min, UINT Vertices, UINT Start, UINT Count) {
    if (ColourSet) FixFogColour(Self);
    return OriginalDrawIndexedPrimitive(Self, Type, Base, Min, Vertices, Start, Count);
}

/* Every kind of colour clear seen (back buffer or not, flags, the game's colour), counted for the summary. */
typedef struct { int BackBuffer; DWORD Flags, Colour; unsigned Count, FirstFrame; } ClearKind;
enum { MostClearKinds = 16 };
static ClearKind ClearKinds[MostClearKinds];
static int ClearKindCount;

static void NoteClear(int BackBuffer, DWORD Flags, DWORD Colour) {
    for (int Index = 0; Index < ClearKindCount; Index++)
        if (ClearKinds[Index].BackBuffer == BackBuffer && ClearKinds[Index].Flags == Flags && ClearKinds[Index].Colour == Colour) {
            ClearKinds[Index].Count++;
            return;
        }
    if (ClearKindCount == MostClearKinds) return;
    ClearKinds[ClearKindCount++] = (ClearKind){ BackBuffer, Flags, Colour, 1, Frames };
}

static void Summary(const char *When) {
    Log("[fog] summary %s (%u frames):", When, Frames);
    for (size_t Index = 0; Index < sizeof States / sizeof *States; Index++)
        Log("[fog]   %s: set %u time(s)%s", States[Index].Name, States[Index].Sets, States[Index].Seen ? "" : ", never");
    Log("[fog]   c%d and c%d: %u write(s) in all", ConstantFirst, ConstantLast, ConstantWrites);
    for (int Index = 0; Index < ClearKindCount; Index++)
        Log("[fog]   clear of the %s, flags 0x%lX, the game's colour 0x%08lX: %u time(s), first at frame %u",
            ClearKinds[Index].BackBuffer ? "back buffer" : "another render target", (unsigned long)ClearKinds[Index].Flags,
            (unsigned long)ClearKinds[Index].Colour, ClearKinds[Index].Count, ClearKinds[Index].FirstFrame);
}

/* Clear (slot 43). Test for the black square at the end of a corridor: if it is a part of the screen nothing is drawn on,
   what shows there is the colour the back buffer is cleared with. With [Fog] Colour set, clears of the back buffer (never
   of other render targets such as the shadow textures) use the fog colour. */
typedef HRESULT (STDMETHODCALLTYPE *ClearFunctionType)(void *, DWORD, const void *, DWORD, DWORD, float, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *GetRenderTargetFunctionType)(void *, DWORD, void **);
typedef HRESULT (STDMETHODCALLTYPE *GetBackBufferFunctionType)(void *, UINT, UINT, DWORD, void **);
typedef ULONG (STDMETHODCALLTYPE *ReleaseFunctionType)(void *);
enum { SlotGetBackBuffer = 18, SlotGetRenderTarget = 38, SlotClear = 43, ClearTarget = 1, MostClearLines = 12 };
static ClearFunctionType OriginalClear;
static int ClearLines;

static void ReleaseSurface(void *Surface) {
    if (Surface) ((ReleaseFunctionType)(size_t)(*(DWORD **)Surface)[2])(Surface);
}

static int TargetIsBackBuffer(void *Self) {
    DWORD *const Vtable = *(DWORD **)Self;
    void *Target = NULL, *Back = NULL;
    ((GetRenderTargetFunctionType)(size_t)Vtable[SlotGetRenderTarget])(Self, 0, &Target);
    ((GetBackBufferFunctionType)(size_t)Vtable[SlotGetBackBuffer])(Self, 0, 0, 0, &Back);
    const int Same = Target && Target == Back;
    ReleaseSurface(Target);
    ReleaseSurface(Back);
    return Same;
}

static HRESULT STDMETHODCALLTYPE WatchedClear(void *Self, DWORD Count, const void *Rects, DWORD Flags, DWORD Colour, float Z,
                                              DWORD Stencil) {
    /* The game draws the scene into its own render target, cleared once a frame with colour, depth and stencil in black
       (measured, 0.6.36h: 2998 of 3000 frames). Where nothing is drawn (the black square at the end of the D-Block
       corridor, seen red with the fog off in 0.6.36i) that clear colour shows, so it takes the fog colour - but only while
       the level's fog is being written, so menus, the loading screen and the logo keep their own. The back buffer is never
       touched: it is cleared only at start-up, and a clear there turns the bars of a 4:3 screen red (seen in 0.6.36i). */
    const int Candidate = (Flags & 7) == 7 && Colour == 0xFF000000u;
    const int BackBuffer = (Logging || Candidate) ? TargetIsBackBuffer(Self) : 0;
    const int SceneClear = Candidate && !BackBuffer && FogLive();
    if (Logging) {
        NoteClear(BackBuffer, Flags, Colour);
        if (SceneClear && ClearLines < MostClearLines) {
            ClearLines++;
            Log("[fog] frame %u: Clear of the scene render target, flags 0x%lX, colour 0x%08lX -> 0x%08lX", Frames,
                (unsigned long)Flags, (unsigned long)Colour, (unsigned long)(0xFF000000u | ColourWanted));
        }
    }
    if (SceneClear) Colour = 0xFF000000u | ColourWanted;
    return OriginalClear(Self, Count, Rects, Flags, Colour, Z, Stencil);
}

static int Replace(DWORD *Vtable, int Slot, void *Ours) {
    const DWORD Value = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &Value, 4);
}

static void DeviceCreated(void *Device, HWND Window) {
    (void)Window;
    DWORD *const Vtable = *(DWORD **)Device;
    if (OriginalSetRenderState) return;
    OriginalSetRenderState = (SetRenderStateFunctionType)(size_t)Vtable[SlotSetRenderState];
    OriginalSetVertexShaderConstantF = (SetVertexShaderConstantFFunctionType)(size_t)Vtable[SlotSetVertexShaderConstantF];
    int Ok = Replace(Vtable, SlotSetRenderState, (void *)WatchedSetRenderState) &&
             Replace(Vtable, SlotSetVertexShaderConstantF, (void *)WatchedSetVertexShaderConstantF);
    if (Ok && ColourSet) {
        OriginalDrawPrimitive = (DrawPrimitiveFunctionType)(size_t)Vtable[SlotDrawPrimitive];
        OriginalDrawIndexedPrimitive = (DrawIndexedPrimitiveFunctionType)(size_t)Vtable[SlotDrawIndexedPrimitive];
        Ok = Replace(Vtable, SlotDrawPrimitive, (void *)WatchedDrawPrimitive) &&
             Replace(Vtable, SlotDrawIndexedPrimitive, (void *)WatchedDrawIndexedPrimitive);
    }
    if (Ok && ColourSet) {
        OriginalClear = (ClearFunctionType)(size_t)Vtable[SlotClear];
        Ok = Replace(Vtable, SlotClear, (void *)WatchedClear);
        Log("[fog] the scene render target is cleared with the fog colour while the level's fog is on 0x%06lX: %s", (unsigned long)ColourWanted, Ok ? "ok" : "FAILED");
    }
    Log("[fog] the device's render states and constants%s watched: %s", ColourSet ? " and draws" : "", Ok ? "ok" : "FAILED");
    if (!Ok) { OriginalSetRenderState = NULL; OriginalSetVertexShaderConstantF = NULL; }
    else if (RadialWanted) {
        SendRadial(Device, 1);
    }
}

/* A reset clears the device's constants, so the radial one is sent again. */
static void AfterReset(void *Device, long Result) {
    if (Result >= 0 && RadialWanted && OriginalSetVertexShaderConstantF) {
        SendRadial(Device, 1);
    }
}

static void BeforePresent(void *Device) {
    (void)Device;
    Frames++;
    if (!Logging) return;
    if (Frames == 600) Summary("after 600");
    else if (Frames == 3000) Summary("after 3000");
}

void RiotFogApply(void) {
    FogOff = IniInt("Debug", "FogOff", 0);
    Logging = IniInt("Debug", "LogFog", 0);
    const float Unset = -1.0e30f;
    DistanceWanted = IniFloat("Fog", "Distance", Unset); DistanceSet = DistanceWanted != Unset && DistanceWanted > 0.0f;
    ScaleWanted = IniFloat("Fog", "Scale", 1.0f); ScaleSet = ScaleWanted > 0.0f && ScaleWanted != 1.0f; if (!ScaleSet) ScaleWanted = 1.0f;
    RampWanted = IniFloat("Fog", "Ramp", Unset); RampSet = RampWanted > 0.0f && RampWanted <= 1.0f;
    TableDensity = IniFloat("Fog", "Density", 0.0f); TableDensitySet = TableDensity > 0.0f;
    char Text[16];
    IniText("Fog", "Colour", "", Text, sizeof Text);
    if (Text[0]) { ColourWanted = (DWORD)strtoul(Text, NULL, 16) & 0xFFFFFF; ColourSet = 1; }
    IniText("Fog", "Mode", "linear", Text, sizeof Text);
    if (_stricmp(Text, "exp") == 0) TableMode = 1;
    else if (_stricmp(Text, "exp2") == 0) TableMode = 2;
    else if (_stricmp(Text, "linear") != 0 && Text[0]) Log("[fog] [Fog] Mode \"%s\" is not linear, exp or exp2; the game's linear fog is kept", Text);
    IniText("Fog", "Type", "planar", Text, sizeof Text);
    if (_stricmp(Text, "radial") == 0) {
        /* The device's table fog is on the depth only, so with a radial fog exp and exp2 are made in the vertex shaders. */
        RadialWanted = 1; RadialMode = TableMode; TableMode = 0;
        RiotVertexShaderRadialFog(RadialMode);
    } else if (_stricmp(Text, "planar") != 0 && Text[0]) Log("[fog] [Fog] Type \"%s\" is not planar or radial; the game's planar fog is kept", Text);
    if (!Logging && !FogOff && !DistanceSet && !RampSet && !ColourSet && !ScaleSet && !TableMode && !RadialWanted) return;
    if (FogOff) Log("[fog] FogOff: the game's fog is kept off ([Debug] FogOff), a test");
    if (TableMode) Log("[fog] Mode %s: the device's table fog replaces the shader's linear fog ([Fog] Mode)", TableMode == 1 ? "exp" : "exp2");
    if (RadialWanted) Log("[fog] Type radial, Mode %s: the fog is computed on the distance to the camera, by the vertex shaders ([Fog] Type)",
        RadialMode == 0 ? "linear" : RadialMode == 1 ? "exp" : "exp2");
    if (DistanceSet || RampSet || ColourSet || ScaleSet)
        Log("[fog] the game's fog is changed ([Fog]): distance %s, scale %g, ramp %s, colour %s", DistanceSet ? "set" : "as the game's",
            ScaleWanted, RampSet ? "set" : "as the game's", ColourSet ? "set" : "as the game's");
    static const RiotDeviceHooks Hooks = { .Created = DeviceCreated, .AfterReset = AfterReset, .BeforePresent = BeforePresent };
    if (!RiotDeviceWatch(&Hooks)) Log("[fog] the device could not be watched; the fog is left as it is");
    else Log("[fog] waiting for the device");
}
