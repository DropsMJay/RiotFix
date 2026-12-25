/*
 * RiotBloom - the game's bloom: off, on the whole scene, turned down, or a bloom of our own
 *
 * What the game has. It is a bloom of the lit objects only, picked by a mask, not of the whole picture (read in Ghidra, The Suffering,
 * and tried in play with Cheat Engine, 0.6.53 notes; Docs/Graphics.md has the whole account):
 *   FUN_0049D5D0 is the renderer's end-of-frame method, once a frame. It builds the alpha mask of the lit objects (FUN_0049C030,
 *   from the stencil), then, if the debug table's entry 0x39 is not 0, calls FUN_0048D0A0 at 0x49D625 with ecx = 0x5BA0A4,
 *   the bloom object, and then puts the scene texture on the back buffer.
 *   FUN_0048D0A0 (a thiscall, nothing on the stack) blurs the scene into three 256 x 256 render targets (the bloom object's
 *   fields 4 to 6, made by FUN_0048CCE0 with tex_CreateRenderTarget(0x100, 0x100, 0x20, 0x400001, 0)) in four passes of seven taps
 *   (a hexagon of offsets of radius 2, weights 0x40 and 0x48 grey), and draws the last one over the scene. Each tap is a quad
 *   (FUN_0048CF30: four vertices of x, y, z, rhw, diffuse, specular, u, v; the diffuse is the tap's weight) drawn with
 *   DrawPrimitiveUP in blend mode 2 (mat_ApplyBlendMode: SRCALPHA x ONE, added).
 *
 * The bloom object, a static one at 0x5BA0A4 (dwords): [0] a colour, 0xFFFFFFFF as the exe holds it and as it was in play, passed
 * as the colour of the quad of every pass and of the last one; [1] 2 (read in play, 0.6.53d: the blend mode of the last draw);
 * [2] 0; [3] 0; [4] to [6] the three targets. [3] and [2] both 0 make FUN_0048D0A0 read the debug table's entry 0x39 (read only at
 * 0x49D610 and 0x48D253, found by a search of the code and by the watch of Cheat Engine in play); any other value of either takes
 * the same branch as the entry being 2. In a whole session in play (menu to corridor) the fields never changed.
 *
 * What the device holds at the bloom's draw (read in play, 0.6.53d, 1920 x 1080): the render target is the scene, an offscreen
 * target of 1920 x 1080 in format 21 (A8R8G8B8, so it has an alpha channel, and the mask lives in it); the back buffer is format 22
 * (X8R8G8B8, no alpha). The bloom's three targets are 256 x 256, format 22, one level, default pool: no alpha, so a pass that
 * reads one of them sees an alpha of 1 and only the first pass, which reads the scene, is weighed by the mask.
 *
 * Which draws make the mask (read in Ghidra and measured with Cheat Engine, 0.6.53c; Docs/Graphics.md): the stencil, written by each
 * draw's stencil-pass operation, which FUN_0048FAB0 sets from the material: a material whose flag word has bit 0x4 REPLACEs the
 * stencil with 1 (it glows), an opaque one without it ZEROes it where it passes the depth test (it hides what glows behind it),
 * the others leave it (KEEP). In the corridor three materials glow, one of them the lamp glass (the tint 0xFF7F6B3F is its tint
 * 0xFFD67E halved).
 *
 * Measured in play (Cheat Engine, written while the game ran; the pictures are in the notes of 0.6.53):
 *   - entry 0x39 = 0: no bloom at all (the lamps have hard edges). = 1: the game's bloom, only round the lit objects. = 2: the
 *     bloom acts on the whole scene and the picture blows out. = 3: the same as 1. So the entry is a mode, not a scale.
 *   - [0] = 0xFF808080 with the entry at 1: the halo is much smaller. So [0] works as the bloom's intensity. The value stayed
 *     where it was written, the game did not put it back, and in the watch only FUN_0048D0A0 read it (at 0x48D52F once per pass
 *     and 0x48D5B7 once at the end: 4 to 1 in the counts).
 *
 * Measured in play with 0.6.53b (the pictures are in Docs/Graphics.md):
 *   - mode 1, intensity 0.25 / 0.5 / 0.75: the halo of the lamps almost goes / is soft / is clearly there. A steady climb.
 *   - mode 2, intensity 0.75: the picture and the menus are washed out. 0.25 and 0.1: a soft warm veil over everything; the lamps
 *     get no halo of their own. The doubled text in the main menu is the menu's own effect, not the bloom.
 *   So mode 2 is a veil, not a bloom: the game's blur has no brightness cut (nothing in FUN_0048D0A0 as read), so it adds the
 *   blur of dark and bright alike.
 *
 * What it does, with the call at 0x49D625 redirected to a function of this module, so nothing in the engine is patched and the
 * game's own value is put back after each draw:
 *   [AdvancedVideo] iBloom = 0   the bloom is not drawn at all (what the entry at 0 does).
 *                         1   the game's own (the default).
 *                         2   (removed in 0.6.58c: a veil over the whole scene, not a bloom; the value now falls back to 1)
 *                         3   a bloom of our own (0.6.53), described below. The game's is not drawn.
 *   [AdvancedVideo] fBloomIntensity  0.0 to 1.0 in mode 1: the red, green and blue of [0] multiplied by it during the call
 *                         (the alpha is left as it is). 1.0 is the game's own. It cannot go above the game's 0xFF. In mode 3 it
 *                         is the gain the blurred bright parts are added to the scene with, 0.0 to 4.0.
 *
 * The bloom of our own (mode 3), tried in play in the lit corridor of The Suffering (0.6.53e); the numbers are starting values. Steps, once a frame, all on the
 * device the game made, with Direct3D 9's fixed pipeline (no shader):
 *   1. The scene (the current render target) is reduced twice by StretchRect, each time to half (a 2 x 2 average), into two
 *      A8R8G8B8 targets, so the mask in the alpha channel is carried along as a coverage. A scene without alpha has no mask:
 *      then the whole scene is looked at, whatever iBloomMask says.
 *   2. The bright pass: the quarter-size picture minus the threshold (colour operation SUBTRACT with the texture factor, which
 *      the pipeline clips at 0), times 1 / (1 - threshold) (MODULATE4X with a grey diffuse of 1 / (4 (1 - threshold))), and, if the
 *      mask is on, times the mask (the blend SRCALPHA x ZERO, with the alpha taken from the texture).
 *   3. A level count (iBloomLevels, 1 to 4) of blurs, each half the size of the one before: a Gaussian of 9 taps in each
 *      direction drawn as 5 quads read with the bilinear filter in between the texels (offsets 0, 1.3846 and 3.2308 texels, weights
 *      0.2270, 0.3162 and 0.0703), added into a cleared target. Each level is made from the blurred one before it.
 *   4. The levels are added to the scene, red, green and blue only (the alpha, the mask, is left), each upscaled by the bilinear
 *      filter and multiplied by fBloomIntensity.
 *   The targets are the shape of the screen, a quarter of it down to a sixteenth for four levels, not 256 x 256 whatever the
 *   screen, so the halo is round on a wide screen (the game's is 1.78 times wider than tall at 16:9).
 *   Before, the device's states are captured with a state block (D3DSBT_ALL), as the soft shadows do, and put back after, with
 *   the render target; the watchers of the device (the flashlight's pixel path) are told to leave the states alone meanwhile
 *   (RiotFlashlightShadowHold), because a state block puts the game's shader back without going through them. If a step fails
 *   three frames in a row, the game's own bloom is drawn from then on and the log says why.
 *   [AdvancedVideo] fBloomThreshold 0.0 to 0.75, how bright a colour must be (each of red, green and blue) before it counts.
 *   [AdvancedVideo] iBloomLevels    1 to 4, how many blurs, each twice as wide as the one before.
 *   [AdvancedVideo] iBloomMask      1 = only what the game's mask picks (the lit objects) can bloom; 0 = anything bright.
 *
 * [Debug] iLogBloom also writes, once, what the device holds at the first draw (the render target, the back buffer, the viewport) and,
 * after the draw, the size and format of the bloom's three targets. The targets are read through the texture wrapper's pointer
 * at +0x64 (read in Ghidra, run in 0.6.53d: it works), with the pointers checked first.
 *
 * Licence: MIT
 */
#define COBJMACROS
#include "RiotCore.h"
#include "RiotBloom.h"
#include "RiotLive.h"
#include "RiotDevice.h"
#include "RiotFlashlightShadow.h"
#include <d3d9.h>
#include <stdio.h>
#include <string.h>

enum { BloomOff = 0, BloomGame = 1, BloomOwn = 3 };   /* 2, a veil over the whole scene, is gone (0.6.58c): it was not a bloom */
enum { ColourField = 0, FieldCount = 4, MostLines = 16 };
enum { MostLevels = 4, MostFailures = 3, BlurTaps = 3, SmallestSide = 4 };

typedef struct {
    DWORD DrawCall;   /* the one call of the bloom's draw function, in the renderer's end-of-frame method */
    DWORD Draw;       /* the bloom's draw function: a thiscall with the bloom object in ecx, nothing on the stack */
} BloomAddresses;

static const BloomAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x49D625, 0x48D0A0 },
    [GameTTB] = { 0x4A2385, 0x494690 },   /* Ties That Bind (read in Ghidra, 0.6.66b): FUN_00494690 is the same draw (__fastcall with the object in ecx, nothing on the stack: 0xFF484848 and 0xFF404040 taps, 7 per pass, 4 passes, three targets at +0x14, +0x18, +0x1c); its only caller is the call at 0x4A2385. Its colour field is NOT read there (the intensity of mode 1 has no effect in this game; 0, 1 and 3 work) */
};

typedef void (ThisCall *BloomDrawFunctionType)(unsigned *);
static BloomDrawFunctionType OriginalDraw;
static int Mode = BloomGame, Logging, Installed;
static void (*ScenePass)(void *Device);
static float Intensity = 1.0f, Threshold = 0.02f;
static int WantedLevels = 3, UseMask = 1;
static unsigned Draws, Lines, Seen[FieldCount];
static int SeenKnown;
static void *GameDevice;
static int SceneLogged, TargetsLogged;
enum { TextureWrapperPointer = 0x64, TextureVtableSlots = 18, FirstTargetField = 4, TargetCount = 3 };

/* ---------------------------------------------------------------- Our own bloom's targets */

typedef struct {
    IDirect3DTexture9 *Texture;
    IDirect3DSurface9 *Surface;
    unsigned Width, Height;
} Target;

static Target Half, Quarter, Bright[MostLevels], Blurred[MostLevels];
static unsigned SceneWidth, SceneHeight;
static D3DFORMAT SceneFormat;
static int LevelCount, OwnFailures, OwnGivenUp, NoAlphaTold;
static IDirect3DStateBlock9 *Saved;

static void ReleaseTarget(Target *T) {
    if (T->Surface) IDirect3DSurface9_Release(T->Surface);
    if (T->Texture) IDirect3DTexture9_Release(T->Texture);
    memset(T, 0, sizeof *T);
}

static int MakeTarget(IDirect3DDevice9 *Device, Target *T, unsigned Width, unsigned Height, D3DFORMAT Format) {
    memset(T, 0, sizeof *T);
    if (FAILED(IDirect3DDevice9_CreateTexture(Device, Width, Height, 1, D3DUSAGE_RENDERTARGET, Format, D3DPOOL_DEFAULT, &T->Texture, NULL)) || !T->Texture) {
        T->Texture = NULL;
        return 0;
    }
    if (FAILED(IDirect3DTexture9_GetSurfaceLevel(T->Texture, 0, &T->Surface)) || !T->Surface) { ReleaseTarget(T); return 0; }
    T->Width = Width; T->Height = Height;
    return 1;
}

static void ReleaseTargets(void) {
    ReleaseTarget(&Half);
    ReleaseTarget(&Quarter);
    for (int I = 0; I < MostLevels; I++) { ReleaseTarget(&Bright[I]); ReleaseTarget(&Blurred[I]); }
    LevelCount = 0;
    SceneWidth = SceneHeight = 0;
}

/* Gives back everything that lives in the default pool (before the device is reset). */
static void ReleaseOwn(void) {
    ReleaseTargets();
    if (Saved) { IDirect3DStateBlock9_Release(Saved); Saved = NULL; }
}

static unsigned HalfOf(unsigned Size) { return Size > 1 ? (Size + 1) / 2 : 1; }

/* The chain for a scene of this size: half, quarter, then WantedLevels pairs (the bright pass and the blur's other half) from the quarter down. */
static int BuildTargets(IDirect3DDevice9 *Device, const D3DSURFACE_DESC *Scene) {
    ReleaseTargets();
    unsigned Width = HalfOf(Scene->Width), Height = HalfOf(Scene->Height);
    if (!MakeTarget(Device, &Half, Width, Height, D3DFMT_A8R8G8B8)) return 0;
    Width = HalfOf(Width); Height = HalfOf(Height);
    if (!MakeTarget(Device, &Quarter, Width, Height, D3DFMT_A8R8G8B8)) return 0;
    for (int Level = 0; Level < WantedLevels; Level++) {
        if (Level > 0) { Width = HalfOf(Width); Height = HalfOf(Height); }
        if (Width < SmallestSide || Height < SmallestSide) break;
        if (!MakeTarget(Device, &Bright[Level], Width, Height, D3DFMT_X8R8G8B8) || !MakeTarget(Device, &Blurred[Level], Width, Height, D3DFMT_X8R8G8B8)) return 0;
        LevelCount++;
    }
    if (LevelCount == 0) return 0;
    SceneWidth = Scene->Width; SceneHeight = Scene->Height; SceneFormat = Scene->Format;
    return 1;
}

/* ---------------------------------------------------------------- Our own bloom's drawing */

typedef struct { float X, Y, Z, Rhw; DWORD Colour; float U, V; } Vertex;
enum { VertexFormat = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1 };

/* A grey with an alpha of 255, from 0.0 to 1.0. */
static DWORD Grey(float Value) {
    int Byte = (int)(Value * 255.0f + 0.5f);
    if (Byte < 0) Byte = 0;
    if (Byte > 255) Byte = 255;
    return 0xFF000000u | ((DWORD)Byte * 0x010101u);
}

/* One quad over the whole of the current render target (Width x Height), the texture's rectangle U0,V0 to U1,V1 on it. The half texel of
   Direct3D 9 is taken off, so that one texel of the source lands on one pixel when the two are the same size. */
static HRESULT Quad(IDirect3DDevice9 *Device, unsigned Width, unsigned Height, float U0, float V0, float U1, float V1, DWORD Colour) {
    const float Right = (float)Width - 0.5f, Bottom = (float)Height - 0.5f;
    const Vertex Corners[4] = {
        { -0.5f, -0.5f, 0.0f, 1.0f, Colour, U0, V0 }, { Right, -0.5f, 0.0f, 1.0f, Colour, U1, V0 },
        { -0.5f, Bottom, 0.0f, 1.0f, Colour, U0, V1 }, { Right, Bottom, 0.0f, 1.0f, Colour, U1, V1 },
    };
    return IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Corners, sizeof(Vertex));
}

static void Stage(IDirect3DDevice9 *Device, DWORD Index, DWORD ColourOp, DWORD Colour1, DWORD Colour2, DWORD AlphaOp, DWORD Alpha1) {
    IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_COLOROP, ColourOp);
    IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_COLORARG1, Colour1);
    IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_COLORARG2, Colour2);
    IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_ALPHAOP, AlphaOp);
    IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_ALPHAARG1, Alpha1);
    IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_TEXCOORDINDEX, 0);
    IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
}

static void StagesAfter(IDirect3DDevice9 *Device, DWORD First) {   /* nothing past the stages the pass uses */
    for (DWORD Index = First; Index < First + 2; Index++) {
        IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_COLOROP, D3DTOP_DISABLE);
        IDirect3DDevice9_SetTextureStageState(Device, Index, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    }
}

/* What every pass shares: no shader, no depth, no stencil, no alpha test, no cull, no fog, the whole of the target, a bilinear clamped sampler. */
static void SetCommonState(IDirect3DDevice9 *Device) {
    IDirect3DDevice9_SetVertexShader(Device, NULL);
    IDirect3DDevice9_SetPixelShader(Device, NULL);
    IDirect3DDevice9_SetFVF(Device, VertexFormat);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_STENCILENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SPECULARENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_FOGENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CLIPPLANEENABLE, 0);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_FILLMODE, D3DFILL_SOLID);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SHADEMODE, D3DSHADE_GOURAUD);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRGBWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_WRAP0, 0);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, FALSE);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_SRGBTEXTURE, FALSE);
    IDirect3DDevice9_SetTexture(Device, 1, NULL);
}

/* The quarter-size picture, minus the threshold, times 1 / (1 - threshold), times the mask when it is used, into the first level. */
static HRESULT BrightPass(IDirect3DDevice9 *Device, int UsesMask) {
    HRESULT Hr = IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Quarter.Texture);
    if (SUCCEEDED(Hr)) Hr = IDirect3DDevice9_SetRenderTarget(Device, 0, Bright[0].Surface);
    if (FAILED(Hr)) return Hr;
    IDirect3DDevice9_SetRenderState(Device, D3DRS_TEXTUREFACTOR, Grey(Threshold));
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, UsesMask ? TRUE : FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_ZERO);
    Stage(Device, 0, D3DTOP_SUBTRACT, D3DTA_TEXTURE, D3DTA_TFACTOR, D3DTOP_SELECTARG1, D3DTA_TEXTURE);
    Stage(Device, 1, D3DTOP_MODULATE4X, D3DTA_CURRENT, D3DTA_DIFFUSE, D3DTOP_SELECTARG1, D3DTA_CURRENT);
    StagesAfter(Device, 2);
    return Quad(Device, Bright[0].Width, Bright[0].Height, 0.0f, 0.0f, 1.0f, 1.0f, Grey(1.0f / (4.0f * (1.0f - Threshold))));
}

/* From into To (the same size) with a Gaussian of 9 taps along one direction, as 5 bilinear reads added into a cleared target. */
static HRESULT BlurPass(IDirect3DDevice9 *Device, const Target *From, const Target *To, int Horizontal) {
    static const float Offsets[BlurTaps] = { 0.0f, 1.3846153846f, 3.2307692308f };
    static const float Weights[BlurTaps] = { 0.2270270270f, 0.3162162162f, 0.0702702703f };
    HRESULT Hr = IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)From->Texture);
    if (SUCCEEDED(Hr)) Hr = IDirect3DDevice9_SetRenderTarget(Device, 0, To->Surface);
    if (SUCCEEDED(Hr)) Hr = IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
    if (FAILED(Hr)) return Hr;
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, TRUE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_ONE);
    Stage(Device, 0, D3DTOP_MODULATE, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_SELECTARG1, D3DTA_TEXTURE);
    StagesAfter(Device, 1);
    const float Texel = 1.0f / (float)(Horizontal ? From->Width : From->Height);
    for (int Tap = 0; SUCCEEDED(Hr) && Tap < BlurTaps; Tap++) {
        for (int Side = 0; SUCCEEDED(Hr) && Side < (Tap == 0 ? 1 : 2); Side++) {
            const float Shift = (Side == 0 ? Offsets[Tap] : -Offsets[Tap]) * Texel;
            Hr = Horizontal ? Quad(Device, To->Width, To->Height, Shift, 0.0f, 1.0f + Shift, 1.0f, Grey(Weights[Tap]))
                            : Quad(Device, To->Width, To->Height, 0.0f, Shift, 1.0f, 1.0f + Shift, Grey(Weights[Tap]));
        }
    }
    return Hr;
}

/* Every level, upscaled by the bilinear filter, added to the scene: red, green and blue only, so the alpha (the mask) stays. */
static HRESULT CompositePass(IDirect3DDevice9 *Device, IDirect3DSurface9 *Scene, unsigned Width, unsigned Height) {
    HRESULT Hr = IDirect3DDevice9_SetRenderTarget(Device, 0, Scene);
    if (FAILED(Hr)) return Hr;
    IDirect3DDevice9_SetRenderState(Device, D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHABLENDENABLE, TRUE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_SRCBLEND, D3DBLEND_ONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_DESTBLEND, D3DBLEND_ONE);
    Stage(Device, 0, D3DTOP_MODULATE4X, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_SELECTARG1, D3DTA_TEXTURE);
    StagesAfter(Device, 1);
    for (int Level = 0; SUCCEEDED(Hr) && Level < LevelCount; Level++) {
        Hr = IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Bright[Level].Texture);
        if (SUCCEEDED(Hr)) Hr = Quad(Device, Width, Height, 0.0f, 0.0f, 1.0f, 1.0f, Grey(Intensity / 4.0f));
    }
    return Hr;
}

static int OwnFailed(const char *Step, HRESULT Hr) {
    Log("[bloom] our own bloom: %s failed (0x%08lX)%s", Step, (unsigned long)Hr, ++OwnFailures >= MostFailures ? "" : "; tried again next frame");
    if (OwnFailures >= MostFailures) {
        OwnGivenUp = 1;
        Log("Bloom: our own bloom failed %d frames in a row; the game's own bloom is drawn from now on", OwnFailures);
    }
    return 0;
}

/* Draws the bloom of our own over the scene. Returns 1 when it did; 0 when it could not (the device is left as it was, and the game's own bloom is drawn). */
static int OwnDraw(void) {
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)GameDevice;
    if (!Device || OwnGivenUp) return 0;
    IDirect3DSurface9 *Scene = NULL;
    D3DSURFACE_DESC Desc;
    if (FAILED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Scene)) || !Scene) return 0;
    IDirect3DSurface9_GetDesc(Scene, &Desc);
    if (Desc.MultiSampleType != D3DMULTISAMPLE_NONE || Desc.Width < 16 || Desc.Height < 16) {
        Log("[bloom] our own bloom: the scene is %ux%u with multisample %lu; the game's own bloom is drawn", (unsigned)Desc.Width, (unsigned)Desc.Height, (unsigned long)Desc.MultiSampleType);
        OwnGivenUp = 1;
        IDirect3DSurface9_Release(Scene);
        return 0;
    }

    int Result = 0, Held = 0;
    HRESULT Hr = D3D_OK;
    const char *Step = "targets";
    if (LevelCount == 0 || Desc.Width != SceneWidth || Desc.Height != SceneHeight || Desc.Format != SceneFormat) {
        if (!BuildTargets(Device, &Desc)) {
            ReleaseTargets();
            OwnFailed("making the targets", E_OUTOFMEMORY);
            IDirect3DSurface9_Release(Scene);
            return 0;
        }
        Log("[bloom] our own bloom: scene %ux%u format %lu; targets %ux%u and %ux%u, %d level(s) from %ux%u, threshold %g, mask %s, intensity %g",
            (unsigned)Desc.Width, (unsigned)Desc.Height, (unsigned long)Desc.Format, Half.Width, Half.Height, Quarter.Width, Quarter.Height, LevelCount,
            Bright[0].Width, Bright[0].Height, (double)Threshold, UseMask ? "on" : "off", (double)Intensity);
    }
    const int UsesMask = UseMask && Desc.Format == D3DFMT_A8R8G8B8;
    if (UseMask && !UsesMask && !NoAlphaTold) { NoAlphaTold = 1; Log("[bloom] our own bloom: the scene has no alpha channel (format %lu), so there is no mask: anything bright blooms", (unsigned long)Desc.Format); }

    if (!Saved) Hr = IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Saved);   /* it holds the states as they are now */
    else Hr = IDirect3DStateBlock9_Capture(Saved);
    if (FAILED(Hr) || !Saved) { Saved = NULL; OwnFailed("capturing the states", FAILED(Hr) ? Hr : E_FAIL); IDirect3DSurface9_Release(Scene); return 0; }

    RiotFlashlightShadowHold(1);
    Held = 1;
    SetCommonState(Device);
    Step = "the reduction of the scene";
    Hr = IDirect3DDevice9_StretchRect(Device, Scene, NULL, Half.Surface, NULL, D3DTEXF_LINEAR);
    if (SUCCEEDED(Hr)) Hr = IDirect3DDevice9_StretchRect(Device, Half.Surface, NULL, Quarter.Surface, NULL, D3DTEXF_LINEAR);
    if (SUCCEEDED(Hr)) { Step = "the bright pass"; Hr = BrightPass(Device, UsesMask); }
    for (int Level = 0; SUCCEEDED(Hr) && Level < LevelCount; Level++) {
        Step = "a blur";
        Hr = BlurPass(Device, &Bright[Level], &Blurred[Level], 1);
        if (SUCCEEDED(Hr)) Hr = BlurPass(Device, &Blurred[Level], &Bright[Level], 0);
        if (SUCCEEDED(Hr) && Level + 1 < LevelCount) {
            Step = "the reduction of a level";
            Hr = IDirect3DDevice9_StretchRect(Device, Bright[Level].Surface, NULL, Bright[Level + 1].Surface, NULL, D3DTEXF_LINEAR);
        }
    }
    if (SUCCEEDED(Hr)) { Step = "the addition to the scene"; Hr = CompositePass(Device, Scene, Desc.Width, Desc.Height); }

    IDirect3DDevice9_SetRenderTarget(Device, 0, Scene);   /* whatever happened, the scene is the target again, and then the states the game had */
    IDirect3DStateBlock9_Apply(Saved);
    if (Held) RiotFlashlightShadowHold(0);
    IDirect3DSurface9_Release(Scene);
    if (FAILED(Hr)) return OwnFailed(Step, Hr);
    OwnFailures = 0;
    Result = 1;
    return Result;
}

/* ---------------------------------------------------------------- The device and the measurements */

static void DeviceCreated(void *Device, HWND Window) { (void)Window; GameDevice = Device; }
static void BeforeReset(void *Device) { (void)Device; ReleaseOwn(); }

static void LogSurface(const char *What, IDirect3DSurface9 *Surface) {
    D3DSURFACE_DESC Desc;
    if (!Surface || FAILED(IDirect3DSurface9_GetDesc(Surface, &Desc))) { Log("[bloom] %s: not available", What); return; }
    Log("[bloom] %s: %ux%u, format %lu, multisample %lu, usage 0x%lX, pool %lu", What, Desc.Width, Desc.Height, (unsigned long)Desc.Format,
        (unsigned long)Desc.MultiSampleType, (unsigned long)Desc.Usage, (unsigned long)Desc.Pool);
}

/* What the device holds when the bloom is drawn: the scene's target (an offscreen texture, if the scene is not drawn on the back buffer). */
static void LogScene(void) {
    IDirect3DDevice9 *const Device = (IDirect3DDevice9 *)GameDevice;
    if (!Device) return;
    SceneLogged = 1;
    IDirect3DSurface9 *Target = NULL, *Back = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Target)) && Target) {
        LogSurface("render target at the bloom's draw", Target);
        IDirect3DSurface9_Release(Target);
    } else Log("[bloom] render target at the bloom's draw: not available");
    if (SUCCEEDED(IDirect3DDevice9_GetBackBuffer(Device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &Back)) && Back) {
        LogSurface("back buffer", Back);
        IDirect3DSurface9_Release(Back);
    }
    D3DVIEWPORT9 View;
    if (SUCCEEDED(IDirect3DDevice9_GetViewport(Device, &View)))
        Log("[bloom] viewport at the bloom's draw: %lux%lu at %lu,%lu", (unsigned long)View.Width, (unsigned long)View.Height, (unsigned long)View.X, (unsigned long)View.Y);
}

/* The bloom's own targets, once the first draw has made them (fields 4 to 6 hold the engine's wrappers). */
static void LogTargets(const unsigned *Bloom) {
    TargetsLogged = 1;
    for (int I = 0; I < TargetCount; I++) {
        const uintptr_t Wrapper = (uintptr_t)Bloom[FirstTargetField + I];
        char What[40];
        snprintf(What, sizeof What, "bloom target %d", I);
        if (!Wrapper || IsBadReadPtr((const void *)(Wrapper + TextureWrapperPointer), sizeof(void *))) { Log("[bloom] %s: not made (wrapper 0x%08X)", What, (unsigned)Wrapper); continue; }
        IDirect3DTexture9 *const Texture = *(IDirect3DTexture9 *const *)(Wrapper + TextureWrapperPointer);
        if (!Texture || IsBadReadPtr(Texture, sizeof(void *)) || IsBadReadPtr(*(void *const *)Texture, TextureVtableSlots * sizeof(void *))) {
            Log("[bloom] %s: no Direct3D texture at wrapper+0x%X", What, TextureWrapperPointer);
            continue;
        }
        D3DSURFACE_DESC Desc;
        if (FAILED(IDirect3DTexture9_GetLevelDesc(Texture, 0, &Desc))) { Log("[bloom] %s: GetLevelDesc failed", What); continue; }
        Log("[bloom] %s: %ux%u, format %lu, usage 0x%lX, pool %lu, %lu level(s)", What, Desc.Width, Desc.Height, (unsigned long)Desc.Format,
            (unsigned long)Desc.Usage, (unsigned long)Desc.Pool, (unsigned long)IDirect3DTexture9_GetLevelCount(Texture));
    }
}

/* Red, green and blue multiplied by Scale (0 to 1); the alpha is not touched. */
static unsigned ScaleColour(unsigned Colour, float Scale) {
    unsigned Result = Colour & 0xFF000000u;
    for (int Shift = 0; Shift < 24; Shift += 8) {
        float Channel = (float)((Colour >> Shift) & 0xFF) * Scale + 0.5f;
        if (Channel > 255.0f) Channel = 255.0f;
        Result |= (unsigned)Channel << Shift;
    }
    return Result;
}

static void ThisCall BloomDraw(unsigned *Bloom) {
    Draws++;
    if (ScenePass && GameDevice) ScenePass(GameDevice);
    if (Logging && (!SeenKnown || memcmp(Seen, Bloom, sizeof Seen) != 0)) {
        if (Lines < MostLines) {
            Lines++;
            Log("[bloom] draw %u: the game's bloom object: colour 0x%08X, [1] %u, [2] %u, [3] %u%s", Draws, Bloom[0], Bloom[1], Bloom[2], Bloom[3],
                SeenKnown ? " (changed)" : "");
            if (Lines == MostLines) Log("[bloom] enough lines written; further changes are not logged");
        }
        memcpy(Seen, Bloom, sizeof Seen);
        SeenKnown = 1;
    }
    if (Logging && !SceneLogged) LogScene();
    if (Mode == BloomOff) return;
    if (Mode == BloomOwn && OwnDraw()) return;   /* when it could not, the game's own is drawn below */
    const unsigned Colour = Bloom[ColourField];
    if (Intensity < 1.0f) Bloom[ColourField] = ScaleColour(Colour, Intensity);
    OriginalDraw(Bloom);
    Bloom[ColourField] = Colour;
    if (Logging && !TargetsLogged) LogTargets(Bloom);
}

/* Puts the redirect of the bloom's draw call in (once). Also what a scene pass needs: that call is the one place where the scene is finished and the interface is not drawn yet. */
static int InstallRedirect(void) {
    if (Installed) return 1;
    const BloomAddresses *const A = &Addresses[CurrentGame];
    if (!A->DrawCall) { Log("Bloom: not available in this game yet"); return 0; }
    OriginalDraw = (BloomDrawFunctionType)A->Draw;
    {
        static const RiotDeviceHooks Hooks = { .Created = DeviceCreated, .BeforeReset = BeforeReset };
        if (!RiotDeviceWatch(&Hooks)) {
            Log("[bloom] the device could not be watched; %s", Mode == BloomOwn ? "our own bloom cannot be drawn, the game's own is used" : "the render target is not logged");
            if (Mode == BloomOwn) OwnGivenUp = 1;
        }
    }
    char What[160];
    if (Mode == BloomOwn) snprintf(What, sizeof What, "a bloom of our own (threshold %g, %d level(s), mask %s)", (double)Threshold, WantedLevels, UseMask ? "on" : "off");
    else snprintf(What, sizeof What, "%s", Mode == BloomOff ? "off" : "the game's own");
    Installed = RedirectCall(A->DrawCall, A->Draw, (DWORD)BloomDraw);
    Log("Bloom: %s, intensity %g%s%s: %s", What, (double)Intensity,
        Logging ? " (the bloom object, the render target and the bloom's targets logged)" : "", ScenePass ? " (with a scene pass before it)" : "", Installed ? "ok" : "FAILED (unexpected call site)");
    return Installed;
}

/* Runs Pass(device) every frame at the bloom's call, before the bloom: the scene is finished and the interface is not drawn yet. One pass. */
int RiotBloomScenePass(void (*Pass)(void *Device)) {
    if (CurrentGame == GameUnknown) return 0;
    ScenePass = Pass;
    return InstallRedirect();
}

void RiotBloomApply(void) {
    if (CurrentGame == GameUnknown) return;
    Mode = IniInt("AdvancedVideo", "Bloom", BloomGame);
    Intensity = IniFloat("AdvancedVideo", "BloomIntensity", 1.0f);
    Threshold = IniFloat("AdvancedVideo", "BloomThreshold", 0.02f);
    WantedLevels = IniInt("AdvancedVideo", "BloomLevels", 3);
    UseMask = IniInt("AdvancedVideo", "BloomMask", 1) != 0;
    Logging = IniInt("Debug", "LogBloom", 0);
    {   /* always written, so the log shows what the .ini gave even when nothing is installed */
        char Raw[16];
        const int Found = IniFind("Debug", 'i', "LogBloom", Raw, sizeof Raw);
        Log("Bloom: settings read from the .ini: iBloom %d, fBloomIntensity %g, fBloomThreshold %g, iBloomLevels %d, iBloomMask %d, iLogBloom %s (used as %d)",
            Mode, (double)Intensity, (double)Threshold, WantedLevels, UseMask, Found ? Raw : "missing", Logging);
    }
    if (Mode < BloomOff || Mode > BloomOwn) { Log("Bloom: iBloom %d is not 0, 1 or 3; the game's own is used", Mode); Mode = BloomGame; }
    if (!(Intensity >= 0.0f)) Intensity = 0.0f;   /* also a number that is not one */
    const float MostIntensity = Mode == BloomOwn ? 4.0f : 1.0f;
    if (Intensity > MostIntensity) {
        Log("Bloom: fBloomIntensity %g is above %g, which is the most %s; %g is used", (double)Intensity, (double)MostIntensity,
            Mode == BloomOwn ? "our own bloom takes" : "the game's colour holds", (double)MostIntensity);
        Intensity = MostIntensity;
    }
    if (!(Threshold >= 0.0f)) Threshold = 0.0f;
    if (Threshold > 0.75f) { Log("Bloom: fBloomThreshold %g is above 0.75; 0.75 is used", (double)Threshold); Threshold = 0.75f; }
    if (WantedLevels < 1 || WantedLevels > MostLevels) {
        Log("Bloom: iBloomLevels %d is not 1 to %d; %d is used", WantedLevels, (int)MostLevels, WantedLevels < 1 ? 1 : (int)MostLevels);
        WantedLevels = WantedLevels < 1 ? 1 : MostLevels;
    }
    if (Mode == BloomGame && Intensity >= 1.0f && !Logging) return;   /* the game's own: nothing to install */
    /* 0.6.66j: live in the window. The threshold and the intensity are read at every draw of our own bloom; the game's own bloom has only the intensity. */
    if (Mode == BloomOwn) RiotLiveRegister("Bloom", "Threshold (how bright a colour must be before it blooms)", "AdvancedVideo", "fBloomThreshold", &Threshold, 0.0f, 0.75f, 0.02f);
    if (Mode != BloomOff) RiotLiveRegister("Bloom", Mode == BloomOwn ? "Intensity (the gain of the blurred bright parts)" : "Intensity (the game's bloom, 0 to 1)", "AdvancedVideo", "fBloomIntensity", &Intensity, 0.0f, Mode == BloomOwn ? 4.0f : 1.0f, 1.0f);
    InstallRedirect();
}

