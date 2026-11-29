/*
 * RiotTrap - who writes the game's display size and display flags (diagnostic)
 *
 * DRAFT (not compiled, not tried in play).
 *
 * Why: the log of 0.6.28s shows the game's settings block empty (version 0, 800x600) when Direct3D is created and
 * filled (version 0x105, windowed, 1920x1080) before CreateDevice, while the registry holds 1024x768. Something puts
 * 1920x1080 there in between, and no instruction that names the width writes it (Ghidra lists only PUSHes of its
 * address), so the writer is one that gets the address in a register. A write watch finds it without guessing.
 *
 * Tried and failed (0.6.28t): a hardware data breakpoint (debug register 0) set on the loading thread. The log said
 * it was set and then showed no hit at all, not even for the write the game makes when it exits.
 *
 * How: the 4 KB page of the game's data that holds the width and the flags is made read-only. A write to it raises
 * an access violation that a vectored handler sees: the handler logs it when the address is the width or the flags,
 * makes the page writable, sets the trap flag so that the CPU runs that one instruction, and makes the page
 * read-only again on the single-step that follows. It works for every thread. Nothing in the game's code is patched.
 * Which thread is in the middle of a step is kept per thread (a thread-local slot): 0.6.28u kept it in one variable,
 * two threads faulting together mixed it up and the game died on a single-step nobody had asked for.
 * Risks, so that a strange run is read for what it may be: every write to that page is slowed (a few microseconds),
 * and a write made by the system on the game's behalf into that page (a read into a buffer there) would fail instead
 * of reaching the handler. If the game behaves differently with WatchSize=1 than without, that is the first suspect.
 * What the log gives, per write: the address of the instruction that writes (open it in Ghidra), the first words of
 * the stack (the first is the return address when the writer is a small function), ecx, esi and edi (a block copy
 * shows its destination in edi), the value before and, on the next line, after. Other writes to the page are named
 * once per instruction, up to 16 instructions.
 *
 * Seen in play (0.6.28u, The Suffering, registry 1920x1080): the width goes 0 -> 800 at 0x40546B (the defaults, before
 * Direct3D is created) and 800 -> 1920 at 0x4388AF (inside FUN_00438880, called by FUN_00438B40, with the registry's
 * value in edi); then nothing writes it again before CreateDevice.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotTrap.h"
#include <string.h>

enum { MostLogged = 60, MostOthers = 16, PageBytes = 0x1000 };

typedef struct { DWORD Width, Flags; } TrapAddresses;
static const TrapAddresses Addresses[GameCount] = { [GamePIH] = { 0x5C6CEC, 0x5C6CE8 } };

static const TrapAddresses *A;
static DWORD Page, StepSlot = TLS_OUT_OF_INDEXES;
static LONG Hits, OthersSeen;
static DWORD OtherEips[MostOthers];

static const char *NameOf(DWORD Address) { return Address == A->Width ? "width" : "flags"; }

static int Watched(DWORD Address) { return (Address >= A->Width && Address < A->Width + 4) || (Address >= A->Flags && Address < A->Flags + 4); }

static LONG CALLBACK TrapHandler(EXCEPTION_POINTERS *Info) {
    const EXCEPTION_RECORD *const Record = Info->ExceptionRecord;
    CONTEXT *const Context = Info->ContextRecord;
    DWORD Old;
    if (Record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && Record->NumberParameters >= 2 && Record->ExceptionInformation[0] == 1) {
        const DWORD Address = (DWORD)Record->ExceptionInformation[1];
        if ((Address & ~(DWORD)(PageBytes - 1)) != Page) return EXCEPTION_CONTINUE_SEARCH;
        size_t Mark = 1;
        if (Watched(Address)) {
            const DWORD Start = Address >= A->Flags && Address < A->Flags + 4 ? A->Flags : A->Width;
            const LONG Number = InterlockedIncrement(&Hits);
            if (Number <= MostLogged) {
                DWORD Stack[3] = { 0, 0, 0 };
                const DWORD *const Top = (const DWORD *)(size_t)Context->Esp;
                if (!IsBadReadPtr(Top, sizeof Stack)) memcpy(Stack, Top, sizeof Stack);
                Log("[trap] write %ld to the display %s (0x%lX), was 0x%lX; the instruction at 0x%lX; stack 0x%lX 0x%lX 0x%lX; ecx 0x%lX esi 0x%lX edi 0x%lX",
                    (long)Number, NameOf(Start), (unsigned long)Start, (unsigned long)*(const DWORD *)(size_t)Start, (unsigned long)Context->Eip,
                    (unsigned long)Stack[0], (unsigned long)Stack[1], (unsigned long)Stack[2], (unsigned long)Context->Ecx,
                    (unsigned long)Context->Esi, (unsigned long)Context->Edi);
                Mark = (size_t)Number + 1 + ((size_t)(Start == A->Flags) << 16);   /* 2 or more: log the value after */
            }
        } else {
            int Known = 0;
            const LONG Count = OthersSeen;
            for (LONG Index = 0; Index < Count && Index < MostOthers; Index++) if (OtherEips[Index] == Context->Eip) Known = 1;
            if (!Known && Count < MostOthers) {
                OtherEips[Count] = Context->Eip;
                OthersSeen = Count + 1;
                Log("[trap] (another write in the same page: 0x%lX, by the instruction at 0x%lX)", (unsigned long)Address, (unsigned long)Context->Eip);
            }
        }
        TlsSetValue(StepSlot, (LPVOID)Mark);
        VirtualProtect((void *)(size_t)Page, PageBytes, PAGE_READWRITE, &Old);
        Context->EFlags |= 0x100;   /* trap flag: one instruction, then a single-step exception */
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (Record->ExceptionCode == EXCEPTION_SINGLE_STEP) {
        const size_t Mark = (size_t)TlsGetValue(StepSlot);
        if (!Mark) return EXCEPTION_CONTINUE_SEARCH;   /* not a step this module asked for */
        TlsSetValue(StepSlot, NULL);
        VirtualProtect((void *)(size_t)Page, PageBytes, PAGE_READONLY, &Old);
        if (Mark >= 2) {
            const int OfFlags = (Mark >> 16) != 0;
            const DWORD Start = OfFlags ? A->Flags : A->Width;
            Log("[trap]   write %lu done: the display %s is now 0x%lX", (unsigned long)((Mark & 0xFFFF) - 1), NameOf(Start),
                (unsigned long)*(const DWORD *)(size_t)Start);
        }
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void RiotTrapApply(void) {
    if (CurrentGame == GameUnknown || !Addresses[CurrentGame].Width || !IniInt("Debug", "WatchSize", 0)) return;
    A = &Addresses[CurrentGame];
    Page = A->Width & ~(DWORD)(PageBytes - 1);
    if ((A->Flags & ~(DWORD)(PageBytes - 1)) != Page) { Log("Trap ([Debug] WatchSize): the width and the flags are not in one page; nothing watched"); return; }
    StepSlot = TlsAlloc();
    if (StepSlot == TLS_OUT_OF_INDEXES) { Log("Trap ([Debug] WatchSize): no thread-local slot; nothing watched"); return; }
    if (!AddVectoredExceptionHandler(1, TrapHandler)) { Log("Trap ([Debug] WatchSize): the exception handler could not be added"); return; }
    DWORD Old;
    if (!VirtualProtect((void *)(size_t)Page, PageBytes, PAGE_READONLY, &Old)) {
        Log("Trap ([Debug] WatchSize): the page 0x%lX could not be protected (error %lu)", (unsigned long)Page, GetLastError());
        return;
    }
    Log("Trap ([Debug] WatchSize): writes to the display width (0x%lX) and flags (0x%lX) are watched (page 0x%lX, protection was 0x%lX)",
        (unsigned long)A->Width, (unsigned long)A->Flags, (unsigned long)Page, (unsigned long)Old);
}
