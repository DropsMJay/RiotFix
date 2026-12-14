/*
 * RiotDepth - what the game's depth buffer is, and whether Direct3D could give it to us as a texture
 *
 * Why. The next effects (volumetric fog, soft particles, ambient occlusion, the refraction of the water) all read, per pixel,
 * how far the scene is from the camera. The game draws into an automatic depth buffer (the log of the device says "depth buffer
 * automatic, format 75", D24S8), and Direct3D 9 does not let a shader read a depth buffer, except in the vendor formats INTZ, DF24,
 * DF16 and RAWZ, which are made as a texture with the usage DEPTHSTENCIL. This module only finds out what can be done; it changes nothing.
 *
 * What [Debug] iLogDepth = 1 writes, once, before the game makes its device (a hook of RiotDevice that runs before CreateDevice;
 * the parameters are read and not changed):
 *   - the adapter (its description, the vendor and the driver);
 *   - for INTZ, DF24, DF16, RAWZ and the ordinary D16, D24X8, D24S8, D24FS8: whether the adapter makes the format as a depth texture
 *     (CheckDeviceFormat with the usage DEPTHSTENCIL, the resource type TEXTURE, the adapter format the game asks for), and, for
 *     the formats that it does, whether the format goes with the render target the game's scene uses (format 21 and 22: A8R8G8B8,
 *     X8R8G8B8; CheckDepthStencilMatch);
 *   - the depth buffer the game asks for in the presentation parameters.
 * And in play, from Present (the device is watched anyway): the depth surface that is set at the moment of the call (its size,
 * format, multisample type and address), the first time, a few frames later, and each time it changes (up to 12 lines). This says whether
 * the game keeps one depth surface or sets others, and of what size.
 *
 * [Debug] iDepthTest = 1 (0.6.54b), the test of the way in. The facts the log of 0.6.54a gave (RTX 3070 Ti): INTZ is made as a depth texture and goes with
 * both render targets of the scene; the game keeps one depth surface, the automatic one, 1920 x 1080 D24S8. So after the device is made
 * (and after each Reset) this module makes an INTZ texture of the size of that depth surface and sets its surface as the depth buffer with
 * SetDepthStencilSurface (nothing is changed in what the game draws: INTZ is a depth + stencil buffer; that the stencil the bloom's mask
 * needs still works is a hypothesis for the test to settle: the lamps must still have their halo with iBloom 1 and 3). Then, from Present, a
 * box in the top right corner of the screen (a quarter of the width) shows the texture: (depth - 0.95) x 16, so that the near
 * things are dark and the far ones white. What it shows is the depth buffer as it is at Present, which may not be the scene's (the
 * weapons and the HUD may have cleared it): that, too, is a thing to see. Sampling INTZ in the fixed pipeline may give the depth in red
 * only, so the box may be red: hypothesis. Not built from a hand-written shader: the pixel pipeline's stages only.
 * Direct3D 9 does not keep the depth surface or the render target in a state block, so the overlay puts the depth surface back itself.
 *
 * Read in the log of 0.6.54b (test on, 1920 x 1080): the swap works (the surface at Present is ours, format INTZ), and the box shows the scene's
 * depth at Present (a faint silhouette of the character and the lamp, the HUD dark). A side effect found in the same log and fixed in 0.6.54c: the render-to-texture
 * code of RiotRendering made the 2048 x 2048 depth buffer of the shadows in the format of the current one, which is INTZ then and cannot be a surface.
 *
 * 0.6.54c also measures the projection ([Debug] iLogDepth): the game writes world x view x projection to c0..c3 (RiotFog.c), whose third
 * and fourth rows give A and B of z = A w + B, so the near and far planes of the camera, which turn a depth value into a distance for the effects.
 *
 * Licence: MIT
 */
#define COBJMACROS
#include "RiotCore.h"
#include "RiotDepth.h"
#include "RiotDevice.h"
#include <d3d9.h>
#include "RiotFlashlightShadow.h"
#include <stdio.h>
#include <string.h>

#define FourCC(A, B, C, D) ((D3DFORMAT)((DWORD)(A) | ((DWORD)(B) << 8) | ((DWORD)(C) << 16) | ((DWORD)(D) << 24)))

enum { MostDepthLines = 12, FirstLogFrame = 3, SecondLogFrame = 300, MostProjectionLines = 8, SlotSetVertexShaderConstantF = 94 };

typedef struct { D3DFORMAT Format; const char *Name; } DepthFormat;

static const DepthFormat Formats[] = {
    { FourCC('I', 'N', 'T', 'Z'), "INTZ" }, { FourCC('D', 'F', '2', '4'), "DF24" }, { FourCC('D', 'F', '1', '6'), "DF16" },
    { FourCC('R', 'A', 'W', 'Z'), "RAWZ" }, { D3DFMT_D16, "D16" }, { D3DFMT_D24X8, "D24X8" }, { D3DFMT_D24S8, "D24S8" },
    { D3DFMT_D24FS8, "D24FS8" },
};
static const D3DFORMAT RenderTargets[] = { D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8 };

static unsigned Frame, Lines;
static IDirect3DSurface9 *LastSurface;   /* only compared, never used: no reference is kept */
static unsigned LastWidth, LastHeight;
static D3DFORMAT LastFormat;
static int Known, Asked;

/* The projection, from the matrix the game writes to c0..c3 (0.6.54c; see the top). */
typedef HRESULT (STDMETHODCALLTYPE *SetConstantsFunctionType)(void *, UINT, const float *, UINT);
static SetConstantsFunctionType OriginalSetConstants;
static unsigned MatrixWrites, MatrixPlain, ProjectionLines;
static float KnownA, KnownB;
static int ProjectionKnown;

/* The test of 0.6.54b. */
enum { MostFailures = 3 };
static int Testing, Logging, GivenUp, Failures, Wanted, HooksIn;   /* Wanted: another module (the depth fog) needs the texture, with or without the box */
static void *GameDevice;
static IDirect3DTexture9 *Intz;
static IDirect3DSurface9 *IntzSurface;
static IDirect3DStateBlock9 *Block;
static unsigned IntzWidth, IntzHeight;

/* Before IDirect3D9::CreateDevice (and before every Reset: the first time only is written). */
static void AskDirect3D(void *Direct3D, unsigned Adapter, unsigned long Type, void *Parameters) {
    if (Asked || !Direct3D || !Logging) return;
    Asked = 1;
    IDirect3D9 *const D3D = (IDirect3D9 *)Direct3D;
    const DWORD *const P = (const DWORD *)Parameters;   /* 2 back buffer format, 9 automatic depth buffer, 10 its format */
    const D3DFORMAT AdapterFormat = Parameters && !IsBadReadPtr(Parameters, 56) && P[2] ? (D3DFORMAT)P[2] : D3DFMT_X8R8G8B8;
    D3DADAPTER_IDENTIFIER9 Id;
    if (SUCCEEDED(IDirect3D9_GetAdapterIdentifier(D3D, Adapter, 0, &Id)))
        Log("[depth] adapter %u: %s, vendor 0x%04lX, device 0x%04lX, driver %s %u.%u.%u.%u", Adapter, Id.Description, (unsigned long)Id.VendorId,
            (unsigned long)Id.DeviceId, Id.Driver, (unsigned)HIWORD(Id.DriverVersion.HighPart), (unsigned)LOWORD(Id.DriverVersion.HighPart),
            (unsigned)HIWORD(Id.DriverVersion.LowPart), (unsigned)LOWORD(Id.DriverVersion.LowPart));
    if (Parameters && !IsBadReadPtr(Parameters, 56))
        Log("[depth] the game asks for: %s depth buffer, format %lu (D24S8 is 75), back buffer format %lu", P[9] ? "an automatic" : "no automatic", (unsigned long)P[10], (unsigned long)P[2]);
    for (unsigned I = 0; I < sizeof Formats / sizeof Formats[0]; I++) {
        const HRESULT Texture = IDirect3D9_CheckDeviceFormat(D3D, Adapter, (D3DDEVTYPE)Type, AdapterFormat, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, Formats[I].Format);
        char Match[96];
        Match[0] = 0;
        if (SUCCEEDED(Texture))
            for (unsigned R = 0; R < sizeof RenderTargets / sizeof RenderTargets[0]; R++) {
                const HRESULT Ok = IDirect3D9_CheckDepthStencilMatch(D3D, Adapter, (D3DDEVTYPE)Type, AdapterFormat, RenderTargets[R], Formats[I].Format);
                size_t Used = strlen(Match);
                snprintf(Match + Used, sizeof Match - Used, "%s with render target %lu: %s", R ? "; " : " - ", (unsigned long)RenderTargets[R], SUCCEEDED(Ok) ? "yes" : "no");
            }
        Log("[depth] %s as a depth texture (adapter format %lu): %s (0x%08lX)%s", Formats[I].Name, (unsigned long)AdapterFormat,
            SUCCEEDED(Texture) ? "YES" : "no", (unsigned long)Texture, Match);
    }
}

static float Absolute(float Value) { return Value < 0.0f ? -Value : Value; }

/* A write of c0..c3: rows c2 (clip z) and c3 (clip w) of world x view x projection (RiotFog.c: c3 holds the camera's forward direction). In a
   Direct3D projection z' = A w + B, with A = f / (f - n) and B = -f n / (f - n), and w the distance along the view axis; as the "1" of the point
   is the only thing the third and fourth rows do not share, z row = A x w row in the first three components and B is what is left in the
   fourth. If the rows do not fit that, the write is not counted as a plain projection. */
static void NoteMatrix(const float *Data) {
    MatrixWrites++;
    if (RiotFlashlightShadowBusy()) return;   /* 0.6.56i: the A 1.01695 of 0.6.54c was RiotFix's own shadow camera, written while its draws were made */
    const float *const Z = Data + 8, *const W = Data + 12;
    int Best = 0;
    for (int K = 1; K < 3; K++) if (Absolute(W[K]) > Absolute(W[Best])) Best = K;
    if (Absolute(W[Best]) < 0.3f) return;
    const float A = Z[Best] / W[Best];
    for (int K = 0; K < 3; K++) if (Absolute(Z[K] - A * W[K]) > 1e-3f * (1.0f + Absolute(Z[K]))) return;
    if (Absolute(A) < 1e-5f) return;   /* A = 1 is the game's own camera (z = w - 32), so it is not skipped any more */
    const float B = Z[3] - A * W[3];
    MatrixPlain++;
    if (ProjectionKnown && Absolute(A - KnownA) < 1e-4f * Absolute(A) && Absolute(B - KnownB) < 1e-3f * Absolute(B)) return;
    KnownA = A; KnownB = B; ProjectionKnown = 1;
    if (ProjectionLines >= MostProjectionLines) return;
    ProjectionLines++;
    const float Near = -B / A, Far = Absolute(A - 1.0f) < 1e-5f ? 0.0f : A * Near / (A - 1.0f);   /* far 0 = no far plane (A = 1) */
    Log("[depth] projection from c0..c3 (frame %u): z = A w + B with A %g, B %g; so near %g and far %g if the depth runs 0 to 1 (a guess about the engine's range: see the numbers)%s",
        Frame, (double)A, (double)B, (double)Near, (double)Far, ProjectionLines == MostProjectionLines ? "; enough lines written" : "");
}

static HRESULT STDMETHODCALLTYPE WatchedSetConstants(void *Self, UINT Start, const float *Data, UINT Count) {
    if (Data && Start == 0 && Count >= 4) NoteMatrix(Data);
    return OriginalSetConstants(Self, Start, Data, Count);
}

/* Makes the INTZ texture of the size of the depth surface that is set now, and sets its surface as the depth buffer. */
static void Install(IDirect3DDevice9 *Device) {
    if (GivenUp || Intz) return;
    IDirect3DSurface9 *Current = NULL;
    D3DSURFACE_DESC Desc;
    if (FAILED(IDirect3DDevice9_GetDepthStencilSurface(Device, &Current)) || !Current) { Log("[depth] test: the device has no depth surface; nothing is changed"); GivenUp = 1; return; }
    IDirect3DSurface9_GetDesc(Current, &Desc);
    IDirect3DSurface9_Release(Current);
    if (Desc.MultiSampleType != D3DMULTISAMPLE_NONE) {
        Log("[depth] test: the depth surface is multisampled (type %lu); INTZ cannot be, so nothing is changed", (unsigned long)Desc.MultiSampleType);
        GivenUp = 1;
        return;
    }
    HRESULT Hr = IDirect3DDevice9_CreateTexture(Device, Desc.Width, Desc.Height, 1, D3DUSAGE_DEPTHSTENCIL, Formats[0].Format, D3DPOOL_DEFAULT, &Intz, NULL);
    if (SUCCEEDED(Hr) && Intz) Hr = IDirect3DTexture9_GetSurfaceLevel(Intz, 0, &IntzSurface);
    if (SUCCEEDED(Hr) && IntzSurface) Hr = IDirect3DDevice9_SetDepthStencilSurface(Device, IntzSurface);
    if (FAILED(Hr) || !Intz || !IntzSurface) {
        Log("[depth] test: the INTZ texture %ux%u could not be made or set (0x%08lX); the game keeps its own depth buffer", Desc.Width, Desc.Height, (unsigned long)Hr);
        if (IntzSurface) { IDirect3DDevice9_SetDepthStencilSurface(Device, NULL); IDirect3DSurface9_Release(IntzSurface); IntzSurface = NULL; }
        if (Intz) { IDirect3DTexture9_Release(Intz); Intz = NULL; }
        if (++Failures >= MostFailures) GivenUp = 1;
        return;
    }
    IntzWidth = Desc.Width; IntzHeight = Desc.Height;
    Log("[depth] test: an INTZ texture of %ux%u is the depth buffer now (the game's automatic one, format %lu, is not used)", Desc.Width, Desc.Height, (unsigned long)Desc.Format);
}

static void Remove(IDirect3DDevice9 *Device) {
    if (IntzSurface) { IDirect3DDevice9_SetDepthStencilSurface(Device, NULL); IDirect3DSurface9_Release(IntzSurface); IntzSurface = NULL; }
    if (Intz) { IDirect3DTexture9_Release(Intz); Intz = NULL; }
    if (Block) { IDirect3DStateBlock9_Release(Block); Block = NULL; }
}

typedef struct { float X, Y, Z, Rhw; DWORD Colour; float U, V; } Vertex;

/* The box in the top right corner: the INTZ texture as (depth - 0.95) x 16. */
static HRESULT DrawBox(IDirect3DDevice9 *Device) {
    IDirect3DSurface9 *Target = NULL, *Previous = NULL;
    D3DSURFACE_DESC Desc;
    if (FAILED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Target)) || !Target) return E_FAIL;
    IDirect3DSurface9_GetDesc(Target, &Desc);
    IDirect3DSurface9_Release(Target);
    if (!Block) {
        const HRESULT Hr = IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Block);
        if (FAILED(Hr) || !Block) { Block = NULL; return FAILED(Hr) ? Hr : E_FAIL; }
    } else IDirect3DStateBlock9_Capture(Block);
    IDirect3DDevice9_GetDepthStencilSurface(Device, &Previous);   /* not in a state block; put back below */
    IDirect3DDevice9_SetDepthStencilSurface(Device, NULL);        /* the texture is read, so it must not also be the depth buffer */
    RiotFlashlightShadowHold(1);
    IDirect3DDevice9_SetVertexShader(Device, NULL);
    IDirect3DDevice9_SetPixelShader(Device, NULL);
    IDirect3DDevice9_SetFVF(Device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_STENCILENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_FOGENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRGBWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_TEXTUREFACTOR, 0xFFFFFFFFu);   /* grey 1.0: 4 x 4 = 16 */
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);   /* a depth texture is not filtered */
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_SRGBTEXTURE, FALSE);
    IDirect3DDevice9_SetTexture(Device, 1, NULL);
    IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Intz);
    static const DWORD Ops[3][3] = { { D3DTOP_SUBTRACT, D3DTA_TEXTURE, D3DTA_DIFFUSE }, { D3DTOP_MODULATE4X, D3DTA_CURRENT, D3DTA_TFACTOR }, { D3DTOP_MODULATE4X, D3DTA_CURRENT, D3DTA_TFACTOR } };
    for (DWORD I = 0; I < 3; I++) {
        IDirect3DDevice9_SetTextureStageState(Device, I, D3DTSS_COLOROP, Ops[I][0]);
        IDirect3DDevice9_SetTextureStageState(Device, I, D3DTSS_COLORARG1, Ops[I][1]);
        IDirect3DDevice9_SetTextureStageState(Device, I, D3DTSS_COLORARG2, Ops[I][2]);
        IDirect3DDevice9_SetTextureStageState(Device, I, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        IDirect3DDevice9_SetTextureStageState(Device, I, D3DTSS_ALPHAARG1, I ? D3DTA_CURRENT : D3DTA_DIFFUSE);
        IDirect3DDevice9_SetTextureStageState(Device, I, D3DTSS_TEXCOORDINDEX, 0);
        IDirect3DDevice9_SetTextureStageState(Device, I, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    }
    IDirect3DDevice9_SetTextureStageState(Device, 3, D3DTSS_COLOROP, D3DTOP_DISABLE);
    IDirect3DDevice9_SetTextureStageState(Device, 3, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    const float Right = (float)Desc.Width - 0.5f, Left = (float)Desc.Width * 0.75f - 0.5f, Bottom = (float)Desc.Height * 0.25f - 0.5f;
    const DWORD Base = 0xFFF2F2F2u;   /* the 0.95 that is taken off */
    const Vertex Corners[4] = {
        { Left, -0.5f, 0.0f, 1.0f, Base, 0.0f, 0.0f }, { Right, -0.5f, 0.0f, 1.0f, Base, 1.0f, 0.0f },
        { Left, Bottom, 0.0f, 1.0f, Base, 0.0f, 1.0f }, { Right, Bottom, 0.0f, 1.0f, Base, 1.0f, 1.0f },
    };
    const HRESULT Hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Corners, sizeof(Vertex));
    IDirect3DDevice9_SetTexture(Device, 0, NULL);   /* the depth texture is not left bound to a stage */
    IDirect3DStateBlock9_Apply(Block);
    IDirect3DDevice9_SetDepthStencilSurface(Device, Previous);
    if (Previous) IDirect3DSurface9_Release(Previous);
    RiotFlashlightShadowHold(0);
    return Hr;
}

static void DeviceMade(void *Device, HWND Window) {
    (void)Window;
    GameDevice = Device;
    if (Logging && !OriginalSetConstants && Device) {
        DWORD *const Vtable = *(DWORD **)Device;
        OriginalSetConstants = (SetConstantsFunctionType)(size_t)Vtable[SlotSetVertexShaderConstantF];
        const DWORD Ours = (DWORD)(size_t)WatchedSetConstants;
        if (!WriteCode((DWORD)(size_t)&Vtable[SlotSetVertexShaderConstantF], &Ours, 4)) { OriginalSetConstants = NULL; Log("[depth] SetVertexShaderConstantF could not be watched; the projection is not measured"); }
    }
    if (Testing || Wanted) Install((IDirect3DDevice9 *)Device);
}
static void BeforeReset(void *Device) { if (Testing || Wanted) Remove((IDirect3DDevice9 *)Device); }
static void AfterReset(void *Device, long Result) { if ((Testing || Wanted) && Result >= 0) Install((IDirect3DDevice9 *)Device); }

/* From Present: the depth surface the game has set right now. */
static void LookAtDepth(void *DevicePointer) {
    Frame++;
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)DevicePointer;
    IDirect3DSurface9 *Surface = NULL;
    const HRESULT Hr = IDirect3DDevice9_GetDepthStencilSurface(Device, &Surface);
    D3DSURFACE_DESC Desc;
    memset(&Desc, 0, sizeof Desc);
    if (SUCCEEDED(Hr) && Surface) IDirect3DSurface9_GetDesc(Surface, &Desc);
    const int Changed = !Known || Surface != LastSurface || Desc.Width != LastWidth || Desc.Height != LastHeight || Desc.Format != LastFormat;
    if (Lines < MostDepthLines && (Frame == FirstLogFrame || Frame == SecondLogFrame || (Changed && Frame > FirstLogFrame))) {
        Lines++;
        if (SUCCEEDED(Hr) && Surface)
            Log("[depth] frame %u at Present: depth surface %p, %ux%u, format %lu, multisample %lu%s%s", Frame, (void *)Surface, Desc.Width, Desc.Height,
                (unsigned long)Desc.Format, (unsigned long)Desc.MultiSampleType, Changed && Known ? " (changed)" : "",
                (Testing || Wanted) && IntzSurface ? (Surface == IntzSurface ? " (our INTZ texture)" : " (NOT our INTZ texture: something set another one)") : "");
        else Log("[depth] frame %u at Present: no depth surface set (0x%08lX)", Frame, (unsigned long)Hr);
        if (Frame == SecondLogFrame && Logging) Log("[depth] writes of c0..c3 seen: %u, of them with a plain projection in the rows: %u", MatrixWrites, MatrixPlain);
        if (Lines == MostDepthLines) Log("[depth] enough lines written; further changes are not logged");
    }
    LastSurface = Surface; LastWidth = Desc.Width; LastHeight = Desc.Height; LastFormat = Desc.Format; Known = 1;
    if (Surface) IDirect3DSurface9_Release(Surface);   /* the address is kept for the comparison only */
    if (Testing && Intz && !GivenUp) {
        const HRESULT Drawn = DrawBox(Device);
        if (FAILED(Drawn)) {
            Log("[depth] test: the box could not be drawn (0x%08lX)", (unsigned long)Drawn);
            if (++Failures >= MostFailures) { GivenUp = 1; Log("[depth] test: the box is not drawn any more"); }
        } else Failures = 0;
    }
}

static int Register(void) {
    static const RiotDeviceHooks Hooks = { .Created = DeviceMade, .BeforeReset = BeforeReset, .AfterReset = AfterReset, .ChangeParameters = AskDirect3D, .BeforePresent = LookAtDepth };
    if (HooksIn) return 1;
    HooksIn = RiotDeviceWatch(&Hooks);
    return HooksIn;
}

void RiotDepthApply(void) {
    if (CurrentGame == GameUnknown) return;
    Logging = IniInt("Debug", "LogDepth", 0);
    Testing = IniInt("Debug", "DepthTest", 0);
    if (!Logging && !Testing) return;
    Log("Depth: %s%s%s ([Debug] iLogDepth %d, iDepthTest %d): %s", Logging ? "measurement on" : "", Logging && Testing ? " and " : "", Testing ? "the depth buffer is replaced by an INTZ texture and shown in a box" : "",
        Logging, Testing, Register() ? "ok" : "the device could not be watched");
}

/* Called by a module that reads the depth (before the game makes its device, after RiotDepthApply or not). */
int RiotDepthRequire(void) {
    if (CurrentGame == GameUnknown) return 0;
    Wanted = 1;
    const int Ok = Register();
    Log("Depth: the depth buffer is replaced by an INTZ texture for the depth effects (fog, soft particles): %s", Ok ? "ok" : "the device could not be watched");
    return Ok;
}

/* The INTZ texture the game's depth buffer is now (NULL when there is none: not asked for, not possible, or not made yet). Valid until the next Reset. */
void *RiotDepthTexture(void) { return (Testing || Wanted) && !GivenUp ? (void *)Intz : NULL; }
