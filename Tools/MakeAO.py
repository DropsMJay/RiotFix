#!/usr/bin/env python3
"""Writes Tools/Shaders/AmbientOcclusion.psh and AmbientOcclusionShort.psh (0.6.58d), the ambient occlusion pixel shader, with 10 and 6 samples.

For each pixel of a half-size target: the view-space position P of the depth under it (the INTZ texture), the surface's normal N from the depth of the four
neighbours (the neighbour on each axis whose depth is nearer P's is taken, so an edge does not bend it), then K samples on a disc of the screen turned by a
different angle in every pixel. Each sample's position Q gives V = Q - P and adds max(0, V.N - bias) / (V.V + eps) (the form of Alchemy AO). The result is the
visibility, 1 - gain * sum, to be multiplied into the scene after the filter. A sky pixel (depth at the cap) is left at 1.
The driver this runs on takes one constant register per instruction and swizzles that are the identity or one replicated component, so the constants a mad needs
twice are copied to a temporary first (r11 = c1).

Constants: c0 = (A, B, 0, 1) (view depth w = B / (d - A)); c1 = (2/sx, -2/sy, -1/sx, 1/sy); c2 = (1/width, 1/height of the depth texture, beta, 0) (beta: the sine of the angle above a surface that does not shade it); c3 = (rho = 0.5 sy R, height/width,
bias, 0.5); c4 = (R, eps, 4 R, most screen radius); c5 = the dither's constants; c6 = (gain, 1e-4 (the least squared length the dither vector is divided by), least screen radius, depth cap); c7 on = the K sample offsets in the unit disc.
Usage: MakeAO.py [Tools/Shaders]
"""
import math
import sys
from pathlib import Path

Golden = 2.39996323


def Position(Out, Depth, X, Y):
    """Out.xyz = the view position of the pixel at texture coordinate (X, Y), Depth the register component with its depth. r8 is scratch."""
    return [f"min r8.x, {Depth}, c6.w", "add r8.x, r8.x, -c0.x", "rcp r8.x, r8.x", "mul r8.x, r8.x, c0.y",
            f"mad {Out}.x, {X}, r11.x, r11.z", f"mad {Out}.y, {Y}, r11.y, r11.w", f"mov {Out}.z, c0.w", f"mul {Out}.xyz, {Out}, r8.x"]


def Finish(L, Source):
    """Ends a shader that stops early (a probe): writes one component of Source as grey."""
    return L + [f"mov r3.x, {Source}", "mov r0, r3.x", "mov oC0, r0"]


def Build(Samples, Stop=None):
    """Stop: None for the whole shader, or "position", "neighbours", "select", "cross", "unit", "normal", "params" to end it there (the probes the game runs when Direct3D refuses the whole one, to find which part it dislikes)."""
    L = []
    L += ["ps_2_x", "dcl t0.xy", "dcl_2d s0", "mov r11, c1", "mov r7, c0"]   # r7 is the coordinate of every texld below: all four of its components are written first, as the driver wants (0.6.58e)
    # 0.6.58h: a half-size pixel's centre falls exactly on the edge between the depth texture's texels (2i + 1 of 2i and 2i + 1), where a point read takes either, by the rounding of
    # each pixel: stripes on a floor, the depth one row out every other pixel. The reads are made at the centre of the first texel of the pair instead: base = t0 - half a texel (r10.zw).
    # The offsets of the neighbours (c2) are in r9, where no instruction below reads a texture coordinate and a constant together (0.6.58f).
    L += ["mov r9, c2", "mov r5, c3", "mul r10.z, r9.x, r5.w", "mul r10.w, r9.y, r5.w", "add r10.z, t0.x, -r10.z", "add r10.w, t0.y, -r10.w", "mov r7.x, r10.z", "mov r7.y, r10.w"]
    L += ["texld r3, r7, s0", "mov r10.y, r3.x"]
    L += Position("r0", "r3.x", "r10.z", "r10.w")
    if Stop == "position": return Finish(L, "r0.z")
    for Name, Dx, Dy, Out in (("right", "add r7.x, r10.z, r9.x", "mov r7.y, r10.w", "r3"), ("left", "add r7.x, r10.z, -r9.x", "mov r7.y, r10.w", "r4"),
                              ("down", "mov r7.x, r10.z", "add r7.y, r10.w, r9.y", "r5"), ("up", "mov r7.x, r10.z", "add r7.y, r10.w, -r9.y", "r6")):
        L += [Dx, Dy, f"texld {Out}, r7, s0"] + Position(Out, f"{Out}.x", "r7.x", "r7.y")
        L += [f"add {Out}.w, {Out}.z, -r0.z", f"max {Out}.w, {Out}.w, -{Out}.w"]   # no abs: no accepted shader has one
    if Stop == "neighbours": return Finish(L, "r6.w")
    L += ["add r7.x, r4.w, -r3.w", "cmp r8.xyz, r7.x, r3, r4", "add r8.xyz, r8, -r0",       # the horizontal neighbour nearer in depth, minus P
          "add r7.x, r6.w, -r5.w", "cmp r9.xyz, r7.x, r5, r6", "add r9.xyz, r9, -r0"]       # the vertical one
    if Stop == "select": return Finish(L, "r9.x")
    L += ["mul r2.x, r8.y, r9.z", "mad r2.x, -r8.z, r9.y, r2.x", "mul r2.y, r8.z, r9.x", "mad r2.y, -r8.x, r9.z, r2.y",
          "mul r2.z, r8.x, r9.y", "mad r2.z, -r8.y, r9.x, r2.z"]
    if Stop == "cross": return Finish(L, "r2.x")
    # 0.6.58g: no nrm (probe 4 of 0.6.58f was refused with it in): dp3, rsq and mul, which the accepted shaders use
    L += ["dp3 r4.x, r2, r2", "max r4.x, r4.x, c0.w", "rsq r4.x, r4.x", "mul r2.xyz, r2, r4.x"]
    if Stop == "unit": return Finish(L, "r2.x")
    L += ["dp3 r4.x, r2, r0", "mov r5.xyz, -r2", "cmp r2.xyz, -r4.x, r2, r5"]               # facing the camera
    if Stop == "normal": return Finish(L, "r2.x")
    L += ["mov r9, c5", "mul r4.x, t0.x, r9.x", "mad r4.x, t0.y, r9.y, r4.x", "frc r4.x, r4.x", "mul r4.y, t0.x, r9.z", "mad r4.y, t0.y, r9.w, r4.y", "frc r4.y, r4.y",
          "add r4.x, r4.x, r4.x", "add r4.x, r4.x, -c0.w", "add r4.y, r4.y, r4.y", "add r4.y, r4.y, -c0.w", "mov r4.z, c0.z", "dp3 r5.x, r4, r4", "max r5.x, r5.x, c6.y", "rsq r5.x, r5.x", "mul r1.xyz, r4, r5.x", "mov r1.w, c0.z",
          "rcp r4.x, r0.z", "mul r1.z, r4.x, c3.x", "min r1.z, r1.z, c4.w", "max r1.z, r1.z, c6.z",
          "add r4.x, r0.z, c4.z", "rcp r4.x, r4.x", "mul r4.x, r4.x, c0.y", "add r1.w, r4.x, c0.x",
          "mul r10.x, r0.z, c3.z", "mov r2.w, c0.z"]
    if Stop == "params": return Finish(L, "r1.z")
    for I in range(Samples):
        K = 7 + I
        L += [f"mul r6.x, r1.x, c{K}.x", f"mad r6.x, -r1.y, c{K}.y, r6.x", f"mul r6.y, r1.y, c{K}.x", f"mad r6.y, r1.x, c{K}.y, r6.y",
              "mul r6.xy, r6, r1.z", "mul r6.x, r6.x, c3.y", "add r7.x, r10.z, r6.x", "add r7.y, r10.w, r6.y", "texld r8, r7, s0"]
        L += ["min r8.x, r8.x, r1.w", "add r8.x, r8.x, -c0.x", "rcp r8.x, r8.x", "mul r8.x, r8.x, c0.y",
              "mad r9.x, r7.x, r11.x, r11.z", "mad r9.y, r7.y, r11.y, r11.w", "mov r9.z, c0.w", "mul r9.xyz, r9, r8.x", "add r9.xyz, r9, -r0",
              "dp3 r3.x, r9, r2", "dp3 r3.y, r9, r9", "add r3.y, r3.y, c4.y", "add r3.x, r3.x, -r10.x",
              "rsq r5.x, r3.y", "mul r5.x, r5.x, r3.y", "mad r3.x, -r5.x, c2.z, r3.x",   # 0.6.58i: and an angle bias, beta times the length of V: a flat surface whose normal is a little off adds nothing
              "max r3.x, r3.x, c0.z", "rcp r3.y, r3.y", "mad r2.w, r3.x, r3.y, r2.w"]
    L += ["mul r3.x, r2.w, c6.x", "mov r5.x, c0.w", "add r3.x, r5.x, -r3.x", "max r3.x, r3.x, c0.z", "add r4.x, r10.y, -c6.w", "cmp r3.x, r4.x, r5.x, r3.x", "mov r0, r3.x", "mov oC0, r0"]
    return L


def Offsets(Samples):
    return [(math.sqrt((I + 0.5) / Samples) * math.cos(I * Golden), math.sqrt((I + 0.5) / Samples) * math.sin(I * Golden)) for I in range(Samples)]


def Write(Directory, Name, Samples):
    Head = [f"; Ambient occlusion, {Samples} samples (0.6.58d). Written by Tools/MakeAO.py: edit that, not this. What it does and what the constants are: see the head of that file.",
            "; c7 on, the sample offsets in the unit disc: " + ", ".join(f"({X:.4f} {Y:.4f})" for X, Y in Offsets(Samples))]
    (Directory / f"{Name}.psh").write_text("\n".join(Head + Build(Samples)) + "\n", encoding="utf-8")


# ---- 0.6.58j: the filters. A blur that looks at the depth (a pixel only takes the occlusion of pixels on the same surface) and a bilateral upsample into the scene ----

def BlurBuild():
    """One direction of a 5-tap blur of the half-size occlusion, weights 6 4 1 / 16 times a depth term: a tap whose view depth differs from the centre's by a fraction 1 / kd of it or more counts for nothing.
    s0 = the INTZ depth, s1 = the occlusion; t0 = the half-size pixel. c0 = (A, B, 0, 1); c1 = (dir x / half width, dir y / half height); c2 = (0.5 / width, 0.5 / height, depth cap, kd); c3 = (6/16, 4/16, 1/16)."""
    L = ["ps_2_x", "dcl t0.xy", "dcl_2d s0", "dcl_2d s1", "mov r4, c0", "mov r9, c0", "mov r5, c2", "mov r6, c1", "mov r3, c3", "mov r1.z, c0.w",
         "add r4.x, t0.x, -r5.x", "add r4.y, t0.y, -r5.y", "texld r8, r4, s0", "min r8.x, r8.x, r5.z", "add r8.x, r8.x, -c0.x", "rcp r8.x, r8.x", "mul r1.x, r8.x, c0.y",
         "rcp r1.y, r1.x", "mul r1.y, r1.y, r5.w", "texld r7, t0, s1", "mul r2.x, r7.x, r3.x", "mov r2.y, r3.x"]
    for Sign, Weight in ((1, "r3.y"), (1, "r3.z"), (-1, "r3.y"), (-1, "r3.z")):
        if Weight == "r3.y":   # the first tap on a side starts from the centre
            L += ["add r4.x, t0.x, r6.x" if Sign > 0 else "add r4.x, t0.x, -r6.x", "add r4.y, t0.y, r6.y" if Sign > 0 else "add r4.y, t0.y, -r6.y"]
        else:
            L += ["add r4.x, r4.x, r6.x" if Sign > 0 else "add r4.x, r4.x, -r6.x", "add r4.y, r4.y, r6.y" if Sign > 0 else "add r4.y, r4.y, -r6.y"]
        L += ["texld r7, r4, s1", "add r9.x, r4.x, -r5.x", "add r9.y, r4.y, -r5.y", "texld r8, r9, s0",
              "min r8.x, r8.x, r5.z", "add r8.x, r8.x, -c0.x", "rcp r8.x, r8.x", "mul r8.x, r8.x, c0.y",
              "add r10.x, r8.x, -r1.x", "max r10.y, r10.x, -r10.x", "mul r10.y, r10.y, r1.y", "add r10.y, r1.z, -r10.y", "max r10.y, r10.y, c0.z", f"mul r10.y, r10.y, {Weight}",
              "mad r2.x, r7.x, r10.y, r2.x", "add r2.y, r2.y, r10.y"]
    L += ["rcp r2.y, r2.y", "mul r2.x, r2.x, r2.y", "mov r0, r2.x", "mov oC0, r0"]
    return L


def CompositeBuild():
    """The half-size occlusion up to the scene's size: each pixel takes the four nearest half-size pixels with bilinear weights times the same depth term as the blur's (plus a floor, so a pixel none of them
    match falls back to plain bilinear). s0 = the INTZ depth, s1 = the occlusion; t0 = the scene's pixel. c0 = (A, B, 0, 1); c1 = (half width, half height, 1 / half width, 1 / half height);
    c2 = (0.5 / width, 0.5 / height, depth cap, kd); c3 = (floor weight, 0.5, 0, 0)."""
    L = ["ps_2_x", "dcl t0.xy", "dcl_2d s0", "dcl_2d s1", "mov r4, c0", "mov r9, c0", "mov r5, c1", "mov r6, c2", "mov r3, c3", "mov r1.z, c0.w",
         "mul r2.x, t0.x, r5.x", "add r2.x, r2.x, -r3.y", "frc r2.x, r2.x", "mul r2.y, t0.y, r5.y", "add r2.y, r2.y, -r3.y", "frc r2.y, r2.y",
         "mul r4.x, r2.x, r5.z", "add r4.x, t0.x, -r4.x", "mul r4.y, r2.y, r5.w", "add r4.y, t0.y, -r4.y",
         "add r2.z, r1.z, -r2.x", "add r2.w, r1.z, -r2.y",
         "texld r8, t0, s0", "min r8.x, r8.x, r6.z", "add r8.x, r8.x, -c0.x", "rcp r8.x, r8.x", "mul r1.x, r8.x, c0.y", "rcp r1.y, r1.x", "mul r1.y, r1.y, r6.w",
         "mov r11.x, c0.z", "mov r11.y, c0.z"]
    Taps = (("mul r10.z, r2.z, r2.w", None), ("mul r10.z, r2.x, r2.w", ("add r4.x, r4.x, r5.z",)), ("mul r10.z, r2.x, r2.y", ("add r4.y, r4.y, r5.w",)), ("mul r10.z, r2.z, r2.y", ("add r4.x, r4.x, -r5.z",)))
    for Weight, Move in Taps:
        if Move: L += list(Move)
        L += ["texld r7, r4, s1", "add r9.x, r4.x, -r6.x", "add r9.y, r4.y, -r6.y", "texld r8, r9, s0",
              "min r8.x, r8.x, r6.z", "add r8.x, r8.x, -c0.x", "rcp r8.x, r8.x", "mul r8.x, r8.x, c0.y",
              "add r10.x, r8.x, -r1.x", "max r10.y, r10.x, -r10.x", "mul r10.y, r10.y, r1.y", "add r10.y, r1.z, -r10.y", "max r10.y, r10.y, c0.z", "add r10.y, r10.y, r3.x",
              Weight, "mul r10.y, r10.y, r10.z", "mad r11.x, r7.x, r10.y, r11.x", "add r11.y, r11.y, r10.y"]
    L += ["rcp r11.y, r11.y", "mul r11.x, r11.x, r11.y", "mov r0, r11.x", "mov oC0, r0"]
    return L


def WriteFilters(Directory):
    Head = "; Written by Tools/MakeAO.py (0.6.58j): edit that, not this. What the constants are: see the docstring of "
    (Directory / "AmbientOcclusionBlur.psh").write_text("\n".join([Head + "BlurBuild."] + BlurBuild()) + "\n", encoding="utf-8")
    (Directory / "AmbientOcclusionComposite.psh").write_text("\n".join([Head + "CompositeBuild."] + CompositeBuild()) + "\n", encoding="utf-8")


if __name__ == "__main__":
    Directory = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent / "Shaders"
    Write(Directory, "AmbientOcclusion", 10)
    Write(Directory, "AmbientOcclusionShort", 6)
    for Name, Samples, Stop in (("AmbientOcclusionProbe1", 0, "position"), ("AmbientOcclusionProbe2", 0, "neighbours"), ("AmbientOcclusionProbe3", 0, "select"),
                                ("AmbientOcclusionProbe4", 0, "cross"), ("AmbientOcclusionProbe5", 0, "unit"), ("AmbientOcclusionProbe6", 0, "normal"),
                                ("AmbientOcclusionProbe7", 0, "params"), ("AmbientOcclusionProbe8", 1, None), ("AmbientOcclusionProbe9", 3, None)):
        (Directory / f"{Name}.psh").write_text("\n".join([f"; Ambient occlusion probe ({Stop or str(Samples) + ' sample(s)'}), written by Tools/MakeAO.py: the game makes these when the whole shader is refused, to log which part Direct3D dislikes."] + Build(Samples, Stop)) + "\n", encoding="utf-8")
    WriteFilters(Directory)
    print("AmbientOcclusion.psh:", len(Build(10)), "instructions; AmbientOcclusionShort.psh:", len(Build(6)))
