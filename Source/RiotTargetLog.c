/*
 * RiotTargetLog - a list of the render targets the game makes (0.6.78c, diagnostic)
 *
 * [Debug] iLogRenderTargets = 1 writes a [target] line the first time each kind of render target or depth surface is asked of the device by the game (or RiotFix), and the counts of every kind every 600 frames (a kind is: the call, the size, the format and the caller): the call (CreateTexture slot 23,
 * CreateRenderTarget slot 28, CreateDepthStencilSurface slot 29), the size, the format, the pool, and who asked (the game's executable as the address Ghidra shows, or RiotFix / another module).
 * It changes nothing. It was made to find out which post-processing passes the game of a version really sets up (the glow of The Suffering is three targets of 256 x 256; what
 * Ties That Bind makes was not known), without opening every call of CreateTexture in a disassembler.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotTargetLog.h"
#include "RiotDevice.h"
#define COBJMACROS
#include <d3d9.h>
#include <stdio.h>
#include <string.h>

enum { SlotCreateTexture = 23, SlotCreateRenderTarget = 28, SlotCreateDepthStencil = 29 };

typedef HRESULT (STDMETHODCALLTYPE *CreateTextureType)(void *, UINT, UINT, UINT, DWORD, DWORD, DWORD, void **, void *);
typedef HRESULT (STDMETHODCALLTYPE *CreateTargetType)(void *, UINT, UINT, DWORD, DWORD, DWORD, BOOL, void **, void *);
typedef HRESULT (STDMETHODCALLTYPE *CreateDepthType)(void *, UINT, UINT, DWORD, DWORD, DWORD, BOOL, void **, void *);
static CreateTextureType OriginalTexture;
static CreateTargetType OriginalTarget;
static CreateDepthType OriginalDepth;
static volatile LONG Total;
static DWORD ImageStart, ImageEnd;

static int Hook(DWORD *Vtable, int Slot, void *Ours, void *Original) {
    *(DWORD *)Original = Vtable[Slot];
    const DWORD New = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &New, 4);
}

/* A value on the stack is taken for a return address when it is in executable image memory and a call instruction ends right before it (the same test the hang watch uses). */
static int IsReturnAddress(DWORD Value) {
    MEMORY_BASIC_INFORMATION Info;
    if (Value < 0x10000 || !VirtualQuery((LPCVOID)(size_t)Value, &Info, sizeof Info) || Info.State != MEM_COMMIT || Info.Type != MEM_IMAGE) return 0;
    if (!(Info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
    unsigned char P[8]; SIZE_T Got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(size_t)(Value - 8), P, sizeof P, &Got) || Got != sizeof P) return 0;
    return P[3] == 0xE8 || (P[2] == 0xFF && (P[3] & 0x38) == 0x10) || (P[1] == 0xFF && (P[2] & 0x38) == 0x10) ||
           (P[4] == 0xFF && (P[5] & 0x38) == 0x10) || (P[5] == 0xFF && (P[6] & 0x38) == 0x10) || (P[6] == 0xFF && (P[7] & 0x38) == 0x10);
}

/* Another module of RiotFix may sit between the game and this call (the pixel light module watches CreateTexture too, so it is the caller seen here): the stack above the
 * frame is searched, for a few dozen words, for the first return address in the game's executable. When there is none, the immediate caller is what is reported. */
static void *GameCaller(void *Immediate, void *Frame) {
    const DWORD Value = (DWORD)(size_t)Immediate;
    if (Value >= ImageStart && Value < ImageEnd) return Immediate;
    const DWORD *Stack = (const DWORD *)Frame + 2;
    for (int I = 0; I < 96; I++) {
        const DWORD Word = Stack[I];
        if (Word >= ImageStart && Word < ImageEnd && IsReturnAddress(Word)) return (void *)(size_t)Word;
    }
    return Immediate;
}

static void Who(void *Caller, char *Out, size_t Size) {
    const DWORD Address = (DWORD)(size_t)Caller;
    if (Address >= ImageStart && Address < ImageEnd) snprintf(Out, Size, "the game, 0x%lX", (unsigned long)(Address - ImageStart + 0x400000));
    else snprintf(Out, Size, "RiotFix or another module, %p", Caller);
}

enum { MostKinds = 128 };
typedef struct { const char *Call; UINT Width, Height; DWORD Format, Pool, Usage, Caller; unsigned Count, Shown; } Kind;
static Kind Kinds[MostKinds];
static unsigned KindCount, KindsLost;
static unsigned Frame;

static void Write(const char *Call, UINT Width, UINT Height, DWORD Format, DWORD Pool, DWORD Usage, void *Caller, HRESULT Result, void *Made) {
    /* the same call, size, format and caller is one kind: the first of a kind is written at once, the counts later; a few seen every frame would fill the log */
    const DWORD From = (DWORD)(size_t)Caller;
    InterlockedIncrement(&Total);
    unsigned K = 0;
    while (K < KindCount && !(Kinds[K].Call == Call && Kinds[K].Width == Width && Kinds[K].Height == Height && Kinds[K].Format == Format && Kinds[K].Usage == Usage && Kinds[K].Caller == From)) K++;
    if (K == KindCount) {
        if (KindCount >= MostKinds) { KindsLost++; return; }
        Kinds[K] = (Kind){ Call, Width, Height, Format, Pool, Usage, From, 0, 0 };
        KindCount++;
        char By[96];
        Who(Caller, By, sizeof By);
        Log("[target] new kind #%u at frame %u: %s %ux%u format %lu pool %lu usage 0x%lX by %s: 0x%08lX %p", K + 1, Frame, Call, Width, Height, (unsigned long)Format, (unsigned long)Pool, (unsigned long)Usage, By, (unsigned long)Result, Made);
    }
    Kinds[K].Count++;
}

static HRESULT STDMETHODCALLTYPE WatchedTexture(void *Self, UINT Width, UINT Height, UINT Levels, DWORD Usage, DWORD Format, DWORD Pool, void **Out, void *Shared) {
    void *const Immediate = __builtin_return_address(0);
    void *const Frame = __builtin_frame_address(0);
    const HRESULT R = OriginalTexture(Self, Width, Height, Levels, Usage, Format, Pool, Out, Shared);
    if (Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) Write(Usage & D3DUSAGE_DEPTHSTENCIL ? "CreateTexture(depth)" : "CreateTexture(target)", Width, Height, Format, Pool, Usage, GameCaller(Immediate, Frame), R, Out ? *Out : NULL);
    return R;
}

static HRESULT STDMETHODCALLTYPE WatchedTarget(void *Self, UINT Width, UINT Height, DWORD Format, DWORD Multi, DWORD Quality, BOOL Lockable, void **Out, void *Shared) {
    void *const Immediate = __builtin_return_address(0);
    void *const Frame = __builtin_frame_address(0);
    const HRESULT R = OriginalTarget(Self, Width, Height, Format, Multi, Quality, Lockable, Out, Shared);
    Write("CreateRenderTarget", Width, Height, Format, 0, 0, GameCaller(Immediate, Frame), R, Out ? *Out : NULL);
    return R;
}

static HRESULT STDMETHODCALLTYPE WatchedDepth(void *Self, UINT Width, UINT Height, DWORD Format, DWORD Multi, DWORD Quality, BOOL Discard, void **Out, void *Shared) {
    void *const Immediate = __builtin_return_address(0);
    void *const Frame = __builtin_frame_address(0);
    const HRESULT R = OriginalDepth(Self, Width, Height, Format, Multi, Quality, Discard, Out, Shared);
    Write("CreateDepthStencilSurface", Width, Height, Format, 0, 0, GameCaller(Immediate, Frame), R, Out ? *Out : NULL);
    return R;
}

static void Created(void *Device, HWND Window) {
    (void)Window;
    if (OriginalTexture) return;
    DWORD *const Vtable = *(DWORD **)Device;
    if (!Hook(Vtable, SlotCreateTexture, (void *)WatchedTexture, (void *)&OriginalTexture) ||
        !Hook(Vtable, SlotCreateRenderTarget, (void *)WatchedTarget, (void *)&OriginalTarget) ||
        !Hook(Vtable, SlotCreateDepthStencil, (void *)WatchedDepth, (void *)&OriginalDepth)) {
        Log("[target] the device's CreateTexture, CreateRenderTarget and CreateDepthStencilSurface could not be watched");
        OriginalTexture = NULL;
        return;
    }
    Log("[target] render targets and depth surfaces the device is asked for: each kind (call, size, format, caller) is written when first seen, and the counts every 600 frames");
}

static void BeforePresent(void *Device) {
    (void)Device;
    Frame++;
    if ((Frame % 600) != 0) return;
    Log("[target] frame %u: %ld creations so far, %u kinds (%u not listed for want of room); the count of each, and how many were made since the last list:", Frame, (long)Total, KindCount, KindsLost);
    for (unsigned K = 0; K < KindCount; K++) {
        char By[96];
        Who((void *)(size_t)Kinds[K].Caller, By, sizeof By);
        Log("[target]   #%u %s %ux%u format %lu usage 0x%lX by %s: %u (+%u)", K + 1, Kinds[K].Call, Kinds[K].Width, Kinds[K].Height, (unsigned long)Kinds[K].Format, (unsigned long)Kinds[K].Usage, By, Kinds[K].Count, Kinds[K].Count - Kinds[K].Shown);
        Kinds[K].Shown = Kinds[K].Count;
    }
}

void RiotTargetLogApply(void) {
    if (!IniInt("Debug", "LogRenderTargets", 0)) return;
    const HMODULE Exe = GetModuleHandleA(NULL);
    const IMAGE_DOS_HEADER *const Dos = (const IMAGE_DOS_HEADER *)Exe;
    const IMAGE_NT_HEADERS *const Nt = (const IMAGE_NT_HEADERS *)((const char *)Exe + Dos->e_lfanew);
    ImageStart = (DWORD)(size_t)Exe;
    ImageEnd = ImageStart + Nt->OptionalHeader.SizeOfImage;
    static const RiotDeviceHooks Hooks = { .Created = Created, .BeforePresent = BeforePresent };
    if (!RiotDeviceWatch(&Hooks)) { Log("[target] the device could not be watched"); return; }
    Log("Render target log ([Debug] iLogRenderTargets): every kind of render target and depth surface made is written as [target], with who asked");
}
