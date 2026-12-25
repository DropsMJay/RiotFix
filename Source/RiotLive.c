/*
 * RiotLive - settings that can be changed while the game runs (see RiotLive.h)
 *
 * Licence: MIT
 */
#include <math.h>
#include "RiotCore.h"
#include <stdio.h>
#include <stdlib.h>
#include "RiotLive.h"

enum { MostItems = 64 };
static RiotLiveItem Items[MostItems];
static int ItemCount;

static float Clamp(float Value, const RiotLiveItem *Item) {
    if (!(Value >= Item->Min)) return Item->Min;      /* also catches a number that is not one */
    return Value > Item->Max ? Item->Max : Value;
}

/* 0.6.70r: the items are kept in alphabetical order, by group and then by name (letters in either case), wherever a module registers them,
 * so every group of the window lists its sliders the same way. The place is made by moving the larger ones up. Nothing holds an item between
 * registrations, and the window reads them by index. */
static RiotLiveItem *MakeRoom(const char *Group, const char *Name) {
    int At = ItemCount;
    while (At > 0) {
        const int Order = _stricmp(Items[At - 1].Group, Group);
        if (Order < 0 || (Order == 0 && _stricmp(Items[At - 1].Name, Name) <= 0)) break;
        At--;
    }
    for (int Index = ItemCount; Index > At; Index--) Items[Index] = Items[Index - 1];
    ItemCount++;
    return &Items[At];
}

void RiotLiveRegister(const char *Group, const char *Name, const char *Section, const char *Key, float *Value, float Min, float Max, float Default) {
    if (ItemCount >= MostItems || !Value) return;
    RiotLiveItem *Item = MakeRoom(Group, Name);
    *Item = (RiotLiveItem){ Group, Name, Section, Key, Value, Min, Max, Default, *Value, NULL };
}

void RiotLiveRegisterSwitch(const char *Group, const char *Name, const char *Section, const char *Key, int *Value, int Default) {
    if (ItemCount >= MostItems || !Value) return;
    RiotLiveItem *Item = MakeRoom(Group, Name);
    *Item = (RiotLiveItem){ Group, Name, Section, Key, NULL, 0.0f, 1.0f, (float)Default, (float)(*Value != 0), Value };
}

int RiotLiveCount(void) { return ItemCount; }
const RiotLiveItem *RiotLiveAt(int Index) { return Index >= 0 && Index < ItemCount ? &Items[Index] : NULL; }

int RiotLiveReload(void) {
    int Found = 0;
    for (int Index = 0; Index < ItemCount; Index++) {
        RiotLiveItem *Item = &Items[Index];
        if (Item->Switch) {   /* a switch: the file has the number, or the words IniInt knows */
            char Probe[64];
            const int Has = IniFind(Item->Section, Item->Key[0], Item->Key + 1, Probe, sizeof Probe);
            *Item->Switch = IniInt(Item->Section, Item->Key + 1, (int)Item->Default) != 0;
            Found += Has;
            continue;
        }
        char Text[64];
        /* The key is given with its letter, as it is in the file; IniFind wants the letter apart. */
        const int Has = IniFind(Item->Section, Item->Key[0], Item->Key + 1, Text, sizeof Text);
        *Item->Value = Clamp(Has ? (float)atof(Text) : Item->Default, Item);
        Found += Has;
    }
    Log("[live] RiotFix.ini read again: %d of %d live settings have a line in the file", Found, ItemCount);
    return Found;
}

/* The first change of a run (a save or a preset) keeps the file as it was, as RiotFix.ini.bak. */
static void BackUpOnce(void) {
    static int BackedUp;
    if (BackedUp) return;
    char Copy[MAX_PATH + 8];
    snprintf(Copy, sizeof Copy, "%s.bak", IniPath);
    BackedUp = 1;
    if (!CopyFileA(IniPath, Copy, FALSE)) Log("[live] could not copy RiotFix.ini to %s (error %lu)", Copy, GetLastError());
}

int RiotLiveSave(void) {
    if (!IniPath[0]) { Log("[live] save: the path of RiotFix.ini is not known"); return 0; }
    BackUpOnce();
    int Written = 0;
    for (int Index = 0; Index < ItemCount; Index++) {
        RiotLiveItem *Item = &Items[Index];
        char Text[32];
        if (Item->Switch) snprintf(Text, sizeof Text, "%d", *Item->Switch != 0);
        else if (Item->Key[0] == 'i') snprintf(Text, sizeof Text, "%ld", lround((double)*Item->Value));   /* 0.6.61s: a key with the integer letter is written as an integer */
        else snprintf(Text, sizeof Text, "%.3f", (double)*Item->Value);
        if (WritePrivateProfileStringA(Item->Section, Item->Key, Text, IniPath)) {
            Written++;
            Item->Started = Item->Switch ? (float)(*Item->Switch != 0) : *Item->Value;
        } else Log("[live] save: could not write %s=%s under [%s] (error %lu)", Item->Key, Text, Item->Section, GetLastError());
    }
    Log("[live] saved %d of %d live settings into RiotFix.ini", Written, ItemCount);
    return Written;
}

void RiotLiveReset(int Index) {
    if (Index < 0 || Index >= ItemCount) return;
    if (Items[Index].Switch) *Items[Index].Switch = Items[Index].Started != 0.0f;
    else *Items[Index].Value = Items[Index].Started;
}

/* ================================================================ Presets (0.6.62a) */
/* A preset is a small file in the Presets folder beside RiotFix.ini, with the same sections and keys as RiotFix.ini. Applying one writes each of its lines into
 * RiotFix.ini (a key it does not name is left as it is) and reads the live settings again. Its optional [Preset] section (Description=...) is only shown. */
enum { MostPresets = 16, PresetNameSize = 48, PresetNoteSize = 200 };
static char PresetNames[MostPresets][PresetNameSize];
static char PresetNotes[MostPresets][PresetNoteSize];
static int PresetTotal;
static DWORD PresetScanned;

static int PresetDirectory(char *Out, size_t Size) {
    if (!IniPath[0]) return 0;
    snprintf(Out, Size, "%s", IniPath);
    char *Slash = strrchr(Out, '\\');
    if (!Slash) return 0;
    Slash[1] = 0;
    strncat(Out, "Presets\\", Size - strlen(Out) - 1);
    return 1;
}

/* 0.6.66i: "Default", or a game's own ("TTB Default"), goes first in the list. */
static int PresetIsDefault(const char *Name) {
    const size_t Length = strlen(Name);
    return _stricmp(Name, "Default") == 0 || (Length > 8 && _stricmp(Name + Length - 8, " Default") == 0);
}

static int PresetOrder(const void *A, const void *B) {
    const char *X = (const char *)A, *Y = (const char *)B;
    const int DX = PresetIsDefault(X), DY = PresetIsDefault(Y);
    if (DX != DY) return DY - DX;   /* Default first */
    return _stricmp(X, Y);
}

static void PresetScan(void) {
    char Directory[MAX_PATH + 16], Pattern[MAX_PATH + 24];
    PresetTotal = 0;
    PresetScanned = GetTickCount();
    if (!PresetDirectory(Directory, sizeof Directory)) return;
    snprintf(Pattern, sizeof Pattern, "%s*.ini", Directory);
    WIN32_FIND_DATAA Found;
    HANDLE Find = FindFirstFileA(Pattern, &Found);
    if (Find == INVALID_HANDLE_VALUE) return;
    do {
        if (Found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (PresetTotal >= MostPresets) break;
        {   /* 0.6.66i: [Preset] Game=PIH or TTB keeps a preset to its own game; a preset with no Game is listed for both */
            char Path[MAX_PATH + 80], Wanted[16];
            snprintf(Path, sizeof Path, "%s%s", Directory, Found.cFileName);
            GetPrivateProfileStringA("Preset", "Game", "", Wanted, sizeof Wanted, Path);
            if (Wanted[0] && _stricmp(Wanted, CurrentGame == GameTTB ? "TTB" : "PIH") != 0) continue;
        }
        snprintf(PresetNames[PresetTotal], PresetNameSize, "%s", Found.cFileName);
        char *Dot = strrchr(PresetNames[PresetTotal], '.');
        if (Dot) *Dot = 0;
        PresetTotal++;
    } while (FindNextFileA(Find, &Found));
    FindClose(Find);
    qsort(PresetNames, (size_t)PresetTotal, PresetNameSize, PresetOrder);
    for (int Index = 0; Index < PresetTotal; Index++) {
        char File[MAX_PATH + 80];
        snprintf(File, sizeof File, "%s%s.ini", Directory, PresetNames[Index]);
        GetPrivateProfileStringA("Preset", "Description", "", PresetNotes[Index], PresetNoteSize, File);
    }
}

int RiotPresetCount(void) {
    if (PresetScanned == 0 || GetTickCount() - PresetScanned > 2000) PresetScan();
    return PresetTotal;
}
const char *RiotPresetName(int Index) { return Index >= 0 && Index < PresetTotal ? PresetNames[Index] : ""; }
const char *RiotPresetNote(int Index) { return Index >= 0 && Index < PresetTotal ? PresetNotes[Index] : ""; }

int RiotPresetApply(int Index, char *Report, size_t Size) {
    char Directory[MAX_PATH + 16], File[MAX_PATH + 80];
    if (Index < 0 || Index >= PresetTotal || !PresetDirectory(Directory, sizeof Directory)) { snprintf(Report, Size, "No such preset."); return 0; }
    snprintf(File, sizeof File, "%s%s.ini", Directory, PresetNames[Index]);
    static char Sections[4096], Lines[16384];
    if (GetPrivateProfileSectionNamesA(Sections, sizeof Sections, File) == 0) { snprintf(Report, Size, "%s.ini could not be read.", PresetNames[Index]); return 0; }
    BackUpOnce();
    int Written = 0, Live = 0, Failed = 0;
    for (const char *Section = Sections; *Section; Section += strlen(Section) + 1) {
        if (_stricmp(Section, "Preset") == 0) continue;
        GetPrivateProfileSectionA(Section, Lines, sizeof Lines, File);
        for (char *Line = Lines; *Line; Line += strlen(Line) + 1) {
            char *Equals = strchr(Line, '=');
            if (!Equals || Equals == Line) continue;
            char Key[96];
            const size_t Length = (size_t)(Equals - Line);
            if (Length >= sizeof Key) continue;
            memcpy(Key, Line, Length);
            Key[Length] = 0;
            if (WritePrivateProfileStringA(Section, Key, Equals + 1, IniPath)) Written++;
            else { Failed++; Log("[preset] could not write %s under [%s] (error %lu)", Key, Section, GetLastError()); }
            for (int Item = 0; Item < ItemCount; Item++)
                if (_stricmp(Items[Item].Section, Section) == 0 && _stricmp(Items[Item].Key, Key) == 0) { Live++; break; }
        }
    }
    RiotLiveReload();
    Log("[preset] %s applied: %d lines written into RiotFix.ini (%d live now), %d failed", PresetNames[Index], Written, Live, Failed);
    snprintf(Report, Size, "Preset %s: %d settings written into RiotFix.ini (a copy of the old file is RiotFix.ini.bak). %d are live now; restart the game for the others.%s",
             PresetNames[Index], Written, Live, Failed ? " Some lines could not be written; RiotFix.log says which." : "");
    return Failed == 0;
}
