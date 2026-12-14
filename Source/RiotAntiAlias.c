/*
 * RiotAntiAlias - multisample anti-aliasing for the game's device
 *
 * Facts (measured with the log of 0.6.36t and read in the code of The Suffering, see Docs/Graphics.md):
 * - The Anti-Aliasing list of the configuration window (None, 2x, 4x, 6x in The Suffering) is stored as an index at +0xB8
 *   of the settings block, but nothing turns it into a MultiSampleType: at CreateDevice and at every Reset, windowed
 *   or full screen, the game asks Direct3D for multisample type 0, with the index at 3 (6x) too.
 * - Its presentation parameters have SwapEffect DISCARD, an automatic depth buffer (format 75, D24S8) and the back
 *   buffer in format 22 (X8R8G8B8), all of which multisampling accepts.
 * - The game renders to textures (the shadows, 1024x1024) with the depth buffer of the screen.
 * Not facts (they have to be tried in play): that every effect of the game survives a multisampled back buffer; the
 * parts of the code that copy from the back buffer are not read. The log of this module is made to show where one fails.
 *
 * What it does, with [AdvancedVideo] MSAA set (0 or absent = the module does nothing, a number = that many samples,
 * "game" = the choice of the configuration window, The Suffering only): it puts a MultiSampleType in the presentation
 * parameters of CreateDevice and Reset, the highest the adapter supports up to what was asked (6x is often not offered,
 * and gives 4x), and if the device refuses it the game's own parameters are used.
 * The game draws its scene into a texture as big as the screen and then draws that texture onto the back buffer. A texture
 * cannot be multisampled, so a screen-sized render target that the game sets is replaced by a multisampled surface of
 * the same size (a "stand-in") and, when the game leaves it, copies from it or presents, the stand-in is resolved into the
 * game's texture. The game keeps the surface GetRenderTarget gave it (the stand-in) and sets it again later, so a stand-in
 * coming back to SetRenderTarget is recognised.
 * A multisampled depth buffer cannot be used with a render target that is not multisampled (Direct3D refuses the
 * draws), so a smaller target without multisampling gets a depth buffer of its own kind, of its size, and the game's goes
 * back when the game returns to the back buffer (cleared, since the frame's depth went elsewhere).
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotAntiAlias.h"
#include "RiotDevice.h"
#include "RiotSettings.h"
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DeviceSlotGetRenderTargetData = 32, DeviceSlotStretchRect = 34, DeviceSlotSetRenderTarget = 37,
       MostPlainDepths = 6, MostShadows = 4, MostLines = 8 };

typedef HRESULT (STDMETHODCALLTYPE *SetRenderTargetFunctionType)(void *, DWORD, void *);
typedef HRESULT (STDMETHODCALLTYPE *StretchRectFunctionType)(void *, void *, const RECT *, void *, const RECT *, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *GetRenderTargetDataFunctionType)(void *, void *, void *);


typedef struct { UINT Width, Height; D3DFORMAT Format; IDirect3DSurface9 *Surface; } PlainDepth;
typedef struct { IDirect3DSurface9 *Game, *Shadow; UINT Width, Height; D3DFORMAT Format; D3DMULTISAMPLE_TYPE Samples; } ShadowTarget;

static int SamplesWanted;          /* 2 to 16, or -1 for the choice of the configuration window */
static int SamplesInUse;           /* what the back buffer has now (0 = none) */
static SetRenderTargetFunctionType OriginalSetRenderTarget;
static StretchRectFunctionType OriginalStretchRect;
static GetRenderTargetDataFunctionType OriginalGetRenderTargetData;
static PlainDepth Plain[MostPlainDepths];
static ShadowTarget Shadows[MostShadows];
static IDirect3DSurface9 *ActiveGame, *ActiveShadow;   /* the game's render target now drawn through a stand-in, and the stand-in */
static int ResolveLines;
static IDirect3DSurface9 *SavedDepth;   /* the game's depth buffer while a render target of another kind is set */
static int TargetLines, StretchLines, DataLines;

/* The most samples, not above Wanted, with which the adapter offers the back buffer and the depth buffer. */
static int ChooseSamples(IDirect3D9 *Direct3D, UINT Adapter, D3DDEVTYPE Type, const D3DPRESENT_PARAMETERS *P, int Wanted) {
    D3DFORMAT Back = P->BackBufferFormat;
    if (Back == D3DFMT_UNKNOWN) {   /* a window takes the desktop's format */
        D3DDISPLAYMODE Mode;
        if (IDirect3D9_GetAdapterDisplayMode(Direct3D, Adapter, &Mode) < 0) return 0;
        Back = Mode.Format;
    }
    for (int Samples = Wanted > 16 ? 16 : Wanted; Samples >= 2; Samples--) {
        DWORD Levels = 0;
        if (IDirect3D9_CheckDeviceMultiSampleType(Direct3D, Adapter, Type, Back, P->Windowed, (D3DMULTISAMPLE_TYPE)Samples, &Levels) < 0) continue;
        if (P->EnableAutoDepthStencil &&
            IDirect3D9_CheckDeviceMultiSampleType(Direct3D, Adapter, Type, P->AutoDepthStencilFormat, P->Windowed, (D3DMULTISAMPLE_TYPE)Samples, NULL) < 0) continue;
        return Samples;
    }
    return 0;
}

static void ChangeParameters(void *Direct3D, unsigned Adapter, unsigned long Type, void *Parameters) {
    D3DPRESENT_PARAMETERS *const P = (D3DPRESENT_PARAMETERS *)Parameters;
    SamplesInUse = 0;
    int Wanted = SamplesWanted;
    if (Wanted < 0) {
        static const int GameSamples[] = { 0, 2, 4, 6 };   /* the list of The Suffering: None, 2x, 4x, 6x */
        const int Index = RiotSettingsAntiAliasIndex();
        if (Index < 0 || Index >= (int)(sizeof GameSamples / sizeof GameSamples[0])) {
            Log("[aa] the choice of the configuration window is not known, so no multisampling");
            return;
        }
        Wanted = GameSamples[Index];
    }
    if (Wanted < 2) return;
    if (P->SwapEffect != D3DSWAPEFFECT_DISCARD || (P->Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER)) {
        Log("[aa] the presentation parameters do not allow multisampling (swap effect %lu, flags 0x%lX); the game's are kept",
            (unsigned long)P->SwapEffect, (unsigned long)P->Flags);
        return;
    }
    const int Samples = ChooseSamples((IDirect3D9 *)Direct3D, Adapter, (D3DDEVTYPE)Type, P, Wanted);
    if (Samples < 2) { Log("[aa] the adapter offers no multisampling from 2 up to %dx with these formats; the game's are kept", Wanted); return; }
    P->MultiSampleType = (D3DMULTISAMPLE_TYPE)Samples;
    P->MultiSampleQuality = 0;
    SamplesInUse = Samples;
    Log("[aa] %dx asked, %dx used (%s, back buffer format %lu, depth buffer format %lu)", Wanted, Samples,
        P->Windowed ? "windowed" : "full screen", (unsigned long)P->BackBufferFormat, (unsigned long)P->AutoDepthStencilFormat);
}

/* ---------------------------------------------------------------- Depth buffers of the render targets */
static void ReleasePlain(void) {
    for (int Index = 0; Index < MostPlainDepths; Index++)
        if (Plain[Index].Surface) { IDirect3DSurface9_Release(Plain[Index].Surface); Plain[Index].Surface = NULL; }
    if (SavedDepth) { IDirect3DSurface9_Release(SavedDepth); SavedDepth = NULL; }
}

static IDirect3DSurface9 *PlainDepthFor(IDirect3DDevice9 *Device, UINT Width, UINT Height, D3DFORMAT Format) {
    int Free = -1;
    for (int Index = 0; Index < MostPlainDepths; Index++) {
        if (Plain[Index].Surface && Plain[Index].Width == Width && Plain[Index].Height == Height && Plain[Index].Format == Format)
            return Plain[Index].Surface;
        if (!Plain[Index].Surface && Free < 0) Free = Index;
    }
    if (Free < 0) { Log("[aa] no room for another depth buffer of %ux%u", (unsigned)Width, (unsigned)Height); return NULL; }
    IDirect3DSurface9 *Surface = NULL;
    const HRESULT Result = IDirect3DDevice9_CreateDepthStencilSurface(Device, Width, Height, Format, D3DMULTISAMPLE_NONE, 0, FALSE, &Surface, NULL);
    if (Result < 0 || !Surface) { Log("[aa] a depth buffer of %ux%u without multisampling could not be made: 0x%lX", (unsigned)Width, (unsigned)Height, (unsigned long)Result); return NULL; }
    Plain[Free].Width = Width; Plain[Free].Height = Height; Plain[Free].Format = Format; Plain[Free].Surface = Surface;
    Log("[aa] a depth buffer of %ux%u without multisampling made for the render targets that have none", (unsigned)Width, (unsigned)Height);
    return Surface;
}

/* ---------------------------------------------------------------- Multisampled stand-ins for the screen-sized targets */
/* The game draws its scene into a texture as big as the screen, then draws that texture onto the back buffer. A texture
 * cannot be multisampled, so the multisampled back buffer only ever sees one flat picture. The scene's own edges are smoothed
 * when the target the game sets is replaced by a multisampled surface of the same size and format and, when the game leaves
 * it, that surface is resolved (StretchRect) into the game's texture. */
static void ReleaseShadows(void) {
    for (int Index = 0; Index < MostShadows; Index++) {
        if (Shadows[Index].Shadow) IDirect3DSurface9_Release(Shadows[Index].Shadow);
        if (Shadows[Index].Game) IDirect3DSurface9_Release(Shadows[Index].Game);
        memset(&Shadows[Index], 0, sizeof Shadows[Index]);
    }
    ActiveGame = ActiveShadow = NULL;
}

static IDirect3DSurface9 *ShadowFor(IDirect3DDevice9 *Device, IDirect3DSurface9 *Game, const D3DSURFACE_DESC *Desc, D3DMULTISAMPLE_TYPE Samples) {
    int Free = -1;
    for (int Index = 0; Index < MostShadows; Index++) {
        if (Shadows[Index].Game == Game && Shadows[Index].Width == Desc->Width && Shadows[Index].Height == Desc->Height &&
            Shadows[Index].Format == Desc->Format && Shadows[Index].Samples == Samples) return Shadows[Index].Shadow;
        if (!Shadows[Index].Game && Free < 0) Free = Index;
    }
    if (Free < 0) {   /* the oldest goes (it is never the one in use: that one was just looked up) */
        if (Shadows[0].Shadow == ActiveShadow) ActiveGame = ActiveShadow = NULL;
        if (Shadows[0].Shadow) IDirect3DSurface9_Release(Shadows[0].Shadow);
        IDirect3DSurface9_Release(Shadows[0].Game);
        memmove(&Shadows[0], &Shadows[1], sizeof Shadows[0] * (MostShadows - 1));
        memset(&Shadows[MostShadows - 1], 0, sizeof Shadows[0]);
        Free = MostShadows - 1;
    }
    IDirect3DSurface9 *Made = NULL;
    const HRESULT Result = IDirect3DDevice9_CreateRenderTarget(Device, Desc->Width, Desc->Height, Desc->Format, Samples, 0, FALSE, &Made, NULL);
    if (Result < 0 || !Made) {
        Made = NULL;
        Log("[aa] a %lux multisampled stand-in for the %ux%u render target (format %lu) could not be made: 0x%lX; that target stays flat",
            (unsigned long)Samples, (unsigned)Desc->Width, (unsigned)Desc->Height, (unsigned long)Desc->Format, (unsigned long)Result);
    } else {
        Log("[aa] the %ux%u render target (format %lu) is now drawn with %lux multisampling and resolved when the game leaves it",
            (unsigned)Desc->Width, (unsigned)Desc->Height, (unsigned long)Desc->Format, (unsigned long)Samples);
    }
    IDirect3DSurface9_AddRef(Game);
    Shadows[Free].Game = Game; Shadows[Free].Shadow = Made; Shadows[Free].Width = Desc->Width; Shadows[Free].Height = Desc->Height;
    Shadows[Free].Format = Desc->Format; Shadows[Free].Samples = Samples;
    return Made;
}

/* The stand-in's picture into the game's texture. It goes through the original call: the watched one would come back here. */
static void ResolveCopy(void *Device) {
    if (!ActiveShadow) return;
    const HRESULT Result = OriginalStretchRect(Device, ActiveShadow, NULL, ActiveGame, NULL, D3DTEXF_NONE);
    if (Result < 0 && ResolveLines < MostLines) { ResolveLines++; Log("[aa] the resolve into the game's render target failed: 0x%lX", (unsigned long)Result); }
}

static void ResolveActive(void *Device) {
    ResolveCopy(Device);
    ActiveGame = ActiveShadow = NULL;
}

static HRESULT STDMETHODCALLTYPE WatchedSetRenderTarget(void *Self, DWORD Index, void *Surface) {
    if (Index != 0 || !Surface || SamplesInUse < 2) return OriginalSetRenderTarget(Self, Index, Surface);
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)Self;
    if (ActiveShadow && Surface != (void *)ActiveGame && Surface != (void *)ActiveShadow) ResolveActive(Device);   /* the game leaves the stand-in: its picture goes to the texture */
    /* The game keeps what GetRenderTarget gave it (the stand-in, while one is set) and sets that again when it returns from another target. */
    for (int Index = 0; Index < MostShadows; Index++) {
        if (Shadows[Index].Shadow != (IDirect3DSurface9 *)Surface) continue;
        const HRESULT Result = OriginalSetRenderTarget(Self, 0, Surface);
        if (Result >= 0) {
            ActiveGame = Shadows[Index].Game;
            ActiveShadow = Shadows[Index].Shadow;
            if (SavedDepth) {   /* its depth buffer is the game's, not a plain one */
                IDirect3DDevice9_SetDepthStencilSurface(Device, SavedDepth);
                IDirect3DSurface9_Release(SavedDepth);
                SavedDepth = NULL;
            }
        }
        return Result;
    }
    D3DSURFACE_DESC Target;
    if (IDirect3DSurface9_GetDesc((IDirect3DSurface9 *)Surface, &Target) < 0) return OriginalSetRenderTarget(Self, Index, Surface);
    if (Target.MultiSampleType != D3DMULTISAMPLE_NONE) {
        const HRESULT Result = OriginalSetRenderTarget(Self, Index, Surface);
        if (SavedDepth) {   /* back to the back buffer: the game's depth buffer goes back with it, empty because the frame's went to the plain ones */
            IDirect3DDevice9_SetDepthStencilSurface(Device, SavedDepth);
            IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0f, 0);
            IDirect3DSurface9_Release(SavedDepth);
            SavedDepth = NULL;
        }
        return Result;
    }
    /* A target without multisampling. The depth buffer it needs is the game's if the target is the screen's size. */
    IDirect3DSurface9 *Current = NULL;
    if (SavedDepth) { Current = SavedDepth; IDirect3DSurface9_AddRef(Current); }
    else if (IDirect3DDevice9_GetDepthStencilSurface(Device, &Current) < 0 || !Current) return OriginalSetRenderTarget(Self, Index, Surface);
    D3DSURFACE_DESC Depth;
    if (IDirect3DSurface9_GetDesc(Current, &Depth) < 0 || Depth.MultiSampleType == D3DMULTISAMPLE_NONE) {
        IDirect3DSurface9_Release(Current);
        return OriginalSetRenderTarget(Self, Index, Surface);
    }
    if ((Target.Usage & D3DUSAGE_RENDERTARGET) && Target.Width == Depth.Width && Target.Height == Depth.Height) {
        IDirect3DSurface9 *const Stand = ShadowFor(Device, (IDirect3DSurface9 *)Surface, &Target, Depth.MultiSampleType);
        if (Stand) {
            const HRESULT Result = OriginalSetRenderTarget(Self, Index, Stand);
            if (Result >= 0) {
                if (SavedDepth) {   /* the game's depth buffer, which fits the stand-in, comes back */
                    IDirect3DDevice9_SetDepthStencilSurface(Device, SavedDepth);
                    IDirect3DSurface9_Release(SavedDepth);
                    SavedDepth = NULL;
                }
                ActiveGame = (IDirect3DSurface9 *)Surface;
                ActiveShadow = Stand;
                IDirect3DSurface9_Release(Current);
                return Result;
            }
        }
    }
    const HRESULT Result = OriginalSetRenderTarget(Self, Index, Surface);
    if (Result < 0) { IDirect3DSurface9_Release(Current); return Result; }
    IDirect3DSurface9 *const Own = PlainDepthFor(Device, Target.Width, Target.Height, Depth.Format);
    if (TargetLines < MostLines) {
        TargetLines++;
        Log("[aa] render target %ux%u (format %lu, multisample %lu) set while the depth buffer has multisample %lu: %s",
            (unsigned)Target.Width, (unsigned)Target.Height, (unsigned long)Target.Format, (unsigned long)Target.MultiSampleType,
            (unsigned long)Depth.MultiSampleType, Own ? "its own depth buffer is used" : "no depth buffer of its own");
    }
    if (!Own) { IDirect3DSurface9_Release(Current); return Result; }
    if (!SavedDepth) SavedDepth = Current; else IDirect3DSurface9_Release(Current);
    IDirect3DDevice9_SetDepthStencilSurface(Device, Own);
    return Result;
}

/* The two copies that a multisampled source can break, written to the log when they fail. */
static HRESULT STDMETHODCALLTYPE WatchedStretchRect(void *Self, void *Source, const RECT *SourceRect, void *Target, const RECT *TargetRect, DWORD Filter) {
    if (ActiveShadow && (Source == (void *)ActiveGame || Target == (void *)ActiveGame)) ResolveCopy(Self);   /* the game reads or writes the texture of the target it is drawing */
    const HRESULT Result = OriginalStretchRect(Self, Source, SourceRect, Target, TargetRect, Filter);
    if (Result < 0 && SamplesInUse >= 2 && StretchLines < MostLines) {
        StretchLines++;
        D3DSURFACE_DESC From = {0}, To = {0};
        if (Source) IDirect3DSurface9_GetDesc((IDirect3DSurface9 *)Source, &From);
        if (Target) IDirect3DSurface9_GetDesc((IDirect3DSurface9 *)Target, &To);
        Log("[aa] StretchRect failed 0x%lX: %ux%u (format %lu, multisample %lu) to %ux%u (format %lu, multisample %lu)", (unsigned long)Result,
            (unsigned)From.Width, (unsigned)From.Height, (unsigned long)From.Format, (unsigned long)From.MultiSampleType,
            (unsigned)To.Width, (unsigned)To.Height, (unsigned long)To.Format, (unsigned long)To.MultiSampleType);
    }
    return Result;
}

static HRESULT STDMETHODCALLTYPE WatchedGetRenderTargetData(void *Self, void *Source, void *Target) {
    if (ActiveShadow && Source == (void *)ActiveGame) ResolveCopy(Self);
    const HRESULT Result = OriginalGetRenderTargetData(Self, Source, Target);
    if (Result < 0 && SamplesInUse >= 2 && DataLines < MostLines) {
        DataLines++;
        D3DSURFACE_DESC From = {0};
        if (Source) IDirect3DSurface9_GetDesc((IDirect3DSurface9 *)Source, &From);
        Log("[aa] GetRenderTargetData failed 0x%lX: from %ux%u (format %lu, multisample %lu)", (unsigned long)Result,
            (unsigned)From.Width, (unsigned)From.Height, (unsigned long)From.Format, (unsigned long)From.MultiSampleType);
    }
    return Result;
}

/* ---------------------------------------------------------------- The device */
static void LogBackBuffer(void *Device, const char *When) {
    IDirect3DSurface9 *Surface = NULL;
    D3DSURFACE_DESC Desc;
    if (IDirect3DDevice9_GetRenderTarget((IDirect3DDevice9 *)Device, 0, &Surface) < 0 || !Surface) return;
    if (IDirect3DSurface9_GetDesc(Surface, &Desc) >= 0)
        Log("[aa] %s: the back buffer is %ux%u with multisample type %lu, quality %lu", When, (unsigned)Desc.Width, (unsigned)Desc.Height,
            (unsigned long)Desc.MultiSampleType, (unsigned long)Desc.MultiSampleQuality);
    IDirect3DSurface9_Release(Surface);
}

static int PutHook(DWORD *Vtable, int Slot, void *Ours, void **Original) {
    *Original = (void *)(size_t)Vtable[Slot];
    const DWORD Value = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &Value, 4);
}

static void DeviceCreated(void *Device, HWND Window) {
    (void)Window;
    DWORD *const Vtable = *(DWORD **)Device;
    int Good = 1;
    Good &= PutHook(Vtable, DeviceSlotSetRenderTarget, (void *)WatchedSetRenderTarget, (void **)&OriginalSetRenderTarget);
    Good &= PutHook(Vtable, DeviceSlotStretchRect, (void *)WatchedStretchRect, (void **)&OriginalStretchRect);
    Good &= PutHook(Vtable, DeviceSlotGetRenderTargetData, (void *)WatchedGetRenderTargetData, (void **)&OriginalGetRenderTargetData);
    if (!Good) Log("[aa] some calls of the device could not be watched; render targets may keep the screen's depth buffer or stay without multisampling");
    LogBackBuffer(Device, "device made");
}

static void BeforePresent(void *Device) {
    ResolveActive(Device);
}

static void BeforeReset(void *Device) {
    (void)Device;
    ReleaseShadows();
    ReleasePlain();   /* the depth buffers are in the default pool: a Reset needs them released */
}

static void AfterReset(void *Device, long Result) {
    if (Result >= 0) LogBackBuffer(Device, "after Reset");
}

void RiotAntiAliasApply(void) {
    char Text[16];
    IniText("AdvancedVideo", "MSAA", "0", Text, sizeof Text);
    if (_stricmp(Text, "game") == 0) SamplesWanted = -1;
    else SamplesWanted = atoi(Text);
    if (SamplesWanted == 0) return;
    if (SamplesWanted == 1 || SamplesWanted < -1 || SamplesWanted > 16) {
        Log("[aa] [AdvancedVideo] MSAA \"%s\" is not 0, game or a number from 2 to 16; the game's own is kept", Text);
        SamplesWanted = 0;
        return;
    }
    if (SamplesWanted < 0 && !RiotSettingsAvailable()) {
        Log("[aa] [AdvancedVideo] MSAA=game: the choice of the configuration window is not known in this game yet, so a number is needed");
        SamplesWanted = 0;
        return;
    }
    static const RiotDeviceHooks Hooks = { DeviceCreated, BeforeReset, AfterReset, BeforePresent, ChangeParameters };
    if (!RiotDeviceWatch(&Hooks)) { Log("[aa] the device could not be watched; no multisampling"); SamplesWanted = 0; return; }
    if (SamplesWanted < 0) Log("[aa] multisampling follows the Anti-Aliasing choice of the configuration window ([AdvancedVideo] MSAA=game)");
    else Log("[aa] multisampling %dx wanted ([AdvancedVideo] MSAA)", SamplesWanted);
}
