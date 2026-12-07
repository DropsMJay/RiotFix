"""Writes Launcher/LauncherNames.c, the names the launcher shows for the settings, from Launcher/SettingNames.md.

SettingNames.md is the file to edit: one row per setting, and the name goes in the "Name" column (a name written
right after the setting's name in the first cell is taken too). A row with no name makes the launcher show the setting's
own name. The generated file is kept in the project so that building does not need Python; run this again after
editing the names:  python3 Scripts/LauncherNames.py [path to the .md]
"""
import re
import sys
from pathlib import Path

Root = Path(__file__).resolve().parent.parent
Row = re.compile(r"^\|\s*`([ifs][A-Z]\w*)(?:[ \t]+([^`]*))?`\s*\|([^|]*)\|")


def CString(Text):
    return '"' + Text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def Main():
    Source = Path(sys.argv[1]) if len(sys.argv) > 1 else Root / "Launcher" / "SettingNames.md"
    Names, Seen = [], {}
    for Line in Source.read_text(encoding="utf-8").split("\n"):
        Match = Row.match(Line)
        if not Match:
            continue
        Key, Inline, Column = Match.group(1), (Match.group(2) or "").strip(), Match.group(3).strip()
        Name = Column or Inline
        if not Name:
            continue
        if Key in Seen:
            print(f"{Key} has two rows with a name; the second is used")
            Names = [Pair for Pair in Names if Pair[0] != Key]
        Seen[Key] = Name
        Names.append((Key, Name))
    Lines = [
        "/* The names the launcher shows for the settings. Written by Scripts/LauncherNames.py from Launcher/SettingNames.md:",
        " * edit that file and run the script again, not this one. A setting with no entry is shown under its own name. */",
        '#include "LauncherNames.h"',
        "",
        "const char *const LauncherNames[][2] = {",
    ]
    Lines += [f"    {{ {CString(Key)}, {CString(Name)} }}," for Key, Name in Names]
    Lines += ["    { 0, 0 }   /* so the table is never empty */", "};", f"const int LauncherNameCount = {len(Names)};", ""]
    (Root / "Launcher" / "LauncherNames.c").write_text("\n".join(Lines), encoding="utf-8")
    print(f"Launcher/LauncherNames.c: {len(Names)} names")


if __name__ == "__main__":
    Main()
