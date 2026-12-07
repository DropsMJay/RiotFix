#include "LauncherDisplay.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* Read in the game's code (SUFFERING.EXE, Docs/SavedSettings.md): HKEY_CURRENT_USER\SOFTWARE\Surreal\Riot Engine, value
 * SettingsDX105, REG_BINARY, 0x184 bytes, the first DWORD 0x105; +0xA8 display flags (bit 0 = windowed), +0xAC width,
 * +0xB0 height. The adapter record and the sound record in it are never changed, so the game does not take the saved
 * value for stale and open its configuration window. */
enum { ValueSize = 0x184, ValueVersion = 0x105, FlagsAt = 0xA8, WidthAt = 0xAC, HeightAt = 0xB0, Smallest = 640, Tallest = 480, Largest = 16384 };
static const char KeyPath[] = "SOFTWARE\\Surreal\\Riot Engine";
static const char ValueName[] = "SettingsDX105";

static int ReadValue(HKEY Key, unsigned char *Block) {
    DWORD Type = 0, Size = ValueSize;
    if (RegQueryValueExA(Key, ValueName, NULL, &Type, Block, &Size) != ERROR_SUCCESS || Type != REG_BINARY || Size != ValueSize) return 0;
    DWORD Version;
    memcpy(&Version, Block, 4);
    return Version == ValueVersion;
}

int DisplayRead(GameId Game, DisplayValues *Values) {
    if (Game != GamePIH) return 0;
    HKEY Key;
    unsigned char Block[ValueSize];
    if (RegOpenKeyExA(HKEY_CURRENT_USER, KeyPath, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS) return 0;
    const int Good = ReadValue(Key, Block);
    RegCloseKey(Key);
    if (!Good) return 0;
    DWORD Flags, Width, Height;
    memcpy(&Flags, Block + FlagsAt, 4); memcpy(&Width, Block + WidthAt, 4); memcpy(&Height, Block + HeightAt, 4);
    if (Width < Smallest || Height < Tallest || Width > Largest || Height > Largest) return 0;
    Values->Width = (int)Width; Values->Height = (int)Height; Values->Windowed = (Flags & 1) != 0;
    return 1;
}

int DisplayWrite(const GameInfo *Game, const DisplayValues *Values, wchar_t *Error, int ErrorRoom) {
    if (Game->Id != GamePIH) { _snwprintf(Error, (size_t)ErrorRoom, L"The size is only set for The Suffering."); return 0; }
    if (Values->Width < Smallest || Values->Height < Tallest || Values->Width > Largest || Values->Height > Largest) {
        _snwprintf(Error, (size_t)ErrorRoom, L"%d x %d is not a size that is written.", Values->Width, Values->Height);
        return 0;
    }
    HKEY Key;
    unsigned char Block[ValueSize];
    if (RegOpenKeyExA(HKEY_CURRENT_USER, KeyPath, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) != ERROR_SUCCESS) {
        _snwprintf(Error, (size_t)ErrorRoom, L"The game's saved settings could not be opened.");
        return 0;
    }
    if (!ReadValue(Key, Block)) {
        RegCloseKey(Key);
        _snwprintf(Error, (size_t)ErrorRoom, L"The game has no saved settings it would accept yet. Start it once and close its configuration window with OK, then try again.");
        return 0;
    }

    /* The whole value, as it was, before the first change. */
    wchar_t Backup[MAX_PATH + 20];
    _snwprintf(Backup, MAX_PATH + 20, L"%ls\\SettingsDX105.bak", Game->Folder);
    Backup[MAX_PATH + 19] = 0;
    if (GetFileAttributesW(Backup) == INVALID_FILE_ATTRIBUTES) {
        HANDLE File = CreateFileW(Backup, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD Written = 0;
        const int Done = File != INVALID_HANDLE_VALUE && WriteFile(File, Block, ValueSize, &Written, NULL) && Written == ValueSize;
        if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
        if (!Done) {
            RegCloseKey(Key);
            if (File != INVALID_HANDLE_VALUE) DeleteFileW(Backup);
            _snwprintf(Error, (size_t)ErrorRoom, L"A copy of the saved settings could not be made in the game's folder, so they were not changed.");
            return 0;
        }
    }

    DWORD Flags, Width = (DWORD)Values->Width, Height = (DWORD)Values->Height;
    memcpy(&Flags, Block + FlagsAt, 4);
    Flags = Values->Windowed ? (Flags | 1u) : (Flags & ~1u);
    memcpy(Block + FlagsAt, &Flags, 4); memcpy(Block + WidthAt, &Width, 4); memcpy(Block + HeightAt, &Height, 4);
    const LONG Result = RegSetValueExA(Key, ValueName, 0, REG_BINARY, Block, ValueSize);
    RegCloseKey(Key);
    if (Result != ERROR_SUCCESS) {
        wchar_t Reason[200];
        GameErrorText((DWORD)Result, Reason, 200);
        _snwprintf(Error, (size_t)ErrorRoom, L"The size could not be saved: %ls", Reason);
        return 0;
    }
    return 1;
}

int DisplayListSizes(int *Widths, int *Heights, int Max) {
    int Count = 0;
    DEVMODEW Mode;
    memset(&Mode, 0, sizeof Mode);
    Mode.dmSize = sizeof Mode;
    for (DWORD Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); Index++) {
        const int Width = (int)Mode.dmPelsWidth, Height = (int)Mode.dmPelsHeight;
        if (Width < Smallest || Height < Tallest || Mode.dmBitsPerPel < 32) continue;   /* the game asks for X8R8G8B8 */
        int Place = 0;
        while (Place < Count && (Widths[Place] < Width || (Widths[Place] == Width && Heights[Place] < Height))) Place++;
        if (Place < Count && Widths[Place] == Width && Heights[Place] == Height) continue;
        if (Count >= Max) break;
        for (int Move = Count; Move > Place; Move--) { Widths[Move] = Widths[Move - 1]; Heights[Move] = Heights[Move - 1]; }
        Widths[Place] = Width; Heights[Place] = Height;
        Count++;
    }
    return Count;
}
