/*
 * RiotSoftParticles - the game's sprites fade where the scene touches them (0.6.56l)
 *
 * [Particles] iSoftParticles = 1. A particle is a flat sprite, and where it cuts into a wall or the floor the picture shows a hard line. A soft particle fades its alpha
 * with the distance between the sprite and the scene behind it, so the line goes. The depth comes from the INTZ texture of RiotDepth.c (the game's depth buffer; the
 * sprites do not write depth, and this module reads it while it is also the depth buffer, which Direct3D 9 leaves to the driver when the depth is not written: a hypothesis
 * for the first test; the draw is checked for failure and the module turns itself off after three).
 *
 * What the game's sprites are (the [Debug] iLogDraws = 3 dump of 0.6.56k, ten of them, all sparks): DrawPrimitiveUP, a triangle fan of 2 primitives, 32 bytes a vertex
 * (FVF 0x1C4: x, y, z, rhw, diffuse, specular, u, v), the vertices already on the screen (x, y in pixels of the 1920 x 1080 target, z the depth value in the game's
 * convention d = A + B / w, rhw 1) and the same z for the four; blended SRCALPHA x ONE (added) or SRCALPHA x INVSRCALPHA, depth test on, depth write off, alpha test
 * greater than 5, stage 0 MODULATE (texture x diffuse, colour and alpha), stage 1 off, no pixel shader. The vertex shader that is set for them: not known yet (0.6.56l dumps
 * its code in the same [sprite] lines).
 *
 * So the pixel shader here does not need a vertex shader of its own: the game's vertex processing stays as it is (the draw is rasterised exactly as the game rasterises it),
 * and the shader (SoftParticle.psh, ps_2_0) only replaces the fixed stages: texture x diffuse, then the alpha times how soft the pixel is. Where the pixel is on the screen
 * (a ps_2_0 shader has no vPos) comes from the sprite's own texture coordinates: the screen position of the corners is an affine function of (u, v), fitted from three
 * corners on the CPU (the fourth is checked), and handed over as the depth texture's coordinates. That assumes what the dump shows: that the vertices' x, y are pixels of
 * the target. If the game's vertex shader moved them, the depth would be read at the wrong place: [Particles] iSoftParticles = 2 paints the sprites green where nothing
 * would change and red where all would fade, which shows it at once (a spark in an open room must be green).
 *
 * The softness is saturate((view depth of the scene - view depth of the sprite) / range), the view depth w = B / (d - A) from the camera the game's matrices give (the
 * same c0..c3 reading as RiotVolumeFog.c). Only sprites whose longest side is at least fSoftParticlesMinSize pixels (at 1080 lines) are touched: the sparks are 8 to 20 pixels
 * and fading them near the floor they fall on would only dim them; the clouds of smoke are the big ones.
 *
 * A sprite the module cannot reproduce (another vertex format, a pixel shader set, other texture stages, stencil on, a quad that is not a parallelogram, no camera or no depth
 * yet) is drawn by the game's own call, untouched. The log has one line per 600 frames of the first windows with the counts of each.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotLive.h"
#include "RiotSoftParticles.h"
#include "RiotDepth.h"
#include "RiotDevice.h"
#include "RiotFlashlightShadow.h"
#include "RiotPixelShaderData.h"
#define COBJMACROS
#include <d3d9.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { SlotSetRenderTarget = 37, SlotSetRenderState = 57, SlotSetTexture = 65, SlotSetTextureStageState = 67, SlotSetSamplerState = 69, SlotDrawPrimitiveUP = 83, SlotSetVertexDeclaration = 87,
       SlotSetFVF = 89, SlotSetVertexShaderConstantF = 94, SlotSetPixelShader = 107, SlotSetPixelShaderConstantF = 109,
       DepthSampler = 12, FirstConstant = 24, StateCount = 256, MostFailures = 3, ParticleFvf = 0x1C4, MostLines = 24 };

typedef HRESULT (STDMETHODCALLTYPE *TargetFunctionType)(void *, DWORD, void *);
typedef HRESULT (STDMETHODCALLTYPE *StateFunctionType)(void *, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *StageFunctionType)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *SamplerFunctionType)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *TextureFunctionType)(void *, DWORD, void *);
typedef HRESULT (STDMETHODCALLTYPE *ConstantsFunctionType)(void *, UINT, const float *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *FvfFunctionType)(void *, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *DeclarationFunctionType)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *ShaderFunctionType)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *DrawUPFunctionType)(void *, DWORD, UINT, const void *, UINT);

/* The ones the module watches (the originals are the next link of the chain) and the ones it only calls (taken from the device's table when it is made, so that the
   modules whose hooks come later do not see this module's own changes). */
static TargetFunctionType OriginalTarget;
static StateFunctionType OriginalState;
static StageFunctionType OriginalStage;
static ConstantsFunctionType OriginalConstants;
static FvfFunctionType OriginalFvf;
static DeclarationFunctionType OriginalDeclaration;
static ShaderFunctionType OriginalPixel;
static DrawUPFunctionType OriginalDrawUP;
static TextureFunctionType SetTextureRaw;
static ConstantsFunctionType SetPixelConstantsRaw;
static SamplerFunctionType SetSamplerRaw;

static int Mode;   /* 0 off, 1 on, 2 the softness as colour */
static float Range = 2.0f, MinSize = 40.0f;

/* The device is a pure one: nothing can be asked of it, the states are the ones the game was seen setting (-1 = never set). */
static DWORD States[StateCount];
static DWORD Stages[4][32];   /* 0.6.60b: stages 2 and 3 too, for the log of the sprites left alone */
static void *StageTexture[2];   /* what the game put in stage 0 and 1 (0.6.60b, only to log whether stage 1 has a texture) */
static DWORD CurrentFvf;
static void *GamePixel;
static UINT TargetWidth, TargetHeight;
static D3DFORMAT TargetFormat;
static float CameraA, CameraB;
static int CameraKnown, GivenUp;
static unsigned Frame, Failures, FailedTotal, LinesWritten, SamplerFrame;
static IDirect3DPixelShader9 *SoftShader, *ViewShader;
static IDirect3DTexture9 *KnownDepth;
static UINT DepthWidth, DepthHeight;

static unsigned WhyLines[3];
enum { SkipSmall, SkipNoDepthTest, SkipPixelShader, SkipFormat, SkipStages, SkipStencil, SkipCamera, SkipDepth, SkipShape, SkipCount };
static unsigned Candidates, Softened[2], Skipped[SkipCount];   /* since the last line of the log */
static unsigned TotalSoftened;

/* 0.6.69a (measurement): the same counts split by whether the flashlight was on in the frame (a spot draw seen this frame or the one before, the same test RiotLightWire.c uses),
 * because a report says the sprites are only softened with the flashlight on. Frames is how many frames of the window had each state. */
static struct { unsigned Frames, Candidates, Softened[2], Skipped[SkipCount]; } ByLight[2];
static int LightOn;
static void Miss(int Reason) { Skipped[Reason]++; ByLight[LightOn].Skipped[Reason]++; }

static float Absolute(float Value) { return Value < 0.0f ? -Value : Value; }
static DWORD State(DWORD Index) { return States[Index & (StateCount - 1)]; }

/* A write of c0..c3: rows c2 (clip z) and c3 (clip w) of world x view x projection, as RiotDepth.c and RiotVolumeFog.c read them: z row = A x w row, B what is left of the
   fourth column. The camera is NOT the last one written (in first person the weapons are drawn with a projection of their own, just before the particles): it is the
   commonest one of the previous frame, counted per frame like RiotVolumeFog.c does (0.6.56l, after the first-person screenshots). */
enum { CameraSlots = 16, EnoughDraws = 20 };
static struct { float A, B; unsigned Count; } Seen[CameraSlots];
static unsigned SeenCount;

static void NoteMatrix(const float *Data) {
    if (RiotFlashlightShadowBusy()) return;   /* RiotFix's own draws into the shadow map have cameras of their own */
    const float *const Z = Data + 8, *const W = Data + 12;
    int Best = 0;
    for (int K = 1; K < 3; K++) if (Absolute(W[K]) > Absolute(W[Best])) Best = K;
    if (Absolute(W[Best]) < 0.3f) return;
    const float A = Z[Best] / W[Best];
    for (int K = 0; K < 3; K++) if (Absolute(Z[K] - A * W[K]) > 1e-3f * (1.0f + Absolute(Z[K]))) return;
    if (Absolute(A) < 1e-5f) return;
    const float B = Z[3] - A * W[3];
    if (!(B < 0.0f)) return;
    for (unsigned I = 0; I < SeenCount; I++) if (Absolute(Seen[I].A - A) < 1e-4f && Absolute(Seen[I].B - B) < 1e-3f * (1.0f + Absolute(B))) { Seen[I].Count++; return; }
    if (SeenCount < CameraSlots) { Seen[SeenCount].A = A; Seen[SeenCount].B = B; Seen[SeenCount].Count = 1; SeenCount++; }
}

static void ChooseCamera(void) {
    unsigned Best = 0, Most = 0;
    for (unsigned I = 0; I < SeenCount; I++) if (Seen[I].Count > Most) { Most = Seen[I].Count; Best = I; }
    if (Most >= EnoughDraws) {
        if (!CameraKnown || Absolute(CameraA - Seen[Best].A) > 1e-4f || Absolute(CameraB - Seen[Best].B) > 1e-3f * (1.0f + Absolute(CameraB))) {
            static unsigned Changes;
            if (Changes < 12) { Changes++; Log("[softparticles] camera of the frame: A %g, B %g (%u draws of %u projections)", (double)Seen[Best].A, (double)Seen[Best].B, Most, SeenCount); }
        }
        CameraA = Seen[Best].A; CameraB = Seen[Best].B; CameraKnown = 1;
    }
    SeenCount = 0;
}

static HRESULT STDMETHODCALLTYPE WatchedConstants(void *Self, UINT Start, const float *Data, UINT Count) {
    if (Data && Start == 0 && Count >= 4) NoteMatrix(Data);
    return OriginalConstants(Self, Start, Data, Count);
}
/* 0.6.69b (measurement): who set the depth test last. The 0.6.69a log says that with the flashlight off 98 to 99.5 percent of the candidate sprites are drawn with D3DRS_ZENABLE 0 (with it on, almost none),
 * so the last four writes of D3DRS_ZENABLE are kept with the address that made them (this hook's caller: the game's exe or its library, or one of RiotFix's own passes) and written beside the first sprites left alone for it. */
static struct { DWORD Value, Caller; unsigned Frame; } ZenableLast[4];
static unsigned ZenableWrites;
static HRESULT STDMETHODCALLTYPE WatchedState(void *Self, DWORD Index, DWORD Value) {
    if (RiotFlashlightShadowBusy()) return OriginalState(Self, Index, Value);   /* 0.6.69c: RiotFix's own passes and the window (a state block puts the game's states back without going through here) are not the game's states */
    States[Index & (StateCount - 1)] = Value;
    if (Index == D3DRS_ZENABLE) {
        ZenableLast[ZenableWrites & 3].Value = Value; ZenableLast[ZenableWrites & 3].Caller = (DWORD)(size_t)__builtin_return_address(0); ZenableLast[ZenableWrites & 3].Frame = Frame;
        ZenableWrites++;
    }
    return OriginalState(Self, Index, Value);
}
static TextureFunctionType OriginalTexture;
static HRESULT STDMETHODCALLTYPE WatchedTexture(void *Self, DWORD Stage, void *Texture) { if (Stage < 2 && !RiotFlashlightShadowBusy()) StageTexture[Stage] = Texture; return OriginalTexture(Self, Stage, Texture); }
/* 0.6.69d (measurement): the last 8 writes to stage 1 of the colour combiner (type, value, who, whether RiotFix held the device), for the log line of a sprite left alone for its stages. */
static struct { DWORD Type, Value, Caller; unsigned Frame; int Held; } StageLast[8];
static unsigned StageWrites;
static HRESULT STDMETHODCALLTYPE WatchedStage(void *Self, DWORD Stage, DWORD Type, DWORD Value) {
    if (Stage == 1 && (Type == D3DTSS_COLOROP || Type == D3DTSS_COLORARG1 || Type == D3DTSS_COLORARG2 || Type == D3DTSS_ALPHAOP)) {
        StageLast[StageWrites & 7].Type = Type; StageLast[StageWrites & 7].Value = Value; StageLast[StageWrites & 7].Caller = (DWORD)(size_t)__builtin_return_address(0);
        StageLast[StageWrites & 7].Frame = Frame; StageLast[StageWrites & 7].Held = RiotFlashlightShadowBusy(); StageWrites++;
    }
    if (Stage < 4 && Type < 32 && !RiotFlashlightShadowBusy()) Stages[Stage][Type] = Value;
    return OriginalStage(Self, Stage, Type, Value);
}
static HRESULT STDMETHODCALLTYPE WatchedFvf(void *Self, DWORD Fvf) { if (!RiotFlashlightShadowBusy()) CurrentFvf = Fvf; return OriginalFvf(Self, Fvf); }
static HRESULT STDMETHODCALLTYPE WatchedDeclaration(void *Self, void *Declaration) { if (!RiotFlashlightShadowBusy()) CurrentFvf = 0; return OriginalDeclaration(Self, Declaration); }
static HRESULT STDMETHODCALLTYPE WatchedPixel(void *Self, void *Shader) {
    if (!RiotFlashlightShadowBusy()) GamePixel = Shader;
    return OriginalPixel(Self, Shader);
}
static HRESULT STDMETHODCALLTYPE WatchedTarget(void *Self, DWORD Index, void *Surface) {
    if (Index == 0 && !RiotFlashlightShadowBusy()) {   /* RiotFix's own passes put the game's target back themselves */
        D3DSURFACE_DESC Desc;
        if (Surface && SUCCEEDED(IDirect3DSurface9_GetDesc((IDirect3DSurface9 *)Surface, &Desc))) { TargetWidth = Desc.Width; TargetHeight = Desc.Height; TargetFormat = Desc.Format; }
        else { TargetWidth = TargetHeight = 0; TargetFormat = D3DFMT_UNKNOWN; }
    }
    return OriginalTarget(Self, Index, Surface);
}

/* 0 = the stages are not ones this module reproduces, 1 = stage 0 modulate and stage 1 off, 2 = stage 0 modulate and stage 1 ADD of the current result and the diffuse colour with no texture
 * (0.6.60b: the 0.6.60b log shows that this is the stage setup of every sprite refused in first person: colour = texture x diffuse + diffuse, the alpha from stage 0). */
static unsigned KindSeen[4];   /* 0.6.69e: sprites by stage setup, per window: 1 stage 1 off, 2 ADD current + diffuse, 3 ADD current + current */
static int StagesKind(void) {
    if (!(Stages[0][D3DTSS_COLOROP] == D3DTOP_MODULATE && Stages[0][D3DTSS_COLORARG1] == D3DTA_TEXTURE && Stages[0][D3DTSS_COLORARG2] == D3DTA_DIFFUSE &&
          Stages[0][D3DTSS_ALPHAOP] == D3DTOP_MODULATE && Stages[0][D3DTSS_ALPHAARG1] == D3DTA_TEXTURE && Stages[0][D3DTSS_ALPHAARG2] == D3DTA_DIFFUSE &&
          Stages[0][D3DTSS_TEXCOORDINDEX] == 0 && Stages[0][D3DTSS_TEXTURETRANSFORMFLAGS] == D3DTTFF_DISABLE)) return 0;
    if (Stages[1][D3DTSS_COLOROP] == D3DTOP_DISABLE) return 1;
    if (Stages[1][D3DTSS_COLOROP] == D3DTOP_ADD && Stages[1][D3DTSS_COLORARG1] == D3DTA_CURRENT && Stages[1][D3DTSS_COLORARG2] == D3DTA_DIFFUSE && Stages[1][D3DTSS_ALPHAOP] == D3DTOP_DISABLE &&
        (Stages[2][D3DTSS_COLOROP] == D3DTOP_DISABLE || Stages[2][D3DTSS_COLOROP] == 0xFFFFFFFFu) && !StageTexture[1]) return 2;
    /* 0.6.69e: the game's own setup for most sprites once the cache holds only the game's writes (0.6.69d log: stage 1 ADD of CURRENT and CURRENT, alpha off, no texture, 41211 of 41891 candidates in one
     * window): the same shader as the two above, which is what the sprites got in every build up to 0.6.69b (the window's writes made the cache read "stage 1 off"). */
    if (Stages[1][D3DTSS_COLOROP] == D3DTOP_ADD && Stages[1][D3DTSS_COLORARG1] == D3DTA_CURRENT && Stages[1][D3DTSS_COLORARG2] == D3DTA_CURRENT && Stages[1][D3DTSS_ALPHAOP] == D3DTOP_DISABLE &&
        (Stages[2][D3DTSS_COLOROP] == D3DTOP_DISABLE || Stages[2][D3DTSS_COLOROP] == 0xFFFFFFFFu) && !StageTexture[1]) return 3;
    return 0;
}

static void SetSamplers(void *Device) {
    SetSamplerRaw(Device, DepthSampler, D3DSAMP_MINFILTER, D3DTEXF_POINT);   /* a depth texture is not filtered */
    SetSamplerRaw(Device, DepthSampler, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    SetSamplerRaw(Device, DepthSampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    SetSamplerRaw(Device, DepthSampler, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    SetSamplerRaw(Device, DepthSampler, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    SetSamplerRaw(Device, DepthSampler, D3DSAMP_SRGBTEXTURE, FALSE);
}


/* The first few sprites left alone for a reason that may be the first-person ones: what exactly their states were (0.6.56q). Kind 0 stages, 1 depth test off, 2 stencil on. */
static void WhyLeftAlone(int Kind, DWORD Dest, const float *V0, float Longest) {
    static const char *const Names[3] = { "other texture stages", "the depth test off", "stencil on" };
    if (Kind == 0) {
        /* 0.6.60b: the stage-1 combiner of a first-person sprite is what decides whether it can be softened, so one line is written for each different combiner (up to 12), not just the first six sprites. */
        static DWORD Seen[12];
        static unsigned SeenCount;
        const DWORD Signature = Stages[1][D3DTSS_COLOROP] | (Stages[1][D3DTSS_COLORARG1] << 6) | (Stages[1][D3DTSS_COLORARG2] << 12) | (Stages[1][D3DTSS_ALPHAOP] << 18) | (Stages[2][D3DTSS_COLOROP] << 24) | (StageTexture[1] ? 0x40000000u : 0u) | (((const DWORD *)V0)[5] ? 0x80000000u : 0u);
        unsigned Known = 0;
        for (unsigned I = 0; I < SeenCount; I++) if (Seen[I] == Signature) Known = 1;
        if (Known || SeenCount >= 12) return;
        Seen[SeenCount++] = Signature;
        Log("[softparticles] stage 1 of a sprite left alone (frame %u, %s, %.0f pixels): colour op %lu args %lu %lu, alpha op %lu args %lu %lu, result arg %lu, texcoord index %lu, transform %lu, texture in stage 1 %s, texture in stage 0 %s; stage 2 colour op %lu alpha op %lu; "
            "texture factor %08lX; vertex 0 diffuse %08lX specular %08lX (arguments: 0 diffuse, 1 current, 2 texture, 3 factor, 4 specular)",
            Frame, Dest == D3DBLEND_ONE ? "added" : "blended", (double)Longest, (unsigned long)Stages[1][D3DTSS_COLOROP], (unsigned long)Stages[1][D3DTSS_COLORARG1], (unsigned long)Stages[1][D3DTSS_COLORARG2],
            (unsigned long)Stages[1][D3DTSS_ALPHAOP], (unsigned long)Stages[1][D3DTSS_ALPHAARG1], (unsigned long)Stages[1][D3DTSS_ALPHAARG2], (unsigned long)Stages[1][D3DTSS_RESULTARG],
            (unsigned long)Stages[1][D3DTSS_TEXCOORDINDEX], (unsigned long)Stages[1][D3DTSS_TEXTURETRANSFORMFLAGS], StageTexture[1] ? "yes" : "no", StageTexture[0] ? "yes" : "no",
            (unsigned long)Stages[2][D3DTSS_COLOROP], (unsigned long)Stages[2][D3DTSS_ALPHAOP], (unsigned long)State(D3DRS_TEXTUREFACTOR), (unsigned long)((const DWORD *)V0)[4], (unsigned long)((const DWORD *)V0)[5]);
        {   /* 0.6.69d: who wrote stage 1 last (type 1 colour op, 2 arg 1, 3 arg 2, 4 alpha op) */
            char Text[900]; size_t Used = 0;
            Text[0] = 0;
            for (unsigned K = 0; K < 8 && K < StageWrites && Used + 110 < sizeof Text; K++) {
                const unsigned Slot = (StageWrites - 1 - K) & 7;
                char Where[96];
                AddressName(StageLast[Slot].Caller, Where, sizeof Where);
                Used += (size_t)snprintf(Text + Used, sizeof Text - Used, "%s%lu=%lu by %s (frame %u%s)", K ? "; " : "", (unsigned long)StageLast[Slot].Type, (unsigned long)StageLast[Slot].Value, Where, StageLast[Slot].Frame, StageLast[Slot].Held ? ", RiotFix held" : "");
            }
            Log("[softparticles]   last writes to stage 1 (newest first, %u in all): %s", StageWrites, Text);
        }
    }
    if (WhyLines[Kind] >= 6) return;
    WhyLines[Kind]++;
    if (Kind == 1) {   /* 0.6.69b: the last writes of D3DRS_ZENABLE, newest first, and who made them */
        char Text[512]; size_t Used = 0;
        Text[0] = 0;
        for (unsigned K = 0; K < 4 && K < ZenableWrites && Used + 96 < sizeof Text; K++) {
            const unsigned Slot = (ZenableWrites - 1 - K) & 3;
            char Where[96];
            AddressName(ZenableLast[Slot].Caller, Where, sizeof Where);
            Used += (size_t)snprintf(Text + Used, sizeof Text - Used, "%s%lu by %s (frame %u)", K ? "; " : "", (unsigned long)ZenableLast[Slot].Value, Where, ZenableLast[Slot].Frame);
        }
        Log("[softparticles]   last writes of ZENABLE (newest first, %u in all): %s; flashlight %s", ZenableWrites, Text, LightOn ? "on" : "off");
    }
    Log("[softparticles] left alone, %s (frame %u, %s sprite %.0f pixels, depth value %.6f): stage 0 colour op %lu args %lu %lu, alpha op %lu args %lu %lu, texcoord index %lu, transform %lu; stage 1 colour op %lu alpha op %lu; "
        "zenable %lu zwrite %lu zfunc %lu alphatest %lu ref %lu func %lu, stencil %lu, fog %lu, colourwrite %lu",
        Names[Kind], Frame, Dest == D3DBLEND_ONE ? "added" : "blended", (double)Longest, (double)V0[2],
        (unsigned long)Stages[0][D3DTSS_COLOROP], (unsigned long)Stages[0][D3DTSS_COLORARG1], (unsigned long)Stages[0][D3DTSS_COLORARG2],
        (unsigned long)Stages[0][D3DTSS_ALPHAOP], (unsigned long)Stages[0][D3DTSS_ALPHAARG1], (unsigned long)Stages[0][D3DTSS_ALPHAARG2],
        (unsigned long)Stages[0][D3DTSS_TEXCOORDINDEX], (unsigned long)Stages[0][D3DTSS_TEXTURETRANSFORMFLAGS], (unsigned long)Stages[1][D3DTSS_COLOROP], (unsigned long)Stages[1][D3DTSS_ALPHAOP],
        (unsigned long)State(D3DRS_ZENABLE), (unsigned long)State(D3DRS_ZWRITEENABLE), (unsigned long)State(D3DRS_ZFUNC), (unsigned long)State(D3DRS_ALPHATESTENABLE), (unsigned long)State(D3DRS_ALPHAREF),
        (unsigned long)State(D3DRS_ALPHAFUNC), (unsigned long)State(D3DRS_STENCILENABLE), (unsigned long)State(D3DRS_FOGENABLE), (unsigned long)State(D3DRS_COLORWRITEENABLE));
}

/* 0.6.60d: a sprite drawn with the stencil on (the first-person ones: 154200 of 154200 candidates in one window of the 0.6.60c log, all refused for it). The game's stencil is the bloom's mask (a material
 * that glows REPLACEs the stencil with 1). This module reads the INTZ texture while it is also the depth-stencil surface, which is only safe when the draw does not write to it; a sprite that writes the
 * stencil is therefore drawn in two passes: the soft one with the stencil off (colour only), then the game's own sprite again with the colour write off, which does what the game's call did to the stencil. */
static int OpIsKeep(DWORD Op) { return Op == D3DSTENCILOP_KEEP || Op == 0xFFFFFFFFu; }
static int StencilWrites(void) {
    const DWORD WriteMask = State(D3DRS_STENCILWRITEMASK);
    if (WriteMask == 0) return 0;
    return !(OpIsKeep(State(D3DRS_STENCILPASS)) && OpIsKeep(State(D3DRS_STENCILFAIL)) && OpIsKeep(State(D3DRS_STENCILZFAIL)));
}
static void LogStencil(int Writes) {
    static DWORD Seen[6];
    static unsigned SeenCount;
    const DWORD Signature = State(D3DRS_STENCILFUNC) | (State(D3DRS_STENCILPASS) << 4) | (State(D3DRS_STENCILFAIL) << 8) | (State(D3DRS_STENCILZFAIL) << 12) | (State(D3DRS_STENCILREF) << 16) | (State(D3DRS_STENCILWRITEMASK) << 24);
    for (unsigned I = 0; I < SeenCount; I++) if (Seen[I] == Signature) return;
    if (SeenCount >= 6) return;
    Seen[SeenCount++] = Signature;
    Log("[softparticles] a sprite with the stencil on (frame %u): function %lu, reference %lu, mask %08lX, write mask %08lX, on pass %lu, on fail %lu, on depth fail %lu (1 keep, 3 replace, 8 incr, 9 decr...): %s",
        Frame, (unsigned long)State(D3DRS_STENCILFUNC), (unsigned long)State(D3DRS_STENCILREF), (unsigned long)State(D3DRS_STENCILMASK), (unsigned long)State(D3DRS_STENCILWRITEMASK),
        (unsigned long)State(D3DRS_STENCILPASS), (unsigned long)State(D3DRS_STENCILFAIL), (unsigned long)State(D3DRS_STENCILZFAIL),
        Writes ? "it writes the stencil: soft pass with the stencil off, then the game's sprite again with the colour off" : "it only tests the stencil: softened as it is");
}

/* Draws the sprite with the soft pixel shader. Returns 1 when it was drawn; 0 means the game's own call has to be made. */
static int TrySoft(void *Self, DWORD Type, UINT Primitives, const void *Data, UINT Stride) {
    /* Is it one of the game's particles? The same test the draw census tinted (0.6.55c) and the screenshots confirmed: sparks, smoke, splashes and debris. */
    if (State(D3DRS_ALPHABLENDENABLE) != 1 || State(D3DRS_SRCBLEND) != D3DBLEND_SRCALPHA || State(D3DRS_ZWRITEENABLE) != 0 || TargetFormat != D3DFMT_A8R8G8B8 || TargetWidth < 640) return 0;
    const DWORD Dest = State(D3DRS_DESTBLEND);
    if (Dest != D3DBLEND_ONE && Dest != D3DBLEND_INVSRCALPHA) return 0;
    Candidates++; ByLight[LightOn].Candidates++;
    const float *const Q = (const float *)Data;
    float Wide = Absolute(Q[24] - Q[0]), High = Absolute(Q[25] - Q[1]);
    if (Absolute(Q[8] - Q[0]) > Wide) Wide = Absolute(Q[8] - Q[0]);
    if (Absolute(Q[9] - Q[1]) > High) High = Absolute(Q[9] - Q[1]);
    const float Rough = Wide > High ? Wide : High;
    if (State(D3DRS_ZENABLE) != 1) { Miss(SkipNoDepthTest); if (Rough >= MinSize * (float)TargetHeight / 1080.0f) WhyLeftAlone(1, Dest, Q, Rough); return 0; }   /* drawn without a depth test: left as the game draws it (counted, to see how many) */
    if (GamePixel) { Miss(SkipPixelShader); return 0; }
    if (CurrentFvf != ParticleFvf) { Miss(SkipFormat); return 0; }
    const int StageKind = StagesKind();   /* 1 or 2: 2 has a stage 1 that adds the diffuse colour, which the game does not show (0.6.60f), so both use the same shader */
    if (StageKind) KindSeen[StageKind]++;
    if (!StageKind) { Miss(SkipStages); if (Rough >= MinSize * (float)TargetHeight / 1080.0f) WhyLeftAlone(0, Dest, Q, Rough); return 0; }
    int StencilTwoPass = 0;
    if (State(D3DRS_STENCILENABLE) == 1) { StencilTwoPass = StencilWrites(); LogStencil(StencilTwoPass); }
    if (!CameraKnown) { Miss(SkipCamera); return 0; }
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)Self;
    IDirect3DTexture9 *const Depth = (IDirect3DTexture9 *)RiotDepthTexture();
    if (!Depth) { Miss(SkipDepth); return 0; }
    if (Depth != KnownDepth) {
        D3DSURFACE_DESC Desc;
        if (FAILED(IDirect3DTexture9_GetLevelDesc(Depth, 0, &Desc))) { Miss(SkipDepth); return 0; }
        KnownDepth = Depth; DepthWidth = Desc.Width; DepthHeight = Desc.Height;
    }
    if (TargetWidth != DepthWidth || TargetHeight != DepthHeight) { Miss(SkipDepth); return 0; }

    /* The four vertices: x, y, z, rhw, diffuse, specular, u, v. Screen position as an affine function of (u, v), from the first, second and fourth; the third is the check. */
    const float *const V0 = (const float *)Data, *const V1 = V0 + 8, *const V2 = V0 + 16, *const V3 = V0 + 24;
    float W[4];
    float WorldDepth = 0.0f, Lowest = 1e30f, Highest = 0.0f;
    const float *const Corner[4] = { V0, V1, V2, V3 };
    for (int K = 0; K < 4; K++) {
        const float Below = Corner[K][2] - CameraA;
        if (!(Below < -1e-7f) || !(Corner[K][2] > 0.0f)) { Miss(SkipShape); return 0; }
        W[K] = CameraB / Below;
        WorldDepth += W[K] * 0.25f;
        if (W[K] < Lowest) Lowest = W[K];
        if (W[K] > Highest) Highest = W[K];
    }
    if (!(WorldDepth > 1.0f) || Highest - Lowest > 0.1f * WorldDepth) { Miss(SkipShape); return 0; }   /* a flat sprite facing the camera has one depth */
    const float Du1 = V1[6] - V0[6], Dv1 = V1[7] - V0[7], Du3 = V3[6] - V0[6], Dv3 = V3[7] - V0[7];
    const float Det = Du1 * Dv3 - Dv1 * Du3;
    if (Absolute(Det) < 1e-6f) { Miss(SkipShape); return 0; }
    const float E1x = V1[0] - V0[0], E1y = V1[1] - V0[1], E3x = V3[0] - V0[0], E3y = V3[1] - V0[1];
    const float Eux = (E1x * Dv3 - E3x * Dv1) / Det, Euy = (E1y * Dv3 - E3y * Dv1) / Det;
    const float Evx = (Du1 * E3x - Du3 * E1x) / Det, Evy = (Du1 * E3y - Du3 * E1y) / Det;
    const float Bx = V0[0] - V0[6] * Eux - V0[7] * Evx, By = V0[1] - V0[6] * Euy - V0[7] * Evy;   /* the position at (u, v) = (0, 0) */
    if (Absolute(Bx + V2[6] * Eux + V2[7] * Evx - V2[0]) > 0.75f || Absolute(By + V2[6] * Euy + V2[7] * Evy - V2[1]) > 0.75f) { Miss(SkipShape); return 0; }
    float Left = V0[0], Right = V0[0], Top = V0[1], Bottom = V0[1];
    for (int K = 1; K < 4; K++) {
        if (Corner[K][0] < Left) Left = Corner[K][0];
        if (Corner[K][0] > Right) Right = Corner[K][0];
        if (Corner[K][1] < Top) Top = Corner[K][1];
        if (Corner[K][1] > Bottom) Bottom = Corner[K][1];
    }
    const float Longest = Right - Left > Bottom - Top ? Right - Left : Bottom - Top;
    if (Longest < MinSize * (float)TargetHeight / 1080.0f) { Miss(SkipSmall); return 0; }

    IDirect3DPixelShader9 **const Slot = Mode == 2 ? &ViewShader : &SoftShader;
    if (!*Slot) {
        const HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)(Mode == 2 ? RiotShaderSoftParticleView : RiotShaderSoftParticle), Slot);
        if (FAILED(Hr)) { Log("[softparticles] the pixel shader was refused (0x%08lX); soft particles are off", (unsigned long)Hr); GivenUp = 1; *Slot = NULL; return 0; }
        Log("[softparticles] the pixel shader (%s) was made", Mode == 2 ? "colour view" : "soft");
    }
    const float Width = (float)TargetWidth, Height = (float)TargetHeight;
    const float Constants[4][4] = { { CameraA, CameraB, WorldDepth, 1.0f / (Range * RiotUnitsPerEditor()) },
                                    { (Bx + 0.5f) / Width, (By + 0.5f) / Height, 0.0f, 0.0f }, { Eux / Width, Euy / Height, 0.0f, 0.0f }, { Evx / Width, Evy / Height, 0.0f, 0.0f } };
    if (TotalSoftened == 0)
        Log("[softparticles] the first one (frame %u): %s sprite %.1f x %.1f pixels at (%.0f, %.0f), depth value %.6f = view depth %.0f (%.2f editor units); camera A %g, B %g; range %g editor units; the scene's depth %ux%u",
            Frame, Dest == D3DBLEND_ONE ? "added" : "blended", (double)(Right - Left), (double)(Bottom - Top), (double)Left, (double)Top, (double)V0[2], (double)WorldDepth, (double)(WorldDepth / RiotUnitsPerEditor()),
            (double)CameraA, (double)CameraB, (double)Range, DepthWidth, DepthHeight);

    RiotFlashlightShadowHold(1);   /* the other modules' watchers leave the states alone while this module changes them */
    if (SamplerFrame != Frame + 1) { SamplerFrame = Frame + 1; SetSamplers(Device); }
    OriginalPixel(Device, *Slot);
    SetPixelConstantsRaw(Device, FirstConstant, &Constants[0][0], 4);
    if (StencilTwoPass) OriginalState(Device, D3DRS_STENCILENABLE, FALSE);
    SetTextureRaw(Device, DepthSampler, Depth);
    const HRESULT Hr = OriginalDrawUP(Device, Type, Primitives, Data, Stride);
    SetTextureRaw(Device, DepthSampler, NULL);   /* the depth texture is not left bound: it is the depth buffer too */
    OriginalPixel(Device, GamePixel);
    if (StencilTwoPass) {
        OriginalState(Device, D3DRS_STENCILENABLE, TRUE);
        if (SUCCEEDED(Hr)) {   /* the game's own sprite, for its effect on the stencil only (the depth texture is not bound now) */
            const DWORD Written = State(D3DRS_COLORWRITEENABLE) == 0xFFFFFFFFu ? 15u : State(D3DRS_COLORWRITEENABLE);
            OriginalState(Device, D3DRS_COLORWRITEENABLE, 0);
            OriginalDrawUP(Device, Type, Primitives, Data, Stride);
            OriginalState(Device, D3DRS_COLORWRITEENABLE, Written);
        }
    }
    RiotFlashlightShadowHold(0);
    if (FAILED(Hr)) {
        FailedTotal++;
        if (++Failures >= MostFailures) { GivenUp = 1; Log("[softparticles] %u draws in a row failed (0x%08lX); soft particles are off for this session", Failures, (unsigned long)Hr); }
        return 0;   /* nothing was drawn by a failed call: the game's own call follows */
    }
    Failures = 0;
    Softened[Dest == D3DBLEND_ONE ? 0 : 1]++; ByLight[LightOn].Softened[Dest == D3DBLEND_ONE ? 0 : 1]++;
    TotalSoftened++;
    return 1;
}

static HRESULT STDMETHODCALLTYPE WatchedDrawUP(void *Self, DWORD Type, UINT Primitives, const void *Data, UINT Stride) {
    if (!GivenUp && Data && Type == D3DPT_TRIANGLEFAN && Primitives == 2 && Stride == 32 && !RiotFlashlightShadowBusy() && TrySoft(Self, Type, Primitives, Data, Stride)) return D3D_OK;
    return OriginalDrawUP(Self, Type, Primitives, Data, Stride);
}

static void BeforePresent(void *Device) {
    (void)Device;
    Frame++;
    ChooseCamera();
    { float Pose[6][4]; LightOn = RiotFlashlightShadowSpotPose(Pose) ? 1 : 0; ByLight[LightOn].Frames++; }
    if (LinesWritten < MostLines && (Frame % 600) == 0) {
        LinesWritten++;
        Log("[softparticles] frame %u: %u softened so far (%u added, %u blended in this window), of %u candidate sprites; left alone: %u small (under %g pixels), %u with the depth test off, %u with a pixel shader set, %u in another vertex format, "
            "%u with other texture stages, %u with stencil on, %u without a camera, %u without a depth texture of the target's size, %u not flat quads; %u draws failed in all",
            Frame, TotalSoftened, Softened[0], Softened[1], Candidates, Skipped[SkipSmall], (double)MinSize, Skipped[SkipNoDepthTest], Skipped[SkipPixelShader], Skipped[SkipFormat], Skipped[SkipStages], Skipped[SkipStencil], Skipped[SkipCamera],
            Skipped[SkipDepth], Skipped[SkipShape], FailedTotal);
        for (int L = 1; L >= 0; L--)   /* 0.6.69a */
            Log("[softparticles]   flashlight %s: %u frames, %u candidate sprites, %u added, %u blended; left alone: %u small, %u with the depth test off, %u with a pixel shader set, %u in another vertex format, %u with other texture stages, %u with stencil on, %u without a camera, %u without a depth texture, %u not flat quads",
                L ? "on" : "off", ByLight[L].Frames, ByLight[L].Candidates, ByLight[L].Softened[0], ByLight[L].Softened[1], ByLight[L].Skipped[SkipSmall], ByLight[L].Skipped[SkipNoDepthTest], ByLight[L].Skipped[SkipPixelShader],
                ByLight[L].Skipped[SkipFormat], ByLight[L].Skipped[SkipStages], ByLight[L].Skipped[SkipStencil], ByLight[L].Skipped[SkipCamera], ByLight[L].Skipped[SkipDepth], ByLight[L].Skipped[SkipShape]);
        Log("[softparticles]   stage setups of the sprites that got past the earlier tests in this window: stage 1 off %u, ADD current + diffuse %u, ADD current + current %u", KindSeen[1], KindSeen[2], KindSeen[3]);
        memset(KindSeen, 0, sizeof KindSeen);
        memset(ByLight, 0, sizeof ByLight);
        WhyLines[1] = 0;   /* 0.6.69a: the first few sprites left alone for the depth test are written again in each window, to see their states with the flashlight on and off */
        Candidates = 0;
        Softened[0] = Softened[1] = 0;
        memset(Skipped, 0, sizeof Skipped);
    }
}

static int Hook(DWORD *Vtable, int Slot, void *Ours, void *Original) {
    *(DWORD *)Original = Vtable[Slot];
    const DWORD New = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &New, 4);
}

static void Created(void *Device, HWND Window) {
    (void)Window;
    if (!Device || OriginalDrawUP) return;
    memset(States, 0xFF, sizeof States);
    memset(Stages, 0xFF, sizeof Stages);
    DWORD *const Vtable = *(DWORD **)Device;
    SetTextureRaw = (TextureFunctionType)(size_t)Vtable[SlotSetTexture];
    SetPixelConstantsRaw = (ConstantsFunctionType)(size_t)Vtable[SlotSetPixelShaderConstantF];
    SetSamplerRaw = (SamplerFunctionType)(size_t)Vtable[SlotSetSamplerState];
    if (!Hook(Vtable, SlotSetRenderTarget, (void *)WatchedTarget, &OriginalTarget) || !Hook(Vtable, SlotSetRenderState, (void *)WatchedState, &OriginalState) ||
        !Hook(Vtable, SlotSetTextureStageState, (void *)WatchedStage, &OriginalStage) || !Hook(Vtable, SlotSetVertexShaderConstantF, (void *)WatchedConstants, &OriginalConstants) ||
        !Hook(Vtable, SlotSetFVF, (void *)WatchedFvf, &OriginalFvf) || !Hook(Vtable, SlotSetVertexDeclaration, (void *)WatchedDeclaration, &OriginalDeclaration) ||
        !Hook(Vtable, SlotSetPixelShader, (void *)WatchedPixel, &OriginalPixel) || !Hook(Vtable, SlotSetTexture, (void *)WatchedTexture, &OriginalTexture) || !Hook(Vtable, SlotDrawPrimitiveUP, (void *)WatchedDrawUP, &OriginalDrawUP)) {
        Log("[softparticles] the device's states or its sprite draw could not be watched; soft particles are off");
        GivenUp = 1;
    }
}

void RiotSoftParticlesApply(void) {
    if (CurrentGame == GameUnknown) return;
    Mode = IniInt("Particles", "SoftParticles", 0);
    if (Mode < 1) return;
    if (Mode > 2) Mode = 2;
    Range = IniFloat("Particles", "SoftParticlesRange", 2.0f);
    MinSize = IniFloat("Particles", "SoftParticlesMinSize", 40.0f);
    if (!(Range >= 0.01f)) { Log("[softparticles] fSoftParticlesRange %g is under 0.01; 0.01 is used", (double)Range); Range = 0.01f; }
    if (!(MinSize >= 0.0f)) { Log("[softparticles] fSoftParticlesMinSize %g is under 0; 0 is used", (double)MinSize); MinSize = 0.0f; }
    RiotLiveRegister("Soft particles", "Range (editor units)", "Particles", "fSoftParticlesRange", &Range, 0.01f, 20.0f, 2.0f);   /* 0.6.61a: live in the window */
    RiotLiveRegister("Soft particles", "Smallest sprite (pixels at 1080 lines)", "Particles", "fSoftParticlesMinSize", &MinSize, 0.0f, 400.0f, 40.0f);
    static const RiotDeviceHooks Hooks = { .Created = Created, .BeforePresent = BeforePresent };
    const int Watched = RiotDeviceWatch(&Hooks), Depth = RiotDepthRequire();
    Log("Soft particles ([Particles] iSoftParticles %d%s): range %g editor units, sprites of %g pixels or more (at 1080 lines): %s", Mode, Mode == 2 ? ", the softness shown as colour" : "", (double)Range, (double)MinSize,
        Watched && Depth ? "ok" : "NOT in place (the device or the depth texture could not be had)");
}
