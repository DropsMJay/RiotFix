vs_1_1
; The flashlight's depth pass for an object whose texture has holes: as DepthVertex.vsh, but oT0 carries the texture coordinate in xy (the vertex declaration's TEXCOORD0) and the clip z and w in z and w (0.6.51r: one interpolator, since the pixel shader with two was refused).
dcl_position v0
dcl_texcoord v1
m4x4 r0, v0, c0
mov oPos, r0
mov r1, v1
mov r1.zw, r0.zw
mov oT0, r1
