/*
 * RiotRendering - shadows, level of detail and draw distance
 *
 * This file holds three parts, in this order: the settings that change how the game draws (everything below this
 * comment), after the first banner the soft shadows, a blur of each shadow texture (it was RiotShadowSoft.c), and
 * after the second banner the measurement of the game's shadows (it was RiotShadowTrace.c).
 *
 * The pixel shader the scene is drawn through lives in RiotShader.c, which shares none of this file's
 * per-game address table.
 *
 * Every address was confirmed by reverse engineering (RiotEngineNotes.md, section 9j) and every hook checks the
 * original bytes before changing anything. Addresses of 0 mean the feature is absent or not needed in that game.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotLive.h"
#include "RiotRendering.h"
#include "RiotSystem.h"
#include "RiotDevice.h"
#include "RiotDisplay.h"
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define COBJMACROS
#include <d3d9.h>

/* ================================================================ Per-game addresses */
typedef struct {
    DWORD ShadowPush, ShadowCompare;                       /* push 0x100 / cmp ebp,0x100 (shadow texture size) */
    DWORD LodCall, LodFunction;                            /* LOD pick for characters */
    DWORD StaticLodCall, StaticLodFunction;                /* LOD pick for static objects */
    DWORD FadeSlot, FadeFunction; int FadeTakesInts;       /* shadow fade distance setter (vtable slot) */
    DWORD CullSites[6]; int CullCount; DWORD CullVariable; /* reads of the cull distance multiplier */
    DWORD OptionAt; unsigned char OptionBytes[6]; int OptionLength;   /* shadow option load in ShadowMgr::Add */
    DWORD DirectionCall, DirectionFunction, DirectionCompare, DirectionSin45;  /* shadow light direction (45 deg) */
    DWORD RenderVtable, RenderBegin, RenderBeginReturn, RenderEnd, RenderEndReturn;  /* render to texture (slots 12/14) */
    DWORD RenderVtable2;           /* a second renderer class sharing the same two functions (0 = none) */
    int RenderBeginArgBytes;       /* stack bytes the begin function pops (8 = texture and flag; 12 = texture, margin and flag) */
    DWORD DeviceOffset;            /* where the renderer keeps its IDirect3DDevice9 */
    DWORD TextureVtable, TextureSize, TextureSizeReturn, TextureManager;  /* texture size (slot 4) and its manager */
    DWORD TextureD3DOffset;        /* where the texture object keeps its Direct3D texture */
    /* The jz of ShadowMgr's receiver loop (FUN_004CE1A0) that skips an object whose [object + 8] lacks bit 0x2000000. */
    DWORD ReceiverFlagJump; unsigned char ReceiverBytes[6];   /* the six bytes of that jz, to be checked before they are replaced */
    /* The call that draws an object whose [object + 0x10] has bit 0x200 (a thiscall with one stack argument, RET 4), and the
     * function it calls. Ties That Bind only: it reads [object + 0x68] with no test. */
    DWORD ObjectDrawCall, ObjectDraw;
    /* The call that tests a ray against the triangles of one node of an object's model (FUN_0042B2F0 calls FUN_004283C0: eight
     * stack arguments, RET 0x20, the result in EAX, -1 = no hit) and that function. Ties That Bind only. */
    DWORD RayCall, RayFunction;
    /* 0.6.70an: the distance cull of FUN_00491970 (PIH), a thiscall with one stack argument (a sphere: x, y, z, radius), RET 4. Its first test
     * reads [object + 0x74] with no multiplier, so [AdvancedVideo] CullingRenderDistance never reached it; the two calls are in FUN_00492CC0.
     * CullCap is the float it multiplies by 2048 for the most it allows. */
    DWORD CullSphereCalls[2], CullSphereFunction, CullCap;
    /* 0.6.70at: the two tests of a chunk against the screen window, both thiscalls with the window in ECX and one stack argument (RET 4), 0 =
     * crosses the window, 1 = outside it: FUN_004BA9F0 (a box: six floats) and FUN_004BC770 (a sphere: x, y, z, radius). Their calls are all in
     * FUN_004B7580. PIH only. */
    DWORD WindowBoxCalls[3], WindowBoxFunction, WindowSphereCalls[2], WindowSphereFunction;
    /* What the game multiplies the float at CullCap by (PIH: 2048, the position scale; TTB: 1, its cap is already in its own units). Only for the log. */
    float CullCapScale;
} RenderingAddresses;

static const RenderingAddresses Addresses[GameCount] = {
    [GamePIH] = {
        0x492AE7, 0x4CEF36,
        0x492B0D, 0x46B220,
        0x492B23, 0x491800,
        0x58CA68, 0x4084A0, 1,
        {0x41300A, 0x491020, 0x49116B, 0x491A1D, 0x493586, 0x4989DB}, 6, 0x5C6D1C,
        0x4CEEA0, {0x8B,0x15,0x00,0x6D,0x5C,0x00}, 6,
        0x4CDFD6, 0x4CC020, 0x4CC16C, 0x595B54,
        0x593BF8, 0x49AF40, 0x49B03C, 0x49B0F0, 0x49B119,
        0, 8, 0x268,
        0x58FFE0, 0x445100, 0x44516A, 0x5C8BD0, 0x64,
        0x4CE71D, {0x0F,0x84,0xBA,0x02,0x00,0x00},   /* jz LAB_004CE9DD */
        0, 0,
        0, 0,
        {0x492D35, 0x492DBC}, 0x491970, 0x5C6DF4,
        {0x4B7627, 0x4B76B5, 0x4B7739}, 0x4BA9F0, {0x4B7618, 0x4B772A}, 0x4BC770,
        2048.0f },
    /* TTB's begin (0x49FDF0) takes three arguments (texture, viewport margin, flag) and makes a depth buffer of its own
     * only when the flag is not 0. Shadow textures are made with flags 0x480001 there too (FUN_004D9860 calls FUN_0044E460). */
    [GameTTB] = {
        0x496B35, 0x4DC613,
        0x496B5B, 0x470CC0,
        0x496B71, 0x495870,
        0x5E6CE4, 0x409B40, 0,
        {0}, 0, 0,
        0x4DC590, {0xA1,0xE0,0x9E,0x63,0x00}, 5,
        0x4DB757, 0x4D9FC0, 0x4DA10C, 0x5F0DB8,
        0x5EE5D8, 0x49FDF0, 0x49FFD1, 0x4A0090, 0x4A00BF,   /* renderer A (FUN_0049EED0); begin ends in RET 0xC (0x49FFD1); end's early return (0x4A00BF) is a plain RET */
        0x5EE970, 12, 0x1B4,                                /* renderer B (FUN_004A1CF0) shares slots 12 and 14; device at +0x1B4 */
        0x5EAF48, 0x44B5F0, 0x44B6A0, 0, 0x68,              /* texture class: size function in slot 4; Direct3D texture at +0x68; its manager not read yet */
        0x4DBDD4, {0x0F,0x84,0x37,0x03,0x00,0x00},   /* jz LAB_004DC111: the third test of FUN_004DB8F0's loop, test [esi+8], 0x2000000 at 0x4DBDCD (read in Ghidra, 0.6.50a) */
        0x4A5E9D, 0x496B80,     /* FUN_004A5DB0's call of FUN_00496B80 (MOV ESI, ECX; MOV EDI, [ESI+0x68]; later MOV EDX, [EDI] at 0x496C1A) */
        0x42B842, 0x4283C0,     /* FUN_0042B2F0's call of FUN_004283C0 (eight pushes, EDI last = the object, EAX the node; ends in RET 0x20; CMP EAX, -1 after it) */
        /* 0.6.77a: FUN_004959E0 is the distance cull (the same function as PIH's FUN_00491970: __thiscall (object, float *sphere), RET 4, tests [object + 8] & 0x30000000,
         * reads [object + 0x74] and the cap DAT_00639FD4 read at 0x4959F1); its two calls are in FUN_004973C0 (PIH's FUN_00492CC0). TTB has no multiplier variable
         * to patch: its reads of 0.75 (DAT_005E6C38, shared by ten unrelated reads) are the PIH's _DAT_0058C9C4, and the multiplier that PIH multiplies before
         * them does not exist here. So CullSites is empty and only the call hook is used. */
        {0x497427, 0x49749D}, 0x4959E0, 0x639FD4,
        /* 0.6.77b: the culling window. FUN_004C5710 is the 6-float box test (PIH FUN_004BA9F0: same __thiscall (window, box), same window layout
         * [3],[4],[0],[1], 1.0 constant DAT_005E6BFC, camera matrix DAT_007410C0), FUN_004C6FA0 the sphere test (PIH FUN_004BC770). FUN_004BD040 (the
         * small PIH FUN_004B7580) calls the sphere at 0x4BD079 and then the box at 0x4BD0AD; the box has a second call at 0x4C006A. FUN_004C5EF0 (12-float
         * oriented box) has no reference and is not used. */
        {0x4C006A, 0x4BD0AD, 0}, 0x4C5710, {0x4BD079, 0}, 0x4C6FA0,
        1.0f },
};
static const RenderingAddresses *A;

/* ================================================================ LOD */
static float LodInverseSquared = 1.0f;   /* 1 / scale^2 */
static volatile LONG LodCalls, StaticLodCalls;

/* Characters: 0x46B220 (distance^2, model). */
typedef int (ThisCall *LodFunctionType)(void *, float, void *);
static LodFunctionType OriginalLod;
static int ThisCall HookLod(void *Self, float Distance2, void *Model) {
    if (TraceEnabled && InterlockedIncrement(&LodCalls) <= 3)
        Log("[trace] Character LOD: object=%p model=%p dist2=%g -> %g", Self, Model, Distance2, Distance2 * LodInverseSquared);
    return OriginalLod(Self, Distance2 * LodInverseSquared, Model);
}

/* Static objects: 0x491800 (model, distance^2). */
typedef int (ThisCall *StaticLodFunctionType)(void *, void *, float);
static StaticLodFunctionType OriginalStaticLod;
static int ThisCall HookStaticLod(void *Self, void *Model, float Distance2) {
    if (TraceEnabled && InterlockedIncrement(&StaticLodCalls) <= 3)
        Log("[trace] Object LOD: object=%p model=%p dist2=%g -> %g", Self, Model, Distance2, Distance2 * LodInverseSquared);
    return OriginalStaticLod(Self, Model, Distance2 * LodInverseSquared);
}

/* ================================================================ Shadow fade distance
   PIH passes integers (start, end, two more ints); TTB passes floats (start, end). */
static float ShadowDistanceScale = 1.0f;
static volatile LONG FadeCalls;
typedef void (ThisCall *FadeIntFunctionType)(void *, int, int, int, int);
typedef void (ThisCall *FadeFloatFunctionType)(void *, float, float);
static void *OriginalFade;
static void ThisCall HookFadeInt(void *Self, int Start, int End, int A1, int A2) {
    int NewStart = (int)(Start * ShadowDistanceScale + 0.5f), NewEnd = (int)(End * ShadowDistanceScale + 0.5f);
    if (TraceEnabled && InterlockedIncrement(&FadeCalls) <= 5)
        Log("[trace] Shadow fade: start %d end %d (%d, %d) -> %d %d", Start, End, A1, A2, NewStart, NewEnd);
    ((FadeIntFunctionType)OriginalFade)(Self, NewStart, NewEnd, A1, A2);
}
static void ThisCall HookFadeFloat(void *Self, float Start, float End) {
    if (TraceEnabled && InterlockedIncrement(&FadeCalls) <= 5)
        Log("[trace] Shadow fade: start %g end %g -> %g %g", Start, End, Start * ShadowDistanceScale, End * ShadowDistanceScale);
    ((FadeFloatFunctionType)OriginalFade)(Self, Start * ShadowDistanceScale, End * ShadowDistanceScale);
}

/* ================================================================ Shadow light angle
   The game (PIH 0x4CC020 / TTB 0x4D9FC0, thiscall) stores the normalised light - caster vector at this+0xE and,
   when its height (y) is below sin 45 deg, raises it to exactly 45 deg. With MinAngle the original clamp never
   fires (its fcomp reads NeverBelow = -2) and the same adjustment is done here: y = horizontal * tan(angle). */
static float NeverBelow = -2.0f, DirectionSin = 0.70710678f, DirectionTan = 1.0f;
typedef int (ThisCall *DirectionFunctionType)(void *, void *);
static DirectionFunctionType OriginalDirection;
static volatile LONG DirectionCalls;
static int ThisCall HookDirection(void *Self, void *Caster) {
    int Result = OriginalDirection(Self, Caster);
    float V[3]; memcpy(V, (char *)Self + 0xE, sizeof V);
    if ((V[0] != 0.0f || V[1] != 0.0f || V[2] != 0.0f) && V[1] < DirectionSin) {
        float Horizontal = sqrtf(V[0] * V[0] + V[2] * V[2]);
        if (Horizontal > 0.0f) {
            float Y = Horizontal * DirectionTan, Length = sqrtf(Horizontal * Horizontal + Y * Y);
            float Out[3] = { V[0] / Length, Y / Length, V[2] / Length };
            if (TraceEnabled && InterlockedIncrement(&DirectionCalls) <= 3)
                Log("[trace] Shadow light: (%.2f %.2f %.2f) -> (%.2f %.2f %.2f)", V[0], V[1], V[2], Out[0], Out[1], Out[2]);
            memcpy((char *)Self + 0xE, Out, sizeof Out);
        } else {
            float Out[3] = { 0.0f, 1.0f, 0.0f };   /* light straight below */
            memcpy((char *)Self + 0xE, Out, sizeof Out);
        }
    }
    return Result;
}

/* ================================================================ Render to texture
   The Suffering: renderer at [0x6DD650], vtable 0x593BF8. Begin (slot 12, 0x49AF40) saves the current render target and
   depth buffer and switches only the target; end (slot 14, 0x49B0F0) restores the target. Begin takes (texture, flag)
   and ends in "ret 8"; end takes nothing and ends in "ret".
   Ties That Bind: two renderer classes (vtables 0x5EE5D8 and 0x5EE970) share the same begin (0x49FDF0) and end (0x4A0090).
   Begin takes (texture, margin, flag) and ends in "ret 0xC"; it makes a depth buffer of its own only when the flag is not 0.
   Direct3D 9 needs a depth buffer at least as large as the target, so after the game's begin the device is asked which
   depth buffer is current and, only when it is smaller than the texture (a 2048 shadow against a screen buffer), one
   of the texture's size is made and set. The end puts the earlier depth buffer back (the game's end restores the target). */
typedef int (ThisCall *RenderBegin2FunctionType)(void *, void *, int);
typedef int (ThisCall *RenderBegin3FunctionType)(void *, void *, int, int);
typedef int (ThisCall *RenderEndFunctionType)(void *);
static RenderBegin2FunctionType OriginalRenderBegin2;
static RenderBegin3FunctionType OriginalRenderBegin3;
static RenderEndFunctionType OriginalRenderEnd;
static IDirect3DSurface9 *ShadowDepth, *PreviousDepth;
static volatile LONG RenderCalls, RenderFailures, RenderRefusals;
/* 0.6.73b: a shadow texture is being drawn (between the game's begin and end), for [Debug] iShadowDraws = 3, which lists what the casters are drawn with. */
static volatile int ShadowPassActive;
static unsigned ShadowPassWidth, ShadowPassHeight, ShadowPasses;
static void NoteShadowEvent(char Kind);   /* 0.6.73c: [Debug] iShadowDraws = 4, the order of a frame's draws and shadow passes */

static IDirect3DDevice9 *RendererDevice(void *Self) { return *(IDirect3DDevice9 **)((char *)Self + A->DeviceOffset); }

/* What both begin hooks do once the game's begin has answered. */
static int AfterRenderBegin(void *Self, void *Texture, int Result, LONG Call) {
    IDirect3DDevice9 *Device = RendererDevice(Self);
    if (Result != 0) {
        if (InterlockedIncrement(&RenderRefusals) <= 3) Log("Render to texture: the game's begin answered 0x%08lx", (unsigned long)Result);
        return Result;
    }
    if (!Texture || !Device) return Result;
    ShadowPassActive = (*(DWORD *)((char *)Texture + 0x1C) & 0x480000) == 0x480000;   /* the flags shadows are made with (0x480001) */
    if (ShadowPassActive) {
        ShadowPassWidth = *(UINT *)((char *)Texture + 0x20);
        ShadowPassHeight = *(UINT *)((char *)Texture + 0x24);
        ShadowPasses++;
        NoteShadowEvent('B');
    }
    RiotShadowSoftBegin(Texture);    /* soft shadows: remembers that this is a shadow texture */
    RiotShadowTraceBegin(Texture);   /* a measurement; does nothing unless [Debug] ShadowDump is set */
    if (ShadowDepth) { IDirect3DSurface9_Release(ShadowDepth); ShadowDepth = NULL; }
    if (PreviousDepth) { IDirect3DSurface9_Release(PreviousDepth); PreviousDepth = NULL; }
    IDirect3DSurface9 *Current = NULL;
    UINT Width = *(UINT *)((char *)Texture + 0x20), Height = *(UINT *)((char *)Texture + 0x24);
    if (FAILED(IDirect3DDevice9_GetDepthStencilSurface(Device, &Current)) || !Current) return Result;
    D3DSURFACE_DESC Desc;
    if (FAILED(IDirect3DSurface9_GetDesc(Current, &Desc))) { IDirect3DSurface9_Release(Current); return Result; }
    int NeedsDepth = Width > Desc.Width || Height > Desc.Height;
    if (Call == 1) {
        Log("Render to texture %ux%u, current depth %ux%u (format %d, multisample %d)%s", Width, Height, Desc.Width, Desc.Height,
            (int)Desc.Format, (int)Desc.MultiSampleType, NeedsDepth ? ": creating a depth buffer of the texture size" : "");
        if (A->TextureManager)
            Log("Texture cache: %lu of %lu KB in use", *(DWORD *)(A->TextureManager + 8) >> 10, *(DWORD *)(A->TextureManager + 4) >> 10);
    }
    if (!NeedsDepth) { IDirect3DSurface9_Release(Current); return Result; }
    /* A depth texture (INTZ, [Debug] iDepthTest) is a FourCC, not a format a depth surface can be made in: the shadow's own is a D24S8 then. */
    const D3DFORMAT DepthFormat = (DWORD)Desc.Format > 0xFF ? D3DFMT_D24S8 : Desc.Format;
    HRESULT Hr = IDirect3DDevice9_CreateDepthStencilSurface(Device, Width, Height, DepthFormat, D3DMULTISAMPLE_NONE, 0, TRUE, &ShadowDepth, NULL);
    if (FAILED(Hr)) {
        ShadowDepth = NULL;
        IDirect3DSurface9_Release(Current);
        if (InterlockedIncrement(&RenderFailures) <= 3) Log("Depth %ux%u: CreateDepthStencilSurface failed (0x%08lx)", Width, Height, (unsigned long)Hr);
        return Result;
    }
    PreviousDepth = Current;         /* the reference taken by GetDepthStencilSurface is kept until the end */
    IDirect3DDevice9_SetDepthStencilSurface(Device, ShadowDepth);
    DWORD ClearFlags = D3DCLEAR_ZBUFFER;
    if (DepthFormat == D3DFMT_D24S8 || DepthFormat == D3DFMT_D24X4S4 || DepthFormat == D3DFMT_D15S1 || DepthFormat == D3DFMT_D24FS8)
        ClearFlags |= D3DCLEAR_STENCIL;
    IDirect3DDevice9_Clear(Device, 0, NULL, ClearFlags, 0, 1.0f, 0);
    return Result;
}
static int ThisCall HookRenderBegin2(void *Self, void *Texture, int Flag) {
    LONG Call = InterlockedIncrement(&RenderCalls);
    int Result = OriginalRenderBegin2(Self, Texture, Flag);
    return AfterRenderBegin(Self, Texture, Result, Call);
}
static int ThisCall HookRenderBegin3(void *Self, void *Texture, int Margin, int Flag) {
    LONG Call = InterlockedIncrement(&RenderCalls);
    static volatile LONG Described;
    int Result = OriginalRenderBegin3(Self, Texture, Margin, Flag);
    if (Result == 0 && Texture && (*(DWORD *)((char *)Texture + 0x1C) & 0x480000) == 0x480000 && InterlockedIncrement(&Described) == 1)
        Log("Render to texture: first shadow pass %ux%u, margin %d, depth flag %d", (unsigned)*(DWORD *)((char *)Texture + 0x20),
            (unsigned)*(DWORD *)((char *)Texture + 0x24), Margin, Flag);
    return AfterRenderBegin(Self, Texture, Result, Call);
}
static int ThisCall HookRenderEnd(void *Self) {
    IDirect3DDevice9 *Device = RendererDevice(Self);
    RiotShadowTraceBeforeBlur(Device);   /* [Debug] ShadowDumpKey: the texture as the game left it */
    RiotShadowSoftEnd(Device);    /* before the dump, so that the dump shows the blurred texture */
    RiotShadowTraceEnd(Device);   /* still the device's target: what the game drew can be read */
    if (ShadowPassActive) NoteShadowEvent('E');
    ShadowPassActive = 0;
    int Result = OriginalRenderEnd(Self);
    if (ShadowDepth) {
        if (Device && PreviousDepth) IDirect3DDevice9_SetDepthStencilSurface(Device, PreviousDepth);
        IDirect3DSurface9_Release(ShadowDepth); ShadowDepth = NULL;
    }
    if (PreviousDepth) { IDirect3DSurface9_Release(PreviousDepth); PreviousDepth = NULL; }
    return Result;
}

/* ================================================================ Shadow memory in the texture cache (PIH)
   Every texture of the texture manager (0x5C8BD0) adds to the amount in use the size that slot 4 of its vtable
   (0x445100) reports (pitch * height + 0x6C; callback 0x463650). The cache has a limit (+4; 10.05 MB in the
   levels tested) and, above it, the loader (0x463920) recycles textures already loaded. A 1024 shadow counts
   4 MB (256 counts 256 KB): with two of them the cache fills and the constant recycling exposes the crashes at
   0x449330 and 0x4488A1. Shadows are the only textures created with flags 0x480001 (0x4CB600); for them this hook
   reports the size they would have at 256, so the cache behaves as in the original game. */
typedef DWORD (ThisCall *TextureSizeFunctionType)(void *);
static TextureSizeFunctionType OriginalTextureSize;
static DWORD ThisCall HookTextureSize(void *Self) {
    DWORD Result = OriginalTextureSize(Self);
    char *Texture = (char *)Self;
    DWORD Flags = *(DWORD *)(Texture + 0x1C), Width = *(DWORD *)(Texture + 0x20), Height = *(DWORD *)(Texture + 0x24);
    DWORD Pitch = *(DWORD *)(Texture + 0x30);
    if ((Flags & 0x480000) == 0x480000 && *(DWORD *)(Texture + 0x44) == 0 && *(DWORD *)(Texture + A->TextureD3DOffset) != 0 &&
        Width > 256 && Height > 256 && Pitch) {
        DWORD RealBytes = Pitch * Height, Bytes256 = (Pitch / Width) * 256 * 256;
        if (Result >= RealBytes) Result = Result - RealBytes + Bytes256;
    }
    return Result;
}

/* ================================================================ Draw distance */
static float CullValue = 1.0f;

/* The first test of FUN_00491970 culls an object whose [object + 8] has bit 0x10000000 or 0x20000000 once its sphere is farther than
 * min([object + 0x74], cap) + radius, and reads [object + 0x74] with no multiplier. Proven in the game (0.6.70am dumps, then the byte at
 * 0x49197C set to 0 in Cheat Engine): the props of a cell seen from afar are drawn when that test is off, and no ini setting changed that.
 * The function's tail reads the multiplier (site 0x491A1D, already patched to CullValue) to decide the fade. So for the call the object's
 * distance is scaled and the multiplier is 1: the first test then uses distance x multiplier and the tail the same product it always did.
 * Both are put back afterwards. The cap is left as the game has it; it is logged. */
typedef int (ThisCall *CullSphereFunctionType)(void *, float *);
static CullSphereFunctionType OriginalCullSphere;
static volatile LONG CullSphereScaled;
static int ThisCall HookCullSphere(void *Self, float *Sphere) {
    DWORD *Flags = (DWORD *)((char *)Self + 8);
    float *Distance = (float *)((char *)Self + 0x74);
    if (!(*Flags & 0x30000000) || CullValue == 1.0f) return OriginalCullSphere(Self, Sphere);
    float SavedDistance = *Distance, SavedValue = CullValue;
    *Distance = SavedDistance * SavedValue; CullValue = 1.0f;
    int Result = OriginalCullSphere(Self, Sphere);
    CullValue = SavedValue; *Distance = SavedDistance;
    if (TraceEnabled && InterlockedIncrement(&CullSphereScaled) <= 5)
        Log("[trace] Distance cull: object=%p distance %g x %g (cap %g) sphere radius %g -> %s", Self, SavedDistance, SavedValue,
            *(float *)A->CullCap * A->CullCapScale, Sphere[3], Result ? "culled" : "kept");
    return Result;
}

/* ================================================================ Culling window width ([AdvancedVideo] fCullingWindowWidth)
 * The engine walks the zones from the camera's, each with a window on the screen (x, y from -1 to 1 for the camera's own), and lists a chunk
 * of a reached zone when its box (FUN_004BA9F0) or sphere (FUN_004BC770) crosses that window once projected with the camera's matrix. That
 * matrix is the 4:3 one, while the picture is widened (Hor+), so a chunk wholly inside the outer eighth of each side of a 16:9 screen was
 * never listed and appeared only when the camera turned. Proved in the game (0.6.70at test): with both tests made to answer "crosses", the
 * missing pieces at the edges were drawn. A side of the window that is the screen's own edge (-1 or 1; a side cut by a portal is left as the
 * game worked it out) is now moved out by the factor the picture is wider: 0 = automatic (the lens ratio), 1 = off, or a number. */
typedef int (ThisCall *WindowTestFunctionType)(float *, float *);
static WindowTestFunctionType OriginalWindowBox, OriginalWindowSphere;
static float WindowWidthSetting;
static volatile LONG WindowWidened;

static float *WidenedWindow(float *Window, float *Copy) {
    const float Factor = WindowWidthSetting > 0.0f ? WindowWidthSetting : RiotDisplayCullingWidth();
    if (Factor <= 1.0f) return Window;
    memcpy(Copy, Window, 5 * sizeof(float));
    if (Window[0] <= -1.0f) Copy[0] = Window[0] * Factor;
    if (Window[3] >= 1.0f) Copy[3] = Window[3] * Factor;
    if (TraceEnabled && InterlockedIncrement(&WindowWidened) <= 3)
        Log("[trace] Culling window x %g..%g -> %g..%g (x%.3f)", Window[0], Window[3], Copy[0], Copy[3], Factor);
    return Copy;
}
static int ThisCall HookWindowBox(float *Window, float *Box) {
    float Copy[5];
    return OriginalWindowBox(WidenedWindow(Window, Copy), Box);
}
static int ThisCall HookWindowSphere(float *Window, float *Sphere) {
    float Copy[5];
    return OriginalWindowSphere(WidenedWindow(Window, Copy), Sphere);
}

static void ApplyCullingWindow(void) {
    if (!A->WindowBoxFunction) return;
    WindowWidthSetting = IniFloat("AdvancedVideo", "CullingWindowWidth", 0.0f);
    if (WindowWidthSetting < 0.0f) WindowWidthSetting = 0.0f;
    if (WindowWidthSetting == 1.0f) { Log("Culling window width: off ([AdvancedVideo] fCullingWindowWidth 1)"); return; }
    OriginalWindowBox = (WindowTestFunctionType)A->WindowBoxFunction;
    OriginalWindowSphere = (WindowTestFunctionType)A->WindowSphereFunction;
    int Boxes = 0, Spheres = 0;
    int BoxSites = 0, SphereSites = 0;
    for (int Index = 0; Index < 3; Index++) if (A->WindowBoxCalls[Index]) { BoxSites++; Boxes += RedirectCall(A->WindowBoxCalls[Index], A->WindowBoxFunction, (DWORD)HookWindowBox); }
    for (int Index = 0; Index < 2; Index++) if (A->WindowSphereCalls[Index]) { SphereSites++; Spheres += RedirectCall(A->WindowSphereCalls[Index], A->WindowSphereFunction, (DWORD)HookWindowSphere); }
    if (Boxes + Spheres > 0) RiotLiveRegister("Graphics", "Culling window width (0 = automatic, 1 = original)", "AdvancedVideo", "fCullingWindowWidth", &WindowWidthSetting, 0.0f, 8.0f, WindowWidthSetting);   /* 0.6.75f: live, to compare from one camera position */
    if (WindowWidthSetting > 0.0f) Log("Culling window width x%g: %d/%d box tests, %d/%d sphere tests", WindowWidthSetting, Boxes, BoxSites, Spheres, SphereSites);
    else Log("Culling window width: automatic (the widescreen lens ratio): %d/%d box tests, %d/%d sphere tests", Boxes, BoxSites, Spheres, SphereSites);
}

/* ================================================================ Apply settings */
static void InstallRenderHooks(void) {
    static int Done, Reported;
    if (Done) return;
    if (!A->RenderVtable) {
        if (!Reported) { Reported = 1; Log("Render-to-texture hooks (soft shadows, shadow dump): not available in this game yet"); }
        return;
    }
    const unsigned char BeginReturn[3] = { 0xC2, (unsigned char)A->RenderBeginArgBytes, 0x00 };
    const DWORD Vtables[2] = { A->RenderVtable, A->RenderVtable2 };
    for (int Index = 0; Index < 2; Index++)
        if (Vtables[Index] && (((DWORD *)Vtables[Index])[12] != A->RenderBegin || ((DWORD *)Vtables[Index])[14] != A->RenderEnd)) {
            Log("Render-to-texture hooks: unexpected vtable %08lx (%08lx %08lx)", Vtables[Index], ((DWORD *)Vtables[Index])[12], ((DWORD *)Vtables[Index])[14]);
            return;
        }
    if (!BytesAre(A->RenderBeginReturn, BeginReturn, 3) || !BytesAre(A->RenderEndReturn, (const unsigned char *)"\xC3", 1)) {
        Log("Render-to-texture hooks: unexpected return instructions (begin %02x %02x, end %02x)", *(unsigned char *)A->RenderBeginReturn,
            *(unsigned char *)(A->RenderBeginReturn + 1), *(unsigned char *)A->RenderEndReturn);
        return;
    }
    DWORD BeginHook;
    if (A->RenderBeginArgBytes == 12) { OriginalRenderBegin3 = (RenderBegin3FunctionType)A->RenderBegin; BeginHook = (DWORD)HookRenderBegin3; }
    else                              { OriginalRenderBegin2 = (RenderBegin2FunctionType)A->RenderBegin; BeginHook = (DWORD)HookRenderBegin2; }
    OriginalRenderEnd = (RenderEndFunctionType)A->RenderEnd;
    int Hooked = 1;
    for (int Index = 0; Index < 2; Index++)
        if (Vtables[Index])
            Hooked &= ReplaceVtableSlot(Vtables[Index], 12, A->RenderBegin, BeginHook) && ReplaceVtableSlot(Vtables[Index], 14, A->RenderEnd, (DWORD)HookRenderEnd);
    Done = Hooked;
    Log("Render-to-texture begin/end hooks (depth buffer for shadows larger than the screen, soft shadows, shadow dump): %s%s",
        Hooked ? "ok" : "FAILED", A->RenderVtable2 && Hooked ? " (both renderer classes)" : "");
}

static void ApplyShadowResolution(void) {
    int Resolution = IniInt("AdvancedVideo", "DynamicShadowsResolution", 256);
    if (Resolution == 256) {
        if (RiotShadowTraceDumpWanted() || RiotShadowSoftWanted()) InstallRenderHooks();   /* to read or blur the shadow textures */
        return;
    }
    if (Resolution < 64 || Resolution > 2048 || (Resolution & (Resolution - 1))) {
        Log("AdvancedVideo.DynamicShadowsResolution=%d is invalid (use 128..2048, a power of 2)", Resolution);
        return;
    }
    unsigned char Push[5] = {0x68}; memcpy(Push + 1, &Resolution, 4);
    unsigned char Compare[6] = {0x81, 0xFD}; memcpy(Compare + 2, &Resolution, 4);
    int Ok = BytesAre(A->ShadowPush, (const unsigned char *)"\x68\x00\x01\x00\x00", 5) &&
             BytesAre(A->ShadowCompare, (const unsigned char *)"\x81\xFD\x00\x01\x00\x00", 6) &&
             WriteCode(A->ShadowPush, Push, 5) && WriteCode(A->ShadowCompare, Compare, 6);
    Log("Shadow %dx%d: %s", Resolution, Resolution, Ok ? "ok" : "FAILED (unexpected bytes)");
    if (!Ok) return;

    InstallRenderHooks();
    if (A->TextureVtable) {
        DWORD *Vtable = (DWORD *)A->TextureVtable;
        if (Vtable[4] == A->TextureSize && BytesAre(A->TextureSizeReturn, (const unsigned char *)"\xC3", 1)) {
            OriginalTextureSize = (TextureSizeFunctionType)A->TextureSize;
            Log("Shadows counted as 256 in the texture cache: %s",
                ReplaceVtableSlot(A->TextureVtable, 4, A->TextureSize, (DWORD)HookTextureSize) ? "ok" : "FAILED");
        } else Log("Texture cache: unexpected vtable or return (slot 4 %08lx, byte %02x)", Vtable[4], *(unsigned char *)A->TextureSizeReturn);
    }
}

static void ApplyShadowDistance(void) {
    ShadowDistanceScale = IniFloat("AdvancedVideo", "ShadowRenderDistance", 1.0f);
    if (ShadowDistanceScale == 1.0f || ShadowDistanceScale <= 0.0f) return;
    DWORD Current = *(DWORD *)A->FadeSlot;
    if (Current != A->FadeFunction) { Log("Shadow distance: unexpected vtable (%08lx)", Current); return; }
    OriginalFade = (void *)Current;
    DWORD Hook = A->FadeTakesInts ? (DWORD)HookFadeInt : (DWORD)HookFadeFloat;
    const int Hooked = WriteCode(A->FadeSlot, &Hook, 4);
    Log("Shadow distance x%.2f: %s", ShadowDistanceScale, Hooked ? "ok" : "FAILED");
    if (Hooked) RiotLiveRegister("Shadows", "Fade-out distance (x the game's)", "AdvancedVideo", "fShadowRenderDistance", &ShadowDistanceScale, 0.25f, 8.0f, ShadowDistanceScale);   /* 0.6.61m: live; the hook reads it at every call */
}

/* Who casts shadows: 1 = player only, 2 = characters, 3 = everything (the game reads the menu option in
   ShadowMgr::Add; option 0 in the menu still turns shadows off). */
static void ApplyShadowCasters(void) {
    int Casters = IniInt("AdvancedVideo", "ShadowCasters", 0);
    if (!Casters) return;
    if (Casters < 1 || Casters > 3) { Log("AdvancedVideo.ShadowCasters=%d is invalid (use 1, 2 or 3)", Casters); return; }
    unsigned char Code[6];
    if (A->OptionLength == 6) { Code[0] = 0xBA; memcpy(Code + 1, &Casters, 4); Code[5] = 0x90; }   /* mov edx, imm32; nop */
    else { Code[0] = 0xB8; memcpy(Code + 1, &Casters, 4); }                                         /* mov eax, imm32 */
    int Ok = BytesAre(A->OptionAt, A->OptionBytes, A->OptionLength) && WriteCode(A->OptionAt, Code, A->OptionLength);
    Log("Shadow casters %s: %s", Casters == 1 ? "player only" : Casters == 2 ? "characters" : "everything",
        Ok ? "ok" : "FAILED (unexpected bytes)");
}

/* An object that reaches the draw with no model. The crash log of 0.6.50c shows it: SufferingTTB.exe+0x96C1A reads
   [[object + 0x68]] with the pointer 0, the object being of the class at +0x1EB950 (a position, a 3 x 3 rotation and a scale,
   flags +0x10 = 0x01A00230), met when blood landed on a cabinet. The original has no test, so the object never
   gets there without a model in the unpatched game; what makes it arrive is not proven (the receivers change is the
   suspect, see ApplyShadowReceivers). Skipping the draw of such an object is what the engine would have to do anyway:
   there is nothing to draw. Each skipped object is logged (the first ones, then every hundredth). */
typedef void (__fastcall *ObjectDrawFunctionType)(void *Object, void *Unused, int Argument);
static ObjectDrawFunctionType OriginalObjectDraw;
static int ModellessObjects;
static void __fastcall HookObjectDraw(void *Object, void *Unused, int Argument) {
    const DWORD *Words = (const DWORD *)Object;
    if (Words[0x68 / 4] == 0) {
        if (++ModellessObjects <= 10 || ModellessObjects % 100 == 0) {
            char Class[MAX_PATH + 32]; AddressName(Words[0], Class, sizeof Class);
            const float *Floats = (const float *)Object;
            Log("Object without a model skipped (#%d): %08lx, class %s, [+8] %08lx, [+0xC] %08lx, [+0x10] %08lx, [+0x64] %08lx",
                ModellessObjects, (DWORD)Object, Class, Words[2], Words[3], Words[4], Words[0x64 / 4]);
            Log("    position [+0x44] %.1f %.1f %.1f, [+0xA8] %.1f %.1f %.1f; parent [+0xE8] %08lx, [+0xC4] %08lx, [+0x60] %08lx, [+0xD4] %08lx",
                Floats[0x11], Floats[0x12], Floats[0x13], Floats[0x2A], Floats[0x2B], Floats[0x2C],
                Words[0x3A], Words[0x31], Words[0x18], Words[0x35]);
        }
        return;
    }
    OriginalObjectDraw(Object, Unused, Argument);
}

static void ApplyObjectDrawGuard(void) {
    if (!A->ObjectDrawCall) return;
    OriginalObjectDraw = (ObjectDrawFunctionType)A->ObjectDraw;
    /* The hook pops its one argument (RET 4), as the function does. A caller that cleans the stack itself (ADD ESP, 4
       right after the call) would be unbalanced by it, so that is refused. */
    const unsigned char *AfterCall = (const unsigned char *)(A->ObjectDrawCall + 5);
    int Balanced = !(AfterCall[0] == 0x83 && AfterCall[1] == 0xC4 && AfterCall[2] == 0x04);
    Log("Objects without a model skipped at the draw: %s",
        !Balanced ? "REFUSED (the caller cleans the stack itself)" :
        RedirectCall(A->ObjectDrawCall, A->ObjectDraw, (DWORD)HookObjectDraw) ? "ok" : "FAILED (unexpected call site)");
}

/* A ray against the triangles of a model that has no triangle data. The crash logs of 0.6.67zb to 0.6.68a (SufferingTTB.exe+0x284A0,
   a read at address 0, the same four times): FUN_0042B2F0 walks the nodes of the object's model and calls FUN_004283C0 for a
   node that holds triangles; when the node's flag byte ([node + 0x34]) has bit 0 set, FUN_004283C0 takes the triangles from
   FUN_0045B990, which returns [model + 0xD8] (0 when the model is not loaded), and uses it with no test. In the crash logs the
   model is loaded (the byte at +0xE has 3 in its low two bits) and has the node tree of type 1 ([model + 0xD4] = 1), but
   [model + 0xD8] is 0: the loader (0x48A0D0) stores it only when the file has the block (FUN_0047FC20 returns 0 when its two
   counts are 0). The unpatched game does not get a node like that; the receivers change (iObjectsReceiveShadows) is the
   suspect for why it does (the same switch off, no crash in the log of 0.6.68a).
   0.6.68b hooked the whole ray function (FUN_0042B2F0) and was wrong twice: it passed no ECX (the function reads it) and it
   answered "no hit" to every ray against such a model, about one a frame in the first seconds of a level, most of which the
   game answers well (nodes without bit 0 do not use +0xD8). This one stands at the call of FUN_004283C0 (0x42B842: eight
   pushes, RET 0x20, the result in EAX) and answers -1 only for a node with bit 0 set whose model has no data: the caller
   (0x42B847: CMP EAX, -1; JZ) takes -1 as "this node was not hit" and goes on to the next one. ECX and EDX are passed on as
   they come. Each skipped node is logged (the first ones, then every hundredth). */
typedef DWORD (__fastcall *RayNodeFunctionType)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
static RayNodeFunctionType OriginalRayNode;
static int MeshlessNodes;
static int ReadableMemory(DWORD Address, DWORD Size) {
    MEMORY_BASIC_INFORMATION Info;
    if (Address < 0x10000 || !VirtualQuery((void *)Address, &Info, sizeof Info) || Info.State != MEM_COMMIT ||
        (Info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return (DWORD)((BYTE *)Info.BaseAddress + Info.RegionSize) >= Address + Size;
}
static DWORD __fastcall HookRayNode(DWORD Ecx, DWORD Edx, DWORD Object, DWORD Node, DWORD Argument3, DWORD Argument4,
                                    DWORD Argument5, DWORD Argument6, DWORD Argument7, DWORD Argument8) {
    if (ReadableMemory(Node, 0x36) && (((const BYTE *)Node)[0x34] & 1) && ReadableMemory(Object, 0x70)) {
        DWORD Model = ((const DWORD *)Object)[0x68 / 4];
        if (ReadableMemory(Model, 0xDC)) {
            const DWORD *Words = (const DWORD *)Model;
            if ((((const BYTE *)Model)[0xE] & 3) != 3 || Words[0xD8 / 4] == 0) {
                if (++MeshlessNodes <= 10 || MeshlessNodes % 100 == 0) {
                    char Class[MAX_PATH + 32]; AddressName(((const DWORD *)Object)[0], Class, sizeof Class);
                    Log("Node with no triangle data skipped (#%d): object %08lx, class %s, model id [+0x64] %08lx, model %08lx, state %d, [model+0xD4] %08lx, [object+0xC] %08lx",
                        MeshlessNodes, Object, Class, ((const DWORD *)Object)[0x64 / 4], Model, ((const BYTE *)Model)[0xE] & 3,
                        Words[0xD4 / 4], ((const DWORD *)Object)[3]);
                }
                return 0xFFFFFFFF;
            }
        }
    }
    return OriginalRayNode(Ecx, Edx, Object, Node, Argument3, Argument4, Argument5, Argument6, Argument7, Argument8);
}

static void ApplyRayGuard(void) {
    if (!A->RayCall) return;
    OriginalRayNode = (RayNodeFunctionType)A->RayFunction;
    Log("Nodes with no triangle data skipped in the rays: %s", RedirectCall(A->RayCall, A->RayFunction, (DWORD)HookRayNode) ? "ok" : "FAILED (unexpected call site)");
}

/* Who receives shadows. The game draws a caster's shadow again over each nearby object, but only over those whose
   [object + 8] has bit 0x2000000 (set when the level is read, from the instance or its template: lvl_ReadInstance,
   0x45A736); the others, characters among them, stay unshadowed. [AdvancedVideo] ObjectsReceiveShadows = 1 makes that jz never jump.
   Measured in 0.6.38 (Cheat Engine, the same six bytes as NOPs): 17,990 receiver draws in 3000 frames became 50,306, and
   the game ran without a crash. Only this one of the loop's tests is removed: with the other two removed as well the
   game crashed (a null mesh at 0x48FA54), so they are left alone. The bit's real meaning is not known: 0x470D99 tests
   it for something that is not a shadow. */
static void ApplyShadowReceivers(void) {
    if (!IniInt("AdvancedVideo", "ObjectsReceiveShadows", 0)) return;
    if (!A->ReceiverFlagJump) { Log("AdvancedVideo.ObjectsReceiveShadows: not available in this game yet"); return; }
    static const unsigned char Nops[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
    int Ok = BytesAre(A->ReceiverFlagJump, A->ReceiverBytes, sizeof A->ReceiverBytes) && WriteCode(A->ReceiverFlagJump, Nops, sizeof Nops);
    Log("AdvancedVideo.ObjectsReceiveShadows: every object near a caster can receive its shadow: %s", Ok ? "ok" : "FAILED (unexpected bytes)");
}

static void ApplyShadowAngle(void) {
    float Angle = IniFloat("AdvancedVideo", "ShadowsMinAngle", 45.0f);
    if (Angle == 45.0f) return;
    if (Angle < 5.0f || Angle > 85.0f) { Log("AdvancedVideo.ShadowsMinAngle=%g is invalid (use 5 to 85)", Angle); return; }
    DirectionSin = sinf(Angle * 3.14159265f / 180.0f); DirectionTan = tanf(Angle * 3.14159265f / 180.0f);
    unsigned char Fcomp[6] = {0xD8, 0x1D}; memcpy(Fcomp + 2, &A->DirectionSin45, 4);
    OriginalDirection = (DirectionFunctionType)A->DirectionFunction;
    int Ok = BytesAre(A->DirectionCompare, Fcomp, 6) && RedirectCall(A->DirectionCall, A->DirectionFunction, (DWORD)HookDirection);
    if (Ok) { DWORD Address = (DWORD)&NeverBelow; Ok = WriteCode(A->DirectionCompare + 2, &Address, 4); }
    Log("Shadow light minimum angle %.0f deg: %s", Angle, Ok ? "ok" : "FAILED (unexpected bytes)");
}

static void ApplyLod(void) {
    float Scale = IniFloat("AdvancedVideo", "LODRenderDistance", 1.0f);
    if (Scale == 1.0f) return;
    LodInverseSquared = Scale <= 0.0f ? 0.0f : 1.0f / (Scale * Scale);
    OriginalLod = (LodFunctionType)A->LodFunction; OriginalStaticLod = (StaticLodFunctionType)A->StaticLodFunction;
    const char *Note = Scale <= 0 ? " (always LOD 0)" : "";
    Log("Character LOD x%.2f%s: %s", Scale, Note, RedirectCall(A->LodCall, A->LodFunction, (DWORD)HookLod) ? "ok" : "FAILED");
    Log("Object LOD x%.2f%s: %s", Scale, Note, RedirectCall(A->StaticLodCall, A->StaticLodFunction, (DWORD)HookStaticLod) ? "ok" : "FAILED");
}

/* Draw distance multiplier. PIH: the multiplier variable's reads are redirected and the distance cull is hooked. TTB (0.6.77a): only the distance cull is hooked,
 * because it has no multiplier variable; the hook scales [object + 0x74], which the cull's first test and its tail (x 0.75) both read. */
static void ApplyCullDistance(void) {
    float Multiplier = IniFloat("AdvancedVideo", "CullingRenderDistance", 3.0f);
    if (Multiplier <= 0.0f) return;
    if (!A->CullCount && !A->CullSphereFunction) { Log("Draw.CullDistanceMultiplier: not present in this engine version"); return; }
    CullValue = Multiplier;
    if (A->CullCount) {
        int Patched = 0;
        unsigned char Fld[6] = {0xD9, 0x05}; memcpy(Fld + 2, &A->CullVariable, 4);
        for (int Index = 0; Index < A->CullCount; Index++)
            if (BytesAre(A->CullSites[Index], Fld, 6)) { DWORD Address = (DWORD)&CullValue; Patched += WriteCode(A->CullSites[Index] + 2, &Address, 4); }
        Log("Draw distance x%.2f: %d/%d sites", Multiplier, Patched, A->CullCount);
    }
    if (A->CullSphereFunction) {
        int Hooked = 0;
        OriginalCullSphere = (CullSphereFunctionType)A->CullSphereFunction;
        for (int Index = 0; Index < 2; Index++) Hooked += RedirectCall(A->CullSphereCalls[Index], A->CullSphereFunction, (DWORD)HookCullSphere);
        Log("Draw distance x%.2f of the objects with a distance limit of their own (cap %g): %d/2 calls", Multiplier, *(float *)A->CullCap * A->CullCapScale, Hooked);
    }
}

void RiotRenderingApply(void) {
    if (CurrentGame == GameUnknown) return;
    A = &Addresses[CurrentGame];
    ApplyShadowResolution();
    ApplyShadowDistance();
    ApplyShadowCasters();
    ApplyShadowReceivers();
    ApplyObjectDrawGuard();
    ApplyRayGuard();
    ApplyShadowAngle();
    ApplyLod();
    ApplyCullDistance();
    ApplyCullingWindow();
}


/* ====================================================================================================================
 * Soft shadows: a blur of the shadow texture (was RiotShadowSoft.c)
 * ==================================================================================================================== */
/*
 * RiotShadowSoft - soft shadows: a blur of the shadow texture
 *
 * [AdvancedVideo] SoftShadows = R   blur radius, in texels of a 256 shadow (the original size); a bigger shadow texture (see Resolution)
 *                          gets the same width on screen, so it is scaled by Size / 256. 0 = off (the original hard edge).
 * [AdvancedVideo] SoftShadowsSamples = N   samples per direction, odd, 3 to 15 (default 9).
 *
 * How. When the game leaves a shadow texture (flags 0x480001, the only textures made with them) the blur runs in two
 * passes, horizontal and then vertical (a Gaussian is separable): the texture is drawn onto a second render target of
 * the same size and format, once for each sample at its own offset, and that is drawn back onto the shadow texture the
 * same way. The samples are averaged with the device's blend factor (the first is written, the k-th is blended with
 * w[k] / (w[0] + ... + w[k]) of itself), which is exact for any weights and does not lose precision in 8 bits the way
 * adding weighted samples would. All four channels go through it, the alpha too, because the receivers use the alpha.
 * The sampler clamps, so a silhouette at the edge of the texture stays at the edge. The two outermost texels of the texture are
 * not written by the last pass: they stay as the game made them (see Blur). The device's whole state is put back
 * with a state block afterwards, and the render target is the shadow texture again, as the game expects.
 *
 * Licence: MIT
 */

enum { MostTaps = 15 };

/* IID_IDirect3DTexture9, written out: the build links no dxguid. */
static const GUID TextureIid = { 0x85C31227, 0x3DE5, 0x4F00, { 0x9B, 0x3A, 0xF1, 0x1A, 0xC3, 0x8C, 0x18, 0xB5 } };

static int SettingsRead, TapCount = 9, Pending, Failed, Registered;
static float TapsLive = 9.0f;   /* 0.6.61n: the number of samples as the window sets it; TapCount is made from it before each blur */
static float Radius256;
static unsigned Blurred;
static IDirect3DTexture9 *Spare;
static UINT SpareSize;
static D3DFORMAT SpareFormat;

static void ReadSoftShadowSettings(void) {
    if (SettingsRead) return;
    SettingsRead = 1;
    Radius256 = IniFloat("AdvancedVideo", "SoftShadows", 0.0f);
    TapCount = IniInt("AdvancedVideo", "SoftShadowsSamples", 9);
    if (!(Radius256 > 0.0f)) Radius256 = 0.0f;
    if (Radius256 > 16.0f) Radius256 = 16.0f;
    if (TapCount < 3) TapCount = 3;
    if (TapCount > MostTaps) TapCount = MostTaps;
    TapCount |= 1;
    TapsLive = (float)TapCount;
    if (Radius256 > 0.0f) RiotLiveRegister("Shadows", "Soft shadow samples (odd, 3 to 15)", "AdvancedVideo", "iSoftShadowsSamples", &TapsLive, 3.0f, (float)MostTaps, TapsLive);
    if (Radius256 > 0.0f) RiotLiveRegister("Shadows", "Soft shadow blur (texels of a 256 shadow)", "AdvancedVideo", "fSoftShadows", &Radius256, 0.0f, 16.0f, Radius256);   /* 0.6.61m: live; only when it was on at start, because that is what puts the blur in */
}

int RiotShadowSoftWanted(void) { ReadSoftShadowSettings(); return Radius256 > 0.0f; }

static void ReleaseSpare(void) {
    if (Spare) { IDirect3DTexture9_Release(Spare); Spare = NULL; }
    SpareSize = 0;
}

static void BeforeReset(void *Device) { (void)Device; ReleaseSpare(); }

typedef struct { float X, Y, Z, Rhw, U, V; } Vertex;

/* Draws Source over the whole of the current render target (Size x Size), once for each sample. Step is the offset
 * between two samples, in texels, along X (Horizontal) or Y. */
static HRESULT Pass(IDirect3DDevice9 *Device, IDirect3DTexture9 *Source, UINT Size, int Horizontal, float Step, const float *Weights) {
    const float Edge = (float)Size - 0.5f;
    float Sum = 0.0f;
    HRESULT Hr = IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Source);
    for (int Tap = 0; SUCCEEDED(Hr) && Tap < TapCount; Tap++) {
        const float Offset = ((float)Tap - (float)(TapCount / 2)) * Step / (float)Size;
        const float DU = Horizontal ? Offset : 0.0f, DV = Horizontal ? 0.0f : Offset;
        const Vertex Quad[4] = {
            { -0.5f, -0.5f, 0.0f, 1.0f, DU, DV },        { Edge, -0.5f, 0.0f, 1.0f, 1.0f + DU, DV },
            { -0.5f, Edge, 0.0f, 1.0f, DU, 1.0f + DV },  { Edge, Edge, 0.0f, 1.0f, 1.0f + DU, 1.0f + DV },
        };
        Sum += Weights[Tap];
        if (Tap == 0) {
            IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, FALSE);
        } else {
            DWORD Factor = (DWORD)(Weights[Tap] / Sum * 255.0f + 0.5f);
            if (Factor > 255) Factor = 255;
            IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, TRUE);
            IDirect3DDevice9_SetRenderState(Device, D3DRS_BLENDFACTOR, Factor * 0x01010101u);
        }
        Hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Quad, sizeof(Vertex));
    }
    IDirect3DDevice9_SetTexture(Device, 0, NULL);
    return Hr;
}

static void Blur(IDirect3DDevice9 *Device) {
    IDirect3DSurface9 *Target = NULL;
    IDirect3DTexture9 *Shadow = NULL;
    IDirect3DSurface9 *SpareSurface = NULL;
    IDirect3DStateBlock9 *Saved = NULL;
    D3DSURFACE_DESC Desc;
    HRESULT Hr;
    int Changed = 0;

    if (FAILED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Target)) || !Target) return;
    IDirect3DSurface9_GetDesc(Target, &Desc);
    if (Desc.MultiSampleType != D3DMULTISAMPLE_NONE || Desc.Width != Desc.Height || Desc.Width < 32 || Desc.Width > 4096 ||
        FAILED(IDirect3DSurface9_GetContainer(Target, &TextureIid, (void **)&Shadow)) || !Shadow) {
        if (!Failed) Log("[softshadow] the shadow target is %ux%u, format %lu, multisample %lu, %s a texture: not blurred",
                         (unsigned)Desc.Width, (unsigned)Desc.Height, (unsigned long)Desc.Format, (unsigned long)Desc.MultiSampleType,
                         Shadow ? "in" : "not in");
        Failed = 1;
        goto Done;
    }
    if (!Spare || SpareSize != Desc.Width || SpareFormat != Desc.Format) {
        ReleaseSpare();
        Hr = IDirect3DDevice9_CreateTexture(Device, Desc.Width, Desc.Height, 1, D3DUSAGE_RENDERTARGET, Desc.Format, D3DPOOL_DEFAULT, &Spare, NULL);
        if (FAILED(Hr)) {
            Spare = NULL;
            if (!Failed) Log("[softshadow] CreateTexture %ux%u failed (0x%08lx): not blurred", (unsigned)Desc.Width, (unsigned)Desc.Height, (unsigned long)Hr);
            Failed = 1;
            goto Done;
        }
        SpareSize = Desc.Width; SpareFormat = Desc.Format;
    }
    if (FAILED(IDirect3DTexture9_GetSurfaceLevel(Spare, 0, &SpareSurface))) goto Done;
    if (FAILED(IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Saved))) goto Done;   /* the game's states, to put back */

    /* Radius256 is in texels of a 256 texture; Step is the distance between two samples in texels of this one. */
    { int Taps = (int)(TapsLive + 0.5f); if (Taps < 3) Taps = 3; if (Taps > MostTaps) Taps = MostTaps; TapCount = Taps | 1; }   /* 0.6.61n: live */
    const float Radius = Radius256 * (float)Desc.Width / 256.0f;
    const float Step = Radius / (float)(TapCount / 2);
    const float Sigma = Radius / 2.0f;
    float Weights[MostTaps];
    for (int Tap = 0; Tap < TapCount; Tap++) {
        const float Distance = ((float)Tap - (float)(TapCount / 2)) * Step;
        Weights[Tap] = expf(-0.5f * Distance * Distance / (Sigma * Sigma));
    }

    IDirect3DDevice9_SetPixelShader(Device, NULL);
    IDirect3DDevice9_SetVertexShader(Device, NULL);
    IDirect3DDevice9_SetFVF(Device, D3DFVF_XYZRHW | D3DFVF_TEX1);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_STENCILENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_FOGENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_BLENDFACTOR);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_INVBLENDFACTOR);
    IDirect3DDevice9_SetTextureStageState(Device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    IDirect3DDevice9_SetTextureStageState(Device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice9_SetTextureStageState(Device, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    IDirect3DDevice9_SetTextureStageState(Device, 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    IDirect3DDevice9_SetTextureStageState(Device, 0, D3DTSS_TEXCOORDINDEX, 0);
    IDirect3DDevice9_SetTextureStageState(Device, 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    IDirect3DDevice9_SetTextureStageState(Device, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    IDirect3DDevice9_SetTextureStageState(Device, 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MIPMAPLODBIAS, 0);
    Changed = 1;

    Hr = IDirect3DDevice9_SetRenderTarget(Device, 0, SpareSurface);
    if (SUCCEEDED(Hr)) Hr = Pass(Device, Shadow, Desc.Width, 1, Step, Weights);
    if (SUCCEEDED(Hr)) Hr = IDirect3DDevice9_SetRenderTarget(Device, 0, Target);
    /* The last pass leaves the outermost texels of the texture as the game made them (0.6.52d). The game's silhouette can come
       within a texel of the edge (a long thin part, such as the Shiv's blade, reaches it in some poses), but its edge texels are
       always the background; the blur spreads the silhouette over them, and a lookup beyond the edge (a receiver whose
       projection falls outside the texture, with its addresses clamped) then repeats those texels in a long straight streak. */
    if (SUCCEEDED(Hr)) {
        const LONG Border = 2;
        const RECT Inside = { Border, Border, (LONG)Desc.Width - Border, (LONG)Desc.Height - Border };
        IDirect3DDevice9_SetScissorRect(Device, &Inside);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_SCISSORTESTENABLE, TRUE);
        Hr = Pass(Device, Spare, Desc.Width, 0, Step, Weights);
    }
    IDirect3DDevice9_SetRenderTarget(Device, 0, Target);   /* whatever happened, the shadow texture is the target again */
    if (FAILED(Hr) && !Failed) { Log("[softshadow] a pass failed (0x%08lx)", (unsigned long)Hr); Failed = 1; }
    if (SUCCEEDED(Hr) && ++Blurred == 1)
        Log("[softshadow] first shadow texture blurred: %ux%u, radius %.2f texels, %d samples in two passes", (unsigned)Desc.Width,
            (unsigned)Desc.Height, (double)Radius, TapCount);

Done:
    if (Changed && Saved) IDirect3DStateBlock9_Apply(Saved);
    if (Saved) IDirect3DStateBlock9_Release(Saved);
    if (SpareSurface) IDirect3DSurface9_Release(SpareSurface);
    if (Shadow) IDirect3DTexture9_Release(Shadow);
    if (Target) IDirect3DSurface9_Release(Target);
}

void RiotShadowSoftBegin(void *Texture) {
    Pending = 0;
    if (Radius256 <= 0.0f || !Texture) return;
    const DWORD Flags = *(const DWORD *)((const char *)Texture + 0x1C);
    if ((Flags & 0x480000) == 0x480000) Pending = 1;
}

void RiotShadowSoftEnd(void *Device) {
    if (!Pending) return;
    Pending = 0;
    if (Device && !Failed) Blur((IDirect3DDevice9 *)Device);
}

void RiotShadowSoftApply(void) {
    ReadSoftShadowSettings();
    if (Radius256 <= 0.0f) return;
    Log("[softshadow] [AdvancedVideo] SoftShadows=%.2f (texels of a 256 shadow), SoftShadowsSamples=%d", (double)Radius256, TapCount);
    if (!Registered) {
        static const RiotDeviceHooks Hooks = { NULL, BeforeReset, NULL, NULL, NULL };
        Registered = RiotDeviceWatch(&Hooks);
        if (!Registered) Log("[softshadow] the device could not be watched: the spare texture is not released on Reset");
    }
}


/* ====================================================================================================================
 * The game's shadows, measured (was RiotShadowTrace.c)
 * ==================================================================================================================== */
/*
 * RiotShadowTrace - the game's shadows, measured
 *
 * What is known (the user's Ghidra reading of Suffering.exe, the shader's own text, and the notes of
 * the-suffering-engine, docs/re/renderer.md section 4, which agree with it; see Docs/Graphics.md):
 *
 *   - A shadow is a texture. Every caster gets a square render target (ShadowMgr::Add, 0x4CEF55 into 0x4CB600, which
 *     makes it with tex_CreateRenderTarget(size, size, 32 bits, flags 0x480001); RiotRendering's [AdvancedVideo] DynamicShadowsResolution
 *     changes the size). The receivers are drawn again with xvsShadowBackfaceCull.vsh, whose text computes only the
 *     colour: a fixed colour (c80) whose alpha is clamp((N.L + 0.3) / 0.7) times three plane tests (c57 to c59).
 *   - There are no shadow volumes and no blob shadows. The stencil states the game sets are the bloom's mask.
 *
 * What is not known, and what this module is for. Both are off by default and neither changes the picture; they exist
 * to decide whether a blur of the shadow texture, or a better sampling of it, is worth writing, and how.
 *
 *   [Debug] ShadowDump = N      writes the first N shadow textures, as the game leaves them, to RiotFix.Shadow.NN.tga next to
 *                               the log (32-bit, top-left origin; the game's X8R8G8B8 has no alpha, so it is written as 255),
 *                               and a line to the log for each: the background colour (the first pixel), how many pixels
 *                               differ from it, their bounding box, and the colours that occur. That says what the
 *                               silhouette looks like (hard or already soft), whether it touches the texture's edge
 *                               (a blur would pull in the edge's colour) and which colour is the shadow.
 *   [Debug] ShadowDumpSkip = K  leaves the first K shadow passes out (the first ones come while a level loads).
 *   [Debug] ShadowDraws = 1     (4 = also, for the first three frames with a shadow pass after frame 600, every draw of the frame in order, grouped in runs
 *                               of the same vertex shader, vertex format, blend state and constants c0 to c3, with the shadow passes marked, and the vertex
 *                               declaration of each kind of draw; 0.6.73c. 3 = also, once the game is running, the first 80 draws made while a shadow texture is drawn, the casters': their vertex
 *                               shader (tokens written the first time), vertex format, the constants c0 to c15 and the texture drawn into, and, for the
 *                               receivers, the vertex shader's tokens and the constants c55 to c59 with the texture bound at stage 0, to tell how a shadow
 *                               is put on a surface; 0.6.73b. 2 = also the draws themselves, of the first 3 frames with 5 or more of them) watches the vertex shader the receivers are drawn with (found by the constants it reads: c55 to
 *                               c59, which no other shader of the game touches) and, for the draws made with it, writes to the
 *                               log each distinct set of states: the render target, the render states that matter for a
 *                               blend, and for the first three stages the texture bound, the stage states and the sampler
 *                               states. A summary of how many receiver draws a frame holds comes after 120, 600 and 3000.
 *
 * Measure with [AdvancedVideo] MSAA = 0, so that nothing stands in for the targets that are read.
 *
 * Licence: MIT
 */

enum {
    SlotDrawPrimitive = (int)(offsetof(IDirect3DDevice9Vtbl, DrawPrimitive) / sizeof(void *)),
    SlotDrawIndexedPrimitive = (int)(offsetof(IDirect3DDevice9Vtbl, DrawIndexedPrimitive) / sizeof(void *)),
    SlotCreateVertexShader = (int)(offsetof(IDirect3DDevice9Vtbl, CreateVertexShader) / sizeof(void *)),
    SlotSetVertexShader = (int)(offsetof(IDirect3DDevice9Vtbl, SetVertexShader) / sizeof(void *)),
};
/* The slots are written down here as numbers too, and this fails to compile if the header says otherwise. */
typedef char SlotNumbersAreRight[(SlotDrawPrimitive == 81 && SlotDrawIndexedPrimitive == 82 && SlotCreateVertexShader == 91 &&
                                  SlotSetVertexShader == 92) ? 1 : -1];

enum {
    MostReceivers = 16, MostTokens = 4096, MostDrawLines = 12, MostSnapshots = 4000, SnapshotEvery = 7,
    MostColours = 8, MostStages = 3, MostWidth = 4096
};

static int TraceSettingsRead, DumpCount, DumpSkip, DrawsWanted, DumpKey;
static float ShadowOpacity = 0.5f;   /* 0.6.73: [AdvancedVideo] fShadowOpacity (0.5 unless the ini says otherwise); 1 = the game's own, nothing is hooked */

static void ReadShadowTraceSettings(void) {
    if (TraceSettingsRead) return;
    TraceSettingsRead = 1;
    DumpCount = IniInt("Debug", "ShadowDump", 0);
    DumpSkip = IniInt("Debug", "ShadowDumpSkip", 0);
    DrawsWanted = IniInt("Debug", "ShadowDraws", 0);
    DumpKey = IniInt("Debug", "ShadowDumpKey", 0);
    ShadowOpacity = IniFloat("AdvancedVideo", "ShadowOpacity", 0.5f);
    if (!(ShadowOpacity >= 0.0f)) ShadowOpacity = 0.0f;
    if (ShadowOpacity > 1.0f) ShadowOpacity = 1.0f;
    if (DumpKey < 0 || DumpKey > 254) DumpKey = 0;
    if (DumpCount < 0) DumpCount = 0;
    if (DumpCount > 64) DumpCount = 64;
    if (DumpSkip < 0) DumpSkip = 0;
}

int RiotShadowTraceDumpWanted(void) { ReadShadowTraceSettings(); return DumpCount > 0 || DumpKey > 0 || DrawsWanted >= 3; }   /* 0.6.73b: 3 needs the begin/end hooks to know a shadow pass is on */

/* ================================================================ The shadow textures, written out */
static int TracePending;
static unsigned Passes, Written;

typedef struct { DWORD Value; unsigned long Count; } ColourCount;

/* A file next to the log. */
static void FolderFile(char *Out, size_t Room, const char *Name) {
    snprintf(Out, Room, "%s", LogPath);
    char *Slash = strrchr(Out, '\\'), *Other = strrchr(Out, '/');
    if (Other > Slash) Slash = Other;
    if (Slash) Slash[1] = 0; else Out[0] = 0;
    const size_t Used = strlen(Out);
    snprintf(Out + Used, Room - Used, "%s", Name);
}

static int WriteTga(const char *Path, const D3DLOCKED_RECT *Locked, UINT Width, UINT Height) {
    BYTE *Line = (BYTE *)malloc((size_t)Width * 4);
    FILE *File = fopen(Path, "wb");
    if (!Line || !File) { free(Line); if (File) fclose(File); return 0; }
    BYTE Header[18] = { 0 };
    Header[2] = 2;                                  /* uncompressed true colour */
    Header[12] = (BYTE)(Width & 0xFF); Header[13] = (BYTE)(Width >> 8);
    Header[14] = (BYTE)(Height & 0xFF); Header[15] = (BYTE)(Height >> 8);
    Header[16] = 32;
    Header[17] = 0x28;                              /* 8 alpha bits, origin at the top left */
    int Good = fwrite(Header, 1, sizeof Header, File) == sizeof Header;
    for (UINT Y = 0; Good && Y < Height; Y++) {
        memcpy(Line, (const BYTE *)Locked->pBits + (size_t)Y * Locked->Pitch, (size_t)Width * 4);
        for (UINT X = 0; X < Width; X++) Line[X * 4 + 3] = 0xFF;     /* the game's X8R8G8B8 has nothing in this byte */
        Good = fwrite(Line, 1, (size_t)Width * 4, File) == (size_t)Width * 4;
    }
    free(Line);
    return fclose(File) == 0 && Good;
}

static void Dump(IDirect3DDevice9 *Device, const char *Name, unsigned Pass) {
    IDirect3DSurface9 *Target = NULL, *Copy = NULL;
    D3DSURFACE_DESC Desc;
    D3DLOCKED_RECT Locked;
    int IsLocked = 0;
    HRESULT Hr = IDirect3DDevice9_GetRenderTarget(Device, 0, &Target);
    if (FAILED(Hr) || !Target) { Log("[shadow] dump %s: GetRenderTarget failed (0x%08lx)", Name, (unsigned long)Hr); return; }
    IDirect3DSurface9_GetDesc(Target, &Desc);
    if (Desc.MultiSampleType != D3DMULTISAMPLE_NONE ||
        (Desc.Format != D3DFMT_X8R8G8B8 && Desc.Format != D3DFMT_A8R8G8B8) || Desc.Width > MostWidth) {
        Log("[shadow] dump %s: the target is %ux%u, format %lu, multisample %lu: not written (a 32-bit target without multisampling is expected)",
            Name, (unsigned)Desc.Width, (unsigned)Desc.Height, (unsigned long)Desc.Format, (unsigned long)Desc.MultiSampleType);
        goto Done;
    }
    Hr = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, Desc.Width, Desc.Height, Desc.Format, D3DPOOL_SYSTEMMEM, &Copy, NULL);
    if (FAILED(Hr)) { Log("[shadow] dump %s: CreateOffscreenPlainSurface failed (0x%08lx)", Name, (unsigned long)Hr); goto Done; }
    Hr = IDirect3DDevice9_GetRenderTargetData(Device, Target, Copy);
    if (FAILED(Hr)) { Log("[shadow] dump %s: GetRenderTargetData failed (0x%08lx)", Name, (unsigned long)Hr); goto Done; }
    Hr = IDirect3DSurface9_LockRect(Copy, &Locked, NULL, D3DLOCK_READONLY);
    if (FAILED(Hr)) { Log("[shadow] dump %s: LockRect failed (0x%08lx)", Name, (unsigned long)Hr); goto Done; }
    IsLocked = 1;

    const DWORD Background = *(const DWORD *)Locked.pBits & 0x00FFFFFF;
    unsigned long Differ = 0, OtherColours = 0;
    UINT MinX = Desc.Width, MaxX = 0, MinY = Desc.Height, MaxY = 0;
    ColourCount Colours[MostColours];
    int ColourTotal = 0;
    for (UINT Y = 0; Y < Desc.Height; Y++) {
        const DWORD *Row = (const DWORD *)((const BYTE *)Locked.pBits + (size_t)Y * Locked.Pitch);
        for (UINT X = 0; X < Desc.Width; X++) {
            const DWORD Value = Row[X] & 0x00FFFFFF;
            if (Value != Background) {
                Differ++;
                if (X < MinX) MinX = X;
                if (X > MaxX) MaxX = X;
                if (Y < MinY) MinY = Y;
                if (Y > MaxY) MaxY = Y;
            }
            int Index = 0;
            while (Index < ColourTotal && Colours[Index].Value != Value) Index++;
            if (Index < ColourTotal) Colours[Index].Count++;
            else if (ColourTotal < MostColours) { Colours[ColourTotal].Value = Value; Colours[ColourTotal].Count = 1; ColourTotal++; }
            else OtherColours++;
        }
    }
    for (int A = 0; A < ColourTotal; A++)                     /* the commonest first */
        for (int B = A + 1; B < ColourTotal; B++)
            if (Colours[B].Count > Colours[A].Count) { ColourCount Swap = Colours[A]; Colours[A] = Colours[B]; Colours[B] = Swap; }
    char Text[256];
    size_t Used = 0;
    Text[0] = 0;
    for (int Index = 0; Index < ColourTotal && Used + 32 < sizeof Text; Index++)
        Used += (size_t)snprintf(Text + Used, sizeof Text - Used, "%s0x%06lX x%lu", Index ? ", " : "", (unsigned long)Colours[Index].Value, Colours[Index].Count);
    const unsigned long Total = (unsigned long)Desc.Width * Desc.Height;
    Log("[shadow] dump %s (shadow pass %u): %ux%u, format %lu; background 0x%06lX; %lu of %lu pixels differ (%.2f%%)",
        Name, Pass, (unsigned)Desc.Width, (unsigned)Desc.Height, (unsigned long)Desc.Format, (unsigned long)Background, Differ,
        Total, Total ? 100.0 * Differ / Total : 0.0);
    if (Differ) {
        Log("[shadow]   they lie in x %u..%u, y %u..%u%s", (unsigned)MinX, (unsigned)MaxX, (unsigned)MinY, (unsigned)MaxY,
            (MinX == 0 || MinY == 0 || MaxX + 1 == Desc.Width || MaxY + 1 == Desc.Height) ? " (they touch the edge of the texture)" : "");
    }
    Log("[shadow]   colours: %s%s", Text, OtherColours ? " and others" : "");
    char Path[MAX_PATH + 64];
    FolderFile(Path, sizeof Path, Name);
    Log("[shadow]   %s: %s", Path, WriteTga(Path, &Locked, Desc.Width, Desc.Height) ? "written" : "NOT written");
Done:
    if (IsLocked) IDirect3DSurface9_UnlockRect(Copy);
    if (Copy) IDirect3DSurface9_Release(Copy);
    if (Target) IDirect3DSurface9_Release(Target);
}

/* [Debug] ShadowDumpKey = V: a virtual-key code (123 = F12). Each press writes the next MostKeyDumps shadow passes twice: as the
   game left them (RiotFix.Shadow.Kpp.nn.game.tga) and after the soft-shadow blur (...blur.tga), so that a defect seen on the
   screen can be told apart: already in the game's texture, or made by the blur. pp counts the presses, nn the passes. */
enum { MostKeyDumps = 8 };
static int KeyWasDown, KeyThisPass;
static unsigned KeyBurst, KeyPress, KeyIndex;

void RiotShadowTraceBegin(void *Texture) {
    ReadShadowTraceSettings();
    TracePending = 0;
    KeyThisPass = 0;
    if ((!DumpCount && !DumpKey) || !Texture) return;
    const DWORD Flags = *(const DWORD *)((const char *)Texture + 0x1C);   /* shadows are the only textures made with 0x480001 */
    if ((Flags & 0x480000) != 0x480000) return;
    if (DumpKey) {
        const int Down = (GetAsyncKeyState(DumpKey) & 0x8000) != 0;
        if (Down && !KeyWasDown) { KeyBurst = MostKeyDumps; KeyPress++; KeyIndex = 0; }
        KeyWasDown = Down;
        if (KeyBurst) { KeyBurst--; KeyIndex++; KeyThisPass = 1; }
    }
    if (DumpCount) { TracePending = 1; Passes++; }
}

/* Before the soft-shadow blur: the texture as the game made it. */
void RiotShadowTraceBeforeBlur(void *Device) {
    if (!KeyThisPass || !Device) return;
    char Name[48];
    snprintf(Name, sizeof Name, "RiotFix.Shadow.K%02u.%02u.game.tga", KeyPress, KeyIndex);
    Dump((IDirect3DDevice9 *)Device, Name, Passes);
}

void RiotShadowTraceEnd(void *Device) {
    if (KeyThisPass && Device) {
        KeyThisPass = 0;
        char Name[48];
        snprintf(Name, sizeof Name, "RiotFix.Shadow.K%02u.%02u.blur.tga", KeyPress, KeyIndex);
        Dump((IDirect3DDevice9 *)Device, Name, Passes);
    }
    if (!TracePending) return;
    TracePending = 0;
    if (!Device || Passes <= (unsigned)DumpSkip || Written >= (unsigned)DumpCount) return;
    char Name[48];
    snprintf(Name, sizeof Name, "RiotFix.Shadow.%02u.tga", ++Written);
    Dump((IDirect3DDevice9 *)Device, Name, Passes);
}

/* ================================================================ The draws made with the receivers' vertex shader */
typedef HRESULT (STDMETHODCALLTYPE *CreateVertexShaderFunctionType)(void *, const DWORD *, void **);
typedef HRESULT (STDMETHODCALLTYPE *SetVertexShaderFunctionType)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *DrawPrimitiveFunctionType)(void *, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *DrawIndexedPrimitiveFunctionType)(void *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
static CreateVertexShaderFunctionType OriginalCreateVertexShader;
static SetVertexShaderFunctionType OriginalSetVertexShader;
static DrawPrimitiveFunctionType OriginalDrawPrimitive;
static DrawIndexedPrimitiveFunctionType OriginalDrawIndexedPrimitive;

static void *Receivers[MostReceivers];
static unsigned ReceiverLength[MostReceivers];
static unsigned long ReceiverDraws[MostReceivers];
static int ReceiverCount;
static void *CurrentShader;
static unsigned long DrawsThisFrame, MostInFrame, DrawsTotal, Frames;
static int Snapshots, SeenCount, TraceFailed;
static DWORD SeenHashes[MostDrawLines];
enum { MostConstantValues = 16 };
static DWORD ConstantValueHashes[MostConstantValues];
static int ConstantValuesSeen;

/* A source operand of vs_1_x that is the constant register Number, with any swizzle or modifier and no relative
 * addressing: bit 31 set, register type 2 in bits 28..30, the high type bits (11, 12) and the relative bit (13) clear. */
static int ReadsConstant(DWORD Token, unsigned Number) { return (Token & 0xF0003FFFu) == (0xA0000000u | Number); }

static DWORD HashOf(const void *Data, size_t Size);
/* 0.6.73c: every vertex shader the game makes (token count and a hash of the tokens), so that a draw can be told by its shader. */
enum { MostShaderInfos = 512 };
typedef struct { void *Shader; unsigned Tokens; DWORD Hash; } ShaderInfo;
static ShaderInfo ShaderInfos[MostShaderInfos];
static int ShaderInfoCount;

/* 0.6.73b: a vertex shader's tokens, eight to a line, so that it can be read (disassembled) from the log. */
static void LogShaderTokens(const char *What, const DWORD *Tokens, unsigned Count) {
    char Line[160];
    for (unsigned From = 0; From < Count; From += 8) {
        size_t Used = 0;
        Line[0] = 0;
        for (unsigned Index = From; Index < From + 8 && Index < Count; Index++)
            Used += (size_t)snprintf(Line + Used, sizeof Line - Used, "%s%08lX", Index > From ? " " : "", (unsigned long)Tokens[Index]);
        Log("[shadow]   %s tokens %u: %s", What, From, Line);
    }
}

/* The receivers' shader is the one that reads c55 (the light), c56 (offset and scale) and c57 to c59 (the planes). */
static int LooksLikeReceiver(const DWORD *Function, unsigned *Length) {
    unsigned Found = 0, Index;
    for (Index = 1; Index < MostTokens; Index++) {
        const DWORD Token = Function[Index];
        if (Token == 0x0000FFFFu) break;
        for (unsigned Bit = 0; Bit < 5; Bit++) if (ReadsConstant(Token, 55 + Bit)) Found |= 1u << Bit;
    }
    *Length = Index;
    return Index < MostTokens && Found == 0x1F;
}

static int ReceiverIndex(void *Shader) {
    for (int Index = 0; Index < ReceiverCount; Index++) if (Receivers[Index] == Shader) return Index;
    return -1;
}

static HRESULT STDMETHODCALLTYPE WatchedCreateVertexShader(void *Self, const DWORD *Function, void **Made) {
    const HRESULT Result = OriginalCreateVertexShader(Self, Function, Made);
    unsigned Length;
    if (SUCCEEDED(Result) && Made && *Made && Function && DrawsWanted >= 4 && ShaderInfoCount < MostShaderInfos) {
        unsigned End = 1;
        while (End < MostTokens && Function[End] != 0x0000FFFFu) End++;
        ShaderInfos[ShaderInfoCount].Shader = *Made;
        ShaderInfos[ShaderInfoCount].Tokens = End;
        ShaderInfos[ShaderInfoCount++].Hash = HashOf(Function, (size_t)(End + 1) * sizeof(DWORD));
    }
    if (SUCCEEDED(Result) && Made && *Made && Function && ReceiverCount < MostReceivers && LooksLikeReceiver(Function, &Length)) {
        ReceiverLength[ReceiverCount] = Length;
        Receivers[ReceiverCount++] = *Made;
        Log("[shadow] vertex shader %p reads c55 to c59 (%u tokens): taken as a shadow receiver's (%d so far)", *Made, Length, ReceiverCount);
        if (DrawsWanted >= 3) LogShaderTokens("receiver shader", Function, Length + 1);   /* Length is the index of the end token */
    }
    return Result;
}

/* Who sets a receiver shader: the code that decides a draw is a receiver's. */
enum { MostSetters = 12 };
static DWORD SetterAddress[MostSetters];
static unsigned long SetterCalls[MostSetters];
static int SetterCount;

static HRESULT STDMETHODCALLTYPE WatchedSetVertexShader(void *Self, void *Shader) {
    CurrentShader = Shader;
    if (Shader && ReceiverIndex(Shader) >= 0) {
        const DWORD Caller = (DWORD)(size_t)__builtin_return_address(0);
        int Slot = 0;
        while (Slot < SetterCount && SetterAddress[Slot] != Caller) Slot++;
        if (Slot == SetterCount && SetterCount < MostSetters) { SetterAddress[SetterCount] = Caller; SetterCalls[SetterCount++] = 0; }
        if (Slot < SetterCount) SetterCalls[Slot]++;
    }
    return OriginalSetVertexShader(Self, Shader);
}

/* ---------------------------------------------------------------- What a draw is made with */
static const struct { D3DRENDERSTATETYPE State; const char *Name; } RenderStates[] = {
    { D3DRS_ZENABLE, "zenable" }, { D3DRS_ZWRITEENABLE, "zwrite" }, { D3DRS_ZFUNC, "zfunc" }, { D3DRS_CULLMODE, "cull" },
    { D3DRS_ALPHATESTENABLE, "alphatest" }, { D3DRS_ALPHAREF, "alpharef" }, { D3DRS_ALPHAFUNC, "alphafunc" },
    { D3DRS_ALPHABLENDENABLE, "blend" }, { D3DRS_SRCBLEND, "src" }, { D3DRS_DESTBLEND, "dest" }, { D3DRS_BLENDOP, "blendop" },
    { D3DRS_STENCILENABLE, "stencil" }, { D3DRS_STENCILFUNC, "stencilfunc" }, { D3DRS_STENCILREF, "stencilref" },
    { D3DRS_TEXTUREFACTOR, "tfactor" }, { D3DRS_COLORWRITEENABLE, "colorwrite" }, { D3DRS_DEPTHBIAS, "depthbias" },
    { D3DRS_SLOPESCALEDEPTHBIAS, "slopebias" }, { D3DRS_FOGENABLE, "fog" }, { D3DRS_LIGHTING, "lighting" },
};
static const struct { D3DTEXTURESTAGESTATETYPE State; const char *Name; } StageStates[] = {
    { D3DTSS_COLOROP, "colorop" }, { D3DTSS_COLORARG1, "colorarg1" }, { D3DTSS_COLORARG2, "colorarg2" },
    { D3DTSS_ALPHAOP, "alphaop" }, { D3DTSS_ALPHAARG1, "alphaarg1" }, { D3DTSS_ALPHAARG2, "alphaarg2" },
    { D3DTSS_TEXCOORDINDEX, "texcoord" }, { D3DTSS_TEXTURETRANSFORMFLAGS, "transform" },
};
static const struct { D3DSAMPLERSTATETYPE State; const char *Name; } SamplerStates[] = {
    { D3DSAMP_ADDRESSU, "addressu" }, { D3DSAMP_ADDRESSV, "addressv" }, { D3DSAMP_MAGFILTER, "mag" }, { D3DSAMP_MINFILTER, "min" },
    { D3DSAMP_MIPFILTER, "mip" }, { D3DSAMP_MIPMAPLODBIAS, "lodbias" }, { D3DSAMP_BORDERCOLOR, "border" },
    { D3DSAMP_MAXANISOTROPY, "anisotropy" },
};
enum {
    RenderCount = (int)(sizeof RenderStates / sizeof RenderStates[0]),
    StageCount = (int)(sizeof StageStates / sizeof StageStates[0]),
    SamplerCount = (int)(sizeof SamplerStates / sizeof SamplerStates[0]),
};

typedef struct {
    DWORD Render[RenderCount], Stage[MostStages][StageCount], Sampler[MostStages][SamplerCount];
    DWORD TextureWidth[MostStages], TextureHeight[MostStages], TextureLevels[MostStages], TextureFormat[MostStages];
    DWORD TextureUsage[MostStages], HasTexture[MostStages];
    DWORD TargetWidth, TargetHeight, TargetFormat, PixelShader;
} Snapshot;

static DWORD HashOf(const void *Data, size_t Size) {
    const BYTE *Bytes = (const BYTE *)Data;
    DWORD Hash = 2166136261u;
    for (size_t Index = 0; Index < Size; Index++) Hash = (Hash ^ Bytes[Index]) * 16777619u;
    return Hash;
}

static float AsFloat(DWORD Bits) { float Value; memcpy(&Value, &Bits, sizeof Value); return Value; }

/* Returns 0 when the device will not tell its states (a pure device does not). */
static int Take(IDirect3DDevice9 *Device, Snapshot *Out) {
    memset(Out, 0, sizeof *Out);
    for (int Index = 0; Index < RenderCount; Index++) {
        const HRESULT Hr = IDirect3DDevice9_GetRenderState(Device, RenderStates[Index].State, &Out->Render[Index]);
        if (FAILED(Hr)) { Log("[shadow] GetRenderState failed (0x%08lx): the device may be a pure device, so its states cannot be read", (unsigned long)Hr); return 0; }
    }
    for (int Stage = 0; Stage < MostStages; Stage++) {
        for (int Index = 0; Index < StageCount; Index++)
            IDirect3DDevice9_GetTextureStageState(Device, (DWORD)Stage, StageStates[Index].State, &Out->Stage[Stage][Index]);
        for (int Index = 0; Index < SamplerCount; Index++)
            IDirect3DDevice9_GetSamplerState(Device, (DWORD)Stage, SamplerStates[Index].State, &Out->Sampler[Stage][Index]);
        IDirect3DBaseTexture9 *Texture = NULL;
        if (SUCCEEDED(IDirect3DDevice9_GetTexture(Device, (DWORD)Stage, &Texture)) && Texture) {
            Out->HasTexture[Stage] = 1;
            Out->TextureLevels[Stage] = IDirect3DBaseTexture9_GetLevelCount(Texture);
            if (IDirect3DBaseTexture9_GetType(Texture) == D3DRTYPE_TEXTURE) {
                D3DSURFACE_DESC Desc;
                if (SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)Texture, 0, &Desc))) {
                    Out->TextureWidth[Stage] = Desc.Width; Out->TextureHeight[Stage] = Desc.Height;
                    Out->TextureFormat[Stage] = (DWORD)Desc.Format; Out->TextureUsage[Stage] = Desc.Usage;
                }
            }
            IDirect3DBaseTexture9_Release(Texture);
        }
    }
    IDirect3DSurface9 *Target = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Target)) && Target) {
        D3DSURFACE_DESC Desc;
        if (SUCCEEDED(IDirect3DSurface9_GetDesc(Target, &Desc))) { Out->TargetWidth = Desc.Width; Out->TargetHeight = Desc.Height; Out->TargetFormat = (DWORD)Desc.Format; }
        IDirect3DSurface9_Release(Target);
    }
    IDirect3DPixelShader9 *Pixel = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetPixelShader(Device, &Pixel)) && Pixel) { Out->PixelShader = (DWORD)(size_t)Pixel; IDirect3DPixelShader9_Release(Pixel); }
    return 1;
}

static void LogSnapshot(const Snapshot *S, unsigned long Draw) {
    char Text[512];
    size_t Used = 0;
    Text[0] = 0;
    for (int Index = 0; Index < RenderCount && Used + 40 < sizeof Text; Index++)
        Used += (size_t)snprintf(Text + Used, sizeof Text - Used, "%s%s %lu", Index ? ", " : "", RenderStates[Index].Name,
                                 RenderStates[Index].State == D3DRS_TEXTUREFACTOR ? 0ul : (unsigned long)S->Render[Index]);
    Log("[shadow] receiver draw #%lu, state set %d: target %lux%lu format %lu, pixel shader %s0x%lX",
        Draw, SeenCount, (unsigned long)S->TargetWidth, (unsigned long)S->TargetHeight, (unsigned long)S->TargetFormat,
        S->PixelShader ? "" : "none ", (unsigned long)S->PixelShader);
    Log("[shadow]   render states: %s", Text);
    for (int Index = 0; Index < RenderCount; Index++)
        if (RenderStates[Index].State == D3DRS_TEXTUREFACTOR) Log("[shadow]   texture factor 0x%08lX", (unsigned long)S->Render[Index]);
    for (int Stage = 0; Stage < MostStages; Stage++) {
        Used = 0; Text[0] = 0;
        for (int Index = 0; Index < StageCount && Used + 40 < sizeof Text; Index++)
            Used += (size_t)snprintf(Text + Used, sizeof Text - Used, "%s%s %lu", Index ? ", " : "", StageStates[Index].Name, (unsigned long)S->Stage[Stage][Index]);
        if (S->HasTexture[Stage])
            Log("[shadow]   stage %d: texture %lux%lu, format %lu, usage 0x%lX, %lu level(s); %s", Stage, (unsigned long)S->TextureWidth[Stage],
                (unsigned long)S->TextureHeight[Stage], (unsigned long)S->TextureFormat[Stage], (unsigned long)S->TextureUsage[Stage],
                (unsigned long)S->TextureLevels[Stage], Text);
        else Log("[shadow]   stage %d: no texture; %s", Stage, Text);
        Used = 0; Text[0] = 0;
        for (int Index = 0; Index < SamplerCount && Used + 40 < sizeof Text; Index++) {
            const DWORD Value = S->Sampler[Stage][Index];
            if (SamplerStates[Index].State == D3DSAMP_MIPMAPLODBIAS)
                Used += (size_t)snprintf(Text + Used, sizeof Text - Used, "%s%s %g", Index ? ", " : "", SamplerStates[Index].Name, (double)AsFloat(Value));
            else
                Used += (size_t)snprintf(Text + Used, sizeof Text - Used, "%s%s %lu", Index ? ", " : "", SamplerStates[Index].Name, (unsigned long)Value);
        }
        if (S->HasTexture[Stage]) Log("[shadow]   stage %d sampler: %s", Stage, Text);
    }
}

/* ShadowDraws=2 also writes the receiver draws themselves (what each draws and with which receiver shader), for the first
 * three frames that hold five or more of them: that tells the scenery's draws from the characters' (skinned meshes have a
 * vertex format and a shader of their own). The draws of the frame being drawn are kept here and written when it ends. */
enum { MostFrameDraws = 64, FramesToWrite = 3, DrawsToCount = 5 };
typedef struct {
    int Shader;
    unsigned Type, Primitives, Vertices, Stride, Stride1, Stride2;
    void *Buffer;
    float X, Y, Z;
    int HasWorld, Indexed;
    DWORD Caller;
    DWORD TargetWidth, TargetHeight;
    int ChainCount;
    DWORD Chain[8];
    float Planes[20], Colour[4];   /* 0.6.73b: c55 to c59 and c80 as the draw was made */
    void *Texture0;                /* 0.6.73b: the texture bound at stage 0 (the shadow) */
} FrameDraw;
static FrameDraw FrameDraws[MostFrameDraws];
static int FrameDrawCount, FramesWritten;

/* Who made the draw: the return address of the wrapper is in the game's code, one instruction after its call. */
enum { MostCallers = 12 };
static DWORD CallerAddress[MostCallers];
static unsigned long CallerDraws[MostCallers];
static int CallerCount;

static void NoteDraw(void *Device, int Indexed, unsigned Type, unsigned Primitives, unsigned Vertices, DWORD Caller, const DWORD *Frame) {
    const int Shader = ReceiverIndex(CurrentShader);
    if (Shader < 0) return;
    DrawsThisFrame++;
    DrawsTotal++;
    ReceiverDraws[Shader]++;
    int Slot = 0;
    while (Slot < CallerCount && CallerAddress[Slot] != Caller) Slot++;
    if (Slot == CallerCount && CallerCount < MostCallers) { CallerAddress[CallerCount] = Caller; CallerDraws[CallerCount++] = 0; }
    if (Slot < CallerCount) CallerDraws[Slot]++;
    if (DrawsWanted >= 2 && FramesWritten < FramesToWrite && FrameDrawCount < MostFrameDraws) {
        FrameDraw *Draw = &FrameDraws[FrameDrawCount++];
        IDirect3DVertexBuffer9 *Buffer = NULL;
        UINT Offset = 0, Stride = 0;
        D3DMATRIX World;
        IDirect3DDevice9_GetStreamSource((IDirect3DDevice9 *)Device, 0, &Buffer, &Offset, &Stride);
        Draw->HasWorld = SUCCEEDED(IDirect3DDevice9_GetTransform((IDirect3DDevice9 *)Device, D3DTS_WORLD, &World));
        Draw->X = Draw->HasWorld ? World._41 : 0; Draw->Y = Draw->HasWorld ? World._42 : 0; Draw->Z = Draw->HasWorld ? World._43 : 0;
        Draw->Shader = Shader; Draw->Type = Type; Draw->Primitives = Primitives; Draw->Vertices = Vertices;
        Draw->Stride = Stride; Draw->Buffer = (void *)Buffer; Draw->Indexed = Indexed; Draw->Caller = Caller;
        /* The render target, and the return addresses on the stack above the wrapper: the first eight words that point into
         * the game's code (0x401000 to 0x5C0000). The game's own frames hold no frame pointer, so they are looked for, not
         * walked; a word that only looks like an address can slip in, but a chain of them that reads as calls is not luck. */
        Draw->TargetWidth = Draw->TargetHeight = 0;
        IDirect3DSurface9 *Target = NULL;
        if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget((IDirect3DDevice9 *)Device, 0, &Target)) && Target) {
            D3DSURFACE_DESC TargetDesc;
            if (SUCCEEDED(IDirect3DSurface9_GetDesc(Target, &TargetDesc))) { Draw->TargetWidth = TargetDesc.Width; Draw->TargetHeight = TargetDesc.Height; }
            IDirect3DSurface9_Release(Target);
        }
        Draw->ChainCount = 0;
        for (int Word = 2; Word < 120 && Draw->ChainCount < 8; Word++) {
            const DWORD Value = Frame[Word];
            if (Value >= 0x401000u && Value < 0x5C0000u) Draw->Chain[Draw->ChainCount++] = Value;
        }
        if (Buffer) IDirect3DVertexBuffer9_Release(Buffer);    /* the address is only written down */
        memset(Draw->Planes, 0, sizeof Draw->Planes);
        memset(Draw->Colour, 0, sizeof Draw->Colour);
        Draw->Texture0 = NULL;
        if (DrawsWanted >= 3) {
            IDirect3DBaseTexture9 *Shadow = NULL;
            IDirect3DDevice9_GetVertexShaderConstantF((IDirect3DDevice9 *)Device, 55, Draw->Planes, 5);
            IDirect3DDevice9_GetVertexShaderConstantF((IDirect3DDevice9 *)Device, 80, Draw->Colour, 1);
            if (SUCCEEDED(IDirect3DDevice9_GetTexture((IDirect3DDevice9 *)Device, 0, &Shadow)) && Shadow) { Draw->Texture0 = (void *)Shadow; IDirect3DBaseTexture9_Release(Shadow); }
        }
        Draw->Stride1 = Draw->Stride2 = 0;
        for (UINT Stream = 1; Stream <= 2; Stream++) {
            IDirect3DVertexBuffer9 *Other = NULL;
            UINT OtherOffset = 0, OtherStride = 0;
            IDirect3DDevice9_GetStreamSource((IDirect3DDevice9 *)Device, Stream, &Other, &OtherOffset, &OtherStride);
            if (Other) { if (Stream == 1) Draw->Stride1 = OtherStride; else Draw->Stride2 = OtherStride; IDirect3DVertexBuffer9_Release(Other); }
        }
    }
    if (!DrawsWanted || TraceFailed || SeenCount >= MostDrawLines || Snapshots >= MostSnapshots || DrawsTotal % SnapshotEvery != 1) return;
    Snapshots++;
    {   /* 0.6.72b: the shadow colour. The receivers' vertex shader is said to write a fixed colour from c80 (Docs/Graphics.md); the values the
         * receivers are drawn with, c80 and c81, are written the first time each pair is seen (sampled like the states), to see what the shadow subtracts
         * from the scene (the blend is SRCALPHA / ONE with REVSUBTRACT). */
        float Constants[8] = { 0 };
        if (SUCCEEDED(IDirect3DDevice9_GetVertexShaderConstantF((IDirect3DDevice9 *)Device, 80, Constants, 2))) {
            const DWORD ConstantsHash = HashOf(Constants, sizeof Constants);
            int Known = 0;
            for (int Index = 0; Index < ConstantValuesSeen && Index < MostConstantValues; Index++) if (ConstantValueHashes[Index] == ConstantsHash) Known = 1;
            if (!Known && ConstantValuesSeen < MostConstantValues) {
                ConstantValueHashes[ConstantValuesSeen++] = ConstantsHash;
                Log("[shadow] receiver draw #%lu: c80 = (%g, %g, %g, %g), c81 = (%g, %g, %g, %g)", DrawsTotal, (double)Constants[0], (double)Constants[1],
                    (double)Constants[2], (double)Constants[3], (double)Constants[4], (double)Constants[5], (double)Constants[6], (double)Constants[7]);
            }
        }
    }
    Snapshot Now;
    if (!Take((IDirect3DDevice9 *)Device, &Now)) { TraceFailed = 1; return; }
    const DWORD Hash = HashOf(&Now, sizeof Now);
    for (int Index = 0; Index < SeenCount; Index++) if (SeenHashes[Index] == Hash) return;
    SeenHashes[SeenCount++] = Hash;
    LogSnapshot(&Now, DrawsTotal);
    if (SeenCount == MostDrawLines) Log("[shadow] %d different sets of states written; no more are looked for", MostDrawLines);
}

/* 0.6.73b: [Debug] iShadowDraws = 3, what the game draws INTO a shadow texture (the casters). To put the shadows on walls too, the
 * shadow could be made from a depth map drawn from the same light with the same casters; this writes what that needs to know: the vertex
 * shader (its tokens the first time each is seen), the vertex format, the constants c0 to c15 (where a light's view and projection would
 * be) and the texture drawn into, which the receivers' stage 0 texture (written with the frame's receiver draws) can be matched with.
 * Only the first 80 such draws after 300 frames (the first ones come while a level loads), and the constants only when they change. */
enum { MostCasterDraws = 80, MostCasterShaders = 4, MostCasterConstants = 12, CasterRegisters = 16 };
static int CasterDrawsLogged, CasterShadersSeen, CasterConstantsSeen;
static DWORD CasterShaderHashes[MostCasterShaders], CasterConstantHashes[MostCasterConstants];

static void NoteCasterDraw(void *Device, int Indexed, unsigned Type, unsigned Primitives, unsigned Vertices, DWORD Caller) {
    IDirect3DDevice9 *D3D = (IDirect3DDevice9 *)Device;
    if (!ShadowPassActive || DrawsWanted < 3 || Frames < 300 || CasterDrawsLogged >= MostCasterDraws) return;
    CasterDrawsLogged++;
    UINT Strides[3] = { 0, 0, 0 };
    for (UINT Stream = 0; Stream < 3; Stream++) {
        IDirect3DVertexBuffer9 *Buffer = NULL;
        UINT Offset = 0;
        IDirect3DDevice9_GetStreamSource(D3D, Stream, &Buffer, &Offset, &Strides[Stream]);
        if (Buffer) IDirect3DVertexBuffer9_Release(Buffer);
    }
    void *TargetTexture = NULL;
    IDirect3DSurface9 *Target = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget(D3D, 0, &Target)) && Target) {
        IDirect3DTexture9 *Container = NULL;
        if (SUCCEEDED(IDirect3DSurface9_GetContainer(Target, &TextureIid, (void **)&Container)) && Container) { TargetTexture = (void *)Container; IDirect3DTexture9_Release(Container); }
        IDirect3DSurface9_Release(Target);
    }
    static DWORD Tokens[MostTokens];
    unsigned Count = 0;
    DWORD ShaderHash = 0;
    IDirect3DVertexShader9 *Shader = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetVertexShader(D3D, &Shader)) && Shader) {
        UINT Size = 0;
        if (SUCCEEDED(IDirect3DVertexShader9_GetFunction(Shader, NULL, &Size)) && Size <= sizeof Tokens &&
            SUCCEEDED(IDirect3DVertexShader9_GetFunction(Shader, Tokens, &Size))) { Count = Size / 4; ShaderHash = HashOf(Tokens, Size); }
        IDirect3DVertexShader9_Release(Shader);
    }
    Log("[shadow] caster draw #%d, shadow pass %u (%ux%u), texture %p: %s type %u, %u primitives, %u vertices, strides %u %u %u, %s, called from 0x%08lX",
        CasterDrawsLogged, ShadowPasses, ShadowPassWidth, ShadowPassHeight, TargetTexture, Indexed ? "DrawIndexedPrimitive" : "DrawPrimitive", Type,
        Primitives, Vertices, (unsigned)Strides[0], (unsigned)Strides[1], (unsigned)Strides[2],
        Count ? "vertex shader" : "no vertex shader (fixed function)", (unsigned long)Caller);
    if (Count) {
        int Known = 0;
        for (int Index = 0; Index < CasterShadersSeen; Index++) if (CasterShaderHashes[Index] == ShaderHash) Known = 1;
        Log("[shadow]   vertex shader hash %08lX, %u tokens%s", (unsigned long)ShaderHash, Count, Known ? "" : " (first time)");
        if (!Known && CasterShadersSeen < MostCasterShaders) { CasterShaderHashes[CasterShadersSeen++] = ShaderHash; LogShaderTokens("caster shader", Tokens, Count); }
    }
    else {   /* fixed function: the transforms are what the light is */
        D3DMATRIX Matrix;
        static const struct { D3DTRANSFORMSTATETYPE State; const char *Name; } Transforms[] = { { D3DTS_WORLD, "world" }, { D3DTS_VIEW, "view" }, { D3DTS_PROJECTION, "projection" } };
        for (int Index = 0; Index < 3; Index++)
            if (SUCCEEDED(IDirect3DDevice9_GetTransform(D3D, Transforms[Index].State, &Matrix)))
                Log("[shadow]   %s: (%g %g %g %g) (%g %g %g %g) (%g %g %g %g) (%g %g %g %g)", Transforms[Index].Name,
                    (double)Matrix._11, (double)Matrix._12, (double)Matrix._13, (double)Matrix._14, (double)Matrix._21, (double)Matrix._22, (double)Matrix._23, (double)Matrix._24,
                    (double)Matrix._31, (double)Matrix._32, (double)Matrix._33, (double)Matrix._34, (double)Matrix._41, (double)Matrix._42, (double)Matrix._43, (double)Matrix._44);
    }
    float Constants[CasterRegisters * 4];
    if (SUCCEEDED(IDirect3DDevice9_GetVertexShaderConstantF(D3D, 0, Constants, CasterRegisters))) {
        const DWORD ConstantsHash = HashOf(Constants, sizeof Constants);
        int Known = 0;
        for (int Index = 0; Index < CasterConstantsSeen; Index++) if (CasterConstantHashes[Index] == ConstantsHash) Known = 1;
        if (!Known && CasterConstantsSeen < MostCasterConstants) {
            CasterConstantHashes[CasterConstantsSeen++] = ConstantsHash;
            for (int Row = 0; Row < CasterRegisters; Row += 4)
                Log("[shadow]   c%d..c%d: (%g %g %g %g) (%g %g %g %g) (%g %g %g %g) (%g %g %g %g)", Row, Row + 3,
                    (double)Constants[Row * 4], (double)Constants[Row * 4 + 1], (double)Constants[Row * 4 + 2], (double)Constants[Row * 4 + 3],
                    (double)Constants[Row * 4 + 4], (double)Constants[Row * 4 + 5], (double)Constants[Row * 4 + 6], (double)Constants[Row * 4 + 7],
                    (double)Constants[Row * 4 + 8], (double)Constants[Row * 4 + 9], (double)Constants[Row * 4 + 10], (double)Constants[Row * 4 + 11],
                    (double)Constants[Row * 4 + 12], (double)Constants[Row * 4 + 13], (double)Constants[Row * 4 + 14], (double)Constants[Row * 4 + 15]);
        }
    }
}

/* 0.6.73c: [Debug] iShadowDraws = 4, the order of a frame. The shadow of a wall could be made by drawing the world again with the receivers' shader
 * right after a shadow pass (the texture is drawn over by the next one); that needs to know what comes before and after a pass, which vertex shader
 * and vertex format the world is drawn with, and which draws keep the same constants c0 to c3 (a mesh whose vertices are in world coordinates is drawn
 * with the camera's matrix and nothing else). Every draw of a frame is kept (the event), the frames with a shadow pass are written as runs of draws
 * alike, the pass begin and end marked. */
enum { MostEvents = 6000, MostCensusFrames = 3, MostRunLines = 60, MostDeclarations = 14, MostMatrices = 64 };
typedef struct { char Kind; unsigned Pass, Tokens, Primitives, Stride; DWORD Shader, Matrix, Mode; float C0to3[16], C4to5[8], C57to59[12]; } Event;
static Event Events[MostEvents];
static int EventCount, CensusFramesWritten, FrameHadPass;
static DWORD DeclarationKeys[MostDeclarations];
static int DeclarationsSeen;

static void NoteShadowEvent(char Kind) {
    if (DrawsWanted < 4 || Frames < 600 || EventCount >= MostEvents) return;
    Event *Now = &Events[EventCount++];
    memset(Now, 0, sizeof *Now);
    Now->Kind = Kind;
    Now->Pass = ShadowPasses;
    if (Kind == 'B') FrameHadPass = 1;
}

static void NoteCensusDraw(void *Device, unsigned Primitives) {
    if (DrawsWanted < 4 || Frames < 600 || EventCount >= MostEvents) return;
    IDirect3DDevice9 *D3D = (IDirect3DDevice9 *)Device;
    Event *Now = &Events[EventCount++];
    memset(Now, 0, sizeof *Now);
    Now->Kind = ShadowPassActive ? 'C' : ReceiverIndex(CurrentShader) >= 0 ? 'R' : 'W';
    Now->Pass = ShadowPassActive ? ShadowPasses : 0;
    Now->Primitives = Primitives;
    for (int Index = 0; Index < ShaderInfoCount; Index++)
        if (ShaderInfos[Index].Shader == CurrentShader) { Now->Shader = ShaderInfos[Index].Hash; Now->Tokens = ShaderInfos[Index].Tokens; break; }
    float Matrix[16];
    Now->Matrix = SUCCEEDED(IDirect3DDevice9_GetVertexShaderConstantF(D3D, 0, Matrix, 4)) ? HashOf(Matrix, sizeof Matrix) : 0;
    memcpy(Now->C0to3, Matrix, sizeof Matrix);
    if (Now->Kind == 'R') {
        IDirect3DDevice9_GetVertexShaderConstantF(D3D, 4, Now->C4to5, 2);
        IDirect3DDevice9_GetVertexShaderConstantF(D3D, 57, Now->C57to59, 3);
    }
    DWORD Blend = 0, ZWrite = 0, AlphaTest = 0;
    IDirect3DDevice9_GetRenderState(D3D, D3DRS_ALPHABLENDENABLE, &Blend);
    IDirect3DDevice9_GetRenderState(D3D, D3DRS_ZWRITEENABLE, &ZWrite);
    IDirect3DDevice9_GetRenderState(D3D, D3DRS_ALPHATESTENABLE, &AlphaTest);
    Now->Mode = (Blend ? 1u : 0u) | (ZWrite ? 2u : 0u) | (AlphaTest ? 4u : 0u);
    IDirect3DVertexBuffer9 *Buffer = NULL;
    UINT Offset = 0, Stride = 0;
    IDirect3DDevice9_GetStreamSource(D3D, 0, &Buffer, &Offset, &Stride);
    if (Buffer) IDirect3DVertexBuffer9_Release(Buffer);
    Now->Stride = Stride;
    const DWORD Key = Now->Shader * 31u + Stride * 7u + (DWORD)Now->Kind;
    int Known = 0;
    for (int Index = 0; Index < DeclarationsSeen; Index++) if (DeclarationKeys[Index] == Key) Known = 1;
    if (Known || DeclarationsSeen >= MostDeclarations) return;
    DeclarationKeys[DeclarationsSeen++] = Key;
    IDirect3DVertexDeclaration9 *Declaration = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetVertexDeclaration(D3D, &Declaration)) && Declaration) {
        D3DVERTEXELEMENT9 Elements[MAXD3DDECLLENGTH + 1];
        UINT Count = 0;
        if (SUCCEEDED(IDirect3DVertexDeclaration9_GetDeclaration(Declaration, Elements, &Count))) {
            char Text[400];
            size_t Used = 0;
            Text[0] = 0;
            for (UINT Element = 0; Element < Count && Elements[Element].Stream != 0xFF && Used + 40 < sizeof Text; Element++)
                Used += (size_t)snprintf(Text + Used, sizeof Text - Used, "%s[s%u +%u type %u usage %u/%u]", Element ? " " : "", (unsigned)Elements[Element].Stream,
                                         (unsigned)Elements[Element].Offset, (unsigned)Elements[Element].Type, (unsigned)Elements[Element].Usage, (unsigned)Elements[Element].UsageIndex);
            Log("[shadow] census: a %c draw with vertex shader %08lX (%u tokens), stream 0 stride %u uses the declaration %s", Now->Kind, (unsigned long)Now->Shader, Now->Tokens, (unsigned)Stride, Text);
        }
        IDirect3DVertexDeclaration9_Release(Declaration);
    }
}

static void PrintCensus(void) {
    if (DrawsWanted >= 4 && EventCount > 0 && FrameHadPass && CensusFramesWritten < MostCensusFrames) {
        CensusFramesWritten++;
        DWORD Matrices[MostMatrices];
        unsigned MatrixDraws[MostMatrices];
        int MatrixCount = 0;
        for (int Index = 0; Index < EventCount; Index++) {
            if (Events[Index].Kind != 'W') continue;
            int Slot = 0;
            while (Slot < MatrixCount && Matrices[Slot] != Events[Index].Matrix) Slot++;
            if (Slot == MatrixCount && MatrixCount < MostMatrices) { Matrices[MatrixCount] = Events[Index].Matrix; MatrixDraws[MatrixCount++] = 0; }
            if (Slot < MatrixCount) MatrixDraws[Slot]++;
        }
        DWORD Common = 0;
        unsigned CommonDraws = 0;
        for (int Slot = 0; Slot < MatrixCount; Slot++) if (MatrixDraws[Slot] > CommonDraws) { CommonDraws = MatrixDraws[Slot]; Common = Matrices[Slot]; }
        Log("[shadow] census of frame %lu: %d event(s); of the draws that are not receivers or casters, %u keep the same c0 to c3 (hash %08lX, taken as the camera's) among %d different sets",
            Frames, EventCount, CommonDraws, (unsigned long)Common, MatrixCount);
        for (int Slot = 0; Slot < EventCount; Slot++) {
            const Event *Now = &Events[Slot];
            if (Now->Kind == 'W' && Now->Matrix == Common) {
                Log("[shadow] camera c0..c3 (the commonest set): %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g",
                    Now->C0to3[0], Now->C0to3[1], Now->C0to3[2], Now->C0to3[3], Now->C0to3[4], Now->C0to3[5], Now->C0to3[6], Now->C0to3[7],
                    Now->C0to3[8], Now->C0to3[9], Now->C0to3[10], Now->C0to3[11], Now->C0to3[12], Now->C0to3[13], Now->C0to3[14], Now->C0to3[15]);
                break;
            }
        }
        for (int Slot = 0; Slot < EventCount; Slot++) {
            const Event *Now = &Events[Slot];
            if (Now->Kind != 'R') continue;
            Log("[shadow] receiver %d, %u primitives: c0..c3 %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g", Slot, Now->Primitives,
                Now->C0to3[0], Now->C0to3[1], Now->C0to3[2], Now->C0to3[3], Now->C0to3[4], Now->C0to3[5], Now->C0to3[6], Now->C0to3[7],
                Now->C0to3[8], Now->C0to3[9], Now->C0to3[10], Now->C0to3[11], Now->C0to3[12], Now->C0to3[13], Now->C0to3[14], Now->C0to3[15]);
            Log("[shadow]   c4 %g %g %g %g c5 %g %g %g %g | c57 %g %g %g %g c58 %g %g %g %g c59 %g %g %g %g",
                Now->C4to5[0], Now->C4to5[1], Now->C4to5[2], Now->C4to5[3], Now->C4to5[4], Now->C4to5[5], Now->C4to5[6], Now->C4to5[7],
                Now->C57to59[0], Now->C57to59[1], Now->C57to59[2], Now->C57to59[3], Now->C57to59[4], Now->C57to59[5], Now->C57to59[6], Now->C57to59[7],
                Now->C57to59[8], Now->C57to59[9], Now->C57to59[10], Now->C57to59[11]);
        }
        int Lines = 0, Draws = 0;
        unsigned long Primitives = 0;
        Event Run;
        memset(&Run, 0, sizeof Run);
        int RunCamera = 0;
        for (int Index = 0; Index <= EventCount; Index++) {
            const Event *Now = Index < EventCount ? &Events[Index] : NULL;
            const int Camera = Now && Now->Matrix == Common;
            const int Same = Now && Draws > 0 && Now->Kind == Run.Kind && Now->Pass == Run.Pass && Now->Shader == Run.Shader && Now->Stride == Run.Stride &&
                             Now->Mode == Run.Mode && Camera == RunCamera && Now->Kind != 'B' && Now->Kind != 'E';
            if (Draws > 0 && !Same) {
                if (Lines++ < MostRunLines)
                    Log("[shadow]   %c%s vertex shader %08lX (%u tokens), stride %u, blend %d zwrite %d atest %d%s: %d draw(s), %lu primitives", Run.Kind, Run.Kind == 'C' ? " (in a shadow pass)" : "",
                        (unsigned long)Run.Shader, Run.Tokens, Run.Stride, (int)(Run.Mode & 1), (int)((Run.Mode >> 1) & 1), (int)((Run.Mode >> 2) & 1),
                        RunCamera ? ", c0 to c3 as the camera's" : "", Draws, Primitives);
                Draws = 0; Primitives = 0;
            }
            if (!Now) break;
            if (Now->Kind == 'B' || Now->Kind == 'E') {
                if (Lines++ < MostRunLines) Log("[shadow]   ---- shadow pass %u %s", Now->Pass, Now->Kind == 'B' ? "begins" : "ends");
                continue;
            }
            if (Draws == 0) { Run = *Now; RunCamera = Camera; }
            Draws++;
            Primitives += Now->Primitives;
        }
        if (Lines > MostRunLines) Log("[shadow]   (%d more lines left out)", Lines - MostRunLines);
    }
    EventCount = 0;
    FrameHadPass = 0;
}

/* 0.6.73: [AdvancedVideo] fShadowOpacity. The receivers are drawn with the fixed-function blend SRCALPHA / ONE, REVSUBTRACT: a shadow subtracts
 * (texture x diffuse colour) x alpha from the scene, so where the scene is darker than that it goes black. The diffuse colour is the receivers'
 * vertex shader constant c80 (measured: 0.247059 grey). Scaling its colour by the opacity scales what is subtracted, and the alpha, which the alpha
 * test reads, is left alone. The value is put back after the draw. */
static int DimShadow(void *Device, float Saved[4]) {
    if (ShadowOpacity >= 1.0f || ReceiverIndex(CurrentShader) < 0) return 0;
    if (FAILED(IDirect3DDevice9_GetVertexShaderConstantF((IDirect3DDevice9 *)Device, 80, Saved, 1))) return 0;
    const float Dimmed[4] = { Saved[0] * ShadowOpacity, Saved[1] * ShadowOpacity, Saved[2] * ShadowOpacity, Saved[3] };
    return SUCCEEDED(IDirect3DDevice9_SetVertexShaderConstantF((IDirect3DDevice9 *)Device, 80, Dimmed, 1));
}

static HRESULT STDMETHODCALLTYPE WatchedDrawPrimitive(void *Self, D3DPRIMITIVETYPE Type, UINT StartVertex, UINT Count) {
    NoteCasterDraw(Self, 0, (unsigned)Type, Count, 0, (DWORD)(size_t)__builtin_return_address(0));
    NoteCensusDraw(Self, Count);
    NoteDraw(Self, 0, (unsigned)Type, Count, 0, (DWORD)(size_t)__builtin_return_address(0), (const DWORD *)__builtin_frame_address(0));
    float Saved[4];
    const int Dimmed = DimShadow(Self, Saved);
    const HRESULT Result = OriginalDrawPrimitive(Self, Type, StartVertex, Count);
    if (Dimmed) IDirect3DDevice9_SetVertexShaderConstantF((IDirect3DDevice9 *)Self, 80, Saved, 1);
    return Result;
}

static HRESULT STDMETHODCALLTYPE WatchedDrawIndexedPrimitive(void *Self, D3DPRIMITIVETYPE Type, INT BaseVertex, UINT MinVertex,
                                                             UINT Vertices, UINT StartIndex, UINT Count) {
    NoteCasterDraw(Self, 1, (unsigned)Type, Count, Vertices, (DWORD)(size_t)__builtin_return_address(0));
    NoteCensusDraw(Self, Count);
    NoteDraw(Self, 1, (unsigned)Type, Count, Vertices, (DWORD)(size_t)__builtin_return_address(0), (const DWORD *)__builtin_frame_address(0));
    float Saved[4];
    const int Dimmed = DimShadow(Self, Saved);
    const HRESULT Result = OriginalDrawIndexedPrimitive(Self, Type, BaseVertex, MinVertex, Vertices, StartIndex, Count);
    if (Dimmed) IDirect3DDevice9_SetVertexShaderConstantF((IDirect3DDevice9 *)Self, 80, Saved, 1);
    return Result;
}

static int PutHook(DWORD *Vtable, int Slot, void *Ours, void **Original) {
    *Original = (void *)(size_t)Vtable[Slot];
    const DWORD Value = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &Value, 4);
}

static void DeviceCreated(void *Device, HWND Window) {
    (void)Window;
    if (OriginalDrawPrimitive) return;
    DWORD *const Vtable = *(DWORD **)Device;
    int Good = 1;
    Good &= PutHook(Vtable, SlotCreateVertexShader, (void *)WatchedCreateVertexShader, (void **)&OriginalCreateVertexShader);
    Good &= PutHook(Vtable, SlotSetVertexShader, (void *)WatchedSetVertexShader, (void **)&OriginalSetVertexShader);
    Good &= PutHook(Vtable, SlotDrawPrimitive, (void *)WatchedDrawPrimitive, (void **)&OriginalDrawPrimitive);
    Good &= PutHook(Vtable, SlotDrawIndexedPrimitive, (void *)WatchedDrawIndexedPrimitive, (void **)&OriginalDrawIndexedPrimitive);
    Log("[shadow] CreateVertexShader, SetVertexShader, DrawPrimitive and DrawIndexedPrimitive watched: %s", Good ? "ok" : "SOME FAILED");
    if (!Good) TraceFailed = 1;
}

static void BeforePresent(void *Device) {
    (void)Device;
    Frames++;
    PrintCensus();
    if (FrameDrawCount >= DrawsToCount && FramesWritten < FramesToWrite) {
        FramesWritten++;
        Log("[shadow] frame %lu holds %lu receiver draw(s)%s:", Frames, DrawsThisFrame, FrameDrawCount < (int)DrawsThisFrame ? " (the first ones are listed)" : "");
        for (int Index = 0; Index < FrameDrawCount; Index++) {
            const FrameDraw *Draw = &FrameDraws[Index];
            Log("[shadow]   %s, receiver shader #%d (%u tokens), type %u, %u primitives, %u vertices, stream 0 buffer %p stride %u (streams 1 and 2: %u, %u)%s; world %.1f %.1f %.1f; called from 0x%08lX",
                Draw->Indexed ? "DrawIndexedPrimitive" : "DrawPrimitive", Draw->Shader, ReceiverLength[Draw->Shader], Draw->Type,
                Draw->Primitives, Draw->Vertices, Draw->Buffer, Draw->Stride, Draw->Stride1, Draw->Stride2, Draw->HasWorld ? "" : " (no world matrix)",
                (double)Draw->X, (double)Draw->Y, (double)Draw->Z, (unsigned long)Draw->Caller);
            char Chain[128];
            size_t Used = 0;
            Chain[0] = 0;
            for (int Link = 0; Link < Draw->ChainCount && Used + 12 < sizeof Chain; Link++)
                Used += (size_t)snprintf(Chain + Used, sizeof Chain - Used, "%s%08lX", Link ? " " : "", (unsigned long)Draw->Chain[Link]);
            Log("[shadow]     target %lux%lu; return addresses on the stack: %s", (unsigned long)Draw->TargetWidth, (unsigned long)Draw->TargetHeight, Chain);
            if (DrawsWanted >= 3) {
                Log("[shadow]     stage 0 texture %p; c80 = (%g, %g, %g, %g)", Draw->Texture0, (double)Draw->Colour[0], (double)Draw->Colour[1], (double)Draw->Colour[2], (double)Draw->Colour[3]);
                for (int Row = 0; Row < 5; Row++)
                    Log("[shadow]     c%d = (%g, %g, %g, %g)", 55 + Row, (double)Draw->Planes[Row * 4], (double)Draw->Planes[Row * 4 + 1], (double)Draw->Planes[Row * 4 + 2], (double)Draw->Planes[Row * 4 + 3]);
            }
        }
    }
    FrameDrawCount = 0;
    if (DrawsThisFrame > MostInFrame) MostInFrame = DrawsThisFrame;
    if (DrawsWanted && (Frames == 120 || Frames == 600 || Frames == 3000))
        Log("[shadow] after %lu frames: %lu receiver draw(s) in the last frame, %lu in the busiest so far, %lu in all; %d receiver shader(s) known",
            Frames, DrawsThisFrame, MostInFrame, DrawsTotal, ReceiverCount);
    if (DrawsWanted && (Frames == 600 || Frames == 3000))
        for (int Index = 0; Index < SetterCount; Index++)
            Log("[shadow]   a receiver shader is set from 0x%08lX: %lu time(s) so far", (unsigned long)SetterAddress[Index], SetterCalls[Index]);
    if (DrawsWanted && (Frames == 600 || Frames == 3000))
        for (int Index = 0; Index < CallerCount; Index++)
            Log("[shadow]   receiver draws called from 0x%08lX: %lu so far", (unsigned long)CallerAddress[Index], CallerDraws[Index]);
    if (DrawsWanted && (Frames == 600 || Frames == 3000))
        for (int Index = 0; Index < ReceiverCount; Index++)
            Log("[shadow]   receiver shader #%d (%u tokens): %lu draw(s) so far", Index, ReceiverLength[Index], ReceiverDraws[Index]);
    DrawsThisFrame = 0;
}

void RiotShadowTraceApply(void) {
    ReadShadowTraceSettings();
    if (DumpCount > 0)
        Log("[shadow] [Debug] ShadowDump=%d, the first %d shadow pass(es) left out: the shadow textures are written next to the log as RiotFix.Shadow.NN.tga (The Suffering only)",
            DumpCount, DumpSkip);
    if (DumpKey > 0)
        Log("[shadow] [Debug] ShadowDumpKey=%d: each press writes the next %d shadow passes twice, as RiotFix.Shadow.Kpp.nn.game.tga (as the game left it) and .blur.tga (after the soft shadows)",
            DumpKey, (int)MostKeyDumps);
    if (ShadowOpacity < 1.0f)
        Log("[shadow] [AdvancedVideo] fShadowOpacity=%g: what the shadow receivers subtract from the scene is scaled by it (The Suffering only)", (double)ShadowOpacity);
    if (!DrawsWanted && ShadowOpacity >= 1.0f) return;
    static const RiotDeviceHooks Hooks = { DeviceCreated, NULL, NULL, BeforePresent, NULL };
    if (!RiotDeviceWatch(&Hooks)) Log("[shadow] the device could not be watched; the receiver draws are not measured");
    else Log("[shadow] waiting for the device (%s)", DrawsWanted ? "[Debug] ShadowDraws" : "[AdvancedVideo] fShadowOpacity");
}
