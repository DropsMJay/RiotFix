/* RiotFix.ini as the launcher sees it. See LauncherIni.h. */
#include "LauncherIni.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct IniLine {
    const char *Text;       /* inside Data; the line without its end-of-line */
    int Length;
    int EolLength;          /* 0 for the last line when the file does not end with a line break, 1 for LF, 2 for CR LF */
    char *Replacement;      /* the whole new text of the line, once its setting was changed and the file saved */
} IniLine;

/* ---- A growing piece of text ---- */

typedef struct { char *Text; int Length, Room; } Buffer;

static void Append(Buffer *Out, const char *Text, int Length) {
    if (Out->Length + Length + 1 > Out->Room) {
        Out->Room = (Out->Length + Length + 1) * 2;
        Out->Text = (char *)realloc(Out->Text, (size_t)Out->Room);
    }
    memcpy(Out->Text + Out->Length, Text, (size_t)Length);
    Out->Length += Length;
    Out->Text[Out->Length] = 0;
}

static int EndsWith(const Buffer *Out, const char *Tail) {
    int Length = (int)strlen(Tail);
    return Out->Length >= Length && memcmp(Out->Text + Out->Length - Length, Tail, (size_t)Length) == 0;
}

/* ---- Recognising lines ---- */

/* "iWidescreen=": a type letter, a capital, letters and digits, then '='. Returns the length of the name, or 0. */
static int KeyLength(const char *Text, int Length) {
    if (Length < 3 || (Text[0] != 'i' && Text[0] != 'f' && Text[0] != 's') || !isupper((unsigned char)Text[1])) return 0;
    int Index = 2;
    while (Index < Length && isalnum((unsigned char)Text[Index])) Index++;
    return Index < Length && Text[Index] == '=' ? Index : 0;
}

/* ";iWaterDumpKey=121": a setting that is switched off by a semicolon. It is not shown, and the comment above it
 * is its own, not the next setting's. */
static int IsDisabledSetting(const IniLine *Line) {
    if (Line->Length > 1 && Line->Text[0] == ';' && KeyLength(Line->Text + 1, Line->Length - 1) > 0) return 1;
    /* 0.6.62g: a text setting with no type letter (";FlashlightVolumetricFogColour=E0E8FF") is also one: a capital, letters and digits, then '=', straight after the semicolon.
     * Before, it was taken for a comment and was glued to the description of the setting under it. */
    if (Line->Length > 3 && Line->Text[0] == ';' && isupper((unsigned char)Line->Text[1])) {
        int Index = 2;
        while (Index < Line->Length && isalnum((unsigned char)Line->Text[Index])) Index++;
        return Index < Line->Length && Line->Text[Index] == '=';
    }
    return 0;
}

static int IsComment(const IniLine *Line) { return Line->Length > 0 && Line->Text[0] == ';' && !IsDisabledSetting(Line); }

/* ---- The description of a setting ---- */

/* The comment lines are wrapped by hand at about 120 columns, which would wrap a second time in the window. So the
 * lines of a paragraph are joined with a space, while a blank comment line ends a paragraph and an indented line
 * (the tables) keeps its own line. */
static char *BuildDescription(const IniLine *Lines, int First, int Last) {
    Buffer Out = { 0 };
    int AfterText = 0;
    for (int Index = First; Index <= Last; Index++) {
        const char *Body = Lines[Index].Text + 1;     /* after the semicolon */
        int Length = Lines[Index].Length - 1;
        if (Length > 0 && *Body == ' ') { Body++; Length--; }
        while (Length > 0 && (Body[Length - 1] == ' ' || Body[Length - 1] == '\t')) Length--;
        if (Length == 0) {
            if (Out.Length > 0 && !EndsWith(&Out, "\r\n\r\n")) {
                if (!EndsWith(&Out, "\r\n")) Append(&Out, "\r\n", 2);
                Append(&Out, "\r\n", 2);
            }
            AfterText = 0;
        } else if (*Body == ' ' || *Body == '\t') {
            if (Out.Length > 0 && !EndsWith(&Out, "\r\n")) Append(&Out, "\r\n", 2);
            Append(&Out, Body, Length);
            Append(&Out, "\r\n", 2);
            AfterText = 0;
        } else {
            if (AfterText) Append(&Out, " ", 1);
            Append(&Out, Body, Length);
            AfterText = 1;
        }
    }
    while (Out.Length > 0 && (Out.Text[Out.Length - 1] == '\r' || Out.Text[Out.Length - 1] == '\n')) Out.Text[--Out.Length] = 0;
    if (!Out.Text) return _strdup("");
    return Out.Text;
}

/* ---- Reading the file ---- */

static void Complain(wchar_t *Error, int Room, const wchar_t *Message, const wchar_t *Path) {
    _snwprintf(Error, Room, L"%ls\n%ls", Message, Path);
    Error[Room - 1] = 0;
}

static int ReadWholeFile(const wchar_t *Path, char **Data, DWORD *Size) {
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE) return 0;
    *Size = GetFileSize(File, NULL);
    *Data = (char *)malloc(*Size + 1);
    DWORD Done = 0;
    int Good = *Size != INVALID_FILE_SIZE && *Data && ReadFile(File, *Data, *Size, &Done, NULL) && Done == *Size;
    CloseHandle(File);
    if (!Good) { free(*Data); *Data = NULL; return 0; }
    (*Data)[*Size] = 0;
    return 1;
}

int IniOpen(IniFile *Ini, const wchar_t *Path, wchar_t *Error, int ErrorRoom) {
    memset(Ini, 0, sizeof *Ini);
    DWORD Size = 0;
    if (!ReadWholeFile(Path, &Ini->Data, &Size)) { Complain(Error, ErrorRoom, L"The settings file could not be read:", Path); return 0; }

    /* Split into lines. A line keeps pointing into the data, so unchanged lines are written back byte for byte. */
    int Count = 1;
    for (DWORD Index = 0; Index < Size; Index++) if (Ini->Data[Index] == '\n') Count++;
    Ini->Lines = (IniLine *)calloc((size_t)Count, sizeof(IniLine));
    Ini->Fields = (IniField *)calloc((size_t)Count, sizeof(IniField));
    const char *Start = Ini->Data;
    const char *End = Ini->Data + Size;
    while (Start <= End && Ini->LineCount < Count) {
        const char *Stop = Start;
        while (Stop < End && *Stop != '\n') Stop++;
        IniLine *Line = &Ini->Lines[Ini->LineCount++];
        Line->Text = Start;
        Line->Length = (int)(Stop - Start);
        if (Stop < End) {
            Line->EolLength = 1;
            if (Line->Length > 0 && Line->Text[Line->Length - 1] == '\r') { Line->Length--; Line->EolLength = 2; }
        }
        Start = Stop + 1;
    }

    /* Find the settings and give each its description. */
    char Section[32] = "";
    int PreviousSetting = -1;   /* the line of the setting just above, to share its comment with a setting that has none */
    for (int Index = 0; Index < Ini->LineCount; Index++) {
        const IniLine *Line = &Ini->Lines[Index];
        if (Line->Length > 2 && Line->Text[0] == '[') {
            int Close = 1;
            while (Close < Line->Length && Line->Text[Close] != ']') Close++;
            snprintf(Section, sizeof Section, "%.*s", Close - 1 < 31 ? Close - 1 : 31, Line->Text + 1);
            PreviousSetting = -1;
            continue;
        }
        int NameLength = KeyLength(Line->Text, Line->Length);
        if (!NameLength) continue;

        IniField *Field = &Ini->Fields[Ini->FieldCount++];
        snprintf(Field->Section, sizeof Field->Section, "%s", Section);
        snprintf(Field->Key, sizeof Field->Key, "%.*s", NameLength < 63 ? NameLength : 63, Line->Text);
        Field->Line = Index;
        int ValueLength = Line->Length - NameLength - 1;
        Field->Loaded = (char *)malloc((size_t)ValueLength + 1);
        memcpy(Field->Loaded, Line->Text + NameLength + 1, (size_t)ValueLength);
        Field->Loaded[ValueLength] = 0;
        Field->Value = _strdup(Field->Loaded);

        int First = Index;
        while (First > 0 && IsComment(&Ini->Lines[First - 1])) First--;
        if (First < Index) Field->Description = BuildDescription(Ini->Lines, First, Index - 1);
        else if (PreviousSetting == Index - 1) Field->Description = _strdup(Ini->Fields[Ini->FieldCount - 2].Description);
        if (!Field->Description) Field->Description = _strdup("");
        PreviousSetting = Index;
    }
    return 1;
}

void IniClose(IniFile *Ini) {
    for (int Index = 0; Index < Ini->FieldCount; Index++) {
        free(Ini->Fields[Index].Loaded);
        free(Ini->Fields[Index].Value);
        free(Ini->Fields[Index].Description);
    }
    for (int Index = 0; Index < Ini->LineCount; Index++) free(Ini->Lines[Index].Replacement);
    free(Ini->Fields);
    free(Ini->Lines);
    free(Ini->Data);
    memset(Ini, 0, sizeof *Ini);
}

/* ---- Editing ---- */

void IniSetValue(IniField *Field, const char *Value) {
    free(Field->Value);
    Field->Value = _strdup(Value);
}

int IniIsChanged(const IniField *Field) { return strcmp(Field->Value, Field->Loaded) != 0; }

int IniChangedCount(const IniFile *Ini) {
    int Count = 0;
    for (int Index = 0; Index < Ini->FieldCount; Index++) Count += IniIsChanged(&Ini->Fields[Index]);
    return Count;
}

const char *IniCheckValue(const IniField *Field) {
    const char *Text = Field->Value;
    char Type = Field->Key[0];
    if (Type == 's') return NULL;
    if (!*Text) return "a value is needed";
    char *Stop = NULL;
    if (Type == 'i') {
        strtol(Text, &Stop, 0);            /* base 0: 0x3E9 is accepted as the game accepts it */
        return *Stop ? "a whole number is needed" : NULL;
    }
    for (const char *Letter = Text; *Letter; Letter++)
        if (!strchr("0123456789+-.eE", *Letter)) return "a number is needed (with a point, like 1.5)";
    strtod(Text, &Stop);
    return *Stop ? "a number is needed (with a point, like 1.5)" : NULL;
}

/* ---- Saving ---- */

static void Fail(wchar_t *Error, int Room, const wchar_t *What) {
    DWORD Code = GetLastError();
    wchar_t Reason[256] = L"";
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Code, 0, Reason, 256, NULL);
    for (int Length = (int)wcslen(Reason); Length > 0 && (Reason[Length - 1] == L'\r' || Reason[Length - 1] == L'\n' || Reason[Length - 1] == L' '); ) Reason[--Length] = 0;
    _snwprintf(Error, Room, L"%ls\n%ls", What, Reason);
    Error[Room - 1] = 0;
}

int IniSave(IniFile *Ini, const wchar_t *Path, wchar_t *Error, int ErrorRoom) {
    /* The new text of every changed setting's line. */
    for (int Index = 0; Index < Ini->FieldCount; Index++) {
        IniField *Field = &Ini->Fields[Index];
        if (!IniIsChanged(Field)) continue;
        IniLine *Line = &Ini->Lines[Field->Line];
        free(Line->Replacement);
        size_t Room = strlen(Field->Key) + strlen(Field->Value) + 2;
        Line->Replacement = (char *)malloc(Room);
        snprintf(Line->Replacement, Room, "%s=%s", Field->Key, Field->Value);
    }

    Buffer Out = { 0 };
    for (int Index = 0; Index < Ini->LineCount; Index++) {
        const IniLine *Line = &Ini->Lines[Index];
        if (Line->Replacement) Append(&Out, Line->Replacement, (int)strlen(Line->Replacement));
        else Append(&Out, Line->Text, Line->Length);
        if (Line->EolLength == 2) Append(&Out, "\r\n", 2);
        else if (Line->EolLength == 1) Append(&Out, "\n", 1);
    }

    wchar_t Temporary[MAX_PATH + 8], Backup[MAX_PATH + 8];
    _snwprintf(Temporary, MAX_PATH + 8, L"%ls.tmp", Path);
    _snwprintf(Backup, MAX_PATH + 8, L"%ls.bak", Path);
    HANDLE File = CreateFileW(Temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE) { Fail(Error, ErrorRoom, L"The settings could not be saved (the new file could not be made):"); free(Out.Text); return 0; }
    DWORD Done = 0;
    int Written = (Out.Length == 0 || WriteFile(File, Out.Text, (DWORD)Out.Length, &Done, NULL)) && Done == (DWORD)Out.Length && FlushFileBuffers(File);
    CloseHandle(File);
    free(Out.Text);
    if (!Written) { Fail(Error, ErrorRoom, L"The settings could not be saved (the new file could not be written):"); DeleteFileW(Temporary); return 0; }

    if (!CopyFileW(Path, Backup, FALSE)) { Fail(Error, ErrorRoom, L"The settings could not be saved (the old file could not be copied to .bak):"); DeleteFileW(Temporary); return 0; }
    if (!MoveFileExW(Temporary, Path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        Fail(Error, ErrorRoom, L"The settings could not be saved (the file could not be replaced):");
        DeleteFileW(Temporary);
        return 0;
    }

    /* The file on disk is the new one: read it again, so that what is shown is what is there. */
    IniClose(Ini);
    return IniOpen(Ini, Path, Error, ErrorRoom);
}
