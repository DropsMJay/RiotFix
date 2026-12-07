/* The game the launcher sits beside: which one it is, whether RiotFix is installed next to it, how much memory
 * its executable may address, and starting it. Nothing here touches the settings file. */
#ifndef LauncherGame_h
#define LauncherGame_h

#include <windows.h>

typedef enum { GameNone, GamePIH, GameTTB } GameId;   /* PIH = The Suffering, TTB = Ties That Bind */

typedef struct {
    GameId Id;
    const wchar_t *Title;               /* "The Suffering" and so on; "no game found" for GameNone */
    wchar_t Folder[MAX_PATH];           /* the folder the launcher is in, without a trailing backslash */
    wchar_t ExePath[MAX_PATH];          /* the game's executable, as found; empty for GameNone */
    wchar_t IniPath[MAX_PATH];          /* RiotFix.ini in that folder (it may not exist yet) */
    wchar_t TemplatePath[MAX_PATH];     /* the recommended ini for this game (RiotFix.PIH.ini / RiotFix.TTB.ini) */
} GameInfo;

/* Looks in the launcher's own folder for SufferingTTB.exe, then Suffering.exe. */
void GameFind(GameInfo *Game);

/* Is RiotFix installed? Fills Text with one line saying what was found, and returns 1 when the game would load
 * it. SDL3.dll is mentioned only when it is missing, because only the controller needs it. */
int GameCheckInstall(const GameInfo *Game, wchar_t *Text, int Room);

/* ---- Address space (the Large Address Aware flag of the executable) ---- */

typedef enum { AddressUnknown, Address2GB, Address4GB } AddressSpace;

/* Reads the flag from the executable's header. On failure returns AddressUnknown and puts the reason in Error. */
AddressSpace GameReadAddressSpace(const GameInfo *Game, wchar_t *Error, int ErrorRoom);

/* Turns the flag on or off: a copy of the executable is kept as <exe>.orig first (unless one is already there,
 * which is the original and must not be replaced), then the two bytes of the header are written in place. */
int GameWriteAddressSpace(const GameInfo *Game, AddressSpace Wanted, int *BackupMade, wchar_t *Error, int ErrorRoom);

/* 1 on 64-bit Windows, where the flag really gives a 32-bit game 4 GB; 0 on 32-bit Windows. */
int GameWindowsIs64Bit(void);

/* Starts the game in its own folder. Returns 0 and fills Error when Windows refuses. */
int GameLaunch(const GameInfo *Game, wchar_t *Error, int ErrorRoom);

/* The text of a Windows error code, without the line break it comes with. */
void GameErrorText(DWORD Code, wchar_t *Out, int Room);

#endif
