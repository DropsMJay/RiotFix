/*
 * RiotTargetLog - a list of the render targets the game makes (0.6.78c, diagnostic)
 *
 * Licence: MIT
 */
#ifndef RiotTargetLogHeader
#define RiotTargetLogHeader

/* Reads [Debug] iLogRenderTargets from RiotFix.ini: 0 or absent = nothing is done, 1 = every kind of render target and depth surface the device is asked for is written to the log
 * as a [target] line when first seen (size, format, pool, usage, and the address of the caller in the game's executable as Ghidra shows it), and the counts every 600 frames. It changes nothing else. */
void RiotTargetLogApply(void);

#endif
