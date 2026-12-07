/* The game the launcher sits beside. See LauncherGame.h. */
#include "LauncherGame.h"
#include <shellapi.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* ---- Finding the game and checking the installation ---- */

static int FileExists(const wchar_t *Path) {
    DWORD Attributes = GetFileAttributesW(Path);
    return Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static void Join(wchar_t *Out, const wchar_t *Folder, const wchar_t *Name) {
    _snwprintf(Out, MAX_PATH, L"%ls\\%ls", Folder, Name);
    Out[MAX_PATH - 1] = 0;
}

void GameFind(GameInfo *Game) {
    memset(Game, 0, sizeof *Game);
    GetModuleFileNameW(NULL, Game->Folder, MAX_PATH);
    wchar_t *LastSlash = wcsrchr(Game->Folder, L'\\');
    if (LastSlash) *LastSlash = 0;

    /* Ties That Bind first: its name starts with the first game's, but the two are different files. Windows
     * does not tell SUFFERING.EXE from Suffering.exe, so one spelling of each is enough. */
    static const struct { const wchar_t *Exe; GameId Id; const wchar_t *Title; const wchar_t *Template; } Known[] = {
        { L"SufferingTTB.exe", GameTTB, L"The Suffering: Ties That Bind", L"RiotFix.TTB.ini" },
        { L"Suffering.exe",    GamePIH, L"The Suffering",                 L"RiotFix.PIH.ini" },
    };
    Game->Id = GameNone;
    Game->Title = L"no game found";
    const wchar_t *Template = L"";
    for (int Index = 0; Index < 2; Index++) {
        wchar_t Path[MAX_PATH];
        Join(Path, Game->Folder, Known[Index].Exe);
        if (!FileExists(Path)) continue;
        wcscpy(Game->ExePath, Path);
        Game->Id = Known[Index].Id;
        Game->Title = Known[Index].Title;
        Template = Known[Index].Template;
        break;
    }
    Join(Game->IniPath, Game->Folder, L"RiotFix.ini");
    if (*Template) Join(Game->TemplatePath, Game->Folder, Template);
}

int GameCheckInstall(const GameInfo *Game, wchar_t *Text, int Room) {
    wchar_t Path[MAX_PATH];
    Join(Path, Game->Folder, L"dinput8.dll");
    int HasDll = FileExists(Path);
    Join(Path, Game->Folder, L"RiotFix.asi");
    int HasAsi = FileExists(Path);
    Join(Path, Game->Folder, L"SDL3.dll");
    int HasSdl = FileExists(Path);

    const wchar_t *Found = HasDll && HasAsi ? L"dinput8.dll and RiotFix.asi found" : HasDll ? L"dinput8.dll found" :
        HasAsi ? L"RiotFix.asi found" : NULL;
    if (!Found) {
        _snwprintf(Text, Room, L"RiotFix is not installed here: neither dinput8.dll nor RiotFix.asi is in the game's folder.");
        Text[Room - 1] = 0;
        return 0;
    }
    _snwprintf(Text, Room, L"%ls%ls.", Found, HasSdl ? L"" : L"; SDL3.dll is missing, so the controller will not work");
    Text[Room - 1] = 0;
    return 1;
}

/* ---- Errors ---- */

void GameErrorText(DWORD Code, wchar_t *Out, int Room) {
    DWORD Length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Code, 0, Out, Room, NULL);
    while (Length > 0 && (Out[Length - 1] == L'\r' || Out[Length - 1] == L'\n' || Out[Length - 1] == L' ')) Out[--Length] = 0;
    if (Length == 0) _snwprintf(Out, Room, L"Windows error %lu", (unsigned long)Code);
    Out[Room - 1] = 0;
}

static void Fail(wchar_t *Error, int Room, const wchar_t *What, DWORD Code) {
    wchar_t Reason[256];
    GameErrorText(Code, Reason, 256);
    _snwprintf(Error, Room, L"%ls: %ls", What, Reason);
    Error[Room - 1] = 0;
}

static void Complain(wchar_t *Error, int Room, const wchar_t *Message) {
    _snwprintf(Error, Room, L"%ls", Message);
    Error[Room - 1] = 0;
}

/* ---- The executable's header ---- */

/* The flag is the 0x0020 bit of the "Characteristics" word of the PE file header (IMAGE_FILE_LARGE_ADDRESS_AWARE).
 * That word is 22 bytes after the "PE\0\0" signature, whose offset is stored at 0x3C of the file. The same
 * position is what RiotPatch.py --laa changes. */
#define LargeAddressAware 0x0020
#define PeCharacteristics 22

typedef struct {
    DWORD FlagsOffset;     /* where the Characteristics word is in the file */
    WORD Flags;
} PeFlags;

static int ReadAt(HANDLE File, DWORD Offset, void *Out, DWORD Size) {
    DWORD Done = 0;
    if (SetFilePointer(File, (LONG)Offset, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER) return 0;
    return ReadFile(File, Out, Size, &Done, NULL) && Done == Size;
}

/* The header may start before byte 0x40, inside the DOS header: some packers overlap the two to save space, and the
 * Windows loader accepts that. Ties That Bind's executable is one (its header is at 0x0C, measured by the launcher's
 * own message). So the only test of the position is the "PE" signature that must be there.
 * Reads and checks the header: a 32-bit executable is what this game is, and what the flag means for. */
static int ReadPeFlags(HANDLE File, PeFlags *Out, wchar_t *Error, int Room) {
    unsigned char Dos[0x40];
    if (!ReadAt(File, 0, Dos, sizeof Dos) || Dos[0] != 'M' || Dos[1] != 'Z') {
        Complain(Error, Room, L"the game's executable has no DOS header; it is not the file it should be");
        return 0;
    }
    DWORD PeOffset = *(DWORD *)(Dos + 0x3C);
    DWORD FileSize = GetFileSize(File, NULL);
    unsigned char Header[26] = { 0 };
    int Found = PeOffset >= 4 && FileSize != INVALID_FILE_SIZE && PeOffset + sizeof Header <= FileSize &&
        ReadAt(File, PeOffset, Header, sizeof Header);
    if (!Found || memcmp(Header, "PE\0\0", 4) != 0) {
        /* Says what was there, so that an executable this does not understand can be looked at. */
        _snwprintf(Error, Room, L"the PE header of the game's executable was not found (file size %lu, header offset 0x%lX, bytes there %02X %02X %02X %02X)",
                   (unsigned long)FileSize, (unsigned long)PeOffset, Header[0], Header[1], Header[2], Header[3]);
        Error[Room - 1] = 0;
        return 0;
    }
    if (*(WORD *)(Header + 4) != 0x014C || *(WORD *)(Header + 24) != 0x010B) {   /* i386 machine, PE32 optional header */
        Complain(Error, Room, L"the game's executable is not a 32-bit program");
        return 0;
    }
    Out->FlagsOffset = PeOffset + PeCharacteristics;
    Out->Flags = *(WORD *)(Header + PeCharacteristics);
    return 1;
}

AddressSpace GameReadAddressSpace(const GameInfo *Game, wchar_t *Error, int ErrorRoom) {
    if (Game->Id == GameNone) { Complain(Error, ErrorRoom, L"no game found"); return AddressUnknown; }
    HANDLE File = CreateFileW(Game->ExePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE) { Fail(Error, ErrorRoom, L"the executable could not be opened", GetLastError()); return AddressUnknown; }
    PeFlags Header;
    int Good = ReadPeFlags(File, &Header, Error, ErrorRoom);
    CloseHandle(File);
    if (!Good) return AddressUnknown;
    return (Header.Flags & LargeAddressAware) ? Address4GB : Address2GB;
}

int GameWriteAddressSpace(const GameInfo *Game, AddressSpace Wanted, int *BackupMade, wchar_t *Error, int ErrorRoom) {
    *BackupMade = 0;
    if (Game->Id == GameNone || Wanted == AddressUnknown) { Complain(Error, ErrorRoom, L"nothing to change"); return 0; }

    /* Read and check first, so that nothing is copied or written for a file that is not the game. */
    HANDLE File = CreateFileW(Game->ExePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE) { Fail(Error, ErrorRoom, L"the executable could not be opened", GetLastError()); return 0; }
    PeFlags Header;
    int Good = ReadPeFlags(File, &Header, Error, ErrorRoom);
    CloseHandle(File);
    if (!Good) return 0;
    WORD NewFlags = Wanted == Address4GB ? (WORD)(Header.Flags | LargeAddressAware) : (WORD)(Header.Flags & ~LargeAddressAware);
    if (NewFlags == Header.Flags) return 1;   /* already as wanted */

    /* The backup is the executable as it was before any change, the same <exe>.orig that RiotPatch.py keeps and
     * restores from. When one exists it is that original and stays as it is. */
    wchar_t Backup[MAX_PATH + 8];
    _snwprintf(Backup, MAX_PATH + 8, L"%ls.orig", Game->ExePath);
    if (!FileExists(Backup)) {
        if (!CopyFileW(Game->ExePath, Backup, TRUE)) { Fail(Error, ErrorRoom, L"the backup copy could not be made, so nothing was changed", GetLastError()); return 0; }
        *BackupMade = 1;
    }

    /* Two bytes, in place: the rest of the file is not rewritten. A game that is running holds the file, and
     * Windows then refuses the write, which is the right answer. */
    File = CreateFileW(Game->ExePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE) { Fail(Error, ErrorRoom, L"the executable could not be opened for writing (is the game running?)", GetLastError()); return 0; }
    DWORD Done = 0;
    int Written = SetFilePointer(File, (LONG)Header.FlagsOffset, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
        WriteFile(File, &NewFlags, sizeof NewFlags, &Done, NULL) && Done == sizeof NewFlags && FlushFileBuffers(File);
    DWORD Code = GetLastError();
    CloseHandle(File);
    if (!Written) { Fail(Error, ErrorRoom, L"the executable could not be written", Code); return 0; }

    /* Read it back: what the window will say next is what the file says, not what was meant. */
    AddressSpace Now = GameReadAddressSpace(Game, Error, ErrorRoom);
    if (Now != Wanted) { if (Now != AddressUnknown) Complain(Error, ErrorRoom, L"the executable was written but reads back differently"); return 0; }
    return 1;
}

/* ---- Windows and starting the game ---- */

int GameWindowsIs64Bit(void) {
    /* The launcher is a 32-bit program, so it is running under WOW64 exactly when Windows is 64-bit. The function
     * is looked up by name because a 32-bit Windows older than XP SP2 does not have it. */
    typedef BOOL (WINAPI *IsWow64ProcessFunction)(HANDLE, PBOOL);
    IsWow64ProcessFunction IsWow64 = (IsWow64ProcessFunction)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process");
    BOOL Result = FALSE;
    return IsWow64 && IsWow64(GetCurrentProcess(), &Result) && Result;
}

int GameLaunch(const GameInfo *Game, wchar_t *Error, int ErrorRoom) {
    if (Game->Id == GameNone) { Complain(Error, ErrorRoom, L"no game found"); return 0; }
    /* ShellExecute rather than CreateProcess: it asks for administrator rights when the game's file says it needs them. */
    SHELLEXECUTEINFOW Info = { .cbSize = sizeof Info };
    Info.fMask = SEE_MASK_NOASYNC;
    Info.lpVerb = L"open";
    Info.lpFile = Game->ExePath;
    Info.lpDirectory = Game->Folder;
    Info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&Info)) { Fail(Error, ErrorRoom, L"the game could not be started", GetLastError()); return 0; }
    return 1;
}
