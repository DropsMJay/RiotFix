/*
 * RiotSettings - the display settings the game keeps in the registry
 *
 * Compiled into every build, but only the parked GUI (Parked/Gui) calls it. Docs/SavedSettings.md has the full picture.
 *
 * Read in the game's code (SUFFERING.EXE; the user's Ghidra, 0.6.28o session):
 * - The configuration code saves one value, in HKEY_CURRENT_USER under the key text at PIH 0x58F80C
 *   ("SOFTWARE\Surreal\Riot Engine"), named with the format at 0x58F7FC ("SettingsDX%03x") and the number 0x105, so
 *   "SettingsDX105"; type REG_BINARY, 0x184 bytes, copied from the settings block at 0x5C6C40. Loading it (0x439A00)
 *   accepts it only when the read worked, the type is REG_BINARY, the size is 0x184 and the first DWORD is 0x105.
 * - Inside the block (offsets from its start): +0xA8 display flags, bit 0 = windowed (the game's own windowed test
 *   as RiotWindow.c uses it), +0xAC and +0xB0 the width and the height. The copy routines (0x438B40, 0x438880) copy and
 *   do not check these values. What is checked is the adapter record at +0x10..+0xA7 and the sound device record at
 *   +0xE0..+0x177, against the system's lists; this module never changes those, so the game does not take the saved
 *   values for stale and open its configuration dialog.
 * Not known: what Direct3D does when the saved size is not one the adapter lists (so only listed sizes are offered
 * by the window); whether any other part of the game writes this value; The Ties That Bind (no addresses yet).
 *
 * The key text and the value-name format are read from the game's memory and compared with what was read in the code;
 * if they differ, nothing is read or written.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotSettings.h"
#include <d3d9.h>
#include <stdio.h>
#include <string.h>

typedef struct { DWORD KeyText, FormatText, Version, Size, FlagsOffset, WidthOffset, HeightOffset, Block, AntiAliasOffset; } SettingsAddresses;
static const SettingsAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x58F80C, 0x58F7FC, 0x105, 0x184, 0xA8, 0xAC, 0xB0, 0x5C6C40, 0xB8 },
    /* GameTTB: not read yet, left zero */
};
enum { BlobRoom = 0x400, MinimumWidth = 640, MinimumHeight = 480, LargestSize = 16384 };

static const SettingsAddresses *Where(void) {
    if (CurrentGame < 0 || CurrentGame >= GameCount) return NULL;
    const SettingsAddresses *A = &Addresses[CurrentGame];
    return A->KeyText ? A : NULL;
}

int RiotSettingsAvailable(void) { return Where() != NULL; }

/* Opens the game's key and builds the value's name, after checking both against what the code was read to say. */
static int OpenSetting(const SettingsAddresses *A, int Write, HKEY *Key, char *Name, size_t NameSize) {
    const char *const Path = (const char *)(size_t)A->KeyText;
    const char *const Format = (const char *)(size_t)A->FormatText;
    if (IsBadReadPtr(Path, 18) || IsBadReadPtr(Format, 15)) return 0;
    if (strncmp(Path, "SOFTWARE\\Surreal\\", 17) != 0 || strcmp(Format, "SettingsDX%03x") != 0) {
        Log("Settings: the key text or the value name in the game is not what it was read to be; nothing is read or written");
        return 0;
    }
    snprintf(Name, NameSize, "SettingsDX%03lx", (unsigned long)A->Version);
    return RegOpenKeyExA(HKEY_CURRENT_USER, Path, 0, Write ? (KEY_QUERY_VALUE | KEY_SET_VALUE) : KEY_QUERY_VALUE, Key) == ERROR_SUCCESS;
}

/* The saved block, if it is one the game itself would accept. */
static int ReadBlock(const SettingsAddresses *A, HKEY Key, const char *Name, unsigned char *Block) {
    DWORD Type = 0, Size = A->Size;
    if (RegQueryValueExA(Key, Name, NULL, &Type, Block, &Size) != ERROR_SUCCESS || Type != REG_BINARY || Size != A->Size) return 0;
    DWORD Version; memcpy(&Version, Block, 4);
    return Version == A->Version;
}

int RiotSettingsReadDisplay(int *Windowed, int *Width, int *Height) {
    const SettingsAddresses *const A = Where();
    if (!A || !Windowed || !Width || !Height) return 0;
    HKEY Key; char Name[32]; unsigned char Block[BlobRoom];
    if (!OpenSetting(A, 0, &Key, Name, sizeof Name)) return 0;
    const int Good = ReadBlock(A, Key, Name, Block);
    RegCloseKey(Key);
    if (!Good) return 0;
    DWORD Flags, W, H;
    memcpy(&Flags, Block + A->FlagsOffset, 4); memcpy(&W, Block + A->WidthOffset, 4); memcpy(&H, Block + A->HeightOffset, 4);
    *Windowed = (Flags & 1) != 0; *Width = (int)W; *Height = (int)H;
    return 1;
}

int RiotSettingsWriteDisplay(int Windowed, int Width, int Height) {
    const SettingsAddresses *const A = Where();
    if (!A) return 0;
    if (Width < MinimumWidth || Height < MinimumHeight || Width > LargestSize || Height > LargestSize) {
        Log("Settings: %dx%d is not a size that is written", Width, Height);
        return 0;
    }
    HKEY Key; char Name[32]; unsigned char Block[BlobRoom];
    if (!OpenSetting(A, 1, &Key, Name, sizeof Name)) { Log("Settings: the game's saved settings could not be opened"); return 0; }
    if (!ReadBlock(A, Key, Name, Block)) {
        RegCloseKey(Key);
        Log("Settings: nothing valid is saved yet (the game saves its settings when its configuration window is closed with OK), so nothing is written");
        return 0;
    }
    DWORD Flags, OldWidth, OldHeight;
    memcpy(&Flags, Block + A->FlagsOffset, 4); memcpy(&OldWidth, Block + A->WidthOffset, 4); memcpy(&OldHeight, Block + A->HeightOffset, 4);
    const DWORD OldFlags = Flags;
    Flags = Windowed ? (Flags | 1u) : (Flags & ~1u);
    const DWORD NewWidth = (DWORD)Width, NewHeight = (DWORD)Height;
    memcpy(Block + A->FlagsOffset, &Flags, 4); memcpy(Block + A->WidthOffset, &NewWidth, 4); memcpy(Block + A->HeightOffset, &NewHeight, 4);
    const LONG Result = RegSetValueExA(Key, Name, 0, REG_BINARY, Block, A->Size);
    RegCloseKey(Key);
    if (Result != ERROR_SUCCESS) { Log("Settings: writing %s failed (error %ld)", Name, (long)Result); return 0; }
    Log("Settings: %s saved: %s %lux%lu (was %s %lux%lu); the game uses it the next time it starts", Name,
        Windowed ? "windowed" : "full screen", (unsigned long)NewWidth, (unsigned long)NewHeight,
        (OldFlags & 1) ? "windowed" : "full screen", (unsigned long)OldWidth, (unsigned long)OldHeight);
    return 1;
}

/* What the registry holds and what the game holds in memory, side by side, in the log. The two should agree after
 * the game has loaded its settings; if they do not, one of the offsets above is not what it was taken to be. */
void RiotSettingsLogState(const char *When) {
    const SettingsAddresses *const A = Where();
    if (!A) return;
    int Windowed = 0, Width = 0, Height = 0;
    const int Saved = RiotSettingsReadDisplay(&Windowed, &Width, &Height);
    const unsigned char *const Block = (const unsigned char *)(size_t)A->Block;
    if (IsBadReadPtr(Block, A->Size)) { Log("Settings (%s): the game's block cannot be read", When); return; }
    DWORD Flags, W, H, Version;
    memcpy(&Version, Block, 4);
    memcpy(&Flags, Block + A->FlagsOffset, 4); memcpy(&W, Block + A->WidthOffset, 4); memcpy(&H, Block + A->HeightOffset, 4);
    Log("Settings (%s): registry %s; the game's memory: version 0x%lX, flags 0x%lX (%s), %lux%lu", When,
        Saved ? (Windowed ? "windowed" : "full screen") : "nothing valid", (unsigned long)Version, (unsigned long)Flags,
        (Flags & 1) ? "windowed" : "full screen", (unsigned long)W, (unsigned long)H);
    if (Saved) Log("Settings (%s): registry size %dx%d", When, Width, Height);
    DWORD AntiAlias;
    memcpy(&AntiAlias, Block + A->AntiAliasOffset, 4);
    Log("Settings (%s): the game's anti-aliasing list index %lu (0 = none)", When, (unsigned long)AntiAlias);
}

int RiotSettingsAntiAliasIndex(void) {
    const SettingsAddresses *const A = Where();
    if (!A) return -1;
    const unsigned char *const Block = (const unsigned char *)(size_t)A->Block;
    if (IsBadReadPtr(Block, A->Size)) return -1;
    DWORD Version, Index;
    memcpy(&Version, Block, 4);
    if (Version != A->Version) return -1;   /* the game has not loaded its settings yet */
    memcpy(&Index, Block + A->AntiAliasOffset, 4);
    return Index <= 16 ? (int)Index : -1;
}

/* ================================================================ Sizes the adapter lists */
int RiotSettingsListModes(void *Device, int *Widths, int *Heights, int Max) {
    IDirect3DDevice9 *const Direct = (IDirect3DDevice9 *)Device;
    IDirect3D9 *Direct3D = NULL;
    D3DDEVICE_CREATION_PARAMETERS Parameters;
    if (!Direct || !Widths || !Heights || Max <= 0) return 0;
    if (IDirect3DDevice9_GetDirect3D(Direct, &Direct3D) < 0 || !Direct3D) return 0;
    if (IDirect3DDevice9_GetCreationParameters(Direct, &Parameters) < 0) { IDirect3D9_Release(Direct3D); return 0; }
    static const D3DFORMAT Formats[] = { D3DFMT_X8R8G8B8, D3DFMT_R5G6B5 };   /* the second only when the first lists nothing */
    int Count = 0;
    for (int FormatIndex = 0; FormatIndex < 2 && Count == 0; FormatIndex++) {
        const UINT Modes = IDirect3D9_GetAdapterModeCount(Direct3D, Parameters.AdapterOrdinal, Formats[FormatIndex]);
        for (UINT Mode = 0; Mode < Modes; Mode++) {
            D3DDISPLAYMODE Listed;
            if (IDirect3D9_EnumAdapterModes(Direct3D, Parameters.AdapterOrdinal, Formats[FormatIndex], Mode, &Listed) < 0) continue;
            if ((int)Listed.Width < MinimumWidth || (int)Listed.Height < MinimumHeight) continue;
            int Place = 0;   /* sorted insert by width, then height; a size already there is not added again */
            while (Place < Count && (Widths[Place] < (int)Listed.Width || (Widths[Place] == (int)Listed.Width && Heights[Place] < (int)Listed.Height))) Place++;
            if (Place < Count && Widths[Place] == (int)Listed.Width && Heights[Place] == (int)Listed.Height) continue;
            if (Count >= Max) continue;
            for (int Move = Count; Move > Place; Move--) { Widths[Move] = Widths[Move - 1]; Heights[Move] = Heights[Move - 1]; }
            Widths[Place] = (int)Listed.Width; Heights[Place] = (int)Listed.Height;
            Count++;
        }
    }
    IDirect3D9_Release(Direct3D);
    Log("Settings: the adapter (number %u) lists %d size(s)", (unsigned)Parameters.AdapterOrdinal, Count);
    return Count;
}
