# RiotFix Launcher

A small window that edits `RiotFix.ini`, tells you how much memory the game's executable may use, and starts the game.
Source: the `Launcher` folder. `Build.sh` / `Build.bat` build it as `Build/RiotFixLauncher.exe`, a 32-bit program like the game.
**Status: experimental (0.6.52c).** The window has been run and shown on Windows by the author; the file and header logic was also checked outside Windows. Not yet tried in play for long: the 4 GB flag of Ties That Bind, Resolution and Windowed, Vertical Sync and Audio Device.

## Use

Copy `RiotFixLauncher.exe` into the game's folder, beside `Suffering.exe` or `SufferingTTB.exe` (and `RiotFix.ini`). Run it.

- **Top lines:** the game it found, and whether RiotFix (`dinput8.dll` or `RiotFix.asi`) is beside it. `SDL3.dll` is mentioned only when it is missing, because only the controller needs it. If both executables are in the folder, Ties That Bind is taken.
- **Categories:** a tree on the left (Graphics with Shadows, Lighting, Ambient Occlusion, Bloom, Volumetric Lightning, Fog, Particles and more; General; Video; Interface; Audio; Controller; Modding; Debug). A folder lists everything under it. Where a setting goes is the table `Categories` in `Launcher/LauncherOptions.c`; the setting stays in its own `[Section]` of `RiotFix.ini`. The list shows each setting and its value; a `*` marks one you changed, a `!` one whose value cannot be used.
- **Under the list:** the editor of the selected setting (a check box for a switch, a drop-down list for a choice, a box for anything else) and, below it, the comment written above that setting in the file. **Undo** puts the setting back to what the file has.
- **Save:** writes the file. Only the lines of the settings you changed are rewritten; every comment, blank line and setting you did not touch stays byte for byte as it was, with the file's own line endings. The old file is kept as `RiotFix.ini.bak` (one step back: each save replaces it).
- **Save and play:** saves, then starts the game and closes the launcher. **Close** with unsaved changes asks first.
- With no `RiotFix.ini` in the folder, the launcher offers to make it from `RiotFix.PIH.ini` or `RiotFix.TTB.ini` (the recommended settings for the game it found).

## Memory: 2 GB or 4 GB

A 32-bit program can address 2 GB, or 4 GB on 64-bit Windows when its executable carries the **Large Address Aware** flag. The launcher reads that flag from the executable's header (bit `0x0020` of the "Characteristics" word of the PE file header) and says which it is.

- Flag off: the launcher says the game has 2 GB and offers **Turn on 4 GB...**. After you confirm, it first keeps a copy of the executable as `<exe>.orig` (the same file name `RiotPatch.py` uses and `--restore` brings back; if that copy already exists it is the original and is left alone), then writes the two bytes of the flag in place and reads them back to check.
- Flag on: **Turn off 4 GB...** clears the flag and changes nothing else.
- On 32-bit Windows the flag helps only if Windows is set to give programs 3 GB, and the launcher says so.
- The change is refused, with the reason, when the game is running, when the file is read-only or in a folder that needs administrator rights, or when the file is not a 32-bit executable.
- What is **not** known: whether each game runs well with the flag on (an old game can keep addresses in a signed number). That is tested by playing; if it misbehaves, turn the flag off here.

## How it knows the settings

Nothing about the settings is typed into the launcher. It reads `RiotFix.ini`: a setting is a line `<letter><Name>=<value>` (the letter is `i` whole number, `f` number with a point, `s` text; `Scripts/CheckIniKeys.py` checks it against the code), and its description is the block of `;` comment lines directly above it. So that this works:

- a comment block belongs to the setting right below it; a block stops at a blank line, at another setting, or at a setting that is switched off with a semicolon (`;iWaterDumpKey=121`, which is not shown);
- settings written one after another with no comment between them (the nine `fXxxBudget`, the four `iInvert...`) share the comment of the first;
- in a comment, lines are joined into paragraphs, a bare `;` line ends a paragraph, and an indented line (a table) keeps its own line.

A setting added to the file therefore appears in the launcher by itself, with its comment. Only how it is edited is in a table, `Launcher/LauncherOptions.c`: the settings that are a switch (0 or 1 and nothing between, so a check box in the Value column) and the ones that take one of a few values, which are drop-down lists with nothing to type: `sReverb`, `sReverbSounds`, `sButtonNames`, `sLayout` (each game's own list), `sType` (the fog's planar or radial), `iFlashlightShadowFilter`, `iShadowCasters`, `iDynamicShadowsResolution`, and two whose values come from the machine: `iRefreshRate` (the rates of the screen's modes, asked of Windows) and `sMSAA` (the sample counts the video card offers for an X8R8G8B8 back buffer, asked of Direct3D 9; `game` is listed for The Suffering only; with no Direct3D, 2, 4, 8 and 16). A value in the file that a list does not have (a rate the screen does not offer, 6x anti-aliasing) is shown in a plain box, so showing a setting never changes it. Anything else is a box checked only against its letter: a whole number (`0x` hex accepted, as the game does), a number with a point, or text. The ranges the game clamps to are not repeated here. A setting can be shown on another tab than its section (`sType` of `[Fog]` is on Advanced Video); it stays in its section of the file. A switch that holds something other than 0 or 1 is shown as plain text, so showing a value never changes it.

## Names and hidden tabs

The list shows a friendly name for a setting when it has one, and the setting's own name otherwise; the own name is always the first line of the description pane, with its section. The names are in `Launcher/SettingNames.md` (one row per setting, the name in the *Name* column). `python3 Scripts/LauncherNames.py` turns it into `Launcher/LauncherNames.c`, which is kept in the project so that building needs no Python: edit the `.md`, run the script, build. A section can be left out of the tabs in `OptionSectionHidden` (`Launcher/LauncherOptions.c`; now `[Shader]`); its settings stay in the file untouched. A single setting can be hidden in the same way with `HiddenKeys` (same file): these are tests, calibrations and fixes that only the person working on the game needs; they stay in the file untouched, and whatever value they hold there is what the game reads.

## Files

| File | What it does |
|---|---|
| `Launcher/Launcher.c` | The window: tabs, list, editor, description, buttons, save and play. |
| `Launcher/LauncherIni.c/.h` | Reads `RiotFix.ini`, finds the settings and their comments, checks a value, saves the changed lines only. No window code. |
| `Launcher/LauncherOptions.c/.h` | Which settings are a switch or a list, the values of each list (the refresh rates come from the screen), and which sections are hidden. |
| `Launcher/SettingNames.md`, `LauncherNames.c/.h` | The names shown for the settings: the table to edit, and what `Scripts/LauncherNames.py` makes of it. |
| `Launcher/LauncherGame.c/.h` | Finds the game, checks the installation, reads and writes the Large Address Aware flag, starts the game. |
| `Launcher/Launcher.rc`, `Launcher.manifest` | The manifest: the look of the controls and sharp drawing on a scaled display. |

## What was tested, and how

The window needs Windows, which the sandbox this was written in does not have, so the window was only compiled and linked (`-Wall -Wextra`, no warnings). The parts that decide whether a file is damaged were run on Linux with a stand-in for the few Windows file calls, under AddressSanitizer:

- `RiotFix.ini` read: 125 settings, every one with a description; the three that were out of order in the file (`fFPFOV`, `iOriginalCutsceneFraming`, `iEnable`/`sLayout`) were put in order in all three inis.
- Three settings edited and saved: only those three lines differ from the original, `RiotFix.ini.bak` is the original, a second read gives the new values. The same on a file with Windows line endings and no line break at the end.
- A synthetic 32-bit executable: flag read, turned on (one byte differs, the copy `.orig` is made once), turned on again (nothing happens), turned off (the file is the original again, byte for byte); a 64-bit executable and a file that is not an executable are refused without writing.

Not tested: the window, a real executable of either game, the drop-down lists and the check boxes on screen, the confirmation texts, a game that is running while the flag is changed. Please say what the window does and does not do right.

## Resolution and windowed (The Suffering)

The two boxes above the list of the Video tab are not settings of `RiotFix.ini`: they edit the value the game saves in the registry (`HKCU\SOFTWARE\Surreal\Riot Engine`, `SettingsDX105`; offsets in `Docs/SavedSettings.md`). Save writes the width, the height and the windowed bit and nothing else of it, after a copy of the whole value is kept in the game's folder as `SettingsDX105.bak` (only the first time). The boxes are hidden for Ties That Bind and when the game has no saved value yet.
