/* RiotHang - see RiotHang.h. Licence: MIT */
#include "RiotHang.h"
#include "RiotCore.h"
#include "RiotDevice.h"
#include <stdio.h>
#include <string.h>
#include <tlhelp32.h>

enum {
    MostThreads = 128,
    StackBytes = 2048,
    MostNames = 64,
    MostStackHits = 10,
    MostDumps = 40,                 /* in a whole session */
    DumpsFast = 6,                  /* the first dumps of a stall come every FastGap ms, the rest every SlowGap */
    FastGap = 1500,
    SlowGap = 10000,
    StartLimit = 10000              /* before the first Present: the game is starting up, which takes a while */
};

static volatile LONG PresentCount;
static volatile DWORD RenderThread;

static void BeforePresent(void *Device) {
    (void)Device;
    RenderThread = GetCurrentThreadId();
    InterlockedIncrement((LONG volatile *)&PresentCount);
}

/* The name of the module an address is in, found without the loader's lock (the lock may be held by a thread that is stuck): VirtualQuery tells the image's base
 * and the kernel tells the file mapped there. Names are remembered per base. */
static struct { DWORD Base; char Name[40]; } Names[MostNames];
static int NameCount;
typedef DWORD (WINAPI *MappedNameFunction)(HANDLE, LPVOID, LPSTR, DWORD);
static MappedNameFunction MappedName;

static const char *NameOfImage(DWORD Base) {
    for (int Index = 0; Index < NameCount; Index++) if (Names[Index].Base == Base) return Names[Index].Name;
    if (NameCount >= MostNames) return "?";
    char Path[MAX_PATH] = "";
    if (MappedName) MappedName(GetCurrentProcess(), (LPVOID)Base, Path, sizeof Path);
    const char *Last = strrchr(Path, '\\');
    Names[NameCount].Base = Base;
    snprintf(Names[NameCount].Name, sizeof Names[NameCount].Name, "%s", Last ? Last + 1 : (Path[0] ? Path : "?"));
    return Names[NameCount++].Name;
}

static void Describe(DWORD Address, char *Out, size_t Size) {
    MEMORY_BASIC_INFORMATION Info;
    if (VirtualQuery((LPCVOID)Address, &Info, sizeof Info) && Info.State == MEM_COMMIT && Info.Type == MEM_IMAGE)
        snprintf(Out, Size, "%s+0x%lx", NameOfImage((DWORD)Info.AllocationBase), (unsigned long)(Address - (DWORD)Info.AllocationBase));
    else snprintf(Out, Size, "0x%08lx(%s)", (unsigned long)Address, Info.State != MEM_COMMIT ? "unmapped" : Info.Type == MEM_PRIVATE ? "private" : "mapped");
}

/* A value on the stack is taken for a return address when it is in executable image memory and a call instruction ends right before it. */
static int IsReturnAddress(DWORD Value) {
    MEMORY_BASIC_INFORMATION Info;
    if (Value < 0x10000 || !VirtualQuery((LPCVOID)Value, &Info, sizeof Info) || Info.State != MEM_COMMIT || Info.Type != MEM_IMAGE) return 0;
    if (!(Info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
    unsigned char P[8]; SIZE_T Got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(Value - 8), P, sizeof P, &Got) || Got != sizeof P) return 0;
    return P[3] == 0xE8                                        /* call rel32 */
        || (P[2] == 0xFF && (P[3] & 0x38) == 0x10)             /* call [disp32], call [reg+disp32] */
        || (P[1] == 0xFF && (P[2] & 0x38) == 0x10)             /* call [reg+reg*s+disp32] */
        || (P[4] == 0xFF && (P[5] & 0x38) == 0x10)             /* call [reg+disp8] and with a SIB byte */
        || (P[5] == 0xFF && (P[6] & 0x38) == 0x10)
        || (P[6] == 0xFF && (P[7] & 0x38) == 0x10);            /* call reg, call [reg] */
}

typedef LONG (WINAPI *QueryThreadFunction)(HANDLE, ULONG, PVOID, ULONG, PULONG);
static QueryThreadFunction QueryThread;

/* The processor time each thread had at the last dump, to tell a thread that works from one that waits. */
static struct { DWORD Thread; unsigned long long Time; } Before[MostThreads];
static int BeforeCount;
static DWORD LastDumpTick;

static void DumpOneThread(DWORD Thread, int Number) {
    HANDLE Handle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, Thread);
    if (!Handle) { Log("[hang]   thread %lu: cannot be opened (error %lu)", (unsigned long)Thread, (unsigned long)GetLastError()); return; }
    static unsigned char Stack[StackBytes];
    SIZE_T Got = 0; CONTEXT Context; memset(&Context, 0, sizeof Context); Context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    int Read = 0;
    /* Nothing but these calls while the thread is stopped: no log, no allocation, no lock of the process's own. */
    if (SuspendThread(Handle) != (DWORD)-1) {
        if (GetThreadContext(Handle, &Context)) Read = ReadProcessMemory(GetCurrentProcess(), (LPCVOID)Context.Esp, Stack, sizeof Stack, &Got) != 0;
        ResumeThread(Handle);
    } else { Log("[hang]   thread %lu: cannot be stopped (error %lu)", (unsigned long)Thread, (unsigned long)GetLastError()); CloseHandle(Handle); return; }

    DWORD Start = 0; char StartName[96] = "?";
    if (QueryThread && QueryThread(Handle, 9 /* ThreadQuerySetWin32StartAddress */, &Start, sizeof Start, NULL) == 0 && Start) Describe(Start, StartName, sizeof StartName);
    FILETIME Created, Exited, Kernel, User; unsigned long long Total = 0;
    if (GetThreadTimes(Handle, &Created, &Exited, &Kernel, &User))
        Total = (((unsigned long long)Kernel.dwHighDateTime << 32) | Kernel.dwLowDateTime) + (((unsigned long long)User.dwHighDateTime << 32) | User.dwLowDateTime);
    CloseHandle(Handle);

    char Cpu[80] = "first look";
    for (int Index = 0; Index < BeforeCount; Index++)
        if (Before[Index].Thread == Thread) {
            const double Used = (double)(Total - Before[Index].Time) / 10000.0;   /* 100 ns units to ms */
            const double Window = (double)(GetTickCount() - LastDumpTick);
            snprintf(Cpu, sizeof Cpu, "%.0f ms of processor in %.0f ms: %s", Used, Window, Used > Window * 0.5 ? "BUSY" : Used < Window * 0.05 ? "WAITING" : "partly busy");
            Before[Index].Time = Total; Total = 0; break;
        }
    if (Total && BeforeCount < MostThreads) { Before[BeforeCount].Thread = Thread; Before[BeforeCount].Time = Total; BeforeCount++; }

    char Where[96] = "?";
    if (Read) Describe(Context.Eip, Where, sizeof Where);
    char Line[1400]; int Length = snprintf(Line, sizeof Line, "[hang]   dump %d thread %lu%s, started at %s, now at %s, %s; calls on its stack:", Number, (unsigned long)Thread, Thread == RenderThread ? " (the one that presents)" : "", StartName, Where, Cpu);
    if (Read) {
        int Hits = 0;
        for (SIZE_T Offset = 0; Offset + 4 <= Got && Hits < MostStackHits && Length < (int)sizeof Line - 100; Offset += 4) {
            DWORD Value; memcpy(&Value, Stack + Offset, 4);
            if (!IsReturnAddress(Value)) continue;
            char Name[96]; Describe(Value, Name, sizeof Name);
            Length += snprintf(Line + Length, sizeof Line - Length, "%s%s", Hits ? " < " : " ", Name);
            Hits++;
        }
        if (!Hits) snprintf(Line + Length, sizeof Line - Length, " none found in the top %lu bytes", (unsigned long)Got);
    }
    Log("%s", Line);
}


/* 0.6.70ag: the resource loader of The Suffering (PIH), read from its own memory (nothing is changed). The decompiled code, by the addresses of Suffering.exe:
 * DAT_005C5D70 holds the loader object; its table is at 0x591538 and its method +0x10 (FUN_00468F30) puts a request in the queue and calls SetEvent on the work event
 * only when it queued something; the loader thread (FUN_004692F0) waits on that event and only then empties the queue (FUN_00469250). The game's main thread, asking for
 * a resource to be loaded at once, sleeps in 200 ms steps until the resource's state changes (FUN_00463D30), with no time limit. So a freeze with the queue holding a request,
 * the event not signalled and the loader waiting is a lost wake-up; a freeze with the queue empty is a request that was dropped. This line tells which one it is. */
typedef LONG (WINAPI *QueryEventFunction)(HANDLE, ULONG, PVOID, ULONG, PULONG);

static int Peek(DWORD Address, DWORD *Value) {
    SIZE_T Got = 0;
    return Address >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), (LPCVOID)Address, Value, sizeof *Value, &Got) && Got == sizeof *Value;
}

/* 0.6.77e: the second game's loader is the object in DAT_006392E8 (its method +0x10 is called by FUN_00469BC0, the 200 ms wait loop, as the first game's
 * FUN_00468F30 is by FUN_00463D30). The offsets inside the object are the first game's: their layout is NOT verified in the second game, and the log says so. */
typedef struct { DWORD ObjectVariable, ExpectedTable, FinishedCount, RoomCount; } LoaderAddresses;
static const LoaderAddresses Loaders[GameCount] = {
    [GamePIH] = { 0x5C5D70, 0x591538, 0x6DC9A0, 0x6DC99C },
    [GameTTB] = { 0x6392E8, 0, 0, 0 },
};

/* 0.6.77e: what the game is waiting for, written by the hook on FUN_00469BC0 (second game). */
static volatile DWORD WaitThreadId, WaitStartTick, WaitRequestId;
static DWORD WaitRequestWords[4];

static void LookAtLoader(void) {
    if (CurrentGame != GamePIH && CurrentGame != GameTTB) return;
    const LoaderAddresses *L = &Loaders[CurrentGame];
    DWORD Object = 0, Table = 0;
    if (CurrentGame == GameTTB && WaitStartTick)
        Log("[hang]   the game's thread %lu has waited %lu ms in FUN_00469BC0 for resource %lu_%04lX (request words %08lX %08lX %08lX %08lX)", (unsigned long)WaitThreadId,
            (unsigned long)(GetTickCount() - WaitStartTick), (unsigned long)(WaitRequestId >> 16), (unsigned long)(WaitRequestId & 0xFFFF), (unsigned long)WaitRequestWords[0],
            (unsigned long)WaitRequestWords[1], (unsigned long)WaitRequestWords[2], (unsigned long)WaitRequestWords[3]);
    if (!Peek(L->ObjectVariable, &Object) || !Object) { Log("[hang]   loader: no object at 0x%lX yet", (unsigned long)L->ObjectVariable); return; }
    if (!Peek(Object, &Table)) { Log("[hang]   loader: object %08lX cannot be read", (unsigned long)Object); return; }
    DWORD QueueVariable = 0, Head = 0, EventVariable = 0, Event = 0, Section = 0, Lock = 0, Owner = 0, Finished = 0, Room = 0;
    /* Second game, proven by FUN_0046F920: the queue object has the number of requests at +0 and the first node at +8 (the first game's layout is not known). */
    DWORD Pending = 0;
    const int HaveHead = Peek(Object + 0x18, &QueueVariable) && Peek(QueueVariable + (CurrentGame == GameTTB ? 8 : 0), &Head) && (CurrentGame != GameTTB || Peek(QueueVariable, &Pending));
    const int HaveEvent = Peek(Object + 0x10, &EventVariable) && Peek(EventVariable, &Event);
    const int HaveSection = Peek(Object + 0x14, &Section) && Peek(Section + 4, &Lock) && Peek(Section + 12, &Owner);
    if (L->FinishedCount) Peek(L->FinishedCount, &Finished);
    if (L->RoomCount) Peek(L->RoomCount, &Room);
    char EventText[64] = "unknown", PendingText[48] = "";
    if (HaveEvent && Event) {
        static QueryEventFunction Query; static int Looked;
        if (!Looked) { Looked = 1; HMODULE Ntdll = GetModuleHandleA("ntdll.dll"); if (Ntdll) Query = (QueryEventFunction)(void *)GetProcAddress(Ntdll, "NtQueryEvent"); }
        struct { LONG Type, State; } Info = { -1, -1 };
        if (Query && Query((HANDLE)Event, 0 /* EventBasicInformation */, &Info, sizeof Info, NULL) == 0)
            snprintf(EventText, sizeof EventText, "%s, %s", Info.Type == 1 ? "auto-reset" : "manual-reset", Info.State ? "SIGNALLED" : "not signalled");
        else snprintf(EventText, sizeof EventText, "handle %08lX, state not readable", (unsigned long)Event);
    }
    Log("[hang]   loader: object %08lX, table %08lX (%s); request queue %s%s; work event %s; its lock: %s; free request nodes %lu of %lu",
        (unsigned long)Object, (unsigned long)Table, !L->ExpectedTable ? "not known in this game: the fields below are read at the first game's offsets, unverified" :
        Table == L->ExpectedTable ? "as expected" : "NOT the one expected",
        !HaveHead ? "unreadable" : Head ? "NOT EMPTY (a request is waiting)" : "empty",
        CurrentGame == GameTTB && HaveHead ? (snprintf(PendingText, sizeof PendingText, ", %lu request(s) counted", (unsigned long)Pending), PendingText) : "", EventText,
        !HaveSection ? "unreadable" : Lock == (DWORD)-1 ? "free" : "HELD (lock count above the free value)",
        (unsigned long)Finished, (unsigned long)Room);
    if (HaveSection && Lock != (DWORD)-1) Log("[hang]   loader: the lock's owner is thread %lu, lock count field %ld", (unsigned long)Owner, (long)Lock);
}


/* 0.6.74h. The freeze after a menu button (0.6.74 logs): the main thread sits in FUN_6DBBC3C0 of Suffering.rfl (RVA 0xBC3C0), which builds a screen object, stores it in
 * DAT_6DC7BBFC (RVA 0x17BBFC) and then spins with no sleep and no limit on  while ((screen[1] & 1) == 0) FUN_6DB508A0(screen);  until every resource the screen needs is
 * loaded (a handle that never reaches state 3 keeps it there for ever). This reads, with ReadProcessMemory only (nothing is called, no lock is taken), what shows which part
 * of the screen is not ready: the screen's tree (class, descriptor index, ready bit), the group of six resources (record in the table DAT_6DC7BF7C, RVA 0x17BF7C) and the
 * state of each handle found in it in the texture manager (DAT_6DC7BF80, RVA 0x17BF80, hash table at +0x24, nodes chained at +0x18, state = low two bits of the word at
 * node+0xE: 1 = not loaded or failed, 2 = requested, 3 = loaded; data pointer at node+0x20). Offsets are the Ghidra ones minus the image base 0x6DB00000. */
static DWORD RflBase;

static DWORD FindModule(const wchar_t *Wanted) {
    /* The process environment block, by NtQueryInformationProcess (the module list is then read without the loader's lock, which a stuck thread may hold). */
    typedef LONG (WINAPI *QueryProcessFunction)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static QueryProcessFunction QueryProcess; static int Looked;
    if (!Looked) { Looked = 1; HMODULE Ntdll = GetModuleHandleA("ntdll.dll"); if (Ntdll) QueryProcess = (QueryProcessFunction)(void *)GetProcAddress(Ntdll, "NtQueryInformationProcess"); }
    DWORD Information[6] = { 0 }, Ldr = 0, Next = 0;   /* PROCESS_BASIC_INFORMATION: the block's address is the second field */
    if (!QueryProcess || QueryProcess(GetCurrentProcess(), 0, Information, sizeof Information, NULL) != 0) return 0;
    const DWORD Peb = Information[1];
    if (!Peek(Peb + 0x0C, &Ldr) || !Peek(Ldr + 0x14, &Next)) return 0;
    const DWORD Head = Ldr + 0x14;
    for (int Step = 0; Step < 512 && Next && Next != Head; Step++) {
        DWORD Base = 0, Length = 0, Name = 0;
        wchar_t Text[40] = L"";
        if (Peek(Next + 0x10, &Base) && Peek(Next + 0x24, &Length) && Peek(Next + 0x28, &Name) && Name) {
            SIZE_T Got = 0; const unsigned Bytes = (Length & 0xFFFF) < sizeof Text - 2 ? (Length & 0xFFFF) : (unsigned)sizeof Text - 2;
            if (ReadProcessMemory(GetCurrentProcess(), (LPCVOID)Name, Text, Bytes, &Got) && Got == Bytes && _wcsicmp(Text, Wanted) == 0) return Base;
        }
        if (!Peek(Next, &Next)) return 0;
    }
    return 0;
}

static void DumpWords(const char *Tag, DWORD Address, int Dwords) {
    for (int Row = 0; Row < Dwords; Row += 8) {
        char Line[160]; int Used = 0;
        for (int Index = Row; Index < Row + 8 && Index < Dwords; Index++) {
            DWORD Value = 0;
            Used += Peek(Address + (DWORD)Index * 4, &Value) ? snprintf(Line + Used, sizeof Line - (size_t)Used, " %08lX", (unsigned long)Value)
                                                              : snprintf(Line + Used, sizeof Line - (size_t)Used, " ........");
        }
        Log("[hang]       %s+0x%02X:%s", Tag, Row * 4, Line);
    }
}

static void LookUpHandle(DWORD Manager, DWORD Handle) {
    DWORD Node = 0;
    if (!Peek(Manager + 0x24 + ((Handle * 0x59) & 0xFF) * 4, &Node)) { Log("[hang]       handle %08lX: the manager's table cannot be read", (unsigned long)Handle); return; }
    int Steps = 0;
    for (; Node && Steps < 64; Steps++) {
        DWORD Key = 0;
        if (!Peek(Node + 4, &Key)) { Node = 0; break; }
        if (Key == Handle) break;
        if (!Peek(Node + 0x18, &Node)) { Node = 0; break; }
    }
    if (!Node || Steps >= 64) { Log("[hang]       handle %08lX: NO NODE in its chain (%s)", (unsigned long)Handle, Steps >= 64 ? "chain longer than 64: a loop?" : "not created"); return; }
    DWORD Word = 0, Data = 0, Vtable = 0; char Where[64];
    Peek(Node + 0x0C, &Word); Peek(Node + 0x20, &Data); Peek(Node, &Vtable); Describe(Vtable, Where, sizeof Where);
    const unsigned State = (Word >> 16) & 3;
    Log("[hang]       handle %08lX: node %08lX class %s, state %u (%s), word %04lX, data %08lX%s", (unsigned long)Handle, (unsigned long)Node, Where, State,
        State == 3 ? "loaded" : State == 2 ? "requested" : State == 1 ? "not loaded or failed" : "other", (unsigned long)(Word >> 16), (unsigned long)Data,
        State == 3 && !Data ? " (loaded but NO DATA: the screen counts it as not ready)" : "");
}

static void ScreenTree(DWORD Object, int Depth, int *Budget) {
    DWORD Vtable = 0, Flags = 0, Index = 0, Vector = 0, Count = 0; char Where[64];
    Peek(Object, &Vtable); Peek(Object + 4, &Flags); Peek(Object + 0x0C, &Index); Peek(Object + 0x50, &Vector); Peek(Object + 0x58, &Count);
    Describe(Vtable, Where, sizeof Where);
    Log("[hang]   %*sscreen part %08lX class %s, descriptor index 0x%lX, flags %08lX: %s, %lu child(ren)", Depth * 2, "", (unsigned long)Object, Where, (unsigned long)Index,
        (unsigned long)Flags, (Flags & 1) ? "ready" : "NOT READY", (unsigned long)Count);
    if (Depth >= 5 || Count > 64 || !Vector) return;
    for (DWORD Child = 0; Child < Count; Child++) {
        DWORD Part = 0;
        if (!Peek(Vector + Child * 4, &Part) || !Part) continue;
        if (--*Budget < 0) { Log("[hang]   (the tree is cut here)"); return; }
        ScreenTree(Part, Depth + 1, Budget);
    }
}

static void LookAtScreen(void) {
    if (CurrentGame != GamePIH) return;
    if (!RflBase) RflBase = FindModule(L"Suffering.rfl");
    if (!RflBase) { Log("[hang]   screen: Suffering.rfl was not found in the module list"); return; }
    DWORD Screen = 0, Manager = 0, Blocks = 0, Free = 0, Table = 0;
    Peek(RflBase + 0x17BBFC, &Screen); Peek(RflBase + 0x17BF80, &Manager); Peek(RflBase + 0x17BF7C, &Table);
    Peek(0x5DC314, &Blocks); Peek(0x5DC320, &Free);
    Log("[hang]   screen: Suffering.rfl at %08lX, screen object %08lX, texture manager %08lX (%s), descriptor table %08lX; object pool: %lu block(s), %lu free",
        (unsigned long)RflBase, (unsigned long)Screen, (unsigned long)Manager, Manager == 0x5C8BD0 ? "as expected" : "NOT the one expected", (unsigned long)Table,
        (unsigned long)Blocks, (unsigned long)Free);
    if (!Screen) { Log("[hang]   screen: none is being built, so the wait loop of FUN_6DBBC3C0 is not what holds the game"); return; }
    int Budget = 64;
    ScreenTree(Screen, 0, &Budget);
    DWORD Group = 0, Id = 0;
    if (!Peek(Screen + 0x5C, &Group) || !Group) { Log("[hang]   screen: no group of resources (screen+0x5C is empty)"); return; }
    Peek(Group, &Id);
    if (Id == 0xFFFFFFFF) { Log("[hang]   screen: the group has id -1 (nothing to wait for there)"); return; }
    DWORD Count = 0, Pages = 0, Stride = 0;
    Peek(Table + 0x1C, &Count); Peek(Table + 4, &Pages); Peek(Table + 0x18, &Stride);
    Log("[hang]   screen: resource group %08lX has id 0x%lX; the table holds %lu record(s) of %lu bytes", (unsigned long)Group, (unsigned long)Id, (unsigned long)Count, (unsigned long)Stride);
    if ((int)Id < 0 || Id >= Count) { Log("[hang]   screen: THE GROUP'S ID IS OUTSIDE THE TABLE: the readiness check of the group can never pass"); return; }
    DWORD Page = 0, Record = 0, Sub = 0, Mark = 0;
    Peek(Pages + (Id >> 10) * 4, &Page);
    Record = Page + (Id & 0x3FF) * Stride;
    Peek(Record + 0x1C, &Mark); Peek(Record + 4, &Sub);
    Log("[hang]   screen: record %08lX (mark %08lX), its sub-object %08lX; raw words follow, then every word that looks like a handle (high word 1 to 255)", (unsigned long)Record,
        (unsigned long)Mark, (unsigned long)Sub);
    DumpWords("record", Record, 32);
    if (Sub) DumpWords("sub-object", Sub, 32);
    int Shown = 0;
    for (int Pass = 0; Pass < 2 && Manager; Pass++) {
        const DWORD Base = Pass ? Sub : Record;
        for (int Index = 0; Base && Index < 64 && Shown < 24; Index++) {
            DWORD Value = 0;
            if (Peek(Base + (DWORD)Index * 4, &Value) && (Value >> 16) >= 1 && (Value >> 16) <= 255 && (Value & 0xFFFF)) { LookUpHandle(Manager, Value); Shown++; }
        }
    }
}


/* 0.6.70ai. Every request the resource loader drops goes through one function, FUN_00467EA0 (PIH): the request filter (FUN_00468130: file not found, more than 1 MB,
 * offset or size 0x7FFFFFFF) and the batch worker (FUN_004684B0: no memory for the data) call it with an error code and the request, and it hands the error to the
 * requester's own callback. The code is kept nowhere, so a breakpoint at its first byte (an int3, caught here in C and stepped over) writes it down when it happens:
 * the code, the request, the resource it was for, who called, and what those two objects hold, with the text any of their pointers lead to (a file name). */
static const DWORD ErrorEntry = 0x467EA0;
static BYTE ErrorByte;
static volatile DWORD StepThread;
static volatile LONG ErrorCount;

static void Text(DWORD Pointer, char *Out, size_t Size) {
    Out[0] = 0;
    BYTE Buffer[48]; SIZE_T Got = 0;
    if (Pointer < 0x10000 || !ReadProcessMemory(GetCurrentProcess(), (LPCVOID)Pointer, Buffer, sizeof Buffer, &Got) || Got < 5) return;
    size_t Length = 0;
    while (Length < Got && Buffer[Length] >= 32 && Buffer[Length] < 127) Length++;
    if (Length < 4 || (Length < Got && Buffer[Length] != 0)) return;
    snprintf(Out, Size, " \"%.*s\"", (int)Length, (const char *)Buffer);
}

static void DumpObject(const char *Name, DWORD Address, int Dwords) {
    char Line[256]; int Used = 0;
    for (int Index = 0; Index < Dwords; Index++) {
        DWORD Value = 0;
        if (!Peek(Address + (DWORD)Index * 4, &Value)) { Used += snprintf(Line + Used, sizeof Line - (size_t)Used, " ........"); continue; }
        Used += snprintf(Line + Used, sizeof Line - (size_t)Used, " %08lX", (unsigned long)Value);
        if (Used > (int)sizeof Line - 24) break;
    }
    Log("[loader]   %s %08lX:%s", Name, (unsigned long)Address, Line);
    for (int Index = 0; Index < Dwords; Index++) {
        DWORD Value = 0; char Shown[64];
        if (Peek(Address + (DWORD)Index * 4, &Value)) { Text(Value, Shown, sizeof Shown); if (Shown[0]) Log("[loader]     %s+0x%02X points to%s", Name, Index * 4, Shown); }
    }
}

/* 0.6.70aj. The 0.6.70ai log: a drop is routine (error -13, a chunk the package does not hold, 60 of them in the first 10 s, and the game goes on), so the first 60 used the
 * whole allowance before any freeze. Now every drop gets one short line (up to 3000), and the long dump (request and resource) is kept for the first drop of each kind
 * (error code, chunk type, callback) and for every error code other than -13. */
static void ReportError(const CONTEXT *C) {
    const LONG Number = InterlockedIncrement(&ErrorCount);
    if (Number > 3000) return;
    DWORD Return = 0, Code = 0, Resource = 0, Key = 0, Chunk = 0, File = 0, Callback = 0;
    Peek(C->Esp, &Return); Peek(C->Esp + 4, &Code); Peek(C->Ecx + 0x24, &Resource); Peek(C->Ecx + 0x28, &Chunk); Peek(C->Ecx + 0x1C, &File); Peek(C->Ecx + 0x40, &Callback);
    if (Resource) Peek(Resource + 4, &Key);
    BYTE Flags = 0; SIZE_T Got = 0; DWORD State = 0;
    if (Resource) { ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(Resource + 0xE), &Flags, 1, &Got); State = Flags & 3; }
    char Where[96], Who[96]; AddressName(Return, Where, sizeof Where); AddressName(Callback, Who, sizeof Who);
    Log("[loader] drop #%ld: error %ld, resource %08lX (key %lu_%04lX, state %lu), chunk 0x%lX, file object %08lX, callback %s, called from %s, thread %lu",
        (long)Number, (long)(int)Code, (unsigned long)Resource, (unsigned long)(Key >> 16), (unsigned long)(Key & 0xFFFF), (unsigned long)State, (unsigned long)Chunk, (unsigned long)File, Who, Where, (unsigned long)GetCurrentThreadId());
    static struct { DWORD Code, Chunk, Callback; } Kinds[32]; static int KindCount; int Known = 0;
    for (int I = 0; I < KindCount; I++) if (Kinds[I].Code == Code && Kinds[I].Chunk == Chunk && Kinds[I].Callback == Callback) Known = 1;
    if (!Known && KindCount < 32) { Kinds[KindCount].Code = Code; Kinds[KindCount].Chunk = Chunk; Kinds[KindCount].Callback = Callback; KindCount++; }
    static LONG Longs; if (Known && Code == (DWORD)-13) return;
    if (InterlockedIncrement(&Longs) > 150) return;
    Log("[loader]   (the first of its kind, or an error other than -13: request and resource follow; state 2 = waiting, 1 = ready)");
    DumpObject("request", C->Ecx, 17);
    if (Resource) DumpObject("resource", Resource, 16);
}

static LONG CALLBACK ErrorBreak(EXCEPTION_POINTERS *Info) {
    CONTEXT *C = Info->ContextRecord;
    const DWORD Kind = Info->ExceptionRecord->ExceptionCode;
    if (Kind == EXCEPTION_BREAKPOINT && (DWORD)(UINT_PTR)Info->ExceptionRecord->ExceptionAddress == ErrorEntry) {
        ReportError(C);
        *(volatile BYTE *)ErrorEntry = ErrorByte;      /* the real first byte back, run it, and put the breakpoint again after that one step */
        FlushInstructionCache(GetCurrentProcess(), (LPCVOID)ErrorEntry, 1);
        StepThread = GetCurrentThreadId();
        C->Eip = ErrorEntry;
        C->EFlags |= 0x100;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (Kind == EXCEPTION_SINGLE_STEP && StepThread == GetCurrentThreadId()) {
        StepThread = 0;
        *(volatile BYTE *)ErrorEntry = 0xCC;
        FlushInstructionCache(GetCurrentProcess(), (LPCVOID)ErrorEntry, 1);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void WatchLoaderErrors(void) {
    if (CurrentGame != GamePIH) return;
    BYTE First = 0; SIZE_T Got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)ErrorEntry, &First, 1, &Got) || Got != 1 || First != 0x6A) {
        Log("Loader error watch: the first byte of FUN_00467EA0 is %02X, not the expected 6A; not armed", First);
        return;
    }
    DWORD Old;
    if (!VirtualProtect((LPVOID)ErrorEntry, 1, PAGE_EXECUTE_READWRITE, &Old)) { Log("Loader error watch: the page could not be made writable (error %lu)", (unsigned long)GetLastError()); return; }
    if (!AddVectoredExceptionHandler(1, ErrorBreak)) { Log("Loader error watch: the exception handler could not be added"); return; }
    ErrorByte = First;
    *(volatile BYTE *)ErrorEntry = 0xCC;
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)ErrorEntry, 1);
    Log("Loader error watch: every request the resource loader drops is written as [loader] (0.6.70aj)");
}

static int DumpNumber;

static void DumpAll(DWORD StuckMs) {
    if (DumpNumber >= MostDumps) return;
    DumpNumber++;
    IO_COUNTERS Io; unsigned long long Reads = 0, Bytes = 0;
    if (GetProcessIoCounters(GetCurrentProcess(), &Io)) { Reads = Io.ReadOperationCount; Bytes = Io.ReadTransferCount / 1024; }
    static unsigned long long LastReads, LastBytes;
    Log("[hang] dump %d: no Present for %lu ms (the last was call %ld); the process has read %llu time(s), %llu KB so far (+%llu, +%llu KB since the last dump); taking the thread list now",
        DumpNumber, (unsigned long)StuckMs, (long)PresentCount, Reads, Bytes, Reads - LastReads, Bytes - LastBytes);
    LastReads = Reads; LastBytes = Bytes;
    LookAtLoader();
    if (DumpNumber <= 3 || DumpNumber % 10 == 0) LookAtScreen();   /* 0.6.74h */

    DWORD Threads[MostThreads]; int Count = 0;
    const DWORD Self = GetCurrentThreadId(), Process = GetCurrentProcessId();
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (Snapshot == INVALID_HANDLE_VALUE) { Log("[hang]   the thread list could not be made (error %lu)", (unsigned long)GetLastError()); return; }
    THREADENTRY32 Entry; Entry.dwSize = sizeof Entry;
    for (BOOL More = Thread32First(Snapshot, &Entry); More; More = Thread32Next(Snapshot, &Entry))
        if (Entry.th32OwnerProcessID == Process && Entry.th32ThreadID != Self && Count < MostThreads) Threads[Count++] = Entry.th32ThreadID;
    CloseHandle(Snapshot);
    Log("[hang]   %d thread(s) besides the watchdog", Count);
    for (int Index = 0; Index < Count; Index++) DumpOneThread(Threads[Index], DumpNumber);
    LastDumpTick = GetTickCount();
}

static DWORD LimitMs;

/* 0.6.77e (second game): FUN_00469BC0 asks the loader for a resource and, for a request that must be done at once, sleeps 200 ms at a time until the resource's state
 * leaves 2. Its two callers' call instructions are redirected here to write down which resource it is, so a stall is named in the log (here at the end of a wait of
 * half a second or more, and by the dump while it lasts). Nothing is changed. */
typedef void *(ThisCall *LoaderWaitType)(void *This, DWORD *Request);
static LoaderWaitType OriginalLoaderWait;
static const DWORD LoaderWaitFunction = 0x469BC0, LoaderWaitCalls[2] = { 0x469FCC, 0x469EE4 };

static void *ThisCall WatchedLoaderWait(void *This, DWORD *Request) {
    DWORD Words[4] = { 0, 0, 0, 0 };
    if (Request && !IsBadReadPtr(Request, sizeof Words)) memcpy(Words, Request, sizeof Words);
    const DWORD Thread = GetCurrentThreadId(), Start = GetTickCount();
    WaitStartTick = 0; WaitThreadId = Thread; WaitRequestId = Words[0]; memcpy(WaitRequestWords, Words, sizeof Words); WaitStartTick = Start ? Start : 1;
    void *Result = OriginalLoaderWait(This, Request);
    WaitStartTick = 0;
    const DWORD Took = GetTickCount() - Start;
    if (Took >= 500) Log("[loader] thread %lu waited %lu ms for resource %lu_%04lX (request words %08lX %08lX %08lX %08lX), the answer was %08lX", (unsigned long)Thread, (unsigned long)Took,
        (unsigned long)(Words[0] >> 16), (unsigned long)(Words[0] & 0xFFFF), (unsigned long)Words[0], (unsigned long)Words[1], (unsigned long)Words[2], (unsigned long)Words[3],
        (unsigned long)(size_t)Result);
    return Result;
}

static void WatchLoaderWaits(void) {
    if (CurrentGame != GameTTB) return;
    OriginalLoaderWait = (LoaderWaitType)(size_t)LoaderWaitFunction;
    int Done = 0;
    for (int Index = 0; Index < 2; Index++) Done += RedirectCall(LoaderWaitCalls[Index], LoaderWaitFunction, (DWORD)(size_t)WatchedLoaderWait);
    Log("Loader wait watch: %d/2 calls of FUN_00469BC0 redirected; a wait of 500 ms or more is written as [loader] with the resource's id", Done);
}

static DWORD WINAPI Watch(LPVOID Unused) {
    (void)Unused;
    LONG Seen = 0; DWORD Changed = GetTickCount(), NextDump = 0; int InStall = 0, Dumps = 0;
    for (;;) {
        Sleep(200);
        const DWORD Now = GetTickCount();
        const LONG Count = PresentCount;
        if (Count != Seen) {
            if (InStall) Log("[hang] frames are back after %lu ms (Present call %ld)", (unsigned long)(Now - Changed), (long)Count);
            InStall = 0; Dumps = 0; Seen = Count; Changed = Now;
            continue;
        }
        const DWORD Stuck = Now - Changed, Limit = Count == 0 ? (LimitMs > StartLimit ? LimitMs : StartLimit) : LimitMs;
        if (Stuck < Limit) continue;
        if (!InStall) { InStall = 1; NextDump = Stuck; BeforeCount = 0; }   /* the first dump of a stall has no earlier look to compare with */
        if (Stuck >= NextDump) {
            DumpAll(Stuck);
            Dumps++;
            NextDump = Stuck + (Dumps < DumpsFast ? FastGap : SlowGap);
        }
    }
    return 0;
}

void RiotHangApply(void) {
    const int Seconds = IniInt("Debug", "HangSeconds", 3);
    if (Seconds <= 0) return;
    WatchLoaderErrors();
    WatchLoaderWaits();
    LimitMs = (DWORD)Seconds * 1000;
    HMODULE Kernel = GetModuleHandleA("kernel32.dll"), Ntdll = GetModuleHandleA("ntdll.dll");
    if (Kernel) MappedName = (MappedNameFunction)(void *)GetProcAddress(Kernel, "K32GetMappedFileNameA");
    if (Ntdll) QueryThread = (QueryThreadFunction)(void *)GetProcAddress(Ntdll, "NtQueryInformationThread");
    static const RiotDeviceHooks Hooks = { .BeforePresent = BeforePresent };
    if (!RiotDeviceWatch(&Hooks)) return;
    HANDLE Thread = CreateThread(NULL, 0, Watch, NULL, 0, NULL);
    if (Thread) CloseHandle(Thread);
    Log("Hang watch ([Debug] iHangSeconds %d): when no frame is presented for that long, every thread's position and stack are written as [hang]%s", Seconds, Thread ? "" : " (the thread could not be made)");
}
