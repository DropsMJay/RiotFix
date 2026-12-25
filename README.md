# RiotFix

Runtime fixes and improvements for **The Suffering** (2004) and **The Suffering: Ties That Bind** (2005), PC versions (addresses checked against the GOG executables).

RiotFix is a `dinput8.dll` proxy (or `.asi` plugin) that patches the game in memory at start-up. **No game file is changed.** Every patch checks the original bytes before touching anything, and anything that does not match is skipped and written to `RiotFix.log`. To undo everything, delete the files you copied.

It comes with **RiotFix Launcher**, a small window that edits the settings, starts the game and checks whether the executable can use 4 GB of memory, and, when built with Dear ImGui, a window of its own inside the game (Insert key) with live sliders.

> Work in progress: feedback welcome, see [Testing](#testing). Features marked *experimental* have not been tried in play by many people yet.

## Installation

**With an .asi loader** (recommended if the game already has one): copy `RiotFix.asi` and `RiotFix.ini` to the folder where the loader looks for `.asi` files (the exe folder or `scripts`).

**Without a loader:** copy `dinput8.dll` and `RiotFix.ini` to the game folder (next to `Suffering.exe` / `SufferingTTB.exe`).

Do not use both at the same time, and do not overwrite an existing `dinput8.dll` (it may be the `.asi` loader itself).

Copy `SDL3.dll` beside it too: controllers are read through SDL3. Without it RiotFix still works, with no controller.

Copy `RiotFixLauncher.exe` into the game folder as well, if you want the launcher.

Use the `RiotFix.ini` of the game you have: the package carries `RiotFix.PIH.ini` (The Suffering) and `RiotFix.TTB.ini` (Ties That Bind), the recommended settings of each. Copy the one you need over `RiotFix.ini`. **An older `RiotFix.ini` is not read any more** (every setting now starts with a letter for its type, and the old names are gone): replace it with the new one.

The `Presets` folder has ready-made sets of graphics settings (`Default`, `FullHD`, `4K` for The Suffering; `TTB Default`, `TTB FullHD`, `TTB 4K` for Ties That Bind). Take the values you want from one of them: they are not read by themselves.

Every run writes `RiotFix.log` next to the plugin, starting with a `[machine]` block (processor, memory, Windows, graphics card and driver).

All options live in `RiotFix.ini`; each one is documented there. `0` / `1` turn a fix off / on.

Fixes with no reason to be turned off are always on and are not listed in `RiotFix.ini`. Each still reads its old
key, so one that misbehaves on a given machine can be turned off by adding that key with `0`:
`[General]` iSkipFrameDebugOutput, iSkipRegistryFlush, iSkipDirectPlayCheck, iFixDiskSpace, iFixLoadingDeadlock;
`[Video]` iConventionalMessageLoop, iWaitInConfigurationDialog, iAllResolutions, iDpiAware, iFixFrontBufferCopy, iFixInventoryIcons; `[Mouse]` iPreciseTime, iCursorDirect, iCursorPreciseTime;
`[Audio]` iSoftwareBuffers, iFixUnplacedSounds, iCarryEngineReverb; `[Debug]` iCrashLog;
`[Sdl]` Enable. `[Audio]` Voices / iThreeDimensionalVoices (64 / 32) and fAudibleDistance (1000000) are fixed the same
way; `0` gives the game's own value back.

## RiotFix Launcher (experimental)

`RiotFixLauncher.exe` sits in the game's folder and works for both games.

- A tree of categories (Graphics with Shadows, Lighting, Ambient Occlusion, Bloom, Fog, Particles and more; General; Video; Interface; Audio; Controller; Modding), each page with its switch first and its settings in alphabetical order, with the comment of each setting under the list. Switches are check boxes, and settings with a few values are drop-down lists: the refresh rates and anti-aliasing levels your screen and card offer, the sound devices Windows lists, the reverb environments, the controller layouts. One **Shadow Type** list sets every shadow at once (Sharp, Smooth, Soft, PCSS, Rotated). Numbers come with suggested values (field of view, frame rate 30 / 45 / 60 / 90 / 120, dead zone...), and "Other value..." lets you type any number.
- **Resolution and Windowed** (The Suffering): the game's own saved settings, from the list of sizes your screen offers.
- **Colour** settings (the text outline) open the Windows colour picker.
- **Memory:** it reads the *Large Address Aware* flag of the game's executable and says whether the game can use 2 GB or 4 GB. If the flag is off, it offers to turn it on, keeping a copy of the original as `<exe>.orig` first. On 32-bit Windows the flag only helps with the 3 GB boot option.
- Save changes only the lines you changed in `RiotFix.ini` (everything else, comments included, stays as it was) and keeps `RiotFix.ini.bak`. *Save and play* starts the game.
- It never checks for updates and sends nothing anywhere.

More in `Docs/Launcher.md`.

## Features and fixes

### Widescreen (`[Video]`)
- **Hor+ field of view:** wide screens show more at the sides instead of cutting the top and bottom. Cutscenes keep the game's own framing.
- **`fTPFOV` / `fFPFOV`:** set the horizontal field of view in degrees for any resolution, with `iWidescreen=1` (first-person option: Ties That Bind only). The ini lists the games' own angles for each screen shape.
- **HUD kept at its original proportions (`iOriginalHUDPos`)** and anchored to its side of the screen instead of being stretched; menus sit in a centred 4:3 box, loading screens included. It also works with `iWidescreen=0`.
- **HUD stays at the sides behind the pause menu**, and the Ties That Bind health bar, ammunition and weapon panel are placed per element.
- **`iFixInventoryIcons`** (The Suffering): the 3D weapon icons in the inventory landed beside their square and got hidden behind the scenery (a bug of the original game, at any resolution).
- **`iOriginalCutsceneFraming` / `iCinematicBlackBars`:** cutscenes keep the field of view they were framed with, and their black bars can be kept or removed.
- **`fDocumentsScale` / `fDocumentsZoom`:** notes, photos and maps on the archive screen take the same share of the screen at any resolution, and the map screen zooms in further.

### Display and window (`[Video]`)
- **`iAllResolutions`:** lists every resolution the graphics card offers, in full screen and in windowed mode.
- **`iRefreshRate`:** the full-screen refresh rate.
- **`sVSync`** (*experimental*): vertical sync, whatever the game's own configuration says: `game`, `on` or `off`.
- **`iBorderless`:** in windowed mode the window has no border or title bar, keeps the size of the chosen resolution and is centred.
- **`iConfineCursorToScreen`, `iHideCursor`, `iIdleWhenInactive`, `sTitle`:** the cursor stays inside the window, Windows' own cursor is hidden over it, the game sleeps while inactive instead of using a whole core, and the title bar has the game's name and the RiotFix version.
- **`iDpiAware`:** Windows no longer scales the game window on scaled desktops.
- **`iConventionalMessageLoop`, `iWaitInConfigurationDialog`, `iFixFrontBufferCopy`:** Windows no longer flags the game as "not responding", the configuration dialog no longer uses a whole core, and a screen copy that closed the game is skipped.

### Graphics (`[AdvancedVideo]`, `[Shader]`, `[Fog]`, `[Particles]`, `[Water]`)
Each game's recommended ini (`RiotFix.PIH.ini`, `RiotFix.TTB.ini`) says which of these it turns on.

**Image quality**
- **Anti-aliasing (`sMSAA`):** the game's own Anti-Aliasing list does nothing. With 2 to 16 here the picture is really multisampled (the most your card offers up to that number).
- **Anisotropic filtering (`iAnisotropicFiltering`):** 2 to 16 keeps floors and walls sharp at a slant.
- **Bloom (`iBloom`):** 0 = off, 1 = the game's own bloom, 3 = *Enhanced*, a bloom of RiotFix's own (`fBloomIntensity`, `fBloomThreshold`, `iBloomLevels`, `iBloomMask`). Enhanced has been tried in The Suffering; Ties That Bind's recommended ini uses the game's own.
- **Ties That Bind, the PlayStation 2 look (`iPostProcess`):** the opening newsreel's large blurred glow and yellow tint, and the game's own bloom everywhere. The game only builds the buffers for that when its post-process flag is on before its renderer is set up, which does not happen with `iLoadWaitMs=1`; with `iPostProcess=1` RiotFix turns the flag on at start-up, so loading stays fast.
- **Ambient occlusion (`fAmbientOcclusion`):** corners and creases darken where nearby geometry would shade the ambient light (`fAmbientOcclusionRadius`, `fAmbientOcclusionBias`, `fAmbientOcclusionSmoothing`, `iAmbientOcclusionResolution`).
- **Fog:** `iVolumetric` adds a depth fog of RiotFix's own (thicker low and far; `fVolumetricVisibility`, `fVolumetricFalloff`, `fVolumetricBase`), and `sType = radial` computes the game's fog on the distance to the camera instead of the depth, so things at the edge of the screen fog like those at the centre.
- **Soft particles (`iSoftParticles`):** big sprites (smoke, steam, splashes) fade where the scene touches them instead of cutting a hard line.
- **Water reflection (`[Water] iReflection`):** 4 = planar: the scene is drawn again mirrored about the water's plane, so it also shows what the camera does not look at. `sReflectionTextures` lists the textures that are water. Strength, distortion and limits are in the same section.
- **`[Shader]`:** the picture in black and white, saturation and contrast (`iBlackAndWhite`, `iColourGrading`), `iConsoleRange` (the 16-235 range a console sends to a television) and `sShaderFile` for a shader of your own.
- **Fresnel (`iFresnel`):** a rim light on characters that takes the character's own texture colour (`sFresnelPackages`, `fFresnelPower`, `fFresnelStrength`, `fFresnelLight`; single textures with `sFresnelTextures` and `sFresnelExcludeTextures`).

**Shadows and the flashlight**
- **Sharper shadows (`iDynamicShadowsResolution`):** shadow texture size per character and side of the flashlight's depth map (original 256, up to 2048), with a matching depth buffer. **Soft shadows** (`fSoftShadows`, `iSoftShadowsSamples`), `fShadowOpacity` (the game's shadows were fully black in dark places), fade distance, who casts and who receives shadows (`iShadowCasters`, `iObjectsReceiveShadows`), minimum light angle. Both games.
- **The flashlight per pixel (`iPerPixelLightning`):** the pool of light is round instead of a diamond on coarse floors. The same switch, in The Suffering, lights the scene's other lights per pixel.
- **The flashlight's shadow (`iFlashlightDynamicShadow`):** characters cast a shadow in its light. In Ties That Bind the shadow also falls on the world (`iFlashlightWorldShadow`): ground, walls, and the fence as a caster. The edge is chosen with `iFlashlightShadowFilter`: 0 staircase, 1 smooth, 2 soft (4x4 block), 3 **PCSS** (softer the farther the shadow is from what casts it), 4 **Rotated** (a fine grain instead of steps). `iFlashlightShadowCascade=1` adds a second, finer depth map for what is close to the light (off by default: it costs a second pair of maps). Walls with a painted sign or a blood decal keep their depth map whole (`[Debug] ShadowMapAlphaCut`, on).
- **Volumetric lightning (`fVolumetricLightning`):** the flashlight's beam through the air, cut by objects, and the glow of lamps and fires.
- **The Suffering:** `iFlashlightCone` makes the cone close or open near a wall; `fFlashlightLength` and `fFlashlightRadius` change how far and how strongly the flashlight reaches.
- **The Suffering:** large shadows no longer fill the small texture cache, which made the game crash.

**Distance**
- **Draw distance (`fCullingRenderDistance`):** objects and their props are drawn from farther away, including the props of a cell seen through a barred door. `fCullingWindowWidth` stops scenery at the left and right edges of a widescreen picture from appearing only when the camera turns.
- **Level of detail (`fLODRenderDistance`):** characters and objects keep their full mesh at longer distances.

### Interface (`[Interface]`) and mouse (`[Mouse]`)
- **`fInterfaceScale`:** one size for the HUD, its text and the mouse cursor (1 = the game's, up to 3).
- **Text outline:** an even outline around the text instead of the game's offset shadow (`fFontThickness`, `sOutlineColor`).
- **Mouse:** `iPreciseTime`, `iCursorDirect` and `iCursorPreciseTime` stop frames from losing or repeating mouse movement and the menu cursor from jumping.

### Controller (`[Controller]`)

The PC versions never had controller support.

- The five console layouts of each game (`sLayout`), sticks to move and look, every action on the buttons, menus (cross accepts, triangle goes back, the right stick scrolls long lists), keyboard and controller at the same time.
- **Vibration (`iRumble`)** and **Aim Assist (`iAimAssist`)**, which the console versions have.
- Walking by pushing the stick part way, as the console does.
- Hints name the buttons of the pad you hold (PlayStation, Xbox, Nintendo: `sButtonNames`), and the Ties That Bind controller is also proven in play.
- Dead zone and look speed, stick inversion, and the map zoom works with the right stick.

Controllers are read through SDL3 (`SDL3.dll` beside the game).

### Audio (`[Audio]`)

The engine turns a sound down twice before DirectSound is ever asked, and a sound refused in either place leaves no
trace in any log of the sound card. Both were found by hooking the engine's own play request (`SUFFERING.EXE+0x441410`,
slot 40 of the sound system) and counting what it answered.

- **`Voices` / `iThreeDimensionalVoices`** - the engine gives itself 20 voices and 8 placed in 3D, decided when
  hardware mixing still existed. **Measured: with the game's own numbers, 3765 of 4032 real sound requests were refused for want of a
  voice - 93.4%. With 64 and 32, 6 of 279 - 2.2%.**
- **`fAudibleDistance`** - past a limit of about 102400 units the engine refuses a sound outright unless it is marked
  always audible. Measured: 5 refusals of 14 with the game's limit, 0 of 15 at 1000000.
- **`iFixUnplacedSounds`** - the sounds a cutscene sequence plays are made with 3D control but never given a position, so they
  were attenuated by something like 123 dB: they played, DirectSound reported success, and nobody heard them.
- **`iSoftwareBuffers`** - every 3D sound was asked for with `DSBCAPS_LOCHARDWARE` and Windows has had no hardware
  mixing since Vista: 4406 failures in one logged session, 0 with this on.
- **Reverb.** Ties That Bind asks DirectSound for the reverb its levels choose, but Windows 11 no longer registers that effect; RiotFix hands it another (`iCarryEngineReverb`). Under DSOAL the game's own reverb goes through EAX 3.0 (`iEngineReverbThroughEax`, `iEngineReverbBoost`). The Suffering gains a reverb of its own, always the stone corridor.
- **Ties That Bind, with "Use 3D Sound Buffers" on:** voices and moans follow each other on time (`iFixVoiceEndDelay`, `iFixSoundTailHold`): each sound was held for half a second after its end, and a short one for about two and a half seconds after it began.
- **Ties That Bind, the combat music of an enemy wave:** it was silent until the event ended, because its sound category (2) rests at full attenuation and only a scripted sequence opened it. RiotFix opens it while a sound is in it and closes it again afterwards (always on; `Docs/Audio.md`).
- **`sAudioDevice`** (*experimental*): the device the sound plays on, by the name DirectSound lists it under. Empty = the game's own choice.

`Scripts/NameSounds.py` writes the package and record of each sound next to the sizes in `RiotFix.log`. `Docs/Audio.md` has the whole picture.

### Stability and system (`[General]`)
- **`iSkipDirectPlayCheck`:** the game starts on Windows 8 and later without the "DirectX is not installed" prompt.
- **`iMaxFrameRate`** (`[Video]`): caps the frame rate (60 by default). Both games misbehave above 60: the physics and some animations follow the frame time with no cap of their own.
- **`iFixLoadingDeadlock`:** level loads could hang on multi-core processors.
- **`iLoadWaitMs`** (Ties That Bind): the game sleeps 200 ms after each resource it already has, which froze the start of a level for about 5 seconds; 1 by default, 0 gives the game's 200 ms back.
- **Direct3D Reset:** the first frame after a Direct3D Reset no longer crashes: the flashlight shadow's resources are made again first.
- **`iFixDiskSpace`:** with a lot of free disk space the game misread the value and could refuse to save.
- **`iSkipRegistryFlush`, `iSkipFrameDebugOutput`:** skip forced registry flushes and an empty debug message sent every frame.
- **`iSkipIntro`:** skips the start-up logo movie.
- **Ties That Bind:** an object that reached the draw with no model crashed the game (seen with blood on a cabinet); it is skipped now. The same guard (`iMaterialGuard`) covers the crash when an enemy grabs the character and the button sequence starts (an empty entry in a model's material table): the draw of that model is skipped for that frame. Tried in play against a grab: no crash; the cause is not proven.

### Modding (`[Modding]`)
- **Bigger resource caches:** the budget of each cache (models, textures, animations, sounds, strings, lighting...) can be raised, so the game unloads and reloads resources less often.
- **Mod loader (`iModLoader`):** textures (`.dds`, first game) and model chunks (`.bin`, both games) found in the `mods` folder next to the game's .exe replace the game's own as they load; no game file is changed. Ids differ between the two games: keep each game's files in its own folder. `iLogLoadedFiles` and `[Debug] iDumpChunks` list and dump what the game reads. `Docs/Models.md` and `Docs/Textures.md` describe the formats.

### Diagnostics (`[Debug]`)
- **Crash log:** crashes are logged with location, registers, stack and process memory, and `RiotFix.dmp` is written.
- **Hang watch (`iHangSeconds`, 3 s):** when no frame is presented, the log gets `[hang]` lines for every thread (where it stands, what it waits for) and `[loader]` lines for a long wait in the resource loader.
- **RiotFix window (`iGuiWindow`, Insert key):** live sliders for the numbers used every frame (shadow, ambient occlusion, soft particles, glow, Fresnel...), the frame time and the saved size. It needs a build made with Dear ImGui (`Docs/ImGui.md`).
- Optional logs and measurements for testing (sounds, cameras, HUD, mouse, controller actions, files, memory use, render targets, draws...).

## Testing

When reporting a problem, please include:
- which game (The Suffering or Ties That Bind) and your resolution;
- which build, and the last build where it was right;
- `RiotFix.log` from the game folder, and `RiotFix.dmp` as well if it crashed;
- a screenshot if it is visual - two, if it changes during a transition.

`Docs/Reporting.md` says what each of those answers and why the stack list printed in the log is a sweep rather than a call stack.

Known open items:
- `fFPFOV` is not available in The Suffering: the game uses one angle for both cameras (use `fTPFOV`).
- The launcher's Resolution and Windowed are for The Suffering only.
- The 4 GB flag of Ties That Bind's executable has not been tried in play for long.
- Ties That Bind: with `iShadowBias=400` the flashlight's shadow can show painted graffiti as dark strokes on the wall (it does not at 4096). Seen in two screenshots; not solved yet. `[Debug] sShadowMapSkipShapes` or a higher bias is the way round it.
- Ties That Bind: `iBloom=3` has not been compared with the game's own bloom there.

## Building

Requires MinGW-w64 (i686). Run `Build.sh` (or `Build.bat` on Windows); the output is `Build/dinput8.dll` and `Build/RiotFix.asi` (the same file) and `Build/RiotFixLauncher.exe` (the launcher, from the `Launcher` folder: `Docs/Launcher.md`). The code is C only (plus one C++ file for Dear ImGui, which is optional: `Vendor/imgui`, `Docs/ImGui.md`).

`RiotFix.ini` is the only place options are explained. `RiotFix.PIH.ini` and `RiotFix.TTB.ini` carry each game's recommended values.

`RiotPatch.py` can write the shadow and LOD changes directly into the executable and set its Large Address Aware flag (optional; RiotFix itself changes no file). The launcher does the flag too.

## Credits

- Widescreen and several system fixes follow the methods of **FusionFix / WidescreenFixesPack by ThirteenAG** (MIT), reimplemented in C from the original executables.
- RiotFix's own window (Insert key) is drawn with **Dear ImGui by Omar Cornut and contributors** (MIT), https://github.com/ocornut/imgui, built and linked into `dinput8.dll` / `RiotFix.asi` when `Vendor/imgui` is present (`Vendor/README.md`, `Docs/ImGui.md`). Its licence text is in `ThirdPartyLicences.txt`, which goes with every release.

## Licence

MIT. The third-party software RiotFix uses keeps its own licence: see `ThirdPartyLicences.txt`.
