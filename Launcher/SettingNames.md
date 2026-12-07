# RiotFix settings, to be named

One row per setting of `RiotFix.ini` (127: the 126 of `RiotFix.ini` and `iFlashlightWorldShadow`, which only `RiotFix.TTB.ini` has). Fill in **Name** with the name the launcher should show; the setting's own name is kept for the file.

- **Editor:** how the launcher edits it: *check box* (0 or 1), *list* (one of a few values) or *box* (typed; the type letter says whole number `i`, number with a point `f`, text `s`).
- **Default:** the value in the shipped `RiotFix.ini`. **Games:** *both*, *Suffering only* or *TTB only*, from which of the two per-game inis carries the setting.


## [General]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `iSkipIntro Allow Skip Intro (Space Bar)` |  | check box | `1` | both | 1 = skip the start-up logo movie. |
| `iShowVersion Show Fix Version` |  | check box | `1` | both | 1 = the version is added after the game's name in the title bar and in the taskbar button, as "The Suffering - RiotFix 0.1.0", so a window says which  |

## [Video]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `iRefreshRate Refresh Rate` |  | box (whole number) | `0` | both | Refresh rate asked for in full screen, in Hz (20 to 1000). |
| `sVSync Vertical Sync` |  | list | `game` | both | Vertical sync, whatever the game's own configuration says: game, on or off. |
| `iBorderless Bordeless Window` |  | check box | `1` | both | 1 = in windowed mode the window has no border and no title bar, keeps the size of the chosen resolution and is centred on the screen (with the desktop |
| `iConfineCursorToScreen Confine Cursor` |  | check box | `1` | both | 1 = the mouse cursor is held inside the window while the game has the focus, and freed when it loses it. |
| `iHideCursor Hide Cursor` |  | check box | `1` | both | 1 = Windows' own cursor is hidden over the window while the game has the focus (the game draws its own in menus). |
| `iIdleWhenInactive Idle When Inative` |  | check box | `1` | both | 1 = with the window inactive the game sleeps between frames instead of using a whole processor core. |
| `sTitle Game Title` |  | box (text) | `` | both | Text of the window's title bar and of its button in the taskbar. |
| `iMaxFrameRate Framerate` |  | box (whole number) | `60` | both | Most frames per second the game is allowed to draw. |
| `iWidescreen Widescreen` |  | check box | `1` | both | 1 = wide screens show more at the sides (Hor+) instead of losing picture at the top and bottom. |
| `fTPFOV Third Person Field of View` |  | box (number) | `0` | both | Horizontal field of view of the third-person camera, in degrees (30 to 170). |
| `fFPFOV First Person Field of View` |  | box (number) | `0` | both | Horizontal field of view of the first-person view, which Ties That Bind sets apart from the camera above. |
| `iOriginalHUDPos Original HUD Position` |  | check box | `1` | both | 1 = HUD elements keep their 4:3 size and stick to their side of the screen; |
| `iOriginalCutsceneFraming Original Cutscene Frame` |  | check box | `1` | both | 1 = cutscenes keep the framing they were made with: |
| `iCinematicBlackBars Cutscene Black Bars` |  | check box | `1` | both | 1 = the black bars of cutscenes are drawn (original), 0 = no bars. |
| `fDocumentsScale Document Screen Scale` |  | box (number) | `0.84` | both | How much of the screen height the picture of a note, a photo or a map takes on the archive screen. |
| `fDocumentsZoom Document Screen Max Zoom` |  | box (number) | `3.0` | both | How far the map screen zooms in (the mouse wheel, the pad's right stick). |

## [AdvancedVideo]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `sMSAA Antialising (MSAA)` |  | list | `0` | both | Multisample anti-aliasing. |
| `iFlashlightPerPixel Per Pixel Flashlight` |  | check box | `1` | both | The flashlight drawn per pixel instead of per vertex. |
| `iFlashlightDynamicShadow Flashlight Cast Dynamic Shadows ` |  | check box | `1` | both | The flashlight's shadow (The Suffering only, needs [AdvancedVideo] iFlashlightPerPixel=1): |
| `iFlashlightWorldShadow Flashight Cast Dynamic Shadows` |  | check box | `1` | TTB only (not yet in the main RiotFix.ini) | The flashlight's shadow on the world (ground, walls, fence; |
| `iShadowBias` |  | box (whole number) | `100` | both | The distance, in game units (4096 to the metre), a surface may lie behind the map's depth and still count as lit. |
| `iShadowSlope` |  | box (whole number) | `100` | both | Slope term of the bias, in percent of a map texel per unit of surface slope (0.6.45b): |
| `iFlashlightShadowFilter` |  | list | `2` | both | The edge of the flashlight's shadow (needs iFlashlightDynamicShadow=1): |
| `fFlashlightShadowSpread` |  | box (number) | `2.0` | TTB only | How far apart the 16 taps of the soft filter (iFlashlightShadowFilter=2) sit, in texels of the depth map (1.0 to 8.0). |
| `iFlashlightCone` |  | check box | `0` | Suffering only | 1 = (needs iFlashlightPerPixel=1 and iFlashlightDynamicShadow=1) the flashlight's cone changes when a wall is near it. |
| `fFlashlightConeNear` |  | box (number) | `0.05` | Suffering only | 1 = (needs iFlashlightPerPixel=1 and iFlashlightDynamicShadow=1) the flashlight's cone changes when a wall is near it. |
| `fFlashlightConeFar` |  | box (number) | `0.30` | Suffering only | 1 = (needs iFlashlightPerPixel=1 and iFlashlightDynamicShadow=1) the flashlight's cone changes when a wall is near it. |
| `fFlashlightConeNearWidth` |  | box (number) | `1.5` | Suffering only | 1 = (needs iFlashlightPerPixel=1 and iFlashlightDynamicShadow=1) the flashlight's cone changes when a wall is near it. |
| `iLightsPerPixel Full Per Pixel Lightning` |  | check box | `0` | both | 1 = (The Suffering) the vertex shaders whose only lights are directional (up to 3), point lights (up to 8, the game's lamps) and the point lights lit  |
| `iDynamicShadowsResolution Dynamic Shadows Resolution` |  | list | `2048` | both | Shadow texture size per character (original 256; |
| `fSoftShadows Soft Shadows Strenght` |  | box (number) | `2` | both | Soft shadows: blurs each shadow texture when the game has finished drawing it, so that the edge of a shadow is a gradient instead of a hard step. |
| `iSoftShadowsSamples Soft Shadow Samples` |  | box (whole number) | `15` | both | Samples per direction, odd, 3 to 15. |
| `iObjectsReceiveShadows Objects Receive Shadows` |  | check box | `1` | both | Who receives shadows: |
| `fShadowRenderDistance Shadow Distance Multiplier` |  | box (number) | `2.0` | both | Multiplies the distance at which shadows fade out (original 1.0). |
| `iShadowCasters Shadow Casters` |  | list | `3` | both | Who casts shadows: 0 = menu option; |
| `fShadowsMinAngle` |  | box (number) | `45` | both | Minimum shadow light angle in degrees. |
| `fLODRenderDistance LOD Render Distance` |  | box (number) | `0` | both | Multiplies the distance at which characters and objects switch to the simpler mesh. |
| `fCullingRenderDistance Culling Render Distance` |  | box (number) | `2.0` | Suffering only | First game only: multiplies the object draw distance (0 = leave unchanged). |
| `iRenderAllPortals Render All Portals` |  | check box | `0` | both | 1 = every portal is kept open, so the engine's zone culling never hides what lies beyond one. |
| `sType` |  | list | `planar` | both | **[Fog] in the file, shown on the Advanced Video tab.** Type: where the fog is measured from. (Only when its line is not switched off with a semicolon in `RiotFix.ini`.) |

## [Shader]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `iBlackAndWhite` |  | check box | `0` | both | The pixel shader the scene is drawn through. |
| `iColourGrading` |  | check box | `0` | both | 1 = draw the scene through a colour shader of RiotFix's own, instead of the black-and-white one. |
| `fSaturation` |  | box (number) | `1.0` | both | How much colour, with 1.0 leaving it as the game has it, 0.0 giving grey and 2.0 twice as vivid. |
| `fContrast` |  | box (number) | `1.0` | both | Contrast around the middle grey, with 1.0 leaving it alone. |
| `iConsoleRange` |  | check box | `0` | both | 1 = squeeze the finished picture into the 16-235 range a console sends to a television. |
| `sShaderFile` |  | box (text) | `` | both | A shader of your own, instead of the one RiotFix writes from the two settings above. |
| `iShaderReloadKey` |  | box (whole number) | `0` | both | A key that reloads the scene shader while the game is running, given as a Windows virtual-key number: |

## [Interface]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `fInterfaceScale Interface Scale` |  | box (number) | `1` | both | Size of the interface during play: |
| `iFontOutline Font Outline` |  | check box | `1` | both | 1 = text gets an even outline around its letters (the subtitles' shadow becomes the outline). |
| `fFontThickness Font Thickness` |  | box (number) | `2` | both | Outline thickness in pixels at 1080p (scaled with the screen height). |
| `sOutlineColor Outline Color` |  | box (text) | `000000` | both | Outline colour, RRGGBB in hexadecimal. |
| `iOutlineShadow Outline Shadow` |  | check box | `0` | both | 1 = keep the game's shadow under the outline too. |
| `iOutlineAll Outline All Fonts` |  | check box | `1` | both | 1 = every text gets the outline (HUD, items, menus); |
| `sOutlineSkipFonts Skip Fonts` |  | box (text) | `00050003` | both | Fonts drawn without an outline: |

## [Audio]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `sAudioDevice Audio Device` |  | list | `` | both | The device the sound plays on, by the name DirectSound lists it under (the launcher gives the list; with DSOAL it is OpenAL's). |
| `iFixVoiceEndDelay` |  | check box | `1` | both | Ties That Bind: with "Use 3D Sound Buffers" on, the game kept every timed sound alive half a second past its end, so each voice waited that long for t |
| `iFixSoundTailHold` |  | check box | `1` | both | Ties That Bind: with "Use 3D Sound Buffers" on, a short sound was kept by the game for about 2.5 s after it began, whatever its length (the second buf |
| `iEngineReverbThroughEax` |  | check box | `1` | both | Ties That Bind (and The Suffering with iEngineReverb=1): |
| `iEngineReverbBoost` |  | box (whole number) | `2500` | both | Millibels added to the room level the game asks for before it goes to EAX. |
| `sReverb Reverb Type` |  | list | `off` | both | Reverb on the 3D sounds, which the PC version never asks for: |
| `sReverbSounds` |  | list | `3d` | both | Which sounds get it: 3d = only the sounds the game places in the world (the default); |
| `iReverbShortSounds` |  | check box | `0` | both | 1 = sounds too short for an effect (DirectSound needs 150 ms) are given a longer buffer with silence at the end, so they can take the reverb too. |
| `sReverbCycleKey` |  | box (text) | `` | both | A key (F1 to F12) that walks through the environments above while you play, so you can hear them one after the other and pick one. |

## [Modding]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `fModelBudget Model Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fTextureBudget Texture Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fAnimationBudget Animation Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fSoundBudget Sound Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fSequenceBudget Sequence Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fStringBudget String Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fLightingBudget Lighting Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fWaveformBudget Waveform Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fFontBudget Font Budget` |  | box (number) | `0` | both | Budget in MB of each resource cache. |
| `fScreenSetBudget Screen Set Budget` |  | box (number) | `0` | TTB only | Budget in MB of each resource cache. |
| `iLogBudgetUse` |  | check box | `0` | both | 1 = logs every new peak of each cache's usage (to choose the budgets from real numbers). |
| `iModLoader Mod Loader` |  | check box | `1` | Suffering only | 1 = the mod loader: what the game loads is replaced by a file from the mods folder, when there is one for it. |
| `iFlipTextures` |  | check box | `1` | Suffering only | The game stores its textures with the rows upside down (the editor's documentation says so), so a .dds made the usual way has to be turned over on its |
| `iLogLoadedFiles` |  | check box | `0` | Suffering only | A test, not a fix: 1 = everything the game loads that the mod loader can replace is written to RiotFix.log, which is how to find the name of the file  |

## [Controller]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `iBindings` |  | box (whole number) | `1` | both | 0 = the pad is still added as a device of the engine and still reports its sticks and buttons, but no binding record is installed, so no action answer |
| `iBindGroups` |  | box (whole number) | `31` | both | Which groups of bindings are installed, added together: |
| `sTtbLook` |  | box (text) | `0x401,0x402,0x3F9,0x3FA` | both | Ties That Bind only. The four ids of the camera, up, down, left, right, separated by commas. |
| `sButtonNames Button Icons` |  | list | `auto` | both | Which family's words name the controller's buttons in hints: |
| `iRumble Vibration` |  | check box | `1` | both | 1 = the pad is listed with the engine's rumble mixer. |
| `iAnalogWalk` |  | check box | `1` | both | 1 = pushing the move stick part way walks, and pushing it all the way runs, as it does on the console. |
| `iAimAssist Aim Assist` |  | check box | `1` | Suffering only | 1 = turns on the console's auto-targeting. |
| `iEnable Enable` |  | check box | `1` | both | 1 = a connected controller drives the game. |
| `sLayout Control Layout` |  | list | `doublestick` | both | Which of the five layouts the console versions offered is used. |
| `iDeadZone Dead Zone` |  | box (whole number) | `6000` | both | How far the stick must move before it counts, of 32767. |
| `fLookSpeed Camera Speed` |  | box (number) | `2.0` | both | How fast the right stick turns the view. |
| `iSwapSticks` |  | box (whole number) | `0` | both | The log names which action ids exist but not what each one means, so these four switches settle what measurement could not. |
| `iInvertMoveX` |  | box (whole number) | `0` | both | The log names which action ids exist but not what each one means, so these four switches settle what measurement could not. |
| `iInvertMoveY` |  | box (whole number) | `0` | both | The log names which action ids exist but not what each one means, so these four switches settle what measurement could not. |
| `iInvertLookX Invert Camera X` |  | box (whole number) | `0` | both | The log names which action ids exist but not what each one means, so these four switches settle what measurement could not. |
| `iInvertLookY Invert Camera Y` |  | box (whole number) | `0` | both | The log names which action ids exist but not what each one means, so these four switches settle what measurement could not. |
| `iControllerIcons Show Icons Instead of Text` |  | check box | `1` | Suffering only | 1 = the game's fonts get the controller-button icons that RiotFix carries (PlayStation for now), so a hint on a pad that has them draws the button ins |
| `iControllerIconOffset` |  | box (whole number) | `3` | Suffering only | The vertical offset written into the icons' rows (-32 to 31, in the game's own units of the page). |

## [Debug]

| Setting | Name | Editor | Default | Games | What it does (first sentence of its comment) |
|---|---|---|---|---|---|
| `iCrashLog` |  | check box | `1` | both | 1 = write RiotFix.log and, if the game ever crashes, a RiotFix.dmp beside it. |
| `iTrace` |  | check box | `0` | both | 1 = logs the first calls of each patch. |
| `iLightDump` |  | check box | `0` | both | 1 = (The Suffering) every 60 frames, write what the game sends to its vertex shaders for its lights: |
| `iPixelDump` |  | check box | `0` | both | 1 = (The Suffering) every 600 frames, write which vertex and pixel shaders the draws use, how many texture coordinates the vertex shaders leave free a |
| `iShaderDump` |  | box (whole number) | `0` | both | 1 = also writes, once, the bytecode of the vertex shaders of spot lights and of projected lights (hex, to be turned back into text offline). |
| `iLightDebug` |  | box (whole number) | `0` | both | With iLightsPerPixel=1, to see which light is which: |
| `iPixelShaderTest` |  | check box | `0` | both | 1 = makes a pixel shader of RiotFix's own when the device is made and logs whether Direct3D took it (nothing is drawn with it) |
| `iSpotRewriteTest` |  | check box | `0` | both | 1 = looks at every vertex shader the game makes and logs where the spot light's block is, and whether the shader has room for two more outputs (change |
| `iSpotRewrite` |  | box (whole number) | `0` | both | 2 = the vertex shaders with a spot block also send the object-space position and normal to oT1 and oT2 (nothing should change on screen) 1 = the same, |
| `iShadowProbe` |  | check box | `0` | both | 1 = (with the flashlight per pixel on) for 20 draws of some frames, writes the flashlight's position in clip space as seen by each draw (the shadow gr |
| `iDrawSurvey` |  | check box | `0` | both | 1 = (with the flashlight per pixel on) for one frame in 300, from frame 600, writes how the draws of the frame are made (vertex shader with or without |
| `iDrawSkip` |  | check box | `0` | both | 1 = (with the flashlight per pixel on) Ctrl+Shift+1 to 6 leave out the draws of one group each (vertex shader with a spot block, with lights but no sp |
| `iShadowMap` |  | box (whole number) | `0` | both | 1 = (The Suffering, with iFlashlightPerPixel=1) draws what the flashlight sees into a depth texture every frame and shows it in the top left corner of |
| `iFullCrashDump` |  | check box | `0` | both | 1 = the crash dump holds the whole of the game's memory instead of only the stacks and the writable data. |
| `iLogAudio` |  | check box | `0` | both | 1 = logs every sound buffer the game creates (size, format and flags) and every effect it tries to put on one, with what DirectSound answered. |
| `iLogAllSounds` |  | check box | `0` | both | 1 = no line limits on the audio log: |
| `iLogTime` |  | check box | `0` | both | 1 = every line of the log starts with the milliseconds since the first line, so a pause heard in the game can be measured: |
| `iLogStatus` |  | check box | `0` | both | 1 = what the engine does with each sound buffer after Play, for a pause before the next sound that only shows with 3D buffers on: |
| `iLogStatusMinimum` |  | box (whole number) | `1500` | both | The shortest sound, in milliseconds, that iLogStatus writes lines for. |
| `iLogReverbWrites` |  | box (whole number) | `0` | both | One line for every write the game makes into its reverb (who, which buffer, its volume, room level). |
| `iLogActions` |  | check box | `0` | both | 1 = every action the engine asks its input manager about is written to the log: |
| `iLogFiles` |  | check box | `0` | both | 1 = every file the game opens is written to the log (name, access, size), with how its first reads go (size and position) and, on close, how many read |
| `iLogFog` |  | check box | `0` | both | 1 = writes to the log the fog states the game sets on its device (FOGENABLE, FOGTABLEMODE, FOGSTART, FOGEND, ...) and every write it makes to the vert |
| `iLogVertexShaders` |  | check box | `0` | both | 1 = walks every vertex shader the game creates (CreateVertexShader) and writes a summary after 120, 600 and 3000 frames: |
| `iShadowDump` |  | box (whole number) | `0` | both | Shadow measurement (The Suffering only, for iShadowDump). |
| `iShadowDumpSkip` |  | box (whole number) | `0` | both | Leaves the first K shadow passes out of the dump (the first ones come while a level loads). |
| `iShadowDraws` |  | box (whole number) | `0` | both | 1 = writes to the log the render, stage and sampler states and the bound textures of the draws made with the shadow receivers' vertex shader (recognis |
| `iFogOff` |  | check box | `0` | both | 1 = keeps the game's fog off whatever it asks, as a test: |
| `iWatchSize` |  | check box | `0` | both | 1 = writes to the game's display width and display flags (The Suffering) are written to the log, with the address of the instruction that did each one |
| `iLogAxes` |  | check box | `0` | both | 1 = logs which code reads each input axis (actions, mode and value), the first 3 times per caller. |
| `iDumpChunks` |  | check box | `0` | Suffering only | A test, not a fix: 1 = the bytes each model reader is given are written, one file per model and chunk, to the folder RiotFix.Models next to the log, n |
