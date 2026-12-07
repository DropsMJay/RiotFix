# RiotFix — what has been fixed and added

Everything RiotFix does in both games (The Suffering and Ties That Bind), by subject, in a player's terms.
The technical detail (addresses, measurements, option names) lives in LEIAME, README and the rest of Docs/.
No game file is changed: everything happens in memory while the game runs.

## 0.6.52c (on top of 0.6.52b) - test build, launcher

This adds the launcher and puts the ini's comments in order for it. The only change in the game's code is a default: `iEngineReverbBoost` is 1000 now (2500 before), in the code and in the three inis. The version number moved only because the package did.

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
