vs_1_1
; The flashlight's depth pass: the caster's position in the flashlight's clip space (the matrix in c0 to c3 is ours, see RiotFlashlightShadow.c).
dcl_position v0
m4x4 r0, v0, c0
mov oPos, r0
mov oT0, r0
