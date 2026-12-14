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
 *   - There are no shadow volumes and no blob shadows. The stencil states the game sets are the glow's mask.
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
 *   [Debug] ShadowDraws = 1     (2 = also the draws themselves, of the first 3 frames with 5 or more of them) watches the vertex shader the receivers are drawn with (found by the constants it reads: c55 to
 *                               c59, which no other shader of the game touches) and, for the draws made with it, writes to the
 *                               log each distinct set of states: the render target, the render states that matter for a
 *                               blend, and for the first three stages the texture bound, the stage states and the sampler
 *                               states. A summary of how many receiver draws a frame holds comes after 120, 600 and 3000.
 *
 * Measure with [AdvancedVideo] MSAA = 0, so that nothing stands in for the targets that are read.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotShadowTrace.h"
#include "RiotDevice.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define COBJMACROS
#include <d3d9.h>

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

static int SettingsRead, DumpCount, DumpSkip, DrawsWanted;

static void ReadSettings(void) {
    if (SettingsRead) return;
    SettingsRead = 1;
    DumpCount = IniInt("Debug", "ShadowDump", 0);
    DumpSkip = IniInt("Debug", "ShadowDumpSkip", 0);
    DrawsWanted = IniInt("Debug", "ShadowDraws", 0);
    if (DumpCount < 0) DumpCount = 0;
    if (DumpCount > 64) DumpCount = 64;
    if (DumpSkip < 0) DumpSkip = 0;
}

int RiotShadowTraceDumpWanted(void) { ReadSettings(); return DumpCount > 0; }

/* ================================================================ The shadow textures, written out */
static int Pending;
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

static void Dump(IDirect3DDevice9 *Device, unsigned Number, unsigned Pass) {
    IDirect3DSurface9 *Target = NULL, *Copy = NULL;
    D3DSURFACE_DESC Desc;
    D3DLOCKED_RECT Locked;
    int IsLocked = 0;
    HRESULT Hr = IDirect3DDevice9_GetRenderTarget(Device, 0, &Target);
    if (FAILED(Hr) || !Target) { Log("[shadow] dump %u: GetRenderTarget failed (0x%08lx)", Number, (unsigned long)Hr); return; }
    IDirect3DSurface9_GetDesc(Target, &Desc);
    if (Desc.MultiSampleType != D3DMULTISAMPLE_NONE ||
        (Desc.Format != D3DFMT_X8R8G8B8 && Desc.Format != D3DFMT_A8R8G8B8) || Desc.Width > MostWidth) {
        Log("[shadow] dump %u: the target is %ux%u, format %lu, multisample %lu: not written (a 32-bit target without multisampling is expected)",
            Number, (unsigned)Desc.Width, (unsigned)Desc.Height, (unsigned long)Desc.Format, (unsigned long)Desc.MultiSampleType);
        goto Done;
    }
    Hr = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, Desc.Width, Desc.Height, Desc.Format, D3DPOOL_SYSTEMMEM, &Copy, NULL);
    if (FAILED(Hr)) { Log("[shadow] dump %u: CreateOffscreenPlainSurface failed (0x%08lx)", Number, (unsigned long)Hr); goto Done; }
    Hr = IDirect3DDevice9_GetRenderTargetData(Device, Target, Copy);
    if (FAILED(Hr)) { Log("[shadow] dump %u: GetRenderTargetData failed (0x%08lx)", Number, (unsigned long)Hr); goto Done; }
    Hr = IDirect3DSurface9_LockRect(Copy, &Locked, NULL, D3DLOCK_READONLY);
    if (FAILED(Hr)) { Log("[shadow] dump %u: LockRect failed (0x%08lx)", Number, (unsigned long)Hr); goto Done; }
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
    Log("[shadow] dump %u (shadow pass %u): %ux%u, format %lu; background 0x%06lX; %lu of %lu pixels differ (%.2f%%)",
        Number, Pass, (unsigned)Desc.Width, (unsigned)Desc.Height, (unsigned long)Desc.Format, (unsigned long)Background, Differ,
        Total, Total ? 100.0 * Differ / Total : 0.0);
    if (Differ) {
        Log("[shadow]   they lie in x %u..%u, y %u..%u%s", (unsigned)MinX, (unsigned)MaxX, (unsigned)MinY, (unsigned)MaxY,
            (MinX == 0 || MinY == 0 || MaxX + 1 == Desc.Width || MaxY + 1 == Desc.Height) ? " (they touch the edge of the texture)" : "");
    }
    Log("[shadow]   colours: %s%s", Text, OtherColours ? " and others" : "");
    char Name[48], Path[MAX_PATH + 48];
    snprintf(Name, sizeof Name, "RiotFix.Shadow.%02u.tga", Number);
    FolderFile(Path, sizeof Path, Name);
    Log("[shadow]   %s: %s", Path, WriteTga(Path, &Locked, Desc.Width, Desc.Height) ? "written" : "NOT written");
Done:
    if (IsLocked) IDirect3DSurface9_UnlockRect(Copy);
    if (Copy) IDirect3DSurface9_Release(Copy);
    if (Target) IDirect3DSurface9_Release(Target);
}

void RiotShadowTraceBegin(void *Texture) {
    ReadSettings();
    Pending = 0;
    if (!DumpCount || !Texture) return;
    const DWORD Flags = *(const DWORD *)((const char *)Texture + 0x1C);   /* shadows are the only textures made with 0x480001 */
    if ((Flags & 0x480000) != 0x480000) return;
    Pending = 1;
    Passes++;
}

void RiotShadowTraceEnd(void *Device) {
    if (!Pending) return;
    Pending = 0;
    if (!Device || Passes <= (unsigned)DumpSkip || Written >= (unsigned)DumpCount) return;
    Dump((IDirect3DDevice9 *)Device, ++Written, Passes);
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
static int Snapshots, SeenCount, Failed;
static DWORD SeenHashes[MostDrawLines];

/* A source operand of vs_1_x that is the constant register Number, with any swizzle or modifier and no relative
 * addressing: bit 31 set, register type 2 in bits 28..30, the high type bits (11, 12) and the relative bit (13) clear. */
static int ReadsConstant(DWORD Token, unsigned Number) { return (Token & 0xF0003FFFu) == (0xA0000000u | Number); }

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
    if (SUCCEEDED(Result) && Made && *Made && Function && ReceiverCount < MostReceivers && LooksLikeReceiver(Function, &Length)) {
        ReceiverLength[ReceiverCount] = Length;
        Receivers[ReceiverCount++] = *Made;
        Log("[shadow] vertex shader %p reads c55 to c59 (%u tokens): taken as a shadow receiver's (%d so far)", *Made, Length, ReceiverCount);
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
        Draw->Stride1 = Draw->Stride2 = 0;
        for (UINT Stream = 1; Stream <= 2; Stream++) {
            IDirect3DVertexBuffer9 *Other = NULL;
            UINT OtherOffset = 0, OtherStride = 0;
            IDirect3DDevice9_GetStreamSource((IDirect3DDevice9 *)Device, Stream, &Other, &OtherOffset, &OtherStride);
            if (Other) { if (Stream == 1) Draw->Stride1 = OtherStride; else Draw->Stride2 = OtherStride; IDirect3DVertexBuffer9_Release(Other); }
        }
    }
    if (Failed || SeenCount >= MostDrawLines || Snapshots >= MostSnapshots || DrawsTotal % SnapshotEvery != 1) return;
    Snapshots++;
    Snapshot Now;
    if (!Take((IDirect3DDevice9 *)Device, &Now)) { Failed = 1; return; }
    const DWORD Hash = HashOf(&Now, sizeof Now);
    for (int Index = 0; Index < SeenCount; Index++) if (SeenHashes[Index] == Hash) return;
    SeenHashes[SeenCount++] = Hash;
    LogSnapshot(&Now, DrawsTotal);
    if (SeenCount == MostDrawLines) Log("[shadow] %d different sets of states written; no more are looked for", MostDrawLines);
}

static HRESULT STDMETHODCALLTYPE WatchedDrawPrimitive(void *Self, D3DPRIMITIVETYPE Type, UINT StartVertex, UINT Count) {
    NoteDraw(Self, 0, (unsigned)Type, Count, 0, (DWORD)(size_t)__builtin_return_address(0), (const DWORD *)__builtin_frame_address(0));
    return OriginalDrawPrimitive(Self, Type, StartVertex, Count);
}

static HRESULT STDMETHODCALLTYPE WatchedDrawIndexedPrimitive(void *Self, D3DPRIMITIVETYPE Type, INT BaseVertex, UINT MinVertex,
                                                             UINT Vertices, UINT StartIndex, UINT Count) {
    NoteDraw(Self, 1, (unsigned)Type, Count, Vertices, (DWORD)(size_t)__builtin_return_address(0), (const DWORD *)__builtin_frame_address(0));
    return OriginalDrawIndexedPrimitive(Self, Type, BaseVertex, MinVertex, Vertices, StartIndex, Count);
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
    if (!Good) Failed = 1;
}

static void BeforePresent(void *Device) {
    (void)Device;
    Frames++;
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
        }
    }
    FrameDrawCount = 0;
    if (DrawsThisFrame > MostInFrame) MostInFrame = DrawsThisFrame;
    if (Frames == 120 || Frames == 600 || Frames == 3000)
        Log("[shadow] after %lu frames: %lu receiver draw(s) in the last frame, %lu in the busiest so far, %lu in all; %d receiver shader(s) known",
            Frames, DrawsThisFrame, MostInFrame, DrawsTotal, ReceiverCount);
    if (Frames == 600 || Frames == 3000)
        for (int Index = 0; Index < SetterCount; Index++)
            Log("[shadow]   a receiver shader is set from 0x%08lX: %lu time(s) so far", (unsigned long)SetterAddress[Index], SetterCalls[Index]);
    if (Frames == 600 || Frames == 3000)
        for (int Index = 0; Index < CallerCount; Index++)
            Log("[shadow]   receiver draws called from 0x%08lX: %lu so far", (unsigned long)CallerAddress[Index], CallerDraws[Index]);
    if (Frames == 600 || Frames == 3000)
        for (int Index = 0; Index < ReceiverCount; Index++)
            Log("[shadow]   receiver shader #%d (%u tokens): %lu draw(s) so far", Index, ReceiverLength[Index], ReceiverDraws[Index]);
    DrawsThisFrame = 0;
}

void RiotShadowTraceApply(void) {
    ReadSettings();
    if (DumpCount > 0)
        Log("[shadow] [Debug] ShadowDump=%d, the first %d shadow pass(es) left out: the shadow textures are written next to the log as RiotFix.Shadow.NN.tga (The Suffering only)",
            DumpCount, DumpSkip);
    if (!DrawsWanted) return;
    static const RiotDeviceHooks Hooks = { DeviceCreated, NULL, NULL, BeforePresent, NULL };
    if (!RiotDeviceWatch(&Hooks)) Log("[shadow] the device could not be watched; the receiver draws are not measured");
    else Log("[shadow] waiting for the device ([Debug] ShadowDraws)");
}
