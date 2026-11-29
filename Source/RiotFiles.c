/*
 * RiotFiles - which files the game opens (diagnostic)
 *
 * DRAFT (not compiled, not tried in play).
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
#include "RiotCore.h"
#include "RiotFiles.h"
#include "RiotTiming.h"
#include <stdio.h>
#include <string.h>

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
