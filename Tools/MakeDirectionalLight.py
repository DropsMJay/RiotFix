#!/usr/bin/env python3
"""Writes Tools/Shaders/DirectionalLight1.psh .. DirectionalLight3.psh: the pixel shaders for the vertex shaders whose only lights are
directional (0.6.48h). Run it, then Tools/AssemblePixelShader.py over every shader, as README says.

What the game's vertex shaders do for one directional light (read from their bytecode, 0.6.48d to 0.6.48g):
    r1.x = max(dot(v3, cK), 0);  r2.xyz += c(K+1).xyz * r1.x          (v3 = the vertex normal, cK = the direction in object space)
and at the end oD0 = min(r2, c82) * 0.5. The rewritten vertex shader leaves the light out of r2 and sends the normal in oT1; this shader adds
the light per pixel, in the half scale of oD0, and takes the same ceiling (c82 * 0.5), then does what the two fixed-function stages do
(texture * diffuse, then the second stage's gain), as SpotLight.psh does.
t0 = texture coordinates, t1 = object-space normal, v0 = the vertex colour without the directional lights.
c(2i) = direction of light i, c(2i+1) = its colour; c6 = (0.5, gain, 0, 1); c7 = ceiling of the vertex colour (c82 * 0.5);
c8 = (alpha from texture, alpha from vertex colour, 0, 0), each 0 or 1.
"""
import os

Header = """; Per-pixel directional light, %d light(s). Written by Tools/MakeDirectionalLight.py: change that, not this.
; t0 = texture coordinates, t1 = object-space normal, v0 = the vertex colour without the directional lights (half scale).
; c(2i) = direction, c(2i+1) = colour; c6 = (0.5, gain, 0, 1); c7 = ceiling (c82 * 0.5); c8 = (alpha from texture, alpha from vertex colour, 0, 0).
ps_2_0
dcl t0.xy
dcl t1
dcl v0
dcl_2d s0
texld r0, t0, s0
nrm r6, t1
mov r5, v0
"""
Light = """dp3 r1.x, r6, c%d
max r1.x, r1.x, c6.z
mul r1.x, r1.x, c6.x
mad r5.xyz, c%d, r1.x, r5
"""
Tail = """min r5, r5, c7
mul r0.xyz, r0, r5
mul r0.xyz, r0, c6.y
add r7.w, r0.w, -c6.w
mul r7.w, r7.w, c8.x
add r7.w, r7.w, c6.w
add r7.z, v0.w, -c6.w
mul r7.z, r7.z, c8.y
add r7.z, r7.z, c6.w
mul r0.w, r7.w, r7.z
mov oC0, r0
"""
Folder = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'Shaders')
for Count in (1, 2, 3):
    Text = Header % Count + ''.join(Light % (2 * I, 2 * I + 1) for I in range(Count)) + Tail
    open(os.path.join(Folder, 'DirectionalLight%d.psh' % Count), 'w', newline='\n').write(Text)


# ---- 0.6.48j: the vertex shaders whose lights are directional and point lights (D first, then P: the game's own order) --------------------------------------
# What the game does for a point light (read from the bytecode, 0.6.48g): L = cK.xyz - position; 1/d = rsq(L.L); N.L = max(dot(normal, L / d), 0);
#   r2.xyz += c(K+1).xyz * min(cK.w / d^2, 2) * N.L        (cK.w = the range, 2 = c51.w, the most one light gives)
# This shader does the same per pixel from the interpolated object-space position (t2) and normal (t1), in the half scale of oD0.
# c(2i) = direction or position (with range in w), c(2i+1) = colour, for i = 0 .. lights - 1, the directional ones first; then, with B = 2 * lights:
# c(B) = (0.5, gain, 0, 1), c(B+1) = ceiling (c82 * 0.5), c(B+2) = (alpha from texture, alpha from vertex colour, 0, 2 = most of one point light).
PointHeader = """; Per-pixel directional (%d) and point (%d) lights. Written by Tools/MakeDirectionalLight.py: change that, not this.
; t0 = texture coordinates, t1 = object-space normal, t2 = object-space position, v0 = the vertex colour without the lights (half scale).
; c0 .. c%d = the lights (2 each, directional first), c%d = (0.5, gain, 0, 1), c%d = ceiling (c82 * 0.5), c%d = (alpha from texture, alpha from vertex colour, 0, 2).
ps_2_x
dcl t0.xy
dcl t1
dcl t2
dcl v0
dcl_2d s0
texld r0, t0, s0
nrm r6, t1
mov r5, v0
"""
PointLight = """add r1.xyz, c{k}, -t2
dp3 r2.x, r1, r1
rsq r2.y, r2.x
mul r3.xyz, r1, r2.y
dp3 r2.z, r6, r3
max r2.z, r2.z, c{b}.z
mul r2.y, r2.y, r2.y
mul r4.x, r2.y, c{k}.w
min r4.x, r4.x, c{c}.w
mul r4.x, r4.x, r2.z
mul r4.x, r4.x, c{b}.x
mad r5.xyz, c{l}, r4.x, r5
"""
DirectionalLight = """dp3 r1.x, r6, c{k}
max r1.x, r1.x, c{b}.z
mul r1.x, r1.x, c{b}.x
mad r5.xyz, c{l}, r1.x, r5
"""
PointTail = """min r5, r5, c{a}
mul r0.xyz, r0, r5
mul r0.xyz, r0, c{b}.y
add r7.w, r0.w, -c{b}.w
mul r7.w, r7.w, c{c}.x
add r7.w, r7.w, c{b}.w
add r7.z, v0.w, -c{b}.w
mul r7.z, r7.z, c{c}.y
add r7.z, r7.z, c{b}.w
mul r0.w, r7.w, r7.z
mov oC0, r0
"""
for Directionals in range(4):
    for Points in range(1, 9):
        Lights = Directionals + Points
        B = 2 * Lights
        Text = PointHeader % (Directionals, Points, B - 1, B, B + 1, B + 2)
        for I in range(Lights):
            Text += (DirectionalLight if I < Directionals else PointLight).format(k=2 * I, l=2 * I + 1, b=B, c=B + 2)
        Text += PointTail.format(a=B + 1, b=B, c=B + 2)
        open(os.path.join(Folder, 'PointLightsD%dP%d.psh' % (Directionals, Points)), 'w', newline='\n').write(Text)
