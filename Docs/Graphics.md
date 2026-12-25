# Graphics: what could be added, and what each would cost

A planning document, not a record of work done. Every effect below is judged against what has actually been
measured in the two games, and each entry names the one unknown that would change the estimate. Difficulty is
in the same spirit as the changelog: what it would take, in plain terms.

## What the engine gives us to work with (measured)

- **Direct3D 9.** `Direct3DCreate9` is the only renderer. The device is reachable: the renderer object lives at
  `[0x6DD650]` and keeps the device at `+0x268`, which RiotFix already reads.
- **Render to texture already works.** RiotFix hooks the renderer's begin and end (slots 12 and 14, `0x49AF40`
  and `0x49B0F0`) for the shadow pass and supplies its own depth surface when the target is larger than the
  screen. Any effect that needs an off-screen pass inherits this.
- **The engine's own shaders are shader model 1.** Sources are text in `xvsh\`, `vs.1.0` / `vs.1.1` and
  `ps.1.0` to `ps.1.4`, stitched from templates into `ShaderLibrary.bin` with handles in `CachedVSHandles.bin`.
  Those caches are validated by a version float at `0x58C9B4`, **not** by the source files, so editing a `.vsh`
  changes nothing until both `.bin` files are deleted.
- **But D3DX is linked in and knows shader model 2.** `SUFFERING.EXE` carries the version strings `ps.2.0` and
  `vs.2.0` beside the 1.x ones, with `D3DXPSGP` and `D3DXDoNotMute`. So a shader of ours is not held to the
  engine's limit, and needs no `d3dx9_**.dll` on the player's machine. Where the assembler's entry point is has
  not been found yet - that is the first piece of work for anything in the shader tiers below.
- **Radial fog is already written and commented out** in `xvsHeader.vsh`.

## The black-and-white shader is already here (measured)

Reverse engineering for the colour work started at the cheat named Murnau Mode and landed somewhere better.

The engine loads its shaders at startup from a table of names in `.rdata` running `0x58F158` to `0x58F1A7`,
twenty entries, walked by two loops at `SUFFERING.EXE+0x4355B0` and `+0x435650`. The first eighteen are the
vertex shaders; the **last two are pixel shaders**, and they are:

```
0x58F1A0  xvsh\xpsBW_PC.psh        -> handle stored at <renderer> + 0x1016C
0x58F1A4  xvsh\xpsSetAlpha00.psh   -> handle stored at <renderer> + 0x10170
```

So the black-and-white pixel shader is compiled and held in a slot **on the PC**, every run, named for this
platform. Nothing in the executable mentions it by name anywhere else - it is reached only through that
handle - which fits a cheat switching it on and explains why no amount of searching for a colour feature found
one.

**Confirmed in play (0.6.14).** Writing 1 to `[0x6DD650] + 0x134` every frame draws the scene in black and
white, and the heads-up display keeps its colour - so the shader is on the **scene pass**, not on the finished
frame. That is better than a post-process for our purposes: an effect attached here reaches the world and
leaves the interface alone, with no mask and no second pass. The field is also what the game's own security
monitors use, which is why the shader survived into the PC build with a `_PC` name.

Two things follow, and they change the plan above for the better.

- **The engine already has a place to put a pixel shader over the scene.** Whatever draws with the handle at
  `+0x1016C` is the path a colour effect of ours should use, rather than a post-process pass bolted on from
  outside. Finding that draw is the next piece of work.
- **It is the shortest route to seeing our own shader on screen.** A handle in a known slot can be replaced
  with one of ours, which sidesteps finding D3DX's assembler entry for the time being.

Still unknown: which object the loader is working on (the handles are at a fixed offset inside it), what turns
the shader on, and whether the cheat that should do so reaches the PC at all - the sequence was tried in play
with RiotFix's pad and nothing happened.

## Shaders are text on disk, and that is the whole route in (measured)

The loop at `0x435650` builds a path and opens the file with `CreateFileA` - the arguments are visible at
`0x43566D`: read access, share 1, `OPEN_EXISTING`. So the engine reads its shaders as **plain text at run
time**, from `xvsh\`, and hands them to the D3DX it carries. `xvsh\xpsBW_PC.psh` is 324 bytes and reads in
full:

```
; XBOX PIXEL SHADER: Black and white, in one instruction!
ps.1.0

def c0, 0.3f, 0.55f, 0.15f, 1.0f  ; NTSC standard calls for unequal power distribution to R-G-B
tex t0

dp3 r0.rgb, c0, t0   ; multiply and add c0 with texture color to give us grayscale
mov r0.a, t0.a       ; retain texture alpha
```

There are two of them: `xpsBW.psh` declares `xps.1.1`, the Xbox dialect, and `xpsBW_PC.psh` declares `ps.1.0`.
Both shipped in the PC package. The weights are the NTSC luminance ones - the colour-space conversion this
project wants, already written by the authors.

**What this means.** A shader of ours does not need the D3DX entry point found, and does not need bytecode
written by hand. It needs text. And because RiotFix never changes a game file, the way to deliver it is to
intercept the read and hand back our own source, letting the engine's own compiler do the work exactly as it
does for its own shaders. The declared version can be raised in that text; the profile table proves the
linked D3DX knows `ps.2.0`.

**The cache does not touch this path, and the assembler is found.** The loop opens the file only to see that
it is there and closes it again at `0x43569C`; the work is done by `0x4EA48A`, called with the file's name -
`D3DXAssembleShaderFromFileA`. Inside it, `0x4F7476` reads the file into a blob and `0x4FC124` assembles.
The result goes straight to the device's `CreatePixelShader` at `0x4356D7`. So **pixel shaders are assembled
from text on every run, with no library or cache in the way**; `ShaderLibrary.bin` belongs to the stitched
vertex shaders, which is also why it is 1.2 MB and the two pixel shaders are a few hundred bytes of text.

### The route for a shader of our own (working, 0.6.18)

**Do not call the assembler.** Two builds did, using the six arguments its call site pushes, and both crashed
the game; `ret 0x18` confirms six, yet it returns success and leaves text from the file's own path where the
buffer should be, so the last two parameters are not what the call site suggests. The route below avoids it.

1. Write the source to a file in the temporary folder. The game's own folder stays untouched.
2. Point one name in the engine's shader table at it - `0x58F1A0`, the entry for `xpsBW_PC.psh`. The engine
   then opens, assembles and stores the handle with its own code, at its own time.
3. The name must be **relative**: the resolver at `0x4062C0` copies the game's base path and concatenates the
   name, with no case for a drive letter, so an absolute path becomes `C:\game\C:\Users\...`. RiotFix
   builds a climb out of the game's folder instead - `..\..\..\..\Users\...` - which needs both on one
   drive.
4. The field at `[0x6DD650] + 0x134` then turns our shader on, over the scene and under the interface.

Confirmed in play: `..\..\..\..\Users\Marcos\AppData\Local\Temp\RiotFixScene.psh` loaded, assembled by
the game, and drew with saturation and contrast applied.

### What the device accepts in ps.1.4 (measured in play, four captures of one cutscene frame)

Six shaders were written to differ in exactly one feature each, loaded one after another through the reload
key, and the resulting frames measured. Three drew, one did nothing - and a shader that fails to assemble or
to be created leaves the previous one standing, which is why "no change" reads as a failure.

| Feature under test | Shader | Measured result | Verdict |
|---|---|---|---|
| `sub` into a third register (`r2`) | `2 split` | saturation 0.000, pure grey | **works** |
| negated constant as a source modifier (`-c2`) | `3 no third register` | identical to the untouched game, saturation 0.560 | **refused** |
| `_x2` result modifier | `5 contrast by doubling` | mean 45 -> 25, median 42 -> 9, p99 137 -> 153 | **works** |
| the arithmetic alone, nothing exotic | `6 saturation only` | saturation 0.000, pure grey | **works** |

Two consequences:

- **`_x2` is the way past the constant range.** ps.1.4 takes no constant outside -1 to 1, which is what broke
  0.6.19 - it asked for saturation 1.1 and contrast 1.2 directly. Halving each number and letting `_x2`
  double the instruction's result reaches 0 to 2 with every constant legal.
- **0.6.19's structure was never the problem.** The `sub` into `r2` that it used draws correctly. Only its
  constants were out of range, and the failure was silent for the reason above.

### The old route, kept for the record

1. Write the source to a temporary file of RiotFix's own. No game file is touched, which is the rule.
2. Call `0x4EA48A(path, 0, 0, 0, &buffer, &errors)` - the engine's own compiler, so no `d3dx9_**.dll` is
   needed and the declared version can be anything the linked D3DX knows, `ps.2.0` included.
3. `CreatePixelShader` on the device at `[0x6DD650] + 0x268` with the assembled bytes.
4. Store the handle at `0x5CBF20 + 0x1016C`, which is index 0, the slot the black-and-white shader occupies.

From then on the field at `[0x6DD650] + 0x134` turns **our** shader on, over the scene and under the
interface, through the engine's own path. Errors are recoverable and visible: a bad source fails at step 2
with a message, and the slot can be left as it was.

## The vertex shaders and the fog line (decompile of the PIH exe, and the shader library file)

What radial or height fog would have to change is one line of the vertex shaders. Facts:

- The fog line is `mad oFog, -r0.z, c50.z, c50.w` after `m4x4 r0, v0, c0` and `mov oPos, r0` (xvsHeaderFog.vsh). In the
  989 shaders of `ShaderLibrary.bin` (the copy of the file that was read in November; which game it came from was not
  noted) it is the same instruction in every one, the third after the `dcl` lines. They are all vs_1_1.
- The shaders come from two places: the library's bytecode (`FUN_004371c0`, read only; an entry of 0xA00 bytes or more is
  skipped) and, for a key the library lacks, text joined from the xvsh pieces by `FUN_00435810`, assembled (`FUN_004ea708`,
  D3DX) and created (`FUN_00435ef0`). The library is read only while a flag of the engine (bit 0x100000 of the word at
  `[0x6DD650] + 100`) is set. Both end in `CreateVertexShader` (device slot 91).
- `CachedVSHandles.bin` lists 996 (key, type) pairs, all of types 0 to 5; the text path only builds types below 7. So the
  text can make every shader the library holds, and the 7 keys the library lacks are built from text.
- Editing `xvsHeaderFog.vsh` therefore changes only what is built from text, not the 989 of the library.
- Room: the largest shader of the library uses all 128 slots, 23 of them use 125 or more, and none touches `r9` to `r11`.
  A radial line (`mul`, `dp3`, `rsq`, `mul`, `mad` in place of the one `mad`) costs 4 slots more, so it does not fit in those
  23 and would have to leave them with the planar fog (hypothesis: they are the shaders with the most lights).
- `c52`, `c53` and `c60` to `c79` are never read by any of them, so there is room for numbers of our own.
- Measured in play (0.6.36m, level 1a): 996 shaders are made before the first frame and 28 more during play, all vs_1_1 and
  all with that fog line; the first two rows of `c0`..`c3` have the lengths 1.51084 and 3.12317 in two draws with different
  cameras, the other two rows are unit vectors, and in 4 samples row 2 is row 3 less 32 (z = w - 32: near plane 32, far plane
  at infinity). Deduction: those two lengths are the projection's x and y scales.
- Radial fog (0.6.36n, `[Fog] sType = radial`): `mul r9, r0, c60` with `c60` = (1 / x scale, 1 / y scale, 0, 1), `dp4 r9.x, r9, r9`,
  `rsq r9.y, r9.x`, `mul r9.x, r9.x, r9.y` and `mad oFog, -r9.x, c50.z, c50.w` in place of the one `mad`. Four slots more, so
  23 of the 989 do not take it. Done in `CreateVertexShader` (RiotVertexShader.c), the scales kept by RiotFog.c. Not tried
  in play: with the same camera the pixels at the edges of the screen have 8 to 15 per cent more fog than with the planar
  fog and the centre the same (two prints, `fDistance=20`).
- Radial exp and exp2 (0.6.36o): `expp` (vs_1_1: 2^x in dest.z, partial precision, 10 bits, 1 slot; `exp` is 10 slots)
  after the same `mul` and `dp4`; c60 = S * (1 / x scale, 1 / y scale, 0, 1) with S = density * log2(e) (exp, after
  `rsq` and `mul` that make S * distance) or density * sqrt(log2(e)) (exp2, the dot product is already (S * distance)^2).
  oFog = 2^-x by `expp r9, -r9.x` and `mov oFog, r9.z`. 959 (exp) and 972 (exp2) of the 989 take it in the test outside the game.
  0.6.36o used 0x26 as the code of `expp` (it is 78 = 0x4E, `D3DSIO_EXPP` in d3d9types.h) and Direct3D refused every one of them
  (0x8876086C); the game's fog stayed. Fixed in 0.6.36p, not tried in play yet.

## Anti-aliasing: the game's list does nothing (measured, The Suffering)

- The configuration window's Anti-Aliasing list (None, 2x, 4x, 6x; the four strings are always added, with no check of the
  video card) stores its index at +0xB8 of the settings block (0x5C6C40, saved as SettingsDX105).
- With 6x chosen (index 3 in the game's memory), the log of 0.6.36t shows multisample type 0, quality 0 in the presentation
  parameters of `CreateDevice` and of both `Reset` calls, windowed (1680x1050) and full screen (1920x1080), and
  `multisample 0` for the render to texture. The method that builds the parameters for `CreateDevice` (renderer vtable
  entry 25, 0x49D380) zeroes the structure, sets only the swap effect (discard), windowed and the automatic depth buffer,
  and never writes the multisample fields. Screenshots with None and with 6x were compared and show no difference.
  This is why PCGamingWiki says native anti-aliasing is broken. The Ties That Bind was not measured.
- Not known: whether the game reads the index anywhere else (the search for the readers of debug option 0x89 was not
  finished), and what its 16x of The Ties That Bind does.
- 0.6.37 adds `[AdvancedVideo] sMSAA`, off by default, which puts a multisample type in the parameters. Putting it
  there is not enough, and the log of the test builds shows why (The Suffering, 1024x768 and 1920x1080):
  - The game draws its scene (161 to 178 draw calls) into a texture as big as the screen (format 21, A8R8G8B8, no
    multisampling), then draws other small targets (1024x1024 for the security monitors, 256x256), then draws the screen
    texture and the HUD onto the back buffer. A texture cannot be multisampled, so with only the back buffer multisampled
    the picture has nothing to smooth. The screen-sized target is replaced by a multisampled surface of the same size and
    format (`CreateRenderTarget`), and resolved with `StretchRect` into the game's texture when the game leaves it, copies
    from it, or presents.
  - The game remembers the target that `GetRenderTarget` returned and sets it again after a 1024x1024 pass, so the stand-in
    itself comes back to `SetRenderTarget`; if that is not recognised the later draws are never resolved and parts of the
    scene do not render.
  - A multisampled depth buffer cannot be used with a target without multisampling (Direct3D refuses the draws), so the
    smaller targets get a depth buffer of their own. When the game goes back to the back buffer with it, its own depth
    buffer, which nothing cleared in that frame, is cleared; with garbage in it the HUD parts that test depth vanished.
  - Copies from a multisampled surface that fail are written to the log. A depth buffer made this way cannot be read as
    a texture; effects that read the depth would need one made as a texture with the depth-stencil usage.
- The pause menu's doubled text is the game's own effect, not a result of anti-aliasing.
- Not yet tried: Alt+Tab or a resolution change with it on, The Ties That Bind.

## Shadows are projected textures (read in Ghidra, The Suffering)

Proven by reading: every caster gets a square X8R8G8B8 render texture (`ShadowMgr::Add` 0x492AF2, texture made by
0x4CB600 with flags 0x480001, size capped at 256 by the `cmp ebp,0x100` at 0x4CEF36, see `[AdvancedVideo] iDynamicShadowsResolution`). The
receivers are drawn again with `xvsShadowBackfaceCull.vsh`, which computes only the colour: a fixed colour (c80) whose
alpha is clamp((N.L + 0.3) / 0.7) times three plane tests (c57 to c59); c55 is the light direction. The shadow option is
the byte at 0x5C6D00 (settings block +0xC0): 0 none, 1 player only, 2 characters, 3 all.

The stencil states the game sets are not shadow volumes: the engine defaults (0x49B810) keep stencil on, ALWAYS, ref 1,
REPLACE on pass, and 0x49C030 turns the stencil into an alpha mask for the HDR bloom (0x48D0A0, a 7-tap blur at 256 to 32).
No INCR, DECR, INVERT or Z-fail operation can be set through the game's own setters.

Consequence (deduction): a soft shadow is a blur of the shadow texture; PCSS proper needs a depth the game does not keep.
Not yet known, which 0.6.37a measures: what the silhouette looks like in the texture, whether it touches the edge, and
which sampler states the receivers use (`[Debug] iShadowDump`, `iShadowDraws`).

### What the texture holds, and who receives it (measured, 0.6.37a to 0.6.39)

Measured with `iShadowDump`: the texture is a flat two-colour silhouette (0x000000 and 0x7E7E7E, nothing in between), so
there is no depth in it and no true self shadow is possible. Soft shadows (`[AdvancedVideo] fSoftShadows`) blur it when the game
leaves the render target. The receivers are drawn with ZENABLE, ALPHATEST, SRCALPHA/ONE and REVSUBTRACT, no pixel
shader, in two vertex-shader classes: objects (92 tokens, strides 12/12/8) and scenery (98 tokens, 12/12/0).

Receiver chain (proven: return addresses plus the pasted code). `FUN_004A1A50` fills five lists and calls `FUN_004CF000`,
which per caster calls `FUN_004CE1A0(record, caster, lists)`. Objects (list 1) go `FUN_004CE050` -> `FUN_004930F0` ->
`FUN_004986F0` -> `FUN_0049C7D0` -> `FUN_0049C630`; scenery (list 0) goes `FUN_004A8FD0` -> `FUN_00499C20` ->
`FUN_0049C7D0`. In list 1 a candidate is skipped when (assembly at 0x4CE6F7 to 0x4CE73B): it is the caster (`jz` 0x4CE6FD);
`[+0xC]` lacks bit 2 (0x4CE710); `[+8]` lacks 0x2000000 (0x4CE71D); it is outside the shadow's plane set
(`FUN_004D9BF0`, 0x4CE72F); `[+8]` lacks 0x400 (0x4CE73B).

Measured with Cheat Engine, NOPs over the six-byte `jz`s, one at a time: 0x4CE710 and 0x4CE73B change nothing seen;
0x4CE71D takes receiver draws from 17,990 to 50,306 in 3000 frames (peak 18 to 47 per frame), with shadows on gratings,
chairs and characters, no crash. All three together crash at 0x48FA54 (`mov eax,[edi+0x28C]`, edi = 0). Deduction: the three
tests protect each other, an object without bits 2 and 0x400 has no mesh to draw, so only 0x4CE71D is released
(`[AdvancedVideo] iObjectsReceiveShadows`, 0.6.39).

Where the bit comes from (read in `lvl_ReadInstance`, 0x45A736): `[obj+8]` bit 0x2000000 is copied from the level instance's
flag 0x800 when it carries the override 0x1000, otherwise from bit 1 of the template's flags. It is level data, not a rule
by object type. Not known: its real meaning (`FUN_00470B70` at 0x470D99 tests it for something that is not a shadow),
and the skinned draw path `FUN_0048D9B0` (`+0xBC != 0`), which was not read.

Retracted along the way: the addresses 0x4E2807, 0x466683, 0x4DD43D, 0x499022 and the SEH pointers 0x581498 / 0x5812A6 are
stack residue, not callers of a draw; `FUN_004D9BF0` is a plane-set test, not a degenerate-box test; a shader's number in the
trace depends on creation order in each session and says nothing about the object class.

## The character's shadow on walls, tried and dropped (The Suffering, 0.6.74a to 0.6.74f)

The idea: carry the game's shadow of a character onto surfaces it leaves unshadowed (the yard's brick walls). It was built, run in play and taken out again in 0.6.74g. What was learned stays here.

**What the game does (measured).** One shadow pass per frame draws the casters (a character) into a shadow texture; then 12 to 21 receiver draws put it on the scene. The receivers are the draws whose vertex shader reads c55 to c59: c0 to c3 is the object matrix times the camera, c4 and c5 are the texture's u and v rows from the object's position, c80 is the shadow's colour (0.247 grey). The blend is SRCALPHA / ONE with REVSUBTRACT. The frame order is the whole opaque world, then the shadow pass, then the receivers, then the blended draws. The floor, the pillars, the office's wall and the blood decal mesh are receivers.

**What was built.** A screen-space pass inside the volumetric fog's pass, after the ambient occlusion: from the receivers' c0 to c5 and the camera's c0 to c3 (the set most other draws keep) it worked out per pixel, from the depth, where the point falls in the shadow texture and how far behind the character it is along the light, and subtracted c80 x the texture's alpha. To avoid darkening twice it copied the render target at the first receiver draw and compared it with the fog pass's copy (after the receivers): what the game had taken off was discounted, so the result was the larger of the two. The shader was ps_2_x by hand; the driver refused one version of 212 dwords (`0x8876086C`) and took the 203-dword one.

**What the tests showed.** The silhouette and the position test (the half-space behind the character's legs) did land on the brick; the discount worked (no double darkening on the floor, the pillar, the office's wall). But with the effect off and `iObjectsReceiveShadows=1` the same silhouette was on the brick in the same pose, so in that setting the bricks are receivers already and the pass added nothing visible. The debug view that showed the game's own darkening (the difference between the two copies) was dark on the bricks, and that contradiction was never explained.

**Not tried.** The same pose with `iObjectsReceiveShadows=0`: if the bricks get no shadow then, the idea would still have a use for anyone who does not use that option.

**Limits it had.** Only the last shadow pass of a frame; a frame with no receiver near the texture's middle drew nothing; no surface normal (a surface facing away from the light got the shadow as well); the light's direction taken as pointing down.

## The flashlight, per pixel (measured in both games, 0.6.40 to 0.6.42)

The game never lights a pixel: every scene draw is fixed function in the pixel stage (stage 0 texture x diffuse, in Ties That Bind a stage 1
that adds the result to itself, a gain of 2), and the light is added per vertex by the vertex shader. On a coarse floor mesh that makes the
flashlight's pool a diamond. Read from the vertex shaders' bytecode (dumped with `[Debug] iShaderDump`, turned into text by
`Tools/DisassembleVertexShader.py`): the light block of the spot is three registers, c[K] = position and intensity, c[K+1] = direction and
falloff, c[K+2] = colour and near plane, with K = 8 to 22 in steps of 2 depending on the shader. The formula is
`I = intensity * axial^2 * max(1 - falloff * axial^2, 0) / radial^2`, no cone edge (the light falls off as 1 / tan^2 of the angle), times
`dot(N, -dir) * c30.x + c30.y` and zero behind the near plane; Ties That Bind also takes `min(I, c30.z)`. A vertex shader that has this
block means the object has a spot light.

What RiotFix does (`Source/RiotPixelLight.c`, `[AdvancedVideo] iPerPixelLightning` (0.6.67b: it replaced `iFlashlightPerPixel`)): the vertex shader is rewritten at `CreateVertexShader` (the
closing `mad` writes r11 instead of r2, and `mov oT1, v0` / `mov oT2, v3` send position and normal on); a ps_2_0 shader of our own
(`Tools/Shaders/SpotLight.psh`, assembled offline by `Tools/AssemblePixelShader.py` because the engine's assembler crashes and no compiler is
shipped) recomputes the formula per pixel and applies the fixed stages itself. A draw whose stages the shader cannot reproduce gets no
flashlight (the log counts them: 8 per cent in The Suffering, none in Ties That Bind in the scene tried).

What this ps_2_0 refuses (measured with eight, then twelve, then ten, then eight probe shaders): `sub`; a swizzle that is not the identity
and not one repeated component (`.xyzz` refused, `.x` and `.w` taken); `dcl t1.xyz` followed by a whole read of t1. Taken: `add` with a negated
source, `nrm`, `cmp`, `rcp`, `max`, `min`, `dp3`, `mad` with two constant components, partial write masks. Vertex shader 1.1 allows one
constant register per instruction and 128 slots, and the fog rewrite already uses 4.

Not yet known: the Ties That Bind picture next to the original, the 8 per cent of draws, the second spot block in the shaders that have two
(only the first is changed), and what the projected pass of Ties That Bind (`xvsLightMapProjection`, colour write alpha only) is, which is
the likely route for its shadows.

### Where the light's coordinates come from (read in Ghidra, The Suffering: 0x4CFF10 and 0x436500)

`FUN_004CFF10` builds each object's light list (up to 8 records of 0x44 bytes); `light_UploadShaderConsts` (0x436500) sends it to the vertex
shader with the device's SetVertexShaderConstantF (vtable +0x178). Read, not measured:
- With no object transform (`param_10` null) the light's world position is copied as it is: object space is world space, which is the scenery.
  With one, the position is the world position minus the object's translation (+0x30, +0x34, +0x38), then turned by the object's matrix, and the
  ranges are scaled by the object's scale (+0x40); the spot's direction is turned by the same matrix. That is why only some draws see the same light
  coordinates (0.6.43b: 39 of 98 draws in one frame).
- The spot record holds position, direction, colour, intensity, the falloff, the near plane, and also a full cone angle `2 * atan(R / (S + L))`
  and a reach (fields 0xF and 0x10, not used by the vertex shader).
- Register layout confirmed: directional lights from c8 in pairs, point lights in pairs, spots in threes (position + intensity, direction + falloff,
  colour + near plane); c30 = (1 - y, y) where y is 0 for an object with a skin instance and a constant (0.5 measured) for the others; c80 ambient;
  c53 to c59 the shadow receiver (c55 light direction, c57 to c59 the three clip planes).
- A second mode (`param_8` not zero) reduces spot and point lights to directional ones on the CPU, with a distance test; which draws use it is not
  yet known.

### The constants the engine sends per draw (read in Ghidra, The Suffering: 0x437520, 0x436030, 0x436AF0, 0x48FAB0)

Read, not measured (the first line is also measured: the matrix is the same in every draw of a frame that shares an object transform, 0.6.43a):
- `FUN_00437520` (shader path only, once per object draw) writes **c0 to c3**: a 4x4 matrix built from the camera and projection
  (`FUN_0049AB30`) and multiplied with the object's transform (an argument), transposed, sent with `SetVertexShaderConstantF(0, matrix, 4)`.
  The same function writes **c50** (the fog vector, from the device interface +0x78), **c54** (the camera in the object's space: camera minus the
  object's translation, turned by the object's matrix) and **c83** (a fixed vector of the game, brought into the object's space the same way).
  With no object transform the two vectors stay in world space and the matrix has no object part (the scenery).
- Object transform layout (`FUN_0047BC40`, `FUN_004D8060`): rotation in floats 0-2, 4-6 and 8-10 (rows of 4), translation in 12-14 (+0x30 to +0x38),
  a scale per axis in 16-18 (+0x40 to +0x48). Deduction: the stored scale is the inverse of the model's, and the rotation rows carry the model's scale,
  so a direction keeps its length and a position comes out in the object's units.
- `FUN_00436AF0` counts the object's lights by kind into flag bits (directional from bit 2, point from 6, hemisphere from 10, spot from 14; four bits
  each) and sets the default ambient colour 0xFF7F7F7F; those flags pick the vertex shader. `FUN_00436030` only stores the shadow receiver's data
  (flag 0x40000000), which `light_UploadShaderConsts` sends as c55 to c59.
- `FUN_0048FAB0` builds a draw's state flags from its material and, when the material blends by alpha or has bit 2, calls
  `SetRenderState(60, colour)`: D3DRS_TEXTUREFACTOR, the colour from the material with its alpha scaled by the material's and the object's scale.
  Deduction: this is the stage 0 "texture x TFACTOR" (colour arguments 2 and 3) of the draws the per-pixel flashlight leaves to the fixed pipeline.
- `FUN_00496C60` sets a texture on a stage (SetTexture, vtable +0x104; filter through +0x114) and `FUN_004952A0` applies the changed bits of the
  render state; neither touches a matrix.

### The edge of the flashlight's shadow (measured, The Suffering, 0.6.46a to 0.6.46c; proven in play)

- The depth map is R32F, which Direct3D cannot filter in the sampler, so the shader read one texel and a shadow's edge was a staircase of the map's texels. `[AdvancedVideo] iFlashlightShadowFilter` filters it in the pixel shader: the map is read at a grid of texels around the pixel, each compared with the pixel's depth, and the 0/1 results weighted by how much of each texel the kernel covers. 1 is 2 x 2 texels (weights 1 - f, f: an edge one texel wide), 2 is 4 x 4 (weights 1 - f, 1, 1, f over 3, a box three texels wide). The shaders are generated from `SpotLight.psh` by `Tools/MakeSoftSpotLight.py` and need ps_2_x. Checked outside the game against a step edge (50% exactly on the edge); in play, mode 2 looks right and is preferred.
- **Measured, the device** (RiotFix.log, 0.6.46b): pixel shader version 3.0, ps_2_x limits 512 instruction slots, 32 temporaries, flow control 4 static / 24 dynamic.
- **Measured, the refusal:** the first filtered shader was refused by `CreatePixelShader` with 0x8876086C (D3DERR_INVALIDCALL) at its first kernel instruction, `mad r1.xy, r3, c13.z, -c10.x`: two different constant registers in one instruction. With the 0.5 taken through a register instead, both shaders (384 and 611 dwords) are accepted. The one `mad` of the plain shader that has two constants reads the same register twice and was always accepted. The rule that fits all of it: an instruction may read one constant register. (It was not tested with other limits, so it is the rule known to fit, not the documented limit.)

### The x87 precision in the game's thread (measured, The Suffering, 0.6.45l and 0.6.45m)

- Direct3D 9 sets the x87 unit of the thread that creates the device to single precision (24-bit mantissa) unless the device is created with `D3DCREATE_FPU_PRESERVE`. Measured: the log of 0.6.45m says `x87 precision control when the first flashlight draw arrived: 24 bits (single)`.
- Every `double` the plugin computes in that thread is then single precision in practice. Matrices with world coordinates around a million (c0 to c3 of the scenery: translations of 1.2 million) lose it: the inverse of a camera matrix times the matrix itself was off the identity by up to 2050 units, for a draw whose matrix was bit for bit the camera's (0.6.45l). The same code in full double outside the game: 4e-6.
- Seen as one-frame glitches of the flashlight shadow (the map read at the wrong place, then right again), at a rate of a few per minute. With the precision raised to 53 bits around the shadow's matrix work (`_controlfp(_PC_53, _MCW_PC)`, put back afterwards) they are gone: 300 `[glitch?]` lines in 3400 frames became 9, all in draws of other object spaces just after a level load, and the automatic search of a 41 s video found no isolated glitch frame.
- Any other plugin code that does matrix or large-coordinate arithmetic in `double` in the game's thread has the same problem.

## The bloom the game already has (read in Ghidra and tried in play with Cheat Engine, The Suffering, 0.6.53a)

The lamps' halo is a bloom of the lit objects only, picked by a mask, not of the whole picture. How it works, as read:

- `FUN_0049D5D0` (once a frame, reached through the table at `0x593C34`) sets stage 1 off, builds the alpha mask of the lit objects (`FUN_0049C030`, from the stencil), and if the debug table's entry `0x39` is not 0 calls `FUN_0048D0A0` at `0x49D625` with `ecx = 0x5BA0A4`, the bloom object. Then it sets the back buffer as the target, the scene texture (`FUN_0049B640`) and draws it with one large triangle (`FUN_0049BED0`).
- `FUN_0048D0A0` fetches the surfaces of three render targets (`FUN_0048CCE0` makes them: 256 x 256, 32 bits, flags `0x400001`; the bloom object's dwords 4 to 6, each with the Direct3D texture at `+0x64`), and makes four passes of seven taps (a hexagon of offsets `(0,2) (0,-2) (1.75,1) (-1.75,-1) (-1.75,1) (1.75,-1) (0,0)` in texels, grey weights `0x40` three times and `0x48` four times, which add to 480/255), each pass cleared first and drawn with `DrawPrimitiveUP` (FVF `0x1C4`, the vertex builders `FUN_0048CF30` and `FUN_0048CDF0`). The last pass is drawn over the scene.
- The size 256 is the float at `0x6DD0AC`: written once at `0x586040` and read only inside `FUN_0048D0A0` (four reads). The targets' size is the constants `0x100` in `FUN_0048CCE0`. What the sizes `0x40` and `0x20` in the function are for (the later passes, deduced from the index of the pass) was not settled, so a larger bloom texture is not a matter of two constants.
- The bloom object (static, dwords): `[0]` a colour, `0xFFFFFFFF` in the file and in play; `[1]` 2; `[2]` 0; `[3]` 0. When `[3]` and `[2]` are both 0 the function reads the entry `0x39` (only at `0x48D253` and `0x49D610`); if either is not 0 it takes the branch of the entry being 2.

Measured in play (values written with Cheat Engine while the game ran, Paused screen and a lit corridor):

| What was written | What was seen |
|---|---|
| entry `0x39` = 0 | no bloom; the lamps have hard edges |
| entry `0x39` = 1 | the game's bloom, round the lit objects only |
| entry `0x39` = 2 | the bloom acts on the whole scene; the picture blows out |
| entry `0x39` = 3 | the same as 1: the entry is a mode, not a scale |
| `0x5BA0A4` = `0xFF808080` (entry 1) | a much smaller halo: field `[0]` is the bloom's intensity |
| `0x5BA0A4` unfrozen after writing | the game did not put it back |

Tried through RiotFix (0.6.53a and b, same lit corridor, the game's own bloom as the default):

| Setting | What was seen |
|---|---|
| `iBloom` 1, `fBloomIntensity` 0.25 | the lamp halo almost gone; the lens of the wall lamp bright, its grid visible |
| `iBloom` 1, 0.5 | a small soft halo round the bulb and the wall lamp |
| `iBloom` 1, 0.75 | a clearer halo, close to the game's own |
| `iBloom` 2, 0.75 | the picture and the menus washed out, a haze over everything |
| `iBloom` 2, 0.25 and 0.1 | a soft warm veil, a little brighter overall; no halo of its own on the lamps, the menu stays dark |

The doubled text in the main menu is the menu's own effect (it is there with the bloom off). So mode 2 is a veil, not a bloom: deduced, from the pictures and from `FUN_0048D0A0` having no brightness cut as read, that it adds the blur of dark and bright alike. A bloom that takes only the bright parts has to be a pass of our own.

Reads of the three fields seen by the debugger in a scene: `[0]` by `0x48D52F` (once per pass, 4 a frame) and `0x48D5B7` (once a frame, the last draw), `[2]` by `0x48D24A`, `[3]` by `0x48D232`; nothing wrote to them. The table at `0x58CA70` holds thunks (`0x408370`, `0x408380`, `0x408390`) that call methods of the bloom object with `ecx = 0x5BA0A4`; `FUN_0048CDE0` writes `[3]`. Nothing in the scenes watched called them. Not known whether a level script does (`[Debug] iLogBloom` shows it in a log).

Not facts: that the blend is additive, so that the colour is a plain gain (what is seen is the halo getting smaller); what the entry's branch does in the state it sets (`5` with bit 0 cleared against `0` with bit 0 set in the state structure `FUN_004952A0` takes; `5` is also `D3DBLEND_SRCALPHA`, which would fit the alpha mask of the entry at 1 - a deduction); that the veil of mode 2 could be made a bloom without a brightness cut (it was tried in play and it is not one).

What RiotFix does with it (0.6.53a; the module is `Source/RiotBloom.c` since 0.6.53b): redirects the one call at `0x49D625` to a function of its own that calls `FUN_0048D0A0`; `iBloom` 0 does not call it, 2 makes `[2]` 1 for the call, and `fBloomIntensity` multiplies the red, green and blue of `[0]` for the call; the game's values are put back afterwards.

### What picks what glows (read in Ghidra, measured with Cheat Engine, 0.6.53c)

- The mask is the stencil. `FUN_0048FAB0` sets bits 19 and 20 of the draw's descriptor, which `FUN_0049A740` turns into the STENCILPASS operation: a material whose flag word has bit `0x4` set REPLACEs the stencil with 1 (it glows); an opaque one without it (blend 0, `param_5 == 0`, `param_2 == 0`) ZEROes it where it passes the depth test (it hides what glows behind it); the others KEEP. `FUN_0049C030` then writes alpha 0 everywhere and 255 where the stencil is 1 (STENCILREF 1), in the alpha channel of the scene target.
- In the lit corridor (4000 draws, 9 groups) three materials glow: flags `0x5`, blend 0, field 5 equal to 1; one has the tint `0xFF7F6B3F` (`#ffd67e` halved), probably the lamp glass. Flag `0x4` is separate from field 5 = 1 ("unlit tinted"). Not known: which SurrealEd field sets `0x4`; what `param_2` and `param_5` of `FUN_0048FAB0` are.

### The engine's recipe and the blend table

- Three 256 x 256 X8R8G8B8 targets; four passes; seven taps each, each a quad of the source drawn 1:1 shifted by the tap offset with the weight as diffuse, blend mode 2 (SRCALPHA x ONE); the quad's UV is `(extent + 0.5) / 256` (`FUN_0048CF30`: x, y, z = 1e-5, rhw = 1, diffuse, specular `0xFF000000`, u, v). The sizes of the passes (256, 128, 64, 32) are a deduction; the order of the passes is not certain (Ghidra's stack aliasing in `FUN_0048D0A0`).
- `mat_ApplyBlendMode`: 0, 3, default ONE x ZERO; 1 and 8 SRCALPHA x INVSRCALPHA; 2 SRCALPHA x ONE; 4 SRCALPHA x ONE with REVSUBTRACT; 5 ZERO x SRCALPHA; 6 DESTCOLOR x SRCCOLOR; 7 ONE x SRCALPHA.
- Measured at 1920 x 1080 (`iLogBloom=1`, 0.6.53d): the scene target is 1920 x 1080 format 21 (A8R8G8B8, so the mask fits); the back buffer is format 22 (X8R8G8B8); the bloom targets are 256 x 256 format 22, default pool, one level, so alpha reads 1 in the passes after the first (only the first pass is weighed by the mask). The bloom object stayed `colour 0xFFFFFFFF, [1] 2, [2] 0, [3] 0` for the whole session. On 16:9 the square target makes the halo about 15 px wide and 8 px tall, with no brightness cut.

### The bloom of our own (`iBloom=3`, 0.6.53e; tried in the lit corridor, a good halo on the bulb and the wall lamp)

Fixed pipeline, no shader, drawn at the same call (0x49D625) in place of the game's: StretchRect of the scene to half and quarter size (A8R8G8B8, the mask rides in alpha); bright pass `(colour - threshold) / (1 - threshold)` (SUBTRACT with the texture factor, then MODULATE4X), times the mask (SRCALPHA x ZERO) when `iBloomMask=1` and the scene has alpha; `iBloomLevels` levels, each half the one before, each blurred by a 9-tap Gaussian as 5 bilinear reads (offsets 0, 1.3846, 3.2308 texels, weights 0.2270, 0.3162, 0.0703) horizontally then vertically; then every level is added to the scene (ONE x ONE, red, green and blue only, so the mask in alpha stays) with `fBloomIntensity / 4` in MODULATE4X. The device's state is captured by a state block (D3DSBT_ALL) and put back, with the render target; `RiotFlashlightShadowHold` makes the pixel-light watchers leave the states alone meanwhile. Three failed frames in a row bring the game's bloom back. The threshold (0.25), the three levels and the equal level weights are untested starting values.

## The shared groundwork

Most of what follows wants the same thing first: a **post-process pass**. Hook the device's `EndScene`, copy
the finished frame into a texture, draw one screen-filling rectangle with a shader of ours, and put the game's
render state back exactly as it was with a state block. It is written once and every effect after it is cheap
by comparison. Call it a day's work, and the risk is contained: it touches no game logic, so a mistake shows as
a wrong picture rather than a crash.

## Easy

- **Anisotropic filtering.** Sharper ground and walls seen at an angle. It is one sampler state, but the game
  sets its own every draw, so the call has to be intercepted and the value forced - the same kind of hook
  RiotFix already uses. Half a day. *Worth little on its own without the next one.*
- **Radial fog.** Fog that thins with true distance from the camera instead of with depth, so it stops
  thickening when you turn your head. The engine's own code for it is sitting there commented out, which means
  the shape of the data it wants already exists. The work is re-enabling it and rebuilding the shader caches.
  *Unknown: whether the constant it reads is still filled in by this build.*

## Medium

- **Colour grading in a proper colour space.** Convert to luminance and chrominance, work on them separately,
  convert back - so contrast and saturation stop dragging the shadows around with them. Needs the groundwork
  above plus one shader. *Two sources for the values rather than taste: the console build's own constants, and
  the fact that a console outputs limited range to a television, which may be most of the difference people see
  between the emulator and the PC.*
- **Bloom.** Bright things bleeding light. Same groundwork, a blur chain and a blend. Easy to overdo; the
  restraint is the hard part, not the code.
  *The game already has a bloom of its lit objects only (the section above), and since 0.6.53a it can be changed: `iBloom` and
  `fBloomIntensity` (`iGlow` and `fGlowIntensity` in 0.6.53a itself). Mode 2 with a small intensity was tried in 0.6.53c and is a veil, not a bloom, so a bloom of our own (bright-pass, blur, add) is the next step; `iLogBloom` now records the render target and the bloom's targets to plan it.*
- **Mipmapping.** Removes the shimmer on distant texture detail, and is what makes anisotropic filtering worth
  having. *Unknown, and cheap to settle: whether the textures in the `.tdu` packages already carry mip levels.
  If they do, this is Easy. If they do not, they have to be generated as each texture is created, and the
  interface textures have to be kept out of it or the heads-up display goes soft.*

## Hard

- **Light shafts.** The sun or a lamp throwing visible beams. Needs the groundwork, an occlusion pass and a
  radial blur, and it only looks right where the level was built with a light worth shafting.
- **Depth of field.** Needs scene depth, which means the same work as the next entry.
- **Ambient occlusion.** Contact shadows in corners and crevices. Needs the scene's depth buffer as a texture,
  which Direct3D 9 does not give away: it wants an `INTZ` depth surface, which means changing how the game
  creates its depth buffer and hoping nothing else depends on the old one. *Unknown: whether the card and the
  engine tolerate that swap. This is the one most likely to be abandoned after the groundwork is done.*
- **Water reflections.** Render the scene again mirrored into a texture and feed it to the water material, with
  distortion and a Fresnel blend. Shader model 2 makes the shading possible where 1.4 would not have. The cost
  is elsewhere: finding the water surfaces and their plane in the level format, and a second scene pass is the
  most expensive thing on this page. *Unknown: whether the water material can be reached and replaced at all.*

## Not worth it until something changes

- **Shadows for everything.** Already a parked item; the engine decides per object, and forcing it has looked
  wrong in every attempt so far.
