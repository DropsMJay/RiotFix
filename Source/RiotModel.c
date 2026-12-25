/*
 * RiotModel - the game's model loading
 *
 * [Modding] LogLoadedFiles writes down every model chunk the game reads, [Debug] DumpChunks writes the bytes each reader is given (0.6.47a), and
 * [Modding] ModLoader gives a reader the bytes of a file from the mods folder instead of the game's own chunk (0.6.47b).
 *
 * Measured in the first game's log (0.6.47a): the stream a model reader gets is the texture reader's class (vtable 0x590FC0), it runs from position
 * 0 to the limit and holds exactly the chunk's payload (no chunk header): the sizes and first bytes of 3_00FB and 3_00FC, written by the editor's
 * "export bin", are the same as the stream's. The chunks 0x214 and 0x208 are also called, on another thread, with an empty window; those calls
 * are left alone. A chunk 0x216 in an exported model is never asked for by the game.
 *
 * Loose files: mods\<any folders>\<package>_<resource in hexadecimal>\<chunk in hexadecimal>.bin (the editor's layout: mods\FX\3_00fb\0203.bin),
 * or <package>_<resource>.<chunk>.bin in any folder (the names the dumps have). Chunks of one model need not all be given, but the ones given must
 * agree with the ones that are not (the game's vertex count against the faces', say): that is the file's maker's to keep.
 *
 * Facts (read in Ghidra and measured in Cheat Engine, The Suffering):
 * - A model is a resource with an id (package << 16) | resource, the same as a texture's; it is at +4 of the model object (measured: 0x000A0009 at
 *   the entry of the vertex reader, the object's vtable 0x591C38).
 * - A model is made of chunks, each with its own reader. mdu_RegisterReaders (slot +0x18 of three model classes' vtables: 0x5917D0, 0x5919D0 and
 *   0x591C38, so the slots at 0x5917E8, 0x5919E8 and 0x591C50) fills a table of descriptors of 0x24 bytes: the chunk type at +8 of the first and the
 *   reader at +0x20, then the same 0x24 further on for each: 0x200 header, 0x203 vertices (0x483100), 0x204 faces and UVs, 0x214, 0x207 static info,
 *   0x208 skinned, 0x211 batches. Each is "mov dword ptr [eax+offset], immediate".
 * - A reader is thiscall (Model, Stream), returns 1, and takes every byte from the stream through the stream's vtable (+0x1C a u16, +8 N bytes,
 *   +0x18 a float, +0x24 a u32). The vertex reader (0x483100) asks FUN_004645F0 first and leaves at once when it answers 0.
 * Not facts yet: that the stream every model reader gets is the texture reader's (a window on memory: base +0x10, position +0x14, limit +0x1C; the
 *   vtable 0x590FC0); this module reads those fields only when the stream's vtable is that one, and says which vtable it saw. That the stream from
 *   position to limit is exactly the chunk as the .mdu holds it is what DumpChunks is for.
 *
 * What it does: reads the registration function's address from the three vtable slots (all three must hold the same one), reads its instructions
 * (mov eax,[esp+4] and the movs above, every one checked), and writes the address of its own wrapper over the immediate of each reader's mov. Where
 * anything is not as expected nothing is written.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotModel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ChunkCount = 7, DescriptorBytes = 0x24, FirstType = 8, FirstReader = 0x20,
       StreamVtable = 0, StreamBase = 0x10, StreamPosition = 0x14, StreamLimit = 0x1C, ModelId = 0x04,
       LargestChunk = 32 * 1024 * 1024, MostLogged = 6000, MostDumped = 4000, MostSeen = 8192 };

/* First game: the three model classes' slot +0x18 (read in Ghidra), all holding one registration function, and the class of the stream the texture
 * reader gets (measured). Second game: the slots are not known, so the registration function is found by its first instructions (0.6.77c: found at
 * 0x489700, 7 chunk types checked and hooked) and the stream class is 0x5EBF38 (0.6.77c log: the texture reader's stream and the model readers' are the
 * same class, and 372 of 372 vertex chunks are 2 + 16 bytes per vertex, as in the first game). */
static const DWORD VtableSlots[3] = { 0x5917E8, 0x5919E8, 0x591C50 };
static DWORD StreamClass;   /* the class of the stream the texture reader gets; 0 = not verified for this game */
static const unsigned short ChunkTypes[ChunkCount] = { 0x200, 0x203, 0x204, 0x214, 0x207, 0x208, 0x211 };

typedef int (ThisCall *ReaderType)(void *Model, void *Stream);
static ReaderType OriginalReaders[ChunkCount];

static int LogLoads, DumpChunks, LooseFiles;
static volatile LONG LoadCount, DumpCount;
static CRITICAL_SECTION Lock;
static struct { DWORD Id; unsigned short Type; } Seen[MostSeen];
static int SeenCount;

static void FolderFile(char *Out, size_t Room, const char *Name) {   /* a path next to the log */
    snprintf(Out, Room, "%s", LogPath);
    char *Slash = strrchr(Out, '\\'), *Other = strrchr(Out, '/');
    if (Other > Slash) Slash = Other;
    if (Slash) Slash[1] = 0; else Out[0] = 0;
    const size_t Used = strlen(Out);
    snprintf(Out + Used, Room - Used, "%s", Name);
}

/* 1 the first time an id and chunk type are asked about. */
static int FirstTime(DWORD Id, unsigned short Type) {
    int Result = 1;
    EnterCriticalSection(&Lock);
    for (int I = 0; I < SeenCount; I++) if (Seen[I].Id == Id && Seen[I].Type == Type) { Result = 0; break; }
    if (Result && SeenCount < MostSeen) { Seen[SeenCount].Id = Id; Seen[SeenCount].Type = Type; SeenCount++; }
    LeaveCriticalSection(&Lock);
    return Result;
}

static void Dump(DWORD Id, unsigned short Type, const unsigned char *Bytes, DWORD Length) {
    if (DumpCount >= MostDumped || !FirstTime(Id, Type)) return;
    InterlockedIncrement(&DumpCount);
    char Folder[MAX_PATH], Path[MAX_PATH], Name[48];
    FolderFile(Folder, sizeof Folder, "RiotFix.Models");
    CreateDirectoryA(Folder, NULL);
    snprintf(Name, sizeof Name, "RiotFix.Models\\%lu_%04lX.%04X.bin", (unsigned long)(Id >> 16), (unsigned long)(Id & 0xFFFF), (unsigned)Type);
    FolderFile(Path, sizeof Path, Name);
    FILE *File = fopen(Path, "wb");
    if (!File) { Log("Models: could not write %s", Path); return; }
    fwrite(Bytes, 1, Length, File);
    fclose(File);
}

/* ================================================================ Loose files */
typedef struct {
    DWORD Id; unsigned short Type;
    char Path[MAX_PATH], FullPath[MAX_PATH];
    unsigned char *Data; DWORD Bytes;
    int State;   /* 0 not tried, 1 ready, 2 refused (the game's own chunk is used) */
} LooseChunk;
static LooseChunk *Loose;
static int LooseCount;

static int HexValue(const char *Text, int Digits, unsigned long *Value) {
    unsigned long V = 0;
    for (int I = 0; I < Digits; I++) {
        const char C = Text[I];
        if (C >= '0' && C <= '9') V = V * 16 + (unsigned long)(C - '0');
        else if (C >= 'a' && C <= 'f') V = V * 16 + (unsigned long)(C - 'a' + 10);
        else if (C >= 'A' && C <= 'F') V = V * 16 + (unsigned long)(C - 'A' + 10);
        else return 0;
    }
    *Value = V;
    return 1;
}

/* "3_00fb" (and nothing more) -> the resource's id; or, with Rest, what follows the id. */
static int ParseResource(const char *Name, DWORD *Id, const char **Rest) {
    char *End;
    const unsigned long Package = strtoul(Name, &End, 10);
    if (End == Name || *End != '_' || Package == 0 || Package > 0xFFFF) return 0;
    const char *Digits = End + 1; unsigned long Index = 0; int Count = 0;
    while (Count < 4 && ((Digits[Count] >= '0' && Digits[Count] <= '9') || (Digits[Count] >= 'a' && Digits[Count] <= 'f') || (Digits[Count] >= 'A' && Digits[Count] <= 'F'))) Count++;
    if (!Count || !HexValue(Digits, Count, &Index)) return 0;
    *Id = (DWORD)((Package << 16) | Index);
    *Rest = Digits + Count;
    return 1;
}

static int KnownChunk(unsigned long Type) {
    for (int I = 0; I < ChunkCount; I++) if (ChunkTypes[I] == Type) return 1;
    return 0;
}

static void AddLoose(DWORD Id, unsigned long Type, const char *Relative, const char *Full) {
    if (!KnownChunk(Type)) {
        Log("Models: %s is chunk 0x%04lX, which the game does not read; ignored", Relative, Type);
        return;
    }
    for (int I = 0; I < LooseCount; I++) if (Loose[I].Id == Id && Loose[I].Type == Type) {
        Log("Models: %s is a second file for %lu_%04lX chunk 0x%04lX, which %s already gives; it is ignored", Relative, (unsigned long)(Id >> 16), (unsigned long)(Id & 0xFFFF), Type, Loose[I].Path);
        return;
    }
    LooseChunk *Grown = realloc(Loose, (size_t)(LooseCount + 1) * sizeof *Loose);
    if (!Grown) return;
    Loose = Grown;
    LooseChunk *Entry = &Loose[LooseCount++];
    memset(Entry, 0, sizeof *Entry);
    Entry->Id = Id; Entry->Type = (unsigned short)Type;
    snprintf(Entry->Path, MAX_PATH, "%s", Relative);
    snprintf(Entry->FullPath, MAX_PATH, "%s", Full);
}

/* Folder ends in a backslash and is relative to Root; Resource is the id of the folder named like a resource that holds it, or 0. */
static void ScanFolder(const char *Root, const char *Folder, DWORD Resource, int Depth) {
    char Pattern[MAX_PATH];
    snprintf(Pattern, MAX_PATH, "%s%s*", Root, Folder);
    WIN32_FIND_DATAA Item; const HANDLE Handle = FindFirstFileA(Pattern, &Item);
    if (Handle == INVALID_HANDLE_VALUE) return;
    do {
        if (Item.cFileName[0] == '.') continue;
        char Relative[MAX_PATH], Full[MAX_PATH];
        if (Item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (Depth >= 8) continue;
            DWORD Id; const char *Rest;
            const DWORD Inner = (ParseResource(Item.cFileName, &Id, &Rest) && !*Rest) ? Id : 0;
            snprintf(Relative, MAX_PATH, "%s%s\\", Folder, Item.cFileName);
            ScanFolder(Root, Relative, Inner, Depth + 1);
            continue;
        }
        const char *Dot = strrchr(Item.cFileName, '.');
        if (!Dot || _stricmp(Dot, ".bin") != 0) continue;
        snprintf(Relative, MAX_PATH, "%s%s", Folder, Item.cFileName);
        snprintf(Full, MAX_PATH, "%s%s", Root, Relative);
        DWORD Id; const char *Rest; unsigned long Type;
        if (Resource && strlen(Item.cFileName) == 8 && HexValue(Item.cFileName, 4, &Type)) AddLoose(Resource, Type, Relative, Full);
        else if (ParseResource(Item.cFileName, &Id, &Rest) && Rest[0] == '.' && HexValue(Rest + 1, 4, &Type) && _stricmp(Rest + 5, ".bin") == 0) AddLoose(Id, Type, Relative, Full);
    } while (FindNextFileA(Handle, &Item));
    FindClose(Handle);
}

static unsigned char *ReadWholeFile(const char *Path, DWORD *Size) {
    const HANDLE File = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE) return NULL;
    const DWORD Length = GetFileSize(File, NULL);
    unsigned char *Data = NULL;
    if (Length != INVALID_FILE_SIZE && Length <= LargestChunk && (Data = malloc(Length ? Length : 1)) != NULL) {
        DWORD Done = 0;
        if (!ReadFile(File, Data, Length, &Done, NULL) || Done != Length) { free(Data); Data = NULL; }
        else *Size = Length;
    }
    CloseHandle(File);
    return Data;
}

/* The file for a chunk, read on its first use and kept (a reader may keep pointers into the window), or NULL to leave the game's own. */
static const LooseChunk *Replacement(DWORD Id, unsigned short Type, DWORD GameBytes) {
    LooseChunk *Entry = NULL;
    for (int I = 0; I < LooseCount; I++) if (Loose[I].Id == Id && Loose[I].Type == Type) { Entry = &Loose[I]; break; }
    if (!Entry) return NULL;
    EnterCriticalSection(&Lock);
    if (Entry->State == 0) {
        DWORD Size = 0;
        Entry->Data = ReadWholeFile(Entry->FullPath, &Size);
        Entry->State = 2;
        if (!Entry->Data) Log("Models: %s could not be read; the game's own chunk stays", Entry->Path);
        else if (!Size) { Log("Models: %s is empty; the game's own chunk stays", Entry->Path); free(Entry->Data); Entry->Data = NULL; }
        else if (Type == 0x203 && (Size < 2 || Size != 2 + 16 * (DWORD)(Entry->Data[0] | (Entry->Data[1] << 8)))) {
            Log("Models: %s holds %lu bytes, which is not 2 + 16 per vertex of its %u; the game's own chunk stays", Entry->Path, (unsigned long)Size,
                (unsigned)(Entry->Data[0] | (Entry->Data[1] << 8)));
            free(Entry->Data); Entry->Data = NULL;
        } else {
            Entry->Bytes = Size; Entry->State = 1;
            Log("Models: %lu_%04lX chunk 0x%03X is %s (%lu bytes; the game's own: %lu)", (unsigned long)(Id >> 16), (unsigned long)(Id & 0xFFFF),
                (unsigned)Type, Entry->Path, (unsigned long)Size, (unsigned long)GameBytes);
        }
    }
    const int Ready = Entry->State == 1;
    LeaveCriticalSection(&Lock);
    return Ready ? Entry : NULL;
}

static int Read(int Index, void *Model, void *Stream) {
    if (!LogLoads && !DumpChunks && !LooseCount) return OriginalReaders[Index](Model, Stream);
    unsigned char *M = (unsigned char *)Model, *S = (unsigned char *)Stream;
    const LONG Number = InterlockedIncrement(&LoadCount);
    DWORD Id = 0, Vtable = 0, Position = 0, Limit = 0; const unsigned char *Base = NULL;
    if (!IsBadReadPtr(M, 8)) memcpy(&Id, M + ModelId, 4);
    if (!IsBadReadPtr(S, StreamLimit + 4)) {
        memcpy(&Vtable, S + StreamVtable, 4);
        if (!StreamClass || Vtable == StreamClass) {
            memcpy(&Base, S + StreamBase, 4); memcpy(&Position, S + StreamPosition, 4); memcpy(&Limit, S + StreamLimit, 4);
        }
    }
    static int VtableLogged;
    if (!VtableLogged) { VtableLogged = 1; Log("Models: the first stream a model reader gets has the vtable 0x%08lX (%s)", (unsigned long)Vtable,
                                               !StreamClass ? "not verified for this game: its fields are read for the log only, no file is given" :
                                               Vtable == StreamClass ? "the texture reader's stream class" : "NOT the texture reader's stream class, so its fields are not read"); }
    const int Readable = Base && Position <= Limit && Limit - Position <= LargestChunk && Limit > Position && !IsBadReadPtr(Base + Position, Limit - Position);
    if (LogLoads && Number <= MostLogged) {
        char Head[3 * 16 + 1] = "";
        if (Readable) for (DWORD I = 0; I < 16 && I < Limit - Position; I++) snprintf(Head + I * 3, 4, "%02X ", Base[Position + I]);
        Log("Model chunk %ld: id 0x%08lX (package %lu, resource %04lX), chunk 0x%03X, thread %lu, %s %lu bytes (%lu..%lu): %s", Number, (unsigned long)Id,
            (unsigned long)(Id >> 16), (unsigned long)(Id & 0xFFFF), (unsigned)ChunkTypes[Index], GetCurrentThreadId(),
            Readable ? "stream of" : "stream not read,", Readable ? (unsigned long)(Limit - Position) : 0UL, (unsigned long)Position, (unsigned long)Limit, Head);
    } else if (LogLoads && Number == MostLogged + 1) Log("Models: log limit of %d chunks reached, the rest are not written", MostLogged);
    if (DumpChunks && Readable) Dump(Id, ChunkTypes[Index], Base + Position, Limit - Position);
    /* Only a window that holds something is given a file: the empty calls are not the chunk's real read. */
    const LooseChunk *Entry = (LooseCount && Readable && StreamClass) ? Replacement(Id, ChunkTypes[Index], Limit - Position) : NULL;
    if (!Entry) return OriginalReaders[Index](Model, Stream);
    /* The stream is the loader's own again once the reader returns, so its window is put back as it was. */
    unsigned char Saved[12];
    memcpy(Saved, S + StreamBase, 4); memcpy(Saved + 4, S + StreamPosition, 4); memcpy(Saved + 8, S + StreamLimit, 4);
    const DWORD NewPosition = 0, NewLimit = Entry->Bytes; const unsigned char *Data = Entry->Data;
    memcpy(S + StreamBase, &Data, 4); memcpy(S + StreamPosition, &NewPosition, 4); memcpy(S + StreamLimit, &NewLimit, 4);
    const int Result = OriginalReaders[Index](Model, Stream);
    memcpy(S + StreamBase, Saved, 4); memcpy(S + StreamPosition, Saved + 4, 4); memcpy(S + StreamLimit, Saved + 8, 4);
    if (!Result) Log("Models: the game's reader refused %s (%lu bytes)", Entry->Path, (unsigned long)Entry->Bytes);
    return Result;
}

#define ReaderHook(N) static int ThisCall ReaderHook##N(void *Model, void *Stream) { return Read(N, Model, Stream); }
ReaderHook(0) ReaderHook(1) ReaderHook(2) ReaderHook(3) ReaderHook(4) ReaderHook(5) ReaderHook(6)
static const void *const Hooks[ChunkCount] = { (void *)ReaderHook0, (void *)ReaderHook1, (void *)ReaderHook2, (void *)ReaderHook3, (void *)ReaderHook4,
                                               (void *)ReaderHook5, (void *)ReaderHook6 };

/* The registration function of a game whose vtable slots are not known: the one place in the code that starts with
 * mov eax,[esp+4]; mov [eax+8],0x200. 0 when there is not exactly one. The caller then checks every instruction after it. */
static DWORD FindRegistration(void) {
    const unsigned char Signature[] = { 0x8B, 0x44, 0x24, 0x04, 0xC7, 0x40, FirstType, 0x00, 0x02, 0x00, 0x00 };
    const unsigned char *Image = (const unsigned char *)GetModuleHandleA(NULL);
    const IMAGE_DOS_HEADER *Dos = (const IMAGE_DOS_HEADER *)Image;
    if (!Image || Dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const IMAGE_NT_HEADERS *Nt = (const IMAGE_NT_HEADERS *)(Image + Dos->e_lfanew);
    if (Nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    const IMAGE_SECTION_HEADER *Section = IMAGE_FIRST_SECTION(Nt);
    DWORD Found = 0; int Hits = 0;
    for (WORD S = 0; S < Nt->FileHeader.NumberOfSections; S++) {
        if (!(Section[S].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        const unsigned char *Start = Image + Section[S].VirtualAddress;
        const DWORD Size = Section[S].Misc.VirtualSize;
        if (Size < sizeof Signature || IsBadReadPtr(Start, Size)) continue;
        for (DWORD At = 0; At + sizeof Signature <= Size; At++)
            if (Start[At] == Signature[0] && memcmp(Start + At, Signature, sizeof Signature) == 0) { Found = (DWORD)(size_t)(Start + At); Hits++; }
    }
    if (Hits != 1) { Log("Models: FAILED (%d place(s) start like the registration function, one was expected)", Hits); return 0; }
    return Found;
}

static int InstallHooks(void) {
    DWORD Function = 0;
    if (CurrentGame == GameTTB) {
        Function = FindRegistration();
        if (!Function) return 0;
        Log("Models: the registration function found by its first instructions: 0x%lX", (unsigned long)Function);
    }
    else for (int I = 0; I < 3; I++) {
        DWORD Slot;
        if (IsBadReadPtr((const void *)(size_t)VtableSlots[I], 4)) { Log("Models: FAILED (the vtable slot at 0x%lX cannot be read)", (unsigned long)VtableSlots[I]); return 0; }
        memcpy(&Slot, (const void *)(size_t)VtableSlots[I], 4);
        if (I && Slot != Function) { Log("Models: FAILED (the three model classes do not share one registration function: 0x%lX and 0x%lX)", (unsigned long)Function, (unsigned long)Slot); return 0; }
        Function = Slot;
    }
    /* mov eax,[esp+4], then for each chunk: mov [eax+type offset],type and mov [eax+reader offset],reader, each with a one-byte offset (C7 40 d imm32)
       or a four-byte one (C7 80 d32 imm32). */
    const unsigned char Start[] = { 0x8B, 0x44, 0x24, 0x04 };
    if (!BytesAre(Function, Start, sizeof Start)) { Log("Models: FAILED (the registration function at 0x%lX does not start as expected)", (unsigned long)Function); return 0; }
    DWORD At = Function + sizeof Start, ReaderAt[ChunkCount], Readers[ChunkCount];
    for (int Index = 0; Index < ChunkCount; Index++) {
        for (int Part = 0; Part < 2; Part++) {
            const unsigned char *Code = (const unsigned char *)(size_t)At;
            const DWORD Wanted = Part ? FirstReader + DescriptorBytes * Index : FirstType + DescriptorBytes * Index;
            DWORD Offset, Length, Immediate;
            if (Code[0] != 0xC7) { Log("Models: FAILED (instruction %d at 0x%lX is not a mov of an immediate)", Index * 2 + Part, (unsigned long)At); return 0; }
            if (Code[1] == 0x40) { Offset = Code[2]; Length = 7; }
            else if (Code[1] == 0x80) { memcpy(&Offset, Code + 2, 4); Length = 10; }
            else { Log("Models: FAILED (instruction %d at 0x%lX is not a mov to [eax+offset])", Index * 2 + Part, (unsigned long)At); return 0; }
            memcpy(&Immediate, Code + Length - 4, 4);
            if (Offset != Wanted) { Log("Models: FAILED (instruction %d at 0x%lX writes offset 0x%lX, not 0x%lX)", Index * 2 + Part, (unsigned long)At, (unsigned long)Offset, (unsigned long)Wanted); return 0; }
            if (!Part && Immediate != ChunkTypes[Index]) { Log("Models: FAILED (chunk %d is 0x%lX, not 0x%X)", Index, (unsigned long)Immediate, (unsigned)ChunkTypes[Index]); return 0; }
            if (Part) { ReaderAt[Index] = At + Length - 4; Readers[Index] = Immediate; }
            At += Length;
        }
    }
    /* Everything checked: now the writes. */
    for (int Index = 0; Index < ChunkCount; Index++) {
        OriginalReaders[Index] = (ReaderType)(size_t)Readers[Index];
        const DWORD Hook = (DWORD)(size_t)Hooks[Index];
        if (!WriteCode(ReaderAt[Index], &Hook, 4)) { Log("Models: FAILED (could not write the reader of chunk 0x%03X; the ones before it are already hooked)", (unsigned)ChunkTypes[Index]); return 0; }
    }
    Log("Models: the readers of %d chunk types hooked through the registration function at 0x%lX (header 0x%lX, vertices 0x%lX, faces 0x%lX, 0x214 0x%lX, static 0x%lX, skinned 0x%lX, batches 0x%lX)",
        ChunkCount, (unsigned long)Function, (unsigned long)Readers[0], (unsigned long)Readers[1], (unsigned long)Readers[2], (unsigned long)Readers[3],
        (unsigned long)Readers[4], (unsigned long)Readers[5], (unsigned long)Readers[6]);
    return 1;
}

void RiotModelApply(void) {
    LogLoads = IniInt("Modding", "LogLoadedFiles", 0);
    DumpChunks = IniInt("Debug", "DumpChunks", 0);
    LooseFiles = IniInt("Modding", "ModLoader", 1);
    if (CurrentGame != GamePIH && CurrentGame != GameTTB) { if (LogLoads || DumpChunks) Log("Models: not measured for this game yet"); return; }
    StreamClass = CurrentGame == GamePIH ? 0x590FC0 : 0x5EBF38;   /* the second game's: the class of the texture reader's stream, and the one the model readers got in the 0.6.77c log */
    InitializeCriticalSection(&Lock);
    if (LooseFiles) {
        char Root[MAX_PATH]; GetModuleFileNameA(NULL, Root, MAX_PATH);
        char *Slash = strrchr(Root, '\\'); if (Slash) Slash[1] = 0;
        ScanFolder(Root, "mods\\", 0, 0);
        if (LooseCount) Log("Models: %d chunk file(s) in the mods folder replace the game's own", LooseCount);
    }
    if (!LogLoads && !DumpChunks && !LooseCount) { Log("Models: nothing asked for ([Modding] LogLoadedFiles, DumpChunks, or files in mods)"); return; }
    if (!InstallHooks()) { LogLoads = DumpChunks = 0; LooseCount = 0; return; }
    if (LooseCount && !StreamClass) Log("Models: the files in mods are not used yet in this game: the class of the stream its model readers get is not verified (the log line about the first stream a model reader gets says what it is)");
    if (DumpChunks) Log("Models: [Debug] DumpChunks=1: the bytes each model reader is given are written to RiotFix.Models\\<package>_<resource>.<chunk>.bin next to the log (first %d)", MostDumped);
}
