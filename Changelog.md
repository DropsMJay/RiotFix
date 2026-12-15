# RiotFix — what has been fixed and added

Everything RiotFix does in both games (The Suffering and Ties That Bind), by subject, in a player's terms.
The technical detail (addresses, measurements, option names) lives in LEIAME, README and the rest of Docs/.
No game file is changed: everything happens in memory while the game runs.

## System

- The game starts on Windows 8 and later without asking for DirectPlay ("DirectX is not installed").
- Windows no longer flags the game as "not responding".
- Level loading no longer hangs on multi-core processors.
- The game no longer refuses to save on disks with a lot of free space.
- The Riot Engine configuration dialog no longer uses a whole processor core.
- A screen copy that closed the game (seen in windowed mode) is now skipped.
- The game no longer forces registry flushes or sends an empty debug message every frame.
- The game's process no longer stays stuck in Task Manager after the game closes.
- A frame-rate cap (60 by default), because above that the physics and some animations of both games go wrong.
- The start-up logo movie can be skipped.

## Display

- Every resolution the graphics card offers is listed, in full screen and in a window.
- Windows no longer enlarges the game window on scaled desktops (125%, 150%…).
- The full-screen refresh rate can be chosen.
- A borderless, centred windowed mode with the cursor kept inside the window; while the window is inactive the game
  rests instead of using a whole core.
- The title bar shows the game's name (the first game left it blank) and the RiotFix version, with the build's date
  and time.
- Wide screens show more at the sides instead of cutting the top and bottom.
- The field of view can be set in degrees, in third person and (Ties That Bind only) in first person.
- The HUD keeps its original proportions and stays on its side of the screen; menus sit in a centred 4:3 box.
- While the game is paused, the HUD stays at the sides behind the menu, and it stays there through the cross-fade
  that opens a level instead of sitting in the 4:3 box until the fade ends.
- In Ties That Bind, the health bar, ammunition and weapon panel are placed correctly too.
- Cutscenes keep their original framing, and their black bars can be kept or removed. The game now knows for certain
  when a cutscene starts and ends, so the picture no longer flickers at the edges on those changes.
- Notes, photos and maps on the archive screen take the same share of the screen at any resolution (at 1080p notes
  were too small to read).
- The Suffering: the 3D weapon icons in the inventory appear inside their squares (a bug of the original game, at
  any resolution).

- The picture can be drawn in black and white, through the shader the game itself carries and uses for its
  security monitors. On the console this is a cheat; on the PC its button sequence was never reachable.
  `[Display] BlackAndWhite=1`. The heads-up display keeps its colour, because the shader is on the scene.

- The scene can be drawn through a colour shader of RiotFix's own - saturation and contrast, mixing towards
  the game's own NTSC grey. Nothing is added to the game and no file of its own is touched: the engine reads
  its pixel shaders as text and assembles them itself, so RiotFix writes a source to the temporary folder and
  points one name in the engine's table at it. `[Display] ColourGrading=1`, `Saturation`, `Contrast`.

## Accessibility

- One size for the HUD, its text and the cursor, up to three times the original.
- An even outline on text (subtitles, HUD, items) instead of the game's offset shadow.

## Controls

- Mouse movement no longer loses frames or repeats the previous one.
- The menu cursor stops with the mouse and no longer jumps; it is drawn at the screen's size and is not squashed in
  the 4:3 box.
- Controller support, which the PC version never had:
  - the five console layouts, as on the PS2's settings screen;
  - sticks to move and look; buttons to attack, jump, throw, reload, use, heal, first person, insanity,
    flashlight, map, pause and weapon changes;
  - in menus, cross accepts and opens an item, start opens one too, triangle closes, the right stick scrolls a long
    list, and the d-pad and the left stick move between items;
  - the mouse cursor hides while the controller is in use and comes back when the mouse moves;
  - buttons follow the keys the player has bound in the game;
  - keyboard and controller work at the same time;
  - adjustable dead zone, look speed, and stick swap and inversion;
  - rumble, which this version of the game never had: the mixer is there and shakes whatever is listed with
    it, but nothing on the PC ever listed a device, so the pad lists itself and the strength comes from the
    game's own mixer at the ceiling the console used;
  - walking by pushing the stick part way, as the console does it: the engine already works out a player's speed
    as one minus the value of its walk action, so the pad answers that action with how far short of the edge the
    stick is, and at rest it answers nothing so the keyboard's walk key still decides;
  - the pad is named in the game's hints, in the words of the pad you are holding: "Use Cross, Mouse4, Enter or
    Lft Alt to open lockers" on a PlayStation pad, "Use A..." on an Xbox one, "+" and "-" for a Switch pad's Start
    and Select. The names come from RiotFix rather than from the game's own table, which only ever held
    PlayStation 2 wording, and the pad is recognised by itself; `[Controller] ButtonNames` names a family by hand
    or turns the whole thing off. The button pictures the console drew instead of a word are not in the PC data and
    are not in yet, so every button is spelled;
  - a crash of the game's own making, where a hint that names an action pair ("use <LadderMove> to rotate crank")
    collected bindings into an array built for two devices and wrote past it once a third existed.
  - being rebuilt as a real input device of the engine, the way the console versions read it, so that the game
    itself works out presses, holds, analog values and rumble (in progress, `Docs/PadPort.md`).

## Audio

- 3D sounds that Windows refused to create since Vista are now created.
- The game had too few voices and refused about 9 sounds in 10; with more voices almost none are lost.
- Distant sounds the game refused now play.
- Cutscene and interface sounds that were never heard now play.
- Ties That Bind: the levels' reverb works again (Windows 11 no longer has the effect the game asks for, so RiotFix
  hands it another). The Suffering gains an optional reverb with fifteen environments.
- Ties That Bind, with "Use 3D Sound Buffers" on: voices and moans follow each other on time. Each sound was held for
  half a second after its end, and a short sound for about two and a half seconds after it began, so scripts and
  dialogue waited that long for the next one; with the box off they never did.

## Graphics

- Sharper shadows (up to 2048), with options for distance, who casts shadows and light angle.
- The Suffering: large shadows no longer fill the texture cache, which made the game crash.
- Characters and objects keep their full model at longer distances.
- The Suffering: adjustable object draw distance.

## Modding

- The game's resource budgets (models, textures, animations, sounds, strings, lighting…) can be raised, so levels
  can hold more and the game unloads and reloads less. Each level sets its own budgets; one that asks for less keeps
  the configured value, and the log can show each budget's peak use to choose values from real numbers.

## Debug

- A log (RiotFix.log) on every run, with what was applied and what was refused.
- On a crash: the location, the memory state and a .dmp file.
- Optional logs for testing: sounds, cameras, HUD, mouse, controller actions, keyboard, memory use, the fonts the
  game loads and the code that builds a hint's list of keys.
- Two games running from the same folder write separate logs.
- RiotPatch.py writes the shadow and level-of-detail changes straight into the executable, and can set its Large
  Address Aware flag (optional; RiotFix itself changes no file).
- Scripts/NameSounds.py reads the game's sound packages and names each sound in the log.
- Scripts/Args.py tells how many arguments a function of the game takes, for writing new hooks.

## Releases

Everything above is what RiotFix does today. This is when it arrived, newest first, under the same headings.
Only what changed in a release is listed, so a heading with nothing to say is left out.

### 0.6.34a - 29 November 2026 (test build, not a release)

Cleanup, no intended change in behaviour. Removed the measuring and test options of closed investigations from the
code and the ini files: `ForceCode`, `NameStringId`, `AppendRows`, `[Debug] DumpStrings` and `[Debug] LogHintExpander`.
`TtbLook` now defaults to `0x401,0x402,0x3F9,0x3FA` in the code and is an active line in RiotFix.TTB.ini; `[Testing]`
is gone from the templates (its options moved to their own sections); the options that only make sense as a fix
(`NativeDevice`, `FixHintDeviceList`, `PadInHints`) and the old `[Debug]` switches are no longer listed, and keep
their defaults when absent. To confirm in play: menus, hints with icons, rumble, map, aim assist and TTB camera.

### 0.6.33 - 29 November 2026

Release of 0.6.33a, proven in play: the aim assist works in Ties That Bind, switched on by the same bit as in The
Suffering. The notes of the test build follow.

### 0.6.33a - 29 November 2026 (test build, not a release)

- Ties That Bind: `[Controller] AimAssist` is measured for this game. The flags word is at `SufferingTTB.rfl+0x1B10A0`
  and its bit 0x40 is tested in the weapon controller's update (`+0x20EF6`, the same shape as the first game's) and in
  the target finder (`+0x2A102`). Not yet tried in play.

### 0.6.32 - 29 November 2026

Release of 0.6.32a and b, proven in play: in Ties That Bind the hints name the controller and draw its buttons as icons
(A, Y, Menu, LB and RB seen in the menus, in a door hint and on the archives screen). The notes of each test build follow.

### 0.6.32b - 29 November 2026 (test build, not a release)

- Ties That Bind: the controller's buttons in hints are drawn as icons, as in The Suffering. The texture reader
  (`0x44F1C0`) and the font reader (`0x48EFC0`) of this game were read in Ghidra and their layouts measured in Cheat
  Engine, and the addresses are in `RiotTexture.c` and `RiotButtons.c`. Not yet proven in play.

### 0.6.32a - 29 November 2026 (test build, not a release)

- Ties That Bind: a hint can now name the pad. The expander (`0x40E8D0`) keeps its per-device lists in a stack array
  of two, which ends at the return address, so the lists were moved to a buffer of RiotFix's with room for three and
  every access re-cut in place (the same method as The Suffering's; three sites used a one-byte displacement and
  needed the instructions around them re-cut, see the comment above `TtbHintListPatches`). The expander's two
  string calls (`0x40ECDA`, `0x40ED78`) are redirected so the pad's buttons are spelled in the family's own words.
  No icons yet: that needs the font loader and the texture registration of this game (RiotButtons, RiotTexture).
- Every site is checked against the bytes expected before any is written; on a mismatch the pad stays out of hints
  and the log says which address.

### 0.6.31 - 29 November 2026

Release of the 0.6.31a to 0.6.31r builds, all confirmed in play: the Ties That Bind controller port (analog walk, pick-up
and swap on the Cycle Weapon button, right-stick camera, rumble) and the map screens of both games (zoom limit
`[Map] ZoomMax`, D-pad list, left-stick pan, right-stick zoom). The notes of each test build follow.

### 0.6.31r - 29 November 2026 (test build, not a release)

- Ties That Bind: rumble. The mixer (`0x4108F0`) has the same shape as The Suffering's: it asks whether the device is
  in the list at manager+0x6C (length at +0x74) and then calls the device's slot 19 with the two motor levels. The pad
  is now listed there in this game too, and `[Controller] Rumble` (default 1) is no longer forced off.

### 0.6.31q - 29 November 2026 (test build, not a release)

- Ties That Bind: the move stick walks by how far it is pushed (the Left Shift key's action, 0x400, as `AnalogWalk`
  does in The Suffering; `[Controller] TtbWalk`), and the Cycle Weapon button also picks up and swaps the weapon under
  the player (Pickup Weapon, 0x44F, the Z key's action; `[Controller] TtbPickup`, which was off before).

### 0.6.31p - 29 November 2026 (test build, not a release)

- Ties That Bind: the map and archive screen zooms in further as well (`[Map] ZoomMax`, 3 by default; the game's own
  limit is 1), the same change as in The Suffering.

### 0.6.31o - 29 November 2026 (test build, not a release)

- The Suffering: on the map screen the d-pad up and down step through the list of maps, the left stick moves the
  view (`[Controller] MapPan`) and the right stick zooms. Ties That Bind already had the stick for the position and the
  zoom (0.6.31h); its d-pad and Triangle are unchanged.

### 0.6.31n - 29 November 2026 (test build, not a release)

- The Suffering: the map screen zooms in further with the mouse wheel (`[Map] ZoomMax`, 3 by default; the game's own
  limit is 1). Only the two instructions of the map's zoom limit are changed, not the constant they read.

### 0.6.31m - 29 November 2026 (test build, not a release)

- `[Debug] LogActions`: every distinct place in the game that reads a mouse wheel notch (a value of 2 or more) is
  logged once with its call chain, not only the first question about each action.

### 0.6.31l - 29 November 2026 (test build, not a release)

- `[Debug] LogActions`: the "calls:" list also takes return addresses inside the game's .rfl (written as `rfl+offset`),
  scans further up the stack and lists up to 10, so the screen method that asks about an action shows up.

### 0.6.31k - 29 November 2026 (test build, not a release)

- `[Debug] LogActions`: besides the immediate caller, the first question about an action lists the call sites above it
  ("calls: ..."), found by scanning the stack for return addresses. A heuristic, to be checked in the disassembler.

### 0.6.31j - 29 November 2026 (test build, not a release)

- `[Debug] LogActions` now says where in the game's code each action is first asked from ("from 0x......"), so the
  function that handles an action can be found without searching for its id.

### 0.6.31i - 29 November 2026 (test build, not a release)

- Ties That Bind: the left stick moves the map on the archive screen (actions 0x414 to 0x417, `[Controller] TtbPan`).
  A test: the ids and their order are deduced, not measured.
- Measured in the 0.6.31h log: the right stick zooms that screen (0x410 and 0x411 answered 1.0 from pad inputs 6 and 7).

### 0.6.31h - 29 November 2026 (test build, not a release)

- Ties That Bind: First Person (d-pad up in the default layout) is now bound to 0x3ED, the left Control key's action.
- The right stick up and down zoom the archive and document screens, as the mouse wheel does (0x410 and 0x411;
  `[Controller] TtbZoom` swaps them if the direction is wrong).
- Measured in the 0.6.31g log: Circle (0x44A) is asked in the interface's screen set and answers there; it was never
  asked in play, where the attack, jump, throw and reload actions are not seen either (the engine reads them by a
  path the action log does not watch), so the log cannot confirm Secondary Attack.

### 0.6.31g - 29 November 2026 (test build, not a release)

- Ties That Bind's own ten layouts (the five PS2 and the five Xbox ones, `[Controller] Layout`, default `ps2doublestick`)
  replace The Suffering's table: Reload on the d-pad down, Cycle Weapon on its own button (Square in the PS2 Double Stick;
  the d-pad right no longer switches weapons there), Cycle Thrown, Secondary Attack and Crouch per layout, Left Handed
  swaps the sticks and Single Stick turns with the left stick.
- First Person and Pickup Weapon have no known id yet: `TtbFirstPerson` and `TtbPickup` take one to try (0 = unbound).
- Measured in play (0.6.31e/f): L1/R1 switch screens, Triangle does nothing, the camera pairs and signs are right.

### 0.6.31f - 29 November 2026 (test build, not a release)

**Controller**

- Ties That Bind: L1 and R1 go to the previous and the next screen in the map, documents and archive screens, as Numpad 4
  and Numpad 6 do (actions 0x44C and 0x44B).

### 0.6.31e - 29 November 2026 (test build, not a release)

**Controller**

- Ties That Bind: Triangle is the menus' cancel as on the console, bound to the action Escape asks for in a menu
  (0x421). In play it stays Insanity; whether it also pauses there is what the test of this build shows.

### 0.6.31d - 29 November 2026 (test build, not a release)

**Controller**

- Ties That Bind: the main menu's list moves with the pad (its up and down are actions 0x40E and 0x40F, which the
  keyboard's arrows asked for in the log), and Enter's and Escape's other actions are bound to Cross and Start.
- Ties That Bind: a second table of bindings, the fixed one the interface reads, gets a pad record beside every record of
  Enter (Cross) and Escape (Start). It is the test of a reading - the menu selects with the keyboard's Enter through
  actions the log never shows - and `[Controller] TtbSecondTable=0` turns it off to tell the two parts apart.
- Escape being the pause in play too, Triangle is not the menu's cancel here: Start is.

### 0.6.31c - 29 November 2026 (test build, not a release)

**Controller**

- Ties That Bind: the game closed the moment a bound action was looked up for a hint. Its hint expander keeps one list
  per device in a stack array that holds two, and the pad is the third; as in The Suffering, a record of device 2 or
  above is now skipped there (`[Controller] FixHintDeviceList`). The pad is not named in hints in this game yet.

### 0.6.31b - 29 November 2026 (test build, not a release)

**Controller**

- Ties That Bind, second stage: the pad is bound. Walking and strafing, the action buttons (attack, jump, throw, reload,
  use, insanity, flashlight, crouch), the menu (accept, back, cursor), the map and the weapon changes answer to the pad,
  by the game's own ids (see Docs/PadPort.md section 8). The camera is left alone until `[Controller] TtbLook` is given
  its four ids, and the attack id is a deduction that `[Controller] TtbAttack` can change: both are what this build is
  for. Walking speed by stick push, the button names in hints and rumble are not in yet.
- The table of bindings is built in RiotFix's own memory, with records of 24 bytes.

### 0.6.31a - 29 November 2026 (test build, not a release)

**Controller**

- Ties That Bind, first stage: the pad becomes the third input device of the engine, as in The Suffering, with the
  device array moved and every reference to it patched (24 fields and 6 bounds read from the executable). Nothing is
  bound to it yet and rumble is off, so the game cannot play differently; the log says whether the array moved and
  whether the pad was read. `Bindings` is forced off in this game until the allocator and the records are known.

### 0.6.30 - 29 November 2026

**Audio**

- Ties That Bind under DSOAL: the game's own reverb is carried to EAX 3.0 instead of being lost (`[Audio]
  EngineReverbThroughEax`, default 1, with `Reverb=off`). The game's `SetFX` is answered without asking DirectSound,
  which has no effects, and the room it writes is sent to the EAX listener. The level the game asks for is quiet and
  was almost inaudible, so `[Audio] EngineReverbBoost` (default 2500 mB) raises it before it is sent; 0 = the game's own.
- `[Debug] LogReverbWrites=1` logs every write the game makes into the reverb (buffer, its volume, room level).

### 0.6.29 - 29 November 2026

**Audio**

- Ties That Bind, with "Use 3D Sound Buffers" on: a timed sound no longer lives half a second past its end
  (`[Audio] FixVoiceEndDelay`, default 1). The dialogue queue moves on once the sound is gone, so every voice
  waited that half second for the next.
- Ties That Bind, same setting: a short sound is let go when it ends instead of about 2.5 s after it began
  (`[Audio] FixSoundTailHold`, default 1). Measured on the moans of `00a_Prison_Riot` (`000a0458` then `000a045f`):
  2500 ms between them before, 718 ms now, 687 ms with the box off. No short sound is left at the 2.5 s mark any
  more (none of 47 in the log; before, nearly all of them were). The reverb tail is judged by ear, not measured.

Debug

- `[Debug] LogStatusMinimum` sets how long a sound has to be for its status polls to be logged, and `LogAudio` with
  `LogStatus` also writes each Release and the position polls of a sound, with the time since its Play.

### 0.6.28c - 28 November 2026 (test build, not a release)

Display
- With `ThirdPersonFieldOfView` set, a cutscene no longer drags the field of view along when the picture goes back to
  4:3 and returns to widescreen: the lens that the field of view asked for is left as it is. Measured in the log
  (lens 96.69 kept through four changes, where it used to become 72.52); still to be confirmed by eye.

Debug
- `[Debug] LogAudio` also writes where the game says the player is listening from: position, direction and the
  distance, doppler and rolloff factors, sampled so a long walk fits in the log.

### 0.6.28 - 23 November 2026

**Controls**

- The controller is named in the game's hints. Until now a hint said "Use Mouse4, Enter or E to open lockers" and
  left the pad out, however the pad was bound, because the fix for the hint crash of 0.6.13 bought its safety by
  refusing the pad's bindings outright. The array those bindings are collected into is now RiotFix's own and has
  room for three devices instead of the two the game built on its stack, where a third wrote over the function's
  exception record - which is what the crash was. Twelve places in that one function are rewritten, each inside
  the space it already had.
- The names are RiotFix's, and they follow the pad you are holding: Cross, Circle, L1, R1, SELECT on a
  PlayStation pad; A, B, LB, RB, BACK on an Xbox one; A, B, ZL, ZR, +, - on a Switch one. The game's own table
  has only PlayStation 2 wording - the PC release never shipped the Xbox file's words - so the text comes from
  the plugin instead of from the game, with the game's string machinery still doing the work. The pad names
  itself; `[Controller] ButtonNames` can name a family by hand (`generic`, `xbox`, `playstation`, `nintendo`) or
  turn it off and leave the game's own names in place.
- The button pictures are not in yet. The console drew a small icon for the four face buttons instead of
  spelling them, and the machinery for that is intact in the PC build - the font is asked whether it has a glyph
  for the button, and a hint draws it if it has - but no font of the PC data carries one, so every button is
  spelled for now. Proven with a font built by hand carrying the console's glyphs; `Docs/PadPort.md` stage 4.

**Audio**

- The log now says which `dsound.dll` the game is actually using, and asks that DirectSound, on the machine it is
  running on, whether it speaks EAX - the EAX 2.0 and 3.0 listener and buffer property sets, and whether each can
  be set or only read. A wrapper in the game's folder (DSOAL, IndirectSound) answers DirectSound's calls through
  something else, and the two ways of asking for reverb are not the same way: these games use `SetFX` with a DMO,
  while a wrapper of that kind implements EAX through `IKsPropertySet`. Nothing is carried across yet - this
  measures whether it could be.
- A sound stopped near its end is no longer reported as cut off. The measure was the percentage played, which
  calls a 356 ms sound with 39 ms left "89% in" and counts it as a defect; it is now the milliseconds still to
  play, and the log prints that number. In one session nine of twenty reported cuts were this - all of them
  leaving 34 to 44 ms, which is a sound reaching its end and being stopped on the next update.
- The "city" reverb environment works again. Windows' own dsound.h gives that preset a late-reverb level above
  the maximum the same header defines, so EAX refused it outright and the environment fell silent; every value
  is now held inside the documented range before it is sent.
- The reverb can now be asked for through EAX, which is what DSOAL offers in place of the DirectSound effects
  it does not implement. Anyone running DSOAL had no reverb at all; now they do, and because EAX sets the room
  once for every 3D sound instead of per buffer, no sound has to be moved into software to carry it.
- RiotFix stops asking for reverb once DirectSound has refused an effect outright (DSERR_FXUNAVAILABLE). It was
  asking for every sound and being refused for every sound, and each request forced its buffer into software for
  nothing. Affects anyone running DSOAL, which implements EAX but not DirectSound effects.
- The log now says who asked for a sound to stop, and whether a fade was asked for with it. The engine's stop
  takes a fade time in seconds and three of the four places that use it push a literal zero, so a sound that ends
  halfway through was not faded out - something asked for silence at once. Each of the four is a different cause,
  and the log now names which one, for both of the engine's stop entry points - the one that takes a sound
  handle and the one that takes the sound itself - and whether the sound it asked about still existed.
  Diagnostic only, behind `[Debug] LogAudio`; the game is left to do exactly what it did.
- `SetFX` now says in the log where the game asked for its effect and what DirectSound answered for it, effect by
  effect. The results array was being passed straight through unread, and when the game supplies none, nobody read
  anything; RiotFix now lends one. An effect asked for in hardware is now asked for in software instead, hardware
  effects having not existed on Windows since Vista.

**Settings**

- A switch written as a word - `true`, `yes`, `on`, `enabled`, and their opposites - is now read as one. It used
  to be read as 0 and the feature stayed off, with nothing in the log to say why, which is the worst kind of
  wrong: the line is in the file, spelled correctly, and reads as "on". No file that already worked changes
  meaning, because every one of those words parsed as 0 before.

**Debug**

- `[Debug] LogHintExpander` measures the engine code that turns a hint's marker into the keys bound to it: how
  many calls are inside it at once, how deeply they nest, which thread they are on and who calls them. It only
  counts; the game is unchanged. Its answer is what allowed the array above to be a fixed piece of memory
  instead of a new one per call.
- `[Debug] LogFonts` reports each font the game loads - its resource, how many glyphs, how many texture pages,
  its line height - and asks it whether it has a glyph for each controller button. That is the question that
  decides whether a hint can show a button as a picture, and it answered no for every font of the PC data.

### 0.6.26 - 21 November 2026

**Widescreen**

- A field of view far wider than the one asked for, after the first cutscene of a new game, with
  `ThirdPersonFieldOfView` set and `OriginalCutsceneFraming=1` (issue #2). Two mechanisms were working against
  each other: cutscene framing changes the lens by multiplying whatever each camera currently holds, while the
  chosen field of view is written as an absolute angle - and that angle was always converted as though the
  widescreen lens constant were in force, including during a cutscene, when it is not. The level sets its angle
  while the opening cutscene has the view, so the camera already carried the widescreen correction, and the
  handover at the end of the cutscene applied it a second time. The angle is now converted against the constant
  actually in force, which is the same number as before whenever no cutscene is involved. Loading a save was
  unaffected and still is: there the level's call happens with no cutscene in the way.

### 0.6.25 - 16 November 2026

**Shader**

- The shader settings have a section of their own, `[Shader]`: `BlackAndWhite`, `ColourGrading`,
  `Saturation`, `Contrast`, `ConsoleRange`, `ShaderFile` and `ShaderReloadKey`. They arrived in `[Display]`
  one at a time and had outgrown it. An .ini that still has them under `[Display]` keeps working - each key
  is looked for in `[Shader]` first and in ``[Display]` only if the new section does not answer - and the log
  says once that the old section is in use. `RefreshRate` stays in `[Display]`, having nothing to do with
  shaders.

- `Saturation` and `Contrast` above 1.0 were doing nothing at all. The .ini offered a range up to 2.0 and the
  code accepted it, but a pixel shader of this version takes no constant outside -1 to 1, and one that holds
  such a constant is refused when it is created - without an error, because the engine simply keeps the shader
  it already had. So the setting read as ignored rather than as broken. Each constant is now written as half
  of its value and doubled back by the instruction itself, which reaches 2.0 with every constant legal. The
  range the .ini promises is now the range that works.
- A shader of your own, `[Display] ShaderFile`. A bare name is looked for in a `CustomShader` folder beside
  the game; an absolute path still works. The engine resolves shader names against its own folder, so a name
  that stays inside it needs none of the climbing the temporary folder required.
- `[Display] ShaderReloadKey` reloads the scene shader while the game runs, through the engine's own loader.
  Edit the `.psh` in a text editor, tap the key, and the change is on screen. It reloads all twenty shaders
  and does not free what it replaces, so a long session leaks a little; off unless asked for.
- `ColourGrading=1` with a shader that could not be installed turned the picture black and white instead of
  leaving it alone, because the field that switches the slot on was being written whether or not the slot held
  our shader.

### 0.6.18 - 16 November 2026

**Display**

- A colour shader of RiotFix's own over the scene: `[Display] ColourGrading=1` with `Saturation` and
  `Contrast`. It mixes towards the same NTSC grey the game's own black-and-white shader uses, so grey is the
  shade the game itself would pick. The heads-up display keeps its colour, as with black and white.
- Two builds crashed before this one worked, both of them calling the engine's shader assembler directly on an
  interface read out of its call site. The third does not call it at all: the engine loads every name in its
  own table with its own code, so RiotFix writes the source to the temporary folder and changes one name. The
  name has to be relative, because the resolver concatenates it onto the game's folder with no case for a
  drive letter, so it is built as a climb out of that folder; both must be on one drive, and the log says so
  when they are not.

### 0.6.14 - 15 November 2026

**Display**

- Black and white, `[Display] BlackAndWhite=1`. Not a filter of RiotFix's own: the engine loads a
  black-and-white pixel shader every run and draws the scene with it when one field in the renderer is set -
  which is what the game's own security monitors do. On the console the same field is the Murnau Mode cheat,
  entered as a controller button sequence this build never had a controller for, so it has been loaded and
  unreachable since release. The heads-up display keeps its colour, because the shader sits on the scene pass
  rather than on the finished frame.

### 0.6.13 - 15 November 2026

**Controls**

- Walking by pushing the stick part way, as the console does it, instead of always running. The engine already
  worked out a player's speed as one minus the value of its walk action, so the pad answers that action with how
  far short of the edge the stick is; at rest it answers nothing, so the keyboard's walk key still decides.
  `[Controller] AnalogWalk=0` goes back to always running.
- Rumble, which this version of the game never had. The mixer was there and complete, but nothing on the PC ever
  listed a device with it, so it never ran. The pad now lists itself, and the strength comes from the game's own
  mixer at the ceiling the console used.
- Menus close with the top button rather than the right one.
- A crash of the game's own making, where a hint that names an action pair ("use the ladder controls to rotate
  the crank") collected bindings into an array built for two devices and wrote past it once a third existed.

**Display**

- The heads-up display no longer sits in its old position during a level's opening fade and jump to the new one
  when the fade ends.

**Debug**

- A bug-reporting guide, `Docs/Reporting.md`: what to say, which file answers what, and when a full memory dump
  is needed.
- `[Debug] FullCrashDump` writes a dump holding the whole of the game's memory, for a crash the ordinary one
  cannot explain.
- RiotFix could silently drop its own per-frame work when its table was full, which is what stopped the
  screen-text watcher from ever running even with the option on. The table is larger and a refusal is now
  written to the log.

**Modding**

- The game's string file is documented: `COMMON\System\System.xdu`, an `SRSC` header, UTF-16 text with a
  16-bit byte length, and a table of 14-byte records at the end carrying each string's id, offset and length.
  The number SurrealEd shows for a string is that id less one.

## Still Open

- Audio with DSOAL: HRTF makes the 2D menu sounds dull and gave no gain in play, so the plain DSOAL package (no HRTF)
  is the one to use; the reverb through EAX there was judged good by ear. Ties That Bind has not been tried with DSOAL.
- The interface sound `5_0001` (1.14 s) is never played on the main menu, with or without RiotFix or DSOAL: the game
  does not ask for it. Which action should play it is not known.

- Wide screens: parts of the scenery vanish at the sides (the cells of the first level, for example), only outside
  4:3. The two attempts so far (widening the culling and forcing portals open) did not fix it.
- A separate first-person field of view does not exist in The Suffering yet.
- Controller in Ties That Bind: not tested in play yet. The hints name the pad in The Suffering only; the same
  function exists in Ties That Bind at its own addresses and has not been read yet.
- A hint spells the pad's buttons rather than drawing them. The console drew the four face buttons as small
  icons, and the engine still knows how, but no font of the PC data carries a button glyph - the texture is
  there, the glyphs that point at it were dropped. Putting them in memory, with artwork per family, is stage 4
  of `Docs/PadPort.md`; it needs PlayStation and Switch artwork that does not exist in the game.
- Six keyboard keys in a hint - BackSpace, Tab, Q, W, U, I - would draw a controller icon instead of their own
  name, in the original game as much as with RiotFix, if any font carried the button glyphs. The font is asked
  about a code before the name is resolved and knows nothing about which device the code came from, and those
  six scancodes collide with the console's button codes. Harmless today, because no font of the PC data has
  them; it has to be answered before stage 4 adds any.
