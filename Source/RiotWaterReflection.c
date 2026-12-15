/*
 * RiotWaterReflection - reflections on the water's surface (0.6.62l). See RiotWaterReflection.h and Tools/MakeWaterReflection.py.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotWaterReflection.h"
#include "RiotWaterPlanar.h"
#include "RiotDevice.h"
#include "RiotDepth.h"
#include "RiotLive.h"
#include "RiotFlashlightShadow.h"
#include "RiotPixelShaderData.h"
#define COBJMACROS
#include <d3d9.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { Steps12 = 12, Steps6 = 6, MostFractions = 12 };
#define Metre RiotUnitsPerEditor()   /* editor units to the game's units */

static int Mode;
static float Ripple = 0.04f, RippleSpeed = 1.0f;
static float Strength = 1.0f, Reach = 10.0f, Thickness = 0.6f, BaseReflectance = 0.12f, EdgeFade = 20.0f;
static const float Softness = 0.01f;   /* editor units over which a hit or a hidden water pixel fades in */

static IDirect3DPixelShader9 *Shader, *ViewShader, *ViewUvShader;
static IDirect3DVertexShader9 *Vertex;
static int GivenUp, Steps, ShaderMode;   /* ShaderMode: 0 none made, 1 normal, 2 view */
static float Ratio;
static IDirect3DTexture9 *Copy;
static IDirect3DSurface9 *CopySurface;
static UINT CopyWidth, CopyHeight;
static D3DFORMAT CopyFormat;
static IDirect3DStateBlock9 *Saved;
static int FrameCopied, CopyFailed;
static unsigned Drawn, SkippedBelow, SkippedTarget, SkippedNoDepth, Frame;

int RiotWaterProjection(const float *M, float *A, float *B, float *Sx, float *Sy) {   /* the same as RiotVolumeFog.c's NoteMatrix */
    const float *const X = M, *const Y = M + 4, *const Z = M + 8, *const W = M + 12;
    const float Scale = sqrtf(W[0] * W[0] + W[1] * W[1] + W[2] * W[2]);
    if (Scale < 1e-3f) return 0;
    int Best = 0;
    for (int K = 1; K < 3; K++) if (fabsf(W[K]) > fabsf(W[Best])) Best = K;
    const float Av = Z[Best] / W[Best];
    for (int K = 0; K < 3; K++) if (fabsf(Z[K] - Av * W[K]) > 1e-3f * (1.0f + fabsf(Z[K]))) return 0;
    if (fabsf(Av) < 1e-5f) return 0;
    const float Bv = Z[3] - Av * W[3];
    const float Sxv = sqrtf(X[0] * X[0] + X[1] * X[1] + X[2] * X[2]) / Scale, Syv = sqrtf(Y[0] * Y[0] + Y[1] * Y[1] + Y[2] * Y[2]) / Scale;
    if (Sxv < 1e-3f || Syv < 1e-3f || !(Bv < 0.0f)) return 0;
    *A = Av; *B = Bv; *Sx = Sxv; *Sy = Syv;
    return 1;
}

static void ReleaseTargets(void) {
    if (Saved) { IDirect3DStateBlock9_Release(Saved); Saved = NULL; }
    if (CopySurface) { IDirect3DSurface9_Release(CopySurface); CopySurface = NULL; }
    if (Copy) { IDirect3DTexture9_Release(Copy); Copy = NULL; }
    CopyWidth = CopyHeight = 0;
}
static void BeforeReset(void *Device) { (void)Device; ReleaseTargets(); }
static void BeforePresent(void *Device) {
    (void)Device;
    Frame++;
    FrameCopied = 0;
    if (Mode && Frame % 1200 == 0) Log("[waterreflection] %u water draws given a reflection so far; skipped: %u with the camera under the water, %u for the render target, %u without the depth texture", Drawn, SkippedBelow, SkippedTarget, SkippedNoDepth);
}

/* Direct3D refused the shaders of 0.6.62l and 0.6.62n (0x8876086C, with no word on why): finds the instruction. The shader is made again with only its first N instructions followed by a full write of r0
   and "mov oC0, r0", for growing N; the first N refused names the instruction (counted from 1, the dcl lines not counted: it is the Nth line of Tools/Shaders/WaterReflection.psh that is not a dcl, a comment or the ps_2_x line). */
static void ScanShader(IDirect3DDevice9 *Device, const unsigned long *Code, unsigned Dwords) {
    static DWORD Buffer[4096];
    if (Dwords + 8 > 4096) return;
    unsigned Position = 1, Index = 0;
    while (Position < Dwords && Code[Position] != 0x0000FFFF) {
        const unsigned Length = (Code[Position] >> 24) & 0xF;
        const unsigned long Opcode = Code[Position] & 0xFFFF;
        const unsigned Next = Position + 1 + Length;
        if (Next > Dwords) break;
        if (Opcode != 0x1F) {
            Index++;
            memcpy(Buffer, Code, Next * sizeof(DWORD));
            const DWORD Tail[7] = { 0x02000001, 0x800F0000, 0xA0E40000, 0x02000001, 0x800F0800, 0x80E40000, 0x0000FFFF };
            memcpy(Buffer + Next, Tail, sizeof Tail);
            IDirect3DPixelShader9 *Shader = NULL;
            const HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, Buffer, &Shader);
            if (Shader) IDirect3DPixelShader9_Release(Shader);
            if (FAILED(Hr)) {
                char Words[160] = "";
                for (unsigned I = Position; I < Next && strlen(Words) < 120; I++) snprintf(Words + strlen(Words), sizeof Words - strlen(Words), " %08lX", (unsigned long)Code[I]);
                Log("[waterreflection] the shader up to instruction %u (opcode 0x%02lX, at word %u, words:%s) is refused (0x%08lX): that instruction, or its mix with the ones before, is the problem", Index, Opcode, Position, Words, (unsigned long)Hr);
                return;
            }
        }
        Position = Next;
    }
    Log("[waterreflection] every prefix of the shader is accepted: the refusal is at the end or in the whole");
}

static int MakeShaders(IDirect3DDevice9 *Device) {
    if (GivenUp) return 0;
    if (!Vertex) {
        const HRESULT Hr = IDirect3DDevice9_CreateVertexShader(Device, (const DWORD *)RiotShaderDepthVertex, &Vertex);
        if (FAILED(Hr)) { GivenUp = 1; Vertex = NULL; Log("[waterreflection] the vertex shader is refused (0x%08lX): no reflections this session", (unsigned long)Hr); return 0; }
    }
    if (Mode >= 2 && !(Mode == 2 ? ViewShader : ViewUvShader)) {
        IDirect3DPixelShader9 **const Made = Mode == 2 ? &ViewShader : &ViewUvShader;
        const HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)(Mode == 2 ? RiotShaderWaterReflectionView : RiotShaderWaterReflectionViewUV), Made);
        if (FAILED(Hr)) { GivenUp = 1; *Made = NULL; Log("[waterreflection] the view shader (%u dwords) is refused (0x%08lX): no reflections this session", Mode == 2 ? RiotShaderWaterReflectionViewDwords : RiotShaderWaterReflectionViewUVDwords, (unsigned long)Hr); return 0; }
        Steps = Steps12; Ratio = 1.28f;
        Log("[waterreflection] the view shader is made: %d steps", Steps);
    }
    if (Mode == 1 && !Shader) {
        HRESULT Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderWaterReflection, &Shader);
        Steps = Steps12; Ratio = 1.28f;
        if (FAILED(Hr)) {
            Log("[waterreflection] the 12-step shader (%u dwords) is refused (0x%08lX); trying the 6-step one", RiotShaderWaterReflectionDwords, (unsigned long)Hr);
            ScanShader(Device, RiotShaderWaterReflection, RiotShaderWaterReflectionDwords);
            Hr = IDirect3DDevice9_CreatePixelShader(Device, (const DWORD *)RiotShaderWaterReflectionShort, &Shader);
            Steps = Steps6; Ratio = 1.55f;
        }
        if (FAILED(Hr)) { GivenUp = 1; Shader = NULL; Log("[waterreflection] the 6-step shader is refused too (0x%08lX): no reflections this session", (unsigned long)Hr); return 0; }
        Log("[waterreflection] shader made: %d steps", Steps);
    }
    return 1;
}

int RiotWaterReflectionWanted(void) { return Mode != 0; }
float RiotWaterReflectionStrength(void) { return Strength; }
float RiotWaterReflectionBase(void) { return BaseReflectance; }
float RiotWaterReflectionRipple(void) { return Ripple; }
float RiotWaterReflectionRippleSpeed(void) { return RippleSpeed; }

void RiotWaterReflectionDraw(void *DevicePointer, const RiotReflectionDraw *D) {
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)DevicePointer;
    if (!Mode || !Device || !D) return;
    if (Mode == 4) { RiotWaterPlanarDraw(Device, D); return; }
    if (GivenUp) return;
    if (!(D->Height > 0.0f)) { SkippedBelow++; return; }   /* the camera is under this plane (a ceiling, or the underside of the water) */
    IDirect3DTexture9 *const DepthTexture = (IDirect3DTexture9 *)RiotDepthTexture();
    if (!DepthTexture) { SkippedNoDepth++; return; }
    float A, B, Sx, Sy;
    if (!RiotWaterProjection(D->Clip, &A, &B, &Sx, &Sy)) { SkippedTarget++; return; }
    if (!MakeShaders(Device)) return;
    IDirect3DSurface9 *Scene = NULL;
    if (FAILED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Scene)) || !Scene) { SkippedTarget++; return; }
    D3DSURFACE_DESC Desc, DepthDesc;
    IDirect3DSurface9_GetDesc(Scene, &Desc);
    IDirect3DTexture9_GetLevelDesc(DepthTexture, 0, &DepthDesc);
    if (Desc.MultiSampleType != D3DMULTISAMPLE_NONE || Desc.Width != DepthDesc.Width || Desc.Height != DepthDesc.Height || (Desc.Format != D3DFMT_A8R8G8B8 && Desc.Format != D3DFMT_X8R8G8B8)) {
        SkippedTarget++;
        IDirect3DSurface9_Release(Scene);
        return;
    }
    HRESULT Hr = D3D_OK;
    if (!Copy || CopyWidth != Desc.Width || CopyHeight != Desc.Height || CopyFormat != Desc.Format) {
        ReleaseTargets();
        Hr = IDirect3DDevice9_CreateTexture(Device, Desc.Width, Desc.Height, 1, D3DUSAGE_RENDERTARGET, Desc.Format, D3DPOOL_DEFAULT, &Copy, NULL);
        if (SUCCEEDED(Hr)) Hr = IDirect3DTexture9_GetSurfaceLevel(Copy, 0, &CopySurface);
        if (SUCCEEDED(Hr)) { CopyWidth = Desc.Width; CopyHeight = Desc.Height; CopyFormat = Desc.Format; }
        else { ReleaseTargets(); if (!CopyFailed) { CopyFailed = 1; Log("[waterreflection] the copy of the scene could not be made (0x%08lX)", (unsigned long)Hr); } IDirect3DSurface9_Release(Scene); return; }
    }
    Hr = Saved ? IDirect3DStateBlock9_Capture(Saved) : IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Saved);
    if (FAILED(Hr)) { IDirect3DSurface9_Release(Scene); return; }

    IDirect3DSurface9 *OurDepth = NULL;
    IDirect3DDevice9_GetDepthStencilSurface(Device, &OurDepth);
    RiotFlashlightShadowHold(1);
    if (!FrameCopied) {   /* the scene as it is at the first water of the frame: no water in it, and so nothing of the water is reflected in itself */
        FrameCopied = 1;
        IDirect3DDevice9_StretchRect(Device, Scene, NULL, CopySurface, NULL, D3DTEXF_NONE);
    }
    IDirect3DDevice9_SetDepthStencilSurface(Device, NULL);   /* the depth texture is read, so it cannot also be the depth buffer */
    IDirect3DDevice9_SetVertexShader(Device, Vertex);
    IDirect3DDevice9_SetPixelShader(Device, Mode == 2 ? ViewShader : Mode == 3 ? ViewUvShader : Shader);
    static const D3DRENDERSTATETYPE Off[] = { D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_STENCILENABLE, D3DRS_ALPHATESTENABLE, D3DRS_LIGHTING, D3DRS_FOGENABLE, D3DRS_SCISSORTESTENABLE,
                                               D3DRS_SPECULARENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_SEPARATEALPHABLENDENABLE };
    for (unsigned I = 0; I < sizeof Off / sizeof Off[0]; I++) IDirect3DDevice9_SetRenderState(Device, Off[I], FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, TRUE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CLIPPLANEENABLE, 0);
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
    IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Copy);
    IDirect3DDevice9_SetTexture(Device, 1, (IDirect3DBaseTexture9 *)DepthTexture);

    const float C0[4] = { A, B, -1.0e-7f, 1.0f };
    const float C1[4] = { 1.0f / Sx, 1.0f / Sy, 0.0f, 0.0f };
    const float C2[4] = { D->Normal[0], D->Normal[1], D->Normal[2], 0.0f };
    const float C3[4] = { Reach * Metre, Thickness * Metre, Strength, BaseReflectance };
    const float C4[4] = { 0.06711056f * (float)Desc.Width * 0.5f, 0.00583715f * (float)Desc.Height * 0.5f, 52.9829189f, 1.0f / (Softness * Metre) };
    const float C5[4] = { EdgeFade, Ratio - 1.0f, 0.0f, 0.0f };
    const float C6[4] = { 0.5f * Sx, -0.5f * Sy, 0.5f, 0.5f };
    float Fractions[MostFractions];
    float Raw = 1.0f;
    for (int I = 0; I < Steps; I++) { Fractions[I] = Raw; Raw *= Ratio; }
    for (int I = 0; I < Steps; I++) Fractions[I] /= Fractions[Steps - 1];
    float C7[12], C10[12];
    memset(C7, 0, sizeof C7);
    memset(C10, 0, sizeof C10);
    for (int I = 0; I < Steps; I++) { C7[I] = Fractions[I]; C10[I] = Fractions[I] - (I ? Fractions[I - 1] : 0.0f); }
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, C0, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 1, C1, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 2, C2, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 3, C3, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 4, C4, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 5, C5, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 6, C6, 1);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 7, C7, (Steps + 3) / 4);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 10, C10, (Steps + 3) / 4);

    Hr = IDirect3DDevice9_DrawIndexedPrimitive(Device, (D3DPRIMITIVETYPE)D->Type, D->Base, D->Min, D->Vertices, D->Start, D->Primitives);
    if (FAILED(Hr) && Drawn < 3) Log("[waterreflection] the draw failed (0x%08lX)", (unsigned long)Hr);
    if (Drawn == 0) Log("[waterreflection] first reflection: A %g, B %g, sx %g, sy %g, plane normal (%.3f %.3f %.3f), camera %.1f units above it, %ux%u target", (double)A, (double)B, (double)Sx, (double)Sy,
        (double)D->Normal[0], (double)D->Normal[1], (double)D->Normal[2], (double)D->Height, Desc.Width, Desc.Height);
    Drawn++;

    IDirect3DStateBlock9_Apply(Saved);
    IDirect3DDevice9_SetDepthStencilSurface(Device, OurDepth);
    RiotFlashlightShadowHold(0);
    if (OurDepth) IDirect3DSurface9_Release(OurDepth);
    IDirect3DSurface9_Release(Scene);
}

int RiotWaterReflectionApply(void) {
    if (CurrentGame != GamePIH && CurrentGame != GameTTB) return 0;
    Mode = IniInt("Water", "Reflection", 0);
    if (Mode < 1) { Mode = 0; return 0; }
    if (Mode > 4) Mode = 4;
    Strength = IniFloat("Water", "ReflectionStrength", 1.0f);
    Reach = IniFloat("Water", "ReflectionLength", 10.0f);
    Thickness = IniFloat("Water", "ReflectionThickness", 0.6f);
    BaseReflectance = IniFloat("Water", "ReflectionBase", 0.12f);
    EdgeFade = IniFloat("Water", "ReflectionEdgeFade", 20.0f);
    Ripple = IniFloat("Water", "ReflectionDistortion", 0.04f);
    RippleSpeed = IniFloat("Water", "ReflectionDistortionSpeed", 1.0f);
    RiotLiveRegister("Water reflection", "Distortion of the planar reflection (editor units, 0 = still)", "Water", "fReflectionDistortion", &Ripple, 0.0f, 0.3f, 0.04f);
    RiotLiveRegister("Water reflection", "Distortion speed", "Water", "fReflectionDistortionSpeed", &RippleSpeed, 0.0f, 4.0f, 1.0f);
    RiotLiveRegister("Water reflection", "Strength", "Water", "fReflectionStrength", &Strength, 0.0f, 4.0f, 1.0f);
    RiotLiveRegister("Water reflection", "Reflectance looking straight down (Fresnel F0)", "Water", "fReflectionBase", &BaseReflectance, 0.0f, 1.0f, 0.12f);
    RiotLiveRegister("Water reflection", "Length of the ray (editor units)", "Water", "fReflectionLength", &Reach, 0.5f, 32.0f, 10.0f);
    RiotLiveRegister("Water reflection", "Thickness of a surface (editor units)", "Water", "fReflectionThickness", &Thickness, 0.02f, 8.0f, 0.6f);
    RiotLiveRegister("Water reflection", "Fade at the screen's edge (larger = narrower)", "Water", "fReflectionEdgeFade", &EdgeFade, 1.0f, 200.0f, 20.0f);
    static const RiotDeviceHooks Hooks = { .BeforeReset = BeforeReset, .BeforePresent = BeforePresent };
    const int Watched = RiotDeviceWatch(&Hooks), Depth = RiotDepthRequire();
    Log("Water reflection ([Water] iReflection %d%s): strength %g, F0 %g, reach %g, thickness %g editor units: %s", Mode, Mode == 2 ? ", shows vis / found / Fresnel as red / green / blue" : Mode == 3 ? ", shows where the rays hit" : Mode == 4 ? ", planar (the scene drawn again, mirrored)" : "", (double)Strength, (double)BaseReflectance, (double)Reach, (double)Thickness,
        Watched && Depth ? "ok" : "NOT in place (the device or the depth texture could not be had)");
    if (Mode == 4) RiotWaterPlanarApply();
    return Mode;
}
