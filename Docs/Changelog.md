# RiotFix — what has been fixed and added

Everything RiotFix does in both games (The Suffering and Ties That Bind), by subject, in a player's terms.
The technical detail (addresses, measurements, option names) lives in LEIAME, README and the rest of Docs/.
No game file is changed: everything happens in memory while the game runs.

## 0.6.78

- Ties That Bind: the look of the PlayStation 2 version is back. The newsreel in the cinema at the start of the first level has the large blurred glow and the yellow tint again, and the rest of the game gets the game's own bloom. It was the game's own end-of-frame block (the bloom and what goes with it), skipped because of `[General] iLoadWaitMs=1`: with the game's own 200 ms the game turns its flag `DAT_00639EE8` on before it sets its renderer up (log: flag 1 and both full-screen targets at frame 1); with 1 the renderer was set up first, made no targets, and the whole block was skipped. New `[AdvancedVideo] iPostProcess` (default 1 in `RiotFix.TTB.ini`, 0 elsewhere; the key is ignored in The Suffering): RiotFix writes 1 into the flag when it starts, before the game sets its renderer up, so the loading stays fast and the game makes the targets itself (and again after a Reset). `RiotFix.TTB.ini` ships `iBloom=1` (the game's own bloom); 3 is RiotFix's own bloom and has not been compared in this game yet. The original game without RiotFix shows the same picture. Which code of the game turns the flag on is not found.
- Ties That Bind: a guard for the crash at `SufferingTTB.exe+0x95175` (an access violation reading address 0xC, seen when an enemy grabs the character and the button sequence starts). Read from the dump: the model draw (FUN_00494FA0) takes each batch's material from the instance's material table and the table's entry was empty; the game's own readiness check (FUN_0044B2A0, FUN_0044B0C0) calls such a table "not ready", but it is not run for an instance that already has the bit 0x400 set. The draw of that instance is now skipped in that frame when an entry a batch asks for is empty (`[General] iMaterialGuard`, default 1; 0 = the game's own behaviour). The log gets `[materialguard]` lines (the first 20, then every 100th). Tried in play against a grab: no crash (the log was not checked for `[materialguard]` lines, so it is not known whether the guard fired); the cause (which release leaves the table empty) is not proven.
- The default `fBloomThreshold` is 0.02 (it was 0.25) in the code, the three inis, the presets (the TTB ones carried 0.05) and the launcher's list; `fBloomIntensity` stays 1.0. The values the author tuned with the live settings.
- Diagnostics, all off by default and only for finding things out: `[Debug] iLogRenderTargets` (a `[target]` line the first time each kind of render target or depth surface is asked of the device, with the game's address that asked; new file `RiotTargetLog.c`), `[Debug] iLogPostTargets` (`[post]` lines with the flag, the renderer and the two full-screen targets of Ties That Bind), `[Debug] iForcePostTargets` and `[Debug] iForcePostTargetsKey` (a test that calls the game's own `FUN_004A2150` once, at a frame or when a key is pressed; new file `RiotPostTargets.c`). Measured with them: `FUN_004A2330` (the end of the frame) leaves at once when the renderer's field `+0x118` is 0, and nothing below it runs, the game's bloom included; `FUN_004A2150` fills `+0x118` and `+0x11C` only if the flag is not 0 when the renderer's set-up (`FUN_004A0760`) runs.

## 0.6.77
- Ties That Bind: the ~5.3 s freeze before a level starts is the game's own polling, now shortened. The 0.6.77e log shows the game asking the loader for one resource after another and, after each, sleeping 200 ms (FUN_0050E750 at 0x469CBA, inside FUN_00469BC0) until the resource's state leaves 2, while the loader thread is idle with an empty queue: the resource is already loaded and the game sleeps out the rest of the step, about 26 times. The number 200 pushed for that call (a `push 200` in the code, found by its bytes) is changed to `[General] iLoadWaitMs` (default 1; 0 = the game's 200 ms). The first try (0.6.77f) redirected the call to a function of ours and crashed (log: access violation with the stack returning into the stack: the calling convention had been read wrong); no call is redirected any more. Nothing else in the wait is touched. The first game's FUN_00463D30 has the same 200 ms loop: not done yet.

- Ties That Bind: the hang watch ([Debug] iHangSeconds) now looks at the resource loader and names what the game waits for. Ghidra: FUN_00469BC0 asks the loader (DAT_006392E8, method +0x10) for a resource and, for a request that must be done at once, sleeps 200 ms at a time until the resource's state leaves 2, with no limit (the first game's FUN_00463D30); the 5.2 to 5.3 s freeze of the level load is about 26 of those sleeps. Its two callers (0x469FCC, 0x469EE4) are redirected to write `[loader] thread N waited X ms for resource P_IIII` for any wait of 500 ms or more, and the `[hang]` dump says which resource the game is waiting for and for how long, followed by the loader's own state (queue, work event, lock) read at the first game's offsets, marked as unverified in this game. Nothing is changed in the game.

- Ties That Bind: the models' loader gives the files in `mods` to the game, as in The Suffering (`mods\<folders>\<package>_<resource>\<chunk>.bin` or `<package>_<resource>.<chunk>.bin`). From the 0.6.77c log: the registration function is at `0x489700` (found by its instructions, seven chunk types checked), the stream the model readers get is the class `0x5EBF38`, the same as the texture reader's, and all 372 vertex chunks of the session are 2 + 16 bytes per vertex. Ids are not the same in the two games, so keep a game's `mods` files in that game's folder.

- Ties That Bind: first step of the models' loader. `[Modding] iLogLoadedFiles=1` writes every model chunk the game reads (id, chunk type, size, first bytes) and `[Debug] iDumpChunks=1` writes their bytes to `RiotFix.Models\`, as in The Suffering. The registration function of the model readers is not known in this game, so it is found by its first instructions (`mov eax,[esp+4]; mov [eax+8],0x200`) and every instruction after it is checked as in the first game; if there is not exactly one such place, or anything differs, nothing is written and the log says what. Files in `mods` are not given to the game yet: the class of the stream its model readers get is not verified, and the log line `Models: the first stream a model reader gets has the vtable ...` (next to the new `Texture reader: the stream's class ...`) is what settles it. The vertex-chunk size check (2 + 16 per vertex) now applies to The Suffering only.

- Ties That Bind: the culling window width (`fCullingWindowWidth`, 0 = automatic from the widescreen lens ratio, 1 = the game's) now works, with its live slider. Ghidra: TTB's `FUN_004C5710` is the box test (The Suffering's `FUN_004BA9F0`, calls at `0x4C006A` and `0x4BD0AD`) and `FUN_004C6FA0` the sphere test (`FUN_004BC770`, call at `0x4BD079`); the window layout is the same. The log says `Culling window width: automatic ...: 2/2 box tests, 1/1 sphere tests`.

- Ties That Bind: the draw distance (`fCullingRenderDistance`, default 3) now reaches the distance cull of the objects that have a distance limit of their own, the same hook The Suffering has. Ghidra: TTB's `FUN_004959E0` is The Suffering's `FUN_00491970` (same shape, same `[object + 8]` bits and `[object + 0x74]`, cap `DAT_00639FD4`), called twice from `FUN_004973C0`. TTB has no multiplier variable to patch, so the other sites of The Suffering's draw distance (the fade, the limit given to the draw) are not ported yet; the 0.75 it reads is a constant shared with ten unrelated reads and is left alone. The log says `Draw distance x3.00 of the objects with a distance limit of their own (cap ...): 2/2 calls`.

## 0.6.76c (test build)
- The flashlight shadow's live sliders (angle, near map, spread, bias, slope, grazing, PCSS, blended reference) moved from the Shadows section to the Flashlight section of the window (Settings tab), where the flashlight's own sliders are.

## 0.6.76b (test build)
- More of the flashlight's shadow is live in the window (Shadows): the PCSS light size and search (now there whatever the filter; they act when it is 3), `iFlashlightShadowBlendedRef` (the alpha-test reference from which a blended draw casts, 0 = none), the near map on/off (when it was on at start) and the new `fFlashlightShadowNearLimit` (share of the near map's width that is read, was fixed at 0.92). The filter type (`iFlashlightShadowFilter`) still needs a restart: it chooses the shader.

## 0.6.76a (test build)
- The flashlight's shadow has a second depth map, the **near map** (`iFlashlightShadowCascade=1`, off by default; `fFlashlightShadowNearAngle`, default 15 degrees, live in the window). It is the same map seen through a narrower angle (same apex and axis), so it is finer by tan(`fFlashlightShadowAngle`) / tan(near angle) (at least 1.25 times, at most 8). Every occluder is drawn into both; a pixel inside the near map (up to 92 % of its width) is looked up in it, the rest of the picture in the full map as before. The bias's slope part is divided by the same factor in the near map, and with `iFlashlightShadowFilter=4` the disc's radius is multiplied by it, so the edge keeps the same softness on the surface and only the staircase goes. It costs a second pair of maps of `iDynamicShadowsResolution` and every occluder drawn twice.
- Works with the filters 1, 2 and 4, in the flashlight's own shader and in the cone's mask (six new shaders, `*Near`, made by `Tools/MakeSoftSpotLight.py`); with 0 and 3 (PCSS) the key has no effect. Where the device refuses the shaders or the near map, the log says so and the full map alone is read, as before. The near map's numbers are in c6.z, c6.w, c7.z, c7.w (the flashlight's) and c3 (the mask's); sampler 14.
- Not changed: the beam of the volumetric fog and the corner view read the full map only.
- Removed the culling measurement of 0.6.75b to 0.6.75e (`[cullprobe]` lines); the live slider `fCullingWindowWidth` and the `[machine]` lines stay.

## 0.6.75f (test build)
- `fCullingWindowWidth` is now live in the window (Graphics): change it while standing still to compare the same view with 0 (automatic), 1 (the game's) and larger values, which is the only fair way to see what the setting lists. From the 0.6.75e log: every lost chunk in the sample is on the same side of the screen (none on the other), and most of the ones that need x3 or more are entirely behind the camera, so they are not what the hole at the right edge is made of.

## 0.6.75e (test build)
- The culling measurement now also writes, on each logged lost chunk, the twelve numbers of the matrix the game projects the chunk with (its x, y and w rows, translation included), so the chunk can be projected by hand and compared with the window. Read from the game's camera object (PIH only). Measurement only. What the Ghidra values showed: the two limits in the box test are plus and minus the largest float (no clamp) and the scale constant is 1.0, so the box test is a plain bounding rectangle of the eight projected corners.

## 0.6.75d (test build)
- The culling measurement of 0.6.75b/c logged only the first 60 lost chunks, all in the first frames of a level. Now it logs one in 25 of the chunks the automatic widening (x1.333) would not list, up to 300 over the whole session, and the totals by widening every 20000 lost tests. Measurement only.

## 0.6.75c (test build)
- The log now starts its report with the machine (`[machine]` lines): processor, memory, Windows version, graphics adapter and driver. Nothing else changes from 0.6.75b.

## 0.6.75b (test build)
- The scenery missing at the right edge (a piece of floor beside a door, seen with the culling window at x1.33 and x2, drawn at x4): measurement only, nothing in the game changes. With `[Debug] iTrace=1` the log counts, for every chunk the game's window test answers "outside", the smallest widening (x1.333, 1.5, 2, 3, 4, 8) that would have listed it, and writes the first 60 of them with the window (its six numbers) and the chunk's box or sphere (`[cullprobe]` lines). It tells how wide the window must be, and whether the lost chunks' window was the screen's own edge or a portal's.

## 0.6.75a (test build)
- The flashlight's shadow edge, a new type: `iFlashlightShadowFilter=4` (Rotated). Sixteen reads of the depth map on a disc (golden-angle spiral) whose radius is `fFlashlightShadowSpread` texels, the whole disc turned at a different angle on every pixel (the angle is a hash of the surface's texture coordinates, so the grain sticks to the wall and does not shimmer when the camera moves). The 4 x 4 type (2) has its taps on a grid, so a wide edge shows its steps; here the steps become a fine grain. The cone's mask (the world) uses the same disc. Same card requirement as type 2; a card that refuses it falls back to 2. Also in the launcher's Shadow Type list. Try `iDynamicShadowsResolution=2048`, `iFlashlightShadowFilter=4`, `fFlashlightShadowSpread` 2 to 3. Sixteen taps cost the same as type 2; the grain is the price of the wider edge, so a spread of 1.5 to 2 gives the cleanest result.

## 0.6.74h (test build)
- The freeze after a menu button (measurement only, nothing in the game changes): the hang dump now also reads, with ReadProcessMemory, what the game's screen-building wait loop (`Suffering.rfl`, `FUN_6DBBC3C0`) is waiting for: the screen object, its tree of parts with the ready bit of each, the group of six resources it needs, and the state of each resource's node in the texture manager (1 not loaded or failed, 2 requested, 3 loaded, with the data pointer), plus the object pool's size and free count. Lines start with `[hang]   screen`; they come in the first three dumps of a freeze and then every tenth. If no screen is being built the line says so, which rules this loop out. Only The Suffering.

## 0.6.74g (test build)
- The wall shadow of 0.6.74a to 0.6.74f is taken out again (the `iWallShadows`, `fWallShadowMargin`, `fWallShadowDistance`, `iWallShadowFlip` and `iWallShadowView` keys, `RiotWallShadow.c`, its two shaders, the launcher rows and the preset lines). With the game's own `iObjectsReceiveShadows=1` the brick walls already receive the character's shadow, and the effect with it on and off looked the same in play. What was measured is kept in `Docs/Graphics.md` ("The character's shadow on walls, tried and dropped"). Nothing else changed since 0.6.73e.

## 0.6.73e (test build)

- Measurement only. With `iShadowDraws=4` the census now also writes, for each receiver draw of the frame, its c0 to c3, c4, c5 and c57 to c59, and the frame's commonest c0 to c3 set (taken as the camera's), and prints only the first 60 run lines. If the game's shadow constants are `light matrix x object matrix`, the light's matrix can be got from any receiver and the camera's, and a wall could be shadowed from the scene depth without the world's own shaders.

## 0.6.73d (test build)

- Measurement only. The `iShadowDraws=4` census of 0.6.73c cut a frame off after 140 lines, before the first shadow pass; it now writes up to 900 lines per frame.

## 0.6.73c (test build)

- Measurement only, nothing changes for a player. `[Debug] iShadowDraws = 4` (The Suffering; it includes what 3 writes) also writes, for the first three frames with a shadow pass after frame 600, every draw of the frame in order as runs of draws alike (kind: receiver, caster in a shadow pass, or any other; vertex shader and its token count; vertex stream stride; blend, depth write and alpha test; whether c0 to c3 are the camera's), with each shadow pass's begin and end marked, and the vertex declaration of each kind of draw. This tells where the world is drawn relative to the shadow passes and with which shader and vertex format, to decide how a wall can be drawn as a shadow receiver.

## 0.6.73b (test build)

- Measurement only, nothing changes for a player. `[Debug] iShadowDraws = 3` (The Suffering) writes to the log, once the game is running, what the game draws into a shadow texture (the casters): the draw type, primitives, vertices, vertex format, the vertex shader (its tokens the first time each is seen), the constants c0 to c15 and the texture drawn into. For the frame listings of the receivers it adds their vertex shader's tokens, the constants c55 to c59 and c80, and the texture bound at stage 0, so that a receiver can be matched with the shadow pass that made its texture. This is the evidence for making the game's shadows from a depth map drawn from the same light, so that they also fall on walls (the game's own shadow code only considers terrain and objects, never walls).

## 0.6.73a (test build)

- The Suffering: the flashlight shadow's depth threshold (`iShadowBias`) now starts at 400 (it was 4096), in the code and in `RiotFix.ini`, `RiotFix.PIH.ini` and the FullHD and 4K presets. A smaller threshold keeps the shadow closer to what casts it and its edge cleaner. If stripes come back on walls, raise it (the slope term `iShadowSlope` adds to it).

## 0.6.73

- The Suffering: new `[AdvancedVideo] fShadowOpacity` (0 to 1; default 0.5; 1 = the game's own; in the launcher under Graphics / Shadows). The game's shadows were fully black in dark places: the shadow receivers are drawn with SRCALPHA / ONE and REVSUBTRACT, texture x diffuse colour (the vertex shader constant c80, 0.247059 grey) and alpha, so a shadow subtracts a fixed amount from the scene and goes black where the scene is darker than that. The option scales c80's colour at the receivers' draws (and puts it back), so the shadow subtracts less. The flashlight's shadow map is not touched. Nothing is hooked at 1. The Default preset sets 1 (the game as it was); FullHD and 4K set 0.5. Confirmed in the game.
- Water reflection: removed `iReflectionSquareTexture` and `sReflectionExcludeTextures`; the texture list (`sReflectionTextures`) and `fReflectionMinSide` decide what reflects. Old inis that still carry the lines are ignored.
- With `[Debug] iShadowDraws` off, the receiver watch no longer writes its state sets and summaries; with it on, the log also lists the shadow colour constants (c80, c81).

## 0.6.71

- The Suffering: the pieces of scenery that popped in at the left and right edges of the screen in widescreen (a window frame, a picture frame, a bit of floor, the bars of a gate) and appeared only when the camera turned are fixed. The engine tests each piece of a room against the screen with the 4:3 view; the screen window it tests against is now widened by the widescreen ratio. `fCullingWindowWidth` (0 = automatic, 1 = off, or a factor) in [AdvancedVideo]; in the launcher under Graphics / Distance and Detail. Confirmed in the game (0.6.70au).
- Removed the two options that were tried for this and did not help: `iRenderAllPortals` and `iWidenCulling`, and the visibility dump (`iCullDumpKey`) used to find the cause. Old inis that still carry the lines are ignored.
- Launcher: the Fresnel settings show their key names again instead of friendly names.

## 0.6.70av (test build)

- Launcher: "Render All Portals" is no longer listed (it did not fix what it was made for; the key stays in the file). The Fresnel settings (strength, thinness, light, light gain, packages, textures, never textures) show their key names again instead of friendly names.

## 0.6.70au (test build)

- Launcher: the new setting `fCullingWindowWidth` is on Graphics / Distance and Detail as "Culling Window Width" (Automatic, 1 = original behaviour, or 1.5). The Suffering only. Nothing else changes from 0.6.70at.

## 0.6.70at (test build)

- The Suffering: the pieces of the scenery that were missing at the left and right edges of a widescreen picture (a window frame, a picture frame, a piece of floor or of a barred gate) and appeared only when the camera turned are now drawn. The engine decides which chunks of a room to list by projecting them with the view it had at 4:3 and keeping those that cross a window of the screen; on a wider screen a chunk lying wholly in the outer eighth of each side was never listed. The window's screen-edge sides are now widened by how much wider the picture is than 4:3. New setting `fCullingWindowWidth` in `[AdvancedVideo]`: 0 (default) = automatic, 1 = off, or a number to force.

## 0.6.70as (test build)

- Measurement for the objects missing at the screen's edges (The Suffering only, nothing changes for a player): `[Debug] iCullDumpKey` (a virtual-key code, e.g. 118 = F7; 0 = off, the default). Each press (hold it about half a second) lists in RiotFix.log, for the next three passes of the engine's visibility builder, every object offered to `FUN_004A13D0` with its class, the function it calls to decide, three flag words and whether it was accepted (`[cullview]` lines). Taking one dump with the edge object missing and one with the camera turned shows whether the object is offered and rejected, or never offered.

## 0.6.70ar (test build)

- Launcher: every page of Graphics now has its switch first. The leading "_" (0.6.70ap/aq) is also on Ambient Occlusion, Bloom, Fresnel, Antialiasing (MSAA), Full Per Pixel Lighting (Lighting), Flashlight Cast Dynamic Shadows (Shadows) and Render All Portals (Distance and Detail). The last three are the page's nearest thing to a switch: those pages hold several settings of their own.

## 0.6.70aq (test build)

- Launcher: the switches of Volumetric Lightning, Water and Particles (`fVolumetricLightning`, `iReflection`, `iSoftParticles`) are named with a leading "_" too, so each is the first row of its page like Volumetric Fog. Ambient Occlusion, Bloom and Fresnel were first already (their names sort before the `f...` keys); Lighting and Shadows are groups of several settings with no single switch and are left alone.

## 0.6.70ap (test build)

- Launcher: the page "Fog" is "Volumetric Fog" now, so it sits next to "Volumetric Lightning" in the list. The switch of the fog (`iVolumetric`) is named `_Volumetric Fog` in `SettingNames.md`: a name that starts with "_" sorts before every letter, so the switch is the first row of its page, and the launcher shows it without the "_" (the search too).

## 0.6.70ao (test build)

- `fCullingRenderDistance` is 3.0 by default now (the value measured best with the distance cull of 0.6.70an): the code's default when the key is missing, `RiotFix.ini`, `RiotFix.PIH.ini` and the three Suffering presets, and the launcher's "Recommended" mark. 0 still leaves the game's distance alone.

## 0.6.70an (test build)

- **Small objects seen from far (the props of a cell through a barred door) are drawn with `[AdvancedVideo] CullingRenderDistance` now.** Found with the 0.6.70am dumps (the cell's draws never reached Direct3D from afar) and Ghidra (`FUN_00491970`, called twice from `FUN_00492CC0`): an object whose `[object + 8]` has bit `0x10000000` or `0x20000000` is culled when its sphere is farther than `min([object + 0x74], cap) + radius`, and that test read `[object + 0x74]` with no multiplier, so no ini setting could move it. Proven in the game: with that test switched off (the byte at `0x49197C` set to 0 in Cheat Engine) the whole cell, shelf, table, bed and body, is drawn from the corridor. The two calls are now redirected to a function that, for the length of the call, scales the object's distance by the multiplier and makes the multiplier 1 (the function's tail uses it for the fade, so the fade is the same as before). Both are put back afterwards. The cap (`[0x5C6DF4] * 2048`) is left as the game has it and is written to the log at start-up. Only with `fCullingRenderDistance` other than 1 and only in The Suffering.

## 0.6.70am (test build, a measurement)

- The draw dump (`[Debug] iLogDraws=4`, key F10) now says which mesh and which texture each draw is: `mesh <vertex buffer>+<offset> first <vertex> count <vertices> | texture <pointer>`. They are the same in every frame for the same object, so two dumps (a cell seen from far and from near) can be matched draw by draw. The vertex and primitive counts and the texture's size, which the dump had, are not enough: many objects share them. Nothing in the picture changes. Made to find out whether the small objects of the cell DS 03 (bunk, toilet, shelf) are drawn at all from far away (`fCullingRenderDistance=10` and `iRenderAllPortals=1` did not bring them; the F9 dump of the flashlight's code prints nothing without the flashlight).

## 0.6.70al (test build)

- Volumetric lightning: the glow of the fire and of the lamps now also works with the flashlight off. The lights that glow in the air were collected only from the flashlight's own vertex shaders (the ones with a spot block); the shaders the game uses without the flashlight were refused by a test that is always false for them, so with the flashlight off no light was seen at all (the logs: about 4.3 glows drawn per frame that had a beam pass, none in the frames without one; 0 lights noted in 600 frames with the flashlight off). They are accepted now by their own plain-transform test. The fog colour fix of 0.6.70ah/ak is a different part: this one is the glow (`[glow]` in the log).

## 0.6.70ak (test build)

- Crash fixed: the game crashed (`ACCESS_VIOLATION`, read at address 0, inside RiotFix's own `dinput8.dll`) on the first frame after a Direct3D Reset (seen with the flashlight off, 1920x1080, the Reset asked by the game and answered 0x0). A Reset releases the flashlight shadow's state block and its map; the end-of-frame work of the depth map (the corner view of `ShadowMap=3` and the replay of the earlier modes) called `Capture` on that missing block. The resources are now made again first, and the frame is skipped if that fails. It also carries 0.6.70aj (every refused loader request in the log) and the fog change of 0.6.70ah.

## 0.6.70aj (test build)

- Diagnostics only. The `[loader]` lines of 0.6.70ai showed that a refused request is routine in The Suffering (error -13: a chunk of a model or a texture that the package does not hold, about 60 of them in the first 10 seconds, and the game goes on), and the allowance of 60 lines was used up before any freeze could happen. Every refusal now gets one short line (up to 3000 per session): error code, the resource (package_id), its state, the chunk type, the file object and the callback that gets the error; the long dump of the request and the resource is written only for the first refusal of each kind and for any error other than -13. This build also carries the fog change of 0.6.70ah (see below), which the 0.6.70ai log showed was not in the build tested.

## 0.6.70ai (test build)

- Diagnostics only: finds out why the game's resource loader loses a request (the permanent freeze on the loading screen of New Game, Load and Save in The Suffering). Every request the loader refuses (file does not open, more than 1 MB asked, no memory for the data) goes through one function of the game; RiotFix now writes a `[loader] request dropped` line each time it happens, with the error code, the request and the resource it was for, who called, and a dump of both (with the file name when there is one). The `loader:` line of the freeze dumps no longer calls the pool of free request nodes "finished items" (it only says how many nodes are free; all free means nothing is queued). It works with `iHangSeconds` above 0 and does nothing else.

## 0.6.70ah (test build)

- Volumetric fog: the fog no longer loses its colour when the flashlight is off. The fog took its colour from the game's own draws of the frame that have the game's fog on; a frame with none was given black, and the fog then only darkened the distance instead of adding the grey-green haze (seen in the yard of The Suffering: the colour was 1D1E21 within a frame of switching the flashlight on and black within a frame of switching it off). A frame with no such draw now keeps the colour of the last frame that had some. The first such frame (and one in every 300) is written to the log as `[volumefog] no opaque fogged triangle in this frame ...`, with how many draws that frame had, how many with the fog off, blended or of RiotFix's own replay, to find out why they are missing. The freeze watchdog of 0.6.70af and 0.6.70ag is in this build too.

## 0.6.70ag (test build)

- Diagnostics only: each `[hang]` dump of The Suffering also reads the game's resource loader from its own memory (nothing is changed) and writes one `loader:` line: whether its request queue holds a request, whether its work event is signalled, whether its lock is held and by which thread, and how many finished items wait. It tells a lost wake-up (a request waiting, the event not signalled) from a dropped request (queue empty) in the freeze while a resource loads (the loading screen of New Game, Load and Save, and the 10-second wait seen after the start-up screens).

## 0.6.70af (test build)

- Diagnostics only, nothing changes in how the game looks or plays: a watchdog for the game that stops drawing (a freeze on the loading screen of New Game, Load or Save, or a long wait when a menu opens). When no frame is presented for 3 seconds (`[Debug] iHangSeconds`, 0 = off), `RiotFix.log` gets `[hang]` lines for every thread of the game: where it is stopped, where it was started, whether it works (BUSY) or waits (WAITING), and the calls on its stack. It repeats while the game stays stuck, counts the files read meanwhile, and says when the frames come back and how long it took. A deadlock shows as two threads waiting. Keep `iLogTime=1`. After a freeze closed with Ctrl+Alt+Del the log is complete up to the last line; copy `RiotFix.log` before starting the game again (the next start renames it `RiotFix.1.log`).

## 0.6.70ae (test build)

- Flashlight shadows: walls no longer get holes in the depth map with `iShadowMapAlphaCut=1`. A wall with a painted sign or a blood decal is drawn twice with the same geometry (the wall, then the decal with its own alpha-tested texture); the depth pass cut the opaque wall with the decal's alpha, so the letters of a sign (and blood stains) showed as missing parts of the map. The game's lit pass and its cut-out pass are now kept apart: an opaque draw is cut only with its own lit pass's texture, a blended one (the chain-link fence, the cone's mask) with its cut-out pass's. Keep `iShadowMapAlphaCut=1` (with 0 a fence and the cone's mask go into the map as whole panels).

## 0.6.70ad (test build)

- Fresnel: the light now defaults to 1 (`fFresnelLight=1`: the rim is multiplied by the lit picture, a lamp's colour tints it); the gain stays 4. These were the values found good in play.

## 0.6.70ac (test build)

- Crash log, same crash (`SufferingTTB.exe+0x95175`): it also looks through the first 2 KB of the stack for the model whose `+0xC4` is the table and logs that model's class and first 0x100 bytes (up to 3 candidates), so the model that crashes can be told apart. Log only.

## 0.6.70ab (test build)

- Crash log (Ties That Bind, crash at `SufferingTTB.exe+0x95175`, a null material pointer while the game draws a model's batches): when the crash is at that address the log now also gives the table at `[esp+0x10]`, its first 8 records of 12 bytes, the batch's record index, and the free count and array of the game's instance pool (`DAT_0074fad4`, `DAT_0074facc`). It only adds lines to the log; nothing in the game changes.

## 0.6.70aa (test build)

- Ties That Bind: `iShadowBias=400` in RiotFix.TTB.ini and the TTB presets.

- Ties That Bind: ambient occlusion values updated in RiotFix.TTB.ini and the TTB presets (intensity 0.472, radius 0.165, bias 0, smoothing 2.8).

- Fresnel by texture: `[AdvancedVideo] sFresnelTextures` lists textures (package_resource, as SurrealEd names them) that get the rim whatever their package, and `sFresnelExcludeTextures` lists textures that never get it, even in a listed package. The first is meant for single models of the System package (2_0009, 2_007c).

## 0.6.70z (test build)

- Fresnel: the colour options are gone (`fFresnelAuto`, `fFresnelRed`, `fFresnelGreen`, `fFresnelBlue`, in the ini, the live window and the launcher). The rim always takes the character's own texture colour, which is what every setting in use already did. Old inis that still have these lines are simply ignored.

## 0.6.70y (test build)

- Fresnel can take the light into account: `[AdvancedVideo] fFresnelLight` (0 to 1, default 0 = the rim is added as before). At 1 the rim is multiplied by the lit picture instead (a lamp's colour tints it, a dark corner shows little); between, both are drawn. `fFresnelLightGain` (default 4) multiplies the lit rim, which is dimmer. Both are live in the Fresnel group and in the launcher. It is a simple form (the light already on the pixel, not a real back light); not yet seen in the game.

## 0.6.70x (test build)

- `iShadowBias` (the distance a surface may lie behind the flashlight map's depth and still count as lit) now defaults to 4096 (one metre), in the code, `RiotFix.ini`, `RiotFix.PIH.ini` and the Full HD and 4K presets of The Suffering. Ties That Bind's own values (100, and 3000 / 1500 in its presets) are left as they were.

## 0.6.70w (test build)

- Water reflection by material. New `[Water] sReflectionTextures` (the textures that ARE water, as SurrealEd names them: `61_00c3`, comma separated; with entries, only those get a reflection, whatever their size or height, and any other flat blended draw gets none) and `sReflectionExcludeTextures` (textures that are never water). Empty keeps the size, shape and height rules as before. The log's `[water] a kind of draw given a reflection` lines now carry the texture's id, so what is wrongly reflected can be read off and put in the lists; every 600 frames a line counts what the lists did. The texture id is known only with `iPerPixelLightning=1`; without it the rules decide. Launcher: two new entries under Water.
- Fresnel test build 0.6.70v: its range log wrote the texture as `5_xxxx` for every package; it now writes the real package.

## 0.6.70v (test build)

- Fresnel measurement build, no new fix. The log of 0.6.70u shows no draw without a normal or a texture coordinate, so that hypothesis was wrong (the check stays; it costs nothing). To find which overlay draws make the shards on enemies, the live window's Fresnel group has two test sliders, the first and the last overlay draw of each frame that is made (0 = no limit): narrowing the range until the shards appear or vanish names the draw, and while a range is set the log describes the draws in it (texture, package, vertices, primitives, blend and alpha test, camera), up to 60 lines for each range.

## 0.6.70u (test build)

- Fresnel, a second cause for the shards on enemies (0.6.70t's video still showed thin translucent white planes and fans of slivers near the bodies, so the alpha handling was not the whole story). Hypothesis, not yet proven: the rim shader reads the normal by usage, and a draw whose vertex declaration has no float3 normal (the game has draws of a position, a vertex colour and a texture coordinate only) gets a zero normal, which makes the rim full strength on every pixel of every triangle. Such draws, and draws with no float2 texture coordinate, are now left without the rim. The first ten are written to the log with their whole vertex declaration, and the periodic `[fresnel]` line counts them, which says whether the hypothesis was right.

## 0.6.70t (test build)

- Fresnel works again. 0.6.70s made no rim at all: Direct3D refused the new pixel shader (`0x8876086C` in the log) and the Fresnel gave up for the session. The cause was one instruction that read two different constant registers, which this device refuses (found before, in 0.6.46b). The instruction is split in two, and `Tools/AssemblePixelShader.py` now warns about that pattern. The alpha handling of 0.6.70s (below) is unchanged and still not seen in the game.

## 0.6.70s (test build)

- Fresnel: the rim is no longer drawn over the whole of a flat card. Enemies showed large translucent planes and shards (a plain red one too, with a fixed colour), because the rim overlay ignored the alpha of the texture: billboards, decals and cards of the characters' package, which the game draws alpha tested or blended, got a rim on every pixel of their quad. The overlay now drops the pixels the game's own alpha test drops, and on a blended draw scales the rim by the texture's alpha. (Not yet seen in the game.)

## 0.6.70r (test build)

- Alphabetical order: the live window lists its groups, and the sliders of each group, in alphabetical order (the items are kept sorted as the modules register them); the launcher lists the folders under Graphics, and the settings of every Graphics page, in alphabetical order of the name they show. The other pages keep the order of the file. Nothing else changed.

## 0.6.70q (test build)

- Launcher: one "Shadow Type" for every shadow. It is iFlashlightShadowFilter (Sharp 0, Smooth 1, Soft 2, PCSS 3), and choosing it also sets fSoftShadows, the blur of the game's own shadows: Sharp turns it off (0); any other type turns it on at 2 when it was off and leaves a strength already in the file alone. Undo puts both back. fSoftShadows is no longer listed (it stays in the file, and presets still set it). The game's code did not change; PCSS has no effect on the characters' shadows, which get the same blur as Soft.

## 0.6.70p (test build)

- Launcher: the flashlight's shadow edge (iFlashlightShadowFilter) is named "Flashlight Shadow Type" and lists Sharp (0), Smooth (1), Soft (2) and PCSS (3); the list had no entry for 3, so a file set to PCSS showed the bare number. RiotFix.ini and RiotFix.PIH.ini describe 3 = PCSS and carry fFlashlightPcssLightSize and fFlashlightPcssSearch. Nothing in the game's code changed.

## 0.6.70o (test build)

- Launcher: the rim light settings are named "Fresnel" (Fresnel, Fresnel Packages, Fresnel Thinness, Fresnel Strength, Fresnel Colour From Texture, Fresnel Red, Fresnel Green, Fresnel Blue) and have their own category, Graphics/Fresnel, instead of Graphics/Other. The live window's switch reads "Fresnel on characters". Nothing else changed.

## 0.6.70n (test build)

- Rim light defaults updated to the values tried in the live window: strength 0.213, colour taken from the texture (`fFresnelAuto` 1), fixed colour 0 / 0 / 0 (it only counts when `fFresnelAuto` is below 1). Power stays 16. Code, live window, `RiotFix.ini`, `RiotFix.PIH.ini` and the launcher's table agree.

## 0.6.70m (test build)

- Rim light (Fresnel) moved out of `[Debug]` into `[AdvancedVideo]`, with the values found good as the defaults: `iFresnel` (0 = off), `sFresnelPackages` (10), `fFresnelPower` (16), `fFresnelStrength` (0.88), `fFresnelRed/Green/Blue` (0.30, 0.80, 1.0). The old `[Debug]` names (`iFresnelDebug`, `fFresnelPower`...) are no longer read. The live window group is called "Fresnel". It works in The Suffering only, as before, and still needs `iPerPixelLightning=1`.
- New `fFresnelAuto` (0 to 1, default 0): how much of the rim's colour is taken from the character's own texture (its hue and saturation, brought to full brightness) instead of the fixed colour. The overlay's vertex shader now passes the texture coordinate (TEXCOORD0, read by usage as the flashlight's depth pass does) and its pixel shader reads the texture the game has on stage 0. Not tried in the game: the first thing to look at is whether the colour follows the clothes and skin.
- The launcher lists the settings (Rim Light, Rim Light Packages, Thinness, Strength, Colour From Texture, Red, Green, Blue), from the lines to paste into `RiotFix.ini` (they are also in the repository's `RiotFix.ini` and `RiotFix.PIH.ini`, not shipped in the zip).
- The test lines of 0.6.70d, 0.6.70i and 0.6.70l are gone from the log, except the first four textures made inside the reader and the package count every 600 frames (four lines at most); the `[device] after EndStateBlock ... put back` line stays.

## 0.6.70l (test build)

- Fresnel rim: it can be limited to the draws of some packages of the game. `[Debug] sFresnelPackages` is a list of package numbers (default `10`, the NPCs of The Suffering: characters and monsters; `4` would add Resources, which holds the weapons but also ammunition, keys and other items; `2` is System, which holds the protagonist; empty or `all` = every draw). The package is that of the texture on stage 0 of the draw: RiotTexture tells which resource the game's reader is reading, and a Direct3D texture made while it reads is that resource's. Textures that were not made inside the reader get no rim. If no texture at all is made inside the reader, there is nothing to go by and every draw gets the rim, which the log says.
- Log lines to read: `[fresnel] 0.6.70l: texture ... was made while the game's reader read 10_012B` (the first twelve) and, every 600 frames with the rim on, the count of lit draws by package of their stage-0 texture, how many got the rim, how many were refused, and how many textures were made inside and outside the reader.
- New key to paste into `[Debug]`: `sFresnelPackages=10`. It cannot be changed in the live window (it is text).

## 0.6.70k (test build)

- Fresnel overlay: the 0.6.70j log shows that my explanation was wrong. The repair of the device's table pointer never fired (no "put back" line), so the device still points at the table the hooks were written into; what happened is that the table's CONTENTS went back to the unhooked Present and Reset (the "other table" of 0.6.70i was an inference from those two slots, not a measurement). The frames' own hook (the game's frame hook) went on, which is why the per-frame statistics continued while Present, the draws and the live window did not.
- RiotDevice keeps a copy of the hooked table taken at every Present. After each step of the overlay (start of the state block, EndStateBlock, Capture, the overlay's states, its draw, Apply) it compares the table with that copy, writes back every slot that differs and logs the step and the first slots: `[device] after <step>: N of 119 slots ... had been rewritten and are put back`. It costs one memcmp while nothing changed.

## 0.6.70j (test build)

- Fresnel overlay: found why the flashlight stops. The 0.6.70i log, written at the first overlay draw, shows that the device no longer uses the table of methods RiotFix wrote its hooks into: the device's table was another one (in the heap, its Present and Reset slots the game's originals, not ours), and 375 Presents had gone through our hook before that. So from the moment the overlay made its state block (BeginStateBlock ... EndStateBlock) every hook of every module stopped being called: Present (the frame's end: the depth map was never closed, the live window never drawn), the draws (no per-pixel flashlight, no light trace), the states. That is what the earlier logs showed as "the lines vanish" and the flashlight lit only the floor (what the game draws unhooked). Not proven: which call of the runtime swaps the table (it is the state block's recording, by the time of it). Fix: RiotDevice remembers the table the device was made with and `RiotDeviceRepairTable` puts it back as the device's table; the overlay does it after it makes its state block and after each draw's Capture/Apply, and the log says each time it had to (`[device] the device's table was ..., not the hooked one ...`, 8 lines at most). It does nothing when the table is the same. If the game is stable with it, the Fresnel rim should now show.
- Other modules that record a state block (the bloom, the shadow map, the soft shadows) were not changed: they have worked since 0.6.5x with the hooks in place. If one of them has the same effect, the same call is the fix.

## 0.6.70i (test build, measurement only)

- Fresnel overlay: the 0.6.70h log proves something new. The Frame hook goes on (the fog module counts 600 and then 900 frames) but RiotDevice's Present hook prints nothing after call 300, although it prints on every 300th call and every 5 s of the clock: the callbacks that run before Present (the per-frame lines of the per-pixel light, the ambient occlusion, the beam, the shadow map's end of frame, the live window's drawing) are not called once the first overlay draw has been made. That fits the flashlight failing (its depth map is closed at the end of the frame) and the live window not drawing. What takes the hook away is not known: this build writes, every 2 s of the clock while overlay draws go on, what the device's table holds in the Present slot (compared with ours), the Reset slot, how many Presents RiotDevice has seen and on which device the last one was. No change in drawing.

## 0.6.70h (test build)

- Live window: the Insert key did not open it. The 0.6.70g log proves why: not one key message (WM_KEYDOWN) reached the game's window in the whole session, and the window only ever opened in logs of windowed runs (0.6.68c); every run since 0.6.69e was full screen. The window key (`iGuiKey`) and the reload key (`iGuiReloadKey`) are now also read from the keyboard's state once a frame (`GetAsyncKeyState`), and a press seen both ways counts once. The log says which way saw it: `Gui: opened (keyboard state)` or `(key message)`. With the window open in full screen the mouse works; typing a number into a slider (Ctrl+click) may not, because that needs the key messages.
- Present heartbeat (0.6.70f): the 0.6.70g log has one line only (call 300). Either the session ended before call 600, or the Present hook stops after the first overlay draw; the log cannot tell them apart. It now prints every 300 calls and also every 5 s of the clock, with the number of Present calls, so a session that goes on for 20 s without new lines can only mean the hook stopped.

## 0.6.70g (test build)

- Flashlight shadow: PCSS (percentage-closer soft shadows), `[AdvancedVideo] iFlashlightShadowFilter=3`. The 4 x 4 filter (filter 2) blurs every edge by the same width. This one first searches the depth map around the pixel for blockers (16 reads, a square of `fFlashlightPcssSearch` texels each way), takes their mean depth, and gives the filter a spread that follows the distance from the blocker to the pixel: penumbra = light size x (receiver - blocker) / blocker, so a shadow is sharp where the object touches the surface and softens away from it. `fFlashlightPcssLightSize` (metres, default 0.08) is the light's size, `fFlashlightPcssSearch` (texels, default 12) is the search and also the widest penumbra (twice that). Both are in the live window, group "Shadows". The cone's mask has the same search, so it agrees with the lit pixels. Where the card refuses the PCSS shader the 4 x 4 one is used (the log says so). New: `Tools/MakeSoftSpotLight.py` writes `SpotLightPcss.psh` and `MaskShadowPcss.psh`. Not tested on a card by me: it needs the game test.
- The cone's mask now gets the constants of the filter it really runs (before, a refused 4 x 4 mask that fell back to 2 x 2 still got the 4 x 4 constants).
- Not changed: the characters' shadows (`SoftShadows`) are textures of the silhouette with no depth in them, so the caster's distance to the receiver is not known and there is nothing for PCSS to search. See the answer in the chat.
- Live window (Insert) did not open for the user: the window now logs every key that reaches the game's window (30 lines at most, `Gui: key 0x.. arrived`), and the first three frames it is drawn (`Gui: drawing the window`). It says whether the key does not arrive or the window is not drawn.

## 0.6.70f (test build)

- The Fresnel test is in the live window (key Insert), group "Fresnel (test)": a check box to turn the rim on and off while playing, power, strength, and red, green and blue (the colour was fixed light blue; `[Debug] fFresnelRed/Green/Blue`, default 0.30 / 0.80 / 1.0). The shaders are made at the first overlay draw, so the box works even when the game started with `iFresnelDebug=0`.
- The live window holds up to 64 settings (it was 32, and the new ones would not have fitted).
- Still open: with the rim on, the flashlight lights only the floor. The 0.6.70e log has none of the new PixelLight lines after the first overlay draw, so the module's per-frame callback or its draw hooks are not running. This build adds a heartbeat from the device's Present (every 300 frames, 24 lines at most): the Present count, the clock, whether the watchers are held, and how many times each module's callback has finished. It says whether the frames go on and which module's callback stops.

## 0.6.70e (test build, measurement only)

- The 0.6.70d log (Fresnel on) has no `[fresnel] overlay draw 1000` line, so the overlay stopped after fewer than 1000 draws, within the first frames; the flashlight again lit only the floor. The same log shows no frame lines of the PixelLight module after frame 305 although the volume fog's counters ran two windows of 600 calls.
- Nothing is changed in the drawing. With `iFresnelDebug=1` the log now says why: a line every 60 frames from PixelLight (its frame number, overlay draws, draws without one, held state, the current spot and directional shader), a line when a draw gets no overlay after the overlay had started (which shader is current), and a line for the first refusal of the camera or of the state block's Capture.

## 0.6.70d (test build, measurement only)

- Test with the Fresnel overlay off (`iFresnelDebug=0`, the 0.6.70c log): everything works, the flashlight lights walls and objects, and the log runs to frame 1505 with every periodic line. With the overlay on (the 0.6.70b and 0.6.70c logs), after the first overlay draw the game's own flashlight lines (`[layout]`, `[pixel] spot-light draw`, `[shadowmap] (mode 3)`, the effects' shaders) never appear, and the flashlight lights only the floor. So the overlay is what breaks it; why is not yet known.
- The code pairs every hold of the watchers with its release, so a hold left on is not obvious. This build changes nothing in the drawing: with `iFresnelDebug=1` it writes a `[fresnel] overlay draw N` line every 1000 overlay draws (up to 12) with the PixelLight module's frame number, the clock, how many draws went past while the watchers were held, and whether they are held at that moment. These say whether frames go on and whether the watchers are stuck.

## 0.6.70c (test build, a proof)

- 0.6.70b put the flashlight out (tester's report). Cause found in the code, not yet confirmed in the game: the overlay was drawn with all four colour channels and an alpha of 1, added, and the game's flashlight reads the destination alpha as its cone (the cone's mask draws write alpha alone, the lit draws blend with it). The overlay filled the alpha, so the cone was gone. The overlay now writes red, green and blue only and adds no alpha.
- The 0.6.70b log ends before frame 600, so it has no summary and says nothing about the flashlight; the fix rests on how the game's blend works (the `[shadowmap]` lines of the earlier logs: "blend destination alpha x source + one x destination").

## 0.6.70b (test build, a proof)

- Both games, a test of the Fresnel (rim light) on characters, off by default. `[Debug] iFresnelDebug=1` (needs `iPerPixelLightning=1`) draws, after each lit draw the pixel path knows (a vertex shader with the plain transform that has a spot block or only directional lights), the same triangles once more, added to the scene, in light blue, with the strength sin^2 of the angle between the surface normal and the direction to the camera, to a power. `fFresnelPower` (default 3, 0.5 to 16) is the width of the edge, `fFresnelStrength` (default 1, 0 to 8) the brightness. Both are read at start-up.
- How: the camera in the object's own space is worked out from the draw's matrix (c0 to c3): it is the point where the clip x, y and w are all zero. The normal and position come from a vertex shader of our own (`FresnelVertex.vsh`, the same `m4x4` as the game's lit shaders, so the depth is the same) and `FresnelPixel.psh` does the rest. The states it changes go through a small state block and are put back.
- It is a proof, not a look: every lit draw gets it, scenery included. The question is whether the characters' edge lights up. The log says `[fresnel] ... answered 0x...` for the two shaders, the camera of the first draw, and, in the frame 600 summary, how many overlay draws there were.
- From the 0.6.70a log: the 36 vertex shaders dumped all start with the plain `m4x4 r0, v0, c0`, none uses relative addressing (no skinning on the GPU), the normal comes in v3. That is what this test relies on.

## 0.6.70a (test build, measurement path only)

- Both games: the list of modules that watch the Direct3D device had room for 12 and RiotFix has 22 of them. With the ini of the last log, the 13th to ask was refused (`[device] no room for another set of callbacks`), and that one was the module behind `[Debug] iPixelDump` and `iShaderDump`, so the log had no vertex shader bytecode in it. The list now holds 32. Nothing else changes on screen.
- Why it matters: the Fresnel (rim light) on characters needs to know whether the characters' vertex shaders are skinned and whether the per-pixel path already sends their normal to the pixel shader. `iShaderDump=2` writes the bytecode of the busiest vertex shaders, which answers it without a new feature.

## 0.6.69e (test build)

- The Suffering: soft particles. The 0.6.69d log (build 19:14) answers who sets stage 1. In the line of a sprite left alone, the newest writes are: the game's `1=7` (colour op ADD) at `SUFFERING.EXE+0x8c4dd`, then writes of colour op / alpha op = 1 (disabled) by RiotFix while it held the device (`DINPUT8.dll+0x1087a0`, `0x1087c6` and `0x2599c`, `0x259c1`), and before them the game's `1=1` at `SUFFERING.EXE+0x9bef0`. So the game itself turns stage 1 to ADD for these sprites; the arguments (CURRENT, CURRENT) were written earlier and are not in the last 8. The two kinds of sprite are in the same run: with the flashlight off the window of frame 3000 softened 32032 of 49383 candidates (17351 small, 0 for other stages), the windows of frames 2400 and 3600 left 21325 and 24112 for other stages, so the cache is not simply wrong: the game changes stage 1 between kinds of sprite. Change: stage 1 ADD of CURRENT and CURRENT (alpha off, no texture in stage 1, stage 2 off) is accepted with the same shader as the other two setups; before 0.6.69c the cache read "stage 1 off" for them because RiotFix's own writes reached it, so this is what those sprites got in every build up to 0.6.69b (the one the user saw working with the flashlight on). Not proven: whether the real device does double the colour for this setup (the game's version would be brighter than the soft one); to be judged on screen. The window log now also counts the sprites by stage setup.

## 0.6.69d (test build, measurement only)

- The Suffering: the 0.6.69c log (build 21:36) settles the first half of the soft particles report: "left alone with the depth test off" is 0 in every window, with the flashlight on or off (it was 98 to 100 percent of the candidates with the flashlight off in 0.6.69a). It also shows a second thing that was hidden behind it: almost all the sprites are now left alone for "other texture stages" (26020 of 36976 in the window of frame 1200, 63146 of 63146 in the next, only 9100 softened in the whole run; 0.6.69b softened 193433 in a similar run). The sprite the log names has stage 0 modulate (texture x diffuse) and stage 1 ADD of CURRENT and CURRENT, alpha off, no texture in stage 1; the module only knows stage 1 off, or ADD of CURRENT and DIFFUSE. The same line is in the 0.6.68, 0.6.69a and 0.6.69b logs, so the setup is not new; what changed is that the module no longer takes in the states RiotFix itself writes (the window's backend sets stage 0 and turns stage 1 off every frame), which until 0.6.69b were what made the cache read "stage 1 off". Hypothesis, not proven: the game's own stage 1 is ADD CURRENT CURRENT in the world and the sprites were softened only because RiotFix had overwritten the cache. This build changes nothing in the drawing: the log line of a sprite left alone for its stages now also lists the last 8 writes to stage 1 (colour op, arguments, alpha op) with who made them and whether RiotFix held the device.

## 0.6.69c (test build)

- The Suffering: soft particles only worked with the flashlight on (0.6.68, reported with two screenshots; proven by the 0.6.69a log: with the flashlight off 98 to 100 percent of the candidate sprites were left alone for "depth test off", with it on almost none). The 0.6.69b log says who set D3DRS_ZENABLE to 0 last: `DINPUT8.dll+0x1082b2`, once per frame, right after the game's last write (a 1) of the frame before; in the windows with the flashlight on the game writes ZENABLE again before its sprites, with it off it does not. Reading: the soft particles module keeps a copy of the states the game sets, and a write made by RiotFix itself reached that copy; the device's real state is the game's (the window's backend puts it back with a state block, which does not go through the module's watcher), so the sprites were drawn with the depth test on and only left unsoftened. Not proven: the offset has not been matched to a function (the build's map is not the user's), so the window is the likeliest writer, not a certain one. Change: the module's watchers (states, texture stages, textures, FVF, declaration) ignore calls made while another RiotFix module holds the device (`RiotFlashlightShadowHold`, the way the bloom already does), and the window's drawing (`RiotGuiBridge.cpp`) now holds it around the backend's render.

## 0.6.69b (test build)

- Measurement only, no change of behaviour. The 0.6.69a log (The Suffering, windows of 600 frames) proves the report: with the flashlight OFF, 18810 of 18912 candidate sprites (frame 1200), 4595 of 4690 (1800), 13506 of 13636 (3000) and 667 of 667 (600) were left alone because the game's depth test was off (D3DRS_ZENABLE 0); with it ON, 129 of 29297, 248 of 19955, 0 of 21918 and 0 of 29314. The sprites logged that way are 45 to 230 pixels, added, alpha test ref 5, stage 0 MODULATE and stage 1 ADD, zwrite 0. What is not known is who sets ZENABLE 0: the game (it really draws them without a depth test when the flashlight is off) or a RiotFix pass that leaves it set (the game's own state cache would then not set it again; with the flashlight on, a spot pass of the game sets it back). The last four writes of D3DRS_ZENABLE are now kept with the address that made them (`AddressName`: the game's exe or library, or RiotFix), and written in a `last writes of ZENABLE` line beside the first sprites left alone for the depth test of each window.

## 0.6.69a (test build)

- Measurement only, no change of behaviour. Report (The Suffering, 0.6.68): soft particles only work with the flashlight on. In the 0.6.68 log the window of frame 4800 has 15806 sprites softened and 16923 left alone "with the depth test off" (frame 1200: 19530 softened, none left alone for it), and the beam's counter says 252 of its 600 calls had no flashlight map in that window; both could be the same frames, which is not proven. The soft particles line of each window (every 600 frames, now up to 24 windows instead of 8) is now followed by two lines, `flashlight on` and `flashlight off`, with the frames, the candidate sprites, how many were softened and why the others were left alone, counted apart; the flashlight is "on" when a spot draw was seen this frame or the one before. The first few sprites left alone for the depth test are logged again in each window (their states: zenable, zwrite, blend, stage 0).

## 0.6.68 - release (the accepted test build 0.6.68c, plus the test builds 0.6.68a and 0.6.68b)

- Ties That Bind: the crash when an enemy is hit and blood spreads (`SufferingTTB.exe+0x284A0`, the same place in four logs) is stopped where it happens. The ray walks the nodes of an object's model and, for a node that holds triangles with bit 0 of its flag byte set, the game reads the triangles from `[model + 0xD8]` with no test; in the logs that field is 0 (a loaded model, with the node tree, whose file has no such block). RiotFix now answers -1 (this node was not hit, which the caller takes as such and goes on to the next node) for that node only, and logs it (`Node with no triangle data skipped`). The other rays are not touched.
- 0.6.68b is withdrawn: it hooked the whole ray function, passed no ECX (the function reads it: it crashed at the start of the level, `+0x2B4D9`) and answered "no hit" to every ray against such a model, about one a frame in the first seconds of a level.
- Measured in 0.6.67zb to 0.6.68a: the crash came back with `iAnisotropicFiltering=0`, and not in the one session with `iObjectsReceiveShadows=0`; why that switch makes the game reach such a node is not proven.
- Not settled: with `iPerPixelLightning=1`, the graffiti decal (Ties That Bind, 4 vertices x 2 primitives, DXT5 512x256) looks grey inside, with only its fringe bright, when seen from the side up close in first person; bright with the switch off. The F9 dump (frame 724) shows the two graffiti are in the flashlight's depth map as cone-mask draws (`d`, alpha test reference 2). `[Debug] sShadowMapSkipShapes=4x2` leaves them out (the log counts 2 per frame) and the graffiti looked bright in a third-person shot, but the test at the same oblique angle, with the shape in and out, is not done: the cause (the decal shadowing itself in last frame's map) is a hypothesis. No code was changed for it.

## 0.6.68b (test build, withdrawn: see 0.6.68c)

- Hooked the ray function as a whole; crashed at the start of the level and skipped rays the game answers well.

## 0.6.68a (test build)

- Diagnosis only, no change of behaviour. Ties That Bind crashed again when an enemy was shot and blood spread (0.6.67zb, `SufferingTTB.exe+0x284A0`, a read at address 0): `FUN_0045B990` returned 0 and `FUN_004283c0` used it without a test. The crash log now also shows 0x100 bytes of the object at ESI, its model (the pointer at `+0x68`, 0x100 bytes: the state in the low 2 bits of the byte at `+0xE`, 3 = loaded, and `+0xBC`, `+0xD4`, `+0xD8`) and the function at `+100` of each class's vtable. It tells a model that was unloaded (state not 3) from a loaded model with no data at `+0xD8`.

## 0.6.67 - release (the accepted test build 0.6.67zb plus the test builds 0.6.67a to 0.6.67za)
- The Suffering, the flashlight's shadow no longer misses the ground, and what is not an occluder stays out of it: the terrain's base layer (a blended draw with depth write on and no alpha test) is in the depth map (0.6.67r, always on since 0.6.67u); additive blends (the campfire's flames, glows, sparks) never are (0.6.67w, the campfire cast striped shadows).
- The depth map is made from the flashlight's own light only: a draw lit by a light aimed more than `[Debug] fShadowMapAimLimit` (15 degrees) off the view, or farther than `fShadowMapLightRange` (5 m) from the camera, is another light (a tower's searchlight, a lamp) and stays out (0.6.67o, 0.6.67p).
- What hugs the flashlight casts no shadow: `[Debug] fShadowMapNear`, 1 metre by default, keeps the fence or the wall the character backs against out of the map (0.6.67s, 0.6.67t). 0 gives the old behaviour.
- The window (Insert), in "Live settings", Flashlight: a "Shadow" tab next to "Settings" lists the draws of the flashlight's depth map by shape, with Solo, "Left out" ticks, the light table, the map size and the nearest-distance slider, and "Write this to the log" (0.6.67l to 0.6.67v). `sShadowMapSkipShapes` takes up to 64 shapes.
- Debug: `[Debug] iLightWireframe=1` or the key `iLightWireKey` (F7) draws the flashlight over the frame, white line for its length, rings for its pool of light, and a circle for the area its shadow map covers (0.6.67f to 0.6.67k).
- Volumetric fog defaults are now `fVolumetricVisibility=40`, `fVolumetricFalloff=0.05`, `fVolumetricBase=1.5`, in the code, in the window's "Default" buttons and in the three inis (0.6.67x).
- The Suffering, the weapon selector keeps its cells whole: the fourth slot's icon is no longer drawn 240 pixels to the right of its frame (0.6.67e), and the fifth slot's right border and last digit are no longer drawn far to the right of the row (0.6.67zb).
- Settings: some are joined and some renamed, and the old names are NOT read any more (a `.ini` made for 0.6.66 has to be changed by hand): `iFlashlightPerPixel` is gone (`iPerPixelLightning` is the one switch), `iFlashlightShadowSize` is gone (`iDynamicShadowsResolution` is the size), and `fFlashlightBrightness`, `fFlashlightReach`, `fReflectionReach`, `fReflectionRipple`, `fReflectionRippleSpeed`, `fVolumetricLightningGlow` became `fFlashlightRadius`, `fFlashlightLength`, `fReflectionLength`, `fReflectionDistortion`, `fReflectionDistortionSpeed`, `fVolumetricLightningEmissive` (0.6.67e).
- Launcher: one style for the choice lists ("value - text", "Original Behavior", "Default", "(Recommended)"), the texts and names rewritten by hand, 22 settings show their own key (0.6.67d, 0.6.67e).
- Debug: `[Debug] iLogHud=1` logs up to 1000 call chains of 2D quads (was 300) and 80 inventory cells (was 12); the measurement of the big draws on the F9 frame of the depth map (0.6.67q) stays; it changes nothing in the game.
- Presets: `4K` and `FullHD` (The Suffering) take the new fog defaults (40 / 0.05 / 1.5; they had 8 / 0.2 and no base); the test preset `TTB Teste 5 Aniso sem mips` is gone.
- Credits: Dear ImGui (Omar Cornut and contributors, MIT), which draws the window, is now named in the README's credits; its licence text is in the new `ThirdPartyLicences.txt`, which goes in every release next to the README.
- Not settled: blood pools and other flat decals getting a pale mirror of the scene: the log of the F10 dump (frame 708) shows four flat blended draws of 113 vertices x 439 primitives, DXT5 128x128, 12288 to 14336 units on the short side, taken for water; `[Water] fReflectionMinSide=16384` kept them out in one test, not settled in more rooms and the default stays 8192; the cause of the blood pools with CPU mips; the pale translucent sheets on the Ties That Bind prison yard floor; `fBloomIntensity` has no effect in Ties That Bind's bloom mode 1; the combat music's category on the PS2 and Xbox; stairs showing thin bands per step under the flashlight's shadow.

## 0.6.67zb - accepted as 0.6.67 (the weapon selector's fifth cell no longer splits)
- The Suffering, with five weapons in the selector, the last cell's right border and its last digit were drawn far to the right of the cell (a lone "9" and a vertical line past the row). Measured with `[Debug] iLogHud=1` (0.6.67za): the fifth cell spans x 1087 to 1327 of 1920; its right border starts at 1310 and its last digit at 1284, both past two thirds of the screen (1280), where the row rule did not apply, so each took the anchor of its own left edge ("right" and "centre") and was placed at 1465 and 1203. A quad now belongs to the row also when it starts before the row's last cell ends. The sixth slot never existed: the "9" was the fifth cell's. Seen in the game: fixed.

## 0.6.67za - test build (measurement: the weapon selector's sixth slot, third try)
- (The `[hud row]` lines were taken out again in 0.6.67.) The `[hud row]` lines of 0.6.67z started at x 1000 and stopped at 60: they were used up by the digits of the fourth and fifth cells (each digit is drawn in several passes) and ended just before the sixth slot. They now start at x 1300 (the sixth cell begins at about 1340) and stop at 200. Nothing else changes.

## 0.6.67z - test build (measurement: the weapon selector's sixth slot, second try)
- `[Debug] iLogHud=1` also writes up to 60 `[hud row]` lines: every 2D quad of the selector's row (y 80 to 260) that starts at x 1000 or more, whatever its call chain. The log of 0.6.67y showed that only the five weapon cells and the grenade cell go through the inventory-cell anchoring; the sixth slot's frame and count draw through chains already listed for the other cells, so they were never printed. Nothing else changes.

## 0.6.67y - test build (measurement: the weapon selector's sixth slot)
- `[Debug] iLogHud=1` now logs up to 1000 call chains of 2D quads (was 300) and up to 80 inventory cells and icon cells (were 12 and 20), so the sixth slot of the weapon selector ("9" and the frame in the wrong place) is in the log. Nothing else changes.

## 0.6.67x - test build (volumetric fog defaults)
- The volumetric fog's defaults are now the values tuned in the window: falloff 0.05 (a thin layer on the floor) and base 1.5 under the eye; visibility stays 40. They are the code's defaults, the "Default" buttons of the window and the values of the three inis.

## 0.6.67w - test build (flames no longer cast shadows)
- A draw blended additively (flames, glows, sparks) is never an occluder of the flashlight's map: it adds light, it does not block it. The campfire's Fire model (28 vertices, 14 primitives) was let in by the alpha-test and the depth-write rules and cast striped shadows on the ground.

## 0.6.67v - test build (the flashlight shadow page inside the Flashlight section)
- The window's "Flashlight shadow" tab is gone: its page is now the "Shadow" tab inside the Flashlight section of "Live settings" (that section has two tabs: Settings, with its sliders, and Shadow). The section is there even when no flashlight slider is live.

## 0.6.67u - test build (the ground's base layer is always in the map)
- The blended draw with depth write on and no alpha test (the terrain's base layer) is always an occluder of the flashlight's map now: the key `iShadowMapOpaqueBlended` of 0.6.67r is gone, nothing to set. `fShadowMapNear` (default 1 m) stays in [Debug] and has its slider on the "Flashlight shadow" page.

## 0.6.67t - test build (the two new keys on by default)
- `[Debug] fShadowMapNear` now defaults to 1 metre: tested in the game on the fence and the wall the character backs against, 1.0 m was the value that kept the fence's shadows and the white wall out of the map. 0 gives the old behaviour.
- `[Debug] iShadowMapOpaqueBlended` now defaults to 1: tested in the game, the ground's base layer is in the map. 0 gives the old behaviour.
- Nothing to paste in the inis: the defaults are in the code. A line of these two keys in an ini still wins.

## 0.6.67s - test build (what hugs the light casts no shadow)
- Seen in the prints: backing the character against a fence, the map filled with the fence and the flashlight cast the fence's diamond shadows ahead of it; backing against a wall, the map filled with the wall and the flashlight lit nothing. The surface is at the light, not between the light and the scene the player sees.
- New `[Debug] fShadowMapNear` (metres, default 0 = as before: the map's near plane is its range / 60), and a slider on the "Flashlight shadow" page: what is closer to the light than this is not in the map. The lookup uses the same plane, so what is cut is not shadowed either.

## 0.6.67r - test build (the terrain's base layer into the flashlight's depth map)
- From the 0.6.67q log and the engine's layer loop (FUN_004994f0, a base layer and distance-faded layers over it): the ground's base-layer draws (72 vertices x 144 primitives, texture 128x128 DXT1, blend on, depth write on, alpha test off) were all left out of the map as "blended", so the ground was missing from it.
- New `[Debug] iShadowMapOpaqueBlended` (default 0 = as before): 1 lets a blended draw with depth write on and no alpha test into the map as an occluder. It shows as fate `a` in the shapes table.

## 0.6.67q - test build (measurement: why the terrain is not in the flashlight's depth map)
- Nothing changes in the game. On the F9 frame (`[Debug] iShadowMapDumpKey`), the log lists the big draws (100 primitives or more) in groups: the engine's call site (one of the 8 callers of the engine's indexed-draw wrapper, found on the stack; 0 when it does not come through it), the vertex layout, the kind of vertex shader, the blend state, and whether the map recorded them. Groups that are big and "NOT recorded" are the terrain's candidates.

## 0.6.67p - test build (a light too far from the camera is not the flashlight)
- With 0.6.67o the light table showed, at one spot and two frames apart (9178 and 9456), the map flip between two lights: a lamp 12.7 m to the camera's right, aimed 7.7 degrees off the view (so inside the 15 degrees of `fShadowMapAimLimit`), with 43 draws, and the flashlight, 2.2 m ahead and 0.0 degrees off, with 39. The reference follows the light with more draws, so a small move flipped the whole map (and with it the shadows) between the lamp's view and the flashlight's.
- New `[Debug] fShadowMapLightRange` (default 5 metres, 0 = off): a light farther than this from the camera is another light, treated like one outside the aim limit (out of the map, not in the vote for the reference, its pixel shaders stay lit). Every flashlight light seen is within 2.2 m of the camera (1.1 m behind it in first person).
- "Write this to the log" also gives the range.

## 0.6.67o - test build (only the flashlight's own light makes the depth map)
- Found with the light table of 0.6.67n: the draws of the "spot" kind are lit by several lights, and the map's reference was the screen place most draws agreed on, so a tower's searchlight (17 m ahead, 83 degrees off the view, 100 draws) won over the flashlight (2.2 m ahead, 0.0 degrees off the view, 68 draws): the map was made from the tower, the flashlight's draws all counted as another camera and read nothing right. With Solo on the flashlight's light the corner map became the flashlight's view of the stairs.
- New `[Debug] fShadowMapAimLimit` (default 15, 0 = off): a draw whose light is aimed more than this many degrees off the camera's view is another light. It is left out of the depth map, takes no part in choosing the reference or the pose, and its pixel shaders read no shadow (they stay lit). The flashlight is aimed along the view in every frame seen (0.0 degrees).
- The page's metres were wrong (they were not divided by 4096 until a mask draw had been seen); fixed.
- "Write this to the log" also writes how many draws and lookups the aim limit left out.

## 0.6.67n - test build (the page lists the lights behind the draws)
- Debug: the "Flashlight shadow" page has a table of the lights of the last frame. Every "spot" draw carries the light the game lit that object with, and those are not all the flashlight (searchlights on the towers, lamps). A light is told by where it is in the camera's own axes (ahead, right, up, in game units and metres) and how far its aim is from the view; its draws and their fates (d, a, o, b, s) are counted. A Solo button draws only that light's draws into the map. The same table is written to the log by "Write this to the log".

## 0.6.67m - test build (the window's "Flashlight shadow" page: light position, solo, map size, shadow alone, log)
- Debug: the page shows where the flashlight's light is seen from the camera (units ahead, to the right and up, the distance in metres, how many degrees its aim is off the view, its depth w, and the apex the lookup uses after the learned back-off), for the spot draws and the mask draws.
- Debug: a Solo button on each row draws only that shape into the depth map, so the corner map shows where it lands; "Solo off" undoes it.
- Debug: the corner map's size is a slider (128 to 1000 pixels). The cone on the world can be shown normal, as the shadow alone or upside down while playing (`iFlashlightWorldShadow=1` needed).
- Debug: "Write this to the log" writes the poses, the table of shapes, the solo and the skip line to RiotFix.log; every tick and every solo is logged as it happens.

## 0.6.67l - test build (a window page to take shapes out of the flashlight's depth map while playing)
- Debug: RiotFix's window (Insert) has a new page, "Flashlight shadow". It lists the draws the flashlight's depth map is given in the last frame, by shape (kind, vertices x primitives), with how many went into the map (d), were admitted with their alpha (a), came from another camera (o), were blended and left out (b) or were left out by a skip (s), and how near the nearest one is; the ones whose origin is behind the camera come first. A box on each row leaves that shape out of the map at once (no restart), a button leaves out everything behind the camera that is in the map, "Back to RiotFix.ini's list" restores the file's `sShadowMapSkipShapes`, and the line to keep the choice is shown with a Copy button. Nothing is counted while the page is shut. Needs `iFlashlightDynamicShadow=1`.
- `sShadowMapSkipShapes` takes up to 64 shapes (was 16) and a line up to 640 characters.

## 0.6.67k - test build (the wireframe takes the flashlight from the shadow map's pose)
- Debug: counting draws (0.6.67j) still took the tower's searchlight for the flashlight in some frames (frame 845 of the FlashLightOff log: 102 draws against the flashlight's 75; the videos show the searchlight's long cone drawn). The wireframe now takes the group the shadow map's last spot pose belongs to (it matched in every frame logged with the map on), and, when the map has no pose (`iFlashlightDynamicShadow=0`), the group with the strongest light (the flashlight 0.05, the searchlight 0.01). The log line says which rule was used.

## 0.6.67j - test build (the wireframe takes the light that lit the most draws)
- Debug: the 0.6.67i log showed the flashlight's light behind the camera (depth about 4300 units) while a tower's searchlight was nearer in depth (2431), so the searchlight was drawn as the flashlight in that frame. The wireframe now takes the light that lit the most draws of the frame (the flashlight lights 25 to 40, the searchlight 3), the nearest in depth on a tie.

## 0.6.67i - test build (the wireframe takes the nearest light for the flashlight)
- Debug: 0.6.67h took the shadow map's last spot pose for the flashlight, but that pose is only the last spot draw on the flashlight's camera, and the tower's searchlight is one too: in some frames the searchlight was drawn as the flashlight. The wireframe now takes the light nearest to the camera (smallest depth) for it, as the player carries it; the log says which group the shadow map's pose is.

## 0.6.67h - test build (the wireframe follows the flashlight)
- Debug: the wireframe now draws only the player's flashlight, found as the light the shadow map takes for it (the weapon in first person has a camera of its own, and its draws made lights that were not the flashlight, drawn displaced and changing from frame to frame); `iLightWireOthers=1` draws the other spot lights too. The rings have 64 segments (they showed corners near the camera). `iLightWireDepth=1` hides the wireframe behind the scene when the game's depth buffer is still there at the end of the frame. The log (`[lightwire]`, up to 3 lines 120 frames apart) lists each light group with how many draws used it, its place in clip space and its reach, so the pose can be told from the weapon's.

## 0.6.67g - test build (the wireframe in first person)
- Debug: the flashlight wireframe of 0.6.67f showed nothing in first person, where the flashlight's light sits behind the camera and the first version dropped any light it could not put on the screen. The lines are now cut to what the camera sees (in clip space), so a light behind the camera still draws its axis and rings; the same light seen by many draws is told apart by its clip-space position, and up to 6 spot lights are drawn (the tower's searchlights are some).

## 0.6.67f - test build (a wireframe of the flashlight)
- Debug: `[Debug] iLightWireframe=1`, or the key `iLightWireKey` (118 = F7) while playing, draws the flashlight over the frame: a white line for its length, rings across it that follow the pool of light, and, when the flashlight's shadow map is on, a cyan circle and four lines for the area the map covers. The rings use the pixel shader's own formula, so `fFlashlightLength` and `fFlashlightRadius` (and their sliders) change them at once. Where a ring lies depends on `fLightWireThreshold`, a light level chosen by eye: the game has no edge to the pool. It needs `iPerPixelLightning=1` and changes nothing in the picture while it is off.
- The shadow circle is the circle inside the depth map's square view, not the square itself.

## 0.6.67e - test build (the launcher list, the launcher's own texts and the inventory icon)
- Settings: some are joined and some renamed, and the old names are NOT read any more (a `.ini` made for 0.6.66 has to be changed by hand):
  - `iFlashlightPerPixel` is gone: `iPerPixelLightning` is the one switch for the pixel path. 1 = the flashlight per pixel (and, in The Suffering, the other lights per pixel too); 0 = the game's own. The old middle state (flashlight per pixel without the other lights) no longer exists.
  - `iFlashlightShadowSize` is gone: `iDynamicShadowsResolution` is the shadow texture size of the characters and the side of the flashlight's depth map (256 to 2048 for the map).
  - Renamed: `fFlashlightBrightness` to `fFlashlightRadius`, `fFlashlightReach` to `fFlashlightLength`, `fReflectionReach` to `fReflectionLength`, `fReflectionRipple` to `fReflectionDistortion`, `fReflectionRippleSpeed` to `fReflectionDistortionSpeed`, `fVolumetricLightningGlow` to `fVolumetricLightningEmissive`. The window's sliders follow.
- Launcher, one style for the choice lists (0.6.67d): a list of numbers is written "value - text" ("0 - Original Behavior"), an on/off list plainly ("Off", "On"); "Original Behavior" is what the game does and "Default" only the value RiotFix ships; "(Recommended)" everywhere; the field of view list says Third Person and First Person; the VSync and bloom lists say again what "On" and "Off" mean; the MSAA entry that follows the game's own option says it does nothing. "1.0 - On", "0 - On" and "2 - On" became "Original Behavior" or "Default" according to what the value is.
- Launcher: the texts of the choice lists and the names were rewritten by hand ("Original Behavior", "Default", "Show RiotFix Version", the field of view and frame rate lists and so on); `LauncherOptions.c` is the file of that edit. The frame rate list had `90 (Breaks Logic)` and `120 (Breaks Logic)` as VALUES, which would have been written to the `.ini`; they are labels again, the values stay 90 and 120.
- Launcher: 22 settings show their own key instead of a made-up name (the bloom, the ambient occlusion, the shadow thresholds, the reflection and the volumetric beam ones); `iObjectsReceiveShadows` is listed as "Shadows React to Environment"; "Flashlight Reach" and "Flashlight Brightness" became "Flashlight Length" and "Flashlight Radius".
- The Suffering, with four or more weapons and items the inventory icon of the fourth slot was drawn 240 pixels to the right of its frame, over the wall. Measured with `[Debug] iLogHud=1` (0.6.67d): the cells of the row sit at x 71.0, 325.0, 578.9 and 832.8 of 1920; the fourth starts at 0.43 of the screen, so the left-edge rule gave it the "centre" anchor while the first three took "left"; the icon is drawn inside the cell's own draw call, with that anchor (`[icon cell] ... forced 2`), and moved by the widescreen box's `HudOffset` (240); the frame and the count, drawn by the row, stayed at the left. A cell now takes the anchor of its row when the row is already known and is farther left (the leftmost anchor of a row wins). Not yet seen in the game.

## 0.6.66 - release (the accepted test build 0.6.66o plus the test builds 0.6.66a to 0.6.66n)
- Ties That Bind, the combat music of an enemy wave is heard from its start (it was silent until the event ended): while a sound is in its category RiotFix opens the category, and closes it again afterwards. Always on, no ini key (0.6.66n and 0.6.66o).
- Ties That Bind, the effects run: the bloom, the depth fog, the ambient occlusion, the beam and the glow had no place to run and now have (0.6.66b); their lengths work in Ties That Bind's units (0.6.66c, 0.6.66f).
- Ties That Bind, the water reflection no longer lands on the ribbons of the cobblestone street: a flat blended draw is water only with a square texture (`[Water] iReflectionSquareTexture`, 0.6.66h).
- Anisotropic filtering makes the mip levels of the textures that have only one on the CPU (`iAnisotropicGenerateMips`, 0.6.66a). The Ties That Bind presets and `RiotFix.TTB.ini` leave it off: the game has its own, and with it on the blood pools did not render.
- The bloom's threshold and intensity are live in the window (`iBloom=3`, 0.6.66j); a low threshold (0.05) brings back the halos of distant lamps under the fog.
- Presets for Ties That Bind: `TTB Default`, `TTB FullHD`, `TTB 4K`, and `[Preset] Game=` so each game lists only its own (0.6.66i).
- `RiotFix.TTB.ini` holds the keys it lacked, so the launcher lists them (0.6.66c).
- Audio log (with `[Debug] sWatchSound`): the play, the volume, the per-frame settling of a sound in its category and the seven categories' own settings (0.6.66j to 0.6.66m). Nothing changes in the game when it is off.
- Not settled: the cause of the blood pools with CPU mips (needed for The Suffering); the pale translucent sheets on the floor of the prison yard (a decoration, model 61_0095, material 61_0340 with UV generation "reflection", texture 61_00c3, DXT5 256x256); `fBloomIntensity` has no effect in Ties That Bind's bloom mode 1; what opens the combat music's category on the PS2 and Xbox.

## 0.6.66o (on top of 0.6.66n) - accepted as 0.6.66
- Ties That Bind: the combat music of an enemy wave (sound category 2) was silent until the event ended. The log shows why: the category's attenuation sits at 1.0 (silence) once the level music (category 1) has faded out, the music's volume is worked out against that when it comes in, and only a scripted sequence ever raises the category (0.5 over half a second at its start, back to 1.0 at its end). The wave's own request never raises it. Now, while a sound is in that category and the category is silent, RiotFix lowers its attenuation to 0 over half a second (a sequence's 0.5 was heard too quiet), and gives the 1.0 back when the category is empty again. Always on: there is no ini key (the 0.6.66n test key `iFixCombatMusic` is gone). Confirmed working in several places.

## 0.6.66m (on top of 0.6.66l) - test build
- Audio log (Ties That Bind, with [Debug] `sWatchSound` set): the seven sound categories' own settings and the global fade are written down whenever they change, whatever sound there is (`[watch] category N: volume, attenuation -> target at rate, fade times, paused, one at a time or several, sounds in the list`). The music of the wave event is silent because its category's attenuation is 1.0 when the sound comes in; this says when the category is given that value and when it is changed.

## 0.6.66l (on top of 0.6.66k) - test build
- Audio log (Ties That Bind, with [Debug] `sWatchSound` set): a hook on the call that, once per frame and for every sound, settles the sound in its category (FUN_004470A0, called from the per-frame update at 0x447BEC). For the watched sounds it lets the engine do its work and then writes down what decides whether the sound is heard: the flags, the fade (state, attenuation, volume factor, rate), the category (pause, exclusive or not, volume, attenuation, the sound it is replacing, and every entry of its list with priority and state), the global fade and the frame time. A line is written whenever something that is not a fade changes and every 250 ms in between. It is for the music of the wave event that is heard only when the event ends. Nothing about the game's behaviour changes.

## 0.6.66k (on top of 0.6.66j) - test build
- Audio log (Ties That Bind, with [Debug] `sWatchSound` set): a hook on the engine's own volume method of its sound objects (the method that takes a linear volume, multiplies it by a global, drops a change smaller than a limit of the sound's category and then calls DirectSound's SetVolume). For the watched sounds the log says the volume the method is asked for, including the calls it then drops, the last volume it applied and the exact address that called it (`[watch] the engine's volume method ...`), one line each time the asked volume changes. It finds who keeps a music at silence while an event runs. Nothing changes in the game.

## 0.6.66j (on top of 0.6.66i) - test build
- The bloom's threshold and intensity are live in the window (page Live settings, group "Bloom"; threshold only with `iBloom=3`): with the depth fog on, a low threshold (0.05) brings back the halos of distant lamps, and it can now be tuned without restarting.
- Audio log: the sound that is told to play, and the volume set on a watched sound ([Debug] `sWatchSound`), now say where the engine's call returns to (`called from SufferingTTB.exe+0x...`, exact). The old chain of callers on the play line was a scan of the stack and could hold old addresses (it pointed into the engine's allocator once); it stays, marked as such. To find who starts a music at silence and who raises it later.

## 0.6.66i (on top of 0.6.66h) - test build
- Presets for Ties That Bind: `Presets/TTB Default.ini`, `TTB FullHD.ini` and `TTB 4K.ini`, made from the user's own Ties That Bind `RiotFix.ini` (his bias 3000 / slope 500, glow radius, water and bloom values). Full HD and 4K turn on everything RiotFix adds (per-pixel light, flashlight shadow, volumetric light and fog, ambient occlusion, bloom 3, soft particles, water reflection 4, anisotropic 16 with mips) and differ only in the shadow sizes: 1024 against 2048 (`iDynamicShadowsResolution`, `iFlashlightShadowSize`). `iShadowBias` is 3000 at 1024 (his) and 1500 at 2048: half the texel, half the bias - a hypothesis, not measured. Ambient occlusion has his live values (0.443, radius 0.316, bias 0, smoothing 3.75), which his file did not hold (its intensity was 0).
- Ties That Bind does not need RiotFix's anisotropic filtering (the user: the game has its own; the log agrees: 282 of the first 333 textures the game made came with all their mip levels): `TTB FullHD`, `TTB 4K` and `RiotFix.TTB.ini` now have `iAnisotropicFiltering=0` and `iAnisotropicGenerateMips=0`. That also takes the CPU-made mip levels out of the blood pool test.
- Blood pools: with `TTB FullHD` and anisotropic/mips off they render (the user). `TTB Teste 5 Aniso sem mips` separates the two: anisotropic 16x on, `iAnisotropicGenerateMips=0`.
- The TTB presets (`TTB FullHD`, `TTB 4K`) now carry the values the author tuned in play: `fBloomThreshold=0.05` (the fog pass runs before our bloom and mixes distant lamps with the fog colour, which took them under the old threshold of 0.25, so their halo vanished; at 0.05 it is back, tested by the author), and the depth fog at visibility 32.561, falloff 0.050, base 3.000 (the defaults of `RiotFix.ini` stay 40 / 0.2 / 0.343). The four first test presets are gone.
- A preset may say `[Preset] Game=PIH` or `Game=TTB`; the game and the launcher list only the presets of their own game (no `Game` = both). The three presets of The Suffering got `Game=PIH`, so Ties That Bind no longer offers them. "Default" first in the list now also holds for "TTB Default".

## 0.6.66h (on top of 0.6.66g) - test build
- What SurrealEd says about the two things in question (screenshots of the user): the mirror-like ribbons on the cobblestones are a `Decoration` (model 82_18cd, material 82_0305, texture 82_01fb, 128x64 DXT5, blend alpha, baked light); the water of the street sewer is a `Water Volume` (model 7_06cd, a triangulated plane, material 7_0f7b a layered material, first layer texture 7_04e5, 64x64 DXT5, blend alpha). Both are flat, blended over and at y 0, which is how the ribbons passed every rule.
- New `[Water] iReflectionSquareTexture` (code default 0, `RiotFix.TTB.ini` 1): a flat blended draw is water only when its stage 0 texture is square. The water textures measured are square (64x64 here; 128 and 256 in The Suffering); the ribbons' is 128x64. A draw whose texture cannot be read is left to the other rules. A line `[water] frame N: X flat blended draws ... not square` counts them. In the launcher: a checkbox ("Water Square Textures Only").
- It is a rule from two measurements, not a proof: the sewer's other water layers and the other Ties That Bind levels' water may use other sizes. The log of 0.6.66g's `[water] a kind of draw given a reflection` lines says what else is let through; if a real water is left without reflection, the key goes to 0 and the line says which texture it was.
- `RiotFix.ini` and `RiotFix.PIH.ini` get the key with 0, so The Suffering does not change.

## 0.6.66g (on top of 0.6.66f) - test build
- Ties That Bind, the water reflection: it also lands on things that are not water: curved translucent ribbons on a cobblestone street (screenshot of 17:26, they look like mirrors) and, with `iLogDraws=5`, a blue (added) flat sheet behind a fence. The ribbons are long and curved, so the bounding box of each is over 4 units on both sides and the short-side rule (`fReflectionMinSide`) lets them through. Two logs of the dump mode (17:13 and 17:22) hold no F10 dump at all, so the draws' own numbers are still not known.
- Measurement, nothing in the picture changes: every kind of draw that passes the water rule is written to the log once, when first seen (`[water] a kind of draw given a reflection (frame N): texture DXT5 64x64, extent a x b units in its object, y, vertices, primitives, alpha test, blend source`), up to 48 kinds, and the counts every 3000 frames (`[water] reflected so far, kind K: ...`). No F10 and no `iLogDraws` needed: play in the street with the ribbons, then in the sewer water, and the log says what each one is. Pressing the dump key now also writes `[water] key 121 pressed: the next frame is listed`, which tells at once whether the key was read.
- Not done on purpose: no new rule yet. A rule against the ribbons and the street sheet needs their texture and shape, which this line gives.

## 0.6.66f (on top of 0.6.66e) - test build
- Fixed (Ties That Bind, the AO alone view pure white, no slider changing it): the depth view of 0.6.66e showed the depth texture holds the scene (sky magenta, the buildings, the fence and the figure in grey), so the AO's reading was at fault. A numpy copy of the shader (`/tmp` only, same constants, the TTB projection, 24-bit depth) gave occlusion 1.000 everywhere with Ties That Bind's lengths and the right occlusion with the same room 2048 times larger. The cause: the shader divides the normal by the length of a cross product of two neighbour differences with a floor of 1 (`max r4.x, r4.x, c0.w`, squared length 1 in game units). In The Suffering that product is far above 1; in Ties That Bind (pixel step 0.006 units at 5 units away) it is about 1e-9, so the floor won and the normal was a vector of length 1e-5: V.N never passed the bias, nothing shaded.
- The AO now always works in The Suffering's scale: B is multiplied by 2048 / `RiotUnitsPerEditor()` (1 in The Suffering, so nothing changes there) and R is `Radius` x 4096 in both games. The shader is the same bytes. The log line of a pass prints that scaled B and R.
- Not done on purpose: the floor itself stays 1 (changing it would change The Suffering's accepted picture near walls).

## 0.6.66e (on top of 0.6.66d) - test build
- The log of 0.6.66d answered the question it asked: in Ties That Bind the scene is drawn into two render-target textures that take turns (format 21), and the depth surface the device holds at the effects' pass IS our INTZ texture's. So the white AO is not a depth surface mismatch. What is left to look at is the depth's content (cleared before the pass? or read wrongly).
- `[Debug] iAmbientOcclusionView = 2` (the ini only; the window's switch is 0 or 1) replaces the picture with what the depth texture holds, through the flashlight map viewer's shader: grey = 1 - depth (dark = far), magenta where it holds nothing (depth 1, or beyond about 1500 units). Full magenta: the depth is empty at the pass. Grey with the room's shape: the depth is there and the AO's reading of it is what is wrong. Needs fAmbientOcclusion above 0.

## 0.6.66d (on top of 0.6.66c) - test build
- Measurement only, nothing in the picture changes. Ties That Bind, log of 0.6.66c: the ambient occlusion alone view is pure white and no slider changes it. The facts of the log: the scene the effects see is 1600x900 in format 21 (the device's back buffer is format 22), so it is a render-target texture and not the back buffer; the sprites the soft particles looked at (678 of them) were all drawn with the depth test off. The hypothesis: the game draws its scene with a depth surface other than the one the INTZ texture replaced, so the texture holds no depth (every pixel reads as sky, which the AO leaves white). New log line `[depth] at the effects' pass: ...` (up to 12 times, when the pair changes) with the scene's target, the back buffer, the device's depth surface and our INTZ texture's surface, and whether they are the same.

## 0.6.66c (on top of 0.6.66b) - test build
- Ties That Bind, first run with the bloom's call found (log of 0.6.66b): the bloom of our own, the depth fog, the ambient occlusion, the beam and the glow all run now (passes in the log, the game closed normally). But every length in them was The Suffering's: 2048 game units to an editor unit (fog, soft particles, water) and 4096 to the AO's metre, and in Ties That Bind a unit is about an editor unit. So the fog (visibility 40 x 2048) was a hundred thousand units, nothing, and the AO's radius (675 units) wider than the rooms.
- New `RiotUnitsPerEditor()`: 2048 in The Suffering, 1 in Ties That Bind. Used by the volumetric fog, the game's distance fog, the soft particles, the two water reflections, the AO radius (2 x it, the 4096 of before) and the size of a flat draw the water census looks at (2 editor units).
- Evidence for the factor 1 (a measurement of the logs, not of the game): the glow's light strengths are 4 to 6 in Ties That Bind against 2.4e7 to 5.4e7 (a ratio of about 2048 squared), the flashlight's reach 15 against 24576 (about 2048 to 1 with a 1.3 times shorter light), the lamp of the screenshot about 10 units away. The near plane (0.15625 against 32) does not fit as well. If the fog or the AO look wrong, the window's sliders say it quickly (visibility, falloff, base, radius).
- `RiotFix.TTB.ini`: `fReflectionMaxObjectY` 0.5 and `fReflectionMinSide` 4 (those two are in the game's units, 1000 and 8192 in The Suffering).
- `RiotFix.TTB.ini` had no `[Debug] iGuiWindow` (the default is 0), so the Dear ImGui window never opened in Ties That Bind: the Gui keys (`iGuiWindow`, `iGuiKey`, `iGuiReloadKey`, `iGuiShowFps`, `iGuiShowGraph`) and `iLogHitches` are in it now, as in `RiotFix.ini`. The log of the first TTB runs had no `Gui` line at all, which is how it shows.
- `RiotFix.TTB.ini` also lacked 13 more keys of `RiotFix.ini`, and the launcher only lists what the ini holds, so these were missing from its pages in Ties That Bind: `[Controller] iAimAssist` (0; measured for TTB), `iControllerIcons`, `iControllerIconOffset`; `[AdvancedVideo] fFlashlightReach`, `fFlashlightBrightness`, `iFlashlightShadowSize`, `fFlashlightShadowAngle`, `fShadowGrazing`; `[Modding] iModLoader`, `iFlipTextures`, `iLogLoadedFiles`; `[Debug] iLogBloom`, `iDumpChunks`. Left out on purpose: the flashlight cone keys and `fCullingRenderDistance` (The Suffering only in the launcher).
- Not changed: the units inside the pixel-light and shadow code (the shadow bias in the ini is a value of its own per game).

## 0.6.66b (on top of 0.6.66a) - test build
- Ties That Bind: the place where the scene is finished and the interface is not drawn yet is found (Ghidra, by the bloom's own constants: the grey weights 0xFF484848 and 0xFF404040 are only in FUN_00494690, whose only caller is the call at 0x4A2385). It is the same bloom draw as The Suffering's (object in ecx, three targets, 7 taps in 4 passes). Until now it was not read, so in this game the bloom, the depth fog, and very likely the ambient occlusion, the beam and the glow had no place to run (log of the first TTB run: `Bloom: not available in this game yet`, fog `NOT in place`).
- The game's own colour field of the bloom is not read by the TTB function, so `fBloomIntensity` in mode 1 does nothing there; `iBloom` 0 (off), 1 (the game's) and 3 (our own) work. Not tested: the call may never run if the game's debug table switches the bloom off (the log would show no passes), and the depth effects were made for the projection of The Suffering (A 1, B -32; the TTB log says B -0.15625), so they may need their scale looked at once they run.

## 0.6.66a (on top of 0.6.65) - test build
- Anisotropic filtering, third step: the mip levels are made on the CPU. The log of 0.6.64e showed the video card answers D3DOK_NOAUTOGEN for DXT1, DXT3 and DXT5 (no automatic levels), so no texture was changed, and that most of the game's textures have one level only (about 270 DXT1 and 125 DXT5 against 20 with more).
- A texture the game makes with one level (DXT1, DXT3 or DXT5, managed pool, no special use, both sides a multiple of 4 and 8 or more) is now made with the whole chain of levels. At its first use (and again after the game locks its level 0 once more through the texture) level 0 is decoded, reduced by a 2 x 2 average (colour weighted by alpha), and each level below is encoded back to the same format. The levels are ready before the game's SetTexture goes on.
- The encoder is a fast one (colour box inset by a sixteenth, diagonal from the covariance, nearest of four colours; DXT5 alpha from its extremes). Tested outside the game on a synthetic picture: about 36 dB (DXT1, opaque texels), 33 dB (DXT3, DXT5) of colour. Not tested in the game: how the levels look on the walls, and the time of the first use of each texture (the log gives the total and the worst, in ms).
- The log line `[aniso] mip levels made on the CPU` says how many textures were built, the time, how many failed, how many the game wrote again after their first use, and how many times a textured stage had the game's mip filter at none (those stay as they are: with no mip filter the levels are not used).
- Not seen: what the game writes through a surface (not through the texture's own LockRect). `[Debug]`-free: no new option; `iAnisotropicGenerateMips` keeps its name (1 = on).

## 0.6.65 - release (the accepted test build 0.6.64e plus the test builds 0.6.64a to 0.6.64d)
- Everything in 0.6.64a to 0.6.64e below, accepted: the water reflection tells water from the concrete floor and from blood decals; the fog values tuned in the window are the defaults; the anisotropic filter is in (it still has little to work on: see 0.6.66a).

## 0.6.64e (on top of 0.6.64d) - accepted as 0.6.65
- Water reflection, 0.6.64d taken back: its rule ("a flat blended draw with the alpha test on is a decal") was wrong. The dumps of 0.6.64a already had the answer and it was not checked: the water's first layer (DXT5 64x64, y 0.00 in its object) has the alpha test ON, like the blood; only the layers on the D-Block floor have it off. The reflection stopped everywhere (log of 0.6.64d: 376 to 1800 draws a window left out, no `[waterplanar] first water draw`).
- What tells the water from the blood in the dumps: the size. The water's first layers measure 16384 x 16384, 16384 x 16384 and 32768 x 32768; the decal is 1587 x 8427, 936 x 782 and 1404 x 782. New `[Water] fReflectionMinSide` (default 8192 game units, 0 = any): the short side of a flat blended draw must be at least that. The log line says how many draws were left out for being smaller. It rests on three rooms; a smaller patch of water would lose its reflection, and the count says how many draws.
- The alpha test rule is gone.
- Launcher: the Water settings are listed under Graphics/Water, and the anisotropic filter and its mip levels under Video.

## 0.6.64d (on top of 0.6.64c) - test build (wrong, replaced by 0.6.64e)
- Water reflection: the blood trails on the floor got a pale quad around them. The dump of frame 777 shows why: the blood decal is a flat blended draw (DXT5 256x256, 8427 units long, y 0.00 in its own object, the same plane as the floor) and passed every test of the water, so the reflection was added over its geometry. The one difference measured in the three dumps (water of one room, layers on the floor of the D-Block, this room): the decal is cut out with the alpha test (on), the water's first layers are not (off). A flat blended draw with the alpha test on now gets no reflection; the log counts them (`left without a reflection because the game cuts them out`). Rests on three dumps; a water with the alpha test on would lose its reflection, and the line says how many draws.

## 0.6.64c (on top of 0.6.64b) - test build
- Anisotropic filtering, second step. The log of 0.6.64a showed that only 1 to 2 per cent of the textures set had more than one mip level and that the game asks for a point or no mip filter almost everywhere: there was nothing for the filter to work on. New `[AdvancedVideo] iAnisotropicGenerateMips` (1; 0 in `RiotFix.TTB.ini`): a texture the game makes with one level (managed, DXT1, DXT3 or DXT5, 8 x 8 or larger, not a render target, depth or dynamic) is made with `D3DUSAGE_AUTOGENMIPMAP` and all levels, so the card fills the levels from level 0; only when `CheckDeviceFormat` says the card does it (D3D_OK). If the card refuses the changed texture it is made as the game asked. Costs about a third more video memory for those textures. The game's own mip filter is kept (none stays none: the interface stays as it is; point becomes linear on the stages the filter acts on).
- `CreateTexture` is watched (slot 23): the log line `[aniso]` lists what the game makes (levels, usage, format, pool, how many), and which textures were changed or refused. A texture counts for the filter when it was made with more than one level or with automatic levels, by its address; `GetLevelCount` says 1 for an automatic one, which is why the count of 0.6.64a could not tell them from textures with no mips.
- Not known until the test: whether the game itself already makes some textures with automatic levels (the list in the log says), and whether the card's automatic levels look right on DXT textures.

## 0.6.64b (on top of 0.6.64a) - test build
- Water reflection: the floor of the D-Block (concrete) was taken for water. The two dumps (F10, `iLogDraws=4`) differ in one measured thing: the water's draws lie at y = 0 of their object (0.00 in the dump of the room with water), the layers on that floor at 200000 and 181566. New `[Water] fReflectionMaxObjectY` (default 1000, game units; 0 = no limit, as before): a flat blended draw whose y is farther from 0 than that gets no reflection. The log counts them (`[water] ... left without a reflection`). The rule rests on two rooms: if some water does not lie at y = 0, it will lose its reflection and the line above says how many draws were refused.
- Other differences between the two dumps, not used yet: the water's first layer is followed by 4 added layers (destination ONE) of the same geometry (DXT1 128x128 three times and a DXT5 64x64); the layers on the floor have none.

## 0.6.64a (on top of 0.6.63) - test build
- Volumetric fog: the values tuned in the window are now the defaults, in the code and in `RiotFix.ini` and `RiotFix.PIH.ini`: visibility 40 (was 8), falloff 0.2 (the PIH file had 1.5), base 0.343 (the PIH file had it commented out).
- Anisotropic filtering (`[AdvancedVideo] iAnisotropicFiltering`, 0 = the game's own, 2 to 16 = degree; 16 in `RiotFix.ini` and `RiotFix.PIH.ini`, 0 in `RiotFix.TTB.ini` until it is tried there): floors and walls seen at a slant stay sharp in the distance. It acts on the game's flat textures that have mip levels and are drawn with linear filtering; render targets, depth and shadow maps keep their filter. A point mip filter becomes linear on those stages.
- Not known yet: whether the game's textures carry mip levels. The log line `[aniso]` (every 600 frames, the first four) says how many textures were taken and how many have one level only; if none are taken, the filter has nothing to work on and the next step is to give the textures mip levels.

## 0.6.63 - release (the accepted test build 0.6.62h plus the test builds 0.6.62i to 0.6.62u)
- Water reflections ([Water] section, new in the shipped ini files): `iReflection` 4 draws each opaque draw again, mirrored about the water's plane, right after the game's own, so the water shows the ceiling, the walls and everything else the room has, not only what is on the screen (0.6.62t, 0.6.62u). Values as tuned in the window: strength 1.667, reflectance 0.368. A simple ripple moves the reflection (`fReflectionRipple`, `fReflectionRippleSpeed`).
- On by default in `RiotFix.ini` and `RiotFix.PIH.ini` (The Suffering); off in `RiotFix.TTB.ini`, where it has not been tried. Costs about 1.3 ms a frame in a room with water. Not reflected yet: characters and the weapon in hand, particles and glass; the first frame of a water room has none; a fast camera has one frame of error.
- Everything in the test builds 0.6.62i to 0.6.62u is in (not each of them was confirmed in play): see their entries below (the volumetric fog's live sliders and new defaults, the measurements in the Display tab, the water's identification and the screen-space reflection, kept as modes 1 to 3).

## 0.6.62u (on top of 0.6.62t) - test build
- Planar water reflection: a simple ripple. The point where the water reads the mirrored scene is moved sideways and up and down by four slow waves (no sine: a bump from the fractional part), their phases moving with the time; the displacement shrinks with the distance, so far water ripples less. The waves are laid on the view-space point of the water pixel, so they keep their size in perspective but slide with the camera (they are not fixed to the world: the water's own coordinates are not available to the shader).
- `[Water] fReflectionRipple` (default 0.04 editor units; 0 = still) and `fReflectionRippleSpeed` (default 1), both live in the "Water reflection" group of the window. Not in the shipped ini files, so the defaults apply until they are saved.
- Not seen on a GPU yet: if the ripple looks too strong or too weak, tell me the values you settled on.

## 0.6.62t (on top of 0.6.62s) - test build
- Planar reflection: 0.6.62s drew the mirrored scene but, in your video, as polygons shattered differently on every frame with the camera still (fact, frames 1/60 s apart). Probable cause (hypothesis, from the log's "dynamic buffers among them: 85 vertex, 85 index", which is also why the flashlight's shadow map draws at once, mode 3): the draws were replayed at the water, after the frame's later draws had overwritten the dynamic buffers they read.
- Now each opaque draw is made again, mirrored, right after the game's own draw, while its buffers still hold its data (state block captured, target and clip plane switched, state restored: the way the shadow map does it). The plane is the one the last water draw gave, so the first frame of a water room has no reflection, and the camera's motion in one frame is the error of the mirror.
- The log line (`[waterplanar]` every 600 frames) now gives the mirrored draws and the milliseconds per frame.
- Still left out: skinned meshes (characters), blended draws, non-indexed draws.

## 0.6.62s (on top of 0.6.62r) - test build
- Planar reflection, still 0 draws: 0.6.62r's log says 13508 draws offered and 13504 turned away for being in another render target (fact). So the pointer of the render target the game last set is not the pointer `GetRenderTarget` gives at the water draw, or the opaque scene really goes elsewhere; the log did not say which. A target now also counts when it has the same size and format as the water's, and the first surfaces turned away or taken are logged (`[waterplanar] a draw goes to surface ...`: pointer, size, format, usage), so the next log tells which case it is.

## 0.6.62r (on top of 0.6.62q) - test build
- Fix (planar reflection): 0.6.62q's log shows `first mirrored scene: 0 draws` and every "left out" counter at 0, so no draw reached the recorder at all (fact, from the log). Probable cause (hypothesis): the census only called the recorder when the current render target was among the first 8 surfaces it had seen; RiotFix's own targets (and the one made after the Reset) fill that table. The recorder is now offered every opaque indexed draw and compares the render target the game last set (`SetRenderTarget`, own passes ignored) with the one the water is drawn into.
- The `[waterplanar]` line now also says how many draws were offered and how many were turned away for being in another render target.

## 0.6.62q (on top of 0.6.62p) - test build
- New: `[Water] iReflection=4`, a planar reflection (the scene drawn again, mirrored about the water's plane) so the reflection no longer depends on what is on the screen. First prototype; nothing of it has run on a GPU yet.
- How it works (the design, not yet a proven result): while water was drawn in one of the last 45 frames, every opaque indexed draw whose vertex shader starts with `m4x4 r0, v0, c0` (skinned meshes and everything else are left out) is recorded with a state block of all the game had set. At the frame's first water draw the records are drawn again into a render target of ours with c0..c3 replaced by the mirrored matrix (P becomes P - 2 (n.P + h) n, same projection), the culling reversed, and a user clip plane that keeps only what is above the water (its constant term goes through clip z = A w + B). Then the water is drawn once more, added, with `WaterPlanar.psh` (reads the target at the pixel's own screen position, times Fresnel, strength and the same visibility test as before).
- The sliders of the screen-space mode (strength, reflectance F0) apply to this one. The first frame of a water room has no reflection (recording starts after the first water draw).
- Left out for now: characters and anything skinned, draws that are not indexed, blended things (particles, glass). Also no ripple distortion yet.
- The log (`[waterplanar]`): the render target, the first mirrored scene (draws, plane), and every 600 frames the time spent recording and drawing, and how many draws were left out and why. Please send the log and a screenshot of the water room with `iReflection=4`.

## 0.6.62p (on top of 0.6.62o) - test build
- 0.6.62o's reflection shader was taken (`shader made: 12 steps`, 2574 water draws given a reflection in the log) but the picture showed nothing on the water, and in the view mode only a band of coloured stripes at the bottom of the screen. Probable cause (a hypothesis, from reading the shader): a hit needed the ray to be behind the surface by less than the thickness (0.6 editor units = 1229 units), while the steps are 800 units at the start and about 2700 at the end, so the ray steps over every wall that is not near; only the near geometry (the ledge under the camera) was found. The window of a step is now the thickness plus the length of that step (constants c10 on).
- The default reach is 10 editor units (was 6).
- `iReflection=2` now shows red = the water pixel is not behind the scene (vis), green = how much of a hit was found, blue = Fresnel, to tell which factor is zero; `iReflection=3` is the old view (red = found, green and blue = where on the screen).

## 0.6.62o (on top of 0.6.62n) - test build
- 0.6.62n's reflection shaders were still refused (0x8876086C, the 12-step at 1472 dwords and the 6-step), so the cause was not only the unwritten texld coordinates. The shader now avoids every construct no working shader of ours uses: `mad_sat`, `lrp`, and a negated source in `mad` or `mul` (negated sources stay only in `add`, as in the working ones); the same maths with `add`, `mul`, `mad` and `mul_sat`.
- If it is refused again, the log now says which instruction (`[waterreflection] the shader up to instruction N ... is refused`: the shader is made again with its first N instructions, as the fog's scan did in 0.6.56e), so the next change is aimed.

## 0.6.62n (on top of 0.6.62m) - test build
- Fix: 0.6.62l's reflection shaders were refused by Direct3D (0x8876086C, both the 12-step and the 6-step one, so it was not their size). Probable cause, the same one MakeAO.py documents (0.6.58e): a texld whose coordinate register had only x and y written (r7 in the steps, r1 under the water pixel). All four components are written first now. If it is refused again, the log says so and the cause is another.

## 0.6.62m (on top of 0.6.62l) - test build
- The volumetric fog's defaults are the values tuned in the window: `fVolumetricFalloff` 0.2 (was 1.5) and `fVolumetricBase` 0.343 (was 0.5); `fVolumetricVisibility` stays 8. Changed in the code, `RiotFix.ini` (where Base is now a line, not a comment) and the FullHD and 4K presets.

## 0.6.62l (on top of 0.6.62k) - test build
- Water reflections, first version (screen space; not tested on a GPU yet): `[Water] iReflection=1` (2 shows where the rays hit: red = how much was found, green and blue = where on the screen). The water is found as in 0.6.62k (indexed draw, blended over, no depth write, flat and wide, origin depth under 100000, camera above its plane); right after the game's own draw of it, the same geometry is drawn again with a pixel shader of ours that works out the 3D point of each water pixel (its own clip w times the view ray), mirrors the ray about the plane's normal (from c0..c3, as in the 0.6.62k dump), walks it in 12 steps (6 if Direct3D refuses the long shader) through the scene's depth (INTZ) and, where the ray goes behind a surface by less than the thickness, adds the colour of a copy of the scene taken before the first water of the frame, times a Fresnel term (F0 + (1 - F0)(1 - cos)^5), a strength, and a fade at the screen's edge. A water pixel behind something of the scene adds nothing (the game's depth test, done in the shader because the depth texture cannot also be the depth buffer).
- What it cannot show: anything outside the screen or hidden behind something else in the picture (a reflection of the ceiling's far side, the back of a pipe); those rays find nothing and add nothing. Several overlapping water squares add their reflections twice. Needs INTZ and no anti-aliasing, like the volumetric fog.
- Keys (all in `[Water]`, all live in the ImGui window's "Water reflection" group): `fReflectionStrength` 1, `fReflectionBase` 0.12 (F0), `fReflectionReach` 6 (editor units), `fReflectionThickness` 0.6 (editor units), `fReflectionEdgeFade` 20. New: `Tools/MakeWaterReflection.py`, `Source/RiotWaterReflection.c/.h`, three shaders in `Tools/Shaders/`.
- The census's recording hooks (render states, shaders, constants, stream, texture, stage states) now ignore what RiotFix's own passes set while they draw (`RiotFlashlightShadowBusy`), as the matrix watchers already did; before, a pass's states could stay in the table.
- `[Debug] iLogDraws` can be 0 with the reflection on: the draw hooks are then only used for the water.

## 0.6.62k (on top of 0.6.62j) - test build
- Water, second step (a measurement and a tint; nothing else changes): `[Debug] iLogDraws=5` is the water dump of `iLogDraws=4` (key `iWaterDumpKey`, F10) and also tints the water candidates, so a screenshot can say whether they are the water. The log of 0.6.62j (two dumps, same scene) showed groups of five draws on flat squares of 16384 and 32768 units, drawn after the opaque scene, not writing depth: one draw blended over (source alpha x inverse source alpha, DXT5 64x64, with the game's own shaders), three added (source alpha x one, DXT1 128x128, fixed-function pixel stage) and one added (DXT5 64x64). The far flat planes at 950000 units are the sky. A candidate is an indexed draw, stride 12, blended, no depth write, flat in its own space, at least 4096 units wide, with its origin nearer than 100000 units; it is drawn with a constant colour (the texture factor) and the game's own blend and alpha test: red = blended over, blue = added, green = any other. Look for the water floor in red with blue over it (magenta where both are), and for anything else that turns red, blue or green.
- The dump of a FLAT draw now also gives its plane in the camera's space, worked out from c0..c3 alone: the unit normal, the pitch it implies and how far the camera is above it. Every horizontal plane (the water, the floor) must give the same normal; if the water's does not, it is not horizontal or the method is wrong, and the log says which.
- `[water] tinted so far` is written every 600 frames. The census's texture stage table starts at -1 (never set) as its text always said.

## 0.6.62j (on top of 0.6.62i) - test build
- The window's Measurements page is gone: its frame rate line, frame time graph and picture size are at the top of the Display page, under the two checkboxes.

## 0.6.62i (on top of 0.6.62h) - test build
- The depth fog is live in the window: a "Volumetric fog" section with Visibility, Falloff and Base (fVolumetricVisibility, fVolumetricFalloff, fVolumetricBase, which Save writes to [Fog]). Only there when [Fog] iVolumetric is 1 or 2 at start-up. The colour (sVolumetricColour, text) and the mode stay in the .ini.

## 0.6.62h (on top of 0.6.62g) - test build
- Default preset keeps fLODRenderDistance=0 (always the full mesh) and fCullingRenderDistance=2.0 (twice the object draw distance), as in FullHD and 4K: they are fixes for characters and scenery that are not drawn, which the game's own values bring back (seen in play with the 0.6.62f Default: the character's body and parts of the scenery missing, with the shadow and the weapon still drawn). Cause not proven; the test is the same place with these two set.

## 0.6.62g (on top of 0.6.62f) - test build
- Launcher: a commented-out text setting without a type letter (`;FlashlightVolumetricFogColour=E0E8FF`) was read as a comment and glued to the description of the setting under it (Ambient Occlusion showed its text). It is now recognised as a disabled setting, as `;iWidenCulling=1` already was.

## 0.6.62f (on top of 0.6.62e) - test build
- Default preset keeps the [Modding] settings as in FullHD and 4K (cache budgets and the mod loader), as the author asked.

## 0.6.62e (on top of 0.6.62d) - test build
- Launcher: choosing a preset in the box now asks "Apply the preset?" (Yes sets it in the list; nothing is written until Save). The Apply button applies without asking, as before.
- Default preset also keeps on what the original needs to run today, as the author chose: the 60 frame cap (iMaxFrameRate), widescreen (iWidescreen, iOriginalHUDPos), readable documents (fDocumentsScale 0.84, fDocumentsZoom 3) and the audio fixes (iFixVoiceEndDelay, iFixSoundTailHold, iEngineReverbThroughEax).

## 0.6.62d (on top of 0.6.62c) - test build
- Default preset keeps four groups on, as the author asked: the intro skip, the version in the title, the window and cursor handling (borderless, cursor held and hidden, idle when inactive) and the controller (iEnable, rumble, analog walk, icons). The rest stays at the game's own.

## 0.6.62c (on top of 0.6.62b) - test build
- Presets reworked: Default is now the game as it was, as if RiotFix were not there (54 keys: intro, widescreen, FOV, HUD, borderless, frame cap, shadows, light, bloom, fog, particles, interface outline, audio fixes, caches, mod loader, controller). The window, the log and the debug keys are not touched, so the window can still be used to apply another preset. FullHD and 4K carry the same keys with the values of the author's RiotFix.ini (everything RiotFix adds), plus shadows at 1024 or 2048. Applying Default and then FullHD brings every setting back.

## 0.6.62b (on top of 0.6.62a) - test build
- Launcher: a Preset box and an Apply button beside Save, listing the files of the Presets folder (Default first). Apply sets the preset's settings in the list as if typed, so nothing reaches RiotFix.ini until Save, and Undo works on each; a key the preset names that the file does not have is skipped and counted.

## 0.6.62a (on top of 0.6.61s) - test build
- Presets: a `Presets` folder beside RiotFix.ini holds small .ini files with the same sections and keys (Default, FullHD, 4K). The window has a new Presets tab with an Apply button for each: it writes the preset's lines into RiotFix.ini (the old file is kept as RiotFix.ini.bak), reads the live settings again and says how many are live now; the rest are read when the game starts, so the game must be restarted. A key a preset does not name is left as it is.
- Default = the game's own graphics (every RiotFix effect off, shadows 256, the game's bloom). FullHD = shadows 1024 (flashlight map 1024, depth threshold 900) and the graphics options. 4K = shadows 2048 (flashlight map 2048, depth threshold 300) and the same options. The values come from the tests of this session; not yet compared in play.
- Build.bat and Build.sh copy Presets to Build\Presets. The launcher does not list presets yet.

## 0.6.61s (on top of 0.6.61r) - test build
- Save to RiotFix.ini wrote every live key with three decimals, so integer keys came out as `iShadowBias=300.000`; keys with the integer letter are now written as integers.
- The depth threshold slider goes to 4096 (one metre), was 1000. The log gets a `[shadowmap] flashlight depth map NxN, half angle` line, to see which size a run used.

## 0.6.61r (on top of 0.6.61q) - test build
- The window opens at 780 wide and 70% of the picture's height (at most 820), so the labels and the Default buttons are not cut.
- New `[AdvancedVideo] iFlashlightShadowSize` (256 to 4096, was fixed at 1024, read at start-up) and `fFlashlightShadowAngle` (15 to 80 degrees, was fixed at 40, live slider in Shadows). Test of the hypothesis that the blocks on far, slanted floors come from the depth map's resolution; not yet confirmed in play.

## 0.6.61q (on top of 0.6.61p) - test build
- Live settings page: one collapsing section for each group (Shadows, Ambient occlusion, ...) in a scrolling area, in place of a tab for each; the Reload and Save buttons stay in view under it. The first section starts open.

## 0.6.61p (on top of 0.6.61o) - test build
- Shadows tab: new slider `fShadowGrazing` (0.01 to 0.5, was a fixed 0.2), the smallest cosine the flashlight shadow's slope term uses. Under it the term stops growing, which is where a floor seen at a very shallow angle by the flashlight can still shade itself in blocks. Whether that is the cause of the blocks seen on a floor far below the player is a hypothesis; this slider is the test.

## 0.6.61o (on top of 0.6.61n) - test build
- Names: what was called a bias is called a threshold in the window and in the launcher: Shadow Depth Threshold (`iShadowBias`), Shadow Slope Threshold (`iShadowSlope`) and Ambient Occlusion Angle Threshold (`fAmbientOcclusionBias`). Only the names changed; the keys in RiotFix.ini are the same.

## 0.6.61n (on top of 0.6.61m) - test build
- Shadows tab: new sliders for the flashlight shadow's slope (`iShadowSlope`, percent of a map texel per unit of surface slope), the spread of its soft filter (`fFlashlightShadowSpread`, used by filter 2 only) and the number of samples of the soft shadow blur (`iSoftShadowsSamples`, odd, 3 to 15; live only when `fSoftShadows` was above 0 at start-up).

## 0.6.61m (on top of 0.6.61l) - test build
- Window: the Live settings page has one tab for each group (Ambient occlusion, Flashlight, Shadows, Soft particles, Volumetric lightning), instead of one long list. New in Shadows: the soft shadow blur (`fSoftShadows`) and the fade-out distance of shadows (`fShadowRenderDistance`), each live only when it was on in the file at start-up (the first because it is what puts the blur in, the second because it is what hooks the game's fade), plus the flashlight shadow bias.
- Fixed a hitch of about 30 ms every 300 frames in play (found with the hitch log: the frames fell exactly 300 apart with no shader made and no file read): the flashlight shadow's probe, a measurement that locks the vertex buffers of some draws every 300 frames, ran in every session. It now runs only with `[Debug] iShadowProbe=1`. That it was the cause is the most likely reading, not proven: the next hitch log will say.

## 0.6.61l (on top of 0.6.61k) - test build
- Flashlight in the window (group Flashlight, The Suffering with `iFlashlightPerPixel=1`): `fFlashlightReach` (how many times farther the light reaches; the fall-off is divided by its square, and the flashlight's depth map takes the same reach), `fFlashlightBrightness` (the strength; since the light fades with the square of the distance from its axis, a stronger light lights a wider circle) and the shadow bias `iShadowBias`. Draws the pixel path does not take keep the game's flashlight at the game's reach.

## 0.6.61k (on top of 0.6.61j) - test build
- Hitch log: `[Debug] iLogHitches=25` writes a `[hitch]` line to RiotFix.log for every frame longer than that many milliseconds, with the time since start-up and, for that frame alone, the vertex shaders the game made, the pixel shaders RiotFix made and the file reads (and KB) the process did. It tells a stutter caused by a shader made in mid-game from one caused by the game loading a room.

## 0.6.61j (on top of 0.6.61i) - test build
- Frame time graph that stays on screen while you play, with the window shut: `[Debug] iGuiShowGraph=1` (also a box on the window's Display page). It sits under the frame rate and shows the last 240 frame times, their average, the worst, and how many were over 25 ms, to catch a stutter as it happens. The record is now taken every frame whichever page is open (before, the Measurements page only recorded while it was on screen, so a hitch could be missing from it).

## 0.6.61i (on top of 0.6.61h) - test build
- Launcher: the tabs are a tree of categories on the left (like the Sequences tree of the Unreal editor), and the settings of the chosen category are on the right. A folder lists everything in the folders under it. Graphics holds Anti-Aliasing, Lighting (the flashlight and the per-pixel lights), Shadows, Ambient Occlusion, Bloom, Volumetric Lightning, Fog, Particles and Distance and Detail; General, Video, Interface, Audio, Controller, Modding and Debug are as before. The category of a setting is decided by the table `Categories` in Launcher/LauncherOptions.c. The search still looks in every category.

## 0.6.61h (on top of 0.6.61g) - test build
- Volumetric lightning: the window now has sliders for the intensity (both the beam and the glow, `fVolumetricLightning`), for the beam's and the glow's share of it (new keys `fVolumetricLightningBeam` and `fVolumetricLightningGlow`, 0 to 4, 1 = as before) and, as before, the glow radius. A slider only changes a half that was on when the game started (`fVolumetricLightning` above 0 in the file then).

## 0.6.61g (on top of 0.6.61f) - test build
- The window's "Start" buttons are called "Default" (they still put the slider back to the value the game started with).

## 0.6.61f (on top of 0.6.61e) - test build
- The window's sliders take a typed number on a double click (Ctrl + click does it too): type the number and press Enter; a number out of the slider's range is held to it.

## 0.6.61e (on top of 0.6.61d) - test build
- Ambient occlusion: the filter that smooths the occlusion runs more than once, `fAmbientOcclusionSmoothing` (1 to 4, start 2; also a slider in the window). From the second run on the taps are twice as far apart as in the run before, to take out the hatching of the turned angles. The depth term still keeps the edges. 1 is the old behaviour.

## 0.6.61d (on top of 0.6.61c) - test build
- The window has a "Save to RiotFix.ini" button: it writes every live setting as it is now into its line of the file (a missing line is added at the end of its section, the other lines are left alone). The first save of a run keeps the old file as RiotFix.ini.bak, and "Start" then goes back to what was saved.

## 0.6.61c (on top of 0.6.61b) - test build

- **Ambient occlusion, a check box in the window:** the *Live settings* page has "Show the occlusion alone" (the old `[Debug] iAmbientOcclusionView`, now changeable while the game runs): the picture is replaced by the occlusion, white where nothing shades and darker where something does, so the radius, the angle bias and the intensity can be judged by their pattern. It is live only when the occlusion is on in the file at start-up, like the sliders. `RiotLive` now has switches (check boxes) as well as numbers.
- **Launcher texts:** the labels "to start with", "the start" and "the game's own" of the value lists (bloom, ambient occlusion, light intensity, shadow, LOD, culling and interface size) read "On".

## 0.6.61b (on top of 0.6.61a) - test build

- **RiotFix's own window (Dear ImGui) is back.** `[Debug] iGuiWindow=1` (key `iGuiKey`, Insert) shows it over the game; the mouse and the keyboard go to it while it is open. It needs a build with Dear ImGui (`Vendor/imgui`, see `Docs/ImGui.md`); without it the build links a stub and the option only writes a line to the log. Build.sh and Build.bat have the Dear ImGui branch again, and the sources of the window moved back from `Parked/Gui/` to `Source/` (`RiotGui.c`, `RiotGuiBridge.cpp`, `RiotGuiStub.c`).
- **Live settings:** a new small module, `RiotLive`, lets an effect show the numbers it uses every frame: ambient occlusion (intensity, radius, angle bias), soft particles (range, smallest sprite) and the glow radius of the volumetric light. The window's *Live settings* page has a slider for each, with the line to write in RiotFix.ini to keep the value, and a *Start* button that puts one back. A setting is live only when its effect is on in the file at start-up (the depth texture is asked for then).
- **Reload RiotFix.ini:** the window's button, and the key `iGuiReloadKey` (F8, with the window shut as well), read the live settings from the file again.
- **Measurements:** a page with the frame time of the last 120 frames, to see what a setting costs. The spheres that show a range in the world (the flashlight, the ambient occlusion radius) are not here yet.

## 0.6.61a (on top of 0.6.60) - test build

- **Launcher:** a search box at the top right: what is typed is looked for (any case) in the name, the key and the description of every setting, and the list shows the matches from all the tabs; clicking a tab, or emptying the box, goes back to the tab.
- **Launcher texts:** "the game's own choice / size / limit" now read "Default" (the refresh rate, the vertical sync, the document size and the document zoom); the light intensity's "1.0 - a start" reads "1.0 - on".
- **Launcher, field of view:** the lists name the values that suit 16:9 (83, 85, 96) and 21:9 (100, 102, 111): they keep the height of the picture the game shows on a 4:3 screen. 0 (Default) does the same by itself.

## 0.6.60 (on top of 0.6.59)

- **Soft particles now work in first person.** The sprites of the first-person view (stage 0 modulates the texture by the diffuse colour, stage 1 adds the diffuse colour, no stage-1 texture) were refused as "other texture stages" and so were never softened; they are now, with the same shader as the others (0.6.60c). Sprites that write the stencil (the game's bloom mask) are drawn in two passes: the soft one with the stencil off, then the game's own sprite again with the colour off so the mask is the same (0.6.60d). The picture was washed out in first person while it was tried: the first version of the shader added the diffuse colour of that stage 1, which the game's own picture does not show; it is not added any more (0.6.60f, confirmed in game with the live switch of 0.6.60e, which is gone again together with `iSoftParticlesDebugKey`).
- `[Debug] iWaterDumpKey` (F10, with `iLogDraws=4`) dumps the draws of a frame to look for the water (0.6.60a); kept as it was.
- Closes 0.6.60a-f.

## 0.6.60f (on top of 0.6.60e) - test build

- **Soft particles, the wash-out found:** the 0.6.60e log (switch F11) has no sprite in two passes in the scene where it happens, and the picture is washed in its modes 1 and 2 (the soft shader) and not in 0 and 3 (the game's colour): so it is not the stencil, and (0.6.60b's range 0.01 test) not the depth fade either. What is left is what the soft shader does to the colour of a sprite whose stage 1 is ADD current + diffuse (the first-person sprites; the third-person ones have no stage 1 and are fine): it added the diffuse colour, which the game's own picture does not show. Hypothesis: the driver does not run that stage when its alpha operation is DISABLE. Now such a sprite is softened like the others (stage 1 ignored). The F11 modes are: 0 the game's, 1 as configured (new), 2 the 0.6.60d colour (the diffuse colour added), 3 the game's colour in the two stencil passes. The stencil replay is on in 1 and 2 again.

## 0.6.60e (on top of 0.6.60d) - test build

- **Soft particles, a live switch to find the wash-out:** in first person with `iSoftParticles=1` the flashlight's pool turns white and the smoke thick, even with `fSoftParticlesRange=0.01` (so it is not the depth fade); in third person, and with soft particles off, it does not. `[Debug] iSoftParticlesDebugKey` (default 122 = F11, 0 = off) cycles four ways of drawing the same scene without leaving it: 0 the game's own draws, 1 as configured, 2 soft shader with the stencil off and no replay, 3 the game's own colour in the two stencil passes (no soft shader). Each press writes to the log how many sprites the mode just left drew and the new mode. No change to what is drawn until the key is pressed.

## 0.6.60d (on top of 0.6.60c) - test build

- **Soft particles in first person, the stencil:** the 0.6.60c log shows the stage setup now accepted (0 refused for it) and every first-person sprite refused for "stencil on" (154200 of 154200 candidates in one window). The game's stencil is the bloom's mask. A sprite that only tests the stencil is softened as it is; one that writes it (a pass, fail or depth-fail operation other than keep, with a write mask) is drawn twice: the soft pass with the stencil off, then the game's own sprite again with the colour write off, so the mask gets what the game's call gave it. The log writes one `[softparticles] a sprite with the stencil on` line for each different stencil state (up to 6) with the operations and which way it went. A hypothesis, from the Direct3D rule that a texture cannot be read while its surface is written: that this is why stencil was refused.

## 0.6.60c (on top of 0.6.60b) - test build

- **Soft particles in first person:** the log of this build showed that every sprite refused for "other texture stages" (56906 candidates in one window, 53684 refused) has the same stage setup: stage 0 modulate, stage 1 ADD of the current result and the diffuse colour (no texture, no alpha operation), stage 2 off. The sprite is now softened with a second pixel shader (`SoftParticleAdd.psh`, the same as `SoftParticle.psh` plus the diffuse added to the colour after the modulation). A hypothesis to check in game: that the alpha of the sprite is the one of stage 0 (the stage 1 alpha operation is off, which Direct3D leaves undefined). Test: smoke or fire seen in first person must fade where it touches walls and floor, and look the same as before away from them (`iSoftParticles=2` paints the sprites that would change).

## 0.6.60b (on top of 0.6.60a) - test build

- **Soft particles in first person (a measurement, no change in behaviour):** the log now writes one `[softparticles] stage 1 of a sprite left alone` line for each different stage-1 combiner among the sprites the module leaves alone for "other texture stages" (up to 12): the colour and alpha operations and arguments of stage 1, whether stages 0 and 1 hold a texture, stage 2's operations, the texture factor and the first vertex's diffuse and specular colours. The 0.6.60a log shows every candidate refused in first person for this reason, with stage 1 set to ADD; this says what that ADD adds, which decides whether the sprite can be softened with it reproduced.

## 0.6.60a (on top of 0.6.59) - test build

- **Water, first step (a measurement, no effect yet):** `[Debug] iLogDraws=4` turns the draw census off and gives the key `[Debug] iWaterDumpKey` (default 121, F10): it lists every draw of the next frame with its texture (format and size), blend, depth write, shaders, the draw's place on the screen and the extent of its geometry, marking the flat ones (`FLAT`). The water is found by being a big flat draw (the water textures 7_0344 to 7_0349 are 128x128 or 256x256, DXT1 or DXT5), not by a texture name. It changes nothing in the game. Lines start with `[water]`.

## 0.6.59 (on top of 0.6.58, release: 0.6.58a to 0.6.58l closed)

- **Ambient occlusion** (`fAmbientOcclusion`, `fAmbientOcclusionRadius`, `fAmbientOcclusionBias`, `iAmbientOcclusionResolution`, test view `[Debug] iAmbientOcclusionView`): corners and creases darkened from the scene's depth, filtered by a blur and an upsample that only mix pixels of the same surface. Details in 0.6.58d to 0.6.58l below.
- **Volumetric lightning stage 2:** the glow of the scene's other point lights, with the flashlight's beam under the one key `fVolumetricLightning` (+ `fVolumetricLightningRadius`). Its strength and radius are still the first guesses (0.6.58a to c).
- **The pass no longer turns off** when few draws are on the screen (looking down, close to a wall): once a camera has been worked out, the projection that matches it is taken with 3 draws or more (0.6.58k).
- Fog, Particles and their keys now sit in the Advanced Video tab; bloom mode 2 removed; `iLightsPerPixel` is `iPerPixelLightning` (0.6.58c).

## 0.6.58l (on top of 0.6.58k) - test build

- **Ambient occlusion resolution:** `[AdvancedVideo] iAmbientOcclusionResolution`, the divisor of the scene's size the occlusion (and its filters) is worked out at: 1 full size, 2 half size (the start, as before), 4 quarter. Any other value falls back to 2 with a line in the log. Full size is the finest and is four times the work of half size. The Launcher lists it as Ambient Occlusion Resolution.

## 0.6.58k (on top of 0.6.58j) - test build

- **Looking down turned the volumetric pass off** (fog, ambient occlusion, beam and glow all run in the same pass): the pass needs a camera, which is worked out from the projection that 20 or more draws of the frame use, and with the camera looking at the floor there are fewer (the log: 17 of 20). Once a camera has been worked out, the projection that matches it (same A, B, sx, sy) is now taken with 3 draws or more; its up comes from this frame's draws, or the last known one. The window line of the log counts those frames ("with the camera of a few draws").

## 0.6.58j (on top of 0.6.58i) - test build

- **Ambient occlusion, the dithering at its edges:** the plain 3 x 3 filter is replaced by filters that look at the depth: a blur along x and along y of the half-size occlusion in which a neighbour on another surface (its view depth 5 per cent or more away) counts for nothing, and an upsample into the scene that only mixes the four nearest half-size pixels that lie on the pixel's own surface (`AmbientOcclusionBlur.psh`, `AmbientOcclusionComposite.psh`, written by `Tools/MakeAO.py`). On the synthetic scene of the simulator the high-frequency noise at the edges drops to about half and the edges stay sharp. If the driver refuses those shaders, the log says so and the plain filter of before is used.

## 0.6.58i (on top of 0.6.58h) - test build

- **Ambient occlusion, the streaks:** the test view of 0.6.58h showed them in the occlusion itself, on flat floor (hatching along the lattice of the per-pixel angle). A simulated flat floor gives none, so the floor of the game is not an exact plane in the depth (hypothesis). New: an angle bias (`[AdvancedVideo] fAmbientOcclusionBias`, 0.15 to start with): a neighbouring surface shades a point only above that angle. Fixed: the sideways offset of the samples used height/width where it should use sx/sy (the disc was 16 per cent too wide in your game).

## 0.6.58h (on top of 0.6.58g) - test build

- **Ambient occlusion works** (0.6.58g log: shader made with 10 samples, a half-size 16-bit target). Reported: faint horizontal stripes on the floor. Not found yet; one real fault fixed on the way: a half-size pixel's centre lies exactly on the edge between two texels of the depth texture, where a point read takes either one by rounding, so the depth could be one row out from one pixel to the next. The reads are now made at the centre of a texel.
- New test, `[Debug] iAmbientOcclusionView=1`: the picture is replaced by the occlusion alone (white = none), to see whether the stripes are in it and what they look like.

## 0.6.58g (on top of 0.6.58f) - test build

- **Ambient occlusion:** the probes of 0.6.58f found it: the driver accepted the position, the four neighbours and the choice between them, and refused the step with the normal (the `nrm` instruction). The normal and the dither's direction are now made with dp3, rsq and mul, which the accepted shaders use; the arithmetic is the same (checked in the simulator). The probes are now nine, with the normal split in three, in case something else is refused.

## 0.6.58f (on top of 0.6.58e) - test build

- **Ambient occlusion:** Direct3D refused the shader again (0.6.58e, 0x8876086C). The texture-coordinate offsets and the dither's constants are now copied to temporaries before use (the accepted shaders never read a coordinate and a constant in one instruction). And when the whole shader is still refused, the game now tries seven shorter pieces of it and the log says which were accepted (`[ao] probe N`), so the part the driver dislikes shows.

## 0.6.58e (on top of 0.6.58d) - test build

- **Ambient occlusion:** Direct3D refused both shaders of 0.6.58d (0x8876086C). The shader now writes all four components of the register it reads textures with, uses no `abs` and no constant as the first operand of its last steps (what the shaders it accepts do); the arithmetic is unchanged. If it is refused again, the log says so and the pass stays off.
- `iLightsPerPixel` is now `iPerPixelLightning` (the old name is still read when the new one is missing).

## 0.6.58d (on top of 0.6.58c) - test build

- **Ambient occlusion** (`[AdvancedVideo] fAmbientOcclusion`, default 0 = off, 1.0 is a start; `fAmbientOcclusionRadius`, metres, 0.5 to start with). Darkens corners and creases (a wall meeting the floor, the foot of a box) from the scene's depth: per pixel at half size, the surface's normal from the neighbours' depth, 10 samples on a disc turned by a different angle in every pixel (Alchemy AO), filtered and multiplied into the scene before the interface, under the beam and the glow. It is a post-process: it also darkens lit surfaces, and what the game draws without depth (glass, sprites) causes none. The filter does not look at depth, so a faint halo can show beyond an edge. Needs the INTZ depth texture, like [Fog] iVolumetric. New: `Source/RiotAmbientOcclusion.c/.h`, `Tools/MakeAO.py` (writes `AmbientOcclusion.psh`, 10 samples, and `AmbientOcclusionShort.psh`, 6, used if the first is refused). Its arithmetic was checked in a simulator on a synthetic scene; not on a GPU yet. The launcher shows both on Advanced Video.

## 0.6.58c (on top of 0.6.58b) - test build

- **Launcher:** the Fog and Particles tabs are gone: their settings are listed on Advanced Video. Names: Volumetric Fog (`iVolumetric`), Soft Particles (`iSoftParticles`, now a list: off, on, test view), Volumetric Lightning (`fVolumetricLightning`) and Volumetric Lightning Radius (`fVolumetricLightningRadius`).
- **Bloom:** mode 2 (the veil over the whole scene, which blew out the picture and the menus) is removed, from the launcher and from the game's code. A `2` in the file is read as 1, the game's own, and the log says so.

## 0.6.58b (on top of 0.6.58a) - test build

- **One key for both:** `[AdvancedVideo] fVolumetricLightning` turns the flashlight's beam and the glow of the other lights on and off together (0 = off), and its value is the intensity of both. It replaces `fFlashlightVolumetricFog` and `fLightGlow` (the old names are no longer read: rename it in your own .ini). `fVolumetricLightningRadius` replaces `fLightGlowRadius`. `VolumetricLighting` is read as well, for the spelling. `FlashlightVolumetricFogColour` stays.

## 0.6.58a (on top of 0.6.58) - test build

- **Volumetric lighting, stage 2: the glow of the scene's other lights** (`[AdvancedVideo] fLightGlow`, default 0 = off; `fLightGlowRadius`). Every draw whose vertex shader lights with point lights (P and G of the game's shaders: lamps, fires) hands its lights to the pass, which dedupes them by their place in the camera's view space, keeps the 24 that matter most and draws each one's scattering into the same half-size picture as the beam, filtered and added the same way. A light is a glow whose density falls as 1 / (d^2 + e^2)^1.5 around it, integrated in closed form along each pixel's view ray up to the scene's depth (`Tools/Shaders/GlowPoint.psh`), so a surface in front of a light cuts its glow. The glow does not know about walls between the camera's ray and the light's other side: a light behind a wall can show a faint halo through it. The `[glow]` log lines give the first lights (view position, strength, colour, size) to tune it.

## 0.6.58

- **Volumetric lighting, stage 1: the flashlight's beam through the air** (`[AdvancedVideo] fFlashlightVolumetricFog`, default 0 = off; 1.0 is a good start). The beam is ray-marched against the flashlight's depth map (so objects cut it), drawn at half size, filtered, tinted with the flashlight's own colour as the game sets it (`FlashlightVolumetricFogColour` overrides) and added to the scene before the interface. It needs `iFlashlightDynamicShadow=1` and works with `[Fog] iVolumetric` 0 or 1.
- Fixed on the way (0.6.57d to g): the filter shader Direct3D refused (now ps_2_x, with a plain-copy fall-back); the crash when the flashlight had no map, pose or camera for a frame (the beam used an unfilled view structure).
- The crash log names the step a RiotFix pass was in (`RiotFix was in: ...`), and the beam checks the flashlight's map before using it.

## 0.6.57g (on top of 0.6.57f) - test build

- **Fix: the crash of 0.6.57d/e/f.** When the flashlight had no map, pose or camera for a frame, the beam still went on with a view structure nobody had filled: its map pointer was whatever the stack held, and it was the fog colour's red (19/255 as a float, 0x3d989899, the same in every log). Direct3D was handed that as a texture. The structure is now cleared and the beam runs only when the flashlight's view was really given. The checks and log lines added in 0.6.57e/f stay for now.

## 0.6.57f (on top of 0.6.57e) - test build

- **Diagnosis of the crash (0.6.57e's log: `RiotFix was in: beam: SetTexture(1, flashlight map)`, twice with the same bad pointer inside d3d9.dll).** The beam now asks Direct3D what stage 1 holds and the flashlight map's size and format before binding it, logs the map's address and what stage 1 held whenever either changes (`[beam] flashlight map at ...`), frees stage 1 before binding, and skips the frame if the map is not a usable R32F texture. The crash log names the step and the addresses.

## 0.6.57e (on top of 0.6.57d) - test build

- **Diagnosis only:** the crash log now says which Direct3D call of the beam pass was running (`RiotFix was in: ...`), because 0.6.57d crashed inside d3d9.dll about 30 frames after the first beam pass with no clue in the log of which call it was.

## 0.6.57d (on top of 0.6.57c) - test build

- **Fix: 0.6.57c drew no beam at all.** Its log showed the filter shader refused by Direct3D (0x8876086C), so the beam stayed off for the session. The filter is now a ps_2_x shader, like the beam shader that Direct3D takes, with the texture offsets worked out one component at a time. If Direct3D still refuses it, a plain copy shader (one bilinear read, no 3 x 3 filter) takes its place and the log says so.

## 0.6.57c (on top of 0.6.57b) - test build

- **The beam is now drawn at half size and filtered.** The pattern the beam's dither left on the edge of the cone is gone: the beam goes into a half-size target (a quarter of the pixels, half-float where the card has it), a 3 x 3 filter takes the pattern out and the result is added to the scene. Expect a little haze at the edges of objects that stand in front of the beam (the filter does not look at depth).
- **The beam has the flashlight's own colour.** It is read from the spot block the game sets for the flashlight and kept as bright as its brightest channel, so `fFlashlightVolumetricFog` still decides how bright the beam is. `FlashlightVolumetricFogColour` in the .ini overrides it. The log (`[beam] pass 1`) shows the colour the game gave.

## 0.6.57b (on top of 0.6.57a) - test build

- **The beam's key is now `fFlashlightVolumetricFog`** (and `FlashlightVolumetricFogColour`); the old `fFlashlightBeam` is no longer read, so a `.ini` that has it must be renamed.
- **The beam is ten times fainter for the same value.** The 0.6.57a log showed the pass working (16 steps accepted, 549 of 600 calls with the flashlight's map), but at 1.0 a ray down the beam added about 0.7 to the picture, which the game's bloom turned into a white disc. 1.0 now adds about 0.07; raise it if it is too faint.

## 0.6.57a (on top of 0.6.57) - test build

- **New: the flashlight's beam through the air (volumetric light), stage 1.** `[AdvancedVideo] fFlashlightVolumetricFog` (0 = off, 1 = normal, higher = brighter; `FlashlightVolumetricFogColour` = RRGGBB). The same pass that draws the volumetric fog now walks each pixel's view ray in 16 steps up to the scene (8 if the video card refuses the long shader), asks the flashlight's depth map at each step where the light reaches, and adds the light inside the cone to the picture. Walls and objects that shadow the flashlight cut the beam. Works with `[Fog] iVolumetric=0`. Needs `iFlashlightDynamicShadow=1`. Log lines start with `[beam]`.
- Not yet: the other lights (stage 2, only after this is seen working). Expected faults to look for: flicker in the frames without a pose, noise at 16 steps, a halo around the weapon.

## 0.6.57 (on top of 0.6.56y) - release

- **The flashlight's dynamic shadow through alpha-tested textures is closed.** What the 0.6.56 test builds settled: the chain-link fence, the leaves and branches of the trees and the grass go into the flashlight's depth map with the texture's alpha (`iFlashlightShadowBlendedRef=2`, `iShadowMapAlphaCut=1`), the camera-motion instability is gone (0.6.56u), and the shadow edge through the fence is defined with `iFlashlightShadowFilter=1`. No code change from 0.6.56y.
- Known, not tested: glass and light shafts with `iFlashlightShadowBlendedRef=2`; if one becomes a shadow it should not cast, set the key to 0. Open from before: the window of about 600 frames without a pose, the fog over the fence, TTB bloom, the widescreen scenery bug.

## 0.6.56y (on top of 0.6.56x) - test build

- **The chain-link fence and the leaves are on by default.** The key moved from `[Debug] iShadowMapBlendedRef` (default 0) to `[AdvancedVideo] iFlashlightShadowBlendedRef`, default 2. The 0.6.56x tests showed the lattice in the corner map, and neither the smoke and steam of the flashlight nor anything else odd got into it (log 7e03313a: 2 blended draws let in per window, 27 to 30 left out). Glass and light shafts were not tested yet; 0 turns it off. The old `[Debug]` key is no longer read.
- **`iFlashlightShadowFilter` defaults to 1** (2 x 2 texels weighted), was 2 (4 x 4): the edge through the fence is better defined (user test). The four ini files were updated. 2 and `fFlashlightShadowSpread` work as before.

## 0.6.56x (on top of 0.6.56w) - test build

- **The chain-link fence gets a consumer.** The 0.6.56w dump (frame 1401) showed the fence object (origin 2882 deep, four draws): the posts and rails opaque (DXT1 32x32, fate `d`) and the lattice as two draws of 132 vertices (236 and 4 primitives), texture DXT5 128x128, blend source alpha x inverse source alpha, **depth write off**, alpha test greater with **reference 2**. `RiotFlashlightShadowNoteConsumer` only noted source alpha x inverse source alpha draws with depth write on, so the lattice never had a consumer and stayed `b` whatever `iShadowMapBlendedRef` was. Now depth write does not matter.
- To let the lattice in, set `iShadowMapBlendedRef=2` (the lattice's reference; the leaves keep their 200). With 0 nothing blended is admitted, as before.
- Not changed: the default behaviour, the opaque draws, the grass (99x167, reference 200 or 2, always `d`). Also seen and left alone: a second draw of the posts' geometry (224 vertices, 425 primitives, DXT5 128x128, blend one x source alpha, alpha test off, draw 131) stays out; it has no alpha test to copy.

## 0.6.56w (on top of 0.6.56v) - test build

- **Measurement only: the F9 dump now ends each line with what the game had set at that draw** (blend on or off with source and destination, depth write, alpha test with function and reference, and the format and size of the texture in stage 0). Nothing else changes; `iShadowMapBlendedRef` works as in 0.6.56v.
- Why: in the 0.6.56v test (`iShadowMapBlendedRef=128`) the leaves of the trees went into the corner map (the dump shows 4 blended draws of DXT1 256x256 and 64x64 as `a`, "drawn with the texture's alpha"), but the chain-link did not. The log says 19,594 of the blended draws seen in a sampled window had no consumer: the game's own draw of that geometry was never noted, because a consumer is only noted for blending destination-alpha x one or source alpha x inverse source alpha with depth write and alpha test on (`RiotFlashlightShadowNoteConsumer`). The fence lattice (`7_00dc`, DXT5 128x128) is not in any dump with a texture, so its draws are probably blended some other way. The new line says which way, and whether its texture is in stage 0 at the moment of the spot draw.
- Not changed: the default behaviour, the 99x167 draws (grass, always in the map with their alpha), the stability fix of 0.6.56u.

## 0.6.56v (on top of 0.6.56u) - test build

- **Test: blended draws with a hard alpha test can now go into the flashlight's depth map.** New `[Debug] iShadowMapBlendedRef` (default 0 = as before: every blended draw stays out). With a value N (128 is a good start), a blended draw is drawn into the map, with the alpha of its own texture, when the game drew it with alpha test "greater" and a reference of N or more, and the depth pass holds the texture (the game's own draw of the same geometry was seen). The others stay out.
- Why: measured in the 0.6.56u logs and in SurrealEd. The chain-link texture (`7_00dc`, DXT5 128x128, cutout) and the branches' leaves (`23_0155`, DXT1 256x256) belong to materials set to blend `alpha`, so their draws are the `b` draws the rule "a blended draw lets the light through" keeps out. With the fence material changed to opaque (a test of the player's, in SurrealEd) the fence did go into the map, as a whole panel. The 99x167 draws (DXT1 128x128, 99 vertices like the grass model `23_0083`) were never blended and were always in the map.
- Risk to look at in the test: smoke, light shafts and glass must not become panels in the map. The reference limit (128 and up) is what keeps the soft ones out, but the game's reference in the draws measured so far is 200 for all of them; if shafts or glass show in the map as panels, raise the value (up to 255) and send the F9 dump.
- The F9 dump now lists up to 512 draws (it was 128, which cut a 178-draw frame short and left the fence out of the list), and a new fate letter `a` marks a blended draw let in with its alpha. With a reference set, a line per sampled frame in the log says how many were let in and why the others were not (no consumer, no texture held, no alpha test greater, no coordinate buffer).
- Not changed: the default behaviour, the stability fix of 0.6.56u, the opaque fence test is not a fix (restore the material with SurrealEd's backup).

## 0.6.56u (on top of 0.6.56t) - test build

- **Fix: the shadow was unstable whenever the camera moved (regression of 0.6.56r).** Since 0.6.56r the fence pieces are recorded as the cone's mask draws would be, and they took part in choosing the world's pose and the camera of the frame. Each piece has an object space of its own, so no pose was common to them and the camera was almost never found: the 0.6.56q logs read 47 of 48 lookups with last frame's flashlight matrix, the 0.6.56r to 0.6.56t logs 0 to 12 of 40 to 80, the rest with the current pose against last frame's map (the camera moving 11 to 14 degrees a frame on average in the 0.6.56t log). The fence pieces now leave the world's pose, the camera and the cone's apex alone, as before 0.6.56r; they are still given to the map.
- Not changed: the fence pieces still do not show in the corner map (see 0.6.56t), and the blended draws are still kept out.

## 0.6.56t (on top of 0.6.56s) - test build

- **Measurement only: the probe now counts the fence pieces that are on the screen.** In the 0.6.56s log the four pieces sampled per frame were mostly off the camera's screen (the fence has 137 pieces and the first four drawn are rarely the ones in view), so they said nothing about the visible mesh. In a sampled frame every cut-out draw is now read, and a `summary` line gives how many are on the camera's screen and how many of those are inside the flashlight's volume; the one-by-one lines are for pieces on the screen only.

## 0.6.56s (on top of 0.6.56r) - test build

- **Measurement only: where the fence lands in the flashlight's map.** In the 0.6.56r map view (corner, `iShadowMap=3`, AlphaCut=0) the bars and the grass are there but no piece of the mesh, although 137 draws of 99 vertices reach the map per frame. For eight draws of each sampled frame the log now has a `[probe]` line: how many vertices fall inside the flashlight's clip volume and the camera's, their depth against the far plane, and how far off the beam the draw's centre is. Nothing else changes.

## 0.6.56r (on top of 0.6.56q) - test build

- **Fence as a caster in levels with no cone mask.** The fence is a cut-out draw of a vertex shader with no spot block (proven in 0.6.51x) and has been given to the flashlight's depth map since 0.6.51y, but only with the pose of a cone mask draw. The 0.6.56q logs say "cone mask draws 0" in every frame and the "cut-out draws ... given to the depth map" line is never written (it needed a mask shader to be seen), so in this scene the fence cannot have been recorded at all (deduction from the code and the logs; the counter itself was not visible). Now, when there is no mask pose, the pose of the last spot draw seen for the flashlight's own camera (this frame or the one before) is used, in the same layout. The line "cut-out draws ... given to the depth map so far" is written at frames 305, 605, 905 whatever the level, with how many used a spot draw's pose and how many were left out for want of a pose.
- Measured in the 0.6.56q logs, not changed: of 55 to 58 spot draws of a frame only 1 to 2 reach the map; 43 to 46 are left out because the game has blending on for them (cut-outs with alpha test among them: draws 15 and 50 of the F9 dump of frame 569), and 10 to 11 for another light. Whether "blending on" is the right test for "lets the light through" is open (light shafts and glass do not write depth; the cut-outs do).
- Not done: the fence as a receiver, and the fog over the fence (in the `iVolumetric=2` capture the near bars are dark, so the fog follows depth there; the glow around them may be the bloom, to be tested with `iBloom=0` at the same spot).

## 0.6.56q (on top of 0.6.56p) - test build

- **Soft particles: why sprites are left alone, with the real states.** The 0.6.56o log has tens of thousands of big sprites left alone for other texture stages, for the depth test off and for stencil on, and the player sees the effect in third person and not in first. Which of them are the first-person ones is not known; the first six of each kind are now logged with every state that decides it (stage 0 and 1 operations and arguments, texture coordinate index and transform, depth, alpha test, stencil, fog, colour write). Only sprites at least `fSoftParticlesMinSize` long are logged.

## 0.6.56p (on top of 0.6.56o) - test build

- **Depth fog: the defaults are now the player's own values: visibility 8, falloff 1.5, base 0.5** (they were 60 and 3). The 0.6.56l and 0.6.56o logs both say `visibility 60, falloff 3`: the keys are commented in the `RiotFix.ini` of each zip, so copying that file over the player's replaced his 8 / 1.5 / 0.5 with the defaults, and a visibility of 60 (122880 game units) is farther than any room, so the fog ran in every frame (600 of 600 passes) and could not be seen. In `RiotFix.ini` and `RiotFix.PIH.ini` the two keys are active now.
- Soft particles, from the 0.6.56o log (no failure in 317 thousand draws): 311 thousand sprites were softened, all of them added ones; left alone: those with other texture stages (40 thousand in one window), those with the depth test off (12 thousand) and, in the last window, 1946 with stencil on.
- The flashlight's per-pixel module is back (0.6.56n): `flashlight draws with the pixel shader: 34133`.

## 0.6.56o (on top of 0.6.56n) - test build

- **Depth fog: a count every 600 passes of why a frame had none** (no depth texture, no projection seen at all, projections but none with 20 draws, another render target), with the passes done in the window. The 0.6.56l log showed passes from frame 467 to 1067 and then a frame with no projection at the pass; one sample cannot say how often or where. This says it, so the player's "it did not load" can be matched to the frames where the pass did not run.

## 0.6.56n (on top of 0.6.56m) - test build

- **Fix of a regression of 0.6.56l: the flashlight's per-pixel module was turned off.** The 0.6.56l log says `[device] no room for another set of callbacks` and `[pixellight] the device could not be watched`: RiotDevice had 6 slots for modules, soft particles took the last one and RiotPixelLight (the flashlight's per-pixel light) got none. 12 slots now.
- Soft particles: draws without a depth test (ZENABLE 0) are no longer lumped with the others: they are counted on their own in the log line (`with the depth test off`). The census of the 0.6.56l log has such sprite groups (added, z 0) in the last window, in far fewer frames than the ones with the test on; whether those are the first-person frames is a deduction still to confirm. The line is written every 600 frames (8 lines) instead of 4 times in 20000.
- The depth message says `for the depth effects (fog, soft particles)`.

## 0.6.56m (on top of 0.6.56l) - test build

- **Soft particles: the camera is the commonest projection of the previous frame, not the last one written.** In the first-person screenshots the smoke had the hard edges of its quads (no fade), while in third person it was soft. Hypothesis, REFUTED by the 0.6.56l log: the weapons' projection has the same A 1, B -32 as the scene (only sx and sy differ), so the camera was never the problem; the change stays (it is harmless) but explains nothing. The log writes `[softparticles] camera of the frame: A ..., B ...` when it changes (first 12 times); if first person still shows hard edges, that line says which camera was taken.

## 0.6.56l (on top of 0.6.56k) - test build

- **Soft particles (new, off by default).** `[Particles] iSoftParticles=1` fades the game's big sprites (smoke, steam, splashes) where the scene touches them, so the hard line against walls and floor goes. The sprite format came from the 0.6.56k dump (pretransformed, 32 bytes a vertex, depth in z); the game's vertex processing is untouched and only a pixel shader replaces the fixed stages. `=2` paints the sprites green (nothing changes) or red (fully faded) to prove the depth is read in the right place. `fSoftParticlesRange` and `fSoftParticlesMinSize` tune it. Sparks are left alone. Hypothesis to confirm: the INTZ texture can be sampled while it is also the bound depth buffer (z write is off for these draws); after three failed draws the module turns itself off.
- **Depth fog: the log now says why a frame had no camera** (projections seen and the draws of the commonest one), to find out why cutscenes have no fog.

## 0.6.56k (on top of 0.6.56j) - test build

- **Depth fog: the game's own colour, per scene, black included.** With `sVolumetricColour` empty, 0.6.56j took the commonest colour the game *set* during the frame with black left out, which gave 808080 in the dark rooms (the user's report: there the game's world is black, "breu", and the sky outdoors is purple, so one fixed colour for the whole game does not fit; 242028 on the fence matches the sky). Now the colour is the one most of the frame's **opaque, fogged triangles were drawn with**: the fog colour, FOGENABLE and ALPHABLENDENABLE are followed through SetRenderState and the four draw calls are counted by triangles (RiotFix's own shadow draws left out). Black counts; a frame with no opaque fogged triangle at all gives black.
- The log writes `[volumefog] the game's fog colour is now RRGGBB (was ...): opaque fogged triangles of this frame so far (N): colour x triangles ...` the first time and whenever the choice changes (up to 40 lines). **Not proven**: that the world's draws really carry the game's fog colour, nor that FOGENABLE is on for them; the log lists the numbers either way.
- `sVolumetricColour` is still a fixed colour for the whole game.

## 0.6.56j (on top of 0.6.56i) - test build

- **Correction: the camera of 0.6.54c was RiotFix's own.** The `A 1.01695, B -416.5, near 409.6, far 24576` that `[depth]` reported since 0.6.54c is the flashlight shadow camera that `RiotFlashlightShadow.c` makes itself (line 727: `Far = 24576`, `Near = Far / 60`, `A = Far / (Far - Near)`), written to c0..c3 while its own draws are made. `RiotDepth.c` did not skip those (the fog's code did), so it measured RiotFix instead of the game. The game's own camera is the one the fog found from the start: `A 1, B -32` (z = w - 32: a near plane of 32 and no far plane; 60 draws of the frame, 57 agreeing on the up direction). All the 0.6.56a to 0.6.56i "wrong camera" work came from that mistake: the picture of 0.6.56f (white over the scene, black sky and weapon) was already the fog with the right camera, only too thick.
- Undone: the exclusion of A = 1 groups, the limit of 4 slots for them and the division of B by the scale (the log had B = -32 for the draws of the camera whatever their scale). `RiotDepth.c` now skips RiotFix's own draws and no longer skips A = 1, and writes `far 0` for a camera without a far plane.
- The default `fVolumetricVisibility` goes from 20 to 60 (in the editor's units: 2048 of the game's; the game's own fog ends at 45, i.e. 92160). With 20 the fog hid 63 per cent of what is 40960 units away, and the level's distances are that and more, so the picture was white. The number is a first try: it has to be set with `iVolumetric=2` in the game.

## 0.6.56i (on top of 0.6.56h) - test build

- **Depth fog: why the real camera never came.** The 0.6.56h table (`projection n of 24`) shows all 24 groups with A = 1, sx 1.1282, sy 2.3322 and a different B/scale for almost every one (-27 to -39, 1 to 4 draws each; the biggest, 60 draws, is -32): 100260 of the 140710 matrix writes. They filled the table before any A = 1.01695 matrix (the one `[depth]` measures, B -416.5) arrived, so none was ever counted. Groups with A = 1 are now limited to 4 slots (`MostOnes`), the rest of the table is for the other projections; the A = 1 ones still count as the last choice. What those A = 1 matrices are is not known (they are not the scene's camera: the depth buffer follows A = 1.01695).

## 0.6.56h (on top of 0.6.56g) - test build

- **Depth fog: the camera was still A 1, B -32 in 0.6.56g** (log `pass 1 ... A 1, B -32`), although A = 1 projections are now only a last choice: no other projection reached 20 draws. The likely reason is that B grows with the object's scale (0.6.54c: a B x 4 matrix was the same camera with scale 4), so the draws of one camera were split into many groups, each small, and the 12 slots filled up. Now B is divided by the matrix's scale (`|row 3|`) before the groups are made, the table has 24 slots, and the log lists every projection group of the frame (`[volumefog]   projection n of m: A, B/scale, sx, sy, draws`) after `pass 1` and `pass 600`, so that a wrong choice can be read from the numbers.

## 0.6.56g (on top of 0.6.56f) - test build

- **Depth fog works as a pass** (0.6.56f log: `shader fog made`, `shader view made`, `pass 1`; the screenshot with `iVolumetric=2` shows the fog as white over the whole picture, the sky and the weapon black). The shaders were refused only for the `mad` swizzle (fixed in 0.6.56f).
- **But the white is too much, because the wrong camera was chosen**: the pass logged `A 1, B -32, near 32` (z = w - 32), the commonest matrix of the frame (103034 of 139953 writes), while `[depth]` measures the depth buffer's own `A 1.01695, B -416.544` (near 409.6, far 24576). With A = 1 the depth of far pixels comes out huge. `WorkOutCamera` now ignores projections with A = 1 unless no other one has 20 draws (a level whose far plane is infinite, as in the earlier level 1a measurement). The log's `[volumefog] pass 1` line should now show A 1.01695, B about -416.5.
- Other projections seen in that log: B -578.5 (same A), probably the weapon's or another FOV; not used.

## 0.6.56f (on top of 0.6.56e) - test build

- **Depth fog: the refused instruction is found.** The 0.6.56e scan names it: instruction 10 of the shader, `mad r3.xy, t0.xy, r9, r9.zwzw`. The probes agree: `mad` reading t0 and plain temporaries with a `.zwzw` swizzle is refused, `cmp` with temporaries is accepted. Direct3D takes here only the swizzles the game's own shaders use (the identity or one component repeated), so the mad is now one lane at a time (`mad r3.x, t0.x, r9.x, r9.z` and `mad r3.y, t0.y, r9.y, r9.w`). The rest of the shader only uses those two kinds of swizzle already. The scan and probes stay in as a diagnosis.

## 0.6.56e (on top of 0.6.56d) - test build

- **Depth fog: still refused in 0.6.56d** (log: `shader fog refused (0x8876086C)`), so the two suspects of 0.6.56c (an instruction with two constants, `sub`) were not the whole story. Instead of another guess the build now finds the instruction itself: on a refusal it makes the shader again with only its first N instructions plus `mov oC0, r0`, N growing, and logs the first N that Direct3D refuses (`[volumefog] fog: the shader up to instruction N (opcode ..., words ...) is refused`). Two more probes (`mad` with t0 and a temporary, `cmp` with temporaries only) tell whether those two are refused for their constants or for themselves. The `mad` of the shaders now reads `t0.xy` (the declared part) instead of all of t0.
- The 0.6.56d log was taken with `iLogDraws=3` but away from the smoke clouds (`tinted so far: 0`), so there are no `[sprite]` lines yet.

## 0.6.56d (on top of 0.6.56c) - test build

- **Depth fog: the shader problem is found.** The 0.6.56c probes (log) say Direct3D accepts `exp`, `rsq`, `pow`, `lrp`, `dp3`, `rcp`, a negated source and two samplers, and refuses `sub` (ps_2_0 has no such instruction: it is an add with a negated source), `mad r.xy, t0, c1, c1.zwzw` and `cmp` with two different constants: an instruction may read only one constant (one swizzle of it). `VolumeFog.psh` and `VolumeFogView.psh` go back to the 0.6.56a maths with c1 and c3 first copied to temporaries (`mov r9, c1`, `mov r11, c3`) and `add` with a negated source where 0.6.56c had `sub`; the `pow` and old versions are gone, c5 is again (log2 e, 0, 0, 0). The probes stay as a diagnosis if it is refused again.

## 0.6.56c (on top of 0.6.56b) - test build

- **Depth fog: Direct3D refused the shaders** (0.6.56b logs: `[volumefog] the pass failed at making the shaders (0x8876086C)`, three times, then off). The cause is not known from the code, so the shaders were rewritten without the instructions that had not been used before (`exp`, `rsq`, source negation, `lrp`): `pow` for the power of two and the square root, `sub`, and `cmp` without a negated source (`VolumeFog.psh`, `VolumeFogView.psh`; c5 is now (log2 e, 0, 0.5, 2)). The old versions stay as `VolumeFogExp.psh` and `VolumeFogViewExp.psh` and are tried if the new ones are refused too.
- If both are refused, the log lists one probe per kind of instruction (`[volumefog] probe exp: ok/REFUSED ...`, new `Probe*.psh`), once, so the next build knows which one is the problem instead of guessing.

## 0.6.56b (on top of 0.6.56a) - test build

- Confirmed by the screenshots of 0.6.55c with `iLogDraws=2`: the red (added) sprites are the sparks that fall from a lamp, the glow and the specks of a bullet hit on a wall, the splashes at the feet in water and the big clouds of smoke at the start of the game; the green (blended) ones are the chips and debris of a hit. The fire of the machine is not among them: it is a model (`3_0319`, three materials), so a mesh draw.
- **`iLogDraws=3`** writes the first ten sprites to the log whole, with nothing tinted: the vertex declaration (or the FVF), the four vertices (so that it shows whether they are in the world or already on the screen, since the game sets a vertex shader for them), the shaders, the texture stages, the fog, alpha test and blend states, and c0..c3 and c50. It is what the soft particles' redraw has to copy, and the numbers are not guessed.

## 0.6.56a (on top of 0.6.55c) - test build

- **Depth fog (`[Fog] iVolumetric=1`, The Suffering only, new `Source/RiotVolumeFog.c`).** A fog of our own, per pixel, thicker low and far, mixed in over the finished scene at the call that draws the bloom (before it, so the bloom sees the fog; the interface is not drawn yet there). It reads the scene's depth as an INTZ texture (`RiotDepthRequire` in `RiotDepth.c`: the swap now also happens for it, without the box of `iDepthTest`) and the game's fog is not touched. `iVolumetric=2` shows only how much fog there is (white = all of it), to tune the numbers. New keys `fVolumetricVisibility` (20), `fVolumetricFalloff` (3), `fVolumetricBase` (0.5) and `sVolumetricColour` (empty = the game's fog colour), in the editor's distance units (2048 of the game's), commented out in the files.
- How it works: the depth of a pixel is `w = B / (d - A)` with A and B from the matrix the game writes to c0..c3 for each draw (A = 1.01695 measured in 0.6.54c); the view ray comes from the lengths of the matrix's first two rows over the length of its fourth (sx, sy); the height from the world's up in view space, taken from the commonest direction of the draws' y axes in the frame. The optical depth is distance x density x 2^(-falloff x height of the middle of the ray over the base): a one-step approximation of the integral, not the integral. The ps_2_0 shaders are `Tools/Shaders/VolumeFog.psh` and `VolumeFogView.psh` (the assembler learned `exp` and `log`).
- Not proven yet: that the INTZ texture is read in its x component, that the depth is complete at the bloom's call, that the commonest y axis is the world's up, and what the numbers should be (there is no world height, so the layer is relative to the eye). The log has `[volumefog] pass 1 ...` with what it worked out (A, B, near, far, sx, sy, up and how many draws agreed).
- `RiotBloom.c`: a new `RiotBloomScenePass` runs a function at the bloom's call, before the bloom, whatever `iBloom` is.

## 0.6.55c (on top of 0.6.55b) - test build

- What the log of 0.6.55b showed: the game's scene lives in two targets of 1920 x 1080 (format 21) that it uses on alternate frames (the same counts in both, 300 frames each; the doubled groups were this, not RiotFix's own draws), and the back buffer (format 22) gets the 2D at the end. The HUD and text are blended fans on the back buffer, whose count per frame does not change. Sprites that the game transforms itself (FVF 0x1C4, stride 32, 2 triangles in a fan) are drawn into the scene targets with the depth test on and the depth write off, added (SRCALPHA x ONE) and blended (SRCALPHA x INVSRCALPHA), and the added ones appear in only 78 of 600 frames in the room with the electric arc: the candidates for the particles.
- `iLogDraws=2` tints those candidates (added red, blended green) so a screenshot can confirm it. Nothing else changes.

## 0.6.55b (on top of 0.6.55a) - test build

- `iLogDraws` told apart less than it should: the log of 0.6.55a had the same groups twice (the game's scene and RiotFix's own flashlight shadow draws), and the render targets were only numbers. The census now leaves RiotFix's own shadow-map draws out, writes each target's size and format, and groups by the vertex format and the stride too (a particle quad and a letter of the HUD's text are both a blended DrawPrimitiveUP fan of two triangles, and only the stride and the target tell them apart).
- What the log of 0.6.55a showed: the game's sprites are `DrawPrimitiveUP` triangle fans of 2 primitives, blended SRCALPHA x INVSRCALPHA (alpha) or SRCALPHA x ONE (additive), and the second kind has the depth test off in the states the game set; the count of the others per frame is constant (28 and 3 per frame), so they are fixed things (the HUD and text), while 40 to 50 a frame on one target change with the scene.

## 0.6.55a (on top of 0.6.54c) - test build

- **Closes the depth foundation (0.6.54):** the log of 0.6.54c showed the shadows' depth buffer made again, the INTZ swap steady, and the camera's planes: near 409.6 and far 24576 (A = 1.01695 in z = A w + B; the 1638.4 / 98304 lines are the same camera in a matrix with a scale of 4).
- **New measurement, `[Debug] iLogDraws=1`:** groups every draw by how it is made and writes the groups every 600 frames (blended ones first, with their position among the frame's draws), to find the game's particles for the soft particles and to see where the 2D draws of the HUD begin. It changes nothing.

## 0.6.54c (on top of 0.6.54b) - test build

- **Fix, found in the log of 0.6.54b:** with `iDepthTest=1` the shadows' own 2048 x 2048 depth buffer could not be made (`CreateDepthStencilSurface failed 0x8876086c`), because it was made in the format of the current depth buffer, which is INTZ then, and INTZ is not a format a depth surface can have. It is a D24S8 now when the current format is not a plain one.
- **Measurement:** `[Debug] iLogDepth=1` also writes the camera's near and far planes, worked out from the matrix the game writes to c0..c3 (its third and fourth rows), and how many of those writes fitted. The box of `iDepthTest` shows (depth - 0.95) x 16, since the depth at the end of the frame is very close to 1.
- What the log of 0.6.54b showed, with the test on (RTX 3070 Ti, 1920 x 1080): the swap works, the depth surface at Present is the INTZ texture, and the box shows the scene's depth (the character and the lamp faintly, the HUD dark).

## 0.6.54b (on top of 0.6.54a) - test build

- **Depth buffer as a texture, `[Debug] iDepthTest=1` (both games):** what the log of 0.6.54a allowed (an RTX 3070 Ti makes INTZ, goes with the scene's render targets, and the game keeps one automatic D24S8 depth surface of 1920 x 1080). The game's depth buffer is replaced, after the device is made and after each Reset, by an INTZ texture of the same size, and a box in the top right corner shows it (dark near, white far). The picture must stay as it was, the lamps' halo (the bloom's mask is in the stencil) included. With the anti-aliasing on it does nothing. Off, nothing changes.

## 0.6.54a - test build, measurement

- **Depth buffer measurement, `[Debug] iLogDepth=1` (both games):** the first step to the effects that need the scene's depth as a texture (volumetric fog, soft particles, ambient occlusion, the water's refraction). It writes to the log, before the game makes its device, which depth texture formats the adapter makes (INTZ, DF24, DF16, RAWZ, D16, D24X8, D24S8, D24FS8), whether each goes with the render targets the scene uses (A8R8G8B8 and X8R8G8B8), and the depth buffer the game asks for; and, from Present, the depth surface that is set (size, format, address) a few frames in and each time it changes. Nothing changes in the game.

## 0.6.53 - Bloom

The release of the test builds 0.6.53a to 0.6.53e (their entries are below, as they were written). What it adds, for a player (The Suffering only):

- **`iBloom` controls the lamps' halo.** 0 = no bloom, 1 = the game's own (the default, nothing changes), 2 = a soft veil over the whole scene (not a bloom; use it with `fBloomIntensity` 0.1 to 0.25), 3 = a bloom of RiotFix's own. `fBloomIntensity` turns the game's own down (0.0 to 1.0) or, in mode 3, sets the gain (0.0 to 4.0).
- **A bloom of our own (`iBloom=3`):** the halo is round on a wide screen (the game's is drawn in a 256 x 256 square), only what is brighter than `fBloomThreshold` (0.25) and, with `iBloomMask=1`, only what the game marks as lit (lamps, lenses) blooms, blurred over `iBloomLevels` (3) sizes. Tried in play in the lit corridor: the halo of the hanging bulb and of the wall lamp, the rest of the picture unchanged. If anything fails three frames in a row the game's own bloom comes back and the log says why. Other places of the game have not been looked at yet, which is why the default stays 1.
- **Launcher:** the bloom mode ("Bloom", with "Enhanced" for mode 3), intensity, threshold, levels and mask are in the list; the two flashlight shadow entries no longer share a label ("Flashlight Cast Dynamic Shadows" and, in Ties That Bind, "Flashlight Shadow on the World").
- **Measurement kept for later:** `[Debug] iLogBloom` (what the device and the bloom's targets hold) and the `Bloom: settings read from the .ini` line, always in the log. Docs/Graphics.md has how the game picks what glows and its bloom recipe.

## 0.6.53e (on top of 0.6.53d) - test build

- **A bloom of our own, `iBloom=3`:** the scene is reduced to the shape of the screen (not the game's 256 x 256 square, so the halo is round on a wide screen), only what is brighter than `fBloomThreshold` is kept (and, with `iBloomMask=1`, only what the game's mask of lit objects picks), blurred over `iBloomLevels` sizes with a Gaussian and added back with `fBloomIntensity` (0.0 to 4.0 in this mode). The game's own bloom is not drawn in this mode; modes 0, 1 and 2 are as before, to compare. If anything fails three frames in a row, the game's own bloom comes back and the log says why. The default stays `iBloom=1`.
- **Launcher:** mode 3, `fBloomThreshold`, `iBloomLevels` and `iBloomMask` are in the list.
- **Docs/Graphics.md:** how the game picks what glows (stencil, descriptor bits, material flag 0x4), the engine's bloom recipe and the measurements.

## 0.6.53d (on top of 0.6.53c) - test build

- **Measurement:** the log now always has one `Bloom: settings read from the .ini` line with `iBloom`, `fBloomIntensity` and `iLogBloom` as the game run read them (`missing` when the key is not in the file). Before, with the game's own bloom and `iLogBloom=0` the bloom module wrote nothing, so a log could not tell "the key was 0" from "the key was never read". Nothing changes in the game.

## 0.6.53c (on top of 0.6.53b) - test build

- **Mode 2 of `iBloom` is renamed: it is a soft veil over the whole scene, not a bloom.** Tried in play (The Suffering): with `fBloomIntensity` 0.75 the picture and the menus wash out; with 0.25 and 0.1 the scene gets a soft warm veil and the lamps get no halo of their own, because the game's blur has no brightness cut. The launcher, the ini and the log say so ("a soft veil over the whole scene", use 0.1 to 0.25). Nothing else changed in what the setting does. Mode 1 (the game's own) with 0.25, 0.5 and 0.75 climbs steadily: the halo almost goes, is soft, is clearly there.
- **Measurement:** `[Debug] iLogBloom=1` now also writes once the render target, the back buffer and the viewport at the first bloom draw, and the size and format of the bloom's three targets after it. It is what a bloom of our own (a bright-pass, a blur, an add) needs to know first. The targets are read through a pointer found in Ghidra and not yet run, so a line may say "no Direct3D texture"; that is an answer too.

## 0.6.53b (on top of 0.6.53a) - test build

- **Renamed: Glow is now Bloom**, so that what is added to it next has one name. `iGlow` is `iBloom`, `fGlowIntensity` is `fBloomIntensity` and `[Debug] iLogGlow` is `iLogBloom`; the launcher says "Bloom" and "Bloom Intensity"; the log lines read "Bloom: ..." and "[bloom] ...". The module is `Source/RiotBloom.c` (and `.h`; the two `RiotGlow` files of 0.6.53a are gone, and the build scripts list the new one). The old names are not read any more: 0.6.53a was a test build, so a line `iGlow=...` in your `RiotFix.ini` has to become `iBloom=...`. What the settings do has not changed.

## 0.6.53a - test build

- **The game's glow can be switched off, widened to the whole scene or turned down (The Suffering, test).** The lamps' halo is not a bloom on the whole picture: the game blurs the scene into three small textures and adds the result back, and a mask that its lit objects draw decides what glows. Two new settings in `[AdvancedVideo]`: `iGlow` (0 = no glow, 1 = the game's own, the default, 2 = the glow on the whole scene, which the game has as a mode of its own and which is far too strong alone) and `fGlowIntensity` (0.0 to 1.0, the game's own is 1.0; with `iGlow=2` try 0.25 for a soft bloom over everything). Both are in the launcher. With the defaults nothing is installed and the game is unchanged. Only the one call that draws the glow is redirected; the game's own values are put back after each draw.
- **Measurement:** `[Debug] iLogGlow=1` writes the fields of the glow object (its colour and flags) at the first draw and each time they change, to see whether the game turns the glow up or down in some scene.
- **What was measured (Cheat Engine in play, Ghidra), in Docs/Graphics.md:** the entry 0x39 of the game's debug table is a mode (0 off, 1 masked, 2 whole scene, 3 as 1), not a scale; the colour at 0x5BA0A4 (0xFFFFFFFF) is the intensity (0xFF808080 gave a much smaller halo); the glow's three targets are 256 x 256 whatever the screen. To confirm in play: `iGlow=0` removes the halos; `fGlowIntensity=0.5` halves them; `iGlow=2` with `fGlowIntensity=0.25` shows a soft glow over the whole picture (not yet seen: whether that looks good or only washes the picture out).

## 0.6.52 - hotfix

The release of the test builds 0.6.52a to 0.6.52i (their entries are below, as they were written). What it fixes, for a player:

- **Soft shadows (`iSoftShadowsStrength` 2): no more streak from the Shiv's shadow.** The blur no longer touches the outermost texels of the shadow texture, so the silhouette cannot be pulled onto the edge and repeated as a line across the floor (0.6.52d).
- **Weapon row with `iWidescreen=0`:** the 3D icons sit inside their boxes again on a screen wider than 4:3 (0.6.52d, 0.6.52e).
- **Controller: the d-pad moves inside the weapon screen of The Suffering** (Up, Down, Left, Right), like the arrow keys (0.6.52h). Confirmed in play.
- **Measurement kept for later:** `[Debug] iShadowDumpKey` and the press counter in `[Debug] iLogActions` (nothing changes in the game with them off).

## 0.6.52i (on top of 0.6.52h) - test build

- Clean-up only: the d-pad mirror of the second table is gone from The Suffering (it did nothing, see the 0.6.52f note). The weapon screen's d-pad (0.6.52h) was confirmed in play.

## 0.6.52h (on top of 0.6.52g) - test build

- **Controller: Up and Down in the weapon screen of The Suffering (test).** The keyboard's arrows move inside that screen through four actions of their own, 0x420 (Up), 0x421 (Down), 0x422 (Left) and 0x423 (Right), which the 0.6.52g log showed being counted one by one when the arrows were pressed. The pad had no row for any of them: only the d-pad's weapon and thrown-weapon cycling reached the game. The d-pad is bound to the four now, beside the arrows. The left stick is not (the stick walks the player while the screen is open), and neither are the right stick and the mouse axes the same actions answer to.

## 0.6.52g (on top of 0.6.52f) - test build, measurement

- **Measurement, nothing changes in the game:** `[Debug] iLogActions` now also watches the manager's press counter (The Suffering, vtable `+0xAC`, `0x40D380`), the query the screens read their buttons through (the menu loop over the actions `0x3E9` to `0x403`, the weapon cycling `0x43F` to `0x442`). Until now only the value query was seen, which is why the d-pad in the weapon/inventory screen could not be traced. The log lines read "counted by the screens" and "counted". The 0.6.52f second-table mirror had no effect in play; its deduction is withdrawn in the code's comment.

## 0.6.52f (on top of 0.6.52e) - test build

- **Withdrawn in 0.6.52h:** the d-pad mirror beside the second table's arrow records (0x007 to 0x00A) in The Suffering had no effect in play. The weapon screen does not read those actions; the real ones are 0x420 to 0x423 (see 0.6.52h). The second-table mirror is Ties That Bind's again.

## 0.6.52e (on top of 0.6.52d) - test build

- **Weapon row with `iWidescreen=0` (test).** On a screen wider than 4:3 the 3D icons of the weapons came out below and to the right of their boxes (seen in play with `iWidescreen=0`, 1920x1080). The correction that places them with the camera's real angles (`iFixInventoryIcons`) was installed only with the widescreen on; it is now also installed with it off, and only on a screen wider than 4:3 (on a 4:3 screen the game's own placement is left alone). Measured in that log: the camera's horizontal angle is the 4:3 one (67.23 deg for the game's 53 deg), so the game's placement does not fit the wider screen. That the same formulas place the icons right with the game's own field of view is deduced, not yet seen in play.

## 0.6.52d (on top of 0.6.52c) - test build

- **Soft shadows: a streak on the floor, from the Shiv's tip (test).** In some poses the shadow's silhouette comes within a texel of the edge of the shadow texture (the blade). The game's own texture keeps its edge texels empty, but the blur spread the silhouette over them (measured with `iShadowDumpKey`: edge column 0 in the game's texture, up to 53 of 126 after the blur), and a lookup beyond the edge repeats them in a long line (deduced, not measured: the receivers' address mode is not known). The blur's last pass now leaves the two outermost texels as the game made them. To confirm in play: the line from the Shiv's tip with `fSoftShadows=2` must be gone.

## 0.6.52c (on top of 0.6.52b) - test build, launcher

This adds the launcher and puts the ini's comments in order for it. The only change in the game's code is a default: `iEngineReverbBoost` is 1000 now (2500 before), in the code and in the three inis. The version number moved only because the package did.

- **Measurement, nothing changes in the picture:** `[Debug] iShadowDumpKey` (a virtual-key code, 123 = F12). Each press writes the next 8 shadow passes twice, as the game left them (`RiotFix.Shadow.Kpp.nn.game.tga`) and after the soft-shadow blur (`...blur.tga`), to tell a shadow defect that depends on the camera apart: already in the game's texture, or made by the blur.
- **The Suffering always has `stonecorridor`** as its reverb: `[Audio] sReverb` is not read for it (a different value in the file is ignored, and the log says so), and the launcher does not show the setting for The Suffering. Ties That Bind keeps the ini's value (`off` as shipped).
- **Launcher, Video tab:** when Resolution and Windowed are not there, the tab says why (Ties That Bind, or the game has no saved settings yet). The boxes are now made after the tabs, so they are above them.
- **Launcher: suggestions for numbers.** `iMaxFrameRate` is a closed list (30, 45, 60 recommended, 90, 120) and so is `iSoftShadowsSamples` (the odd numbers 3 to 15). The field of view (`fTPFOV`, `fFPFOV`: 0 recommended, and the angles the games use on a 4:3 screen), `fDocumentsScale`, `fDocumentsZoom`, `fSoftShadows`, `fShadowRenderDistance`, `fLODRenderDistance`, `fCullingRenderDistance`, `fSaturation`, `fContrast`, `fInterfaceScale`, `fFontThickness`, `iDeadZone` and `fLookSpeed` are lists of suggestions: the value in the file is shown as its own entry when it is none of them, and "Other value..." turns the row into a box for any number. The values and what each one is are in `Launcher/LauncherOptions.c`. Numbers are matched as numbers (2 is 2.0). A closed list still shows a box for a value it does not have (an `iMaxFrameRate=0`, say).
- **Launcher: resolution and windowed** (The Suffering only; `Launcher/LauncherDisplay.c`). A "Resolution" list (the sizes the screen offers, 640 x 480 and up) and a "Windowed" box above the list of the Video tab. They are not in `RiotFix.ini`: they are the game's own saved settings (registry `HKCU\SOFTWARE\Surreal\Riot Engine`, value `SettingsDX105`, width `+0xAC`, height `+0xB0`, windowed bit 0 of `+0xA8`, read in the game's code). Save changes only those three fields, after keeping the whole value in `SettingsDX105.bak` in the game's folder (made once, never replaced); the adapter and sound records are untouched, so the game does not open its configuration window. The boxes are hidden when there is no saved value the game would accept (start it once and press OK in its window) and for Ties That Bind, whose place for these values has not been read in the code. Not tested in play: what Direct3D does with a size the adapter does not list, and the game's windowed list, which offers only five fixed sizes.
- **New: `[Video] sVSync`** (`game` = the game's own choice, default; `on`; `off`; the launcher shows it as "Vertical Sync"). RiotFix writes `PresentationInterval` (1 = every frame waits for the screen, `0x80000000` = immediate) into the presentation parameters of every device the game creates or resets, windowed or not, through the hook that already carries `iRefreshRate` (which is installed when either is set). The log says what the game asked and what it became. Not tested in play yet. With `off`, `iMaxFrameRate` is the only limit on the speed.
- **New: `[Audio] sAudioDevice`** (all three inis; the launcher lists the devices as "Audio Device"). The playback device the sound goes to, by the name DirectSound lists it under; empty = the game's own choice. The game asks for the default device in `DirectSoundCreate8` / `DirectSoundCreate`, which RiotFix already watches, and when a name is set the GUID of the device with that name is passed instead (exact name first, then the first name that contains it; case ignored). With DSOAL the list is OpenAL's. A name no device has leaves the game's choice and says so in `RiotFix.log`. Not tested in play yet: it needs a machine with two playback devices. `iEngineReverbBoost` is hidden in the launcher too; `sReverb` is shown as "Reverb Type".
- `iMenuExtras` is gone (the inis and the code): it was a test switch for a crash that 0.3.8's four menu rows had caused; the rows are always installed, as they were by default. The launcher also hides `sReverbSounds`, `iReverbShortSounds`, `iFixVoiceEndDelay`, `iFixSoundTailHold`, `iEngineReverbThroughEax` and `iAnalogWalk`, and shows `iInvertLookX` / `iInvertLookY` as check boxes; the names are in `Launcher/SettingNames.md`.
- `iSwapSticks=0` is no longer written in the three inis (the line is commented out): written, it overrode the layout's own choice, so `ps2lefthanded` in Ties That Bind did not swap the sticks. Left out, the layout decides.
- `RiotFix.PIH.ini` ships with `sReverb=stonecorridor` (the Ties That Bind file and `RiotFix.ini` keep `off`). The launcher no longer shows `sOutlineSkipFonts`, `sReverbCycleKey`, `iBindings`, `iBindGroups`, `sTtbLook`, `iSwapSticks`, `iInvertMoveX`, `iInvertMoveY` and `iControllerIconOffset`; they stay in the file untouched.
- **Launcher** (`Launcher/`, built by `Build.sh` / `Build.bat` as `Build/RiotFixLauncher.exe`, see `Docs/Launcher.md`): a window with a tab for each section of `RiotFix.ini`, the comment of each setting under the list, Save (only the changed lines are rewritten, the old file kept as `RiotFix.ini.bak`), Save and play, and the choice to make `RiotFix.ini` from the recommended file. No update check.
- **2 GB or 4 GB:** the launcher reads the Large Address Aware flag of the game's executable and says which the game has. If it is off, it offers to turn it on: a copy `<exe>.orig` (the one `RiotPatch.py` keeps) is made first, then the flag is written in place. The same button turns it off again.
- **Ini order:** in `RiotFix.ini`, `RiotFix.PIH.ini` and `RiotFix.TTB.ini` the field-of-view table moved to sit with `fFPFOV`, the comment of `iOriginalCutsceneFraming` moved to that setting (it was after `fDocumentsZoom`), and `iEnable` now comes before `sLayout` with its own paragraph (the comments were above the wrong setting). No value changed.
- Found on the way: `Scripts/GameInis.py` no longer reproduces `RiotFix.TTB.ini` (it was edited by hand) and `RiotFix.PIH.ini` has no `fFlashlightShadowSpread`; the script was not run and the files were edited directly.

## 0.6.52b (on top of 0.6.52a) - test build, clean-up

No change in what the game does; the source is tidier. Four pairs/groups of small files were joined, so the project has 12 files fewer (the `.c` and `.h` of each):

- `RiotWindow` is now the last part of `RiotDisplay` (the window: borders, title, cursor, loss of focus).
- `RiotTiming` is now the last part of `RiotSystem` (loading-deadlock fix, frame rate limit, frame hook). Everything that included `RiotTiming.h` includes `RiotSystem.h`.
- `RiotShadowSoft` and `RiotShadowTrace` are now the last two parts of `RiotRendering` (soft shadows, measurement of the game's shadows).
- `RiotFiles` and `RiotTrap` are now the last two parts of `RiotDiagnostics` (the log of the files the game opens, the watch on who writes the display size).
- Joining put two sets of same-named variables in one file; the ones of the shadow measurement became `TraceSettingsRead`, `TracePending` and `TraceFailed` (they were `SettingsRead`, `Pending`, `Failed`) so they do not share state with the soft shadows, and the settings readers, address tables and pointers of the other parts got their own names too. The compiler (`-Wall -Wextra -Wredundant-decls`) says nothing.
- Each joined file says at its top which parts it holds, and each part starts with a banner. `Source/RiotFix.c` has a map of every module. The `DRAFT (not compiled, not tried in play)` comments, which were wrong (all of those files are compiled), now say what is true. `Build.sh` and `Build.bat` list the 29 files that are left. The functions keep their names (`RiotWindowApply`, `RiotTimingOnFrame`, ...).

## 0.6.52a (on top of 0.6.51z) - test build

- Log of the 0.6.51z test: the 4 x 4 mask shader was taken (502 dwords). The log did not say which spread was in use (the ini had no fFlashlightShadowSpread, so 1.0, the taps side by side): a "FlashlightShadowSpread=" line now says it.
- Clean-up, step 1 (no change in behaviour): the 6 compiler warnings of `-Wall -Wextra` are gone (the device hook tables and the audio buffer records now use named initialisers; the unused `Readable` of RiotPad.c, the unused `ProbeClipLines` and the unused `RiotLightShaderConstants` are removed). The functions only the parked GUI calls (`IniWriteInt`, `RiotSettingsListModes`, `RiotSettingsWriteDisplay`, `RiotInputWatchForGui`) stay.
- RiotFix.TTB.ini documents the shadow-map debug keys (sShadowMapSkipVertices, sShadowMapSkipShapes, sShadowMapSkipDraws, iShadowMapAlphaCut, iShadowMapDumpKey, iMaskShadowView) and no longer says the flashlight's shadow is The Suffering only.
- Decided with the player: the fence stays as the game has it, a caster only; the game gives it no flashlight light (no mask draw), so there is nothing for a shadow to darken on it.
- fFlashlightShadowSpread: 2.0 is now the value of the shipped inis and the default (judged better than 3.0 in play); 1.0 gives the old narrow edge.
- The fence draws left out of the depth map for want of a mask pose were 17 to 22 per cent while the camera turned (a fence draw can come before the frame's first mask draw). They now take the pose of the frame before, which is what the lookup reads anyway.

## 0.6.51z (on top of 0.6.51y) - test build

- Proven in the 0.6.51y tests: with the alpha cut on the fence is in the map with its holes and casts its lattice on the floor; the floor stripes disappear with iFlashlightWorldShadow=0, so they come from the cone mask's shadow lookup, not from the game (cause not found yet).
- The cone mask (the world) now has the same 4 x 4 soft block as the flashlight's own shader when iFlashlightShadowFilter=2 (it had 2 x 2 only); the log line says which one was taken, and the 2 x 2 one is the fallback if a card refuses the new one.
- New [AdvancedVideo] fFlashlightShadowSpread (1.0 to 8.0, default 1.0 = as before): texels between the taps of the 4 x 4 block, in both shaders (constant c13.y = 1 / spread), to make the edge wider.

## 0.6.51y (on top of 0.6.51x) - test build

- Fence as a caster: the cut-out draws of vertex shaders with no spot block and no mask (blend source alpha x inverse source alpha, depth write on, alpha test greater, all colour channels; proven in the 0.6.51x F9 list as the fence) are now recorded into the depth map, with the alpha cut of their own texture. Their pose comes from the last mask draw of the same frame (apex and direction taken through both matrices). Draws left out for want of a pose are counted in the log line "cut-out draws ... given to the depth map".
- Not done yet: the fence as a receiver, the stripes test (iFlashlightWorldShadow=0), the characters' blended draws.

## 0.6.51x (on top of 0.6.51w)

- Tests of 2026-12-06 (17:20 to 17:35). Proven: with [Debug] iShadowMapSkipVertices=23 the box in the map and in the world (stairs, rubbish bag) is gone: it was the five draws of 23 vertices and 32 primitives (textures of 32x32 and 64x64). What they are in the level is not proven (the player's guess: the mosquito particles). The soft filter and the bias are not what makes the stripes on the floor: they stay with the filter at one read and the bias at 100, 400 and 4000.
- Proven: the chain-link fence is drawn by the group "vertex shader with lights but no spot, blending" (DrawSkip, Ctrl+Shift+4: its mesh and the barbed wire vanish). So it has no mask draw, is never recorded into the map (it casts nothing: with the alpha cut off, [Debug] iShadowMapAlphaCut=0, the map and the floor behind it stay the same) and gets the flashlight from no mask (it receives nothing).
- New, a measurement only: the F9 dump also lists, as "lights draw", every blended draw of a vertex shader without a spot block (up to 120): vertices, primitives, blending factors, depth write and test, alpha test, colour write, the texture of stage 0 and the origin worked out from c0 to c3 (nonsense if those four are not the matrix, which the list is there to say). Nothing changes on the screen.
- Next, once the list says which draws are the fence and how they ask for the device: record the ones that write depth into the map (the light shafts and the glass do not), with the alpha of their texture.

## 0.6.51w (on top of 0.6.51v)

- Logs of 0.6.51v (2026-12-06 16:34). Proven: the declaration and the shader were accepted, and the `[layout]` lines match the tables of the .rfl exactly (the game's own draw: s0 position, s1 normal, s2 float2 TEXCOORD0 with stride 8, s3 colour; the mask draw has no s2). All draws share one big buffer per stream, at different offsets. Still, the alpha was read in 0 draws.
- Hypothesis: the gate that fails is the pool test of 0.6.51p and v (only managed textures and buffers were held), since a level's shared vertex buffer is probably in the default pool. The pool test is dropped: whatever is held is let go in BeforeReset (RiotFlashlightShadowRelease), as the depth map already is.
- The 300-frame line now says why a draw was not cut: no consumer seen for it, no texture held, no alpha test with function greater, no coordinate buffer. If it still reads 0, that line names the gate.

## 0.6.51v (on top of 0.6.51t and u)

- Proven from the declaration tables of SufferingTTB.rfl (Ghidra, `Tools/Ghidra/DumpVertexDeclarations.java`, 64 tables, 6de8c118 to 6de96678): the game's vertex layouts are s0 position (float3), s1 normal (float3), s2 texcoord (float2), s3 colour (D3DCOLOR), in every combination; the ones with a texcoord have it always at stream 2, offset 0. So the mask draw's declaration (position only, stride 12) has no coordinate, and the game's own draw of the same object reads it from stream 2.
- The consumer table now also keeps the stream 2 buffer (managed pool only) and, for the replay of a cut draw, the depth pass uses its own declaration (position in stream 0, texcoord in stream 2) and binds that buffer, then puts the previous stream 2 back. The 0.6.51u `[layout]` log is kept.
- Expected in the log: `vertex declaration of the depth pass with texture coordinates ... 0x00000000`, and the 300-frame line should now count draws in `read the texture's alpha in`.

## 0.6.51u (measurement, on top of 0.6.51t)

- Logs of 0.6.51t (2026-12-06 16:23). Proven: the add form was accepted (`texkill r2 ... 0x00000000, used`), so the shader of the alpha cut exists now. But the cut still read the alpha in 0 draws, and `had no texture, alpha test or coordinates to use in` counted all 11414 consumer draws. The dump shows the consumers do have a managed texture and alpha test function 5, so what is missing is the texture coordinate: the mask draws have stride 12 in stream 0 (position only), and `DeclarationHasTexcoord` looks only at the mask draw's declaration.
- Hypothesis: the game keeps the coordinates in another stream, which the replay does not bind. New `[layout]` log lines show the vertex declaration and the first four streams (buffer, offset, stride) of the first 8 mask draws and the first 16 of the game's own draws under the flashlight. The next build will bind that stream and read the coordinate from it.

## 0.6.51t (test build, on top of 0.6.51s)

- Logs of 0.6.51r (2026-12-06 16:18). Proven by the control shaders: the driver accepts a texture read from t0 (0x0) and also the 0.6.51q layout with two interpolators and the read from t1 (0x0), so the interpolators were not the cause. It refuses the same shader once `sub r2, r1.w, c1.x` is added (0x8876086C), with or without the kill. Hypothesis: that `sub` form (a temporary's .w with a constant's .x); the shader that works in the game uses `add r1, c0.x, -r0.x`.
- The reference is now added instead: `add r2, r1.w, c1.x` with c1.x = minus (reference + 0.5) / 255, so the pixel is killed when the alpha is not above the reference, as before.
- If all four are refused again the controls say which instruction it is: sub with the constant (the 0.6.51r one), add with the constant, mov + texkill with no arithmetic, and sub on two temporaries.

## 0.6.51s (test build)

- `iOriginalHUDPos` no longer needs `iWidescreen=1` (request from a tester on GitHub): the key is read before the widescreen is applied, so with `iWidescreen=0` the HUD and the menus still take the 4:3 box and the anchors. The weapon row's 3D icons also follow their frame into the box then (`IconFrame` is registered without the widescreen too; the angle correction `FixInventoryIcons` stays tied to the widescreen lens). Untested: whether the icon's own shape comes out right with the game's stretched projection is for the in-game test.
- Not done: the tester's second request (a patched FX.mdu so the security monitors show no extra geometry with the widescreen on). Files are not modified by RiotFix; a runtime fix needs the monitors' camera told apart from the main one, and that has not been measured.

## 0.6.51r (test build)

- The alpha-test pixel shader of the depth pass was refused in all four forms of 0.6.51q (0x8876086C, logs of 2026-12-06 16:11). Proven: the refusal is not the texkill (the two forms without it failed too). Hypothesis: the two interpolators (`dcl t0` plus `dcl t1.xy`, the read from t1) are what the driver refuses; the accepted shaders all read from t0 or declare more registers in the other order.
- Now one interpolator: `DepthVertexCut.vsh` puts the texture coordinate in oT0.xy and the clip z and w in oT0.zw; the four pixel forms read the texture from t0 and depth from t0.z / t0.w.
- If all four are refused again, three control shaders are created only to be logged (`control: ...` lines): a plain texture read from t0; the same plus `sub r2, r1.w, c1.x`; the 0.6.51q layout without sub and kill. The one that fails tells which part the driver refuses.
- Lead from the SurrealEd video (2026-12-06 16:16): the System models (Detector, Invisible Static Object, Sound Effect, Portal, Keyframe) are real meshes, the invisible object a box. Hypothesis, not tested: the box in the map is one of these volumes, which the game draws only in the flashlight mask.

## 0.6.51q (test build)
- **0.6.51p's cut never ran:** the log has `pixel shader of the depth pass with the alpha test ... 0x8876086C` (invalid call), so the driver refused the `texkill r2` form and the depth pass stayed as in 0.6.51o (the 300-frame line says the alpha was read in 0 draws). The vertex shader with texture coordinates was accepted. The texture of stage 0 was known for every draw (0 without a texture).
- The cut is now offered in four forms, tried in order, the first the driver accepts is used and every attempt is logged: `texkill r2`, `texkill r2.xyz`, and two forms without texkill that write the colour and depth of "nothing" (c2 = 1) through `oDepth` for a pixel the alpha test would drop (`oDepth.x` and `oDepth`). If all four are refused the depth pass stays as it was.
- New: `[Debug] ShadowMapSkipShapes=1971x2,256x473` leaves out draws by vertex count and primitive count, which (unlike a draw index) does not move with the view. Why: in the F9 dump of the stair scene (frame 2194) the model with 1971 vertices, whose origin falls where the box is on the screen (0.49, 0.41), has a draw of only 2 primitives (a quad) with a 128x128 DXT1 texture, and the same `1971 ... (2p)` is in every list of the alley since frame 464; the two garbage bags are the `256 ... (473p)` draws (two instances, 128x128 DXT1). A quad with a cut-out texture is what a chain-link panel would be (the stair landing has one). Hypotheses, to be told by the test below.
- Frame numbers of the two 0.6.51p screenshots, read from the squares: about 799 (the fence, dumped at 868) and about 2124 (the stairs, dumped at 2194).

## 0.6.51p (test build)
- **The flashlight's depth map now drops what the game's alpha test drops.** Measured in the 0.6.51o log: every draw of the game's own pass under the flashlight (14,041, 11,236, 8,503, 10,538 and 10,314 draws between the 300-frame lines) has the alpha test on, function 5 (greater), reference 2, whatever the material's blend tag says in SurrealEd; almost all the textures are DXT1 with one level, a few DXT5. The mask draw does not alpha-test and the depth pass read no texture, so a chain-link fence (`4_08c0`: DXT1, 1 alpha bit, 74% of it transparent) went into the map as a whole panel. The replay now binds the texture the game drew that geometry with (kept from the previous frames, managed textures only, let go after 900 frames unseen) and its sampler states, and a pixel whose alpha is not above the reference is not drawn (`texkill`). Used only when the game's function is "greater", the texture is held and the vertex declaration has TEXCOORD0 in stream 0; otherwise the draw goes in as before.
- `[Debug] ShadowMapAlphaCut=0` turns it off to compare. The 300-frame line says in how many draws the alpha was read and how many had no texture, alpha test or coordinates to use; the F9 dump marks the draws that used it.
- New shaders `DepthVertexCut.vsh` (TEXCOORD0 on to oT1) and `DepthPixelCut.psh`; `AssemblePixelShader.py` learned `texkill`.
- Correction to the 0.6.51o note: `4_08ca` is a plain rusty texture (opaque); the SurrealEd box for object 18077 lists three textures of the model (`4_08bf | 4_08ca | 4_08c0`) and shows the first. The fence's chain is the `4_08c0` draw.
- Not yet proven: that this is what made the box. The in-game test says (the box in the map and the straight-edged shadow on the wall should be gone or turned into the chain's pattern).

## 0.6.51o (test build)
- Measurement only, nothing changes on screen. For each draw of the object itself under the flashlight (the pass after the mask: blend destination alpha x source + one x destination) the build keeps the texture of stage 0 (format, size, mip levels) and the alpha test (on or off, function, reference), by the same geometry numbers the mask draw has.
- The F9 dump (0.6.51n) now ends each line with that texture and alpha test, so the draw that makes a rectangular shadow can be matched with its texture. Why: SurrealEd shows the chain-link texture `4_08c0` as DXT1 with 1 alpha bit (cutout), 128x128, 8,240 bytes in the .tdu (one level, if the header is 48 bytes), and its material has blend mode `alpha`; the mask pass never alpha-tests (45 of 45 mask draws in the log have alpha test off) and the depth pass reads no texture, so such an object is a full panel in the map.
- A line every 300 frames counts the game's own draws under the flashlight, those with alpha test on, and those without a texture in stage 0.

## 0.6.51n (test build)
- **The 0.6.51m lead was probably wrong.** In the log of that test the 23-vertex, 32-primitive draw is in frames of every scene (2 to 4 per frame), and the stair scene has two pill bottles (an octagonal prism is 32 triangles). No list of any frame holds a draw of 12 primitives, so no plain box is being drawn. The ShadowMapSkipVertices test itself was not run (the log has no such line).
- New: `[Debug] ShadowMapDumpKey` (default 120 = F9). Pressing it lists every draw of the next frame: index, kind, vertices, primitives, what became of it (d drawn, o another camera, b blended, s skipped) and where the object's origin is on the screen (fraction from the left and from the top, and its depth). The frame number is the one in the squares under the corner view, so a screenshot taken at that moment matches the list.
- New: `[Debug] ShadowMapSkipDraws=3,17` leaves out the draws with those indexes (counting from 0 in the frame) of the depth map. Valid only while standing still in one place.

## 0.6.51m (test build)

- Result of 0.6.51l in the game (Ties That Bind): the shadows of the iron gate's bars fall on the wall behind it, but a rectangular shadow nothing in the scene explains falls there too, and the depth map in the corner shows a box in the cell that the picture does not. The same box shows in the stair scene. A draw with a few vertices (23 in frames 1103 and 1703, 28 in frame 2003) is the lead; the gate, `82_18a0`, is opaque (DXT1), so the bars are not an alpha problem.
- Measurement: `[Debug] ShadowMapSkipVertices=23,28` (a list of vertex counts) leaves the draws with those vertex counts out of the depth map. If the box and the rectangular shadow go, that is the draw. The map's line in the log now also gives each entry's primitive count, as `mask 1x23(8p)`, and how many draws the list has left out.
- The log of 0.6.51l prints a `[Debug] MaskShadowView=` line only when it is not 0, so a log without it ran with 0.

## 0.6.51l (test build)

- Result of 0.6.51k in the game (Ties That Bind): the shader was taken (2 x 2 texels, ps_2_x, 226 dwords), 107 of 107 projected vertex shaders got the position and normal variant, 73371 of 73646 mask draws read the depth map (the rest had no map yet), 0 draws kept out for another camera. The player's report: it does not seem to work. Measured on the side: in 40 to 60% of the lookups of a frame the camera of the frame is not known yet, so they use the current pose (the map lags by the flashlight's motion between frames).
- Measurement: `[Debug] MaskShadowView=1` replaces the cone's mask by the shadow alone (every piece of the world the flashlight reaches is lit where the depth map says light gets to it, whatever the cone), `=2` by the shadow upside down (only what is in shadow is lit). It shows what the shadow test decides, free of the cone, the other lights and the game's shading: all lit = the test never says shadow; all dark (mode 1) = it always does; the shapes of the casters on the ground and walls = it works and something else hides it. 0 = normal.

## 0.6.51k (test build)

- Step 2 of the flashlight's shadow in Ties That Bind: the shadow on the WORLD. The game writes the cone's mask (alpha only, texture alpha * vertex alpha, then squared by the blend) and the lit passes read it back through the destination alpha. The mask draws now read the depth map the previous frame finished and multiply their alpha by how much of the flashlight reaches the pixel (`Tools/Shaders/MaskShadow.psh`, ps_2_0, one read; `MaskShadowSoft.psh`, ps_2_x, 2 x 2 texels with a bilinear weight, used where the flashlight's own shader is filtered). A shadowed pixel gets no flashlight from the passes that follow.
- The mask's projected-light vertex shader is made a second time with `mov oT1.xyz, v0` and `mov oT2.xyz, v3` (position and normal, for the pixel shader); the draw uses it, and the game's shader is put back after the draw. Draws without a map (first frame, camera cut) stay as the game made them. `[AdvancedVideo] iFlashlightWorldShadow=1` (TTB ini, default 1; needs `iFlashlightDynamicShadow=1`) switches it; 0 leaves the world as the game draws it.
- The world's pose for the lag compensation (the map is last frame's): the mask draws' (static pieces) when there are any, not a character's, and the camera for it only from a draw of the same kind within a unit of that pose (`NoteCamera`); in The Suffering nothing changes.
- The bias (`iShadowBias`) was in the units of The Suffering (4096 to the metre) and Ties That Bind's unit is a metre (the cone's reach is 15): 100 meant 100 metres there, so nothing was ever in shadow, characters included. Now, once a mask draw has been seen, the number is divided by 4096: 100 is 2.4 cm, as in The Suffering. `iShadowSlope` is in texels and did not change.
- What to look at: shadows of the player, the pillars and the fence on the ground and the walls; stripes or speckle on the ground (the ground is occluder and receiver: raise `iShadowBias` to 200 to 400 or `iShadowSlope`); shadows detached from their casters (lower them). The log line of the projected shaders every 300 frames says how many mask draws read the map and how many went without one.

## 0.6.51j (test build)

- Result of 0.6.51i in the game (Ties That Bind, `iShadowMap=3`, `iFlashlightDynamicShadow=1`): the characters are now in the map together with the world in every printed frame (guards and the Slayers with their blades, the player's shadow), and the apex move works: the spot draws' flashlight lands within 0.04 of the mask's on the screen, 0.00 to 0.03 units from the apex for most draws, "another camera" draws 0 to 3 per frame.
- Measured: the player's weapon (`61_00a0`, 694 vertices, 698 faces, 8 bones, from SurrealEd) is in no frame's list of what the map was given (spot draws of 1773, 1673, 1688, 1737 vertices and small ones of 327, 330, 445; none of 694). "Skinned left out" is 0, so it is not a spot shader refused for its transform: the weapon is drawn by a shader without the spot block.
- Measurement: `[Debug] TraceVertices=694` (any count; matches the vertices of an indexed draw or the primitives of any draw) logs, once per distinct way of drawing (up to 40), the kind of vertex shader the weapon is drawn with, its pointer, and its blending, colour write and depth write. Nothing else changes. Needs a moment in the game with the weapon drawn (third person, flashlight on).

## 0.6.51i (test build)

- The 0.6.51h log (the build that only measured) showed, for the flashlight's spot draws, directions equal to 0.00 degrees and the cone's apex 3.54 to 3.57 units AHEAD of the spot block's light, all of it along the beam. The spot block's light is pulled back; the cone's edges converge at the apex.
- The map and the lookups now use the apex for the spot draws too: the distance is learned from the draws (apex in clip space, inverse of the draw's c0 to c3, only against this frame's mask draws) and the spot light is moved that far along its beam. It applies only once a mask draw was seen in the last 120 frames, so The Suffering is untouched. World and characters are then seen from one point.
- Spot draw log lines end with the cone's apex in the draw's space and its distance from the light used: now about 0, and the on-screen place of the two classes should agree.
- Measurement: a line per summary frame lists what the map was given by kind and size ("spot 3x1773 mask 10x1160 ..."), to tell the weapons' draws (reported again as not following the characters) from the rest by vertex count.

## 0.6.51h (test build)

- The 0.6.51g log showed why the map held the world in some frames and the characters in others: the game's flashlight lands at one place on the screen for the cone's mask draws (near the player) and at another for the characters' spot blocks. The "another camera" reference is now kept per class (spot blocks / mask draws); pose tally and the lookup's camera stay with the spot blocks.
- Measurement: spot draw log lines end with where the cone's apex is in that draw's object space (exact: inverse of the draw's c0 to c3 times the apex in clip space) and how far that is from the spot block's light.

## 0.6.51g (test build)

- Measurement for `iShadowMap=3` in Ties That Bind: the draw lines of the shadow map say whether a draw is the cone's mask or a spot block (a character), where its flashlight lands on the screen and where the reference is; the frame line says how many mask draws there were and how many were kept out for another camera. In 0.6.51f the map held the world in some frames and only the characters in others, which looks like the two kinds of draw disagreeing about where the flashlight is. Log only.

## 0.6.51f (test build)

- Ties That Bind, `iShadowMap=3`: the cone's mask draws really enter the depth map now. In 0.6.51e they were recorded but then left out, because the map keeps out every draw the game blends (glass, smoke, light shafts) and the mask is drawn with blending on. A draw recorded as the cone's mask is an occluder whatever the game's blending says.
- The world takes the flashlight's reach from the spot block of the characters (15 units, fall-off 0.00444445) instead of the mask's own fade (10 units, 0.01): the map holds one depth range, and the two disagreed.

## 0.6.51e (test build)

- Ties That Bind, `iShadowMap=3`: the flashlight's depth map now also gets the world. The game lights the world with the flashlight in two passes over the same pieces: one writes the cone's mask into the frame buffer's alpha channel (a projected-light vertex shader, colour write alpha only), the other adds the lit piece scaled by that alpha. Every mask draw is now drawn into the depth map as well; the flashlight's pose in its object space comes from the projection rows the game sets (c4, c5, c6, c55). Nothing in the picture changes yet: the world does not look the map up. Look at the corner view: it should show floor, walls and fence, not only the characters.
- The log has a line every 300 frames (from frame 600) with the projected-light shaders seen and the mask draws given to the map, and the draw lines of the shadow map now also say the fall-off.

## 0.6.51d (test build)

- `iDrawSurvey` also groups the draws by their blend factors, the colour channels they write and whether they write depth. Measurement from `iPixelDump` in Ties That Bind: the projected-light draws (the cone's texture, 128x128, clamped) write the alpha channel only; this tells which draws read that alpha back. Log only.

## 0.6.51c (test build)

- The lines `[drawskip]` now carry the local time (hours, minutes, seconds, milliseconds), so a screenshot (its file name has the time) can be matched to the groups that were left out when it was taken.
- `iDrawSurvey` also lists the textures that six or more draws of a group have bound at the same stage (address, size, format, usage, addressing mode), to find a texture that carries the flashlight's cone. Log only.

## 0.6.51b (test build)

- New `[Debug] iDrawSkip=1`: Ctrl+Shift+1 to 6 leave out, one group each, the draws of a vertex shader with a spot block, with lights but no spot, or another vertex shader (each without and with blending); pressed again, the group is drawn again. The log writes every change. It is for finding which group puts the flashlight on the level in Ties That Bind. Debugging only.
- The survey of 0.6.51a calls the group of vertex shaders with lights and no spot by that name (it said "directional lights only", which was wrong: those shaders can have point lights too).

## 0.6.51a (test build)

- New `[Debug] iDrawSurvey=1` (with `iFlashlightPerPixel=1`): for one frame in 300, from frame 600, the log lists the draws of the frame in groups (vertex shader with a spot block, with directional lights only, another vertex shader or the fixed pipeline with its spot lights; static or dynamic vertex buffer; game pixel shader; blending; projected or generated texture coordinates; draws and primitives of each group). It is for Ties That Bind, where the flashlight's shadow map holds only characters: the log of 0.6.50 shows every flashlight draw the pixel path sees is a character, so the ground and the fence are lit by the flashlight some other way. Log only, nothing is drawn differently.

## 0.6.50

- Ties That Bind: `[AdvancedVideo] iObjectsReceiveShadows=1` works. A shadow now also falls over the objects the level did not mark to receive it, so the shadow of a character crosses the bars of a cell instead of stopping at them.
- Ties That Bind: soft shadows (`fSoftShadows`) and the larger shadow resolutions (`iDynamicShadowsResolution`, with its depth buffer) work. The game's shadow textures are found the same way as in The Suffering.
- Ties That Bind: an object that reaches the draw with no model is skipped instead of crashing the game at `SufferingTTB.exe+0x96C1A`. It was met after shooting an enemy near a cabinet with `iObjectsReceiveShadows=1`. Each skipped object is written to the log with its class, flags and position. Why the object has no model is not known yet.
- The crash log now shows the class and the first bytes of the objects `ESI` and `EBX` point to.
- The depth buffer step of the shadows asks the Direct3D device which depth buffer is current, in both games (The Suffering read it from a renderer field before). To be checked again in The Suffering.
- The test builds 0.6.50a to 0.6.50e below tell how each of these was reached.

## 0.6.50e (test build)

- The log line of an object skipped for having no model now also gives its position (`+0x44` and `+0xA8`), its parent (`+0xE8`) and the pointers at `+0xC4`, `+0x60` and `+0xD4`, to tell which object it is. Log only.

## 0.6.50d (test build)

- Ties That Bind: an object that reaches the draw with no model (`[object + 0x68]` = 0) is skipped instead of crashing the game at `SufferingTTB.exe+0x96C1A`. Seen when blood landed on a cabinet (0.6.50c crash log: class at `+0x1EB950`, flags `0x01A00230`). Each skipped object goes to the log with its class and flags. The cause of the missing model is not proven; `iObjectsReceiveShadows=1` is the suspect.

## 0.6.50c (test build)

- Crash log: for ESI and EBX, when they point to readable memory, the log now shows the object's class (its first dword, a vtable, with the module offset) and its first 0x80 bytes. Log only, no change of behaviour. It is meant to identify the kind of object behind the Ties That Bind crash at SufferingTTB.exe+0x96C1A.

## 0.6.50b (test build)

- Soft shadows (`fSoftShadows`) and the 2048 shadow's depth buffer in Ties That Bind: the render-to-texture hooks now have the game's addresses. Read in Ghidra: the shadow textures are made with flags `0x480001` there too (`FUN_004D9860` calls `FUN_0044E460(size, size, 0x20, 0x480001, 0)`), so the same test finds them. The renderer has two classes (vtables `0x5EE5D8` and `0x5EE970`) that share one begin (`0x49FDF0`, three arguments: texture, viewport margin, flag; ends in `RET 0xC`) and one end (`0x4A0090`, plain `RET`); both vtables are hooked. The first shadow pass is written to the log with its size, margin and depth flag.
- The depth buffer step now asks the device which depth buffer is current after the game's begin (The Suffering read it from a renderer field), makes one of the texture's size only when the current one is smaller, and puts the earlier one back after the game's end. The same code serves both games; The Suffering should behave as before (to be checked in play).
- Shadows are counted as 256 in the texture cache in Ties That Bind too (size function `0x44B5F0` in slot 4 of the texture class `0x5EAF48`, Direct3D texture at `+0x68`). Not shown to matter in this game yet: its texture manager is not read, so the log has no cache line.
- The log says when the game's begin answers something other than 0 (first 3 times) and when the return instructions or vtables are not the expected ones.

## 0.6.50a (test build)

- `[AdvancedVideo] iObjectsReceiveShadows` now works in Ties That Bind. Read in Ghidra: the loop of `FUN_004DB8F0` has the same three tests as the one of The Suffering (the object is not the caster, `[object+12]` bit 4, `[object+8]` bit `0x2000000`), all three jumping to the same place; the third one's `jz` (0x4DBDD4) is replaced by no-operations after its six bytes are checked. Not tried in the game yet.
- The log now says when the soft shadows or the shadow dump cannot be hooked because the render-to-texture addresses of the game have not been read yet (Ties That Bind): "Render-to-texture hooks ...: not available in this game yet". Before, `fSoftShadows` was accepted and nothing was said.

## 0.6.49

- Per-pixel lighting of the scene (The Suffering): with `[AdvancedVideo] iFlashlightPerPixel=1`, `iLightsPerPixel=1` (off by default) also draws the game's directional, point and one-sided lights, and those that come with the flashlight, at every pixel instead of every vertex. The baked light of the level stays per vertex, and the sum is capped exactly as the game caps it. Draws the pixel shader cannot reproduce keep the game's own light.
- The flashlight's cone near a wall: `[AdvancedVideo] iFlashlightCone=1` (off by default) narrows or widens the cone by the distance to the first surface straight ahead (`fFlashlightConeNear`, `fFlashlightConeFar`, as fractions of the flashlight's reach, and `fFlashlightConeNearWidth`, 0.05 to 4). Seen working in the game. Known limits: the map is last frame's, a character in front of the flashlight counts as a wall, and in first person the flashlight's own weapon is lit and casts a shadow.
- The flashlight's shadow edge moves to `[AdvancedVideo]`: `iFlashlightShadowFilter` (it was `[Debug] iShadowFilter`).
- Every compatibility with an older `.ini` is gone: a setting is read only from the section and the name (with its type letter) that the shipped `RiotFix.ini` uses. Replace an older `.ini` with the new one.
- `[AdvancedVideo] sSSAA` is now `sMSAA` (it is multisampling).
- The shipped `.ini` files have the field of view at the game's own values (`fTPFOV=0`, `fFPFOV=0`).
- The test builds 0.6.48a to 0.6.48t below tell how each of these was reached.

## 0.6.48t (test build)

- `[Debug] fFlashlightConeNear` and `fFlashlightConeFar` are now fractions of the flashlight's reach (defaults 0.05 and 0.30) instead of game units, which are tens of thousands for a room. Tested in the game with a width of 0.2 at every distance: the cone narrowed, so the depth map's centre texel does reach the shader.

## 0.6.48s (test build)

- All compatibility with older `.ini` files is gone: a setting is read only from the section and the name (with its type letter) that the current `RiotFix.ini` uses. The old names and places, the names without the letter, `[Display]` for the `[Shader]` settings are no longer looked at, and the log no longer has the `Ini: ... old name / old place` lines. An `.ini` from an earlier version must be replaced by the new one.
- `[AdvancedVideo] sSSAA` is now `sMSAA` (multisampling is what it does); the log lines of the module say MSAA.

## 0.6.48r (test build)

- `[Debug] fFlashlightConeMinWidth` is now `fFlashlightConeNearWidth` (default 1.5) and goes up to 4: below 1 the cone closes near a wall, above 1 it opens. With the angle fixed, the lit patch on a wall already shrinks as the flashlight comes closer; opening the cone keeps it from becoming a point.

## 0.6.48q (test build)

- Fixed (0.6.48o and 0.6.48p): 33 vertex shaders with a spot and other lights were never given the lights per pixel, and the log did not say so. The log of 0.6.48p showed the variant vertex shaders made and the pixel shaders "not"; the cause was the table of pixel shaders for these lists, which held 64 and filled up (there are more than 64 lists, and the ones with three or more one-sided lights came last). It holds 512 now, and says so once if it ever fills.
- New `[Debug] iFlashlightConeWall` (with `iFlashlightPerPixel=1` and `iFlashlightDynamicShadow=1`): the flashlight's cone closes when a wall is near. The centre texel of the depth map (the map is seen along the flashlight's axis) gives the distance to the first surface straight ahead; the cone's `1 / radial^2` is multiplied by the square of a width that goes from 1 (at `fFlashlightConeFar` units or more) to `fFlashlightConeMinWidth` (at `fFlashlightConeNear` or less), linearly in between. Seven instructions and one read of the map more. The flashlight shaders become ps_2_x. Where there is no map the cone is the game's. To be tuned in the game: the units, and whether a character in front of the flashlight closes it (it casts a shadow, so it is in the map). The constants of the lights beside the spot moved to c16 and up, so a shader with a spot takes at most 7 other lights (the rest keep the vertex light).

## 0.6.48p (test build)

- Only the log changed. In the last log of 0.6.48o with `iDirectionalPerPixel=1`, 279 vertex shaders with a spot and other lights got the lights per pixel (13048 flashlight draws) and 33 did not, and the log named none of them (it only wrote the first 8 lines). Now every one that is not made is logged with its list of lights, gates, instructions, dwords and Direct3D's answer.

## 0.6.48o (test build)

- Per-pixel lighting, fourth step (`iDirectionalPerPixel=1`, with `iFlashlightPerPixel=1`): the vertex shaders the game uses when the flashlight is on, a spot (S) together with directional, point and one-sided point lights (`DS`, `DPS`, `DPGS`, `PPGS`, `DDPGS`...), now get all their lights per pixel, not only the flashlight. Before, those draws had the flashlight per pixel but the other lights still per vertex, so a wall lamp's light changed from soft to hard when the flashlight went on (the on/off screenshots of the last log). The vertex shader's second copy sends every light out of the vertex colour (the spot's and the others' mad write r11), the normal in oT2, the position in oT1 and the gates of the one-sided lights in oT3/oD1; the flashlight's pixel shader (plain, smooth or soft, as `iFlashlightShadowFilter` chose) gets the lights put in right after its `add r5, r5, v0`, each added to the colour before its own ceiling (`c82`), which is the same result as one ceiling over the sum. The pieces are made when the game makes the vertex shader (`RiotLightShaderFragment`, checked token by token against `Tools/AssemblePixelShader.py` on `PPGG`; the splice into the three flashlight shaders was walked instruction by instruction). The flashlight shader becomes ps_2_x (the lights need more instructions). Up to 9 lights besides the spot (the flashlight shader's c0 to c13 leave 18 constants); a shader that does not fit, or a draw whose stages the pixel shader cannot reproduce, keeps the game's vertex light as before. The `[pixellight]` summary has a new line with the number of these shaders and draws. Checked on shader #103 of the logs (order DP + spot): both mads and the spot's write r11 and the two outputs come last.

## 0.6.48n (test build)
- Fixed (0.6.48l, seen in two screenshots of the same room with the flashlight off and on, and with `iDirectionalPerPixel=0`): the light of a ceiling lamp ended in a hard, straight edge on the wall. Those lights are the "G" ones (a point light that only lights one side of a plane, the game's `sge`). The game makes that gate for each vertex (0 or 1) and the triangle blends it, so the light fades out over the triangle; 0.6.48l worked it out for each pixel, which is a hard edge. Now the variant vertex shader writes each gate right after its `sge` (`mov oT3.c, r6.w` for the first four, `mov oD1.c, r6.w` for the next four) and the pixel shader multiplies the light by it (`t3.xyzw`, `v1.xyzw`), so the edge is the game's again. The gate times the light is blended in the game and the gate alone here, so the two differ a little inside a triangle; both are soft. Checked on shader #28 of the last log (order PPGG): each `mov` lands right after its `sge`, and the pixel shaders of 10 lists (up to 7 gates) assemble to the same tokens as `Tools/AssemblePixelShader.py`. Each gate costs one more instruction in the vertex shader: a shader without room for them keeps the vertex light.
- Stage 0 colour or alpha with `CURRENT` as the second argument is taken as the diffuse (in stage 0 that is what CURRENT is): about 1300 draws of the last log that were left to the vertex light.

## 0.6.48m (test build)
- Fixed (0.6.48l): the cache of pixel shaders for lists of lights held 96 and the log showed exactly 96 made, so 57 vertex shaders whose list came after that went without one ("variants refused" was this, not Direct3D); it holds 512 now.
- The biggest group of draws left to the vertex light in 0.6.48l's log (13464 in 3600 frames) had stage 0 colour = texture * diffuse (reproduced) and alpha = texture * the texture factor's alpha. The light shaders now take that: the draw reads `D3DRS_TEXTUREFACTOR` and the shader multiplies the alpha by its alpha (`c(B+2).z`, 1 when the stages do not use it). The flashlight's shader does not do it yet, so for it these draws still fall back. The `[pixellight]` summary counts these draws.
- Read from the same log, as a fact about the stages and a deduction about the picture: the other two groups (7621 and 4567 draws) have stage 0 colour = texture * texture factor, so the vertex colour (and every light in it) is not used by the game's own pipeline for them; leaving them to the vertex light changes nothing.

## 0.6.48l (test build)
- Per-pixel lighting, third step (`iDirectionalPerPixel=1`): the point lights lit on one side of a plane only ('G', a plane in `c83` and the light's `w` of the second register, the game's own `sge`) are done too, so every vertex shader whose lights are D, P and G ones (up to 3 D, then up to 8 P or G) gets the pixel shader. The pixel shaders are no longer a fixed set of files: `Source/RiotLightShader.c` writes the text for each list of lights (ps_2_x) and assembles it when the game makes the vertex shader (cached by list; at most 96 lists). The assembler's output was compared with `Tools/AssemblePixelShader.py` on 13 lists, DWORD by DWORD, and was the same. `Tools/MakeDirectionalLight.py`, `Tools/Shaders/DirectionalLight*.psh` and `PointLightsD*.psh` are gone (delete them from your folder). The constants moved to one layout for all lists (documented in `RiotLightShader.h`); the shader of 1 to 3 directional lights is now ps_2_x too.
- New `[Debug] iLightDebug` (with `iDirectionalPerPixel=1`): 1 = only the vertex colour (the baked light of the `.ldu`; the lights drawn per pixel are black), 2 = only the lights drawn per pixel (the vertex colour dropped), to see which of the two makes a thing such as the star-shaped glow around a wall lamp.
- Measurement: the `[pixellight]` summaries now list every distinct way the pixel stages kept a draw from getting a pixel shader (who, why, the stage 0 and stage 1 operations and arguments, how many draws), instead of the first eight draws.

## 0.6.48k (test build; 0.6.48j)
- Fixed (0.6.48j only): the shaders with only directional lights got their scale, ceiling and alpha constants after the lights instead of at c6, c7, c8 where `DirectionalLight1..3.psh` read them, so with 1 or 2 lights they read the previous draw's constants: doors and other models came out white or black, depending on the order of the draws (so on the camera). Found by `iDirectionalPerPixel=0` making it go away.

## 0.6.48j (test build)
- Per-pixel lighting, second step: `iDirectionalPerPixel=1` now also takes the vertex shaders whose lights are directional (up to 3) and point lights (up to 8) together, in the game's order (D then P; 'P' is the lamps). Their variant leaves all the lights out of the vertex colour and sends the position in oT2 as well as the normal in oT1; 32 pixel shaders (ps_2_x, `Tools/MakeDirectionalLight.py` writes `PointLightsD<d>P<p>.psh`) add each light per pixel with the game's own formulas (read from the bytecode: `min(range / d^2, 2) * max(N.L, 0) * colour` for a point light), under the same ceiling (`c82`) as before; since all the lights are moved together the result matches the game's wherever the interpolation does. Shaders with a one-sided point light (G) or a spot (S) are not done yet and keep the vertex light.
- Seen in 0.6.48i's tests: with `iFlashlightDynamicShadow=1` an opening door can darken everything behind it (the depth map is the last frame's); with 0 it is normal. Not fixed yet.

## 0.6.48i (test build; 0.6.48h)
- First step of the per-pixel lighting of the whole scene: `[Debug] iDirectionalPerPixel=1` (off by default, The Suffering, needs `iFlashlightPerPixel=1`). The vertex shaders whose only lights are 1 to 3 directional ones get a second copy without those lights (the normal goes out in oT1 instead), and a draw whose pixel stages are the ones the pixel shader reproduces (the same test as the flashlight's) is drawn with that copy and a pixel shader of RiotFix's own (`Tools/MakeDirectionalLight.py` writes it, three sizes) that adds each light per pixel: `max(N.L, 0)` times the light's colour, half scale, then the same ceiling (`c82`) and the same texture and second-stage gain as the game. Draws it cannot reproduce keep the game's shader and its light, so no draw loses its light. Where the vertex colour already passes `c82` the result is the same as the game's; the difference is a smoother light on coarse surfaces. The `[pixellight]` summaries at frames 600, 1800 and 3600 count the shaders, the draws and the draws left to the vertex light.
- (0.6.48i: the first test showed Direct3D refusing the pixel shaders, a `mad` that read two different constants; fixed.)
- Also: a vertex shader made at the address of an old one of ours no longer inherits the old one's entry.

## 0.6.48g (test build)
- Measurement only. The bytecode 0.6.48f wrote shows that the "fourth kind of light block" is a point light with a gate: it also multiplies its attenuation by `sge(dot(c83.xyz * c(K+1).w, cK - v0), 0)`, so it lights only one side of a plane (a weight of 0 in w leaves it ungated). The classifier now looks far enough ahead to see the colour's `mad` of these (it stopped 10 instructions short) and lists them as `G`. Checked offline against the 60 shaders in 0.6.48f's log: all recognised, none left over.

## 0.6.48f (test build)
- Measurement only. 0.6.48e's log shows 614 of 1020 vertex shaders reading c8..c29 outside the directional, point and spot blocks (always in pairs of registers, e.g. `D` plus c10 and c11), so a fourth kind of light block exists. The first 8 such shaders of 80 instructions or fewer are now written out as bytecode (`[shader]` lines, the format of `iShaderDump`), to be read offline.

## 0.6.48e (test build)
- Measurement only, nothing changes on screen. With `[AdvancedVideo] iFlashlightPerPixel=1` (or `[Debug] iSpotRewriteTest=1`), every vertex shader the game makes is also checked for the light blocks the game's own shaders are built from (directional, point and spot, in that order, in consecutive registers from c8), and the frame 600, 1800 and 3600 summaries of `[pixellight]` list how many shaders have each combination (`DPPS`, `PS`, `S`...), what their base is (vertex colour or the ambient c80), and which shaders read c8..c29 for anything the patterns do not recognise (the first 12 are named). It is the catalogue `iShaderDump=2` was to give, for all of the 1020 shaders instead of a sample, and it needs no `iPixelDump`. Checked offline against the 12 shaders dumped in 0.6.48d's log: all recognised, none left over.

## 0.6.48d (test build)
- The ini files now ship with the best picture switched on, except multisampling (`sSSAA` stays 0): `iFlashlightPerPixel=1` and `iFlashlightDynamicShadow=1` (The Suffering), `iDynamicShadowsResolution=2048`, `fSoftShadows=2` with `iSoftShadowsSamples=15`, `iObjectsReceiveShadows=1`, `fShadowRenderDistance=2.0`, `iShadowCasters=3`, `fLODRenderDistance=0` (always the full mesh) and, in The Suffering, `fCullingRenderDistance=2.0`. `iRenderAllPortals` stays off (never tested) and `fShadowsMinAngle` stays 45 (the original).
- Measurement only, for the per-pixel lighting work: `[Debug] iShaderDump=2` also writes the 8 busiest vertex shaders not yet written after each `iPixelDump` window (40 at most), so shaders lit only by directional and point lights are in the log, and the `[pixel]` summary now counts fixed-function lighting (draws without a vertex shader, how many have `D3DRS_LIGHTING` on, `SetLight` and `LightEnable` calls; the first 12 `SetLight` calls are written out). Needs `iPixelDump=1`.

## 0.6.48c (test build)
- The flashlight's dynamic shadow moves from `[Debug]` to `[AdvancedVideo]`: `iShadowLookup` is now `iFlashlightDynamicShadow` (0 = off, 1 = on, The Suffering with `iFlashlightPerPixel=1`), and `iShadowBias` and `iShadowSlope` move with it, keeping their names. `iShadowMap` (the depth map's test views) and `iShadowFilter` stay in `[Debug]`. An `.ini` that still has them in `[Debug]` keeps working (the log says where they live now).

## 0.6.48b (test build)
- 0.6.48a's log (The Suffering) shows the reorganised `.ini` read without a single old-name line, and the game closed normally. Two small corrections: the messages that report an invalid value or an unavailable option now use the new names (`AdvancedVideo.ObjectsReceiveShadows`, `Video.RefreshRate` and so on; some still said `Shadows.ReceiveAll`, `Display.RefreshRate`), and the `[pixel]` summary of `[Debug] iPixelDump` no longer counts the spot-light draws as "projected-light" draws (it printed the same number as the draws after a write of c30, while 0 of 1016 vertex shaders were projected-light ones).

## 0.6.48a (test build)
- The `RiotFix.ini` is reorganised into sections that follow what a player looks for, and a number of options have new names. The sections are now `[General]`, `[Video]`, `[AdvancedVideo]`, `[Shader]`, `[Fog]`, `[Interface]`, `[Audio]`, `[Modding]`, `[Controller]` and `[Debug]`; `[Shadows]`, `[LOD]`, `[Draw]`, `[Graphics]`, `[Memory]`, `[System]`, `[Display]`, `[Widescreen]`, `[Window]`, `[Map]`, `[Timing]`, `[Accessibility]`, `[Textures]`, `[Models]` and `[Buttons]` are gone as sections.
- An `.ini` written for an earlier version keeps working: every setting is also read from the place and the name it had, and the log says once, per setting, where it lives now (`Ini: [Window] iBorderless is read from its old place; ...`). Nothing needs to be changed by hand.
- Renamed: `iShadowResolution` is `iDynamicShadowsResolution`, `fMinAngle` `fShadowsMinAngle`, `fDistanceScale` of `[LOD]` `fLODRenderDistance`, `fCullDistanceMultiplier` `fCullingRenderDistance`, `iOpenAllPortals` `iRenderAllPortals`, `sAntiAliasing` `sSSAA`, `iEnable` of `[Widescreen]` `iWidescreen`, `fThirdPersonFieldOfView` / `fFirstPersonFieldOfView` `fTPFOV` / `fFPFOV`, `iHud` `iOriginalHUDPos`, `iCutsceneBars` `iCinematicBlackBars`, `fArchiveScale` `fDocumentsScale`, `fZoomMax` `fDocumentsZoom`, `iConfineCursor` `iConfineCursorToScreen`, `iOutline` `iFontOutline`, `fOutlineSize` `fFontThickness`, `iGlyphs` `iControllerIcons`, `iIconOffset` `iControllerIconOffset`, `fModel` and the other cache budgets `fModelBudget` and so on, `iLogUsage` `iLogBudgetUse`, `iFlipRows` `iFlipTextures`.
- One mod loader switch, `[Modding] iModLoader`, now covers textures and models (it was `[Textures] iLooseFiles` and `[Models] iLooseFiles`), and one log switch, `iLogLoadedFiles`, writes down both (it was the two `iLogLoads`). `iDumpChunks` moved to `[Debug]`. `iShowVersion` is in `[General]`, with the other start-up options; the window options and the frame limit are in `[Video]`.
- `RiotFix.PIH.ini` no longer switches the texture log on: with the single switch it would also write every model chunk (thousands of lines). Turn on `[Modding] iLogLoadedFiles` when a log is wanted.

## 0.6.48
- Models from the mods folder (The Suffering): a chunk of a model the game reads is replaced by a file, `mods\FX\3_00fb\0203.bin` (the layout the editor's "export bin" writes) or `3_00fb.0203.bin`; `[Models] iLooseFiles=1`. Played with the FX models 3_00FB and 3_00FC. `[Models] iLogLoads` and `iDumpChunks` write what the game reads. See Docs/Models.md. Nothing in the game's files is changed.

## 0.6.47b (test build)
- 0.6.47a's log (The Suffering): the stream a model reader gets is the texture reader's class and holds exactly the chunk's payload, the same bytes the editor's "export bin" writes (sizes and first bytes of 3_00FB and 3_00FC match). So `[Models] iLooseFiles=1` (default) now gives a reader a file from the mods folder instead of the game's chunk: `mods\FX\3_00fb\0203.bin` (the editor's layout) or `3_00fb.0203.bin` in any folder. The chunk 0216 of an export is not read by the game and is ignored (the log says so). A vertex chunk whose size is not 2 + 16 per vertex is refused. Without `[Models]` in the ini the log now says that nothing was asked for.

## 0.6.47a (test build)
- Groundwork for loading models from the mods folder (The Suffering only, nothing is replaced yet): `[Models] iLogLoads=1` writes every model chunk the game reads to RiotFix.log (model id, package, chunk type, size, first bytes) and `iDumpChunks=1` writes the bytes each model reader is given to `RiotFix.Models\<package>_<resource>.<chunk>.bin` next to the log, to compare with the raw files taken out of the .mdu. The log also says which class the reader's stream is (the texture reader's is 0x590FC0). The hooks go through the registration function (0x483xxx, reached from the vtable slots 0x5917E8, 0x5919E8, 0x591C50), after checking every instruction; if anything differs nothing is written.

## 0.6.47
- The soft edge of the flashlight's shadow, proven in play: `[Debug] iShadowFilter` (default 2, with `iShadowLookup=1`): 1 = 2 x 2 texels (smooth), 2 = 4 x 4 texels (soft, a box three texels wide), 0 = the old staircase. It is filtered in the pixel shader, because the depth map is R32F and cannot be filtered by the sampler; a card that refuses the filtered shader keeps the plain one and the log says so. Found on the way: an instruction of these shaders may read only one constant register (Docs/Graphics.md).

## 0.6.46c (test build)
- 0.6.46b's log: the device takes ps_2_x (pixel shader 3.0, 512 instruction slots, 32 temporaries) and refuses the filtered shader at its instruction 45, `mad r1.xy, r3, c13.z, -c10.x`, the first of the kernel: two different constant registers in one instruction. The plain shader's one `mad` with two constants reads the same register twice and is accepted. The kernel's 0.5 now comes through a register (one more instruction), and no instruction of the three shaders reads two constant registers (checked by a script over the .psh files). That this is the whole refusal is not known: a later instruction could be refused next, and the log will name it.

## 0.6.46b (test build)
- 0.6.46a's test: Direct3D refused the smooth shadow shader (`CreatePixelShader` answered 0x8876086C, INVALIDCALL), so the plain shadow stayed. Two changes: the 2 x 2 shader read the last two components of its row of results without having written them (now zeroed first; whether that was the refusal is not known), and when a filtered shader is refused the log now gives the device's pixel shader version and ps_2_x limits (instruction slots, temporaries) and names the first instruction Direct3D refuses, as it already did for the plain one.

## 0.6.46a (test build)
- The 0.6.45 test builds are proven in play and number 0.6.46: the flashlight's dynamic shadow without the one-frame glitch (the x87 precision of the game's thread, 0.6.45m), the diagnostics taken out (n), type letters in the .ini (o), no `<No Mapping>` in hints without a pad and `iAimAssist=0` keeping the aim assist off (p), the shadow settings renamed (q).
- New `[Debug] iShadowFilter` (with `iShadowLookup=1`): the edge of the flashlight's shadow was a staircase of the depth map's texels (one read, point sampling). 1 = smooth: 2 x 2 texels weighted by how much of each the pixel covers (an edge one texel wide); 2 = soft: 4 x 4 texels, a box three texels wide. The depth map is R32F, which the sampler cannot filter, so it is done in the pixel shader (`Tools/Shaders/SpotLightSmooth.psh` and `SpotLightSoft.psh`, generated from `SpotLight.psh` by `Tools/MakeSoftSpotLight.py`; they are ps_2_x, more than ps_2_0's 64 instructions). Where Direct3D refuses the shader the log says so and the plain shadow stays. The weights were checked outside the game against a step edge (a 50% shade exactly on the edge, a ramp one texel wide for smooth and three for soft). Off (0) by default until it has been seen in play.

## 0.6.45q (test build)
- Aim assist: `iAimAssist=0` confirmed in play (0.6.45p).
- Five `[Shadows]` settings renamed in `RiotFix.ini`: `iResolution` -> `iShadowResolution`, `fSoftness` -> `fSoftShadows`, `iSoftTaps` -> `iSoftShadowsSamples`, `iReceiveAll` -> `iObjectsReceiveShadows`, `iCasters` -> `iShadowCasters`, and the shadow's `fDistanceScale` -> `fShadowRenderDistance` (`[LOD] fDistanceScale` keeps its name). The old names still work, with or without the letter, and the log says which name to use.

## 0.6.45p (test build)
- Hints no longer read `Use <No Mapping>, Mouse4, Enter or E` when no controller is connected (or `[Sdl] Enable=0`, or SDL3.dll is missing): the pad's bindings are in the table either way, and the hint listed them with no icon to draw. The hint's device guard now lets the pad's buttons through only while a pad is open and leaves them out otherwise, switching by itself when one is connected (the log says "hints leave out / name the pad's buttons now"). The Suffering and Ties That Bind.
- `[Controller] iAimAssist=0` now keeps the targeting bit off instead of leaving the word alone: if the game, or anything else, has it on, the bit is cleared and the log says so (`the targeting bit (0x40) was on without RiotFix and is now off`). The log also says `Aim assist ... off` and the value of the flags word at load. Whether this is what makes the mouse assist that issue #3 reports is to be read from that log: if the line never appears and the assist is still there, it is not this bit.

## 0.6.45o (test build)
- Every setting in the .ini now starts with one lower-case letter for its type: `f` a number with a decimal point (`fDistanceScale`), `i` a whole number or a switch (`iCullDistanceMultiplier`, `iEnable`), `s` text such as a list, a colour or a name (`sOutlineColor`). Only the .ini changes; the values and their meaning are the same.
- An .ini written before the letters keeps working: when a setting is not found with its letter, the name without it is read, and the log says once for each such setting which name to use now (`Ini: [Section] Name is read under its old name ...`).
- `RiotFix.ini`, `RiotFix.PIH.ini`, `RiotFix.TTB.ini` (made by `Scripts/GameInis.py`), README, LEIAME and Docs use the new names. `Scripts/CheckIniKeys.py` checks that every name in the three files is read by the code and with the letter the code reads it with.
- The shadow is as in 0.6.45n.

## 0.6.45n (test build)
- Clean-up of the diagnostics of 0.6.45f to 0.6.45l, the shadow itself is as in 0.6.45m: the `[frame]` and `[glitch?]` lines, the anomaly line, the axis/roll probe, the spread check and the per-frame far, pose and camera statistics are gone. Kept: the x87 precision raise (with its one log line), sampler 15 emptied at the end of a frame, the frame number stamped under the corner view (only with ShadowMap=3) and the periodic `[shadowmap]` summary.
- The x87 finding is written up in Docs/Graphics.md.

## 0.6.45m (test build)
- Fix attempt for the one-frame glitches of the flashlight shadow: the matrix work of the shadow (camera estimate, the matrix that reads the map, the pose of the flashlight) now runs with the x87 precision raised to 53 bits and put back afterwards. Direct3D 9 leaves the thread that creates the device in single precision (24-bit mantissa) unless the device asks for D3DCREATE_FPU_PRESERVE, and these matrices hold world coordinates around a million. The log says which precision was set when the first flashlight draw arrived (`x87 precision control ...`).
- Reason: the 0.6.45l log shows, for the worst draw of every glitch frame, a matrix bit for bit equal to the camera draw's, last frame's flashlight matrix alone putting the point 1 m ahead on the axis (x 0.000), and yet the transform to world (inverse of the camera matrix times the draw's matrix) differing from the identity by up to 2050 units. The same Invert and Multiply with the same numbers in full double precision, run outside the game, give 4e-6 (20000 perturbed copies: at worst 1.5e-5). That points to the arithmetic being done at a lower precision inside the game. This is a deduction; the new log line shows whether the precision really was 24 bits.

## 0.6.45l (test build)
- Diagnostic only, the shadow is unchanged. The `[glitch?]` line now says, for the worst draw: where the point 1 m ahead of its flashlight lands through last frame's flashlight matrix alone, how far the object-to-world transform (inverse(camera matrix) times the draw's matrix) is from the identity, whether the draw's matrix is bit-for-bit the camera draw's, and the world pose (with its up vector) the lookup actually used.
- Reason: in the 0.6.45k log the worst draw of the glitch frames (e.g. 406, 409, 410) is the draw the camera estimate came from, with the same matrix printed to 4 decimals, and still its point 1 m ahead lands 0.58 to 3.6 off the map's axis although its direction differs from last frame's pose by under 1 degree. Run through the same C functions (Invert, Multiply, BuildLight) with the logged numbers, that point lands at 0.0001. So the matrices or the pose the lookup really used differ from what the log shows, and the new fields tell which. (The "light lands at" value of 0.6.45k is meaningless: the light sits at the apex of the flashlight's view, where w is almost zero.)

## 0.6.45k (test build)
- Diagnostic only, the shadow is unchanged. The `[glitch?]` line of 0.6.45j is written only for a frame whose worst `axis x` is more than 0.25 above the frame before's (up to 300 frames), and carries the whole 4x4 matrix of the worst draw and of the camera draw, where the worst draw's own light lands in the map (should be the centre) and the pose of last frame that its lookup used.
- Reason: 0.6.45j spent its 60 lines in the first seconds after the level loaded (frames 489 to 560, 28 of 83 draws over the limit while the pose stood still), so the glitch frames of the video (stamps 3404, 4518...) were not listed. In them the `[frame]` line shows `axis x` of 0.41 and 0.67 against 0.03 to 0.12 around, with the world pose moved 3 to 9 units and 0 degrees. In the early frames even lookup #0, the draw the camera estimate came from, was 0.38 to 0.55 off the axis with the pose standing still, which the algebra says cannot be (its transform is inverse(M) * M); so either the matrix the lookup sees differs from the one the replay recorded in rows not yet printed (1 and 2), or the probe is wrong.

## 0.6.45j (test build)
- Diagnostic only, the shadow is unchanged. A frame in which some draw's flashlight direction lands more than 0.3 off the map's axis in x is listed (`[glitch?]`, up to 60 lines): how many lookups, the worst one's light, direction and matrix rows, and which draw the camera estimate was taken from with its matrix rows.
- Reason: in the video of 0.6.45i the four glitch frames (stamps 2775, 3366, 3087, 4006) are the frames whose `axis x` is far above the 0.01 to 0.15 of their neighbours (0.39, 1.53, 1.08, 0.87), while the world pose between frames moved 1 unit and 0 degrees in frame 4006. So the read matrix is wrong for some or all draws of those frames although the flashlight did not move: the camera estimate (inverse of the first world-like draw's matrix) is the suspect, and the new line says whether it is that draw or the others.

## 0.6.45i (test build)
- Diagnostic, plus one hygiene fix. The `[frame]` line now ends with `axis x y, roll x, up probe y min..max`: where the matrix that reads the map puts a point 1 m ahead of each draw's own flashlight (both should be 0, up to the lag) and the same point 25 cm along the camera's up (x should be 0, y about 0.3). A wrong direction or roll in the read shows there.
- Sampler 15 is emptied at the end of each frame: after the two maps swap it still held the texture that is then the render target of the next frame's first draws. Whether this has anything to do with the glitch is not known.
- Reason: in the video of 0.6.45h the glitch frames (stamps 1127 and 3207) show the pillar's shadow on the wrong side, as if the map were read with another pose, while their `[frame]` lines match their neighbours'. The earlier spread check cannot see it: it compares the draw's light with the world pose, which agrees whatever the camera estimate.

## 0.6.45h (test build)
- Diagnostic only, the shadow is unchanged. Every frame writes one `[frame]` line to the log (up to 20000): time since the previous frame, draws in the map, lookups, the reach (far) the map was written and read with, how far the world pose moved, pose clusters, the reference and the world pose with its up vector. With the corner view on (ShadowMap=3) the frame number is also stamped under it as 16 white or black squares (most significant bit left), so a frame of a video can be found in the log without guessing the offset.
- Reason: in the video of 0.6.45g single frames (19.5 s, 16.2 s, 29.6 s) show large dark slabs on the floor and the lit patch gone, while the frames around them are alike. The 0.6.45g check found nothing at those frames (4 anomaly lines in 6736 frames, none that fit), and the corner view of the glitch frame looks like its neighbours: the map is written well, so the fault is in how it is read or in something not yet measured (reach, roll, frame timing).

## 0.6.45g (test build)
- Diagnostic only, the shadow is unchanged. The anomaly line of 0.6.45f is also written for a frame in which the light of some draw, taken to world coordinates with the frame's camera estimate, lands more than half a metre from last frame's world pose (count and largest distance in the line); up to 120 lines.
- Reason: a video of the D-Block corridor (0.6.45f) shows single frames (about 4.7 s, frame 280, and frame 111) in which the lit patch of a wall jumps and shows vertical stripes, the frames before and after being alike. The check tells whether the camera estimate of such a frame is wrong.

## 0.6.45f (test build)
- Diagnostic only, the shadow itself is unchanged from 0.6.45e. A frame whose depth map holds less than half the draws of the frame before, or whose pixel draws that looked it up are less than half, is logged (up to 80 lines) with the counts and the reference relocks.
- Reason, from the 0.6.45e test: screenshots taken within one second from the same spot show the grate shadow on the floor present in one frame and absent in the next. Not yet explained; this log is meant to show whether the map itself empties.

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
- The flashlight can be drawn per pixel (`[AdvancedVideo] iFlashlightPerPixel=1`): the pool of light is round instead of a diamond on coarse floors.
  Checked in The Suffering; in Ties That Bind it runs and loses no draw, but the picture is not compared yet.
- The flashlight's shadow and its soft edge, the other lights per pixel (`iLightsPerPixel`) and a cone that changes near a wall (`iFlashlightCone`), all in `[AdvancedVideo]` (The Suffering).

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

### 0.6.45e - test build (1 December 2026)

- Result of 0.6.45d in the game (`ShadowSlope` 400 and 100): the player reports the stripes did not stop. Measured in the log (about 3000 frames): the flashlight moved between two frames 73 units
  and 0.63 degrees on average at the first sample, 76 to 108 units and 0.37 to 0.48 degrees later, at most 7428 units and 12.84 degrees (fast turns). That is the size of error the hypothesis needed
  (0.5 degree at 3 m on a wall seen at 80 degrees from the axis is about 600 units of depth); it does not prove the stripes are the lag. Of 70 to 115 draws per frame only 14 to 25 read the map with
  last frame's pose (the draws in the world's own object space); the rest are props, each with an object space of its own (about 68 different object-space light positions in a frame).
- Now every static draw is compensated. The camera of the frame is taken from the first draw in the world's object space (its flashlight pose is last frame's most common one, moved a little);
  a draw's object-to-world transform is inverse(camera) * its c0..c3; last frame's flashlight matrix (world coordinates) times that transform is the matrix that reads last frame's map at the draw's own
  pixels. `SpotLight.psh` gets that matrix as three rows (c8 x, c9 y, c12 depth, `dp4`; 62 of 64 slots by the count used here). Draws before the frame's first world draw, and moving things
  (characters, doors, for their own motion), still read the map with the current pose; the frame's line counts both kinds.
- Seen in the screenshots of 0.6.45d (not yet addressed): a sawtooth edge of 8 or so screen pixels along a straight shadow edge on a wall (a pillar's shadow); the map is 1024 x 1024 points read without
  filtering. The next steps are a bigger map and a filtered read (it needs more than the 64 slots of ps_2_0).

### 0.6.45d - test build (1 December 2026)

- Result of 0.6.45c in the game (The Suffering, `ShadowBias=100`, `ShadowSlope=400`): the player reports the stripes still flicker. Measured in the log (10 logged frames): in frame 963 all 130 draws were
  kept out as "another camera" (the reference of the previous frame no longer matched: a camera cut or a lamp's frame); in the other frames 0 to 31 draws were kept out (draws lit by a lamp, not the
  flashlight); in frame 1863 the camera's up was 15 to 45 degrees off the model's y for 132 of 141 draws (the camera was rolled or the models tilted).
  The second log of the same run (`RiotFix.1.log`) holds 226 lines and no frame line: nothing to measure in it.
- `ShadowBias=1500` on 0.6.45a had removed the stripes, `ShadowSlope=400` (which adds about 80 units at 3 m on a wall seen at 11 degrees) did not. So the error is far larger than a map texel's slope.
  Hypothesis, not yet measured: the lag. The map is the previous frame's, made with the flashlight's pose of that frame; the pixel shader read it with the NEW pose, so every move of the flashlight between
  two frames shifts what is sampled (about 0.5 degree per frame at 3 m on a wall at 80 degrees from the axis is around 600 units of depth).
- Now a draw in the world's object space again (its light within 2 m of the previous frame's most common pose, direction within 25 degrees) reads the map with that previous pose (`SpotLight.psh`: new c12 = position,
  c13 = direction of the map's pose; 61 of 64 slots by the count used here). Other draws (props with their own object space) still read it with the current pose.
- The frame's line in the log now says how far the flashlight moved between two frames (world draws: mean and maximum, in units and degrees) and how many draws read the map with last frame's pose.
  That number settles the hypothesis: if the mean is tiny the lag is not the cause.
- The reference of the screen place follows the draws inside the frame: when another place has more than 3 draws more than the reference's, the reference moves there (a frame like 963 no longer empties the map).

### 0.6.45c - test build (1 December 2026)

- Result of 0.6.45b in the game (The Suffering, three runs with `ShadowSlope` 100, 200 and 400, `ShadowBias=100`): the shader was accepted (255 dwords), no refusals, and the player reports
  that the shadows of the head and the weapon are fixed and the wall stripes are gone (my reading of "resolveram, agora as listras não"; the screenshots show no stripes).
- Measured in those logs: the weapon's draw (282 vertices, the count of `4_000f` in SurrealEd) has the camera's up at (-0.74, 0.30, 0.60) in its own object space, 72 degrees from the model's y;
  another draw of 18 vertices has it at (-0.07, -0.18, -0.98). Per frame, 2 to 6 draws were beyond 45 degrees of their model's y. So the 0.6.45a roll error was real for such models.
- Measured: the instability. The reference place of the flashlight on the screen was the first draw's; in 2 of 11 logged frames that draw was lit by another spot (light at 864208 182736 1070642,
  direction (-0.017, 0.259, 0.966), not the flashlight's) and 56 and 98 draws were kept out of the map as "another camera", leaving it nearly empty for that frame (shadows pop).
- Now the reference is the place most draws of the previous frame agreed on (clusters of 0.02 on the screen; accepted within 0.05), so a lamp's draw first in a frame cannot spoil it.
  Only the very first frame still takes the first draw.

### 0.6.45b - test build (1 December 2026)

- Result of 0.6.45a in the game (The Suffering, `ShadowLookup=1`): the shader was accepted (231 dwords, 0 refused), shadows appear (measured: 20 to 104 draws per frame looked the map up).
  Thin vertical stripes on walls seen at a grazing angle went away with `ShadowBias=1500` (reported by the player: "resolveu, parece"), which points to shadow acne; some instability remains.
  Reported and not yet measured: aliased shadow edges, and the head of the Slayer and the weapon of a guard in the wrong place in the shadow.
- Known from SurrealEd (shown by the player): the heads (`TargetableBreakable`, static, 135 to 357 vertices) and the weapons (`4_000f`, 12 bones) are separate models, each with its own axes.
  A guard's body (`10_002f`) is one skinned mesh of 64 bones with its head inside.
- The flashlight's basis no longer takes the model's y as "up" (that rolled every model whose axes are not the world's around the flashlight's axis, differently from the walls that read the map).
  "Up" is now the screen's up in the object space of each draw, inverse(c0 to c3) * (0, 1, 0, 0), the same physical direction for every draw made with the game's camera. Checked on the
  0.6.45a log (frame 605, draw 1): it comes out as (0.096, 0.991, -0.091) against the model's y, and is perpendicular to the flashlight's direction within 0.02.
- Draws whose matrix puts the flashlight somewhere else on the screen than the frame's first draw (6 draws in two frames of the 0.6.45a log) are kept out of the map and read it as lit; counted.
- The bias now grows with the slope of the surface (`SpotLight.psh`, 59 of 64 slots by the count used here, nrm as 3): `bias + slope * depth * (1/c - c)`, c = |normal . flashlight axis|.
  New `[Debug] ShadowSlope=100` (percent of a map texel per unit of slope; 0 = only `ShadowBias`).
- The log lists the first draws of a few frames (object-space light and direction, camera up, stride, vertex count) and counts, per frame, how far the camera's up is from the model's y.

### 0.6.45a - test build (1 December 2026)

- Result of 0.6.44h in the game (The Suffering), `ShadowMap=3`: the map is no longer mirrored (door at 41 to 57 % of the screen width, 42 to 59 % in the square; the monster at 46 % and 45 %),
  characters appear in it with their pose, and no frame had a refusal or a draw left undone (measured).
- New `[Debug] ShadowLookup=1` (with `[Graphics] FlashlightPerPixel=1`, The Suffering): the first shadow. The depth map is now two textures: this frame's flashlight draws go into one while the
  flashlight's pixel shader (`Tools/Shaders/SpotLight.psh`) reads the other, the one the previous frame finished (sampler 15). The shader puts the pixel in the flashlight's view (the same basis
  as the map's, built from the flashlight's direction in the draw's object space), compares its distance along the flashlight with the map's plus `[Debug] ShadowBias` and multiplies the
  flashlight's light by 0 or 1. Outside the map the border colour counts as lit. With no finished map yet every pixel is lit.
- Draws with alpha blending on (light shafts, glass, smoke) are no longer drawn into the map; the log line counts them.
- Not known until it is tried in the game: whether Direct3D takes the longer shader (53 arithmetic slots of the 64 ps_2_0 allows; the log says if it is refused), whether the one frame delay
  shows when the flashlight moves, and whether the object-space basis (the up vector taken as the object's y) agrees between props and the world.

### 0.6.44h - test build (1 December 2026)

- Result of 0.6.44g in the game (The Suffering), `ShadowMap=3`: the corner square now shows the depth map, the picture stays intact, and the log shows no refusal and nothing
  left undone in any frame (28 to 147 draws a frame, all with dynamic buffers). The black square was therefore the states left over from the game, as deduced in 0.6.44g.
  Measured on the screenshots: the map is the flashlight's view, but mirrored left to right (a door at 40 % of the screen width lands at 58 % in the square, the dead man on the
  left table appears on the right, the stair railing on the right appears on the left); up and down are right.
- The flashlight's matrix now negates its first row, so the map is no longer mirrored.

### 0.6.44g - test build (1 December 2026)

- Result of 0.6.44f in the game (The Suffering): `ShadowMap=7` (state read and put back by hand, nothing drawn) leaves the picture intact, and `ShadowMap=3` and `4` ran with
  no refusal from Direct3D and nothing left undone (measured). So putting the state back by hand works where the state block did not. The corner square is still black
  in `3` and `4`.
- Deduction, not yet tested: the square is drawn after the game's states were put back, so fog, blending, colour mask, scissor and the viewport are the game's own, and the
  end-of-frame replay of `1` and `2` had set them before the square was drawn. The square now sets those itself and uses the whole render target as its viewport.

### 0.6.44f - test build (1 December 2026)

- Result of 0.6.44e in the game (The Suffering), `ShadowMap=4`, `5` and `6`: all three spoil the game's own picture the same way, and no step was refused by Direct3D
  ("refusals so far: none", nothing left undone). `ShadowMap=6` only makes a state block's Capture and Apply around each flashlight draw, and the end-of-frame replay of
  `ShadowMap=1` and `2`, which does the same once just before Present, did not spoil anything. So what spoils the picture is putting the state back with a state block
  in the middle of the frame (measured); why it fails on this device (the game asks for a pure one, behaviour 0x54) is not known.
- The inline replay (`ShadowMap=3`, `4`, `5`) no longer uses a state block: it reads the render states it changes, the vertex and pixel shader, c0 to c3, the pixel
  constant c0 and the index buffer with `Get` calls (any refusal is logged and that draw is left undone), and puts them back by hand with the draw's own buffers and declaration.
  `ShadowMap=7` does only that reading and putting back, to show whether it leaves the picture alone. `ShadowMap=6` stays as it was.
- The draw of the corner view is checked too (the square has been black).

### 0.6.44e - test build (1 December 2026)

- Result of 0.6.44d in the game (The Suffering): every flashlight draw that was recorded came from a DYNAMIC vertex buffer (12 of 12, 31 of 31, 77 of 77 ...
  and the index buffers too, bar one or two a frame), so a replay at the end of the frame reads buffers the game has rewritten since - measured. But
  `ShadowMap=3` and `4` (each draw into the map at once) spoil the game's own picture too (the world meshes come out as shards), and the corner view is black.
- Found in the code, not yet proven to be the cause: 0.6.44d ignored the answer of every call of the inline replay (GetViewport, GetRenderTarget, SetRenderTarget ...),
  and the game asks Direct3D for a pure device (behaviour 0x54 in the log has the bit 0x10, D3DCREATE_PUREDEVICE), which does not support the `Get` calls for what
  a state block holds. If one of them is refused the old viewport or target is garbage and is put back in the middle of the frame.
- The replay now logs the first refusal of each step and counts them in the frame's line ("refusals so far"), and does nothing when the game's render target, depth
  buffer or viewport cannot be read. The Clear of the map now comes after the states (it obeys the scissor test). `ShadowMap=5` = like 4 without the draw call,
  `ShadowMap=6` = only the state block's Capture and Apply around each flashlight draw, to tell which step spoils the picture.

### 0.6.44d - test build (1 December 2026)

- Result of 0.6.44c in the game (The Suffering): no recorded draw came from a shader the pixel path leaves alone (0 in every frame), so those 14 shaders were
  not why the floor is missing. The pictures show the meshes flickering from frame to frame, shards of big triangles that change place.
- Deduced, not measured: the game rewrites its vertex or index buffers during the frame, so at the end of the frame (when 0.6.44a to c replay) they hold other
  data than the draw used. The log now counts the dynamic buffers among the recorded draws, and `[Debug] ShadowMap=3` / `4` (the flashlight's view / the
  camera's view) draw each flashlight draw into the map the moment the game makes it, which does not depend on what the buffers hold later. In these modes
  each draw uses the flashlight's own position and direction in its object space, so no reference draw is needed.

### 0.6.44c - test build (1 December 2026)

- Result of 0.6.44b in the game (The Suffering): both modes replay every recorded draw without an error, and in both the pictures show walls and ceilings but
  almost no floor (dark blue where the floor is lit by the flashlight). Deduced, not yet measured: the floor draws are not recorded.
- Why that may be: only the shaders the flashlight pixel path rewrites (547 of 561 with a spot block) were watched. The other 14 (a second texture coordinate
  set, too long, uses r11) are still lit by the flashlight, per vertex, and block it. The shadow map now records their draws too, and its log line says how
  many of the recorded draws come from shaders the pixel path leaves alone. The pixel path itself is unchanged.

### 0.6.44b - test build (1 December 2026)

- Result of 0.6.44a in the game (The Suffering, 2026-12-01): every recorded draw was replayed with no Direct3D error (11 to 128 draws a frame; at most 1
  in another view; 0 skinned left out), the depth buffer (format 77) is made again after each Reset, and the corner view shows. Where the map has large
  empty areas where the scene is lit, it is not yet known whether the recording or the flashlight's frame is at fault.
- `[Debug] ShadowMap=2`: replays the same draws with their own matrices, as the camera sees them. If that picture matches the screen, the recording is right
  and any difference in mode 1 is the flashlight's frame. In both modes the corner view now paints "nothing drawn" dark blue instead of black.

### 0.6.44a - test build (1 December 2026)

- Measured with 0.6.43c (The Suffering, eleven frames): in ten of them every flashlight draw (32 to 100 a frame) lands the light at the same place on the
  screen, whatever its own object space; in frame 2105 only 6 of 89 do and the rest agree with each other (probably the weapon in the hand, with its own
  projection). So the draws of a view share one clip space.
- Step 1 of the flashlight's shadows, `[Debug] ShadowMap=1` (with `FlashlightPerPixel=1`): the flashlight draws it makes are recorded (buffers, arguments,
  matrix c0 to c3 and the flashlight's constants) and, before Present, drawn again into a 1024 x 1024 R32F depth texture as the flashlight sees them, with a
  vertex shader of RiotFix's own (`Tools/Shaders/DepthVertex.vsh`, vs_1_1) that gets a matrix computed from the first draw's matrix, its inverse and the
  flashlight's frame (position, direction, a 40 degree half angle, the reach of the beam). The map is shown in the top left corner of the screen: white
  near the flashlight, black where nothing was drawn. Skinned draws (characters) are counted and left out. Nothing is shadowed yet.
- `Tools/AssemblePixelShader.py` now also assembles vs_1_1 (checked against words of the game's own vertex shaders).
- A new file, `Source/RiotFlashlightShadow.c`.

### 0.6.43c - test build (1 December 2026)

- Measured with 0.6.43b (The Suffering, nine frames): only about a third of the flashlight draws (for example 39 of 98) have the light at the same
  object-space position as the first; the rest give it elsewhere, each with its own matrix c0 to c3. So only some draws (probably the scenery) are
  in world space; the others carry their own world matrix, and object space is not world space for them.
- The probe now also checks, for every draw, where the light lands on the screen (the draw's matrix times the light in its own space, divided by w)
  and counts the draws that agree with the first. If all agree, a shadow pass and the pixel shader can work in clip space, which every draw has,
  instead of in a world space only some draws have. The first eight that give the light elsewhere are logged with their screen position.

### 0.6.43b - test build (1 December 2026)

- Measured with 0.6.43a (The Suffering, six frames): in every frame all 20 logged flashlight draws saw the light at the same object-space position and
  had the same matrix c0 to c3 (frame 605: light (799697, 205468, 1125536), identical in all 20; one frame had two matrices). Deduction: for these
  draws object space is world space and c0 to c3 is the camera's view-projection, so a shadow pass and a pixel-shader shadow lookup can use the world
  position (t1) directly. Not yet known: whether this holds for every draw of the frame, characters included, not only the first 20.
- `ShadowProbe` now also counts, over every flashlight draw of the frame, how many have the light at the same object-space position as the first
  and logs the first eight that do not (with their matrix), plus one summary line per frame.

### 0.6.43a - test build (1 December 2026)

- First step of the flashlight's shadows, a measurement: `[Debug] ShadowProbe=1` (with `FlashlightPerPixel=1`). For 20 flashlight draws in each of six
  frames (one in every 300) it writes the flashlight's position, and a point one metre ahead of it, in clip space as each draw sees them (the draw's
  matrix c0 to c3 times the light's position in the object's own space), with the matrix. The light is one in the world, so every draw of a frame
  must give the same vectors; if it does, a shadow pass can work in clip space with one constant matrix, with no need to find the world matrices.
  Switch the flashlight on and walk about while it runs; nothing is drawn differently.

### 0.6.42h - test build (1 December 2026)

- Measured with 0.6.42g: the flashlight pixel shader is taken in both games. The Suffering: 18,980 draws with the shader by frame 600 and 97,276 by frame
  1800, 8 per cent left to the fixed pipeline (stage 0 colour 4 with arguments 2 and 3, not texture x diffuse; 90 with an alpha kind not handled), 0
  vertex shaders refused; round pool, nothing left dark in play. Ties That Bind: 2,530 draws by frame 1800, 0 left out; picture not yet compared.
- The cause of the refusals, measured with the probes of 0.6.42d to 0.6.42g: this ps_2_0 does not take `sub` (use `add` with a negated source) nor a
  source swizzle that is neither the identity nor one repeated component, and `dcl t1.xyz` must be read whole. The shader now has none of those.
- New option `[Graphics] FlashlightPerPixel` (0 or 1, default 0; 1 in RiotFix.PIH.ini) in place of `[Debug] SpotRewrite=3`, which still works. The
  probe shaders are gone; the first-refused-instruction search stays for the next shader.

### 0.6.42g - test build (1 December 2026)

- Measured with 0.6.42f (PIH): `sub` was the first refusal and is gone; the next is number 11, `dp3 r2.x, r11.xyz, r1.xyz`. The probes show every
  other construction taken (negated source, nrm, cmp, rcp, max, min, dp3, mad, replicated swizzles `.x`/`.w`) and refuse only `mov r1, r0.xyzz`,
  a swizzle that is neither the identity nor a single replicated component.
- The flashlight shader now has no swizzles at all except replicated ones: every register read as a vector is written whole first (full write
  masks, `nrm r6, t2`, `mul r5, c2, r4.x`), and only `r0.xyz` keeps a partial write mask (to keep the texture alpha). Eight new probes try other
  swizzles (xyww, zyxw, xxyy, c0.xyzz, yzxw, a partial mask with `.xyz` on both sides, the identity written out, zzzz) to learn the rule.

### 0.6.42f - test build (1 December 2026)

- Measured with 0.6.42e (PIH), taken: add, mul, mov with partial write mask, constants, reading a temporary back. Refused: `sub r1, t1, t1`
  (so the `sub` instruction itself is not accepted in this ps_2_0), `mov r1, t1.xyzz` (a swizzle on t1), and `dcl t1.xyz` with a full read of t1.
- The flashlight shader now uses `add` with a negated source in place of every `sub`, declares t1 and t2 whole (`dcl t1`, `dcl t2`) and reads
  them with no swizzle. Ten new probes check the rest of what it uses (negated source, nrm, cmp, rcp/max, mad with two constant components,
  dp3/min, swizzles on r and c registers, t1 with a partial write mask). The log still names the first refused instruction, if any.

### 0.6.42e - test build (1 December 2026)

- Measured with 0.6.42d (PIH): of the eight small shaders only A (`dcl t1`, `mov r1, t1`) is taken; every one that writes with a partial mask (`.xyz`),
  or reads a temporary written from a constant, or uses sub/add on t1 and r10 is refused, including shaders that never read t1. That pins down
  nothing yet, so the probes are now twelve shaders that each change one thing from the accepted one (second source, sub/add/mul, partial write
  mask, source swizzle, `dcl t1.xyz`, reading a constant, reading a temporary back).

### 0.6.42d - test build (1 December 2026)

- Measured with 0.6.42c (both games): the same instruction (number 10, `sub r1.xyz, t1.xyz, r10.xyz`) is still refused with the explicit `.xyz`
  swizzles, so the undeclared-component explanation was wrong. When the shader is refused the log now also tries eight small shaders
  (`Tools/Shaders/Probe*.psh`) that differ in one thing each (full `dcl t1`, a constant or r5 instead of r10, no t1 at all) and says which are taken.

### 0.6.42c - test build (1 December 2026)

- Measured with 0.6.42b (both games, same line): the first instruction Direct3D refuses is number 10, `sub r1.xyz, t1, r10`. Cause (deduction from
  the validator's rules, to be confirmed by the log): the shader declared `t1.xyz` and `t2.xyz` but read them with the default `xyzw` swizzle, so it
  read a component (w) that was never declared. The pixel shader now reads t1, t2 and every partly written temporary with an explicit `.xyz`.

### 0.6.42b - test build (1 December 2026)

- Measured with 0.6.42a (both games): Direct3D refused the 174-dword flashlight pixel shader (`0x8876086C`, invalid call) although the 22-dword
  self-test is taken; the mode fell back to 2 as designed, and nothing was removed. When the shader is refused, the log now names the first
  instruction that Direct3D does not accept (it makes the shader of the first K instructions plus `mov oC0, r0` for each K and reports the first
  that fails, with the instruction's tokens).

### 0.6.42a - test build (1 December 2026)

- First per-pixel flashlight: `[Debug] SpotRewrite=3`. As mode 1 (the spot block no longer lights the vertices), plus a pixel shader of RiotFix's own
  (`Tools/Shaders/SpotLight.psh`, ps_2_0, assembled offline) that computes the cone per pixel from the light's three registers (c[K] to c[K+2], as the
  game last wrote them), the object-space position and normal (oT1, oT2), and the vertex colour, then does what the game's two fixed-function stages do
  (texture * diffuse, then x2 from stage 1 as measured in Ties That Bind). It is set only for draws whose vertex shader was rewritten and whose stages
  are as measured; any other flashlight draw is left to the fixed pipeline and has no flashlight (the log counts them by reason). One change
  from the game: the light is not negative on surfaces turned away from it. If Direct3D refuses the shader the mode falls back to 2.
- The formula was checked outside the game: the shader's text, run on 2000 random positions, normals and light settings of The Suffering, agrees with
  the game's own vertex shader to 3e-8 where the surface faces the light. Not checked: the picture in the game, Ties That Bind's variant (ceiling c30.z), alpha.

### 0.6.41e - test build (1 December 2026)

- `SpotRewrite=1` fixed: Direct3D refused every shader of 0.6.41c in this mode (246 of 246 in Ties That Bind, 541-554 in The Suffering; mode 2
  was accepted), because the changed `mad` read two constant registers (c(K+2) and c51), which vs_1_1 does not allow. The closing `mad` of the
  spot block now writes r11, which nothing reads, instead of r2. Shaders that use r11 are left alone.

### 0.6.41d - test build (1 December 2026)

- `SpotRewrite`: shaders with fewer than 4 spare slots after the two new instructions are left alone (the radial fog rewrite needs 4 more),
  and a refusal by Direct3D now logs the shader's instruction count, size and spot blocks. Measured with 0.6.41c in mode 2: Ties That Bind
  246 shaders rewritten, 0 refused; The Suffering 531 rewritten, 8 refused (0x8876086C, invalid call; made again as the game wrote
  them). Not yet known why those 8; the hypothesis is that they are among the ones near 128 instructions once the fog rewrite is added.

### 0.6.41c - test build (1 December 2026)

- Step 3 of the per-pixel flashlight: `[Debug] SpotRewrite=2` adds `mov oT1.xyz, v0` and `mov oT2.xyz, v3` (object-space position and normal, for a
  pixel shader to interpolate) to every vertex shader that has a spot block; `SpotRewrite=1` also gives the block's closing `mad` a multiplier
  of c51.z (zero) in place of r6.z, so the flashlight no longer lights the vertices: it is gone from the scene until the pixel shader draws
  it. Only the first spot block of a shader is changed; shaders that write beyond oT0 or have no room for 2 more instructions in 128 are
  left alone; a shader Direct3D refuses after the change is made again as the game wrote it. The log counts rewritten and refused.
  Run natively on the 15 dumped shaders, the real rewrite changed exactly that `mad` (mode 1) and appended the two `mov` (both modes);
  the body was otherwise identical.
- Measured with 0.6.41b in both games: 996-1061 vertex shaders (The Suffering) and 1203 (Ties That Bind), 529-575 and 246 with a spot block,
  none not understood, none without room, none that read c30 without a block. The block's first register runs from c8 up to c22.

### 0.6.41b - test build (1 December 2026)

- Step 2 of the per-pixel flashlight, a dry run: `[Debug] SpotRewriteTest=1` looks at every vertex shader the game makes and finds the
  spot light's block (`add r5.xyz, v0.xyz, -cK.xyz` / `dp3 r5.w, c(K+1).xyz, r5.xyz` ... `mad r2.xyz, c(K+2).xyz, r6.z, r2.xyz`).
  It writes where it is, how many instructions the shader has, the highest texture coordinate output it writes and whether two more
  instructions (oT1 and oT2 for the pixel shader) fit in the 128 of vs_1_1. A summary at frames 600, 1800 and 3600 counts the
  shaders seen, those with a block, by first register (c8, c10, c12, c14), those without room, and those that read c30 yet have
  no block. Nothing is changed. The same matcher, built natively and run on the 15 shaders dumped in 0.6.40d and 0.6.40e,
  found the block in 14 (8 of The Suffering, 6 of Ties That Bind: c8 x3, c10 x4, c12 x4, c14 x3), none in the projected-light one,
  with room in all.

### 0.6.41a - test build (1 December 2026)

- Step 1 of the per-pixel flashlight, a test only: `[Debug] PixelShaderTest=1` makes a pixel shader of RiotFix's own (ps_2_0, texture
  times vertex colour) when the device is made and logs whether Direct3D took it. Nothing is drawn with it. The shader is the
  text `Tools/Shaders/SpotSelfTest.psh`, assembled offline by `Tools/AssemblePixelShader.py` into `Source/RiotPixelShaderData.c`
  (generated, never edited by hand; the game's own assembler is not used). New module `RiotPixelLight.c`.
- Read from the 0.6.40e log of Ties That Bind (flashlight on): its spot-light vertex shaders use the same cone formula as The
  Suffering (axial/radial squared, falloff along the axis), with two additions: a ceiling c30.z and no negative light. Spot-lit
  draws are opaque, alpha-blended and alpha-tested (function 5, reference 2). The spot block is found in all 14 dumped shaders by
  the pattern `add r5.xyz, v0.xyz, -cK.xyz` / `dp3 r5.w, c(K+1).xyz, r5.xyz` ... `mad r2.xyz, c(K+2).xyz, r6.z, r2.xyz`, with K = 8, 10, 12 or 14.

### 0.6.40e - test build (1 December 2026)

- Measurement only: the spot-lit draws (first draw after a write of c30) are now logged with the device state like the projected
  ones (blend, depth, texture stages and samplers, constants c4-c6, c51, c55, c56, c80), once per vertex shader. `ShaderDump` writes
  up to 12 spot-light shaders and only 1 projected-light one (the 0.6.40d dumps of the projected pass filled the budget in Ties
  That Bind before any flashlight was lit).
- Read from the 0.6.40d dumps of The Suffering (disassembled offline): the flashlight is computed per vertex as
  `c8.w * (axial / radial)^2 * max(1 - c9.w * axial^2, 0) * (N . -dir * c30.x + c30.y)`, with the axis distance
  at least `c10.w`, colour `c10.rgb`, clamped by c82.

### 0.6.40d - test build (1 December 2026)

- Measurement only: `[Debug] ShaderDump=1` (implies PixelDump) writes once, in hex, the bytecode of up to 8 vertex shaders: the first
  draw after each write of c30 (lit by a spot light, the flashlight) and the shaders that run the position through c4-c6. The text
  is rebuilt offline. Measured in Ties That Bind with 0.6.40c: the card reports pixel and vertex shader 3.0 (ps 2.0 limits 32
  temporaries and 512 slots); the draws with a c4-c6 shader (13% of all) are present from frame 389, long before the first
  flashlight write (frame 779), with a single texture, blending to destination alpha only (colour write 0x8), and the shadow's
  constants c55/c56/c80, so they look like the shadow pass, not the flashlight.

### 0.6.40c - test build (1 December 2026)

- Measurement only, extends `[Debug] PixelDump=1`: reads the card's caps (pixel and vertex shader versions, simultaneous textures, ps 2.0
  temporaries and instruction slots), and marks the vertex shaders that run the position through c4, c5 and c6, the way
  `xvsLightMapProjection.vsh` of Ties That Bind does (a projected light: a texture laid over the scene like a shadow). Each draw that
  uses one is written to the log with the device's state (blend, depth, stages, samplers, constants c4-c6, c51, c55, c56, c80),
  once per different state, so that pass can be copied to the first game. Measured with 0.6.40b in both games: every scene draw
  is fixed-function (no pixel shader, 2 stages, no DOTPRODUCT3), so the flashlight's smooth edge in Ties That Bind does not
  come from per-pixel lighting in a pixel shader.

### 0.6.40b - test build (1 December 2026)

- Measurement only: `[Debug] PixelDump=1` writes, every 600 frames (10 seconds at 60), which vertex and pixel shaders the draws use
  (version, texture coordinates a vertex shader outputs, whether a pixel shader is set or how many fixed-function stages are on, and
  whether one of them is DOTPRODUCT3), with a separate table for the first draw after a write of c30, a draw lit by a spot light.
  Measured with 0.6.40a: the lights' registers are position, direction and colour in that order (the 0.6.40a notes had the last two
  swapped), in the space of the object drawn, and the number of spot-light writes rises and falls with the flashlight.

### 0.6.40a - test build (1 December 2026)

- Measurement only: `[Debug] LightDump=1` writes, every 60 frames, how many constant writes of each size the game makes for its
  lights (c8 to c29, c30) and the last three-register block. light_UploadShaderConsts sends a spot light as three registers
  (position, colour and falloff, direction and cone), so switching the flashlight on and off while it runs shows whether it is
  a spot light and where it points. First step towards shadows cast by the flashlight.

### 0.6.39 (1 December 2026)

- New `[Shadows] ReceiveAll` (The Suffering): shadows also fall on characters and on the props the level data leaves out.
  Found by reading the game's receiver loop (FUN_004CE1A0) in Ghidra and testing in Cheat Engine: an object only receives a
  shadow if bit 0x2000000 of its flags (+8) is set, and that bit comes from the level's instance or its template
  (lvl_ReadInstance). The option writes six NOPs over the `jz` of that test (0x4CE71D) after checking its bytes. Measured
  with the NOPs: 17,990 receiver draws in 3000 frames became 50,306, without a crash. Tested by the author in the first
  game: characters are shadowed. It is not a self-shadow: the caster is still left out of its own shadow.

### 0.6.38f - test build (30 November 2026)

- Measurement only: each receiver draw listed by `ShadowDraws=2` also gets the size of the render target it is made into and
  the return addresses found on the stack above it (the chain of callers). Needed because the receiver draws were first
  taken for the shadow's application on the scene, while the game's own code (shadow_Render 0x4CD550 -> 0x4CD330 -> 0x4CC1F0
  -> 0x49C7D0 -> 0x49C630) draws position-only geometry of the caster into the shadow texture; the chain says which is which.

### 0.6.38e - test build (30 November 2026)

- Measurement only: `ShadowDraws=2` also writes the strides of streams 1 and 2 of each receiver draw and, at 600 and 3000
  frames, from which addresses in the game's code a receiver vertex shader is set. Measured with 0.6.38d: every receiver
  draw is made by the same call at 0x0049C7BE, inside the game's general mesh-drawing function 0x0049C630, which also draws
  the characters; what makes a draw a receiver's is the vertex shader set before it.

### 0.6.38d - test build (30 November 2026)

- Measurement only: `ShadowDraws=2` also writes, for each receiver draw, the address in the game's code that made the draw,
  and at 600 and 3000 frames how many draws came from each address. Measured with 0.6.38c: every receiver draw of three
  frames used one static vertex buffer (stride 12, world matrix at the origin), so they are scenery; the address says which
  function of the game draws the receivers, which `shadow_Render` (0x4CD550) does not: it only draws the casters into the
  texture.

### 0.6.38c - test build (30 November 2026)

- `ShadowDraws=2` wrote nothing in 0.6.38b: it listed frames 300 to 302 and the receivers' draws come in waves. It now keeps
  the draws of each frame and writes the first three frames that hold five or more.

### 0.6.38b - test build (30 November 2026)

- Measurement only: `[Debug] ShadowDraws=2` also writes the receiver draws of the first 3 frames that hold 5 or more (primitives, vertices,
  vertex buffer, stride, world translation, which receiver shader) and, at 600 and 3000 frames, how many draws each
  receiver shader made. It is meant to tell whether characters are shadow receivers.

### 0.6.38a - test build (30 November 2026)

- New, off by default: `[Shadows] Softness` and `SoftTaps` (new module `RiotShadowSoft`): the shadow texture is blurred
  with a two-pass Gaussian when the game has finished drawing it, so the edge of a shadow is a gradient. Based on the
  0.6.37a measurement: the texture holds only 0x000000 and 0x7E7E7E, so the edge is as hard as the texture is small.
  Not yet tried in play (try `AntiAliasing=0` first).

### 0.6.37a - test build (30 November 2026)

- Measurement only, nothing changes in the picture: new module `RiotShadowTrace`. `[Debug] ShadowDump=N` writes the first N
  shadow textures to `RiotFix.Shadow.NN.tga` and their statistics to the log; `ShadowDumpSkip=K` skips the first K shadow
  passes; `ShadowDraws=1` logs the states and textures of the draws made with the shadow receivers' vertex shader. It is
  meant to decide how a soft shadow (a blur of the shadow texture) is to be made; the shadows are projected textures, not
  stencil volumes (Docs/Graphics.md).

### 0.6.37 - 30 November 2026

- New, off by default: `[Graphics] AntiAliasing` (new module `RiotAntiAlias`). The game's Anti-Aliasing list does nothing
  (the log showed multisample type 0 at `CreateDevice` and `Reset`, windowed and full screen, with 6x chosen). With a number
  from 2 to 16 the device is made with that many samples (the most the video card offers up to it; 6x is often not offered
  and becomes 4x), and `game` follows the configuration window's choice (The Suffering only). The game draws its scene into
  a texture as big as the screen and then draws that texture onto the back buffer, and a texture cannot be multisampled, so
  that target is replaced when the game sets it by a multisampled surface of the same size and format and resolved into
  the texture when the game leaves it. The game keeps what `GetRenderTarget` gave it and sets that again later, so the
  stand-in is recognised when it comes back. Smaller render targets (the shadow, the security monitors) keep a depth buffer
  of their own, without multisampling. Found with the log of test builds: a depth buffer nothing cleared made the HUD
  vanish, and drawing into the stand-in without resolving made parts of the scene vanish. Tested in play at 1024x768 and
  1920x1080 with 4x; not yet tested: changing resolution or Alt+Tab with it on, and Ties That Bind.

### 0.6.36s - 30 November 2026 (test build, not a release)

- Log only, nothing else changes: the `[device]` lines of `CreateDevice` and `Reset` now also give the multisample type and
  quality, the swap effect, the depth buffer, the flags and the presentation interval, the result of `CreateDevice`, and the
  parameters as Direct3D leaves them. It is to see what the game asks for at each choice of the Anti-Aliasing list of its
  configuration window (the saved index is at +0xB8 of its settings block, `Docs/SavedSettings.md`).

### 0.6.36r - 30 November 2026 (test build, not a release)

- Clean-up, nothing else changes: the fog tests `[Debug] FogHidePassKey`, `FogStepKey` and `FogStepBackKey` (hiding a pass
  or the draws after the first L, to find what drew the black square) are gone, with the pass list, the draw records and
  the dump of the matrix in c0..c3 they needed; the hooks on SetVertexShader, SetPixelShader and the draw calls are
  installed only where `[Fog] Colour` needs them. `LogFog` still logs the fog states, the constants c50 and c51 and the
  summary; the radial fog's lines stay. A leftover key in a user's ini is ignored.
- The Still Open list is brought up to date: the Ties That Bind controller and the button icons were proven in play in
  0.6.32, and Ties That Bind under DSOAL has its EAX reverb (0.6.30).

### 0.6.36q - 30 November 2026 (test build, not a release)

- Fog: `[Fog] Scale` multiplies the fog's distance, the level's own or `Distance`'s: 2 reaches twice as far, 0.5 half as
  far, the start moves with it (the ramp is kept), and the exp and exp2 densities follow it. One number for every level and
  for both games, where `Distance` needs the editor's value of each level. The game's write-back of the block it read
  (with our end in it) is not scaled twice.

### 0.6.36p - 30 November 2026 (test build, not a release)

- Fog: radial exp and exp2 of 0.6.36o were refused by Direct3D for every shader (0x8876086C, so the game's own fog stayed):
  the instruction code of `expp` in RiotVertexShader.c was 0x26, and it is 78 (0x4E), as `D3DSIO_EXPP` in the SDK's
  d3d9types.h says (`logp` is 79). The codes the rewriter uses are now checked against that header.

### 0.6.36o - 30 November 2026 (test build, not a release)

- Fog: `[Fog] Type = radial` now works with `Mode = exp` and `Mode = exp2` too. The exponential is made in the vertex
  shaders (`expp`, the 1-slot 2^x of vs_1_1; `exp` costs 10 slots there), with the factor `S` kept in the constant `c60`
  together with the projection's scales, so the fog is e^-(density x distance), or its square for exp2. `Density` and the
  default (2 per cent left at the end of the shader's fog) are as in the table fog. They need 5 (exp) or 3 (exp2) more
  slots instead of 4, so 30 (exp) or 17 (exp2) of the library's 989 shaders keep the depth fog, 23 with linear.
- In 0.6.36n's test, the radial linear fog gave 8 to 15 per cent more fog at the edges of the screen than the planar one
  (measured on the pixels of two prints from the same spot) and the same at the centre.

### 0.6.36n - 30 November 2026 (test build, not a release)

- Fog: `[Fog] Type = radial` computes the fog on the distance to the camera instead of the depth in front of it, so a
  thing at the edge of the screen has the same fog as one at the centre that is as far away. It rewrites the fog line of
  the game's vertex shaders as they are made (one `mad` becomes five instructions, which need 4 more of the 128 slots, `r9`
  and the constant `c60`, which RiotFix keeps up to date from the projection in `c0`..`c3`). Of the 989 shaders of the
  game's library 966 take it in a test outside the game; the 23 that have no room, and any that Direct3D refuses, keep the
  planar fog, and the log counts each kind. It works with `Mode = linear` only for now. `Distance`, `Ramp` and `Colour`
  apply as before.

### 0.6.36m - 30 November 2026 (test build, not a release)

- A measurement, nothing changes in the game. `[Debug] LogVertexShaders=1` (new module `RiotVertexShader`) walks every
  vertex shader the game gives to `CreateVertexShader` and writes a summary after 120, 600 and 3000 frames: how many are
  made at start-up and how many later, how many write the fog output and with which instruction, at most how many slots
  one uses (vs_1_1 allows 128), and which temporary registers and constants no shader touches. It is for the radial and
  height fog of `Docs/Graphics.md`, which need the fog line of the shaders changed.
- With `LogFog=1` the log also holds `c0`..`c3` (the matrix the fog is computed through) and, once, the 128-register block
  the game writes from `c0` each frame, without its all-zero rows.

### 0.6.36l - 30 November 2026 (test build, not a release)

- Fog: `[Fog] Mode` = `linear` (the game's own, default), `exp` or `exp2`, and an optional `Density`. The two exponential
  modes use the device's table fog in place of the shader's linear fog; both changed the picture in play (level 1a), and
  `Distance` is where the fog is 98 per cent complete. `[Debug] FogTable` and `FogTableDensity` are gone. The linear
  table is left out: in the 0.6.36k run it read FOGSTART and FOGEND, and the game wrote values like -2.5e9 and 2.3e8
  into them from frame 991 on.

### 0.6.36k - 30 November 2026 (test build, not a release)

- Fog test: `[Debug] FogTable` (1 exp, 2 exp2, 3 linear) turns on the device's table fog (FOGTABLEMODE) in place of the
  shader's linear fog, with the start and end of c50 (linear) or a density (`FogTableDensity`, default 98 per cent fog at
  the shader's end). Which space the table's depth is measured in is not known; linear tells it.

### 0.6.36j - 30 November 2026 (test build, not a release)

- Fog: with `[Fog] Colour` set, the clear of the game's scene render target takes the fog colour, but only while the
  level's fog constant is being written (this frame or the one before), so menus, the loading screen and the logo keep
  their own. The back buffer is no longer touched: 0.6.36i turned the bars of the 4:3 logo screen red. 0.6.36i showed
  in game that the black square at the end of the D-Block corridor is a part of the screen where nothing is drawn: with
  the fog off it was the clear colour (red), with the red fog it disappeared.

### 0.6.36i - 29 November 2026 (test build, not a release)

- Fog test: with `[Fog] Colour` set, the clear of the game's scene render target (colour + depth + stencil, black, once a
  frame) also uses the fog colour. 0.6.36h showed the back buffer is cleared only at start-up, so 0.6.36g never touched
  the clear that fills the screen where nothing is drawn (the black square in the D-Block corridor).

### 0.6.36h - 29 November 2026 (test build, not a release)

- Fog test: the fog summary (at 600 and 3000 frames, `[Debug] LogFog=1`) lists every kind of Clear the game makes
  (back buffer or another render target, flags, the game's colour), with how many times and the first frame. 0.6.36g
  showed the back buffer cleared in red at start-up, yet the black square stayed; this shows what the game clears while
  playing.

### 0.6.36g - 29 November 2026 (test build, not a release)

- Fog test: with `[Fog] Colour` set, clears of the back buffer use the fog colour (other render targets, such as the
  shadow textures, keep theirs). Tests whether the black square at the end of the D-Block corridor is a part of the screen
  nothing is drawn on. The first 8 clears are logged.

### 0.6.36f - 29 November 2026 (test build, not a release)
- The pass and draw-limit tests write the time of day into their log lines, to match a screenshot (its file name has the time) with the limit set when it was taken.

### 0.6.36e - 29 November 2026 (test build, not a release)
- Draw limit test: the log named the two draws at the edge the wrong way round (the last one made and the first one left out). Fixed.

### 0.6.36d - 29 November 2026 (test build, not a release)
- `[Debug] FogStepKey` and `FogStepBackKey` (with LogFog=1): only the first L draws of each frame are made, and the keys move L
  (Shift 10, Ctrl 100); the log names the draw at the edge (pass, vertex shader, primitive count). To find the draw behind the black square.

### 0.6.36c - 29 November 2026 (test build, not a release)
- `[Debug] FogHidePassKey`: with LogFog=1, a key walks through the fog passes hiding one at a time (to find which pass draws the black square).
- Log: the block the game writes back no longer says "the game's fog" when it holds our values.

### 0.6.36b - 29 November 2026 (test build, not a release)
- Fog colour: `[Fog] Colour` is now applied per draw. The 0.6.36a log showed the game's grey (0x7F7F7F) is only used by
  DESTCOLOR * SRCCOLOR passes and black by everything else, so the colour is replaced for ordinary passes only
  (additive, ZERO * SRCALPHA and DESTCOLOR * SRCCOLOR passes keep the game's forced colour).
- Pass log: passes are told apart by fog, colour and blend only (shaders just noted at first draw).

### 0.6.36a - 29 November 2026 (test build, not a release)

- `[Fog] Distance` and `Ramp` replace `Start` and `End`, in the units of the level editor's Sky Properties. The measurement
  behind it: the game's `FOGSTART` was 0x470FFFFF, the float bits of `end - 0.6 x end` and not of `0.4 x end`, so the start is
  the end minus p3 times the end: p3 is the length of the ramp, not the place where it starts (the editor's label
  "Start (x end)" looks inverted). The end is p2 x 2048 (45 gave 92160 on the levels that share that Sky Properties; one
  value of p2 so far). The log now says what each level gives, to compare with the editor.
- `[Debug] LogFog` also lists the kinds of pass the game draws (vertex and pixel shader, fog on or off, fog colour, blend,
  z write) with how many draws each had, to learn which pass the grey fog colour belongs to.

### 0.6.35d - 29 November 2026 (test build, not a release)

- `[Fog]` proven in play on 0.6.35c: with `Start=18432`, `End=46080` and `Colour=FF0000` the fog came closer and the distant floor
  turned red, so the fog moves by rewriting c50, with no shader touched.
- The 0.6.35c log also showed a 128-register write from c0 once a frame, carrying c50 with the replaced numbers; the
  replacement now takes a write of any length (it was 64 registers at most), so a block holding the game's own numbers
  would not slip past it.

### 0.6.35c - 29 November 2026 (test build, not a release)

- Measured in the 0.6.35b log (The Suffering, a level): the game writes c50 as (start, end, 1 / (end - start), end /
  (end - start)) = (36864, 92160, 1.80845e-05, 1.66667), the numbers of the linear fog `xvsHeaderFog.vsh` computes; the fog
  colour is switched between 0xFF7F7F7F and black several times a frame; FOGTABLEMODE is never set; FOGVERTEXMODE is 3
  and FOGDENSITY 1, once each.
- `[Fog] Start`, `End` and `Colour` (new, all empty by default): the game's own fog with those numbers replaced, by
  rewriting the write to c50 (only when it agrees with 1 / (end - start)) and the colour. A test of whether the fog can be
  moved without touching a shader.

### 0.6.35b - 29 November 2026 (test build, not a release)

- `[Debug] LogFog`: the first log lost what it was for. The game switches FOGENABLE off and on twice a frame, which used up
  the one budget of lines before FOGSTART, FOGEND, FOGDENSITY and the later writes to c50 and c51 were logged. Each state
  now has a budget of its own, every line says its frame, and a constant's line says how many registers the write covered.
- `[Debug] FogOff=1`: keeps FOGENABLE at 0 whatever the game asks. A test, so that one view taken with and without it shows
  whether the fog the game sets is visible at all.

### 0.6.35a - 29 November 2026 (test build, not a release)

- `[Debug] LogFog=1` (new module `RiotFog`): a measurement for the fog work of `Docs/Graphics.md`, which changes nothing.
  It writes the fog render states the game sets and every write to the vertex shader constants c50 and c51, then a
  summary after 600 and 6000 frames. It is also the first use of `RiotDevice`, so the log line "[fog] SetRenderState and
  SetVertexShaderConstantF watched: ok" is part of the test.

### 0.6.34a - 29 November 2026 (test build, not a release)

Cleanup, no intended change in behaviour. Removed the measuring and test options of closed investigations from the
code and the ini files: `ForceCode`, `NameStringId`, `AppendRows`, `[Debug] DumpStrings` and `[Debug] LogHintExpander`.
`TtbLook` now defaults to `0x401,0x402,0x3F9,0x3FA` in the code and is an active line in RiotFix.TTB.ini; `[Testing]`
is gone from the templates (its options moved to their own sections); the options that only make sense as a fix
(`NativeDevice`, `FixHintDeviceList`, `PadInHints`) and the old `[Debug]` switches are no longer listed, and keep
their defaults when absent.

Dear ImGui is parked: the `[Gui]` window, its sources (`RiotGui*`), `Docs/ImGui.md` and `Vendor/` moved to `Parked/Gui/`, and
the build scripts no longer look for `Vendor/imgui`. Nothing in the game depends on it any more.
To confirm in play: menus, hints with icons, rumble, map, aim assist and TTB camera.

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
  is the one to use; the reverb through EAX there was judged good by ear.
- The interface sound `5_0001` (1.14 s) is never played on the main menu, with or without RiotFix or DSOAL: the game
  does not ask for it. Which action should play it is not known.

- Wide screens: parts of the scenery vanish at the sides (the cells of the first level, for example), only outside
  4:3. The two attempts so far (widening the culling and forcing portals open) did not fix it.
- A separate first-person field of view does not exist in The Suffering yet.
- Fog (`[Fog]`, 0.6.36): with `Type = radial` the vertex shaders too long for the extra instruction slots keep the planar
  fog (23, 30 and 17 of the 989 in The Suffering for linear, exp and exp2; how many draws they make is not known). In
  Ties That Bind the radial fog is accepted by Direct3D for all 1203 shaders but showed only a small difference in the
  one test, and the factor 2048 between the editor's distance and the game's units is not confirmed there.
