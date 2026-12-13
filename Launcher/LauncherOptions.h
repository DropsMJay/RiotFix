/* How each setting is edited. The settings file says a setting's type by its first letter (i, f, s) and what it
 * does in its comment, but not which values make sense, so the few that are a switch or a choice from a list are
 * named here. Every other setting is edited as plain text, checked against its type letter. */
#ifndef LauncherOptions_h
#define LauncherOptions_h

#include "LauncherGame.h"

typedef enum {
    EditPlain,      /* a box to type in */
    EditSwitch,     /* a check box: 0 or 1 */
    EditChoice      /* a drop-down list of the values the setting takes; nothing else can be picked */
} EditKind;

typedef struct {
    const char *Value;      /* what is written in the file */
    const char *Label;      /* what the list shows; NULL shows the value itself */
} OptionChoice;

typedef struct {
    EditKind Kind;
    const OptionChoice *Choices;
    int ChoiceCount;
    int Open;               /* a list of suggestions: any other value is allowed too ("Other value..." turns the row into a box) */
} OptionEditor;

/* 1 when Value and ChoiceValue are the same: the same text, or for the numbers the same number (2 is 2.0). */
int OptionValueIs(const char *Value, const char *ChoiceValue);

/* How to edit the setting Key that now holds Value in the game Game. A setting that is a switch in the table
 * but holds something other than 0 or 1 is edited as plain text, so that no value is ever changed by showing it. */
OptionEditor OptionEditorFor(const char *Key, const char *Value, GameId Game);

/* The name to show for a setting, or NULL when it has none and its own name is shown (Launcher/SettingNames.md). */
const char *OptionName(const char *Key);

/* The category a setting is listed under, as a path of folders separated by "/" ("Graphics/Shadows"); the launcher shows
 * the paths as a tree. A setting stays in its section of the file whatever its category. */
const char *OptionTab(const char *Key, const char *Section);

/* 1 for a setting that is not shown at all. */
/* Game is the game found, since a setting can be fixed in one of them (sReverb in The Suffering). */
int OptionHidden(const char *Key, GameId Game);

/* 1 for a section whose tab is not shown. Its settings stay in the file, and in it, untouched. */
int OptionSectionHidden(const char *Section);

#endif
