# The game's saved settings (registry) - The Suffering

What the game keeps between runs, what RiotFix reads and writes of it, and how that is known. Source: the user's
Ghidra reading of `SUFFERING.EXE` (0.6.28o session) and the project's own tables (`RiotDisplay.c`, part "The game window").

## Read in the game's code (PIH)
- Where: `HKEY_CURRENT_USER\SOFTWARE\Surreal\Riot Engine` (text at `0x58F80C`), value `SettingsDX105`: the format at
  `0x58F7FC` is `SettingsDX%03x` and the number given is `0x105`.
- What: `REG_BINARY`, `0x184` bytes (388), written by `FUN_00438940` from the block at `0x5C6C40`.
- When it is written: only by `FUN_00438940`, called when the game's configuration window (`FUN_00439b20`) is closed
  with OK. That window is shown when Shift is held while the game starts, when nothing valid is saved, or when the
  saved adapter or sound device is no longer in the system's lists.
- When it is read: `FUN_00439a00` (one caller, `0x439BAD`) accepts the value only when the read worked, the type is
  `REG_BINARY`, the size is `0x184` and the first DWORD is `0x105`. Otherwise nothing is loaded.
- `FUN_00438B40` and `FUN_00438880` copy the block into the game's own; they do not check the values.

## The block (offsets from its start)
| Offset | Content | Known how |
|---|---|---|
| `+0x00` | Version, `0x105` | read in `FUN_00439a00` |
| `+0x04` | Cleared after loading | read (`_DAT_005c6c44 = 0`) |
| `+0x10..+0xA7` | Adapter record (`0x26` DWORDs), compared with the system's adapter list | read in `FUN_00439b20` |
| `+0xA8` | Display flags; bit 0 = windowed | project table (`RiotDisplay.c`, part "The game window", `0x5C6CE8`) |
| `+0xAC`, `+0xB0` | Width and height | project table (`0x5C6CEC`), used by the borderless window |
| `+0xB8` | **Anti-aliasing**: the index of the entry chosen in the dialog's list (PIH: 0 none, 1 2x, 2 4x, 3 6x), the dialog's case `0x3EB` writes `DAT_005c6cf8` = block + `0xB8` and `FUN_00439a00` passes it to `debug_SetValue(0x89, ...)`; option `0x89` is named "Anti-Aliasing" by `debug_OptionsCtor` (`0x41379D`). An earlier version of this table called it shadow quality, which was a deduction from neighbouring strings and is withdrawn. Seen in the user's registry: 0 in both games' values. Not yet seen: a changed value (the AA6 and NoAA exports of 0.6.36r were identical) | read in the dialog (`0x438D50`) and `FUN_00439a00` |
| `+0xE0..+0x177` | Sound device record (`0x26` DWORDs), compared with DirectSound's list | read in `FUN_00439b20` |
| `+0x17C`, `+0x180` | Copied by `FUN_00438B40`; meaning not known | read (copy only) |

## What RiotFix does (`RiotSettings.c`)
Reads the value from the registry (not the game's memory), checks type, size and version as the game does, changes only
the display flags' bit 0 and the width and height, and writes it back. The key text and the value-name format are read
from the game's memory and compared with the above; if they differ nothing is touched. The adapter and sound records
are left alone, so the game does not open its window on the next start.

## Not known
- What Direct3D does when the saved size is not one the adapter lists (the window offers only listed sizes).
- Whether anything else in the game writes the value. Read in the exit code (`FUN_00404970`): the game copies its
  current mode into `0x5C6CEC` (`vtable[0x60](current index, &0x5C6CEC)`) and then calls `FUN_00438940`. Seen in
  play (0.6.28r): the registry still held 1024x768 at the start of the run after a normal exit whose memory held
  1920x1080, so that call did not rewrite the size there. Why is not known.
- Where `0x5C6CEC` goes from the saved 1024x768 to 1920x1080 during start-up (log 0.6.28r: registry 1024x768 windowed,
  memory 1920x1080 windowed after the device was made). 0.6.28s logs the block at `Direct3DCreate9` and before
  `CreateDevice`, and what the game asks Direct3D for, to place that change.
- The Ties That Bind: save function `0x43C080` is known, the block's address and offsets are not. Its registry value is `SettingsDX106`, also 388 bytes, with `0x105` as the first DWORD in the user's export; width and height at `+0xAC`/`+0xB0` (1920x1080) and `+0xB8` = 0 in that export, the same places as in the first game; after about `+0xC8` the two blocks differ.
- What `+0x17C` and `+0x180` are, and whether the game's window has volume or speaker settings (asked of the user).

## Seen with the write watch (0.6.28u, `[Debug] iWatchSize=1`, registry 1920x1080 full screen)
- The width (`0x5C6CEC`) goes 0 -> 800 at `0x40546B` (the defaults; flags 0x2 and 800x600 with version 0) before Direct3D
  is created, then 800 -> 1920 at `0x4388AF`, inside `FUN_00438880` (called from `FUN_00438B40`, which `0x438B67` shows),
  with 1920 in `edi`: the registry's value. Nothing wrote it again before `CreateDevice`.
- Not yet seen: what the same run does when the registry holds 1024x768 (the 0.6.28s run, where the width was 1920
  at `CreateDevice`), and who sets the windowed bit: with the registry saying full screen the game's flags were 0x3
  (windowed) all the same, in every run so far. 0.6.28v watches the flags too.
- In windowed mode the game's own list offers five fixed modes (640x480 to 1600x1200) unless `iAllResolutions` is on
  (`RiotDisplay.c`); the nearest-mode search (`FUN_004b3dd0`) picks from that list.
