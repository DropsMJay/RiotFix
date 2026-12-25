/*
 * RiotDiagnostics - crash log, minidump and process memory report
 *
 * This file holds three parts, in this order: the crash diagnostics (everything below this comment), after the first
 * banner the log of the files the game opens (it was RiotFiles.c) and after the second the watch on who writes the
 * display size (it was RiotTrap.c).
 *
 * On a serious exception it logs the location, registers, code bytes, process memory and likely return addresses,
 * and on an unhandled one it also writes RiotFix.dmp next to the log.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotDiagnostics.h"
#include "RiotSystem.h"
#include <wchar.h>
#include <stdio.h>
#include <string.h>

static volatile LONG CrashCount, DumpWritten;

static const char *ExceptionName(DWORD Code) {
    switch (Code) {
    case EXCEPTION_ACCESS_VIOLATION: return "ACCESS_VIOLATION";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "ILLEGAL_INSTRUCTION";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "INT_DIVIDE_BY_ZERO";
    case EXCEPTION_STACK_OVERFLOW: return "STACK_OVERFLOW";
    case EXCEPTION_PRIV_INSTRUCTION: return "PRIV_INSTRUCTION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "ARRAY_BOUNDS";
    case 0xC0000409: return "STACK_BUFFER_OVERRUN";
    case 0xC0000374: return "HEAP_CORRUPTION";
    default: return NULL;
    }
}

/* Process memory: address space (2 GB without LAA, 4 GB with LAA on 64-bit Windows), largest free block and
   private bytes. */
typedef struct { DWORD cb, PageFaultCount; SIZE_T PeakWorkingSetSize, WorkingSetSize, QuotaPeakPagedPoolUsage, QuotaPagedPoolUsage,
    QuotaPeakNonPagedPoolUsage, QuotaNonPagedPoolUsage, PagefileUsage, PeakPagefileUsage, PrivateUsage; } ProcessMemoryCountersEx;
typedef BOOL (WINAPI *GetProcessMemoryInfoFunctionType)(HANDLE, void *, DWORD);
void RiotDiagnosticsLogMemory(const char *When) {
    MEMORYSTATUSEX Status = {0}; Status.dwLength = sizeof Status;
    GlobalMemoryStatusEx(&Status);
    SIZE_T Largest = 0; MEMORY_BASIC_INFORMATION Info; BYTE *Cursor = (BYTE *)0x10000;
    while ((ULONG_PTR)Cursor < (ULONG_PTR)Status.ullTotalVirtual && VirtualQuery(Cursor, &Info, sizeof Info)) {
        if (Info.State == MEM_FREE && Info.RegionSize > Largest) Largest = Info.RegionSize;
        Cursor = (BYTE *)Info.BaseAddress + Info.RegionSize;
    }
    ProcessMemoryCountersEx Counters = {0}; Counters.cb = sizeof Counters;
    GetProcessMemoryInfoFunctionType GetInfo = (GetProcessMemoryInfoFunctionType)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
    int HasCounters = GetInfo && GetInfo(GetCurrentProcess(), &Counters, sizeof Counters);
    Log("  memory (%s): free addresses %llu of %llu MB, largest free block %lu MB, private %lu MB (peak %lu MB)",
        When, Status.ullAvailVirtual >> 20, Status.ullTotalVirtual >> 20, (unsigned long)(Largest >> 20),
        HasCounters ? (unsigned long)(Counters.PrivateUsage >> 20) : 0UL, HasCounters ? (unsigned long)(Counters.PeakPagefileUsage >> 20) : 0UL);
}

static int FullCrashDump;
typedef BOOL (WINAPI *MiniDumpWriteDumpFunctionType)(HANDLE, DWORD, HANDLE, int, void *, void *, void *);
typedef struct { DWORD ThreadId; PEXCEPTION_POINTERS ExceptionPointers; BOOL ClientPointers; } DumpExceptionInfo;
static void WriteDump(PEXCEPTION_POINTERS Pointers) {
    if (InterlockedExchange(&DumpWritten, 1)) return;
    /* The Windows dbghelp.dll first: the old copy in the game folder rejects some flags. */
    char SystemDbghelp[MAX_PATH]; GetSystemDirectoryA(SystemDbghelp, MAX_PATH); strcat(SystemDbghelp, "\\dbghelp.dll");
    HMODULE Dbghelp = LoadLibraryA(SystemDbghelp);
    if (!Dbghelp) Dbghelp = LoadLibraryA("dbghelp.dll");
    MiniDumpWriteDumpFunctionType WriteMiniDump = Dbghelp ? (MiniDumpWriteDumpFunctionType)GetProcAddress(Dbghelp, "MiniDumpWriteDump") : NULL;
    if (!WriteMiniDump) { Log("  (dbghelp.dll not available: no .dmp)"); return; }
    char Path[MAX_PATH]; strcpy(Path, LogPath); char *Dot = strrchr(Path, '.'); if (Dot) strcpy(Dot, ".dmp");
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE) return;
    DumpExceptionInfo Info = { GetCurrentThreadId(), Pointers, FALSE };
    /* MiniDumpWithIndirectlyReferencedMemory | WithDataSegs | WithHandleData | WithFullMemoryInfo | WithThreadInfo.
     * [Debug] FullCrashDump adds MiniDumpWithFullMemory, which brings every page the process has, code and
     * read-only data included. The ordinary dump leaves those out, and without them a crash cannot be followed
     * past the first object: its class is a pointer into read-only data that is not in the file. The cost is the
     * size - the whole of the game's memory instead of a few megabytes - so it stays off until a crash needs it. */
    DWORD Flags = 0x41 | 0x4 | 0x800 | 0x1000;
    if (FullCrashDump) Flags |= 0x2;
    BOOL Ok = WriteMiniDump(GetCurrentProcess(), GetCurrentProcessId(), File, Flags, &Info, NULL, NULL);
    DWORD Error = Ok ? 0 : GetLastError();
    if (!Ok) {   /* old dbghelp: version 1.2 flags only */
        SetFilePointer(File, 0, NULL, FILE_BEGIN); SetEndOfFile(File);
        Ok = WriteMiniDump(GetCurrentProcess(), GetCurrentProcessId(), File, 0x41 | 0x4, &Info, NULL, NULL);
    }
    CloseHandle(File);
    Log("  dump: %s (%s%s)", Path, Ok ? "ok" : "failed", Error ? ", without the memory map" : "");
}

const char *volatile RiotCrashStep;

static int ReadableBytes(DWORD Address, DWORD Size) {
    MEMORY_BASIC_INFORMATION Info;
    if (Address < 0x10000 || !VirtualQuery((void *)Address, &Info, sizeof Info) || Info.State != MEM_COMMIT ||
        (Info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return (DWORD)((BYTE *)Info.BaseAddress + Info.RegionSize) >= Address + Size;
}

/* One object: its class (the first dword, a vtable), the function at +100 of that vtable, and Bytes bytes. */
static void LogObject(const char *Label, DWORD Object, DWORD Bytes) {
    DWORD *Words = (DWORD *)Object; char ClassName[MAX_PATH + 32];
    AddressName(Words[0], ClassName, sizeof ClassName);
    Log("  object at %s (%08lx): class (first dword) %08lx  %s", Label, Object, Words[0], ClassName);
    if (ReadableBytes(Words[0], 0x68)) {
        char Slot[MAX_PATH + 32]; AddressName(((DWORD *)Words[0])[0x64 / 4], Slot, sizeof Slot);
        Log("    vtable +100: %08lx  %s", ((DWORD *)Words[0])[0x64 / 4], Slot);
    }
    for (DWORD Row = 0; Row < Bytes / 16; Row++)
        Log("    +%02lx: %08lx %08lx %08lx %08lx", Row * 16, Words[Row * 4], Words[Row * 4 + 1], Words[Row * 4 + 2], Words[Row * 4 + 3]);
}

static void LogException(PEXCEPTION_POINTERS Pointers, const char *Kind) {
    EXCEPTION_RECORD *Record = Pointers->ExceptionRecord; CONTEXT *Context = Pointers->ContextRecord;
    char Where[MAX_PATH + 32]; AddressName((DWORD)Record->ExceptionAddress, Where, sizeof Where);
    const char *Name = ExceptionName(Record->ExceptionCode);
    Log("=== %s: %s (0x%08lx) at 0x%08lx  %s  thread %lu", Kind, Name ? Name : "?", Record->ExceptionCode,
        (DWORD)Record->ExceptionAddress, Where, GetCurrentThreadId());
    if (RiotCrashStep) Log("  RiotFix was in: %s", RiotCrashStep);
    if (Record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && Record->NumberParameters >= 2)
        Log("  %s at address 0x%08lx", Record->ExceptionInformation[0] == 0 ? "read" : Record->ExceptionInformation[0] == 1 ? "write" : "execute",
            (DWORD)Record->ExceptionInformation[1]);
    Log("  EAX=%08lx EBX=%08lx ECX=%08lx EDX=%08lx ESI=%08lx EDI=%08lx", Context->Eax, Context->Ebx, Context->Ecx, Context->Edx, Context->Esi, Context->Edi);
    Log("  EBP=%08lx ESP=%08lx EIP=%08lx", Context->Ebp, Context->Esp, Context->Eip);
    MEMORY_BASIC_INFORMATION Info;
    if (VirtualQuery((void *)Context->Eip, &Info, sizeof Info) && Info.State == MEM_COMMIT && !(Info.Protect & PAGE_NOACCESS)) {
        unsigned char *Code = (unsigned char *)Context->Eip; char Hex[64] = "";
        for (int Index = 0; Index < 16; Index++) sprintf(Hex + 3 * Index, "%02x ", Code[Index]);
        Log("  code: %s", Hex);
    }
    RiotDiagnosticsLogMemory("at the crash");
    /* The objects the registers point to: the class (first dword, a vtable) and the first 0x80 bytes (0x100 for ESI). */
    {
        const char *RegisterNames[2] = { "ESI", "EBX" };
        DWORD RegisterValues[2] = { Context->Esi, Context->Ebx };
        for (int Register = 0; Register < 2; Register++) {
            DWORD Object = RegisterValues[Register];
            DWORD Bytes = Register == 0 ? 0x100 : 0x80;
            if (!ReadableBytes(Object, Bytes)) { if (!ReadableBytes(Object, 0x80)) continue; Bytes = 0x80; }
            LogObject(RegisterNames[Register], Object, Bytes);
            /* Ties That Bind crash at SufferingTTB.exe+0x284A0: the object at ESI keeps its model at +0x68; FUN_0045B990 returns
               [model + 0xD8], which was 0. The model's state (low 2 bits of the byte at +0xE: 3 = loaded), +0xBC, +0xD4 and +0xD8
               and the function at +100 of its vtable are logged to tell an unloaded model from a model without that data. */
            if (Register == 0) {
                DWORD Model = ((DWORD *)Object)[0x68 / 4];
                if (ReadableBytes(Model, 0x100)) LogObject("the model at ESI+0x68", Model, 0x100);
                else Log("  the model at ESI+0x68 (%08lx): not readable", Model);
            }
        }
    }
    /* 0.6.70ab: Ties That Bind crash at SufferingTTB.exe+0x95175 (FUN_00494fa0, the loop over a model's batches): mov eax,[ebx+0xC] with EBX = the pointer at +8 of
       record [batch+4] of a table of 12-byte records. The table object is at [esp+0x10] (its array at +4), the batch is the one ESI points to, and the instance pool
       FUN_004cf800 takes from is DAT_0074facc (the array) and DAT_0074fad4 (its count). All of it is logged so the next crash shows whether one record or all are empty. */
    {
        BYTE *Base = (BYTE *)GetModuleHandleA(NULL);
        if ((DWORD)Context->Eip == (DWORD)(Base + 0x95175) && ReadableBytes(Context->Esp + 0x10, 4)) {
            DWORD Table = *(DWORD *)(Context->Esp + 0x10);
            Log("  batch loop: table [esp+0x10] = %08lx, the batch ESI = %08lx (its +4, the record index, is %08lx)", Table, Context->Esi,
                ReadableBytes(Context->Esi, 8) ? ((DWORD *)Context->Esi)[1] : 0xFFFFFFFFul);
            if (ReadableBytes(Table, 0x40)) {
                LogObject("the table at [esp+0x10]", Table, 0x40);
                DWORD Array = ((DWORD *)Table)[1];
                if (ReadableBytes(Array, 12 * 8)) {
                    for (DWORD Record = 0; Record < 8; Record++)
                        Log("    record %lu: %08lx %08lx %08lx (+8 is the pointer read)", Record, ((DWORD *)Array)[Record * 3], ((DWORD *)Array)[Record * 3 + 1], ((DWORD *)Array)[Record * 3 + 2]);
                } else Log("    the table's array (%08lx) is not readable", Array);
            }
            if (ReadableBytes(0x74fad4, 4) && ReadableBytes(0x74facc, 4)) Log("  instance pool: DAT_0074fad4 (free count) = %ld, DAT_0074facc (array) = %08lx", *(long *)0x74fad4, *(DWORD *)0x74facc);
            /* 0.6.70ac: FUN_00494fa0 takes the table from [model + 0xC4]. A stack word whose +0xC4 holds that table is (very likely) the model itself: its class and first
               0x100 bytes are logged (up to 3 of them) so the model can be told apart (its state is the byte at +0xE, the flags at +0xC and +0x10). */
            {
                DWORD Seen[3]; int Found = 0;
                for (int Index = 0; Index < 512 && Found < 3; Index++) {
                    if (!ReadableBytes(Context->Esp + (DWORD)Index * 4, 4)) break;
                    DWORD Candidate = *(DWORD *)(Context->Esp + (DWORD)Index * 4);
                    if (Candidate < 0x10000 || !Table || !ReadableBytes(Candidate, 0x100) || ((DWORD *)Candidate)[0xC4 / 4] != Table) continue;
                    int Repeat = 0; for (int Earlier = 0; Earlier < Found; Earlier++) if (Seen[Earlier] == Candidate) Repeat = 1;
                    if (Repeat) continue;
                    Seen[Found++] = Candidate;
                    Log("  the model (a stack word at [esp+%03x] whose +0xC4 is the table): %08lx", (unsigned)Index * 4, Candidate);
                    LogObject("the model", Candidate, 0x100);
                }
                if (!Found) Log("  no stack word within 2 KB points to a model whose +0xC4 is the table");
            }
        }
    }
    Log("  stack (likely return addresses):");
    DWORD *Stack = (DWORD *)Context->Esp; int Shown = 0;
    for (int Index = 0; Index < 256 && Shown < 16; Index++) {
        if (!VirtualQuery(Stack + Index, &Info, sizeof Info) || Info.State != MEM_COMMIT || (Info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) break;
        DWORD Value = Stack[Index];
        MEMORY_BASIC_INFORMATION ValueInfo;
        if (Value > 0x10000 && VirtualQuery((void *)Value, &ValueInfo, sizeof ValueInfo) && ValueInfo.State == MEM_COMMIT &&
            (ValueInfo.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
            char ValueName[MAX_PATH + 32]; AddressName(Value, ValueName, sizeof ValueName);
            Log("    [esp+%03x] %08lx  %s", Index * 4, Value, ValueName); Shown++;
        }
    }
}

static LONG WINAPI VectoredHandler(PEXCEPTION_POINTERS Pointers) {
    if (!ExceptionName(Pointers->ExceptionRecord->ExceptionCode)) return EXCEPTION_CONTINUE_SEARCH;
    /* The first 5 serious exceptions (the game may handle some of them). */
    if (InterlockedIncrement(&CrashCount) <= 5) LogException(Pointers, "exception");
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI UnhandledFilter(PEXCEPTION_POINTERS Pointers) {
    LogException(Pointers, "CRASH (unhandled)");
    WriteDump(Pointers);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* The game or its runtime may replace the filter; ours is put back every 0.5 s for 60 s. */
static DWORD WINAPI KeepFilter(LPVOID Unused) {
    (void)Unused;
    for (int Index = 0; Index < 120; Index++) { SetUnhandledExceptionFilter(UnhandledFilter); Sleep(500); }
    return 0;
}

void RiotDiagnosticsLogStartup(void) {
    /* Without LAA the game only gets 2 GB of addresses. */
    BYTE *Base = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *Headers = (IMAGE_NT_HEADERS *)(Base + ((IMAGE_DOS_HEADER *)Base)->e_lfanew);
    Log("Exe %s", (Headers->FileHeader.Characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) ? "is Large Address Aware" : "without LAA: 2 GB limit");
    RiotDiagnosticsLogMemory("at start-up");
}

void RiotDiagnosticsApply(void) {
    if (!IniInt("Debug", "CrashLog", 1)) return;
    FullCrashDump = IniInt("Debug", "FullCrashDump", 0);
    AddVectoredExceptionHandler(1, VectoredHandler);
    SetUnhandledExceptionFilter(UnhandledFilter);
    HANDLE Thread = CreateThread(NULL, 0, KeepFilter, NULL, 0, NULL); if (Thread) CloseHandle(Thread);
    Log("Crash diagnostics on (turn off with [Debug] CrashLog=0)%s",
        FullCrashDump ? ", and the .dmp will hold the whole of the game's memory ([Debug] FullCrashDump)" : "");
    RiotWatchScreenText();
}

/* ================================================================ Watching a screen's text
 * The crash that 0.4.0 to 0.4.5 could not explain lands in the engine's screen walk, in the method at
 * Suffering.rfl+0x6ADF0. That method reserves 0x214 bytes of stack, fills a buffer 0x1C bytes into it from a
 * look-up capped at 0x100, and hands the buffer to rfl+0x6A4F0, which treats it as a **wide** string: it takes
 * its length, allocates twice that, and copies twice that many bytes. The arithmetic is the whole point. The
 * buffer starts 0x200 bytes below the frame's exception record and 0x20C below its return address, so 0x100
 * wide characters fill it exactly to the exception record and anything longer walks into the return address -
 * which is what the dumps show, overwritten with 3.
 *
 * Whether that is what happens cannot be read from a dump after the fact: by the time the handler runs, its own
 * records have been written over the same stack. So the string is measured as it arrives. This redirects the one
 * call site on the crash path and reports any string that comes near the buffer's end, then calls the original. */
/* Catching the write in the act. The dumps show the return address of rfl+0x6ADF0 replaced by 3 by the time that
 * method returns, and three calls inside it could be responsible. Rather than compute where that word lives from
 * the frame's shape - which depends on how the compiler passes arguments and is easy to get wrong - the word is
 * found by looking for it: from inside a hook, the stack is scanned upwards for the first value that is a return
 * address into the method's caller, and that address is then read again after the original call returns. A word
 * that was a code address and is no longer one was written by the call in between. */
static DWORD *FindMethodReturnSlot(void *Near, DWORD Low, DWORD High) {
    DWORD *const Start = (DWORD *)(((size_t)Near) & ~3u);
    for (int Step = 0; Step < 0x100; Step++) {
        DWORD *const At = Start + Step;
        if (IsBadReadPtr(At, 4)) break;
        if (*At >= Low && *At < High) return At;
    }
    return NULL;
}

/* The look-up that fills the buffer: thiscall(key, buffer, 1, 0x100), reached through slot 17 of a singleton
 * whose vtable sits at a fixed address in the exe. */
typedef int (ThisCall *FindTextFunctionType)(void *, void *, wchar_t *, int, int);
static FindTextFunctionType OriginalFindText;
static DWORD CallerLow, CallerHigh;
static int ThisCall WatchedFindText(void *Self, void *Key, wchar_t *Buffer, int One, int Limit) {
    volatile int Here = 0;
    DWORD *const Slot = CallerLow ? FindMethodReturnSlot((void *)&Here, CallerLow, CallerHigh) : NULL;
    const DWORD Before = Slot ? *Slot : 0;
    const int Result = OriginalFindText(Self, Key, Buffer, One, Limit);
    if (Slot && *Slot != Before) {
        static int Said;
        if (Said++ < 8)
            Log("[screen] the text look-up changed the return address above it from %08lx to %08lx "
                "(buffer now %u wide characters)", Before, *Slot, (unsigned)wcslen(Buffer));
    }
    return Result;
}

typedef void (ThisCall *ScreenTextFunctionType)(void *, const wchar_t *);
static ScreenTextFunctionType OriginalScreenText;
static void ThisCall WatchedScreenText(void *Self, const wchar_t *Text) {
    static int Reported;
    if (Text) {
        size_t Length = 0;
        /* Counted by hand and stopped early: a string already past the buffer may have no terminator at all. */
        while (Length < 0x400 && Text[Length]) Length++;
        /* Every one of them, not only the long ones: the crash follows one particular message, so the last line
         * written before the log ends names it. */
        if (Reported++ < 200) Log("[screen] text %u: \"%.100ls\" (%u characters)", Reported, Text,
                                  (unsigned)Length);
    }
    OriginalScreenText(Self, Text);
}

/* Called once a frame until it takes: the .rfl is loaded after RiotFix, so the call site does not exist yet when
 * the options are read. */
static void WatchScreenTextFrame(void) {
    static int Done;
    if (Done) return;
    HMODULE Module = RflModule();
    if (!Module) return;
    Done = 1;
    const DWORD Base = (DWORD)(size_t)Module;
    /* Slot 17 of the look-up singleton's class. The vtable is the exe's, at a fixed address, so the slot is
     * replaced only while it still holds the function it is expected to hold. */
    DWORD *const Slot = (DWORD *)(0x58C358 + 0x44);
    DWORD Old = 0;
    if (!IsBadReadPtr(Slot, 4) && *Slot == 0x484500) {
        OriginalFindText = (FindTextFunctionType)(size_t)*Slot;
        DWORD Protect = 0;
        if (VirtualProtect(Slot, 4, PAGE_EXECUTE_READWRITE, &Protect)) {
            Old = *Slot; *Slot = (DWORD)(size_t)WatchedFindText;
            VirtualProtect(Slot, 4, Protect, &Protect);
        }
    }
    /* The window of code the method's own return address must point into: the caller 0x100508A0 makes the call
     * at its 0x10050A0A, so the word sought is an address a little past that. */
    CallerLow = Base + 0x50A00; CallerHigh = Base + 0x50A50;
    Log("[screen] the text look-up is %s", Old ? "watched" : "not where it was expected, so it is not watched");
    OriginalScreenText = (ScreenTextFunctionType)(size_t)(Base + 0x6A4F0);
    if (RedirectCall(Base + 0x6AE84, Base + 0x6A4F0, (DWORD)(size_t)WatchedScreenText))
        Log("Screen text watched for strings that fill their buffer ([Debug] WatchScreenText): ok");
    else
        Log("[screen] the call at Suffering.rfl+0x6AE84 is not the one expected, so the text is not watched");
}

void RiotWatchScreenText(void) {
    if (!IniInt("Debug", "WatchScreenText", 0)) return;
    RiotTimingOnFrame(WatchScreenTextFrame);
}


/* ====================================================================================================================
 * Which files the game opens (was RiotFiles.c)
 * ==================================================================================================================== */
/*
 * RiotFiles - which files the game opens (diagnostic)
 *
 * Compiled into every build; it does nothing unless [Debug] LogFiles=1.
 *
 * Why: to see how the game reaches its package files (.odu, .fdu, .tdu ...) before a loader that swaps whole files is
 * written. Nothing is known yet about whether they are opened with CreateFile, read in one go or in pieces, or mapped.
 *
 * What it does: with [Debug] LogFiles=1 it replaces, by name, the KERNEL32 imports CreateFileA/W, ReadFile,
 * CloseHandle and CreateFileMappingA/W in the import table of the game's exe and, once it is loaded, of Suffering.rfl
 * (the level library). For each file opened it writes the name, access, disposition, result and size; for the first
 * reads of each file their size and position; and on close how many reads and bytes there were.
 * What it cannot see: calls made by other DLLs (a CRT in a DLL, DirectX) - their import tables are not touched -
 * and files reached by other routes (NtCreateFile, memory already mapped). If the log shows nothing for the package
 * files, that is the first thing to suspect.
 *
 * Licence: MIT
 */

enum { MostTracked = 256, MostOpenLines = 3000, ReadsShown = 4 };

typedef HANDLE (WINAPI *CreateFileAType)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE (WINAPI *CreateFileWType)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI *ReadFileType)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI *CloseHandleType)(HANDLE);
typedef HANDLE (WINAPI *CreateMappingAType)(HANDLE, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCSTR);
typedef HANDLE (WINAPI *CreateMappingWType)(HANDLE, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCWSTR);

static CreateFileAType OriginalCreateFileA;
static CreateFileWType OriginalCreateFileW;
static ReadFileType OriginalReadFile;
static CloseHandleType OriginalCloseHandle;
static CreateMappingAType OriginalCreateMappingA;
static CreateMappingWType OriginalCreateMappingW;

typedef struct { HANDLE Handle; char Name[MAX_PATH]; DWORD Reads; unsigned long long Bytes; } Tracked;
static Tracked Files[MostTracked];
static CRITICAL_SECTION Lock;
static volatile LONG OpenLines;

/* The entry of a handle, or NULL. The lock is held by the caller. */
static Tracked *Find(HANDLE Handle) {
    for (int Index = 0; Index < MostTracked; Index++) if (Files[Index].Handle == Handle) return &Files[Index];
    return NULL;
}

static void Remember(HANDLE Handle, const char *Name) {
    EnterCriticalSection(&Lock);
    Tracked *Entry = Find(Handle);
    if (!Entry) Entry = Find(NULL);
    if (Entry) { Entry->Handle = Handle; Entry->Reads = 0; Entry->Bytes = 0; snprintf(Entry->Name, sizeof Entry->Name, "%s", Name); }
    LeaveCriticalSection(&Lock);
}

static void ReportOpen(const char *Name, DWORD Access, DWORD Share, DWORD Disposition, HANDLE Handle) {
    if (InterlockedIncrement(&OpenLines) > MostOpenLines) return;
    if (Handle == INVALID_HANDLE_VALUE) {
        Log("[files] open \"%s\" access 0x%lX disposition %lu: failed (error %lu)", Name, (unsigned long)Access,
            (unsigned long)Disposition, (unsigned long)GetLastError());
        return;
    }
    LARGE_INTEGER Size; Size.QuadPart = 0;
    GetFileSizeEx(Handle, &Size);
    Log("[files] open \"%s\" access 0x%lX share 0x%lX disposition %lu: handle %p, %lld bytes", Name, (unsigned long)Access,
        (unsigned long)Share, (unsigned long)Disposition, (void *)Handle, (long long)Size.QuadPart);
    Remember(Handle, Name);
}

static HANDLE WINAPI WatchedCreateFileA(LPCSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template) {
    const HANDLE Handle = OriginalCreateFileA(Name, Access, Share, Security, Disposition, Flags, Template);
    const DWORD Error = GetLastError();
    if (Name) ReportOpen(Name, Access, Share, Disposition, Handle);
    SetLastError(Error);
    return Handle;
}

static HANDLE WINAPI WatchedCreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template) {
    const HANDLE Handle = OriginalCreateFileW(Name, Access, Share, Security, Disposition, Flags, Template);
    const DWORD Error = GetLastError();
    if (Name) {
        char Narrow[MAX_PATH];
        if (!WideCharToMultiByte(CP_ACP, 0, Name, -1, Narrow, sizeof Narrow, NULL, NULL)) snprintf(Narrow, sizeof Narrow, "(name not convertible)");
        ReportOpen(Narrow, Access, Share, Disposition, Handle);
    }
    SetLastError(Error);
    return Handle;
}

static BOOL WINAPI WatchedReadFile(HANDLE Handle, LPVOID Buffer, DWORD Count, LPDWORD Done, LPOVERLAPPED Overlapped) {
    LARGE_INTEGER Position, Zero; Position.QuadPart = -1; Zero.QuadPart = 0;
    int Shown = 0;
    char Name[MAX_PATH]; Name[0] = 0;
    EnterCriticalSection(&Lock);
    Tracked *Entry = Find(Handle);
    if (Entry) { Shown = Entry->Reads < ReadsShown; snprintf(Name, sizeof Name, "%s", Entry->Name); }
    LeaveCriticalSection(&Lock);
    if (Shown && !Overlapped && !SetFilePointerEx(Handle, Zero, &Position, FILE_CURRENT)) Position.QuadPart = -1;
    const BOOL Result = OriginalReadFile(Handle, Buffer, Count, Done, Overlapped);
    const DWORD Error = GetLastError();
    if (Entry) {
        EnterCriticalSection(&Lock);
        Entry = Find(Handle);
        if (Entry) {
            Entry->Reads++;
            if (Result && Done) Entry->Bytes += *Done;
        }
        LeaveCriticalSection(&Lock);
        if (Shown) Log("[files] read of \"%s\": %lu bytes asked at position %lld, %s", Name, (unsigned long)Count, (long long)Position.QuadPart,
                       Result ? "ok" : "failed");
    }
    SetLastError(Error);
    return Result;
}

static BOOL WINAPI WatchedCloseHandle(HANDLE Handle) {
    char Name[MAX_PATH]; DWORD Reads = 0; unsigned long long Bytes = 0; int Was = 0;
    EnterCriticalSection(&Lock);
    Tracked *Entry = Find(Handle);
    if (Entry) {
        Was = 1; Reads = Entry->Reads; Bytes = Entry->Bytes; snprintf(Name, sizeof Name, "%s", Entry->Name);
        Entry->Handle = NULL;
    }
    LeaveCriticalSection(&Lock);
    if (Was && InterlockedIncrement(&OpenLines) <= MostOpenLines)
        Log("[files] closed \"%s\": %lu read(s), %llu bytes", Name, (unsigned long)Reads, Bytes);
    return OriginalCloseHandle(Handle);
}

static void ReportMapping(HANDLE File, DWORD Protect, HANDLE Mapping) {
    char Name[MAX_PATH] = "(not one of the watched files)";
    EnterCriticalSection(&Lock);
    const Tracked *Entry = Find(File);
    if (Entry) snprintf(Name, sizeof Name, "%s", Entry->Name);
    LeaveCriticalSection(&Lock);
    if (InterlockedIncrement(&OpenLines) <= MostOpenLines)
        Log("[files] mapping of \"%s\", protection 0x%lX: %p", Name, (unsigned long)Protect, (void *)Mapping);
}

static HANDLE WINAPI WatchedCreateMappingA(HANDLE File, LPSECURITY_ATTRIBUTES Security, DWORD Protect, DWORD High, DWORD Low, LPCSTR Name) {
    const HANDLE Mapping = OriginalCreateMappingA(File, Security, Protect, High, Low, Name);
    const DWORD Error = GetLastError();
    ReportMapping(File, Protect, Mapping);
    SetLastError(Error);
    return Mapping;
}

static HANDLE WINAPI WatchedCreateMappingW(HANDLE File, LPSECURITY_ATTRIBUTES Security, DWORD Protect, DWORD High, DWORD Low, LPCWSTR Name) {
    const HANDLE Mapping = OriginalCreateMappingW(File, Security, Protect, High, Low, Name);
    const DWORD Error = GetLastError();
    ReportMapping(File, Protect, Mapping);
    SetLastError(Error);
    return Mapping;
}

/* ================================================================ Import tables */
typedef struct { const char *Name; void *Ours; void **Original; } ImportHook;
static const ImportHook Hooks[] = {
    { "CreateFileA", (void *)WatchedCreateFileA, (void **)&OriginalCreateFileA },
    { "CreateFileW", (void *)WatchedCreateFileW, (void **)&OriginalCreateFileW },
    { "ReadFile", (void *)WatchedReadFile, (void **)&OriginalReadFile },
    { "CloseHandle", (void *)WatchedCloseHandle, (void **)&OriginalCloseHandle },
    { "CreateFileMappingA", (void *)WatchedCreateMappingA, (void **)&OriginalCreateMappingA },
    { "CreateFileMappingW", (void *)WatchedCreateMappingW, (void **)&OriginalCreateMappingW },
};
enum { HookCount = sizeof Hooks / sizeof Hooks[0] };

static int HookSlot(IMAGE_THUNK_DATA *Slot, int Index) {
    if (!*Hooks[Index].Original) *Hooks[Index].Original = (void *)(size_t)Slot->u1.Function;
    const DWORD Ours = (DWORD)(size_t)Hooks[Index].Ours;
    return WriteCode((DWORD)(size_t)&Slot->u1.Function, &Ours, 4);
}

/* Replaces the KERNEL32 imports of one module. Returns how many slots were changed.
 *
 * A slot is found by the name in the import table when that table is there and inside the image. Some modules have no
 * such table (OriginalFirstThunk is zero): the first version then read the slots themselves as if they were names,
 * and a slot holds, once the loader has run, the address of the function, not an offset in the image. That read lands
 * outside the process and ends the game while RiotFix is still being loaded (Windows reports 0xC0000142). The slot is
 * then recognised by the address it holds instead: the one GetProcAddress gives for the function. Every pointer is
 * checked before it is followed. Each KERNEL32 descriptor is written to the log, so a module that is still not
 * understood shows what it looks like. */
static int PatchImports(HMODULE Module) {
    const unsigned char *const Base = (const unsigned char *)Module;
    if (!Module || IsBadReadPtr(Base, sizeof(IMAGE_DOS_HEADER))) return 0;
    const IMAGE_DOS_HEADER *const Dos = (const IMAGE_DOS_HEADER *)Base;
    if (Dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const IMAGE_NT_HEADERS *const Nt = (const IMAGE_NT_HEADERS *)(Base + Dos->e_lfanew);
    if (IsBadReadPtr(Nt, sizeof *Nt) || Nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    const DWORD ImageSize = Nt->OptionalHeader.SizeOfImage;
    const IMAGE_DATA_DIRECTORY *const Directory = &Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!Directory->VirtualAddress || Directory->VirtualAddress >= ImageSize) {
        Log("Files: the module has no usable import table (directory at 0x%lX, image 0x%lX bytes)",
            (unsigned long)Directory->VirtualAddress, (unsigned long)ImageSize);
        return 0;
    }
    const HMODULE Kernel = GetModuleHandleA("kernel32.dll");
    void *Wanted[HookCount];
    for (int Index = 0; Index < HookCount; Index++)
        Wanted[Index] = Kernel ? (void *)GetProcAddress(Kernel, Hooks[Index].Name) : NULL;
    int Changed = 0;
    for (const IMAGE_IMPORT_DESCRIPTOR *Descriptor = (const IMAGE_IMPORT_DESCRIPTOR *)(Base + Directory->VirtualAddress);
         !IsBadReadPtr(Descriptor, sizeof *Descriptor) && Descriptor->Name; Descriptor++) {
        if (Descriptor->Name >= ImageSize || IsBadReadPtr(Base + Descriptor->Name, 16)) continue;
        if (lstrcmpiA((const char *)(Base + Descriptor->Name), "kernel32.dll") != 0) continue;
        const DWORD NamesRva = Descriptor->OriginalFirstThunk, SlotsRva = Descriptor->FirstThunk;
        Log("Files: KERNEL32 descriptor: names at 0x%lX, slots at 0x%lX", (unsigned long)NamesRva, (unsigned long)SlotsRva);
        if (!SlotsRva || SlotsRva >= ImageSize) continue;
        IMAGE_THUNK_DATA *Slots = (IMAGE_THUNK_DATA *)(Base + SlotsRva);
        if (NamesRva && NamesRva < ImageSize) {
            const IMAGE_THUNK_DATA *Names = (const IMAGE_THUNK_DATA *)(Base + NamesRva);
            for (; !IsBadReadPtr(Names, sizeof *Names) && Names->u1.AddressOfData; Names++, Slots++) {
                if (IMAGE_SNAP_BY_ORDINAL(Names->u1.Ordinal) || Names->u1.AddressOfData >= ImageSize) continue;
                const IMAGE_IMPORT_BY_NAME *const Import = (const IMAGE_IMPORT_BY_NAME *)(Base + Names->u1.AddressOfData);
                if (IsBadReadPtr(Import->Name, 32)) continue;
                for (int Index = 0; Index < HookCount; Index++)
                    if (strcmp((const char *)Import->Name, Hooks[Index].Name) == 0 && HookSlot(Slots, Index)) Changed++;
            }
        } else {
            for (; !IsBadReadPtr(Slots, sizeof *Slots) && Slots->u1.Function; Slots++)
                for (int Index = 0; Index < HookCount; Index++)
                    if (Wanted[Index] && (void *)(size_t)Slots->u1.Function == Wanted[Index] && HookSlot(Slots, Index)) Changed++;
        }
    }
    return Changed;
}

static int RflDone;
static void FilesFrame(void) {
    if (RflDone) return;
    const HMODULE Rfl = RflModule();
    if (!Rfl) return;
    RflDone = 1;
    Log("Files: the level library's imports: %d slot(s) watched", PatchImports(Rfl));
}

void RiotFilesApply(void) {
    if (CurrentGame == GameUnknown || !IniInt("Debug", "LogFiles", 0)) return;
    InitializeCriticalSection(&Lock);
    Log("Files ([Debug] LogFiles): reading the exe's import table");   /* the last line there is if this still fails */
    const int Changed = PatchImports(GetModuleHandleA(NULL));
    Log("Files ([Debug] LogFiles): the exe's imports: %d slot(s) watched (of %d wanted); the level library follows when it is loaded%s",
        Changed, HookCount, Changed ? "" : " - NOTHING WAS WATCHED");
    if (Changed) RiotTimingOnFrame(FilesFrame);
}


/* ====================================================================================================================
 * Who writes the display size and flags (was RiotTrap.c)
 * ==================================================================================================================== */
/*
 * RiotTrap - who writes the game's display size and display flags (diagnostic)
 *
 * Compiled into every build; it does nothing unless [Debug] WatchSize=1.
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
