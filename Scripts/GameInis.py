"""Writes RiotFix.PIH.ini and RiotFix.TTB.ini from RiotFix.ini.

RiotFix.ini is the one place where every option is explained. The two per-game files are the same file with the
values recommended for that game, without the options that do not apply to it, so they never fall behind the main
file's explanations again. Edit RiotFix.ini and the tables below, then run: python3 Scripts/GameInis.py
"""
import re
import sys
from pathlib import Path

Root = Path(__file__).resolve().parent.parent

Games = {
    "RiotFix.PIH.ini": {
        "Header": "; RiotFix - recommended configuration for THE SUFFERING (SUFFERING.EXE)",
        "Values": {
            ("AdvancedVideo", "iDynamicShadowsResolution"): "2048",
            ("AdvancedVideo", "fLODRenderDistance"): "0",
            ("Modding", "fModelBudget"): "64", ("Modding", "fTextureBudget"): "192", ("Modding", "fAnimationBudget"): "48",
            ("Modding", "fSoundBudget"): "128", ("Modding", "fSequenceBudget"): "4", ("Modding", "fStringBudget"): "2",
            ("Modding", "fLightingBudget"): "16", ("Modding", "fWaveformBudget"): "4", ("Modding", "fFontBudget"): "2",
            ("Video", "sTitle"): "The Suffering",
        },
        "Drop": {("Modding", "fScreenSetBudget")},
    },
    "RiotFix.TTB.ini": {
        "Header": "; RiotFix - recommended configuration for THE SUFFERING: TIES THAT BIND (SufferingTTB.exe)",
        "Values": {
            ("AdvancedVideo", "fLODRenderDistance"): "0",
            ("Modding", "fModelBudget"): "64", ("Modding", "fTextureBudget"): "192", ("Modding", "fAnimationBudget"): "48",
            ("Modding", "fSoundBudget"): "128", ("Modding", "fSequenceBudget"): "4", ("Modding", "fStringBudget"): "2",
            ("Modding", "fLightingBudget"): "16", ("Modding", "fWaveformBudget"): "4", ("Modding", "fFontBudget"): "2",
            ("Modding", "fScreenSetBudget"): "4",
            ("Video", "sTitle"): "The Suffering: Ties That Bind",
        },
        "Drop": {("AdvancedVideo", "fCullingRenderDistance"), ("Audio", "iEngineReverb"), ("Modding", "iModLoader"), ("Modding", "iFlipTextures"), ("Modding", "iLogLoadedFiles"), ("Controller", "iControllerIcons"), ("Controller", "iControllerIconOffset"), ("Controller", "iAimAssist"), ("Debug", "iDumpChunks"), ("AdvancedVideo", "iBloom"), ("AdvancedVideo", "fBloomIntensity"), ("Debug", "iLogBloom")},
    },
}

HeaderLines = [
    "; Rename this file to RiotFix.ini and put it next to dinput8.dll (or next to RiotFix.asi), with SDL3.dll.",
    "; Every run writes RiotFix.log.",
]


def Build(Lines, Game):
    Section, Kill, Used = None, set(), set()
    Out = list(Lines)
    for Index, Line in enumerate(Lines):
        Match = re.match(r"\[(\w+)\]", Line)
        if Match:
            Section = Match.group(1)
            continue
        Match = re.match(r"(;?)(\w+)=(.*)", Line)
        if not Match:
            continue
        Key = (Section, Match.group(2))
        if Key in Game["Drop"]:
            Kill.add(Index)
            Above = Index - 1
            while Above >= 0 and Lines[Above].startswith(";") and not re.match(r";\w+=", Lines[Above]):
                Kill.add(Above)
                Above -= 1
        elif Key in Game["Values"]:
            Out[Index] = f"{Match.group(1)}{Match.group(2)}={Game['Values'][Key]}"
            Used.add(Key)
    Missing = set(Game["Values"]) - Used
    if Missing:
        sys.exit(f"not in RiotFix.ini: {sorted(Missing)}")
    Body = [Line for Index, Line in enumerate(Out) if Index not in Kill]
    # A section whose every option was dropped would be left as a bare header.
    for Index in range(len(Body) - 1, -1, -1):
        if re.match(r"\[\w+\]", Body[Index]) and all(not Line.strip() for Line in Body[Index + 1:Index + 3]) \
                and (Index + 1 >= len(Body) or not any(Line.strip() for Line in Body[Index + 1:])
                     or re.match(r"\[\w+\]", next((Line for Line in Body[Index + 1:] if Line.strip()), ""))):
            del Body[Index:Index + 2]
    First = next(Index for Index, Line in enumerate(Body) if Line.startswith("["))
    return [Game["Header"], *HeaderLines, ""] + Body[First:]


def Main():
    Lines = (Root / "RiotFix.ini").read_text(encoding="utf-8").split("\n")
    for Name, Game in Games.items():
        (Root / Name).write_text("\n".join(Build(Lines, Game)), encoding="utf-8")
        print(f"wrote {Name}")


if __name__ == "__main__":
    Main()
