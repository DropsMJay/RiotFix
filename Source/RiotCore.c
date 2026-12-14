/*
 * RiotCore - shared services for every RiotFix module (see RiotCore.h)
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

RiotGame CurrentGame = GameUnknown;
char IniPath[MAX_PATH], LogPath[MAX_PATH];
int TraceEnabled;

static FILE *LogFile;
static CRITICAL_SECTION LogLock;

/* ================================================================ Games */
typedef struct {
    const char *Name;
    DWORD SignatureAt;                 /* "push 0x380; push 0x100" in the shadow set-up of each executable */
    unsigned char Signature[10];
} GameSignature;

static const GameSignature Signatures[GameCount] = {
    [GamePIH] = { "The Suffering",                 0x492AE2, {0x68,0x80,0x03,0x00,0x00,0x68,0x00,0x01,0x00,0x00} },
    [GameTTB] = { "The Suffering: Ties That Bind", 0x496B30, {0x68,0x80,0x03,0x00,0x00,0x68,0x00,0x01,0x00,0x00} },
};

RiotGame DetectGame(void) {
    for (int Index = 0; Index < GameCount; Index++)
        if (BytesAre(Signatures[Index].SignatureAt, Signatures[Index].Signature, sizeof Signatures[Index].Signature))
            return (RiotGame)Index;
    return GameUnknown;
}

const char *GameName(RiotGame Game) {
    return Game >= 0 && Game < GameCount ? Signatures[Game].Name : "unknown";
}

/* ================================================================ Log */
void LogInitialize(void) {
    InitializeCriticalSection(&LogLock);
}

/* The previous run's log is kept, because the run worth reading is often the one before this one.
 *
 * A player who hits a crash or a freeze restarts the game to tell someone about it, and starting the game is
 * exactly what used to destroy the evidence: the log is opened for writing, which empties it. One copy back
 * costs nothing and has already been wanted twice. */
void LogOpen(void) {
    char Previous[MAX_PATH];
    const int Length = snprintf(Previous, sizeof Previous, "%s", LogPath);
    if (Length > 4 && Length < (int)sizeof Previous - 10 && !_stricmp(LogPath + Length - 4, ".log")) {
        strcpy(Previous + Length - 4, ".previous.log");
        MoveFileExA(LogPath, Previous, MOVEFILE_REPLACE_EXISTING);
    }
    LogFile = fopen(LogPath, "w");
}

void LogClose(void) {
    if (LogFile) { fclose(LogFile); LogFile = NULL; }
}

static int IniLookup(const char *Section, char Type, const char *Key, char *Buffer, DWORD Size);

/* [Debug] LogTime=1: every line starts with the milliseconds since the first line, so a pause the player hears can be
 * measured in the log instead of guessed (the log has no other clock). Read once, the first time the .ini is known. */
void Log(const char *Format, ...) {
    static int Stamped = -1;
    static DWORD Start;
    if (Stamped < 0 && IniPath[0]) { char Value[16]; Stamped = IniLookup("Debug", 'i', "LogTime", Value, sizeof Value) && atoi(Value) != 0; Start = GetTickCount(); }
    EnterCriticalSection(&LogLock);
    FILE *File = LogFile ? LogFile : fopen(LogPath, "a");
    if (File) {
        if (Stamped > 0) fprintf(File, "%7lu ", (unsigned long)(GetTickCount() - Start));
        va_list Arguments; va_start(Arguments, Format); vfprintf(File, Format, Arguments); va_end(Arguments);
        fputc('\n', File); fflush(File);
        if (File != LogFile) fclose(File);
    }
    LeaveCriticalSection(&LogLock);
}

/* Keeps the previous three runs: RiotFix.1.log (the latest), .2, .3, and the latest dump as RiotFix.1.dmp. */
void RotateLogs(const char *Folder) {
    char From[MAX_PATH], To[MAX_PATH];
    for (int Index = 3; Index >= 1; Index--) {
        if (Index == 1) strcpy(From, LogPath); else snprintf(From, MAX_PATH, "%sRiotFix.%d.log", Folder, Index - 1);
        snprintf(To, MAX_PATH, "%sRiotFix.%d.log", Folder, Index);
        MoveFileExA(From, To, MOVEFILE_REPLACE_EXISTING);
    }
    snprintf(From, MAX_PATH, "%sRiotFix.dmp", Folder); snprintf(To, MAX_PATH, "%sRiotFix.1.dmp", Folder);
    MoveFileExA(From, To, MOVEFILE_REPLACE_EXISTING);
}

/* ================================================================ Settings */
/* Every setting's name starts with one lower-case letter for its type: f a number with a decimal point, i a whole number (switches too: 0 and 1), s text (a list, a
 * name, a colour). The code asks for "DistanceScale" as a float and the .ini has "fDistanceScale". A setting is read from the section and the name the code asks
 * for, with its letter; there is no other place or spelling that is looked at. */

/* 1 when the setting is in the .ini, with its text in Buffer; 0 and an empty Buffer when it is not. */
static int IniLookup(const char *Section, char Type, const char *Key, char *Buffer, DWORD Size) {
    char Typed[96];
    snprintf(Typed, sizeof Typed, "%c%s", Type, Key);
    GetPrivateProfileStringA(Section, Typed, "", Buffer, Size, IniPath);
    return Buffer[0] != 0;
}

int IniFind(const char *Section, char Type, const char *Key, char *Out, DWORD Room) { return IniLookup(Section, Type, Key, Out, Room); }

float IniFloat(const char *Section, const char *Key, float Default) {
    char Buffer[64];
    return IniLookup(Section, 'f', Key, Buffer, sizeof Buffer) ? (float)atof(Buffer) : Default;
}

void IniText(const char *Section, const char *Key, const char *Default, char *Out, DWORD Room) {
    if (!IniLookup(Section, 's', Key, Out, Room)) { strncpy(Out, Default, Room); Out[Room - 1] = 0; }
}

/* Numbers, and the words people write when a setting is a switch.
 *
 * GetPrivateProfileInt answers 0 for anything that is not a number, so "BlackAndWhite=true" turned the feature off
 * and said nothing about why. Nobody reading their own file would see the mistake: the line is there, it is
 * spelled right, and it reads as "on". The words below are accepted for that reason. They cost nothing, because
 * each one parsed as 0 before, so no file that worked can change meaning. */
int IniInt(const char *Section, const char *Key, int Default) {
    char Buffer[64]; IniLookup(Section, 'i', Key, Buffer, sizeof Buffer);
    const char *Text = Buffer;
    while (*Text == ' ' || *Text == '\t') Text++;
    if (!*Text) return Default;
    static const char *const Yes[] = { "true", "yes", "on", "enabled" };
    static const char *const No[]  = { "false", "no", "off", "disabled" };
    for (size_t Index = 0; Index < sizeof Yes / sizeof *Yes; Index++) if (!_stricmp(Text, Yes[Index])) return 1;
    for (size_t Index = 0; Index < sizeof No / sizeof *No; Index++) if (!_stricmp(Text, No[Index])) return 0;
    return atoi(Text);
}

/* ================================================================ The game's .rfl */
HMODULE RflModule(void) {
    static HMODULE Module;   /* the .rfl is loaded after RiotFix, so the lookup is kept until it succeeds */
    if (!Module && CurrentGame != GameUnknown) Module = GetModuleHandleA(CurrentGame == GameTTB ? "SufferingTTB.rfl" : "Suffering.rfl");
    return Module;
}

DWORD RflOffset(DWORD Address) {
    HMODULE Module = RflModule();
    return Module ? Address - (DWORD)Module : 0;
}

/* ================================================================ Memory helpers */
int WriteCode(DWORD Address, const void *Source, size_t Size) {
    DWORD Old;
    if (!VirtualProtect((void *)Address, Size, PAGE_EXECUTE_READWRITE, &Old)) return 0;
    memcpy((void *)Address, Source, Size);
    VirtualProtect((void *)Address, Size, Old, &Old);
    FlushInstructionCache(GetCurrentProcess(), (void *)Address, Size);
    return 1;
}

int BytesAre(DWORD Address, const unsigned char *Bytes, size_t Size) {
    MEMORY_BASIC_INFORMATION Info;
    if (!VirtualQuery((void *)Address, &Info, sizeof Info) || Info.State != MEM_COMMIT) return 0;
    return memcmp((void *)Address, Bytes, Size) == 0;
}

int RedirectCall(DWORD At, DWORD Expected, DWORD Target) {
    unsigned char *Code = (unsigned char *)At;
    if (Code[0] != 0xE8 || At + 5 + *(int *)(Code + 1) != Expected) return 0;
    unsigned char Call[5] = {0xE8}; int Relative = (int)(Target - (At + 5)); memcpy(Call + 1, &Relative, 4);
    return WriteCode(At, Call, 5);
}

int ReplaceVtableSlot(DWORD Vtable, int Slot, DWORD Expected, DWORD Target) {
    DWORD *Entry = (DWORD *)Vtable + Slot;
    if (*Entry != Expected) return 0;
    return WriteCode((DWORD)Entry, &Target, 4);
}

int RepointImportUse(DWORD At, DWORD ExpectedSlot, void *const *NewSlot) {
    /* call [Slot]; mov ebx, [Slot]; mov ebp, [Slot]; mov esi, [Slot]; mov edi, [Slot] */
    static const unsigned char Opcodes[5][2] = { {0xFF, 0x15}, {0x8B, 0x1D}, {0x8B, 0x2D}, {0x8B, 0x35}, {0x8B, 0x3D} };
    int Known = 0;
    for (int Index = 0; Index < 5 && !Known; Index++) {
        unsigned char Expected[6] = { Opcodes[Index][0], Opcodes[Index][1] };
        memcpy(Expected + 2, &ExpectedSlot, 4);
        Known = BytesAre(At, Expected, 6);
    }
    if (!Known) return 0;
    DWORD Operand = (DWORD)NewSlot;
    return WriteCode(At + 2, &Operand, 4);
}

void AddressName(DWORD Address, char *Out, size_t Size) {
    HMODULE Module = NULL; char Path[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)Address, &Module) && Module) {
        GetModuleFileNameA(Module, Path, MAX_PATH);
        char *Base = strrchr(Path, '\\');
        snprintf(Out, Size, "%s+0x%lx", Base ? Base + 1 : Path, Address - (DWORD)Module);
    } else snprintf(Out, Size, "?");
}

int IniWriteInt(const char *Section, const char *Key, int Value) {
    char Text[16], Typed[96]; snprintf(Text, sizeof Text, "%d", Value); snprintf(Typed, sizeof Typed, "i%s", Key);
    return WritePrivateProfileStringA(Section, Typed, Text, IniPath) != 0;
}


float RiotUnitsPerEditor(void) {
    return CurrentGame == GameTTB ? 1.0f : 2048.0f;
}
