/*
 * RiotLive - settings that can be changed while the game runs
 *
 * A module that reads a number from RiotFix.ini once and then uses it every frame in a plain variable can show that
 * variable here. The window (RiotGui) lists them as sliders, and "Reload RiotFix.ini" reads them from the file again.
 * Only the registered numbers are live: everything else in the file is still read when the game starts.
 *
 * Licence: MIT
 */
#ifndef RiotLiveHeader
#define RiotLiveHeader

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *Group;      /* the heading it is listed under: "Ambient occlusion" */
    const char *Name;       /* what the slider says: "Radius (metres)" */
    const char *Section;    /* where it is in RiotFix.ini: "AdvancedVideo" */
    const char *Key;        /* the key with its type letter: "fAmbientOcclusionRadius" */
    float *Value;           /* the variable the module uses */
    float Min, Max;         /* the range the module accepts (the slider's and the one a reloaded value is held to) */
    float Default;          /* what the module uses when the file has no line */
    float Started;          /* what the variable held when it was registered, that is, what the file gave at start-up */
    int *Switch;            /* not NULL for a switch (a check box, 0 or 1): then Value is NULL, and Min, Max and Default are 0, 1 and the default */
} RiotLiveItem;

/* Registers a variable. Call it after the module has read its value from the file. The name and the other text must live
 * as long as the program (string literals). At most 64 are kept. */
void RiotLiveRegister(const char *Group, const char *Name, const char *Section, const char *Key, float *Value, float Min, float Max, float Default);

/* A 0 or 1 setting, shown as a check box. Section and Key as above (the key with its letter, "iAmbientOcclusionView"). */
void RiotLiveRegisterSwitch(const char *Group, const char *Name, const char *Section, const char *Key, int *Value, int Default);

int RiotLiveCount(void);
const RiotLiveItem *RiotLiveAt(int Index);

/* Reads every registered number from RiotFix.ini again, held to its range. Returns how many the file had a line for. */
int RiotLiveReload(void);

/* Writes every registered setting, as it is now, into its line of RiotFix.ini (a line that is not there is added at the end of its
 * section; the other lines are left alone). The first save of a run keeps a copy of the file as RiotFix.ini.bak. What the file now
 * holds becomes what "Start" goes back to. Returns how many were written. */
int RiotLiveSave(void);

/* Puts one back to what it was at start-up. */
void RiotLiveReset(int Index);
/* Presets: files in the Presets folder beside RiotFix.ini (Default first, then by name). Apply writes the lines of the file into RiotFix.ini and reads the
 * live settings again; Report gets a sentence for the window. The list is looked at again every two seconds. */
int RiotPresetCount(void);
const char *RiotPresetName(int Index);
const char *RiotPresetNote(int Index);
int RiotPresetApply(int Index, char *Report, size_t Size);


#ifdef __cplusplus
}
#endif
#endif
