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
 * The sampler clamps, so a silhouette at the edge of the texture stays at the edge. The device's whole state is put back
 * with a state block afterwards, and the render target is the shadow texture again, as the game expects.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotShadowSoft.h"
#include "RiotDevice.h"
#include <math.h>
#include <string.h>
#define COBJMACROS
#include <d3d9.h>

enum { MostTaps = 15 };

/* IID_IDirect3DTexture9, written out: the build links no dxguid. */
static const GUID TextureIid = { 0x85C31227, 0x3DE5, 0x4F00, { 0x9B, 0x3A, 0xF1, 0x1A, 0xC3, 0x8C, 0x18, 0xB5 } };

static int SettingsRead, TapCount = 9, Pending, Failed, Registered;
static float Radius256;
static unsigned Blurred;
static IDirect3DTexture9 *Spare;
static UINT SpareSize;
static D3DFORMAT SpareFormat;

static void ReadSettings(void) {
    if (SettingsRead) return;
    SettingsRead = 1;
    Radius256 = IniFloat("AdvancedVideo", "SoftShadows", 0.0f);
    TapCount = IniInt("AdvancedVideo", "SoftShadowsSamples", 9);
    if (!(Radius256 > 0.0f)) Radius256 = 0.0f;
    if (Radius256 > 16.0f) Radius256 = 16.0f;
    if (TapCount < 3) TapCount = 3;
    if (TapCount > MostTaps) TapCount = MostTaps;
    TapCount |= 1;
}

int RiotShadowSoftWanted(void) { ReadSettings(); return Radius256 > 0.0f; }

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
    if (SUCCEEDED(Hr)) Hr = Pass(Device, Spare, Desc.Width, 0, Step, Weights);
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
    ReadSettings();
    if (Radius256 <= 0.0f) return;
    Log("[softshadow] [AdvancedVideo] SoftShadows=%.2f (texels of a 256 shadow), SoftShadowsSamples=%d", (double)Radius256, TapCount);
    if (!Registered) {
        static const RiotDeviceHooks Hooks = { NULL, BeforeReset, NULL, NULL, NULL };
        Registered = RiotDeviceWatch(&Hooks);
        if (!Registered) Log("[softshadow] the device could not be watched: the spare texture is not released on Reset");
    }
}
