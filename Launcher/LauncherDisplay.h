/* The screen size and the windowed/full-screen choice the game keeps in the registry, and the sizes the screen
 * offers. Only The Suffering: for Ties That Bind the place of the values is a guess (Docs/SavedSettings.md), so it is
 * not touched. Nothing here touches RiotFix.ini. */
#ifndef LauncherDisplay_h
#define LauncherDisplay_h

#include "LauncherGame.h"

typedef struct {
    int Width, Height, Windowed;
} DisplayValues;

/* Reads what the game has saved. Returns 0 when the game is not The Suffering or when there is no saved value the
 * game itself would accept (the same tests as the game's: binary, 388 bytes, version 0x105). */
int DisplayRead(GameId Game, DisplayValues *Values);

/* Writes the size and the windowed bit and nothing else of the saved value. The first time, the whole value is kept
 * in SettingsDX105.bak in the game's folder (an existing copy is the original and is not replaced). */
int DisplayWrite(const GameInfo *Game, const DisplayValues *Values, wchar_t *Error, int ErrorRoom);

/* The sizes (640 x 480 and up) the screen lists, each once, smallest first. Returns how many. */
int DisplayListSizes(int *Widths, int *Heights, int Max);

#endif
