"""Checks the setting names in RiotFix.ini (and the two per-game files) against the code.

Every setting starts with one lower-case letter for its type (f number with a point, i whole number or switch,
s text). This script fails when a setting's name is not a string in Source/, or when the letter is not the one
the code reads it with (IniFloat -> f, IniInt/IniTestInt -> i, IniText/IniFind 's' -> s). Run: python3 Scripts/CheckIniKeys.py
"""
import re
import sys
from pathlib import Path

Root = Path(__file__).resolve().parent.parent
Letters = {"IniFloat": "f", "IniInt": "i", "IniTestInt": "i", "IniText": "s", "IniWriteInt": "i"}


def CodeReads():
    Names, Typed = set(), {}
    for File in (Root / "Source").glob("*.c"):
        Text = File.read_text(encoding="utf-8", errors="replace")
        Names.update(re.findall(r'"([A-Z][A-Za-z0-9]+)"', Text))
        for Function, Letter in Letters.items():
            for Key in re.findall(Function + r'\(\s*"\w+"\s*,\s*"(\w+)"', Text):
                Typed.setdefault(Key, set()).add(Letter)
    return Names, Typed


def Main():
    Names, Typed = CodeReads()
    Bad = 0
    for File in ("RiotFix.ini", "RiotFix.PIH.ini", "RiotFix.TTB.ini"):
        for Number, Line in enumerate((Root / File).read_text(encoding="utf-8", errors="replace").split("\n"), 1):
            Match = re.match(r";?([a-z])([A-Z]\w*)=", Line)
            if not Match:
                Other = re.match(r"([A-Za-z]\w*)=", Line)
                if Other:
                    print(f"{File}:{Number}: {Other.group(1)} has no type letter")
                    Bad += 1
                continue
            Letter, Key = Match.groups()
            if Key not in Names:
                print(f"{File}:{Number}: {Key} is not read by the code")
                Bad += 1
            elif Key in Typed and Letter not in Typed[Key]:
                print(f"{File}:{Number}: {Letter}{Key} but the code reads it as {sorted(Typed[Key])}")
                Bad += 1
    print("ok" if not Bad else f"{Bad} problem(s)")
    sys.exit(1 if Bad else 0)


if __name__ == "__main__":
    Main()
