/*
 * RiotAmbientOcclusion - ambient occlusion from the scene's depth (0.6.58d)
 *
 * [AdvancedVideo] fAmbientOcclusion darkens the corners and creases of the finished scene where the geometry near a point shades it from the ambient light, the way a
 * crease between a wall and the floor is darker than the wall. The game draws no such thing; this is a pass of ours over the scene, run from RiotVolumeFog.c's pass
 * (where the scene is finished and the interface is not drawn yet) with the scene's depth as an INTZ texture (RiotDepth.c).
 *
 * What it does, per pixel of a target of half the size (Tools/MakeAO.py writes the shader and tells the steps): the view-space position of the depth under the pixel and the normal of
 * the surface there (from the depth of the neighbours), then 10 samples of the depth on a disc of the screen, turned by an angle that changes from pixel to pixel; each sample's
 * position gives max(0, V.N - bias) / (V.V + eps) (Alchemy AO) and the sum is the occlusion. The visibility, 1 minus the occlusion, is multiplied into the scene (blend factors
 * zero and source colour) through a 3 x 3 tent filter, which averages the pattern of the turned angles away.
 *
 * What it cannot do, and says plainly: it is a post-process, so it darkens lit surfaces as well as unlit ones (there is no separate ambient light to darken); what is not in the depth
 * (glass, sprites, hair that the game draws without writing depth) causes no occlusion and is darkened by the occlusion behind it; and the filter does not look at the depth, so a
 * faint halo can show on the far side of an edge. Radius is in metres of the world (4096 game units to the metre: measured for the shadow bias, not for this).
 *
 * The shader was run through a simulator of the pixel-shader instructions on a synthetic scene (a floor, a wall and a box) to check its arithmetic; it has not been run on a GPU.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotLive.h"
#include "RiotDiagnostics.h"
#include "RiotAmbientOcclusion.h"
#include "RiotPixelShaderData.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct { float X, Y, Z, Rhw, U, V; } Vertex;
enum { MostSamples = 10, ShortSamples = 6 };

static float Intensity, Radius = 0.5f, AngleBias = 0.15f;
static float Smoothing = 2.0f;   /* 0.6.61e: [AdvancedVideo] fAmbientOcclusionSmoothing: how many times the depth-aware blur runs (1 = as before; each further run takes taps twice as far apart than the last one) */
static int GivenUp, ViewOnly;
static unsigned Divisor = 2;   /* 0.6.58l: [AdvancedVideo] iAmbientOcclusionResolution: the scene's size divided by this for the occlusion: 1 full, 2 half (the start), 4 quarter */
static unsigned Samples, Draws;
static IDirect3DPixelShader9 *AoShader, *FilterShader, *BlurShader, *CompositeShader;   /* 0.6.58j: the blur and the composite look at the depth; FilterShader (the plain 3 x 3 tent) is the fall-back */
static IDirect3DPixelShader9 *DepthViewShader;   /* 0.6.66e: the flashlight map's viewer, used on the scene's depth by [Debug] iAmbientOcclusionView = 2 */
static IDirect3DTexture9 *Target, *Second;
static IDirect3DSurface9 *TargetSurface, *SecondSurface;
static unsigned TargetWidth, TargetHeight;
static D3DFORMAT TargetFormat;

void RiotAmbientOcclusionApply(void) {
    if (CurrentGame == GameUnknown) return;
    Intensity = IniFloat("AdvancedVideo", "AmbientOcclusion", 0.0f);
    if (!(Intensity > 0.0f)) Intensity = 0.0f;
    if (Intensity > 3.0f) Intensity = 3.0f;
    ViewOnly = IniInt("Debug", "AmbientOcclusionView", 0);   /* 0.6.58h: a test view of the visibility alone; 0.6.66e: 2 shows the depth texture instead */
    if (ViewOnly < 0) ViewOnly = 0;
    Radius = IniFloat("AdvancedVideo", "AmbientOcclusionRadius", 0.5f);
    if (!(Radius >= 0.1f)) Radius = 0.1f;
    if (Radius > 5.0f) Radius = 5.0f;
    AngleBias = IniFloat("AdvancedVideo", "AmbientOcclusionBias", 0.15f);   /* 0.6.58i */
    if (!(AngleBias >= 0.0f)) AngleBias = 0.0f;
    if (AngleBias > 0.5f) AngleBias = 0.5f;
    Smoothing = IniFloat("AdvancedVideo", "AmbientOcclusionSmoothing", 2.0f);   /* 0.6.61e */
    if (!(Smoothing >= 1.0f)) Smoothing = 1.0f;
    if (Smoothing > 4.0f) Smoothing = 4.0f;
    if (Intensity > 0.0f) {   /* 0.6.61a: the window can change them while the game runs (it can not turn the effect on when the file has it off: the depth texture is asked for at start-up) */
        RiotLiveRegister("Ambient occlusion", "Intensity", "AdvancedVideo", "fAmbientOcclusion", &Intensity, 0.0f, 3.0f, 0.0f);
        RiotLiveRegister("Ambient occlusion", "Radius (metres)", "AdvancedVideo", "fAmbientOcclusionRadius", &Radius, 0.1f, 5.0f, 0.5f);
        RiotLiveRegister("Ambient occlusion", "Angle threshold (sine)", "AdvancedVideo", "fAmbientOcclusionBias", &AngleBias, 0.0f, 0.5f, 0.15f);
        RiotLiveRegister("Ambient occlusion", "Smoothing (blur runs, 1 to 4)", "AdvancedVideo", "fAmbientOcclusionSmoothing", &Smoothing, 1.0f, 4.0f, 2.0f);   /* 0.6.61e */
        RiotLiveRegisterSwitch("Ambient occlusion", "Show the occlusion alone (white = nothing shades, darker = shaded)", "Debug", "iAmbientOcclusionView", &ViewOnly, 0);   /* 0.6.61c */
    }
    const int Wanted = IniInt("AdvancedVideo", "AmbientOcclusionResolution", 2);   /* 0.6.58l */
    Divisor = Wanted == 1 ? 1 : Wanted == 4 ? 4 : 2;
    if (Intensity > 0.0f && Wanted != 1 && Wanted != 2 && Wanted != 4) Log("[ao] iAmbientOcclusionResolution %d is not 1, 2 or 4: 2 (half size) is used", Wanted);
    if (Intensity > 0.0f) Log("[ao] [AdvancedVideo] AmbientOcclusion=%g, AmbientOcclusionRadius=%g m, AmbientOcclusionResolution=%u (%s): ambient occlusion from the scene's depth, filtered and multiplied into the scene before the interface", (double)Intensity, (double)Radius, Divisor, Divisor == 1 ? "full size" : Divisor == 2 ? "half size" : "quarter size");
}

int RiotAmbientOcclusionOn(void) { return Intensity > 0.0f && !GivenUp; }

void RiotAmbientOcclusionRelease(void) {
    if (SecondSurface) IDirect3DSurface9_Release(SecondSurface);
    if (Second) IDirect3DTexture9_Release(Second);
    if (TargetSurface) IDirect3DSurface9_Release(TargetSurface);
    if (Target) IDirect3DTexture9_Release(Target);
    SecondSurface = NULL; Second = NULL; TargetSurface = NULL; Target = NULL; TargetWidth = TargetHeight = 0;
}

static void GiveUp(const char *Why, HRESULT Hr) {
    GivenUp = 1;
    Log("[ao] %s (0x%08lX): no ambient occlusion this session", Why, (unsigned long)Hr);
}

/* 0.6.58f: Direct3D refused the whole shader in 0.6.58d and e (0x8876086C). When it does, the pieces are tried one by one and the log says which were accepted: the first refused one is
 * the part the driver dislikes (Tools/MakeAO.py says what each ends with). */
static void TryProbes(IDirect3DDevice9 *Device) {
    static const struct { const char *What; const unsigned long *Code; unsigned Dwords; } Probes[] = {
        { "position of the pixel", RiotShaderAmbientOcclusionProbe1, 0 }, { "+ the four neighbours", RiotShaderAmbientOcclusionProbe2, 0 },
        { "+ choosing the neighbours", RiotShaderAmbientOcclusionProbe3, 0 }, { "+ the cross product", RiotShaderAmbientOcclusionProbe4, 0 },
        { "+ making it a unit vector", RiotShaderAmbientOcclusionProbe5, 0 }, { "+ facing the camera", RiotShaderAmbientOcclusionProbe6, 0 },
        { "+ the angle and radius", RiotShaderAmbientOcclusionProbe7, 0 }, { "+ 1 sample", RiotShaderAmbientOcclusionProbe8, 0 }, { "+ 3 samples", RiotShaderAmbientOcclusionProbe9, 0 },
    };
    for (unsigned I = 0; I < sizeof Probes / sizeof Probes[0]; I++) {
        IDirect3DPixelShader9 *Probe = NULL;
        const HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)Probes[I].Code, &Probe);
        Log("[ao] probe %u (%s): %s (0x%08lX)", I + 1, Probes[I].What, SUCCEEDED(Hr) ? "accepted" : "REFUSED", (unsigned long)Hr);
        if (Probe) IDirect3DPixelShader9_Release(Probe);
    }
}

static int MakeShaders(IDirect3DDevice9 *Device) {
    HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderAmbientOcclusion, &AoShader);
    Samples = MostSamples;
    if (FAILED(Hr)) {
        Log("[ao] the 10-sample shader (%u dwords) is refused (0x%08lX); trying the 6-sample one", RiotShaderAmbientOcclusionDwords, (unsigned long)Hr);
        Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderAmbientOcclusionShort, &AoShader);
        Samples = ShortSamples;
    }
    if (FAILED(Hr)) { AoShader = NULL; TryProbes(Device); GiveUp("the 6-sample shader is refused too", Hr); return 0; }
    Log("[ao] shader made: %u samples", Samples);
    Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderBeamBlur, &FilterShader);
    if (FAILED(Hr)) {
        Log("[ao] the filter shader is refused (0x%08lX); trying the plain copy", (unsigned long)Hr);
        Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderBeamCopy, &FilterShader);
    }
    if (FAILED(Hr)) { FilterShader = NULL; GiveUp("the copy shader is refused too", Hr); return 0; }
    {   /* 0.6.58j: the filters that look at the depth; either refused means the plain filter above is used */
        const HRESULT HrBlur = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderAmbientOcclusionBlur, &BlurShader);
        const HRESULT HrComposite = SUCCEEDED(HrBlur) ? IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderAmbientOcclusionComposite, &CompositeShader) : HrBlur;
        if (FAILED(HrBlur) || FAILED(HrComposite)) {
            Log("[ao] the depth-aware filter shaders are refused (blur 0x%08lX, composite 0x%08lX): the plain 3 x 3 filter is used", (unsigned long)HrBlur, (unsigned long)HrComposite);
            if (BlurShader) { IDirect3DPixelShader9_Release(BlurShader); BlurShader = NULL; }
            if (CompositeShader) { IDirect3DPixelShader9_Release(CompositeShader); CompositeShader = NULL; }
        } else Log("[ao] depth-aware filter shaders made (blur %u dwords, composite %u dwords)", RiotShaderAmbientOcclusionBlurDwords, RiotShaderAmbientOcclusionCompositeDwords);
    }
    return 1;
}

HRESULT RiotAmbientOcclusionDraw(IDirect3DDevice9 *Device, IDirect3DTexture9 *Depth, IDirect3DSurface9 *Scene, unsigned Width, unsigned Height, float A, float B, float Sx, float Sy) {
    if (!RiotAmbientOcclusionOn() || !Device || !Depth || !Scene) return D3D_OK;
    if (!AoShader && !MakeShaders(Device)) return D3D_OK;
    const unsigned HalfWidth = (Width + Divisor - 1) / Divisor, HalfHeight = (Height + Divisor - 1) / Divisor;   /* "Half" below is the occlusion's size, whatever the divisor */
    if (!Target || TargetWidth != HalfWidth || TargetHeight != HalfHeight) {
        RiotAmbientOcclusionRelease();
        static const D3DFORMAT Formats[2] = { D3DFMT_A16B16G16R16F, D3DFMT_A8R8G8B8 };
        HRESULT Hr = D3DERR_INVALIDCALL;
        for (int F = 0; F < 2 && FAILED(Hr); F++) {
            Hr = IDirect3DDevice9_CreateTexture(Device, HalfWidth, HalfHeight, 1, D3DUSAGE_RENDERTARGET, Formats[F], D3DPOOL_DEFAULT, &Target, NULL);
            if (SUCCEEDED(Hr)) TargetFormat = Formats[F];
        }
        if (SUCCEEDED(Hr)) Hr = IDirect3DTexture9_GetSurfaceLevel(Target, 0, &TargetSurface);
        if (SUCCEEDED(Hr) && CompositeShader) {   /* the blur's second picture, in the same format */
            Hr = IDirect3DDevice9_CreateTexture(Device, HalfWidth, HalfHeight, 1, D3DUSAGE_RENDERTARGET, TargetFormat, D3DPOOL_DEFAULT, &Second, NULL);
            if (SUCCEEDED(Hr)) Hr = IDirect3DTexture9_GetSurfaceLevel(Second, 0, &SecondSurface);
        }
        if (FAILED(Hr)) { RiotAmbientOcclusionRelease(); GiveUp("the half-size target could not be made", Hr); return D3D_OK; }
        TargetWidth = HalfWidth; TargetHeight = HalfHeight;
        Log("[ao] target 1/%u size: %ux%u, format %s", Divisor, HalfWidth, HalfHeight, TargetFormat == D3DFMT_A16B16G16R16F ? "16-bit float" : "8-bit");
    }

    /* 0.6.66f: the shader works in The Suffering's scale whatever the game: its normal is divided by the length of a cross product floored at 1 (squared length 1, game units), which in Ties That Bind's
     * units (a room 10 across) is far above the real length, so the normal was never a unit vector and nothing was ever occluded (a numpy copy of the shader gave 1.000 everywhere with Ties That Bind's
     * numbers and the right occlusion with the same scene 2048 times larger). The depth is read with B scaled up by 2048 / the game's units per editor unit and the radius is the 4096 a metre. */
    B *= 2048.0f / RiotUnitsPerEditor();
    const float R = Radius * 4096.0f;
    const float W = (float)Width, H = (float)Height;
    /* c0 to c6 as the head of Tools/MakeAO.py says; the offsets of c7 on are the ones MakeAO.py wrote into the shader's comment, regenerated here from the same formula */
    float C[7 + MostSamples][4];
    memset(C, 0, sizeof C);
    const float Golden = 2.39996323f;
    C[0][0] = A; C[0][1] = B; C[0][3] = 1.0f;
    C[1][0] = 2.0f / Sx; C[1][1] = -2.0f / Sy; C[1][2] = -1.0f / Sx; C[1][3] = 1.0f / Sy;
    C[2][0] = 1.0f / W; C[2][1] = 1.0f / H; C[2][2] = AngleBias;
    C[3][0] = 0.5f * Sy * R; C[3][1] = Sx / Sy;   /* tex-x offset for a tex-y one of the same length in the world: 0.6.58i, it was H / W, right only when the pixels are square in view space */ C[3][2] = 0.03f; C[3][3] = Divisor == 1 ? 0.0f : 0.5f;   /* 0.6.58l: at full size a pixel's centre is a texel's centre; otherwise it is on an edge and the read goes to the first texel of the block */
    C[4][0] = R; C[4][1] = 0.01f * R * R; C[4][2] = 4.0f * R; C[4][3] = 0.25f;
    C[5][0] = (float)HalfWidth * 0.7548776662f; C[5][1] = (float)HalfHeight * 0.5698402910f; C[5][2] = (float)HalfWidth * 0.5698402910f; C[5][3] = (float)HalfHeight * 0.7548776662f;
    C[6][0] = Intensity * R * 2.0f / (float)Samples; C[6][1] = 1.0e-4f; C[6][2] = 2.0f / H; C[6][3] = A + B / 5.0e6f;
    for (unsigned I = 0; I < Samples; I++) {
        const float Distance = sqrtf(((float)I + 0.5f) / (float)Samples), Angle = (float)I * Golden;
        C[7 + I][0] = Distance * cosf(Angle); C[7 + I][1] = Distance * sinf(Angle);
    }
    const float HalfRight = (float)HalfWidth - 0.5f, HalfBottom = (float)HalfHeight - 0.5f;
    const Vertex Small[4] = { { -0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f }, { HalfRight, -0.5f, 0.0f, 1.0f, 1.0f, 0.0f },
                              { -0.5f, HalfBottom, 0.0f, 1.0f, 0.0f, 1.0f }, { HalfRight, HalfBottom, 0.0f, 1.0f, 1.0f, 1.0f } };
    const float Right = W - 0.5f, Bottom = H - 0.5f;
    const Vertex Full[4] = { { -0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f }, { Right, -0.5f, 0.0f, 1.0f, 1.0f, 0.0f },
                             { -0.5f, Bottom, 0.0f, 1.0f, 0.0f, 1.0f }, { Right, Bottom, 0.0f, 1.0f, 1.0f, 1.0f } };

    /* 1: the visibility into the half-size target */
    RiotCrashStep = "ao: SetRenderTarget(half-size target)";
    HRESULT Hr = IDirect3DDevice9_SetRenderTarget(Device, 0, TargetSurface);
    if (SUCCEEDED(Hr)) {
        RiotCrashStep = "ao: draw into the half-size target";
        IDirect3DDevice9_SetPixelShader(Device, AoShader);
        IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Depth);
        IDirect3DDevice9_SetTexture(Device, 1, NULL);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, &C[0][0], (UINT)(7 + Samples));
        Hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Small, sizeof(Vertex));
    }
    /* 2: the filters. 0.6.58j: a blur that looks at the depth, once along x and once along y, in half size, then an upsample into the scene that only mixes the half-size pixels on the pixel's own
     * surface (Tools/MakeAO.py, BlurBuild and CompositeBuild). If those shaders are refused, the plain 3 x 3 filter of 0.6.58d goes straight from the first target into the scene. */
    const int Deep = BlurShader && CompositeShader && SecondSurface;
    const float Kd = 20.0f, DepthCap = A + B / 5.0e6f, HalfX = Divisor == 1 ? 0.0f : 0.5f / W, HalfY = Divisor == 1 ? 0.0f : 0.5f / H;   /* a neighbour whose depth differs by 1/20 of the pixel's counts for nothing */
    if (SUCCEEDED(Hr) && Deep) {
        const float B0[4] = { A, B, 0.0f, 1.0f }, B2[4] = { HalfX, HalfY, DepthCap, Kd }, B3[4] = { 6.0f / 16.0f, 4.0f / 16.0f, 1.0f / 16.0f, 0.0f };
        IDirect3DDevice9_SetPixelShader(Device, BlurShader);
        IDirect3DDevice9_SetSamplerState(Device, 1, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        IDirect3DDevice9_SetSamplerState(Device, 1, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        IDirect3DDevice9_SetSamplerState(Device, 1, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        IDirect3DDevice9_SetSamplerState(Device, 1, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Depth);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, B0, 1);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, B2, 1);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, B3, 1);
        /* 0.6.61e: each run is along x (Target into Second) and along y (Second into Target), so the result is always in Target. From the second run on, the taps are twice as far apart as in the run
         * before (1, 2, 4, 8 half-size pixels): the pattern of the turned angles is a fine one, so a wider blur takes it out, and the depth term still keeps the edges. */
        const int Runs = (int)(Smoothing + 0.5f);
        for (int Pass = 0; Pass < 2 * Runs && SUCCEEDED(Hr); Pass++) {
            const float Step = (float)(1 << (Pass / 2));
            const float B1[4] = { Pass % 2 == 0 ? Step / (float)HalfWidth : 0.0f, Pass % 2 == 1 ? Step / (float)HalfHeight : 0.0f, 0.0f, 0.0f };
            RiotCrashStep = Pass % 2 == 0 ? "ao: blur along x" : "ao: blur along y";
            IDirect3DDevice9_SetTexture(Device, 1, NULL);
            IDirect3DDevice9_SetRenderTarget(Device, 0, Pass % 2 == 0 ? SecondSurface : TargetSurface);
            IDirect3DDevice9_SetTexture(Device, 1, (IDirect3DBaseTexture9 *)(Pass % 2 == 0 ? Target : Second));
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, B1, 1);
            Hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Small, sizeof(Vertex));
        }
    }
    RiotCrashStep = "ao: SetRenderTarget(scene)";
    IDirect3DDevice9_SetRenderTarget(Device, 0, Scene);
    if (SUCCEEDED(Hr)) {
        IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, ViewOnly ? FALSE : TRUE);   /* the test view writes the visibility itself */
        IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_ZERO);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);   /* scene x visibility */
        IDirect3DDevice9_SetRenderState(Device, D3DRS_BLENDOP, D3DBLENDOP_ADD);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0x7);
        if (ViewOnly >= 2 && !DepthViewShader) IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderDepthView, &DepthViewShader);
        if (ViewOnly >= 2 && DepthViewShader) {   /* 0.6.66e: what the depth texture holds: 1 - depth as grey (dark = far), magenta where it holds nothing (depth 1 or more than about 1500 units away) */
            const float V0[4] = { 1.0f, 0.9999999f, 0.0f, 0.0f }, V1[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
            RiotCrashStep = "ao: depth view into the scene";
            IDirect3DDevice9_SetPixelShader(Device, DepthViewShader);
            IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Depth);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, V0, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, V1, 1);
        } else if (Deep) {
            const float C0[4] = { A, B, 0.0f, 1.0f }, C1[4] = { (float)HalfWidth, (float)HalfHeight, 1.0f / (float)HalfWidth, 1.0f / (float)HalfHeight };
            const float C2[4] = { HalfX, HalfY, DepthCap, Kd }, C3[4] = { 0.02f, 0.5f, 0.0f, 0.0f };
            RiotCrashStep = "ao: composite into the scene";
            IDirect3DDevice9_SetPixelShader(Device, CompositeShader);
            IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Depth);
            IDirect3DDevice9_SetTexture(Device, 1, (IDirect3DBaseTexture9 *)Target);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, C0, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, C1, 1);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, C2, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, C3, 1);
        } else {
            const float Dx = 1.0f / (float)HalfWidth, Dy = 1.0f / (float)HalfHeight;
            const float K0[4] = { Dx, 0.0f, 0.0f, 0.0f }, K1[4] = { -Dx, 0.0f, 0.0f, 0.0f }, K2[4] = { 0.0f, Dy, 0.0f, 0.0f }, K3[4] = { 0.0f, -Dy, 0.0f, 0.0f };
            const float K4[4] = { Dx, Dy, 0.0f, 0.0f }, K5[4] = { -Dx, Dy, 0.0f, 0.0f }, K6[4] = { Dx, -Dy, 0.0f, 0.0f }, K7[4] = { -Dx, -Dy, 0.0f, 0.0f };
            const float K8[4] = { 1.0f / 16.0f, 2.0f / 16.0f, 4.0f / 16.0f, 0.0f }, K9[4] = { 1.0f, 1.0f, 1.0f, 1.0f }, K10[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            RiotCrashStep = "ao: plain filter into the scene";
            IDirect3DDevice9_SetPixelShader(Device, FilterShader);
            IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Target);
            IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
            IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, K0, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, K1, 1);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, K2, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, K3, 1);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 4, K4, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 5, K5, 1);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 6, K6, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 7, K7, 1);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 8, K8, 1); IDirect3DDevice9_SetPixelShaderConstantF(Device, 9, K9, 1);
            IDirect3DDevice9_SetPixelShaderConstantF(Device, 10, K10, 1);
        }
        Hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Full, sizeof(Vertex));
    }
    /* the states the pass keeps for what follows */
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetTexture(Device, 0, NULL);
    IDirect3DDevice9_SetTexture(Device, 1, NULL);
    RiotCrashStep = NULL;
    if (SUCCEEDED(Hr)) {
        Draws++;
        if (Draws == 1 || Draws == 600)
            Log("[ao] pass %u: %ux%u, radius %g m (%g units), angle bias %g, intensity %g%s, %u samples, %s filter (%d runs), A %g, B %g, sx %g, sy %g", Draws, Width, Height, (double)Radius, (double)R, (double)AngleBias, (double)Intensity, ViewOnly ? " (test view: only the occlusion is shown)" : "", Samples, Deep ? "depth-aware" : "plain", (int)(Smoothing + 0.5f), (double)A, (double)B, (double)Sx, (double)Sy);
    } else GiveUp("a draw failed", Hr);
    return D3D_OK;
}
