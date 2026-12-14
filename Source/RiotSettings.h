/*
 * RiotSettings - the display settings the game keeps in the registry
 *
 * Compiled into every build, but only the parked GUI (Parked/Gui) calls it. Docs/SavedSettings.md has what is read in the game's code and what is not.
 *
 * Licence: MIT
 */
#ifndef RiotSettingsHeader
#define RiotSettingsHeader

/* 1 when the saved settings of the running game are known (The Suffering only for now). */
int RiotSettingsAvailable(void);

/* The saved display type and size, read from the registry (not from the game's memory, which may hold the choice of
 * this session). Returns 0 when there is nothing valid saved. Windowed is 1 for a window, 0 for full screen. */
int RiotSettingsReadDisplay(int *Windowed, int *Width, int *Height);

/* Changes only those three fields of the saved block and writes it back with the game's own key, value name, type
 * and size. The game uses it the next time it starts; the running game is not touched. Returns 1 when written. */
int RiotSettingsWriteDisplay(int Windowed, int Width, int Height);

/* Writes what the registry holds and what the game holds in memory to the log, labelled with When. */
void RiotSettingsLogState(const char *When);

/* The Anti-Aliasing choice of the configuration window, as the game holds it in memory (the index of its list, 0 = none),
 * or -1 when it is not known (The Ties That Bind has no addresses yet, or the block is unreadable). */
int RiotSettingsAntiAliasIndex(void);

/* The sizes the adapter the device was made on lists, without repeats, smallest first (at least 640x480). Returns
 * how many were put in the two arrays (at most Max). Device is the IDirect3DDevice9. */
int RiotSettingsListModes(void *Device, int *Widths, int *Heights, int Max);

#endif
