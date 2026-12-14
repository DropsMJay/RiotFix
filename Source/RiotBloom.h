/*
 * RiotBloom - the game's bloom: off, a veil over the whole scene, turned down, or a bloom of our own (iBloom 3)
 *
 * Licence: MIT
 */
#ifndef RiotBloomHeader
#define RiotBloomHeader

/* Reads [AdvancedVideo] iBloom, fBloomIntensity, fBloomThreshold, iBloomLevels, iBloomMask and [Debug] iLogBloom, from RiotFix.ini and watches the call that draws the
 * game's bloom (The Suffering only for now). iBloom 1 and fBloomIntensity 1.0 are the game's own and install nothing, unless
 * iLogBloom asks for the measurement. See the top of RiotBloom.c for what was measured. */
void RiotBloomApply(void);

/* Runs Pass(device) every frame at the call that draws the bloom, before the bloom does: the scene is finished, the interface is not drawn yet. For a post effect that
 * has to be in the picture before the bloom reads it (the depth fog). One pass; call it after RiotBloomApply. Returns 1 when it is in place. */
int RiotBloomScenePass(void (*Pass)(void *Device));

#endif
