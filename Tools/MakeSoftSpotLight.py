#!/usr/bin/env python3
"""Writes Tools/Shaders/SpotLightSmooth.psh and SpotLightSoft.psh from SpotLight.psh.

The flashlight's shadow test in SpotLight.psh reads one texel of the depth map, so a shadow's edge is a staircase of map texels. These two
replace that one test with a filtered one (percentage-closer filtering, done by hand because the map is R32F, which cannot be filtered by
the sampler): the map is read at a grid of texels around the pixel, each is compared with the pixel's depth, and the 0 or 1 results are
weighted by how much of each texel the kernel covers, so the shadow's edge slides from dark to lit over the kernel's width instead of in steps.
  Smooth: 2 x 2 texels, weights (1 - f, f): the bilinear one. The edge is one texel wide, which takes away the staircase.
  Soft:   4 x 4 texels, weights (1 - f, 1, 1, f) / 3 on each axis: a box three texels wide. A visibly soft edge.
MaskShadowSoft4.psh is the same 4 x 4 block for the cone mask (written out here, not derived). 0.6.51z: the taps can be Spread texels apart ([AdvancedVideo] fFlashlightShadowSpread).
They need ps_2_x (more than 64 instruction slots); where the device refuses them RiotFix keeps SpotLight.psh.
Run it, then: python3 Tools/AssemblePixelShader.py Source/RiotPixelShaderData.c Tools/Shaders/*.psh Tools/Shaders/*.vsh
"""
import re
from pathlib import Path

Here = Path(__file__).resolve().parent / "Shaders"


def Search(One, Zero, Half, Depth="r7.x", Bias="r7.w"):
    """0.6.71a PCSS: the blocker search and the spread it gives, written for the registers of the shader it goes into.
    In: r3.xy = the pixel in the map, Depth = the pixel's depth, Bias = its bias, c10.w = the search step in texels (also the widest spread), c13.x = one texel, c13.y = K.
    Out: r12.w = the spread of the 4 x 4 filter in texels (1 to the step), r12.z = 1 / it. Uses r12 to r17."""
    def Z4(R): return R + R[-1] * 3   # r9.y -> r9.yyyy
    L = [
        "; ---- PCSS (generated): the blocker search, 4 x 4 taps over 3 steps of c10.w texels around the pixel; a tap is a blocker where the map is nearer than the pixel by more than the bias",
        "mov r12.x, c10.w                  ; the search step, in texels; it is also the widest spread",
        "mov r12.y, c13.x                  ; one texel, in map coordinates",
        "mul r12.z, r12.x, r12.y           ; the step, in map coordinates",
        "add r13.w, %s, -%s                ; bias - depth: a tap is a blocker where the map's depth plus this is negative" % (Bias, Depth),
        "mov r13.x, %s                     ; 0.5" % Half,
        "mul r13.x, r13.x, r12.z",
        "add r13.x, r13.x, r12.z           ; 1.5 steps",
        "add r14.xy, r3, -r13.xx           ; the first tap, 1.5 steps before the pixel along both",
        "mov r13.y, r14.x                  ; where a row starts",
        "mov r15, %s                       ; r15.x = the blockers' depths added, r15.y = how many" % Z4(Zero),
    ]
    for Row in range(4):
        if Row: L += ["add r14.y, r14.y, r12.z", "mov r14.x, r13.y"]
        for Tap in range(4):
            L += ["texld r16, r14, s15", "add r17.x, r16.x, r13.w", "cmp r17.y, r17.x, %s, %s" % (Zero, One), "mad r15.x, r17.y, r16.x, r15.x", "add r15.y, r15.y, r17.y"]
            if Tap < 3: L.append("add r14.x, r14.x, r12.z")
    L += [
        "max r16.x, r15.y, %s              ; the mean depth of the blockers (the number of them, 1 at least, to divide by)" % One,
        "rcp r16.x, r16.x",
        "mul r16.y, r15.x, r16.x",
        "mov r16.z, %s                     ; 0.5" % Half,
        "add r16.w, r15.y, -r16.z          ; blockers - 0.5: negative when there is none",
        "cmp r16.y, r16.w, r16.y, %s       ; no blocker: the mean is the pixel's own depth, so the penumbra is nothing" % Depth,
        "mov r17.x, c13.x                  ; one texel as the smallest depth, so 1 / depth stays finite",
        "max r16.y, r16.y, r17.x",
        "max r16.z, %s, r17.x" % Depth,
        "rcp r16.y, r16.y",
        "rcp r16.z, r16.z",
        "add r16.y, r16.y, -r16.z          ; 1 / blocker - 1 / receiver: the penumbra is the light's size times this (the depths are over the reach, and so is K)",
        "max r16.y, r16.y, %s" % Zero,
        "mov r17.y, c13.y                  ; K: the light's size in texels at the map's edge, over 3 (the spread, not the width)",
        "mul r16.y, r16.y, r17.y",
        "max r16.y, r16.y, %s              ; at least one texel between the taps" % One,
        "min r12.w, r16.y, r12.x           ; at most the search step",
        "rcp r12.z, r12.w                  ; 1 / spread, for the kernel",
    ]
    return L


RotCos, RotSin, RotA, RotB = -0.73736888, 0.67549030, 2927.37, 1751.81   # the golden angle (2.39996 rad): cos and sin; the two gains of the hash
RotDef = "def c31, %.8f, %.8f, %.2f, %.2f" % (RotCos, RotSin, RotA, RotB)


def RotKernel(One, Zero, Half, Sum, Light="r6.x"):
    """0.6.75a, filter 4: 16 taps on a golden-angle (Vogel) disc, the whole disc turned by an angle that is a hash of the pixel's texture coordinates (t0).
    In: r3.xy = the pixel in the map, Light = bias - depth (a tap is lit where the map's depth plus this is not negative), One, Zero, Half = registers holding 1, 0, 0.5,
    c13.x = 1 / map size, c13.y = the disc's radius in texels, c13.w = 1 / 16; c31 (def, after the dcls) = (cos, sin of the golden angle, hash gain A, gain B).
    Out: Sum = the number of lit taps (0 to 16). Uses r11 to r17. Tap k is at radius R * sqrt((k + 0.5) / 16) and at k golden angles from the first, which is turned by the hash:
    the radius comes from a running t (rsq), the direction from turning the unit vector by the golden angle each tap (4 instructions), so no table and no more constants."""
    L = [
        "; ---- Rotated disc (generated): 16 taps, the disc turned per pixel by a hash of t0 (fixed to the surface, so it does not shimmer when the camera moves)",
        "mul r13.x, t0.x, c31.z",
        "mad r13.x, t0.y, c31.w, r13.x",
        "frc r13.x, r13.x                  ; h1",
        "mul r13.y, r13.x, r13.x",
        "mul r13.y, r13.y, c31.z",
        "frc r13.y, r13.y                  ; h2: h1 squared, so that a smooth h1 gives no stripes",
        "mad r13.z, r13.y, c31.w, r13.x",
        "frc r13.z, r13.z                  ; h3",
        "add r16.x, r13.y, -%s" % Half,
        "add r16.y, r13.z, -%s" % Half,
        "mov r16.z, %s" % Zero,
        "nrm r17, r16                      ; r17.xy = the first tap's direction: a unit vector at a hashed angle",
        "mul r12.x, c13.x, c13.y           ; the radius in map coordinates",
        "mul r12.y, r12.x, r12.x           ; its square",
        "mul r12.z, r12.y, c13.w           ; the square over 16: the step of t",
        "mul r12.w, r12.z, %s              ; the first t, half a step" % Half,
    ]
    Now, Next = "r17", "r16"
    for Tap in range(16):
        L += [
            "rsq r13.x, r12.w                  ; tap %d: the distance is sqrt(t)" % Tap,
            "mul r13.x, r13.x, r12.w",
            "mad r14.xy, %s, r13.xx, r3" % Now,
            "texld r15, r14, s15",
            "add r15.x, r15.x, %s" % Light,
            "cmp r15.y, r15.x, %s, %s" % (One, Zero),
            "add %s, %s, r15.y" % (Sum, Sum),
        ]
        if Tap < 15:
            L += [
                "add r12.w, r12.w, r12.z",
                "mul r13.y, %s.y, c31.y            ; the next direction: this one turned by the golden angle" % Now,
                "mad %s.x, %s.x, c31.x, -r13.y" % (Next, Now),
                "mul r13.z, %s.y, c31.x" % Now,
                "mad %s.y, %s.x, c31.y, r13.z" % (Next, Now),
            ]
            Now, Next = Next, Now
    return L


def Cascade(Lines, Spot, Tn, Sel):
    """0.6.76a, the second depth map (the near cascade). Turns the lines of a shader that reads the map into the same shader that also reads the near map (s14) and
    chooses per pixel. The near map is the flashlight's map seen through a narrower angle: the same apex and axis, the clip x and y of the far map times k, so the pixel's
    position in it is the far map's about the centre times k. A pixel is in the near map where max(|x|, |y|) of its position in the far map's clip square is not more than T.
    Constants (Spot: c6.z, c6.w, c7.z, c7.w; the mask: c3.x, c3.y, c3.z, c3.w) = k, 1, T, 1 / k; T < 0 (no near map) selects the far map everywhere.
    Changes: after the position is divided by w, Sel = T - max(|x|, |y|) (the near map where it is not negative) and the position is scaled by k there, so that every
    kernel, whatever it does with the position, works in the texels of the map it reads; the slope part of the bias divided by k in the near map (a near texel is k times smaller);
    every read of s15 followed by the same read of s14 and a cmp that takes the near one where Sel says (Tn is a register that is free through the kernel); in the rotated disc,
    the radius (in texels) times k in the near map, so the softness stays the same size on the surface."""
    K, One, T, Inv = ("c6.z", "c6.w", "c7.z", "c7.w") if Spot else ("c3.x", "c3.y", "c3.z", "c3.w")
    Out, Done = [], set()
    for Line in Lines:
        Code = re.split(r";|//", Line)[0].strip()
        if Code == "dcl_2d s15":
            Out += [Line, "dcl_2d s14"]
        elif Code == "mul r3.xy, r3, r3.w":
            Out += [Line, "; ---- near map (generated): Sel = T - max(|x|, |y|), not negative inside the near map; the position is then in the texels of the map that is read",
                    "max r1.x, r3.x, -r3.x", "max r1.y, r3.y, -r3.y", "max r1.x, r1.x, r1.y", "add %s, %s, -r1.x" % (Sel, T),
                    "cmp r1.z, %s, %s, %s" % (Sel, K, One), "mul r3.xy, r3, r1.zz"]
            Done.add("sel")
        elif Code == "mad r7.w, r7.w, c11.z, c11.y":
            Out += ["mul r7.w, r7.w, c11.z                ; the slope part of the bias; in the near map a texel is k times smaller",
                    "mul r1.y, r7.w, %s" % Inv, "cmp r7.w, %s, r1.y, r7.w" % Sel, "add r7.w, r7.w, c11.y"]
            Done.add("bias")
        elif Code.startswith("mul r12.x, c13.x, c13.y") and Sel == "r13.w":
            Out += [Line, "mul r12.y, r12.x, %s              ; the disc's radius in the near map: k times as many texels, the same size on the surface" % K, "cmp r12.x, %s, r12.y, r12.x" % Sel]
            Done.add("radius")
        else:
            Out.append(Line)
            M = re.match(r"texld (r\d+), (r\d+), s15$", Code)
            if M:
                A, B = M.group(1), M.group(2)
                Out += ["texld %s, %s, s14" % (Tn, B), "cmp %s.x, %s, %s.x, %s.x" % (A, Sel, Tn, A)]
                Done.add("read")
    assert {"sel", "bias", "read"} <= Done, Done
    return Out


def Kernel(Taps, Pcss=False):
    """The instructions that replace the single read and compare: a Taps x Taps grid, rows of compare results through dp4."""
    if Taps == 16:   # 0.6.75a: the rotated disc
        return ["mul r10.x, r8.w, c10.x            ; 0.5, in a register", "add r6.x, r7.w, -r7.x             ; bias - depth", "mov r6.y, r9.y                    ; the sum"] + RotKernel("r8.w", "r9.y", "r10.x", "r6.y") + \
               ["mul r7.z, r6.y, c13.w              ; the share of the kernel that is lit"]
    First = 0 if Taps == 2 else -1   # texels from the one just before the pixel's position
    Lines = (Search("r8.w", "r9.y", "c10.x") if Pcss else []) + [
        "; The kernel (generated by Tools/MakeSoftSpotLight.py): %d x %d texels. c13 = (1 / map size, 1 / Spread, map size, 1 / (sum of the weights) squared)." % (Taps, Taps),
        "; Position in texels, less half a texel (the centre of texel k is at k + 0.5): q. f = frc(q) is how far past the texel before it the pixel is.",
        "mul r10.x, r8.w, c10.x            ; 0.5, in a register: an instruction may read only one constant register (Direct3D refused it with two, 0.6.46b)",
        "mad r1.xy, r3, c13.z, -r10.x",
        "mul r1.xy, r1, %s              ; 0.6.51z: in cells of Spread texels (c13.y = 1 / Spread): the taps sit Spread texels apart, so the kernel is Spread times wider" % ("r12.zz" if Pcss else "c13.y"),
        "frc r10.xy, r1",
        "%s                   ; r9.z (c6.z, unused) = Spread" % ("mov r9.z, r12.w" if Pcss else "rcp r9.z, c13.y"),
        "mul r9.z, r9.z, c13.x             ; = the step between taps, in the map coordinates",
        "mad r3.xy, -r10, r9.z, r3         ; r3.xy = the centre of the texel just before the pixel (the position of the first tap before the shift)",
    ]
    if Taps == 2:
        Lines += ["mov r11, r9.yyyy                  ; the row's four results: the last two stay 0, and the dp4 reads all four", "mov r1, r9.yyyy", "add r1.x, r8.w, -r10.x", "mov r1.y, r10.x         ; r1 = the weights along x"]
    else:
        Lines += ["mov r1, r8.wwww", "add r1.x, r8.w, -r10.x", "mov r1.w, r10.x         ; r1 = the weights along x: 1 - f, 1, 1, f"]
    Lines += [
        "add r6.w, r8.w, -r10.y            ; the first row's weight, 1 - f (y)",
        "mov r3.z, r10.y                   ; the last row's weight, f (y)",
        "add r6.x, r7.w, -r7.x             ; bias - depth: the pixel is lit where the map's depth plus this is not negative",
        "mov r6.y, r9.y                    ; the sum",
    ]
    if First:
        Lines.append("add r7.xy, r3, -r9.zz            ; the first tap: one step before, along both")
    else:
        Lines.append("mov r7.xy, r3")
    for Row in range(Taps):
        if Row and First: Lines.append("add r7.x, r3.x, -r9.z            ; back to the first column")
        elif Row: Lines.append("mov r7.x, r3.x")
        for Tap in range(Taps):
            Lines += ["texld r10, r7, s15", "add r10.x, r10.x, r6.x", "cmp r11.%s, r10.x, r8.w, r9.y" % "xyzw"[Tap]]
            if Tap + 1 < Taps: Lines.append("add r7.x, r7.x, r9.z")
        Lines.append("dp4 r6.z, r11, r1")
        if Row == 0: Lines.append("mad r6.y, r6.z, r6.w, r6.y")
        elif Row == Taps - 1: Lines.append("mad r6.y, r6.z, r3.z, r6.y")
        else: Lines.append("add r6.y, r6.y, r6.z")
        if Row + 1 < Taps: Lines.append("add r7.y, r7.y, r9.z")
    Lines.append("mul r7.z, r6.y, c13.w              ; the share of the kernel that is lit")
    return Lines


def Make(Taps, Name, Pcss=False, Near=False):
    Text = (Here / "SpotLight.psh").read_text().split("\n")
    Out, Skip = [], False
    for Line in Text:
        Code = re.split(r";|//", Line)[0].strip()
        if Code == "ps_2_0": Line = "ps_2_x"
        if Code == "texld r1, r3, s15": continue
        if Code.startswith("add r7.y, r7.x, -r1.x") or Code.startswith("add r7.y, r7.y, -r7.w") or Code.startswith("cmp r7.z, -r7.y"):
            if Code.startswith("add r7.y, r7.y, -r7.w"): Out += Kernel(Taps, Pcss)
            continue
        Out.append(Line)
        if Taps == 16 and Code == "dcl_2d s15": Out.append(RotDef)
    if Near: Out = Cascade(Out, True, "r11" if Taps == 16 else "r12", "r13.w" if Taps == 16 else "r13.x")
    Header = ["; GENERATED by Tools/MakeSoftSpotLight.py from SpotLight.psh: do not edit, change the generator.", ""]
    if Near: Header += ["; 0.6.76a: with the near map (the second depth map, s14): see Cascade().", ""]
    if Pcss: Header += ["; PCSS (0.6.71 test): percentage-closer soft shadows. c10.w = the blocker search step in texels (also the widest spread), c13.y = K, c13.w = 1 / 9.", ""]
    (Here / Name).write_text("\n".join(Header + Out))


MaskSoft4 = """; GENERATED by Tools/MakeSoftSpotLight.py: do not edit, change the generator.
; The cone mask with the flashlight shadow, soft (0.6.51z): MaskShadow.psh with the one read of the depth map replaced by the 4 x 4 block of SpotLightSoft.psh (weights
; (1 - f, 1, 1, f) / 3 on each axis), the taps Spread texels apart (c13.y = 1 / Spread). Constants as in MaskShadow.psh; c13 = (1 / map size, 1 / Spread, map size, 1 / 9).
ps_2_x
dcl t0.xy
dcl t1
dcl t2
dcl v0
dcl_2d s0
dcl_2d s15
texld r0, t0, s0
mul r0.w, r0.w, v0.w
mov r6.xyz, t1
mov r6.w, c0.x
dp4 r1.x, r6, c12
mul r7.x, r1.x, c11.x
dp4 r3.x, r6, c8
dp4 r3.y, r6, c9
max r3.w, r1.x, c10.z
rcp r3.w, r3.w
mul r3.xy, r3, r3.w
mad r3.x, r3.x, c10.x, c10.x
mad r3.y, r3.y, c10.y, c10.x
nrm r6, t2
dp3 r5.x, r6, -c1
max r6.w, r5.x, -r5.x
max r6.w, r6.w, c11.w
rcp r7.w, r6.w
add r7.w, r7.w, -r6.w
mul r7.w, r7.w, r7.x
mad r7.w, r7.w, c11.z, c11.y
mov r10, c0
mad r1.xy, r3, c13.z, -r10.z
mul r1.xy, r1, c13.y
frc r2.xy, r1
rcp r9.x, c13.y
mul r9.x, r9.x, c13.x
mov r9.y, r9.x
mad r3.xy, -r2, r9.x, r3
add r6.x, r7.w, -r7.x
mov r1, r10.xxxx
add r1.x, r10.x, -r2.x
mov r1.w, r2.x
add r4.x, r10.x, -r2.y
mov r4.y, r2.y
add r7.xy, r3, -r9
"""
MaskHead = MaskSoft4
Rows = []
for Row in range(4):
    if Row:
        Rows += ["add r7.x, r3.x, -r9.x", "add r7.y, r7.y, r9.x"]
    for Tap in range(4):
        Rows += ["texld r8, r7, s15", "add r8.x, r8.x, r6.x", "cmp r11.%s, r8.x, r10.x, r10.y" % "xyzw"[Tap]]
        if Tap < 3: Rows.append("add r7.x, r7.x, r9.x")
    Rows.append("dp4 r5.z, r11, r1")
    Rows.append(["mul r5.y, r5.z, r4.x", "add r5.y, r5.y, r5.z", "add r5.y, r5.y, r5.z", "mad r5.y, r5.z, r4.y, r5.y"][Row])
MaskTail = """
mul r7.z, r5.y, c13.w
mul r0.w, r0.w, r7.z
add r5.x, c0.x, -r7.z
mul r5.y, r7.z, c2.y
mad r5.y, r5.x, c2.z, r5.y
mad r0.w, r0.w, c2.x, r5.y
mov r0.xyz, r10.y
mov oC0, r0
"""
MaskSoft4 += "\n".join(Rows) + MaskTail
(Here / "MaskShadowSoft4.psh").write_text(MaskSoft4)

# The same mask with the PCSS search: the head with the search put in after "mov r10, c0" (r10 = 1, 0, 0.5, 0) and the kernel's spread taken from r12.
PcssHead = MaskHead.replace("; GENERATED by Tools/MakeSoftSpotLight.py: do not edit, change the generator.", "; GENERATED by Tools/MakeSoftSpotLight.py: do not edit, change the generator. PCSS (0.6.71 test): c10.w = search step in texels, c13.y = K, c13.w = 1 / 9.", 1)
Marker = "mov r10, c0\n"
assert Marker in PcssHead
PcssHead = PcssHead.replace(Marker, Marker + "\n".join(Search("r10.x", "r10.y", "r10.z")) + "\n", 1)
PcssHead = PcssHead.replace("mul r1.xy, r1, c13.y", "mul r1.xy, r1, r12.zz", 1).replace("rcp r9.x, c13.y", "mov r9.x, r12.w", 1)
(Here / "MaskShadowPcss.psh").write_text(PcssHead + "\n".join(Rows) + MaskTail)

# The mask with the rotated disc (0.6.75a): the head up to "mov r10, c0" as for Soft4, then the hash and the 16 taps, the sum in r5.y.
RotHead = MaskHead.split("mov r10, c0\n")[0].replace("dcl_2d s15\n", "dcl_2d s15\n" + RotDef + "\n", 1) + "mov r10, c0\n"
RotBody = ["add r6.x, r7.w, -r7.x", "mov r5.y, r10.y"] + RotKernel("r10.x", "r10.y", "r10.z", "r5.y")
(Here / "MaskShadowRot.psh").write_text(RotHead.replace("The cone mask with the flashlight shadow, soft (0.6.51z)", "The cone mask with the flashlight shadow, rotated disc (0.6.75a): see RotKernel. Before: soft (0.6.51z)", 1) + "\n".join(RotBody) + MaskTail)

Make(2, "SpotLightSmooth.psh")
Make(4, "SpotLightSoft.psh")
Make(4, "SpotLightPcss.psh", True)
Make(16, "SpotLightRot.psh")

# 0.6.76a, the near map: the same shaders that also read s14 and choose by pixel (see Cascade). The mask ones start from the files above.
def MakeMaskNear(Source, Name, Tn, Sel, Note):
    Lines = Source.split("\n")
    Lines = Cascade(Lines, False, Tn, Sel)
    (Here / Name).write_text("\n".join(["; 0.6.76a: with the near map (the second depth map, s14): see Cascade() in Tools/MakeSoftSpotLight.py. " + Note] + Lines))

MakeMaskNear((Here / "MaskShadowSoft.psh").read_text(), "MaskShadowSoftNear.psh", "r12", "r13.x", "The 2 x 2 mask.")
MakeMaskNear((Here / "MaskShadowSoft4.psh").read_text(), "MaskShadowSoft4Near.psh", "r12", "r13.x", "The 4 x 4 mask.")
MakeMaskNear((Here / "MaskShadowRot.psh").read_text(), "MaskShadowRotNear.psh", "r11", "r13.w", "The rotated disc mask.")
Make(2, "SpotLightSmoothNear.psh", False, True)
Make(4, "SpotLightSoftNear.psh", False, True)
Make(16, "SpotLightRotNear.psh", False, True)
