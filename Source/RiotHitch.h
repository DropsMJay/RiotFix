/*
 * RiotHitch - finds out what a hitch (one long frame) was spent on
 *
 * 0.6.61k, test. With [Debug] iLogHitches = N (milliseconds) every frame that took longer than N between two Presents is written to
 * RiotFix.log as "[hitch]", with the time since start-up and, for that frame alone, how many vertex shaders the game made, how many pixel
 * shaders RiotFix made for them, and how many file reads and bytes the whole process did. A stutter caused by a shader made in the middle of
 * the game shows as shaders made; one caused by the game loading a room shows as file reads. Both zero = something else (the GPU, a driver).
 *
 * Licence: MIT
 */
#ifndef RiotHitchHeader
#define RiotHitchHeader

/* Reads [Debug] iLogHitches and, when it is above 0, watches the device. Call it before the game creates its device. */
void RiotHitchApply(void);

/* Called by the modules that make shaders, once for each one. */
void RiotHitchNoteVertexShader(void);
void RiotHitchNotePixelShader(void);

#endif
