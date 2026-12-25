/*
 * RiotSystem - small fixes around Windows: debug output, registry flushes, DirectPlay check, free disk space
 *
 * This file holds two parts, in this order: the fixes around Windows (everything below this comment) and, after the
 * banner "Threads, locks and frame timing", the loading-deadlock fix, the frame rate limit and the frame hook (it
 * was RiotTiming.c).
 *
 * Facts (original GOG executables):
 *
 * Frame debug output. The frame function (PIH 0x48C430 / TTB 0x493BE0) ends with OutputDebugStringA("")
 *   (PIH 0x48C7B9 / TTB 0x494092). Only that call is skipped; every other debug message is kept.
 *
 * Registry flushes. After saving the settings (PIH 0x438940 / TTB 0x43C080) the game calls RegFlushKey on
 *   HKEY_CURRENT_USER (PIH 0x4389AF / TTB 0x43C0EF), and on exit (PIH 0x4B14D0 / TTB 0x4B9B00) on HKEY_CLASSES_ROOT,
 *   HKEY_CURRENT_USER and HKEY_LOCAL_MACHINE (loaded at PIH 0x4B1741 / TTB 0x4B9CEC). Windows writes the registry
 *   to disk by itself; a forced flush of whole root keys only blocks the game. These uses return ERROR_SUCCESS.
 *
 * DirectPlay check. A static constructor (PIH 0x586895 / TTB 0x5DCDF5) calls PIH 0x49D8E0 / TTB 0x4A2270, which
 *   loads dpnhpast.dll (DirectPlay) only to decide whether "DirectX 8.1" is installed and, if it loaded, creates
 *   the Direct3D 9 object (PIH [0x6DD7E8], SDK 0x1F / TTB [0x74126C], SDK 0x20). Without DirectPlay (not installed
 *   by default since Windows 8) no Direct3D object is created and the game stops with "DirectX ... is not
 *   installed" (MessageBox in PIH 0x439B20 / TTB 0x43D0A0). The call is redirected to CreateDirect3D, which creates the Direct3D
 *   object the same way, through the executable's own Direct3DCreate9 import, without loading DirectPlay.
 *   The original also writes "DirectX 8.1 detected." to the engine's debug log; that line is not written.
 *
 * Free disk space. Two functions read GetDiskFreeSpaceExA (PIH 0x407214, 0x4310D8 / TTB 0x4088D4, 0x434B78):
 *   the first keeps only the low 32 bits of the free bytes, the second stores the free kilobytes in 32 bits.
 *   With large free space the value wraps (or turns negative) and the game believes the disk is full. These two
 *   uses go through ClampedGetDiskFreeSpaceEx, which caps each result at 2 GB - 1 (the first function already
 *   caps its result at 300,000,000 bytes, so nothing the game checks needs more).
 *
 * Skip intro (as in FusionFix, ThirteenAG, MIT). The movie constructor (PIH 0x486810 / TTB 0x48C660, thiscall, one
 *   argument; called only at PIH 0x485496 / TTB 0x48B1AE) leaves +0x28 at 0 (base constructor PIH 0x484C40 /
 *   TTB 0x48ACA0); bit 0 of +0x28 asks the movie to end, as the game's own skip does. The call is redirected to
 *   MovieCreated, which runs the constructor and, for the first movie of the session (the start-up logos), sets
 *   that bit.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotSystem.h"
#include <string.h>

/* ================================================================ Per-game addresses */
typedef struct {
    DWORD DebugOutputSlot, FrameDebugOutput;
    DWORD RegistryFlushSlot, RegistryFlushes[2];
    DWORD DiskSpaceSlot, DiskSpaceUses[2];
    DWORD DirectPlayCheckCall, DirectPlayCheck, Direct3DObject, Direct3DSlot; UINT Direct3DVersion;
    DWORD MovieConstructorCall, MovieConstructor;
} SystemAddresses;

static const SystemAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x58B144, 0x48C7B9,
                  0x58B00C, { 0x4389AF, 0x4B1741 },
                  0x58B174, { 0x407214, 0x4310D8 },
                  0x586895, 0x49D8E0, 0x6DD7E8, 0x58B420, 0x1F,
                  0x485496, 0x486810 },
    [GameTTB] = { 0x5E5168, 0x494092,
                  0x5E500C, { 0x43C0EF, 0x4B9CEC },
                  0x5E5194, { 0x4088D4, 0x434B78 },
                  0x5DCDF5, 0x4A2270, 0x74126C, 0x5E545C, 0x20,
                  0x48B1AE, 0x48C660 },
};
static const SystemAddresses *A;

/* ================================================================ Frame debug output */
static volatile LONG SkippedDebugOutputs;
static int DebugOutputSkipped;
static void WINAPI SkipOutputDebugString(LPCSTR Text) {
    (void)Text;
    InterlockedIncrement(&SkippedDebugOutputs);
}
static void *const SkipOutputDebugStringSlot = (void *)SkipOutputDebugString;

/* ================================================================ Registry flushes */
static volatile LONG SkippedFlushes;
static int FlushesSkipped;
static LONG WINAPI SkipRegFlushKey(HKEY Key) {
    (void)Key;
    InterlockedIncrement(&SkippedFlushes);
    return ERROR_SUCCESS;
}
static void *const SkipRegFlushKeySlot = (void *)SkipRegFlushKey;

/* ================================================================ Free disk space */
typedef BOOL (WINAPI *GetDiskFreeSpaceExFunctionType)(LPCSTR, PULARGE_INTEGER, PULARGE_INTEGER, PULARGE_INTEGER);
static GetDiskFreeSpaceExFunctionType RealGetDiskFreeSpaceEx;
static volatile LONG ClampedDiskSpaceCalls;
static void Clamp(PULARGE_INTEGER Value) {
    if (Value && Value->QuadPart > 0x7FFFFFFFull) {
        Value->QuadPart = 0x7FFFFFFFull;
        InterlockedIncrement(&ClampedDiskSpaceCalls);
    }
}
static BOOL WINAPI ClampedGetDiskFreeSpaceEx(LPCSTR Directory, PULARGE_INTEGER FreeToCaller, PULARGE_INTEGER Total, PULARGE_INTEGER Free) {
    BOOL Result = RealGetDiskFreeSpaceEx(Directory, FreeToCaller, Total, Free);
    if (Result) { Clamp(FreeToCaller); Clamp(Total); Clamp(Free); }
    return Result;
}
static void *const ClampedGetDiskFreeSpaceExSlot = (void *)ClampedGetDiskFreeSpaceEx;

/* ================================================================ DirectPlay check */
typedef void *(WINAPI *Direct3DCreate9FunctionType)(UINT);
static void *ThisCall CreateDirect3D(void *Self) {
    void **Object = (void **)A->Direct3DObject;
    if (!*Object) {
        Direct3DCreate9FunctionType Create = *(Direct3DCreate9FunctionType *)A->Direct3DSlot;
        *Object = Create(A->Direct3DVersion);
        Log("Direct3D created without the DirectPlay check: %s", *Object ? "ok" : "FAILED (Direct3DCreate9 returned null)");
    }
    return Self;
}

/* ================================================================ Skip intro */
typedef void *(ThisCall *MovieConstructorFunctionType)(void *, DWORD);
static MovieConstructorFunctionType OriginalMovieConstructor;
static volatile LONG MoviesCreated;
static void *ThisCall MovieCreated(void *Self, DWORD Argument) {
    void *Result = OriginalMovieConstructor(Self, Argument);
    if (InterlockedIncrement(&MoviesCreated) == 1) {
        *(DWORD *)((char *)Self + 0x28) |= 1;
        Log("Start-up movie skipped");
    }
    return Result;
}

/* ================================================================ Apply */
void RiotSystemApply(void) {
    if (CurrentGame == GameUnknown) return;
    A = &Addresses[CurrentGame];

    if (IniInt("General", "SkipFrameDebugOutput", 1)) {
        DebugOutputSkipped = RepointImportUse(A->FrameDebugOutput, A->DebugOutputSlot, &SkipOutputDebugStringSlot);
        Log("Per-frame OutputDebugString skipped: %s", DebugOutputSkipped ? "ok" : "FAILED (unexpected bytes)");
    }

    if (IniInt("General", "SkipRegistryFlush", 1)) {
        int Count = 0;
        for (int Index = 0; Index < 2; Index++) Count += RepointImportUse(A->RegistryFlushes[Index], A->RegistryFlushSlot, &SkipRegFlushKeySlot);
        FlushesSkipped = Count;
        Log("RegFlushKey skipped: %d/2 sites", Count);
    }

    if (IniInt("General", "FixDiskSpace", 1)) {
        RealGetDiskFreeSpaceEx = (GetDiskFreeSpaceExFunctionType)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetDiskFreeSpaceExA");
        int Count = 0;
        if (RealGetDiskFreeSpaceEx)
            for (int Index = 0; Index < 2; Index++) Count += RepointImportUse(A->DiskSpaceUses[Index], A->DiskSpaceSlot, &ClampedGetDiskFreeSpaceExSlot);
        Log("Free disk space capped at 2 GB for the game: %d/2 sites", Count);
    }

    if (IniInt("General", "SkipIntro", 1)) {
        OriginalMovieConstructor = (MovieConstructorFunctionType)A->MovieConstructor;
        Log("Skip intro: %s", RedirectCall(A->MovieConstructorCall, A->MovieConstructor, (DWORD)MovieCreated) ? "ok" : "FAILED (unexpected bytes)");
    }

    if (IniInt("General", "SkipDirectPlayCheck", 1))
        Log("DirectPlay check skipped: %s",
            RedirectCall(A->DirectPlayCheckCall, A->DirectPlayCheck, (DWORD)CreateDirect3D) ? "ok" : "FAILED (unexpected bytes)");
}

void RiotSystemReport(void) {
    if (DebugOutputSkipped) Log("Per-frame OutputDebugString calls skipped this session: %ld", SkippedDebugOutputs);
    if (FlushesSkipped) Log("RegFlushKey calls skipped this session: %ld", SkippedFlushes);
    if (ClampedDiskSpaceCalls) Log("Free disk space values capped this session: %ld", ClampedDiskSpaceCalls);
}


/* ====================================================================================================================
 * Threads, locks and frame timing (was RiotTiming.c)
 * ==================================================================================================================== */
/*
 * RiotTiming - threads, locks and frame timing
 *
 * Loading deadlock (fix described by FusionFix, ThirteenAG, MIT; reimplemented here and checked in the original
 * GOG executables).
 * Facts:
 * - The "model lock" (critical section PIH 0x5DC590 / TTB 0x6400E8) is used by one routine only: it is entered at
 *   PIH 0x458A1C / TTB 0x45DB6C ("push -1; mov ecx, Lock; call Enter") and left at PIH 0x458A36 / TTB 0x45DB86
 *   ("push Lock; call LeaveCriticalSection"); its only other references are its creation and deletion.
 * - While holding it, that routine calls PIH 0x4582D0, which reaches PIH 0x46D270, which enters the "resource lock"
 *   (PIH 0x6DCBC0 / TTB 0x74075C, entered for example at PIH 0x472600 / TTB 0x4789A0). So this path takes the
 *   model lock and then the resource lock.
 * - FusionFix reports that the streaming thread takes the same two locks in the opposite order, which can hang a
 *   level load on multi-core processors. That opposite path has not been traced here yet (hypothesis).
 * Fix: the routine enters and leaves the resource lock instead of the model lock (only the lock address in the two
 * instructions changes). Both are recursive critical sections. Because the model lock guards nothing else, the
 * routine stays mutually exclusive, and every thread now takes the resource lock first: the two locks can no longer
 * be taken in opposite orders.
 *
 * Frame hook. The main loop calls the frame function once per pass (PIH call at 0x438788 to 0x404550 / TTB call at
 * 0x43BEC8 to 0x402570; cdecl, no arguments, returns int). The call is redirected to FrameHook, which waits for the
 * frame rate limit, runs the registered RiotFix callbacks and then the frame function.
 *
 * Frame rate limit ([Video] MaxFrameRate). The games misbehave above 60 frames per second (the physics and some
 * animations run from the frame time without a cap), so the hook holds each pass until the frame's share of a second
 * has gone by. The wait sleeps while more than two milliseconds are left (with the system timer at 1 ms, asked of
 * winmm when it is there) and spins for the rest, which keeps the pace without burning a core. The next frame is
 * counted from the time the last one was due, not from when it started, so the rate does not drift; after a pause
 * longer than two frames (a level load) the count starts again from now.
 *
 * Licence: MIT
 */

/* ================================================================ Frame rate limit */
static double FrameSeconds;              /* 1 / MaxFrameRate, 0 = no limit */
static LARGE_INTEGER Frequency, FrameDue;
typedef DWORD (WINAPI *TimePeriodFunctionType)(UINT);
static TimePeriodFunctionType BeginTimePeriod;

static void WaitForFrame(void) {
    if (!FrameSeconds) return;
    LARGE_INTEGER Now; QueryPerformanceCounter(&Now);
    const LONGLONG Interval = (LONGLONG)(FrameSeconds * (double)Frequency.QuadPart);
    if (!FrameDue.QuadPart || Now.QuadPart > FrameDue.QuadPart + 2 * Interval) FrameDue.QuadPart = Now.QuadPart;
    FrameDue.QuadPart += Interval;
    for (;;) {
        QueryPerformanceCounter(&Now);
        const LONGLONG Left = FrameDue.QuadPart - Now.QuadPart;
        if (Left <= 0) return;
        const double Milliseconds = (double)Left * 1000.0 / (double)Frequency.QuadPart;
        if (Milliseconds > 2.0) Sleep((DWORD)(Milliseconds - 1.5)); else Sleep(0);
    }
}

typedef struct {
    DWORD EnterModelLock;     /* "mov ecx, ModelLock" (B9 imm32) */
    DWORD LeaveModelLock;     /* "push ModelLock" (68 imm32) */
    DWORD ModelLock, ResourceLock;
    DWORD FrameCall, FrameFunction;
} TimingAddresses;

static const TimingAddresses TimingAddressTable[GameCount] = {
    [GamePIH] = { 0x458A1E, 0x458A36, 0x5DC590, 0x6DCBC0, 0x438788, 0x404550 },
    [GameTTB] = { 0x45DB6E, 0x45DB86, 0x6400E8, 0x74075C, 0x43BEC8, 0x402570 },
};

/* ================================================================ Frame hook */
#define MaximumFrameCallbacks 24
static RiotFrameCallback FrameCallbacks[MaximumFrameCallbacks];
static int FrameCallbackCount;
typedef int (__cdecl *FrameFunctionType)(void);
static FrameFunctionType OriginalFrame;

/* A full table used to drop callbacks without a word, and one of them was the screen-text watcher: the option was
 * on, the ini was right, and nothing ran or said why. A diagnostic that disappears quietly is worse than one that
 * is missing, so the table is larger and a refusal is now written down. */
void RiotTimingOnFrame(RiotFrameCallback Callback) {
    if (FrameCallbackCount < MaximumFrameCallbacks) { FrameCallbacks[FrameCallbackCount++] = Callback; return; }
    Log("Frame hook: no room for another per-frame callback (the limit is %d), so one will not run",
        MaximumFrameCallbacks);
}

static int __cdecl FrameHook(void) {
    WaitForFrame();
    for (int Index = 0; Index < FrameCallbackCount; Index++) if (FrameCallbacks[Index]) FrameCallbacks[Index]();
    return OriginalFrame();
}

/* 0.6.77f (second game). The level load takes about 5.3 s longer than it needs to. Proven by the log of 0.6.77e: the game's thread asks the loader for one resource after
 * another (5_0630, then 5_0625, ...) through FUN_00469BC0 and, each time, sleeps Sleep(200) (FUN_0050E750, called at 0x469CBA) until the resource's state leaves 2. At both
 * hang dumps the loader thread was idle (request queue empty, work event not signalled, its stack in WaitForSingleObject) while the game's thread was still in that Sleep:
 * the resource was already loaded and the game slept out the rest of its 200 ms. About 26 resources in a row give the ~5.3 s.
 * 0.6.77f first redirected that call to a function of ours; the log showed it crashed (the stack came back unbalanced by 4 bytes: the calling convention was read wrong
 * from the code after the call). Now nothing is redirected: the number 200 pushed for that call, an immediate of the code, is changed to [General] iLoadWaitMs. It is
 * found by its bytes (68 C8 00 00 00, "push 200") in the 16 bytes before the call, and only if it is there exactly once. */
static const DWORD LoadWaitSleepCall = 0x469CBA, LoadWaitSleepFunction = 0x50E750;

static void ApplyLoadWait(void) {
    if (CurrentGame != GameTTB) return;
    const int Milliseconds = IniInt("General", "LoadWaitMs", 1);
    if (Milliseconds <= 0) { Log("Loading wait: the game's own (200 ms steps)"); return; }
    if (Milliseconds > 200) { Log("General.LoadWaitMs=%d is invalid (1 to 200, or 0 for the game's own)", Milliseconds); return; }
    const unsigned char *Call = (const unsigned char *)LoadWaitSleepCall;
    static const unsigned char Push200[5] = { 0x68, 0xC8, 0x00, 0x00, 0x00 };
    DWORD Found = 0; int Hits = 0;
    for (DWORD Back = 5; Back <= 16; Back++)
        if (memcmp(Call - Back, Push200, sizeof Push200) == 0) { Found = LoadWaitSleepCall - Back; Hits++; }
    const int IsCall = Call[0] == 0xE8 && LoadWaitSleepCall + 5 + *(const int *)(Call + 1) == LoadWaitSleepFunction;
    int Ok = 0;
    if (IsCall && Hits == 1) { const DWORD Value = (DWORD)Milliseconds; Ok = WriteCode(Found + 1, &Value, 4); }
    Log("Loading wait: the game's thread checks a requested resource every %d ms instead of 200 (the number pushed at 0x%lX): %s", Milliseconds, (unsigned long)Found,
        Ok ? "ok" : IsCall ? (Hits ? "FAILED (more than one 'push 200' before the call)" : "FAILED (no 'push 200' within 16 bytes before the call)") : "FAILED (the call is not FUN_0050E750)");
}

void RiotTimingApply(void) {
    if (CurrentGame == GameUnknown) return;
    const TimingAddresses *T = &TimingAddressTable[CurrentGame];

    if (IniInt("General", "FixLoadingDeadlock", 1)) {
        unsigned char Enter[5] = {0xB9}, Leave[5] = {0x68};
        memcpy(Enter + 1, &T->ModelLock, 4); memcpy(Leave + 1, &T->ModelLock, 4);
        int Ok = BytesAre(T->EnterModelLock, Enter, 5) && BytesAre(T->LeaveModelLock, Leave, 5) &&
                 WriteCode(T->EnterModelLock + 1, &T->ResourceLock, 4) && WriteCode(T->LeaveModelLock + 1, &T->ResourceLock, 4);
        Log("Loading deadlock (one lock order for models and resources): %s", Ok ? "ok" : "FAILED (unexpected bytes)");
    }

    ApplyLoadWait();

    const int MaxFrameRate = IniInt("Video", "MaxFrameRate", 60);
    if (MaxFrameRate > 0) {
        if (MaxFrameRate < 10 || MaxFrameRate > 1000) Log("Video.MaxFrameRate=%d is invalid (10 to 1000, or 0)", MaxFrameRate);
        else {
            QueryPerformanceFrequency(&Frequency);
            FrameSeconds = 1.0 / (double)MaxFrameRate;
            HMODULE Winmm = LoadLibraryA("winmm.dll");
            BeginTimePeriod = Winmm ? (TimePeriodFunctionType)GetProcAddress(Winmm, "timeBeginPeriod") : NULL;
            if (BeginTimePeriod) BeginTimePeriod(1);
            Log("Frame rate limited to %d per second (system timer %s)", MaxFrameRate, BeginTimePeriod ? "at 1 ms" : "as it is");
        }
    }

    if (FrameCallbackCount || FrameSeconds) {
        OriginalFrame = (FrameFunctionType)T->FrameFunction;
        Log("Frame hook (%d RiotFix callbacks%s): %s", FrameCallbackCount, FrameSeconds ? ", frame rate limit" : "",
            RedirectCall(T->FrameCall, T->FrameFunction, (DWORD)FrameHook) ? "ok" : "FAILED (unexpected bytes)");
    }
}
