/*
 * RiotTexture - the game's texture loading
 *
 * Two things ride on one hook on the texture reader:
 *  - [Modding] LogLoadedFiles: writes down what the game loads (resource id, size, header). Changes nothing.
 *  - [Modding] ModLoader: a texture the game is about to read is replaced by a .dds from the mods folder, when
 *    there is one for it. No game file is touched.
 *
 * Facts (read from the executable and measured in the running game, first game):
 * - A texture is a resource with an id 0x000G_IIII: G is the package (5 = Interface) and IIII the resource number,
 *   written 5_0457 in the editor. The id is stored in the texture object at +4.
 * - A texture object is filled by its reader, PIH 0x448FC0 (thiscall, one argument, returns 1 on success). The
 *   reader is not called directly: the texture class's slot +0x18 (PIH 0x4493A0) fills a descriptor with the chunk
 *   type 0x40 and the address of the reader (the immediate of "mov [eax+0x20], 0x448FC0" at PIH 0x4493AB), and the
 *   loader calls whatever the descriptor holds, from its own thread (203 loads, one thread, in a menu session).
 * - The reader's argument is a stream object (class vtable PIH 0x590FC0) that is only a window on memory: base
 *   at +0x10, position at +0x14, limit at +0x1C. The stream starts at the chunk's 48-byte header: width, height,
 *   bytes per row, bits per pixel, alpha bits, -1, flags, a float, type, then a list of u32 ending in 0; the pixel
 *   blocks follow at +0x30 and are copied as they are into the texture the reader creates. Measured on 5_0168:
 *   256x256, 128 bytes per row, 4 bits per pixel, flags 0x20A, type 2 (DXT1), limit 0x8030 = 48 + 32768; and on 5_0457:
 *   128x128, 8 bpp, alpha 4, flags 0x500020A, type 3 (DXT5). The size comes from the stream, and every draw divides
 *   by the size the object holds, so a texture of another size than the original works.
 * Hypotheses (not proven): what the alpha bits do inside the engine; whether the rows are stored upside down (the
 *   editor's documentation says so) - [Modding] FlipTextures is that question put to the game.
 *
 * Replacement. The hook looks the id up in the files found in mods\...\<package>_<resource>.dds when the game
 * starts (the folder's name is for people: mods\interface.tdu\5_0457.dds; only the file name counts). For a match it
 * builds the chunk the reader expects - the original's header with only what depends on the image changed, then the
 * blocks of the .dds - and points the stream's base, position and limit at it for the duration of the original
 * reader, then puts them back. The game builds the texture itself, so its cache, counts and sizes see nothing odd.
 * Only BC1 / DXT1 and BC3 / DXT5 files are accepted, first mip level only (the game makes its own mips: the .tdu
 * stores none), sizes that are a multiple of 4; anything else is written to the log and the game's own texture stays.
 * A resource that is not in the package cannot be added this way - the loader opens it first - but one the game
 * never asks for (5_014c, the console's button glyphs) can be filled and used by a font.
 *
 * Hook. The reader's address is patched where the descriptor is filled (4 bytes of an immediate), so every texture
 * goes through TextureReaderHook, which calls the original reader. The bytes around the immediate are checked first.
 * Second game: the same code exists (registration at 0x44F760, reader 0x44F1C0), but the object and stream layouts
 * have not been checked there, so it is left alone for now.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotTexture.h"
#include "RiotTextureFormat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    DWORD Registration;   /* the function that fills the descriptor (checked byte by byte) */
    DWORD Reader;         /* the reader it names */
} TextureAddresses;

static const TextureAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x4493A0, 0x448FC0 },
    /* Ties That Bind: the registration at 0x44F760 holds the same 25 bytes (read in Ghidra) with the reader 0x44F1C0,
       which reads the width and height into +0x20 and +0x24 of the texture. Measured in Cheat Engine at the reader's
       entry: the texture's id is at +0x04 (0x00050492), and the stream has its base pointer at +0x10, its position
       at +0x14 (0) and its limit at +0x1C (0x10030, the 64 KiB of a 256x256 DXT5 and its 0x30 header). */
    [GameTTB] = { 0x44F760, 0x44F1C0 },
};

/* Stream and texture object layout (first game). */
enum { StreamBase = 0x10, StreamPosition = 0x14, StreamLimit = 0x1C, TextureId = 0x04,
       LargestResource = 0x100000 /* the loader refuses a read above this */,
       LargestLooseFile = 64 * 1024 * 1024 };

typedef int (ThisCall *TextureReaderType)(void *Texture, void *Stream);
static TextureReaderType OriginalReader;

/* ================================================================ Log of loads */
static int LogLoads;
static volatile LONG LoadCount;
#define MaximumLoggedLoads 4000

static void LogLoad(const unsigned char *Texture, const unsigned char *Stream) {
    const LONG Number = InterlockedIncrement(&LoadCount);
    static int ClassLogged;   /* 0.6.77c: the stream's class, to compare with the one the model readers get */
    if (!ClassLogged) { ClassLogged = 1; DWORD Class; memcpy(&Class, Stream, 4); Log("Texture reader: the stream's class (vtable) is 0x%08lX", (unsigned long)Class); }
    if (Number > MaximumLoggedLoads) {
        if (Number == MaximumLoggedLoads + 1) Log("Texture loads: log limit of %d reached, the rest are not written", MaximumLoggedLoads);
        return;
    }
    DWORD Id, Position, Limit; const unsigned char *Base;
    memcpy(&Id, Texture + TextureId, 4);
    memcpy(&Base, Stream + StreamBase, 4);
    memcpy(&Position, Stream + StreamPosition, 4);
    memcpy(&Limit, Stream + StreamLimit, 4);
    if (!Base || Position > Limit || Limit > LargestResource || Limit - Position < TextureHeaderBytes) {
        Log("Texture load %ld: id 0x%08lX (package %lu, resource %04lX), thread %lu, stream %lu..%lu is not a texture header",
            Number, Id, Id >> 16, Id & 0xFFFF, GetCurrentThreadId(), Position, Limit);
        return;
    }
    DWORD H[12]; memcpy(H, Base + Position, sizeof H);
    float Bias; memcpy(&Bias, &H[7], 4);
    Log("Texture load %ld: id 0x%08lX (package %lu, resource %04lX), thread %lu, %lu bytes: %lux%lu, %lu per row, %lu bpp, "
        "alpha %lu, flags 0x%lX, float %g, type %lu, list %lu,%lu,%lu",
        Number, Id, Id >> 16, Id & 0xFFFF, GetCurrentThreadId(), Limit - Position, H[0], H[1], H[2], H[3], H[4], H[6],
        (double)Bias, H[8], H[9], H[10], H[11]);
}

/* ================================================================ Loose files */
typedef struct {
    DWORD Id;
    char Path[MAX_PATH];        /* as shown in the log: mods\interface.tdu\5_0457.dds */
    char FullPath[MAX_PATH];
    unsigned char *Chunk;       /* built on the first load, kept for the next ones */
    DWORD ChunkBytes;
    int State;                  /* 0 not tried, 1 ready, 2 refused (the game's own texture is used) */
    const TextureImage *Embedded;   /* a texture RiotFix carries itself: no file is read, the rows are always turned over */
    DWORD Declared;                 /* with Embedded: the size the texture object is made to report afterwards, or 0 */
} LooseTexture;

static int LooseFiles, FlipRows;
static LooseTexture *Loose;
static int LooseCount;
static CRITICAL_SECTION LooseLock;

static void AddLoose(DWORD Id, const char *Relative, const char *Full) {
    for (int Index = 0; Index < LooseCount; Index++) if (Loose[Index].Id == Id) {
        Log("Textures: %s is a second file for resource %lu_%04lX, which %s already replaces; it is ignored", Relative, Id >> 16, Id & 0xFFFF, Loose[Index].Path);
        return;
    }
    LooseTexture *Grown = realloc(Loose, (size_t)(LooseCount + 1) * sizeof *Loose);
    if (!Grown) return;
    Loose = Grown;
    LooseTexture *Entry = &Loose[LooseCount++];
    memset(Entry, 0, sizeof *Entry);
    Entry->Id = Id;
    snprintf(Entry->Path, MAX_PATH, "%s", Relative);
    snprintf(Entry->FullPath, MAX_PATH, "%s", Full);
}

/* Scans Folder (ending in a backslash, relative to Root) for .dds files, then every subfolder, so that the mods tree
 * can mirror the game's own (mods\COMMON\Interface\Interface.tdu\5_0457.dds). Depth is capped. */
static void ScanLooseFolder(const char *Root, const char *Folder, int Depth) {
    char Pattern[MAX_PATH];
    snprintf(Pattern, MAX_PATH, "%s%s*", Root, Folder);
    WIN32_FIND_DATAA Item; const HANDLE Handle = FindFirstFileA(Pattern, &Item);
    if (Handle == INVALID_HANDLE_VALUE) return;
    do {
        if (Item.cFileName[0] == '.') continue;
        char Relative[MAX_PATH];
        if (Item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (Depth >= 8) continue;
            snprintf(Relative, MAX_PATH, "%s%s\\", Folder, Item.cFileName);
            ScanLooseFolder(Root, Relative, Depth + 1);
            continue;
        }
        const char *Dot = strrchr(Item.cFileName, '.');
        if (!Dot || _stricmp(Dot, ".dds") != 0) continue;
        unsigned long Id;
        char Full[MAX_PATH];
        snprintf(Relative, MAX_PATH, "%s%s", Folder, Item.cFileName);
        snprintf(Full, MAX_PATH, "%s%s", Root, Relative);
        if (TextureParseName(Item.cFileName, &Id)) AddLoose((DWORD)Id, Relative, Full);
        else Log("Textures: %s is not named like a resource (<package>_<resource in hexadecimal>.dds, e.g. 5_0457.dds); ignored", Relative);
    } while (FindNextFileA(Handle, &Item));
    FindClose(Handle);
}

static void FindLooseTextures(void) {
    char Root[MAX_PATH]; GetModuleFileNameA(NULL, Root, MAX_PATH);
    char *Slash = strrchr(Root, '\\'); if (Slash) Slash[1] = 0;
    ScanLooseFolder(Root, "mods\\", 0);
}

static unsigned char *ReadWholeFile(const char *Path, DWORD *Size) {
    const HANDLE File = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE) return NULL;
    const DWORD Length = GetFileSize(File, NULL);
    unsigned char *Data = NULL;
    if (Length != INVALID_FILE_SIZE && Length <= LargestLooseFile && (Data = malloc(Length ? Length : 1)) != NULL) {
        DWORD Read = 0;
        if (!ReadFile(File, Data, Length, &Read, NULL) || Read != Length) { free(Data); Data = NULL; }
        else *Size = Length;
    }
    CloseHandle(File);
    return Data;
}

/* Builds the chunk for a resource on its first load. Original is the header of the game's own chunk. */
static void PrepareLoose(LooseTexture *Entry, const unsigned char *Original) {
    DWORD Size = 0;
    unsigned char *File = NULL;
    TextureImage Image; const char *Problem = NULL;
    if (Entry->Embedded) Image = *Entry->Embedded;
    else {
        File = ReadWholeFile(Entry->FullPath, &Size);
        if (!File) { Log("Textures: %s could not be read; the game's own texture stays", Entry->Path); Entry->State = 2; return; }
        if (!TextureReadDds(File, Size, &Image, &Problem)) {
            Log("Textures: %s refused: %s; the game's own texture stays", Entry->Path, Problem ? Problem : "unknown");
            free(File); Entry->State = 2; return;
        }
    }
    const int Flip = Entry->Embedded ? 1 : FlipRows;
    const size_t Bytes = TextureChunkSize(&Image);
    Entry->Chunk = malloc(Bytes);
    if (!Entry->Chunk) { free(File); Entry->State = 2; return; }
    TextureBuildChunk(Original, &Image, Flip, Entry->Chunk);
    Entry->ChunkBytes = (DWORD)Bytes;
    Entry->State = 1;
    DWORD OriginalWords[12]; memcpy(OriginalWords, Original, sizeof OriginalWords);
    Log("Textures: resource %lu_%04lX replaced by %s: %ux%u %s%s (the game's own: %lux%lu type %lu)", Entry->Id >> 16, Entry->Id & 0xFFFF,
        Entry->Path, Image.Width, Image.Height, Image.Type == 3 ? "BC3 / DXT5" : "BC1 / DXT1", Flip ? ", rows turned over" : "",
        OriginalWords[0], OriginalWords[1], OriginalWords[8]);
    free(File);
}

/* The chunk to give the reader for this texture, or NULL to leave the game's own. */
static const LooseTexture *Replacement(const unsigned char *Texture, const unsigned char *Stream) {
    DWORD Id; memcpy(&Id, Texture + TextureId, 4);
    LooseTexture *Entry = NULL;
    for (int Index = 0; Index < LooseCount; Index++) if (Loose[Index].Id == Id) { Entry = &Loose[Index]; break; }
    if (!Entry) return NULL;
    EnterCriticalSection(&LooseLock);
    if (Entry->State == 0) {
        DWORD Position, Limit; const unsigned char *Base;
        memcpy(&Base, Stream + StreamBase, 4); memcpy(&Position, Stream + StreamPosition, 4); memcpy(&Limit, Stream + StreamLimit, 4);
        if (!Base || Position > Limit || Limit > LargestResource || Limit - Position < TextureHeaderBytes) {
            Log("Textures: the game's own %lu_%04lX is not a texture header; %s is not used", Id >> 16, Id & 0xFFFF, Entry->Path);
            Entry->State = 2;
        } else PrepareLoose(Entry, Base + Position);
    }
    const int Ready = Entry->State == 1;
    LeaveCriticalSection(&LooseLock);
    return Ready ? Entry : NULL;
}

/* ================================================================ Declared size
 * The reader (0x448FC0) stores the chunk's width and height in the texture object (+0x20, +0x24), makes the texture from
 * them (0x4476D0) and copies the pixels; after that the only reader seen is the sprite drawing (0x44A780), which hands them
 * to the quad routine as the divisor of the texture coordinates. So once the reader has returned they are overwritten. */
enum { TextureWidthField = 0x20, TextureHeightField = 0x24 };
static void DeclareSize(void *Texture, const LooseTexture *Entry) {
    unsigned char *T = Texture; DWORD Width, Height;
    memcpy(&Width, T + TextureWidthField, 4); memcpy(&Height, T + TextureHeightField, 4);
    if (Width != Entry->Embedded->Width || Height != Entry->Embedded->Height) {
        Log("Textures: %s was read as %lux%lu, not %lux%lu; its size is left alone", Entry->Path, Width, Height,
            (unsigned long)Entry->Embedded->Width, (unsigned long)Entry->Embedded->Height);
        return;
    }
    memcpy(T + TextureWidthField, &Entry->Declared, 4); memcpy(T + TextureHeightField, &Entry->Declared, 4);
    Log("Textures: %s is %lux%lu but declared %lux%lu", Entry->Path, Width, Height, Entry->Declared, Entry->Declared);
}

/* ================================================================ Hook */
static DWORD ReadingSlot = TLS_OUT_OF_INDEXES;   /* 0.6.70l: the thread's slot that holds the id being read */
static int ReadReplaced(void *Texture, void *Stream) {
    if (LogLoads) LogLoad(Texture, Stream);
    const LooseTexture *Entry = LooseCount ? Replacement(Texture, Stream) : NULL;
    if (!Entry) return OriginalReader(Texture, Stream);
    /* The stream sits on the loader's stack and is the loader's again once the reader returns, so its window is
       put back exactly as it was. */
    unsigned char *S = Stream; unsigned char Saved[4 + 4 + 4];
    memcpy(Saved, S + StreamBase, 4); memcpy(Saved + 4, S + StreamPosition, 4); memcpy(Saved + 8, S + StreamLimit, 4);
    const DWORD Position = 0, Limit = Entry->ChunkBytes; const unsigned char *Chunk = Entry->Chunk;
    memcpy(S + StreamBase, &Chunk, 4); memcpy(S + StreamPosition, &Position, 4); memcpy(S + StreamLimit, &Limit, 4);
    const int Result = OriginalReader(Texture, Stream);
    memcpy(S + StreamBase, Saved, 4); memcpy(S + StreamPosition, Saved + 4, 4); memcpy(S + StreamLimit, Saved + 8, 4);
    if (!Result) Log("Textures: the game's reader refused %s (%lu bytes)", Entry->Path, Entry->ChunkBytes);
    else if (Entry->Declared) DeclareSize(Texture, Entry);
    return Result;
}

static int ThisCall TextureReaderHook(void *Texture, void *Stream) {
    if (ReadingSlot == TLS_OUT_OF_INDEXES) return ReadReplaced(Texture, Stream);
    DWORD Id = 0;
    memcpy(&Id, (const unsigned char *)Texture + TextureId, 4);
    void *const Before = TlsGetValue(ReadingSlot);
    TlsSetValue(ReadingSlot, (void *)(size_t)Id);
    const int Result = ReadReplaced(Texture, Stream);
    TlsSetValue(ReadingSlot, Before);
    return Result;
}

static int HookInstalled;
static int InstallHook(void) {
    const TextureAddresses *A = &Addresses[CurrentGame];
    if (HookInstalled) return 1;
    /* mov eax,[esp+4]; mov [eax+8],0x40; mov [eax+0x20],Reader; movsx eax,word [ecx+0xA]; ret 4 */
    unsigned char Expected[] = { 0x8B,0x44,0x24,0x04, 0xC7,0x40,0x08,0x40,0x00,0x00,0x00, 0xC7,0x40,0x20,0,0,0,0,
                                 0x0F,0xBF,0x41,0x0A, 0xC2,0x04,0x00 };
    memcpy(Expected + 14, &A->Reader, 4);
    if (!BytesAre(A->Registration, Expected, sizeof Expected)) { Log("Texture reader hook: FAILED (unexpected bytes)"); return 0; }
    OriginalReader = (TextureReaderType)A->Reader;
    const DWORD Hook = (DWORD)(void *)TextureReaderHook;
    if (!WriteCode(A->Registration + 14, &Hook, 4)) { Log("Texture reader hook: FAILED (could not write)"); return 0; }
    HookInstalled = 1;
    return 1;
}

void RiotTextureProvide(unsigned long Id, const TextureImage *Image, const char *Name, unsigned Declared) {
    if (CurrentGame == GameUnknown || !Addresses[CurrentGame].Registration) return;
    for (int Index = 0; Index < LooseCount; Index++) if (Loose[Index].Id == Id) {
        Log("Textures: %lu_%04lX is replaced by %s, which wins over %s", Id >> 16, Id & 0xFFFF, Loose[Index].Path, Name);
        return;
    }
    LooseTexture *Grown = realloc(Loose, (size_t)(LooseCount + 1) * sizeof *Loose);
    if (!Grown) return;
    Loose = Grown;
    LooseTexture *Entry = &Loose[LooseCount++];
    memset(Entry, 0, sizeof *Entry);
    Entry->Id = (DWORD)Id;
    Entry->Embedded = Image;
    Entry->Declared = Declared;
    snprintf(Entry->Path, MAX_PATH, "%s", Name);
    if (!InstallHook()) LooseCount--;
}

void RiotTextureApply(void) {
    if (CurrentGame == GameUnknown) return;
    const TextureAddresses *A = &Addresses[CurrentGame];
    LogLoads = IniInt("Modding", "LogLoadedFiles", 0);
    LooseFiles = IniInt("Modding", "ModLoader", 1);
    FlipRows = IniInt("Modding", "FlipTextures", 1);
    if (!A->Registration) { if (LogLoads || LooseFiles) Log("Textures: not available for this game yet"); return; }
    InitializeCriticalSection(&LooseLock);
    if (LooseFiles) {
        FindLooseTextures();
        if (LooseCount) Log("Textures: %d file(s) in the mods folder replace the game's own%s", LooseCount, FlipRows ? "" : " (rows kept as they are in the file)");
    }
    if (!LogLoads && !LooseCount) return;
    const int Ok = InstallHook();
    Log("Texture reader hook (%s%s%s): %s", LogLoads ? "log of every load, first " : "", LogLoads ? "4000" : "",
        LooseCount ? (LogLoads ? ", loose files" : "loose files") : "", Ok ? "ok" : "FAILED");
    if (!Ok) LooseCount = 0;
}

/* 0.6.70l */
unsigned long RiotTextureReadingId(void) { return ReadingSlot == TLS_OUT_OF_INDEXES ? 0ul : (unsigned long)(size_t)TlsGetValue(ReadingSlot); }

int RiotTextureWatchReads(void) {
    if (CurrentGame == GameUnknown || !Addresses[CurrentGame].Registration) return 0;
    if (ReadingSlot == TLS_OUT_OF_INDEXES) ReadingSlot = TlsAlloc();
    if (ReadingSlot == TLS_OUT_OF_INDEXES) return 0;
    return InstallHook();
}
