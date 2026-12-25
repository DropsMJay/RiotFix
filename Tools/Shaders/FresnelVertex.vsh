vs_1_1
; 0.6.70b, the Fresnel (rim light): the draw again, with the game's own matrix (c0 to c3, the same m4x4 as the game's lit vertex shaders, so the depth is the same),
; sending the object-space normal (oT0) and position (oT1) to the pixel shader. 0.6.70m: also the texture coordinate (oT2.xy), for the colour taken from the texture.
; The inputs are declared as the game's lit shaders declare them; the texture coordinate is read by usage (TEXCOORD0) as DepthVertexCut.vsh does.
dcl_position v0
dcl_normal v3
dcl_texcoord v1
m4x4 r0, v0, c0
mov oPos, r0
mov oT0.xyz, v3
mov oT1.xyz, v0
mov oT2.xy, v1
