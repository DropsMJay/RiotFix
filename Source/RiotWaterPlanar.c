/*
 * RiotWaterPlanar - the water's reflection by drawing the scene again, mirrored (0.6.62q). See RiotWaterPlanar.h.
 *
 * 0.6.62t: the mirrored draw is made at once, right after the game's own draw. 0.6.62q to s recorded the draws and replayed them at the water draw: the video of 0.6.62s showed the
 * mirrored scene shattered into different polygons every frame with the camera still, and the game's draws read dynamic buffers (the shadow map's log says "dynamic buffers among them:
 * 85 vertex, 85 index"; its mode 3 draws at once for that reason), which hold the last draws' data by the time of the water. The plane is the one the last water draw found (the
 * camera's motion since then is the error: one frame's).
 *
 * What is fact and what is not (nothing here has been seen right on a GPU yet): the matrix of the mirrored scene follows from the plane and the projection (Tools/ notes in the changelog),
 * the clip plane's constant term goes through clip z (z = A w + B, B being the constant), and the compose shader is Tools/Shaders/WaterPlanar.psh.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotWaterPlanar.h"
#include "RiotDevice.h"
#include "RiotDepth.h"
#include "RiotFlashlightShadow.h"
#include "RiotPixelShaderData.h"
#define COBJMACROS
#include <d3d9.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { ShaderTable = 4096, KeepRecording = 45 };
#define Metre RiotUnitsPerEditor()
static const float Softness = 0.01f;

static struct { void *Shader; int Plain; } Plain[ShaderTable];

static IDirect3DTexture9 *Target;
static IDirect3DSurface9 *TargetSurface, *TargetDepth;
static UINT TargetWidth, TargetHeight;
static D3DFORMAT TargetFormat;
static IDirect3DStateBlock9 *Saved;
static int PlaneValid;
static unsigned PlaneFrame, ClearedFrame = 0xFFFFFFFFu, MirroredThisFrame, MirroredDraws, MirroredFrames;
static unsigned AFrame;
static void *MainSurface;   /* the render target of the water draws; only compared, never used */
static unsigned Offered, WrongSurface;
static D3DSURFACE_DESC MainDesc;
static struct { void *Surface; int Same; } Seen[16];
static unsigned SeenCount, SurfacesLogged;

/* 0.6.62s: a render target other than the pointer the water goes to still counts when it has the same size and format (the log of 0.6.62r: 13504 of 13508 draws were turned away by the pointer alone). Asked once per surface. */
static int SameShape(IDirect3DSurface9 *Surface) {
    for (unsigned I = 0; I < SeenCount; I++) if (Seen[I].Surface == Surface) return Seen[I].Same;
    D3DSURFACE_DESC Desc;
    int Same = 0;
    if (SUCCEEDED(IDirect3DSurface9_GetDesc(Surface, &Desc))) {
        Same = Desc.Width == MainDesc.Width && Desc.Height == MainDesc.Height && Desc.Format == MainDesc.Format;
        if (SurfacesLogged < 10) { SurfacesLogged++; Log("[waterplanar] a draw goes to surface %p (%ux%u, format %u, usage 0x%X): %s the water's target %p (%ux%u, format %u)", (void *)Surface, Desc.Width, Desc.Height, (unsigned)Desc.Format, (unsigned)Desc.Usage, Same ? "same shape as" : "not the shape of", MainSurface, MainDesc.Width, MainDesc.Height, (unsigned)MainDesc.Format); }
    }
    if (SeenCount < 16) { Seen[SeenCount].Surface = Surface; Seen[SeenCount].Same = Same; SeenCount++; }
    return Same;
}
static IDirect3DPixelShader9 *Shader;
static IDirect3DVertexShader9 *Vertex;
static int GivenUp, BuiltThisFrame, BuiltOk;
static float PlaneNormal[3], PlaneHeight;
static unsigned FramesSinceWater = 1000, Frame, Built, SkippedPlane, SkippedPlain, SkippedProjection, ClipFailed, DrawFailed;
static double MillisecondsRecording, MillisecondsBuilding;
static unsigned FramesBuilt;
static LARGE_INTEGER Frequency;

static double Now(void) { LARGE_INTEGER T; QueryPerformanceCounter(&T); return (double)T.QuadPart * 1000.0 / (double)Frequency.QuadPart; }

/* ================================================================ Which vertex shaders start with a plain transform */
static int OperandsOf(DWORD Opcode) {   /* the number of operand tokens of a vs_1_1 instruction; -1 when it is not one this knows */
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

void RiotWaterPlanarNoteVertexShader(void *Shader_, const unsigned long *Code) {
    if (!Shader_ || !Code) return;
    int IsPlain = 0;
    if ((Code[0] & 0xFFFF0000u) == 0xFFFE0000u && ((Code[0] >> 8) & 0xFF) == 1) {
        const DWORD *T = (const DWORD *)Code + 1;
        for (int Guard = 0; Guard < 800; Guard++) {
            const DWORD Opcode = *T & 0xFFFF;
            if (Opcode == 0xFFFF) break;
            if (Opcode == 0xFFFE) { T += 1 + ((*T >> 16) & 0x7FFF); continue; }
            const int Arguments = OperandsOf(Opcode);
            if (Arguments < 0) break;
            if (Opcode == 20 && RegisterType(T[1]) == 0 && RegisterNumber(T[1]) == 0 && RegisterType(T[2]) == 1 && RegisterNumber(T[2]) == 0 &&
                RegisterType(T[3]) == 2 && RegisterNumber(T[3]) == 0 && !((T[3] >> 13) & 1)) { IsPlain = 1; break; }   /* m4x4 r0, v0, c0 (no relative addressing) */
            T += 1 + Arguments;
        }
    }
    unsigned Slot = (unsigned)(((size_t)Shader_ >> 4) * 2654435761u) & (ShaderTable - 1);
    for (unsigned Tries = 0; Tries < ShaderTable; Tries++, Slot = (Slot + 1) & (ShaderTable - 1))
        if (!Plain[Slot].Shader || Plain[Slot].Shader == Shader_) { Plain[Slot].Shader = Shader_; Plain[Slot].Plain = IsPlain; return; }
}
static int IsPlainShader(void *Shader_) {
    unsigned Slot = (unsigned)(((size_t)Shader_ >> 4) * 2654435761u) & (ShaderTable - 1);
    for (unsigned Tries = 0; Tries < ShaderTable; Tries++, Slot = (Slot + 1) & (ShaderTable - 1)) {
        if (!Plain[Slot].Shader) return 0;
        if (Plain[Slot].Shader == Shader_) return Plain[Slot].Plain;
    }
    return 0;
}

/* ================================================================ Device */
static void ReleaseTargets(void) {
    if (Saved) { IDirect3DStateBlock9_Release(Saved); Saved = NULL; }
    if (TargetDepth) { IDirect3DSurface9_Release(TargetDepth); TargetDepth = NULL; }
    if (TargetSurface) { IDirect3DSurface9_Release(TargetSurface); TargetSurface = NULL; }
    if (Target) { IDirect3DTexture9_Release(Target); Target = NULL; }
    TargetWidth = TargetHeight = 0;
}
static void BeforeReset(void *Device) { (void)Device; ReleaseTargets(); MainSurface = NULL; SeenCount = 0; PlaneValid = 0; }
static void BeforePresent(void *Device) {
    (void)Device;
    Frame++;
    if (MirroredThisFrame) { MirroredFrames++; MirroredDraws += MirroredThisFrame; }
    MirroredThisFrame = 0;
    if (PlaneValid && Frame - PlaneFrame > KeepRecording) PlaneValid = 0;
    if (Frame % 600 == 0 && Built)
        Log("[waterplanar] %u water draws given the mirrored scene so far; %u frames with mirrored draws, %.1f draws and %.2f ms a frame on average (capture, mirrored draw and restore); of %u draws offered, %u into another render target, left out: %u not a plain transform, %u without the game's projection; water of another plane: %u; clip plane refused: %u; draws refused: %u",
            Built, MirroredFrames, MirroredFrames ? (double)MirroredDraws / (double)MirroredFrames : 0.0, MirroredFrames ? MillisecondsBuilding / (double)MirroredFrames : 0.0, Offered, WrongSurface, SkippedPlain, SkippedProjection, SkippedPlane, ClipFailed, DrawFailed);
}

int RiotWaterPlanarRecording(void) { return !GivenUp && PlaneValid; }

void RiotWaterPlanarApply(void) {
    QueryPerformanceFrequency(&Frequency);
    static const RiotDeviceHooks Hooks = { .BeforeReset = BeforeReset, .BeforePresent = BeforePresent };
    Log("Water reflection, planar ([Water] iReflection 4): each opaque draw is drawn again mirrored right after the game's own, into a target of ours, while water was in view in the last %d frames: %s", KeepRecording, RiotDeviceWatch(&Hooks) ? "ok" : "NOT in place");
}

/* ================================================================ The mirrored scene */
static int MakeTargets(IDirect3DDevice9 *Device, const D3DSURFACE_DESC *Desc) {
    if (Target && TargetWidth == Desc->Width && TargetHeight == Desc->Height && TargetFormat == Desc->Format) return 1;
    IDirect3DStateBlock9 *Keep = Saved; Saved = NULL;
    ReleaseTargets();
    Saved = Keep;
    HRESULT Hr = IDirect3DDevice9_CreateTexture(Device, Desc->Width, Desc->Height, 1, D3DUSAGE_RENDERTARGET, Desc->Format, D3DPOOL_DEFAULT, &Target, NULL);
    if (SUCCEEDED(Hr)) Hr = IDirect3DTexture9_GetSurfaceLevel(Target, 0, &TargetSurface);
    if (SUCCEEDED(Hr)) {
        static const D3DFORMAT Depths[] = { D3DFMT_D24S8, D3DFMT_D24X8, D3DFMT_D16 };
        Hr = D3DERR_INVALIDCALL;
        for (unsigned I = 0; I < 3 && FAILED(Hr); I++) Hr = IDirect3DDevice9_CreateDepthStencilSurface(Device, Desc->Width, Desc->Height, Depths[I], D3DMULTISAMPLE_NONE, 0, TRUE, &TargetDepth, NULL);
    }
    if (FAILED(Hr)) { ReleaseTargets(); GivenUp = 1; Log("[waterplanar] the render target of the mirrored scene could not be made (0x%08lX): no planar reflections this session", (unsigned long)Hr); return 0; }
    TargetWidth = Desc->Width; TargetHeight = Desc->Height; TargetFormat = Desc->Format;
    Log("[waterplanar] render target of the mirrored scene: %ux%u, format %u", TargetWidth, TargetHeight, (unsigned)TargetFormat);
    return 1;
}

static void MirrorRows(const float *Clip, const float *N, float H, float A, float B, float Sx, float Sy, float *Out) {
    const float *const X = Clip, *const Y = Clip + 4, *const W = Clip + 12;
    for (int K = 0; K < 4; K++) {
        const double Px = (double)X[K] / Sx, Py = (double)Y[K] / Sy, Pz = (double)W[K];
        const double S = N[0] * Px + N[1] * Py + N[2] * Pz + (K == 3 ? (double)H : 0.0);   /* n.P + h, as a row over (position, 1) */
        const double Qx = Px - 2.0 * N[0] * S, Qy = Py - 2.0 * N[1] * S, Qz = Pz - 2.0 * N[2] * S;
        Out[K] = (float)(Sx * Qx);
        Out[4 + K] = (float)(Sy * Qy);
        Out[12 + K] = (float)Qz;
        Out[8 + K] = (float)(A * Qz + (K == 3 ? (double)B : 0.0));
    }
}

/* Called right after the game's own draw (the state is still the draw's own). */
void RiotWaterPlanarMirror(void *DevicePointer, unsigned long Type, int Base, unsigned Min, unsigned Vertices, unsigned Start, unsigned Primitives, void *VertexShader, const float Constants[][4], unsigned long Cull, void *Surface) {
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)DevicePointer;
    if (GivenUp || !Device || !VertexShader || !PlaneValid || !Target || !Saved) { if (Device && !GivenUp && PlaneValid && !Saved) IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Saved); return; }
    Offered++;
    if (MainSurface && Surface && Surface != MainSurface && !SameShape((IDirect3DSurface9 *)Surface)) { WrongSurface++; return; }   /* only draws into the target the water is drawn into (learned at the first water draw) */
    if (!IsPlainShader(VertexShader)) { SkippedPlain++; return; }
    float A, B, Sx, Sy;
    if (!RiotWaterProjection(&Constants[0][0], &A, &B, &Sx, &Sy)) { SkippedProjection++; return; }
    const double Began = Now();
    IDirect3DSurface9 *Scene = NULL, *OurDepth = NULL;
    if (FAILED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Scene)) || !Scene) return;
    IDirect3DDevice9_GetDepthStencilSurface(Device, &OurDepth);
    if (FAILED(IDirect3DStateBlock9_Capture(Saved))) { IDirect3DSurface9_Release(Scene); if (OurDepth) IDirect3DSurface9_Release(OurDepth); return; }
    RiotFlashlightShadowHold(1);
    IDirect3DDevice9_SetRenderTarget(Device, 0, TargetSurface);
    IDirect3DDevice9_SetDepthStencilSurface(Device, TargetDepth);
    if (ClearedFrame != Frame) {   /* the first mirrored draw of the frame clears the target (alpha 0, depth 1) */
        ClearedFrame = Frame;
        IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0x00000000, 1.0f, 0);
    }
    const float *const N = PlaneNormal;
    const float H = PlaneHeight;
    /* The plane is kept where n.P' + h <= 0 (the mirror image of "above the water"). In clip coordinates of the mirrored scene, with z = A w + B: n.P' + h = n.x x / Sx + n.y y / Sy + (h / B) z + (n.z - h A / B) w. A user clip plane keeps dot >= 0, so all four are negated. */
    const float Plane[4] = { -N[0] / Sx, -N[1] / Sy, -H / B, -(N[2] - H * A / B) };
    float Rows[16];
    MirrorRows(&Constants[0][0], N, H, A, B, Sx, Sy, Rows);
    IDirect3DDevice9_SetVertexShaderConstantF(Device, 0, Rows, 4);
    DWORD Culling = Cull == 0xFFFFFFFFu ? D3DCULL_CCW : (DWORD)Cull;
    if (Culling == D3DCULL_CW) Culling = D3DCULL_CCW; else if (Culling == D3DCULL_CCW) Culling = D3DCULL_CW;
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, Culling);
    if (FAILED(IDirect3DDevice9_SetClipPlane(Device, 0, Plane))) ClipFailed++;
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CLIPPLANEENABLE, 1);
    if (FAILED(IDirect3DDevice9_DrawIndexedPrimitive(Device, (D3DPRIMITIVETYPE)Type, Base, Min, Vertices, Start, Primitives))) DrawFailed++;
    IDirect3DDevice9_SetRenderTarget(Device, 0, Scene);   /* before the state block: setting a target resets the viewport, the block puts the game's back */
    IDirect3DDevice9_SetDepthStencilSurface(Device, OurDepth);
    IDirect3DStateBlock9_Apply(Saved);
    RiotFlashlightShadowHold(0);
    if (OurDepth) IDirect3DSurface9_Release(OurDepth);
    IDirect3DSurface9_Release(Scene);
    MirroredThisFrame++;
    MillisecondsBuilding += Now() - Began;
}

/* Right after the game's own draw of a water surface: notes the plane for the draws of the next frames and draws the water again, added, with the mirrored scene. */
void RiotWaterPlanarDraw(void *DevicePointer, const RiotReflectionDraw *D) {
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)DevicePointer;
    if (GivenUp || !Device || !D) return;
    if (!(D->Height > 0.0f)) return;   /* the camera is under this plane */
    IDirect3DTexture9 *const DepthTexture = (IDirect3DTexture9 *)RiotDepthTexture();
    if (!DepthTexture) return;
    float A, B, Sx, Sy;
    if (!RiotWaterProjection(D->Clip, &A, &B, &Sx, &Sy)) return;
    if (!Vertex) {
        const HRESULT Hr = IDirect3DDevice9_CreateVertexShader(Device, (const DWORD *)RiotShaderDepthVertex, &Vertex);
        if (FAILED(Hr)) { GivenUp = 1; Vertex = NULL; Log("[waterplanar] the vertex shader is refused (0x%08lX): no planar reflections this session", (unsigned long)Hr); return; }
    }
    if (!Shader) {
        const HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderWaterPlanar, &Shader);
        if (FAILED(Hr)) { GivenUp = 1; Shader = NULL; Log("[waterplanar] the compose shader (%u dwords) is refused (0x%08lX): no planar reflections this session", RiotShaderWaterPlanarDwords, (unsigned long)Hr); return; }
        Log("[waterplanar] compose shader made (%u dwords)", RiotShaderWaterPlanarDwords);
    }
    IDirect3DSurface9 *Scene = NULL;
    if (FAILED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Scene)) || !Scene) return;
    D3DSURFACE_DESC Desc, DepthDesc;
    IDirect3DSurface9_GetDesc(Scene, &Desc);
    IDirect3DTexture9_GetLevelDesc(DepthTexture, 0, &DepthDesc);
    if (MainSurface != Scene) { SeenCount = 0; }
    MainSurface = Scene;
    MainDesc = Desc;
    if (Desc.MultiSampleType != D3DMULTISAMPLE_NONE || Desc.Width != DepthDesc.Width || Desc.Height != DepthDesc.Height || (Desc.Format != D3DFMT_A8R8G8B8 && Desc.Format != D3DFMT_X8R8G8B8)) { IDirect3DSurface9_Release(Scene); return; }
    if (!MakeTargets(Device, &Desc)) { IDirect3DSurface9_Release(Scene); return; }
    if (PlaneFrame != Frame || !PlaneValid) {   /* the first water draw of the frame sets the plane the next frames' draws are mirrored about */
        PlaneValid = 1; PlaneFrame = Frame;
        memcpy(PlaneNormal, D->Normal, sizeof PlaneNormal);
        PlaneHeight = D->Height;
    } else {
        const float Same = D->Normal[0] * PlaneNormal[0] + D->Normal[1] * PlaneNormal[1] + D->Normal[2] * PlaneNormal[2];
        if (Same < 0.9999f || fabsf(D->Height - PlaneHeight) > 0.002f * PlaneHeight + 8.0f) { SkippedPlane++; IDirect3DSurface9_Release(Scene); return; }
    }
    HRESULT Hr = Saved ? IDirect3DStateBlock9_Capture(Saved) : IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Saved);
    if (FAILED(Hr)) { IDirect3DSurface9_Release(Scene); return; }
    IDirect3DSurface9 *OurDepth = NULL;
    IDirect3DDevice9_GetDepthStencilSurface(Device, &OurDepth);
    RiotFlashlightShadowHold(1);
    if (!Built) Log("[waterplanar] first water draw: plane normal (%.3f %.3f %.3f), camera %.1f units above it, A %g B %g sx %g sy %g", (double)D->Normal[0], (double)D->Normal[1], (double)D->Normal[2], (double)D->Height, (double)A, (double)B, (double)Sx, (double)Sy);
    Built++;
    /* the compose draw: the water again, added, reading the mirrored scene at the water pixel's own place on the screen */
    IDirect3DDevice9_SetDepthStencilSurface(Device, NULL);
    IDirect3DDevice9_SetVertexShader(Device, Vertex);
    IDirect3DDevice9_SetPixelShader(Device, Shader);
    static const D3DRENDERSTATETYPE Off[] = { D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_STENCILENABLE, D3DRS_ALPHATESTENABLE, D3DRS_LIGHTING, D3DRS_FOGENABLE, D3DRS_SCISSORTESTENABLE,
                                               D3DRS_SPECULARENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_CLIPPLANEENABLE };
    for (unsigned I = 0; I < sizeof Off / sizeof Off[0]; I++) IDirect3DDevice9_SetRenderState(Device, Off[I], FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, TRUE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_FILLMODE, D3DFILL_SOLID);
    for (DWORD Stage = 0; Stage < 2; Stage++) {
        const D3DTEXTUREFILTERTYPE Filter = Stage == 0 ? D3DTEXF_LINEAR : D3DTEXF_POINT;
        IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_MINFILTER, Filter);
        IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_MAGFILTER, Filter);
        IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        IDirect3DDevice9_SetSamplerState(Device, Stage, D3DSAMP_SRGBTEXTURE, FALSE);
    }
    IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Target);
    IDirect3DDevice9_SetTexture(Device, 1, (IDirect3DBaseTexture9 *)DepthTexture);
    const float C0[4] = { A, B, -1.0e-7f, 1.0f };
    const float C1[4] = { 1.0f / Sx, 1.0f / Sy, 0.0f, 0.0f };
    const float C2[4] = { D->Normal[0], D->Normal[1], D->Normal[2], 0.0f };
    const float C3[4] = { 0.0f, 1.0f / (Softness * Metre), RiotWaterReflectionStrength(), RiotWaterReflectionBase() };
    const float C6[4] = { 0.5f, -0.5f, 0.5f, 0.5f };
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, C0, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, C1, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, C2, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, C3, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 6, C6, 1);
    {   /* the ripple (0.6.62u): four waves, see WaterPlanar.psh; the phases move with the time, wavelengths of 0.6 to 1.5 m (editor units, 2048 game units a metre) */
        static const float Waves[4][3] = { { 1.0f / 1800.0f, 0.6f / 1800.0f, 0.11f }, { -0.7f / 2400.0f, 1.0f / 2400.0f, 0.07f }, { 1.0f / 1300.0f, -0.4f / 1300.0f, -0.09f }, { 0.5f / 3100.0f, 1.0f / 3100.0f, -0.13f } };
        const double Seconds = Now() / 1000.0 * (double)RiotWaterReflectionRippleSpeed();
        float Rows[4][4];
        for (int K = 0; K < 4; K++) {
            const double Cycles = Seconds * (double)Waves[K][2];
            Rows[K][0] = Waves[K][0]; Rows[K][1] = Waves[K][1]; Rows[K][2] = (float)(Cycles - floor(Cycles)); Rows[K][3] = 0.0f;
        }
        const float C11[4] = { RiotWaterReflectionRipple() * Metre, -0.25f, 0.0f, 0.0f };
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 7, &Rows[0][0], 4);
        IDirect3DDevice9_SetPixelShaderConstantF(Device, 11, C11, 1);
    }
    Hr = IDirect3DDevice9_DrawIndexedPrimitive(Device, (D3DPRIMITIVETYPE)D->Type, D->Base, D->Min, D->Vertices, D->Start, D->Primitives);
    if (FAILED(Hr) && DrawFailed < 3) { DrawFailed++; Log("[waterplanar] the compose draw failed (0x%08lX)", (unsigned long)Hr); }
    IDirect3DStateBlock9_Apply(Saved);
    IDirect3DDevice9_SetDepthStencilSurface(Device, OurDepth);
    RiotFlashlightShadowHold(0);
    if (OurDepth) IDirect3DSurface9_Release(OurDepth);
    IDirect3DSurface9_Release(Scene);
}
