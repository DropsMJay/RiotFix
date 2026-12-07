/* RiotFix.ini as the launcher sees it: the settings, each with the comment written above it, and a way to
 * save the changed ones without touching one other byte of the file (every comment and every line the launcher
 * does not know stays as it is). */
#ifndef LauncherIni_h
#define LauncherIni_h

#include <windows.h>

typedef struct {
    char Section[32];       /* "Video" */
    char Key[64];           /* "iWidescreen": the type letter (i whole number, f number with a point, s text) and the name */
    int Line;               /* the setting's line in the file, counting from 0 */
    char *Loaded;           /* the value as the file has it */
    char *Value;            /* the value now; it differs from Loaded once it has been edited */
    char *Description;      /* the comment above the setting, laid out for reading (UTF-8, lines end in CR LF) */
} IniField;

typedef struct {
    char *Data;             /* the file, as read */
    struct IniLine *Lines;
    int LineCount;
    IniField *Fields;       /* in the order of the file */
    int FieldCount;
} IniFile;

/* Reads and parses the file. Returns 0 and fills Error when it cannot be read. */
int IniOpen(IniFile *Ini, const wchar_t *Path, wchar_t *Error, int ErrorRoom);
void IniClose(IniFile *Ini);

/* Replaces a setting's value (the text is copied). */
void IniSetValue(IniField *Field, const char *Value);
int IniIsChanged(const IniField *Field);
int IniChangedCount(const IniFile *Ini);

/* NULL when the value is acceptable for the setting's type letter, otherwise a short reason. */
const char *IniCheckValue(const IniField *Field);

/* Writes the file. The old file is kept as <path>.bak, and the new one is written beside it and put in its place
 * in one step, so a failure leaves the old file as it was. On success the file is read again, so the fields
 * hold what is now on disk. */
int IniSave(IniFile *Ini, const wchar_t *Path, wchar_t *Error, int ErrorRoom);

#endif
