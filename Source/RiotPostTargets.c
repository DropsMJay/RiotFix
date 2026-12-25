/*
 * RiotPostTargets - the two full-screen targets the end of the frame needs (Ties That Bind, 0.6.78d, a measurement and a test)
 *
 * What was read (Ghidra and Cheat Engine, Ties That Bind, 0.6.78c notes):
 *   FUN_004A2330 is the renderer's end-of-frame method. When the renderer's field +0x118 is 0 it leaves at once (the jump at 0x4A2363), so nothing below it
 *   runs: not the pass at 0x4A0F70, not the game's bloom (the call at 0x4A2385), not whatever else that block does. In play on the author's PC the field was 0.
 *   FUN_004A2150 (a __fastcall with the renderer in ecx) is what fills +0x118 and +0x11C: if DAT_00639EE8 is not 0 it makes two render-target textures the size of
 *   the screen (CreateTexture, 1 level, usage 1, format 21, pool 0). Its only caller is the call at 0x4A0B83, at the end of FUN_004A0760 (the renderer's state
 *   set-up, a virtual method of two renderer classes). DAT_00639EE8 is 0 in the executable's data and written only by debug_SetValue (0x414A73, a toggle) and by the
 *   caps check FUN_0049EFE0 (0, only when the card has no shader 1.1). In play it reads 1: so it became 1 after the set-up had run, and no log of any run shows
 *   the two creations (their callers would be 0x4A21BC and 0x4A21E6).
 *
 * What this module does (all off by default):
 *   [AdvancedVideo] iPostProcess = 1  (0.6.78e) writes 1 into DAT_00639EE8 when RiotFix starts, before the game sets its renderer up, so the game itself makes the two
 *                                targets (FUN_004A0760 -> FUN_004A2150) and its end-of-frame block runs: the bloom and whatever else it holds. The 0.6.78d test at frame 5 showed
 *                                the cinema of Ties That Bind with the glow and the yellow tint of the PlayStation 2. Because the flag stays 1, the game makes the targets again after a Reset.
 *   [Debug] iLogPostTargets = 1  writes [post] lines with the flag, the renderer, its device and its two targets at frames 1, 2, 3, 10, 60, 300, 600 and
 *                                whenever one of them changes (up to 60 lines). It changes nothing.
 *   [Debug] iForcePostTargets    1 = once, at the end of a frame (before Present, outside a scene), when the flag is 1 and +0x118 is 0, calls FUN_004A2150 itself.
 *                                2 = the same, and when the flag is 0 writes 1 into it first (the particle renderer and two other readers see the flag, too).
 *   [Debug] iForcePostTargetsKey  0.6.78e: a virtual-key code (0 = at frame 5, as before). The call then waits until that key is down at a Present, so it can be made after a level
 *                                has loaded: with the call at frame 5 the 0.6.78d log shows the game stop presenting when the first level starts to load.
 *                                The call is the game's own function, with its own calling convention (a C __fastcall), so nothing in the engine is patched.
 *                                It is a test: if the post-process block then runs (the log says what the targets became; with [AdvancedVideo] iBloom
 *                                the game's own bloom is drawn, and [Debug] iLogBloom shows its first draw), the PC build was only missing the set-up.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotPostTargets.h"
#include "RiotDevice.h"
#include <stdio.h>
#include <string.h>

enum {
    GhidraBase = 0x400000,
    FlagAddress = 0x639EE8,          /* DAT_00639EE8 */
    RendererPointerAddress = 0x7410C0,   /* DAT_007410C0 holds the renderer object */
    MakeTargetsAddress = 0x4A2150,   /* FUN_004A2150 */
    DeviceField = 0x1B4, FirstTargetField = 0x118, SecondTargetField = 0x11C, IndexField = 0x124, DoneField = 0x128,
    MostLines = 60
};

typedef DWORD (__fastcall *MakeTargetsType)(void *Renderer);

typedef struct { DWORD Flag, Renderer, Device, First, Second, Index, Done; int Valid; } PostState;

static DWORD ImageBase;
static int Logging, Forcing, KeyCode;
static unsigned Frame, Lines;
static int Forced;
static PostState Last;
static int LastKnown;

static int ReadAbsolute(DWORD Address, DWORD *Out) {
    SIZE_T Got = 0;
    return ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(size_t)Address, Out, sizeof *Out, &Got) && Got == sizeof *Out;
}

/* The address a Ghidra address has in this process (the executable is at 0x400000 unless it was moved). */
static DWORD InProcess(DWORD GhidraAddress) { return ImageBase + (GhidraAddress - GhidraBase); }

static void ReadState(PostState *S) {
    memset(S, 0, sizeof *S);
    ReadAbsolute(InProcess(FlagAddress), &S->Flag);
    if (!ReadAbsolute(InProcess(RendererPointerAddress), &S->Renderer) || !S->Renderer) return;
    ReadAbsolute(S->Renderer + DeviceField, &S->Device);
    ReadAbsolute(S->Renderer + FirstTargetField, &S->First);
    ReadAbsolute(S->Renderer + SecondTargetField, &S->Second);
    ReadAbsolute(S->Renderer + IndexField, &S->Index);
    ReadAbsolute(S->Renderer + DoneField, &S->Done);
    S->Valid = 1;
}

static void WriteLine(const char *When, const PostState *S) {
    if (Lines >= MostLines) return;
    Lines++;
    if (!S->Valid) { Log("[post] %s: flag DAT_00639EE8 %lu, the renderer object is not there yet", When, (unsigned long)S->Flag); return; }
    Log("[post] %s: flag DAT_00639EE8 %lu, renderer %08lX, its device %08lX, targets +0x118 %08lX and +0x11C %08lX, index +0x124 %lu, frame flag +0x128 %lu",
        When, (unsigned long)S->Flag, (unsigned long)S->Renderer, (unsigned long)S->Device, (unsigned long)S->First, (unsigned long)S->Second,
        (unsigned long)S->Index, (unsigned long)S->Done);
    if (Lines == MostLines) Log("[post] enough lines written; further changes are not logged");
}

static void BeforePresent(void *Device) {
    Frame++;
    PostState S;
    ReadState(&S);
    if (Logging) {
        const int Planned = Frame == 1 || Frame == 2 || Frame == 3 || Frame == 10 || Frame == 60 || Frame == 300 || Frame == 600;
        const int Changed = LastKnown && (S.Flag != Last.Flag || S.First != Last.First || S.Second != Last.Second || S.Renderer != Last.Renderer);
        if (Planned || Changed) {
            char When[48];
            snprintf(When, sizeof When, "frame %u%s", Frame, Changed ? " (changed)" : "");
            WriteLine(When, &S);
        }
        Last = S;
        LastKnown = 1;
    }
    if (!Forcing || Forced || Frame < 5 || !S.Valid || S.First != 0) return;
    if (KeyCode && !(GetAsyncKeyState(KeyCode) & 0x8000)) return;   /* 0.6.78e: waits for the key, so the call can come after a level has loaded */
    if (S.Flag == 0 && Forcing < 2) return;   /* mode 1 waits for the game to turn the flag on */
    Forced = 1;
    if (S.Device != (DWORD)(size_t)Device) {
        Log("[post] not forced: the renderer's device %08lX is not the device RiotFix watches (%p)", (unsigned long)S.Device, Device);
        return;
    }
    if (S.Flag == 0) {
        *(volatile DWORD *)(size_t)InProcess(FlagAddress) = 1;
        Log("[post] frame %u: the flag DAT_00639EE8 was 0 and is now 1 (iForcePostTargets 2)", Frame);
    }
    WriteLine("before FUN_004A2150", &S);
    const MakeTargetsType MakeTargets = (MakeTargetsType)(size_t)InProcess(MakeTargetsAddress);
    MakeTargets((void *)(size_t)S.Renderer);
    PostState After;
    ReadState(&After);
    WriteLine("after FUN_004A2150", &After);
    Log("[post] FUN_004A2150 called once at frame %u: the two targets %s", Frame, After.First && After.Second ? "exist now" : "were NOT made (look at the lines above)");
    Last = After;
}

/* The flag is in the executable's data (0 there); written before the game's start-up reaches the renderer. */
static void SetFlagEarly(void) {
    volatile DWORD *const Flag = (volatile DWORD *)(size_t)(ImageBase + (FlagAddress - GhidraBase));
    DWORD Old = 0;
    if (!VirtualProtect((void *)Flag, sizeof *Flag, PAGE_READWRITE, &Old)) { Log("Post-process: DAT_00639EE8 could not be made writable"); return; }
    const DWORD Before = *Flag;
    *Flag = 1;
    VirtualProtect((void *)Flag, sizeof *Flag, Old, &Old);
    Log("Post-process ([AdvancedVideo] iPostProcess 1): DAT_00639EE8 was %lu, now 1: the game makes its two full-screen targets itself and runs its end-of-frame block (the bloom and the rest)", (unsigned long)Before);
}

void RiotPostTargetsApply(void) {
    if (CurrentGame == GameTTB && IniInt("AdvancedVideo", "PostProcess", 0) == 1) {
        ImageBase = (DWORD)(size_t)GetModuleHandleA(NULL);
        SetFlagEarly();
    }
    Logging = IniInt("Debug", "LogPostTargets", 0) != 0;
    Forcing = IniInt("Debug", "ForcePostTargets", 0);
    if (Forcing < 0 || Forcing > 2) Forcing = 0;
    KeyCode = IniInt("Debug", "ForcePostTargetsKey", 0);
    if (KeyCode < 0 || KeyCode > 254) KeyCode = 0;
    if (!Logging && !Forcing) return;
    if (CurrentGame != GameTTB) { Log("Post-process targets ([Debug] iLogPostTargets, iForcePostTargets): Ties That Bind only"); return; }
    ImageBase = (DWORD)(size_t)GetModuleHandleA(NULL);
    static const RiotDeviceHooks Hooks = { .BeforePresent = BeforePresent };
    if (!RiotDeviceWatch(&Hooks)) { Log("[post] the device could not be watched"); return; }
    Log("Post-process targets: %s%s", Logging ? "logged ([post] lines)" : "", Forcing ? (Forcing == 2 ? "; FUN_004A2150 is called once, the flag set to 1 first if needed" : "; FUN_004A2150 is called once when the flag is 1") : "");
    if (Forcing && KeyCode) Log("Post-process targets: the call waits for the key with virtual-key code %d ([Debug] iForcePostTargetsKey)", KeyCode);
}
