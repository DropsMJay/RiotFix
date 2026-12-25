/* RiotFix Launcher: edits RiotFix.ini, checks how much memory the game's executable may use, and starts the game.
 *
 * It is one window with a tree of categories on the left (Graphics / Shadows, Graphics / Bloom, Audio, ...) and the settings of the chosen one on
 * the right; a folder lists everything in the folders under it. Which category a setting is in is decided in LauncherOptions.c. The settings, their descriptions and their
 * types are read from the file itself (LauncherIni.c), so a setting added to RiotFix.ini appears here without any
 * change to this program; only the settings that are a switch or a list are named in LauncherOptions.c. The game
 * and its executable are in LauncherGame.c.
 *
 * Put RiotFixLauncher.exe in the game's folder, beside Suffering.exe or SufferingTTB.exe and RiotFix.ini. */
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include <vssym32.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "LauncherDisplay.h"
#include "LauncherGame.h"
#include "LauncherIni.h"
#include "LauncherOptions.h"

/* ---- The state of the program ---- */

#ifndef LVN_ENDSCROLL
#define LVN_ENDSCROLL (LVN_FIRST - 82)     /* sent by version 6 of the list view when it has finished scrolling */
#endif

enum { TreeWidth = 170 };   /* the width of the category tree at 96 dpi; the list takes the rest of the 736 */

enum {
    IdStatus = 100, IdInstall, IdTree, IdList,
    IdLabel, IdCheck, IdComboList, IdEdit, IdUndo, IdProblem, IdSwatch, IdPick, IdResLabel, IdRes, IdWindowed,
    IdSearchLabel, IdSearch, IdDescription, IdMemoryText, IdMemoryButton, IdSave, IdSavePlay, IdClose,
    IdPresetLabel, IdPresetCombo, IdPresetApply,
};

static HINSTANCE Instance;
static HWND Window, Tree, List, Check, ComboList, Edit, UndoButton, Problem, Description, Swatch, PickButton;
static HWND SearchBox;                              /* the search box: while it holds text, the list shows the settings of every tab that match it */
static char SearchText[64];                         /* what it holds, in UTF-8 */
static HWND ResLabel, ResCombo, WindowedCheck;     /* the size and the windowed choice the game keeps in the registry (The Suffering only) */
static DisplayValues Display, DisplayLoaded;       /* what the boxes hold, and what the registry held when it was read */
static const wchar_t *DisplayNote = L"";            /* why the boxes are not there, said on the Video tab */
static int DisplayShown;                           /* 1 when the game's saved size could be read and the boxes are in use */
static int SizeWidth[96], SizeHeight[96], SizeCount;
static HBRUSH SwatchBrush;              /* the colour the swatch beside a colour setting shows */
static COLORREF CustomColors[16];       /* the colour dialog's own palette of saved colours */
static HWND MemoryText, MemoryButton, SaveButton, SavePlayButton;
static HWND PresetCombo, PresetButton;              /* 0.6.62b: the presets (files of the Presets folder beside RiotFix.ini) */
static wchar_t PresetNames[16][48], PresetNotes[16][200];
static int PresetCount;
static HFONT NormalFont, FixedFont;
static int Dpi = 96;

static GameInfo Game;
static IniFile Ini;
static int IniIsOpen;
static AddressSpace Space = AddressUnknown;

static char SectionNames[48][40];       /* the tree's items: the category paths that have settings in them, and the folders above them */
static HTREEITEM SectionItems[48];
static int SectionCount, CurrentSection = -1, TreeSyncing;   /* TreeSyncing: the program is choosing the item, not the person */
static int Shown[512];                  /* the fields of the tab that is open, as indexes into Ini.Fields */
static int ShownCount;
static int Selected = -1;               /* index into Ini.Fields of the setting being edited, or -1 */
static int PlainFor = -1;               /* the setting whose list of suggestions was left for a box ("Other value..."), while it stays selected */
static int Updating;                    /* 1 while the program itself sets a control, so that its change is not taken for the user's */

/* Writes text into Out, cut short rather than overrun, and always ended. */
static void Format(wchar_t *Out, int Room, const wchar_t *Pattern, ...) {
    va_list Arguments;
    va_start(Arguments, Pattern);
    _vsnwprintf(Out, (size_t)Room, Pattern, Arguments);
    va_end(Arguments);
    Out[Room - 1] = 0;
}

static int ScreenDpi(void) {
    HDC Screen = GetDC(NULL);
    int Result = GetDeviceCaps(Screen, LOGPIXELSX);
    ReleaseDC(NULL, Screen);
    return Result;
}

static int Scale(int Value) { return MulDiv(Value, Dpi, 96); }

/* ---- Text: the settings file is UTF-8, the windows are UTF-16 ---- */

static void ToWide(const char *Text, wchar_t *Out, int Room) {
    if (!MultiByteToWideChar(CP_UTF8, 0, Text, -1, Out, Room)) Out[0] = 0;
    Out[Room - 1] = 0;
}

static void ToUtf8(const wchar_t *Text, char *Out, int Room) {
    if (!WideCharToMultiByte(CP_UTF8, 0, Text, -1, Out, Room, NULL, NULL)) Out[0] = 0;
    Out[Room - 1] = 0;
}

static void Say(UINT Icon, const wchar_t *Message) { MessageBoxW(Window, Message, L"RiotFix Launcher", MB_OK | Icon); }

/* ---- The window's controls ---- */

static HWND Make(const wchar_t *Class, const wchar_t *Text, DWORD Style, DWORD ExStyle, int X, int Y, int Width, int Height, int Id) {
    HWND Control = CreateWindowExW(ExStyle, Class, Text, WS_CHILD | WS_VISIBLE | Style, Scale(X), Scale(Y), Scale(Width), Scale(Height),
                                   Window, (HMENU)(INT_PTR)Id, Instance, NULL);
    SendMessageW(Control, WM_SETFONT, (WPARAM)NormalFont, TRUE);
    return Control;
}

static void CreateFonts(void) {
    NONCLIENTMETRICSW Metrics = { .cbSize = sizeof Metrics };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof Metrics, &Metrics, 0);
    NormalFont = CreateFontIndirectW(&Metrics.lfMessageFont);
    /* The descriptions hold tables that line up in a fixed-width font. */
    FixedFont = CreateFontW(-MulDiv(9, Dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
}

/* The window is laid out for 96 dpi, 760 x 640 pixels of client area, and scaled by Scale(). */
static void CreateControls(void) {
    Make(L"STATIC", L"", SS_LEFT, 0, 12, 10, 500, 18, IdStatus);
    Make(L"STATIC", L"", SS_LEFT, 0, 12, 28, 500, 18, IdInstall);
    Make(L"STATIC", L"Search:", SS_LEFT, 0, 530, 17, 50, 18, IdSearchLabel);
    SearchBox = Make(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 584, 14, 164, 24, IdSearch);
    SendMessageW(SearchBox, EM_SETCUEBANNER, TRUE, (LPARAM)L"name or word...");
    SendMessageW(SearchBox, EM_SETLIMITTEXT, 40, 0);

    Tree = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS | TVS_SHOWSELALWAYS,
                           Scale(12), Scale(52), Scale(TreeWidth), Scale(300), Window, (HMENU)(INT_PTR)IdTree, Instance, NULL);
    SendMessageW(Tree, WM_SETFONT, (WPARAM)NormalFont, TRUE);
    /* The list is to the right of the tree (see PlaceList). */
    List = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                           Scale(12 + TreeWidth + 6), Scale(52), Scale(736 - TreeWidth - 6), Scale(300), Window, (HMENU)(INT_PTR)IdList, Instance, NULL);
    SendMessageW(List, WM_SETFONT, (WPARAM)NormalFont, TRUE);
    ListView_SetExtendedListViewStyle(List, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    LVCOLUMNW Column = { .mask = LVCF_TEXT | LVCF_WIDTH };
    Column.pszText = L"Setting";
    Column.cx = Scale(280);
    ListView_InsertColumn(List, 0, &Column);
    Column.pszText = L"Value";
    Column.cx = Scale(236);
    ListView_InsertColumn(List, 1, &Column);

    Make(L"STATIC", L"Value:", SS_LEFT, 0, 12, 364, 50, 20, IdLabel);
    Check = Make(L"BUTTON", L"On", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 66, 360, 360, 24, IdCheck);
    ComboList = Make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, 66, 360, 360, 240, IdComboList);
    Edit = Make(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 66, 360, 360, 24, IdEdit);
    UndoButton = Make(L"BUTTON", L"Undo", BS_PUSHBUTTON | WS_TABSTOP, 0, 436, 360, 80, 26, IdUndo);
    /* Made after the tabs and the list, so that they are above them. PlaceList puts them on the Video tab. */
    ResLabel = Make(L"STATIC", L"Resolution:", SS_LEFT, 0, 0, 0, 70, 18, IdResLabel);
    ResCombo = Make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, 0, 0, 128, 240, IdRes);
    WindowedCheck = Make(L"BUTTON", L"Windowed", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 0, 0, 104, 22, IdWindowed);
    ShowWindow(ResLabel, SW_HIDE); ShowWindow(ResCombo, SW_HIDE); ShowWindow(WindowedCheck, SW_HIDE);
    Swatch = Make(L"STATIC", L"", SS_LEFT | SS_SUNKEN, 0, 272, 360, 28, 24, IdSwatch);
    PickButton = Make(L"BUTTON", L"Choose colour...", BS_PUSHBUTTON | WS_TABSTOP, 0, 306, 360, 120, 26, IdPick);
    Problem = Make(L"STATIC", L"", SS_LEFT, 0, 526, 364, 222, 20, IdProblem);

    Description = Make(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 12, 396, 736, 138, IdDescription);
    SendMessageW(Description, WM_SETFONT, (WPARAM)FixedFont, TRUE);

    MemoryText = Make(L"STATIC", L"", SS_LEFT, 0, 12, 546, 556, 38, IdMemoryText);
    MemoryButton = Make(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, 580, 544, 168, 28, IdMemoryButton);

    Make(L"STATIC", L"Preset:", SS_LEFT, 0, 12, 606, 50, 18, IdPresetLabel);
    PresetCombo = Make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, 66, 602, 196, 240, IdPresetCombo);
    PresetButton = Make(L"BUTTON", L"Apply", BS_PUSHBUTTON | WS_TABSTOP, 0, 270, 598, 90, 30, IdPresetApply);
    SaveButton = Make(L"BUTTON", L"Save", BS_PUSHBUTTON | WS_TABSTOP, 0, 400, 598, 110, 30, IdSave);
    SavePlayButton = Make(L"BUTTON", L"Save and play", BS_PUSHBUTTON | WS_TABSTOP, 0, 518, 598, 116, 30, IdSavePlay);
    Make(L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, 0, 642, 598, 106, 30, IdClose);
}

/* ---- The settings: tabs and list ---- */

/* The list is to the right of the tree, both 300 high (at 96 dpi). */
static void PlaceList(void) {
    const int Left = Scale(12 + TreeWidth + 6), Top = Scale(52), Width = Scale(736 - TreeWidth - 6), Height = Scale(300);
    MoveWindow(Tree, Scale(12), Top, Scale(TreeWidth), Height, TRUE);
    /* On the Video category the resolution and the windowed box (the game's own saved settings, not part of RiotFix.ini) sit above the list. */
    const int Found = SearchText[0] != 0;   /* a search is not in one category: the resolution boxes stay out of its list */
    const int OnVideo = !Found && DisplayShown && CurrentSection >= 0 && CurrentSection < SectionCount && strcmp(SectionNames[CurrentSection], "Video") == 0;
    const int NoteHere = !Found && !DisplayShown && *DisplayNote && CurrentSection >= 0 && CurrentSection < SectionCount && strcmp(SectionNames[CurrentSection], "Video") == 0;
    const int Band = OnVideo || NoteHere ? Scale(34) : 0;
    if (NoteHere) {
        SetWindowTextW(ResLabel, DisplayNote);
        SetWindowPos(ResLabel, HWND_TOP, Left + Scale(4), Top + Scale(5), Width - Scale(8), Scale(18), SWP_SHOWWINDOW);
        ShowWindow(ResCombo, SW_HIDE); ShowWindow(WindowedCheck, SW_HIDE);
    } else if (OnVideo) {
        SetWindowTextW(ResLabel, L"Resolution:");
        SetWindowPos(ResLabel, HWND_TOP, Left + Scale(4), Top + Scale(5), Scale(76), Scale(18), SWP_SHOWWINDOW);
        SetWindowPos(ResCombo, HWND_TOP, Left + Scale(84), Top, Scale(140), Scale(240), SWP_SHOWWINDOW);
        SetWindowPos(WindowedCheck, HWND_TOP, Left + Scale(240), Top + Scale(2), Scale(110), Scale(22), SWP_SHOWWINDOW);
    } else {
        ShowWindow(ResLabel, SW_HIDE); ShowWindow(ResCombo, SW_HIDE); ShowWindow(WindowedCheck, SW_HIDE);
    }
    MoveWindow(List, Left, Top + Band, Width, Height - Band, TRUE);
}

/* The category a setting is in (a path). */
static const char *TabOf(const IniField *Field) { return OptionTab(Field->Key, Field->Section); }

/* "AdvancedVideo" is shown as "Advanced Video". */
static void TabLabel(const char *Section, wchar_t *Out, int Room) {
    int Length = 0;
    for (int Index = 0; Section[Index] && Length < Room - 2; Index++) {
        if (Index > 0 && Section[Index] >= 'A' && Section[Index] <= 'Z' && Section[Index - 1] >= 'a' && Section[Index - 1] <= 'z') Out[Length++] = L' ';
        Out[Length++] = (wchar_t)(unsigned char)Section[Index];
    }
    Out[Length] = 0;
}

/* Whether the category Path is the one named by Node or lies in it (a folder holds the categories under it). */
static int InSection(const char *Path, const char *Node) {
    const size_t Length = strlen(Node);
    return strncmp(Path, Node, Length) == 0 && (Path[Length] == 0 || Path[Length] == '/');
}

/* The item of the path, made (with the folders above it) when it is not there yet. */
static int AddSection(const char *Path) {
    for (int Index = 0; Index < SectionCount; Index++) if (strcmp(SectionNames[Index], Path) == 0) return Index;
    if (SectionCount >= 48 || strlen(Path) >= sizeof SectionNames[0]) return -1;
    HTREEITEM Parent = TVI_ROOT;
    const char *Slash = strrchr(Path, '/');
    if (Slash) {
        char Above[40];
        snprintf(Above, sizeof Above, "%.*s", (int)(Slash - Path), Path);
        const int Up = AddSection(Above);
        if (Up < 0) return -1;
        Parent = SectionItems[Up];
    }
    const int Index = SectionCount;
    snprintf(SectionNames[Index], sizeof SectionNames[0], "%s", Path);
    wchar_t Label[64];
    TabLabel(Slash ? Slash + 1 : Path, Label, 64);
    TVINSERTSTRUCTW Insert = { .hParent = Parent, .hInsertAfter = TVI_LAST };
    Insert.item.mask = TVIF_TEXT | TVIF_PARAM;
    Insert.item.pszText = Label;
    Insert.item.lParam = Index;
    SectionItems[Index] = (HTREEITEM)SendMessageW(Tree, TVM_INSERTITEMW, 0, (LPARAM)&Insert);
    SectionCount++;
    return Index;
}

/* 0.6.70r: the folders under Graphics are listed in alphabetical order, all made where the first of them would have been. */
static int ComparePaths(const void *A, const void *B) { return _stricmp(*(const char *const *)A, *(const char *const *)B); }

static void AddGraphicsSections(void) {
    const char *Paths[48];
    int PathCount = 0;
    for (int Index = 0; Index < Ini.FieldCount; Index++) {
        const char *Path = TabOf(&Ini.Fields[Index]);
        if (!InSection(Path, "Graphics") || OptionSectionHidden(Path) || OptionHidden(Ini.Fields[Index].Key, Game.Id)) continue;
        int Known = 0;
        for (int Each = 0; Each < PathCount; Each++) if (strcmp(Paths[Each], Path) == 0) Known = 1;
        if (!Known && PathCount < 48) Paths[PathCount++] = Path;
    }
    qsort(Paths, (size_t)PathCount, sizeof Paths[0], ComparePaths);
    for (int Each = 0; Each < PathCount; Each++) AddSection(Paths[Each]);
}

static void BuildTabs(void) {
    SectionCount = 0;
    TreeSyncing = 1;
    TreeView_DeleteAllItems(Tree);
    int GraphicsAdded = 0;
    for (int Index = 0; Index < Ini.FieldCount; Index++) {
        const char *Path = TabOf(&Ini.Fields[Index]);
        if (OptionSectionHidden(Path) || OptionHidden(Ini.Fields[Index].Key, Game.Id)) continue;
        if (InSection(Path, "Graphics")) { if (!GraphicsAdded) AddGraphicsSections(); GraphicsAdded = 1; continue; }
        AddSection(Path);
    }
    for (int Index = 0; Index < SectionCount; Index++) TreeView_Expand(Tree, SectionItems[Index], TVE_EXPAND);
    TreeSyncing = 0;
    PlaceList();
}

/* The row: the setting, marked with * once it differs from the file and ! when its value is not acceptable. The value
 * cell of a switch has no text: its check box is drawn over it (see DrawSwitch). */
static int IsSwitchRow(int Row) {
    const IniField *Field = &Ini.Fields[Shown[Row]];
    return OptionEditorFor(Field->Key, Field->Value, Game.Id).Kind == EditSwitch;
}

static void SetRow(int Row) {
    IniField *Field = &Ini.Fields[Shown[Row]];
    wchar_t Name[96], Value[512];
    const char *Friendly = OptionName(Field->Key);
    wchar_t Title[80];
    ToWide(Friendly ? Friendly + (Friendly[0] == '_') : Field->Key, Title, 80);   /* 0.6.70ap: a leading "_" only sorts the setting first, it is not shown */
    Format(Name, 96, L"%ls%ls", Title, IniCheckValue(Field) ? L"  !" : IniIsChanged(Field) ? L"  *" : L"");
    OptionEditor Editor = OptionEditorFor(Field->Key, Field->Value, Game.Id);
    const char *Label = Field->Value;
    if (Editor.Kind == EditChoice)
        for (int Index = 0; Index < Editor.ChoiceCount; Index++)
            if (OptionValueIs(Field->Value, Editor.Choices[Index].Value) && Editor.Choices[Index].Label) Label = Editor.Choices[Index].Label;
    if (Editor.Kind == EditSwitch) Value[0] = 0;
    else ToWide(Label, Value, 512);
    ListView_SetItemText(List, Row, 0, Name);
    ListView_SetItemText(List, Row, 1, Value);
    ListView_RedrawItems(List, Row, Row);        /* the check box is not text, so a changed box would not repaint the row by itself */
}

/* Whether Text holds Word, letters in either case (the search is for plain English words, so ASCII is enough). */
static int HasWord(const char *Text, const char *Word) {
    for (; *Text; Text++) {
        int Same = 1;
        for (int Index = 0; Word[Index] && Same; Index++) {
            const int A = (unsigned char)Text[Index], B = (unsigned char)Word[Index];
            if (!A) return 0;
            if ((A >= 'A' && A <= 'Z' ? A + 32 : A) != (B >= 'A' && B <= 'Z' ? B + 32 : B)) Same = 0;
        }
        if (Same) return 1;
    }
    return 0;
}

/* A setting matches a search when its name, its key or its description holds the text. */
static int MatchesSearch(const IniField *Field) {
    const char *Friendly = OptionName(Field->Key);
    return (Friendly && HasWord(Friendly + (Friendly[0] == '_'), SearchText)) || HasWord(Field->Key, SearchText) || (Field->Description && HasWord(Field->Description, SearchText));
}

/* 0.6.70r: the settings of Graphics are listed by the name they show (letters in either case); the other pages keep the order of the file.
 * 0.6.70ap: a name that starts with "_" (the switch of a feature) sorts before every letter, and is shown without it. */
static int CompareShown(const void *A, const void *B) {
    const char *KeyA = Ini.Fields[*(const int *)A].Key, *KeyB = Ini.Fields[*(const int *)B].Key;
    const char *NameA = OptionName(KeyA), *NameB = OptionName(KeyB);
    return _stricmp(NameA ? NameA : KeyA, NameB ? NameB : KeyB);
}

static void FillList(int Section) {
    Updating = 1;
    ListView_DeleteAllItems(List);
    ShownCount = 0;
    for (int Index = 0; Index < Ini.FieldCount && ShownCount < 512; Index++) {
        const IniField *Field = &Ini.Fields[Index];
        if (OptionHidden(Field->Key, Game.Id)) continue;
        if (SearchText[0]) { if (!OptionSectionHidden(TabOf(Field)) && MatchesSearch(Field)) Shown[ShownCount++] = Index; }
        else if (Section >= 0 && Section < SectionCount && InSection(TabOf(Field), SectionNames[Section])) Shown[ShownCount++] = Index;
    }
    if (!SearchText[0] && Section >= 0 && Section < SectionCount && InSection(SectionNames[Section], "Graphics")) qsort(Shown, (size_t)ShownCount, sizeof Shown[0], CompareShown);
    for (int Row = 0; Row < ShownCount; Row++) {
        LVITEMW Item = { .mask = LVIF_TEXT };
        Item.iItem = Row;
        Item.pszText = L"";
        ListView_InsertItem(List, &Item);
        SetRow(Row);
    }
    Updating = 0;
}

static int DisplayChanged(void) {
    return DisplayShown && (Display.Width != DisplayLoaded.Width || Display.Height != DisplayLoaded.Height || Display.Windowed != DisplayLoaded.Windowed);
}

static void UpdateTitle(void) {
    wchar_t Title[200];
    Format(Title, 200, L"RiotFix Launcher - %ls%ls", Game.Title, (IniIsOpen && IniChangedCount(&Ini)) || DisplayChanged() ? L"  *" : L"");
    SetWindowTextW(Window, Title);
}

/* ---- The editor under the list ---- */

static void Hide(HWND Control) { ShowWindow(Control, SW_HIDE); }

static void ShowProblem(const IniField *Field) {
    const char *Reason = IniCheckValue(Field);
    wchar_t Text[128] = L"";
    if (Reason) ToWide(Reason, Text, 128);
    SetWindowTextW(Problem, Text);
}

/* A list of values is edited in the Value column itself: the drop-down is put over the cell of the selected row, and
 * follows the row when the list scrolls. It is hidden while the row is out of view or the setting has no list. */
static int ChoiceWanted;       /* 1 while the selected setting is edited with the drop-down */

static void PlaceChoice(void) {
    int Row = -1;
    for (int Index = 0; Index < ShownCount; Index++) if (Shown[Index] == Selected) Row = Index;
    if (!ChoiceWanted || Row < 0) { ShowWindow(ComboList, SW_HIDE); return; }

    RECT Cell = { 0 }, Client, HeaderBox;
    ListView_GetSubItemRect(List, Row, 1, LVIR_BOUNDS, &Cell);
    GetClientRect(List, &Client);
    GetWindowRect(ListView_GetHeader(List), &HeaderBox);
    int HeaderHeight = HeaderBox.bottom - HeaderBox.top;
    if (Cell.top < HeaderHeight || Cell.bottom > Client.bottom) { ShowWindow(ComboList, SW_HIDE); return; }   /* scrolled out of view */

    int Width = Cell.right - Cell.left - Scale(1);
    if (Width > Scale(280)) Width = Scale(280);
    MapWindowPoints(List, Window, (POINT *)&Cell, 2);
    /* The height given to a drop-down is that of its list; the closed box is as high as its font needs. */
    SetWindowPos(ComboList, HWND_TOP, Cell.left, Cell.top - Scale(2), Width, Scale(240), SWP_SHOWWINDOW);
}

static void ValueChanged(const char *Value);

/* A colour setting is a text setting whose name ends in Color or Colour, and whose value is RRGGBB in hexadecimal. */
static int IsColorSetting(const IniField *Field) {
    const size_t Length = strlen(Field->Key);
    if (Field->Key[0] != 's') return 0;
    return (Length > 5 && strcmp(Field->Key + Length - 5, "Color") == 0) || (Length > 6 && strcmp(Field->Key + Length - 6, "Colour") == 0);
}

static int ParseColor(const char *Text, COLORREF *Color) {
    if (strlen(Text) != 6) return 0;
    for (int Index = 0; Index < 6; Index++) if (!strchr("0123456789abcdefABCDEF", Text[Index])) return 0;
    const unsigned long Number = strtoul(Text, NULL, 16);
    *Color = RGB((Number >> 16) & 255, (Number >> 8) & 255, Number & 255);
    return 1;
}

/* The swatch shows the colour in the box; a value that is not a colour leaves it grey. */
static void ShowSwatch(const char *Text) {
    COLORREF Color;
    if (SwatchBrush) DeleteObject(SwatchBrush);
    SwatchBrush = CreateSolidBrush(ParseColor(Text, &Color) ? Color : GetSysColor(COLOR_BTNFACE));
    InvalidateRect(Swatch, NULL, TRUE);
}

static void PickColor(void) {
    if (Selected < 0) return;
    IniField *Field = &Ini.Fields[Selected];
    COLORREF Color = 0;
    ParseColor(Field->Value, &Color);
    CHOOSECOLORW Chooser = { .lStructSize = sizeof Chooser, .hwndOwner = Window, .rgbResult = Color, .lpCustColors = CustomColors, .Flags = CC_RGBINIT | CC_FULLOPEN };
    if (!ChooseColorW(&Chooser)) return;
    char Value[8];
    snprintf(Value, sizeof Value, "%02X%02X%02X", GetRValue(Chooser.rgbResult), GetGValue(Chooser.rgbResult), GetBValue(Chooser.rgbResult));
    ValueChanged(Value);
    Updating = 1;                                    /* the box shows the new value without taking it for a typed one */
    wchar_t Text[16];
    ToWide(Value, Text, 16);
    SetWindowTextW(Edit, Text);
    Updating = 0;
    ShowSwatch(Value);
}

static int IsShownColor(void) { return Selected >= 0 && IsColorSetting(&Ini.Fields[Selected]); }

static void ShowEditor(void) {
    Updating = 1;
    Hide(Check); Hide(Edit); Hide(Swatch); Hide(PickButton);
    ChoiceWanted = 0;
    SetWindowTextW(Problem, L"");
    if (Selected < 0) {
        SetWindowTextW(Description, L"");
        EnableWindow(UndoButton, FALSE);
        PlaceChoice();
        Updating = 0;
        return;
    }
    IniField *Field = &Ini.Fields[Selected];
    OptionEditor Editor = OptionEditorFor(Field->Key, Field->Value, Game.Id);
    wchar_t Text[512];
    ToWide(Field->Value, Text, 512);

    if (PlainFor != Selected) PlainFor = -1;
    int Found = 0;
    if (Editor.Kind == EditChoice) {
        /* A closed list cannot show a value that is not in it, so such a value (a rate the screen does not offer, say) gets a plain box.
         * A list of suggestions shows it as its own entry, and a row that left the list for a box keeps the box. */
        for (int Index = 0; Index < Editor.ChoiceCount; Index++) if (OptionValueIs(Field->Value, Editor.Choices[Index].Value)) Found = 1;
        if ((!Found && !Editor.Open) || PlainFor == Selected) Editor.Kind = EditPlain;
    }
    if (Editor.Kind == EditSwitch) {
        ShowWindow(Check, SW_SHOW);
        SendMessageW(Check, BM_SETCHECK, strcmp(Field->Value, "1") == 0 ? BST_CHECKED : BST_UNCHECKED, 0);
    } else if (Editor.Kind == EditChoice) {
        SendMessageW(ComboList, CB_RESETCONTENT, 0, 0);
        int Current = CB_ERR;
        for (int Index = 0; Index < Editor.ChoiceCount; Index++) {
            wchar_t Item[128];
            ToWide(Editor.Choices[Index].Label ? Editor.Choices[Index].Label : Editor.Choices[Index].Value, Item, 128);
            SendMessageW(ComboList, CB_ADDSTRING, 0, (LPARAM)Item);
            if (OptionValueIs(Field->Value, Editor.Choices[Index].Value)) Current = Index;
        }
        if (Editor.Open) {
            if (!Found) {                                   /* the value in the file, which is none of the suggestions */
                wchar_t Item[128];
                Format(Item, 128, L"%ls  (current)", Text);
                Current = (int)SendMessageW(ComboList, CB_ADDSTRING, 0, (LPARAM)Item);
            }
            SendMessageW(ComboList, CB_ADDSTRING, 0, (LPARAM)L"Other value...");
        }
        SendMessageW(ComboList, CB_SETCURSEL, (WPARAM)Current, 0);
        ChoiceWanted = 1;
    } else {
        const int Colour = IsColorSetting(Field);
        RECT Box;
        GetWindowRect(Edit, &Box);
        MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
        SetWindowPos(Edit, NULL, 0, 0, Colour ? Scale(196) : Scale(360), Box.bottom - Box.top, SWP_NOMOVE | SWP_NOZORDER);
        ShowWindow(Edit, SW_SHOW);
        SetWindowTextW(Edit, Text);
        if (Colour) { ShowWindow(Swatch, SW_SHOW); ShowWindow(PickButton, SW_SHOW); ShowSwatch(Field->Value); }
    }

    /* The description starts with the setting's own name, as the file has it: it is what a log, the file and the docs call it. */
    wchar_t Heading[128];
    Format(Heading, 128, L"%hs  [%hs]\r\n\r\n", Field->Key, Field->Section);
    int Length = MultiByteToWideChar(CP_UTF8, 0, Field->Description, -1, NULL, 0);
    wchar_t *Wide = (wchar_t *)malloc((size_t)(Length + 140) * sizeof(wchar_t));
    if (Wide) {
        wcscpy(Wide, Heading);
        ToWide(Field->Description, Wide + wcslen(Heading), Length + 1);
        SetWindowTextW(Description, Field->Description[0] ? Wide : L"(This setting has no comment in the file.)");
        free(Wide);
    }
    EnableWindow(UndoButton, IniIsChanged(Field));
    ShowProblem(Field);
    PlaceChoice();
    ShowWindow(GetDlgItem(Window, IdLabel), ChoiceWanted ? SW_HIDE : SW_SHOW);    /* the list in the Value column needs no label under it */
    Updating = 0;
}

/* "Flashlight Shadow Type" is the one choice for every shadow: the flashlight's edge (iFlashlightShadowFilter) and the blur of the game's
 * own shadows (fSoftShadows, which the list does not show). Sharp (0) turns the blur off; any other type turns it on at 2 when it was off,
 * and leaves a strength the file already has (a hand-set 4) alone. Undo puts the blur back as the file had it. */
static void LinkShadowType(const IniField *Chosen, int Undo) {
    if (_stricmp(Chosen->Key, "iFlashlightShadowFilter") != 0) return;
    IniField *Blur = NULL;
    for (int Index = 0; Index < Ini.FieldCount; Index++) if (_stricmp(Ini.Fields[Index].Key, "fSoftShadows") == 0) Blur = &Ini.Fields[Index];
    if (!Blur) return;
    if (Undo) IniSetValue(Blur, Blur->Loaded);
    else if (atoi(Chosen->Value) == 0) IniSetValue(Blur, "0");
    else if (atof(Blur->Value) <= 0.0) IniSetValue(Blur, "2");
}

/* The user changed the value of the selected setting. */
static void ValueChanged(const char *Value) {
    if (Updating || Selected < 0) return;
    IniField *Field = &Ini.Fields[Selected];
    IniSetValue(Field, Value);
    LinkShadowType(Field, 0);
    for (int Row = 0; Row < ShownCount; Row++) if (Shown[Row] == Selected) SetRow(Row);
    EnableWindow(UndoButton, IniIsChanged(Field));
    ShowProblem(Field);
    UpdateTitle();
}

static void ChoiceChosen(void) {
    if (Selected < 0 || Updating) return;
    IniField *Field = &Ini.Fields[Selected];
    OptionEditor Editor = OptionEditorFor(Field->Key, Field->Value, Game.Id);
    int Index = (int)SendMessageW(ComboList, CB_GETCURSEL, 0, 0);
    if (Index >= 0 && Index < Editor.ChoiceCount) { ValueChanged(Editor.Choices[Index].Value); return; }
    if (!Editor.Open) return;
    int Found = 0;
    for (int Each = 0; Each < Editor.ChoiceCount; Each++) if (OptionValueIs(Field->Value, Editor.Choices[Each].Value)) Found = 1;
    if (Index == Editor.ChoiceCount + (Found ? 0 : 1)) {   /* "Other value...": the row becomes a box, with the value it has now */
        PlainFor = Selected;
        ShowEditor();
        for (int Row = 0; Row < ShownCount; Row++) if (Shown[Row] == Selected) SetRow(Row);
        SetFocus(Edit);
    }
}

/* ---- The check boxes of the switches, in the Value column ---- */

/* A list view puts its own check boxes in the first column only, so the boxes of the Value column are drawn here, over
 * the empty cell, in the style of the system's own check boxes. */
static void CheckBoxRect(int Row, RECT *Box) {
    RECT Cell = { 0 };
    ListView_GetSubItemRect(List, Row, 1, LVIR_BOUNDS, &Cell);
    int Size = Scale(13);
    Box->left = Cell.left + Scale(6);
    Box->top = Cell.top + (Cell.bottom - Cell.top - Size) / 2;
    Box->right = Box->left + Size;
    Box->bottom = Box->top + Size;
}

static void DrawSwitch(HDC Context, int Row) {
    RECT Box;
    CheckBoxRect(Row, &Box);
    int On = strcmp(Ini.Fields[Shown[Row]].Value, "1") == 0;
    static HTHEME Theme;
    if (!Theme) Theme = OpenThemeData(List, L"BUTTON");
    if (Theme) DrawThemeBackground(Theme, Context, BP_CHECKBOX, On ? CBS_CHECKEDNORMAL : CBS_UNCHECKEDNORMAL, &Box, NULL);
    else DrawFrameControl(Context, &Box, DFC_BUTTON, DFCS_BUTTONCHECK | (On ? DFCS_CHECKED : 0));
}

static void ToggleSwitch(int Row) {
    if (Row < 0 || Row >= ShownCount || !IsSwitchRow(Row)) return;
    if (Selected != Shown[Row]) { Selected = Shown[Row]; ShowEditor(); }
    ValueChanged(strcmp(Ini.Fields[Shown[Row]].Value, "1") == 0 ? "0" : "1");
    ShowEditor();
}

/* The list's custom drawing: ask for a call after each Value cell of a switch is painted, and draw the box then. */
static LRESULT ListDrawing(NMLVCUSTOMDRAW *Draw) {
    switch (Draw->nmcd.dwDrawStage) {
    case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT: return CDRF_NOTIFYSUBITEMDRAW;
    case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
        return Draw->iSubItem == 1 && (int)Draw->nmcd.dwItemSpec < ShownCount && IsSwitchRow((int)Draw->nmcd.dwItemSpec) ? CDRF_NOTIFYPOSTPAINT : CDRF_DODEFAULT;
    case CDDS_ITEMPOSTPAINT | CDDS_SUBITEM:
        DrawSwitch(Draw->nmcd.hdc, (int)Draw->nmcd.dwItemSpec);
        return CDRF_DODEFAULT;
    }
    return CDRF_DODEFAULT;
}

/* A click on the box itself (not on the rest of the cell, which only selects the row). */
static void ListClicked(NMITEMACTIVATE *Click) {
    LVHITTESTINFO Hit = { 0 };
    Hit.pt = Click->ptAction;
    ListView_SubItemHitTest(List, &Hit);
    if (Hit.iItem < 0 || Hit.iSubItem != 1 || Hit.iItem >= ShownCount) return;
    if (ChoiceWanted && Shown[Hit.iItem] == Selected) {          /* a click on the cell of a list opens the list */
        PostMessageW(Window, WM_APP, 0, 0);      /* after the click is over, or the list would take the focus back and close it */
        return;
    }
    RECT Box;
    CheckBoxRect(Hit.iItem, &Box);
    InflateRect(&Box, Scale(3), Scale(3));
    if (PtInRect(&Box, Click->ptAction)) ToggleSwitch(Hit.iItem);
}

/* ---- Memory ---- */

static void UpdateMemory(void) {
    wchar_t Reason[300] = L"", Text[600];
    if (Game.Id == GameNone) {
        SetWindowTextW(MemoryText, L"No game found. Put this program in the game's folder, beside Suffering.exe or SufferingTTB.exe.");
        ShowWindow(MemoryButton, SW_HIDE);
        return;
    }
    Space = GameReadAddressSpace(&Game, Reason, 300);
    ShowWindow(MemoryButton, SW_SHOW);
    EnableWindow(MemoryButton, Space != AddressUnknown);
    int Windows64 = GameWindowsIs64Bit();
    if (Space == Address4GB) {
        Format(Text, 600, L"Memory: up to 4 GB. The executable has the Large Address Aware flag on%ls",
                  Windows64 ? L"." : L", but this is 32-bit Windows, where it helps only if Windows is set to give programs 3 GB.");
        SetWindowTextW(MemoryButton, L"Turn off 4 GB...");
    } else if (Space == Address2GB) {
        Format(Text, 600, L"Memory: 2 GB, the limit of a 32-bit program. The Large Address Aware flag is off%ls",
                  Windows64 ? L"; on 64-bit Windows, turning it on lets the game use up to 4 GB." : L" (and this is 32-bit Windows, which gives little more than 2 GB anyway).");
        SetWindowTextW(MemoryButton, L"Turn on 4 GB...");
    } else {
        Format(Text, 600, L"Memory: could not be read: %ls", Reason);
    }
    SetWindowTextW(MemoryText, Text);
}

static void ChangeMemory(void) {
    if (Space == AddressUnknown) return;
    AddressSpace Wanted = Space == Address4GB ? Address2GB : Address4GB;
    wchar_t Question[900];
    if (Wanted == Address4GB)
        Format(Question, 900, L"This sets the Large Address Aware flag in\n%ls\nso that the game can use up to 4 GB of memory on 64-bit Windows.\n\n"
                  L"It changes two bytes of the file's header. First, a copy of the executable is kept as the same name plus .orig "
                  L"(if that copy already exists, it is the original and is left alone). You can turn the flag off here at any time.\n\n"
                  L"Not every old game works well with it: if this one misbehaves, turn it off again.\n\nContinue?", Game.ExePath);
    else
        Format(Question, 900, L"This clears the Large Address Aware flag in\n%ls\nso the game goes back to 2 GB. Nothing else in the file is changed.\n\nContinue?", Game.ExePath);
    if (MessageBoxW(Window, Question, L"RiotFix Launcher", MB_YESNO | MB_ICONQUESTION) != IDYES) return;

    wchar_t Error[400] = L"";
    int BackupMade = 0;
    if (!GameWriteAddressSpace(&Game, Wanted, &BackupMade, Error, 400)) { Say(MB_ICONERROR, Error); UpdateMemory(); return; }
    UpdateMemory();
    if (BackupMade) Say(MB_ICONINFORMATION, L"Done. The original executable was kept as the same name plus .orig.");
}

/* ---- Saving and playing ---- */

static void SelectRow(int Row) {
    ListView_SetItemState(List, Row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

/* Empties the search box; the list is filled again by whoever asked. */
static void ClearSearch(void) {
    SearchText[0] = 0;
    Updating = 1;
    SetWindowTextW(SearchBox, L"");
    Updating = 0;
}

static void ShowTab(int Tab, int Row) {
    CurrentSection = Tab;
    if (Tab >= 0 && Tab < SectionCount) { TreeSyncing = 1; TreeView_SelectItem(Tree, SectionItems[Tab]); TreeSyncing = 0; }
    PlaceList();
    FillList(Tab);
    Selected = -1;
    ShowEditor();
    if (ShownCount > 0) SelectRow(Row < ShownCount ? Row : 0);
}

/* The settings were saved or read again, so every pointer into the old ones is gone. */
static void Rebuild(void) {
    char Path[40];
    snprintf(Path, sizeof Path, "%s", CurrentSection >= 0 && CurrentSection < SectionCount ? SectionNames[CurrentSection] : "");   /* the numbers may change; the path does not */
    int Row = ListView_GetNextItem(List, -1, LVNI_SELECTED);
    BuildTabs();
    int Tab = 0;
    for (int Index = 0; Index < SectionCount; Index++) if (strcmp(SectionNames[Index], Path) == 0) Tab = Index;
    ShowTab(Tab, Row < 0 ? 0 : Row);
    UpdateTitle();
}

static int SaveIni(void) {
    if (!IniIsOpen || IniChangedCount(&Ini) == 0) return 1;
    for (int Index = 0; Index < Ini.FieldCount; Index++) {
        const char *Reason = IniCheckValue(&Ini.Fields[Index]);
        if (!Reason) continue;
        wchar_t Message[300], Reasoning[128];
        ToWide(Reason, Reasoning, 128);
        Format(Message, 300, L"%hs: %ls.\nNothing was saved.", Ini.Fields[Index].Key, Reasoning);
        ClearSearch();   /* so that the setting with the problem is in the list */
        for (int Tab = 0; Tab < SectionCount; Tab++) if (strcmp(SectionNames[Tab], TabOf(&Ini.Fields[Index])) == 0) {   /* the setting's own category, not a folder above it */
            ShowTab(Tab, 0);
            for (int Row = 0; Row < ShownCount; Row++) if (Shown[Row] == Index) SelectRow(Row);
        }
        Say(MB_ICONWARNING, Message);
        return 0;
    }
    wchar_t Error[600] = L"";
    int Saved = IniSave(&Ini, Game.IniPath, Error, 600);
    if (!Saved) {
        if (!Ini.Data) {
            /* The file was written but could not be read again: there are no settings to show any more. */
            IniIsOpen = 0;
            Selected = -1; ShownCount = 0; SectionCount = 0;
            TreeSyncing = 1; TreeView_DeleteAllItems(Tree); TreeSyncing = 0; CurrentSection = -1;
            ListView_DeleteAllItems(List);
            ShowEditor();
            EnableWindow(SaveButton, FALSE);
        }
        Say(MB_ICONERROR, Error);                        /* otherwise the file could not be written, and what was typed is kept */
        return 0;
    }
    Rebuild();
    return 1;
}

/* The size and the windowed choice go to the game's own saved settings (the registry), not to RiotFix.ini. */
static int SaveDisplay(void) {
    if (!DisplayChanged()) return 1;
    wchar_t Error[400] = L"";
    if (!DisplayWrite(&Game, &Display, Error, 400)) { Say(MB_ICONERROR, Error); return 0; }
    DisplayLoaded = Display;
    UpdateTitle();
    return 1;
}

static int SaveSettings(void) { return SaveIni() && SaveDisplay(); }

/* ---- Presets (0.6.62b) ----
 * A preset is a small .ini file in the Presets folder beside RiotFix.ini, with the same sections and keys. Applying one sets those settings in the list, as if they had been
 * typed; nothing reaches the file until Save, and Undo on a setting still works. A setting the preset does not name is left as it is. */
static void PresetDirectory(wchar_t *Out, int Room) {
    wcsncpy(Out, Game.IniPath, (size_t)Room - 1);
    Out[Room - 1] = 0;
    wchar_t *Slash = wcsrchr(Out, L'\\');
    if (Slash) Slash[1] = 0;
    wcsncat(Out, L"Presets\\", (size_t)Room - wcslen(Out) - 1);
}

/* 0.6.66i: "Default", or a game's own ("TTB Default"), goes first in the list. */
static int PresetIsDefault(const wchar_t *Name) {
    const size_t Length = wcslen(Name);
    return _wcsicmp(Name, L"Default") == 0 || (Length > 8 && _wcsicmp(Name + Length - 8, L" Default") == 0);
}

static int PresetOrder(const void *A, const void *B) {
    const wchar_t *X = (const wchar_t *)A, *Y = (const wchar_t *)B;
    const int DX = PresetIsDefault(X), DY = PresetIsDefault(Y);
    if (DX != DY) return DY - DX;   /* Default first */
    return _wcsicmp(X, Y);
}

static void LoadPresets(void) {
    wchar_t Directory[MAX_PATH + 16], Pattern[MAX_PATH + 24];
    PresetCount = 0;
    SendMessageW(PresetCombo, CB_RESETCONTENT, 0, 0);
    PresetDirectory(Directory, MAX_PATH + 16);
    Format(Pattern, MAX_PATH + 24, L"%ls*.ini", Directory);
    WIN32_FIND_DATAW Found;
    HANDLE Find = FindFirstFileW(Pattern, &Found);
    if (Find != INVALID_HANDLE_VALUE) {
        do {
            if ((Found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || PresetCount >= 16) continue;
            {   /* 0.6.66i: [Preset] Game=PIH or TTB keeps a preset to its own game; a preset with no Game is listed for both */
                wchar_t Path[MAX_PATH + 80], Wanted[16];
                Format(Path, MAX_PATH + 80, L"%ls%ls", Directory, Found.cFileName);
                GetPrivateProfileStringW(L"Preset", L"Game", L"", Wanted, 16, Path);
                if (Wanted[0] && _wcsicmp(Wanted, Game.Id == GameTTB ? L"TTB" : L"PIH") != 0) continue;
            }
            wcsncpy(PresetNames[PresetCount], Found.cFileName, 47);
            PresetNames[PresetCount][47] = 0;
            wchar_t *Dot = wcsrchr(PresetNames[PresetCount], L'.');
            if (Dot) *Dot = 0;
            PresetCount++;
        } while (FindNextFileW(Find, &Found));
        FindClose(Find);
    }
    qsort(PresetNames, (size_t)PresetCount, sizeof PresetNames[0], PresetOrder);
    for (int Index = 0; Index < PresetCount; Index++) {
        wchar_t File[MAX_PATH + 80];
        Format(File, MAX_PATH + 80, L"%ls%ls.ini", Directory, PresetNames[Index]);
        GetPrivateProfileStringW(L"Preset", L"Description", L"", PresetNotes[Index], 200, File);
        SendMessageW(PresetCombo, CB_ADDSTRING, 0, (LPARAM)PresetNames[Index]);
    }
    if (PresetCount > 0) SendMessageW(PresetCombo, CB_SETCURSEL, 0, 0);
    EnableWindow(PresetCombo, PresetCount > 0 && IniIsOpen);
    EnableWindow(PresetButton, PresetCount > 0 && IniIsOpen);
}

static void ApplyPreset(int Ask) {
    const int Chosen = (int)SendMessageW(PresetCombo, CB_GETCURSEL, 0, 0);
    if (!IniIsOpen || Chosen < 0 || Chosen >= PresetCount) return;
    if (Ask) {   /* 0.6.62e: choosing in the box asks first, so a preset is not applied by a slip of the mouse; the Apply button does not ask */
        wchar_t Question[400];
        Format(Question, 400, L"Apply the preset %ls?\n\n%ls\n\nThe settings are set in the list; nothing is written to RiotFix.ini until you press Save.", PresetNames[Chosen], PresetNotes[Chosen]);
        if (MessageBoxW(Window, Question, L"RiotFix Launcher", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    }
    wchar_t Directory[MAX_PATH + 16], File[MAX_PATH + 80];
    PresetDirectory(Directory, MAX_PATH + 16);
    Format(File, MAX_PATH + 80, L"%ls%ls.ini", Directory, PresetNames[Chosen]);
    static wchar_t Sections[4096], Lines[16384];
    if (GetPrivateProfileSectionNamesW(Sections, 4096, File) == 0) { Say(MB_ICONERROR, L"The preset file could not be read."); return; }
    int Set = 0, Missing = 0;
    for (const wchar_t *Section = Sections; *Section; Section += wcslen(Section) + 1) {
        if (_wcsicmp(Section, L"Preset") == 0) continue;
        GetPrivateProfileSectionW(Section, Lines, 16384, File);
        char SectionName[32];
        ToUtf8(Section, SectionName, 32);
        for (wchar_t *Line = Lines; *Line; Line += wcslen(Line) + 1) {
            wchar_t *Equals = wcschr(Line, L'=');
            if (!Equals || Equals == Line) continue;
            *Equals = 0;
            char Key[64], Value[256];
            ToUtf8(Line, Key, 64);
            ToUtf8(Equals + 1, Value, 256);
            int Found = 0;
            for (int Index = 0; Index < Ini.FieldCount; Index++) {
                IniField *Field = &Ini.Fields[Index];
                if (_stricmp(Field->Section, SectionName) != 0 || _stricmp(Field->Key, Key) != 0) continue;
                IniSetValue(Field, Value);
                Found = 1;
                break;
            }
            if (Found) Set++; else Missing++;
        }
    }
    Rebuild();
    ShowEditor();
    wchar_t Message[700];
    Format(Message, 700, L"Preset %ls: %d settings set in the list%ls\n\n%ls\n\nPress Save to keep them. Most graphics settings are read when the game starts.", PresetNames[Chosen], Set,
           Missing ? L" (some lines name a setting this RiotFix.ini does not have, and were skipped)." : L".", PresetNotes[Chosen]);
    Say(MB_ICONINFORMATION, Message);
}

static void Play(void) {
    if (!SaveSettings()) return;
    wchar_t Error[400] = L"";
    if (!GameLaunch(&Game, Error, 400)) { Say(MB_ICONERROR, Error); return; }
    DestroyWindow(Window);
}

/* Closing with edits that were not saved asks first. */
static void CloseLauncher(void) {
    if ((IniIsOpen && IniChangedCount(&Ini) > 0) || DisplayChanged()) {
        int Answer = MessageBoxW(Window, L"Save the changes before closing?", L"RiotFix Launcher", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (Answer == IDCANCEL) return;
        if (Answer == IDYES && !SaveSettings()) return;
    }
    DestroyWindow(Window);
}

/* ---- Starting up ---- */

/* RiotFix.ini is not there yet on a fresh install, where the game's recommended file is. */
static int OfferRecommendedIni(void) {
    if (GetFileAttributesW(Game.IniPath) != INVALID_FILE_ATTRIBUTES) return 1;
    if (!*Game.TemplatePath || GetFileAttributesW(Game.TemplatePath) == INVALID_FILE_ATTRIBUTES) return 0;
    const wchar_t *Name = wcsrchr(Game.TemplatePath, L'\\') + 1;
    wchar_t Question[300];
    Format(Question, 300, L"RiotFix.ini is not in the game's folder yet.\nMake it from %ls, the settings recommended for %ls?", Name, Game.Title);
    if (MessageBoxW(Window, Question, L"RiotFix Launcher", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
    if (!CopyFileW(Game.TemplatePath, Game.IniPath, TRUE)) { Say(MB_ICONERROR, L"RiotFix.ini could not be made."); return 0; }
    return 1;
}

static void ShowStatus(void) {
    wchar_t Line[500], Install[400] = L"";
    if (Game.Id == GameNone) Format(Line, 500, L"Game: none found in %ls", Game.Folder);
    else Format(Line, 500, L"Game: %ls  (%ls)", Game.Title, wcsrchr(Game.ExePath, L'\\') + 1);
    SetWindowTextW(GetDlgItem(Window, IdStatus), Line);
    if (Game.Id != GameNone) GameCheckInstall(&Game, Install, 400);
    SetWindowTextW(GetDlgItem(Window, IdInstall), Install);
    EnableWindow(SavePlayButton, Game.Id != GameNone);
}

/* The size and windowed boxes: only when the game's saved size can be read (The Suffering, and it has been configured once). */
static void ShowDisplay(void) {
    DisplayShown = DisplayRead(Game.Id, &DisplayLoaded);
    Display = DisplayLoaded;
    if (!DisplayShown) {
        DisplayNote = Game.Id == GameTTB ? L"Resolution and Windowed: not set from here for Ties That Bind (where the game keeps them has not been read yet)."
                    : Game.Id == GamePIH ? L"Resolution and Windowed: the game has no saved settings yet. Start it once (hold Shift for its configuration window) and press OK."
                    : L"";
        PlaceList();
        return;
    }
    SizeCount = DisplayListSizes(SizeWidth, SizeHeight, 94);
    int Place = 0;                                       /* a saved size the screen does not list is added, so that nothing is changed by showing it */
    while (Place < SizeCount && (SizeWidth[Place] < Display.Width || (SizeWidth[Place] == Display.Width && SizeHeight[Place] < Display.Height))) Place++;
    if (Place == SizeCount || SizeWidth[Place] != Display.Width || SizeHeight[Place] != Display.Height) {
        for (int Move = SizeCount; Move > Place; Move--) { SizeWidth[Move] = SizeWidth[Move - 1]; SizeHeight[Move] = SizeHeight[Move - 1]; }
        SizeWidth[Place] = Display.Width; SizeHeight[Place] = Display.Height;
        SizeCount++;
    }
    SendMessageW(ResCombo, CB_RESETCONTENT, 0, 0);
    for (int Index = 0; Index < SizeCount; Index++) {
        wchar_t Item[40];
        Format(Item, 40, L"%d x %d", SizeWidth[Index], SizeHeight[Index]);
        SendMessageW(ResCombo, CB_ADDSTRING, 0, (LPARAM)Item);
    }
    SendMessageW(ResCombo, CB_SETCURSEL, (WPARAM)Place, 0);
    SendMessageW(WindowedCheck, BM_SETCHECK, Display.Windowed ? BST_CHECKED : BST_UNCHECKED, 0);
    PlaceList();
}

static void Start(void) {
    ShowStatus();
    ShowDisplay();
    UpdateMemory();
    wchar_t Error[600] = L"";
    IniIsOpen = 0;
    if (OfferRecommendedIni() && IniOpen(&Ini, Game.IniPath, Error, 600)) IniIsOpen = 1;
    else if (*Error) Say(MB_ICONERROR, Error);
    LoadPresets();
    if (IniIsOpen) Rebuild();
    else {
        SetWindowTextW(Description, L"RiotFix.ini was not found, so there are no settings to edit. You can still turn the 4 GB flag on or off and start the game.");
        EnableWindow(SaveButton, FALSE);
        UpdateTitle();
    }
}

/* ---- The window ---- */

static LRESULT CALLBACK WindowProc(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam) {
    switch (Message) {
    case WM_CTLCOLORSTATIC:
        if ((HWND)LParam == Swatch && SwatchBrush) return (LRESULT)SwatchBrush;
        break;
    case WM_CREATE:
        Window = Handle;
        Dpi = ScreenDpi();
        CreateFonts();
        CreateControls();
        Start();
        return 0;
    case WM_COMMAND:
        switch (LOWORD(WParam)) {
        case IdCheck: if (HIWORD(WParam) == BN_CLICKED) ValueChanged(SendMessageW(Check, BM_GETCHECK, 0, 0) == BST_CHECKED ? "1" : "0"); break;
        case IdComboList: if (HIWORD(WParam) == CBN_SELCHANGE) ChoiceChosen(); break;
        case IdEdit:
            if (HIWORD(WParam) == EN_CHANGE) { wchar_t Text[512]; char Value[1536]; GetWindowTextW(Edit, Text, 512); ToUtf8(Text, Value, 1536); ValueChanged(Value); if (!Updating && IsShownColor()) ShowSwatch(Value); }
            break;
        case IdSearch:
            if (HIWORD(WParam) == EN_CHANGE && !Updating) {
                wchar_t Text[64];
                GetWindowTextW(SearchBox, Text, 64);
                ToUtf8(Text, SearchText, sizeof SearchText);
                if (IniIsOpen) ShowTab(CurrentSection >= 0 ? CurrentSection : 0, 0);
            }
            break;
        case IdPick: PickColor(); break;
        case IdRes:
            if (HIWORD(WParam) == CBN_SELCHANGE) {
                const int Chosen = (int)SendMessageW(ResCombo, CB_GETCURSEL, 0, 0);
                if (Chosen >= 0 && Chosen < SizeCount) { Display.Width = SizeWidth[Chosen]; Display.Height = SizeHeight[Chosen]; UpdateTitle(); }
            }
            break;
        case IdWindowed:
            if (HIWORD(WParam) == BN_CLICKED) { Display.Windowed = SendMessageW(WindowedCheck, BM_GETCHECK, 0, 0) == BST_CHECKED; UpdateTitle(); }
            break;
        case IdUndo:
            if (Selected >= 0) { IniSetValue(&Ini.Fields[Selected], Ini.Fields[Selected].Loaded); LinkShadowType(&Ini.Fields[Selected], 1); ShowEditor(); for (int Row = 0; Row < ShownCount; Row++) if (Shown[Row] == Selected) SetRow(Row); UpdateTitle(); }
            break;
        case IdMemoryButton: ChangeMemory(); break;
        case IdPresetApply: if (HIWORD(WParam) == BN_CLICKED) ApplyPreset(0); break;
        case IdPresetCombo: if (HIWORD(WParam) == CBN_SELCHANGE && !Updating) ApplyPreset(1); break;
        case IdSave: SaveSettings(); break;
        case IdSavePlay: Play(); break;
        case IdClose: CloseLauncher(); break;
        }
        return 0;
    case WM_NOTIFY: {
        NMHDR *Header = (NMHDR *)LParam;
        if (Header->idFrom == IdTree && Header->code == TVN_SELCHANGEDW && !TreeSyncing) { ClearSearch(); ShowTab((int)((NMTREEVIEWW *)LParam)->itemNew.lParam, 0); }
        else if (Header->idFrom == IdList && Header->code == NM_CUSTOMDRAW) return ListDrawing((NMLVCUSTOMDRAW *)LParam);
        else if (Header->idFrom == IdList && Header->code == LVN_ENDSCROLL) PlaceChoice();
        else if (Header->idFrom == IdList && Header->code == NM_CLICK) ListClicked((NMITEMACTIVATE *)LParam);
        else if (Header->idFrom == IdList && Header->code == LVN_KEYDOWN) {
            if (((NMLVKEYDOWN *)LParam)->wVKey == VK_SPACE) ToggleSwitch(ListView_GetNextItem(List, -1, LVNI_SELECTED));
        }
        else if (Header->idFrom == IdList && Header->code == LVN_ITEMCHANGED && !Updating) {
            NMLISTVIEW *Change = (NMLISTVIEW *)LParam;
            if ((Change->uChanged & LVIF_STATE) && (Change->uNewState & LVIS_SELECTED) && Change->iItem >= 0 && Change->iItem < ShownCount) {
                Selected = Shown[Change->iItem];
                ShowEditor();
            }
        }
        return 0;
    }
    case WM_APP:
        if (ChoiceWanted) { SetFocus(ComboList); SendMessageW(ComboList, CB_SHOWDROPDOWN, TRUE, 0); }
        return 0;
    case WM_CLOSE: CloseLauncher(); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(Handle, Message, WParam, LParam);
}

int WINAPI wWinMain(HINSTANCE ThisInstance, HINSTANCE Previous, PWSTR CommandLine, int Show) {
    (void)Previous; (void)CommandLine;
    Instance = ThisInstance;
    INITCOMMONCONTROLSEX Controls = { .dwSize = sizeof Controls, .dwICC = ICC_TREEVIEW_CLASSES | ICC_LISTVIEW_CLASSES };
    InitCommonControlsEx(&Controls);
    GameFind(&Game);

    WNDCLASSW Class = { 0 };
    Class.lpfnWndProc = WindowProc;
    Class.hInstance = Instance;
    Class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    Class.lpszClassName = L"RiotFixLauncher";
    RegisterClassW(&Class);

    Dpi = ScreenDpi();
    RECT Frame = { 0, 0, Scale(760), Scale(640) };
    AdjustWindowRect(&Frame, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
    HWND Main = CreateWindowExW(0, Class.lpszClassName, L"RiotFix Launcher", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, Frame.right - Frame.left, Frame.bottom - Frame.top, NULL, NULL, Instance, NULL);
    if (!Main) return 1;
    ShowWindow(Main, Show);

    MSG Message;
    while (GetMessageW(&Message, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(Main, &Message)) continue;
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    if (IniIsOpen) IniClose(&Ini);
    return 0;
}
